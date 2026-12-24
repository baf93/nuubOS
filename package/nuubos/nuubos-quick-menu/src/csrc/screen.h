/* The display's only hand (minimal stack): Home or the game on the primary
 * plane, the menu's layer above it, in ONE atomic commit per refresh. Two
 * writers would each take a refresh from the other. */
#ifndef NUUBOS_SCREEN_H
#define NUUBOS_SCREEN_H
#include <stdbool.h>
#include <stdint.h>

enum { SCREEN_HOME = 0, SCREEN_GAME = 1 };

/* Picks the display: a TV if one is plugged in, else the panel; gives the size
 * of the pictures, which a TV's planes scale up. card stays the caller's. */
bool screen_open(int card, int *width, int *height);
/* Lights it with the first picture. */
bool screen_start(uint32_t fb, int width, int height);
/* The size can change (a TV plugged in or out): both events then ring. */
void screen_mode(int *width, int *height, int *refresh_mhz);
int screen_scale120(void);	/* the UI's scale there, in 120ths */

/* Readable (an eventfd) when a picture of `who` is on screen or the screen
 * changed owner. */
int screen_event(int who);
int screen_owner(void);
void screen_take(int who);

/* A framebuffer for the primary plane; false when `who` does not own it. A
 * picture not shown yet is replaced. Smaller ones go in the middle. */
bool screen_show(int who, uint32_t fb, int width, int height);
/* The same, scaled by the display into a rectangle of the screen. */
bool screen_show_at(int who, uint32_t fb, int width, int height, int x, int y, int w, int h);
bool screen_takes(uint32_t format);	/* can the primary plane read it? */
bool screen_busy(void);			/* a picture is still on its way */
bool screen_idle(uint32_t fb);		/* not on screen, not on its way */

/* The menu's full-screen ARGB layer; returns once it is on screen. */
bool screen_menu(uint32_t fb, int width, int height);

/* The colours' curve (night light): size entries each of red, green, blue;
 * NULL: none. The size is 0 where the display has no curve. */
int screen_curve_size(void);
bool screen_curve(const uint16_t *rgb);

int gamewl_start(int card);
#endif
