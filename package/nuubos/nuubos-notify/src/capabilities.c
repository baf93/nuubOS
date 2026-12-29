// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * nuubos-capabilities: what this console has, from its device tree, once at
 * start: /run/nuubos/capabilities, NAME=number lines. The menus hide what is
 * not there (docs/dev/platform.md "What a console has"). It says what should be
 * there, not what answers: a Bluetooth that fails stays in the menus with its
 * error. Never a check on the console's name.
 *
 * A radio in the device tree is the one the console uses: the drivers of USB
 * ones then stay out (they could take its name, wlan0 or hci0, first).
 *
 * What a device tree cannot tell is in platform.conf: HAS_WIFI=1 (a chip on
 * USB), HAS_HYPERSLEEP=1 and HAS_FASTSTART=1 (our own boot firmware does them).
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { WIFI, BLUETOOTH, HDMI, STICKS, LID, VIBRATION, HYPERSLEEP, FASTSTART, COUNT };
static const char *const names[COUNT] = { "wifi", "bluetooth", "hdmi", "sticks", "lid", "vibration", "hypersleep", "faststart" };
static int has[COUNT];
static int axes;

/* A property, always ended; its length, -1 without it. */
static ssize_t property(int dir, const char *name, char *out, size_t size)
{
	int fd = openat(dir, name, O_RDONLY | O_CLOEXEC);
	ssize_t n = fd < 0 ? -1 : read(fd, out, size - 1);

	if (fd >= 0)
		close(fd);
	out[n > 0 ? n : 0] = '\0';
	return n;
}

/* WORD in one of a property's strings. */
static bool holds(const char *value, ssize_t n, const char *word)
{
	for (ssize_t i = 0; i < n; i += (ssize_t)strlen(value + i) + 1)
		if (strstr(value + i, word))
			return true;
	return false;
}

static bool is_number(int dir, const char *name, unsigned want)
{
	char v[8];

	return property(dir, name, v, sizeof(v)) == 4 &&
	       ((unsigned)(unsigned char)v[0] << 24 | (unsigned)(unsigned char)v[1] << 16 |
		(unsigned)(unsigned char)v[2] << 8 | (unsigned char)v[3]) == want;
}

static void node(int at, const char *name, bool in_joystick)
{
	int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	char v[512];
	ssize_t n;
	struct dirent *e;
	DIR *d;

	if (fd < 0)
		return;
	/* Switched off: nothing below it exists either. */
	n = property(fd, "status", v, sizeof(v));
	if ((n > 0 && strcmp(v, "okay") && strcmp(v, "ok")) || !(d = fdopendir(fd))) {
		close(fd);
		return;
	}
	n = property(fd, "compatible", v, sizeof(v));
	if (!strncmp(name, "wifi", 4) && (name[4] == '@' || !name[4]))
		has[WIFI] = 1;
	if (!strncmp(name, "bluetooth", 9) && (name[9] == '@' || !name[9]))
		has[BLUETOOTH] = 1;
	if (holds(v, n, "hdmi-connector"))
		has[HDMI] = 1;
	if (in_joystick && !strncmp(name, "axis@", 5))
		axes++;
	in_joystick = holds(v, n, "adc-joystick");
	if (holds(v, n, "vibrator") || holds(v, n, "haptics") ||
	    ((n = property(fd, "pwm-names", v, sizeof(v))) > 0 && holds(v, n, "rumble")))
		has[VIBRATION] = 1;
	/* EV_SW, SW_LID */
	if (is_number(fd, "linux,input-type", 5) && is_number(fd, "linux,code", 0))
		has[LID] = 1;
	while ((e = readdir(d)))
		if (e->d_type == DT_DIR && e->d_name[0] != '.')
			node(fd, e->d_name, in_joystick);
	closedir(d);
}

/* HAS_NAME=number lines win over the device tree. */
static void overrides(const char *path)
{
	FILE *f = fopen(path, "re");
	char line[256], key[32];
	int value;

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "HAS_%31[A-Z]=%d", key, &value) == 2)
			for (int i = 0; i < COUNT; i++)
				if (!strcasecmp(key, names[i]))
					has[i] = value;
	if (f)
		fclose(f);
}

/* modprobe and udev read DIR (/run/modprobe.d): a list of drivers not to load
 * for a device that turns up. */
static void no_dongles(const char *dir, const char *kind)
{
	char to[512], from[128];

	snprintf(from, sizeof(from), "/usr/lib/nuubos/no-%s-dongles.conf", kind);
	snprintf(to, sizeof(to), "%s/no-%s-dongles.conf", dir, kind);
	(void)mkdir(dir, 0755);
	if (symlink(from, to) != 0 && errno != EEXIST)
		fprintf(stderr, "nuubos-capabilities: %s: %s\n", to, strerror(errno));
}

int main(int argc, char **argv)
{
	const char *tree = argc > 1 ? argv[1] : "/proc/device-tree";
	const char *conf = argc > 2 ? argv[2] : "/usr/lib/nuubos/platform.conf";
	const char *out = argc > 3 ? argv[3] : "/run/nuubos/capabilities";
	const char *modprobe = argc > 4 ? argv[4] : "/run/modprobe.d";
	char tmp[512];
	FILE *f;

	/* No device tree: no file, and nothing is hidden. */
	if (access(tree, R_OK) != 0)
		return 1;
	node(AT_FDCWD, tree, false);
	has[STICKS] = axes / 2;
	/* Before platform.conf: a Wi-Fi it names is a USB one. */
	if (has[WIFI])
		no_dongles(modprobe, "wifi");
	if (has[BLUETOOTH])
		no_dongles(modprobe, "bluetooth");
	overrides(conf);
	snprintf(tmp, sizeof(tmp), "%s.new", out);
	f = fopen(tmp, "we");
	if (!f)
		return 1;
	for (int i = 0; i < COUNT; i++)
		fprintf(f, "%s=%d\n", names[i], has[i]);
	return fclose(f) != 0 || rename(tmp, out) != 0;
}
