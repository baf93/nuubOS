/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-nightlight: Color Temperature and Night Light.
 *
 * A Wayland client of labwc that holds a wlr-gamma-control on every output
 * whose CRTC has a gamma table (the H700 LCD TCON, kernel patch 0117; HDMI
 * has none and is left alone). The ramp follows /state/config/nuubos.conf:
 *
 *   DISPLAY_TEMPERATURE   3500..7500 K, 6500 = neutral (the panel as is)
 *   NIGHT_LIGHT           off | on | auto (auto = between START and END)
 *   NIGHT_LIGHT_STRENGTH  10..100 %: 6500 K - 40 K per percent (100 % = 2500 K)
 *   NIGHT_LIGHT_START     minutes after midnight, default 21:00
 *   NIGHT_LIGHT_END       minutes after midnight, default 07:00
 *
 * nuubos-displayctl changes the file and sends SIGHUP. Changes fade over
 * ~1.5 s. One instance per labwc session (labwc autostart): the compositor
 * drops the ramps when this client goes away, and the client leaves with
 * the compositor. /run/nuubos/nightlight.state tells
 * displayctl (and nuubUI through it) whether an output takes a ramp.
 */

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <wayland-client.h>

#include "wlr-gamma-control-unstable-v1-client-protocol.h"

#define CONFIG_PATH "/state/config/nuubos.conf"
#define STATE_PATH  "/run/nuubos/nightlight.state"
#define STATE_TMP   "/run/nuubos/nightlight.state.tmp"
#define PID_PATH    "/run/nuubos/nightlight.pid"

#define NEUTRAL_K   6500
#define FADE_STEPS  30
#define FADE_MS     50

struct output {
	struct wl_output *wl;
	uint32_t name;
	struct zwlr_gamma_control_v1 *gamma;
	uint32_t size;
	bool failed;
	struct output *next;
};

static struct zwlr_gamma_control_manager_v1 *manager;
static struct output *outputs;
static int current_k = NEUTRAL_K;
static bool night_active;

struct settings {
	int temperature;
	int mode; /* 0 off, 1 on, 2 auto */
	int strength;
	int start;
	int end;
};

static int clampi(int v, int lo, int hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

static void read_settings(struct settings *s)
{
	FILE *f = fopen(CONFIG_PATH, "r");
	char line[256];

	s->temperature = NEUTRAL_K;
	s->mode = 0;
	s->strength = 50;
	s->start = 21 * 60;
	s->end = 7 * 60;
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		char *v = strchr(line, '=');

		if (!v)
			continue;
		*v++ = '\0';
		v[strcspn(v, "\r\n")] = '\0';
		if (!strcmp(line, "DISPLAY_TEMPERATURE"))
			s->temperature = clampi(atoi(v), 3500, 7500);
		else if (!strcmp(line, "NIGHT_LIGHT"))
			s->mode = !strcmp(v, "on") ? 1 : !strcmp(v, "auto") ? 2 : 0;
		else if (!strcmp(line, "NIGHT_LIGHT_STRENGTH"))
			s->strength = clampi(atoi(v), 10, 100);
		else if (!strcmp(line, "NIGHT_LIGHT_START"))
			s->start = clampi(atoi(v), 0, 1439);
		else if (!strcmp(line, "NIGHT_LIGHT_END"))
			s->end = clampi(atoi(v), 0, 1439);
	}
	fclose(f);
}

static bool in_schedule(const struct settings *s)
{
	time_t now = time(NULL);
	struct tm tm;
	int m;

	localtime_r(&now, &tm);
	m = tm.tm_hour * 60 + tm.tm_min;
	if (s->start == s->end)
		return false;
	if (s->start < s->end)
		return m >= s->start && m < s->end;
	return m >= s->start || m < s->end;
}

static int target_k(const struct settings *s)
{
	int night = NEUTRAL_K - 40 * s->strength;

	night_active = s->mode == 1 || (s->mode == 2 && in_schedule(s));
	if (night_active && night < s->temperature)
		return night;
	return s->temperature;
}

/*
 * Blackbody white point (Tanner Helland's fit of the CIE data), divided by
 * the 6500 K value so 6500 K leaves the panel untouched.
 */
static void kelvin_rgb(int k, double rgb[3])
{
	double t = k / 100.0;

	rgb[0] = t <= 66 ? 255 : 329.698727446 * pow(t - 60, -0.1332047592);
	rgb[1] = t <= 66 ? 99.4708025861 * log(t) - 161.1195681661
			 : 288.1221695283 * pow(t - 60, -0.0755148492);
	rgb[2] = t >= 66 ? 255 : t <= 19 ? 0
			 : 138.5177312231 * log(t - 10) - 305.0447927307;
	for (int i = 0; i < 3; i++)
		rgb[i] = rgb[i] < 0 ? 0 : rgb[i] > 255 ? 1 : rgb[i] / 255;
}

static void white_point(int k, double out[3])
{
	double ref[3], rgb[3];

	kelvin_rgb(NEUTRAL_K, ref);
	kelvin_rgb(k, rgb);
	for (int i = 0; i < 3; i++) {
		out[i] = rgb[i] / ref[i];
		if (out[i] > 1)
			out[i] = 1;
	}
}

static void write_state(void)
{
	FILE *f = fopen(STATE_TMP, "w");
	bool supported = false;

	for (struct output *o = outputs; o; o = o->next)
		if (o->gamma && o->size)
			supported = true;
	if (!f)
		return;
	fprintf(f, "supported=%d\nactive=%d\ntemperature=%d\n", supported,
		night_active, current_k);
	fclose(f);
	rename(STATE_TMP, STATE_PATH);
}

static void set_ramp(struct output *o, int k)
{
	double wp[3];
	size_t bytes;
	uint16_t *ramp;
	int fd;

	if (!o->gamma || !o->size)
		return;
	white_point(k, wp);
	bytes = (size_t)o->size * 3 * sizeof(uint16_t);
	fd = memfd_create("nuubos-gamma", MFD_CLOEXEC);
	if (fd < 0)
		return;
	if (ftruncate(fd, (off_t)bytes) != 0) {
		close(fd);
		return;
	}
	ramp = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (ramp == MAP_FAILED) {
		close(fd);
		return;
	}
	for (uint32_t i = 0; i < o->size; i++) {
		double v = (double)i / (o->size - 1);

		for (int c = 0; c < 3; c++)
			ramp[c * o->size + i] = (uint16_t)(v * wp[c] * 65535.0 + 0.5);
	}
	munmap(ramp, bytes);
	lseek(fd, 0, SEEK_SET);
	zwlr_gamma_control_v1_set_gamma(o->gamma, fd);
	close(fd);
}

static void apply_all(struct wl_display *display, int k)
{
	for (struct output *o = outputs; o; o = o->next)
		set_ramp(o, k);
	wl_display_flush(display);
	current_k = k;
}

static void fade_to(struct wl_display *display, int k)
{
	int from = current_k;
	struct timespec step = { 0, FADE_MS * 1000000L };

	if (from == k) {
		apply_all(display, k);
		return;
	}
	for (int i = 1; i <= FADE_STEPS; i++) {
		apply_all(display, from + (k - from) * i / FADE_STEPS);
		if (i < FADE_STEPS)
			nanosleep(&step, NULL);
	}
}

static void gamma_size(void *data, struct zwlr_gamma_control_v1 *g, uint32_t size)
{
	struct output *o = data;

	(void)g;
	o->size = size;
	set_ramp(o, current_k);
	write_state();
}

static void gamma_failed(void *data, struct zwlr_gamma_control_v1 *g)
{
	struct output *o = data;

	zwlr_gamma_control_v1_destroy(g);
	o->gamma = NULL;
	o->size = 0;
	o->failed = true;
	write_state();
}

static const struct zwlr_gamma_control_v1_listener gamma_listener = {
	.gamma_size = gamma_size,
	.failed = gamma_failed,
};

static void attach(struct output *o)
{
	if (!manager || o->gamma || o->failed)
		return;
	o->gamma = zwlr_gamma_control_manager_v1_get_gamma_control(manager, o->wl);
	zwlr_gamma_control_v1_add_listener(o->gamma, &gamma_listener, o);
}

static void registry_global(void *data, struct wl_registry *registry,
			    uint32_t name, const char *iface, uint32_t version)
{
	(void)data;
	if (!strcmp(iface, zwlr_gamma_control_manager_v1_interface.name)) {
		manager = wl_registry_bind(registry, name,
					   &zwlr_gamma_control_manager_v1_interface, 1);
		for (struct output *o = outputs; o; o = o->next)
			attach(o);
	} else if (!strcmp(iface, wl_output_interface.name)) {
		struct output *o = calloc(1, sizeof(*o));

		if (!o)
			return;
		o->name = name;
		o->wl = wl_registry_bind(registry, name, &wl_output_interface,
					 version < 3 ? version : 3);
		o->next = outputs;
		outputs = o;
		attach(o);
	}
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	for (struct output **p = &outputs; *p; p = &(*p)->next) {
		struct output *o = *p;

		if (o->name != name)
			continue;
		if (o->gamma)
			zwlr_gamma_control_v1_destroy(o->gamma);
		if (wl_output_get_version(o->wl) >= 3)
			wl_output_release(o->wl);
		else
			wl_output_destroy(o->wl);
		*p = o->next;
		free(o);
		write_state();
		return;
	}
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_remove,
};

/* Runs until the compositor goes away or SIGTERM/SIGINT. */
static int run(int sfd)
{
	struct wl_display *display = wl_display_connect(NULL);
	struct wl_registry *registry;
	struct settings s;

	if (!display)
		return 1;
	registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	read_settings(&s);
	current_k = target_k(&s);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display);
	if (!manager)
		syslog(LOG_WARNING, "compositor has no gamma control");
	write_state();
	syslog(LOG_INFO, "connected, %d K (night light %s)", current_k,
	       night_active ? "on" : "off");

	for (;;) {
		struct pollfd fds[2] = {
			{ wl_display_get_fd(display), POLLIN, 0 },
			{ sfd, POLLIN, 0 },
		};
		int k;

		wl_display_dispatch_pending(display);
		if (wl_display_flush(display) < 0 && errno != EAGAIN)
			break;
		/* The schedule is checked every 20 s. */
		if (poll(fds, 2, 20000) < 0 && errno != EINTR)
			break;
		if (fds[0].revents & (POLLERR | POLLHUP))
			break;
		if ((fds[0].revents & POLLIN) && wl_display_dispatch(display) < 0)
			break;
		if (fds[1].revents & POLLIN) {
			struct signalfd_siginfo si;

			if (read(sfd, &si, sizeof(si)) == sizeof(si) &&
			    si.ssi_signo != SIGHUP) {
				break;
			}
		}
		read_settings(&s);
		k = target_k(&s);
		if (k != current_k) {
			syslog(LOG_INFO, "%d K -> %d K (night light %s)", current_k,
			       k, night_active ? "on" : "off");
			fade_to(display, k);
		}
		write_state();
	}
	wl_display_disconnect(display);
	return 0;
}

int main(void)
{
	sigset_t mask;
	int sfd;
	FILE *pf;

	openlog("nuubos-nightlight", LOG_PID, LOG_DAEMON);
	sigemptyset(&mask);
	sigaddset(&mask, SIGHUP);
	sigaddset(&mask, SIGTERM);
	sigaddset(&mask, SIGINT);
	sigprocmask(SIG_BLOCK, &mask, NULL);
	sfd = signalfd(-1, &mask, SFD_CLOEXEC);
	if (sfd < 0)
		return 1;
	pf = fopen(PID_PATH, "w");
	if (pf) {
		fprintf(pf, "%d\n", (int)getpid());
		fclose(pf);
	}
	run(sfd);
	/* A newer instance (next labwc session) may own the files already. */
	pf = fopen(PID_PATH, "r");
	if (pf) {
		int pid = 0;

		if (fscanf(pf, "%d", &pid) == 1 && pid == (int)getpid()) {
			unlink(PID_PATH);
			unlink(STATE_PATH);
		}
		fclose(pf);
	}
	return 0;
}
