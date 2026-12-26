#!/bin/sh
# Host test: the LEDs at the start, Restart and Power Off, drawn by lightingd's
# own signal_pixel on a ring of 8. With the quick start nothing had played at
# all: the effect was just on (2026-12-26).
# Run: sh package/nuubos/nuubos-lighting/tests/start-end.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'EOC'
#define main lightingd_main
#include "lightingd.c"
#undef main
#define N 8
static int fails;
static void ck(const char *what, int ok) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static const struct rgb own = { 0.2f, 0.9f, 0.4f }, acc = { 1, 0, 0 };
/* What the ring gives at ms; the light of each LED, 0..1 of the effect's own. */
static float ring(enum shape shape, int total, int ms, float *l)
{
	float sum = 0;
	sig = (struct signal_play){ .shape = shape, .color = acc, .duration_ms = total };
	for (int i = 0; i < N; i++) {
		struct rgb p = signal_pixel(own, (float)i / N, i, N, ms / 1000.0f);
		l[i] = p.g / own.g;
		if (fabsf(p.r - l[i] * own.r) > 0.01f) l[i] = -9; /* not the effect's colour */
		sum += l[i];
	}
	return sum;
}
/* The start: the light of each LED in the accent colour. */
static float red(int total, int ms, float *l)
{
	float sum = 0;
	sig = (struct signal_play){ .shape = SHAPE_BOOT, .color = acc, .duration_ms = total };
	for (int i = 0; i < N; i++) {
		struct rgb p = signal_pixel(own, (float)i / N, i, N, ms / 1000.0f);
		l[i] = p.g > 0.01f ? -9 : p.r;
		sum += l[i];
	}
	return sum;
}
int main(void)
{
	float l[N], sum, last;
	int ok = 1, bottom = (int)(RING_BOTTOM * N), top = (bottom + N / 2) % N;
	snprintf(prefs.effect, sizeof prefs.effect, "solid");
	int boot = OPEN_MS + OPEN_FADE_MS;
	ck("start: dark at first", red(boot, 0, l) < 0.01f);
	last = 0;
	for (int ms = 0; ms <= OPEN_MS; ms += 16) { sum = red(boot, ms, l); if (sum < last - 0.01f || l[bottom] < l[top] - 0.01f) ok = 0; last = sum; }
	ck("start: fills from the bottom, never back, in the accent colour", ok);
	ck("start: half of the ring at half of the time", red(boot, OPEN_MS / 2, l) > N * 0.3f && l[top] < 0.01f && l[bottom] > 0.99f);
	ck("start: whole, then the user's own effect", red(boot, OPEN_MS, l) > N - 0.05f && ring(SHAPE_BOOT, boot, boot, l) > N - 0.05f);
	ck("start: slow enough to be seen, a second and a half at most", OPEN_MS >= 800 && boot <= 1500);
	for (int k = 0; k < 2; k++) {
		enum shape shape = k ? SHAPE_RESTART : SHAPE_POWEROFF;
		int total = k ? CLOSE_MS + RESTART_GLOW_MS : CLOSE_MS;
		const char *name = k ? "restart" : "power off";
		char t[80];
		ok = ring(shape, total, 0, l) > N - 0.05f; last = N;
		for (int ms = 0; ms <= total; ms += 16) { sum = ring(shape, total, ms, l); if (sum > last + 0.01f || l[top] > l[bottom] + 0.01f) ok = 0; last = sum; }
		snprintf(t, sizeof t, "%s: closes to the bottom, never back", name); ck(t, ok);
		snprintf(t, sizeof t, "%s: dark at the end", name); ck(t, ring(shape, total, total, l) < 0.01f);
		ring(shape, total, CLOSE_MS, l);
		if (k) ck("restart: the lowest light alone stays a moment", l[bottom] > 0.3f && l[top] < 0.01f && l[(bottom + 1) % N] < 0.01f);
	}
	return fails != 0;
}
EOC
${CC:-cc} -std=gnu11 -Wall -Wno-unused-function -I"$HERE/../src" $(pkg-config --cflags dbus-1) "$T/t.c" -o "$T/t" $(pkg-config --libs dbus-1) -lm && "$T/t"
