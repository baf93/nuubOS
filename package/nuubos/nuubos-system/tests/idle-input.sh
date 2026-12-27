#!/bin/sh
# Host test: what counts as using the console for the automatic sleep
# (src/idle-input.h). Run: sh package/nuubos/nuubos-system/tests/idle-input.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'EOF'
#include "idle-input.h"
static int fails;
#define CK(c, m) do { if (!(c)) { printf("[FAIL] %s\n", m); fails++; } } while (0)
#define FEED(s) idle_input_feed(&in, s, strlen(s))
int main(void)
{
    static struct idle_input in;
    char l[80];
    bool any = false;

    CK(!FEED("OK protocol=1 role=controllers\n"), "the greeting is not a use");
    CK(FEED("RAW pad 1 304 1\n"), "a button");
    CK(FEED("RAW pad 1 304 0\n"), "a button released");
    for (int i = 0; i < 2000; i++) {
        snprintf(l, sizeof(l), "RAW pad 3 0 %d\n", i % 2 ? 3 : -2);
        any |= FEED(l);
        snprintf(l, sizeof(l), "RAW other 3 0 %d\n", 40 + i % 9);
        any |= FEED(l);
    }
    CK(!any, "a flickering stick never keeps the console awake");
    CK(FEED("RAW pad 3 0 60\n"), "the stick pushed");
    CK(!FEED("RAW pad 3 0 62\n"), "held there");
    CK(FEED("RAW pad 3 0 0\n"), "let go");
    CK(!FEED("RAW pad 3 16 0\n"), "the d-pad's axis at rest");
    CK(FEED("RAW pad 3 16 100\n") && FEED("RAW pad 3 16 -100\n"), "the d-pad as an axis");
    CK(!FEED("RAW pad 1 3"), "half a line waits");
    CK(FEED("04 1\nRAW pad 3"), "and counts once whole");
    CK(!FEED(" 0 1\n"), "an axis split over two reads");
    CK(!FEED("RAW pad 3 5 -100\n"), "a trigger's first rest value");
    for (int i = 0; i < 300; i++) {
        snprintf(l, sizeof(l), "RAW p%d 3 0 0\n", i);
        FEED(l);
    }
    CK(in.axes <= IDLE_AXES, "the table stays in bounds");
    CK(!FEED("RAW x 2 0 5\n"), "other kinds do not count");
    return fails ? 1 : 0;
}
EOF
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -fsanitize=address,undefined -I"$HERE/../src" -o "$T/t" "$T/t.c" && "$T/t"
