/* Floor of the minimal stack (docs/dev/minimal-stack.md): the first program
 * of the boot takes KMS, reads a picture of Home from the card, draws it by
 * CPU and shows it. Prints the kernel clock and the SoC's counter (runs since
 * the reset) at each step. usage: floor PICTURE.xrgb HOLD_MS */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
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

static int log_fd = 1;

static void mark(const char *what)
{
	struct timespec t;
	uint64_t c, f;
	clock_gettime(CLOCK_MONOTONIC, &t);
	__asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c));
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f));
	dprintf(log_fd, "floor: %-14s kernel=%.3f since_reset=%.3f\n", what,
	       t.tv_sec + t.tv_nsec / 1e9, (double)c / f);
}

int main(int argc, char **argv)
{
	uint32_t conns[8], crtcs[8], encs[8];
	struct drm_mode_card_res res = {0};
	struct drm_mode_modeinfo modes[64], mode = {0};
	uint32_t conn = 0, crtc = 0;
	if (argc != 3) return 2;
	/* First program of the boot: the kernel log is the only place to write. */
	if (getppid() == 1 && (log_fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC)) < 0) log_fd = 1;
	mark("main");
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) return perror("card0"), 1;
	res.connector_id_ptr = (uintptr_t)conns; res.count_connectors = 8;
	res.crtc_id_ptr = (uintptr_t)crtcs; res.count_crtcs = 8;
	res.encoder_id_ptr = (uintptr_t)encs; res.count_encoders = 8;
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) return perror("res"), 1;
	for (unsigned i = 0; i < res.count_connectors && !conn; i++) {
		struct drm_mode_get_connector c = { .connector_id = conns[i],
			.modes_ptr = (uintptr_t)modes, .count_modes = 64 };
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.count_modes) continue;
		struct drm_mode_get_encoder e = { .encoder_id = c.encoder_id };
		if (!c.encoder_id || ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) continue;
		conn = conns[i]; mode = modes[0]; crtc = e.crtc_id;
	}
	if (!conn) return fprintf(stderr, "no lit connector\n"), 1;
	mark("kms");
	struct drm_mode_create_dumb d = { .width = mode.hdisplay, .height = mode.vdisplay, .bpp = 32 };
	if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &d)) return perror("dumb"), 1;
	struct drm_mode_map_dumb m = { .handle = d.handle };
	if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m)) return perror("map"), 1;
	uint8_t *px = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, m.offset);
	if (px == MAP_FAILED) return perror("mmap"), 1;
	struct drm_mode_fb_cmd fb = { .width = d.width, .height = d.height, .pitch = d.pitch, .bpp = 32, .depth = 24, .handle = d.handle };
	if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb)) return perror("addfb"), 1;
	int pf = open(argv[1], O_RDONLY | O_CLOEXEC);
	size_t row = d.width * 4;
	uint8_t *buf = malloc(row * d.height);
	size_t got = 0; ssize_t r;
	while (pf >= 0 && got < row * d.height && (r = read(pf, buf + got, row * d.height - got)) > 0) got += r;
	mark("picture read");
	for (unsigned y = 0; y < d.height; y++) memcpy(px + y * d.pitch, buf + y * row, row);
	mark("drawn");
	struct drm_mode_crtc sc = { .set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1,
		.crtc_id = crtc, .fb_id = fb.fb_id, .mode_valid = 1, .mode = mode };
	if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &sc)) return perror("setcrtc"), 1;
	mark("setcrtc done");
	/* A page flip to the same picture: its event is the first vblank that shows it. */
	struct drm_mode_crtc_page_flip pf2 = { .crtc_id = crtc, .fb_id = fb.fb_id, .flags = DRM_MODE_PAGE_FLIP_EVENT };
	if (!ioctl(fd, DRM_IOCTL_MODE_PAGE_FLIP, &pf2)) {
		char ev[256]; struct pollfd p = { fd, POLLIN, 0 };
		if (poll(&p, 1, 500) > 0 && read(fd, ev, sizeof(ev)) > 0) mark("on screen");
	}
	dprintf(log_fd, "floor: mode %ux%u read %zu bytes\n", d.width, d.height, got);
	usleep(atoi(argv[2]) * 1000);
	return 0;
}
