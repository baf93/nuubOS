/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-ztd — the ZeroTier capability of the console.
 *
 * Owner of ZeroTier (GitHub #63, nightly 4): it runs ZeroTier One (in the
 * image, MPL-2.0, built without the controller) only while the user keeps
 * ZeroTier on, joins and leaves networks through its local API, and
 * publishes one state snapshot to its clients. Device-wide, like the other
 * remote services: the console is one ZeroTier node, whoever is playing.
 *
 *   /usr/sbin/zerotier-one
 *   /state/zerotier/                    its home: identity (node ID), joined
 *                                       networks (networks.d), authtoken
 *   /state/config/zerotier.conf         ENABLED=0|1
 *
 * zerotier-one runs as root with -U (no privilege drop: it needs the TUN
 * device), nice 10, log /run/nuubos/zerotier-one.log (truncated at each
 * start). Its local API (HTTP on 127.0.0.1, port from zerotier-one.port,
 * header X-ZT1-Auth with authtoken.secret) is the only way in. Joined
 * networks come back by themselves at the next start (networks.d).
 * Policy at JOIN: managed addresses yes, no DNS from the network
 * (/etc/resolv.conf stays the Wi-Fi's), no default route, no global
 * routes. Once a network gives the console an address, its remote
 * services (SSH, file sharing, Web administration, when on) answer there
 * too, and Moonlight can reach a PC of the network.
 *
 * Socket /run/nuubos/ztd.sock (0660), one command per line:
 *   STATUS | SUBSCRIBE    snapshot (below); SUBSCRIBE then gets a new one
 *                         after every change
 *   ENABLE | DISABLE      run zerotier-one or not
 *   JOIN <network id>     16 hex digits
 *   LEAVE <network id>
 * Replies: OK | ERR <reason> (not-running, network-id, zerotier, storage,
 * unknown).
 *
 * Snapshot (key=value, ends with end=1):
 *   enabled= running= ready= failed= node= online= version=
 *   network=<id>\t<name>\t<status>\t<addresses, comma>\t<device>  (each)
 * status = ZeroTier's: OK, REQUESTING_CONFIGURATION, ACCESS_DENIED,
 * NOT_FOUND, PORT_ERROR, CLIENT_TOO_OLD, AUTHENTICATION_REQUIRED.
 *
 * Events: inotify on the home (zerotier-one.port = the API is up) and on
 * networks.d (a network's configuration arrived or changed), netlink
 * address/link changes, SIGCHLD, client sockets. ZeroTier has no event
 * API: while something is still settling (starting, offline, a network
 * waiting for its configuration or its address) the status is read again
 * every 2 s for a minute, then every 15 s; settled, poll() has no timeout.
 * A zerotier-one that dies on its own is not restarted (failed=1 until
 * ENABLE).
 */

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cjson/cJSON.h>
#include <curl/curl.h>

#ifndef RUN_ROOT
#define RUN_ROOT "/run/nuubos"
#endif
#ifndef ZT_BIN
#define ZT_BIN "/usr/sbin/zerotier-one"
#endif
#ifndef STATE_DIR
#define STATE_DIR "/state/zerotier"
#endif
#ifndef CONF_PATH
#define CONF_PATH "/state/config/zerotier.conf"
#endif
#define PIDFILE RUN_ROOT "/ztd.pid"
#define SOCKET_PATH RUN_ROOT "/ztd.sock"
#define ZT_LOG RUN_ROOT "/zerotier-one.log"
#define NETWORKS_DIR STATE_DIR "/networks.d"
#define PORT_NAME "zerotier-one.port"
#define PORT_FILE STATE_DIR "/" PORT_NAME
#define TOKEN_FILE STATE_DIR "/authtoken.secret"

#define MAX_CLIENTS 12
/* Settling: fast for a minute after a change, then slow. */
#define SETTLE_FAST_MS 2000
#define SETTLE_SLOW_MS 15000
#define SETTLE_FAST_FOR_MS 60000

struct client {
	int fd;
	bool sub;
	size_t used;
	char buf[256];
};

static volatile sig_atomic_t stop_requested;
static int wake_pipe[2] = { -1, -1 };
static struct client clients[MAX_CLIENTS];

static pid_t child = -1;
static bool failed, ready, enabled, settled = true;
static char *snapshot;
static long long settle_since, next_check;
static int in_fd = -1, home_wd = -1, nets_wd = -1;

static void wake(void)
{
	int saved = errno;
	char b = 1;

	(void)!write(wake_pipe[1], &b, 1);
	errno = saved;
}

static void on_signal(int sig)
{
	if (sig != SIGCHLD)
		stop_requested = 1;
	wake();
}

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* ---------------------------------------------------------------- */
/* Files                                                            */
/* ---------------------------------------------------------------- */

static bool read_line(const char *path, char *out, size_t size)
{
	FILE *fp = fopen(path, "r");

	out[0] = '\0';
	if (!fp)
		return false;
	if (fgets(out, (int)size, fp))
		out[strcspn(out, "\r\n")] = '\0';
	fclose(fp);
	return out[0] != '\0';
}

static void mkdir_parents(const char *dir, mode_t mode)
{
	char p[PATH_MAX];

	snprintf(p, sizeof(p), "%s", dir);
	for (char *q = p + 1; *q; q++)
		if (*q == '/') {
			*q = '\0';
			mkdir(p, 0755);
			*q = '/';
		}
	mkdir(p, mode);
}

static bool conf_enabled(void)
{
	char line[64];
	bool on = false;
	FILE *fp = fopen(CONF_PATH, "r");

	if (!fp)
		return false;
	while (fgets(line, sizeof(line), fp))
		if (!strncmp(line, "ENABLED=", 8))
			on = line[8] == '1';
	fclose(fp);
	return on;
}

static int conf_save(bool on)
{
	char dir[PATH_MAX], tmp[PATH_MAX];
	FILE *fp;

	snprintf(dir, sizeof(dir), "%s", CONF_PATH);
	*strrchr(dir, '/') = '\0';
	mkdir_parents(dir, 0755);
	snprintf(tmp, sizeof(tmp), "%s.tmp", CONF_PATH);
	fp = fopen(tmp, "w");
	if (!fp)
		return -1;
	fprintf(fp, "ENABLED=%d\n", on);
	if (fflush(fp) || fsync(fileno(fp))) {
		fclose(fp);
		unlink(tmp);
		return -1;
	}
	fclose(fp);
	return rename(tmp, CONF_PATH) ? -1 : 0;
}

/* ---------------------------------------------------------------- */
/* Local API                                                        */
/* ---------------------------------------------------------------- */

struct buffer {
	char *data;
	size_t len;
};

static size_t collect(char *ptr, size_t size, size_t n, void *userdata)
{
	struct buffer *b = userdata;
	size_t len = size * n;
	char *p;

	if (b->len + len > 1 << 20)
		return 0;
	p = realloc(b->data, b->len + len + 1);
	if (!p)
		return 0;
	b->data = p;
	memcpy(b->data + b->len, ptr, len);
	b->len += len;
	b->data[b->len] = '\0';
	return len;
}

/* One call: the parsed JSON (or NULL), the HTTP status in *status (-1 when
 * zerotier-one did not answer). */
static cJSON *api(const char *method, const char *path, const char *body, long *status)
{
	char port[16], token[128], url[128], auth[160];
	struct buffer b = { 0 };
	struct curl_slist *h = NULL;
	cJSON *json = NULL;
	CURL *curl;

	*status = -1;
	if (!read_line(PORT_FILE, port, sizeof(port)) || !read_line(TOKEN_FILE, token, sizeof(token)))
		return NULL;
	curl = curl_easy_init();
	if (!curl)
		return NULL;
	snprintf(url, sizeof(url), "http://127.0.0.1:%d%s", atoi(port), path);
	snprintf(auth, sizeof(auth), "X-ZT1-Auth: %s", token);
	h = curl_slist_append(h, auth);
	h = curl_slist_append(h, "Content-Type: application/json");
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, h);
	curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
	if (body)
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &b);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
	if (curl_easy_perform(curl) == CURLE_OK)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, status);
	curl_slist_free_all(h);
	curl_easy_cleanup(curl);
	if (b.data)
		json = cJSON_Parse(b.data);
	if (*status >= 400 && b.data)
		fprintf(stderr, "ztd: %s %s: %ld %.200s\n", method, path, *status, b.data);
	free(b.data);
	return json;
}

static const char *jstr(const cJSON *o, const char *k)
{
	const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);

	return cJSON_IsString(v) ? v->valuestring : "";
}

static bool valid_network(const char *id)
{
	if (strlen(id) != 16)
		return false;
	for (const char *c = id; *c; c++)
		if (!isxdigit((unsigned char)*c))
			return false;
	return true;
}

/* ---------------------------------------------------------------- */
/* zerotier-one                                                     */
/* ---------------------------------------------------------------- */

static void watch_networks(void)
{
	if (in_fd >= 0 && nets_wd < 0)
		nets_wd = inotify_add_watch(in_fd, NETWORKS_DIR, IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE | IN_CREATE);
}

static void unsettle(void)
{
	settled = false;
	settle_since = now_ms();
	next_check = settle_since + SETTLE_FAST_MS;
}

static void on_alarm(int sig)
{
	(void)sig;
}

/* zerotier-one leaves its networks' interfaces on SIGTERM: wait for it, at
 * most 10 s. */
static void stop_child(void)
{
	struct sigaction sa, old;

	if (child <= 0)
		return;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_alarm; /* no SA_RESTART: interrupts waitpid */
	sigaction(SIGALRM, &sa, &old);
	kill(child, SIGTERM);
	alarm(10);
	if (waitpid(child, NULL, 0) != child) {
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
	}
	alarm(0);
	sigaction(SIGALRM, &old, NULL);
	child = -1;
	ready = false;
	unlink(PORT_FILE);
}

static void start_child(void)
{
	pid_t pid;

	mkdir_parents(NETWORKS_DIR, 0700);
	chmod(STATE_DIR, 0700);
	watch_networks();
	/* The API is up once zerotier-one writes it again. */
	unlink(PORT_FILE);
	pid = fork();
	if (pid < 0)
		return;
	if (pid == 0) {
		int log = open(ZT_LOG, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		char *argv[] = { (char *)ZT_BIN, (char *)"-U", (char *)STATE_DIR, NULL };
		sigset_t none;

		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		signal(SIGPIPE, SIG_DFL);
		if (log >= 0) {
			dup2(log, STDOUT_FILENO);
			dup2(log, STDERR_FILENO);
		}
		clearenv();
		setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
		setenv("HOME", STATE_DIR, 1);
		/* Background work must not slow a game down. */
		if (nice(10) < 0)
			perror("nice");
		execv(ZT_BIN, argv);
		_exit(127);
	}
	child = pid;
	ready = false;
	failed = false;
	unsettle();
	fprintf(stderr, "ztd: zerotier-one started (pid %d)\n", (int)pid);
}

static void reconcile(void)
{
	bool want;

	enabled = conf_enabled();
	want = enabled && access(ZT_BIN, X_OK) == 0;
	if (child > 0 && !want)
		stop_child();
	if (want && child <= 0 && !failed)
		start_child();
}

/* ---------------------------------------------------------------- */
/* Snapshot                                                         */
/* ---------------------------------------------------------------- */

static void clean(char *s)
{
	for (; *s; s++)
		if (*s == '\t' || *s == '\n' || *s == '\r')
			*s = ' ';
}

/* "10.147.17.5/24", "fd80::1/88": IPv4 first, without the prefix length. */
static void addresses(const cJSON *list, char *out, size_t size)
{
	size_t used = 0;

	out[0] = '\0';
	for (int pass = 0; pass < 2; pass++) {
		const cJSON *a;

		cJSON_ArrayForEach(a, list) {
			char ip[64];

			if (!cJSON_IsString(a) || (strchr(a->valuestring, ':') != NULL) != (pass == 1))
				continue;
			snprintf(ip, sizeof(ip), "%s", a->valuestring);
			ip[strcspn(ip, "/")] = '\0';
			if (used + strlen(ip) + 2 >= size)
				return;
			used += (size_t)snprintf(out + used, size - used, "%s%s", used ? "," : "", ip);
		}
	}
}

static char *build_snapshot(void)
{
	char *text = NULL;
	size_t len = 0;
	FILE *out = open_memstream(&text, &len);
	bool calm = true;

	if (!out)
		return NULL;
	fprintf(out, "enabled=%d\nrunning=%d\n", enabled, child > 0);
	if (child > 0) {
		long status;
		cJSON *st = api("GET", "/status", NULL, &status);
		cJSON *nets = st ? api("GET", "/network", NULL, &status) : NULL;
		const cJSON *n;
		char node[32], version[32];

		ready = st != NULL && status == 200;
		snprintf(node, sizeof(node), "%s", jstr(st, "address"));
		snprintf(version, sizeof(version), "%s", jstr(st, "version"));
		clean(node);
		clean(version);
		fprintf(out, "ready=%d\nfailed=%d\nnode=%s\nonline=%d\nversion=%s\n", ready, failed, node,
			cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(st, "online")), version);
		calm = ready && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(st, "online"));
		if (!cJSON_IsArray(nets)) {
			cJSON_Delete(nets);
			nets = NULL;
		}
		cJSON_ArrayForEach(n, nets) {
			char id[32], name[128], state[48], ips[256], dev[32];

			snprintf(id, sizeof(id), "%s", jstr(n, "id"));
			snprintf(name, sizeof(name), "%s", jstr(n, "name"));
			snprintf(state, sizeof(state), "%s", jstr(n, "status"));
			snprintf(dev, sizeof(dev), "%s", jstr(n, "portDeviceName"));
			addresses(cJSON_GetObjectItemCaseSensitive(n, "assignedAddresses"), ips, sizeof(ips));
			clean(id);
			clean(name);
			clean(state);
			clean(dev);
			if (!valid_network(id))
				continue;
			fprintf(out, "network=%s\t%s\t%s\t%s\t%s\n", id, name, state, ips, dev);
			/* Waiting for the configuration or for an address. */
			if (!strcmp(state, "REQUESTING_CONFIGURATION") || (!strcmp(state, "OK") && !ips[0]))
				calm = false;
		}
		cJSON_Delete(nets);
		cJSON_Delete(st);
	} else {
		ready = false;
		fprintf(out, "ready=0\nfailed=%d\nnode=\nonline=0\nversion=\n", failed);
	}
	fputs("end=1\n", out);
	fclose(out);
	if (calm)
		settled = true;
	else if (settled)
		unsettle();
	return text;
}

static int write_all(int fd, const char *s, size_t n)
{
	while (n) {
		ssize_t w = write(fd, s, n);

		if (w < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		s += w;
		n -= (size_t)w;
	}
	return 0;
}

static void drop_client(struct client *c)
{
	close(c->fd);
	c->fd = -1;
	c->sub = false;
	c->used = 0;
}

static void publish(void)
{
	char *next = build_snapshot();

	if (!next)
		return;
	if (snapshot && !strcmp(snapshot, next)) {
		free(next);
		return;
	}
	free(snapshot);
	snapshot = next;
	for (int i = 0; i < MAX_CLIENTS; i++)
		if (clients[i].fd >= 0 && clients[i].sub && write_all(clients[i].fd, snapshot, strlen(snapshot)))
			drop_client(&clients[i]);
}

/* ---------------------------------------------------------------- */
/* Commands                                                         */
/* ---------------------------------------------------------------- */

static const char *cmd_enable(bool on)
{
	if (on && access(ZT_BIN, X_OK) != 0)
		return "zerotier";
	if (conf_save(on))
		return "storage";
	if (on)
		failed = false;
	reconcile();
	return NULL;
}

static const char *cmd_network(bool join, const char *id)
{
	char path[64];
	long status;
	cJSON *reply;

	if (!valid_network(id))
		return "network-id";
	if (child <= 0 || !ready)
		return "not-running";
	snprintf(path, sizeof(path), "/network/%s", id);
	for (char *c = path; *c; c++)
		*c = (char)tolower((unsigned char)*c);
	/* The nuubOS policy, kept by zerotier-one in networks.d/<id>.local.conf. */
	reply = api(join ? "POST" : "DELETE", path,
		    join ? "{\"allowManaged\":true,\"allowGlobal\":false,\"allowDefault\":false,\"allowDNS\":false}" : NULL,
		    &status);
	cJSON_Delete(reply);
	if (status < 200 || status >= 300)
		return "zerotier";
	unsettle();
	return NULL;
}

static void command(struct client *c, char *line)
{
	const char *err = "unknown";

	line[strcspn(line, "\r")] = '\0';
	if (!strcmp(line, "STATUS") || !strcmp(line, "SUBSCRIBE")) {
		if (!snapshot)
			publish();
		c->sub = c->sub || !strcmp(line, "SUBSCRIBE");
		if (snapshot && write_all(c->fd, snapshot, strlen(snapshot)))
			drop_client(c);
		return;
	}
	if (!strcmp(line, "ENABLE") || !strcmp(line, "DISABLE"))
		err = cmd_enable(line[0] == 'E');
	else if (!strncmp(line, "JOIN ", 5))
		err = cmd_network(true, line + 5);
	else if (!strncmp(line, "LEAVE ", 6))
		err = cmd_network(false, line + 6);
	if (err) {
		char reply[64];

		snprintf(reply, sizeof(reply), "ERR %s\n", err);
		if (write_all(c->fd, reply, strlen(reply)))
			drop_client(c);
		return;
	}
	if (write_all(c->fd, "OK\n", 3))
		drop_client(c);
	publish();
}

static void service(struct client *c)
{
	char b[256];
	ssize_t n = read(c->fd, b, sizeof(b));

	if (n <= 0) {
		drop_client(c);
		return;
	}
	for (ssize_t i = 0; i < n && c->fd >= 0; i++) {
		if (b[i] == '\n') {
			c->buf[c->used] = '\0';
			c->used = 0;
			command(c, c->buf);
		} else if (c->used + 1 < sizeof(c->buf)) {
			c->buf[c->used++] = b[i];
		} else {
			c->used = 0;
		}
	}
}

static int listener(void)
{
	struct sockaddr_un a;
	int fd;

	unlink(SOCKET_PATH);
	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;
	memset(&a, 0, sizeof(a));
	a.sun_family = AF_UNIX;
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", SOCKET_PATH);
	if (bind(fd, (struct sockaddr *)&a, sizeof(a)) || listen(fd, 8)) {
		close(fd);
		return -1;
	}
	chmod(SOCKET_PATH, 0660);
	return fd;
}

static void accept_clients(int l)
{
	for (;;) {
		int fd = accept4(l, NULL, NULL, SOCK_CLOEXEC), i;

		if (fd < 0)
			return;
		for (i = 0; i < MAX_CLIENTS; i++)
			if (clients[i].fd < 0)
				break;
		if (i == MAX_CLIENTS) {
			close(fd);
			continue;
		}
		clients[i] = (struct client){ .fd = fd };
	}
}

/* Address and link changes (a network's interface, its address, Wi-Fi). */
static int netlink_open(void)
{
	struct sockaddr_nl a = { .nl_family = AF_NETLINK,
				 .nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR };
	int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE);

	if (fd >= 0 && bind(fd, (struct sockaddr *)&a, sizeof(a))) {
		close(fd);
		fd = -1;
	}
	return fd;
}

/* A deadline, not poll()'s timeout alone: clients asking for STATUS every
 * second would restart a plain timeout forever (QA ZT-1, 2026-12-20). */
static int poll_timeout(void)
{
	long long left;

	if (child <= 0 || settled)
		return -1;
	left = next_check - now_ms();
	return left <= 0 ? 0 : (int)left;
}

/* Settling and the deadline passed: read the status again, plan the next. */
static bool check_due(void)
{
	long long now = now_ms();

	if (child <= 0 || settled || now < next_check)
		return false;
	next_check = now + (now - settle_since < SETTLE_FAST_FOR_MS ? SETTLE_FAST_MS : SETTLE_SLOW_MS);
	return true;
}

int main(void)
{
	struct sigaction sa;
	int l, nl;
	FILE *fp;

	if (pipe2(wake_pipe, O_CLOEXEC | O_NONBLOCK) != 0)
		return 1;
	for (int i = 0; i < MAX_CLIENTS; i++)
		clients[i].fd = -1;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	signal(SIGPIPE, SIG_IGN);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sa.sa_flags = SA_RESTART;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGCHLD, &sa, NULL);
	mkdir(RUN_ROOT, 0755);
	mkdir_parents(NETWORKS_DIR, 0700);
	in_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (in_fd < 0 || (home_wd = inotify_add_watch(in_fd, STATE_DIR, IN_CLOSE_WRITE | IN_MOVED_TO)) < 0)
		fprintf(stderr, "ztd: inotify unavailable\n");
	watch_networks();
	nl = netlink_open();
	l = listener();
	if (l < 0)
		return 1;
	fp = fopen(PIDFILE, "w");
	if (fp) {
		fprintf(fp, "%ld\n", (long)getpid());
		fclose(fp);
	}
	reconcile();
	publish();
	while (!stop_requested) {
		struct pollfd p[4 + MAX_CLIENTS];
		int map[4 + MAX_CLIENTS], n = 0, status, r;
		bool changed = false;
		char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
		ssize_t len;
		pid_t pid;

		p[n] = (struct pollfd){ wake_pipe[0], POLLIN, 0 };
		map[n++] = -1;
		p[n] = (struct pollfd){ l, POLLIN, 0 };
		map[n++] = -2;
		if (in_fd >= 0) {
			p[n] = (struct pollfd){ in_fd, POLLIN, 0 };
			map[n++] = -3;
		}
		if (nl >= 0) {
			p[n] = (struct pollfd){ nl, POLLIN, 0 };
			map[n++] = -4;
		}
		for (int i = 0; i < MAX_CLIENTS; i++)
			if (clients[i].fd >= 0) {
				p[n] = (struct pollfd){ clients[i].fd, POLLIN, 0 };
				map[n++] = i;
			}
		r = poll(p, (nfds_t)n, poll_timeout());
		if (r < 0 && errno != EINTR)
			break;
		if (check_due())
			changed = true; /* settling: read the status again */
		for (int j = 0; r > 0 && j < n; j++) {
			if (!p[j].revents)
				continue;
			if (map[j] == -1) {
				while (read(wake_pipe[0], buf, sizeof(buf)) > 0)
					;
				changed = true;
			} else if (map[j] == -2) {
				accept_clients(l);
			} else if (map[j] == -3) {
				while ((len = read(in_fd, buf, sizeof(buf))) > 0)
					for (char *q = buf; q < buf + len;) {
						const struct inotify_event *ev = (const struct inotify_event *)q;

						if (ev->wd == nets_wd ||
						    (ev->wd == home_wd && ev->len && !strcmp(ev->name, PORT_NAME)))
							changed = true;
						if (ev->mask & IN_IGNORED && ev->wd == nets_wd)
							nets_wd = -1;
						q += sizeof(*ev) + ev->len;
					}
			} else if (map[j] == -4) {
				while (recv(nl, buf, sizeof(buf), 0) > 0)
					;
				changed = child > 0;
			} else if (p[j].revents & (POLLHUP | POLLERR)) {
				drop_client(&clients[map[j]]);
			} else {
				service(&clients[map[j]]);
			}
		}
		while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
			if (pid == child) {
				fprintf(stderr, "ztd: zerotier-one exited status=%d\n", status);
				child = -1;
				ready = false;
				failed = true;
				changed = true;
			}
		}
		if (changed) {
			reconcile();
			publish();
		}
	}
	stop_child();
	for (int i = 0; i < MAX_CLIENTS; i++)
		if (clients[i].fd >= 0)
			close(clients[i].fd);
	close(l);
	unlink(SOCKET_PATH);
	unlink(PIDFILE);
	return 0;
}
