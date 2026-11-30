/* nuubOS QA test ROM (Watara Supervision, cc65): diagonal stripes scrolling
 * over the whole LCD, redrawn every frame. */
#include <supervision.h>

void main(void)
{
	unsigned char c = 0, y, x, *v;

	SV_LCD.width = 160;
	SV_LCD.height = 160;
	SV_LCD.xpos = 0;
	SV_LCD.ypos = 0;
	for (;;) {
		v = SV_VIDEO;
		for (y = 0; y < 160; y++) {
			unsigned char p = ((y + c) & 8) ? 0x1b : 0xe4;
			for (x = 0; x < 48; x++)
				*v++ = p;
		}
		c++;
	}
}
