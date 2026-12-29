
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <nuubos/notify.h>

#include "battery-estimate.h"
#include "battery-learn.h"

#define RUNTIME_DIR "/run/nuubos"
#define STATE_FILE RUNTIME_DIR "/statusd.state"
#define SOCKET_FILE RUNTIME_DIR "/statusd.sock"
#define PID_FILE RUNTIME_DIR "/statusd.pid"
#define USER_DIR RUNTIME_DIR "/user"
#define ACTIVE_USER USER_DIR "/active"
#define MAX_SUBSCRIBERS 8
/*
 * Battery log (user decision 2026-12-17, Beacon nightly 3): one line a
 * minute, awake only (the minute timer does not run in sleep), so a
 * community rundown (full charge -> the console switches itself off) can be
 * sent with Diagnostics and a voltage curve fitted per model. Diagnostics
 * heartbeats keep only ~2.8 h. ~70 bytes a line, rotated at 512 KB into
 * battery.csv.1: about ten days kept.
 */
#define BATTERY_LOG_DIR "/userdata/.nuubos/logs"
#define BATTERY_LOG BATTERY_LOG_DIR "/battery.csv"
#define BATTERY_LOG_MAX (512 * 1024)

struct topbar_state {
    char time_hhmm[8];
    char user_name[96];
    char wifi_state[24];
    int battery_percent;
    char battery_state[24];
    /* power_supply health, lowercased with dashes (good, overheat, dead,
     * over-voltage, cold, ...); "unknown" when not reported. */
    char battery_health[32];
    /* The fuel gauge's own percentage (capacity), for diagnostics: the
     * shown one comes from the voltage (battery-estimate.h). */
    int battery_gauge;
};

static struct battery_estimate battery_est;

/* The console battery's last raw sample (refresh_battery), for the log. */
static struct {
    bool valid;
    char status[24];
    int gauge;
    int voltage_uv;
    int current_ua;
    char base[384];
} battery_raw;

/* Console battery alerts (EPIC-006, owner: Battery & Charging). Re-armed
 * only after charging or recovering above the re-arm level, so gauge jitter
 * around a threshold cannot repeat the warning. */
#define BATTERY_LOW_PERCENT 15
#define BATTERY_CRITICAL_PERCENT 5
#define BATTERY_REARM_PERCENT 20

static int subscribers[MAX_SUBSCRIBERS];
static bool running = true;
static int battery_alert_level;     /* 0 none, 1 low sent, 2 critical sent */
static bool charge_session;         /* charger seen since last discharge */
static bool full_notified;

static void trim(char *s)
{
    size_t len;
    char *start = s;

    while (*start && isspace((unsigned char)*start))
        start++;
    if (start != s)
        memmove(s, start, strlen(start) + 1);

    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1]))
        s[--len] = '\0';
}


static void copy_text(char *dst, size_t dst_size, const char *src)
{
    size_t len;

    if (!dst || dst_size == 0)
        return;
    if (!src) {
        dst[0] = '\0';
        return;
    }

    len = strnlen(src, dst_size - 1);
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static bool read_first_line(const char *path, char *out, size_t out_size)
{
    FILE *fp;

    if (!out || out_size == 0)
        return false;
    out[0] = '\0';

    fp = fopen(path, "r");
    if (!fp)
        return false;

    if (!fgets(out, (int)out_size, fp)) {
        fclose(fp);
        out[0] = '\0';
        return false;
    }
    fclose(fp);
    trim(out);
    return true;
}

static bool read_key_value(const char *path, const char *key,
                           char *out, size_t out_size)
{
    FILE *fp;
    char line[256];
    size_t key_len = strlen(key);

    if (!out || out_size == 0)
        return false;
    out[0] = '\0';

    fp = fopen(path, "r");
    if (!fp)
        return false;

    while (fgets(line, sizeof(line), fp)) {
        trim(line);
        if (strncmp(line, key, key_len) == 0 && line[key_len] == '=') {
            copy_text(out, out_size, line + key_len + 1);
            fclose(fp);
            return true;
        }
    }

    fclose(fp);
    return false;
}

static void refresh_time(struct topbar_state *state)
{
    const time_t valid_after = (time_t)1577836800; /* 2020-01-01 UTC */
    struct timespec ts;
    time_t now;
    struct tm tm_now;

    /* Not time(): glibc serves it from the coarse clock, which still reads
     * the previous second when the minute timer fires. */
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        ts.tv_sec = 0;
    now = ts.tv_sec;

    /* glibc localtime_r() keeps the zone loaded at first use; tzset()
     * re-reads /etc/localtime only when it changed. */
    tzset();
    if (now < valid_after || localtime_r(&now, &tm_now) == NULL ||
        strftime(state->time_hhmm, sizeof(state->time_hhmm), "%H:%M", &tm_now) == 0) {
        snprintf(state->time_hhmm, sizeof(state->time_hhmm), "--:--");
    }
}

static void refresh_user(struct topbar_state *state)
{
    char id[128];
    char path[384];
    char name[96];

    snprintf(state->user_name, sizeof(state->user_name), "Player");

    if (!read_first_line(ACTIVE_USER, id, sizeof(id)) || id[0] == '\0')
        return;

    snprintf(path, sizeof(path), "/state/users/%s/profile.conf", id);
    if (read_key_value(path, "USER_NAME", name, sizeof(name)) && name[0] != '\0')
        copy_text(state->user_name, sizeof(state->user_name), name);
}

/* Present while the user's Disconnect stands (written by nuubos-wifid). */
#define USER_DISCONNECT_FILE "/run/nuubos/wifi-user-disconnected"
/* nuubos-suspend keeps the interface down across a sleep: on its way back,
 * not off (the icon after a wake). */
#define WIFI_ASLEEP_FILE "/run/nuubos/wifi-asleep"
/* "0": Wi-Fi switched off (nuubos-wifid). After a start in that state no
 * wpa_supplicant runs, so nothing answers INTERFACE_DISABLED. */
#define WIFI_ENABLED_FILE "/state/network/wifi/enabled"
/* "host": this console is a network of its own (nuubos-wifid, direct.h). */
#define WIFI_DIRECT_FILE "/run/nuubos/wifi-direct"

static void refresh_wifi(struct topbar_state *state)
{
    FILE *fp;
    char line[256];
    char wpa_state[64] = "";
    char enabled[8] = "";

    if (access("/sys/class/net/wlan0", F_OK) != 0) {
        snprintf(state->wifi_state, sizeof(state->wifi_state), "off");
        return;
    }

    fp = popen("wpa_cli -i wlan0 status 2>/dev/null", "r");
    if (!fp) {
        snprintf(state->wifi_state, sizeof(state->wifi_state), "disconnected");
        return;
    }

    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "wpa_state=", 10) == 0) {
            copy_text(wpa_state, sizeof(wpa_state), line + 10);
            trim(wpa_state);
            break;
        }
    }
    pclose(fp);

    if (wpa_state[0] == '\0' && read_first_line(WIFI_ENABLED_FILE, enabled, sizeof(enabled)) &&
        strcmp(enabled, "0") == 0)
        snprintf(wpa_state, sizeof(wpa_state), "INTERFACE_DISABLED");
    else if (strcmp(wpa_state, "INTERFACE_DISABLED") == 0 && access(WIFI_ASLEEP_FILE, F_OK) == 0)
        snprintf(wpa_state, sizeof(wpa_state), "SCANNING");
    if (strcmp(wpa_state, "COMPLETED") == 0) {
        char direct[16] = "";

        (void)read_first_line(WIFI_DIRECT_FILE, direct, sizeof(direct));
        snprintf(state->wifi_state, sizeof(state->wifi_state), "%s",
                 strcmp(direct, "host") == 0 ? "hotspot" : "connected");
    } else if (strcmp(wpa_state, "INTERFACE_DISABLED") != 0 &&
               access(USER_DISCONNECT_FILE, F_OK) == 0) {
        /* A scan is not a connection attempt then, and no event follows
         * it to correct a "connecting" read during one. */
        snprintf(state->wifi_state, sizeof(state->wifi_state), "disconnected");
    } else if (strcmp(wpa_state, "SCANNING") == 0 ||
               strcmp(wpa_state, "AUTHENTICATING") == 0 ||
               strcmp(wpa_state, "ASSOCIATING") == 0 ||
               strcmp(wpa_state, "ASSOCIATED") == 0 ||
               strcmp(wpa_state, "4WAY_HANDSHAKE") == 0 ||
               strcmp(wpa_state, "GROUP_HANDSHAKE") == 0) {
        snprintf(state->wifi_state, sizeof(state->wifi_state), "connecting");
    } else if (strcmp(wpa_state, "INTERFACE_DISABLED") == 0) {
        snprintf(state->wifi_state, sizeof(state->wifi_state), "off");
    } else {
        snprintf(state->wifi_state, sizeof(state->wifi_state), "disconnected");
    }
}

static bool read_int_file(const char *path, int *value)
{
    char buf[64];
    char *end = NULL;
    long v;

    if (!read_first_line(path, buf, sizeof(buf)))
        return false;

    errno = 0;
    v = strtol(buf, &end, 10);
    if (errno || end == buf)
        return false;
    *value = (int)v;
    return true;
}

static int battery_candidate_score(const char *base)
{
    char path[448];
    char scope[64];
    int score = 0;

    snprintf(path, sizeof(path), "%s/scope", base);
    if (read_first_line(path, scope, sizeof(scope))) {
        if (strcasecmp(scope, "Device") == 0)
            return -1000;
        if (strcasecmp(scope, "System") == 0)
            score += 100;
    }

    snprintf(path, sizeof(path), "%s/status", base);
    if (access(path, R_OK) == 0)
        score += 20;
    snprintf(path, sizeof(path), "%s/voltage_now", base);
    if (access(path, R_OK) == 0)
        score += 10;
    snprintf(path, sizeof(path), "%s/current_now", base);
    if (access(path, R_OK) == 0)
        score += 10;
    snprintf(path, sizeof(path), "%s/health", base);
    if (access(path, R_OK) == 0)
        score += 5;
    snprintf(path, sizeof(path), "%s/present", base);
    if (access(path, R_OK) == 0)
        score += 5;

    return score;
}

static void refresh_battery(struct topbar_state *state)
{
    DIR *dir;
    struct dirent *entry;
    char base[384];
    char best_base[384] = "";
    char path[448];
    char type[64];
    char status[64];
    char health[32];
    int best_score = -1001;
    int percent = -1;
    int voltage_uv = -1;
    int current_ua = 0;
    enum battery_flow flow;
    struct timespec now;

    battery_raw.valid = false;
    state->battery_percent = -1;
    state->battery_gauge = -1;
    snprintf(state->battery_state, sizeof(state->battery_state), "unknown");
    snprintf(state->battery_health, sizeof(state->battery_health), "unknown");

    dir = opendir("/sys/class/power_supply");
    if (!dir)
        return;

    while ((entry = readdir(dir)) != NULL) {
        int score;

        if (entry->d_name[0] == '.')
            continue;

        snprintf(base, sizeof(base), "/sys/class/power_supply/%s", entry->d_name);
        snprintf(path, sizeof(path), "%s/type", base);
        if (!read_first_line(path, type, sizeof(type)) || strcmp(type, "Battery") != 0)
            continue;

        /*
         * Accessory/HID batteries are device-scoped and must never replace the
         * console battery in the top bar. Prefer System scope when available;
         * otherwise score battery telemetry richness rather than relying on a
         * hard-coded power_supply node name.
         */
        score = battery_candidate_score(base);
        if (score > best_score) {
            best_score = score;
            copy_text(best_base, sizeof(best_base), base);
        }
    }
    closedir(dir);

    if (best_base[0] == '\0' || best_score < 0)
        return;

    /* No battery (a console run from USB as a TV box, user case
     * 2026-10-16): the AXP717 reports present=0, health Dead and a floating
     * voltage. Say so instead of a dead battery that does not charge. */
    {
        int present = 1;

        snprintf(path, sizeof(path), "%s/present", best_base);
        if (read_int_file(path, &present) && present == 0) {
            snprintf(state->battery_state, sizeof(state->battery_state), "absent");
            snprintf(state->battery_health, sizeof(state->battery_health), "absent");
            return;
        }
    }

    snprintf(path, sizeof(path), "%s/capacity", best_base);
    if (!read_int_file(path, &percent))
        percent = -1;

    snprintf(path, sizeof(path), "%s/status", best_base);
    if (!read_first_line(path, status, sizeof(status)))
        snprintf(status, sizeof(status), "Unknown");

    snprintf(path, sizeof(path), "%s/health", best_base);
    if (read_first_line(path, health, sizeof(health)) && health[0] != '\0') {
        size_t i;

        for (i = 0; health[i] != '\0' && i + 1 < sizeof(state->battery_health); i++)
            state->battery_health[i] = health[i] == ' ' ? '-' : (char)tolower((unsigned char)health[i]);
        state->battery_health[i] = '\0';
    }

    snprintf(path, sizeof(path), "%s/voltage_now", best_base);
    if (!read_int_file(path, &voltage_uv))
        voltage_uv = -1;
    snprintf(path, sizeof(path), "%s/current_now", best_base);
    if (!read_int_file(path, &current_ua))
        current_ua = 0;
    {
        int end = 100;

        snprintf(path, sizeof(path), "%s/charge_control_end_threshold", best_base);
        if (!read_int_file(path, &end))
            end = 100;
        flow = battery_flow_from(status, end);
    }
    clock_gettime(CLOCK_BOOTTIME, &now);

    battery_raw.valid = true;
    copy_text(battery_raw.status, sizeof(battery_raw.status), status);
    battery_raw.gauge = percent;
    battery_raw.voltage_uv = voltage_uv;
    battery_raw.current_ua = current_ua;
    copy_text(battery_raw.base, sizeof(battery_raw.base), best_base);

    state->battery_gauge = percent;
    /* Testers can compare with the gauge's own value (no UI: Beacon
     * nightly 2 community test, docs/dev/platform.md "Battery percentage"). */
    if (access(GAUGE_ONLY_FILE, F_OK) == 0)
        voltage_uv = -1;
    {
        char load[64];

        battery_estimate_load(&battery_est, read_first_line("/proc/loadavg", load, sizeof(load)) ? atof(load) : -1);
    }
    state->battery_percent = battery_estimate_update(&battery_est, flow, voltage_uv,
                                                     current_ua < 0 ? -current_ua : current_ua,
                                                     percent, (long long)now.tv_sec);
    if (strcasecmp(status, "Charging") == 0)
        snprintf(state->battery_state, sizeof(state->battery_state), "charging");
    else if (strcasecmp(status, "Full") == 0)
        snprintf(state->battery_state, sizeof(state->battery_state), "full");
    else if (strcasecmp(status, "Discharging") == 0)
        snprintf(state->battery_state, sizeof(state->battery_state), "discharging");
    else if (strcasecmp(status, "Not charging") == 0)
        snprintf(state->battery_state, sizeof(state->battery_state), "not-charging");
    else
        snprintf(state->battery_state, sizeof(state->battery_state), "unknown");
}

/* The battery log's lines wait here and go to the card together: a write a
 * minute, all day, for ever, is wear for nothing. Written after
 * BATTERY_LOG_EVERY lines, when the charger comes or goes, every minute
 * once the battery is low (its end is what the learning needs), before a
 * sleep and for a report (SIGUSR2), and at stop. */
#define BATTERY_LOG_EVERY 15
static char battery_log_buf[BATTERY_LOG_EVERY * 160];
static size_t battery_log_len;
static int battery_log_lines;

/* The card, not the empty directory it is mounted on. */
static bool userdata_mounted(void)
{
    struct stat root, data;

    return stat("/", &root) == 0 && stat("/userdata", &data) == 0 && root.st_dev != data.st_dev;
}

/* Errors are ignored: the log is a diagnostic aid, USERDATA may be missing
 * or full. */
static void battery_log_flush(void)
{
    struct stat st;
    FILE *fp;
    size_t len = battery_log_len;

    if (len == 0)
        return;
    if (!userdata_mounted()) {
        if (battery_log_lines < BATTERY_LOG_EVERY)
            return; /* early in a boot: kept for later */
        len = 0;
    }
    battery_log_len = 0;
    battery_log_lines = 0;
    if (len == 0)
        return;
    if (mkdir("/userdata/.nuubos", 0755) != 0 && errno != EEXIST)
        return;
    if (mkdir(BATTERY_LOG_DIR, 0755) != 0 && errno != EEXIST)
        return;
    if (stat(BATTERY_LOG, &st) == 0 && st.st_size > BATTERY_LOG_MAX)
        (void)rename(BATTERY_LOG, BATTERY_LOG ".1");
    fp = fopen(BATTERY_LOG, "a");
    if (!fp)
        return;
    if (fstat(fileno(fp), &st) == 0 && st.st_size == 0)
        fputs("# nuubOS battery log: time,boot_s,status,gauge_pct,shown_pct,voltage_mv,current_ma,charger,cpu_mhz,backlight,load1\n", fp);
    fwrite(battery_log_buf, 1, len, fp);
    fclose(fp);
}

/* One line of the battery log. */
static void battery_log_minute(const struct topbar_state *state)
{
    static char last_status[sizeof(battery_raw.status)];
    char path[448], text[64];
    struct timespec up;
    time_t now = time(NULL);
    struct tm tm;
    int usb = -1, cpu_khz = -1, bl = -1, n;
    bool turned;

    if (!battery_raw.valid)
        return;

    /* The charger: the first online Mains/USB supply. */
    {
        DIR *dir = opendir("/sys/class/power_supply");
        struct dirent *e;

        while (dir && (e = readdir(dir)) != NULL) {
            int online = 0;

            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", e->d_name);
            if (!read_first_line(path, text, sizeof(text)) ||
                (strcmp(text, "USB") != 0 && strcmp(text, "Mains") != 0))
                continue;
            snprintf(path, sizeof(path), "/sys/class/power_supply/%s/online", e->d_name);
            if (read_int_file(path, &online)) {
                usb = online ? 1 : (usb < 0 ? 0 : usb);
            }
        }
        if (dir)
            closedir(dir);
    }
    (void)read_int_file("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", &cpu_khz);
    {
        DIR *dir = opendir("/sys/class/backlight");
        struct dirent *e;

        while (dir && (e = readdir(dir)) != NULL) {
            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof(path), "/sys/class/backlight/%s/brightness", e->d_name);
            if (read_int_file(path, &bl))
                break;
        }
        if (dir)
            closedir(dir);
    }
    if (!read_first_line("/proc/loadavg", text, sizeof(text)))
        text[0] = '\0';
    text[strcspn(text, " ")] = '\0';
    clock_gettime(CLOCK_BOOTTIME, &up);
    localtime_r(&now, &tm);

    n = snprintf(battery_log_buf + battery_log_len, sizeof(battery_log_buf) - battery_log_len,
                 "%04d-%02d-%02dT%02d:%02d:%02d,%lld,%s,%d,%d,%d,%d,%d,%d,%d,%s\n",
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                 (long long)up.tv_sec, battery_raw.status, battery_raw.gauge, state->battery_percent,
                 battery_raw.voltage_uv < 0 ? -1 : battery_raw.voltage_uv / 1000,
                 battery_raw.current_ua / 1000, usb, cpu_khz < 0 ? -1 : cpu_khz / 1000, bl, text);
    if (n > 0 && (size_t)n < sizeof(battery_log_buf) - battery_log_len)
        battery_log_len += (size_t)n;
    turned = strcmp(last_status, battery_raw.status) != 0;
    copy_text(last_status, sizeof(last_status), battery_raw.status);
    if (++battery_log_lines >= BATTERY_LOG_EVERY || turned ||
        (state->battery_percent >= 0 && state->battery_percent <= BATTERY_LOW_PERCENT))
        battery_log_flush();
}

static bool state_equal(const struct topbar_state *a,
                        const struct topbar_state *b)
{
    return strcmp(a->time_hhmm, b->time_hhmm) == 0 &&
           strcmp(a->user_name, b->user_name) == 0 &&
           strcmp(a->wifi_state, b->wifi_state) == 0 &&
           a->battery_percent == b->battery_percent &&
           strcmp(a->battery_state, b->battery_state) == 0 &&
           strcmp(a->battery_health, b->battery_health) == 0;
}

static bool publish_state(const struct topbar_state *state)
{
    char tmp[256];
    FILE *fp;

    snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", STATE_FILE, (long)getpid());
    fp = fopen(tmp, "w");
    if (!fp)
        return false;

    fprintf(fp, "STATUS_VERSION=1\n");
    fprintf(fp, "TIME=%s\n", state->time_hhmm);
    fprintf(fp, "USER_NAME=%s\n", state->user_name);
    fprintf(fp, "WIFI_STATE=%s\n", state->wifi_state);
    fprintf(fp, "BATTERY_PERCENT=%d\n", state->battery_percent);
    fprintf(fp, "BATTERY_STATE=%s\n", state->battery_state);
    fprintf(fp, "BATTERY_HEALTH=%s\n", state->battery_health);
    fprintf(fp, "BATTERY_GAUGE_PERCENT=%d\n", state->battery_gauge);

    if (fflush(fp) != 0) {
        fclose(fp);
        unlink(tmp);
        return false;
    }
    if (fsync(fileno(fp)) != 0) {
        fclose(fp);
        unlink(tmp);
        return false;
    }
    fclose(fp);
    chmod(tmp, 0644);

    if (rename(tmp, STATE_FILE) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static void notify_subscribers(void)
{
    int i;
    const char msg[] = "changed\n";

    for (i = 0; i < MAX_SUBSCRIBERS; i++) {
        if (subscribers[i] < 0)
            continue;
        if (write(subscribers[i], msg, sizeof(msg) - 1) < 0 &&
            errno != EAGAIN && errno != EWOULDBLOCK) {
            close(subscribers[i]);
            subscribers[i] = -1;
        }
    }
}

static void post_battery(const char *event, int percent)
{
    struct nuubos_notify n;

    /* One id for every console battery event: plugging the charger in
     * replaces a visible low-battery warning instead of stacking. */
    nuubos_notify_begin(&n, "POST", "battery", event);
    if (percent >= 0)
        nuubos_notify_int(&n, "percent", percent);
    (void)nuubos_notify_send(&n);
}

static void notify_battery(const struct topbar_state *prev,
                           const struct topbar_state *next)
{
    bool external = strcmp(next->battery_state, "charging") == 0 ||
                    strcmp(next->battery_state, "full") == 0;
    int percent = next->battery_percent;

    if (prev->battery_percent == -999) {
        /* First evaluation after start: adopt the state silently. */
        charge_session = external;
        full_notified = strcmp(next->battery_state, "full") == 0;
        return;
    }

    if (strcmp(next->battery_state, "discharging") == 0) {
        charge_session = false;
        full_notified = false;
    }

    if (external) {
        battery_alert_level = 0;
        if (!charge_session) {
            charge_session = true;
            post_battery("battery.charging", percent);
        }
        if (strcmp(next->battery_state, "full") == 0 && !full_notified) {
            full_notified = true;
            post_battery("battery.full", -1);
        }
        return;
    }

    if (percent < 0)
        return;
    if (percent > BATTERY_REARM_PERCENT) {
        battery_alert_level = 0;
    } else if (percent <= BATTERY_CRITICAL_PERCENT && battery_alert_level < 2) {
        battery_alert_level = 2;
        post_battery("battery.critical", percent);
    } else if (percent <= BATTERY_LOW_PERCENT && battery_alert_level < 1) {
        battery_alert_level = 1;
        post_battery("battery.low", percent);
    }
}

static void commit_if_changed(struct topbar_state *current,
                              const struct topbar_state *next)
{
    if (state_equal(current, next))
        return;
    if (current->battery_percent != next->battery_percent ||
        strcmp(current->battery_state, next->battery_state) != 0)
        notify_battery(current, next);
    *current = *next;
    if (publish_state(current))
        notify_subscribers();
}

static int make_listen_socket(void)
{
    int fd;
    struct sockaddr_un addr;

    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", SOCKET_FILE);
    unlink(SOCKET_FILE);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        listen(fd, 8) < 0) {
        close(fd);
        return -1;
    }
    chmod(SOCKET_FILE, 0660);
    return fd;
}

static void accept_subscribers(int listen_fd)
{
    for (;;) {
        int client = accept4(listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        int i;
        if (client < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;
            return;
        }

        for (i = 0; i < MAX_SUBSCRIBERS; i++) {
            if (subscribers[i] < 0) {
                ssize_t written;

                subscribers[i] = client;
                written = write(client, "changed\n", 8);
                if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    close(client);
                    subscribers[i] = -1;
                }
                client = -1;
                break;
            }
        }
        if (client >= 0)
            close(client);
    }
}

static int localtime_watch = -1;

static int make_inotify(void)
{
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0)
        return -1;

    /* regionald replaces /etc/localtime atomically (rename) on a zone change. */
    localtime_watch = inotify_add_watch(fd, "/etc",
        IN_CREATE | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR);

    (void)inotify_add_watch(fd, USER_DIR,
        IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM |
        IN_CLOSE_WRITE | IN_ATTRIB);
    (void)inotify_add_watch(fd, "/dev/input",
        IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM | IN_ATTRIB);
    return fd;
}

static int make_uevent_socket(void)
{
    int fd;
    struct sockaddr_nl addr;
    int rcvbuf = 256 * 1024;

    fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                NETLINK_KOBJECT_UEVENT);
    if (fd < 0)
        return -1;

    (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    memset(&addr, 0, sizeof(addr));
    addr.nl_family = AF_NETLINK;
    addr.nl_pid = (uint32_t)getpid();
    addr.nl_groups = 1;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/*
 * Minute tick for the top-bar clock, aligned to the wall-clock minute so
 * HH:MM changes on time. A clock step (manual set, network sync, RTC) cancels
 * the timer, which is then refreshed and re-armed. Battery is event-driven.
 */
/*
 * Automatic time while Wi-Fi stays connected (user report 2026-10-10:
 * clock drift): once an hour the time-sync helper runs; it syncs only when
 * Automatic Time is on and the last sync is 6 hours old or more. Double
 * fork: no child to reap here.
 */
#define TIME_SYNC "/usr/libexec/nuubos-status-time-sync"
#define UPDATE_AUTO "/usr/libexec/nuubos-update-auto"
#define TIME_SYNC_EVERY_MINUTES 60

/* Run a helper detached (double fork): statusd never waits for the network. */
static void spawn_detached(const char *path)
{
    pid_t pid;

    if (access(path, X_OK) != 0)
        return;
    pid = fork();
    if (pid == 0) {
        sigset_t none;

        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        if (fork() == 0) {
            execl(path, path, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (pid > 0)
        (void)waitpid(pid, NULL, 0);
}

/* Once an hour while Wi-Fi is connected: the network time sync and the
 * daily update check (each helper decides whether it is due). The first
 * run comes ~2 minutes after the start, as soon as Wi-Fi is connected:
 * counting a full hour from boot, a console played in shorter sessions
 * never checked for updates (2026-10-22). */
static void maybe_time_sync(const struct topbar_state *state)
{
    static int minutes = TIME_SYNC_EVERY_MINUTES - 2;

    if (++minutes < TIME_SYNC_EVERY_MINUTES || strcmp(state->wifi_state, "connected") != 0)
        return;
    minutes = 0;
    spawn_detached(TIME_SYNC);
    spawn_detached(UPDATE_AUTO);
}

static int arm_minute_timer(int fd)
{
    struct itimerspec spec;
    time_t now = time(NULL);

    memset(&spec, 0, sizeof(spec));
    spec.it_value.tv_sec = now - (now % 60) + 60;
    spec.it_interval.tv_sec = 60;
    return timerfd_settime(fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET,
                           &spec, NULL);
}

static int make_timer(void)
{
    int fd = timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0)
        return -1;
    if (arm_minute_timer(fd) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int make_signal_fd(void)
{
    sigset_t mask;

    sigemptyset(&mask);
    sigaddset(&mask, SIGUSR1);
    sigaddset(&mask, SIGUSR2);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGINT);
    if (sigprocmask(SIG_BLOCK, &mask, NULL) < 0)
        return -1;
    return signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
}

static void refresh_all(struct topbar_state *next)
{
    refresh_time(next);
    refresh_user(next);
    refresh_wifi(next);
    refresh_battery(next);
}

/* Self-learning battery curve (battery-learn.h): the model's curve, then
 * what complete rundowns of this console taught it, learned once per boot
 * from the battery log (rotated part first). */
#define BATTERY_LEARN_MARK RUNTIME_DIR "/battery-learned"

static int battery_learned[LEARN_POINTS][2];

static char *read_whole(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    char *buf = NULL;
    long n;

    *len = 0;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < 4 * BATTERY_LOG_MAX && fseek(f, 0, SEEK_SET) == 0) {
        buf = malloc((size_t)n + 1);
        if (buf) {
            *len = fread(buf, 1, (size_t)n, f);
            buf[*len] = '\0';
        }
    }
    fclose(f);
    return buf;
}

/* The value shown before this start goes on (battery-estimate.h): from the
 * log's last line. */
static void battery_resume_from_log(void)
{
    FILE *f = fopen(BATTERY_LOG, "r");
    char tail[1024], *line, *next;
    int shown = -1, gauge = -1, a, b;
    size_t n;

    if (!f)
        return;
    if (fseek(f, -(long)(sizeof(tail) - 1), SEEK_END) != 0)
        rewind(f);
    n = fread(tail, 1, sizeof(tail) - 1, f);
    fclose(f);
    tail[n] = '\0';
    for (line = tail; line && *line; line = next) {
        next = strchr(line, '\n');
        if (!next)
            break; /* cut short */
        *next++ = '\0';
        if (*line != '#' && sscanf(line, "%*[^,],%*d,%*[^,],%d,%d,", &a, &b) == 2 && strchr(line, 'T'))
            gauge = a, shown = b;
    }
    battery_estimate_resume(&battery_est, shown, gauge);
}

static void battery_learn_at_start(const char *model)
{
    const int (*c)[2] = battery_est.curve ? battery_est.curve : battery_ocv_curve;
    int n = battery_est.curve ? battery_est.curve_n : (int)(sizeof(battery_ocv_curve) / sizeof(battery_ocv_curve[0]));
    int base[LEARN_POINTS], k;
    struct learn_state st;
    size_t a = 0, b = 0;
    char *old, *rot, *cur, *log;
    bool look = userdata_mounted() && access(BATTERY_LEARN_MARK, F_OK) != 0;

    if (n != LEARN_POINTS)
        return;
    for (k = 0; k < LEARN_POINTS; k++)
        base[k] = c[k][0];
    old = read_whole(BATTERY_CURVE_FILE, &a);
    battery_learn_open(old, model, base, &st);
    free(old);
    a = 0;
    rot = look ? read_whole(BATTERY_LOG ".1", &a) : NULL;
    cur = look ? read_whole(BATTERY_LOG, &b) : NULL;
    log = look ? malloc(a + b + 1) : NULL;
    if (cur) {
        int fd = open(BATTERY_LEARN_MARK, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);

        if (fd >= 0)
            close(fd);
    }
    if (log) {
        memcpy(log, rot ? rot : "", a);
        memcpy(log + a, cur ? cur : "", b);
        log[a + b] = '\0';
        if (battery_learn(log, base, &st)) {
            char text[512], tmp[64];
            FILE *f;

            battery_learn_format(&st, model, text, sizeof(text));
            snprintf(tmp, sizeof(tmp), "%s.tmp", BATTERY_CURVE_FILE);
            f = fopen(tmp, "w");
            if (f) {
                bool ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;

                if (fclose(f) == 0 && ok)
                    (void)rename(tmp, BATTERY_CURVE_FILE);
                else
                    (void)unlink(tmp);
            }
            fprintf(stderr, "nuubos-statusd: battery curve learned from the run of %s (%d runs)\n", st.last_run, st.runs);
        }
    }
    free(rot);
    free(cur);
    free(log);
    if (st.runs > 0) {
        for (k = 0; k < LEARN_POINTS; k++) {
            battery_learned[k][0] = st.curve[k];
            battery_learned[k][1] = k * 5;
        }
        battery_est.curve = battery_learned;
        battery_est.curve_n = LEARN_POINTS;
    }
}

/* The curve, the learning and the last value. With Fast Startup statusd
 * runs before /userdata is mounted: the learned curve is on /state, the log
 * is looked for again (main loop, BATTERY_LOG_TRIES seconds); nightly 5
 * looked once and so never learned at a boot. true: the log was there. */
#define BATTERY_LOG_TRIES 60
static bool battery_open(const char *model)
{
    bool found = userdata_mounted() && access(BATTERY_LOG, R_OK) == 0;

    battery_curve_for_model(&battery_est, model);
    battery_learn_at_start(model);
    if (found) {
        battery_est.started = false;
        battery_resume_from_log();
    }
    return found;
}

int main(void)
{
    struct topbar_state current;
    struct topbar_state next;
    int listen_fd = -1;
    int inotify_fd = -1;
    int uevent_fd = -1;
    int timer_fd = -1;
    int signal_fd = -1;
    int battery_tries = 0;
    char model[128] = "";
    int i;

    memset(&current, 0, sizeof(current));
    memset(&next, 0, sizeof(next));
    current.battery_percent = -999;
    for (i = 0; i < MAX_SUBSCRIBERS; i++)
        subscribers[i] = -1;

    (void)mkdir(RUNTIME_DIR, 0755);

    /* Signals first: the Wi-Fi listener and the time sync send SIGUSR1 as
     * soon as the pidfile exists, and its default action kills; with the
     * battery learning below that window grew and statusd died at boot. */
    signal_fd = make_signal_fd();

    /* the battery curve of this model (battery-estimate.h) */
    {
        FILE *f = fopen("/proc/device-tree/model", "r");
        if (f) {
            size_t n = fread(model, 1, sizeof(model) - 1, f);
            model[n] = '\0';
            fclose(f);
        }
        if (!battery_open(model))
            battery_tries = BATTERY_LOG_TRIES;
    }

    listen_fd = make_listen_socket();
    inotify_fd = make_inotify();
    uevent_fd = make_uevent_socket();
    timer_fd = make_timer();

    if (listen_fd < 0 || signal_fd < 0) {
        fprintf(stderr, "nuubos-statusd: unable to initialize runtime contract\n");
        return 1;
    }

    refresh_all(&next);
    commit_if_changed(&current, &next);

    while (running) {
        struct pollfd fds[5 + MAX_SUBSCRIBERS];
        int map[5 + MAX_SUBSCRIBERS];
        int nfds = 0;
        int rc;

        fds[nfds] = (struct pollfd){ .fd = listen_fd, .events = POLLIN };
        map[nfds++] = -1;
        if (inotify_fd >= 0) {
            fds[nfds] = (struct pollfd){ .fd = inotify_fd, .events = POLLIN };
            map[nfds++] = -2;
        }
        if (uevent_fd >= 0) {
            fds[nfds] = (struct pollfd){ .fd = uevent_fd, .events = POLLIN };
            map[nfds++] = -3;
        }
        if (timer_fd >= 0) {
            fds[nfds] = (struct pollfd){ .fd = timer_fd, .events = POLLIN };
            map[nfds++] = -4;
        }
        fds[nfds] = (struct pollfd){ .fd = signal_fd, .events = POLLIN };
        map[nfds++] = -5;
        for (i = 0; i < MAX_SUBSCRIBERS; i++) {
            if (subscribers[i] < 0)
                continue;
            fds[nfds] = (struct pollfd){ .fd = subscribers[i], .events = POLLHUP | POLLERR };
            map[nfds++] = i;
        }

        rc = poll(fds, (nfds_t)nfds, battery_tries > 0 ? 1000 : -1);
        if (battery_tries > 0) {
            battery_tries--;
            if (userdata_mounted() && access(BATTERY_LOG, R_OK) == 0) {
                battery_tries = 0;
                (void)battery_open(model);
                next = current;
                refresh_battery(&next);
                commit_if_changed(&current, &next);
            }
        }
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            break;
        }

        for (i = 0; i < nfds; i++) {
            if (!fds[i].revents)
                continue;

            if (map[i] == -1) {
                accept_subscribers(listen_fd);
            } else if (map[i] == -2) {
                char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
                ssize_t n;
                bool zone = false;
                bool other = false;
                while ((n = read(inotify_fd, buf, sizeof(buf))) > 0) {
                    size_t off = 0;
                    while (off + sizeof(struct inotify_event) <= (size_t)n) {
                        const struct inotify_event *ev = (const struct inotify_event *)(buf + off);
                        if (ev->wd != localtime_watch)
                            other = true;
                        else if (ev->len > 0 && strcmp(ev->name, "localtime") == 0)
                            zone = true;
                        off += sizeof(*ev) + ev->len;
                    }
                }
                next = current;
                if (other)
                    refresh_user(&next);
                if (zone)
                    refresh_time(&next);
                commit_if_changed(&current, &next);
            } else if (map[i] == -3) {
                char buf[8192];
                ssize_t n;
                bool power = false;
                bool rfkill = false;
                while ((n = recv(uevent_fd, buf, sizeof(buf) - 1, 0)) > 0) {
                    buf[n] = '\0';
                    if (memmem(buf, (size_t)n, "SUBSYSTEM=power_supply", strlen("SUBSYSTEM=power_supply")))
                        power = true;
                    if (memmem(buf, (size_t)n, "SUBSYSTEM=rfkill", strlen("SUBSYSTEM=rfkill")))
                        rfkill = true;
                }
                next = current;
                if (power)
                    refresh_battery(&next);
                if (rfkill)
                    refresh_wifi(&next);
                commit_if_changed(&current, &next);
            } else if (map[i] == -4) {
                uint64_t expirations;
                ssize_t timer_read;

                timer_read = read(timer_fd, &expirations, sizeof(expirations));
                if (timer_read < 0 && errno == ECANCELED)
                    (void)arm_minute_timer(timer_fd);
                else if (timer_read < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
                    continue;
                next = current;
                refresh_time(&next);
                /* The voltage moves without a uevent. */
                refresh_battery(&next);
                battery_log_minute(&next);
                commit_if_changed(&current, &next);
                maybe_time_sync(&current);
            } else if (map[i] == -5) {
                struct signalfd_siginfo si;
                while (read(signal_fd, &si, sizeof(si)) == sizeof(si)) {
                    if (si.ssi_signo == SIGTERM || si.ssi_signo == SIGINT) {
                        running = false;
                    } else if (si.ssi_signo == SIGUSR2) {
                        battery_log_flush();
                    } else if (si.ssi_signo == SIGUSR1) {
                        next = current;
                        /*
                         * SIGUSR1 is the event-driven refresh hook shared by
                         * Wi-Fi state changes and successful network-time sync.
                         * Refresh both values so a clock step becomes visible
                         * immediately instead of leaving TIME=--:-- until the
                         * next timer tick.
                         */
                        refresh_wifi(&next);
                        refresh_time(&next);
                        commit_if_changed(&current, &next);
                    }
                }
            } else if (map[i] >= 0) {
                int slot = map[i];
                if (fds[i].revents & (POLLHUP | POLLERR | POLLNVAL)) {
                    close(subscribers[slot]);
                    subscribers[slot] = -1;
                }
            }
        }
    }

    battery_log_flush();
    for (i = 0; i < MAX_SUBSCRIBERS; i++)
        if (subscribers[i] >= 0)
            close(subscribers[i]);
    if (listen_fd >= 0) close(listen_fd);
    if (inotify_fd >= 0) close(inotify_fd);
    if (uevent_fd >= 0) close(uevent_fd);
    if (timer_fd >= 0) close(timer_fd);
    if (signal_fd >= 0) close(signal_fd);
    unlink(SOCKET_FILE);
    unlink(STATE_FILE);
    unlink(PID_FILE);
    return 0;
}
