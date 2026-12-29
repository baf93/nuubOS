#!/bin/sh
# Host test for inputd with a clamshell's lid: what the closed lid presses
# reaches nobody, nothing stays held, power, volume and other controllers go on.
# Run: sh package/nuubos/nuubos-input/tests/lid.sh
S="$(cd "$(dirname "$0")/../src" && pwd)/inputd.c"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
{ cat <<'C'
#include <errno.h>
#include <linux/input.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define MAX_INPUTS 4
C
  grep -E '^#define (BITS_PER_LONG|NBITS)' "$S"
  sed -n '/^static .*bit_is_set(/,/^}/p' "$S"
  cat <<'C'
struct input_dev { int fd; char controller_id[16], path[4], name[4]; unsigned long keys[NBITS(KEY_MAX + 1)], abs_bits[NBITS(ABS_MAX + 1)]; struct input_absinfo absinfo[ABS_MAX + 1]; bool dropping; };
static struct input_dev inputs[MAX_INPUTS];
static size_t input_count;
static bool lid_closed, marker;
static void set_lid(bool closed);
static bool suppress_start_marker_present(void) { return marker; }
static void log_message(const char *f, ...) { (void)f; }
/* The kernel: what is really held, and the events on their way. */
static unsigned long held[MAX_INPUTS][NBITS(KEY_MAX + 1)];
static int stick;
static struct input_event queue[32];
static size_t queued;
static int fake_ioctl(int fd, unsigned long what, void *to)
{
	if (_IOC_NR(what) == _IOC_NR(EVIOCGKEY(0))) memcpy(to, held[fd], _IOC_SIZE(what));
	else ((struct input_absinfo *)to)->value = stick;
	return 0;
}
#define ioctl fake_ioctl
static ssize_t fake_read(int fd, void *to, size_t size) { (void)fd; (void)size; size_t n = queued * sizeof(queue[0]); memcpy(to, queue, n); queued = 0; return (ssize_t)n; }
#define read fake_read
static char got[512];
static void process_events(struct input_dev *in, const struct input_event *ev, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (ev[i].type == EV_KEY || ev[i].type == EV_ABS)
			sprintf(got + strlen(got), "%d%c%d=%d ", in->fd, ev[i].type == EV_KEY ? 'k' : 'a', ev[i].code, ev[i].value);
}
C
  sed -n '/^static void resync_input(/,/^}/p; /^static bool lid_covers(/,/^}/p; /^static void let_go(/,/^}/p; /^static void set_lid(bool closed)$/,/^}/p; /^static void process_input(/,/^}/p' "$S"
  cat <<'C'
static void ev(int type, int code, int value) { queue[queued++] = (struct input_event){ .type = (unsigned short)type, .code = (unsigned short)code, .value = value }; }
static int bad;
static void is(const char *what, int from, const char *want)
{
	got[0] = 0;
	process_input(&inputs[from]);
	if (strcmp(got, want)) { bad++; printf("[FAIL] %s: '%s' instead of '%s'\n", what, got, want); }
}
int main(void)
{
	input_count = 3;
	for (int i = 0; i < 3; i++) inputs[i].fd = i;
	strcpy(inputs[0].controller_id, "builtin"); strcpy(inputs[1].controller_id, "lid"); strcpy(inputs[2].controller_id, "pad");
	inputs[0].abs_bits[0] = 1;
	inputs[0].absinfo[0] = (struct input_absinfo){ .minimum = -100, .maximum = 100 };
	ev(EV_KEY, BTN_SOUTH, 1); ev(EV_SYN, 0, 0); is("open: a key", 0, "0k304=1 ");
	ev(EV_SW, SW_LID, 1); is("it closes: let go", 1, "0k304=0 0a0=0 ");
	ev(EV_KEY, BTN_SOUTH, 0); ev(EV_KEY, BTN_START, 1); ev(EV_ABS, 0, 90); ev(EV_KEY, BTN_MODE, 1); is("closed: nothing", 0, "");
	ev(EV_KEY, KEY_VOLUMEUP, 1); ev(EV_KEY, KEY_POWER, 1); is("closed: volume and power", 0, "0k115=1 0k116=1 ");
	ev(EV_KEY, BTN_SOUTH, 1); ev(EV_ABS, 0, 5); is("closed: another controller", 2, "2k304=1 2a0=5 ");
	held[0][BTN_START / BITS_PER_LONG] = 1UL << (BTN_START % BITS_PER_LONG);
	ev(EV_SYN, SYN_DROPPED, 0); ev(EV_SYN, SYN_REPORT, 0); is("closed: events lost", 0, "");
	marker = true; ev(EV_KEY, BTN_START, 0); is("START's wake guard ends", 0, "0k315=0 "); marker = false;
	stick = 40; ev(EV_SW, SW_LID, 0); is("it opens: the stick, not the key", 1, "0a0=40 ");
	ev(EV_KEY, BTN_START, 0); ev(EV_KEY, BTN_SOUTH, 1); is("open again", 0, "0k315=0 0k304=1 ");
	if (!bad) puts("[PASS] lid");
	return bad;
}
C
} > "$T/t.c"
cc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -o "$T/t" "$T/t.c" && "$T/t"
