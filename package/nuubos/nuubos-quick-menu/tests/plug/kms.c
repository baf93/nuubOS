/* The few of libdrm that screen.c calls, as the H700 with DE33: the panel's
 * pipe has a scaler only on its lowest plane, the TV's on all three ("old": not
 * on the top one, as before the kernel's patch 0130). A mistake the real driver refuses, or shows, ends the test. */
#define _GNU_SOURCE
#include "screen.h"
#include "engine2d.h"
#include <drm_fourcc.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define DIE(...) do { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); printf("FAIL: " __VA_ARGS__); puts(""); fflush(stdout); _exit(1); } while (0)
#define CK(what, ok) do { if (!(ok)) DIE("%s", what); printf("ok   %s\n", what); } while (0)

enum { FB_ID = 1, CRTC_ID, SX, SY, SW, SH, CX, CY, CW, CH, ZPOS, TYPE, FENCE, GAMMA, GAMMA_N, LINK, SIDE, EDID, NPROP };
static const char *names[] = { "", "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "zpos", "type",
	"OUT_FENCE_PTR", "GAMMA_LUT", "GAMMA_LUT_SIZE", "link-status", "panel orientation", "EDID" };
static struct plane { uint32_t id; int pipe; bool vi, primary; uint64_t v[NPROP]; } planes[] = {
	{ 40, 0, true, false, { [ZPOS] = 0 } }, { 41, 0, false, true, { [ZPOS] = 1, [TYPE] = 1 } }, { 45, 0, false, false, { [ZPOS] = 2 } },
	{ 50, 1, true, false, { [ZPOS] = 0 } }, { 51, 1, true, true, { [ZPOS] = 1, [TYPE] = 1 } }, { 52, 1, false, false, { [ZPOS] = 2 } },
};
#define NP 6
static struct { drmModeModeInfo mode; bool on; } crtcs[2];	/* ids 30, 31 */
#ifndef PC
static struct { int w, h; bool live; uint32_t handle, format, pitch; } fbs[300];
static uint32_t nfb = 1;
static bool fb_size(uint32_t id, int *w, int *h) { *w = fbs[id].w; *h = fbs[id].h; return fbs[id].live; }
#else
/* Buffers and framebuffers are real ones of this PC's GPU (nobody shows them);
 * only the displays are made up. */
static int real_card = -1;
static bool fb_size(uint32_t id, int *w, int *h)
{
	drmModeFB *f = drmModeGetFB(real_card, id);
	if (!f) return false;
	*w = (int)f->width; *h = (int)f->height;
	drmModeFreeFB(f);
	return true;
}
#endif
static bool one_plane;	/* the Mini Flip: a primary plane that does not scale, nothing else */
static bool tv, bad_link, master = true, side, top_scales = true, told = true;
static int plug_fd[2], commits, mode_sets;
#ifndef PC
static int dumbs;
#endif
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

#define MODE(n, w, h, hz, t, f) { .name = n, .hdisplay = w, .vdisplay = h, .htotal = w + 100, .vtotal = h + 20, .clock = (uint32_t)((w + 100) * (h + 20) / 1000 * hz), .type = t, .flags = f }
static drmModeModeInfo panel_modes[] = { MODE("720x720", 720, 720, 60, DRM_MODE_TYPE_PREFERRED, 0) };
static drmModeModeInfo side_modes[] = { MODE("480x640", 480, 640, 60, DRM_MODE_TYPE_PREFERRED, 0) };
static drmModeModeInfo tv_modes[] = {
	MODE("3840x2160", 3840, 2160, 60, DRM_MODE_TYPE_PREFERRED, 0), MODE("1920x1080i", 1920, 1080, 30, 0, DRM_MODE_FLAG_INTERLACE),
	MODE("1920x1080", 1920, 1080, 50, 0, 0), MODE("1920x1080", 1920, 1080, 60, 0, 0), MODE("1280x720", 1280, 720, 60, 0, 0),
	MODE("720x576i", 720, 576, 25, 0, DRM_MODE_FLAG_INTERLACE),
};

static drmModeModeInfo guess_modes[] = { MODE("1024x768", 1024, 768, 60, 0, 0) };	/* no EDID */

int plug_socket(void) { socketpair(AF_UNIX, SOCK_DGRAM, 0, plug_fd); return plug_fd[0]; }
static void event_now(void)
{
	static const char other[] = "add@/x\0ACTION=add\0SUBSYSTEM=usb", drm[] = "change@/devices/x\0ACTION=change\0SUBSYSTEM=drm\0HOTPLUG=1";
	if (write(plug_fd[1], other, sizeof other) < 0 || write(plug_fd[1], drm, sizeof drm) < 0) DIE("socket");
}

#ifdef PC
static void *control(void *arg);
int drmSetClientCap(int fd, uint64_t c, uint64_t v)
{
	pthread_t t;
	(void)c; (void)v;
	real_card = fd;
	if (getenv("PC_PANEL")) { int w = 0, h = 0; sscanf(getenv("PC_PANEL"), "%dx%d", &w, &h); panel_modes[0] = (drmModeModeInfo)MODE("panel", w, h, 60, DRM_MODE_TYPE_PREFERRED, 0); }
	crtcs[0].on = true; crtcs[0].mode = panel_modes[0];
	pthread_create(&t, NULL, control, NULL);
	return 0;
}
/* A vblank every 1/60 s; PC_FAST: at once, to profile. */
static void to_vblank(void)
{
	if (getenv("PC_FAST")) return;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	int64_t now = t.tv_sec * 1000000000LL + t.tv_nsec, next = (now / 16666667 + 1) * 16666667;
	t.tv_sec = next / 1000000000; t.tv_nsec = next % 1000000000;
	clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
}
#else
static void to_vblank(void) { usleep(8000); }
int drmSetClientCap(int fd, uint64_t c, uint64_t v) { (void)fd; (void)c; (void)v; return 0; }
#endif
int drmDropMaster(int fd) { (void)fd; master = false; return 0; }
static bool splash;	/* another has the display */
int drmSetMaster(int fd) { (void)fd; if (splash) { errno = EBUSY; return -1; } master = true; return 0; }
drmModeResPtr drmModeGetResources(int fd)
{
	static uint32_t c[] = { 30, 31 }, n[] = { 10, 11 };
	static drmModeRes r = { .count_crtcs = 2, .crtcs = c, .count_connectors = 2, .connectors = n };
	(void)fd;
	return &r;
}
void drmModeFreeResources(drmModeResPtr p) { (void)p; }
drmModeConnectorPtr drmModeGetConnector(int fd, uint32_t id)
{
	static uint32_t e[] = { 20, 21 };
	bool t = id == 11;
	drmModeConnector *c = calloc(1, sizeof *c);
	(void)fd;
	*c = (drmModeConnector){ .connector_id = id, .connector_type = t ? DRM_MODE_CONNECTOR_HDMIA : DRM_MODE_CONNECTOR_DPI,
		.connection = !t || tv ? DRM_MODE_CONNECTED : DRM_MODE_DISCONNECTED, .count_modes = t ? tv ? told ? 6 : 1 : 0 : 1,
		.modes = t ? told ? tv_modes : guess_modes : side ? side_modes : panel_modes, .count_encoders = 1, .encoders = &e[t] };
	return c;
}
drmModeConnectorPtr drmModeGetConnectorCurrent(int fd, uint32_t id) { return drmModeGetConnector(fd, id); }
void drmModeFreeConnector(drmModeConnectorPtr p) { free(p); }
drmModeEncoderPtr drmModeGetEncoder(int fd, uint32_t id)
{
	static drmModeEncoder e[2] = { { .encoder_id = 20, .possible_crtcs = 3 }, { .encoder_id = 21, .possible_crtcs = 3 } };
	(void)fd;
	return &e[id - 20];
}
void drmModeFreeEncoder(drmModeEncoderPtr p) { (void)p; }
drmModeCrtcPtr drmModeGetCrtc(int fd, uint32_t id)
{
	drmModeCrtc *c = calloc(1, sizeof *c);
	(void)fd;
	*c = (drmModeCrtc){ .crtc_id = id, .mode_valid = crtcs[id - 30].on, .mode = crtcs[id - 30].mode };
	return c;
}
void drmModeFreeCrtc(drmModeCrtcPtr p) { free(p); }
int drmModeSetCrtc(int fd, uint32_t id, uint32_t fb, uint32_t x, uint32_t y, uint32_t *conn, int n, drmModeModeInfoPtr mode)
{
	int pipe = (int)id - 30;
	(void)fd; (void)x; (void)y;
	pthread_mutex_lock(&lock);
	if (!master) DIE("a mode set without being master");
	crtcs[pipe].on = mode;
	if (mode) mode_sets++;
	if (mode) {
		crtcs[pipe].mode = *mode;
		if (n != 1 || (*conn == 11 && !tv)) DIE("lit a display that is not there");
		if (*conn == 11) bad_link = false;
		int fw, fh;
		if (!fb || !fb_size(fb, &fw, &fh) || fw != mode->hdisplay || fh != mode->vdisplay) DIE("a picture that does not fit the mode");
	}
	for (int i = 0; i < NP; i++) if (planes[i].pipe == pipe) { planes[i].v[FB_ID] = mode && planes[i].primary ? fb : 0; planes[i].v[CRTC_ID] = mode && planes[i].primary ? id : 0; }
	pthread_mutex_unlock(&lock);
	return 0;
}
drmModePlaneResPtr drmModeGetPlaneResources(int fd)
{
	static uint32_t p[NP] = { 40, 41, 45, 50, 51, 52 };
	static uint32_t q[1] = { 41 };
	static drmModePlaneRes r = { .count_planes = NP, .planes = p }, o = { .count_planes = 1, .planes = q };
	(void)fd;
	if (one_plane) return &o;
	return &r;
}
void drmModeFreePlaneResources(drmModePlaneResPtr p) { (void)p; }
static struct plane *plane(uint32_t id) { for (int i = 0; i < NP; i++) if (planes[i].id == id) return &planes[i]; return NULL; }
drmModePlanePtr drmModeGetPlane(int fd, uint32_t id)
{
	static uint32_t f[] = { DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_NV12 };
	drmModePlane *o = calloc(1, sizeof *o);
	struct plane *p = plane(id);
	(void)fd;
	*o = (drmModePlane){ .count_formats = p->vi ? 3 : 2, .formats = f, .plane_id = id, .crtc_id = (uint32_t)p->v[CRTC_ID], .possible_crtcs = 1u << p->pipe };
	return o;
}
void drmModeFreePlane(drmModePlanePtr p) { free(p); }
drmModeObjectPropertiesPtr drmModeObjectGetProperties(int fd, uint32_t id, uint32_t type)
{
	drmModeObjectProperties *o = calloc(1, sizeof *o);
	o->props = calloc(NPROP, 4);
	o->prop_values = calloc(NPROP, 8);
	(void)fd; (void)type;
	for (uint32_t i = 1; i < NPROP; i++) {
		struct plane *p = plane(id);
		uint64_t v = 0;
		if (p) { if (i > TYPE) continue; v = p->v[i]; }
		else if (id >= 30) { if (i < FENCE || i >= LINK || (i > FENCE && id == 31)) continue; v = i == GAMMA_N ? 256 : 0; }
		else { if (i < LINK) continue; v = i == LINK ? id == 11 && bad_link : i == EDID ? id == 11 && tv && told ? 9 : 0 : id == 10 && side; }
		o->props[o->count_props] = i;
		o->prop_values[o->count_props++] = v;
	}
	return o;
}
void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr p) { free(p->props); free(p->prop_values); free(p); }
drmModePropertyPtr drmModeGetProperty(int fd, uint32_t id)
{
	drmModePropertyRes *p = calloc(1, sizeof *p);
	(void)fd;
	p->prop_id = id;
	strcpy(p->name, names[id]);
	if (id == SIDE) {
		static struct drm_mode_property_enum e[] = { { .value = 0, .name = "Normal" }, { .value = 1, .name = "Left Side Up" } };
		p->enums = e; p->count_enums = 2;
	}
	return p;
}
void drmModeFreeProperty(drmModePropertyPtr p) { free(p); }
int drmModeCreatePropertyBlob(int fd, const void *d, size_t n, uint32_t *id) { (void)fd; (void)d; (void)n; *id = 7; return 0; }
int drmModeDestroyPropertyBlob(int fd, uint32_t id) { (void)fd; (void)id; return 0; }

struct _drmModeAtomicReq { int n; struct { uint32_t obj, prop; uint64_t v; } a[64]; };
drmModeAtomicReqPtr drmModeAtomicAlloc(void) { return calloc(1, sizeof(struct _drmModeAtomicReq)); }
void drmModeAtomicFree(drmModeAtomicReqPtr q) { free(q); }
int drmModeAtomicAddProperty(drmModeAtomicReqPtr q, uint32_t obj, uint32_t prop, uint64_t v)
{
	if (!prop) DIE("a property that object %u does not have", obj);
	q->a[q->n].obj = obj; q->a[q->n].prop = prop; q->a[q->n].v = v;
	return ++q->n;
}
static void *vblank(void *fd) { uint64_t one = 1; to_vblank(); if (write((int)(intptr_t)fd, &one, 8) < 0) DIE("fence"); close((int)(intptr_t)fd); return NULL; }
int drmModeAtomicCommit(int fd, const drmModeAtomicReqPtr q, uint32_t flags, void *user)
{
	struct plane want[NP];
	bool test = flags & DRM_MODE_ATOMIC_TEST_ONLY;
	int *out = NULL;
	(void)fd; (void)user;
	pthread_mutex_lock(&lock);
	if (!master) DIE("a commit without being master");
	memcpy(want, planes, sizeof want);
	for (int i = 0; i < q->n; i++) {
		struct plane *p = plane(q->a[i].obj);
		if (p) want[p - planes].v[q->a[i].prop] = q->a[i].v;
		else if (q->a[i].prop == FENCE) out = (int *)(uintptr_t)q->a[i].v;
	}
	for (int i = 0; i < NP; i++) {
		struct plane *p = &want[i];
		if (!p->v[FB_ID] || !p->v[CRTC_ID]) continue;
		if (p->v[CRTC_ID] != 30u + (uint32_t)p->pipe || !crtcs[p->pipe].on) DIE("plane %u on a display that is off or not its own", p->id);
		int fw, fh;
		if (!fb_size((uint32_t)p->v[FB_ID], &fw, &fh)) DIE("a dead framebuffer");
		if ((p->v[SX] >> 16) + (p->v[SW] >> 16) > (uint64_t)fw || (p->v[SY] >> 16) + (p->v[SH] >> 16) > (uint64_t)fh) DIE("more than the picture has");
		if (p->v[SW] && !p->vi && !(p->id == 52 && top_scales) && (p->v[SW] >> 16 != p->v[CW] || p->v[SH] >> 16 != p->v[CH])) {
			if (!test) DIE("plane %u cannot scale", p->id);
			pthread_mutex_unlock(&lock);
			return -EINVAL;
		}
	}
	if (!test) {
		memcpy(planes, want, sizeof want);
		commits++;
		if (out) { pthread_t t; int e = eventfd(0, 0); *out = dup(e); pthread_create(&t, NULL, vblank, (void *)(intptr_t)e); pthread_detach(t); }
	}
	pthread_mutex_unlock(&lock);
	return 0;
}
#ifndef PC
static uint32_t new_fb(int w, int h)
{
	pthread_mutex_lock(&lock);
	uint32_t id = nfb++;
	fbs[id].w = w; fbs[id].h = h; fbs[id].live = true;
	pthread_mutex_unlock(&lock);
	return id;
}
int drmModeAddFB(int fd, uint32_t w, uint32_t h, uint8_t d, uint8_t b, uint32_t p, uint32_t bo, uint32_t *id) { (void)fd; (void)d; (void)b; (void)p; (void)bo; *id = new_fb((int)w, (int)h); return 0; }
int drmModeRmFB(int fd, uint32_t id)
{
	(void)fd;
	pthread_mutex_lock(&lock);
	for (int i = 0; i < NP; i++) if (planes[i].v[FB_ID] == id) DIE("the picture on screen was removed");
	fbs[id].live = false;
	pthread_mutex_unlock(&lock);
	return 0;
}
/* The buffers' memory: one file, which is also the card. Rows with a gap. */
#define ROOM (4 << 20)
static uint32_t nhandles;
static int memory = -1;
int drmModeCreateDumbBuffer(int fd, uint32_t w, uint32_t h, uint32_t bpp, uint32_t flags, uint32_t *handle, uint32_t *pitch, uint64_t *size)
{
	(void)fd; (void)flags;
	*handle = ++nhandles; *pitch = w * bpp / 8 + 64; *size = (uint64_t)*pitch * h; dumbs++;
	if (memory >= 0 && (*size > ROOM || ftruncate(memory, (off_t)(nhandles + 1) * ROOM))) return -1;
	return 0;
}
int drmModeDestroyDumbBuffer(int fd, uint32_t handle) { (void)fd; (void)handle; dumbs--; return 0; }
int drmIoctl(int fd, unsigned long what, void *arg)
{
	struct drm_mode_map_dumb *m = arg;
	(void)fd;
	if (what != DRM_IOCTL_MODE_MAP_DUMB || !m->handle || m->handle > nhandles) DIE("mapped a buffer that is not there");
	m->offset = (uint64_t)m->handle * ROOM;
	return 0;
}
int drmModeAddFB2(int fd, uint32_t w, uint32_t h, uint32_t format, const uint32_t hs[4], const uint32_t ps[4], const uint32_t os[4], uint32_t *id, uint32_t flags)
{
	(void)fd; (void)os; (void)flags;
	*id = new_fb((int)w, (int)h);
	fbs[*id].handle = hs[0]; fbs[*id].format = format; fbs[*id].pitch = ps[0];
	return 0;
}
drmModeFB2Ptr drmModeGetFB2(int fd, uint32_t id)
{
	drmModeFB2 *f = calloc(1, sizeof *f);
	(void)fd;
	if (!fbs[id].live) DIE("read a dead framebuffer");
	*f = (drmModeFB2){ .fb_id = id, .width = (uint32_t)fbs[id].w, .height = (uint32_t)fbs[id].h, .pixel_format = fbs[id].format, .handles = { fbs[id].handle }, .pitches = { fbs[id].pitch } };
	return f;
}
void drmModeFreeFB2(drmModeFB2Ptr f) { free(f); }
int drmCloseBufferHandle(int fd, uint32_t handle) { (void)fd; (void)handle; return 0; }

int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *out);
/* The 2D engine made up (engine2d.c is not in this test): which buffer an fd is,
 * and the work, checked. */
static bool engine_there, engine_refuses;
static int engine_jobs;
static uint32_t of_fd[1024];
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *out)
{
	(void)fd; (void)flags;
	*out = dup(memory);
	if (*out < 0 || *out >= 1024) DIE("files left open");
	of_fd[*out] = handle;
	return 0;
}
bool engine2d_on(void) { return engine_there; }
bool engine2d_copy(const struct engine_pic *s, const struct engine_pic *d)
{
	if (engine_refuses) return false;
	for (int i = 0; i < 2; i++) {
		const struct engine_pic *p = i ? d : s;
		if (p->r[0] < 0 || p->r[1] < 0 || p->r[2] < 1 || p->r[3] < 1 || p->r[0] + p->r[2] > p->width || p->r[1] + p->r[3] > p->height) DIE("engine: outside the buffer");
	}
	for (int64_t y = 0; y < d->r[3]; y++) for (int64_t x = 0; x < d->r[2]; x++) {
		int64_t sx = s->r[0] + x * s->r[2] / d->r[2], sy = s->r[1] + y * s->r[3] / d->r[3];
		uint32_t v = 0;
		int bytes = s->format == DRM_FORMAT_RGB565 ? 2 : 4;
		if (pread(memory, &v, (size_t)bytes, (off_t)of_fd[s->fd] * ROOM + sy * s->pitch + sx * bytes) != bytes) DIE("engine: read");
		if (bytes == 2) v = (v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31;
		if (pwrite(memory, &v, 4, (off_t)of_fd[d->fd] * ROOM + (d->r[1] + y) * d->pitch + (d->r[0] + x) * 4) != 4) DIE("engine: write");
	}
	engine_jobs++;
	return true;
}

/* A picture with memory, and its pixels. */
static uint32_t *drawn_fb(int w, int h, uint32_t format, uint32_t *id)
{
	uint32_t hs[4] = { 0 }, ps[4] = { 0 }, os[4] = { 0 };
	uint64_t size;
	drmModeCreateDumbBuffer(memory, (uint32_t)w, (uint32_t)h, format == DRM_FORMAT_RGB565 ? 16 : 32, 0, &hs[0], &ps[0], &size);
	dumbs--;	/* not screen.c's */
	drmModeAddFB2(memory, (uint32_t)w, (uint32_t)h, format, hs, ps, os, id, 0);
	return mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, memory, (off_t)hs[0] * ROOM);
}
static void fill(uint32_t *px, int pitch, int x, int y, int w, int h, uint32_t c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) px[j * pitch / 4 + i] = c; }
/* What the display shows there. */
static uint32_t seen(int x, int y)
{
	pthread_mutex_lock(&lock);
	struct plane p = planes[1];
	pthread_mutex_unlock(&lock);
	uint32_t id = (uint32_t)p.v[FB_ID], v = 0;
	x += (int)(p.v[SX] >> 16) - (int)p.v[CX]; y += (int)(p.v[SY] >> 16) - (int)p.v[CY];
	if (x < 0 || y < 0 || x >= fbs[id].w || y >= fbs[id].h) return 0;
	if (pread(memory, &v, 4, (off_t)fbs[id].handle * ROOM + (off_t)y * fbs[id].pitch + x * 4) != 4) DIE("no memory there");
	return v & 0xffffff;
}

/* On screen: this framebuffer, at this place. */
static bool shows(uint32_t id, uint32_t fb, int x, int y, int w, int h)
{
	pthread_mutex_lock(&lock);
	struct plane p = *plane(id);
	pthread_mutex_unlock(&lock);
	bool ok = p.v[FB_ID] == fb && (int)p.v[CX] == x && (int)p.v[CY] == y && (int)p.v[CW] == w && (int)p.v[CH] == h;
	if (!ok) printf("     plane %u: fb %d at %d,%d %dx%d\n", id, (int)p.v[FB_ID], (int)p.v[CX], (int)p.v[CY], (int)p.v[CW], (int)p.v[CH]);
	return ok;
}
static bool rung(int who) { uint64_t n; usleep(400000); return read(screen_event(who), &n, 8) == 8; }
int64_t asleep_us;
static bool lit(int pipe, const char *mode) { return crtcs[pipe].on && !crtcs[1 - pipe].on && !strcmp(crtcs[pipe].mode.name, mode); }

static void *splash_ends(void *arg) { usleep(200000); splash = false; return arg; }

int main(int argc, char **argv)
{
	const char *t = argc > 1 ? argv[1] : "";
	int w, h, hz;
	if (!strcmp(t, "side")) {
		side = true;
		if (!screen_open(3, &w, &h)) DIE("open");
		CK("side: pictures are upright", w == 640 && h == 480 && screen_turn() == 1);
		uint32_t home = new_fb(480, 640), menu = new_fb(480, 640);
		if (!screen_start(home, 480, 640) || !screen_menu(menu, 480, 640, true)) DIE("start");
		CK("side: Home and the menu", lit(0, "480x640") && planes[1].v[FB_ID] == home && shows(45, menu, 0, 0, 480, 640));
		rung(SCREEN_HOME);
		/* 320x240 upright at the left edge, 10 from the top. */
		uint32_t small = new_fb(240, 320);
		screen_show_at(SCREEN_HOME, small, DRM_FORMAT_XRGB8888, 240, 320, 0, 10, 320, 240);
		CK("side: a place on the screen", rung(SCREEN_HOME) && shows(41, small, 10, 320, 240, 320));
		int px, py;
		screen_turned(1, 640, 480, 0, 0, &px, &py);
		CK("side: the first pixel is at the panel's lower left", px == 0 && py == 639);
		return 0;
	}
	/* The boot splash lights every display it finds. */
	crtcs[0].on = true; crtcs[0].mode = panel_modes[0];
	planes[1].v[FB_ID] = new_fb(720, 720); planes[1].v[CRTC_ID] = 30;
	if (!strcmp(t, "tv") || !strcmp(t, "old")) {
		bool old = !strcmp(t, "old");
		top_scales = !old;
		tv = true;
		crtcs[1].on = true; crtcs[1].mode = tv_modes[0];
		if (!screen_open(3, &w, &h)) DIE("open");
		CK("tv: 4K gets 1080p, pictures of 720 lines", w == 1280 && h == 720);
		/* The splash still lights the TV when Home is ready. */
		pthread_t s;
		splash = true; master = false;
		pthread_create(&s, NULL, splash_ends, NULL);
		uint32_t home = new_fb(w, h), menu = new_fb(w, h);
		if (!screen_start(home, w, h) || !screen_menu(menu, w, h, false)) DIE("start");
		usleep(100000);
		screen_mode(&w, &h, &hz);
		CK("tv: only the TV is on, at its refresh rate", lit(1, "1920x1080") && hz > 59000 && hz < 61000);
		CK("tv: Home waited for the splash", !pthread_join(s, NULL) && master);
		CK("tv: Home fills it", shows(51, home, 0, 0, 1920, 1080));
		if (old) CK("old: the menu too, on the plane that scales, put on top", shows(50, menu, 0, 0, 1920, 1080) && planes[3].v[ZPOS] == 2);
		else CK("tv: the menu too, on the top plane, not on the one that shows it red", shows(52, menu, 0, 0, 1920, 1080) && !planes[3].v[FB_ID]);
		CK("tv: no buffer of ours stays", !dumbs);
		/* Home hands over a second picture and goes on drawing: it follows by
		 * itself, and the first is not lost. */
		uint32_t one = new_fb(w, h), two = new_fb(w, h);
		int seen = commits;
		screen_show(SCREEN_HOME, one, w, h);
		CK("tv: one picture on its way, none waits", !screen_waiting() && !screen_idle(one));
		screen_show(SCREEN_HOME, two, w, h);
		CK("tv: the second waits, its buffer is taken", screen_waiting() && !screen_idle(two));
		usleep(100000);
		CK("tv: both shown, one after the other", commits == seen + 2 && planes[4].v[FB_ID] == two && screen_idle(one) && !screen_waiting() && !screen_busy());
		screen_late(true);
		screen_show(SCREEN_HOME, one, w, h); usleep(80000);
		CK("tv: from rest nothing is late", screen_late(false) == 0);
		screen_show(SCREEN_HOME, two, w, h); usleep(80000);
		CK("tv: a picture 80 ms after the last is late, told once", screen_late(false) == 1 && screen_late(false) == 0);
		uint16_t rgb[768] = { 0 };
		CK("tv: no curve", !screen_curve_size() && !screen_curve(rgb));
		return 0;
	}
	if (!strcmp(t, "crt")) {
		tv = true;
		if (!screen_open(3, &w, &h) || !screen_start(new_fb(w, h), w, h)) DIE("start");
		CK("crt: TV Signal 576i, pictures not scaled", w == 720 && h == 576 && lit(1, "720x576i"));
		return 0;
	}
	if (!strcmp(t, "flat")) {
		uint32_t home, home2, m1, m2, game, small, on;
		const int P = 720 * 4 + 64;
		one_plane = true;
		memory = memfd_create("card", 0);
		if (!screen_open(memory, &w, &h)) DIE("open");
		uint32_t *ph = drawn_fb(w, h, DRM_FORMAT_XRGB8888, &home), *ph2 = drawn_fb(w, h, DRM_FORMAT_XRGB8888, &home2);
		uint32_t *p1 = drawn_fb(w, h, DRM_FORMAT_ARGB8888, &m1), *p2 = drawn_fb(w, h, DRM_FORMAT_ARGB8888, &m2);
		fill(ph, P, 0, 0, 720, 720, 0x204060); fill(ph2, P, 0, 0, 720, 720, 0x006000);
		if (!screen_start(home, w, h)) DIE("start");
		int before = commits;
		CK("flat: an empty menu costs nothing", screen_menu(m1, w, h, true) && commits == before && !dumbs && planes[1].v[FB_ID] == home && screen_idle(m2));
		screen_show(SCREEN_HOME, home2, w, h); usleep(50000);
		CK("flat: Home goes straight to the display", planes[1].v[FB_ID] == home2 && !dumbs);
		screen_show(SCREEN_HOME, home, w, h); usleep(50000);
		/* A box at 100,200 of 50x60, half see-through, and one solid pixel. */
		fill(p2, P, 100, 200, 50, 60, 0x80800000); p2[719 * P / 4 + 719] = 0xffffffff;
		CK("flat: the menu is over it", screen_menu(m2, w, h, false) && seen(100, 200) == 0x902030 && seen(149, 259) == 0x902030 && seen(719, 719) == 0xffffff);
		CK("flat: all around it is Home", seen(99, 200) == 0x204060 && seen(150, 259) == 0x204060 && seen(100, 199) == 0x204060 && seen(100, 260) == 0x204060 && seen(0, 0) == 0x204060 && seen(718, 719) == 0x204060);
		CK("flat: Home's picture stays Home's, untouched, not given back", !screen_idle(home) && ph[200 * P / 4 + 100] == 0x204060 && dumbs == 1);
		fill(p1, P, 300, 10, 20, 20, 0xff0000ff);
		CK("flat: the menu moves", screen_menu(m1, w, h, false) && seen(300, 10) == 0xff && seen(100, 200) == 0x204060 && seen(719, 719) == 0x204060);
		fill(p2, P, 0, 0, 720, 720, 0); fill(p2, P, 310, 10, 20, 20, 0xff0000ff);
		CK("flat: and again, in the first copy", screen_menu(m2, w, h, false) && seen(300, 10) == 0x204060 && seen(329, 29) == 0xff && seen(100, 200) == 0x204060 && seen(719, 719) == 0x204060 && dumbs == 2);
		screen_show(SCREEN_HOME, home2, w, h); usleep(80000);
		CK("flat: Home changes under it", seen(329, 29) == 0xff && seen(300, 10) == 0x6000 && seen(719, 0) == 0x6000 && screen_idle(home) && !screen_idle(home2));
		struct screen_view v;
		screen_look(&v);
		CK("flat: casting sees the two pictures", v.base.fb == home2 && v.menu.fb == m2);
		/* A game with small pictures of 16 bits, scaled by nobody but us. */
		screen_take(SCREEN_GAME);
		usleep(30000);
		CK("flat: the owner changes, nothing moves", seen(0, 0) == 0x6000);
		uint16_t *pg = (uint16_t *)drawn_fb(240, 160, DRM_FORMAT_RGB565, &game);
		for (int y = 0; y < 160; y++) for (int x = 0; x < 240; x++) pg[y * (240 * 2 + 64) / 2 + x] = x < 120 ? 0xf800 : 0x001f;
		const uint32_t first = game;
		screen_show_at(SCREEN_GAME, game, DRM_FORMAT_RGB565, 240, 160, 0, 120, 720, 480); usleep(80000);
		CK("flat: a small game, scaled, under the menu", seen(0, 120) == 0xff0000 && seen(359, 599) == 0xff0000 && seen(360, 120) == 0xff && seen(0, 119) == 0 && seen(719, 600) == 0 && seen(329, 29) == 0xff);
		CK("flat: the menu closes, the game is still scaled", screen_menu(m1, w, h, true) && seen(329, 29) == 0 && seen(359, 300) == 0xff0000);
		uint32_t *ps = drawn_fb(640, 480, DRM_FORMAT_XRGB8888, &small);
		fill(ps, 640 * 4 + 64, 0, 0, 640, 480, 0x123456);
		screen_show(SCREEN_GAME, small, 640, 480); usleep(80000);
		on = (uint32_t)planes[1].v[FB_ID];
		CK("flat: one of its own size goes straight, in the middle", on == small && shows(41, small, 40, 120, 640, 480));
		screen_menu_rest(); usleep(50000);
		CK("flat: at rest the copies' memory is given back", !dumbs);
		CK("flat: a menu over it, black around", screen_menu(m2, w, h, false) && seen(310, 10) == 0xff && seen(0, 0) == 0 && seen(40, 120) == 0x123456 && seen(39, 120) == 0);
		/* The same framebuffer drawn again after it had left the display. */
		screen_menu(m1, w, h, true);
		screen_show(SCREEN_GAME, game = home2, w, h); usleep(80000);
		fill(ps, 640 * 4 + 64, 0, 0, 640, 480, 0x654321);
		screen_show(SCREEN_GAME, small, 640, 480); usleep(80000);
		CK("flat: nothing old comes back", screen_menu(m2, w, h, false) && seen(40, 120) == 0x654321);
		/* A 2D engine scales the game alone; with the menu over it, the CPU. */
		screen_menu(m1, w, h, true);
		screen_menu_rest();
		screen_show(SCREEN_GAME, home2, w, h); usleep(80000);
		engine_there = true;
		screen_show_at(SCREEN_GAME, game = first, DRM_FORMAT_RGB565, 240, 160, 0, 120, 720, 480); usleep(250000);
		CK("engine: the game, scaled, black around", engine_jobs == 1 && seen(0, 120) == 0xff0000 && seen(719, 599) == 0xff && seen(0, 119) == 0 && seen(719, 600) == 0);
		for (int x = 0; x < 240; x++) pg[x] = 0x07e0;
		screen_show_at(SCREEN_GAME, small, DRM_FORMAT_XRGB8888, 640, 480, 0, 90, 720, 540); usleep(250000);
		CK("engine: another shape", engine_jobs == 2 && seen(0, 90) == 0x654321 && seen(719, 629) == 0x654321 && seen(0, 89) == 0 && seen(0, 630) == 0);
		screen_show_at(SCREEN_GAME, game, DRM_FORMAT_RGB565, 240, 160, 0, 120, 720, 480); usleep(250000);
		CK("engine: back, nothing of the other one around it", engine_jobs == 3 && seen(0, 120) == 0xff00 && seen(0, 100) == 0 && seen(0, 610) == 0);
		CK("engine: the menu opens over what is there now", screen_menu(m2, w, h, false) && engine_jobs == 3 && seen(310, 10) == 0xff && seen(0, 120) == 0xff00 && seen(0, 123) == 0xff0000);
		screen_menu(m1, w, h, true); usleep(250000);
		CK("engine: it closes", seen(310, 10) == 0 && seen(0, 120) == 0xff00 && seen(0, 123) == 0xff0000);
		engine_refuses = true;
		int jobs = engine_jobs;
		for (int x = 0; x < 240; x++) pg[x] = 0xf800;
		screen_show_at(SCREEN_GAME, small, DRM_FORMAT_XRGB8888, 640, 480, 0, 90, 720, 540); usleep(80000);
		screen_show_at(SCREEN_GAME, game, DRM_FORMAT_RGB565, 240, 160, 0, 120, 720, 480); usleep(80000);
		CK("engine: it refuses, the CPU does it", engine_jobs == jobs && seen(0, 120) == 0xff0000 && seen(719, 599) == 0xff && seen(0, 119) == 0);
		screen_show(SCREEN_GAME, small, 640, 480); usleep(80000);
		kill(getpid(), SIGUSR2); usleep(100000);
		CK("flat: power off, the picture stays", !master && seen(40, 120) == 0x654321);
		return 0;
	}
	if (!screen_open(3, &w, &h)) DIE("open");
	uint32_t home = new_fb(w, h), menu = new_fb(w, h);
	if (!screen_start(home, w, h) || !screen_menu(menu, w, h, false)) DIE("start");
	CK("panel: Home and the menu", w == 720 && h == 720 && lit(0, "720x720") && planes[1].v[FB_ID] == home && shows(45, menu, 0, 0, 720, 720));
	rung(SCREEN_HOME); rung(SCREEN_GAME);
	int before = commits;
	event_now();
	CK("panel: an event with nothing plugged in changes nothing", !rung(SCREEN_HOME) && commits == before);
	screen_take(SCREEN_GAME);
	uint32_t game = new_fb(720, 720);
	screen_show(SCREEN_GAME, game, 720, 720);
	CK("panel: a game", rung(SCREEN_GAME) && shows(41, game, 0, 0, 720, 720));
	/* A plug going in: contacts, a list of modes not read yet, a TV that goes
	 * away for a moment once it gets a picture. */
	before = mode_sets;
	tv = true; event_now(); usleep(150000);
	tv = false; event_now(); usleep(600000);
	CK("a plug that only touches: still the panel, never dark", mode_sets == before && lit(0, "720x720"));
	told = false; tv = true; event_now(); usleep(500000);
	told = true;
	usleep(900000);
	CK("plugged in: lit once, with the TV's own mode", mode_sets == before + 1 && lit(1, "1920x1080"));
	tv = false; event_now(); usleep(700000);
	told = false; tv = true; event_now(); usleep(300000);
	told = true;
	usleep(600000);
	CK("plugged in: gone for a moment, nothing changes", mode_sets == before + 1 && lit(1, "1920x1080"));
	CK("plugged in: both are told", rung(SCREEN_HOME) && rung(SCREEN_GAME));
	screen_mode(&w, &h, &hz);
	CK("plugged in: the TV is on, the panel off", lit(1, "1920x1080") && w == 1280 && h == 720);
	CK("plugged in: the game's last picture, in the middle", shows(51, game, 420, 0, 1080, 1080));
	CK("plugged in: the menu's layer", shows(52, menu, 420, 0, 1080, 1080));
	uint32_t big = new_fb(1280, 720), wide = new_fb(640, 360);
	screen_show(SCREEN_GAME, big, 1280, 720);
	CK("plugged in: the game at the new size", rung(SCREEN_GAME) && shows(51, big, 0, 0, 1920, 1080));
	CK("plugged in: what left the screen is free", screen_idle(game) && !dumbs);
	screen_show_at(SCREEN_GAME, wide, DRM_FORMAT_XRGB8888, 640, 360, 0, 0, 1280, 720);
	CK("plugged in: a small picture the client wants scaled", rung(SCREEN_GAME) && shows(51, wide, 0, 0, 1920, 1080));
	before = commits;
	bad_link = true;
	event_now();
	CK("the TV wakes up: lit again", rung(SCREEN_GAME) && !bad_link && lit(1, "1920x1080") && shows(51, wide, 0, 0, 1920, 1080));
	screen_show(SCREEN_GAME, big, 1280, 720);
	if (!rung(SCREEN_GAME)) DIE("no picture");
	usleep(5000000);
	/* A sleep takes the TV away until it is awake too (user, 2026-12-27). */
	before = mode_sets;
	asleep_us += 3600000000LL;
	tv = false; event_now(); usleep(2600000);
	tv = true; event_now(); usleep(500000);
	CK("after a sleep: the TV is waited for, the panel stays dark", mode_sets == before && lit(1, "1920x1080"));
	tv = false;
	event_now();
	CK("unplugged: the panel again, at once", rung(SCREEN_GAME) && lit(0, "720x720"));
	screen_mode(&w, &h, &hz);
	CK("unplugged: all of the game's picture, on the plane that scales", w == 720 && h == 720 && shows(40, big, 0, 157, 720, 405) && !planes[1].v[FB_ID]);
	screen_show(SCREEN_GAME, game, 720, 720);
	CK("unplugged: its next one on the usual plane", rung(SCREEN_GAME) && shows(41, game, 0, 0, 720, 720) && !planes[0].v[FB_ID]);
	CK("panel: it reads video", screen_takes(DRM_FORMAT_NV12));
	screen_show_at(SCREEN_GAME, wide, DRM_FORMAT_NV12, 640, 360, 0, 157, 720, 405);
	CK("panel: a video, scaled", rung(SCREEN_GAME) && shows(40, wide, 0, 157, 720, 405) && !planes[1].v[FB_ID]);
	struct screen_view v;
	screen_look(&v);
	CK("casting: what is on screen", v.base.fb == wide && v.base.format == DRM_FORMAT_NV12 && v.base.h == 405 && v.menu.fb == menu);
	screen_menu(menu, 720, 720, true);
	screen_look(&v);
	CK("casting: an empty menu is not read", !v.menu.fb);
	screen_menu_rest();
	for (int i = 0; i < 100 && planes[2].v[FB_ID]; i++) usleep(1000);
	CK("an empty menu rests: its plane is off", !planes[2].v[FB_ID] && !planes[2].v[CRTC_ID]);
	CK("and comes back", screen_menu(menu, 720, 720, false) && shows(45, menu, 0, 0, 720, 720));
	screen_menu_rest();
	usleep(50000);
	CK("one with something in it does not", shows(45, menu, 0, 0, 720, 720));
	screen_show(SCREEN_GAME, big = new_fb(720, 720), 720, 720);
	if (!rung(SCREEN_GAME)) DIE("no picture");
	CK("unplugged: the curve is back", screen_curve_size() == 256);
	kill(getpid(), SIGUSR2);
	usleep(100000);
	before = commits;
	screen_show(SCREEN_GAME, game, 720, 720);
	CK("power off: the display is let go, its picture stays", !rung(SCREEN_GAME) && !master && commits == before && shows(41, big, 0, 0, 720, 720));
	return 0;
}
#else
/* PC_CONTROL, a pipe: "tv", "panel" (unplugged), "stat" (commits so far),
 * "shot FILE" (what is on screen, as PPM). */
static void shot(const char *file)
{
	int W = crtcs[tv].mode.hdisplay, H = crtcs[tv].mode.vdisplay;
	uint8_t *out = calloc((size_t)W * (size_t)H, 3);
	struct plane now[NP];
	pthread_mutex_lock(&lock);
	memcpy(now, planes, sizeof now);
	pthread_mutex_unlock(&lock);
	for (int z = 0; z < 3; z++) for (int i = 0; i < NP; i++) {
		struct plane *p = &now[i];
		drmModeFB *f;
		if ((int)p->v[ZPOS] != z || p->pipe != tv || !p->v[FB_ID] || !(f = drmModeGetFB(real_card, (uint32_t)p->v[FB_ID]))) continue;
		/* Without being root the handle is not told: the n-th buffer of this
		 * size has the n-th framebuffer of this size. */
		uint32_t nth = 0;
		for (uint32_t id = 1; id < p->v[FB_ID]; id++) { drmModeFB *g = drmModeGetFB(real_card, id); if (g) { nth += g->width == f->width && g->height == f->height; drmModeFreeFB(g); } }
		for (uint32_t h = 1; h < 64; h++) {
			struct drm_mode_map_dumb m = { .handle = h };
			if (drmIoctl(real_card, DRM_IOCTL_MODE_MAP_DUMB, &m)) continue;
			size_t size = (size_t)f->pitch * f->height;
			uint8_t *px = mmap(NULL, size, PROT_READ, MAP_SHARED, real_card, (off_t)m.offset);
			if (px == MAP_FAILED) continue;
			/* A bigger one: a page more can be mapped too. */
			size_t more = ((size + 4095) & ~4095ul) + 4096;
			void *next = mmap(NULL, more, PROT_READ, MAP_SHARED, real_card, (off_t)m.offset);
			if (next != MAP_FAILED) munmap(next, more);
			if (next != MAP_FAILED || nth--) { munmap(px, size); continue; }
			/* Not cached: read once, in order. */
			uint8_t *fast = malloc(size);
			memcpy(fast, px, size);
			munmap(px, size);
			px = fast;
			for (int y = 0; y < (int)p->v[CH] && y + (int)p->v[CY] < H; y++) for (int x = 0; x < (int)p->v[CW] && x + (int)p->v[CX] < W; x++) {
				uint32_t sw = (uint32_t)(p->v[SW] >> 16), sh = (uint32_t)(p->v[SH] >> 16);
				const uint8_t *c = px + ((p->v[SY] >> 16) + (uint64_t)y * sh / p->v[CH]) * f->pitch + ((p->v[SX] >> 16) + (uint64_t)x * sw / p->v[CW]) * 4;
				int a = z == 2 ? c[3] : 255;
				uint8_t *o = out + ((size_t)(y + (int)p->v[CY]) * (size_t)W + (size_t)(x + (int)p->v[CX])) * 3;
				for (int k = 0; k < 3; k++) { int v = c[2 - k] + o[k] * (255 - a) / 255; o[k] = (uint8_t)(v > 255 ? 255 : v); }
			}
			free(fast);
			break;
		}
		drmModeFreeFB(f);
	}
	char part[256];
	snprintf(part, sizeof part, "%s.part", file);
	FILE *o = fopen(part, "w");
	if (o) { fprintf(o, "P6\n%d %d\n255\n", W, H); fwrite(out, 3, (size_t)W * (size_t)H, o); fclose(o); rename(part, file); }
	free(out);
}
static void *control(void *arg)
{
	char line[256], name[200];
	const char *path = getenv("PC_CONTROL");
	(void)arg;
	for (;;) {
		FILE *f = path ? fopen(path, "r") : NULL;
		if (!f) return NULL;
		while (fgets(line, sizeof line, f)) {
			if (!strncmp(line, "tv", 2)) { tv = true; event_now(); }
			if (!strncmp(line, "panel", 5)) { tv = false; event_now(); }
			if (!strncmp(line, "stat", 4)) fprintf(stderr, "pc: commits %d\n", commits);
			if (sscanf(line, "shot %199s", name) == 1) shot(name);
		}
		fclose(f);
	}
}
#endif
