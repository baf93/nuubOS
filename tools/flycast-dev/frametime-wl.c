/* frametime-wl.so: LD_PRELOAD into RetroArch (test only, never shipped).
 * Like frametime.so, but takes the time of every wl_surface.commit, so it
 * works the same for GL (EGL) and Vulkan (Mesa's Wayland WSI): both commit
 * the frame through libwayland-client. Writes the time between commits in
 * microseconds, one u32 per frame, to $FRAMETIME_OUT (default
 * /tmp/frametime.bin), flushed every 64 frames; read with
 * frametime-report.sh. wl_surface.commit is an inline wrapper around
 * wl_proxy_marshal_flags(), which is variadic: every other request is
 * forwarded through wl_proxy_marshal_array_flags() with its arguments
 * read from the message signature (what libwayland does itself).
 * Build: aarch64-...-gcc -O2 -shared -fPIC -o frametime-wl.so frametime-wl.c -ldl */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct wl_proxy;
struct wl_object;
struct wl_array;
struct wl_message {
	const char *name;
	const char *signature;
	const struct wl_interface **types;
};
struct wl_interface {
	const char *name;
	int version;
	int method_count;
	const struct wl_message *methods;
	int event_count;
	const struct wl_message *events;
};
union wl_argument {
	int32_t i;
	uint32_t u;
	int32_t f;
	const char *s;
	struct wl_object *o;
	uint32_t n;
	struct wl_array *a;
	int32_t h;
};

#define WL_SURFACE_COMMIT 6
#define MAX_ARGS 20

const struct wl_interface *wl_proxy_get_interface(struct wl_proxy *proxy);
struct wl_proxy *wl_proxy_marshal_array_flags(struct wl_proxy *proxy, uint32_t opcode,
					      const struct wl_interface *interface,
					      uint32_t version, uint32_t flags,
					      union wl_argument *args);

static FILE *out;
static uint64_t last;
static uint32_t buf[64];
static int used;

static void note_frame(void)
{
	struct timespec ts;
	uint64_t now;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	now = (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
	if (!out) {
		const char *path = getenv("FRAMETIME_OUT");
		out = fopen(path ? path : "/tmp/frametime.bin", "wb");
		if (!out)
			return;
	}
	if (last) {
		buf[used++] = (uint32_t)(now - last);
		if (used == 64) {
			fwrite(buf, sizeof(buf[0]), used, out);
			fflush(out);
			used = 0;
		}
	}
	last = now;
}

struct wl_proxy *wl_proxy_marshal_flags(struct wl_proxy *proxy, uint32_t opcode,
					const struct wl_interface *interface,
					uint32_t version, uint32_t flags, ...)
{
	const struct wl_interface *pi = wl_proxy_get_interface(proxy);
	const char *sig = pi->methods[opcode].signature;
	union wl_argument args[MAX_ARGS];
	struct wl_proxy *ret;
	va_list ap;
	int n = 0;

	va_start(ap, flags);
	for (; *sig && n < MAX_ARGS; sig++) {
		switch (*sig) {
		case 'i': args[n++].i = va_arg(ap, int32_t); break;
		case 'u': args[n++].u = va_arg(ap, uint32_t); break;
		case 'f': args[n++].f = va_arg(ap, int32_t); break;
		case 's': args[n++].s = va_arg(ap, const char *); break;
		case 'o': args[n++].o = va_arg(ap, struct wl_object *); break;
		case 'n': args[n++].o = va_arg(ap, struct wl_object *); break;
		case 'a': args[n++].a = va_arg(ap, struct wl_array *); break;
		case 'h': args[n++].h = va_arg(ap, int32_t); break;
		default: break; /* '?' and the since-version digits */
		}
	}
	va_end(ap);
	ret = wl_proxy_marshal_array_flags(proxy, opcode, interface, version, flags, args);
	if (opcode == WL_SURFACE_COMMIT && !strcmp(pi->name, "wl_surface"))
		note_frame();
	return ret;
}
