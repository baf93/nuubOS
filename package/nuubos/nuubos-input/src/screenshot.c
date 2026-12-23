/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-screenshot: the picture on the screen as a PNG.
 *
 * Reads the framebuffer the first active CRTC scans out (what the panel or
 * the HDMI screen shows: labwc's composed output with every window and
 * overlay) through DRM_IOCTL_MODE_GETFB2 and a PRIME mmap, and writes it
 * as an RGB PNG into the active profile's screenshots folder (the folder
 * game screenshots use, synced the same way), or into DIR. Posts
 * game.screenshot.saved|failed: the same card, sound and light as a game
 * screenshot.
 *
 * nuubos-inputd runs it for the screenshot chord outside RetroArch (Home,
 * Quick Menu, ports, terminal, browser, streaming). A video on its own
 * overlay plane is not in the primary framebuffer and is not captured.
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

/* Converts one framebuffer row (32-bit or RGB565, linear) to RGB. */
static void convert_row(const uint8_t *src, uint8_t *dst, uint32_t width, uint32_t format)
{
	for (uint32_t x = 0; x < width; x++) {
		uint8_t r, g, b;

		if (format == DRM_FORMAT_RGB565) {
			uint16_t p = (uint16_t)(src[2 * x] | src[2 * x + 1] << 8);

			r = (uint8_t)((p >> 11 & 0x1f) * 255 / 31);
			g = (uint8_t)((p >> 5 & 0x3f) * 255 / 63);
			b = (uint8_t)((p & 0x1f) * 255 / 31);
		} else {
			uint32_t p;

			memcpy(&p, src + 4 * x, 4);
			if (format == DRM_FORMAT_XBGR8888 || format == DRM_FORMAT_ABGR8888) {
				r = (uint8_t)p;
				g = (uint8_t)(p >> 8);
				b = (uint8_t)(p >> 16);
			} else {
				r = (uint8_t)(p >> 16);
				g = (uint8_t)(p >> 8);
				b = (uint8_t)p;
			}
		}
		dst[3 * x] = r;
		dst[3 * x + 1] = g;
		dst[3 * x + 2] = b;
	}
}

static int read_fb(int fd, uint32_t fb_id, struct picture *pic)
{
	drmModeFB2Ptr fb = drmModeGetFB2(fd, fb_id);
	struct dma_buf_sync sync = { 0 };
	int dmafd = -1, rc = -1, bpp;
	size_t size, stride;
	uint8_t *map = MAP_FAILED, *row = NULL;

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
		bpp = 4;
		break;
	case DRM_FORMAT_RGB565:
		bpp = 2;
		break;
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
	map = mmap(NULL, size, PROT_READ, MAP_SHARED, dmafd, 0);
	if (map == MAP_FAILED) {
		fprintf(stderr, "nuubos-screenshot: mmap: %s\n", strerror(errno));
		goto done;
	}
	sync.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ;
	(void)ioctl(dmafd, DMA_BUF_IOCTL_SYNC, &sync);

	pic->width = fb->width;
	pic->height = fb->height;
	stride = 1 + (size_t)pic->width * 3;
	pic->rows = malloc(stride * pic->height);
	/* one plain copy per row out of the (write-combined) buffer first */
	row = malloc((size_t)pic->width * (size_t)bpp);
	if (!pic->rows || !row)
		goto done;
	for (uint32_t y = 0; y < pic->height; y++) {
		memcpy(row, map + fb->offsets[0] + (size_t)y * fb->pitches[0], (size_t)pic->width * (size_t)bpp);
		pic->rows[y * stride] = 0;
		convert_row(row, pic->rows + y * stride + 1, pic->width, fb->pixel_format);
	}
	rc = 0;
done:
	if (map != MAP_FAILED) {
		sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
		(void)ioctl(dmafd, DMA_BUF_IOCTL_SYNC, &sync);
		munmap(map, size);
	}
	free(row);
	if (dmafd >= 0)
		close(dmafd);
	drmModeFreeFB2(fb);
	return rc;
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
		res = drmModeGetResources(fd);
		for (int i = 0; res && rc != 0 && i < res->count_crtcs; i++) {
			drmModeCrtcPtr crtc = drmModeGetCrtc(fd, res->crtcs[i]);

			if (crtc && crtc->buffer_id && crtc->mode_valid)
				rc = read_fb(fd, crtc->buffer_id, pic);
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
