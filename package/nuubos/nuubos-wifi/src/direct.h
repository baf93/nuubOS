/*
 * Direct network: two consoles without a router, for netplay (user,
 * 2026-12-29). Included by wifid.c, after what it uses.
 *
 * One console opens a network of its own (host), the other one joins it with
 * the code on the first one's screen (guest). Both are a temporary network of
 * the running wpa_supplicant, never written to its file: leaving it, whatever
 * the reason, is reading that file again, and the home network is back.
 *
 * WPA3 only (SAE): a short code cannot be tried out by who recorded the
 * traffic. The filter of firewall.h goes up first and comes down last. IPv6
 * is off meanwhile: the filter is for IPv4.
 */
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/utsname.h>

#include "firewall.h"

#define DIRECT_FILE "/run/nuubos/wifi-direct" /* "host" or "guest": for nuubos-statusd */
#define DIRECT_PREFIX "nuubOS-"
#define DIRECT_ADDRESS "10.77.0.1"
#define DIRECT_DHCP_CONF "/run/nuubos/wifi-direct-dhcp.conf"
#define DIRECT_IPV6 "/proc/sys/net/ipv6/conf/" WIFI_IFACE "/disable_ipv6"
#define DIRECT_START_MS 10000ULL
#define DIRECT_JOIN_MS 20000ULL
#define DIRECT_LOST_MS 10000ULL
#define DIRECT_ALONE_MS (15ULL * 60ULL * 1000ULL)

enum direct_role { DIRECT_NONE, DIRECT_HOST, DIRECT_GUEST };

static struct {
    enum direct_role role;
    bool up;
    char name[32];
    char code[16];
    int guests;
    pid_t dhcpd;
    uint64_t due_ms;     /* not up by then, or the network gone, or nobody came: it ends */
    const char *ended;   /* why the last one ended by itself: "code", "failed", "lost", "alone" */
    bool changed;        /* the menus have to know */
    bool recount;
} direct;

/* "nuubOS-" and four digits. */
static bool direct_name(const char *ssid)
{
    size_t prefix = strlen(DIRECT_PREFIX);

    return strncmp(ssid, DIRECT_PREFIX, prefix) == 0 && strlen(ssid) == prefix + 4 &&
           strspn(ssid + prefix, "0123456789") == 4;
}

static bool direct_code(const char *code)
{
    return strlen(code) == 6 && strspn(code, "0123456789") == 6;
}

/* The channel of 1, 6 and 11 with the weakest neighbour: 2.4 GHz, that every
 * console has. scan: wpa_cli scan_results. */
static int direct_channel(const char *scan)
{
    static const int mhz[] = { 2412, 2437, 2462 };
    int strongest[] = { -200, -200, -200 };
    int best = 0;

    for (const char *line = scan; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        int freq, signal;

        if (sscanf(line, "%*17[0-9a-f:] %d %d", &freq, &signal) != 2)
            continue;
        for (int i = 0; i < 3; i++)
            if (abs(freq - mhz[i]) < 20 && signal > strongest[i])
                strongest[i] = signal;
    }
    for (int i = 1; i < 3; i++)
        if (strongest[i] < strongest[best])
            best = i;
    return mhz[best];
}

/* The radio can be an access point, and the filter's modules are there. */
static bool direct_supported(void)
{
    static int supported = -1;
    char output[256], path[300];
    struct utsname u;
    char *const modes[] = {"wpa_cli", "-i", WIFI_IFACE, "get_capability", "modes", NULL};

    if (supported >= 0)
        return supported == 1;
    if (run_capture(modes, output, sizeof(output)) != 0 || strstr(output, "FAIL") || uname(&u) != 0)
        return false; /* no wpa_supplicant now: asked again */
    snprintf(path, sizeof(path), "/lib/modules/%s/modules.dep", u.release);
    supported = strstr(output, "AP") != NULL && file_contains(path, "/iptable_filter.ko");
    return supported == 1;
}

static void direct_write(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);

    if (fd < 0)
        return;
    if (write(fd, text, strlen(text)) < 0)
        fprintf(stderr, "nuubos-wifid: %s: %s\n", path, strerror(errno));
    close(fd);
}

static void direct_flush_address(void)
{
    char *flush[] = {"ip", "-4", "addr", "flush", "dev", WIFI_IFACE, NULL};

    (void)run_quiet(flush);
    (void)write_resolv_conf("");
}

/* Everything as it was, from whatever point it had come to; also after a
 * wifid that died with the network open. */
static void direct_undo(void)
{
    char output[256];
    char *const disconnect[] = {"wpa_cli", "-i", WIFI_IFACE, "disconnect", NULL};
    char *const reconfigure[] = {"wpa_cli", "-i", WIFI_IFACE, "reconfigure", NULL};
    char *const reconnect[] = {"wpa_cli", "-i", WIFI_IFACE, "reconnect", NULL};
    char *const unload[] = {"modprobe", "-r", "iptable_filter", NULL};
    char *const unload_ports[] = {"modprobe", "-r", "xt_tcpudp", NULL};

    if (direct.dhcpd > 0)
        (void)kill(direct.dhcpd, SIGTERM);
    direct.dhcpd = 0;
    stop_dhcp();
    if (wpa_ping()) {
        (void)run_capture(disconnect, output, sizeof(output));
        direct_flush_address();
        (void)run_capture(reconfigure, output, sizeof(output));
        apply_sae_pwe();
        if (access(USER_DISCONNECT_FILE, F_OK) == 0)
            (void)run_capture(disconnect, output, sizeof(output));
        else
            (void)run_capture(reconnect, output, sizeof(output));
    }
    direct_write(DIRECT_IPV6, "0");
    if (!firewall_open())
        fprintf(stderr, "nuubos-wifid: packet filter not opened: %s\n", strerror(errno));
    (void)run_quiet(unload_ports); /* first: it holds x_tables, that the other one takes along */
    if (run_quiet(unload) != 0)
        fprintf(stderr, "nuubos-wifid: iptable_filter still loaded\n");
    (void)unlink(DIRECT_FILE);
    (void)unlink(DIRECT_DHCP_CONF);
}

static void direct_end(const char *why)
{
    if (direct.role == DIRECT_NONE)
        return;
    fprintf(stderr, "nuubos-wifid: direct network %s ended (%s)\n", direct.name, why ? why : "asked");
    direct_undo();
    memset(&direct, 0, sizeof(direct));
    direct.ended = why;
    direct.changed = true;
    ip_ssid[0] = '\0';
    power_save_dirty = 1;
    refresh_requested = 1;
    refresh_statusd();
}

static bool direct_fail(char *error, size_t error_size, const char *text)
{
    copy_string(error, error_size, text);
    direct_end("failed");
    return false;
}

/* host: name and code are made here; guest: the ones given. */
static bool direct_start(enum direct_role role, const char *name, const char *code, char *error, size_t error_size)
{
    char output[MAX_CAPTURE], quoted[40], freq[12];
    char *const load[] = {"modprobe", "iptable_filter", NULL};
    char *const load_ports[] = {"modprobe", "xt_tcpudp", NULL};
    char *const scan[] = {"wpa_cli", "-i", WIFI_IFACE, "scan_results", NULL};
    char *const disconnect[] = {"wpa_cli", "-i", WIFI_IFACE, "disconnect", NULL};
    int id;
    bool ok;

    direct_end(NULL);
    if (!read_enabled_preference() || !ensure_wpa_running()) {
        copy_string(error, error_size, "Wi-Fi is disabled");
        return false;
    }
    if (!direct_supported()) {
        copy_string(error, error_size, "This radio cannot do it");
        return false;
    }
    direct.role = role;
    direct.ended = NULL;
    direct.changed = true;
    direct.due_ms = monotonic_ms() + (role == DIRECT_HOST ? DIRECT_START_MS : DIRECT_JOIN_MS);
    if (role == DIRECT_HOST) {
        uint32_t number[2];

        if (getrandom(number, sizeof(number), 0) != (ssize_t)sizeof(number))
            return direct_fail(error, error_size, "No random numbers");
        snprintf(direct.name, sizeof(direct.name), DIRECT_PREFIX "%04u", number[0] % 10000u);
        snprintf(direct.code, sizeof(direct.code), "%06u", number[1] % 1000000u);
    } else {
        copy_string(direct.name, sizeof(direct.name), name);
        copy_string(direct.code, sizeof(direct.code), code);
    }
    direct_write(DIRECT_FILE, role == DIRECT_HOST ? "host\n" : "guest\n");
    (void)run_quiet(load);
    (void)run_quiet(load_ports);
    if (!firewall_apply(WIFI_IFACE, role == DIRECT_HOST))
        return direct_fail(error, error_size, "No packet filter");
    direct_write(DIRECT_IPV6, "1");

    if (run_capture(scan, output, sizeof(output)) != 0)
        output[0] = '\0';
    snprintf(freq, sizeof(freq), "%d", direct_channel(output));
    (void)run_capture(disconnect, output, sizeof(output));
    stop_dhcp();
    direct_flush_address();
    if (scan_in_flight)
        abort_scan();

    id = wpa_add_network();
    ok = id >= 0;
    snprintf(quoted, sizeof(quoted), "\"%s\"", direct.name);
    ok = ok && wpa_set_network(id, "ssid", quoted);
    snprintf(quoted, sizeof(quoted), "\"%s\"", direct.code);
    ok = ok && wpa_set_network(id, "sae_password", quoted) && wpa_set_network(id, "key_mgmt", "SAE") &&
         wpa_set_network(id, "proto", "RSN") && wpa_set_network(id, "pairwise", "CCMP") &&
         wpa_set_network(id, "ieee80211w", "2");
    if (role == DIRECT_HOST)
        ok = ok && wpa_set_network(id, "mode", "2") && wpa_set_network(id, "frequency", freq);
    if (!ok || !wpa_select_network(id))
        return direct_fail(error, error_size, "wpa_supplicant refused the network");
    set_user_disconnected(false);
    refresh_requested = 1;
    refresh_statusd();
    fprintf(stderr, "nuubos-wifid: direct network %s: %s\n", direct.name, role == DIRECT_HOST ? freq : "joining");
    return true;
}

/* Addresses for the guests. It must never answer on another network: it ends
 * with the network, and with wifid whatever ends wifid. */
static bool direct_serve(void)
{
    char *address[] = {"ip", "addr", "add", DIRECT_ADDRESS "/24", "dev", WIFI_IFACE, NULL};
    pid_t parent = getpid();

    direct_write(DIRECT_DHCP_CONF,
                 "start 10.77.0.10\nend 10.77.0.20\ninterface " WIFI_IFACE "\n"
                 "lease_file /run/nuubos/wifi-direct-leases\npidfile /run/nuubos/wifi-direct-dhcp.pid\n"
                 "option subnet 255.255.255.0\noption lease 3600\n");
    direct_write("/run/nuubos/wifi-direct-leases", "");
    if (run_quiet(address) != 0)
        return false;
    direct.dhcpd = fork();
    if (direct.dhcpd == 0) {
        int fd = open("/dev/null", O_RDWR);

        (void)prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parent)
            _exit(1);
        if (fd >= 0) {
            (void)dup2(fd, STDIN_FILENO);
            (void)dup2(fd, STDOUT_FILENO);
            (void)dup2(fd, STDERR_FILENO);
        }
        execlp("udhcpd", "udhcpd", "-f", DIRECT_DHCP_CONF, (char *)NULL);
        _exit(127);
    }
    return direct.dhcpd > 0;
}

static void direct_event(const char *event)
{
    if (direct.role == DIRECT_NONE)
        return;
    if (strncmp(event, "AP-STA-", 7) == 0)
        direct.recount = true;
    if (strncmp(event, "AP-ENABLED", 10) == 0)
        refresh_requested = 1;
    /* A wrong code: the other side does not confirm it (status 15). */
    if (direct.role == DIRECT_GUEST && !direct.up &&
        (strstr(event, "WRONG_KEY") || (strncmp(event, "CTRL-EVENT-AUTH-REJECT", 22) == 0 && strstr(event, "status_code=15"))))
        direct_end("code");
}

static int direct_count(void)
{
    char output[MAX_CAPTURE];
    char *const stations[] = {"iw", "dev", WIFI_IFACE, "station", "dump", NULL};
    int count = 0;

    if (run_capture(stations, output, sizeof(output)) != 0)
        return 0;
    for (const char *s = output; (s = strstr(s, "Station ")) != NULL; s++)
        count++;
    return count;
}

/* Every turn of the main loop, with the state just read. */
static void direct_step(const struct wifi_state *state)
{
    uint64_t now = monotonic_ms();

    if (direct.role == DIRECT_NONE)
        return;
    /* A console put to sleep comes back at home. */
    if (access(WIFI_ASLEEP_FILE, F_OK) == 0 || radio_index == 0) {
        direct_end("lost");
        return;
    }
    if (!direct.up && strcmp(state->ssid, direct.name) == 0 &&
        strcmp(state->state, direct.role == DIRECT_HOST ? "hotspot" : "connected") == 0) {
        if (direct.role == DIRECT_HOST && !direct_serve()) {
            direct_end("failed");
            return;
        }
        direct.up = direct.changed = direct.recount = true;
        direct.due_ms = 0;
    }
    if (direct.up && direct.role == DIRECT_HOST && direct.recount) {
        int guests = direct_count();

        direct.changed = direct.changed || guests != direct.guests;
        direct.guests = guests;
        direct.due_ms = guests ? 0 : now + DIRECT_ALONE_MS;
    }
    direct.recount = false;
    if (direct.up && direct.role == DIRECT_GUEST) {
        if (strcmp(state->state, "connected") == 0 && strcmp(state->ssid, direct.name) == 0)
            direct.due_ms = 0;
        else if (direct.due_ms == 0)
            direct.due_ms = now + DIRECT_LOST_MS;
    }
    if (direct.due_ms != 0 && now >= direct.due_ms)
        direct_end(!direct.up ? "failed" : direct.role == DIRECT_HOST ? "alone" : "lost");
}
