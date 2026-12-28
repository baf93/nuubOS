/*
 * PSP game that saves for ever (tests/qa EMU-21): an automatic save of 64 KB
 * every second, another one each time. The picture changes all the time, as a game's.
 * Build: docker run --rm -v "$PWD:/src" -w /src pspdev/pspdev make
 */
#define _PSP_FW_VERSION 600
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <psputility.h>
#include <string.h>

PSP_MODULE_INFO("SaveProbe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

static unsigned int __attribute__((aligned(16))) list[1024];
static unsigned char data[64 * 1024] __attribute__((aligned(64)));
static SceUtilitySavedataParam save;

static void frame(int shade)
{
	sceGuStart(GU_DIRECT, list);
	sceGuClearColor(0xff000000 | shade * 0x010101);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

static void start_save(int number)
{
	memset(data, number, sizeof(data));
	memset(&save, 0, sizeof(save));
	save.base.size = sizeof(save);
	save.base.language = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
	save.base.buttonSwap = PSP_UTILITY_ACCEPT_CROSS;
	save.base.graphicsThread = 0x11;
	save.base.accessThread = 0x13;
	save.base.fontThread = 0x12;
	save.base.soundThread = 0x10;
	save.mode = PSP_UTILITY_SAVEDATA_AUTOSAVE;
	save.overwrite = 1;
	strcpy(save.gameName, "NUUB00001");
	strcpy(save.saveName, "0000");
	strcpy(save.fileName, "DATA.BIN");
	save.dataBuf = data;
	save.dataBufSize = sizeof(data);
	save.dataSize = sizeof(data);
	strcpy(save.sfoParam.title, "Save Probe");
	strcpy(save.sfoParam.savedataTitle, "Save");
	strcpy(save.sfoParam.detail, "Test");
	save.sfoParam.parentalLevel = 1;
	memcpy(save.key, "nuubOS-save-prob", 16);
	sceUtilitySavedataInitStart(&save);
}

int main(void)
{
	int n = 0, number = 0, saving = 0;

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
	for (;; n++) {
		frame(n & 127);
		if (!saving && n % 60 == 59) {
			start_save(++number & 255);
			saving = 1;
		}
		if (saving) {
			switch (sceUtilitySavedataGetStatus()) {
			case PSP_UTILITY_DIALOG_VISIBLE:
				sceUtilitySavedataUpdate(1);
				break;
			case PSP_UTILITY_DIALOG_QUIT:
				sceUtilitySavedataShutdownStart();
				break;
			case PSP_UTILITY_DIALOG_NONE:
				saving = 0;
				break;
			default:
				break;
			}
		}
		sceDisplayWaitVblankStart();
		sceGuSwapBuffers();
	}
}
