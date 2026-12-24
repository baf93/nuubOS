#define _GNU_SOURCE
#include "screen.h"
#include <drm_fourcc.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define SAY(...) do { fprintf(stderr, "screen: " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* The menu's picture waits for a moving game's next one, to share its commit;
 * this long at most. */
#define SHARE_US 25000
#define MOVING_US 50000

struct layer {
	uint32_t plane, p_fb, p_crtc, p_src[4], p_dst[4];
	uint32_t want, flying, shown;
	int width, height;	/* of want */
	int x, y, w, h;		/* where; w 0: in the middle, not scaled */
	int64_t asked;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t done;
static struct layer base, menu;
static int card = -1, fence = -1, wake = -1, event[2] = { -1, -1 }, owner = SCREEN_HOME;
static uint32_t crtc, p_out, p_curve, curve, old_curve;
static int curve_size;
static bool curve_want;
static uint32_t formats[64];
static int nformats;
static int width, height, refresh;
static int64_t base_at, retry_at;
static bool taken, handing;	/* the new owner has shown nothing yet; its first picture is on its way */

static int64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void ring(int fd)
{
	uint64_t one = 1;
	if (write(fd, &one, sizeof one) < 0) { /* already readable */ }
}

static void put(drmModeAtomicReq *q, struct layer *l)
{
	int w = l->width < width ? l->width : width, h = l->height < height ? l->height : height;
	uint64_t src[4] = { 0, 0, (uint64_t)w << 16, (uint64_t)h << 16 };
	uint64_t dst[4] = { (uint64_t)(width - w) / 2, (uint64_t)(height - h) / 2, w, h };
	if (l->w) {
		src[2] = (uint64_t)l->width << 16; src[3] = (uint64_t)l->height << 16;
		dst[0] = (uint64_t)(int64_t)l->x; dst[1] = (uint64_t)(int64_t)l->y; dst[2] = l->w; dst[3] = l->h;
	}
	drmModeAtomicAddProperty(q, l->plane, l->p_fb, l->want);
	drmModeAtomicAddProperty(q, l->plane, l->p_crtc, crtc);
	for (int i = 0; i < 4; i++) {
		drmModeAtomicAddProperty(q, l->plane, l->p_src[i], src[i]);
		drmModeAtomicAddProperty(q, l->plane, l->p_dst[i], dst[i]);
	}
}

/* Locked. Sends what is wanted unless a commit is on its way. */
static void kick(void)
{
	int64_t t = now_us();
	int out = -1;
	if (fence >= 0 || (!base.want && !menu.want && !curve_want) || t < retry_at) return;
	if (!base.want && menu.want && t - base_at < MOVING_US && t - menu.asked < SHARE_US) return;
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	if (base.want) put(q, &base);
	if (menu.want) put(q, &menu);
	if (curve_want) drmModeAtomicAddProperty(q, crtc, p_curve, curve);
	drmModeAtomicAddProperty(q, crtc, p_out, (uint64_t)(uintptr_t)&out);
	int rc = drmModeAtomicCommit(card, q, DRM_MODE_ATOMIC_NONBLOCK, NULL);
	drmModeAtomicFree(q);
	if (rc == -EBUSY) { retry_at = t + 1000; return; }
	if (rc) {
		SAY("commit (base %u, menu %u): %s", base.want, menu.want, strerror(-rc));
		base.want = menu.want = 0;
		curve_want = false;
		ring(event[owner]);
		pthread_cond_broadcast(&done);
		return;
	}
	if (base.want) { base.flying = base.want; base.want = 0; base_at = t; handing = taken; taken = false; }
	if (menu.want) { menu.flying = menu.want; menu.want = 0; }
	if (curve_want) {
		if (old_curve) drmModeDestroyPropertyBlob(card, old_curve);
		old_curve = 0;
		curve_want = false;
	}
	fence = out;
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
		if (fence < 0 && (base.want || menu.want || curve_want)) {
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
			if (base.flying) { base.shown = base.flying; base.flying = 0; }
			if (menu.flying) { menu.shown = menu.flying; menu.flying = 0; }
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

bool screen_start(int fd)
{
	static const char *src[] = { "SRC_X", "SRC_Y", "SRC_W", "SRC_H" }, *dst[] = { "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };
	uint64_t top = 0;
	int pipe = 0;
	card = fd;
	if (drmSetClientCap(card, DRM_CLIENT_CAP_ATOMIC, 1)) { SAY("no atomic"); return false; }
	drmModeRes *r = drmModeGetResources(card);
	for (int i = 0; r && i < r->count_crtcs && !crtc; i++) {
		drmModeCrtc *c = drmModeGetCrtc(card, r->crtcs[i]);
		if (c && c->mode_valid) {
			crtc = c->crtc_id;
			pipe = i;
			width = c->mode.hdisplay;
			height = c->mode.vdisplay;
			refresh = (int)(c->mode.clock * 1000000LL / c->mode.htotal / c->mode.vtotal);
		}
		drmModeFreeCrtc(c);
	}
	drmModeFreeResources(r);
	drmModePlaneRes *pr = drmModeGetPlaneResources(card);
	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		uint64_t type = 0, z = 0;
		drmModePlane *p = drmModeGetPlane(card, pr->planes[i]);
		if (!p) continue;
		prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", &type);
		prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "zpos", &z);
		if (type == DRM_PLANE_TYPE_PRIMARY && p->crtc_id == crtc) {
			base.plane = p->plane_id;
			for (nformats = 0; nformats < (int)p->count_formats && nformats < 64; nformats++) formats[nformats] = p->formats[nformats];
		}
		if (type == DRM_PLANE_TYPE_OVERLAY && usable(p, pipe) && z >= top) { menu.plane = p->plane_id; top = z; }
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	if (!crtc || !base.plane || !menu.plane) { SAY("no lit display or no layer above it"); return false; }
	for (int n = 0; n < 2; n++) {
		struct layer *l = n ? &menu : &base;
		l->p_fb = prop(l->plane, DRM_MODE_OBJECT_PLANE, "FB_ID", NULL);
		l->p_crtc = prop(l->plane, DRM_MODE_OBJECT_PLANE, "CRTC_ID", NULL);
		for (int i = 0; i < 4; i++) {
			l->p_src[i] = prop(l->plane, DRM_MODE_OBJECT_PLANE, src[i], NULL);
			l->p_dst[i] = prop(l->plane, DRM_MODE_OBJECT_PLANE, dst[i], NULL);
		}
	}
	uint64_t size = 0;
	p_curve = prop(crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT", NULL);
	if (p_curve && prop(crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT_SIZE", &size)) curve_size = (int)size;
	p_out = prop(crtc, DRM_MODE_OBJECT_CRTC, "OUT_FENCE_PTR", NULL);
	wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	event[0] = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	event[1] = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	pthread_condattr_t a;
	pthread_condattr_init(&a);
	pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
	pthread_cond_init(&done, &a);
	pthread_t t;
	if (wake < 0 || event[0] < 0 || event[1] < 0 || pthread_create(&t, NULL, run, NULL)) return false;
	pthread_detach(t);
	SAY("%dx%d %.2f Hz, crtc %u, plane %u, menu on %u", width, height, refresh / 1000.0, crtc, base.plane, menu.plane);
	return true;
}

void screen_mode(int *w, int *h, int *mhz) { *w = width; *h = height; *mhz = refresh; }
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
	for (int i = 0; i < nformats; i++) if (formats[i] == format) return true;
	return false;
}

int screen_curve_size(void) { return curve_size; }

bool screen_curve(const uint16_t *rgb)
{
	struct drm_color_lut *lut = NULL;
	uint32_t blob = 0;
	int n = curve_size;
	if (!n) return false;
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

bool screen_show(int who, uint32_t fb, int w, int h) { return screen_show_at(who, fb, w, h, 0, 0, 0, 0); }

bool screen_show_at(int who, uint32_t fb, int w, int h, int x, int y, int dw, int dh)
{
	pthread_mutex_lock(&lock);
	bool ours = who == owner;
	if (ours) {
		base.want = fb;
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

bool screen_idle(uint32_t fb)
{
	pthread_mutex_lock(&lock);
	bool i = fb != base.want && fb != base.flying && fb != base.shown;
	pthread_mutex_unlock(&lock);
	return i;
}

bool screen_menu(uint32_t fb)
{
	struct timespec limit;
	clock_gettime(CLOCK_MONOTONIC, &limit);
	limit.tv_sec += 1;
	pthread_mutex_lock(&lock);
	menu.want = fb;
	menu.width = width;
	menu.height = height;
	menu.asked = now_us();
	kick();
	ring(wake);
	while (menu.want == fb || menu.flying == fb)
		if (pthread_cond_timedwait(&done, &lock, &limit)) break;
	bool ok = menu.shown == fb;
	pthread_mutex_unlock(&lock);
	return ok;
}
