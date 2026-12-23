/* Reads back what the first lit CRTC shows (32 bpp linear). usage: shot >out.xrgb ; size on stderr */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
int main(void)
{
	uint32_t crtcs[8];
	struct drm_mode_card_res r = { .crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = 8 };
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) return perror("card0"), 1;
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r)) return perror("res"), 1;
	for (unsigned i = 0; i < r.count_crtcs; i++) {
		struct drm_mode_crtc c = { .crtc_id = crtcs[i] };
		if (ioctl(fd, DRM_IOCTL_MODE_GETCRTC, &c) || !c.fb_id) continue;
		struct drm_mode_fb_cmd f = { .fb_id = c.fb_id };
		if (ioctl(fd, DRM_IOCTL_MODE_GETFB, &f)) return perror("getfb"), 1;
		/* Through PRIME: a client's imported dmabuf cannot be mapped as a dumb buffer. */
		struct drm_prime_handle m = { .handle = f.handle, .flags = DRM_CLOEXEC };
		if (ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &m)) return perror("prime"), 1;
		char *p = mmap(0, (size_t)f.pitch * f.height, PROT_READ, MAP_SHARED, m.fd, 0);
		if (p == MAP_FAILED) return perror("mmap"), 1;
		for (unsigned y = 0; y < f.height; y++) if (fwrite(p + y * f.pitch, 4, f.width, stdout) != f.width) return 1;
		fprintf(stderr, "%ux%u\n", f.width, f.height);
		return 0;
	}
	return 1;
}
