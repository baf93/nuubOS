/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Which functions of a program run, in the order of their first call: a
 * breakpoint on every function, removed at its first hit. The list becomes
 * the link order of nuubUI (tools/fntrace/order.py), so what the first
 * picture needs is one short piece of the file.
 *
 * usage: fntrace ADDRESSES OUT PROGRAM [ARGUMENTS]
 *   ADDRESSES: hexadecimal addresses in the file, one per line (order.py)
 *   OUT: "seconds-of-uptime address" per function
 * aarch64 only. The traced program keeps running normally afterwards.
 */
#define _GNU_SOURCE
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BRK 0xd4200000u

static uint64_t *addr;
static uint32_t *orig;
static size_t count;

static int find(uint64_t a)
{
	size_t lo = 0, hi = count;

	while (lo < hi) {
		size_t mid = (lo + hi) / 2;

		if (addr[mid] < a)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < count && addr[lo] == a ? (int)lo : -1;
}

static int mem_open(pid_t pid)
{
	char path[64];

	snprintf(path, sizeof(path), "/proc/%d/mem", pid);
	return open(path, O_RDWR | O_CLOEXEC);
}

static uint64_t load_base(pid_t pid, const char *program)
{
	char path[64], line[512], real[512];
	uint64_t base = 0;
	FILE *f;

	if (!realpath(program, real))
		return 0;
	snprintf(path, sizeof(path), "/proc/%d/maps", pid);
	f = fopen(path, "r");
	while (f && fgets(line, sizeof(line), f)) {
		if (strstr(line, real)) {
			base = strtoull(line, NULL, 16);
			break;
		}
	}
	if (f)
		fclose(f);
	return base;
}

static double uptime(void)
{
	struct timespec t;

	clock_gettime(CLOCK_BOOTTIME, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
	size_t room = 1 << 18, i;
	uint64_t a, base;
	pid_t child, pid;
	int st, mem;
	FILE *f, *out;

	if (argc < 4)
		return 2;
	addr = malloc(room * sizeof(*addr));
	f = fopen(argv[1], "r");
	out = fopen(argv[2], "w");
	if (!addr || !f || !out)
		return 1;
	while (count < room && fscanf(f, "%lx", &a) == 1)
		addr[count++] = a;
	fclose(f);
	orig = calloc(count, sizeof(*orig));

	child = fork();
	if (!child) {
		ptrace(PTRACE_TRACEME, 0, 0, 0);
		execv(argv[3], argv + 3);
		_exit(127);
	}
	waitpid(child, &st, 0);
	if (!WIFSTOPPED(st))
		return 1;
	ptrace(PTRACE_SETOPTIONS, child, 0,
	       PTRACE_O_TRACECLONE | PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK |
	       PTRACE_O_TRACEEXEC | PTRACE_O_EXITKILL);
	base = load_base(child, argv[3]);
	mem = mem_open(child);
	if (!base || mem < 0)
		return 1;
	for (i = 0; i < count; i++) {
		uint32_t brk = BRK;

		if (pread(mem, &orig[i], 4, base + addr[i]) != 4 ||
		    pwrite(mem, &brk, 4, base + addr[i]) != 4) {
			fprintf(stderr, "fntrace: %lx: %s\n", addr[i], strerror(errno));
			return 1;
		}
	}
	ptrace(PTRACE_CONT, child, 0, 0);

	while ((pid = waitpid(-1, &st, __WALL)) > 0) {
		int sig;

		if (WIFEXITED(st) || WIFSIGNALED(st)) {
			if (pid == child)
				break;
			continue;
		}
		sig = WSTOPSIG(st);
		if (sig == SIGTRAP && (st >> 16) == PTRACE_EVENT_EXEC && pid != child) {
			ptrace(PTRACE_DETACH, pid, 0, 0);
			continue;
		}
		if (sig == SIGTRAP && !(st >> 16)) {
			struct user_regs_struct r;
			struct iovec v = { &r, sizeof(r) };
			int n = -1;

			if (!ptrace(PTRACE_GETREGSET, pid, (void *)NT_PRSTATUS, &v))
				n = find(r.pc - base);
			if (n >= 0) {
				uint32_t now = 0;
				/* A forked child has its own copy. */
				int m = mem_open(pid);

				if (m >= 0 && pread(m, &now, 4, r.pc) == 4 && now == BRK) {
					(void)!pwrite(m, &orig[n], 4, r.pc);
					fprintf(out, "%.4f %lx\n", uptime(), addr[n]);
					fflush(out);
				}
				if (m >= 0)
					close(m);
				sig = 0;
			}
		} else if (sig == SIGTRAP || sig == SIGSTOP) {
			/* An event, or a new thread's first stop. */
			sig = 0;
		}
		ptrace(PTRACE_CONT, pid, 0, (void *)(long)sig);
	}
	return 0;
}
