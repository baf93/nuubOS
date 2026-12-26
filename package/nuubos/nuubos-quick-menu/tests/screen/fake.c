/* A display that is not there: screen.c's functions and the few of libdrm
 * that gamewl.c calls, 60 Hz, the last picture kept to look at. */
#define _GNU_SOURCE
#include "fake.h"
#include "screen.h"
#include <drm_fourcc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drmMode.h>

struct fake_state fake = { .home = true };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct fb { uint32_t format; int w, h; uint64_t at; bool live; } fbs[256];
static uint64_t dumb_at[256];
static uint32_t nfb = 1, nhandle = 1, want, shown;
static struct fake_shot wanted;
static uint64_t end;
static int card = -1, event = -1, watch = -1;

static void *vblanks(void *a)
{
	(void)a;
	for (;;) {
		uint64_t one = 1;
		usleep(16667);
		pthread_mutex_lock(&lock);
		fake.stood++;
		if (want && fake.late > 0) fake.late--; /* the GPU is still at it */
		else if (want) {
			fake.stay[fake.stood < 7 ? fake.stood : 7]++;
			fake.stood = 0;
			struct fb *f = &fbs[want];
			fake.shot = wanted;
			fake.shot.format = f->format;
			fake.shot.pictures++;
			wanted.pictures = fake.shot.pictures;
			if (f->at != UINT64_MAX && pread(card, fake.shot.px, (size_t)f->w * (size_t)f->h * 4, (off_t)f->at) != (ssize_t)f->w * f->h * 4) abort();
			shown = want;
			fake.changes++;
			if (fake.watching && write(watch, &one, 8) != 8) abort();
			want = 0;
			if (write(event, &one, 8) != 8) abort();
		}
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

int fake_start(void)
{
	pthread_t t;
	card = memfd_create("card", 0);
	event = eventfd(0, EFD_NONBLOCK);
	watch = eventfd(0, EFD_NONBLOCK);
	pthread_create(&t, NULL, vblanks, NULL);
	return card;
}

/* A menu's layer: half red at its first pixel, the rest transparent. */
static uint64_t menu_changes;
void fake_menu(uint32_t first)
{
	uint32_t handle[4] = { 0 }, pitch[4] = { 0 }, offsets[4] = { 0 };
	uint64_t size;
	drmModeCreateDumbBuffer(card, FAKE_W, FAKE_H, 32, 0, handle, pitch, &size);
	if (pwrite(card, &first, 4, (off_t)dumb_at[handle[0]]) != 4) abort();
	drmModeAddFB2(card, FAKE_W, FAKE_H, DRM_FORMAT_ARGB8888, handle, pitch, offsets, &fake.menu, 0);
	fake.dumb--; fake.fbs--;
	menu_changes++;
}

struct fake_shot fake_look(void)
{
	pthread_mutex_lock(&lock);
	struct fake_shot s = fake.shot;
	pthread_mutex_unlock(&lock);
	return s;
}

void screen_mode(int *w, int *h, int *mhz) { *w = FAKE_W; *h = fake.small ? FAKE_H / 2 : FAKE_H; *mhz = 60000; }
void fake_resize(void) { uint64_t one = 1; fake.small = true; if (write(event, &one, 8) != 8) abort(); }
int screen_event(int who) { return who == SCREEN_GAME ? event : -1; }
int screen_owner(void) { return fake.home ? SCREEN_HOME : SCREEN_GAME; }
void screen_take(int who) { pthread_mutex_lock(&lock); fake.home = who == SCREEN_HOME; want = 0; pthread_mutex_unlock(&lock); }
/* The planes are known once the display is lit, after gamewl_start(). */
bool screen_takes(uint32_t f) { return fake.lit && (f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_NV12); }
bool screen_busy(void) { pthread_mutex_lock(&lock); bool b = want; pthread_mutex_unlock(&lock); return b; }
bool screen_idle(uint32_t fb) { pthread_mutex_lock(&lock); bool i = fake.home || (fb != want && fb != shown); pthread_mutex_unlock(&lock); return i; }
int screen_curve_size(void) { return 256; }
bool screen_curve(const uint16_t *rgb) { fake.curve = rgb ? rgb[255] : 0; fake.curves++; return true; }

int screen_turn(void) { return 0; }
void screen_mm(int *w, int *h) { *w = 71; *h = 72; }
void screen_native(int *w, int *h) { *w = FAKE_W * 3 / 2; *h = FAKE_H * 3 / 2; }
int screen_watch(bool on) { fake.watching = on; return watch; }
void screen_look(struct screen_view *v)
{
	pthread_mutex_lock(&lock);
	*v = (struct screen_view){ .menu_changes = menu_changes, .changes = fake.changes, .width = FAKE_W, .height = fake.small ? FAKE_H / 2 : FAKE_H, .base_fits = true };
	if (shown) v->base = (struct screen_pic){ shown, fbs[shown].format, fbs[shown].w, fbs[shown].h, fake.shot.x, fake.shot.y, fake.shot.dw, fake.shot.dh, false };
	if (fake.menu) v->menu = (struct screen_pic){ .fb = fake.menu, .width = fbs[fake.menu].w, .height = fbs[fake.menu].h };
	pthread_mutex_unlock(&lock);
}
/* gamecopy.c reads them back. */
drmModeFB2Ptr drmModeGetFB2(int fd, uint32_t id)
{
	drmModeFB2 *f = calloc(1, sizeof *f);
	(void)fd;
	f->fb_id = id; f->width = (uint32_t)fbs[id].w; f->height = (uint32_t)fbs[id].h; f->pixel_format = fbs[id].format;
	f->handles[0] = 300; f->pitches[0] = f->width * 4; f->offsets[0] = (uint32_t)fbs[id].at;
	return f;
}
void drmModeFreeFB2(drmModeFB2Ptr p) { free(p); }
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *out) { (void)fd; (void)handle; (void)flags; *out = dup(card); return 0; }

bool screen_show_at(int who, uint32_t fb, uint32_t format, int w, int h, int x, int y, int dw, int dh)
{
	(void)who;
	pthread_mutex_lock(&lock);
	if (fb && fb < nfb && (fbs[fb].format == DRM_FORMAT_NV12) != (format == DRM_FORMAT_NV12)) { fprintf(stderr, "FAIL: another format was said\n"); exit(1); }
	if (!fb || fb >= nfb || !fbs[fb].live) { fprintf(stderr, "FAIL: a dead framebuffer was shown\n"); exit(1); }
	want = fb;
	wanted.w = w; wanted.h = h; wanted.x = x; wanted.y = y; wanted.dw = dw; wanted.dh = dh;
	pthread_mutex_unlock(&lock);
	return true;
}

int drmModeCreateDumbBuffer(int fd, uint32_t w, uint32_t h, uint32_t bpp, uint32_t flags, uint32_t *handle, uint32_t *pitch, uint64_t *size)
{
	(void)bpp; (void)flags;
	*pitch = w * 4;
	*size = (uint64_t)*pitch * h;
	*handle = nhandle++;
	dumb_at[*handle] = end;
	end += (*size + 4095) & ~4095ull;
	fake.dumb++;
	return ftruncate(fd, (off_t)end);
}
int drmModeMapDumbBuffer(int fd, uint32_t handle, uint64_t *at) { (void)fd; *at = dumb_at[handle]; return 0; }
int drmModeDestroyDumbBuffer(int fd, uint32_t handle) { (void)fd; (void)handle; fake.dumb--; return 0; }
int drmPrimeFDToHandle(int fd, int prime, uint32_t *handle) { (void)fd; (void)prime; *handle = 200; return 0; }
int drmCloseBufferHandle(int fd, uint32_t handle) { (void)fd; (void)handle; return 0; }
int drmModeAddFB2(int fd, uint32_t w, uint32_t h, uint32_t format, const uint32_t handles[4], const uint32_t pitches[4], const uint32_t offsets[4], uint32_t *id, uint32_t flags)
{
	(void)fd; (void)pitches; (void)offsets; (void)flags;
	pthread_mutex_lock(&lock);
	*id = nfb++;
	fbs[*id] = (struct fb){ format, (int)w, (int)h, handles[0] == 200 ? UINT64_MAX : dumb_at[handles[0]], true };
	pthread_mutex_unlock(&lock);
	fake.fbs++;
	return 0;
}
int drmModeRmFB(int fd, uint32_t id)
{
	(void)fd;
	pthread_mutex_lock(&lock);
	if (!fake.home && (id == shown || id == want)) { fprintf(stderr, "FAIL: a framebuffer on screen was removed\n"); exit(1); }
	fbs[id].live = false;
	pthread_mutex_unlock(&lock);
	fake.fbs--;
	return 0;
}
