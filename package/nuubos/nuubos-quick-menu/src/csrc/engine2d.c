#include "engine2d.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* The SSD202D's, as its driver has it (include/uapi/drm/mstar_ge.h). */
enum { QUEUE = 1, SAME_SIZE = 3, SCALED = 4, UPRIGHT = 1 };
struct colour { unsigned int r, g, b, a; };
struct op {
	int what;
	union {
		struct { uint32_t x0, y0, x1, y1; struct colour c; } fill;
		struct { uint32_t sx, sy, x0, y0, x1, y1, flags; } copy;
		struct { uint32_t sx0, sy0, sx1, sy1, x0, y0, x1, y1, flags; } scale;
	};
};
struct buf { union { int fd; void *kernel; }; uint32_t width, height, pitch, format; };
struct request { unsigned long *tag; const struct op *ops; int nops; const struct buf *bufs; int nbufs; };

static int engine = -2;	/* -2: not looked for yet, -1: none */

bool engine2d_on(void)
{
	char line[128];
	if (engine != -2) return engine >= 0;
	engine = -1;
	FILE *f = fopen("/usr/lib/nuubos/platform.conf", "re");
	while (f && fgets(line, sizeof line, f))
		if (!strcmp(line, "DISPLAY_2D_ENGINE=1\n")) engine = open("/dev/mstar-ge", O_RDWR | O_CLOEXEC);
	if (f) fclose(f);
	return engine >= 0;
}

static struct buf buf_of(const struct engine_pic *p) { return (struct buf){ .fd = p->fd, .width = p->width, .height = p->height, .pitch = p->pitch, .format = p->format }; }

bool engine2d_copy(const struct engine_pic *from, const struct engine_pic *to)
{
	const struct buf bufs[2] = { buf_of(from), buf_of(to) };
	uint32_t s[4], d[4];
	unsigned long tag;
	if (!engine2d_on()) return false;
	/* Its rectangles go from corner to corner, both inside. */
	for (int i = 0; i < 4; i++) {
		s[i] = (uint32_t)(from->r[i] + (i > 1 ? from->r[i - 2] - 1 : 0));
		d[i] = (uint32_t)(to->r[i] + (i > 1 ? to->r[i - 2] - 1 : 0));
	}
	struct op op = { .what = SAME_SIZE, .copy = { s[0], s[1], d[0], d[1], d[2], d[3], UPRIGHT } };
	if (from->r[2] != to->r[2] || from->r[3] != to->r[3])
		op = (struct op){ .what = SCALED, .scale = { s[0], s[1], s[2], s[3], d[0], d[1], d[2], d[3], UPRIGHT } };
	struct request r = { &tag, &op, 1, bufs, 2 };
	if (!ioctl(engine, QUEUE, &r)) return true;
	/* Refused: not this one. Anything else: it does not work, the CPU from now on. */
	if (errno != EINVAL) { close(engine); engine = -1; }
	return false;
}
