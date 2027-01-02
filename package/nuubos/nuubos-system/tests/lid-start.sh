#!/bin/sh
# Host test: lid_start_tick() of systemd.c: a clamshell started with its lid
# closed sleeps once Home is there; opened before that, or closed on HDMI or
# with music, it does what lid_policy() says.
# Run: sh package/nuubos/nuubos-system/tests/lid-start.sh
S="$(cd "$(dirname "$0")/../src" && pwd)/systemd.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
cat <<'C'
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#define access(path, mode) (home ? 0 : -1)
#define UI_READY ""
#define LID_SCREEN_OFF "/dev/null"
enum { IDLE_ACTIVE, IDLE_SLEEPING };
struct runtime_state { int idle_stage; bool lid_closed, lid_music, lid_start; long long lid_music_quiet_ms, lid_start_ms; };
#define F_OK 0
static bool closed, home, music, hdmi;
static long long now = 1000;
static int sleeps;
static long long boottime_ms(void) { return now; }
static void refresh_lid(struct runtime_state *st) { st->lid_closed = closed; }
static bool hdmi_active(void) { return hdmi; }
static bool music_playing(void) { return music; }
static void display_screen(const char *s) { (void)s; }
static void mark_activity(struct runtime_state *st) { (void)st; }
static void notify_subscribers(void) {}
static void lid_music_clear(struct runtime_state *st) { st->lid_music = false; }
static void lid_sleep(struct runtime_state *st) { (void)st; if (!hdmi) sleeps++; }
C
grep '^#define LID_START_MS' "$S"
sed -n '/^static void lid_policy(struct runtime_state \*st)$/,/^}/p; /^static void lid_start_tick(/,/^}/p' "$S"
cat <<'C'
static int fail;
static void check(const char *what, bool ok) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fail |= !ok; }
static struct runtime_state st;
static void start(bool lid) { st = (struct runtime_state) { .lid_closed = lid, .lid_start = lid }; closed = lid; home = music = hdmi = false; sleeps = 0; }
static void run(int s) { while (s--) { now += 1000; lid_start_tick(&st); } }
int main(void)
{
	start(true); run(30); check("lid closed, no Home yet: awake", sleeps == 0 && st.lid_start);
	home = true; run(2); check("Home just there: awake", sleeps == 0);
	run(5); check("then asleep, once", sleeps == 1 && !st.lid_start);
	run(30); check("not again by itself", sleeps == 1);
	start(true); home = true; run(2); closed = false; run(20); check("opened in time: stays on", sleeps == 0 && !st.lid_start);
	closed = true; lid_policy(&st); check("closed later: the usual sleep", sleeps == 1);
	start(false); home = true; run(20); check("started open: stays on", sleeps == 0);
	start(true); home = hdmi = true; run(20); check("closed on HDMI: stays on", sleeps == 0);
	start(true); home = music = true; run(20); check("music: screen off, awake", sleeps == 0 && st.lid_music);
	return fail;
}
C
} > "$T/t.c"
${CC:-cc} -Wall -Wextra -o "$T/t" "$T/t.c" && "$T/t"
