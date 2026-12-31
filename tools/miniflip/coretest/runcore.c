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
static struct retro_frame_time_callback ft;
static retro_time_t usec(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (retro_time_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static uint64_t feat(void) { return 0; }
static retro_perf_tick_t ctr(void) { return (retro_perf_tick_t)usec(); }
static void reg(struct retro_perf_counter *c) { (void)c; }
static void plog(void) {}
/* options: their defaults, as RetroArch answers them */
static struct retro_variable opt[6000]; static size_t opts;
static void add(const char *k, const char *v) { if (opts < 6000 && v) { opt[opts].key = strdup(k); opt[opts++].value = strdup(v); } }
/* OPT="key=value key=value": options set by hand */
static const char *byhand(const char *k) { static char b[16][160]; static int n; const char *o = getenv("OPT"); size_t l = strlen(k);
	for (; o && *o; o += strcspn(o, " "), o += *o == ' ') if (!strncmp(o, k, l) && o[l] == '=') { char *r = b[n++ % 16]; snprintf(r, 160, "%.*s", (int)strcspn(o + l + 1, " "), o + l + 1); return r; } return NULL; }
static void v2(const struct retro_core_option_v2_definition *o) { for (; o && o->key; o++) add(o->key, o->default_value ? o->default_value : o->values[0].value); }
static void v1(const struct retro_core_option_definition *o) { for (; o && o->key; o++) add(o->key, o->default_value ? o->default_value : o->values[0].value); }
static bool env(unsigned c, void *d)
{
	switch (c) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = lg; return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)d = sysd; return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = saved; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(int *)d; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: { struct retro_variable *v = d; v->value = NULL; for (size_t i = 0; i < opts; i++) if (!strcmp(opt[i].key, v->key)) v->value = opt[i].value; if (byhand(v->key)) v->value = byhand(v->key); return v->value != NULL; }
	case RETRO_ENVIRONMENT_SET_VARIABLES: for (struct retro_variable *v = d; v && v->key && v->value; v++) { const char *f = strchr(v->value, ';'); char *x = strdup(f ? f + 1 + strspn(f + 1, " ") : ""); x[strcspn(x, "|")] = 0; add(v->key, x); } return true;
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned *)d = 2; return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: v1(d); return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL: v1(((struct retro_core_options_intl *)d)->us); return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: v2(((struct retro_core_options_v2 *)d)->definitions); return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: v2(((struct retro_core_options_v2_intl *)d)->us->definitions); return true;
	case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY: *(const char **)d = sysd; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)d = false; return true;
	case RETRO_ENVIRONMENT_SET_ROTATION: case RETRO_ENVIRONMENT_SET_GEOMETRY: case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: return true;
	case RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK: ft = *(struct retro_frame_time_callback *)d; return true;
	case RETRO_ENVIRONMENT_GET_PERF_INTERFACE: *(struct retro_perf_callback *)d = (struct retro_perf_callback){ .get_time_usec = usec, .get_cpu_features = feat, .get_perf_counter = ctr, .perf_register = reg, .perf_start = reg, .perf_stop = reg, .perf_log = plog }; return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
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
	S(retro_get_system_info); struct retro_system_info si = { 0 }; p_retro_get_system_info(&si);
	struct retro_game_info g = { .path = v[2] };
	if (!si.need_fullpath) { FILE *f = fopen(v[2], "rb"); if (!f) return puts("no game"), 2; fseek(f, 0, SEEK_END); g.size = ftell(f); rewind(f); g.data = malloc(g.size); if (fread((void *)g.data, 1, g.size, f) != g.size) return 2; fclose(f); } time_t t = time(NULL);
	if (!p_retro_load_game(&g)) return puts("load FAILED"), 1;
	struct retro_system_av_info i; p_retro_get_system_av_info(&i); printf("loaded in %ld s, %ux%u\n", (long)(time(NULL) - t), i.geometry.base_width, i.geometry.base_height); fflush(stdout);
	for (frame = 1; frame <= n; frame++) { want = frame % every == 0; if (ft.callback) ft.callback(ft.reference); p_retro_run(); }
	S(retro_serialize_size); S(retro_serialize); S(retro_unserialize); size_t z = p_retro_serialize_size(); unsigned char *b = z ? malloc(z + 4096) : NULL; int over = 0;
	if (b) memset(b + z, 0xa5, 4096);
	bool sv = z && p_retro_serialize(b, z), ld = sv && p_retro_unserialize(b, z);
	if (b) for (int k = 0; k < 4096; k++) if (b[z + k] != 0xa5) over = k + 1;
	printf("state %zu %s", z, !z ? "none" : ld ? "ok" : sv ? "NOT LOADED" : "NOT SAVED"); if (over) printf(" OVERFLOW %d", over); puts(""); p_retro_run();
	printf("frames %d hash %016llx in %ld s\n", n, hash, (long)(time(NULL) - t)); fflush(stdout); _exit(0);
}
