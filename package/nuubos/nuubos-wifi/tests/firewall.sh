#!/bin/sh
# Host test: what a direct network lets in (src/firewall.h): the table is
# walked as the kernel does it, packet by packet.
# Run: sh package/nuubos/nuubos-wifi/tests/firewall.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'EOC'
#include "firewall.h"
#include <stdio.h>
#define SYN 0x02
#define ACK 0x10
static struct firewall_table t;
static int fail;
/* The verdict for a packet that comes in: 1 = let in. */
static int in(const char *iface, unsigned int proto, int sport, int dport, int flags)
{
    for (unsigned int at = t.head.hook_entry[NF_INET_LOCAL_IN]; at < t.head.size;) {
        const struct ipt_entry *e = (const void *)(t.rules + at);
        const struct xt_entry_match *m = (const void *)e->elems;
        const struct xt_standard_target *s = (const void *)((const char *)e + e->target_offset);
        int hit = !e->ip.proto || e->ip.proto == proto;

        if (e->ip.iniface[0])
            hit = hit && (strcmp(e->ip.iniface, iface) == 0) != !!(e->ip.invflags & IPT_INV_VIA_IN);
        if (hit && e->target_offset > sizeof(*e)) {
            if (proto == IPPROTO_TCP) {
                const struct xt_tcp *x = (const void *)m->data;
                hit = sport >= x->spts[0] && sport <= x->spts[1] && dport >= x->dpts[0] && dport <= x->dpts[1] &&
                      ((flags & x->flg_mask) == x->flg_cmp) != !!(x->invflags & XT_TCP_INV_FLAGS);
            } else {
                const struct xt_udp *x = (const void *)m->data;
                hit = sport >= x->spts[0] && sport <= x->spts[1] && dport >= x->dpts[0] && dport <= x->dpts[1];
            }
        }
        if (hit)
            return s->verdict == -NF_ACCEPT - 1;
        at += e->next_offset;
    }
    return -1;
}
static void is(const char *what, int got, int want)
{
    printf("[%s] %s\n", got == want ? "PASS" : "FAIL", what);
    fail |= got != want;
}
int main(int argc, char **argv)
{
    if (argc > 1)
        return !(strcmp(argv[1], "open") == 0 ? firewall_open() : firewall_apply("wlan0", true));
    for (int host = 0; host < 2; host++) {
        firewall_build(&t, "wlan0", host);
        printf("%s:\n", host ? "host" : "guest");
        is("ping", in("wlan0", IPPROTO_ICMP, 0, 0, 0), 1);
        is("netplay game", in("wlan0", IPPROTO_TCP, 40000, 55435, SYN), 1);
        is("netplay search", in("wlan0", IPPROTO_UDP, 40000, 55435, 0), 1);
        is("answer to a search", in("wlan0", IPPROTO_UDP, 55435, 40000, 0), 1);
        is("SSH closed", in("wlan0", IPPROTO_TCP, 40000, 22, SYN), 0);
        is("SSH closed from the netplay port too", in("wlan0", IPPROTO_TCP, 55435, 22, SYN), 0);
        is("web page closed", in("wlan0", IPPROTO_TCP, 40000, 80, SYN), 0);
        is("file sharing closed", in("wlan0", IPPROTO_TCP, 40000, 445, SYN), 0);
        is("sync closed", in("wlan0", IPPROTO_TCP, 40000, 22000, SYN), 0);
        is("sync's search closed, from the netplay port too", in("wlan0", IPPROTO_UDP, 55435, 21027, 0), 0);
        is("a connection of our own goes on", in("wlan0", IPPROTO_TCP, 80, 40000, SYN | ACK), 1);
        is("address service", in("wlan0", IPPROTO_UDP, 68, 67, 0), host);
        is("address client", in("wlan0", IPPROTO_UDP, 67, 68, 0), !host);
        is("this console itself", in("lo", IPPROTO_TCP, 40000, 80, SYN), 1);
        is("another network (USB cable)", in("eth0", IPPROTO_TCP, 40000, 22, SYN), 1);
    }
    is("the table ends where the kernel looks for it", t.head.hook_entry[NF_INET_LOCAL_OUT] < t.head.size &&
       t.head.size < sizeof(t.rules) && t.head.size % 8 == 0, 1);
    firewall_build_open(&t);
    is("afterwards: SSH open again", in("wlan0", IPPROTO_TCP, 40000, 22, SYN), 1);
    is("afterwards: sync open again", in("wlan0", IPPROTO_UDP, 40000, 21027, 0), 1);
    is("afterwards: no more rules than the kernel's own, or the module stays", t.head.num_entries, 4);
    return fail;
}
EOC
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -I"$HERE/../src" -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
"$T/t"
