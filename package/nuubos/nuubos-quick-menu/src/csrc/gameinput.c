#define _GNU_SOURCE
#include "gameinput.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include "pointer-constraints-unstable-v1.h"
#include "relative-pointer-unstable-v1.h"

#define SAY(...) do { fprintf(stderr, "gameinput: " __VA_ARGS__); fputc('\n', stderr); } while (0)
#define DEVICES 16
#define PAD "nuubOS Gamepad"	/* the emulators and ports read it themselves */

struct device { char node[32]; int fd; bool keys, mouse; struct wl_event_source *source; double dx, dy; int wheel, hwheel; };

static struct wl_display *display;
static struct wl_event_loop *loop;
static struct device devices[DEVICES];
static struct wl_event_source *watch;
static int watch_fd = -1, keymap_fd = -1, screen_w, screen_h;
static uint32_t keymap_size;
static struct xkb_state *state;
static struct wl_list seats, keyboards, pointers, relatives;
static struct wl_resource *focus;
static struct wl_listener focus_gone;
static double at_x, at_y;
static int locks;	/* the pointer stays where it is */
static uint32_t down[16];
static int downs;

static uint32_t ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static bool focused(struct wl_resource *r) { return focus && wl_resource_get_client(r) == wl_resource_get_client(focus); }
static void unlink_resource(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }
static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

/* ---- events ---- */

static void modifiers(struct wl_resource *k)
{
	wl_keyboard_send_modifiers(k, wl_display_next_serial(display),
		xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED), xkb_state_serialize_mods(state, XKB_STATE_MODS_LATCHED),
		xkb_state_serialize_mods(state, XKB_STATE_MODS_LOCKED), xkb_state_serialize_layout(state, XKB_STATE_LAYOUT_EFFECTIVE));
}

static void enter_keyboard(struct wl_resource *k)
{
	struct wl_array keys;
	wl_array_init(&keys);
	for (int i = 0; i < downs; i++) { uint32_t *v = wl_array_add(&keys, sizeof *v); if (v) *v = down[i]; }
	wl_keyboard_send_enter(k, wl_display_next_serial(display), focus, &keys);
	wl_array_release(&keys);
	modifiers(k);
}

static void enter_pointer(struct wl_resource *p)
{
	wl_pointer_send_enter(p, wl_display_next_serial(display), focus, wl_fixed_from_double(at_x), wl_fixed_from_double(at_y));
	if (wl_resource_get_version(p) >= WL_POINTER_FRAME_SINCE_VERSION) wl_pointer_send_frame(p);
}

static void key(uint32_t code, bool on)
{
	struct wl_resource *k;
	int i;
	if (!state) return;
	for (i = 0; i < downs && down[i] != code; i++) { }
	if (on && i == downs && downs < 16) down[downs++] = code;
	if (!on && i < downs) down[i] = down[--downs];
	bool mods = xkb_state_update_key(state, code + 8, on ? XKB_KEY_DOWN : XKB_KEY_UP);
	wl_resource_for_each(k, &keyboards) {
		if (!focused(k)) continue;
		wl_keyboard_send_key(k, wl_display_next_serial(display), ms(), code, on);
		if (mods) modifiers(k);
	}
}

static void button(uint32_t code, bool on)
{
	struct wl_resource *p;
	wl_resource_for_each(p, &pointers) {
		if (!focused(p)) continue;
		wl_pointer_send_button(p, wl_display_next_serial(display), ms(), code, on);
		if (wl_resource_get_version(p) >= WL_POINTER_FRAME_SINCE_VERSION) wl_pointer_send_frame(p);
	}
}

static void moved(struct device *d)
{
	struct wl_resource *p;
	uint64_t us = (uint64_t)ms() * 1000;
	bool still = locks > 0;
	if (!still) {
		at_x += d->dx; at_y += d->dy;
		at_x = at_x < 0 ? 0 : at_x > screen_w - 1 ? screen_w - 1 : at_x;
		at_y = at_y < 0 ? 0 : at_y > screen_h - 1 ? screen_h - 1 : at_y;
	}
	if (d->dx || d->dy) wl_resource_for_each(p, &relatives)
		if (focused(p)) zwp_relative_pointer_v1_send_relative_motion(p, (uint32_t)(us >> 32), (uint32_t)us,
			wl_fixed_from_double(d->dx), wl_fixed_from_double(d->dy), wl_fixed_from_double(d->dx), wl_fixed_from_double(d->dy));
	wl_resource_for_each(p, &pointers) {
		int v = wl_resource_get_version(p);
		if (!focused(p)) continue;
		if ((d->dx || d->dy) && !still) wl_pointer_send_motion(p, ms(), wl_fixed_from_double(at_x), wl_fixed_from_double(at_y));
		for (int a = 0; a < 2; a++) {
			int n = a ? d->hwheel : -d->wheel;
			if (!n) continue;
			if (v >= WL_POINTER_AXIS_DISCRETE_SINCE_VERSION) wl_pointer_send_axis_discrete(p, (uint32_t)a, n);
			wl_pointer_send_axis(p, ms(), (uint32_t)a, wl_fixed_from_int(n * 15));
		}
		if (v >= WL_POINTER_FRAME_SINCE_VERSION) wl_pointer_send_frame(p);
	}
	d->dx = d->dy = 0;
	d->wheel = d->hwheel = 0;
}

/* ---- devices ---- */

static void capabilities(struct wl_resource *seat)
{
	/* Always a keyboard, also with none attached: its focus is how a program
	 * knows that its window is the one in use, and SDL ignores the gamepad of
	 * a window without it (KOReader, 2026-12-27). */
	uint32_t caps = WL_SEAT_CAPABILITY_KEYBOARD;
	for (int i = 0; i < DEVICES; i++) if (devices[i].fd >= 0 && devices[i].mouse) caps |= WL_SEAT_CAPABILITY_POINTER;
	wl_seat_send_capabilities(seat, caps);
}

static void tell(void) { struct wl_resource *s; wl_resource_for_each(s, &seats) capabilities(s); }

static void drop_device(struct device *d)
{
	if (d->fd < 0) return;
	wl_event_source_remove(d->source);
	close(d->fd);
	d->fd = -1;
	/* What it held is let go, or a key would repeat forever. */
	if (d->keys) while (downs) key(down[0], false);
}

static int on_device(int fd, uint32_t mask, void *data)
{
	struct device *d = data;
	struct input_event e[32];
	ssize_t n;
	while ((n = read(fd, e, sizeof e)) > 0)
		for (size_t i = 0; i < (size_t)n / sizeof *e; i++) {
			if (e[i].type == EV_REL) {
				if (e[i].code == REL_X) d->dx += e[i].value;
				if (e[i].code == REL_Y) d->dy += e[i].value;
				if (e[i].code == REL_WHEEL) d->wheel += e[i].value;
				if (e[i].code == REL_HWHEEL) d->hwheel += e[i].value;
			} else if (e[i].type == EV_SYN && (d->dx || d->dy || d->wheel || d->hwheel)) moved(d);
			else if (e[i].type == EV_KEY && e[i].value != 2) {
				if (e[i].code >= BTN_LEFT && e[i].code <= BTN_TASK) button(e[i].code, e[i].value);
				else if (e[i].code < BTN_MISC) key(e[i].code, e[i].value);
			}
		}
	if ((n < 0 && errno != EAGAIN) || (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR))) { drop_device(d); tell(); }
	return 0;
}

static bool has(const unsigned long *bits, int n) { return bits[n / (8 * sizeof *bits)] >> (n % (8 * sizeof *bits)) & 1; }

static void add_device(const char *node)
{
	unsigned long keys[KEY_CNT / (8 * sizeof(long)) + 1] = { 0 }, rel[1] = { 0 };
	char path[64], name[80] = "";
	struct device *d = NULL;
	if (strncmp(node, "event", 5) || strlen(node) >= sizeof d->node) return;
	for (int i = 0; i < DEVICES; i++) {
		if (devices[i].fd >= 0 && !strcmp(devices[i].node, node)) return;
		if (devices[i].fd < 0 && !d) d = &devices[i];
	}
	snprintf(path, sizeof path, "/dev/input/%s", node);
	int fd = d ? open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
	if (fd < 0) return;
	ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
	ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel);
	bool k = has(keys, KEY_ENTER) && has(keys, KEY_ESC), m = has(keys, BTN_LEFT) && has(rel, REL_X);
	if ((!k && !m) || !strcmp(name, PAD)) { close(fd); return; }
	*d = (struct device){ .fd = fd, .keys = k, .mouse = m };
	strcpy(d->node, node);
	d->source = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, on_device, d);
	SAY("%s: %s%s%s", node, name, k ? ", keyboard" : "", m ? ", mouse" : "");
}

static int on_watch(int fd, uint32_t mask, void *data)
{
	_Alignas(struct inotify_event) char b[1024];
	ssize_t n;
	(void)mask; (void)data;
	while ((n = read(fd, b, sizeof b)) > 0)
		for (char *p = b; p < b + n; p += sizeof(struct inotify_event) + ((struct inotify_event *)p)->len)
			if (((struct inotify_event *)p)->len) add_device(((struct inotify_event *)p)->name);
	tell();
	return 0;
}

/* The first client with a seat opens the devices, the last one closes them. */
static void open_devices(void)
{
	if (watch_fd >= 0) return;
	if (!state) {
		struct xkb_context *c = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
		struct xkb_keymap *m = c ? xkb_keymap_new_from_names(c, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
		char *text = m ? xkb_keymap_get_as_string(m, XKB_KEYMAP_FORMAT_TEXT_V1) : NULL;
		if (text) {
			keymap_size = (uint32_t)strlen(text) + 1;
			keymap_fd = memfd_create("keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
			if (write(keymap_fd, text, keymap_size) == (ssize_t)keymap_size) {
				fcntl(keymap_fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
				state = xkb_state_new(m);
			}
			free(text);
		}
		xkb_keymap_unref(m);
		xkb_context_unref(c);
		if (!state) SAY("no keymap: no keyboard");
	}
	watch_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	inotify_add_watch(watch_fd, "/dev/input", IN_CREATE | IN_ATTRIB);
	watch = wl_event_loop_add_fd(loop, watch_fd, WL_EVENT_READABLE, on_watch, NULL);
	DIR *dir = opendir("/dev/input");
	struct dirent *e;
	while (dir && (e = readdir(dir))) add_device(e->d_name);
	if (dir) closedir(dir);
}

static void seat_gone(struct wl_resource *r)
{
	wl_list_remove(wl_resource_get_link(r));
	if (!wl_list_empty(&seats)) return;
	for (int i = 0; i < DEVICES; i++) drop_device(&devices[i]);
	if (watch_fd < 0) return;
	wl_event_source_remove(watch);
	close(watch_fd);
	watch_fd = -1;
}

/* ---- wl_seat ---- */

static const struct wl_keyboard_interface keyboard_impl = { destroy };
static void set_cursor(struct wl_client *c, struct wl_resource *r, uint32_t serial, struct wl_resource *s, int32_t x, int32_t y) { (void)c; (void)r; (void)serial; (void)s; (void)x; (void)y; }
static const struct wl_pointer_interface pointer_impl = { set_cursor, destroy };

static void get_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *p = wl_resource_create(c, &wl_pointer_interface, wl_resource_get_version(r), id);
	if (!p) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(p, &pointer_impl, NULL, unlink_resource);
	wl_list_insert(&pointers, wl_resource_get_link(p));
	if (focused(p)) enter_pointer(p);
}

static void get_keyboard(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *k = wl_resource_create(c, &wl_keyboard_interface, wl_resource_get_version(r), id);
	if (!k) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(k, &keyboard_impl, NULL, unlink_resource);
	wl_list_insert(&keyboards, wl_resource_get_link(k));
	if (!state) return;
	wl_keyboard_send_keymap(k, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, keymap_fd, keymap_size);
	if (wl_resource_get_version(k) >= WL_KEYBOARD_REPEAT_INFO_SINCE_VERSION) wl_keyboard_send_repeat_info(k, 25, 600);
	if (focused(k)) enter_keyboard(k);
}

static void get_touch(struct wl_client *c, struct wl_resource *r, uint32_t id) { (void)c; (void)id; wl_resource_post_error(r, WL_SEAT_ERROR_MISSING_CAPABILITY, "no touch screen"); }
static const struct wl_seat_interface seat_impl = { get_pointer, get_keyboard, get_touch, destroy };

static void bind_seat(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, (int)v, id);
	(void)d;
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &seat_impl, NULL, seat_gone);
	wl_list_insert(&seats, wl_resource_get_link(r));
	open_devices();
	capabilities(r);
	if (v >= WL_SEAT_NAME_SINCE_VERSION) wl_seat_send_name(r, "seat0");
}

/* ---- relative motion and locks: mouse look ---- */

static const struct zwp_relative_pointer_v1_interface relative_impl = { destroy };
static void get_relative(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *pointer)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_relative_pointer_v1_interface, wl_resource_get_version(r), id);
	(void)pointer;
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &relative_impl, NULL, unlink_resource);
	wl_list_insert(&relatives, wl_resource_get_link(n));
}
static const struct zwp_relative_pointer_manager_v1_interface relatives_impl = { destroy, get_relative };

static void lock_gone(struct wl_resource *r) { (void)r; locks--; }
static void lock_hint(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y) { (void)c; (void)r; (void)x; (void)y; }
static void lock_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) { (void)c; (void)r; (void)region; }
static const struct zwp_locked_pointer_v1_interface lock_impl = { destroy, lock_hint, lock_region };
static const struct zwp_confined_pointer_v1_interface confine_impl = { destroy, lock_region };

static void lock_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *s, struct wl_resource *p, struct wl_resource *region, uint32_t life)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_locked_pointer_v1_interface, wl_resource_get_version(r), id);
	(void)s; (void)p; (void)region; (void)life;
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &lock_impl, NULL, lock_gone);
	locks++;
	zwp_locked_pointer_v1_send_locked(n);
}

/* The window is the screen: the pointer never leaves it anyway. */
static void confine_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *s, struct wl_resource *p, struct wl_resource *region, uint32_t life)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_confined_pointer_v1_interface, wl_resource_get_version(r), id);
	(void)s; (void)p; (void)region; (void)life;
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &confine_impl, NULL, NULL);
	zwp_confined_pointer_v1_send_confined(n);
}
static const struct zwp_pointer_constraints_v1_interface constraints_impl = { destroy, lock_pointer, confine_pointer };

static void bind_plain(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	bool rel = d;
	struct wl_resource *r = wl_resource_create(c, rel ? &zwp_relative_pointer_manager_v1_interface : &zwp_pointer_constraints_v1_interface, (int)v, id);
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, rel ? (const void *)&relatives_impl : (const void *)&constraints_impl, NULL, NULL);
}

/* ---- focus ---- */

static void on_focus_gone(struct wl_listener *l, void *data)
{
	(void)data;
	focus = NULL;
	wl_list_remove(&l->link);
	wl_list_init(&l->link);
}

void input_focus(struct wl_resource *surface)
{
	struct wl_resource *r;
	if (surface == focus) return;
	if (focus) {
		wl_resource_for_each(r, &keyboards) if (focused(r)) wl_keyboard_send_leave(r, wl_display_next_serial(display), focus);
		wl_resource_for_each(r, &pointers) if (focused(r)) wl_pointer_send_leave(r, wl_display_next_serial(display), focus);
	}
	wl_list_remove(&focus_gone.link);
	wl_list_init(&focus_gone.link);
	focus = surface;
	if (!focus) return;
	wl_resource_add_destroy_listener(focus, &focus_gone);
	if (state) wl_resource_for_each(r, &keyboards) if (focused(r)) enter_keyboard(r);
	wl_resource_for_each(r, &pointers) if (focused(r)) enter_pointer(r);
}

void input_size(int width, int height)
{
	screen_w = width; screen_h = height;
	if (at_x > width) at_x = width;
	if (at_y > height) at_y = height;
}

void input_start(struct wl_display *d, int width, int height)
{
	display = d;
	loop = wl_display_get_event_loop(d);
	screen_w = width; screen_h = height;
	at_x = width / 2.0; at_y = height / 2.0;
	for (int i = 0; i < DEVICES; i++) devices[i].fd = -1;
	wl_list_init(&seats); wl_list_init(&keyboards); wl_list_init(&pointers); wl_list_init(&relatives);
	focus_gone.notify = on_focus_gone;
	wl_list_init(&focus_gone.link);
	wl_global_create(d, &wl_seat_interface, 5, NULL, bind_seat);
	wl_global_create(d, &zwp_relative_pointer_manager_v1_interface, 1, (void *)1, bind_plain);
	wl_global_create(d, &zwp_pointer_constraints_v1_interface, 1, NULL, bind_plain);
}
