#!/bin/sh
# Host test: when the CPU limit of a light game goes up (emud game_cpu_behind).
# A single hiccup took a step for ever: after some evenings every game ran at
# the full clock (2026-12-25).
# Run: sh package/nuubos/nuubos-emulation/tests/cpu-limit.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    echo '#include <stdbool.h>'
    echo '#include <stdio.h>'
    grep '^#define GAME_CPU_' "$HERE/../src/emud.c" | grep -v GAME_CPU_FILE
    sed -n '/^static bool game_cpu_behind(/,/^}$/p' "$HERE/../src/emud.c"
    cat <<'EOC'
static int fails;
/* One letter a second: . good, h hiccup (53 of 60), l low audio, f far behind (30 of 60).
 * Returns the second the limit goes up, 0 never. */
static int run(const char *s)
{
    int behind = 0, good = 0;
    for (int i = 0; s[i]; i++) {
        double fps = s[i] == 'h' ? 53.4 : s[i] == 'f' ? 30 : 60;
        if (game_cpu_behind(&behind, &good, fps, s[i] == 'l' ? 5 : 0, 60)) return i + 1;
    }
    return 0;
}
static void t(const char *what, const char *s, int want)
{
    int got = run(s);
    printf("[%s] %s (%d)\n", got == want ? "PASS" : "FAIL", what, got);
    fails += got != want;
}
int main(void)
{
    t("a hiccup when the limit arrives", "h..............................", 0);
    t("a load now and then", "h........h..........l.........h.........", 0);
    t("behind all the time", "hhhh", 3);
    t("low audio all the time", "llll", 3);
    t("far behind: at once", "ffff", 2);
    t("behind every other second", "h.h.h.h.", 5);
    t("no nominal rate, audio fine", "....", 0);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -o "$T/t" "$T/t.c" && "$T/t"
