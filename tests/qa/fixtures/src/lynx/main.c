/* nuubOS QA test ROM (Atari Lynx, cc65): a coloured bar moving across the
 * screen with a caption, redrawn every frame. */
#include <tgi.h>
#include <lynx.h>

void main(void)
{
	unsigned char c = 0;
	int x = 0;

	tgi_install(tgi_static_stddrv);
	tgi_init();
	for (;;) {
		while (tgi_busy())
			;
		tgi_setcolor(COLOR_BLACK);
		tgi_clear();
		tgi_setcolor(1 + ((c >> 3) % 15));
		tgi_bar(x, 20, x + 29, 80);
		tgi_setcolor(COLOR_WHITE);
		tgi_outtextxy(8, 6, "nuubOS QA");
		tgi_updatedisplay();
		x = (x + 1) % 130;
		c++;
	}
}
