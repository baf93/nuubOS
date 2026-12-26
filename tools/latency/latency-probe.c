/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * latency-probe: button press -> first scanned-out white frame, on the
 * console (development only, never in the image). Run it while the probe
 * core (probe_core.c) is the running game.
 *
 * Each trial: wait for a vblank, then a random 0-17 ms, write a press of
 * BTN_SOUTH into the evdev node of the built-in pad (inputd reads it as a
 * real press), poll the framebuffers of the planes of the active CRTC
 * every 0.2 ms until the one in the middle of the screen is white (the
 * commit that carries it), then take the time of the next vblank: from that
 * vblank on the panel scans the frame out (add the panel's scan-out time,
 * up to one refresh from top to bottom, for a full "glass" figure).
 *
 * Usage: latency-probe [TRIALS] [PAD_NAME]
 *   TRIALS    default 40
 *   PAD_NAME  default gpio-keys-gamepad
 * Prints one line per trial and the mean/median/min/max in ms.
 *        latency-probe pacing SECONDS
 * Frame pacing of any running game: at every vblank, whether the plane
 * scanned out from it holds a new framebuffer. Prints the number of
 * vblanks, new frames, repeated frames (the same buffer shown again) and
 * the longest run of repeats; stayN = pictures shown for N refreshes (a
 * steady 30 pictures a second at 60 Hz is stay2 only).
 *        latency-probe order SECONDS [FILE]
 * Whether the pictures come in their order: a grid of points of every new
 * picture is compared with the two before it. In a moving scene a picture
 * is nearer to the last one than to the one before; "back" counts those
 * nearer to the one before by far (new, old, new: things on screen shake
 * back and forth, though the pacing is perfect). "same" = no change; "distinct" = different pictures: 1 or
 * 2 in a scene that should move is a game that hangs.
 * FILE gets the grids (160x120 bytes each, one after the other).
 *        latency-probe audio [TRIALS]
 * Button press -> first sound of the probe core (NUUBOS_PROBE_AUDIO=1) in
 * the PipeWire graph: records the default sink's monitor through ALSA
 * "default" (run with PIPEWIRE_PROPS='{ stream.capture.sink = true }') in
 * 64-frame reads; the onset time is the read's return minus the frames
 * after the onset. Includes the capture side's own buffering (one graph
 * cycle), so compare settings with it rather than read it as absolute;
 * the DAC/amplifier adds its period on top.
 * docs/dev/input.md "Input latency".
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <alsa/asoundlib.h>

#define MAX_MAPS 32

struct fbmap { uint32_t id; uint8_t *map; size_t size; uint32_t off, start, pitch, w, h; };
static struct fbmap maps[MAX_MAPS];
static int nmaps;
static int drm;
static uint32_t crtc_id;
static unsigned crtc_index;

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int open_pad(const char *want)
{
	char path[300], name[256];
	struct dirent *e;
	DIR *d = opendir("/dev/input");
	int fd = -1;

	while (d && (e = readdir(d))) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_WRONLY);
		if (fd < 0)
			continue;
		name[0] = 0;
		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 && !strcmp(name, want))
			break;
		close(fd);
		fd = -1;
	}
	if (d)
		closedir(d);
	return fd;
}

static int key(int fd, int value)
{
	struct input_event ev[2];

	memset(ev, 0, sizeof(ev));
	ev[0].type = EV_KEY;
	ev[0].code = BTN_SOUTH;
	ev[0].value = value;
	ev[1].type = EV_SYN;
	ev[1].code = SYN_REPORT;
	return write(fd, ev, sizeof(ev)) == (ssize_t)sizeof(ev) ? 0 : -1;
}

/* Time (ms, CLOCK_MONOTONIC) of the next vblank (wait=1) or of the last
 * one (wait=0). */
static double vblank(int wait)
{
	drmVBlank vb;

	memset(&vb, 0, sizeof(vb));
	vb.request.type = DRM_VBLANK_RELATIVE;
	if (crtc_index == 1)
		vb.request.type |= DRM_VBLANK_SECONDARY;
	else if (crtc_index > 1)
		vb.request.type |= (crtc_index << DRM_VBLANK_HIGH_CRTC_SHIFT) & DRM_VBLANK_HIGH_CRTC_MASK;
	vb.request.sequence = wait;
	if (drmWaitVBlank(drm, &vb))
		return -1;
	return vb.reply.tval_sec * 1e3 + vb.reply.tval_usec / 1e3;
}

/* Framebuffer ID, mapped (NULL: cannot read it). */
static struct fbmap *fb_map(uint32_t id)
{
	struct fbmap *m = NULL;

	for (int i = 0; i < nmaps; i++)
		if (maps[i].id == id)
			m = &maps[i];
	if (!m) {
		drmModeFB2Ptr fb = drmModeGetFB2(drm, id);
		int dmafd = -1;

		if (!fb)
			return NULL;
		if ((fb->modifier != DRM_FORMAT_MOD_LINEAR && fb->modifier != DRM_FORMAT_MOD_INVALID) ||
		    (drmPrimeHandleToFD(drm, fb->handles[0], DRM_CLOEXEC, &dmafd))) {
			drmModeFreeFB2(fb);
			return NULL;
		}
		if (nmaps == MAX_MAPS) {
			for (int i = 0; i < nmaps; i++)
				munmap(maps[i].map, maps[i].size);
			nmaps = 0;
		}
		m = &maps[nmaps];
		m->id = id;
		m->size = (size_t)fb->pitches[0] * fb->height + fb->offsets[0];
		m->off = fb->offsets[0] + (fb->height / 2) * fb->pitches[0] + (fb->width / 2) * 4;
		m->start = fb->offsets[0];
		m->pitch = fb->pitches[0];
		m->w = fb->width;
		m->h = fb->height;
		m->map = mmap(NULL, m->size, PROT_READ, MAP_SHARED, dmafd, 0);
		close(dmafd);
		drmModeFreeFB2(fb);
		if (m->map == MAP_FAILED)
			return NULL;
		nmaps++;
	}
	return m;
}

/* The centre pixel of framebuffer ID is white (-1: cannot read it). */
static int fb_white(uint32_t id)
{
	const struct fbmap *m = fb_map(id);
	const uint8_t *p;

	if (!m)
		return -1;
	p = m->map + m->off;
	return p[0] > 200 && p[1] > 200 && p[2] > 200;
}

/* The framebuffer of the first plane of the CRTC. */
static uint32_t shown_fb(void)
{
	drmModePlaneResPtr pr = drmModeGetPlaneResources(drm);
	uint32_t fb = 0;

	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		drmModePlanePtr p = drmModeGetPlane(drm, pr->planes[i]);

		if (p && p->crtc_id == crtc_id && p->fb_id && !fb)
			fb = p->fb_id;
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	return fb;
}

#define GRID_W 160
#define GRID_H 120

/* The green of a grid of points of the middle of the picture (the frame
 * art and the overlay's figures around it stay out). */
static int fb_grid(uint32_t id, uint8_t *out)
{
	const struct fbmap *m = fb_map(id);

	if (!m)
		return -1;
	for (uint32_t y = 0; y < GRID_H; y++) {
		uint32_t row = m->h / 4 + y * (m->h / 2) / GRID_H;
		const uint8_t *line = m->map + m->start + row * m->pitch;

		for (uint32_t x = 0; x < GRID_W; x++)
			out[y * GRID_W + x] = line[(m->w / 8 + x * (m->w * 3 / 4) / GRID_W) * 4 + 1];
	}
	return 0;
}

static unsigned grid_diff(const uint8_t *a, const uint8_t *b)
{
	unsigned d = 0;

	for (int i = 0; i < GRID_W * GRID_H; i++)
		d += abs(a[i] - b[i]);
	return d;
}

static int order_mode(double seconds, const char *dump)
{
	FILE *f = dump ? fopen(dump, "wb") : NULL;
	static uint8_t g[3][GRID_W * GRID_H];
	double end = now_ms() + seconds * 1e3;
	uint32_t prev = 0;
	int n = 0, back = 0, same = 0, moving = 0, distinct = 0;
	static uint32_t seen[4096];

	while (now_ms() < end) {
		uint32_t fb;

		vblank(1);
		fb = shown_fb();
		if (!fb || fb == prev)
			continue;
		prev = fb;
		if (fb_grid(fb, g[n % 3])) {
			fprintf(stderr, "picture not readable\n");
			return 1;
		}
		if (f)
			fwrite(g[n % 3], 1, sizeof(g[0]), f);
		uint32_t hash = 2166136261u;
		int k = 0;

		for (int i = 0; i < GRID_W * GRID_H; i++)
			hash = (hash ^ g[n % 3][i]) * 16777619u;
		while (k < distinct && seen[k] != hash)
			k++;
		if (k == distinct && distinct < 4096)
			seen[distinct++] = hash;
		if (++n < 3)
			continue;
		unsigned d1 = grid_diff(g[(n - 1) % 3], g[(n - 2) % 3]);
		unsigned d2 = grid_diff(g[(n - 1) % 3], g[n % 3]);

		if (d1 < GRID_W * GRID_H / 8)
			same++;
		else if (d1 >= GRID_W * GRID_H / 2) {
			moving++;
			if (d2 * 10 < d1 * 6)
				back++;
		}
	}
	if (f)
		fclose(f);
	printf("ORDER new=%d moving=%d same=%d back=%d distinct=%d\n", n, moving, same, back, distinct);
	return 0;
}

/* Some plane of the CRTC shows a white centre. */
static int screen_white(void)
{
	drmModePlaneResPtr pr = drmModeGetPlaneResources(drm);
	int white = 0;

	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		drmModePlanePtr p = drmModeGetPlane(drm, pr->planes[i]);

		if (p && p->crtc_id == crtc_id && p->fb_id && fb_white(p->fb_id) == 1)
			white = 1;
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	return white;
}

static int cmp(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return x < y ? -1 : x > y;
}

/* Press -> sound onset in the sink monitor. */
static int audio_mode(int trials, const char *pad_name)
{
	snd_pcm_t *pcm;
	int16_t buf[64 * 2];
	double *lat = calloc(trials, sizeof(double)), sum = 0;
	int pad = open_pad(pad_name), n = 0, err;

	if (pad < 0) {
		fprintf(stderr, "no input device %s\n", pad_name);
		return 1;
	}
	if ((err = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_CAPTURE, 0)) < 0 ||
	    (err = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2,
	                              48000, 0, 20000)) < 0) {
		fprintf(stderr, "capture: %s\n", snd_strerror(err));
		return 1;
	}
	srand(time(NULL));
	for (int t = 0; t < trials; t++) {
		double t0, tdet = 0, end;
		int loud = 0;

		/* Drain and wait for 100 ms of silence. */
		for (int quiet = 0, i = 0; quiet < 75 && i < 5000; i++) {
			snd_pcm_sframes_t got = snd_pcm_readi(pcm, buf, 64);
			int l = 0;

			if (got < 0) {
				snd_pcm_recover(pcm, got, 1);
				continue;
			}
			for (int k = 0; k < got * 2; k++)
				if (buf[k] > 100 || buf[k] < -100)
					l = 1;
			quiet = l ? 0 : quiet + 1;
		}
		usleep(rand() % 16667);
		t0 = now_ms();
		key(pad, 1);
		end = t0 + 500;
		while (!loud && now_ms() < end) {
			snd_pcm_sframes_t got = snd_pcm_readi(pcm, buf, 64);
			double tr = now_ms();

			if (got < 0) {
				snd_pcm_recover(pcm, got, 1);
				continue;
			}
			for (int k = 0; k < got; k++)
				if (buf[2 * k] > 100 || buf[2 * k] < -100) {
					tdet = tr - (got - k) / 48.0;
					loud = 1;
					break;
				}
		}
		key(pad, 0);
		if (!loud || tdet < t0) {
			printf("trial %d: no sound within 500 ms\n", t);
			continue;
		}
		lat[n++] = tdet - t0;
		sum += tdet - t0;
		printf("trial %d: sound %.2f ms\n", t, tdet - t0);
		usleep(80000 + rand() % 20000);
	}
	snd_pcm_close(pcm);
	if (!n)
		return 1;
	qsort(lat, n, sizeof(double), cmp);
	printf("AUDIO n=%d mean=%.1f median=%.1f min=%.1f max=%.1f\n", n, sum / n, lat[n / 2], lat[0],
	       lat[n - 1]);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "audio"))
		return audio_mode(argc > 2 ? atoi(argv[2]) : 40, argc > 3 ? argv[3] : "gpio-keys-gamepad");

	int trials = argc > 1 ? atoi(argv[1]) : 40;

	if (trials <= 0)
		trials = 40;
	const char *pad_name = argc > 2 ? argv[2] : "gpio-keys-gamepad";
	double *lat = calloc(trials, sizeof(double)), sum = 0;
	int pad, n = 0, ambiguous = 0;
	drmModeResPtr res;

	drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (drm < 0) {
		perror("/dev/dri/card0");
		return 1;
	}
	drmDropMaster(drm);
	/* Without it the plane list has no primary plane, the one a
	 * full-screen game is scanned out on. */
	drmSetClientCap(drm, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
	res = drmModeGetResources(drm);
	for (int i = 0; res && i < res->count_crtcs; i++) {
		drmModeCrtcPtr c = drmModeGetCrtc(drm, res->crtcs[i]);

		if (c && c->mode_valid && !crtc_id) {
			crtc_id = c->crtc_id;
			crtc_index = i;
			printf("# crtc %u (index %d) %ux%u@%u\n", crtc_id, i, c->mode.hdisplay,
			       c->mode.vdisplay, c->mode.vrefresh);
		}
		drmModeFreeCrtc(c);
	}
	if (!crtc_id) {
		fprintf(stderr, "no active crtc\n");
		return 1;
	}
	{
		drmModePlaneResPtr pr = drmModeGetPlaneResources(drm);

		for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
			drmModePlanePtr p = drmModeGetPlane(drm, pr->planes[i]);

			if (p && p->crtc_id == crtc_id && p->fb_id) {
				drmModeFB2Ptr fb = drmModeGetFB2(drm, p->fb_id);

				printf("# plane %u fb %u %ux%u %.4s modifier 0x%llx, centre readable %s\n",
				       p->plane_id, p->fb_id, fb ? fb->width : 0, fb ? fb->height : 0,
				       fb ? (char *)&fb->pixel_format : "?",
				       fb ? (unsigned long long)fb->modifier : 0ULL,
				       fb_white(p->fb_id) < 0 ? "no" : "yes");
				drmModeFreeFB2(fb);
			}
			drmModeFreePlane(p);
		}
		drmModeFreePlaneResources(pr);
	}
	if (argc > 2 && !strcmp(argv[1], "order"))
		return order_mode(atof(argv[2]), argc > 3 ? argv[3] : NULL);
	if (argc > 2 && !strcmp(argv[1], "pacing")) {
		double end = now_ms() + atof(argv[2]) * 1e3;
		uint32_t prev = 0;
		int vbl = 0, fresh = 0, repeat = 0, run = 0, maxrun = 0;
		int stay[6] = { 0 }; /* pictures by the refreshes they stayed */

		vblank(1);
		while (now_ms() < end) {
			uint32_t fb;

			vblank(1);
			fb = shown_fb();
			if (vbl++ == 0) {
				prev = fb;
				continue;
			}
			if (fb != prev) {
				if (fresh)
					stay[run < 5 ? run : 5]++;
				fresh++;
				run = 0;
			} else {
				repeat++;
				if (++run > maxrun)
					maxrun = run;
			}
			prev = fb;
		}
		printf("PACING vblanks=%d new=%d repeated=%d longest_repeat_run=%d stay1=%d stay2=%d stay3=%d stay4=%d stay5=%d more=%d\n",
		       vbl - 1, fresh, repeat, maxrun, stay[0], stay[1], stay[2], stay[3], stay[4], stay[5]);
		return 0;
	}
	pad = open_pad(pad_name);
	if (pad < 0) {
		fprintf(stderr, "no input device %s\n", pad_name);
		return 1;
	}
	srand(time(NULL));
	for (int t = 0; t < trials; t++) {
		double t0, tdet = 0, tprev, tvbl, tlast;

		for (int i = 0; i < 200 && screen_white(); i++)
			usleep(5000);
		vblank(1);
		usleep(rand() % 16667);
		t0 = now_ms();
		if (key(pad, 1)) {
			perror("write");
			return 1;
		}
		tprev = t0;
		while (now_ms() - t0 < 300) {
			double tp = now_ms();

			if (screen_white()) {
				tdet = now_ms();
				break;
			}
			tprev = tp;
			usleep(200);
		}
		tlast = vblank(0);
		tvbl = vblank(1);
		key(pad, 0);
		if (!tdet) {
			printf("trial %d: no white frame within 300 ms\n", t);
			continue;
		}
		/* The commit happened between the last poll that saw no white
		 * (tprev) and tdet. A vblank in that window: it may already show
		 * the frame, so this trial could be one refresh too long. */
		if (tlast > tprev) {
			ambiguous++;
			printf("trial %d: ambiguous (vblank between the polls)\n", t);
			continue;
		}
		lat[n++] = tvbl - t0;
		sum += tvbl - t0;
		printf("trial %d: commit seen %.2f ms, on screen from vblank %.2f ms\n", t, tdet - t0, tvbl - t0);
		usleep(50000 + rand() % 20000);
	}
	if (!n)
		return 1;
	qsort(lat, n, sizeof(double), cmp);
	printf("RESULT n=%d mean=%.1f median=%.1f min=%.1f max=%.1f ambiguous=%d\n", n, sum / n,
	       lat[n / 2], lat[0], lat[n - 1], ambiguous);
	return 0;
}
