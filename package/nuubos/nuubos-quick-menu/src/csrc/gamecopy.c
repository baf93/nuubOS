/* Screen casting's client (nuubos-castd): wlr-screencopy into shared memory,
 * as labwc. Nothing is ever composed here, so the copy is: the picture on the
 * plane and the menu's layer are read by the CPU and put together, on a thread
 * of its own that yields to the game. Reading a display buffer is slow (it is
 * not cached): each row is read once, 64 bytes at a time, and the menu's layer
 * (the performance line stays there for hours) only when it changed. 720x720 on
 * the CubeXX: 61 ms a picture before, see docs/dev/streaming-media.md. */
#define _GNU_SOURCE
#include "gamecopy.h"
#include <drm_fourcc.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "screen.h"
#include "wlr-screencopy-unstable-v1.h"

#ifdef CARD	/* the host test has its own */
#define OPEN_CARD() open(CARD, O_RDWR | O_CLOEXEC)
#else
#define OPEN_CARD() screen_card()
#endif

struct shot {
	struct wl_list link;		/* in `asked`, once it has a buffer */
	struct wl_resource *res;	/* NULL: its client is gone */
	struct wl_shm_buffer *to;
	int width, height;
	bool copied, damage;
};

static struct wl_list asked;
static struct shot *current;
static uint64_t last;		/* screen_view.changes of the last copy */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER;
static struct screen_view view;	/* the thread's while busy */
static bool busy, started;
static struct wl_shm_buffer *shared;	/* the client's memory, while busy */
static void *to;			/* the same; NULL: another size than the screen's */
/* The menu's layer as last read, and in each row the part that has something. */
static uint32_t *layer;
static struct span { int from, to; } *spans;
static int layer_w, layer_h, layer_turn;
static uint64_t layer_of;
static int managers;
static bool let_go;
static int card = -1, finished = -1;

/* ---- the thread ---- */

static uint8_t clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }

/* A video's rows (limited range): BT.709 from 720 lines up, else BT.601. */
static void yuv_row(const uint8_t *y, const uint8_t *uv, uint32_t *to, int w, bool hd)
{
	int rv = hd ? 459 : 409, gu = hd ? 55 : 100, gv = hd ? 136 : 208, bu = hd ? 541 : 516;
	for (int x = 0; x < w; x++) {
		int l = 298 * (y[x] - 16) + 128, u = uv[x & ~1] - 128, v = uv[x | 1] - 128;
		to[x] = (uint32_t)clip((l + rv * v) >> 8) << 16 | (uint32_t)clip((l - gu * u - gv * v) >> 8) << 8 | clip((l + bu * u) >> 8);
	}
}

/* memcpy() from memory that is not cached: on the A53 a third less time than
 * the C library's (14.7 against 21.1 ms for 2 MB); ld1 takes twice as much. */
static void read_slow(void *to, const void *from, size_t n)
{
	size_t i = 0;
#ifdef __aarch64__
	for (; i + 64 <= n; i += 64)
		__asm__ volatile("ldnp q0, q1, [%0]\n\tldnp q2, q3, [%0, #32]\n\tstp q0, q1, [%1]\n\tstp q2, q3, [%1, #32]"
			:: "r"((const char *)from + i), "r"((char *)to + i) : "v0", "v1", "v2", "v3", "memory");
#endif
	memcpy((char *)to + i, (const char *)from + i, n - i);
}

/* A framebuffer, upright, in normal memory: in `into` when it is W x H there. */
static uint32_t *fetch(const struct screen_pic *p, int turn, int *w, int *h, uint32_t *into, int W, int H)
{
	if (card < 0 && (card = OPEN_CARD()) < 0) return NULL;
	drmModeFB2 *fb = drmModeGetFB2(card, p->fb);
	uint32_t *out = NULL, *row = NULL;
	uint8_t *luma = NULL;
	int fd = -1;
	if (!fb) return NULL;
	bool video = fb->pixel_format == DRM_FORMAT_NV12;
	int fw = (int)fb->width, fh = (int)fb->height;
	size_t size = (size_t)fb->pitches[0] * fb->height + fb->offsets[0], size2 = video ? (size_t)fb->pitches[1] * ((fb->height + 1) / 2) + fb->offsets[1] : 0;
	uint8_t *map = MAP_FAILED;
	struct dma_buf_sync s = { .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
	if (size2 > size) size = size2;
	/* Both planes in one buffer, as every video decoder here gives them. */
	if (!fb->handles[0] || (video && fb->handles[1] != fb->handles[0]) || drmPrimeHandleToFD(card, fb->handles[0], DRM_CLOEXEC, &fd)) goto end;
	if ((map = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0)) == MAP_FAILED) goto end;
	if (turn || fw != W || fh != H) into = NULL;
	out = into ? into : malloc((size_t)fw * (size_t)fh * 4);
	row = malloc((size_t)fw * 4);
	luma = malloc((size_t)(fw + 1) * 2);
	if (!out || !row || !luma) { if (!into) free(out); out = NULL; goto end; }
	*w = turn & 1 ? fh : fw;
	*h = turn & 1 ? fw : fh;
	ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
	for (int y = 0; y < fh; y++) {
		const uint8_t *from = map + fb->offsets[0] + (size_t)y * fb->pitches[0];
		uint32_t *line = turn ? row : out + (size_t)y * (size_t)fw;
		if (video) {
			read_slow(luma, from, (size_t)fw);
			if (!(y & 1)) read_slow(luma + fw + 1, map + fb->offsets[1] + (size_t)(y / 2) * fb->pitches[1], (size_t)((fw + 1) & ~1));
			yuv_row(luma, luma + fw + 1, line, fw, fh >= 720);
		} else read_slow(line, from, (size_t)fw * 4);
		if (!turn) continue;
		/* The other way of screen_turned(). */
		for (int x = 0; x < fw; x++) {
			int ux = turn == 1 ? *w - 1 - y : turn == 2 ? *w - 1 - x : y, uy = turn == 1 ? x : turn == 2 ? *h - 1 - y : *h - 1 - x;
			out[(size_t)uy * (size_t)*w + (size_t)ux] = row[x];
		}
	}
	s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
	ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
end:
	if (map != MAP_FAILED) munmap(map, size);
	if (fd >= 0) close(fd);
	for (int i = 0; i < 4; i++) if (fb->handles[i] && (!i || fb->handles[i] != fb->handles[0])) drmCloseBufferHandle(card, fb->handles[i]);
	drmModeFreeFB2(fb);
	free(row);
	free(luma);
	return out;
}

static uint32_t over(uint32_t u, uint32_t c)
{
	uint32_t a = 255 - (c >> 24);
	if (!a) return c;
	if (!c) return u;
	uint32_t rb = (u & 0xff00ff) * a, g = (u >> 8 & 0xff) * a;
	rb = (rb + 0x800080 + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
	return (rb | ((g + 0x80 + (g >> 8)) & 0xff00)) + c;
}

/* p's pixels (w x h, upright) in their place on the screen. */
static void put(uint32_t *picture, const struct screen_pic *p, const uint32_t *from, int w, int h, bool fits, bool blend)
{
	int64_t s[4], d[4];
	int W = view.width, H = view.height;
	screen_place(p, W, H, view.turn, fits, s, d);
	for (int64_t y = d[1] < 0 ? 0 : d[1]; y < d[1] + d[3] && y < H; y++) {
		int64_t sy = s[1] + (y - d[1]) * s[3] / d[3];
		uint32_t *line = picture + y * W;
		if (sy < 0 || sy >= h || (blend && spans[sy].from >= spans[sy].to)) continue;
		if (blend && w == W && !d[0] && !s[0] && d[2] == W && s[2] == W) {
			for (int x = spans[sy].from; x < spans[sy].to; x++) line[x] = over(line[x], from[sy * w + x]);
			continue;
		}
		for (int64_t x = d[0] < 0 ? 0 : d[0]; x < d[0] + d[2] && x < W; x++) {
			int64_t sx = s[0] + (d[2] == s[2] ? x - d[0] : (x - d[0]) * s[2] / d[2]);
			if (sx < 0 || sx >= w) continue;
			line[x] = blend ? over(line[x], from[sy * w + sx]) : from[sy * w + sx];
		}
	}
}

static void forget_layer(void)
{
	free(layer);
	free(spans);
	layer = NULL;
	spans = NULL;
}

/* The menu's layer, read again only when it is another picture. */
static bool read_layer(void)
{
	if (layer && layer_of == view.menu_changes && layer_turn == view.turn) return true;
	forget_layer();
	layer = fetch(&view.menu, view.turn, &layer_w, &layer_h, NULL, 0, 0);
	spans = layer ? malloc((size_t)layer_h * sizeof *spans) : NULL;
	if (!spans) { forget_layer(); return false; }
	for (int y = 0; y < layer_h; y++) {
		const uint32_t *line = layer + (size_t)y * (size_t)layer_w;
		int a = 0, b = layer_w;
		while (a < b && !line[a]) a++;
		while (b > a && !line[b - 1]) b--;
		spans[y] = (struct span){ a, b };
	}
	layer_of = view.menu_changes;
	layer_turn = view.turn;
	return true;
}

static void compose(uint32_t *picture)
{
	const struct screen_pic *b = &view.base;
	int W = view.width, H = view.height, w = 0, h = 0;
	bool whole = b->w ? !b->x && !b->y && b->w == W && b->h == H : b->width == W && b->height == H;
	uint32_t *from = b->fb ? fetch(b, view.turn, &w, &h, whole ? picture : NULL, W, H) : NULL;
	if (from != picture) {
		memset(picture, 0, (size_t)W * (size_t)H * 4);
		if (from) put(picture, b, from, w, h, view.base_fits, false);
		free(from);
	}
	if (view.menu.fb && read_layer()) put(picture, &view.menu, layer, layer_w, layer_h, view.menu_fits, true);
}

static void *run(void *arg)
{
	(void)arg;
	pthread_setname_np(pthread_self(), "screen copy");
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
	pthread_mutex_lock(&lock);
	for (;;) {
		uint64_t one = 1;
		while (!busy) pthread_cond_wait(&work, &lock);
		pthread_mutex_unlock(&lock);
		if (to) {
			wl_shm_buffer_begin_access(shared);
			compose((uint32_t *)to);
			wl_shm_buffer_end_access(shared);
		}
		pthread_mutex_lock(&lock);
		if (let_go) forget_layer();
		let_go = busy = false;
		if (write(finished, &one, sizeof one) < 0) { /* it is readable already */ }
	}
	return NULL;
}

/* ---- the game screen's thread ---- */

static void next(void)
{
	struct shot *s;
	bool waiting = false;
	if (current) return;
	screen_watch(true); /* before the look: nothing is missed in between */
	wl_list_for_each(s, &asked, link) {
		struct screen_view v;
		screen_look(&v);
		if (s->damage && v.changes == last) { waiting = true; continue; }
		if (!started) {
			pthread_t t;
			started = !pthread_create(&t, NULL, run, NULL);
			if (!started) return;
			pthread_detach(t);
		}
		wl_list_remove(&s->link);
		current = s;
		last = v.changes;
		game_pin(v.base.fb);
		pthread_mutex_lock(&lock);
		view = v;
		shared = s->to;
		to = v.width == s->width && v.height == s->height ? wl_shm_buffer_get_data(s->to) : NULL;
		busy = true;
		pthread_cond_signal(&work);
		pthread_mutex_unlock(&lock);
		break;
	}
	screen_watch(waiting && !current);
}

static void drop(struct shot *s)
{
	if (s->to) wl_shm_buffer_unref(s->to);
	free(s);
}

static int on_changed(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) == sizeof n) next();
	return 0;
}

static int on_finished(int fd, uint32_t mask, void *data)
{
	uint64_t n;
	struct shot *s = current;
	(void)mask; (void)data;
	if (read(fd, &n, sizeof n) < 0 || !s) return 0;
	game_unpin();
	current = NULL;
	if (!s->res) { drop(s); next(); return 0; }
	if (!to) zwlr_screencopy_frame_v1_send_failed(s->res);
	else {
		struct timespec t;
		clock_gettime(CLOCK_MONOTONIC, &t);
		zwlr_screencopy_frame_v1_send_flags(s->res, 0);
		if (s->damage) zwlr_screencopy_frame_v1_send_damage(s->res, 0, 0, (uint32_t)s->width, (uint32_t)s->height);
		zwlr_screencopy_frame_v1_send_ready(s->res, (uint32_t)((uint64_t)t.tv_sec >> 32), (uint32_t)t.tv_sec, (uint32_t)t.tv_nsec);
	}
	wl_shm_buffer_unref(s->to);
	s->to = NULL;
	next();
	return 0;
}

static void copy_into(struct wl_resource *r, struct wl_resource *buffer, bool damage)
{
	struct shot *s = wl_resource_get_user_data(r);
	struct wl_shm_buffer *b = wl_shm_buffer_get(buffer);
	if (s->copied) { wl_resource_post_error(r, ZWLR_SCREENCOPY_FRAME_V1_ERROR_ALREADY_USED, "used"); return; }
	if (!b || wl_shm_buffer_get_format(b) != WL_SHM_FORMAT_XRGB8888 || wl_shm_buffer_get_width(b) != s->width ||
	    wl_shm_buffer_get_height(b) != s->height || wl_shm_buffer_get_stride(b) != s->width * 4) {
		wl_resource_post_error(r, ZWLR_SCREENCOPY_FRAME_V1_ERROR_INVALID_BUFFER, "another buffer than the one asked for");
		return;
	}
	s->copied = true;
	s->damage = damage;
	s->to = wl_shm_buffer_ref(b);
	wl_list_insert(asked.prev, &s->link);
	next();
}
static void copy(struct wl_client *c, struct wl_resource *r, struct wl_resource *b) { (void)c; copy_into(r, b, false); }
static void copy_with_damage(struct wl_client *c, struct wl_resource *r, struct wl_resource *b) { (void)c; copy_into(r, b, true); }
static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwlr_screencopy_frame_v1_interface shot_impl = { copy, destroy, copy_with_damage };

static void shot_gone(struct wl_resource *r)
{
	struct shot *s = wl_resource_get_user_data(r);
	s->res = NULL;
	if (s == current) return; /* on_finished drops it */
	if (s->to) wl_list_remove(&s->link);
	drop(s);
}

static void capture(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t cursor, struct wl_resource *output)
{
	struct shot *s = calloc(1, sizeof *s);
	struct wl_resource *n = s ? wl_resource_create(c, &zwlr_screencopy_frame_v1_interface, wl_resource_get_version(r), id) : NULL;
	int mhz;
	(void)cursor; (void)output;
	if (!n) { free(s); wl_client_post_no_memory(c); return; }
	s->res = n;
	wl_resource_set_implementation(n, &shot_impl, s, shot_gone);
	screen_mode(&s->width, &s->height, &mhz);
	zwlr_screencopy_frame_v1_send_buffer(n, WL_SHM_FORMAT_XRGB8888, (uint32_t)s->width, (uint32_t)s->height, (uint32_t)s->width * 4);
	if (wl_resource_get_version(n) >= ZWLR_SCREENCOPY_FRAME_V1_BUFFER_DONE_SINCE_VERSION) zwlr_screencopy_frame_v1_send_buffer_done(n);
}
/* Always the whole screen: nobody here asks for less. */
static void capture_part(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t cursor, struct wl_resource *output, int32_t x, int32_t y, int32_t w, int32_t h)
{
	(void)x; (void)y; (void)w; (void)h;
	capture(c, r, id, cursor, output);
}
static const struct zwlr_screencopy_manager_v1_interface manager_impl = { capture, capture_part, destroy };

/* The last program that casts is gone: its copy of the menu too. */
static void manager_gone(struct wl_resource *r)
{
	(void)r;
	if (--managers) return;
	pthread_mutex_lock(&lock);
	if (busy) let_go = true; else forget_layer();
	pthread_mutex_unlock(&lock);
}

static void bind(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &zwlr_screencopy_manager_v1_interface, (int)v, id);
	(void)d;
	if (!r) { wl_client_post_no_memory(c); return; }
	managers++;
	wl_resource_set_implementation(r, &manager_impl, NULL, manager_gone);
}

void copy_start(struct wl_display *d)
{
	struct wl_event_loop *loop = wl_display_get_event_loop(d);
	wl_list_init(&asked);
	finished = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	int changed = screen_watch(false);
	if (finished < 0 || changed < 0) return;
	wl_event_loop_add_fd(loop, finished, WL_EVENT_READABLE, on_finished, NULL);
	wl_event_loop_add_fd(loop, changed, WL_EVENT_READABLE, on_changed, NULL);
	wl_global_create(d, &zwlr_screencopy_manager_v1_interface, 3, NULL, bind);
}
