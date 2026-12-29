/* A chip's 2D engine: copies and scales pictures while the CPU rests
 * (docs/dev/miniflip.md). Only where platform.conf says DISPLAY_2D_ENGINE=1. */
#ifndef NUUBOS_ENGINE2D_H
#define NUUBOS_ENGINE2D_H
#include <stdbool.h>
#include <stdint.h>

/* A buffer (dma-buf) and a rectangle of it, x, y, w, h. */
struct engine_pic { int fd; uint32_t width, height, pitch, format; int64_t r[4]; };

bool engine2d_on(void);
/* The rectangle of `from` into that of `to`, scaled when they differ; done
 * when it returns. false: not done, the CPU has to. */
bool engine2d_copy(const struct engine_pic *from, const struct engine_pic *to);
#endif
