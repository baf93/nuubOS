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
    echo '#include <stdlib.h>'
    echo '#include <string.h>'
    grep '^#define GAME_CPU_' "$HERE/../src/emud.c" | grep -v GAME_CPU_FILE
    sed -n '/^static bool game_cpu_behind(/,/^}$/p; /^static int swap_images(/,/^}$/p; /^static bool full_clock_system(/,/^}$/p; /^static int first_cpu_level(/,/^}$/p' "$HERE/../src/emud.c"
    cat <<'EOC'
static int fails;
/* One letter a second: . good, h hiccup (53 of 60), l low audio, f far behind (30 of 60), s a little short (55.5), m a few frames late (57.8).
 * Returns the second the limit goes up, 0 never. */
static int run(const char *s)
{
    int behind = 0, good = 0;
    for (int i = 0; s[i]; i++) {
        double fps = s[i] == 'h' ? 53.4 : s[i] == 'f' ? 30 : s[i] == 's' ? 55.5 : s[i] == 'm' ? 57.8 : 60;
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
static void images(const char *what, int got, int want)
{
    printf("[%s] %s (%d)\n", got == want ? "PASS" : "FAIL", what, got);
    fails += got != want;
}
int main(void)
{
    t("a hiccup when the limit arrives", "h..............................", 0);
    t("a load now and then", "h........h..........l.........h.........", 0);
    t("behind all the time", "hhhh", 3);
    t("a little short all the time (NDS)", "ssss", 3);
    t("a few frames late all the time (LEGO Star Wars, GBA)", "mmmm", 3);
    t("low audio all the time", "llll", 3);
    t("far behind: at once", "ffff", 2);
    t("behind every other second", "h.h.h.h.", 5);
    t("no nominal rate, audio fine", "....", 0);
    /* With 2 pictures in hand the limit and the CRT look together held a game at
     * 30 for good, at its first launch only (Addams Family Values, 2026-12-26). */
    images("a new game, CRT look: 3 pictures", swap_images(true, false, "snes", 0, "crt"), 3);
    images("a new game, the user's shader: 3", swap_images(true, false, "snes", 0, "custom"), 3);
    images("a new game, sharp: 2, the quickest buttons", swap_images(true, false, "snes", 0, "sharp"), 2);
    images("a new game, LCD Grid: 2", swap_images(true, false, "gba", 0, "grid"), 2);
    images("a game that needs the full clock: 3", swap_images(true, false, "snes", 2, "sharp"), 3);
    images("a game that needs it held: 3", swap_images(true, false, "gba", 3, "grid"), 3);
    images("a new game starts at the lowest step", first_cpu_level("gba", ""), 0);
    images("a PSP game at the full clock, not held", first_cpu_level("psp", ""), GAME_CPU_FULL);
    images("the next launch holds it at once", first_cpu_level("gba", "3"), GAME_CPU_LEVELS - 1);
    images("a PSP game too", first_cpu_level("psp", "3"), GAME_CPU_LEVELS - 1);
    images("NDS: 4", swap_images(true, false, "nds", 0, "crt"), 4);
    images("a core heavy on the GPU: 4", swap_images(true, true, "psp", 2, "crt"), 4);
    images("OpenGL: RetroArch's 3", swap_images(false, false, "snes", 0, "sharp"), 3);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -o "$T/t" "$T/t.c" && "$T/t"
