/*
 * Finds the console's hardware by what it is, never by the name one SoC gives
 * it (docs/dev/platform.md "Platform and product"). Header only; numbers that
 * cannot be found (CPU steps, limits) are in /usr/lib/nuubos/platform.conf.
 */
#ifndef NUUBOS_PLATFORM_H
#define NUUBOS_PLATFORM_H

#include <glob.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifndef NUUBOS_SYS	/* host tests have their own */
#define NUUBOS_SYS "/sys"
#endif
#define NUUBOS_PLATFORM_CONF "/usr/lib/nuubos/platform.conf"

/* First line of DIR/NAME; "" when it cannot be read. */
static inline const char *nuubos_sys_line(const char *dir, const char *name, char *out, int size)
{
	char path[384];
	FILE *f;

	out[0] = '\0';
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if ((f = fopen(path, "re"))) {
		if (!fgets(out, size, f))
			out[0] = '\0';
		fclose(f);
		out[strcspn(out, "\r\n")] = '\0';
	}
	return out;
}

/* Folder of the console's own battery (not a controller's), false: none. */
static inline bool nuubos_battery(char *out, size_t size)
{
	glob_t g;
	bool found = false;

	out[0] = '\0';
	if (glob(NUUBOS_SYS "/class/power_supply/*", 0, NULL, &g))
		return false;
	for (size_t i = 0; i < g.gl_pathc && !found; i++) {
		char v[32];

		if (strcmp(nuubos_sys_line(g.gl_pathv[i], "type", v, sizeof(v)), "Battery") ||
		    !strcmp(nuubos_sys_line(g.gl_pathv[i], "scope", v, sizeof(v)), "Device"))
			continue;
		found = (size_t)snprintf(out, size, "%s", g.gl_pathv[i]) < size;
	}
	globfree(&g);
	return found;
}

/* Path of NAME of the HDMI connector: the one with a TV, else the first. The
 * result is good until the next call; without HDMI it names no file. */
static inline const char *nuubos_hdmi(const char *name)
{
	static char path[384];
	glob_t g;

	snprintf(path, sizeof(path), NUUBOS_SYS "/class/drm/no-hdmi/%s", name);
	if (glob(NUUBOS_SYS "/class/drm/card*-HDMI-A-*", 0, NULL, &g))
		return path;
	for (size_t i = 0; i < g.gl_pathc; i++) {
		char v[32];
		bool tv = !strcmp(nuubos_sys_line(g.gl_pathv[i], "status", v, sizeof(v)), "connected");

		if (i == 0 || tv)
			snprintf(path, sizeof(path), "%s/%s", g.gl_pathv[i], name);
		if (tv)
			break;
	}
	globfree(&g);
	return path;
}

/* Path of NAME of the GPU's clock (devfreq). */
static inline const char *nuubos_gpu_clock(const char *name)
{
	static char path[384];
	glob_t g;

	snprintf(path, sizeof(path), NUUBOS_SYS "/class/devfreq/no-gpu/%s", name);
	if (glob(NUUBOS_SYS "/class/devfreq/*.gpu", 0, NULL, &g))
		return path;
	snprintf(path, sizeof(path), "%s/%s", g.gl_pathv[0], name);
	globfree(&g);
	return path;
}

/* With <xf86drmMode.h> included before this file: the card with the display
 * (the GPU may be another one), opened; -1 when there is none yet. */
#ifdef _XF86DRMMODE_H_
#include <fcntl.h>
#include <unistd.h>
static inline int nuubos_display_open(void)
{
	for (int i = 0; i < 8; i++) {
		char path[32];
		drmModeRes *res;
		int fd, connectors;

		snprintf(path, sizeof(path), "/dev/dri/card%d", i);
		if ((fd = open(path, O_RDWR | O_CLOEXEC)) < 0)
			continue;
		res = drmModeGetResources(fd);
		connectors = res ? res->count_connectors : 0;
		if (res)
			drmModeFreeResources(res);
		if (connectors > 0)
			return fd;
		close(fd);
	}
	return -1;
}
#endif

#endif
