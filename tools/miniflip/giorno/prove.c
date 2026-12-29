/* prove.c : what the first day needs a program for: prove tasti SECONDS | suono | vibra */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/soundcard.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static struct pollfd fds[16];
static int nfds;

static void open_inputs(void)
{
	char path[300];
	struct dirent *e;
	DIR *d = opendir("/dev/input");

	while (d && (e = readdir(d)) && nfds < 16) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fds[nfds].fd = open(path, O_RDWR | O_NONBLOCK);
		fds[nfds].events = POLLIN;
		if (fds[nfds].fd >= 0)
			nfds++;
	}
	if (d)
		closedir(d);
}

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000;
}

/* The next key press, 0 when none comes in time. */
static int next_key(long ms)
{
	long end = now_ms() + ms;
	struct input_event ev;

	for (;;) {
		long left = end - now_ms();

		if (left <= 0 || poll(fds, nfds, left) <= 0)
			return 0;
		for (int i = 0; i < nfds; i++)
			while (read(fds[i].fd, &ev, sizeof(ev)) == sizeof(ev))
				if (ev.type == EV_KEY && ev.value == 1)
					return ev.code;
	}
}

static const struct { const char *name; int code; } keys[] = {
	{ "SU", BTN_DPAD_UP }, { "GIU", BTN_DPAD_DOWN }, { "SINISTRA", BTN_DPAD_LEFT }, { "DESTRA", BTN_DPAD_RIGHT },
	{ "A", BTN_EAST }, { "B", BTN_SOUTH }, { "X", BTN_NORTH }, { "Y", BTN_WEST },
	{ "L", BTN_TL }, { "R", BTN_TR }, { "L2", BTN_TL2 }, { "R2", BTN_TR2 },
	{ "SELECT", BTN_SELECT }, { "START", BTN_START }, { "MENU", BTN_MODE },
	{ "VOLUME -", KEY_VOLUMEDOWN }, { "VOLUME +", KEY_VOLUMEUP }, { "POWER (un tocco)", KEY_POWER },
};
#define NKEYS ((int)(sizeof(keys) / sizeof(keys[0])))

static int test_keys(int seconds)
{
	int bad = 0;

	for (int i = 0; i < NKEYS; i++) {
		int code, is = -1;

		printf("  premi %-17s", keys[i].name);
		fflush(stdout);
		code = next_key(seconds * 1000L);
		for (int k = 0; k < NKEYS; k++)
			if (keys[k].code == code)
				is = k;
		if (code == keys[i].code)
			puts("giusto");
		else if (!code)
			puts("NIENTE");
		else
			printf("DIVERSO: arriva %s (%d)\n", is < 0 ? "?" : keys[is].name, code);
		fflush(stdout);
		bad += code != keys[i].code;
	}
	return bad != 0;
}

static int test_sound(void)
{
	int fd = open("/dev/dsp", O_WRONLY), fmt = AFMT_S16_LE, ch = 2, rate = 48000;
	static short buf[4800 * 2];

	if (fd < 0 || ioctl(fd, SNDCTL_DSP_SETFMT, &fmt) || ioctl(fd, SNDCTL_DSP_CHANNELS, &ch) ||
	    ioctl(fd, SNDCTL_DSP_SPEED, &rate)) {
		perror("  /dev/dsp");
		return 1;
	}
	/* one second low, one high, quiet: a wrong clock is heard */
	for (int n = 0; n < 20; n++) {
		double hz = n < 10 ? 440 : 880;

		for (int i = 0; i < 4800; i++)
			buf[2 * i] = buf[2 * i + 1] = 6000 * sin(2 * M_PI * hz * i / rate);
		if (write(fd, buf, sizeof(buf)) != sizeof(buf)) {
			perror("  /dev/dsp");
			return 1;
		}
	}
	ioctl(fd, SNDCTL_DSP_SYNC, 0);
	return close(fd) != 0;
}

static int test_rumble(void)
{
	for (int i = 0; i < nfds; i++) {
		struct ff_effect e = { .type = FF_RUMBLE, .id = -1, .replay.length = 400, .u.rumble.strong_magnitude = 0xffff };
		struct input_event play = { .type = EV_FF, .value = 1 };

		if (ioctl(fds[i].fd, EVIOCSFF, &e))
			continue;
		play.code = e.id;
		for (int n = 0; n < 3; n++) {
			if (write(fds[i].fd, &play, sizeof(play)) != sizeof(play))
				return 1;
			usleep(800000);
		}
		return 0;
	}
	puts("  nessun motore");
	return 1;
}

int main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "";

	open_inputs();
	if (!strcmp(what, "tasti"))
		return test_keys(argc > 2 ? atoi(argv[2]) : 10);
	if (!strcmp(what, "suono"))
		return test_sound();
	if (!strcmp(what, "vibra"))
		return test_rumble();
	return 2;
}
