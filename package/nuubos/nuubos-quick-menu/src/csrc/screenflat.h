/* A display with one plane only (docs/dev/miniflip.md): the menu's layer is
 * blended by the CPU into a copy of the picture below it. */
#ifndef NUUBOS_SCREENFLAT_H
#define NUUBOS_SCREENFLAT_H
#include <stdbool.h>
#include <stdint.h>

/* A framebuffer and the part s of it that goes to d of the display (x, y, w,
 * h, in the panel's own pixels). fb 0: nothing. */
struct flat_pic { uint32_t fb, format; int64_t s[4], d[4]; };

bool flat_reads(uint32_t format);
/* A framebuffer of W x H (XRGB) with the menu over the picture; 0: not
 * possible. base_new, menu_new: another picture than at the last call, or the
 * same framebuffer drawn again. It is the caller's to show. */
uint32_t flat_mix(int card, int W, int H, const struct flat_pic *base, bool base_new, const struct flat_pic *menu, bool menu_new);
/* The last one is on its way to the display: the other is free once it is there. */
void flat_sent(void);
/* None on the display any more: gives the memory back. */
void flat_free(int card);
#endif
