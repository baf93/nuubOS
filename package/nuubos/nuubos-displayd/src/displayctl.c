/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define BACKLIGHT_CLASS_DIR "/sys/class/backlight"
#define DRM_CLASS_DIR       "/sys/class/drm"

#define CONFIG_PATH "/state/config/nuubos.conf"
#define CONFIG_TMP  "/state/config/nuubos.conf.displayctl.tmp"
#define CONFIG_KEY  "DISPLAY_BRIGHTNESS"

#define DEFAULT_BRIGHTNESS 60
/* Restore and "screen on" step through this first when the value is
 * lower (2 % is enough on the CubeXX, 2026-12-21: no visible flash). */
#define RESTORE_KICK 2

static void usage(const char *argv0)
{
	fprintf(stderr,
		"Usage:\n"
		"  %s brightness\n"
		"  %s brightness 0..100\n"
		"  %s brightness-live 0..100\n"
		"  %s hdmi\n"
		"  %s restore\n"
		"  %s reset\n"
		"  %s screen on|off|status\n"
		"  %s temperature [3500..7500]\n"
		"  %s temperature-supported\n"
		"  %s night-light [off|on|auto]\n"
		"  %s night-light-strength 10..100\n"
		"  %s night-light-schedule HH:MM HH:MM\n"
		"  %s tv-signal [auto|480i|576i]\n",
		argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0,
		argv0, argv0, argv0, argv0);
}

static int parse_percent(const char *text, unsigned int *value)
{
	char *end;
	long parsed;

	errno = 0;
	parsed = strtol(text, &end, 10);

	if (errno != 0 || end == text || *end != '\0' ||
	    parsed < 0 || parsed > 100)
		return -1;

	*value = (unsigned int)parsed;
	return 0;
}

static int read_ulong_file(const char *path, unsigned long *value)
{
	FILE *file;
	char buffer[64];
	char *end;
	unsigned long parsed;

	file = fopen(path, "r");
	if (!file)
		return -1;

	if (!fgets(buffer, sizeof(buffer), file)) {
		fclose(file);
		return -1;
	}

	fclose(file);

	errno = 0;
	parsed = strtoul(buffer, &end, 10);

	if (errno != 0 || end == buffer)
		return -1;

	while (*end != '\0') {
		if (!isspace((unsigned char)*end))
			return -1;
		end++;
	}

	*value = parsed;
	return 0;
}

static int write_ulong_file(const char *path, unsigned long value)
{
	FILE *file;

	file = fopen(path, "w");
	if (!file)
		return -1;

	if (fprintf(file, "%lu\n", value) < 0) {
		fclose(file);
		return -1;
	}

	if (fclose(file) != 0)
		return -1;

	return 0;
}

static int find_variable_backlight(char *path, size_t path_size,
				   unsigned long *max_brightness)
{
	DIR *dir;
	struct dirent *entry;

	dir = opendir(BACKLIGHT_CLASS_DIR);
	if (!dir)
		return -1;

	while ((entry = readdir(dir)) != NULL) {
		char candidate[512];
		char max_path[512];
		unsigned long max;
		int n;

		if (entry->d_name[0] == '.')
			continue;

		n = snprintf(candidate, sizeof(candidate), "%s/%s",
			     BACKLIGHT_CLASS_DIR, entry->d_name);
		if (n < 0 || (size_t)n >= sizeof(candidate))
			continue;

		n = snprintf(max_path, sizeof(max_path),
			     "%s/max_brightness", candidate);
		if (n < 0 || (size_t)n >= sizeof(max_path))
			continue;

		if (read_ulong_file(max_path, &max) != 0)
			continue;

		/*
		 * A max value of 1 is only an on/off backlight and does not
		 * satisfy the nuubOS userspace brightness contract.
		 */
		if (max <= 1)
			continue;

		n = snprintf(path, path_size, "%s", candidate);
		if (n < 0 || (size_t)n >= path_size) {
			closedir(dir);
			return -1;
		}

		*max_brightness = max;
		closedir(dir);
		return 0;
	}

	closedir(dir);
	errno = ENODEV;
	return -1;
}

static unsigned long percent_to_raw(unsigned int percent,
				    unsigned long max_brightness)
{
	unsigned long long scaled;

	scaled = (unsigned long long)percent * max_brightness;
	scaled += 50;

	return (unsigned long)(scaled / 100);
}

static unsigned int raw_to_percent(unsigned long raw,
				   unsigned long max_brightness)
{
	unsigned long long scaled;

	if (raw > max_brightness)
		raw = max_brightness;

	scaled = (unsigned long long)raw * 100;
	scaled += max_brightness / 2;

	return (unsigned int)(scaled / max_brightness);
}

static int backlight_get(unsigned int *percent)
{
	char path[512];
	char brightness_path[512];
	unsigned long max;
	unsigned long raw;
	int n;

	if (find_variable_backlight(path, sizeof(path), &max) != 0)
		return -1;

	n = snprintf(brightness_path, sizeof(brightness_path),
		     "%s/brightness", path);
	if (n < 0 || (size_t)n >= sizeof(brightness_path))
		return -1;

	if (read_ulong_file(brightness_path, &raw) != 0)
		return -1;

	*percent = raw_to_percent(raw, max);
	return 0;
}

static int backlight_set(unsigned int percent)
{
	char path[512];
	char brightness_path[512];
	unsigned long max;
	unsigned long raw;
	int n;

	if (find_variable_backlight(path, sizeof(path), &max) != 0)
		return -1;

	raw = percent_to_raw(percent, max);

	n = snprintf(brightness_path, sizeof(brightness_path),
		     "%s/brightness", path);
	if (n < 0 || (size_t)n >= sizeof(brightness_path))
		return -1;

	return write_ulong_file(brightness_path, raw);
}

/* The value after a power-up of the panel (boot, wake, screen on): below
 * RESTORE_KICK the LED driver stayed dark (CubeXX at 1 %, 2026-12-21)
 * until a longer pulse came once, so a brief step through it first. */
static int backlight_kick(unsigned int percent)
{
	if (percent < RESTORE_KICK) {
		(void)backlight_set(RESTORE_KICK);
		usleep(30000);
	}
	return backlight_set(percent);
}

/*
 * Returns:
 *   0: valid value found
 *   1: key/config missing
 *  -1: malformed value or I/O error
 */
static int read_config_brightness(unsigned int *percent)
{
	FILE *file;
	char line[256];
	const size_t key_len = strlen(CONFIG_KEY);

	file = fopen(CONFIG_PATH, "r");
	if (!file) {
		if (errno == ENOENT)
			return 1;
		return -1;
	}

	while (fgets(line, sizeof(line), file)) {
		char *value;
		char *end;
		long parsed;

		if (strncmp(line, CONFIG_KEY, key_len) != 0 ||
		    line[key_len] != '=')
			continue;

		value = line + key_len + 1;

		errno = 0;
		parsed = strtol(value, &end, 10);

		if (errno != 0 || end == value) {
			fclose(file);
			return -1;
		}

		while (*end != '\0') {
			if (!isspace((unsigned char)*end)) {
				fclose(file);
				return -1;
			}
			end++;
		}

		if (parsed < 0 || parsed > 100) {
			fclose(file);
			return -1;
		}

		*percent = (unsigned int)parsed;
		fclose(file);
		return 0;
	}

	if (ferror(file)) {
		fclose(file);
		return -1;
	}

	fclose(file);
	return 1;
}

/* One writer of nuubos.conf at a time: audiod, displayctl, usersd and power.sh
 * each write the whole file again, and one of two changes at once was lost. */
static int config_lock(void)
{
	int fd = open("/state/config", O_RDONLY | O_DIRECTORY | O_CLOEXEC);

	while (fd >= 0 && flock(fd, LOCK_EX) != 0 && errno == EINTR)
		;
	return fd;
}

static int write_config(const char *key, const char *value)
{
	FILE *in;
	FILE *out;
	char line[256];
	bool replaced = false;
	const size_t key_len = strlen(key);
	int fd;

	in = fopen(CONFIG_PATH, "r");
	if (!in)
		return -1;

	out = fopen(CONFIG_TMP, "w");
	if (!out) {
		fclose(in);
		return -1;
	}

	while (fgets(line, sizeof(line), in)) {
		if (strncmp(line, key, key_len) == 0 &&
		    line[key_len] == '=') {
			if (fprintf(out, "%s=%s\n", key, value) < 0)
				goto fail;
			replaced = true;
		} else {
			if (fputs(line, out) == EOF)
				goto fail;
		}
	}

	if (ferror(in))
		goto fail;

	if (!replaced &&
	    fprintf(out, "%s=%s\n", key, value) < 0)
		goto fail;

	if (fflush(out) != 0)
		goto fail;

	fd = fileno(out);
	if (fd >= 0 && fsync(fd) != 0)
		goto fail;

	if (fclose(out) != 0) {
		fclose(in);
		unlink(CONFIG_TMP);
		return -1;
	}

	fclose(in);

	if (chmod(CONFIG_TMP, 0600) != 0) {
		unlink(CONFIG_TMP);
		return -1;
	}

	if (rename(CONFIG_TMP, CONFIG_PATH) != 0) {
		unlink(CONFIG_TMP);
		return -1;
	}

	return 0;

fail:
	fclose(out);
	fclose(in);
	unlink(CONFIG_TMP);
	return -1;
}

static int update_config_key(const char *key, const char *value)
{
	int lock = config_lock();
	int rc = write_config(key, value);

	if (lock >= 0)
		close(lock);
	return rc;
}

static int update_config(unsigned int percent)
{
	char value[16];

	snprintf(value, sizeof(value), "%u", percent);
	return update_config_key(CONFIG_KEY, value);
}

/*
 * Color Temperature and Night Light (nuubos-nightlight, kernel patch 0117):
 * the settings live in nuubos.conf, the daemon of the labwc session applies
 * them on SIGHUP and reports in its state file whether the screen takes a
 * gamma ramp (not HDMI).
 */
#define NIGHTLIGHT_PID   "/run/nuubos/nightlight.pid"
#define NIGHTLIGHT_STATE "/run/nuubos/nightlight.state"

static int config_value(const char *key, char *out, size_t size)
{
	FILE *f = fopen(CONFIG_PATH, "r");
	char line[256];
	size_t key_len = strlen(key);
	int found = -1;

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, key, key_len) || line[key_len] != '=')
			continue;
		line[strcspn(line, "\r\n")] = '\0';
		snprintf(out, size, "%s", line + key_len + 1);
		found = 0;
	}
	fclose(f);
	return found;
}

static int config_int(const char *key, int fallback, int lo, int hi)
{
	char value[32];
	char *end;
	long v;

	if (config_value(key, value, sizeof(value)) != 0)
		return fallback;
	v = strtol(value, &end, 10);
	if (end == value || *end || v < lo || v > hi)
		return fallback;
	return (int)v;
}

static int state_int(const char *key)
{
	FILE *f = fopen(NIGHTLIGHT_STATE, "r");
	char line[64];
	size_t key_len = strlen(key);
	int v = 0;

	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f))
		if (!strncmp(line, key, key_len) && line[key_len] == '=')
			v = atoi(line + key_len + 1);
	fclose(f);
	return v;
}

static void nightlight_reload(void)
{
	FILE *f = fopen(NIGHTLIGHT_PID, "r");
	int pid = 0;

	if (!f)
		return;
	if (fscanf(f, "%d", &pid) == 1 && pid > 1)
		kill(pid, SIGHUP);
	fclose(f);
}

static int set_int_key(const char *key, const char *text, int lo, int hi)
{
	char *end;
	long v;
	char value[16];

	errno = 0;
	v = strtol(text, &end, 10);
	if (errno || end == text || *end || v < lo || v > hi)
		return 2;
	snprintf(value, sizeof(value), "%ld", v);
	if (update_config_key(key, value) != 0) {
		fprintf(stderr, "nuubos-displayctl: cannot persist %s: %s\n", key,
			strerror(errno));
		return 1;
	}
	nightlight_reload();
	return 0;
}

static int parse_hhmm(const char *text)
{
	int h, m;
	char tail;

	if (sscanf(text, "%d:%d%c", &h, &m, &tail) != 2 || h < 0 || h > 23 ||
	    m < 0 || m > 59)
		return -1;
	return h * 60 + m;
}

static int command_temperature(int argc, char **argv)
{
	if (argc == 2) {
		printf("%d\n", config_int("DISPLAY_TEMPERATURE", 6500, 3500, 7500));
		return 0;
	}
	return set_int_key("DISPLAY_TEMPERATURE", argv[2], 3500, 7500);
}

static int command_night_light(int argc, char **argv)
{
	char mode[16] = "off";
	int start, end;

	if (argc == 2) {
		config_value("NIGHT_LIGHT", mode, sizeof(mode));
		if (strcmp(mode, "on") && strcmp(mode, "auto"))
			strcpy(mode, "off");
		start = config_int("NIGHT_LIGHT_START", 21 * 60, 0, 1439);
		end = config_int("NIGHT_LIGHT_END", 7 * 60, 0, 1439);
		printf("mode=%s\nstrength=%d\nstart=%02d:%02d\nend=%02d:%02d\nactive=%d\n",
		       mode, config_int("NIGHT_LIGHT_STRENGTH", 50, 10, 100),
		       start / 60, start % 60, end / 60, end % 60,
		       state_int("active"));
		return 0;
	}
	if (strcmp(argv[2], "off") && strcmp(argv[2], "on") && strcmp(argv[2], "auto"))
		return 2;
	if (update_config_key("NIGHT_LIGHT", argv[2]) != 0)
		return 1;
	nightlight_reload();
	return 0;
}

static int command_night_light_schedule(const char *from, const char *to)
{
	int start = parse_hhmm(from), end = parse_hhmm(to);
	char value[16];

	if (start < 0 || end < 0)
		return 2;
	snprintf(value, sizeof(value), "%d", start);
	if (update_config_key("NIGHT_LIGHT_START", value) != 0)
		return 1;
	snprintf(value, sizeof(value), "%d", end);
	if (update_config_key("NIGHT_LIGHT_END", value) != 0)
		return 1;
	nightlight_reload();
	return 0;
}

static int command_hdmi(void)
{
	DIR *dir;
	struct dirent *entry;
	bool found = false;
	bool connected = false;

	dir = opendir(DRM_CLASS_DIR);
	if (!dir) {
		fprintf(stderr,
			"nuubos-displayctl: cannot inspect DRM connectors: %s\n",
			strerror(errno));
		return 1;
	}

	while ((entry = readdir(dir)) != NULL) {
		char status_path[512];
		char status[32];
		FILE *file;
		int n;

		if (!strstr(entry->d_name, "-HDMI-A-"))
			continue;

		n = snprintf(status_path, sizeof(status_path),
			     "%s/%s/status", DRM_CLASS_DIR, entry->d_name);
		if (n < 0 || (size_t)n >= sizeof(status_path))
			continue;

		file = fopen(status_path, "r");
		if (!file)
			continue;

		if (!fgets(status, sizeof(status), file)) {
			fclose(file);
			continue;
		}

		fclose(file);
		found = true;

		if (strncmp(status, "connected", 9) == 0) {
			connected = true;
			break;
		}
	}

	closedir(dir);

	if (!found) {
		fprintf(stderr,
			"nuubos-displayctl: HDMI connector is unavailable\n");
		return 1;
	}

	printf("%s\n", connected ? "connected" : "disconnected");
	return 0;
}

static int command_get(void)
{
	unsigned int percent;

	if (backlight_get(&percent) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: variable brightness is not supported\n");
		return 1;
	}

	printf("%u\n", percent);
	return 0;
}

static int command_set(const char *value, bool persist)
{
	unsigned int percent;
	unsigned int previous;

	if (parse_percent(value, &percent) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: brightness must be 0..100\n");
		return 2;
	}

	if (backlight_get(&previous) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: variable brightness is not supported\n");
		return 1;
	}

	if (backlight_set(percent) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: cannot apply brightness: %s\n",
			strerror(errno));
		return 1;
	}

	if (persist && update_config(percent) != 0) {
		int saved_errno = errno;

		/*
		 * Keep runtime and persistent state consistent when persistence
		 * fails.
		 */
		(void)backlight_set(previous);

		fprintf(stderr,
			"nuubos-displayctl: cannot persist brightness: %s\n",
			strerror(saved_errno));
		return 1;
	}

	printf("%u\n", percent);
	return 0;
}

static int command_restore(void)
{
	unsigned int percent;
	char path[512];
	unsigned long max;
	int ret;

	/*
	 * Restore is deliberately a no-op on hardware that only exposes an
	 * on/off backlight. This keeps boot portable across H700 profiles
	 * while each device is qualified for variable brightness.
	 */
	if (find_variable_backlight(path, sizeof(path), &max) != 0)
		return 0;

	ret = read_config_brightness(&percent);
	if (ret == 1)
		percent = DEFAULT_BRIGHTNESS;
	else if (ret != 0) {
		fprintf(stderr,
			"nuubos-displayctl: invalid persistent brightness\n");
		return 1;
	}

	/*
	 * A very low duty right after power-up (boot, and every wake: the
	 * kernel's pwm-backlight resume) left the CubeXX panel dark at 1 %
	 * until a brighter value was written once (2026-12-21): its LED
	 * driver needs a longer pulse to switch on, then holds any duty.
	 */
	if (backlight_kick(percent) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: cannot restore brightness: %s\n",
			strerror(errno));
		return 1;
	}

	return 0;
}

/*
 * Screen off with the system running (Media "Screen Off", user request
 * 2026-10-12: the console as a music player). Every backlight is powered
 * down through the standard bl_power (FB_BLANK_POWERDOWN = 4), so on/off
 * panels work too; the brightness value is untouched and comes back with
 * "on". The marker tells nuubUI and the Quick Menu that the next key only
 * wakes the screen. HDMI is not blanked (the TV has its own power).
 */
#define SCREEN_OFF_MARK "/run/nuubos/screen-off"

static int command_screen(const char *arg)
{
	DIR *dir;
	struct dirent *entry;
	unsigned long value;
	int rc = 0;

	if (!strcmp(arg, "status")) {
		printf("%s\n", access(SCREEN_OFF_MARK, F_OK) == 0 ? "off" : "on");
		return 0;
	}
	if (strcmp(arg, "on") && strcmp(arg, "off"))
		return 2;
	value = !strcmp(arg, "off") ? 4 : 0;
	dir = opendir(BACKLIGHT_CLASS_DIR);
	if (!dir)
		return 1;
	while ((entry = readdir(dir)) != NULL) {
		char path[512];

		if (entry->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), "%s/%s/bl_power", BACKLIGHT_CLASS_DIR, entry->d_name);
		if (access(path, W_OK) == 0 && write_ulong_file(path, value) != 0)
			rc = 1;
	}
	closedir(dir);
	/* Powered up again at a very low value: the same step as restore. */
	if (!value) {
		unsigned int percent;

		if (backlight_get(&percent) == 0 && percent < RESTORE_KICK)
			(void)backlight_kick(percent);
	}
	if (value) {
		FILE *f = fopen(SCREEN_OFF_MARK, "w");

		if (f)
			fclose(f);
	} else {
		unlink(SCREEN_OFF_MARK);
	}
	/* The power policy caps the CPU while the screen is off (power.sh);
	 * a failure there must not fail the screen command. */
	if (system("/usr/sbin/nuubos-power-mode refresh >/dev/null 2>&1") != 0)
		fprintf(stderr, "displayctl: power refresh failed\n");
	return rc;
}

/*
 * Reset System Settings: persist the product default brightness and apply it
 * to a variable backlight. On/off-only hardware only gets the persistent
 * value; the kernel keeps a blanked panel dark while HDMI is active.
 */
static int command_reset(void)
{
	char path[512];
	unsigned long max;

	if (update_config(DEFAULT_BRIGHTNESS) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: cannot persist brightness: %s\n",
			strerror(errno));
		return 1;
	}

	/* Color Temperature neutral, Night Light off (strength and times stay). */
	if (update_config_key("DISPLAY_TEMPERATURE", "6500") != 0 ||
	    update_config_key("NIGHT_LIGHT", "off") != 0)
		fprintf(stderr, "nuubos-displayctl: cannot reset night light\n");
	nightlight_reload();

	if (find_variable_backlight(path, sizeof(path), &max) != 0)
		return 0;

	if (backlight_set(DEFAULT_BRIGHTNESS) != 0) {
		fprintf(stderr,
			"nuubos-displayctl: cannot apply brightness: %s\n",
			strerror(errno));
		return 1;
	}

	return 0;
}

/*
 * TV Signal (Settings > System > EXPERIMENTAL): HDMI_TV_SIGNAL=auto|480i|576i
 * in nuubos.conf, 480i/576i for CRT TVs behind an HDMI adapter (kernel
 * 0120, wlroots 0004). nuubos-wl-output-apply reads it; a change applies it
 * at once while HDMI is connected. Status: mode=, connected=, 480i=, 576i=
 * (the connected sink offers that mode).
 */
#define OUTPUT_APPLY "/usr/bin/nuubos-wl-output-apply"

static void tv_signal_scan(bool *connected, bool *has480, bool *has576)
{
	DIR *dir = opendir(DRM_CLASS_DIR);
	struct dirent *entry;

	*connected = *has480 = *has576 = false;
	if (!dir)
		return;
	while ((entry = readdir(dir))) {
		char path[512], line[64];
		FILE *f;

		if (!strstr(entry->d_name, "-HDMI-A-"))
			continue;
		snprintf(path, sizeof(path), DRM_CLASS_DIR "/%s/status", entry->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (!fgets(line, sizeof(line), f) || strncmp(line, "connected", 9)) {
			fclose(f);
			continue;
		}
		fclose(f);
		*connected = true;
		snprintf(path, sizeof(path), DRM_CLASS_DIR "/%s/modes", entry->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = '\0';
			if (!strcmp(line, "720x480i"))
				*has480 = true;
			else if (!strcmp(line, "720x576i"))
				*has576 = true;
		}
		fclose(f);
	}
	closedir(dir);
}

static int command_tv_signal(int argc, char **argv)
{
	bool connected, has480, has576;
	char mode[16] = "auto";
	pid_t pid;
	int status;

	if (argc == 2) {
		config_value("HDMI_TV_SIGNAL", mode, sizeof(mode));
		if (strcmp(mode, "480i") && strcmp(mode, "576i"))
			strcpy(mode, "auto");
		tv_signal_scan(&connected, &has480, &has576);
		printf("mode=%s\nconnected=%d\n480i=%d\n576i=%d\n",
		       mode, connected, has480, has576);
		return 0;
	}
	if (strcmp(argv[2], "auto") && strcmp(argv[2], "480i") && strcmp(argv[2], "576i"))
		return 2;
	if (update_config_key("HDMI_TV_SIGNAL", argv[2]) != 0)
		return 1;
	tv_signal_scan(&connected, &has480, &has576);
	if (!connected)
		return 0;

	/* The labwc session's Wayland socket (nuubUI passes its own). */
	setenv("XDG_RUNTIME_DIR", "/run/nuubos/wayland-runtime", 0);
	setenv("WAYLAND_DISPLAY", "wayland-0", 0);
	pid = fork();
	if (pid < 0)
		return 1;
	if (pid == 0) {
		execl(OUTPUT_APPLY, OUTPUT_APPLY, (char *)NULL);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status))
		return 1;
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && strcmp(argv[1], "brightness") == 0)
		return command_get();

	if (argc == 3 && strcmp(argv[1], "brightness") == 0)
		return command_set(argv[2], true);

	if (argc == 3 && strcmp(argv[1], "brightness-live") == 0)
		return command_set(argv[2], false);

	if (argc == 2 && strcmp(argv[1], "hdmi") == 0)
		return command_hdmi();

	if (argc == 3 && strcmp(argv[1], "screen") == 0)
		return command_screen(argv[2]);

	if (argc == 2 && strcmp(argv[1], "restore") == 0)
		return command_restore();

	if (argc == 2 && strcmp(argv[1], "reset") == 0)
		return command_reset();

	if ((argc == 2 || argc == 3) && strcmp(argv[1], "temperature") == 0)
		return command_temperature(argc, argv);

	/* Exit 0 while the screen takes a gamma ramp (nuubUI shows the rows). */
	if (argc == 2 && strcmp(argv[1], "temperature-supported") == 0)
		return state_int("supported") ? 0 : 1;

	if ((argc == 2 || argc == 3) && strcmp(argv[1], "night-light") == 0)
		return command_night_light(argc, argv);

	if (argc == 3 && strcmp(argv[1], "night-light-strength") == 0)
		return set_int_key("NIGHT_LIGHT_STRENGTH", argv[2], 10, 100);

	if (argc == 4 && strcmp(argv[1], "night-light-schedule") == 0)
		return command_night_light_schedule(argv[2], argv[3]);

	if ((argc == 2 || argc == 3) && strcmp(argv[1], "tv-signal") == 0)
		return command_tv_signal(argc, argv);

	usage(argv[0]);
	return 2;
}
