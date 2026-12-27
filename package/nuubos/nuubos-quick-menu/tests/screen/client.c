/* gamewl.c on a fake display, driven by a real Wayland client. */
#define _GNU_SOURCE
#include <drm_fourcc.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "fake.h"
#include "screen.h"
#include "input-method-unstable-v2-client.h"
#include "linux-dmabuf-v1-client.h"
#include "text-input-unstable-v3-client.h"
#include "viewporter-client.h"
#include "wlr-gamma-control-unstable-v1-client.h"
#include "wlr-screencopy-unstable-v1-client.h"
#include "xdg-shell-client.h"

#define CHECK(c, ...) do { if (c) printf("ok   " __VA_ARGS__); else { printf("FAIL " __VA_ARGS__); failed++; } putchar('\n'); } while (0)
static int failed;

struct client {
	struct wl_display *d;
	struct wl_compositor *comp;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_output *out;
	struct wl_subcompositor *subs;
	struct xdg_wm_base *wm;
	struct wp_viewporter *views;
	struct zwp_linux_dmabuf_v1 *dma;
	struct zwp_text_input_manager_v3 *texts;
	struct zwp_input_method_manager_v2 *methods;
	struct zwlr_gamma_control_manager_v1 *curves;
	struct zwlr_screencopy_manager_v1 *copies;
	struct wl_data_device_manager *clips;
	bool nv12;
};

static void nop() { }
static void format(void *d, struct zwp_linux_dmabuf_v1 *z, uint32_t f) { (void)z; if (f == DRM_FORMAT_NV12) ((struct client *)d)->nv12 = true; }
static const struct zwp_linux_dmabuf_v1_listener dma_l = { format, (void *)nop };

static int mm_w, mm_h;
static void on_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sub, const char *a, const char *b, int32_t t) { (void)d; (void)o; (void)x; (void)y; (void)sub; (void)a; (void)b; (void)t; mm_w = w; mm_h = h; }
static const struct wl_output_listener out_l = { .geometry = on_geometry, .mode = (void *)nop, .done = (void *)nop, .scale = (void *)nop };
static uint32_t seat_caps;
static void on_caps(void *d, struct wl_seat *s, uint32_t v) { (void)d; (void)s; seat_caps = v; }
static const struct wl_seat_listener seat_l = { .capabilities = on_caps, .name = (void *)nop };
static void global(void *data, struct wl_registry *r, uint32_t n, const char *i, uint32_t v)
{
	struct client *c = data;
	(void)v;
#define TAKE(field, iface, ver) if (!strcmp(i, iface.name)) c->field = wl_registry_bind(r, n, &iface, ver)
	TAKE(comp, wl_compositor_interface, 6);
	TAKE(shm, wl_shm_interface, 1);
	TAKE(seat, wl_seat_interface, 5);
	if (c->seat && !strcmp(i, wl_seat_interface.name)) wl_seat_add_listener(c->seat, &seat_l, c);
	TAKE(out, wl_output_interface, 3);
	if (c->out && !strcmp(i, wl_output_interface.name)) wl_output_add_listener(c->out, &out_l, c);
	TAKE(subs, wl_subcompositor_interface, 1);
	TAKE(wm, xdg_wm_base_interface, 1);
	TAKE(views, wp_viewporter_interface, 1);
	TAKE(dma, zwp_linux_dmabuf_v1_interface, 3);
	TAKE(texts, zwp_text_input_manager_v3_interface, 1);
	TAKE(methods, zwp_input_method_manager_v2_interface, 1);
	TAKE(curves, zwlr_gamma_control_manager_v1_interface, 1);
	TAKE(clips, wl_data_device_manager_interface, 3);
	TAKE(copies, zwlr_screencopy_manager_v1_interface, 3);
	if (c->dma && !strcmp(i, zwp_linux_dmabuf_v1_interface.name)) zwp_linux_dmabuf_v1_add_listener(c->dma, &dma_l, c);
}
static const struct wl_registry_listener reg_l = { global, (void *)nop };

static struct client join(void)
{
	struct client *c = calloc(1, sizeof *c); /* listeners keep it */
	for (int i = 0; i < 100 && !(c->d = wl_display_connect(RUNTIME "/wayland-0")); i++) usleep(20000);
	if (!c->d) { printf("FAIL no server\n"); exit(1); }
	wl_registry_add_listener(wl_display_get_registry(c->d), &reg_l, c);
	wl_display_roundtrip(c->d);
	wl_display_roundtrip(c->d);
	return *c;
}

/* Dispatches for ms. */
static void run(struct client *c, int ms)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	int64_t end = t.tv_sec * 1000 + t.tv_nsec / 1000000 + ms, now;
	for (;;) {
		wl_display_dispatch_pending(c->d);
		wl_display_flush(c->d);
		clock_gettime(CLOCK_MONOTONIC, &t);
		if ((now = t.tv_sec * 1000 + t.tv_nsec / 1000000) >= end) return;
		struct pollfd p = { wl_display_get_fd(c->d), POLLIN, 0 };
		if (poll(&p, 1, (int)(end - now)) > 0 && wl_display_dispatch(c->d) < 0) { printf("FAIL disconnected: %d\n", wl_display_get_error(c->d)); exit(1); }
	}
}

static int releases;
static void released(void *d, struct wl_buffer *b) { (void)d; (void)b; releases++; }
static const struct wl_buffer_listener buf_l = { released };

static struct wl_buffer *paint(struct client *c, int w, int h, uint32_t color, uint32_t fmt)
{
	size_t size = (size_t)(w * h) * 4;
	int fd = memfd_create("b", 0);
	if (ftruncate(fd, (off_t)size)) exit(1);
	uint32_t *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	for (int i = 0; i < w * h; i++) p[i] = color;
	munmap(p, size);
	struct wl_shm_pool *pool = wl_shm_create_pool(c->shm, fd, (int)size);
	struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, fmt);
	wl_shm_pool_destroy(pool);
	close(fd);
	wl_buffer_add_listener(b, &buf_l, NULL);
	return b;
}

static void given_back(void *d, struct wl_buffer *b) { (void)b; *(bool *)d = false; }
static const struct wl_buffer_listener free_l = { given_back };
static void next_one(void *d, struct wl_callback *c, uint32_t t) { (void)t; *(bool *)d = false; wl_callback_destroy(c); }
static const struct wl_callback_listener paced_l = { next_one };
/* As SDL3's window: asks again at each callback, and never waits for it. */
static void once_more(void *d, struct wl_callback *c, uint32_t t);
static const struct wl_callback_listener sdl_l = { once_more };
static void once_more(void *d, struct wl_callback *c, uint32_t t) { (void)t; wl_callback_destroy(c); wl_callback_add_listener(wl_surface_frame(d), &sdl_l, d); }

static int conf_w, conf_h, scaled, conf_scaled;
static void on_output(void *d, struct wl_surface *s, struct wl_output *o) { (void)d; (void)s; (void)o; }
static void on_scale(void *d, struct wl_surface *s, int32_t v) { (void)d; (void)s; scaled = v; }
static void on_turn(void *d, struct wl_surface *s, uint32_t v) { (void)d; (void)s; (void)v; }
static const struct wl_surface_listener surf_l = { on_output, on_output, on_scale, on_turn };
static void conf(void *d, struct xdg_surface *s, uint32_t serial) { (void)d; xdg_surface_ack_configure(s, serial); }
static const struct xdg_surface_listener xs_l = { conf };
static void top_conf(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) { (void)d; (void)t; (void)a; conf_w = w; conf_h = h; conf_scaled = scaled; }
static const struct xdg_toplevel_listener top_l = { .configure = top_conf };

static struct wl_surface *window(struct client *c)
{
	struct wl_surface *s = wl_compositor_create_surface(c->comp);
	struct xdg_surface *x = xdg_wm_base_get_xdg_surface(c->wm, s);
	struct xdg_toplevel *t = xdg_surface_get_toplevel(x);
	xdg_surface_add_listener(x, &xs_l, NULL);
	xdg_toplevel_add_listener(t, &top_l, NULL);
	wl_surface_commit(s);
	wl_display_roundtrip(c->d);
	return s;
}

static void put(struct wl_surface *s, struct wl_buffer *b) { wl_surface_attach(s, b, 0, 0); wl_surface_commit(s); }
static uint32_t at(struct fake_shot *s, int x, int y) { return s->px[y * FAKE_W + x] & 0xffffff; }

static int frames;
static struct wl_surface *moving;
static struct wl_buffer *turn[2];
static void frame(void *d, struct wl_callback *cb, uint32_t t);
static const struct wl_callback_listener frame_l = { frame };
static void frame(void *d, struct wl_callback *cb, uint32_t t)
{
	(void)d; (void)t;
	wl_callback_destroy(cb);
	if (!moving) return;
	wl_callback_add_listener(wl_surface_frame(moving), &frame_l, NULL);
	put(moving, turn[frames++ & 1]);
}

static char typed[64];
static uint32_t erased, entered, keymap;
static void t_enter(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) { (void)d; (void)t; (void)s; entered++; }
static void t_leave(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) { (void)d; (void)t; (void)s; entered--; }
static void t_text(void *d, struct zwp_text_input_v3 *t, const char *s) { (void)d; (void)t; snprintf(typed, sizeof typed, "%s", s); }
static void t_erase(void *d, struct zwp_text_input_v3 *t, uint32_t b, uint32_t a) { (void)d; (void)t; (void)a; erased = b; }
static const struct zwp_text_input_v3_listener text_l = { t_enter, t_leave, (void *)nop, t_text, t_erase, (void *)nop };
static uint32_t dones;
static int on;
static char around[64];
static void m_on(void *d, struct zwp_input_method_v2 *m) { (void)d; (void)m; on = 1; }
static void m_off(void *d, struct zwp_input_method_v2 *m) { (void)d; (void)m; on = 0; }
static void m_around(void *d, struct zwp_input_method_v2 *m, const char *s, uint32_t c, uint32_t a) { (void)d; (void)m; (void)c; (void)a; snprintf(around, sizeof around, "%s", s); }
static void m_done(void *d, struct zwp_input_method_v2 *m) { (void)d; (void)m; dones++; }
static const struct zwp_input_method_v2_listener method_l = { m_on, m_off, m_around, (void *)nop, (void *)nop, m_done, (void *)nop };

/* Screen casting. */
static int copy_w, copy_h, copies;
static uint32_t *copy_px;
static void s_buffer(void *d, struct zwlr_screencopy_frame_v1 *f, uint32_t fmt, uint32_t w, uint32_t h, uint32_t stride) { (void)d; (void)f; (void)fmt; (void)stride; copy_w = (int)w; copy_h = (int)h; }
static void s_ready(void *d, struct zwlr_screencopy_frame_v1 *f, uint32_t a, uint32_t b, uint32_t c) { (void)d; (void)a; (void)b; (void)c; copies++; zwlr_screencopy_frame_v1_destroy(f); }
static const struct zwlr_screencopy_frame_v1_listener copy_l = { s_buffer, (void *)nop, s_ready, (void *)nop, (void *)nop, (void *)nop, (void *)nop };
static struct zwlr_screencopy_frame_v1 *shoot(struct client *c, bool damage)
{
	struct zwlr_screencopy_frame_v1 *f = zwlr_screencopy_manager_v1_capture_output(c->copies, 0, c->out);
	zwlr_screencopy_frame_v1_add_listener(f, &copy_l, NULL);
	wl_display_roundtrip(c->d);
	size_t size = (size_t)(copy_w * copy_h) * 4;
	int fd = memfd_create("c", 0);
	if (ftruncate(fd, (off_t)size)) exit(1);
	copy_px = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
	struct wl_shm_pool *pool = wl_shm_create_pool(c->shm, fd, (int)size);
	struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, copy_w, copy_h, copy_w * 4, WL_SHM_FORMAT_XRGB8888);
	if (damage) zwlr_screencopy_frame_v1_copy_with_damage(f, b); else zwlr_screencopy_frame_v1_copy(f, b);
	close(fd);
	return f;
}

static int curve_size, curve_failed;
static void c_size(void *d, struct zwlr_gamma_control_v1 *g, uint32_t n) { (void)d; (void)g; curve_size = (int)n; }
static void c_failed(void *d, struct zwlr_gamma_control_v1 *g) { (void)d; (void)g; curve_failed++; }
static const struct zwlr_gamma_control_v1_listener curve_l = { c_size, c_failed };

static void k_map(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t n) { (void)d; (void)k; (void)f; close(fd); keymap = n; }
static int k_in;
static void k_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *w, struct wl_array *a) { (void)d; (void)k; (void)s; (void)w; (void)a; k_in = 1; }
static const struct wl_keyboard_listener key_l = { k_map, k_enter, (void *)nop, (void *)nop, (void *)nop, (void *)nop };

/* The clipboard: what one program copies another one gets. */
static struct wl_data_offer *offered, *chosen;
static char offer_type[32];
static int called_off;
static void o_type(void *d, struct wl_data_offer *o, const char *t) { (void)d; (void)o; snprintf(offer_type, sizeof offer_type, "%s", t); }
static const struct wl_data_offer_listener offer_l = { o_type, (void *)nop, (void *)nop };
static void c_offer(void *d, struct wl_data_device *v, struct wl_data_offer *o) { (void)d; (void)v; offered = o; wl_data_offer_add_listener(o, &offer_l, NULL); }
static void c_chosen(void *d, struct wl_data_device *v, struct wl_data_offer *o) { (void)d; (void)v; chosen = o; }
static const struct wl_data_device_listener clip_l = { .data_offer = c_offer, .enter = (void *)nop, .leave = (void *)nop, .motion = (void *)nop, .drop = (void *)nop, .selection = c_chosen };
static void s_send(void *d, struct wl_data_source *s, const char *t, int32_t fd) { (void)s; (void)t; if (write(fd, d, strlen(d)) < 0) failed++; close(fd); }
static void s_off(void *d, struct wl_data_source *s) { (void)d; (void)s; called_off++; }
static const struct wl_data_source_listener source_l = { .target = (void *)nop, .send = s_send, .cancelled = s_off, .dnd_drop_performed = (void *)nop, .dnd_finished = (void *)nop, .action = (void *)nop };

static struct wl_data_source *copied(struct client *c, struct wl_data_device *v, const char *text)
{
	struct wl_data_source *s = wl_data_device_manager_create_data_source(c->clips);
	wl_data_source_add_listener(s, &source_l, (void *)text);
	wl_data_source_offer(s, "text/plain");
	wl_data_device_set_selection(v, s, 1);
	wl_display_roundtrip(c->d);
	return s;
}
static void pasted(struct client *from, struct client *to, struct wl_data_offer *o, char *into, size_t size)
{
	int p[2];
	ssize_t n;
	if (pipe(p)) return;
	wl_data_offer_receive(o, "text/plain", p[1]);
	close(p[1]);
	wl_display_roundtrip(to->d);
	wl_display_roundtrip(from->d);
	n = read(p[0], into, size - 1);
	into[n > 0 ? n : 0] = 0;
	close(p[0]);
}

int main(int argc, char **argv)
{
	(void)argv;
	gamewl_start(fake_start());
	if (argc > 1) { sleep(6); struct fake_shot s = fake_look(); printf("pictures %d, %s\n", s.pictures, fake.home ? "Home" : "the client"); return 0; }
	while (access(RUNTIME "/wayland-0", F_OK)) usleep(1000);
	fake.lit = true;
	struct client c = join(), qm = join();
	CHECK(!access(RUNTIME "/late-frames", F_OK), "emud is told that frames start late");
	struct fake_shot s;

	/* A window drawn by the CPU, a half transparent subsurface over it. */
	struct wl_surface *w = window(&c), *sub = wl_compositor_create_surface(c.comp);
	CHECK(conf_w == FAKE_W && conf_h == FAKE_H, "the window is told the size of the screen");
	CHECK(mm_w == 71 && mm_h == 72, "and its size in the hand: %dx%d mm (0: RetroArch's notifications are huge)", mm_w, mm_h);
	struct wl_subsurface *ss = wl_subcompositor_get_subsurface(c.subs, sub, w);
	wl_subsurface_set_position(ss, 10, 20);
	put(sub, paint(&c, 30, 40, 0x80800000, WL_SHM_FORMAT_ARGB8888));
	put(w, paint(&c, FAKE_W, FAKE_H, 0x000000ff, WL_SHM_FORMAT_XRGB8888));
	run(&c, 100);
	s = fake_look();
	CHECK(!fake.home && at(&s, 0, 0) == 0x0000ff, "a window drawn by the CPU is shown (%06x)", at(&s, 0, 0));
	CHECK(at(&s, 10, 20) == 0x80007f && at(&s, 39, 59) == 0x80007f && at(&s, 40, 59) == 0xff && at(&s, 9, 20) == 0xff, "its subsurface is blended in its place (%06x)", at(&s, 10, 20));
	wl_subsurface_set_position(ss, 300, 230);
	wl_surface_commit(w);
	run(&c, 60);
	s = fake_look();
	CHECK(at(&s, 10, 20) == 0xff && at(&s, 319, 239) == 0x80007f, "it moves, partly off screen");
	put(sub, NULL);
	run(&c, 60);
	s = fake_look();
	CHECK(at(&s, 319, 239) == 0xff, "it goes away");
	int before = releases;
	put(w, paint(&c, 100, 100, 0x0000ff00, WL_SHM_FORMAT_XRGB8888));
	run(&c, 60);
	s = fake_look();
	CHECK(releases == before + 1, "the old buffer comes back");
	CHECK(at(&s, 160, 120) == 0xff00 && at(&s, 0, 0) == 0, "a smaller window is in the middle, on black");
	/* Steam Link's pages want 868 pixels of a 720 pixel screen: both sides were
	 * cut (2026-12-26). Now the display gets all of it to scale down. */
	put(w, paint(&c, FAKE_W + 80, FAKE_H, 0x00ff00ff, WL_SHM_FORMAT_XRGB8888));
	run(&c, 60);
	s = fake_look();
	CHECK(s.w == FAKE_W + 80 && s.h == FAKE_H && !s.dw && at(&s, 0, 0) == 0xff00ff && (s.px[s.w * s.h - 1] & 0xffffff) == 0xff00ff, "a window wider than the screen is handed over whole (%dx%d)", s.w, s.h);
	put(w, paint(&c, FAKE_W, FAKE_H, 0x000000ff, WL_SHM_FORMAT_XRGB8888));
	run(&c, 60);
	s = fake_look();
	CHECK(s.w == FAKE_W && at(&s, 0, 0) == 0xff && at(&s, 319, 239) == 0xff, "and the next one that fits as before");

	/* A loop on the frame callbacks: one picture per refresh. */
	moving = w;
	turn[0] = paint(&c, FAKE_W, FAKE_H, 1, WL_SHM_FORMAT_XRGB8888);
	turn[1] = paint(&c, FAKE_W, FAKE_H, 2, WL_SHM_FORMAT_XRGB8888);
	int p0 = fake_look().pictures;
	struct wl_callback *cb = wl_surface_frame(w);
	wl_callback_add_listener(cb, &frame_l, NULL);
	put(w, turn[0]);
	run(&c, 1000);
	int p = fake_look().pictures - p0;
	CHECK(p >= 45 && p <= 62, "a moving window is shown at every refresh (%d in 1 s)", p);
	CHECK(fake.dumb <= 3, "with three buffers at most (%d)", fake.dumb);

	/* Text and focus. */
	CHECK(seat_caps & WL_SEAT_CAPABILITY_KEYBOARD, "the seat has a keyboard with none attached: SDL ignores the gamepad of a window without focus (%u)", seat_caps);
	struct wl_keyboard *k = wl_seat_get_keyboard(c.seat);
	wl_keyboard_add_listener(k, &key_l, NULL);
	struct zwp_text_input_v3 *ti = zwp_text_input_manager_v3_get_text_input(c.texts, c.seat);
	zwp_text_input_v3_add_listener(ti, &text_l, NULL);
	struct zwp_input_method_v2 *im = zwp_input_method_manager_v2_get_input_method(qm.methods, qm.seat);
	zwp_input_method_v2_add_listener(im, &method_l, NULL);
	wl_display_roundtrip(qm.d);
	wl_display_roundtrip(c.d);
	CHECK(entered == 1 && keymap > 1000 && k_in, "the window has the text and the keyboard (keymap %u bytes)", keymap);
	zwp_text_input_v3_enable(ti);
	zwp_text_input_v3_set_surrounding_text(ti, "ciao", 4, 4);
	zwp_text_input_v3_commit(ti);
	wl_display_roundtrip(c.d);
	wl_display_roundtrip(qm.d);
	CHECK(on && !strcmp(around, "ciao"), "the on-screen keyboard sees the field (\"%s\")", around);
	zwp_input_method_v2_commit_string(im, "è");
	zwp_input_method_v2_delete_surrounding_text(im, 1, 0);
	zwp_input_method_v2_commit(im, dones);
	wl_display_roundtrip(qm.d);
	wl_display_roundtrip(c.d);
	CHECK(!strcmp(typed, "è") && erased == 1, "what it types arrives (\"%s\")", typed);

	/* The clipboard: foot does not start without one (2026-12-26). */
	char got[32];
	struct wl_data_device *cd = wl_data_device_manager_get_data_device(c.clips, c.seat), *qd = wl_data_device_manager_get_data_device(qm.clips, qm.seat);
	wl_data_device_add_listener(cd, &clip_l, NULL);
	struct wl_data_source *s1 = copied(&c, cd, "ciao");
	CHECK(chosen && !strcmp(offer_type, "text/plain"), "what a program copies is offered back to it");
	pasted(&c, &c, chosen, got, sizeof got);
	CHECK(!strcmp(got, "ciao"), "and pasted (\"%s\")", got);
	chosen = NULL;
	wl_data_device_add_listener(qd, &clip_l, NULL);
	wl_display_roundtrip(qm.d);
	struct wl_data_offer *o1 = chosen;
	pasted(&c, &qm, o1, got, sizeof got);
	CHECK(!strcmp(got, "ciao"), "a program that comes later gets it too (\"%s\")", got);
	struct wl_data_source *s2 = copied(&c, cd, "due");
	pasted(&c, &qm, o1, got, sizeof got);
	CHECK(called_off == 1 && !*got, "an old offer gives nothing after a new copy");
	wl_data_source_destroy(s1);
	wl_data_source_destroy(s2);
	wl_display_roundtrip(c.d);
	wl_display_roundtrip(qm.d);
	CHECK(!chosen, "what copied it ended: nothing to paste");

	/* The moving window stops. Its last picture may still be on its way: the
	 * next window, with one picture, must show all the same (2026-12-26). */
	moving = NULL;
	wl_display_roundtrip(c.d);
	/* A video: NV12 in a subsurface over one black pixel, as Moonlight. */
	struct client v = join();
	CHECK(v.nv12, "NV12 is offered to version 3 clients");
	struct wl_surface *bg = window(&v), *vid = wl_compositor_create_surface(v.comp);
	struct wl_subsurface *vs = wl_subcompositor_get_subsurface(v.subs, vid, bg);
	wl_subsurface_set_desync(vs);
	struct wp_viewport *bv = wp_viewporter_get_viewport(v.views, bg), *vv = wp_viewporter_get_viewport(v.views, vid);
	wp_viewport_set_destination(bv, FAKE_W, FAKE_H);
	wp_viewport_set_destination(vv, 320, 180);
	wl_subsurface_set_position(vs, 0, 30);
	put(bg, paint(&v, 1, 1, 0x123456, WL_SHM_FORMAT_XRGB8888));
	run(&v, 100);
	s = fake_look();
	CHECK(at(&s, 0, 0) == 0x123456 && at(&s, 319, 239) == 0x123456, "one pixel stretched over the screen");
	int fd = memfd_create("video", 0);
	if (ftruncate(fd, 1280 * 720 * 3 / 2)) return 1;
	struct zwp_linux_buffer_params_v1 *bp = zwp_linux_dmabuf_v1_create_params(v.dma);
	zwp_linux_buffer_params_v1_add(bp, fd, 0, 0, 1280, 0, 0);
	zwp_linux_buffer_params_v1_add(bp, fd, 1, 1280 * 720, 1280, 0, 0);
	struct wl_buffer *nv = zwp_linux_buffer_params_v1_create_immed(bp, 1280, 720, DRM_FORMAT_NV12, 0);
	put(vid, nv);
	run(&v, 100);
	s = fake_look();
	CHECK(s.format == DRM_FORMAT_NV12 && s.w == 1280 && s.h == 720 && s.x == 0 && s.y == 30 && s.dw == 320 && s.dh == 180, "the video goes to the display as it is (%dx%d at %d,%d %dx%d)", s.w, s.h, s.x, s.y, s.dw, s.dh);

	/* The video player: the TV's own size (half as much again here). */
	struct client f = join();
	struct wl_surface *fs = wl_compositor_create_surface(f.comp);
	struct xdg_surface *fx = xdg_wm_base_get_xdg_surface(f.wm, fs);
	struct xdg_toplevel *ft = xdg_surface_get_toplevel(fx);
	xdg_surface_add_listener(fx, &xs_l, NULL);
	xdg_toplevel_add_listener(ft, &top_l, NULL);
	xdg_toplevel_set_app_id(ft, "nuubos-video");
	wl_surface_add_listener(fs, &surf_l, NULL);
	wl_surface_commit(fs);
	wl_display_roundtrip(f.d);
	CHECK(conf_scaled == 1, "the scale comes before the size (mpv divides by it)");
	CHECK(conf_w == FAKE_W * 3 / 2 && conf_h == FAKE_H * 3 / 2, "the video player gets all the TV's lines (%dx%d)", conf_w, conf_h);
	struct zwp_linux_buffer_params_v1 *fp = zwp_linux_dmabuf_v1_create_params(f.dma);
	zwp_linux_buffer_params_v1_add(fp, memfd_create("v", 0), 0, 0, 480 * 4, 0, 0);
	put(fs, zwp_linux_buffer_params_v1_create_immed(fp, 480, 360, DRM_FORMAT_XRGB8888, 0));
	run(&f, 100);
	s = fake_look();
	CHECK(s.w == 480 && s.h == 360 && s.dw == FAKE_W && s.dh == FAKE_H && !s.x && !s.y, "and its picture fills the screen (%dx%d at %d,%d %dx%d)", s.w, s.h, s.x, s.y, s.dw, s.dh);
	wl_display_disconnect(f.d);

	/* A 30 fps game whose GPU is late now and then: every picture is shown,
	 * two refreshes each but for the late ones (God of War, 2026-12-25). */
	for (int sdl = 0; sdl < 2; sdl++) {
	const char *who = sdl ? " of SDL3, that asks for callbacks it does not wait for" : "";
	struct client h = join();
	struct wl_surface *hs = window(&h);
	if (sdl) wl_callback_add_listener(wl_surface_frame(hs), &sdl_l, hs);
	struct wl_buffer *hb[6];
	for (int i = 0; i < 6; i++) {
		struct zwp_linux_buffer_params_v1 *hp = zwp_linux_dmabuf_v1_create_params(h.dma);
		zwp_linux_buffer_params_v1_add(hp, memfd_create("h", 0), 0, 0, FAKE_W * 4, 0, 0);
		hb[i] = zwp_linux_buffer_params_v1_create_immed(hp, FAKE_W, FAKE_H, DRM_FORMAT_XRGB8888, 0);
	}
	int from = 0, drawn = 0;
	struct timespec beat;
	clock_gettime(CLOCK_MONOTONIC, &beat);
	for (int i = 0; i < 190; i++) {
		if (i == 40) { from = fake_look().pictures; memset(fake.stay, 0, sizeof fake.stay); }
		if (i >= 40) drawn++;
		if (i > 40 && i % 12 == 0) fake.late = 2;
		put(hs, hb[i % 6]);
		beat.tv_nsec += 33333333 + (i % 2 ? 5000000 : -5000000);
		if (beat.tv_nsec >= 1000000000) { beat.tv_nsec -= 1000000000; beat.tv_sec++; }
		struct timespec u;
		clock_gettime(CLOCK_MONOTONIC, &u);
		int64_t left = (beat.tv_sec - u.tv_sec) * 1000 + (beat.tv_nsec - u.tv_nsec) / 1000000;
		run(&h, left > 0 ? (int)left : 0);
	}
	int seen = fake_look().pictures - from;
	CHECK(seen >= drawn - 3, "a 30 fps game%s: no picture is lost when the GPU is late (%d of %d; 1/2/3/4 refreshes %d/%d/%d/%d)", who, seen, drawn, fake.stay[1], fake.stay[2], fake.stay[3], fake.stay[4]);
	CHECK(fake.stay[2] >= drawn * 2 / 3, "and most stay two refreshes%s (%d)", who, fake.stay[2]);
	wl_display_disconnect(h.d);
	}

	/* A 60 fps game that waits for our callback, with two pictures (RetroArch,
	 * Vulkan), slow for its first second: it gets back to every refresh. Taken
	 * for a 30 fps game it was held there for good (2026-12-26). */
	struct client g60 = join();
	struct wl_surface *gs = window(&g60);
	struct wl_buffer *gb[2];
	bool taken[2] = { false, false };
	for (int i = 0; i < 2; i++) {
		struct zwp_linux_buffer_params_v1 *gp = zwp_linux_dmabuf_v1_create_params(g60.dma);
		zwp_linux_buffer_params_v1_add(gp, memfd_create("g", 0), 0, 0, FAKE_W * 4, 0, 0);
		gb[i] = zwp_linux_buffer_params_v1_create_immed(gp, FAKE_W, FAKE_H, DRM_FORMAT_XRGB8888, 0);
		wl_buffer_add_listener(gb[i], &free_l, &taken[i]);
	}
	int first = 0;
	for (int i = 0; i < 280; i++) {
		bool wait_cb = true;
		if (i == 160) { first = fake_look().pictures; memset(fake.stay, 0, sizeof fake.stay); }
		for (int k = 0; k < 100 && taken[i % 2]; k++) run(&g60, 1);
		usleep(i < 50 ? 20000 : 9000); /* at first too slow for every refresh */
		taken[i % 2] = true;
		wl_callback_add_listener(wl_surface_frame(gs), &paced_l, &wait_cb);
		put(gs, gb[i % 2]);
		for (int k = 0; k < 100 && wait_cb; k++) run(&g60, 1);
	}
	int every = fake.stay[1];
	CHECK(every >= 100, "a 60 fps game slow at its start: back to every refresh (%d of %d; 1/2/3 refreshes %d/%d/%d)", every, fake_look().pictures - first, fake.stay[1], fake.stay[2], fake.stay[3]);
	wl_display_disconnect(g60.d);

	/* The night light. */
	struct zwlr_gamma_control_v1 *g = zwlr_gamma_control_manager_v1_get_gamma_control(qm.curves, qm.out);
	zwlr_gamma_control_v1_add_listener(g, &curve_l, NULL);
	wl_display_roundtrip(qm.d);
	uint16_t lut[768];
	for (int i = 0; i < 768; i++) lut[i] = 0x4242;
	int lf = memfd_create("lut", 0);
	if (write(lf, lut, sizeof lut) != sizeof lut) return 1;
	zwlr_gamma_control_v1_set_gamma(g, lf);
	wl_display_roundtrip(qm.d);
	CHECK(curve_size == 256 && fake.curve == 0x4242 && !curve_failed, "the night light sets the colours");
	struct zwlr_gamma_control_v1 *g2 = zwlr_gamma_control_manager_v1_get_gamma_control(qm.curves, qm.out);
	zwlr_gamma_control_v1_add_listener(g2, &curve_l, NULL);
	wl_display_roundtrip(qm.d);
	CHECK(curve_failed == 1, "one at a time");
	zwlr_gamma_control_v1_destroy(g);
	wl_display_roundtrip(qm.d);
	CHECK(fake.curve == 0, "and gives them back when it ends");

	/* Another display while a window is open. */
	struct client n = join();
	struct wl_surface *nw = window(&n);
	put(nw, paint(&n, FAKE_W, FAKE_H, 0x00112233, WL_SHM_FORMAT_XRGB8888));
	run(&n, 100);
	fake_menu(0x80800000);
	shoot(&qm, false);
	run(&qm, 100);
	CHECK(copies == 1 && copy_w == FAKE_W && copy_h == FAKE_H && copy_px[FAKE_W * FAKE_H - 1] == 0x112233, "casting: the window is copied (%dx%d %06x)", copy_w, copy_h, copy_px[1]);
	CHECK((copy_px[0] & 0xffffff) == 0x881119, "casting: the menu is on it (%06x)", copy_px[0]);
	fake_menu(0x80008000);
	shoot(&qm, false);
	run(&qm, 100);
	CHECK((copy_px[0] & 0xffffff) == 0x089119, "casting: the menu's next picture too (%06x)", copy_px[0]);
	copies = 1;
	fake.menu = 0;
	shoot(&qm, true);
	run(&qm, 100);
	CHECK(copies == 1, "casting: nothing new, nothing sent");
	put(nw, paint(&n, FAKE_W / 2, FAKE_H / 2, 0x00445566, WL_SHM_FORMAT_XRGB8888));
	run(&n, 60);
	run(&qm, 60);
	CHECK(copies == 2 && copy_px[FAKE_W * FAKE_H / 2 + FAKE_W / 2] == 0x445566 && !copy_px[0], "casting: the next picture is");
	wl_proxy_destroy((struct wl_proxy *)shoot(&qm, true));
	wl_display_flush(qm.d);
	fake_resize();
	run(&n, 100);
	CHECK(conf_w == FAKE_W && conf_h == FAKE_H / 2, "a new display: the window is told (%dx%d)", conf_w, conf_h);
	put(nw, paint(&n, FAKE_W, FAKE_H / 2, 0x00abcdef, WL_SHM_FORMAT_XRGB8888));
	run(&n, 100);
	s = fake_look();
	CHECK(s.h == FAKE_H / 2 && at(&s, 0, 0) == 0xabcdef && at(&s, 319, 119) == 0xabcdef, "and its next picture fills it (%dx%d)", s.w, s.h);
	wl_display_disconnect(n.d);

	/* Everyone leaves, the last one without a word. */
	wl_display_disconnect(v.d);
	wl_display_disconnect(c.d);
	usleep(400000);
	wl_display_roundtrip(qm.d);
	CHECK(fake.home, "the screen is nuubUI's again");
	CHECK(fake.dumb == 0 && fake.fbs == 0, "nothing is left behind (%d buffers, %d framebuffers)", fake.dumb, fake.fbs);
	CHECK(!on, "the on-screen keyboard has no field any more");
	printf(failed ? "%d FAILED\n" : "all passed\n", failed);
	return failed != 0;
}
