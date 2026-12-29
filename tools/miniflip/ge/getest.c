/* getest [ROUNDS] : the 2D engine against the CPU, speed and picture (day one). Lines "GE ...".
 * What screenflat.c would hand over: a game's small picture to the whole screen, and a copy of the screen. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include "mstar_ge.h"

static int card, ge, N = 60;
struct pic { uint32_t w, h, pitch, format, handle; int fd; uint8_t *at; size_t size; };

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double cpu(void) { struct rusage u; getrusage(RUSAGE_SELF, &u); return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3; }

static int make(struct pic *p, uint32_t w, uint32_t h, uint32_t format)
{
	struct drm_mode_create_dumb c = { .width = w, .height = h, .bpp = format == DRM_FORMAT_RGB565 ? 16 : 32 };
	struct drm_mode_map_dumb m = { 0 };
	struct drm_prime_handle f = { .flags = O_CLOEXEC };
	if (ioctl(card, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return perror("GE dumb"), 0;
	m.handle = f.handle = c.handle;
	if (ioctl(card, DRM_IOCTL_MODE_MAP_DUMB, &m) || ioctl(card, DRM_IOCTL_PRIME_HANDLE_TO_FD, &f)) return perror("GE prime"), 0;
	*p = (struct pic){ w, h, c.pitch, format, c.handle, f.fd, mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, card, m.offset), c.size };
	return p->at != MAP_FAILED;
}

static uint32_t wide(uint16_t c) { uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31; return 0xff000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }

/* As the CPU does it today: the source line in cached memory, the nearest pixel in the middle. */
static void by_cpu(const struct pic *s, const struct pic *d, uint8_t *to, size_t pitch)
{
	static uint32_t line[2048], out[2048];
	for (uint32_t y = 0; y < d->h; y++) {
		uint32_t sy = (2 * y + 1) * s->h / (2 * d->h);
		memcpy(line, s->at + sy * s->pitch, s->pitch);
		for (uint32_t x = 0; x < d->w; x++) {
			uint32_t sx = (2 * x + 1) * s->w / (2 * d->w);
			out[x] = s->format == DRM_FORMAT_RGB565 ? wide(((uint16_t *)line)[sx]) : line[sx] | 0xff000000;
		}
		memcpy(to + y * pitch, out, d->w * 4);
	}
}

static int by_ge(const struct pic *s, const struct pic *d, int op)
{
	unsigned long tag;
	struct mstar_ge_opdata o = { .op = op };
	struct mstar_ge_buf b[2] = { { .fd = s->fd, .cfg = { s->w, s->h, s->pitch, s->format } }, { .fd = d->fd, .cfg = { d->w, d->h, d->pitch, d->format } } };
	struct mstar_ge_job_request r = { &tag, &o, 1, b, 2 };
	if (op == MSTAR_GE_OP_STRBLT) o.strblt = (struct mstar_ge_strblt){ 0, 0, s->w - 1, s->h - 1, 0, 0, d->w - 1, d->h - 1, MSTAR_GE_ROTATION_0 };
	else o.bitblt = (struct mstar_ge_bitblt){ 0, 0, 0, 0, d->w - 1, d->h - 1, MSTAR_GE_ROTATION_0 };
	return ioctl(ge, MSTAR_GE_IOCTL_QUEUE, &r);
}

static void save(const char *name, const uint8_t *at, size_t pitch, uint32_t w, uint32_t h)
{
	FILE *f = fopen(name, "w");
	if (!f) return;
	fprintf(f, "P6 %u %u 255\n", w, h);
	for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) { const uint8_t *p = at + y * pitch + x * 4; fputc(p[2], f); fputc(p[1], f); fputc(p[0], f); }
	fclose(f);
}

static void try(const char *name, uint32_t sw, uint32_t sh, uint32_t format, uint32_t W, uint32_t H, int op)
{
	struct pic s, d;
	char file[64];
	uint32_t seed = 1, same = 0, near = 0, worst = 0;
	if (!make(&s, sw, sh, format) || !make(&d, W, H, DRM_FORMAT_XRGB8888)) { printf("GE FAIL %s: buffers\n", name); return; }
	for (uint32_t y = 0; y < sh; y++) for (uint32_t x = 0; x < sw; x++) {
		/* frame, stripes of one pixel, noise */
		uint32_t c = !x || !y || x == sw - 1 || y == sh - 1 ? 0xffffff : y < sh / 3 ? (x & 1 ? 0xff0000 : 0x0000ff) : y < sh * 2 / 3 ? x * 255 / sw << 8 | y * 255 / sh : (seed = seed * 1103515245 + 12345) >> 8;
		if (format == DRM_FORMAT_RGB565) ((uint16_t *)(s.at + y * s.pitch))[x] = (c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 31);
		else ((uint32_t *)(s.at + y * s.pitch))[x] = c;
	}
	uint8_t *want = malloc((size_t)W * H * 4), *got = malloc((size_t)W * H * 4);
	by_cpu(&s, &d, want, W * 4);
	double t = now(), c = cpu();
	for (int i = 0; i < N; i++) by_cpu(&s, &d, d.at, d.pitch);
	double tc = (now() - t) / N, cc = (cpu() - c) / N;
	memset(d.at, 0x55, d.size);
	if (by_ge(&s, &d, op)) { printf("GE FAIL %s: ", name); fflush(stdout); perror("queue"); return; }
	for (uint32_t y = 0; y < H; y++) memcpy(got + y * W * 4, d.at + y * d.pitch, W * 4);
	t = now(); c = cpu();
	for (int i = 0; i < N; i++) by_ge(&s, &d, op);
	double tg = (now() - t) / N, cg = (cpu() - c) / N;
	for (size_t i = 0; i < (size_t)W * H * 4; i++) {
		uint32_t e = i % 4 == 3 ? 0 : abs(want[i] - got[i]);
		same += !e; near += e < 9;
		if (e > worst) worst = e;
	}
	printf("GE %s: CPU %.2f ms (%.2f of the core), engine %.2f ms (%.2f of the core), same %.1f %%, near %.1f %%, worst %u\n",
	       name, tc, cc, tg, cg, same * 100. / (W * H * 4), near * 100. / (W * H * 4), worst);
	snprintf(file, sizeof(file), "ge-%s-cpu.ppm", name); save(file, want, W * 4, W, H);
	snprintf(file, sizeof(file), "ge-%s.ppm", name); save(file, got, W * 4, W, H);
	free(want); free(got);
	struct drm_mode_destroy_dumb k = { s.handle };
	munmap(s.at, s.size); close(s.fd); ioctl(card, DRM_IOCTL_MODE_DESTROY_DUMB, &k);
	k.handle = d.handle; munmap(d.at, d.size); close(d.fd); ioctl(card, DRM_IOCTL_MODE_DESTROY_DUMB, &k);
}

int main(int argc, char **argv)
{
	if (argc > 1) N = atoi(argv[1]);
	if (N < 1) N = 1;
	card = open("/dev/dri/card0", O_RDWR | O_CLOEXEC); ge = open("/dev/mstar-ge", O_RDWR | O_CLOEXEC);
	if (card < 0 || ge < 0) return printf("GE FAIL no %s\n", ge < 0 ? "engine" : "card"), 1;
	try("copy", 752, 560, DRM_FORMAT_XRGB8888, 752, 560, MSTAR_GE_OP_BITBLT);
	try("copy16", 752, 560, DRM_FORMAT_RGB565, 752, 560, MSTAR_GE_OP_BITBLT);
	try("gba", 240, 160, DRM_FORMAT_RGB565, 752, 501, MSTAR_GE_OP_STRBLT);
	try("snes", 256, 224, DRM_FORMAT_RGB565, 747, 560, MSTAR_GE_OP_STRBLT);
	try("psx", 320, 240, DRM_FORMAT_RGB565, 747, 560, MSTAR_GE_OP_STRBLT);
	try("x2", 320, 240, DRM_FORMAT_XRGB8888, 640, 480, MSTAR_GE_OP_STRBLT);
	try("smaller", 1024, 768, DRM_FORMAT_XRGB8888, 752, 560, MSTAR_GE_OP_STRBLT);
	/* what must be refused, not run */
	struct pic a, b;
	if (make(&a, 64, 64, DRM_FORMAT_RGB565) && make(&b, 64, 64, DRM_FORMAT_XRGB8888)) {
		struct pic out = b; out.h = 4096;
		int bad = by_ge(&a, &out, MSTAR_GE_OP_BITBLT) == 0;
		struct pic big = a; big.w = 65;
		bad |= by_ge(&big, &b, MSTAR_GE_OP_STRBLT) == 0 && big.pitch < 65 * 2;
		big = b; big.w = 65; bad |= by_ge(&a, &big, MSTAR_GE_OP_BITBLT) == 0;
		printf(bad ? "GE FAIL a wrong request was run\n" : "GE refuses wrong requests\n");
	}
	return 0;
}
