#ifndef NUUBOS_GAMECOPY_H
#define NUUBOS_GAMECOPY_H
#include <stdint.h>
struct wl_display;
void copy_start(struct wl_display *d);
/* gamewl.c: the game's picture in this framebuffer stays as it is until. */
void game_pin(uint32_t fb);
void game_unpin(void);
#endif
