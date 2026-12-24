/* The game half of the small compositor (minimal stack prototype): a Wayland
 * server, a thread of nuubUI, for ONE full-screen client whose GPU buffers go
 * straight on the primary plane (screen.c), never composed.
 *
 * When a game may start its next frame (its frame callback) decides both the
 * input delay and the speed. Each frame's cost is measured, from the callback
 * to the end of its GPU work (a sync file of the buffer), and:
 *  - it fits in a refresh: the callback goes out as late as the next vblank
 *    allows (cost + margin before it), so the input read is the latest. The
 *    buffer that left the screen goes back with it: a client with two images
 *    (Vulkan) starts its frame when it gets one, not at the callback;
 *  - it does not: the callback goes out at every vblank, so the CPU works on
 *    the next frame beside the GPU. One picture more waits, the price of the
 *    speed; it is gone as soon as the cost fits again.
 *
 * A client that steadily draws every second refresh (a 30 fps game) also gets
 * a cadence: no picture stays less than two refreshes, or a little jitter in
 * its timing would show as 1 + 3.
 */
#define _GNU_SOURCE
#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/ioctl.h>
#include <sys/un.h>
#include <linux/dma-buf.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "screen.h"
#include "linux-dmabuf-v1.h"
#include "xdg-shell.h"

#define RUNTIME "/run/nuubos/wayland-runtime"
#define SOCKET_NAME "wayland-0"
#define MARGIN "/run/nuubos/gamewl-margin"	/* us, to compare */
#define CADENCE "/run/nuubos/gamewl-cadence"	/* 1: on (off by default: +8 ms of input delay) */
#define SAY(...) do { fprintf(stderr, "gamewl: " __VA_ARGS__); fputc('\n', stderr); } while (0)

struct buf { /* a client's dma-buf on our DRM file */
	struct wl_resource *res; /* NULL once the client destroyed it */
	uint32_t fb;
	int width, height;
	int fd; /* the dma-buf, for its fences */
	int64_t start, commit, ready; /* its callback (0: unknown), its commit, the end of its GPU work (0: not yet) */
	bool busy; /* on screen, on its way there, or waiting */
};

struct surface {
	struct wl_list link;
	struct wl_resource *res, *xdg, *top;
	struct wl_resource *next; /* attached, not committed */
	struct wl_listener next_gone;
	bool attached, configured;
	struct wl_list pending, frames; /* frame callbacks: before, after commit */
};

struct params { int fd, plane; uint32_t offset, stride; uint64_t modifier; bool used; };

static struct wl_display *display;
static struct wl_event_loop *loop;
static int card = -1;
static int width, height, refresh_mhz;
static struct buf *shown, *flying, *waiting;
static struct wl_list surfaces;
static struct surface *game;
static struct wl_event_source *idle, *drop, *ready_source;
static int clock_fd = -1;	/* when the next callback goes out */
static struct buf *drawing;	/* the last committed, its GPU work watched */
static struct buf *held;	/* off screen, given back with the next callback */
static int64_t margin = 2000, period, vblank, called, ready_at, cost;
static struct buf *old[4];	/* on screen until nuubUI's own picture is */
static struct { int64_t since, prev, asked, lat, worst; int frames, missed, stay[4]; } st;


/* The cadence of a 30 fps client: decided on its last STEPS commit intervals. */
#define STEPS 32
#define CALM 64
static struct {
	int64_t step[STEPS], last, spare;
	int n, calm;	/* pictures in a row that could have been a refresh earlier */
	bool off, two, holding;
} beat;
static int hold_fd = -1;

static int64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void buf_free(struct buf *b)
{
	if (!b || b->res || b->busy) return;
	/* RMFB of a framebuffer on screen would turn the plane off. */
	drmModeRmFB(card, b->fb);
	close(b->fd);
	free(b);
}

static void buf_release(struct buf *b)
{
	if (!b) return;
	b->busy = false;
	if (b->res) wl_buffer_send_release(b->res);
	buf_free(b);
}

static void send_frames_of(struct surface *s)
{
	struct wl_resource *cb, *tmp;
	wl_resource_for_each_safe(cb, tmp, &s->frames) {
		wl_callback_send_done(cb, (uint32_t)(now_us() / 1000));
		wl_resource_destroy(cb);
		called = now_us();
	}
}

static void send_frames(void)
{
	if (held) { struct buf *b = held; held = NULL; buf_release(b); }
	if (game) send_frames_of(game);
}

/* Callbacks at t (now if it has passed). */
static void call_at(int64_t t)
{
	struct itimerspec i = { .it_value = { t / 1000000, t % 1000000 * 1000 } };
	timerfd_settime(clock_fd, TFD_TIMER_ABSTIME, &i, NULL);
}

static int on_clock(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) == sizeof n) send_frames();
	return 0;
}

static bool heavy(void) { return cost + margin >= period; }

/* What a frame costs: more than nearly all of the last ones took (OUTLIERS of
 * RECENT are let go: one slow frame must not delay the input for a second).
 * Right after a start the few known ones count in full. */
#define RECENT 64
#define OUTLIERS 3
static struct { int64_t c[RECENT], sum_gpu; int n, count; } seen;

static void learn(int64_t c, int64_t gpu)
{
	int64_t top[OUTLIERS + 1] = { 0 };
	seen.c[seen.n++ % RECENT] = c;
	seen.sum_gpu += gpu;
	seen.count++;
	int have = seen.n < RECENT ? seen.n : RECENT, skip = have < RECENT ? have * OUTLIERS / RECENT : OUTLIERS;
	for (int i = 0; i < have; i++) {
		int64_t v = seen.c[i];
		for (int k = 0; k <= skip; k++) if (v > top[k]) { int64_t x = top[k]; top[k] = v; v = x; }
	}
	cost = top[skip];
}

/* A new picture came: does this client draw every second refresh? */
static void beat_commit(int64_t t)
{
	int64_t sum = 0, d = t - beat.last;
	int near = 0, quick = 0;
	bool first = !beat.last;
	beat.last = t;
	if (first) return;
	if (d > 6 * period) { beat.n = 0; beat.two = false; return; } /* a pause */
	beat.step[beat.n++ % STEPS] = d;
	for (int i = 1; i <= 4 && i <= beat.n; i++) if (beat.step[(beat.n - i) % STEPS] < period * 3 / 2) quick++;
	if (quick == 4) { beat.two = false; beat.n = 0; return; } /* it draws faster now */
	if (beat.n < STEPS) return;
	for (int i = 0; i < STEPS; i++) {
		sum += beat.step[i];
		if (beat.step[i] > period * 5 / 4 && beat.step[i] < period * 11 / 4) near++;
	}
	sum = sum * 100 / STEPS / period;
	if (beat.two) beat.two = sum >= 180 && sum <= 260;
	else if (sum >= 192 && sum <= 212 && near >= STEPS * 3 / 4) { beat.two = true; beat.calm = 0; }
}

/* May the picture that waits not go yet? Then the hold clock brings it back
 * just after the vblank before its own. */
static bool beat_hold(struct buf *b, int64_t t)
{
	struct itimerspec i = { 0 };
	int64_t next = vblank + period, at = next + 1000;
	if (beat.off || !beat.two || !vblank || t >= next) {
		if (!beat.holding) beat.calm = 0; /* no refresh to spare */
		else {
			int64_t spare = b->ready ? next - b->ready : 0;
			if (!beat.calm || spare < beat.spare) beat.spare = spare;
			beat.calm = spare > 0 ? beat.calm + 1 : 0;
		}
		beat.holding = false;
		return false;
	}
	/* For CALM pictures each was ready a refresh early, with room: one goes
	 * now, and the delay is a refresh shorter from here on. */
	if (beat.calm >= CALM && beat.spare > 4000) { beat.calm = 0; beat.holding = false; return false; }
	i.it_value.tv_sec = at / 1000000;
	i.it_value.tv_nsec = at % 1000000 * 1000;
	timerfd_settime(hold_fd, TFD_TIMER_ABSTIME, &i, NULL);
	/* It may start its next one as if this one were not held: a client that
	 * can do 60 shows it, and the cadence ends. */
	if (!beat.holding) call_at(next + period - cost - margin);
	beat.holding = true;
	return true;
}

/* The GPU is done with the last committed picture. */
static int on_ready(int fd, uint32_t mask, void *data)
{
	int64_t t = now_us(), from, c;
	(void)mask; (void)data;
	wl_event_source_remove(ready_source);
	ready_source = NULL;
	close(fd);
	if (!drawing) return 0;
	from = drawing->commit > ready_at ? drawing->commit : ready_at;
	c = t - from + (drawing->start ? drawing->commit - drawing->start : 0);
	int64_t drawing_gpu = t - from;
	ready_at = t;
	drawing->ready = t;
	drawing = NULL;
	if (c > 3 * period) return 0; /* a load or a pause, not a frame */
	learn(c, drawing_gpu);
	return 0;
}

static void watch(struct buf *b)
{
	struct dma_buf_export_sync_file e = { .flags = DMA_BUF_SYNC_READ, .fd = -1 };
	if (ready_source) { /* two at once: this one's cost would be a guess */
		return;
	}
	if (ioctl(b->fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &e)) return;
	drawing = b;
	ready_source = wl_event_loop_add_fd(loop, e.fd, WL_EVENT_READABLE, on_ready, NULL);
}

static void flip(void);

/* The two files to compare with, read again every 2 s. */
static void compare(void)
{
	long us, on;
	FILE *f = fopen(MARGIN, "r");
	margin = f && fscanf(f, "%ld", &us) == 1 ? us : 2000;
	if (f) fclose(f);
	f = fopen(CADENCE, "r");
	beat.off = !f || fscanf(f, "%ld", &on) != 1 || !on;
	if (f) fclose(f);
}

static int on_hold(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) == sizeof n) flip();
	return 0;
}

static int on_shown(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	int64_t t = now_us();
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) < 0) return 0;
	if (!flying || screen_busy()) return 0;
	struct buf *prev = shown;
	shown = flying;
	flying = NULL;
	buf_release(held);
	held = NULL;
	if (prev != shown) { if (heavy() || waiting) buf_release(prev); else held = prev; }
	st.frames++;
	st.lat += t - st.asked;
	if (st.prev && t - st.prev > st.worst) st.worst = t - st.prev;
	st.prev = t;
	if (vblank && t - vblank > period * 3 / 2) st.missed++;
	if (vblank) { int64_t k = (t - vblank + period / 2) / period; st.stay[k < 1 ? 0 : k > 4 ? 3 : k - 1]++; }
	vblank = t;
	if (!st.since) st.since = t;
	if (t - st.since > 2000000) {
		SAY("%.1f fps, commit to screen %.1f ms, longest frame %.1f ms, missed %d, refreshes 1/2/3/4+: %d/%d/%d/%d, cost %.1f ms (last %.1f, gpu %.1f)%s%s", st.frames * 1e6 / (t - st.since), st.lat / 1e3 / st.frames, st.worst / 1e3, st.missed, st.stay[0], st.stay[1], st.stay[2], st.stay[3], cost / 1e3, seen.n ? seen.c[(seen.n - 1) % RECENT] / 1e3 : 0, seen.count ? seen.sum_gpu / 1e3 / seen.count : 0, heavy() ? " (ahead)" : "", beat.two ? beat.off ? " (30, cadence off)" : " (30, cadence)" : "");
		compare();
		st.since = t;
		seen.sum_gpu = seen.count = 0;
		st.frames = st.missed = 0;
		memset(st.stay, 0, sizeof st.stay);
		st.lat = st.worst = 0;
	}
	/* A picture that waits is shown at the next vblank. While heavy its
	 * callback goes out too, or two pictures would take three refreshes; else
	 * it is held back, and the queue is gone. */
	if (heavy()) send_frames();
	else if (!waiting) call_at(t + period - cost - margin);
	flip();
	return 0;
}

static void flip(void)
{
	struct buf *b = waiting;
	bool held_back = beat.holding;
	int64_t t = now_us();
	if (!b || flying || beat_hold(b, t)) return;
	if (screen_owner() != SCREEN_GAME) {
		screen_take(SCREEN_GAME);
		compare();
		SAY("the screen is the game's, margin %d us", (int)margin);
	}
	waiting = NULL;
	flying = b;
	screen_show(SCREEN_GAME, b->fb, b->width, b->height);
	/* Not on screen just after the coming vblank: missed, the GPU is still at
	 * it. The next frame starts meanwhile. */
	if (!held_back) call_at(t + period - (t - vblank) % period + 700);
}

/* Everyone but a game whose picture is on its way: a client that commits
 * nothing to show, or has just left the screen, would wait forever. */
static int on_idle(void *data)
{
	struct surface *s;
	(void)data;
	wl_list_for_each(s, &surfaces, link) if (s != game || (!flying && !waiting)) send_frames_of(s);
	return 0;
}

static int on_drop(void *data)
{
	bool left = false;
	(void)data;
	for (int i = 0; i < 4; i++) {
		if (!old[i]) continue;
		if (!screen_idle(old[i]->fb)) { left = true; continue; }
		buf_release(old[i]);
		old[i] = NULL;
	}
	if (left) wl_event_source_timer_update(drop, 50);
	return 0;
}

static void keep(struct buf *b)
{
	for (int i = 0; b && i < 4; i++) if (!old[i]) { old[i] = b; return; }
	/* No room: leaked rather than taken off a live screen. */
}

static void give_back(void)
{
	buf_release(held);
	held = NULL;
	if (waiting) buf_release(waiting);
	keep(shown);
	if (flying != shown) keep(flying);
	waiting = shown = flying = NULL;
	if (screen_owner() == SCREEN_GAME) { screen_take(SCREEN_HOME); SAY("the screen is nuubUI's"); }
	wl_event_source_timer_update(drop, 50);
	wl_event_source_timer_update(idle, 1);
	memset(&st, 0, sizeof st);
	drawing = NULL;
	cost = called = ready_at = 0;
	memset(&seen, 0, sizeof seen);
	memset(&beat, 0, sizeof beat);
	vblank = 0;
}

/* ---- wl_surface ---- */

static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

static void next_gone(struct wl_listener *l, void *data)
{
	struct surface *s = wl_container_of(l, s, next_gone);
	(void)data;
	s->next = NULL;
	wl_list_remove(&l->link);
	wl_list_init(&l->link);
}

static void surface_attach(struct wl_client *c, struct wl_resource *r, struct wl_resource *buffer, int32_t x, int32_t y)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c; (void)x; (void)y;
	wl_list_remove(&s->next_gone.link);
	wl_list_init(&s->next_gone.link);
	s->next = buffer;
	s->attached = true;
	if (buffer) wl_resource_add_destroy_listener(buffer, &s->next_gone);
}

static void unlink_resource(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

static void surface_frame(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct surface *s = wl_resource_get_user_data(r);
	struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
	if (!cb) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(cb, NULL, NULL, unlink_resource);
	wl_list_insert(s->pending.prev, wl_resource_get_link(cb));
}

static const struct wl_buffer_interface buffer_impl;

static void configure(struct surface *s)
{
	struct wl_array states;
	uint32_t *v;
	wl_array_init(&states);
	if ((v = wl_array_add(&states, sizeof *v))) *v = XDG_TOPLEVEL_STATE_FULLSCREEN;
	if ((v = wl_array_add(&states, sizeof *v))) *v = XDG_TOPLEVEL_STATE_ACTIVATED;
	xdg_toplevel_send_configure(s->top, width, height, &states);
	wl_array_release(&states);
	xdg_surface_send_configure(s->xdg, wl_display_next_serial(display));
}

static void surface_commit(struct wl_client *c, struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c;
	wl_list_insert_list(s->frames.prev, &s->pending);
	wl_list_init(&s->pending);
	if (s->top && !s->configured) { s->configured = true; configure(s); }
	if (!s->attached) {
		if (s != game || (!flying && !waiting)) wl_event_source_timer_update(idle, 16);
		return;
	}
	s->attached = false;
	wl_list_remove(&s->next_gone.link);
	wl_list_init(&s->next_gone.link);
	struct wl_resource *next = s->next;
	s->next = NULL;
	if (!next) { if (s == game) { give_back(); game = NULL; } return; }
	if (!s->top || !wl_resource_instance_of(next, &wl_buffer_interface, &buffer_impl)) {
		/* Cursors and shared memory: not shown. */
		if (s->top) SAY("a shared memory buffer: not shown");
		wl_buffer_send_release(next);
		wl_event_source_timer_update(idle, 16);
		return;
	}
	game = s; /* the last one that draws */
	struct buf *b = wl_resource_get_user_data(next);
	if (waiting && waiting != b) buf_release(waiting);
	b->busy = true;
	b->commit = st.asked = now_us();
	b->start = called;
	b->ready = 0;
	beat_commit(b->commit);
	called = 0;
	waiting = b;
	watch(b);
	flip();
}

static void ignore_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) { (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void ignore_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) { (void)c; (void)r; (void)region; }
static void ignore_int(struct wl_client *c, struct wl_resource *r, int32_t v) { (void)c; (void)r; (void)v; }

static const struct wl_surface_interface surface_impl = {
	.destroy = destroy, .attach = surface_attach, .damage = ignore_rect, .frame = surface_frame,
	.set_opaque_region = ignore_region, .set_input_region = ignore_region, .commit = surface_commit,
	.set_buffer_transform = ignore_int, .set_buffer_scale = ignore_int, .damage_buffer = ignore_rect,
};

static void surface_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	struct wl_resource *cb, *tmp;
	if (s == game) { give_back(); game = NULL; }
	wl_list_insert_list(s->frames.prev, &s->pending);
	wl_resource_for_each_safe(cb, tmp, &s->frames) {
		wl_list_remove(wl_resource_get_link(cb));
		wl_list_init(wl_resource_get_link(cb));
	}
	wl_list_remove(&s->next_gone.link);
	wl_list_remove(&s->link);
	if (s->xdg) wl_resource_set_user_data(s->xdg, NULL);
	if (s->top) wl_resource_set_user_data(s->top, NULL);
	free(s);
}

static void create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct surface *s = calloc(1, sizeof *s);
	if (!s || !(s->res = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id))) {
		free(s);
		wl_client_post_no_memory(c);
		return;
	}
	wl_list_insert(&surfaces, &s->link);
	wl_list_init(&s->pending);
	wl_list_init(&s->frames);
	s->next_gone.notify = next_gone;
	wl_list_init(&s->next_gone.link);
	wl_resource_set_implementation(s->res, &surface_impl, s, surface_gone);
}

static const struct wl_region_interface region_impl = { .destroy = destroy, .add = ignore_rect, .subtract = ignore_rect };

static void create_region(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *n = wl_resource_create(c, &wl_region_interface, wl_resource_get_version(r), id);
	if (n) wl_resource_set_implementation(n, &region_impl, NULL, NULL); else wl_client_post_no_memory(c);
}

static const struct wl_compositor_interface compositor_impl = { .create_surface = create_surface, .create_region = create_region };

/* ---- xdg_shell ---- */

static void top_parent(struct wl_client *c, struct wl_resource *r, struct wl_resource *p) { (void)c; (void)r; (void)p; }
static void top_text(struct wl_client *c, struct wl_resource *r, const char *t) { (void)c; (void)r; (void)t; }
static void top_menu(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, int32_t x, int32_t y) { (void)c; (void)r; (void)seat; (void)serial; (void)x; (void)y; }
static void top_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial) { (void)c; (void)r; (void)seat; (void)serial; }
static void top_resize(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, uint32_t edges) { (void)c; (void)r; (void)seat; (void)serial; (void)edges; }
static void top_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) { (void)c; (void)r; (void)w; (void)h; }
/* Always full screen; the protocol wants an answer to each request. */
static void top_again(struct wl_client *c, struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c;
	if (s && s->configured) configure(s);
}
static void top_full(struct wl_client *c, struct wl_resource *r, struct wl_resource *output) { (void)output; top_again(c, r); }
static void top_ignore(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }

static const struct xdg_toplevel_interface top_impl = {
	.destroy = destroy, .set_parent = top_parent, .set_title = top_text, .set_app_id = top_text,
	.show_window_menu = top_menu, .move = top_move, .resize = top_resize, .set_max_size = top_size,
	.set_min_size = top_size, .set_maximized = top_again, .unset_maximized = top_again,
	.set_fullscreen = top_full, .unset_fullscreen = top_again, .set_minimized = top_ignore,
};

static void top_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	if (!s) return;
	s->top = NULL;
	s->configured = false;
	if (s == game) { give_back(); game = NULL; }
}

static void get_toplevel(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct surface *s = wl_resource_get_user_data(r);
	struct wl_resource *n = wl_resource_create(c, &xdg_toplevel_interface, wl_resource_get_version(r), id);
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &top_impl, s, top_gone);
	if (s) s->top = n;
}

static void get_popup(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *parent, struct wl_resource *pos)
{
	(void)c; (void)id; (void)parent; (void)pos;
	wl_resource_post_error(r, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "no popups here");
}
static void ack(struct wl_client *c, struct wl_resource *r, uint32_t serial) { (void)c; (void)r; (void)serial; }
static const struct xdg_surface_interface xdg_surface_impl = { destroy, get_toplevel, get_popup, ignore_rect, ack };

static void xdg_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	if (s) s->xdg = NULL;
}

static void get_xdg_surface(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface)
{
	struct surface *s = wl_resource_get_user_data(surface);
	struct wl_resource *n = wl_resource_create(c, &xdg_surface_interface, wl_resource_get_version(r), id);
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &xdg_surface_impl, s, xdg_gone);
	s->xdg = n;
}

static void pos_two(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b) { (void)c; (void)r; (void)a; (void)b; }
static void pos_one(struct wl_client *c, struct wl_resource *r, uint32_t a) { (void)c; (void)r; (void)a; }
static const struct xdg_positioner_interface positioner_impl = {
	.destroy = destroy, .set_size = pos_two, .set_anchor_rect = ignore_rect, .set_anchor = pos_one,
	.set_gravity = pos_one, .set_constraint_adjustment = pos_one, .set_offset = pos_two,
	.set_reactive = top_ignore, .set_parent_size = pos_two, .set_parent_configure = pos_one,
};
static void create_positioner(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *n = wl_resource_create(c, &xdg_positioner_interface, wl_resource_get_version(r), id);
	if (n) wl_resource_set_implementation(n, &positioner_impl, NULL, NULL); else wl_client_post_no_memory(c);
}
static const struct xdg_wm_base_interface wm_impl = { destroy, create_positioner, get_xdg_surface, ack };

/* ---- linux-dmabuf ---- */

static const uint32_t formats[] = { DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888 };
static int table_fd = -1;
static dev_t gpu;

static void buffer_gone(struct wl_resource *r)
{
	struct buf *b = wl_resource_get_user_data(r);
	b->res = NULL;
	buf_free(b);
}
static const struct wl_buffer_interface buffer_impl = { destroy };

static struct wl_resource *import(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t w, int32_t h, uint32_t format)
{
	struct params *p = wl_resource_get_user_data(r);
	struct buf *b = calloc(1, sizeof *b);
	uint32_t handle = 0;
	if (p->used) { wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "used"); free(b); return NULL; }
	p->used = true;
	if (!b || p->fd < 0 || p->plane || (p->modifier != DRM_FORMAT_MOD_LINEAR && p->modifier != DRM_FORMAT_MOD_INVALID) ||
	    drmPrimeFDToHandle(card, p->fd, &handle)) {
		SAY("buffer refused: %dx%d format %.4s modifier %llx: %s", w, h, (char *)&format, (unsigned long long)p->modifier, strerror(errno));
		free(b);
		return NULL;
	}
	/* Opaque: nothing is below the game. */
	uint32_t handles[4] = { handle }, strides[4] = { p->stride }, offsets[4] = { p->offset };
	int rc = drmModeAddFB2(card, w, h, DRM_FORMAT_XRGB8888, handles, strides, offsets, &b->fb, 0);
	drmCloseBufferHandle(card, handle); /* the framebuffer keeps the memory */
	if (rc || !(b->res = wl_resource_create(c, &wl_buffer_interface, 1, id))) {
		SAY("framebuffer %dx%d stride %u: %s", w, h, p->stride, strerror(errno));
		if (!rc) drmModeRmFB(card, b->fb);
		free(b);
		return NULL;
	}
	b->fd = p->fd;
	p->fd = -1;
	b->width = w;
	b->height = h;
	wl_resource_set_implementation(b->res, &buffer_impl, b, buffer_gone);
	SAY("buffer %dx%d %.4s stride %u", w, h, (char *)&format, p->stride);
	return b->res;
}

static void params_add(struct wl_client *c, struct wl_resource *r, int32_t fd, uint32_t n, uint32_t offset, uint32_t stride, uint32_t hi, uint32_t lo)
{
	struct params *p = wl_resource_get_user_data(r);
	(void)c;
	if (p->fd >= 0) { close(fd); p->plane = 1; return; } /* one plane only */
	*p = (struct params){ .fd = fd, .plane = (int)n, .offset = offset, .stride = stride, .modifier = (uint64_t)hi << 32 | lo };
}
static void params_create(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h, uint32_t format, uint32_t flags)
{
	struct wl_resource *b = import(c, r, 0, w, h, format);
	(void)flags;
	if (b) zwp_linux_buffer_params_v1_send_created(r, b); else zwp_linux_buffer_params_v1_send_failed(r);
}
static void params_immed(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t w, int32_t h, uint32_t format, uint32_t flags)
{
	(void)flags;
	if (!import(c, r, id, w, h, format)) wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER, "import failed");
}
static const struct zwp_linux_buffer_params_v1_interface params_impl = { .destroy = destroy, .add = params_add, .create = params_create, .create_immed = params_immed };

static void params_gone(struct wl_resource *r)
{
	struct params *p = wl_resource_get_user_data(r);
	if (p->fd >= 0) close(p->fd);
	free(p);
}

static void create_params(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct params *p = calloc(1, sizeof *p);
	struct wl_resource *n = p ? wl_resource_create(c, &zwp_linux_buffer_params_v1_interface, wl_resource_get_version(r), id) : NULL;
	if (!n) { free(p); wl_client_post_no_memory(c); return; }
	p->fd = -1;
	wl_resource_set_implementation(n, &params_impl, p, params_gone);
}

static const struct zwp_linux_dmabuf_feedback_v1_interface feedback_impl = { destroy };

struct entry { uint32_t format, pad; uint64_t modifier; };

static void feedback(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *f = wl_resource_create(c, &zwp_linux_dmabuf_feedback_v1_interface, wl_resource_get_version(r), id);
	struct wl_array dev = { .size = sizeof gpu, .data = &gpu };
	uint16_t index[] = { 0, 1 };
	struct wl_array idx = { .size = sizeof index, .data = index };
	if (!f) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(f, &feedback_impl, NULL, NULL);
	zwp_linux_dmabuf_feedback_v1_send_format_table(f, table_fd, 2 * sizeof(struct entry));
	zwp_linux_dmabuf_feedback_v1_send_main_device(f, &dev);
	zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(f, &dev);
	zwp_linux_dmabuf_feedback_v1_send_tranche_flags(f, 0);
	zwp_linux_dmabuf_feedback_v1_send_tranche_formats(f, &idx);
	zwp_linux_dmabuf_feedback_v1_send_tranche_done(f);
	zwp_linux_dmabuf_feedback_v1_send_done(f);
}
static void surface_feedback(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *s) { (void)s; feedback(c, r, id); }
static const struct zwp_linux_dmabuf_v1_interface dmabuf_impl = { destroy, create_params, feedback, surface_feedback };

/* ---- seat and output: there, with nothing to say (input comes from inputd) ---- */

static void seat_get(struct wl_client *c, struct wl_resource *r, uint32_t id) { (void)c; (void)id; wl_resource_post_error(r, WL_SEAT_ERROR_MISSING_CAPABILITY, "no such device"); }
static const struct wl_seat_interface seat_impl = { seat_get, seat_get, seat_get, destroy };
static const struct wl_output_interface output_impl = { destroy };

static void bind_seat(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, (int)v, id);
	(void)d;
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &seat_impl, NULL, NULL);
	wl_seat_send_capabilities(r, 0);
	if (v >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(r, "seat0");
}

static void bind_output(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_output_interface, (int)v, id);
	(void)d;
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &output_impl, NULL, NULL);
	wl_output_send_geometry(r, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "nuubOS", "screen", WL_OUTPUT_TRANSFORM_NORMAL);
	wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, width, height, refresh_mhz);
	if (v >= WL_OUTPUT_SCALE_SINCE_VERSION) wl_output_send_scale(r, 1);
	if (v >= WL_OUTPUT_DONE_SINCE_VERSION) wl_output_send_done(r);
}

static void bind_plain(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	static const struct { const struct wl_interface *i; const void *impl; } all[] = {
		{ &wl_compositor_interface, &compositor_impl }, { &xdg_wm_base_interface, &wm_impl }, { &zwp_linux_dmabuf_v1_interface, &dmabuf_impl },
	};
	int n = (int)(intptr_t)d;
	struct wl_resource *r = wl_resource_create(c, all[n].i, (int)v, id);
	if (r) wl_resource_set_implementation(r, all[n].impl, NULL, NULL); else wl_client_post_no_memory(c);
}

static void *run(void *arg)
{
	struct entry table[2] = { { formats[0], 0, DRM_FORMAT_MOD_LINEAR }, { formats[1], 0, DRM_FORMAT_MOD_LINEAR } };
	struct stat s;
	(void)arg;
	pthread_setname_np(pthread_self(), "game screen");
	screen_mode(&width, &height, &refresh_mhz);
	if (stat("/dev/dri/renderD128", &s)) { SAY("no GPU"); return NULL; }
	gpu = s.st_rdev;
	table_fd = memfd_create("formats", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (table_fd < 0 || write(table_fd, table, sizeof table) != sizeof table) return NULL;
	fcntl(table_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
	display = wl_display_create();
	loop = wl_display_get_event_loop(display);
	wl_event_loop_add_fd(loop, screen_event(SCREEN_GAME), WL_EVENT_READABLE, on_shown, NULL);
	idle = wl_event_loop_add_timer(loop, on_idle, NULL);
	wl_list_init(&surfaces);
	period = 1000000000LL / refresh_mhz;
	clock_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wl_event_loop_add_fd(loop, clock_fd, WL_EVENT_READABLE, on_clock, NULL);
	hold_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wl_event_loop_add_fd(loop, hold_fd, WL_EVENT_READABLE, on_hold, NULL);
	drop = wl_event_loop_add_timer(loop, on_drop, NULL);
	wl_display_init_shm(display);
	wl_global_create(display, &wl_compositor_interface, 4, (void *)0, bind_plain);
	wl_global_create(display, &xdg_wm_base_interface, 3, (void *)1, bind_plain);
	wl_global_create(display, &zwp_linux_dmabuf_v1_interface, 4, (void *)2, bind_plain);
	wl_global_create(display, &wl_output_interface, 3, NULL, bind_output);
	wl_global_create(display, &wl_seat_interface, 5, NULL, bind_seat);
	/* An absolute path: the environment is not touched beside other threads. */
	mkdir(RUNTIME, 0700);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = RUNTIME "/" SOCKET_NAME };
	unlink(a.sun_path);
	if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) || chmod(a.sun_path, 0700) || listen(fd, 8) || wl_display_add_socket_fd(display, fd)) {
		SAY("socket: %s", strerror(errno));
		return NULL;
	}
	SAY("ready");
	wl_display_run(display);
	return NULL;
}

int gamewl_start(int fd)
{
	pthread_t t;
	card = fd;
	if (pthread_create(&t, NULL, run, NULL)) return -1;
	pthread_detach(t);
	return 0;
}
