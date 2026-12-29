#define _GNU_SOURCE
#include "screen.h"
#include "screenflat.h"
#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <linux/netlink.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define SAY(...) do { fprintf(stderr, "screen: " __VA_ARGS__); fputc('\n', stderr); } while (0)

#ifndef CONF
#define CONF "/state/config/nuubos.conf"
#endif
#ifndef PLUG_SOCKET	/* the host test has its own */
#define PLUG_SOCKET socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT)
#define PLUG_BIND bind
#endif
/* A TV gets at most this many lines, and pictures of at most UI_LINES that
 * its planes scale up (as on labwc: NUUBOS_CLIENT_MAX_LINES). */
#define TV_LINES 1080
#define UI_LINES 720

/* The menu's picture waits for a moving game's next one, to share its commit;
 * this long at most. */
#define SHARE_US 25000
/* A plug going in touches more than once and a TV that gets a new signal may
 * go away for a moment: it is there once it stays, and right after a change it
 * is gone only when it does not come back. */
#define PLUG_STEADY_MS 300
#define PLUG_READS 5
#define PLUG_FRESH_US 6000000
#define PLUG_BACK_MS 2000
#define PLUG_WAKE_MS 4000	/* the same after a sleep: the TV wakes up too */
#ifndef ASLEEP_US	/* the host test has its own */
#define ASLEEP_US() (clock_us(CLOCK_BOOTTIME) - clock_us(CLOCK_MONOTONIC))
#endif
/* At the start, for the splash to let the display go. */
#define MASTER_WAIT_MS 3000
#define MOVING_US 50000

struct layer {
	uint32_t plane, p_fb, p_crtc, p_src[4], p_dst[4], p_z;	/* p_z 0: stays as it is */
	uint32_t want, flying, shown;
	int width, height;	/* of want */
	int x, y, w, h;		/* where; w 0: in the middle, not scaled */
	uint32_t format;
	bool empty;
	int64_t asked;
	struct screen_pic sent, on;	/* flying's and shown's */
};

/* A connected display, and how it is driven. */
struct out { uint32_t conn, crtc; int pipe, turn; bool tv, bad, told; drmModeModeInfo mode; int mm_w, mm_h; }; /* told: the TV said who it is (EDID) */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t done;
static struct layer base, menu;
static int card = -1, fence = -1, wake = -1, event[2] = { -1, -1 }, owner = SCREEN_HOME;
static uint32_t crtc, p_out, p_curve, curve, old_curve;
static int curve_size;
static bool curve_want;
static bool menu_off, menu_leaving;	/* wanted, on its way */
static uint32_t formats[64];
static int nformats;
static int width, height, refresh;	/* of the pictures; the planes scale them to the mode */
static struct out now;
static uint64_t top_z;
/* The panel's primary plane neither scales nor reads video; the one below it
 * does both and takes its place for such pictures. */
static struct layer spare;
static bool on_spare, to_spare, base_scales, menu_scales;
/* One plane only: what is on it is the picture itself or, with a menu or a
 * picture the plane cannot show as it is, a copy of ours (screenflat.c). */
static bool flat, mixed, plane_scales;
static bool copied;	/* the copy on the display is of the pictures shown: neither has to be read whole again */
static struct { uint32_t fb, base, menu; int64_t base_asked, menu_asked; } ready;	/* made, not taken yet */
static uint32_t spare_formats[64];
static int nspare;
static uint32_t lit_fb;			/* the mode was set with it */
static int lit_w, lit_h;
static int watch_fd = -1;
static bool watching;
static uint64_t changes, menu_changes;
static uint32_t black, black_handle;	/* on the display until its first picture */
static bool moving;			/* between two displays: no commits */
static volatile sig_atomic_t leaving;	/* SIGUSR2: the picture stays, the display is another's */
static bool left;
static int64_t base_at, retry_at;
static bool taken, handing;	/* the new owner has shown nothing yet; its first picture is on its way */

static int64_t clock_us(clockid_t c)
{
	struct timespec t;
	clock_gettime(c, &t);
	return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
static int64_t now_us(void) { return clock_us(CLOCK_MONOTONIC); }

static void ring(int fd)
{
	uint64_t one = 1;
	if (write(fd, &one, sizeof one) < 0) { /* already readable */ }
}

/* Upright rectangle to the panel's own pixels, see screen_turned(). W, H:
 * upright size of the whole. */
static void turn_rect(int t, int64_t W, int64_t H, int64_t r[4])
{
	int64_t x = r[0], y = r[1], w = r[2], h = r[3];
	if (t == 1) { r[0] = y; r[1] = W - x - w; }
	if (t == 2) { r[0] = W - x - w; r[1] = H - y - h; }
	if (t == 3) { r[0] = H - y - h; r[1] = x; }
	if (t & 1) { r[2] = h; r[3] = w; }
}

static bool listed(const uint32_t *f, int n, uint32_t format)
{
	for (int i = 0; i < n; i++) if (f[i] == format) return true;
	return false;
}

static struct screen_pic pic(const struct layer *l)
{
	return (struct screen_pic){ l->want, l->format, l->width, l->height, l->x, l->y, l->w, l->h, l->empty };
}

/* The part s of the picture and its place d on the display, both in the panel's
 * own pixels. */
static void place(const struct screen_pic *p, bool fits, int64_t s[4], int64_t d[4])
{
	int64_t mw = now.mode.hdisplay, mh = now.mode.vdisplay;
	int turn = now.turn;
	if (turn & 1) { int64_t x = mw; mw = mh; mh = x; }
	screen_place(p, width, height, turn, fits, s, d);
	/* From the pictures' pixels to the mode's: both edges, so that what
	 * fills the picture fills the screen. */
	int64_t x0 = d[0] * mw / width, y0 = d[1] * mh / height;
	d[2] = (d[0] + d[2]) * mw / width - x0;
	d[3] = (d[1] + d[3]) * mh / height - y0;
	d[0] = x0; d[1] = y0;
	turn_rect(turn, turn & 1 ? p->height : p->width, turn & 1 ? p->width : p->height, s);
	turn_rect(turn, mw, mh, d);
}

static void put(drmModeAtomicReq *q, struct layer *l)
{
	struct screen_pic p = pic(l);
	int64_t s[4], d[4];
	place(&p, l == &menu ? menu_scales : base_scales, s, d);
	bool scaled = d[2] != s[2] || d[3] != s[3];
	uint32_t plane = l->plane;
	if (l == &base && spare.plane) {
		to_spare = scaled || !listed(formats, nformats, l->format);
		if (to_spare) plane = spare.plane;
		if (to_spare != on_spare) {
			drmModeAtomicAddProperty(q, to_spare ? l->plane : spare.plane, l->p_fb, 0);
			drmModeAtomicAddProperty(q, to_spare ? l->plane : spare.plane, l->p_crtc, 0);
		}
	}
	drmModeAtomicAddProperty(q, plane, l->p_fb, l->want);
	drmModeAtomicAddProperty(q, plane, l->p_crtc, crtc);
	if (l->p_z) drmModeAtomicAddProperty(q, plane, l->p_z, top_z);
	for (int i = 0; i < 4; i++) {
		drmModeAtomicAddProperty(q, plane, l->p_src[i], (uint64_t)s[i] << 16);
		drmModeAtomicAddProperty(q, plane, l->p_dst[i], (uint64_t)d[i]);
	}
}

/* Locked. Sends what is wanted unless a commit is on its way. */
/* Pictures more than a refresh and a half after the one before (screen_late). */
#define LATE_US 25000
static int64_t base_shown_at;
static int base_late;

/* What the only plane gets: false when it can stay as it is. *fb 0: failed. */
static bool flat_put(drmModeAtomicReq *q, uint32_t *fb)
{
	struct screen_pic b = base.want ? pic(&base) : base.shown ? base.on : (struct screen_pic){ 0 };
	struct screen_pic m = menu.want ? pic(&menu) : menu.shown && !menu_off ? menu.on : (struct screen_pic){ .empty = true };
	struct flat_pic below = { .fb = b.fb, .format = b.format }, top = { .fb = m.fb, .format = m.format };
	bool straight = m.empty && b.fb;
	if (b.fb) {
		place(&b, true, below.s, below.d);
		straight = straight && listed(formats, nformats, b.format) && (plane_scales || (below.s[2] == below.d[2] && below.s[3] == below.d[3]));
	}
	if (m.empty && !base.want && (straight || !b.fb) && !mixed) return false;
	*fb = b.fb;
	if (!straight) {
		if (!m.empty) place(&m, true, top.s, top.d);
		if (!ready.fb || ready.base != b.fb || ready.menu != (m.empty ? 0 : m.fb) || ready.base_asked != base.asked || ready.menu_asked != menu.asked) {
			ready.fb = flat_mix(card, now.mode.hdisplay, now.mode.vdisplay, &below, base.want || !copied, m.empty ? NULL : &top, menu.want || !copied);
			copied = false;
			ready.base = b.fb; ready.menu = m.empty ? 0 : m.fb;
			ready.base_asked = base.asked; ready.menu_asked = menu.asked;
		}
		*fb = ready.fb;
		below = (struct flat_pic){ .s = { 0, 0, now.mode.hdisplay, now.mode.vdisplay }, .d = { 0, 0, now.mode.hdisplay, now.mode.vdisplay } };
	}
	drmModeAtomicAddProperty(q, base.plane, base.p_fb, *fb);
	drmModeAtomicAddProperty(q, base.plane, base.p_crtc, crtc);
	for (int i = 0; i < 4; i++) {
		drmModeAtomicAddProperty(q, base.plane, base.p_src[i], (uint64_t)below.s[i] << 16);
		drmModeAtomicAddProperty(q, base.plane, base.p_dst[i], (uint64_t)below.d[i]);
	}
	return true;
}

/* An empty menu over a picture that is there already: nothing to send. */
static void flat_done(void)
{
	if (menu.want) { menu.on = pic(&menu); menu.shown = menu.want; menu.want = 0; menu_changes++; changes++; if (watching) ring(watch_fd); }
	if (menu_off) { menu.shown = 0; menu_off = false; flat_free(card); }
	pthread_cond_broadcast(&done);
}

static void kick(void)
{
	int64_t t = now_us();
	int out = -1;
	if (leaving || moving || fence >= 0 || (!base.want && !menu.want && !curve_want && !menu_off) || t < retry_at) return;
	if (!base.want && menu.want && t - base_at < MOVING_US && t - menu.asked < SHARE_US) return;
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	uint32_t one = 0;
	if (flat) {
		bool send = flat_put(q, &one);
		if (!send && !curve_want) { drmModeAtomicFree(q); flat_done(); return; }
		if (send && !one) {
			/* No memory for the copy, or a picture we cannot read. */
			SAY("no picture with the menu in it");
			drmModeAtomicFree(q);
			base.want = menu.want = 0;
			menu_off = false;
			ring(event[owner]);
			pthread_cond_broadcast(&done);
			return;
		}
	}
	else if (base.want) put(q, &base);
	if (flat) { /* in it already */ }
	else if (menu.want) put(q, &menu);
	else if (menu_off) {
		drmModeAtomicAddProperty(q, menu.plane, menu.p_fb, 0);
		drmModeAtomicAddProperty(q, menu.plane, menu.p_crtc, 0);
	}
	if (curve_want) drmModeAtomicAddProperty(q, crtc, p_curve, curve);
	drmModeAtomicAddProperty(q, crtc, p_out, (uint64_t)(uintptr_t)&out);
	int rc = drmModeAtomicCommit(card, q, DRM_MODE_ATOMIC_NONBLOCK, NULL);
	drmModeAtomicFree(q);
	if (rc == -EBUSY) { retry_at = t + 1000; return; }
	if (rc) {
		SAY("commit (base %u, menu %u): %s", base.want, menu.want, strerror(-rc));
		base.want = menu.want = 0;
		curve_want = menu_off = false;
		ready.fb = 0;
		ring(event[owner]);
		pthread_cond_broadcast(&done);
		return;
	}
	if (one) {
		mixed = one == ready.fb;
		if (mixed) flat_sent();
		copied = mixed;
		ready.fb = 0;
	}
	if (base.want) { base.sent = pic(&base); on_spare = to_spare; base.flying = base.want; base.want = 0; base_at = t; handing = taken; taken = false; }
	if (menu.want) { menu.sent = pic(&menu); menu.flying = menu.want; menu.want = 0; }
	else menu_leaving = menu_off;
	menu_off = false;
	if (curve_want) {
		if (old_curve) drmModeDestroyPropertyBlob(card, old_curve);
		old_curve = 0;
		curve_want = false;
	}
	fence = out;
}

static void drop_black(void)
{
	if (!black) return;
	drmModeRmFB(card, black);
	drmModeDestroyDumbBuffer(card, black_handle);
	black = 0;
}

static void *run(void *arg)
{
	(void)arg;
	pthread_setname_np(pthread_self(), "screen");
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -10);
	pthread_mutex_lock(&lock);
	for (;;) {
		int64_t t = now_us(), until = -1;
		kick();
		if (leaving && !left && fence < 0) {
			left = true;
			drmDropMaster(card);
			SAY("the display is free, its picture stays");
		}
		if (!leaving && fence < 0 && (base.want || menu.want || curve_want || menu_off)) {
			until = retry_at > t ? retry_at : menu.want ? menu.asked + SHARE_US : t + 1000;
			if (until <= t) until = t + 1000;
		}
		struct pollfd p[2] = { { .fd = wake, .events = POLLIN }, { .fd = fence, .events = POLLIN } };
		pthread_mutex_unlock(&lock);
		poll(p, 2, until < 0 ? -1 : (int)((until - t + 999) / 1000));
		uint64_t n;
		if (p[0].revents && read(wake, &n, sizeof n) < 0) { /* nothing to read */ }
		pthread_mutex_lock(&lock);
		if (p[1].fd >= 0 && p[1].revents) {
			bool moved = base.flying;
			close(fence);
			fence = -1;
			if (base.flying || menu.flying) changes++;
			if (base.flying) {
				base.on = base.sent; base.shown = base.flying; base.flying = 0;
				t = now_us();
				if (base_shown_at && t - base_shown_at > LATE_US) base_late++;
				base_shown_at = t;
			}
			if (menu.flying) { menu.on = menu.sent; menu.shown = menu.flying; menu.flying = 0; menu_changes++; }
			if (menu_leaving) { menu.shown = 0; menu_leaving = false; if (flat && !mixed) flat_free(card); }
			if (watching) ring(watch_fd);
			if (moved) drop_black();
			/* The other one only when its last picture has just left the
			 * screen: Home must not wake at every frame of a game. */
			if (moved) ring(event[owner]);
			if (moved && handing) { ring(event[!owner]); handing = false; }
			pthread_cond_broadcast(&done);
		}
	}
	return NULL;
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

static bool usable(const drmModePlane *p, int pipe)
{
	if (!(p->possible_crtcs & (1u << pipe))) return false;
	for (uint32_t i = 0; i < p->count_formats; i++) if (p->formats[i] == DRM_FORMAT_ARGB8888) return true;
	return false;
}

static int hertz(const drmModeModeInfo *m)
{
	int64_t r = m->clock * 1000000LL / m->htotal / m->vtotal;
	return (int)(m->flags & DRM_MODE_FLAG_INTERLACE ? r * 2 : r);
}

/* Settings > TV Signal: 480i or 576i for a CRT TV behind an adapter. */
static const char *tv_signal(void)
{
	static char want[16];
	char line[256];
	FILE *f = fopen(CONF, "re");
	want[0] = 0;
	while (f && fgets(line, sizeof line, f)) {
		if (strncmp(line, "HDMI_TV_SIGNAL=", 15)) continue;
		line[strcspn(line, "\r\n")] = 0;
		snprintf(want, sizeof want, "%s", !strcmp(line + 15, "480i") ? "720x480i" : !strcmp(line + 15, "576i") ? "720x576i" : "");
	}
	if (f) fclose(f);
	return want;
}

/* Square pixels (16:9 or 4:3), not the anamorphic 720x480 and 720x576. */
static bool square(const drmModeModeInfo *m)
{
	return abs(m->hdisplay * 9 - m->vdisplay * 16) <= m->vdisplay * 9 / 100 || m->hdisplay * 3 == m->vdisplay * 4;
}

/* The policy of nuubos-wl-output-apply: the TV's preferred mode up to TV_LINES,
 * else the best below it: square pixels, tallest, widest, nearest refresh. */
static drmModeModeInfo tv_mode(const drmModeConnector *c)
{
	const drmModeModeInfo *m = c->modes, *pref = NULL, *best = NULL;
	const char *want = tv_signal();
	int n = c->count_modes;
	for (int i = 0; *want && i < n; i++) if (!strcmp(m[i].name, want)) return m[i];
	for (int i = 0; i < n; i++) if (m[i].type & DRM_MODE_TYPE_PREFERRED && !(m[i].flags & DRM_MODE_FLAG_INTERLACE)) { pref = &m[i]; break; }
	for (int i = 0; i < n && !pref; i++) if (!(m[i].flags & DRM_MODE_FLAG_INTERLACE)) pref = &m[i];
	if (!pref) return m[0];
	if (pref->vdisplay <= TV_LINES) return *pref;
	for (int i = 0; i < n; i++) {
		const drmModeModeInfo *a = &m[i];
		if (a->vdisplay > TV_LINES || a->flags & DRM_MODE_FLAG_INTERLACE) continue;
		if (best && square(a) != square(best)) { if (square(a)) best = a; continue; }
		if (!best || a->vdisplay > best->vdisplay || (a->vdisplay == best->vdisplay && (a->hdisplay > best->hdisplay ||
		    (a->hdisplay == best->hdisplay && abs(hertz(a) - hertz(pref)) < abs(hertz(best) - hertz(pref)))))) best = a;
	}
	return best ? *best : *pref;
}

/* How the panel is mounted, as wlroots and the splash read it: the RG28XX's
 * is on its side. */
static int turn_of(uint32_t conn)
{
	drmModeObjectProperties *all = drmModeObjectGetProperties(card, conn, DRM_MODE_OBJECT_CONNECTOR);
	int t = 0;
	for (uint32_t i = 0; all && i < all->count_props; i++) {
		drmModePropertyRes *p = drmModeGetProperty(card, all->props[i]);
		if (p && !strcmp(p->name, "panel orientation"))
			for (int e = 0; e < p->count_enums; e++) {
				if (p->enums[e].value != all->prop_values[i]) continue;
				t = !strcmp(p->enums[e].name, "Left Side Up") ? 1 : !strcmp(p->enums[e].name, "Upside Down") ? 2 : !strcmp(p->enums[e].name, "Right Side Up") ? 3 : 0;
			}
		drmModeFreeProperty(p);
	}
	drmModeFreeObjectProperties(all);
	return t;
}

/* The display to use: a TV if there is one, else the panel. probe: asks the
 * TV for its modes (~0.1 s), else what the kernel knows already. */
static bool choose(struct out *o, bool probe)
{
	drmModeRes *r = drmModeGetResources(card);
	bool found = false;
	for (int i = 0; r && i < r->count_connectors; i++) {
		drmModeConnector *c = probe ? NULL : drmModeGetConnectorCurrent(card, r->connectors[i]);
		if (!c || c->connection == DRM_MODE_UNKNOWNCONNECTION || (c->connection == DRM_MODE_CONNECTED && !c->count_modes)) {
			drmModeFreeConnector(c);
			c = drmModeGetConnector(card, r->connectors[i]);
		}
		bool tv = c && (c->connector_type == DRM_MODE_CONNECTOR_HDMIA || c->connector_type == DRM_MODE_CONNECTOR_HDMIB);
		if (!c || c->connection != DRM_MODE_CONNECTED || !c->count_modes || (found && !tv)) { drmModeFreeConnector(c); continue; }
		uint32_t possible = 0;
		for (int e = 0; e < c->count_encoders; e++) {
			drmModeEncoder *n = drmModeGetEncoder(card, c->encoders[e]);
			if (n) possible |= n->possible_crtcs;
			drmModeFreeEncoder(n);
		}
		/* A TV where its planes scale, away from the panel: the last one. */
		int pipe = -1;
		for (int p = 0; p < r->count_crtcs; p++) if (possible & (1u << p) && (pipe < 0 || tv)) pipe = p;
		if (pipe >= 0) {
			uint64_t bad = 0, edid = 0;
			prop(c->connector_id, DRM_MODE_OBJECT_CONNECTOR, "link-status", &bad);
			prop(c->connector_id, DRM_MODE_OBJECT_CONNECTOR, "EDID", &edid);
			*o = (struct out){ c->connector_id, r->crtcs[pipe], pipe, tv ? 0 : turn_of(c->connector_id), tv, bad, edid != 0, c->modes[0], (int)c->mmWidth, (int)c->mmHeight };
			for (int m = 0; m < c->count_modes; m++) if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { o->mode = c->modes[m]; break; }
			if (tv) o->mode = tv_mode(c);
			found = true;
		}
		drmModeFreeConnector(c);
	}
	drmModeFreeResources(r);
	return found;
}

/* The pictures' size on this display. */
static void sized(const struct out *o, int *w, int *h)
{
	*w = o->turn & 1 ? o->mode.vdisplay : o->mode.hdisplay;
	*h = o->turn & 1 ? o->mode.hdisplay : o->mode.vdisplay;
	if (o->tv && *h > UI_LINES) { *w = (*w * UI_LINES / *h + 1) & ~1; *h = UI_LINES; }
}

static void others_off(uint32_t but)
{
	drmModeRes *r = drmModeGetResources(card);
	for (int i = 0; r && i < r->count_crtcs; i++) {
		drmModeCrtc *c = r->crtcs[i] == but ? NULL : drmModeGetCrtc(card, r->crtcs[i]);
		if (c && c->mode_valid) drmModeSetCrtc(card, c->crtc_id, 0, 0, 0, NULL, 0, NULL);
		drmModeFreeCrtc(c);
	}
	drmModeFreeResources(r);
}

/* Lights o with fb, or with black when the pictures have another size. The
 * two displays share a clock (platform.md): a TV first, then the panel off;
 * the other way round for the panel. */
static bool light(const struct out *o, uint32_t fb, int w, int h)
{
	drmModeModeInfo mode = o->mode;
	uint32_t conn = o->conn, pitch;
	uint64_t size;
	uint32_t was = black, was_handle = black_handle;
	black = 0;
	if (!fb || w != mode.hdisplay || h != mode.vdisplay) {
		if (drmModeCreateDumbBuffer(card, mode.hdisplay, mode.vdisplay, 32, 0, &black_handle, &pitch, &size)) return false;
		if (drmModeAddFB(card, mode.hdisplay, mode.vdisplay, 24, 32, pitch, black_handle, &black)) {
			drmModeDestroyDumbBuffer(card, black_handle);
			black = 0;
			return false;
		}
		fb = black;
	}
	if (!o->tv) others_off(o->crtc);
	if (drmModeSetCrtc(card, o->crtc, fb, 0, 0, &conn, 1, &mode)) { SAY("%s: %s", mode.name, strerror(errno)); return false; }
	if (o->tv) others_off(o->crtc);
	lit_fb = fb; lit_w = mode.hdisplay; lit_h = mode.vdisplay;
	/* Only now: removing the one on screen would turn its display off. */
	if (was) { drmModeRmFB(card, was); drmModeDestroyDumbBuffer(card, was_handle); }
	return true;
}

static void name_props(struct layer *l)
{
	static const char *src[] = { "SRC_X", "SRC_Y", "SRC_W", "SRC_H" }, *dst[] = { "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };
	l->p_fb = prop(l->plane, DRM_MODE_OBJECT_PLANE, "FB_ID", NULL);
	l->p_crtc = prop(l->plane, DRM_MODE_OBJECT_PLANE, "CRTC_ID", NULL);
	l->p_z = 0;
	for (int i = 0; i < 4; i++) {
		l->p_src[i] = prop(l->plane, DRM_MODE_OBJECT_PLANE, src[i], NULL);
		l->p_dst[i] = prop(l->plane, DRM_MODE_OBJECT_PLANE, dst[i], NULL);
	}
}

/* Can this plane scale? Asked, not done. On top: it is to be the menu's. */
static bool scales(struct layer *l, bool on_top)
{
	uint64_t v[4] = { 0, 0, (uint64_t)lit_w, (uint64_t)lit_h };
	if (on_top) l->p_z = prop(l->plane, DRM_MODE_OBJECT_PLANE, "zpos", NULL);
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	drmModeAtomicAddProperty(q, l->plane, l->p_fb, lit_fb);
	drmModeAtomicAddProperty(q, l->plane, l->p_crtc, crtc);
	if (l->p_z) drmModeAtomicAddProperty(q, l->plane, l->p_z, top_z);
	for (int i = 0; i < 4; i++) {
		drmModeAtomicAddProperty(q, l->plane, l->p_src[i], v[i] << 16);
		drmModeAtomicAddProperty(q, l->plane, l->p_dst[i], v[i] * 2 / 3);
	}
	bool ok = !drmModeAtomicCommit(card, q, DRM_MODE_ATOMIC_TEST_ONLY, NULL);
	drmModeAtomicFree(q);
	return ok;
}

/* An overlay that scales, not `but`. */
static struct layer scaler(const drmModePlaneRes *pr, uint32_t but, bool on_top)
{
	struct layer l = { 0 };
	for (uint32_t i = 0; pr && i < pr->count_planes && !l.plane; i++) {
		uint64_t type = 0;
		drmModePlane *p = drmModeGetPlane(card, pr->planes[i]);
		if (!p) continue;
		prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", &type);
		if (type == DRM_PLANE_TYPE_OVERLAY && p->plane_id != but && usable(p, now.pipe)) {
			l.plane = p->plane_id;
			name_props(&l);
			if (!scales(&l, on_top)) l = (struct layer){ 0 };
			else if (!on_top) for (nspare = 0; nspare < (int)p->count_formats && nspare < 64; nspare++) spare_formats[nspare] = p->formats[nspare];
		}
		drmModeFreePlane(p);
	}
	return l;
}

/* The planes and properties of `now`, just lit. */
static bool aim(void)
{
	struct layer b = { 0 }, m = { 0 }, fit = { 0 };
	uint64_t top = 0, size = 0;
	crtc = now.crtc;
	refresh = hertz(&now.mode);
	sized(&now, &width, &height);
	top_z = 0;
	drmModePlaneRes *pr = drmModeGetPlaneResources(card);
	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		uint64_t type = 0, z = 0;
		drmModePlane *p = drmModeGetPlane(card, pr->planes[i]);
		if (!p) continue;
		prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", &type);
		prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "zpos", &z);
		if (type == DRM_PLANE_TYPE_PRIMARY && p->crtc_id == crtc) {
			b.plane = p->plane_id;
			for (nformats = 0; nformats < (int)p->count_formats && nformats < 64; nformats++) formats[nformats] = p->formats[nformats];
		}
		if (p->possible_crtcs & (1u << now.pipe) && z > top_z) top_z = z;
		if (type == DRM_PLANE_TYPE_OVERLAY && usable(p, now.pipe) && z >= top) { m.plane = p->plane_id; top = z; }
		drmModeFreePlane(p);
	}
	bool other = (now.turn & 1 ? height : width) != now.mode.hdisplay || (now.turn & 1 ? width : height) != now.mode.vdisplay;
	if (b.plane) name_props(&b);
	if (m.plane) name_props(&m);
	/* The top plane if it scales (on the H700's TV side it does since patch
	 * 0130), else one from below put on top. */
	if (other && !(m.plane && scales(&m, false))) fit = scaler(pr, 0, true);
	on_spare = to_spare = false;
	spare = (struct layer){ 0 };
	base_scales = b.plane && scales(&b, false);
	if (b.plane && !base_scales) spare = scaler(pr, fit.plane ? fit.plane : m.plane, false);
	base_scales |= spare.plane != 0;
	menu_scales = fit.plane || (m.plane && scales(&m, false));
	drmModeFreePlaneResources(pr);
	if (!b.plane) return false;
	flat = !m.plane;
	mixed = copied = false;
	ready.fb = 0;
	flat_free(card);
	plane_scales = base_scales;
	/* What the plane cannot scale, the copy does. */
	if (flat) base_scales = menu_scales = true;
	base = b;
	menu = fit.plane ? fit : m;
	if (other && !menu_scales) SAY("no plane scales the menu");
	p_out = prop(crtc, DRM_MODE_OBJECT_CRTC, "OUT_FENCE_PTR", NULL);
	p_curve = prop(crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT", NULL);
	curve_size = p_curve && prop(crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT_SIZE", &size) ? (int)size : 0;
	SAY("%s %.2f Hz, pictures %dx%d, turned %d, crtc %u, plane %u (scaled: %u), menu on %u", now.mode.name, refresh / 1000.0, width, height, now.turn, crtc, base.plane, spare.plane ? spare.plane : base.plane, menu.plane);
	if (flat) SAY("one plane: the menu is drawn into the picture");
	return true;
}

/* The same pictures again, elsewhere: what is on screen stays its owner's
 * until the next one. */
static void again(struct layer *l, const struct layer *was)
{
	l->want = was->want ? was->want : was->flying ? was->flying : was->shown;
	l->shown = was->shown;
	l->width = was->width; l->height = was->height;
	l->x = was->x; l->y = was->y; l->w = was->w; l->h = was->h;
	l->format = was->format; l->empty = was->empty;
	l->on = was->on;
	l->asked = now_us();
}

static bool same(const drmModeModeInfo *a, const drmModeModeInfo *b)
{
	return a->hdisplay == b->hdisplay && a->vdisplay == b->vdisplay && a->clock == b->clock && a->htotal == b->htotal && a->vtotal == b->vtotal && a->flags == b->flags;
}

static void move_to(const struct out *o)
{
	struct out from = now;
	struct layer b, m;
	struct timespec limit;
	pthread_mutex_lock(&lock);
	moving = true;
	clock_gettime(CLOCK_MONOTONIC, &limit);
	limit.tv_sec += 1;
	while (fence >= 0) if (pthread_cond_timedwait(&done, &lock, &limit)) break;
	b = base;
	m = menu;
	if (!leaving) {
		now = *o;
		if (!light(&now, 0, 0, 0) || !aim()) {
			now = from;
			if (!light(&now, 0, 0, 0) || !aim()) SAY("no display");
		}
		again(&base, &b);
		again(&menu, &m);
		/* The panel keeps its curve while it is off. */
		if (!p_curve) curve_want = false;
	}
	moving = false;
	kick();
	ring(wake);
	ring(event[0]);
	ring(event[1]);
	pthread_mutex_unlock(&lock);
}

/* Waits until nothing was said for `quiet` ms, `most` at the most. */
static void hush(int fd, int quiet, int most)
{
	char m[4096];
	struct pollfd p = { .fd = fd, .events = POLLIN };
	for (int64_t end = now_us() + most * 1000LL; now_us() < end && poll(&p, 1, quiet) > 0;) if (recv(fd, m, sizeof m, 0) < 0) return;
}

/* What `o` is once the plug and the TV have settled. False: no display. */
static bool settled(int fd, struct out *o)
{
	static int64_t moved_at, asleep;
	/* The first word after a sleep (it takes the HDMI's power): the TV is not
	 * back yet. The panel lit up and gave way again, two changes for none. */
	int64_t a = ASLEEP_US();
	bool woke = a - asleep > 100000;
	asleep = a;
	if (o->tv && !now.tv) {
		/* A mode without the TV's own list is a guess that the next look
		 * would replace: wait for the list, not for ever. */
		for (int i = 0; i < PLUG_READS && o->tv && (!i || !o->told); i++) {
			hush(fd, PLUG_STEADY_MS, 3 * PLUG_STEADY_MS);
			if (!choose(o, true)) return false;
		}
		moved_at = now_us();
	} else if (now.tv && (o->tv ? now.told && !o->told : woke || now_us() - moved_at < PLUG_FRESH_US)) {
		for (int64_t end = now_us() + (woke ? PLUG_WAKE_MS : PLUG_BACK_MS) * 1000LL; !(o->tv && o->told) && now_us() < end;) {
			hush(fd, 100, 100);
			if (!choose(o, true)) return false;
		}
	}
	return true;
}

/* The kernel says when a display comes or goes, or when a TV that slept
 * answers (patch 0030); nuubos-wl-output-apply after a new TV Signal. */
static void *plug(void *arg)
{
	int fd = (int)(intptr_t)arg;
	char m[4096];
	pthread_setname_np(pthread_self(), "display plug");
	for (bool first = true;; first = false) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		struct out o;
		/* First: what changed before we listened. */
		bool ours = first;
		while (!ours && poll(&p, 1, -1) >= 0) {
			ssize_t n = recv(fd, m, sizeof m - 1, 0);
			for (ssize_t i = 0; i < n && !ours; i += (ssize_t)strlen(m + i) + 1) { m[n] = 0; ours = !strcmp(m + i, "SUBSYSTEM=drm"); }
		}
		/* They come in groups. */
		while (!first && poll(&p, 1, 100) > 0) if (recv(fd, m, sizeof m, 0) < 0) break;
		if (leaving || !choose(&o, true) || (!first && !settled(fd, &o))) continue;
		if (o.conn == now.conn && !o.bad && same(&o.mode, &now.mode)) continue;
		SAY("now %s on %s", o.mode.name, o.tv ? "the TV" : "the panel");
		move_to(&o);
	}
	return NULL;
}

static void on_leave(int sig)
{
	int e = errno;
	(void)sig;
	leaving = 1;
	ring(wake);
	errno = e;
}

int screen_card(void)
{
	for (int i = 0; i < 8; i++) {
		char path[32];
		snprintf(path, sizeof(path), "/dev/dri/card%d", i);
		int fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0) continue;
		drmModeRes *res = drmModeGetResources(fd);
		int connectors = res ? res->count_connectors : 0;
		if (res) drmModeFreeResources(res);
		if (connectors > 0) return fd;
		close(fd);
	}
	return -1;
}

bool screen_open(int fd, int *w, int *h)
{
	card = fd;
	if (drmSetClientCap(card, DRM_CLIENT_CAP_ATOMIC, 1)) { SAY("no atomic"); return false; }
	if (!choose(&now, false)) { SAY("no display"); return false; }
	sized(&now, &width, &height);
	refresh = hertz(&now.mode);
	*w = width;
	*h = height;
	return true;
}

bool screen_start(uint32_t fb, int w, int h)
{
	pthread_condattr_t a;
	pthread_t t;
	/* The boot splash may still be at it: with a TV it reads the TV's modes
	 * and draws at 1080p while Home gets ready. */
	int busy = 0;
	while (drmSetMaster(card) && busy < MASTER_WAIT_MS) { usleep(2000); busy += 2; }
	if (busy) SAY("the display was another's for %d ms more", busy);
	if (!light(&now, fb, w, h) || !aim()) return false;
	wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	event[0] = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	event[1] = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	watch_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	pthread_condattr_init(&a);
	pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
	pthread_cond_init(&done, &a);
	if (wake < 0 || event[0] < 0 || event[1] < 0) return false;
	base.want = fb;
	base.width = w;
	base.height = h;
	base.format = DRM_FORMAT_XRGB8888;
	base.on = pic(&base);
	if (!black) { base.shown = fb; base.want = 0; }
	if (pthread_create(&t, NULL, run, NULL)) return false;
	pthread_detach(t);
	/* Restart and power off: the last picture stays until the final splash
	 * replaces it (nuubos-lifecycle-finalize), no black in between. */
	struct sigaction s = { .sa_handler = on_leave, .sa_flags = SA_RESTART };
	sigaction(SIGUSR2, &s, NULL);
	int nl = PLUG_SOCKET;
	struct sockaddr_nl n = { .nl_family = AF_NETLINK, .nl_groups = 1 };
	if (nl < 0 || PLUG_BIND(nl, (struct sockaddr *)&n, sizeof n) || pthread_create(&t, NULL, plug, (void *)(intptr_t)nl)) SAY("a TV plugged in now will not be seen");
	else pthread_detach(t);
	return true;
}

void screen_mode(int *w, int *h, int *mhz)
{
	pthread_mutex_lock(&lock);
	*w = width; *h = height; *mhz = refresh;
	pthread_mutex_unlock(&lock);
}
/* Dense built-in panels: the interface is laid out for 640x480.
 * 720x720 and 720x480: 1.125; 752x560 (Mini Flip): 7/6 = 644x480. */
int screen_scale120(void)
{
	pthread_mutex_lock(&lock);
	int s = now.tv ? 120 :
		width == 720 && (height == 720 || height == 480) ? 135 :
		width == 752 && height == 560 ? 140 : 120;
	pthread_mutex_unlock(&lock);
	return s;
}

int screen_event(int who) { return event[who]; }

int screen_owner(void)
{
	pthread_mutex_lock(&lock);
	int o = owner;
	pthread_mutex_unlock(&lock);
	return o;
}

void screen_take(int who)
{
	pthread_mutex_lock(&lock);
	if (owner != who) {
		owner = who;
		base.want = 0;
		taken = true;
		ring(event[0]);
		ring(event[1]);
	}
	pthread_mutex_unlock(&lock);
}

bool screen_takes(uint32_t format)
{
	pthread_mutex_lock(&lock);
	bool ok = listed(formats, nformats, format) || (spare.plane && listed(spare_formats, nspare, format));
	pthread_mutex_unlock(&lock);
	return ok;
}

int screen_turn(void)
{
	pthread_mutex_lock(&lock);
	int t = now.turn;
	pthread_mutex_unlock(&lock);
	return t;
}

void screen_native(int *w, int *h)
{
	pthread_mutex_lock(&lock);
	*w = now.turn & 1 ? now.mode.vdisplay : now.mode.hdisplay;
	*h = now.turn & 1 ? now.mode.hdisplay : now.mode.vdisplay;
	pthread_mutex_unlock(&lock);
}

int screen_watch(bool on)
{
	pthread_mutex_lock(&lock);
	watching = on;
	pthread_mutex_unlock(&lock);
	return watch_fd;
}

void screen_look(struct screen_view *v)
{
	pthread_mutex_lock(&lock);
	*v = (struct screen_view){ .changes = changes, .menu_changes = menu_changes, .width = width, .height = height, .turn = now.turn, .base = base.on, .menu = menu.on, .base_fits = base_scales, .menu_fits = menu_scales };
	if (!base.shown) v->base.fb = 0;
	if (!menu.shown || menu.on.empty) v->menu.fb = 0;
	pthread_mutex_unlock(&lock);
}

/* Its size in the hand, upright. Never 0: RetroArch divides by it, and its
 * notifications came out huge. A display that does not say: a 40" TV, or a
 * panel of 3.5". */
void screen_mm(int *w, int *h)
{
	pthread_mutex_lock(&lock);
	int64_t x = now.mode.hdisplay, y = now.mode.vdisplay;
	int mw = now.mm_w, mh = now.mm_h;
	if (mw <= 0 || mh <= 0) {
		mw = now.tv ? 885 : x >= y ? 71 : 53;
		mh = x > 0 ? (int)(mw * y / x) : mw;
	}
	*w = now.turn & 1 ? mh : mw;
	*h = now.turn & 1 ? mw : mh;
	pthread_mutex_unlock(&lock);
}

int screen_curve_size(void) { return curve_size; }

bool screen_curve(const uint16_t *rgb)
{
	struct drm_color_lut *lut = NULL;
	uint32_t blob = 0;
	int n = curve_size;
	if (!n) return false; /* a TV has none */
	if (rgb) {
		if (!(lut = calloc((size_t)n, sizeof *lut))) return false;
		for (int i = 0; i < n; i++) lut[i] = (struct drm_color_lut){ .red = rgb[i], .green = rgb[n + i], .blue = rgb[2 * n + i] };
		int rc = drmModeCreatePropertyBlob(card, lut, (size_t)n * sizeof *lut, &blob);
		free(lut);
		if (rc) return false;
	}
	pthread_mutex_lock(&lock);
	/* One not sent yet is of no use to anyone; the one in use stays until
	 * the commit that replaces it. */
	if (curve_want && curve) drmModeDestroyPropertyBlob(card, curve);
	else if (!curve_want) old_curve = curve;
	curve = blob;
	curve_want = true;
	kick();
	ring(wake);
	pthread_mutex_unlock(&lock);
	return true;
}

bool screen_show(int who, uint32_t fb, int w, int h) { return screen_show_at(who, fb, DRM_FORMAT_XRGB8888, w, h, 0, 0, 0, 0); }

bool screen_show_at(int who, uint32_t fb, uint32_t format, int w, int h, int x, int y, int dw, int dh)
{
	pthread_mutex_lock(&lock);
	bool ours = who == owner;
	if (ours) {
		base.want = fb;
		base.format = format;
		base.width = w;
		base.height = h;
		base.x = x;
		base.y = y;
		base.w = dw;
		base.h = dh;
		base.asked = now_us();
		kick();
		ring(wake);
	}
	pthread_mutex_unlock(&lock);
	return ours;
}

bool screen_busy(void)
{
	pthread_mutex_lock(&lock);
	bool b = base.want || base.flying;
	pthread_mutex_unlock(&lock);
	return b;
}

bool screen_waiting(void)
{
	pthread_mutex_lock(&lock);
	bool b = base.want;
	pthread_mutex_unlock(&lock);
	return b;
}

int screen_late(bool afresh)
{
	pthread_mutex_lock(&lock);
	int n = base_late;
	base_late = 0;
	if (afresh) base_shown_at = 0;
	pthread_mutex_unlock(&lock);
	return n;
}

bool screen_idle(uint32_t fb)
{
	pthread_mutex_lock(&lock);
	bool i = fb != base.want && fb != base.flying && fb != base.shown;
	pthread_mutex_unlock(&lock);
	return i;
}

void screen_menu_rest(void)
{
	pthread_mutex_lock(&lock);
	menu_off = menu.shown && !menu.want && !menu.flying && menu.on.empty;
	kick();
	ring(wake);
	pthread_mutex_unlock(&lock);
}

bool screen_menu(uint32_t fb, int w, int h, bool empty)
{
	struct timespec limit;
	clock_gettime(CLOCK_MONOTONIC, &limit);
	limit.tv_sec += 1;
	pthread_mutex_lock(&lock);
	menu_off = false;
	menu.want = fb;
	menu.format = DRM_FORMAT_ARGB8888;
	menu.empty = empty;
	menu.width = w;
	menu.height = h;
	menu.asked = now_us();
	kick();
	ring(wake);
	while (menu.want == fb || menu.flying == fb)
		if (pthread_cond_timedwait(&done, &lock, &limit)) break;
	bool ok = menu.shown == fb;
	pthread_mutex_unlock(&lock);
	return ok;
}
