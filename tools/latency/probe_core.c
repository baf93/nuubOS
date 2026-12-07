/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Latency probe libretro core (development only, never in the image).
 * The whole picture is white while any button of player 1 is held, black
 * otherwise; 60 fps, 320x240 XRGB8888, no audio. It accepts any content.
 * latency-probe (same folder) presses a button and times the first
 * scanned-out frame that is white. docs/dev/input.md "Input latency".
 */
#include <stdint.h>
#include <string.h>
#include "libretro.h"

#define W 320
#define H 240

static uint32_t fb[W * H];
static retro_video_refresh_t video_cb;
static retro_input_poll_t poll_cb;
static retro_input_state_t input_cb;
static retro_environment_t env_cb;

void retro_set_environment(retro_environment_t cb)
{
	bool yes = true;

	env_cb = cb;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &yes);
}
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { (void)cb; }
void retro_set_input_poll(retro_input_poll_t cb) { poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_cb = cb; }
void retro_init(void) {}
void retro_deinit(void) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_get_system_info(struct retro_system_info *info)
{
	memset(info, 0, sizeof(*info));
	info->library_name = "Latency probe";
	info->library_version = "1";
	info->need_fullpath = true;
	info->valid_extensions = NULL;
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
	memset(info, 0, sizeof(*info));
	info->geometry.base_width = W;
	info->geometry.base_height = H;
	info->geometry.max_width = W;
	info->geometry.max_height = H;
	info->geometry.aspect_ratio = 4.0f / 3.0f;
	info->timing.fps = 60.0;
	info->timing.sample_rate = 48000.0;
}

void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }
void retro_reset(void) {}

void retro_run(void)
{
	uint32_t c = 0;

	poll_cb();
	for (unsigned id = 0; id < 16; id++)
		if (input_cb(0, RETRO_DEVICE_JOYPAD, 0, id))
			c = 0xffffff;
	for (unsigned i = 0; i < W * H; i++)
		fb[i] = c;
	video_cb(fb, W, H, W * 4);
}

size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned index, bool enabled, const char *code) { (void)index; (void)enabled; (void)code; }

bool retro_load_game(const struct retro_game_info *game)
{
	enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;

	(void)game;
	return env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
}

bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t num)
{
	(void)type; (void)info; (void)num;
	return false;
}
void retro_unload_game(void) {}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
