/* The game half of the small compositor (minimal stack prototype): a Wayland
 * server for ONE full-screen client whose GPU buffers go straight on the
 * primary plane, never composed. The Quick Menu's layer stays above it.
 *
 * nuubUI's open DRM file is used (one DRM master). nuubUI lends the screen
 * over /run/nuubos/kms-lend: connect, read one byte = its last flip is done;
 * closing the connection gives the screen back, also if this process dies.
 * Page flip events belong to the open file, so the end of each flip comes from
 * an OUT_FENCE instead.
 *
 * A buffer is flipped as soon as the client commits it and the frame callback
 * is sent when it is on screen, so a frame waits at most for the next vblank. */
#define _GNU_SOURCE
#include <dirent.h>
#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "linux-dmabuf-v1.h"
#include "xdg-shell.h"

#define LEND "/run/nuubos/kms-lend"
#define SOCKET_NAME "wayland-0"
#define SAY(...) do { fprintf(stderr, "gamewl: " __VA_ARGS__); fputc('\n', stderr); } while (0)

struct buf { /* a client's dma-buf on our DRM file */
	struct wl_resource *res; /* NULL once the client destroyed it */
	uint32_t fb;
	int width, height;
	bool busy; /* on screen, on its way there, or waiting */
};

struct surface {
	struct wl_resource *res, *xdg, *top;
	struct wl_resource *next; /* attached, not committed */
	struct wl_listener next_gone;
	bool attached, configured;
	struct wl_list pending, frames; /* frame callbacks: before, after commit */
};

struct params { int fd, plane; uint32_t offset, stride; uint64_t modifier; bool used; };

static struct wl_display *display;
static struct wl_event_loop *loop;
static int card = -1, lend = -1, fence = -1;
static uint32_t crtc, plane, p_fb, p_crtc, p_src[4], p_dst[4], p_out;
static int width, height, refresh_mhz;
static struct buf *shown, *flying, *waiting;
static struct surface *game;
static struct wl_event_source *fence_source, *retry, *idle, *drop;
static struct buf *last;	/* on screen until nuubUI has its own back */
static struct { int64_t since, prev, asked, lat, worst; int frames, busy; } st;

static int64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

/* ---- display ---- */

static int owner_card(void)
{
	DIR *proc = opendir("/proc");
	struct dirent *e;
	int got = -1;
	while (got < 0 && proc && (e = readdir(proc))) {
		char path[300], text[64] = "";
		int pid = atoi(e->d_name), f;
		struct dirent *d;
		if (pid <= 0) continue;
		snprintf(path, sizeof path, "/proc/%d/comm", pid);
		if ((f = open(path, O_RDONLY | O_CLOEXEC)) < 0) continue;
		if (read(f, text, sizeof text - 1) < 0) text[0] = 0;
		close(f);
		if (strcmp(text, "nuubui-home\n")) continue;
		snprintf(path, sizeof path, "/proc/%d/fd", pid);
		DIR *fds = opendir(path);
		while (got < 0 && fds && (d = readdir(fds))) {
			char link[300];
			snprintf(path, sizeof path, "/proc/%d/fd/%s", pid, d->d_name);
			ssize_t n = readlink(path, link, sizeof link - 1);
			if (n < 0 || (link[n] = 0, strncmp(link, "/dev/dri/card", 13))) continue;
			int p = syscall(SYS_pidfd_open, pid, 0);
			if (p < 0) continue;
			got = syscall(SYS_pidfd_getfd, p, atoi(d->d_name), 0);
			close(p);
		}
		if (fds) closedir(fds);
	}
	if (proc) closedir(proc);
	return got;
}

static uint32_t prop(uint32_t obj, uint32_t type, const char *name, uint64_t *value)
{
	drmModeObjectProperties *all = drmModeObjectGetProperties(card, obj, type);
	uint32_t id = 0;
	for (uint32_t i = 0; all && i < all->count_props; i++) {
		drmModePropertyRes *p = drmModeGetProperty(card, all->props[i]);
		if (p && !strcmp(p->name, name)) {
			id = p->prop_id;
			if (value) *value = all->prop_values[i];
		}
		drmModeFreeProperty(p);
	}
	drmModeFreeObjectProperties(all);
	return id;
}

static bool open_display(void)
{
	if ((card = owner_card()) < 0) { SAY("nuubUI has no display open"); return false; }
	if (drmSetClientCap(card, DRM_CLIENT_CAP_ATOMIC, 1)) { SAY("no atomic"); return false; }
	drmModeRes *r = drmModeGetResources(card);
	for (int i = 0; r && i < r->count_crtcs && !crtc; i++) {
		drmModeCrtc *c = drmModeGetCrtc(card, r->crtcs[i]);
		if (c && c->mode_valid) {
			crtc = c->crtc_id;
			width = c->mode.hdisplay;
			height = c->mode.vdisplay;
			refresh_mhz = (int)(c->mode.clock * 1000000LL / c->mode.htotal / c->mode.vtotal);
		}
		drmModeFreeCrtc(c);
	}
	drmModeFreeResources(r);
	drmModePlaneRes *pr = drmModeGetPlaneResources(card);
	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		uint64_t type = 0;
		drmModePlane *p = drmModeGetPlane(card, pr->planes[i]);
		prop(pr->planes[i], DRM_MODE_OBJECT_PLANE, "type", &type);
		if (p && p->crtc_id == crtc && type == DRM_PLANE_TYPE_PRIMARY) plane = p->plane_id;
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	if (!crtc || !plane) { SAY("no lit display"); return false; }
	static const char *src[] = { "SRC_X", "SRC_Y", "SRC_W", "SRC_H" }, *dst[] = { "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };
	p_fb = prop(plane, DRM_MODE_OBJECT_PLANE, "FB_ID", NULL);
	p_crtc = prop(plane, DRM_MODE_OBJECT_PLANE, "CRTC_ID", NULL);
	for (int i = 0; i < 4; i++) {
		p_src[i] = prop(plane, DRM_MODE_OBJECT_PLANE, src[i], NULL);
		p_dst[i] = prop(plane, DRM_MODE_OBJECT_PLANE, dst[i], NULL);
	}
	p_out = prop(crtc, DRM_MODE_OBJECT_CRTC, "OUT_FENCE_PTR", NULL);
	SAY("%dx%d %.2f Hz, crtc %u plane %u", width, height, refresh_mhz / 1000.0, crtc, plane);
	return true;
}

static void buf_free(struct buf *b)
{
	if (!b || b->res || b->busy) return;
	/* RMFB of a framebuffer on screen would turn the plane off. */
	drmModeRmFB(card, b->fb);
	free(b);
}

static void buf_release(struct buf *b)
{
	if (!b) return;
	b->busy = false;
	if (b->res) wl_buffer_send_release(b->res);
	buf_free(b);
}

static void send_frames(void)
{
	struct wl_resource *cb, *tmp;
	if (!game) return;
	wl_resource_for_each_safe(cb, tmp, &game->frames) {
		wl_callback_send_done(cb, (uint32_t)(now_us() / 1000));
		wl_resource_destroy(cb);
	}
}

static bool take_screen(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = LEND };
	struct timeval limit = { .tv_sec = 1 };
	char c;
	if (lend >= 0) return true;
	lend = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	setsockopt(lend, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
	if (connect(lend, (struct sockaddr *)&a, sizeof a) || read(lend, &c, 1) != 1) {
		SAY("nuubUI does not lend the screen: %s", strerror(errno));
		close(lend);
		lend = -1;
		return false;
	}
	SAY("the screen is the game's");
	return true;
}

static void flip(void);

static int on_fence(int fd, uint32_t mask, void *data)
{
	int64_t t = now_us();
	(void)mask; (void)data;
	wl_event_source_remove(fence_source);
	close(fd);
	fence = -1;
	struct buf *old = shown;
	shown = flying;
	flying = NULL;
	if (old != shown) buf_release(old);
	st.frames++;
	st.lat += t - st.asked;
	if (st.prev && t - st.prev > st.worst) st.worst = t - st.prev;
	st.prev = t;
	if (!st.since) st.since = t;
	if (t - st.since > 2000000) {
		SAY("%.1f fps, commit to screen %.1f ms, longest frame %.1f ms, busy %d", st.frames * 1e6 / (t - st.since), st.lat / 1e3 / st.frames, st.worst / 1e3, st.busy);
		st.since = t;
		st.frames = st.busy = 0;
		st.lat = st.worst = 0;
	}
	send_frames();
	flip();
	return 0;
}

static int on_retry(void *data) { (void)data; flip(); return 0; }

static void flip(void)
{
	struct buf *b = waiting;
	int out = -1;
	if (!b || flying || !take_screen()) return;
	/* A buffer of another size is shown at its own size, in the middle. */
	int w = b->width < width ? b->width : width, h = b->height < height ? b->height : height;
	uint64_t src[4] = { 0, 0, (uint64_t)w << 16, (uint64_t)h << 16 };
	uint64_t dst[4] = { (uint64_t)(width - w) / 2, (uint64_t)(height - h) / 2, w, h };
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	drmModeAtomicAddProperty(q, plane, p_fb, b->fb);
	drmModeAtomicAddProperty(q, plane, p_crtc, crtc);
	for (int i = 0; i < 4; i++) {
		drmModeAtomicAddProperty(q, plane, p_src[i], src[i]);
		drmModeAtomicAddProperty(q, plane, p_dst[i], dst[i]);
	}
	drmModeAtomicAddProperty(q, crtc, p_out, (uint64_t)(uintptr_t)&out);
	int rc = drmModeAtomicCommit(card, q, DRM_MODE_ATOMIC_NONBLOCK, NULL);
	drmModeAtomicFree(q);
	if (rc == -EBUSY) { /* the menu's own update is on its way */
		st.busy++;
		wl_event_source_timer_update(retry, 1);
		return;
	}
	waiting = NULL;
	if (rc) {
		SAY("flip: %s", strerror(-rc));
		buf_release(b);
		wl_event_source_timer_update(idle, 16);
		return;
	}
	flying = b;
	fence = out;
	fence_source = wl_event_loop_add_fd(loop, fence, WL_EVENT_READABLE, on_fence, NULL);
}

static int on_idle(void *data) { (void)data; if (!flying) send_frames(); return 0; }

static int on_drop(void *data)
{
	(void)data;
	buf_release(last);
	last = NULL;
	return 0;
}

static void give_back(void)
{
	if (waiting) { buf_release(waiting); waiting = NULL; }
	if (flying) { /* at most one vblank */
		wl_event_source_remove(fence_source);
		struct timespec t = { .tv_nsec = 40000000 };
		nanosleep(&t, NULL);
		close(fence);
		fence = -1;
		buf_release(shown);
		shown = flying;
		flying = NULL;
	}
	if (last) on_drop(NULL);
	last = shown;
	shown = NULL;
	if (lend >= 0) { close(lend); lend = -1; SAY("the screen is nuubUI's"); }
	wl_event_source_timer_update(drop, 300);
	memset(&st, 0, sizeof st);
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
		if (!flying && !waiting) wl_event_source_timer_update(idle, 16);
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
		return;
	}
	game = s; /* the last one that draws */
	struct buf *b = wl_resource_get_user_data(next);
	if (waiting && waiting != b) buf_release(waiting);
	b->busy = true;
	waiting = b;
	st.asked = now_us();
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

static int on_stop(int sig, void *d) { (void)sig; (void)d; wl_display_terminate(display); return 0; }

int main(void)
{
	struct entry table[2] = { { formats[0], 0, DRM_FORMAT_MOD_LINEAR }, { formats[1], 0, DRM_FORMAT_MOD_LINEAR } };
	struct stat s;
	setvbuf(stderr, NULL, _IOLBF, 0);
	if (!open_display()) return 1;
	if (stat("/dev/dri/renderD128", &s)) { SAY("no GPU"); return 1; }
	gpu = s.st_rdev;
	table_fd = memfd_create("formats", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (table_fd < 0 || write(table_fd, table, sizeof table) != sizeof table) return 1;
	fcntl(table_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
	display = wl_display_create();
	loop = wl_display_get_event_loop(display);
	retry = wl_event_loop_add_timer(loop, on_retry, NULL);
	idle = wl_event_loop_add_timer(loop, on_idle, NULL);
	drop = wl_event_loop_add_timer(loop, on_drop, NULL);
	wl_event_loop_add_signal(loop, SIGTERM, on_stop, NULL);
	wl_event_loop_add_signal(loop, SIGINT, on_stop, NULL);
	wl_display_init_shm(display);
	wl_global_create(display, &wl_compositor_interface, 4, (void *)0, bind_plain);
	wl_global_create(display, &xdg_wm_base_interface, 3, (void *)1, bind_plain);
	wl_global_create(display, &zwp_linux_dmabuf_v1_interface, 4, (void *)2, bind_plain);
	wl_global_create(display, &wl_output_interface, 3, NULL, bind_output);
	wl_global_create(display, &wl_seat_interface, 5, NULL, bind_seat);
	if (wl_display_add_socket(display, SOCKET_NAME)) { SAY("socket: %s", strerror(errno)); return 1; }
	SAY("ready");
	wl_display_run(display);
	wl_display_destroy_clients(display);
	return 0;
}
