/* The display's only hand (minimal stack): Home or the game on the primary
 * plane, the menu's layer above it, in ONE atomic commit per refresh. Two
 * writers would each take a refresh from the other. */
#ifndef NUUBOS_SCREEN_H
#define NUUBOS_SCREEN_H
#include <stdbool.h>
#include <stdint.h>

enum { SCREEN_HOME = 0, SCREEN_GAME = 1 };

/* The mode must be set already. card stays the caller's. */
bool screen_start(int card);
void screen_mode(int *width, int *height, int *refresh_mhz);

/* Readable (an eventfd) when a picture of `who` is on screen or the screen
 * changed owner. */
int screen_event(int who);
int screen_owner(void);
void screen_take(int who);

/* A framebuffer for the primary plane; false when `who` does not own it. A
 * picture not shown yet is replaced. Smaller ones go in the middle. */
bool screen_show(int who, uint32_t fb, int width, int height);
bool screen_busy(void);			/* a picture is still on its way */
bool screen_idle(uint32_t fb);		/* not on screen, not on its way */

/* The menu's full-screen ARGB layer; returns once it is on screen. */
bool screen_menu(uint32_t fb);

int gamewl_start(int card);
#endif
