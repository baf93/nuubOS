/*
 * nuubos-errlog: the kernel's errors kept on STATE through a freeze or a
 * reset, always on (user request 2026-12-22: "segfaults and errors missing
 * from the logs is not ok"; RAM and so dmesg are lost at every reset, no
 * pstore: docs/dev/platform.md "No persistent kernel log").
 *
 * Reads /dev/kmsg (blocked in read() while the kernel is quiet: no CPU, no
 * writes) and appends to /state/diagnostics/errors.log only what points at
 * a fault: kernel errors and warnings (not the boot's probe warnings nor
 * printk rate-limit notes), user space crashes (debug.exception-trace,
 * which it turns on), OOM kills, GPU faults and timeouts, lockups and hung
 * tasks. Each error comes with the kernel lines just before it. Every
 * burst is fsync'ed half a second after its last line, so a freeze loses
 * at most that half second. A start that logs nothing writes nothing.
 * Bounded: 200 lines a minute, the file halves past 512 KiB.
 *
 *   nuubos-errlog [LOG [KMSG]]   (KMSG: a file of /dev/kmsg records, tests)
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_LOG "/state/diagnostics/errors.log"
#define CONTEXT 24
#define LINE_MAX_LEN 512
#define WINDOW_S 60
#define WINDOW_LINES 200
#define MAX_SIZE (512 * 1024)
#define BOOT_QUIET_US (15ULL * 1000000ULL)

static const char *log_path = DEFAULT_LOG;
static int out = -1;
static volatile sig_atomic_t stop;

/* Lines of any level just before an error, in order. */
static struct {
	unsigned long long seq;
	char text[LINE_MAX_LEN];
} ring[CONTEXT];
static int ring_next;
static unsigned long long written_seq;
static bool header_done;
static time_t window_start;
static int window_lines;
static int suppressed;

/* Info-level kernel lines that still mean a fault. */
static const char *const patterns[] = {
	"unhandled",		/* user space fault (exception-trace) */
	"segfault",
	"Unable to handle",
	"Internal error",
	"Out of memory",
	"oom-kill",
	"Killed process",
	"lockup",
	"blocked for more than",
	"hung_task",
	"job timeout",
	"gpu sched timeout",
	"MMU fault",
	"Unhandled Page fault",
	"GPU Fault",
	"Bad page",
	"BUG",
	"Call trace",
	NULL,
};

static bool is_error(int prio, unsigned long long ts_us, const char *msg)
{
	if (strstr(msg, "callbacks suppressed"))
		return false;
	for (int i = 0; patterns[i]; i++)
		if (strstr(msg, patterns[i]))
			return true;
	if (prio <= 3)
		return true;
	/* The boot's probe warnings repeat at every start and mean nothing. */
	return prio == 4 && ts_us >= BOOT_QUIET_US;
}

static void wall_time(unsigned long long ts_us, char *buf, size_t size)
{
	struct timespec mono, real;
	time_t t;
	struct tm tm;

	clock_gettime(CLOCK_MONOTONIC, &mono);
	clock_gettime(CLOCK_REALTIME, &real);
	t = real.tv_sec - (mono.tv_sec - (time_t)(ts_us / 1000000ULL));
	localtime_r(&t, &tm);
	strftime(buf, size, "%Y-%m-%d %H:%M:%S", &tm);
}

static void put(const char *s)
{
	size_t n = strlen(s);

	while (n > 0) {
		ssize_t w = write(out, s, n);

		if (w < 0) {
			if (errno == EINTR)
				continue;
			return;
		}
		s += w;
		n -= (size_t)w;
	}
}

static bool open_log(void)
{
	struct stat st;

	if (out >= 0)
		return true;
	/* Halve a file past the cap: keep its newer part. */
	if (stat(log_path, &st) == 0 && st.st_size > MAX_SIZE) {
		char tmp[256];
		FILE *in = fopen(log_path, "r");
		FILE *o;

		snprintf(tmp, sizeof(tmp), "%s.tmp", log_path);
		o = fopen(tmp, "w");
		if (in && o && fseek(in, st.st_size - MAX_SIZE / 2, SEEK_SET) == 0) {
			int c;

			while ((c = fgetc(in)) != EOF && c != '\n')
				;
			while ((c = fgetc(in)) != EOF)
				fputc(c, o);
			if (fflush(o) == 0 && fsync(fileno(o)) == 0)
				rename(tmp, log_path);
		}
		if (in)
			fclose(in);
		if (o)
			fclose(o);
		unlink(tmp);
	}
	out = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	return out >= 0;
}

static void header(void)
{
	char line[LINE_MAX_LEN], when[32], ver[128] = "", build[128] = "", l[128];
	FILE *f = fopen("/etc/os-release", "r");

	if (header_done)
		return;
	header_done = true;
	while (f && fgets(l, sizeof(l), f)) {
		l[strcspn(l, "\n")] = '\0';
		if (!strncmp(l, "VERSION_ID=", 11))
			snprintf(ver, sizeof(ver), "%s", l + 11);
		else if (!strncmp(l, "BUILD_ID=", 9))
			snprintf(build, sizeof(build), "%s", l + 9);
	}
	if (f)
		fclose(f);
	wall_time(0, when, sizeof(when));
	snprintf(line, sizeof(line), "=== start %s %s %s\n", when, ver, build);
	put(line);
}

/* The context lines not written yet, then the error itself. */
static void log_error(unsigned long long seq)
{
	time_t now = time(NULL);

	if (now - window_start >= WINDOW_S) {
		window_start = now;
		window_lines = 0;
	}
	if (!open_log())
		return;
	header();
	if (suppressed && window_lines == 0) {
		char note[64];

		snprintf(note, sizeof(note), "... %d lines not kept (rate limit)\n", suppressed);
		put(note);
		suppressed = 0;
	}
	for (int i = 0; i < CONTEXT; i++) {
		int k = (ring_next + i) % CONTEXT;

		if (!ring[k].seq || ring[k].seq <= written_seq)
			continue;
		if (window_lines >= WINDOW_LINES) {
			suppressed++;
		} else {
			put(ring[k].seq == seq ? "! " : "  ");
			put(ring[k].text);
			window_lines++;
		}
		written_seq = ring[k].seq;
	}
}

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

int main(int argc, char **argv)
{
	char rec[65536];
	bool dirty = false, from_file = argc > 2;
	int fd, et;

	if (argc > 1)
		log_path = argv[1];
	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);
	/* User space faults reach the kernel log (arm64 prints PC/LR). */
	et = from_file ? -1 : open("/proc/sys/debug/exception-trace", O_WRONLY | O_CLOEXEC);
	if (et >= 0) {
		if (write(et, "1\n", 2) < 0) {
			/* not fatal */
		}
		close(et);
	}
	fd = open(from_file ? argv[2] : "/dev/kmsg", O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		perror("kmsg");
		return 1;
	}
	while (!stop) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		int r = poll(&p, 1, dirty ? 500 : -1);
		ssize_t n;

		if (r < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (r == 0) {
			if (out >= 0)
				fsync(out);
			dirty = false;
			continue;
		}
		n = read(fd, rec, sizeof(rec) - 1);
		if (n < 0) {
			if (errno == EPIPE || errno == EINTR)
				continue; /* overwritten records, go on */
			break;
		}
		if (n == 0) {
			if (from_file)
				break;
			continue;
		}
		rec[n] = '\0';
		for (char *line = rec, *next; line && *line; line = next) {
			unsigned int pf;
			unsigned long long seq, ts;
			char *msg, when[32];
			int prio;

			next = strchr(line, '\n');
			if (next)
				*next++ = '\0';
			/* Continuation lines (" KEY=value") carry no message. */
			if (sscanf(line, "%u,%llu,%llu", &pf, &seq, &ts) != 3)
				continue;
			msg = strchr(line, ';');
			if (!msg)
				continue;
			msg++;
			prio = (int)(pf & 7);
			wall_time(ts, when, sizeof(when));
			snprintf(ring[ring_next].text, sizeof(ring[0].text), "%s [%5llu.%06llu] <%d> %.400s\n",
				 when, ts / 1000000ULL, ts % 1000000ULL, prio, msg);
			ring[ring_next].seq = seq;
			ring_next = (ring_next + 1) % CONTEXT;
			if (is_error(prio, ts, msg)) {
				log_error(seq);
				dirty = true;
			}
		}
	}
	if (out >= 0) {
		fsync(out);
		close(out);
	}
	return 0;
}
