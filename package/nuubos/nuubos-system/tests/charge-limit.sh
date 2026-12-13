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
    sed -n '/^static int charge_threshold_for(/,/^}$/p' "$HERE/../src/systemd.c"
    cat <<'EOC'
static int fails;
static void t(const char *what, int limit, int shown, int gauge, const char *state, int want)
{
    int got = charge_threshold_for(limit, shown, gauge, state);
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
    t("on battery above the limit: still a step above the gauge", 80, 85, 90, "discharging", 91);
    t("gauge behind the shown value: at least gauge + 1", 80, 79, 70, "charging", 71);
    t("never below 50", 60, 70, 40, "charging", 50);
    t("never above 100", 90, 50, 95, "charging", 100);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -Wextra -Werror -o "$T/t" "$T/t.c" && "$T/t"
