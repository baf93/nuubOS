/*
 * PSP game of 30 pictures a second with sound (tests/qa EMU-13): every second
 * vblank the other of two framebuffers, black or grey, and a quiet square wave
 * all the time. Every picture should stay two refreshes, and be heard. Drawn by
 * the graphics chip, as games do: what the CPU writes in the picture's memory
 * PPSSPP 2 puts on the screen again at every vblank (2026-12-26).
 * Build: docker run --rm -v "$PWD:/src" -w /src pspdev/pspdev make
 */
#include <pspkernel.h>
#include <pspaudio.h>
#include <pspdisplay.h>
#include <pspgu.h>

PSP_MODULE_INFO("BeatProbe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define SAMPLES 1024
static unsigned int __attribute__((aligned(16))) list[1024];
static short wave[SAMPLES * 2] __attribute__((aligned(64)));

static int sound(SceSize n, void *p)
{
	int i, channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, SAMPLES, PSP_AUDIO_FORMAT_STEREO);

	(void)n; (void)p;
	for (i = 0; i < SAMPLES * 2; i++)
		wave[i] = (i / 128) & 1 ? 2000 : -2000;
	sceKernelDcacheWritebackAll();
	for (;;)
		sceAudioOutputBlocking(channel, PSP_AUDIO_VOLUME_MAX, wave);
	return 0;
}

int main(void)
{
	int thread = sceKernelCreateThread("sound", sound, 0x12, 0x4000, 0, NULL), n = 0;

	sceKernelStartThread(thread, 0, NULL);
	sceGuInit();
	sceGuStart(GU_DIRECT, list);
	sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
	sceGuDispBuffer(480, 272, (void *)(512 * 272 * 4), 512);
	sceGuOffset(2048 - 240, 2048 - 136);
	sceGuViewport(2048, 2048, 480, 272);
	sceGuScissor(0, 0, 480, 272);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	for (;; n ^= 1) {
		sceGuStart(GU_DIRECT, list);
		sceGuClearColor(n ? 0xff404040 : 0xff000000);
		sceGuClear(GU_COLOR_BUFFER_BIT);
		sceGuFinish();
		sceGuSync(0, 0);
		sceDisplayWaitVblankStart();
		sceDisplayWaitVblankStart();
		sceGuSwapBuffers();
	}
	return 0;
}
