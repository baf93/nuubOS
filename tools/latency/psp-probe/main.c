/*
 * PSP input latency probe (tools/latency, docs/dev/input.md): the screen is
 * white while any button is held, black otherwise, redrawn every frame
 * straight into the displayed framebuffer. Run it in a PSP emulator and
 * measure with latency-probe like the libretro probe core.
 * Build: docker run --rm -v "$PWD:/src" -w /src pspdev/pspdev make
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>

PSP_MODULE_INFO("LatencyProbe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

int main(void)
{
	/* Uncached view of the start of VRAM: the displayed framebuffer. */
	volatile unsigned int *vram = (volatile unsigned int *)0x44000000;
	SceCtrlData pad;

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceDisplaySetMode(0, 480, 272);
	sceDisplaySetFrameBuf((void *)0x04000000, 512, PSP_DISPLAY_PIXEL_FORMAT_8888,
			      PSP_DISPLAY_SETBUF_NEXTFRAME);
	for (;;) {
		unsigned int colour;
		int i;

		sceCtrlPeekBufferPositive(&pad, 1);
		colour = (pad.Buttons & 0xffff) ? 0xffffffff : 0xff000000;
		for (i = 0; i < 512 * 272; i++)
			vram[i] = colour;
		sceDisplayWaitVblankStart();
	}
	return 0;
}
