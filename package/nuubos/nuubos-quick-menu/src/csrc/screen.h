/* The display's only hand (minimal stack): Home or the game on the primary
 * plane, the menu's layer above it, in ONE atomic commit per refresh. Two
 * writers would each take a refresh from the other. */
#ifndef NUUBOS_SCREEN_H
#define NUUBOS_SCREEN_H
#include <stdbool.h>
#include <stdint.h>

enum { SCREEN_HOME = 0, SCREEN_GAME = 1 };

/* The card with the display (the GPU may be another one), opened; -1: none. */
int screen_card(void);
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
bool screen_show_at(int who, uint32_t fb, uint32_t format, int width, int height, int x, int y, int w, int h);
bool screen_takes(uint32_t format);	/* can the primary plane read it? */
bool screen_busy(void);			/* a picture is still on its way */
bool screen_waiting(void);		/* a picture waits for the one on its way: shown after it by itself */
int screen_late(bool afresh);		/* late pictures since the last call; afresh: the next one has none before it */
bool screen_idle(uint32_t fb);		/* not on screen, not on its way */

/* The menu's full-screen ARGB layer; returns once it is on screen. empty: it
 * is all transparent. */
bool screen_menu(uint32_t fb, int width, int height, bool empty);
/* Nothing in it for a while: the display stops reading it at every refresh.
 * To be shown again the empty picture comes first, then the new one: on/off
 * acts at once, and until the vblank the plane reads what it read last. */
void screen_menu_rest(void);

/* A panel mounted on its side (RG28XX) or upside down: the planes cannot turn
 * a picture, so every framebuffer given here is already the panel's way, its
 * width and height too. All other sizes and places are upright ones.
 * 0, or 1-3: quarter turns, as a Wayland output transform. */
int screen_turn(void);
/* Upright (x, y) of a W x H picture, in the panel's way. */
static inline void screen_turned(int turn, int W, int H, int x, int y, int *px, int *py)
{
	*px = turn == 1 ? y : turn == 2 ? W - 1 - x : turn == 3 ? H - 1 - y : x;
	*py = turn == 1 ? W - 1 - x : turn == 2 ? H - 1 - y : turn == 3 ? x : y;
}
/* The mode's own size, upright: a TV's 1080 lines, where the pictures have 720. */
void screen_mm(int *w, int *h);
void screen_native(int *width, int *height);

/* What is on screen, to copy it (screen casting); menu_changes counts the
 * menu's pictures alone. */
struct screen_pic { uint32_t fb, format; int width, height, x, y, w, h; bool empty; };
struct screen_view { uint64_t changes, menu_changes; int width, height, turn; bool base_fits, menu_fits; struct screen_pic base, menu; };
void screen_look(struct screen_view *v);
/* The part s of the upright picture that goes to d of a W x H screen. A picture
 * too big (the screen has just changed) is scaled down, or cut to its middle
 * where nothing scales. */
static inline void screen_place(const struct screen_pic *p, int W, int H, int turn, bool fit, int64_t s[4], int64_t d[4])
{
	int w = turn & 1 ? p->height : p->width, h = turn & 1 ? p->width : p->height;
	s[0] = s[1] = 0; s[2] = w; s[3] = h;
	if (p->w) { d[0] = p->x; d[1] = p->y; d[2] = p->w; d[3] = p->h; return; }
	if (fit && (w > W || h > H)) {
		bool wide = (int64_t)w * H > (int64_t)h * W;
		d[2] = wide ? W : (int64_t)w * H / h;
		d[3] = wide ? (int64_t)h * W / w : H;
	} else {
		d[2] = s[2] = w < W ? w : W;
		d[3] = s[3] = h < H ? h : H;
		s[0] = (w - s[2]) / 2; s[1] = (h - s[3]) / 2;
	}
	d[0] = (W - d[2]) / 2; d[1] = (H - d[3]) / 2;
}
/* Readable whenever another picture is on screen, while on. */
int screen_watch(bool on);

/* The colours' curve (night light): size entries each of red, green, blue;
 * NULL: none. The size is 0 where the display has no curve. */
int screen_curve_size(void);
bool screen_curve(const uint16_t *rgb);

int gamewl_start(int card);
#endif
