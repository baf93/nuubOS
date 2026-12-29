#define _GNU_SOURCE
#include "screenflat.h"
#include "engine2d.h"
#include <drm_fourcc.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

struct box { int x0, y0, x1, y1; };	/* x1 <= x0: empty */
struct map { uint8_t *at; void *start; size_t size; uint32_t pitch; int width, height; };

/* Two: the one on the display and the next. */
static struct buf { uint32_t fb, handle; struct map m; uint64_t below; struct box menu;
	int fd; struct box framed; } bufs[2];	/* framed: all around this is black */
static int next, W, H;
/* The picture below as the display has it, in cached memory: a KMS buffer is
 * slow to read, and the menu moves over a picture that mostly stands still. */
static uint32_t *under, *line;
static int line_w;
static uint64_t under_n;	/* counts its pictures; 0: none yet */
static bool under_old;	/* the engine has made pictures it has not seen */
static struct box menu_box;	/* what of the menu is not transparent, on the display */

bool flat_reads(uint32_t f) { return f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_ARGB8888 || f == DRM_FORMAT_RGB565; }

static bool map_handle(int card, uint32_t handle, uint64_t offset, int w, int h, uint32_t pitch, int prot, struct map *m)
{
	struct drm_mode_map_dumb d = { .handle = handle };
	if (drmIoctl(card, DRM_IOCTL_MODE_MAP_DUMB, &d)) return false;
	*m = (struct map){ .size = offset + (size_t)pitch * (size_t)h, .pitch = pitch, .width = w, .height = h };
	m->start = mmap(NULL, m->size, prot, MAP_SHARED, card, (off_t)d.offset);
	if (m->start == MAP_FAILED) return false;
	m->at = (uint8_t *)m->start + offset;
	return true;
}

/* Another's framebuffer, to read. The kernel gives a handle of our own. */
static bool map_fb(int card, uint32_t fb, struct map *m)
{
	drmModeFB2 *f = drmModeGetFB2(card, fb);
	bool ok = f && f->handles[0] && map_handle(card, f->handles[0], f->offsets[0], (int)f->width, (int)f->height, f->pitches[0], PROT_READ, m);
	if (f && f->handles[0]) drmCloseBufferHandle(card, f->handles[0]);
	if (f) drmModeFreeFB2(f);
	return ok;
}

static bool make(int card, struct buf *b)
{
	uint32_t pitch, handles[4] = { 0 }, pitches[4] = { 0 }, offsets[4] = { 0 };
	uint64_t size;
	*b = (struct buf){ 0 };
	if (drmModeCreateDumbBuffer(card, (uint32_t)W, (uint32_t)H, 32, 0, &b->handle, &pitch, &size)) return false;
	handles[0] = b->handle; pitches[0] = pitch;
	if (!map_handle(card, b->handle, 0, W, H, pitch, PROT_READ | PROT_WRITE, &b->m)) goto no;
	if (!drmModeAddFB2(card, (uint32_t)W, (uint32_t)H, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &b->fb, 0)) {
		if (!engine2d_on() || drmPrimeHandleToFD(card, b->handle, DRM_CLOEXEC, &b->fd)) b->fd = -1;
		return true;
	}
	munmap(b->m.start, b->m.size);
no:
	drmModeDestroyDumbBuffer(card, b->handle);
	*b = (struct buf){ 0 };
	return false;
}

void flat_free(int card)
{
	for (int i = 0; i < 2; i++) {
		struct buf *b = &bufs[i];
		if (!b->fb) continue;
		drmModeRmFB(card, b->fb);
		munmap(b->m.start, b->m.size);
		if (b->fd >= 0) close(b->fd);
		drmModeDestroyDumbBuffer(card, b->handle);
		*b = (struct buf){ 0 };
	}
	free(under); free(line);
	under = line = NULL;
	line_w = 0;
	under_n = 0;
}

/* One row of p, from its pixel x on, n of the display's, as 32 bits; from
 * cached memory: the source is read once, in order. */
static bool row(const struct flat_pic *p, const struct map *m, int y, int x, int n, uint32_t *out)
{
	int64_t sy = p->s[1] + (y - p->d[1]) * p->s[3] / p->d[3], first = p->s[0] + (x - p->d[0]) * p->s[2] / p->d[2];
	int64_t last = p->s[0] + (x + n - 1 - p->d[0]) * p->s[2] / p->d[2];
	if (sy < 0 || sy >= m->height || first < 0 || last >= m->width) return false;
	bool two = p->format == DRM_FORMAT_RGB565, same = p->s[2] == p->d[2];
	const uint8_t *src = m->at + (size_t)sy * m->pitch + (size_t)first * (two ? 2 : 4);
	if (same && !two) { memcpy(out, src, (size_t)n * 4); return true; }
	memcpy(line, src, (size_t)(last - first + 1) * (two ? 2 : 4));
	const uint16_t *half = (const uint16_t *)line;
	for (int i = 0; i < n; i++) {
		size_t at = same ? (size_t)i : (size_t)(p->s[0] + (x + i - p->d[0]) * p->s[2] / p->d[2] - first);
		uint32_t c = two ? half[at] : line[at];
		if (two) {
			uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
			c = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
		}
		out[i] = c;
	}
	return true;
}

/* The part of p's place that is on the display. */
static struct box on_display(const struct flat_pic *p)
{
	struct box b = { 0 };
	if (!p->fb || p->s[2] <= 0 || p->s[3] <= 0 || p->d[2] <= 0 || p->d[3] <= 0) return b;
	b.x0 = p->d[0] > 0 ? (int)p->d[0] : 0;
	b.y0 = p->d[1] > 0 ? (int)p->d[1] : 0;
	b.x1 = p->d[0] + p->d[2] < W ? (int)(p->d[0] + p->d[2]) : W;
	b.y1 = p->d[1] + p->d[3] < H ? (int)(p->d[1] + p->d[3]) : H;
	if (b.x1 <= b.x0 || b.y1 <= b.y0) b = (struct box){ 0 };
	return b;
}

static struct box both(struct box a, struct box b)
{
	if (a.x1 <= a.x0) return b;
	if (b.x1 <= b.x0) return a;
	return (struct box){ a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1 };
}

/* The colours of `top` are already multiplied by its alpha. */
static void over(uint32_t *restrict out, const uint32_t *restrict below, const uint32_t *restrict top, int n)
{
	for (int i = 0; i < n; i++) {
		uint32_t t = top[i], b = below[i], a = 255 - (t >> 24);
		uint32_t rb = (b & 0xff00ff) * a + 0x800080, g = (b >> 8 & 0xff) * a + 0x80;
		rb = (rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
		g = (g + (g >> 8)) >> 8;
		out[i] = 0xff000000 | (t + (rb | g << 8));
	}
}

static bool take_under(int card, const struct flat_pic *p)
{
	struct map m = { 0 };
	struct box b = flat_reads(p->format) ? on_display(p) : (struct box){ 0 };
	bool ok = true;
	if (b.x1 > b.x0 && !map_fb(card, p->fb, &m)) return false;
	for (int y = 0; y < H; y++) {
		uint32_t *to = under + (size_t)y * (size_t)W;
		if (y < b.y0 || y >= b.y1) { memset(to, 0, (size_t)W * 4); continue; }
		memset(to, 0, (size_t)b.x0 * 4);
		memset(to + b.x1, 0, (size_t)(W - b.x1) * 4);
		ok = ok && row(p, &m, y, b.x0, b.x1 - b.x0, to + b.x0);
	}
	if (m.start) munmap(m.start, m.size);
	under_n++;
	under_old = false;
	return ok;
}

/* A picture alone, scaled: the 2D engine's work, straight from the picture. */
static bool by_engine(int card, struct buf *b, const struct flat_pic *p)
{
	struct engine_pic from = { .fd = -1, .format = p->format }, to = { b->fd, (uint32_t)W, (uint32_t)H, b->m.pitch, DRM_FORMAT_XRGB8888, { 0 } };
	struct box d = on_display(p);
	bool ok = false;
	if (b->fd < 0 || !flat_reads(p->format) || d.x1 - d.x0 != p->d[2] || d.y1 - d.y0 != p->d[3]) return false;
	drmModeFB2 *f = drmModeGetFB2(card, p->fb);
	if (f && f->handles[0]) {
		if (f->offsets[0] || drmPrimeHandleToFD(card, f->handles[0], DRM_CLOEXEC, &from.fd)) from.fd = -1;
		drmCloseBufferHandle(card, f->handles[0]);
		from.width = f->width; from.height = f->height; from.pitch = f->pitches[0];
	}
	if (f) drmModeFreeFB2(f);
	if (from.fd < 0) return false;
	if (memcmp(&b->framed, &d, sizeof d)) {
		memset(b->m.at, 0, (size_t)H * b->m.pitch);
		b->framed = d;
	}
	memcpy(from.r, p->s, sizeof from.r);
	memcpy(to.r, p->d, sizeof to.r);
	ok = engine2d_copy(&from, &to);
	close(from.fd);
	if (!ok) return false;
	b->below = 0;
	b->menu = menu_box = (struct box){ 0 };
	under_old = true;
	return true;
}

uint32_t flat_mix(int card, int w, int h, const struct flat_pic *base, bool base_new, const struct flat_pic *menu, bool menu_new)
{
	struct map top = { 0 };
	bool ok = true;
	if (w != W || h != H) { flat_free(card); W = w; H = h; }
	int widest = W;
	if (base && base->s[2] > widest) widest = (int)base->s[2];
	if (menu && menu->s[2] > widest) widest = (int)menu->s[2];
	if (widest > line_w) {
		free(line);
		/* three rows: what row() reads, the menu, the result */
		if (!(line = malloc((size_t)widest * 12))) { line_w = 0; return 0; }
		line_w = widest;
	}
	if (!under && !(under = malloc((size_t)W * (size_t)H * 4))) return 0;
	struct buf *b = &bufs[next];
	if (!b->fb && !make(card, b)) return 0;
	if (!menu && base && engine2d_on() && by_engine(card, b, base)) return b->fb;
	b->framed = (struct box){ 0 };
	if ((base_new || !under_n || under_old) && !take_under(card, base ? base : &(struct flat_pic){ 0 })) return 0;
	struct box m = menu ? on_display(menu) : (struct box){ 0 };
	if (m.x1 > m.x0 && !map_fb(card, menu->fb, &top)) return 0;
	uint32_t *menu_row = line + line_w, *out = menu_row + line_w;
	/* A new menu is looked at whole, to know where it is; the same one only
	 * where it was. */
	struct box look = menu_new || !menu ? m : menu_box, found = { 0 };
	/* What this buffer has to get: all, or where a menu was or is. */
	struct box redo = b->below == under_n ? both(b->menu, look) : (struct box){ 0, 0, W, H };
	for (int y = redo.y0; y < redo.y1 && ok; y++) {
		const uint32_t *below = under + (size_t)y * (size_t)W;
		uint32_t *to = (uint32_t *)(b->m.at + (size_t)y * b->m.pitch);
		int x0 = look.x0, x1 = look.x1;
		if (y < look.y0 || y >= look.y1) x0 = x1 = 0;
		if (x1 > x0) {
			ok = row(menu, &top, y, x0, x1 - x0, menu_row);
			while (x1 > x0 && !menu_row[x1 - 1 - look.x0]) x1--;
			while (x1 > x0 && !menu_row[x0 - look.x0]) x0++;
			if (x1 > x0) found = both(found, (struct box){ x0, y, x1, y + 1 });
		}
		if (x1 <= x0) { memcpy(to + redo.x0, below + redo.x0, (size_t)(redo.x1 - redo.x0) * 4); continue; }
		memcpy(out, below + redo.x0, (size_t)(x0 - redo.x0) * 4);
		over(out + (x0 - redo.x0), below + x0, menu_row + (x0 - look.x0), x1 - x0);
		memcpy(out + (x1 - redo.x0), below + x1, (size_t)(redo.x1 - x1) * 4);
		memcpy(to + redo.x0, out, (size_t)(redo.x1 - redo.x0) * 4);
	}
	if (top.start) munmap(top.start, top.size);
	if (!ok) { b->below = 0; return 0; }
	menu_box = b->menu = found;
	b->below = under_n;
	return b->fb;
}

void flat_sent(void) { next = !next; }
