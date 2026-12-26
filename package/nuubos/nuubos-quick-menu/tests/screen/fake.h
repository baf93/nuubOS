#include <stdbool.h>
#include <stdint.h>
#define FAKE_W 320
#define FAKE_H 240
struct fake_shot { uint32_t px[FAKE_W * FAKE_H * 2], format; int w, h, x, y, dw, dh, pictures; };
extern struct fake_state { struct fake_shot shot; bool lit, home, small, watching; uint64_t changes; uint32_t menu; int curve, curves, dumb, fbs, late, stay[8], stood; } fake;
int fake_start(void);
void fake_resize(void);
void fake_menu(uint32_t first);	/* a layer with one pixel, top left */
struct fake_shot fake_look(void);
