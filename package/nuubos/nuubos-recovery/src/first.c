// SPDX-License-Identifier: GPL-3.0-only
/*
 * nuubos-first: the first thing init runs (/etc/inittab, post-build.sh). With
 * nuubUI straight on the display Home needs /proc, /sys, /run and STATE and
 * nothing else of the boot: when all is in order they are mounted here and
 * Home starts at once (/usr/lib/nuubos/home-first.sh); rcS then waits for it
 * before its scripts. Whatever is not in order (a STATE to check, an update or
 * a reset under way, the initial setup, safe mode, labwc) is left alone and
 * the boot goes its usual way: S03nuubos-state decides
 * (docs/dev/minimal-stack.md "Boot order").
 *
 * NUUBOS_ROOT: a folder in place of /, for the host test; nothing is mounted
 * and nothing started then.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <glob.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <linux/random.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

/* As nuubos-charge.c. */
#define AXP717_PWRON_STATUS 0x20
#define AXP717_PWRON_KEY 0x01
#define AXP717_PWRON_VBUS 0x04

static const char *root = "";

static const char *at(const char *path)
{
	static char full[4][512];
	static int n;

	n = (n + 1) % 4;
	snprintf(full[n], sizeof(full[n]), "%s%s", root, path);
	return full[n];
}

static int exists(const char *path)
{
	return access(at(path), F_OK) == 0;
}

/* The file's start as a string without the end of line; "" if there is none. */
static const char *read_text(const char *path, char *to, size_t size)
{
	int fd = open(at(path), O_RDONLY | O_CLOEXEC);
	ssize_t n = fd < 0 ? 0 : read(fd, to, size - 1);

	if (fd >= 0)
		close(fd);
	to[n > 0 ? n : 0] = 0;
	return to;
}

static int write_text(const char *path, const char *text)
{
	int fd = open(at(path), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	ssize_t want = (ssize_t)strlen(text), n;

	if (fd < 0)
		return -1;
	n = write(fd, text, (size_t)want);
	close(fd);
	return n == want ? 0 : -1;
}

/* The value of the first line NAME=value, "" if there is none. */
static void value(const char *text, const char *name, char *to, size_t size)
{
	size_t len = strlen(name);

	to[0] = 0;
	for (const char *l = text; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
		if (strncmp(l, name, len) || l[len] != '=')
			continue;
		snprintf(to, size, "%.*s", (int)strcspn(l + len + 1, "\n"), l + len + 1);
		return;
	}
}

/* An ext4 e2fsck -p would leave as it is: closed in order, no error, no
 * journal to replay, no file half deleted. */
static int clean_ext4(const char *path)
{
	uint8_t sb[1024];
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n = fd < 0 ? -1 : pread(fd, sb, sizeof(sb), 1024);
	uint16_t magic, state, mounts, most;
	uint32_t incompat, ro_compat, orphan, errors;

	if (fd >= 0)
		close(fd);
	if (n != (ssize_t)sizeof(sb))
		return 0;
	memcpy(&mounts, sb + 0x34, 2);
	memcpy(&most, sb + 0x36, 2);
	memcpy(&magic, sb + 0x38, 2);
	memcpy(&state, sb + 0x3a, 2);
	memcpy(&incompat, sb + 0x60, 4);
	memcpy(&ro_compat, sb + 0x64, 4);
	memcpy(&orphan, sb + 0xe8, 4);
	memcpy(&errors, sb + 0x194, 4);
	return magic == 0xef53 && state == 1 && !(incompat & 0x4) && !(ro_compat & 0x10000) &&
	       !orphan && !errors && ((int16_t)most <= 0 || mounts < most);
}

/* The running slot is p1 or p5 of the card, STATE its p3 (partitions.sh). */
static int state_device(char *to, size_t size)
{
	char line[2048];
	char *r, *p;

	read_text("/proc/cmdline", line, sizeof(line));
	r = strstr(line, "root=/dev/mmcblk");
	if (!r)
		return -1;
	r += strlen("root=");
	r[strcspn(r, " \n")] = 0;
	p = strrchr(r, 'p');
	if (!p || (strcmp(p, "p1") && strcmp(p, "p5")))
		return -1;
	*p = 0;
	return snprintf(to, size, "%sp3", r) < (int)size ? 0 : -1;
}

/* Nothing of STATE has to be handled before Home (S03nuubos-state does). */
static int in_order(void)
{
	char text[256];

	if (!exists("/state/ui-direct") || exists("/state/recovery/safe-mode") ||
	    exists("/state/recovery/pending-reset") || exists("/state/diagnostics/boots") ||
	    exists("/var/lib/nuubos-update/restoring"))
		return 0;
	/* An update being tried, or one that failed. */
	if (read_text("/state/update/trying", text, sizeof(text))[0])
		return 0;
	/* Two starts in a row that did not get to Home: labwc. */
	return atoi(read_text("/state/recovery/ui-direct-tries", text, sizeof(text))) < 2;
}

static int is_uuid(const char *s)
{
	if (strlen(s) != 36)
		return 0;
	for (int i = 0; i < 36; i++) {
		if (i == 8 || i == 13 || i == 18 || i == 23 ? s[i] != '-' : !strchr("0123456789abcdef", s[i]))
			return 0;
	}
	return 1;
}

/* Who is signed in, as init_users() of S03nuubos-state, which still runs and
 * checks everything; "" = to be chosen. -1: not for here. */
static int signed_in(char *user, size_t size)
{
	char text[8192], word[64], path[320], id[64];
	int users = 0, known = 0;
	struct dirent *e;
	DIR *d;

	user[0] = 0;
	read_text("/state/config/nuubos.conf", text, sizeof(text));
	value(text, "NUUBOS_CONFIG_VERSION", word, sizeof(word));
	if (strcmp(word, "6"))
		return -1;
	value(text, "SETUP_COMPLETE", word, sizeof(word));
	if (strcmp(word, "1"))
		return -1;
	value(text, "DEFAULT_USER", id, sizeof(id));
	value(text, "USER_LOGIN_MODE", word, sizeof(word));
	if (!is_uuid(id) || (strcmp(word, "AUTO") && strcmp(word, "DEFAULT") && strcmp(word, "SELECT")))
		return -1;
	d = opendir(at("/state/users"));
	if (!d)
		return -1;
	while ((e = readdir(d))) {
		if (!is_uuid(e->d_name))
			continue;
		snprintf(path, sizeof(path), "/state/users/%s/profile.conf", e->d_name);
		if (!exists(path)) {
			closedir(d);
			return -1;
		}
		users++;
		known |= !strcmp(e->d_name, id);
	}
	closedir(d);
	if (!known)
		return -1;
	if (users == 1 || !strcmp(word, "DEFAULT"))
		snprintf(user, size, "%s\n", id);
	return 0;
}

static int mounted(const char *what, const char *where, const char *type, unsigned long flags, const char *options)
{
	if (*root)
		return 1;
	return mount(what, where, type, flags, options) == 0 || errno == EBUSY;
}

/* The kernel has no random numbers of its own before ~1.5-3 s, and whoever asks
 * waits: Home does. The seed seedrng (S01) left for this boot is used now
 * and removed; S01 writes the next one. */
static void seed_random(void)
{
	static const char seed[] = "/var/lib/seedrng/seed.credit";
	union {
		struct rand_pool_info info;
		unsigned char bytes[sizeof(struct rand_pool_info) + 64];
	} pool;
	int fd = open(at(seed), O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return;
	n = read(fd, pool.bytes + offsetof(struct rand_pool_info, buf), 64);
	close(fd);
	if (n < 32 || unlink(at(seed)))
		return;
	pool.info.entropy_count = 256;
	pool.info.buf_size = (int)n;
	fd = open(at("/dev/urandom"), O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	(void)!ioctl(fd, RNDADDENTROPY, &pool);
	close(fd);
}

/* One request reads at most the device's window: piece by piece. */
static void read_range(int fd, off_t from, off_t length)
{
	for (off_t end = from + length; from < end; from += 1 << 20)
		posix_fadvise(fd, from, end - from < 1 << 20 ? end - from : 1 << 20, POSIX_FADV_WILLNEED);
}

/* What Home's start reads, in that order: the small files first, or they would
 * wait behind the last one. Of nuubUI's image only the parts its first picture
 * needs (nuubui-home.hot, written with the image: "offset length" lines), 3 of
 * 10 MB; without that list the whole of it. */
static void read_ahead(void)
{
	static const char *const files[] = {
		"/usr/lib/nuubos/home-first.sh", "/usr/bin/nuubos-splash", "/usr/lib/libdrm.so.2",
		"/etc/init.d/S05nuubos-ui-first", "/etc/init.d/S50nuubos-ui", "/usr/bin/nuubos-ui-launch",
		"/usr/bin/nuubos-ui-direct", "/usr/libexec/nuubos-ioprio", "/usr/bin/nuubos-ui-supervisor",
		/* nuubUI's libraries and what fontconfig reads (0.25 s one by one). */
		"/lib/libm.so.6", "/lib/libgcc_s.so.1", "/usr/lib/libwayland-server.so.0", "/usr/lib/libxkbcommon.so.0",
		"/usr/lib/libfontconfig.so.1", "/usr/lib/libfreetype.so.6", "/usr/lib/libexpat.so.1", "/usr/lib/libffi.so.8",
		"/usr/lib/libz.so.1", "/usr/lib/libbz2.so.1.0", "/usr/lib/libpng16.so.16", "/etc/fonts/fonts.conf",
		"/etc/fonts/conf.d/*", "/var/lib/fontconfig/*-12",
	};
	long long from, length;
	int fd, parts = 0;
	FILE *hot;

	for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
		glob_t g;

		if (glob(at(files[i]), 0, NULL, &g) == 0) {
			for (size_t k = 0; k < g.gl_pathc; k++) {
				fd = open(g.gl_pathv[k], O_RDONLY | O_CLOEXEC);
				if (fd < 0)
					continue;
				read_range(fd, 0, lseek(fd, 0, SEEK_END));
				close(fd);
			}
		}
		globfree(&g);
	}
	hot = fopen(at("/usr/lib/nuubos/nuubui-home.hot"), "re");
	fd = open(at("/usr/lib/nuubos/nuubui-home.sqfs"), O_RDONLY | O_CLOEXEC);
	if (fd >= 0) {
		while (hot && fscanf(hot, "%lld %lld", &from, &length) == 2) {
			read_range(fd, from, length);
			parts++;
		}
		if (!parts)
			read_range(fd, 0, lseek(fd, 0, SEEK_END));
		close(fd);
	}
	if (hot)
		fclose(hot);
}

/* Switched on by the charger? Then S08nuubos-charge may want the display:
 * nuubos-charge says. The power chip's register alone tells every other start. */
static int maybe_charger(void)
{
	char name[64], text[32], *dir;
	unsigned int bus, addr;
	int pwron = -1, fd;
	glob_t g;

	if (glob("/sys/bus/i2c/devices/*-00*/name", 0, NULL, &g))
		return 1;
	for (size_t i = 0; i < g.gl_pathc && pwron < 0; i++) {
		if (strncmp(read_text(g.gl_pathv[i], text, sizeof(text)), "axp717", 6))
			continue;
		dir = g.gl_pathv[i] + strlen("/sys/bus/i2c/devices/");
		if (sscanf(dir, "%u-%x", &bus, &addr) != 2)
			continue;
		snprintf(name, sizeof(name), "/dev/i2c-%u", bus);
		fd = open(name, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (ioctl(fd, I2C_SLAVE_FORCE, addr) == 0) {
			union i2c_smbus_data data;
			struct i2c_smbus_ioctl_data args = {
				.read_write = I2C_SMBUS_READ,
				.command = AXP717_PWRON_STATUS,
				.size = I2C_SMBUS_BYTE_DATA,
				.data = &data,
			};

			if (ioctl(fd, I2C_SMBUS, &args) == 0)
				pwron = data.byte;
		}
		close(fd);
	}
	globfree(&g);
	return pwron < 0 || ((pwron & AXP717_PWRON_VBUS) && !(pwron & AXP717_PWRON_KEY));
}

int main(void)
{
	static const char governor[] = "/sys/devices/system/cpu/cpufreq/policy0/scaling_governor";
	char device[64], user[64], text[64];
	const char *test = getenv("NUUBOS_ROOT");

	if (test)
		root = test;
	/* As /etc/fstab: mount -a finds them there. */
	if (!mounted("proc", "/proc", "proc", 0, NULL) || !mounted("sysfs", "/sys", "sysfs", 0, NULL) ||
	    state_device(device, sizeof(device)))
		return 1;
	if (!clean_ext4(*root ? at("/state.img") : device))
		return 1;
	if (!mounted("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0755"))
		return 1;
	if (!mounted(device, "/state", "ext4", MS_NOATIME, NULL))
		return 1;
	mkdir(at("/dev/shm"), 0755);
	if (!mounted("tmpfs", "/tmp", "tmpfs", 0, "mode=1777") || !mounted("tmpfs", "/dev/shm", "tmpfs", 0, "mode=1777"))
		return 1;
	/* From here on the rest of the boot finds STATE mounted, as it was. */
	mkdir(at("/run/nuubos"), 0755);
	write_text("/run/nuubos/state-fsck", "rc=0\nmode=clean\n");
	if (!in_order() || signed_in(user, sizeof(user)))
		return 1;
	if (read_text(governor, text, sizeof(text))[0] && !write_text("/run/nuubos/boot-governor", text))
		write_text(governor, "performance");
	seed_random();
	if (!*root) {
		if (fork() == 0) {
			read_ahead();
			_exit(0);
		}
		if (maybe_charger() && system("/usr/bin/nuubos-charge --check >/dev/null 2>&1"))
			return 1;
	}
	mkdir(at("/run/nuubos/user"), 0755);
	if (*user && write_text("/run/nuubos/user/active", user))
		return 1;
	write_text("/run/nuubos/home-first", "");
	if (*root)
		return 0;
	if (fork() == 0) {
		int null = open("/dev/null", O_RDWR);

		setsid();
		dup2(null, 0);
		dup2(null, 1);
		dup2(null, 2);
		setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1);
		execl("/bin/sh", "sh", "/usr/lib/nuubos/home-first.sh", (char *)NULL);
		_exit(1);
	}
	return 0;
}
