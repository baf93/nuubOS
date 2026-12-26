/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * "Restart" / "Power Off" in the motto's place. nuubUI has the words of every
 * language as dots (splash_words.rs) and leaves the one it shows in
 * NUUBOS_SPLASH_WORD, so the last picture, drawn here, still has it:
 *   FIRST-ROW COLUMNS
 *   one line per row, '#' = a dot
 * The same pixels as splash_core.rs leaving() (tools/splash-check).
 */
#ifndef NUUBOS_SPLASH_WORD_H
#define NUUBOS_SPLASH_WORD_H

#include "nuubos-splash-render.h"

#define NUUBOS_SPLASH_WORD "/run/nuubos/leaving-word"
#define NUUBOS_WORD_COLS 128
#define NUUBOS_WORD_ROWS 24

/* One dot, (dx, dy) from its corner in 1/8 px: as nuubos_splash_motto_hit. */
static int nuubos_splash_dot_hit(int pitch, int dx, int dy)
{
	int dot8 = (pitch - pitch / 4) * 8, r = dot8 / 4, cx, cy;

	if (dx >= dot8 || dy >= dot8)
		return 0;
	cx = dx < r ? r : dx > dot8 - r ? dot8 - r : dx;
	cy = dy < r ? r : dy > dot8 - r ? dot8 - r : dy;
	return (dx - cx) * (dx - cx) + (dy - cy) * (dy - cy) <= r * r;
}

static void nuubos_splash_word(uint32_t *px, int stride, int w, int h, const char *path,
			       const struct nuubos_splash_palette *p)
{
	struct nuubos_splash_geometry g;
	uint32_t mc = nuubos_splash_mix(p->background, p->text, 55, 100);
	char line[NUUBOS_WORD_COLS + 8];
	int first, cols, pitch, x0, y0;
	FILE *fp = fopen(path, "r");

	if (!fp)
		return;
	if (!fgets(line, sizeof(line), fp) || sscanf(line, "%d %d", &first, &cols) != 2 ||
	    cols < 1 || cols > NUUBOS_WORD_COLS || first < -NUUBOS_WORD_ROWS || first > NUUBOS_WORD_ROWS) {
		fclose(fp);
		return;
	}
	nuubos_splash_geometry(w, h, &g);
	pitch = w * 90 / 100 / cols;
	if (pitch < 1)
		pitch = 1;
	if (pitch > g.motto_pitch)
		pitch = g.motto_pitch;
	x0 = (w - pitch * cols) / 2;
	y0 = (int)(g.motto_y8 / 8) + first * pitch;
	for (int r = 0; r < NUUBOS_WORD_ROWS && fgets(line, sizeof(line), fp); r++) {
		for (int c = 0; c < cols && line[c] && line[c] != '\n'; c++) {
			if (line[c] != '#')
				continue;
			for (int y = 0; y < pitch; y++) {
				for (int x = 0; x < pitch; x++) {
					int ax = x0 + c * pitch + x, ay = y0 + r * pitch + y, n = 0;

					if (ax < 0 || ay < 0 || ax >= w || ay >= h)
						continue;
					for (int s = 0; s < 16; s++)
						n += nuubos_splash_dot_hit(pitch, x * 8 + 1 + 2 * (s & 3), y * 8 + 1 + 2 * (s >> 2));
					if (n)
						px[(int64_t)ay * stride + ax] = nuubos_splash_mix(p->background, mc, n, 16);
				}
			}
		}
	}
	fclose(fp);
}

#endif
