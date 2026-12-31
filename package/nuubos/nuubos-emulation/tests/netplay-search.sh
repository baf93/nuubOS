#!/bin/sh
# Host test: the search for a hosted game leaves the console without a default
# route too, as on the console that joined a direct network (user, 2026-12-31:
# connected, but the game never appeared). An own network namespace, nothing of
# the computer's network is touched.
# Run: sh package/nuubos/nuubos-emulation/tests/netplay-search.sh
S="$(cd "$(dirname "$0")/../src" && pwd)/emud.c"
unshare -rn true 2>/dev/null || { echo "[SKIP] netplay-search: no user namespaces here"; exit 0; }
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
{ cat <<'C'
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
C
  sed -n '/^static bool discovery_send(/,/^}/p' "$S"
  cat <<'C'
int main(void)
{
    int on = 1, fd = socket(AF_INET, SOCK_DGRAM, 0), in = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(55435) }, me = to;
    struct timeval wait = { .tv_sec = 1 };
    uint32_t got = 0;

    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    setsockopt(in, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    if (bind(in, (struct sockaddr *)&me, sizeof(me)) != 0 || !discovery_send(fd, &to, 77))
        return puts("not sent"), 0;
    /* A broadcast comes back to its own machine too. */
    puts(recv(in, &got, sizeof(got), 0) == sizeof(got) && got == 77 ? "arrived" : "lost");
}
C
} > "$T/t.c"
cc -Wall -Werror -o "$T/t" "$T/t.c" || exit 1
try() { unshare -rn sh -c "ip link set lo up; ip link add d0 type veth peer name d1; ip addr add 10.77.0.10/24 dev d0; ip link set d0 up; ip link set d1 up; $1 '$T/t'"; }
FAIL=0
r="$(try '')"; [ "$r" = arrived ] || { echo "[FAIL] no default route: $r"; FAIL=1; }
r="$(try 'ip route add default via 10.77.0.1;')"; [ "$r" = arrived ] || { echo "[FAIL] with a router: $r"; FAIL=1; }
[ "$FAIL" = 0 ] && echo "[PASS] netplay-search"
exit "$FAIL"
