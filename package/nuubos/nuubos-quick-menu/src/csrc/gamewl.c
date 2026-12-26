/* The game half of the small compositor (minimal stack prototype): a Wayland
 * server, a thread of nuubUI, for ONE full-screen client whose GPU buffers go
 * straight on the primary plane (screen.c), never composed. A video in a
 * subsurface (Moonlight's NV12) goes there the same way, placed and scaled by
 * the display. Windows drawn by the CPU (the terminal, X11 ports without GPU)
 * are the exception: copied into a buffer of ours, subsurfaces included.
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
 * its timing would show as 1 + 3. Only one that goes at its own pace: a client
 * that waits for our callback (RetroArch) draws as often as we let it, and held
 * back once it would look like a 30 fps game for ever. A picture that comes while the one before
 * still waits is queued, not swapped in: nothing the game drew is lost.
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
#include "gamecopy.h"
#include "gameclip.h"
#include "gamecurve.h"
#include "gameinput.h"
#include "gametext.h"
#include "gameturn.h"
#include "linux-dmabuf-v1.h"
#include "viewporter.h"
#include "xdg-shell.h"

#ifndef RUNTIME	/* the tests have their own */
#define RUNTIME "/run/nuubos/wayland-runtime"
#define GPU "/dev/dri/renderD128"
#endif
#define SOCKET_NAME "wayland-0"
#define MARGIN "/run/nuubos/gamewl-margin"	/* us, to compare */
#define CADENCE "/run/nuubos/gamewl-cadence"	/* 0: off */
#define MARK RUNTIME "/late-frames"	/* emud: frames start late here already */
#define SAY(...) do { fprintf(stderr, "gamewl: " __VA_ARGS__); fputc('\n', stderr); } while (0)

struct buf { /* a client's dma-buf on our DRM file */
	struct wl_resource *res; /* NULL once the client destroyed it */
	uint32_t fb;
	int width, height;
	int fd; /* the dma-buf, for its fences */
	int64_t start, commit, ready; /* its callback (0: unknown), its commit, the end of its GPU work (0: not yet) */
	bool busy; /* on screen, on its way there, or waiting */
	int x, y, w, h; /* where on screen; w 0: in the middle, as it is */
	bool keep; /* ours (OWN): not freed when nobody uses it */
	bool pinned, late; /* being read for screen casting; released meanwhile */
	uint32_t format;
	int fd2; /* a video's second plane */
	uint32_t offsets[2], strides[2];
	unsigned tex; /* gameturn.c */
	uint32_t handle, stride;
	uint8_t *map;
	size_t size;
};

struct surface {
	struct wl_list link;
	struct wl_resource *res, *xdg, *top;
	struct wl_resource *next; /* attached, not committed */
	struct wl_listener next_gone;
	bool attached, configured;
	struct wl_list pending, frames; /* frame callbacks: before, after commit */
	int64_t asked; /* when it asked for the last one */
	int own_pace; /* 0..OWN_PACE_MAX: how sure that it does not wait for them */
	struct surface *parent; /* a subsurface's */
	struct wl_resource *sub, *view;
	struct wl_list subs, sub_link; /* bottom to top, all above the parent */
	int x, y, w, h; /* in the parent; the size wanted, 0: the buffer's */
	struct wl_resource *shm; /* drawn by the CPU: read until the next one */
	struct wl_listener shm_gone;
	bool shm_window; /* its picture is the CPU's */
	bool native; /* its size is the TV's own, not the pictures' */
	bool dirty; /* a window whose picture must be drawn again */
};

struct params { int fd[4]; uint32_t offset[4], stride[4]; uint64_t modifier; bool used, bad; };

static struct wl_display *display;
static struct wl_event_loop *loop;
static int card = -1;
static int width, height, refresh_mhz;
static struct buf *shown, *flying, *waiting;
static struct wl_list surfaces, outputs;
static struct surface *game;
static struct wl_event_source *idle, *drop, *ready_source;
static int clock_fd = -1;	/* when the next callback goes out */
static struct buf *drawing;	/* the last committed, its GPU work watched */
static struct buf *later;	/* came while a picture of a 30 fps client still waited: shown after it */
static struct buf *held;	/* off screen, given back with the next callback */
static int64_t margin = 2000, period, vblank, called, ready_at, cost;
#define OWN 3
static struct buf *own[OWN];	/* what the CPU draws goes in these */
#define TURNED 5	/* shown, flying, waiting, later and one to turn into */
static struct buf *turned[TURNED];	/* what the GPU turns for a panel on its side */
static struct buf *old[4];	/* on screen until nuubUI's own picture is */
static struct { int64_t since, prev, lat, worst; int frames, missed, stay[4]; } st;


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
	if (!b || b->res || b->busy || b->keep) return;
	turn_forget(&b->tex);
	/* RMFB of a framebuffer on screen would turn the plane off. */
	drmModeRmFB(card, b->fb);
	if (b->fd >= 0) close(b->fd);
	if (b->fd2 >= 0) close(b->fd2);
	if (b->map) {
		munmap(b->map, b->size);
		drmModeDestroyDumbBuffer(card, b->handle);
	}
	free(b);
}

static void buf_release(struct buf *b)
{
	if (!b) return;
	if (b->pinned) { b->late = true; return; }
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
	/* The next one is here already (this one was late, the GPU was at it):
	 * go now. Pushed on by a refresh each time, one had to be dropped at the
	 * end and the one before it stayed four refreshes. */
	if (later) { beat.holding = false; beat.calm = 0; return false; }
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
	if (ioctl(b->fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &e)) { /* no fence: its CPU part alone */
		if (b->start && b->commit - b->start < 3 * period) learn(b->commit - b->start, 0);
		return;
	}
	drawing = b;
	ready_source = wl_event_loop_add_fd(loop, e.fd, WL_EVENT_READABLE, on_ready, NULL);
}

static void flip(void);
static void draw(struct surface *root);

/* The two files to compare with, read again every 2 s. */
static void compare(void)
{
	long us, on;
	FILE *f = fopen(MARGIN, "r");
	margin = f && fscanf(f, "%ld", &us) == 1 ? us : 2000;
	if (f) fclose(f);
	f = fopen(CADENCE, "r");
	beat.off = f && fscanf(f, "%ld", &on) == 1 && !on;
	if (f) fclose(f);
}

static int on_hold(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) == sizeof n) flip();
	return 0;
}

static void send_output(struct wl_resource *r);
static void follow(void);

static int on_shown(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	int64_t t = now_us();
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) < 0) return 0;
	follow();
	if (!flying || screen_busy()) return 0;
	struct buf *prev = shown;
	shown = flying;
	flying = NULL;
	buf_release(held);
	held = NULL;
	if (prev != shown) { if (heavy() || waiting) buf_release(prev); else held = prev; }
	st.frames++;
	st.lat += t - shown->commit;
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
	if (game && game->dirty) draw(game);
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
	waiting = later;
	later = NULL;
	flying = b;
	screen_show_at(SCREEN_GAME, b->fb, b->format, b->width, b->height, b->x, b->y, b->w, b->h);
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

static void drop_all(struct buf **set, int n)
{
	for (int i = 0; i < n; i++) {
		if (!set[i]) continue;
		set[i]->keep = false;
		buf_free(set[i]); /* the others go when they leave the screen */
		set[i] = NULL;
	}
}

static void drop_own(void) { drop_all(own, OWN); drop_all(turned, TURNED); }

/* gamecopy.c reads this picture: its client must not draw in it yet. */
static struct buf *pinned;
void game_pin(uint32_t fb)
{
	struct buf *all[] = { shown, flying, held, old[0], old[1], old[2], old[3] };
	for (int i = 0; i < 7 && !pinned; i++) if (all[i] && all[i]->fb == fb) pinned = all[i];
	if (pinned) pinned->pinned = true;
}

void game_unpin(void)
{
	struct buf *b = pinned;
	pinned = NULL;
	if (!b) return;
	b->pinned = false;
	if (b->late) { b->late = false; buf_release(b); }
}

static void give_back(void)
{
	drop_own();
	buf_release(held);
	held = NULL;
	if (waiting) buf_release(waiting);
	if (later) buf_release(later);
	later = NULL;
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

static struct surface *root_of(struct surface *s)
{
	for (int i = 0; s->parent && i < 16; i++) s = s->parent;
	return s;
}

static void set_game(struct surface *s)
{
	struct wl_resource *window = s ? root_of(s)->res : NULL;
	game = s;
	input_focus(window);
	text_focus(window);
}

/* ---- windows drawn by the CPU ---- */

static void drop_shm(struct surface *s)
{
	struct wl_resource *b = s->shm;
	if (!b) return;
	s->shm = NULL;
	wl_list_remove(&s->shm_gone.link);
	wl_list_init(&s->shm_gone.link);
	wl_buffer_send_release(b);
}

static void shm_gone(struct wl_listener *l, void *data)
{
	struct surface *s = wl_container_of(l, s, shm_gone);
	(void)data;
	s->shm = NULL;
	wl_list_remove(&l->link);
	wl_list_init(&l->link);
}

static void hold_shm(struct surface *s, struct wl_resource *b)
{
	if (s->shm == b) return;
	s->shm = b;
	wl_resource_add_destroy_listener(b, &s->shm_gone);
}

/* Upright size of what the CPU draws: the screen's, or the window's when that is
 * larger (Steam Link's pages do not fit 720 pixels: 868), for the display to
 * scale down whole (screen_place). */
static int page_w, page_h;

static struct buf *own_buf(void)
{
	int w = screen_turn() & 1 ? page_h : page_w, h = screen_turn() & 1 ? page_w : page_h;
	for (int i = 0; i < OWN; i++) {
		if (own[i] && own[i]->busy) continue;
		if (own[i] && own[i]->width == w && own[i]->height == h) return own[i];
		if (own[i]) { own[i]->keep = false; buf_free(own[i]); own[i] = NULL; }
		struct buf *b = calloc(1, sizeof *b);
		uint64_t at, size;
		if (!b) return NULL;
		*b = (struct buf){ .fd = -1, .fd2 = -1, .format = DRM_FORMAT_XRGB8888, .width = w, .height = h, .keep = true };
		if (drmModeCreateDumbBuffer(card, (uint32_t)w, (uint32_t)h, 32, 0, &b->handle, &b->stride, &size)) { free(b); return NULL; }
		b->size = size;
		uint32_t handles[4] = { b->handle }, strides[4] = { b->stride }, offsets[4] = { 0 };
		if (drmModeMapDumbBuffer(card, b->handle, &at) ||
		    (b->map = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, card, (off_t)at)) == MAP_FAILED ||
		    drmModeAddFB2(card, (uint32_t)w, (uint32_t)h, DRM_FORMAT_XRGB8888, handles, strides, offsets, &b->fb, 0)) {
			SAY("no buffer to draw in: %s", strerror(errno));
			if (b->map && b->map != MAP_FAILED) munmap(b->map, b->size);
			drmModeDestroyDumbBuffer(card, b->handle);
			free(b);
			return NULL;
		}
		return own[i] = b;
	}
	return NULL;
}

static void size_of(struct surface *s, struct wl_shm_buffer *b, int *w, int *h)
{
	*w = s->w ? s->w : wl_shm_buffer_get_width(b);
	*h = s->h ? s->h : wl_shm_buffer_get_height(b);
}

/* Row y of the page: this surface at (ox, oy), then the ones above it. */
static void draw_row(struct surface *s, int ox, int oy, int y, uint32_t *line)
{
	struct surface *c;
	struct wl_shm_buffer *b = s->shm ? wl_shm_buffer_get(s->shm) : NULL;
	int w, h;
	if (b) size_of(s, b, &w, &h);
	if (b && y >= oy && y < oy + h) {
		int bw = wl_shm_buffer_get_width(b), bh = wl_shm_buffer_get_height(b);
		int x0 = ox < 0 ? 0 : ox, x1 = ox + w > page_w ? page_w : ox + w;
		bool blend = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_ARGB8888;
		/* A client that has cut its file short must not take nuubUI down:
		 * libwayland turns the fault into that client's error. One pool at
		 * a time, so not around the whole picture. */
		wl_shm_buffer_begin_access(b);
		const uint32_t *src = (const uint32_t *)((const uint8_t *)wl_shm_buffer_get_data(b) + (ptrdiff_t)((int64_t)(y - oy) * bh / h) * wl_shm_buffer_get_stride(b));
		if (!blend && w == bw) { if (x1 > x0) memcpy(line + x0, src + (x0 - ox), (size_t)(x1 - x0) * 4); }
		else for (int x = x0; x < x1; x++) {
			uint32_t p = src[w == bw ? x - ox : (int)((int64_t)(x - ox) * bw / w)], a = blend ? p >> 24 : 255, d = line[x];
			if (a == 255) { line[x] = p; continue; }
			if (!p) continue;
			/* Premultiplied: p + d * (1 - a), two channels at a time. */
			uint32_t rb = (d & 0xff00ff) * (255 - a), g = (d >> 8 & 0xff) * (255 - a);
			rb = (rb + 0x800080 + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
			g = (g + 0x80 + (g >> 8)) & 0xff00;
			line[x] = p + rb + g;
		}
		wl_shm_buffer_end_access(b);
	}
	wl_list_for_each(c, &s->subs, sub_link) draw_row(c, ox + c->x, oy + c->y, y, line);
}

static void draw(struct surface *root)
{
	struct wl_shm_buffer *b = root->shm ? wl_shm_buffer_get(root->shm) : NULL;
	int ox = 0, oy = 0, w, h;
	root->dirty = true;
	/* on_shown comes back, for the window that has the screen: this one from now
	 * on. Taken only once drawn, a window with one picture that came while the
	 * last one's was on its way was never shown (2026-12-26). */
	if (b && game != root) set_game(root);
	/* A slow client's next one is drawn meanwhile. */
	if (!b || waiting || (flying && !heavy())) return;
	size_of(root, b, &w, &h);
	bool big = (w > width || h > height) && w <= 2 * width && h <= 2 * height;
	int pw = big ? w : width, ph = big ? h : height;
	if (pw != page_w || ph != page_h) {
		page_w = pw; page_h = ph;
		input_size(page_w, page_h);
	}
	struct buf *o = own_buf();
	int turn = screen_turn();
	uint32_t *line = o ? malloc((size_t)page_w * 4) : NULL;
	if (!line) return;
	root->dirty = false;
	ox = (page_w - w) / 2;
	oy = (page_h - h) / 2;
	/* In normal memory first: the screen's is slow to read back. */
	for (int y = 0; y < page_h; y++) {
		memset(line, 0, (size_t)page_w * 4);
		draw_row(root, ox, oy, y, line);
		if (!turn) { memcpy(o->map + (size_t)y * o->stride, line, (size_t)page_w * 4); continue; }
		int px, py, dx, dy;
		screen_turned(turn, page_w, page_h, 0, y, &px, &py);
		screen_turned(turn, page_w, page_h, 1, y, &dx, &dy);
		ptrdiff_t step = (dy - py) * (ptrdiff_t)(o->stride / 4) + dx - px;
		uint32_t *to = (uint32_t *)(o->map + (size_t)py * o->stride) + px;
		for (int x = 0; x < page_w; x++) to[x * step] = line[x];
	}
	free(line);
	o->busy = true;
	o->commit = o->ready = now_us();
	/* What it cost, our copy included: the next callback leaves room for it
	 * (without, every CPU window ran at half the screen's rate). */
	if (called && o->commit - called < 3 * period) learn(o->commit - called, 0);
	called = 0;
	waiting = o;
	flip();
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
	s->asked = now_us();
}

static const struct wl_buffer_interface buffer_impl;

static void configure(struct surface *s)
{
	struct wl_array states;
	uint32_t *v;
	wl_array_init(&states);
	if ((v = wl_array_add(&states, sizeof *v))) *v = XDG_TOPLEVEL_STATE_FULLSCREEN;
	if ((v = wl_array_add(&states, sizeof *v))) *v = XDG_TOPLEVEL_STATE_ACTIVATED;
	int w = width, h = height;
	if (s->native) screen_native(&w, &h);
	xdg_toplevel_send_configure(s->top, w, h, &states);
	wl_array_release(&states);
	xdg_surface_send_configure(s->xdg, wl_display_next_serial(display));
}

/* Another display (a TV plugged in or out): the client is told, as by any
 * compositor, and draws at the new size when it is ready. */
static void follow(void)
{
	struct wl_resource *r;
	struct surface *s;
	int w, h, mhz;
	screen_mode(&w, &h, &mhz);
	if (w == width && h == height && mhz == refresh_mhz) return;
	width = w; height = h; refresh_mhz = mhz;
	period = 1000000000LL / refresh_mhz;
	vblank = 0;
	SAY("the screen is %dx%d", width, height);
	drop_own();
	page_w = page_h = 0;
	input_size(width, height);
	wl_resource_for_each(r, &outputs) {
		send_output(r);
		if (wl_resource_get_version(r) >= WL_OUTPUT_DONE_SINCE_VERSION) wl_output_send_done(r);
	}
	wl_list_for_each(s, &surfaces, link) if (s->top && s->configured) configure(s);
	if (game && game->shm) draw(game);
}

/* One of ours for the GPU to draw a turned picture in. */
static struct buf *turned_buf(void)
{
	for (int i = 0; i < TURNED; i++) {
		if (turned[i]) { if (!turned[i]->busy) return turned[i]; continue; }
		struct buf *b = calloc(1, sizeof *b);
		uint32_t handles[4] = { 0 }, strides[4] = { 0 }, offsets[4] = { 0 };
		bool side = screen_turn() & 1;
		if (!b) return NULL;
		*b = (struct buf){ .fd = -1, .fd2 = -1, .format = DRM_FORMAT_XRGB8888, .width = side ? height : width, .height = side ? width : height, .keep = true };
		if (!turn_target(b->width, b->height, &b->fd, &strides[0], &b->tex) || drmPrimeFDToHandle(card, b->fd, &handles[0])) { if (b->fd >= 0) close(b->fd); free(b); return NULL; }
		int rc = drmModeAddFB2(card, (uint32_t)b->width, (uint32_t)b->height, DRM_FORMAT_XRGB8888, handles, strides, offsets, &b->fb, 0);
		drmCloseBufferHandle(card, handles[0]);
		if (rc) { turn_forget(&b->tex); close(b->fd); free(b); return NULL; }
		return turned[i] = b;
	}
	return NULL;
}

/* Does this client wait for our callback to draw the next picture? Then it
 * asks for it together with the picture (Mesa's swap, RetroArch). SDL3 asks
 * again as soon as it got the last one, long before its picture, and waits for
 * none (PPSSPP 2.0.2: its cadence was off, 2026-12-26). A few pictures decide:
 * one that happens to come just after must not. */
#define OWN_PACE_MAX 8
static bool waits_for_us(struct surface *s)
{
	bool with_it = !wl_list_empty(&s->pending) && now_us() - s->asked < 3000;
	if (!s->attached) return s->own_pace < OWN_PACE_MAX / 2;
	s->own_pace += with_it ? -1 : 1;
	if (s->own_pace < 0) s->own_pace = 0;
	if (s->own_pace > OWN_PACE_MAX) s->own_pace = OWN_PACE_MAX;
	return s->own_pace < OWN_PACE_MAX / 2;
}

static void surface_commit(struct wl_client *c, struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	bool asks = waits_for_us(s);
	(void)c;
	wl_list_insert_list(s->frames.prev, &s->pending);
	wl_list_init(&s->pending);
	if (s->top && !s->configured) {
		/* The scale first, the size after: mpv divides the size by it and
		 * at 1 learns it only from this event (else a window of 0x0). */
		if (wl_resource_get_version(r) >= WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION) wl_surface_send_preferred_buffer_scale(r, 1);
		s->configured = true;
		configure(s);
	}
	if (!s->attached) {
		if (s != game || (!flying && !waiting)) wl_event_source_timer_update(idle, 16);
		return;
	}
	s->attached = false;
	wl_list_remove(&s->next_gone.link);
	wl_list_init(&s->next_gone.link);
	struct wl_resource *next = s->next;
	s->next = NULL;
	struct surface *root = root_of(s);
	bool ours = next && wl_resource_instance_of(next, &wl_buffer_interface, &buffer_impl);
	if (next != s->shm) drop_shm(s);
	if (!next) {
		if (s == game) { give_back(); set_game(NULL); }
		else if (root == game) draw(root);
		return;
	}
	if (!root->top) { /* a cursor, or not a window yet */
		if (ours || !s->parent) wl_buffer_send_release(next); else hold_shm(s, next);
		wl_event_source_timer_update(idle, 16);
		return;
	}
	if (!ours) {
		if (!wl_shm_buffer_get(next)) { wl_buffer_send_release(next); return; }
		hold_shm(s, next);
		/* The black window behind a video is not drawn: nor is what lies
		 * over a picture of the GPU. */
		if (!game || game == s || root_of(game) != root || root->shm_window) { root->shm_window = root->shm != NULL; draw(root); }
		if (s != game) wl_event_source_timer_update(idle, 16);
		return;
	}
	root->shm_window = false;
	if (game != s) set_game(s); /* the last one that draws */
	struct buf *b = wl_resource_get_user_data(next);
	b->x = b->y = b->w = b->h = 0;
	if (s->parent || s->w) {
		b->w = s->w ? s->w : b->width;
		b->h = s->h ? s->h : b->height;
		for (struct surface *p = s; p->parent; p = p->parent) { b->x += p->x; b->y += p->y; }
	}
	int nw, nh;
	screen_native(&nw, &nh);
	if (root->native && nw != width) {
		/* From its pixels to the screen's. */
		if (!b->w) { b->w = b->width; b->h = b->height; b->x = (nw - b->w) / 2; b->y = (nh - b->h) / 2; }
		int x1 = (b->x + b->w) * width / nw, y1 = (b->y + b->h) * height / nh;
		b->x = b->x * width / nw; b->y = b->y * height / nh;
		b->w = x1 - b->x; b->h = y1 - b->y;
	}
	if (asks) { beat.two = false; beat.n = 0; }
	int turn = screen_turn();
	if (turn) {
		if (waiting && (!beat.two || beat.off)) { buf_release(waiting); waiting = NULL; }
		struct buf *o = turned_buf();
		bool done = o && turn_picture(&(struct turn_job){ .from = { b->fd, b->fd2 }, .format = b->format, .width = b->width, .height = b->height,
			.offset = { b->offsets[0], b->offsets[1] }, .stride = { b->strides[0], b->strides[1] }, .tex = &b->tex,
			.x = b->x, .y = b->y, .w = b->w, .h = b->h, .W = width, .H = height, .turn = turn, .to = &o->tex });
		/* The GPU's own fences keep the client off it until it is read. */
		buf_release(b);
		if (!done) { wl_event_source_timer_update(idle, 16); return; }
		b = o;
	}
	bool queue = waiting && waiting != b && beat.two && !beat.off;
	if (queue && later && later != b) { buf_release(waiting); waiting = later; }
	if (!queue) {
		if (waiting && waiting != b) buf_release(waiting);
		if (later && later != b) buf_release(later);
		later = NULL;
	}
	b->busy = true;
	b->commit = now_us();
	b->start = called;
	b->ready = 0;
	if (!asks) beat_commit(b->commit);
	called = 0;
	if (queue) later = b; else waiting = b;
	watch(b);
	flip();
}

static void ignore_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) { (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void ignore_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) { (void)c; (void)r; (void)region; }
static void ignore_int(struct wl_client *c, struct wl_resource *r, int32_t v) { (void)c; (void)r; (void)v; }

static void ignore_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) { (void)c; (void)r; (void)x; (void)y; }

static const struct wl_surface_interface surface_impl = {
	.destroy = destroy, .attach = surface_attach, .damage = ignore_rect, .frame = surface_frame,
	.set_opaque_region = ignore_region, .set_input_region = ignore_region, .commit = surface_commit,
	.set_buffer_transform = ignore_int, .set_buffer_scale = ignore_int, .damage_buffer = ignore_rect, .offset = ignore_offset,
};

static void surface_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	struct wl_resource *cb, *tmp;
	struct surface *p, *next, *root = root_of(s);
	if (s == game) { give_back(); set_game(NULL); }
	drop_shm(s);
	wl_list_for_each_safe(p, next, &s->subs, sub_link) {
		p->parent = NULL;
		wl_list_remove(&p->sub_link);
		wl_list_init(&p->sub_link);
	}
	wl_list_remove(&s->sub_link);
	if (root != s && root == game) draw(root);
	if (s->sub) wl_resource_set_user_data(s->sub, NULL);
	if (s->view) wl_resource_set_user_data(s->view, NULL);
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
	s->shm_gone.notify = shm_gone;
	wl_list_init(&s->shm_gone.link);
	wl_list_init(&s->subs);
	wl_list_init(&s->sub_link);
	wl_resource_set_implementation(s->res, &surface_impl, s, surface_gone);
}

static const struct wl_region_interface region_impl = { .destroy = destroy, .add = ignore_rect, .subtract = ignore_rect };

static void create_region(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *n = wl_resource_create(c, &wl_region_interface, wl_resource_get_version(r), id);
	if (n) wl_resource_set_implementation(n, &region_impl, NULL, NULL); else wl_client_post_no_memory(c);
}

static const struct wl_compositor_interface compositor_impl = { .create_surface = create_surface, .create_region = create_region };

/* ---- subsurfaces and their size. They act at once, not at the parent's
 * commit: a picture between two of theirs is the worst that can be seen. ---- */

static void window_changed(struct surface *s)
{
	struct surface *root = s ? root_of(s) : NULL;
	if (root && root == game) draw(root);
}

static void sub_place(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c;
	if (!s || (s->x == x && s->y == y)) return;
	s->x = x;
	s->y = y;
	window_changed(s);
}

static void sub_order(struct wl_resource *r, struct wl_resource *other, bool above)
{
	struct surface *s = wl_resource_get_user_data(r), *o = wl_resource_get_user_data(other);
	if (!s || !s->parent || o == s || (o != s->parent && o->parent != s->parent)) return;
	/* Next to the parent: the lowest of the ones above it. */
	struct wl_list *at = o == s->parent ? &s->parent->subs : above ? &o->sub_link : o->sub_link.prev;
	if (at == &s->sub_link) return;
	wl_list_remove(&s->sub_link);
	wl_list_insert(at, &s->sub_link);
	window_changed(s);
}
static void sub_above(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) { (void)c; sub_order(r, o, true); }
static void sub_below(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) { (void)c; sub_order(r, o, false); }
static void sub_mode(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static const struct wl_subsurface_interface sub_impl = { destroy, sub_place, sub_above, sub_below, sub_mode, sub_mode };

static void sub_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r), *root;
	if (!s) return;
	root = root_of(s);
	s->sub = NULL;
	if (s == game) { give_back(); set_game(NULL); }
	s->parent = NULL;
	wl_list_remove(&s->sub_link);
	wl_list_init(&s->sub_link);
	if (root == game) draw(root);
}

static void get_sub(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *parent)
{
	struct surface *s = wl_resource_get_user_data(surface), *p = wl_resource_get_user_data(parent);
	if (s->parent || s->top || root_of(p) == s) { wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "it has a role"); return; }
	struct wl_resource *n = wl_resource_create(c, &wl_subsurface_interface, wl_resource_get_version(r), id);
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &sub_impl, s, sub_gone);
	s->sub = n;
	s->parent = p;
	s->x = s->y = 0;
	wl_list_remove(&s->sub_link);
	wl_list_insert(p->subs.prev, &s->sub_link);
}
static const struct wl_subcompositor_interface subs_impl = { destroy, get_sub };

static void view_source(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y, wl_fixed_t w, wl_fixed_t h) { (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void view_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c;
	if (w == -1 && h == -1) w = h = 0;
	else if (w <= 0 || h <= 0) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_BAD_VALUE, "bad size"); return; }
	if (!s) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_NO_SURFACE, "no surface"); return; }
	s->w = w;
	s->h = h;
}
static const struct wp_viewport_interface view_impl = { destroy, view_source, view_size };

static void view_gone(struct wl_resource *r)
{
	struct surface *s = wl_resource_get_user_data(r);
	if (s) { s->view = NULL; s->w = s->h = 0; }
}

static void get_view(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface)
{
	struct surface *s = wl_resource_get_user_data(surface);
	if (s->view) { wl_resource_post_error(r, WP_VIEWPORTER_ERROR_VIEWPORT_EXISTS, "it has one"); return; }
	struct wl_resource *n = wl_resource_create(c, &wp_viewport_interface, wl_resource_get_version(r), id);
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &view_impl, s, view_gone);
	s->view = n;
}
static const struct wp_viewporter_interface views_impl = { destroy, get_view };

/* ---- xdg_shell ---- */

static void top_parent(struct wl_client *c, struct wl_resource *r, struct wl_resource *p) { (void)c; (void)r; (void)p; }
static void top_text(struct wl_client *c, struct wl_resource *r, const char *t) { (void)c; (void)r; (void)t; }
static void top_app(struct wl_client *c, struct wl_resource *r, const char *t)
{
	struct surface *s = wl_resource_get_user_data(r);
	(void)c;
	/* The video player (nuubos-mediad): all the lines a TV has. */
	if (s) s->native = !strcmp(t, "nuubos-video");
}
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
	.destroy = destroy, .set_parent = top_parent, .set_title = top_text, .set_app_id = top_app,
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
	if (game && root_of(game) == s) { give_back(); set_game(NULL); }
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

static const uint32_t formats[] = { DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_NV12 };
static int nformats = 2; /* NV12 too where the plane reads it */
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
	uint32_t handles[4] = { 0 };
	int planes = format == DRM_FORMAT_NV12 ? 2 : 1, rc = -1;
	bool known = false;
	if (p->used) { wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "used"); free(b); return NULL; }
	p->used = true;
	for (int i = 0; i < nformats; i++) known |= formats[i] == format;
	for (int i = 0; i < 4; i++) if ((p->fd[i] >= 0) != (i < planes)) known = false;
	if (b && known && !p->bad && (p->modifier == DRM_FORMAT_MOD_LINEAR || p->modifier == DRM_FORMAT_MOD_INVALID)) {
		rc = 0;
		for (int i = 0; i < planes && !rc; i++) rc = drmPrimeFDToHandle(card, p->fd[i], &handles[i]);
		/* Opaque: nothing is below the game. */
		if (!rc) rc = drmModeAddFB2(card, (uint32_t)w, (uint32_t)h, planes > 1 ? format : DRM_FORMAT_XRGB8888, handles, p->stride, p->offset, &b->fb, 0);
	}
	if (rc) SAY("buffer refused: %dx%d format %.4s modifier %llx: %s", w, h, (char *)&format, (unsigned long long)p->modifier, strerror(errno));
	/* The framebuffer keeps the memory. Both planes are often one handle. */
	for (int i = 0; i < planes; i++) if (handles[i] && (!i || handles[i] != handles[0])) drmCloseBufferHandle(card, handles[i]);
	if (rc || !(b->res = wl_resource_create(c, &wl_buffer_interface, 1, id))) {
		if (!rc) drmModeRmFB(card, b->fb);
		free(b);
		return NULL;
	}
	b->fd = p->fd[0];
	b->fd2 = planes > 1 ? p->fd[1] : -1;
	p->fd[0] = -1;
	if (planes > 1) p->fd[1] = -1;
	b->format = planes > 1 ? format : DRM_FORMAT_XRGB8888;
	for (int i = 0; i < 2; i++) { b->offsets[i] = p->offset[i]; b->strides[i] = p->stride[i]; }
	b->width = w;
	b->height = h;
	wl_resource_set_implementation(b->res, &buffer_impl, b, buffer_gone);
	SAY("buffer %dx%d %.4s stride %u", w, h, (char *)&format, p->stride[0]);
	return b->res;
}

static void params_add(struct wl_client *c, struct wl_resource *r, int32_t fd, uint32_t n, uint32_t offset, uint32_t stride, uint32_t hi, uint32_t lo)
{
	struct params *p = wl_resource_get_user_data(r);
	(void)c;
	if (n > 3 || p->fd[n] >= 0) { close(fd); p->bad = true; return; }
	p->fd[n] = fd;
	p->offset[n] = offset;
	p->stride[n] = stride;
	p->modifier = (uint64_t)hi << 32 | lo;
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
	for (int i = 0; i < 4; i++) if (p->fd[i] >= 0) close(p->fd[i]);
	free(p);
}

static void create_params(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct params *p = calloc(1, sizeof *p);
	struct wl_resource *n = p ? wl_resource_create(c, &zwp_linux_buffer_params_v1_interface, wl_resource_get_version(r), id) : NULL;
	if (!n) { free(p); wl_client_post_no_memory(c); return; }
	for (int i = 0; i < 4; i++) p->fd[i] = -1;
	wl_resource_set_implementation(n, &params_impl, p, params_gone);
}

static const struct zwp_linux_dmabuf_feedback_v1_interface feedback_impl = { destroy };

struct entry { uint32_t format, pad; uint64_t modifier; };

static void feedback(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *f = wl_resource_create(c, &zwp_linux_dmabuf_feedback_v1_interface, wl_resource_get_version(r), id);
	struct wl_array dev = { .size = sizeof gpu, .data = &gpu };
	uint16_t index[] = { 0, 1, 2 };
	struct wl_array idx = { .size = (size_t)nformats * sizeof *index, .data = index };
	if (!f) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(f, &feedback_impl, NULL, NULL);
	zwp_linux_dmabuf_feedback_v1_send_format_table(f, table_fd, (uint32_t)nformats * sizeof(struct entry));
	zwp_linux_dmabuf_feedback_v1_send_main_device(f, &dev);
	zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(f, &dev);
	zwp_linux_dmabuf_feedback_v1_send_tranche_flags(f, 0);
	zwp_linux_dmabuf_feedback_v1_send_tranche_formats(f, &idx);
	zwp_linux_dmabuf_feedback_v1_send_tranche_done(f);
	zwp_linux_dmabuf_feedback_v1_send_done(f);
}
static void surface_feedback(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *s) { (void)s; feedback(c, r, id); }
static const struct zwp_linux_dmabuf_v1_interface dmabuf_impl = { destroy, create_params, feedback, surface_feedback };

/* ---- the output, the start ---- */

static const struct wl_output_interface output_impl = { destroy };

static void send_output(struct wl_resource *r)
{
	int w, h;
	screen_mm(&w, &h);
	wl_output_send_geometry(r, 0, 0, w, h, WL_OUTPUT_SUBPIXEL_UNKNOWN, "nuubOS", "screen", WL_OUTPUT_TRANSFORM_NORMAL);
	wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, width, height, refresh_mhz);
}

static void bind_output(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_output_interface, (int)v, id);
	(void)d;
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &output_impl, NULL, unlink_resource);
	wl_list_insert(&outputs, wl_resource_get_link(r));
	send_output(r);
	if (v >= WL_OUTPUT_SCALE_SINCE_VERSION) wl_output_send_scale(r, 1);
	if (v >= WL_OUTPUT_DONE_SINCE_VERSION) wl_output_send_done(r);
}

static void bind_plain(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	static const struct { const struct wl_interface *i; const void *impl; } all[] = {
		{ &wl_compositor_interface, &compositor_impl }, { &xdg_wm_base_interface, &wm_impl }, { &zwp_linux_dmabuf_v1_interface, &dmabuf_impl },
		{ &wl_subcompositor_interface, &subs_impl }, { &wp_viewporter_interface, &views_impl },
	};
	int n = (int)(intptr_t)d;
	struct wl_resource *r = wl_resource_create(c, all[n].i, (int)v, id);
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, all[n].impl, NULL, NULL);
	/* Before version 4 the formats come as events (Moonlight binds 3). */
	if (all[n].impl != &dmabuf_impl || v >= 4) return;
	for (int i = 0; i < nformats; i++) {
		zwp_linux_dmabuf_v1_send_format(r, formats[i]);
		if (v == 3) zwp_linux_dmabuf_v1_send_modifier(r, formats[i], DRM_FORMAT_MOD_LINEAR >> 32, DRM_FORMAT_MOD_LINEAR & 0xffffffff);
	}
}

/* linux-dmabuf is offered when a client arrives, not at the start: Home runs
 * from 0.4 s and the GPU's driver is up at 2.0 s, so a look at the start found
 * no GPU, and OpenGL failed in every game until the next restart.
 * No GPU at all (Mini Flip): windows drawn by the CPU, and dma-bufs of a video
 * decoder through version 3, which names no GPU to draw with. */
static void on_client(struct wl_listener *l, void *client)
{
	static struct wl_global *offer;
	static bool draws;
	struct stat s;
	bool now = !stat(GPU, &s);
	(void)l; (void)client;
	/* Asked now: at the start the display is not lit and its planes not known
	 * (Moonlight was refused until 2026-12-26). */
	nformats = screen_takes(DRM_FORMAT_NV12) ? 3 : 2;
	if (offer && now == draws) return;
	if (offer) wl_global_remove(offer);
	draws = now;
	if (draws) gpu = s.st_rdev;
	SAY("GPU: %s", draws ? "yes" : "no");
	offer = wl_global_create(display, &zwp_linux_dmabuf_v1_interface, draws ? 4 : 3, (void *)2, bind_plain);
}

static void *run(void *arg)
{
	struct entry table[3] = { { formats[0], 0, DRM_FORMAT_MOD_LINEAR }, { formats[1], 0, DRM_FORMAT_MOD_LINEAR }, { formats[2], 0, DRM_FORMAT_MOD_LINEAR } };
	static struct wl_listener joined = { .notify = on_client };
	(void)arg;
	pthread_setname_np(pthread_self(), "game screen");
	screen_mode(&width, &height, &refresh_mhz);
	table_fd = memfd_create("formats", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (table_fd < 0 || write(table_fd, table, sizeof table) != sizeof table) return NULL;
	fcntl(table_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
	display = wl_display_create();
	loop = wl_display_get_event_loop(display);
	wl_event_loop_add_fd(loop, screen_event(SCREEN_GAME), WL_EVENT_READABLE, on_shown, NULL);
	idle = wl_event_loop_add_timer(loop, on_idle, NULL);
	wl_list_init(&surfaces);
	wl_list_init(&outputs);
	period = 1000000000LL / refresh_mhz;
	clock_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wl_event_loop_add_fd(loop, clock_fd, WL_EVENT_READABLE, on_clock, NULL);
	hold_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wl_event_loop_add_fd(loop, hold_fd, WL_EVENT_READABLE, on_hold, NULL);
	drop = wl_event_loop_add_timer(loop, on_drop, NULL);
	wl_display_init_shm(display);
	wl_global_create(display, &wl_compositor_interface, 6, (void *)0, bind_plain);
	wl_global_create(display, &xdg_wm_base_interface, 3, (void *)1, bind_plain);
	wl_display_add_client_created_listener(display, &joined);
	wl_global_create(display, &wl_output_interface, 3, NULL, bind_output);
	wl_global_create(display, &wl_subcompositor_interface, 1, (void *)3, bind_plain);
	wl_global_create(display, &wp_viewporter_interface, 1, (void *)4, bind_plain);
	input_start(display, width, height);
	text_start(display);
	clip_start(display);
	curve_start(display);
	copy_start(display);
	/* An absolute path: the environment is not touched beside other threads. */
	mkdir(RUNTIME, 0700);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = RUNTIME "/" SOCKET_NAME };
	unlink(a.sun_path);
	if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) || chmod(a.sun_path, 0700) || listen(fd, 8) || wl_display_add_socket_fd(display, fd)) {
		SAY("socket: %s", strerror(errno));
		return NULL;
	}
	fd = open(MARK, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
	if (fd >= 0) close(fd);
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
