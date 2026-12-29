/*
 * old-kernel.c - what our C library lacks on the stock system's kernel (4.9).
 *
 * This busybox runs there; our glibc is built for nuubOS's own kernel and has
 * no way back from system calls that came later. Seen in QEMU, 2026-12-29:
 *
 * - clock_gettime64 (5.1): at every start malloc wants a random number; when
 *   the kernel has none ready yet, it mixes one from the clock and repeats
 *   until it looks random. With a clock that always failed it repeated
 *   forever: now and then the console stayed in the stock system.
 * - statx (4.11): cp, mv and rm could not read a file's data and gave up, so
 *   an update's new system was never tried.
 *
 * Linked as an object file: takes the place of libc.a's clock_gettime.o and
 * fstatat64.o. A new command in busybox.config is to be tried on that kernel
 * (tests/old-kernel.py lists the calls it may not make).
 */
#define _FILE_OFFSET_BITS 64
#define _TIME_BITS 64
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define CLOCK_GETTIME 263
#define FSTATAT64 327

/* No libc in here: the clock is read before the library is ready. */
static long call(long nr, long a, long b, long c, long d)
{
	register long r7 __asm__("r7") = nr;
	register long r0 __asm__("r0") = a;
	register long r1 __asm__("r1") = b;
	register long r2 __asm__("r2") = c;
	register long r3 __asm__("r3") = d;

	__asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r7) : "memory");
	return r0;
}

struct time32 { long sec, nsec; };

int __clock_gettime(clockid_t id, struct time32 *t);
int __clock_gettime(clockid_t id, struct time32 *t)
{
	return call(CLOCK_GETTIME, id, (long)t, 0, 0) ? -1 : 0;
}

int __clock_gettime64(clockid_t id, struct timespec *t);
int __clock_gettime64(clockid_t id, struct timespec *t)
{
	struct time32 now;

	if (__clock_gettime(id, &now))
		return -1;
	t->tv_sec = now.sec;
	t->tv_nsec = now.nsec;
	return 0;
}

/* The kernel's struct stat64 (arch/arm/include/uapi/asm/stat.h). */
struct old_stat {
	unsigned long long dev;
	unsigned char pad0[4];
	unsigned long ino32;
	unsigned int mode, nlink;
	unsigned long uid, gid;
	unsigned long long rdev;
	unsigned char pad3[4];
	long long size;
	unsigned long blksize;
	unsigned long long blocks;
	struct time32 atim, mtim, ctim;
	unsigned long long ino;
};
_Static_assert(sizeof(struct old_stat) == 104, "stat64 of the ARM kernel");

/* The same layout as the C library's own struct with 32-bit times. */
int __fstatat64(int fd, const char *file, struct old_stat *st, int flags);
int __fstatat64(int fd, const char *file, struct old_stat *st, int flags)
{
	long r = call(FSTATAT64, fd, (long)file, (long)st, flags);

	if (!r)
		return 0;
	errno = (int)-r;
	return -1;
}

int __fstatat64_time64(int fd, const char *file, struct stat *st, int flags);
int __fstatat64_time64(int fd, const char *file, struct stat *st, int flags)
{
	struct old_stat old;

	if (__fstatat64(fd, file, &old, flags))
		return -1;
	memset(st, 0, sizeof(*st));
	st->st_dev = old.dev;
	st->st_ino = old.ino;
	st->st_mode = old.mode;
	st->st_nlink = old.nlink;
	st->st_uid = old.uid;
	st->st_gid = old.gid;
	st->st_rdev = old.rdev;
	st->st_size = old.size;
	st->st_blksize = old.blksize;
	st->st_blocks = old.blocks;
	st->st_atim.tv_sec = old.atim.sec;
	st->st_atim.tv_nsec = old.atim.nsec;
	st->st_mtim.tv_sec = old.mtim.sec;
	st->st_mtim.tv_nsec = old.mtim.nsec;
	st->st_ctim.tv_sec = old.ctim.sec;
	st->st_ctim.tv_nsec = old.ctim.nsec;
	return 0;
}

__asm__(".weak clock_gettime\n.set clock_gettime, __clock_gettime\n"
	".weak fstatat64\n.set fstatat64, __fstatat64\n");
