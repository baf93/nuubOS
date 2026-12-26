// nuubOS bezel around the picture: RetroArch's own code (patches 0010, 0018
// and 0019, the theme's parts included) from package/emulators/common, drawn
// on the CPU only when the screen or the picture's place changes.
#include "nuubos_bezel.h"

#include "stbi.h"

// What the shared code takes from RetroArch: an image as 0xAARRGGBB.
struct texture_image {
	unsigned width, height;
	uint32_t *pixels;
};

static bool image_texture_load(texture_image *im, const char *path) {
	int w, h, n;
	unsigned char *px = stbi_load(path, &w, &h, &n, 4);
	if (px == nullptr)
		return false;
	im->width = w;
	im->height = h;
	im->pixels = (uint32_t *)px;
	for (size_t i = 0; i < (size_t)w * h; i++) {
		const unsigned char *p = px + i * 4;
		im->pixels[i] = (uint32_t)p[3] << 24 | p[0] << 16 | p[1] << 8 | p[2];
	}
	return true;
}

static void image_texture_free(texture_image *im) {
	stbi_image_free(im->pixels);
	im->pixels = nullptr;
}

#include "nuubos_bezel_render.h"

namespace nuubos {

bool bezelInit() {
	nuubos_bezel_parse();
	return nuubos_bezel.enabled;
}

void bezelRender(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh) {
	nuubos_bezel_render(out, W, H, ox, oy, sw, sh);
}

}  // namespace nuubos
