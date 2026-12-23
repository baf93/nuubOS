/* First picture of the boot: the last Home (QOI, saved by nuubUI at shutdown),
 * decoded straight into a KMS buffer. Gives up DRM master at once and keeps
 * the buffer alive in the background until nuubUI has replaced it.
 * usage: first PICTURE.qoi */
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
#include <drm/drm.h>
#include <drm/drm_mode.h>

static void say(const char *what)
{
	struct timespec t;
	int k = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	clock_gettime(CLOCK_MONOTONIC, &t);
	dprintf(k < 0 ? 2 : k, "first: %.3f %s\n", t.tv_sec + t.tv_nsec / 1e9, what);
	if (k >= 0) close(k);
}

/* Every read stays inside the file, every write inside w x h. */
static int decode(const uint8_t *p, size_t n, uint32_t *out, uint32_t stride, uint32_t w, uint32_t h)
{
	uint32_t seen[64] = {0}, c = 0;
	const uint8_t *end = p + n;
	int run = 0;

	for (uint32_t y = 0; y < h; y++, out += stride) {
		for (uint32_t x = 0; x < w; x++) {
			if (run) { run--; out[x] = c; continue; }
			if (end - p < 4) return -1;
			uint8_t b = *p++, r = c >> 16, g = c >> 8, bl = c;
			if (b == 0xfe) { r = p[0]; g = p[1]; bl = p[2]; p += 3; }
			else if (b == 0xff) return -1; /* no alpha in ours */
			else if (b >> 6 == 0) { c = seen[b]; out[x] = c; continue; }
			else if (b >> 6 == 1) { r += (b >> 4 & 3) - 2; g += (b >> 2 & 3) - 2; bl += (b & 3) - 2; }
			else if (b >> 6 == 2) { int dg = (b & 63) - 32; uint8_t d = *p++; r += dg - 8 + (d >> 4); g += dg; bl += dg - 8 + (d & 15); }
			else { run = b & 63; out[x] = c; continue; }
			c = (uint32_t)r << 16 | (uint32_t)g << 8 | bl;
			seen[(r * 3 + g * 5 + bl * 7 + 255 * 11) % 64] = c;
			out[x] = c;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	uint32_t conns[8], conn = 0, crtc = 0;
	struct drm_mode_modeinfo modes[64];
	struct drm_mode_card_res res = { .connector_id_ptr = (uintptr_t)conns, .count_connectors = 8 };
	struct stat st;
	int fd, qf;

	if (argc != 2 || (qf = open(argv[1], O_RDONLY | O_CLOEXEC)) < 0 || fstat(qf, &st) || st.st_size < 22) return 1;
	if ((fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC)) < 0 || ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) return 1;
	uint8_t *q = malloc(st.st_size);
	if (!q || read(qf, q, st.st_size) != st.st_size || memcmp(q, "qoif", 4)) return 1;
	uint32_t w = q[4] << 24 | q[5] << 16 | q[6] << 8 | q[7], h = q[8] << 24 | q[9] << 16 | q[10] << 8 | q[11];
	unsigned m = 0;
	for (unsigned i = 0; i < res.count_connectors && !conn; i++) {
		struct drm_mode_get_connector c = { .connector_id = conns[i], .modes_ptr = (uintptr_t)modes, .count_modes = 64 };
		struct drm_mode_get_encoder e;
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.encoder_id || !c.count_modes) continue;
		e = (struct drm_mode_get_encoder){ .encoder_id = c.encoder_id };
		if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e) || !e.crtc_id) continue;
		conn = conns[i]; crtc = e.crtc_id;
		/* nuubUI's choice, so its first frame does not change the mode. */
		for (unsigned k = 0; k < c.count_modes && k < 64; k++) if (modes[k].type & DRM_MODE_TYPE_PREFERRED) { m = k; break; }
	}
	/* Another display than the one it was drawn for: no picture. */
	if (!conn || modes[m].hdisplay != w || modes[m].vdisplay != h) return 1;
	struct drm_mode_create_dumb d = { .width = w, .height = h, .bpp = 32 };
	if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &d)) return 1;
	struct drm_mode_map_dumb md = { .handle = d.handle };
	if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &md)) return 1;
	uint32_t *px = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, md.offset);
	struct drm_mode_fb_cmd fb = { .width = w, .height = h, .pitch = d.pitch, .bpp = 32, .depth = 24, .handle = d.handle };
	if (px == MAP_FAILED || ioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb)) return 1;
	if (decode(q + 14, st.st_size - 14, px, d.pitch / 4, w, h)) return 1;
	struct drm_mode_crtc sc = { .set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1, .crtc_id = crtc, .fb_id = fb.fb_id, .mode_valid = 1, .mode = modes[m] };
	if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &sc)) return 1;
	say("last Home on screen");
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	free(q);
	if (fork() > 0) return 0;
	sleep(20);
	return 0;
}
