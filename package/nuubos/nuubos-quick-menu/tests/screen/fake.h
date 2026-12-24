#include <stdbool.h>
#include <stdint.h>
#define FAKE_W 320
#define FAKE_H 240
struct fake_shot { uint32_t px[FAKE_W * FAKE_H], format; int w, h, x, y, dw, dh, pictures; };
extern struct fake_state { struct fake_shot shot; bool home, small; int curve, curves, dumb, fbs; } fake;
int fake_start(void);
void fake_resize(void);
struct fake_shot fake_look(void);
