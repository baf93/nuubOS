#!/bin/sh
# Host test: wifid's reconnect_step(): back on the same network within
# RECONNECT_GRACE_MS after an unrequested drop (a roam, a reauthentication,
# a drop through DISCONNECTED or SCANNING, a wake) is not a new connection
# (no "wifi.connected" banner); a first connection, another network, a
# long drop or one after a user action (reconnect_forget) is.
# Run: sh package/nuubos/nuubos-wifi/tests/roam.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    echo '#include <stdbool.h>'
    echo '#include <stdint.h>'
    echo '#include <stdio.h>'
    echo '#include <string.h>'
    sed -n '/^#define RECONNECT_GRACE_MS/,/^    return back;$/p' "$HERE/../src/wifid.c"
    echo '}'
    cat <<'EOC'
static int fails;
static void step(const char *what, const char *cs, const char *cid, const char *ns, const char *nid,
                 uint64_t t, bool want)
{
    bool got = reconnect_step(cs, cid, ns, nid, t);
    printf("[%s] %s\n", got == want ? "PASS" : "FAIL", what);
    fails += got != want;
}
int main(void)
{
    step("first connection: connecting", "disconnected", "", "connecting", "Home", 0, false);
    step("first connection is announced", "connecting", "Home", "connected", "Home", 1000, false);
    step("roam: connected -> connecting, same SSID", "connected", "Home", "connecting", "Home", 2000, false);
    step("roam: back to connected is no new connection", "connecting", "Home", "connected", "Home", 3000, true);
    step("reauth drop: connecting", "connected", "Home", "connecting", "Home", 10000, false);
    step("reauth drop: disconnected", "connecting", "Home", "disconnected", "", 10500, false);
    step("reauth drop: scanning", "disconnected", "", "connecting", "", 11000, false);
    step("reauth drop: back is no new connection", "connecting", "Home", "connected", "Home", 14000, true);
    step("wake: scanning with the SSID kept", "connected", "Home", "connecting", "Home", 20000, false);
    step("wake: back is no new connection", "connecting", "Home", "connected", "Home", 24000, true);
    step("long drop", "connected", "Home", "disconnected", "", 30000, false);
    step("back after the grace is announced", "disconnected", "", "connected", "Home", 46000, false);
    step("another network: connecting", "connected", "Home", "connecting", "Work", 50000, false);
    step("another network is announced", "connecting", "Work", "connected", "Work", 51000, false);
    step("drop", "connected", "Work", "disconnected", "", 60000, false);
    reconnect_forget();
    step("after a user action a connection is announced", "disconnected", "", "connected", "Work", 61000, false);
    step("roam then off", "connected", "Work", "connecting", "Work", 70000, false);
    step("off", "connecting", "Work", "off", "", 70500, false);
    reconnect_forget();
    step("after off a connection is announced", "off", "", "connected", "Work", 72000, false);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -Wextra -Werror -o "$T/t" "$T/t.c" && "$T/t"
