/* A panel mounted on its side (RG28XX): the display engine cannot turn a
 * picture, so the GPU does it once, into a buffer of ours. EGL is loaded only
 * then: no other console pays for it. All from the game screen's thread. */
#ifndef NUUBOS_GAMETURN_H
#define NUUBOS_GAMETURN_H
#include <stdbool.h>
#include <stdint.h>

struct turn_job {
	int from[2];		/* the picture's dma-buf (a video: two) */
	uint32_t format, offset[2], stride[2];
	int width, height;
	unsigned *tex;		/* kept with the buffer, 0 at first */
	int x, y, w, h;		/* where, upright; w 0: in the middle */
	int W, H, turn;		/* the screen, upright, and its turn */
	unsigned *to;		/* turn_target's */
};

/* A linear XRGB buffer the GPU can draw in; its dma-buf is the caller's. */
bool turn_target(int width, int height, int *fd, uint32_t *stride, unsigned *tex);
bool turn_picture(const struct turn_job *j);	/* the GPU has it to do on return */
void turn_forget(unsigned *tex);
#endif
