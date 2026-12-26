/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-screenshot: the picture on the screen as a PNG.
 *
 * Puts together what the planes of the first active CRTC scan out, as the
 * panel or the HDMI screen shows it (with labwc one plane has it all; without,
 * Home or the game, a video and the menu each have their own), read through
 * DRM_IOCTL_MODE_GETFB2 and a PRIME mmap, and writes it as an RGB PNG into the active profile's screenshots folder (the folder
 * game screenshots use, synced the same way), or into DIR. Posts
 * game.screenshot.saved|failed: the same card, sound and light as a game
 * screenshot.
 *
 * nuubos-inputd runs it for the screenshot chord outside RetroArch (Home,
 * Quick Menu, ports, terminal, browser, streaming).
 *
 * Usage: nuubos-screenshot [DIR]
 */
#include <errno.h>
#include <stdbool.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/dma-buf.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <zlib.h>
#include <nuubos/notify.h>

#define ACTIVE_USER "/run/nuubos/user/active"
#define USERS_DIR "/userdata/users"

struct picture {
	uint32_t width, height;
	uint8_t *rows; /* PNG scanlines: filter byte 0 + RGB */
};

static int mkdir_p(const char *path)
{
	char tmp[512];

	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
			return -1;
		*p = '/';
	}
	return mkdir(tmp, 0755) != 0 && errno != EEXIST ? -1 : 0;
}

/* One plane: the part src (16.16) of the framebuffer, scaled to dst. */
struct layer {
	uint32_t fb, plane; /* plane 0: the CRTC's own picture */
	uint64_t z, alpha;
	int64_t src[4], dst[4];
};

static uint8_t clip(int v)
{
	return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* Pixel x of a row as 0xAARRGGBB, colours premultiplied. */
static uint32_t pixel(const uint8_t *row, const uint8_t *uv, uint32_t x, uint32_t format)
{
	uint32_t p;

	if (format == DRM_FORMAT_NV12) { /* BT.709, limited range */
		int y = 298 * (row[x] - 16), u = uv[x & ~1u] - 128, v = uv[x | 1u] - 128;

		return 0xff000000u | (uint32_t)clip((y + 459 * v + 128) >> 8) << 16 |
		       (uint32_t)clip((y - 55 * u - 136 * v + 128) >> 8) << 8 |
		       clip((y + 541 * u + 128) >> 8);
	}
	if (format == DRM_FORMAT_RGB565) {
		p = (uint32_t)(row[2 * x] | row[2 * x + 1] << 8);
		return 0xff000000u | (p >> 11) * 255 / 31 << 16 | (p >> 5 & 0x3f) * 255 / 63 << 8 | (p & 0x1f) * 255 / 31;
	}
	memcpy(&p, row + 4 * x, 4);
	if (format == DRM_FORMAT_XBGR8888 || format == DRM_FORMAT_ABGR8888)
		p = (p & 0xff00ff00u) | (p & 0xff) << 16 | (p >> 16 & 0xff);
	if (format == DRM_FORMAT_XRGB8888 || format == DRM_FORMAT_XBGR8888)
		p |= 0xff000000u;
	return p;
}

/* Another picture took the place of the one just copied: a game draws the next
 * one into it by now. */
static bool moved_on(int fd, const struct layer *l)
{
	drmModePlanePtr p = l->plane ? drmModeGetPlane(fd, l->plane) : NULL;
	bool other = p && p->fb_id && p->fb_id != l->fb;

	drmModeFreePlane(p);
	return other;
}

/* A framebuffer's lines, copied out of it in one go. */
struct copy {
	uint8_t *data;
	size_t size;
	uint32_t width, height, format, pitch[2], offset[2];
};

static int copy_fb(int fd, uint32_t id, struct copy *c)
{
	drmModeFB2Ptr fb = drmModeGetFB2(fd, id);
	struct dma_buf_sync sync = { 0 };
	int dmafd = -1, rc = -1;
	size_t size;
	uint8_t *map;

	if (!fb) {
		fprintf(stderr, "nuubos-screenshot: GETFB2: %s\n", strerror(errno));
		return -1;
	}
	if (fb->modifier != DRM_FORMAT_MOD_LINEAR && fb->modifier != DRM_FORMAT_MOD_INVALID) {
		fprintf(stderr, "nuubos-screenshot: tiled framebuffer (modifier 0x%llx)\n",
			(unsigned long long)fb->modifier);
		goto done;
	}
	switch (fb->pixel_format) {
	case DRM_FORMAT_XRGB8888: case DRM_FORMAT_ARGB8888:
	case DRM_FORMAT_XBGR8888: case DRM_FORMAT_ABGR8888:
	case DRM_FORMAT_RGB565:
		break;
	case DRM_FORMAT_NV12:
		if (fb->handles[0] == fb->handles[1])
			break;
		/* fall through */
	default:
		fprintf(stderr, "nuubos-screenshot: format %.4s not supported\n",
			(char *)&fb->pixel_format);
		goto done;
	}
	if (!fb->handles[0] ||
	    (drmPrimeHandleToFD(fd, fb->handles[0], DRM_CLOEXEC | DRM_RDWR, &dmafd) &&
	     drmPrimeHandleToFD(fd, fb->handles[0], DRM_CLOEXEC, &dmafd))) {
		fprintf(stderr, "nuubos-screenshot: PRIME export: %s\n", strerror(errno));
		goto done;
	}
	size = (size_t)fb->pitches[0] * fb->height + fb->offsets[0];
	if (fb->pixel_format == DRM_FORMAT_NV12 && (size_t)fb->pitches[1] * ((fb->height + 1) / 2) + fb->offsets[1] > size)
		size = (size_t)fb->pitches[1] * ((fb->height + 1) / 2) + fb->offsets[1];
	if (c->size < size) {
		free(c->data);
		c->data = malloc(size);
		c->size = c->data ? size : 0;
		if (!c->data)
			goto done;
		memset(c->data, 0, size); /* its pages now, not while copying */
	}
	map = mmap(NULL, size, PROT_READ, MAP_SHARED | MAP_POPULATE, dmafd, 0);
	if (map == MAP_FAILED) {
		fprintf(stderr, "nuubos-screenshot: mmap: %s\n", strerror(errno));
		goto done;
	}
	sync.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ;
	(void)ioctl(dmafd, DMA_BUF_IOCTL_SYNC, &sync);
	memcpy(c->data, map, size);
	sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
	(void)ioctl(dmafd, DMA_BUF_IOCTL_SYNC, &sync);
	munmap(map, size);
	c->width = fb->width;
	c->height = fb->height;
	c->format = fb->pixel_format;
	for (int i = 0; i < 2; i++) {
		c->pitch[i] = fb->pitches[i];
		c->offset[i] = fb->offsets[i];
	}
	rc = 0;
done:
	if (dmafd >= 0)
		close(dmafd);
	/* GETFB2 gave handles of our own: closed, or each try keeps one. */
	for (int i = 0; i < 4; i++)
		if (fb->handles[i] && (i == 0 || fb->handles[i] != fb->handles[0]))
			drmCloseBufferHandle(fd, fb->handles[i]);
	drmModeFreeFB2(fb);
	return rc;
}

static struct layer layer_of(int fd, const drmModePlane *p);

static int draw_layer(int fd, struct layer *l, struct picture *pic)
{
	struct copy c = { 0 };
	size_t stride = 1 + (size_t)pic->width * 3;

	/* Copied whole at once, and again if the game changed picture meanwhile:
	 * read line by line, one at 60 a second came out torn, with black
	 * bands of the picture being drawn (2026-12-26). */
	for (int n = 0;; n++) {
		if (copy_fb(fd, l->fb, &c)) {
			free(c.data);
			return -1;
		}
		if (n == 9 || !moved_on(fd, l))
			break;
		drmModePlanePtr p = drmModeGetPlane(fd, l->plane);
		if (p && p->fb_id)
			*l = layer_of(fd, p);
		drmModeFreePlane(p);
	}
	if (l->dst[2] <= 0 || l->dst[3] <= 0) {
		free(c.data);
		return 0;
	}
	for (int64_t y = l->dst[1] < 0 ? 0 : l->dst[1]; y < l->dst[1] + l->dst[3] && y < pic->height; y++) {
		int64_t sy = (l->src[1] + (y - l->dst[1]) * l->src[3] / l->dst[3]) >> 16;
		const uint8_t *row = c.data + c.offset[0] + (size_t)sy * c.pitch[0];
		const uint8_t *uv = c.data + c.offset[1] + (size_t)(sy / 2) * c.pitch[1];
		uint8_t *out = pic->rows + (size_t)y * stride + 1;

		if (sy >= c.height)
			break;
		for (int64_t x = l->dst[0] < 0 ? 0 : l->dst[0]; x < l->dst[0] + l->dst[2] && x < pic->width; x++) {
			int64_t sx = (l->src[0] + (x - l->dst[0]) * l->src[2] / l->dst[2]) >> 16;
			uint32_t p, under;

			if (sx >= c.width)
				break;
			p = pixel(row, uv, (uint32_t)sx, c.format);
			under = 65535 - (p >> 24) * 257 * (uint32_t)(l->alpha >> 8) / 255;
			for (int k = 0; k < 3; k++) {
				uint32_t v = (p >> (16 - 8 * k) & 0xff) * (uint32_t)(l->alpha >> 8) / 255;

				out[3 * x + k] = clip((int)(v + (out[3 * x + k] * under + 32767) / 65535));
			}
		}
	}
	free(c.data);
	return 0;
}

/* The plane's place, from its properties. */
static struct layer layer_of(int fd, const drmModePlane *p)
{
	static const char *const names[] = { "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };
	struct layer l = { .fb = p->fb_id, .plane = p->plane_id, .z = p->plane_id, .alpha = 0xffff };
	drmModeObjectPropertiesPtr all = drmModeObjectGetProperties(fd, p->plane_id, DRM_MODE_OBJECT_PLANE);

	for (uint32_t i = 0; all && i < all->count_props; i++) {
		drmModePropertyPtr prop = drmModeGetProperty(fd, all->props[i]);

		if (!prop)
			continue;
		for (int n = 0; n < 8; n++)
			if (strcmp(prop->name, names[n]) == 0)
				*(n < 4 ? &l.src[n] : &l.dst[n - 4]) = n == 4 || n == 5 ? (int32_t)all->prop_values[i] : (int64_t)all->prop_values[i];
		if (strcmp(prop->name, "zpos") == 0)
			l.z = all->prop_values[i];
		if (strcmp(prop->name, "alpha") == 0)
			l.alpha = all->prop_values[i];
		drmModeFreeProperty(prop);
	}
	drmModeFreeObjectProperties(all);
	return l;
}

static int by_z(const void *a, const void *b)
{
	uint64_t x = ((const struct layer *)a)->z, y = ((const struct layer *)b)->z;

	return x < y ? -1 : x > y;
}

static int draw_crtc(int fd, const drmModeCrtc *crtc, struct picture *pic)
{
	struct layer l[16];
	int n = 0, drawn = 0;
	drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);

	for (uint32_t i = 0; planes && i < planes->count_planes && n < 16; i++) {
		drmModePlanePtr p = drmModeGetPlane(fd, planes->planes[i]);

		if (p && p->crtc_id == crtc->crtc_id && p->fb_id) {
			l[n] = layer_of(fd, p);
			if (l[n].src[2] > 0 && l[n].src[3] > 0 && l[n].dst[2] > 0 && l[n].dst[3] > 0)
				n++;
		}
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(planes);
	if (!n && crtc->buffer_id) {
		l[n++] = (struct layer){ .fb = crtc->buffer_id, .alpha = 0xffff,
			.src = { 0, 0, (int64_t)crtc->mode.hdisplay << 16, (int64_t)crtc->mode.vdisplay << 16 },
			.dst = { 0, 0, crtc->mode.hdisplay, crtc->mode.vdisplay } };
	}
	if (!n)
		return -1;
	qsort(l, (size_t)n, sizeof(l[0]), by_z);
	pic->width = crtc->mode.hdisplay;
	pic->height = crtc->mode.vdisplay;
	pic->rows = calloc(1 + (size_t)pic->width * 3, pic->height); /* black, filter 0 */
	for (int i = 0; pic->rows && i < n; i++)
		drawn += draw_layer(fd, &l[i], pic) == 0;
	if (drawn)
		return 0;
	free(pic->rows);
	pic->rows = NULL;
	return -1;
}

/* A panel mounted on its side or upside down: the picture upright. */
static void upright(int fd, const drmModeRes *res, uint32_t crtc_id, struct picture *pic)
{
	int turn = 0; /* quarter turns, as a Wayland output transform */
	uint32_t w = pic->width, h = pic->height, W, H;
	uint8_t *rows;

	for (int i = 0; i < res->count_connectors; i++) {
		drmModeConnectorPtr c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		drmModeEncoderPtr e = c && c->encoder_id ? drmModeGetEncoder(fd, c->encoder_id) : NULL;

		for (int k = 0; e && e->crtc_id == crtc_id && k < c->count_props; k++) {
			drmModePropertyPtr p = drmModeGetProperty(fd, c->props[k]);

			for (int v = 0; p && strcmp(p->name, "panel orientation") == 0 && v < p->count_enums; v++)
				if (p->enums[v].value == c->prop_values[k])
					turn = strcmp(p->enums[v].name, "Left Side Up") == 0 ? 1 :
					       strcmp(p->enums[v].name, "Upside Down") == 0 ? 2 :
					       strcmp(p->enums[v].name, "Right Side Up") == 0 ? 3 : 0;
			drmModeFreeProperty(p);
		}
		drmModeFreeEncoder(e);
		drmModeFreeConnector(c);
	}
	if (!turn)
		return;
	W = turn & 1 ? h : w;
	H = turn & 1 ? w : h;
	rows = calloc(1 + (size_t)W * 3, H);
	if (!rows)
		return;
	for (uint32_t y = 0; y < H; y++)
		for (uint32_t x = 0; x < W; x++) {
			uint32_t px = turn == 1 ? y : turn == 2 ? W - 1 - x : H - 1 - y;
			uint32_t py = turn == 1 ? W - 1 - x : turn == 2 ? H - 1 - y : x;

			memcpy(rows + y * (1 + (size_t)W * 3) + 1 + 3 * x, pic->rows + py * (1 + (size_t)w * 3) + 1 + 3 * px, 3);
		}
	free(pic->rows);
	*pic = (struct picture){ W, H, rows };
}

/* The first card with an active CRTC. */
static int capture(struct picture *pic)
{
	for (int card = 0; card < 4; card++) {
		char path[32];
		drmModeResPtr res;
		int fd, rc = -1;

		snprintf(path, sizeof(path), "/dev/dri/card%d", card);
		fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		/* All planes, with where they are; only asked, nothing is set. */
		drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
		drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
		res = drmModeGetResources(fd);
		for (int i = 0; res && rc != 0 && i < res->count_crtcs; i++) {
			drmModeCrtcPtr crtc = drmModeGetCrtc(fd, res->crtcs[i]);

			if (crtc && crtc->mode_valid)
				rc = draw_crtc(fd, crtc, pic);
			if (rc == 0)
				upright(fd, res, crtc->crtc_id, pic);
			drmModeFreeCrtc(crtc);
		}
		drmModeFreeResources(res);
		close(fd);
		if (rc == 0)
			return 0;
	}
	return -1;
}

static int put_chunk(FILE *out, const char *type, const uint8_t *data, uint32_t len)
{
	uint8_t head[8] = { (uint8_t)(len >> 24), (uint8_t)(len >> 16), (uint8_t)(len >> 8), (uint8_t)len };
	uint32_t crc;
	uint8_t tail[4];

	memcpy(head + 4, type, 4);
	crc = (uint32_t)crc32(0, head + 4, 4);
	if (len)
		crc = (uint32_t)crc32(crc, data, len);
	tail[0] = (uint8_t)(crc >> 24);
	tail[1] = (uint8_t)(crc >> 16);
	tail[2] = (uint8_t)(crc >> 8);
	tail[3] = (uint8_t)crc;
	return fwrite(head, 1, 8, out) == 8 &&
	       (!len || fwrite(data, 1, len, out) == len) &&
	       fwrite(tail, 1, 4, out) == 4 ? 0 : -1;
}

static int write_png(const char *path, const struct picture *pic)
{
	static const uint8_t signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	uint8_t ihdr[13] = {
		(uint8_t)(pic->width >> 24), (uint8_t)(pic->width >> 16), (uint8_t)(pic->width >> 8), (uint8_t)pic->width,
		(uint8_t)(pic->height >> 24), (uint8_t)(pic->height >> 16), (uint8_t)(pic->height >> 8), (uint8_t)pic->height,
		8, 2, 0, 0, 0, /* 8-bit RGB, deflate, no filter method, no interlace */
	};
	uLong raw = (uLong)(1 + (size_t)pic->width * 3) * pic->height;
	uLongf zlen = compressBound(raw);
	uint8_t *z = malloc(zlen);
	FILE *out;
	int rc = -1;

	/* level 1: a 1080p picture compresses in well under a second on an A53 */
	if (!z || compress2(z, &zlen, pic->rows, raw, 1) != Z_OK) {
		free(z);
		return -1;
	}
	out = fopen(path, "wb");
	if (out) {
		rc = fwrite(signature, 1, 8, out) == 8 &&
		     put_chunk(out, "IHDR", ihdr, sizeof(ihdr)) == 0 &&
		     put_chunk(out, "IDAT", z, (uint32_t)zlen) == 0 &&
		     put_chunk(out, "IEND", NULL, 0) == 0 ? 0 : -1;
		if (fflush(out) != 0 || fsync(fileno(out)) != 0)
			rc = -1;
		if (fclose(out) != 0)
			rc = -1;
	}
	free(z);
	return rc;
}

/* <dir>/nuubOS-YYYYMMDD-HHMMSS[-N].png, a name not taken yet. */
static int pick_name(const char *dir, char *path, size_t size)
{
	time_t now = time(NULL);
	struct tm tm;
	char stamp[32];

	localtime_r(&now, &tm);
	strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
	for (int n = 0; n < 100; n++) {
		if (n == 0)
			snprintf(path, size, "%s/nuubOS-%s.png", dir, stamp);
		else
			snprintf(path, size, "%s/nuubOS-%s-%d.png", dir, stamp, n);
		if (access(path, F_OK) != 0)
			return 0;
	}
	return -1;
}

static int default_dir(char *dir, size_t size)
{
	char user[128] = "";
	FILE *f = fopen(ACTIVE_USER, "r");

	if (!f)
		return -1;
	if (!fgets(user, sizeof(user), f))
		user[0] = '\0';
	fclose(f);
	user[strcspn(user, "\r\n")] = '\0';
	if (!user[0] || strchr(user, '/') || strcmp(user, ".") == 0 || strcmp(user, "..") == 0)
		return -1;
	snprintf(dir, size, "%s/%s/screenshots", USERS_DIR, user);
	return 0;
}

static void notify(bool ok)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.screenshot",
			    ok ? "game.screenshot.saved" : "game.screenshot.failed");
	(void)nuubos_notify_send(&n);
}

int main(int argc, char **argv)
{
	struct picture pic = { 0 };
	char dir[384], path[512], tmp[560];
	bool ok = false;
	/* --quiet DIR: no notification (the web Theme Studio's live view
	 * takes one after every change: no toast, sound or light). */
	bool quiet = argc > 2 && strcmp(argv[1], "--quiet") == 0;

	if (quiet) {
		argv++;
		argc--;
	}
	if (argc > 1)
		snprintf(dir, sizeof(dir), "%s", argv[1]);
	else if (default_dir(dir, sizeof(dir)) != 0) {
		fprintf(stderr, "nuubos-screenshot: no active profile\n");
		notify(false);
		return 1;
	}
	if (capture(&pic) == 0 && mkdir_p(dir) == 0 && pick_name(dir, path, sizeof(path)) == 0) {
		/* written aside and renamed: Syncthing never sees half a file */
		snprintf(tmp, sizeof(tmp), "%s/.nuubos-screenshot.%d.tmp", dir, (int)getpid());
		if (write_png(tmp, &pic) == 0 && chmod(tmp, 0644) == 0 && rename(tmp, path) == 0) {
			ok = true;
			printf("%s\n", path);
		} else {
			fprintf(stderr, "nuubos-screenshot: writing %s: %s\n", path, strerror(errno));
			unlink(tmp);
		}
	}
	free(pic.rows);
	if (!quiet)
		notify(ok);
	return ok ? 0 : 1;
}
