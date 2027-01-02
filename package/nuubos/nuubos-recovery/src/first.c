// SPDX-License-Identifier: GPL-3.0-only
/*
 * nuubos-first: the kernel starts it in init's place (extlinux.conf, init=),
 * and it becomes init when its work is done. With nuubUI straight on the
 * display Home needs /proc, /sys, /run and STATE and nothing else of the boot:
 * when all is in order they are mounted here and Home starts at once, before
 * init and the first shell are read from the card. home-first.sh follows with
 * the scripts that look after Home, and rcS waits for it before its own.
 * Whatever is not in order (a STATE to check, an update or a reset under way,
 * the initial setup, safe mode, labwc) is left alone and the boot goes its
 * usual way: S03nuubos-state decides (docs/dev/minimal-stack.md "Boot order").
 *
 *   nuubos-first          as init, or the first line of /etc/inittab (nothing
 *                         is left to do then, unless init= is missing)
 *   nuubos-first attach   for nuubos-ui-supervisor, in the place of a nuubUI
 *                         it would start: the one started here. Passes signals
 *                         on and ends as it ends.
 *
 * NUUBOS_ROOT: a folder in place of /, for the host test; nothing is mounted
 * then, and only its own usr/bin/nuubui-home started.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <glob.h>
#include <signal.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <linux/random.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* As nuubos-charge.c. */
#define AXP717_PWRON_STATUS 0x20
#define AXP717_PWRON_KEY 0x01
#define AXP717_PWRON_VBUS 0x04

#define SELF "/usr/sbin/nuubos-first"
#define EARLY_PID "/run/nuubos/ui-early.pid"
#define EARLY_CODE "/run/nuubos/ui-early.code"
#define IMAGE "/usr/lib/nuubos/nuubui-home.erofs"
#define PLAIN "/usr/bin/nuubui-home"
#define IMAGE_FOLDER "/run/nuubos/ui-image"
#define IMAGE_LIBRARIES IMAGE_FOLDER "/lib"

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

/* The running slot is p1 (p2 on some platforms) or p5 of the card, STATE its p3
 * (partitions.sh). */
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
	if (!p || (strcmp(p, "p1") && strcmp(p, "p2") && strcmp(p, "p5")))
		return -1;
	*p = 0;
	return snprintf(to, size, "%sp3", r) < (int)size ? 0 : -1;
}

/* Nothing of STATE has to be handled before Home (S03nuubos-state does). */
static int in_order(void)
{
	char text[256];

	if (exists("/state/ui-labwc") || exists("/state/recovery/safe-mode") ||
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

/* One request reads at most the file system's window: piece by piece. */
#define WINDOW (1 << 20)

static void read_range(int fd, off_t from, off_t length)
{
	for (off_t end = from + length; from < end; from += WINDOW)
		posix_fadvise(fd, from, end - from < WINDOW ? end - from : WINDOW, POSIX_FADV_WILLNEED);
}

/* This program, whole: a page of it that is not there yet would wait behind all
 * that is being read ahead (0.14 s for one). */
static void load_self(void)
{
	extern char __executable_start[], end[];
	uintptr_t from = (uintptr_t)__executable_start & ~(uintptr_t)4095;
	int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		posix_fadvise(fd, 0, 0, POSIX_FADV_WILLNEED);
		close(fd);
	}
	madvise((void *)from, ((uintptr_t)end - from + 4095) & ~(uintptr_t)4095, MADV_POPULATE_READ);
}

/* Until that part is there. */
static void wait_range(int fd, off_t from, off_t length)
{
	static char page[1 << 16];
	ssize_t n;

	for (off_t end = from + length; from < end; from += n) {
		n = pread(fd, page, sizeof(page), from);
		if (n <= 0)
			return;
	}
}

static void read_files(const char *const files[])
{
	for (; *files; files++) {
		glob_t g;

		if (glob(at(*files), 0, NULL, &g) == 0) {
			for (size_t k = 0; k < g.gl_pathc; k++) {
				int fd = open(g.gl_pathv[k], O_RDONLY | O_CLOEXEC);

				if (fd < 0)
					continue;
				read_range(fd, 0, lseek(fd, 0, SEEK_END));
				close(fd);
			}
		}
		globfree(&g);
	}
}

/* The image's files, the program first. A block of it holds ~200 KB of the
 * program: with the usual window of 128 KB most were read twice. A file keeps the
 * window it was opened with, so only these have the large one, not nuubUI's own. */
static int image_file[32], image_files;
static char image_name[32][64];

static void open_image(void)
{
	static const char *const files[] = { IMAGE_FOLDER "/nuubui-home", IMAGE_LIBRARIES "/*", IMAGE_FOLDER "/fonts.conf" };
	glob_t bdi, g;

	if (glob("/sys/class/bdi/erofs-*/read_ahead_kb", 0, NULL, &bdi) == 0)
		write_text(bdi.gl_pathv[0], "1024");
	for (size_t i = 0; i < sizeof(files) / sizeof(*files); i++) {
		if (glob(files[i], 0, NULL, &g) == 0) {
			for (size_t k = 0; k < g.gl_pathc && image_files < 32; k++) {
				int fd = open(g.gl_pathv[k], O_RDONLY | O_CLOEXEC);

				if (fd < 0)
					continue;
				snprintf(image_name[image_files], sizeof(image_name[0]), "%s",
					 g.gl_pathv[k] + strlen(IMAGE_FOLDER "/"));
				image_file[image_files++] = fd;
			}
		}
		globfree(&g);
	}
	if (bdi.gl_pathc)
		write_text(bdi.gl_pathv[0], "128");
	globfree(&bdi);
}

/* What Home's start reads, in the order it needs it; back when it is there, so
 * that the rest of the boot does not read from the card before. Of the program
 * in the image only the parts its first picture needs (nuubui-home.hot, written
 * with the image: "offset length file" lines); without that list all of it. EROFS
 * unpacks them on all cores as they arrive. */
static void read_ahead(const char *binary)
{
	static const char *const first_files[] = {
		"/lib/ld-linux-*.so.*", "/usr/bin/nuubos-splash",
		/* For fontconfig; its settings are in the image. */
		"/var/lib/fontconfig/*-12", "/usr/share/fonts/cantarell/Cantarell-[BR]*[dr].otf", NULL,
	};
	long long from = 0, length = 0;
	char name[64];
	int fd = -1, k;
	FILE *hot = image_files ? fopen(at("/usr/lib/nuubos/nuubui-home.hot"), "re") : NULL;

	/* Small, and waited for early: they would come after 4 MB of the program. */
	read_files(first_files);
	while (hot && fscanf(hot, "%lld %lld %63s", &from, &length, name) == 3) {
		for (k = 0; k < image_files && strcmp(image_name[k], name); k++)
			;
		if (k == image_files)
			continue;
		fd = image_file[k];
		read_range(fd, from, length);
	}
	if (hot)
		fclose(hot);
	if (fd < 0) {
		fd = open(at(binary), O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			return;
		from = 0, length = lseek(fd, 0, SEEK_END), read_range(fd, from, length);
	}
	wait_range(fd, from, length);
}

/* What the scripts after it read. */
static void read_scripts(void)
{
	static const char *const files[] = {
		"/usr/lib/nuubos/home-first.sh", "/bin/busybox",
		"/etc/init.d/S05nuubos-ui-first", "/etc/init.d/S50nuubos-ui", "/usr/bin/nuubos-ui-launch",
		"/usr/bin/nuubos-ui-direct", "/usr/libexec/nuubos-ioprio", "/usr/bin/nuubos-ui-supervisor", NULL,
	};

	read_files(files);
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

static void no_input(void)
{
	int null = open("/dev/null", O_RDWR);

	if (null < 0)
		return;
	dup2(null, 0);
	dup2(null, 1);
	dup2(null, 2);
	if (null > 2)
		close(null);
}

static pid_t start(const char *const argv[])
{
	pid_t pid = fork();

	if (pid)
		return pid;
	setsid();
	no_input();
	execv(argv[0], (char *const *)argv);
	_exit(1);
}

/* nuubos-ui-direct binary: the compressed program, mounted where that looks for
 * it, unless the plain one is newer or this does not work. */
static const char *program(void)
{
	struct stat image, plain;

	if (*root || stat(IMAGE, &image) || !image.st_size)
		return PLAIN;
	if (!stat(PLAIN, &plain) && (plain.st_mtim.tv_sec > image.st_mtim.tv_sec ||
				     (plain.st_mtim.tv_sec == image.st_mtim.tv_sec &&
				      plain.st_mtim.tv_nsec > image.st_mtim.tv_nsec)))
		return PLAIN;
	mkdir(IMAGE_FOLDER, 0755);
	/* The file itself, without a loop device; past the page cache, or its
	 * requests would be served one after the other. */
	if (mount(IMAGE, IMAGE_FOLDER, "erofs", MS_RDONLY, "directio"))
		return PLAIN;
	if (access(IMAGE_FOLDER "/nuubui-home", X_OK))
		return PLAIN;
	open_image();
	return IMAGE_FOLDER "/nuubui-home";
}

static int only_charging(void)
{
	if (*root)
		return getenv("NUUBOS_TEST_CHARGING") != NULL;
	return maybe_charger() && system("/usr/bin/nuubos-charge --check >/dev/null 2>&1") != 0;
}

/* What nuubos-ui-direct run does before nuubUI. */
static int prepare_home(void)
{
	static const char tries[] = "/state/recovery/ui-direct-tries";
	char text[32];

	snprintf(text, sizeof(text), "%d\n", atoi(read_text(tries, text, sizeof(text))) + 1);
	mkdir(at("/state/recovery"), 0755);
	if (write_text(tries, text))
		return -1;
	if (!*root && fork() == 0) {
		/* On the card early: a console that hangs is seen at the next boot. */
		int fd = open(tries, O_RDONLY | O_CLOEXEC);

		fdatasync(fd);
		_exit(0);
	}
	mkdir(at("/state/cache"), 0755);
	mkdir(at("/state/cache/ui-warm"), 0755);
	mkdir(at("/run/nuubos/wayland-runtime"), 0700);
	mkfifo(at("/run/nuubos/ui-control"), 0600);
	return 0;
}

/* nuubUI itself. Its parent stays: it alone learns how nuubUI ends, and leaves
 * that for `attach`. */
static int start_home(const char *binary)
{
	char text[32], file[600], warm[600], wayland[600];
	int ready[2], status = 0;
	pid_t keeper, home;

	if (pipe2(ready, O_CLOEXEC))
		return -1;
	keeper = fork();
	if (keeper) {
		/* Until the pid is written down: the supervisor looks for it. */
		close(ready[1]);
		status = keeper > 0 && read(ready[0], text, 1) == 1 ? 0 : -1;
		close(ready[0]);
		return status;
	}
	setsid();
	no_input();
	snprintf(warm, sizeof(warm), "%s/state/cache/ui-warm", root);
	snprintf(wayland, sizeof(wayland), "%s/run/nuubos/wayland-runtime", root);
	snprintf(file, sizeof(file), "%s%s", root, binary);
	home = fork();
	if (home == 0) {
		int packed = strcmp(binary, PLAIN) != 0;

		int log = open(at("/run/nuubos/ui-direct.log"), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);

		if (log >= 0) {
			dup2(log, 1);
			dup2(log, 2);
		}
		setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1);
		setenv("HOME", "/root", 1);
		setenv("USER", "root", 1);
		setenv("SHELL", "/bin/sh", 1);
		setenv("NUUBOS_UI_BIN", file, 1);
		setenv("NUUBOS_COMPOSITOR", "none", 1);
		setenv("NUUBOS_UI_OUTPUT", "kms", 1);
		setenv("NUUBOS_UI_WARM", warm, 1);
		setenv("XDG_RUNTIME_DIR", wayland, 1);
		/* nuubUI forgets them once they are used (main.rs). */
		if (packed) {
			setenv("LD_LIBRARY_PATH", IMAGE_LIBRARIES, 1);
			setenv("FONTCONFIG_FILE", IMAGE_FOLDER "/fonts.conf", 1);
		}
		/* For whoever measures the start: the marks go to ui-direct.log. */
		if (exists("/state/ui-trace"))
			setenv("NUUBOS_UI_TRACE", "1", 1);
		execl(file, file, (char *)NULL);
		_exit(127);
	}
	if (home < 0)
		_exit(1);
	snprintf(text, sizeof(text), "%d\n", (int)home);
	if (write_text(EARLY_PID, text) == 0)
		(void)!write(ready[1], "1", 1);
	close(ready[1]);
	while (waitpid(home, &status, 0) < 0 && errno == EINTR)
		;
	snprintf(text, sizeof(text), "%d\n", WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status));
	write_text(EARLY_CODE ".new", text);
	rename(at(EARLY_CODE ".new"), at(EARLY_CODE));
	_exit(0);
}

static volatile sig_atomic_t attached;

static void pass_on(int sig)
{
	if (attached > 0)
		kill((pid_t)attached, sig);
}

/* Takes the place of nuubUI for the supervisor, once: the next start is its own. */
static int attach(void)
{
	const struct timespec tick = { .tv_nsec = 100 * 1000 * 1000 };
	struct sigaction act = { .sa_handler = pass_on };
	char text[32];

	attached = atoi(read_text(EARLY_PID, text, sizeof(text)));
	sigaction(SIGTERM, &act, NULL);
	sigaction(SIGINT, &act, NULL);
	unlink(at(EARLY_PID));
	/* Asleep for as long as Home runs, days maybe: its pidfd says when it
	 * ends. (It looked every 100 ms, ten wakeups a second for nothing.) */
	if (attached > 0) {
		struct pollfd end = { .fd = (int)syscall(SYS_pidfd_open, (pid_t)attached, 0), .events = POLLIN };

		if (end.fd >= 0) {
			while (poll(&end, 1, -1) < 0 && errno == EINTR)
				;
			close(end.fd);
		}
	}
	/* The code is written after the end; nobody left to write it: a crash. */
	for (int gone = 0; !exists(EARLY_CODE); nanosleep(&tick, NULL)) {
		if (attached > 0 && kill((pid_t)attached, 0) == 0)
			continue;
		attached = 0;
		if (++gone > 20)
			return 1;
	}
	return atoi(read_text(EARLY_CODE, text, sizeof(text)));
}

/* The user's brightness: until S08nuubos-displayd it was the kernel's own, far
 * too bright in a dark room (2026-12-26). Never below
 * 2 % here: the CubeXX's panel stays dark if it starts lower (displayctl.c
 * RESTORE_KICK); displayctl restore sets the last bit. */
static void brightness(void)
{
	char text[4096], set[16], full[32];
	long percent = 60, max;
	glob_t g;

	value(read_text("/state/config/nuubos.conf", text, sizeof(text)), "DISPLAY_BRIGHTNESS", set, sizeof(set));
	if (*set)
		percent = atol(set);
	percent = percent < 2 ? 2 : percent > 100 ? 100 : percent;
	if (glob(at("/sys/class/backlight/*"), 0, NULL, &g))
		return;
	for (size_t i = 0; i < g.gl_pathc; i++) {
		const char *folder = g.gl_pathv[i] + strlen(root);
		char file[256];

		snprintf(file, sizeof(file), "%s/max_brightness", folder);
		max = atol(read_text(file, full, sizeof(full)));
		if (max <= 1)
			continue; /* on or off only */
		snprintf(file, sizeof(file), "%s/brightness", folder);
		snprintf(full, sizeof(full), "%ld\n", (percent * max + 50) / 100);
		write_text(file, full);
	}
	globfree(&g);
}

#define SHOWN "/run/nuubos/splash-shown"	/* nuubos-splash: its picture is on the panel */

/* The kernel leaves the light off (default-brightness-level 0): a panel that
 * was without power shows green until its first pictures (CubeXX, user
 * 2026-12-28). It comes on with the logo, or after LIGHT_MS whatever happened
 * to that. S08nuubos-displayd restores it anyway. */
#define LIGHT_MS 1500
static int lit;
static void light(void)
{
	const char *test = getenv("NUUBOS_LIGHT_MS");
	int left = test ? atoi(test) : *root ? 0 : LIGHT_MS;

	if (lit++ || (!*root && fork()))
		return;
	for (; left > 0 && !exists(SHOWN); left -= 4)
		usleep(4000);
	brightness();
	if (!*root)
		_exit(0);
}

static int first(void)
{
	static const char governor[] = "/sys/devices/system/cpu/cpufreq/policy0/scaling_governor";
	char device[64], user[64], text[64];
	const char *binary;
	int prepared;
	pid_t reader = -1;

	/* As /etc/fstab: mount -a finds them there. */
	if (!mounted("proc", "/proc", "proc", 0, NULL) || !mounted("sysfs", "/sys", "sysfs", 0, NULL) ||
	    state_device(device, sizeof(device)))
		return 1;
	if (!clean_ext4(*root ? at("/state.img") : device))
		return 1;
	if (!mounted("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0755"))
		return 1;
	if (!mounted(device, "/state", "ext4", MS_NOATIME, "inode_readahead_blks=1"))
		return 1;
	mkdir(at("/dev/shm"), 0755);
	if (!mounted("tmpfs", "/tmp", "tmpfs", 0, "mode=1777") || !mounted("tmpfs", "/dev/shm", "tmpfs", 0, "mode=1777"))
		return 1;
	/* From here on the rest of the boot finds STATE mounted, as it was. */
	mkdir(at("/run/nuubos"), 0755);
	light();
	write_text("/run/nuubos/state-fsck", "rc=0\nmode=clean\n");
	if (!in_order() || signed_in(user, sizeof(user)))
		return 1;
	if (read_text(governor, text, sizeof(text))[0] && !write_text("/run/nuubos/boot-governor", text))
		write_text(governor, "performance");
	seed_random();
	binary = program();
	/* Before the start is counted: charging is not a start that failed. Two
	 * of them left the console on labwc, the slow start, for good (1.1.0-rc.3,
	 * user 2027-01-02). */
	if (only_charging())
		return 1;
	prepared = prepare_home() == 0;
	mkdir(at("/run/nuubos/user"), 0755);
	if (*user && write_text("/run/nuubos/user/active", user))
		return 1;
	write_text("/run/nuubos/booting", "");
	/* Not started: home-first.sh does it, the usual way. */
	if (prepared && (!*root || exists(PLAIN)))
		start_home(binary);
	if (!*root) {
		/* Lights the display (0.3 s) while Home loads, with Home's libraries. */
		if (strcmp(binary, PLAIN))
			setenv("LD_LIBRARY_PATH", IMAGE_LIBRARIES, 1);
		start((const char *const[]){ "/usr/bin/nuubos-splash", "--kms", "boot", NULL });
		unsetenv("LD_LIBRARY_PATH");
		/* Last: what the two look up themselves would wait behind it. */
		reader = fork();
		if (reader == 0) {
			read_ahead(binary);
			_exit(0);
		}
	}
	write_text("/run/nuubos/home-first", "");
	if (reader > 0)
		waitpid(reader, NULL, 0);
	if (!*root) {
		read_scripts();
		start((const char *const[]){ "/bin/sh", "/usr/lib/nuubos/home-first.sh", NULL });
	}
	return 0;
}

/* The kernel started this program as init? Then its line in /etc/inittab, there
 * for a boot loader file without init=, comes second. */
static int was_init(void)
{
	char line[2048];

	mounted("proc", "/proc", "proc", 0, NULL);
	return strstr(read_text("/proc/cmdline", line, sizeof(line)), "init=" SELF) != NULL;
}

int main(int argc, char **argv)
{
	const char *test = getenv("NUUBOS_ROOT");
	pid_t pid;

	if (test)
		root = test;
	if (argc > 1 && !strcmp(argv[1], "attach"))
		return attach();
	if (getpid() != 1)
		return !*root && was_init() ? 0 : first();
	/* No 2 MB pages for what starts from here: a service that needs 300 KB
	 * was given 2 MB per heap, 70 MB in all (2026-12-25). Games, ports,
	 * video and streams turn them on again for themselves: they are faster
	 * with them. */
	prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
	/* A child does the work: whatever happens to it, init starts. */
	pid = fork();
	if (pid == 0) {
		load_self();
		setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1);
		int code = first();

		light(); /* it gave up before that: the usual way draws the logo */
		_exit(code);
	}
	while (pid > 0 && waitpid(pid, NULL, 0) != pid)
		;
	argv[0] = "/sbin/init";
	execv(argv[0], argv);
	return 1;
}
