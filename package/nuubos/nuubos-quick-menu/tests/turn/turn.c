#include "gameturn.h"
#include "screen.h"
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* Every pixel tells where it is. */
static uint32_t color(int x, int y) { return (uint32_t)(x * 2) << 16 | (uint32_t)(y * 2) << 8 | 0x40; }
static bool near(uint32_t a, uint32_t b)
{
	for (int i = 0; i < 24; i += 8) if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 2) return false;
	return true;
}

int main(void)
{
	enum { W = 96, H = 64, PW = 48, PH = 32 };
	struct gbm_device *g = gbm_create_device(open("/dev/dri/renderD128", O_RDWR));
	struct gbm_bo *in = g ? gbm_bo_create(g, PW, PH, GBM_FORMAT_XRGB8888, GBM_BO_USE_LINEAR | GBM_BO_USE_RENDERING) : NULL;
	if (!in) { printf("skip no linear buffer here\n"); return 0; }
	uint32_t stride;
	void *data = NULL, *map = gbm_bo_map(in, 0, 0, PW, PH, GBM_BO_TRANSFER_WRITE, &stride, &data);
	if (!map) { printf("skip the buffer cannot be written\n"); return 0; }
	for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) ((uint32_t *)map)[y * (int)stride / 4 + x] = color(x, y);
	gbm_bo_unmap(in, data);
	unsigned tex = 0;
	for (int turn = 1; turn < 4; turn++) {
		int w = turn & 1 ? H : W, h = turn & 1 ? W : H, fd = -1, bad = 0;
		uint32_t s = 0;
		unsigned to = 0;
		if (!turn_target(w, h, &fd, &s, &to)) { printf("skip the GPU cannot draw in it\n"); return 0; }
		struct turn_job j = { .from = { gbm_bo_get_fd(in), -1 }, .format = DRM_FORMAT_XRGB8888, .stride = { gbm_bo_get_stride(in) }, .width = PW, .height = PH,
			.tex = &tex, .x = 10, .y = 20, .w = PW, .h = PH, .W = W, .H = H, .turn = turn, .to = &to };
		if (!turn_picture(&j)) { printf("FAIL turn %d\n", turn); return 1; }
		usleep(100000);
		struct gbm_import_fd_data i = { .fd = fd, .width = (uint32_t)w, .height = (uint32_t)h, .stride = s, .format = GBM_FORMAT_XRGB8888 };
		struct gbm_bo *out = gbm_bo_import(g, GBM_BO_IMPORT_FD, &i, GBM_BO_USE_LINEAR);
		void *od = NULL;
		uint32_t *px = out ? gbm_bo_map(out, 0, 0, (uint32_t)w, (uint32_t)h, GBM_BO_TRANSFER_READ, &stride, &od) : NULL;
		if (!px) { printf("skip the result cannot be read\n"); return 0; }
		for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
			int a, b;
			bool inside = x >= 10 && x < 10 + PW && y >= 20 && y < 20 + PH;
			screen_turned(turn, W, H, x, y, &a, &b);
			if (!near(px[b * (int)stride / 4 + a], inside ? color(x - 10, y - 20) : 0)) bad++;
		}
		gbm_bo_unmap(out, od);
		gbm_bo_destroy(out);
		if (bad) { printf("FAIL turn %d: %d wrong pixels\n", turn, bad); return 1; }
		printf("ok   turned %d quarter(s) by the GPU, every pixel in its place\n", turn);
	}
	return 0;
}
