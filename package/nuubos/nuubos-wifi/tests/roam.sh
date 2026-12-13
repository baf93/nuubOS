#!/bin/sh
# Host test: wifid's roam_step(): a re-association within the same network
# (connected -> connecting, same SSID -> connected) is not a new connection
# (no "wifi.connected" banner); a first connection or another network is.
# Run: sh package/nuubos/nuubos-wifi/tests/roam.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    echo '#include <stdbool.h>'
    echo '#include <stdio.h>'
    echo '#include <string.h>'
    sed -n '/^static char roam_ssid\[128\];$/,/^}$/p' "$HERE/../src/wifid.c"
    cat <<'EOC'
static int fails;
static void step(const char *what, const char *cs, const char *cid, const char *ns, const char *nid, bool want)
{
    bool got = roam_step(cs, cid, ns, nid);
    printf("[%s] %s\n", got == want ? "PASS" : "FAIL", what);
    fails += got != want;
}
int main(void)
{
    step("first connection: connecting", "disconnected", "", "connecting", "Home", false);
    step("first connection is announced", "connecting", "Home", "connected", "Home", false);
    step("roam: connected -> connecting, same SSID", "connected", "Home", "connecting", "Home", false);
    step("roam: back to connected is no new connection", "connecting", "Home", "connected", "Home", true);
    step("another network: connecting", "connected", "Home", "connecting", "Work", false);
    step("another network is announced", "connecting", "Work", "connected", "Work", false);
    step("roam then off", "connected", "Work", "connecting", "Work", false);
    step("off", "connecting", "Work", "off", "", false);
    step("after off a connection is announced", "connecting", "Work", "connected", "Work", false);
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -std=c11 -Wall -Wextra -Werror -o "$T/t" "$T/t.c" && "$T/t"
