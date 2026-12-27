#!/bin/sh
# Host test: systemd's charge_threshold_for(): the driver's gauge threshold
# that makes the charge limit hold on the shown (voltage-based) percentage.
# Run: sh package/nuubos/nuubos-system/tests/charge-limit.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    echo '#include <stdbool.h>'
    echo '#include <stdio.h>'
    echo '#include <string.h>'
    sed -n '/^static inline int charge_threshold_for(/,/^}$/p' "$HERE/../../nuubos-status/src/battery-estimate.h"
    cat <<'EOC'
static int fails;
static void t(const char *what, int limit, int shown, int gauge, const char *state, int want)
{
    int got = charge_threshold_for(limit, shown, gauge);
    (void)state; /* the battery state no longer matters: kept as documentation */
    printf("[%s] %s (%d)\n", got == want ? "PASS" : "FAIL", what, got);
    fails += got != want;
}
int main(void)
{
    t("off: 100", 100, 60, 70, "charging", 100);
    t("no shown value: the limit as before", 80, -1, 70, "charging", 80);
    t("no gauge value: the limit as before", 80, 60, -1, "charging", 80);
    t("charging below: gauge + distance", 80, 70, 79, "charging", 89);
    t("reached on the charger: hold at the gauge", 80, 80, 88, "charging", 88);
    t("held (full) stays held", 80, 81, 88, "full", 88);
    t("resting (not-charging) above: hold", 80, 82, 90, "not-charging", 90);
    t("on battery: gauge + distance for a charge in sleep", 80, 60, 66, "discharging", 86);
    t("on battery above the limit: hold at the gauge, no charge on plug-in", 80, 85, 90, "discharging", 90);
    t("limit lowered below the shown value on battery: hold", 80, 94, 88, "discharging", 88);
    t("on battery exactly at the limit: hold", 80, 80, 84, "discharging", 84);
    t("gauge behind the shown value: at least gauge + 1", 80, 79, 70, "charging", 71);
    t("never below 50", 60, 70, 40, "charging", 50);
    t("never 100 while on (100 = no limit for the driver)", 90, 50, 95, "charging", 99);
    t("gauge re-learned to 100 while held: still held", 80, 80, 100, "full", 99);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -Wextra -Werror -o "$T/t" "$T/t.c" && "$T/t"
