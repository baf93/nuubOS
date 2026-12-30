/* runcore CORE GAME SYSTEMDIR SAVEDIR OUT FRAMES EVERY : runs a libretro game without RetroArch,
 * writes a picture every EVERY frames and a hash of all pictures. LOWMEM=1: the core sees 111 MB of RAM. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "libretro.h"
static const char *sysd, *saved, *out; static int fmt = RETRO_PIXEL_FORMAT_0RGB1555; static unsigned long long hash = 1469598103934665603ull; static int frame, every, want;
long sysconf(int n) { static long (*real)(int); if (!real) real = dlsym(RTLD_NEXT, "sysconf"); if (n == _SC_PHYS_PAGES && getenv("LOWMEM")) return 111 << 8; return real(n); }
static void lg(enum retro_log_level l, const char *f, ...) { va_list a; if (l < RETRO_LOG_WARN && !getenv("V")) return; va_start(a, f); vfprintf(stderr, f, a); va_end(a); }
static bool env(unsigned c, void *d)
{
	switch (c) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = lg; return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)d = sysd; return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = saved; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(int *)d; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: ((struct retro_variable *)d)->value = NULL; return false;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)d = false; return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE: fprintf(stderr, "message: %s\n", ((struct retro_message *)d)->msg); return true;
	}
	return false;
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch)
{
	if (!p) return;
	for (unsigned y = 0; y < h; y++) { const unsigned char *r = (const unsigned char *)p + y * pitch; for (unsigned x = 0; x < w * (fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4u : 2u); x++) hash = (hash ^ r[x]) * 1099511628211ull; }
	if (!want) return;
	char n[300]; snprintf(n, sizeof n, "%s-%05d.ppm", out, frame); FILE *f = fopen(n, "wb"); if (!f) return;
	fprintf(f, "P6\n%u %u\n255\n", w, h);
	for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
		unsigned r, g, b; const char *l = (const char *)p + y * pitch;
		if (fmt == RETRO_PIXEL_FORMAT_XRGB8888) { unsigned c = ((const unsigned *)l)[x]; r = c >> 16; g = c >> 8; b = c; }
		else { unsigned c = ((const unsigned short *)l)[x]; if (fmt == RETRO_PIXEL_FORMAT_RGB565) { r = c >> 8 & 0xf8; g = c >> 3 & 0xfc; } else { r = c >> 7 & 0xf8; g = c >> 2 & 0xf8; } b = c << 3; }
		fputc(r & 255, f); fputc(g & 255, f); fputc(b & 255, f);
	}
	fclose(f);
}
static void poll(void) {}
static int16_t in(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 0; }
static void a1(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t an(const int16_t *d, size_t n) { (void)d; return n; }
#define S(n) __typeof__(&n) p_##n = (__typeof__(&n))dlsym(h, #n); if (!p_##n) return puts("no " #n), 2
int main(int c, char **v)
{
	if (c < 8) return 2;
	void *h = dlopen(v[1], RTLD_NOW); if (!h) return puts(dlerror()), 2;
	sysd = v[3]; saved = v[4]; out = v[5]; int n = atoi(v[6]); every = atoi(v[7]);
	S(retro_set_environment); S(retro_set_video_refresh); S(retro_set_input_poll); S(retro_set_input_state); S(retro_set_audio_sample); S(retro_set_audio_sample_batch); S(retro_init); S(retro_load_game); S(retro_run); S(retro_get_system_av_info);
	p_retro_set_environment(env); p_retro_set_video_refresh(video); p_retro_set_input_poll(poll); p_retro_set_input_state(in); p_retro_set_audio_sample(a1); p_retro_set_audio_sample_batch(an); p_retro_init();
	struct retro_game_info g = { .path = v[2] }; time_t t = time(NULL);
	if (!p_retro_load_game(&g)) return puts("load FAILED"), 1;
	struct retro_system_av_info i; p_retro_get_system_av_info(&i); printf("loaded in %ld s, %ux%u\n", (long)(time(NULL) - t), i.geometry.base_width, i.geometry.base_height); fflush(stdout);
	for (frame = 1; frame <= n; frame++) { want = frame % every == 0; p_retro_run(); }
	printf("frames %d hash %016llx in %ld s\n", n, hash, (long)(time(NULL) - t)); fflush(stdout); _exit(0);
}
