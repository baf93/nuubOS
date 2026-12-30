/*
 * What the other side of a direct network (direct.h) can reach on this
 * console: netplay, the address service and ping. SSH, the web page, file
 * sharing and sync stay closed: at home the router keeps strangers out,
 * here the other console may be anyone's.
 *
 * The kernel's own packet filter, its table written here: no iptables in the
 * image. Its modules are loaded for the direct network only.
 */
#ifndef NUUBOS_WIFI_FIREWALL_H
#define NUUBOS_WIFI_FIREWALL_H

#include <errno.h>
#include <limits.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <linux/netfilter/x_tables.h>
#include <linux/netfilter/xt_tcpudp.h>
#include <linux/netfilter_ipv4/ip_tables.h>

#define FIREWALL_NETPLAY_PORT 55435 /* emud.c NETPLAY_PORT */

struct firewall_table {
    struct ipt_replace head;
    unsigned char rules[4096];
};

/* One rule; match: "tcp", "udp" with its data, or NULL. verdict: -NF_x - 1,
 * or XT_ERROR_TARGET's at the end (error). */
static struct ipt_entry *firewall_rule(struct firewall_table *t, unsigned int proto, const char *match,
                                       const void *data, size_t data_size, int verdict, bool error)
{
    struct ipt_entry *e = (struct ipt_entry *)(void *)(t->rules + t->head.size);
    size_t match_size = match ? XT_ALIGN(sizeof(struct xt_entry_match)) + XT_ALIGN(data_size) : 0;
    size_t target_size = error ? XT_ALIGN(sizeof(struct xt_error_target)) : XT_ALIGN(sizeof(struct xt_standard_target));

    e->ip.proto = (unsigned short)proto;
    e->target_offset = (unsigned short)(sizeof(*e) + match_size);
    e->next_offset = (unsigned short)(e->target_offset + target_size);
    if (match) {
        struct xt_entry_match *m = (struct xt_entry_match *)(void *)e->elems;

        m->u.user.match_size = (unsigned short)match_size;
        strcpy(m->u.user.name, match);
        memcpy(m->data, data, data_size);
    }
    if (error) {
        struct xt_error_target *x = (struct xt_error_target *)(void *)((char *)e + e->target_offset);

        x->target.u.user.target_size = (unsigned short)target_size;
        strcpy(x->target.u.user.name, XT_ERROR_TARGET);
        strcpy(x->errorname, "ERROR");
    } else {
        struct xt_standard_target *s = (struct xt_standard_target *)(void *)((char *)e + e->target_offset);

        s->target.u.user.target_size = (unsigned short)target_size;
        s->verdict = verdict;
    }
    t->head.size += e->next_offset;
    t->head.num_entries++;
    return e;
}

/* The table for the interface; host: it also gives addresses. */
static void firewall_build(struct firewall_table *t, const char *iface, bool host)
{
    const int accept = -NF_ACCEPT - 1, drop = -NF_DROP - 1;
    const struct xt_udp any_udp = { .spts = { 0, 0xffff }, .dpts = { 0, 0xffff } };
    struct xt_udp udp;
    struct xt_tcp tcp = { .spts = { 0, 0xffff }, .dpts = { FIREWALL_NETPLAY_PORT, FIREWALL_NETPLAY_PORT } };
    struct ipt_entry *e;

    memset(t, 0, sizeof(*t));
    strcpy(t->head.name, "filter");
    t->head.valid_hooks = 1 << NF_INET_LOCAL_IN | 1 << NF_INET_FORWARD | 1 << NF_INET_LOCAL_OUT;
    t->head.hook_entry[NF_INET_LOCAL_IN] = t->head.size;

    /* Everything that does not come from the direct network. */
    e = firewall_rule(t, 0, NULL, NULL, 0, accept, false);
    strcpy(e->ip.iniface, iface);
    memset(e->ip.iniface_mask, 0xff, strlen(iface) + 1);
    e->ip.invflags = IPT_INV_VIA_IN;
    (void)firewall_rule(t, IPPROTO_ICMP, NULL, NULL, 0, accept, false);
    /* Netplay: the game, and the search for games with its answers. */
    (void)firewall_rule(t, IPPROTO_TCP, "tcp", &tcp, sizeof(tcp), accept, false);
    udp = any_udp;
    udp.dpts[0] = udp.dpts[1] = FIREWALL_NETPLAY_PORT;
    (void)firewall_rule(t, IPPROTO_UDP, "udp", &udp, sizeof(udp), accept, false);
    udp = any_udp;
    udp.spts[0] = udp.spts[1] = FIREWALL_NETPLAY_PORT;
    udp.dpts[0] = 32768; /* where only what this console asked from is listening */
    (void)firewall_rule(t, IPPROTO_UDP, "udp", &udp, sizeof(udp), accept, false);
    /* What belongs to a connection this console opened: no first packet (SYN
     * alone) can open one. */
    tcp.dpts[0] = 0;
    tcp.dpts[1] = 0xffff;
    tcp.flg_mask = 0x02 | 0x10 | 0x04; /* SYN, ACK, RST */
    tcp.flg_cmp = 0x02;
    tcp.invflags = XT_TCP_INV_FLAGS;
    (void)firewall_rule(t, IPPROTO_TCP, "tcp", &tcp, sizeof(tcp), accept, false);
    udp = any_udp;
    udp.dpts[0] = udp.dpts[1] = host ? 67 : 68;
    (void)firewall_rule(t, IPPROTO_UDP, "udp", &udp, sizeof(udp), accept, false);

    t->head.underflow[NF_INET_LOCAL_IN] = t->head.size;
    (void)firewall_rule(t, 0, NULL, NULL, 0, drop, false);
    t->head.hook_entry[NF_INET_FORWARD] = t->head.underflow[NF_INET_FORWARD] = t->head.size;
    (void)firewall_rule(t, 0, NULL, NULL, 0, drop, false);
    t->head.hook_entry[NF_INET_LOCAL_OUT] = t->head.underflow[NF_INET_LOCAL_OUT] = t->head.size;
    (void)firewall_rule(t, 0, NULL, NULL, 0, accept, false);
    (void)firewall_rule(t, 0, NULL, NULL, 0, 0, true);
}

/* The table as the kernel makes it: everything passes. */
static void firewall_build_open(struct firewall_table *t)
{
    static const int hooks[] = { NF_INET_LOCAL_IN, NF_INET_FORWARD, NF_INET_LOCAL_OUT };

    memset(t, 0, sizeof(*t));
    strcpy(t->head.name, "filter");
    for (size_t i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++) {
        t->head.valid_hooks |= 1U << hooks[i];
        t->head.hook_entry[hooks[i]] = t->head.underflow[hooks[i]] = t->head.size;
        (void)firewall_rule(t, 0, NULL, NULL, 0, -NF_ACCEPT - 1, false);
    }
    (void)firewall_rule(t, 0, NULL, NULL, 0, 0, true);
}

static bool firewall_replace(struct firewall_table *table)
{
    static struct xt_counters counters[1024];
    struct ipt_getinfo info = { .name = "filter" };
    socklen_t size = sizeof(info);
    int fd = socket(AF_INET, SOCK_RAW | SOCK_CLOEXEC, IPPROTO_RAW);
    bool ok = false;

    if (fd < 0)
        return false;
    if (getsockopt(fd, IPPROTO_IP, IPT_SO_GET_INFO, &info, &size) == 0 &&
        info.num_entries <= sizeof(counters) / sizeof(counters[0])) {
        table->head.num_counters = info.num_entries;
        table->head.counters = counters;
        ok = setsockopt(fd, IPPROTO_IP, IPT_SO_SET_REPLACE, table,
                        (socklen_t)(offsetof(struct firewall_table, rules) + table->head.size)) == 0;
    }
    (void)close(fd);
    return ok;
}

/* The modules are loaded. False: the network must not open. */
static bool firewall_apply(const char *iface, bool host)
{
    static struct firewall_table table;

    firewall_build(&table, iface, host);
    return firewall_replace(&table);
}

/* Before the modules go: a table with more rules than the kernel's own four
 * keeps iptable_filter in use, it cannot be unloaded and the home network
 * stays closed (NET-5, 2026-12-30). */
static bool firewall_open(void)
{
    static struct firewall_table table;

    firewall_build_open(&table);
    return firewall_replace(&table);
}

#endif
