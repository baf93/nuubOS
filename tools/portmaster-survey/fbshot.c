/* fbshot: what the screen shows right now (development only,
 * tools/portmaster-survey). Reads the framebuffer of the biggest plane of
 * the active CRTC (direct scan-out or labwc's composed output) through
 * PRIME, prints
 *   fbshot WxH fmt nonblack=F colors=N
 * (F = share of sampled pixels brighter than near-black, N = distinct
 * colours among the samples, 5 bits per channel) and, with a path, writes a
 * quarter-size PPM thumbnail there. Exit 2 when no plane can be read. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static void rgb(const uint8_t *p, uint32_t fmt, uint8_t *o)
{
	switch (fmt) {
	case DRM_FORMAT_XBGR8888:
	case DRM_FORMAT_ABGR8888:
		o[0] = p[0], o[1] = p[1], o[2] = p[2];
		break;
	case DRM_FORMAT_RGB565: {
		uint16_t v = p[0] | p[1] << 8;
		o[0] = (v >> 11) << 3, o[1] = ((v >> 5) & 63) << 2, o[2] = (v & 31) << 3;
		break;
	}
	default: /* XRGB8888 / ARGB8888: B G R X in memory */
		o[0] = p[2], o[1] = p[1], o[2] = p[0];
	}
}

int main(int argc, char **argv)
{
	int drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	uint32_t crtc = 0, best = 0;
	uint64_t area = 0;

	if (drm < 0)
		return perror("/dev/dri/card0"), 2;
	drmDropMaster(drm);
	drmSetClientCap(drm, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
	drmModeResPtr res = drmModeGetResources(drm);
	for (int i = 0; res && i < res->count_crtcs && !crtc; i++) {
		drmModeCrtcPtr c = drmModeGetCrtc(drm, res->crtcs[i]);
		if (c && c->mode_valid)
			crtc = c->crtc_id;
		drmModeFreeCrtc(c);
	}
	drmModePlaneResPtr pr = drmModeGetPlaneResources(drm);
	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		drmModePlanePtr p = drmModeGetPlane(drm, pr->planes[i]);
		if (p && crtc && p->crtc_id == crtc && p->fb_id) {
			drmModeFB2Ptr fb = drmModeGetFB2(drm, p->fb_id);
			if (fb && (uint64_t)fb->width * fb->height > area) {
				area = (uint64_t)fb->width * fb->height;
				best = p->fb_id;
			}
			drmModeFreeFB2(fb);
		}
		drmModeFreePlane(p);
	}
	if (!best)
		return puts("fbshot none"), 2;
	drmModeFB2Ptr fb = drmModeGetFB2(drm, best);
	int dmafd = -1;
	char f[5] = {0};
	memcpy(f, &fb->pixel_format, 4);
	if ((fb->modifier != DRM_FORMAT_MOD_LINEAR && fb->modifier != DRM_FORMAT_MOD_INVALID) ||
	    drmPrimeHandleToFD(drm, fb->handles[0], DRM_CLOEXEC, &dmafd))
		return printf("fbshot %ux%u %s unreadable modifier=%llx\n", fb->width, fb->height, f,
			      (unsigned long long)fb->modifier), 2;
	size_t size = (size_t)fb->pitches[0] * fb->height + fb->offsets[0];
	const uint8_t *map = mmap(NULL, size, PROT_READ, MAP_SHARED, dmafd, 0);
	if (map == MAP_FAILED)
		return puts("fbshot mmap failed"), 2;
	unsigned bpp = fb->pixel_format == DRM_FORMAT_RGB565 ? 2 : 4;
	unsigned tw = fb->width / 4, th = fb->height / 4, lit = 0, n = 0, colors = 0;
	uint8_t *thumb = malloc((size_t)tw * th * 3), *seen = calloc(1, 32768);
	for (unsigned y = 0; y < th; y++)
		for (unsigned x = 0; x < tw; x++) {
			uint8_t *o = thumb + ((size_t)y * tw + x) * 3;
			rgb(map + fb->offsets[0] + (size_t)(y * 4) * fb->pitches[0] + (x * 4) * bpp,
			    fb->pixel_format, o);
			unsigned k = (o[0] >> 3) << 10 | (o[1] >> 3) << 5 | o[2] >> 3;
			colors += !seen[k];
			seen[k] = 1;
			lit += o[0] + o[1] + o[2] > 3 * 24;
			n++;
		}
	printf("fbshot %ux%u %s nonblack=%.3f colors=%u\n", fb->width, fb->height, f,
	       n ? (double)lit / n : 0, colors);
	if (argc > 1) {
		FILE *out = fopen(argv[1], "wb");
		if (out) {
			fprintf(out, "P6\n%u %u\n255\n", tw, th);
			fwrite(thumb, 3, (size_t)tw * th, out);
			fclose(out);
		}
	}
	return 0;
}
