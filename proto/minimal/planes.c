/* Can the Quick Menu live on its own hardware plane? Lists the planes, shows a
 * picture on the primary one and slides a translucent panel over it on an
 * overlay for SECONDS, without ever touching the picture.
 * usage: planes PICTURE.xrgb SECONDS */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_fourcc.h>

static int fd;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static uint32_t buffer(uint32_t w, uint32_t h, uint32_t format, uint32_t **px, uint32_t *stride)
{
	struct drm_mode_create_dumb d = { .width = w, .height = h, .bpp = 32 };
	if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &d)) return 0;
	struct drm_mode_map_dumb m = { .handle = d.handle };
	if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m)) return 0;
	*px = mmap(0, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, m.offset);
	*stride = d.pitch / 4;
	struct drm_mode_fb_cmd2 f = { .width = w, .height = h, .pixel_format = format, .handles = { d.handle }, .pitches = { d.pitch } };
	return *px == MAP_FAILED || ioctl(fd, DRM_IOCTL_MODE_ADDFB2, &f) ? 0 : f.fb_id;
}

int main(int argc, char **argv)
{
	uint32_t conns[8], crtcs[8], planes[32], formats[128], conn = 0, crtc = 0, idx = 0, overlay = 0;
	struct drm_mode_modeinfo modes[64], mode;
	struct drm_mode_card_res r = { .connector_id_ptr = (uintptr_t)conns, .count_connectors = 8, .crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = 8 };
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
	if (argc != 3 || (fd = open("/dev/dri/card0", O_RDWR)) < 0) return 2;
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r)) return perror("res"), 1;
	for (unsigned i = 0; i < r.count_connectors && !conn; i++) {
		struct drm_mode_get_connector c = { .connector_id = conns[i], .modes_ptr = (uintptr_t)modes, .count_modes = 64 };
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.encoder_id) continue;
		struct drm_mode_get_encoder e = { .encoder_id = c.encoder_id };
		if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) continue;
		conn = conns[i]; crtc = e.crtc_id; mode = modes[0];
	}
	if (!conn) return fprintf(stderr, "no display\n"), 1;
	while (crtcs[idx] != crtc) idx++;
	struct drm_mode_get_plane_res pr = { .plane_id_ptr = (uintptr_t)planes, .count_planes = 32 };
	ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr);
	for (unsigned i = 0; i < pr.count_planes; i++) {
		struct drm_mode_get_plane p = { .plane_id = planes[i], .format_type_ptr = (uintptr_t)formats, .count_format_types = 128 };
		if (ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &p)) continue;
		int argb = 0;
		for (unsigned k = 0; k < p.count_format_types && k < 128; k++) argb |= formats[k] == DRM_FORMAT_ARGB8888;
		int here = p.possible_crtcs >> idx & 1;
		printf("plane %u: here=%d argb=%d formats=%u in use=%d\n", planes[i], here, argb, p.count_format_types, p.fb_id != 0);
		if (here && argb && i > 0) overlay = planes[i]; /* the topmost */
	}
	uint32_t *px, *op, st, ost, W = mode.hdisplay, H = mode.vdisplay, h = H / 3;
	uint32_t fb = buffer(W, H, DRM_FORMAT_XRGB8888, &px, &st), ofb = buffer(W, h, DRM_FORMAT_ARGB8888, &op, &ost);
	if (!fb || !ofb || !overlay) return perror("buffers"), 1;
	int pf = open(argv[1], O_RDONLY);
	for (unsigned y = 0; y < H; y++) if (read(pf, px + y * st, W * 4) <= 0) break;
	/* 75 % dark panel (premultiplied) with an opaque bar in it. */
	for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < W; x++)
		op[y * ost + x] = y > h / 2 - 12 && y < h / 2 + 12 && x > 60 && x < W - 60 ? 0xffffffffu : 0xc0100c18u;
	struct drm_mode_crtc sc = { .set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1, .crtc_id = crtc, .fb_id = fb, .mode_valid = 1, .mode = mode };
	if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &sc)) return perror("setcrtc"), 1;
	double t0 = now(), end = t0 + atof(argv[2]) * 1e3, worst = 0; int n = 0;
	for (double t = t0; t < end; n++) {
		int phase = n % 120, y = phase < 30 ? H - h * phase / 30 : phase < 90 ? H - h : (int)(H - h) + (int)h * (phase - 90) / 30;
		uint32_t vis = H - y;
		struct drm_mode_set_plane p = { .plane_id = overlay, .crtc_id = crtc, .fb_id = vis ? ofb : 0, .crtc_y = y, .crtc_w = W, .crtc_h = vis, .src_w = W << 16, .src_h = vis << 16 };
		if (ioctl(fd, DRM_IOCTL_MODE_SETPLANE, &p)) return perror("setplane"), 1;
		double u = now(); if (u - t > worst) worst = u - t; t = u;
	}
	printf("overlay %u: %d moves, %.1f per second, slowest %.1f ms\n", overlay, n, n / ((now() - t0) / 1e3), worst);
	return 0;
}
