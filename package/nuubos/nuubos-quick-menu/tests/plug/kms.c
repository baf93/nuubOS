/* The few of libdrm that screen.c calls, as the H700 with DE33: the panel's
 * pipe has a scaler only on its lowest plane, the TV's on the two lowest. A
 * mistake the real driver refuses, or shows, ends the test. */
#define _GNU_SOURCE
#include "screen.h"
#include <drm_fourcc.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define DIE(...) do { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); printf("FAIL: " __VA_ARGS__); puts(""); fflush(stdout); _exit(1); } while (0)
#define CK(what, ok) do { if (!(ok)) DIE("%s", what); printf("ok   %s\n", what); } while (0)

enum { FB_ID = 1, CRTC_ID, SX, SY, SW, SH, CX, CY, CW, CH, ZPOS, TYPE, FENCE, GAMMA, GAMMA_N, LINK, SIDE, NPROP };
static const char *names[] = { "", "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "zpos", "type",
	"OUT_FENCE_PTR", "GAMMA_LUT", "GAMMA_LUT_SIZE", "link-status", "panel orientation" };
static struct plane { uint32_t id; int pipe; bool vi, primary; uint64_t v[NPROP]; } planes[] = {
	{ 40, 0, true, false, { [ZPOS] = 0 } }, { 41, 0, false, true, { [ZPOS] = 1, [TYPE] = 1 } }, { 45, 0, false, false, { [ZPOS] = 2 } },
	{ 50, 1, true, false, { [ZPOS] = 0 } }, { 51, 1, true, true, { [ZPOS] = 1, [TYPE] = 1 } }, { 52, 1, false, false, { [ZPOS] = 2 } },
};
#define NP 6
static struct { drmModeModeInfo mode; bool on; } crtcs[2];	/* ids 30, 31 */
static struct { int w, h; bool live; } fbs[300];
static uint32_t nfb = 1;
static bool tv, bad_link, master = true, side;
static int plug_fd[2], commits, dumbs;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

#define MODE(n, w, h, hz, t, f) { .name = n, .hdisplay = w, .vdisplay = h, .htotal = w + 100, .vtotal = h + 20, .clock = (uint32_t)((w + 100) * (h + 20) / 1000 * hz), .type = t, .flags = f }
static drmModeModeInfo panel_modes[] = { MODE("720x720", 720, 720, 60, DRM_MODE_TYPE_PREFERRED, 0) };
static drmModeModeInfo side_modes[] = { MODE("480x640", 480, 640, 60, DRM_MODE_TYPE_PREFERRED, 0) };
static drmModeModeInfo tv_modes[] = {
	MODE("3840x2160", 3840, 2160, 60, DRM_MODE_TYPE_PREFERRED, 0), MODE("1920x1080i", 1920, 1080, 30, 0, DRM_MODE_FLAG_INTERLACE),
	MODE("1920x1080", 1920, 1080, 50, 0, 0), MODE("1920x1080", 1920, 1080, 60, 0, 0), MODE("1280x720", 1280, 720, 60, 0, 0),
	MODE("720x576i", 720, 576, 25, 0, DRM_MODE_FLAG_INTERLACE),
};

int plug_socket(void) { socketpair(AF_UNIX, SOCK_DGRAM, 0, plug_fd); return plug_fd[0]; }
static void event_now(void)
{
	static const char other[] = "add@/x\0ACTION=add\0SUBSYSTEM=usb", drm[] = "change@/devices/x\0ACTION=change\0SUBSYSTEM=drm\0HOTPLUG=1";
	if (write(plug_fd[1], other, sizeof other) < 0 || write(plug_fd[1], drm, sizeof drm) < 0) DIE("socket");
}

int drmSetClientCap(int fd, uint64_t c, uint64_t v) { (void)fd; (void)c; (void)v; return 0; }
int drmDropMaster(int fd) { (void)fd; master = false; return 0; }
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
		.connection = !t || tv ? DRM_MODE_CONNECTED : DRM_MODE_DISCONNECTED, .count_modes = t ? tv ? 6 : 0 : 1,
		.modes = t ? tv_modes : side ? side_modes : panel_modes, .count_encoders = 1, .encoders = &e[t] };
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
	if (mode) {
		crtcs[pipe].mode = *mode;
		if (n != 1 || (*conn == 11 && !tv)) DIE("lit a display that is not there");
		if (*conn == 11) bad_link = false;
		if (!fb || !fbs[fb].live || fbs[fb].w != mode->hdisplay || fbs[fb].h != mode->vdisplay) DIE("a picture that does not fit the mode");
	}
	for (int i = 0; i < NP; i++) if (planes[i].pipe == pipe) { planes[i].v[FB_ID] = mode && planes[i].primary ? fb : 0; planes[i].v[CRTC_ID] = mode && planes[i].primary ? id : 0; }
	pthread_mutex_unlock(&lock);
	return 0;
}
drmModePlaneResPtr drmModeGetPlaneResources(int fd)
{
	static uint32_t p[NP] = { 40, 41, 45, 50, 51, 52 };
	static drmModePlaneRes r = { .count_planes = NP, .planes = p };
	(void)fd;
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
		else { if (i < LINK) continue; v = i == LINK ? id == 11 && bad_link : id == 10 && side; }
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
static void *vblank(void *fd) { uint64_t one = 1; usleep(8000); if (write((int)(intptr_t)fd, &one, 8) < 0) DIE("fence"); close((int)(intptr_t)fd); return NULL; }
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
		if (!fbs[p->v[FB_ID]].live) DIE("a dead framebuffer");
		if (p->v[SW] && !p->vi && (p->v[SW] >> 16 != p->v[CW] || p->v[SH] >> 16 != p->v[CH])) {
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
int drmModeCreateDumbBuffer(int fd, uint32_t w, uint32_t h, uint32_t bpp, uint32_t flags, uint32_t *handle, uint32_t *pitch, uint64_t *size) { (void)fd; (void)bpp; (void)flags; *handle = 1; *pitch = w * 4; *size = (uint64_t)*pitch * h; dumbs++; return 0; }
int drmModeDestroyDumbBuffer(int fd, uint32_t handle) { (void)fd; (void)handle; dumbs--; return 0; }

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
static bool lit(int pipe, const char *mode) { return crtcs[pipe].on && !crtcs[1 - pipe].on && !strcmp(crtcs[pipe].mode.name, mode); }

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
	if (!strcmp(t, "tv")) {
		tv = true;
		crtcs[1].on = true; crtcs[1].mode = tv_modes[0];
		if (!screen_open(3, &w, &h)) DIE("open");
		CK("tv: 4K gets 1080p, pictures of 720 lines", w == 1280 && h == 720);
		uint32_t home = new_fb(w, h), menu = new_fb(w, h);
		if (!screen_start(home, w, h) || !screen_menu(menu, w, h, false)) DIE("start");
		usleep(100000);
		screen_mode(&w, &h, &hz);
		CK("tv: only the TV is on, at its refresh rate", lit(1, "1920x1080") && hz > 59000 && hz < 61000);
		CK("tv: Home fills it", shows(51, home, 0, 0, 1920, 1080));
		CK("tv: the menu too, on the plane that scales, put on top", shows(50, menu, 0, 0, 1920, 1080) && planes[3].v[ZPOS] == 2);
		CK("tv: no buffer of ours stays", !dumbs);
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
	tv = true;
	event_now();
	CK("plugged in: both are told", rung(SCREEN_HOME) && rung(SCREEN_GAME));
	screen_mode(&w, &h, &hz);
	CK("plugged in: the TV is on, the panel off", lit(1, "1920x1080") && w == 1280 && h == 720);
	CK("plugged in: the game's last picture, in the middle", shows(51, game, 420, 0, 1080, 1080));
	CK("plugged in: the menu's layer", shows(50, menu, 420, 0, 1080, 1080));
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
	tv = false;
	event_now();
	CK("unplugged: the panel again", rung(SCREEN_GAME) && lit(0, "720x720"));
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
