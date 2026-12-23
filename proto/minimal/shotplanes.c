/* Every plane in use on the display: one "x y w h" + newline header per plane
 * (from its CRTC_* properties), then its pixels, 32 bpp. usage: shotplanes > out */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
int main(void)
{
	uint32_t planes[32];
	struct drm_mode_get_plane_res pr = { .plane_id_ptr = (uintptr_t)planes, .count_planes = 32 };
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 }, atomic = { DRM_CLIENT_CAP_ATOMIC, 1 };
	if (fd < 0) return 1;
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &atomic); /* lists CRTC_X... */
	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)) return 1;
	for (unsigned i = 0; i < pr.count_planes; i++) {
		struct drm_mode_get_plane p = { .plane_id = planes[i] };
		uint32_t ids[64]; uint64_t vals[64]; int g[4] = {0};
		if (ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &p) || !p.fb_id) continue;
		struct drm_mode_obj_get_properties op = { .obj_id = planes[i], .obj_type = DRM_MODE_OBJECT_PLANE, .props_ptr = (uintptr_t)ids, .prop_values_ptr = (uintptr_t)vals, .count_props = 64 };
		ioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &op);
		for (unsigned k = 0; k < op.count_props && k < 64; k++) {
			static const char *n[] = { "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };
			struct drm_mode_get_property q = { .prop_id = ids[k] };
			ioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &q);
			for (int j = 0; j < 4; j++) if (!strcmp(q.name, n[j])) g[j] = (int)vals[k];
		}
		struct drm_mode_fb_cmd f = { .fb_id = p.fb_id };
		if (ioctl(fd, DRM_IOCTL_MODE_GETFB, &f)) continue;
		struct drm_prime_handle m = { .handle = f.handle, .flags = DRM_CLOEXEC };
		if (ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &m)) continue;
		char *px = mmap(0, (size_t)f.pitch * f.height, PROT_READ, MAP_SHARED, m.fd, 0);
		if (px == MAP_FAILED) continue;
		printf("%d %d %u %u\n", g[0], g[1], f.width, f.height);
		for (unsigned y = 0; y < f.height; y++) fwrite(px + y * f.pitch, 4, f.width, stdout);
		fprintf(stderr, "plane %u at %d,%d buffer %ux%u shown %dx%d\n", planes[i], g[0], g[1], f.width, f.height, g[2], g[3]);
	}
	return 0;
}
