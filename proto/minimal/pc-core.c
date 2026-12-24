/* A made-up libretro game to look at RetroArch's drawing (pc-ra.sh): borders,
 * a checkerboard of single pixels, colours, an F that shows how it is turned,
 * a moving bar. PC_CORE="WIDTH HEIGHT ASPECT TURNS RGB32". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libretro.h"
static retro_environment_t env; static retro_video_refresh_t video; static retro_input_poll_t poll_input;
static int W = 256, H = 224, turns, deep, t; static float aspect = 4 / 3.f;
static uint32_t px[1024 * 1024]; static uint16_t px16[1024 * 1024];
void retro_set_environment(retro_environment_t e) { bool no = true; env = e; e(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no); }
void retro_set_video_refresh(retro_video_refresh_t f) { video = f; }
void retro_set_input_poll(retro_input_poll_t f) { poll_input = f; }
void retro_set_input_state(retro_input_state_t f) { (void)f; }
void retro_set_audio_sample(retro_audio_sample_t f) { (void)f; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t f) { (void)f; }
void retro_init(void) { const char *s = getenv("PC_CORE"); if (s) sscanf(s, "%d %d %f %d %d", &W, &H, &aspect, &turns, &deep); }
void retro_deinit(void) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_get_system_info(struct retro_system_info *i) { *i = (struct retro_system_info){ .library_name = "made up", .library_version = "1", .valid_extensions = "" }; }
void retro_get_system_av_info(struct retro_system_av_info *i)
{
	*i = (struct retro_system_av_info){ .geometry = { W, H, 1024, 1024, aspect }, .timing = { 60, 48000 } };
	int f = deep ? RETRO_PIXEL_FORMAT_XRGB8888 : RETRO_PIXEL_FORMAT_RGB565;
	env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f);
	unsigned r = turns; if (r) env(RETRO_ENVIRONMENT_SET_ROTATION, &r);
}
void retro_set_controller_port_device(unsigned a, unsigned b) { (void)a; (void)b; }
void retro_reset(void) {}
void retro_run(void)
{
	static int still = -1; if (still < 0) still = getenv("PC_STILL") != NULL;
	poll_input(); t++;
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		uint32_t c = (uint32_t)(x * 255 / W) << 16 | (uint32_t)(y * 255 / H) << 8 | 0x60;
		if (x < 48 && y < 48) c = (x + y) & 1 ? 0xffffff : 0;
		if (x >= W / 2 && x < W / 2 + 30 && y >= 60 && y < 110 && (x < W / 2 + 8 || y < 68 || (y >= 80 && y < 88 && x < W / 2 + 22))) c = 0xffffff;
		if (!x || !y || x == W - 1 || y == H - 1) c = 0xff0000;
		if (!still && y >= H - 20 && y < H - 10 && x >= t % W && x < t % W + 10) c = 0xffff00;
		px[y * W + x] = c; px16[y * W + x] = (uint16_t)((c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 0x1f));
	}
	video(deep ? (void *)px : (void *)px16, (unsigned)W, (unsigned)H, (size_t)W * (deep ? 4 : 2));
}
size_t retro_serialize_size(void) { return 4; }
bool retro_serialize(void *d, size_t n) { (void)n; memcpy(d, &t, 4); return true; }
bool retro_unserialize(const void *d, size_t n) { (void)n; memcpy(&t, d, 4); return true; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned a, bool b, const char *c) { (void)a; (void)b; (void)c; }
bool retro_load_game(const struct retro_game_info *g) { (void)g; return true; }
bool retro_load_game_special(unsigned a, const struct retro_game_info *g, size_t n) { (void)a; (void)g; (void)n; return false; }
void retro_unload_game(void) {}
unsigned retro_get_region(void) { return 0; }
void *retro_get_memory_data(unsigned i) { (void)i; return NULL; }
size_t retro_get_memory_size(unsigned i) { (void)i; return 0; }
