/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define INPUT_DIR "/dev/input"
#define SOCKET_PATH "/run/nuubos/inputd.sock"
#define LOCK_PATH "/run/nuubos/inputd.lock"
#define PIDFILE "/run/nuubos-inputd.pid"
#define LOG_PATH "/run/nuubos/inputd.log"
#define SUPPRESS_START_PATH "/run/nuubos/input/suppress-start"
#define SUPPRESS_POWER_PATH "/run/nuubos/input/suppress-power"
#define DEFAULT_CONFIG "/etc/nuubos/input-bindings.conf"
#define STATE_CONFIG "/state/config/nuubos-input.conf"
#define STATE_CONFIG_TMP "/state/config/.nuubos-input.conf.tmp"
/* The active user's own bindings (Swap Confirm/Back is a user preference,
 * 2026-10-25): over the device file, written by BIND SET. */
#define USER_CONFIG_NAME "nuubos-input.conf"
#define USER_DIR "/run/nuubos/user"

#define MAX_INPUTS 32
#define MAX_CLIENTS 16
#define MAX_LINE 1024

#define NAV_REPEAT_DELAY_MS 350

/* Game gamepads: one uinput device per player while a game runs. */
#define VPAD_NAME "nuubOS Gamepad"
#define MAX_PADMAPS 16
#define MAX_VPADS 8
/* Rumble effects a game gamepad holds (SDL and RetroArch use one or two). */
#define VPAD_FF_EFFECTS 16
/* The built-in motor: its own input device, rumble of the "builtin"
 * controller (rumbled owns its user switch). */
#define RUMBLE_MOTOR_NAME "pwm-vibrator"
#define INPUT_FEEDBACK_CONF "input-feedback.conf"
#define NAV_REPEAT_INTERVAL_MS 90
#define WEB_DEV_NAME "nuubOS Web Input"
/* Steam Link: keys for Valve's app (F6 = its statistics). */
#define STREAM_KEYS_NAME "nuubOS Stream Keys"

/* Analog stick poll rate (kernel patch 0106 lets /sys/.../poll go up to
 * 100 ms): the device-tree 4 ms only while a game owns the controllers,
 * 32 ms for menus (stick navigation), 100 ms with the screen off. At 4 ms
 * the GPADC poller alone woke the CPU ~1800 times a second at idle; 16 ms
 * in menus still cost ~1000 of the ~2100 wakeups a second of an idle Home
 * (CubeXX, 2026-10-20). */
#define STICK_NAME "adc-joystick"
#define STICK_POLL_GAME_MS 4
#define STICK_POLL_MENU_MS 32
#define STICK_POLL_SCREEN_OFF_MS 100
#define RUN_DIR "/run/nuubos"
#define SCREEN_OFF_NAME "screen-off"

#define BITS_PER_LONG (sizeof(unsigned long) * 8U)
#define NBITS(n) (((n) + BITS_PER_LONG - 1U) / BITS_PER_LONG)

struct binding {
	const char *name;
	int code;
};

static const struct binding default_bindings[] = {
	{ "quick_menu", 316 },
	{ "settings", 315 },
	{ "menu_up", 544 },
	{ "menu_down", 545 },
	{ "menu_left", 546 },
	{ "menu_right", 547 },
	{ "menu_confirm", 304 },
	{ "menu_back", 305 },
	/* Contextual UI actions (EPIC-001 X/Y): Favorite and Game Details
	 * on Home. */
	{ "face_north", 307 },
	{ "face_west", 308 },
	/* Find a Game on Home (Select). */
	{ "select", 314 },
	/* Previous/next section of a screen (L2/R2: Media Music | Video,
	 * user request 2026-10-13). */
	{ "tab_prev", BTN_TL2 },
	{ "tab_next", BTN_TR2 },
	/* Previous/next page or item (L1/R1): double L1/R1 = previous/next
	 * track while music plays, also with the screen off (user request
	 * 2026-10-14). */
	{ "page_prev", BTN_TL },
	{ "page_next", BTN_TR },
	/*
	 * Physical console power is a device-global semantic action.  It is
	 * deliberately not owned by Settings or Quick Menu and is delivered to
	 * Home so the system-wide Power OSD can arbitrate the lifecycle request.
	 */
	{ "power", KEY_POWER },
};

/* Working copy: defaults + DEFAULT_CONFIG + STATE_CONFIG (load_bindings). */
static struct binding bindings[sizeof(default_bindings) / sizeof(default_bindings[0])];

struct nav_axis {
	bool present;
	bool horizontal;
	bool inverted;
	int code;
	int minimum;
	int maximum;
	int center;
	int enter_delta;
	int release_delta;
	int direction;
};

/*
 * A navigation action driven by an axis: a D-pad hat (default when the pad
 * has no D-pad keys) or a per-controller mapping to a half axis / trigger.
 * dir follows the nuubos-controllersd mapping format: +1/-1 half axis above/
 * below centre, +2/-2 full travel from the minimum/maximum.
 */
struct abs_binding {
	bool present;
	int code;
	int dir;
	bool pressed;
};

struct input_dev {
	int fd;
	bool grabbed;
	char path[512];
	char name[128];
	char controller_id[160];
	bool accelerometer;
	/* Key bound to each action, -1 when the action is unassigned or bound
	 * to an axis on this controller. */
	int mapped_codes[sizeof(bindings) / sizeof(bindings[0])];
	struct abs_binding abs_bindings[sizeof(bindings) / sizeof(bindings[0])];
	/* Rumble target (FF_RUMBLE): the effects of its player's game gamepad,
	 * uploaded on the first play (-1 = not yet); every reopen resets them. */
	bool ff_rumble;
	int ff_player;
	int ff_ids[VPAD_FF_EFFECTS];
	unsigned int ff_gen[VPAD_FF_EFFECTS];
	int left_deadzone_percent;
	int right_deadzone_percent;
	unsigned long abs_bits[NBITS(ABS_MAX + 1)];
	struct input_absinfo absinfo[ABS_MAX + 1];
	/* Key state as last read (EV_KEY 0/1), and true from a SYN_DROPPED
	 * until its SYN_REPORT: the kernel discarded events (this client fell
	 * behind), so the state is read back and the differences replayed
	 * (a lost release used to leave a button or direction held: the game
	 * kept moving, menus kept scrolling; user report 2026-10-21). */
	unsigned long keys[NBITS(KEY_MAX + 1)];
	bool dropping;

	/*
	 * Navigation is described exclusively through Linux input semantics,
	 * never controller names: the left stick axes come from the active
	 * user's controller mapping (default ABS_X/ABS_Y).
	 */
	struct nav_axis abs_x;
	struct nav_axis abs_y;
};

enum client_role {
	CLIENT_ROLE_GENERIC = 0,
	CLIENT_ROLE_HOME,
	CLIENT_ROLE_QUICK_MENU,
	CLIENT_ROLE_CONTROLLERS,
};

struct client {
	int fd;
	bool subscribed;
	/* This connection switched game gamepads on (Emulation Service);
	 * they are switched off when it closes. */
	bool owns_gamepads;
	/* This connection switched Web Mode input on (nuubos-webd). */
	bool owns_web;
	/* The gamepad owner takes the screenshot chord itself (SCREENSHOTS
	 * OWN: the Emulation Service, RetroArch's own picture of the game);
	 * otherwise inputd runs nuubos-screenshot (the screen as shown). */
	bool takes_screenshots;
	enum client_role role;
	char buf[MAX_LINE];
	size_t used;
};

static struct input_dev inputs[MAX_INPUTS];
static size_t input_count;
static struct client clients[MAX_CLIENTS];
static bool menu_open;
static bool settings_open;
static volatile sig_atomic_t stop_requested;
static volatile sig_atomic_t reload_requested;
static int service_lock_fd = -1;

static unsigned long long key_event_count;
static unsigned long long mapped_press_count;
static int last_code = -1;
static int last_value = -1;
static char last_action[64] = "none";
static char last_device[128] = "none";
/* Controller of the last key event (the one that opened the Quick Menu):
 * its NDS stylus control is in STATUS for the Quick Menu's Stylus row. */
static char last_controller[160] = "";
static FILE *log_file;
static char repeat_action[32];
static long long repeat_next_ms;
static char raw_capture_controller[160];

static void configure_input_mapping(struct input_dev *input);
static void set_gamepads(bool enabled);
static void apply_stick_poll(void);
static bool gamepads_forwarding(void);
static bool input_is_pad(const struct input_dev *input);

static void log_message(const char *fmt, ...)
{
	va_list ap;

	if (!log_file) {
		log_file = fopen(LOG_PATH, "a");
		if (log_file)
			setvbuf(log_file, NULL, _IOLBF, 0);
	}

	if (!log_file)
		return;

	/* Monotonic seconds like dmesg: input reports (ghost input after a
	 * resume, 2026-10-22) need to know how far apart events were. */
	{
		struct timespec ts;

		if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
			fprintf(log_file, "[%5lld.%03ld] ", (long long)ts.tv_sec,
				ts.tv_nsec / 1000000);
	}
	va_start(ap, fmt);
	vfprintf(log_file, fmt, ap);
	va_end(ap);

	fputc('\n', log_file);
	fflush(log_file);
}

/* Per-event lines (keys, axes, navigation repeats, hotkeys) only in
 * diagnostic mode (docs/dev/system.md): logs are off by default for
 * performance and SD wear (user decision 2026-10-22). The flag is looked
 * at every 2 s at most, so turning the mode on needs no restart. */
static bool diag_verbose(void)
{
	static long long checked_ms = -1;
	static bool active;
	struct timespec ts;
	long long now;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	now = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
	if (checked_ms < 0 || now - checked_ms >= 2000) {
		active = access("/run/nuubos/diagnostics/active", F_OK) == 0;
		checked_ms = now;
	}
	return active;
}

static void handle_signal(int sig)
{
	if (sig == SIGHUP)
		reload_requested = 1;
	else
		stop_requested = 1;
}

static bool bit_is_set(const unsigned long *bits, unsigned int bit)
{
	unsigned int word = bit / BITS_PER_LONG;
	unsigned int offset = bit % BITS_PER_LONG;

	return (bits[word] & (1UL << offset)) != 0;
}


static void sanitize_token(const char *src, char *dst, size_t dst_size)
{
	size_t used = 0;

	if (!dst || dst_size == 0)
		return;

	while (src && *src && used + 1 < dst_size) {
		unsigned char c = (unsigned char)*src++;

		if ((c >= 'a' && c <= 'z') ||
		    (c >= 'A' && c <= 'Z') ||
		    (c >= '0' && c <= '9') ||
		    c == '-' || c == '_' || c == ':' || c == '.')
			dst[used++] = (char)c;
		else
			dst[used++] = '_';
	}

	dst[used] = '\0';
}

static void read_active_user(char *out, size_t out_size)
{
	FILE *fp;

	if (!out || out_size == 0)
		return;

	snprintf(out, out_size, "default");

	fp = fopen("/run/nuubos/user/active", "r");
	if (!fp)
		return;

	if (fgets(out, (int)out_size, fp) == NULL)
		snprintf(out, out_size, "default");

	fclose(fp);

	out[strcspn(out, "\r\n")] = '\0';
	if (out[0] == '\0')
		snprintf(out, out_size, "default");
}

static void controller_mapping_path(const char *controller_id,
				    char *out, size_t out_size)
{
	char user[128];
	char encoded[321];
	size_t i;
	size_t used = 0;

	read_active_user(user, sizeof(user));

	for (i = 0; controller_id && controller_id[i] != '\0' &&
	     used + 2 < sizeof(encoded); i++) {
		unsigned char c = (unsigned char)controller_id[i];
		static const char hex[] = "0123456789abcdef";

		encoded[used++] = hex[c >> 4];
		encoded[used++] = hex[c & 0x0f];
	}
	encoded[used] = '\0';

	snprintf(out, out_size,
		 "/state/users/%s/controllers/%s.conf",
		 user, encoded[0] ? encoded : "default");
}

static void compute_controller_id(int fd, const char *name,
				  char *out, size_t out_size)
{
	struct input_id id;
	char uniq[128];
	char safe_name[128];

	if (strcmp(name, "adc-joystick") == 0 ||
	    strcmp(name, "gpio-keys-gamepad") == 0) {
		snprintf(out, out_size, "builtin");
		return;
	}

	memset(&id, 0, sizeof(id));
	(void)ioctl(fd, EVIOCGID, &id);

	memset(uniq, 0, sizeof(uniq));
	if (ioctl(fd, EVIOCGUNIQ(sizeof(uniq)), uniq) >= 0 && uniq[0] != '\0') {
		sanitize_token(uniq, safe_name, sizeof(safe_name));
		snprintf(out, out_size, "bus%04x:%s", id.bustype, safe_name);
		return;
	}

	sanitize_token(name, safe_name, sizeof(safe_name));
	snprintf(out, out_size, "bus%04x-v%04x-p%04x:%s",
		 id.bustype, id.vendor, id.product, safe_name);
}

/* Same source format as nuubos-controllersd, which owns the mapping. */
static bool parse_mapping_source(const char *text, bool *is_key,
				 int *code, int *dir)
{
	char d;
	char tail;

	if (strcmp(text, "none") == 0) {
		*is_key = false;
		*code = -1;
		*dir = 0;
		return true;
	}
	if (sscanf(text, "abs:%d:%c%c", code, &d, &tail) == 2 &&
	    *code >= 0 && *code <= ABS_MAX) {
		*dir = d == '+' ? 1 : d == '-' ? -1 : d == '>' ? 2 : d == '<' ? -2 : 0;
		*is_key = false;
		return *dir != 0;
	}
	if ((sscanf(text, "key:%d%c", code, &tail) == 1 ||
	     sscanf(text, "%d%c", code, &tail) == 1) &&
	    *code >= 0 && *code <= KEY_MAX) {
		*is_key = true;
		*dir = 0;
		return true;
	}
	return false;
}

static void set_abs_binding(struct abs_binding *binding, int code, int dir)
{
	binding->present = code >= 0;
	binding->code = code;
	binding->dir = dir;
	binding->pressed = false;
}

static void load_controller_mapping(struct input_dev *input,
				    int stick_code[2], int stick_dir[2])
{
	char path[512];
	FILE *fp;
	char line[MAX_LINE];
	size_t i;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		const char *name = bindings[i].name;

		input->mapped_codes[i] = bindings[i].code;
		/* Pads without D-pad keys report the D-pad on hat 0. */
		if (strcmp(name, "menu_up") == 0)
			set_abs_binding(&input->abs_bindings[i], ABS_HAT0Y, -1);
		else if (strcmp(name, "menu_down") == 0)
			set_abs_binding(&input->abs_bindings[i], ABS_HAT0Y, 1);
		else if (strcmp(name, "menu_left") == 0)
			set_abs_binding(&input->abs_bindings[i], ABS_HAT0X, -1);
		else if (strcmp(name, "menu_right") == 0)
			set_abs_binding(&input->abs_bindings[i], ABS_HAT0X, 1);
		else
			set_abs_binding(&input->abs_bindings[i], -1, 0);
	}
	stick_code[0] = ABS_X;
	stick_code[1] = ABS_Y;
	stick_dir[0] = 1;
	stick_dir[1] = 1;
	input->left_deadzone_percent = 20;
	input->right_deadzone_percent = 20;

	controller_mapping_path(input->controller_id, path, sizeof(path));
	fp = fopen(path, "r");
	if (!fp)
		return;

	while (fgets(line, sizeof(line), fp)) {
		char name[64];
		char value[64];
		bool is_key;
		int code;
		int dir;

		if (sscanf(line, "LEFT_DEADZONE=%d", &code) == 1) {
			if (code >= 0 && code <= 50)
				input->left_deadzone_percent = code;
			continue;
		}
		if (sscanf(line, "RIGHT_DEADZONE=%d", &code) == 1) {
			if (code >= 0 && code <= 50)
				input->right_deadzone_percent = code;
			continue;
		}
		if (sscanf(line, "%63[^=]=%63s", name, value) != 2 ||
		    !parse_mapping_source(value, &is_key, &code, &dir))
			continue;

		if (strcmp(name, "left_x") == 0 || strcmp(name, "left_y") == 0) {
			int axis = name[5] == 'x' ? 0 : 1;

			if (is_key || dir == 2 || dir == -2)
				continue;
			stick_code[axis] = code;
			stick_dir[axis] = dir;
			continue;
		}

		/* An explicit binding replaces both default sources. */
		for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
			if (strcmp(name, bindings[i].name) != 0)
				continue;
			input->mapped_codes[i] = is_key ? code : -1;
			set_abs_binding(&input->abs_bindings[i],
					is_key ? -1 : code, dir);
			break;
		}
	}

	fclose(fp);
}

static void reload_controller_mappings(void)
{
	size_t i;

	for (i = 0; i < input_count; i++)
		configure_input_mapping(&inputs[i]);
}

static bool suppress_start_marker_present(void)
{
	return access(SUPPRESS_START_PATH, F_OK) == 0;
}

static void clear_suppress_start_marker(const char *reason)
{
	if (unlink(SUPPRESS_START_PATH) == 0 || errno == ENOENT) {
		log_message("wake-guard clear reason=%s", reason);
		return;
	}

	log_message("wake-guard clear-failed reason=%s errno=%d",
		    reason, errno);
}

static void clear_suppress_power_marker(const char *reason)
{
	if (unlink(SUPPRESS_POWER_PATH) == 0 || errno == ENOENT) {
		log_message("wake-guard power clear reason=%s", reason);
		return;
	}

	log_message("wake-guard power clear-failed reason=%s errno=%d",
		    reason, errno);
}

/*
 * Does the guard at path take this event of its key? nuubos-suspend writes
 * "awake <seconds since boot>" in the one it keeps. A press well after that is
 * a new one: a polled power key (Mini Flip) never reports the press that woke
 * the console, and the guard ate the next one.
 */
#define WAKE_GUARD_PRESS_S 1.0

static bool wake_guard_takes(const char *path, int value)
{
	struct timespec now;
	double awake, age = 0;
	bool stale;
	FILE *fp = fopen(path, "r");

	if (!fp)
		return false;
	stale = value == 1 && fscanf(fp, "awake %lf", &awake) == 1 &&
		clock_gettime(CLOCK_BOOTTIME, &now) == 0 &&
		(age = now.tv_sec + now.tv_nsec / 1e9 - awake) > WAKE_GUARD_PRESS_S;
	fclose(fp);
	if (!stale)
		return true;
	(void)unlink(path);
	log_message("wake-guard clear reason=new-press age=%.2f path=%s", age, path);
	return false;
}

static bool start_is_pressed_on_fd(int fd)
{
	unsigned long keys[NBITS(KEY_MAX + 1)];

	memset(keys, 0, sizeof(keys));

	if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0)
		return false;

	return bit_is_set(keys, BTN_START);
}

static void reconcile_start_wake_guard(void)
{
	size_t i;

	if (!suppress_start_marker_present())
		return;

	for (i = 0; i < input_count; i++) {
		if (start_is_pressed_on_fd(inputs[i].fd)) {
			log_message(
				"wake-guard active start-already-pressed path=%s name=%s",
				inputs[i].path,
				inputs[i].name);
			return;
		}
	}

	/*
	 * M2.5.3.7/v0.4 behavior: if evdev is recreated after resume and
	 * START is no longer physically down, the wake event has already been
	 * consumed by the kernel/input stack.  End the guard rather than leak
	 * suppression into the next genuine START press.
	 */
	clear_suppress_start_marker("start-not-physically-down-after-rescan");
}

static struct binding *binding_by_name(const char *name)
{
	size_t i;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (strcmp(bindings[i].name, name) == 0)
			return &bindings[i];
	}

	return NULL;
}

static const char *action_for_code(const struct input_dev *input, int code)
{
	size_t i;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (input->mapped_codes[i] == code)
			return bindings[i].name;
	}

	return NULL;
}

static void load_config_file(const char *path)
{
	FILE *fp;
	char line[MAX_LINE];

	fp = fopen(path, "r");
	if (!fp)
		return;

	while (fgets(line, sizeof(line), fp)) {
		char name[64];
		char value[64];
		char *newline;
		char *end;
		long code;
		struct binding *binding;

		newline = strchr(line, '\n');
		if (newline)
			*newline = '\0';

		if (line[0] == '#' || line[0] == '\0')
			continue;

		if (sscanf(line, "%63[^=]=%63s", name, value) != 2)
			continue;

		binding = binding_by_name(name);
		if (!binding)
			continue;

		errno = 0;
		code = strtol(value, &end, 10);

		if (errno != 0 || *value == '\0' || *end != '\0' ||
		    code < 0 || code > KEY_MAX)
			continue;

		binding->code = (int)code;
	}

	fclose(fp);
}

static void log_bindings(void)
{
	size_t i;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		log_message("binding action=%s code=%d",
			    bindings[i].name, bindings[i].code);
	}
}

static void read_active_user(char *out, size_t out_size);

/* The active user's bindings file; false without an active user. */
static bool user_config_path(char *out, size_t size, bool tmp)
{
	char user[128];

	read_active_user(user, sizeof(user));
	if (!strcmp(user, "default") || strchr(user, '/') || user[0] == '.')
		return false;
	snprintf(out, size, "/state/users/%s/%s" USER_CONFIG_NAME, user, tmp ? "." : "");
	return true;
}

static void load_bindings(void)
{
	char path[256];

	memcpy(bindings, default_bindings, sizeof(bindings));

	load_config_file(DEFAULT_CONFIG);
	load_config_file(STATE_CONFIG);
	if (user_config_path(path, sizeof(path), false))
		load_config_file(path);
	log_bindings();
}

static int persist_bindings(void)
{
	char user_path[256], user_tmp[256];
	const char *path = STATE_CONFIG, *tmp_path = STATE_CONFIG_TMP;
	struct binding device[sizeof(bindings) / sizeof(bindings[0])];
	struct binding mine[sizeof(bindings) / sizeof(bindings[0])];
	bool user = false;
	FILE *fp;
	size_t i;
	int fd;

	/* The active user's file when there is one (its folder exists),
	 * else the device's. */
	if (user_config_path(user_path, sizeof(user_path), false) &&
	    user_config_path(user_tmp, sizeof(user_tmp), true)) {
		path = user_path;
		tmp_path = user_tmp;
		user = true;
		/* The user keeps only what differs from the device's
		 * bindings, so a later device change still reaches them. */
		memcpy(mine, bindings, sizeof(mine));
		memcpy(bindings, default_bindings, sizeof(bindings));
		load_config_file(DEFAULT_CONFIG);
		load_config_file(STATE_CONFIG);
		memcpy(device, bindings, sizeof(device));
		memcpy(bindings, mine, sizeof(bindings));
	} else if (mkdir("/state/config", 0755) != 0 && errno != EEXIST) {
		return -1;
	}

	fp = fopen(tmp_path, "w");
	if (!fp)
		return -1;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (user && bindings[i].code == device[i].code)
			continue;
		if (fprintf(fp, "%s=%d\n",
			    bindings[i].name, bindings[i].code) < 0)
			goto fail;
	}

	if (fflush(fp) != 0)
		goto fail;

	fd = fileno(fp);
	if (fd >= 0 && fsync(fd) != 0)
		goto fail;

	if (fclose(fp) != 0) {
		unlink(tmp_path);
		return -1;
	}

	if (chmod(tmp_path, 0644) != 0 ||
	    rename(tmp_path, path) != 0) {
		unlink(tmp_path);
		return -1;
	}

	return 0;

fail:
	fclose(fp);
	unlink(tmp_path);
	return -1;
}

static int acquire_service_lock(bool handoff)
{
	int flags = LOCK_EX;

	service_lock_fd = open(LOCK_PATH, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (service_lock_fd < 0)
		return -1;

	if (!handoff)
		flags |= LOCK_NB;

	if (flock(service_lock_fd, flags) != 0) {
		close(service_lock_fd);
		service_lock_fd = -1;
		return -1;
	}

	return 0;
}

static int write_pidfile(void)
{
	char tmp[128];
	FILE *fp;

	snprintf(tmp, sizeof(tmp), "%s.tmp.%ld",
		 PIDFILE, (long)getpid());

	fp = fopen(tmp, "w");
	if (!fp)
		return -1;

	if (fprintf(fp, "%ld\n", (long)getpid()) < 0 ||
	    fflush(fp) != 0) {
		fclose(fp);
		unlink(tmp);
		return -1;
	}

	if (fclose(fp) != 0) {
		unlink(tmp);
		return -1;
	}

	if (rename(tmp, PIDFILE) != 0) {
		unlink(tmp);
		return -1;
	}

	return 0;
}

static void remove_own_pidfile(void)
{
	FILE *fp;
	long pid = -1;

	fp = fopen(PIDFILE, "r");
	if (!fp)
		return;

	if (fscanf(fp, "%ld", &pid) != 1)
		pid = -1;
	fclose(fp);

	if (pid == (long)getpid())
		unlink(PIDFILE);
}

static bool input_has_mapped_key(const struct input_dev *input)
{
	unsigned long bits[NBITS(KEY_MAX + 1)];
	size_t i;

	memset(bits, 0, sizeof(bits));

	if (ioctl(input->fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0)
		return false;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (input->mapped_codes[i] >= 0 &&
		    bit_is_set(bits, (unsigned int)input->mapped_codes[i]))
			return true;
	}

	return false;
}

static bool configure_nav_axis(struct input_dev *input,
			       struct nav_axis *axis,
			       int code,
			       int dir,
			       bool horizontal)
{
	const struct input_absinfo *info;
	int range;
	int flat;

	memset(axis, 0, sizeof(*axis));
	axis->code = code;
	axis->horizontal = horizontal;
	axis->inverted = dir < 0;

	if (code < 0 || code > ABS_MAX ||
	    !bit_is_set(input->abs_bits, (unsigned int)code))
		return false;

	info = &input->absinfo[code];
	range = info->maximum - info->minimum;
	if (range <= 0)
		return false;

	axis->present = true;
	axis->minimum = info->minimum;
	axis->maximum = info->maximum;
	axis->center = info->minimum + range / 2;
	axis->direction = 0;

	flat = info->flat;
	if (flat < 0)
		flat = 0;

	/*
	 * The active user's per-controller left-stick deadzone is used for
	 * Settings navigation as well. Keep a smaller release threshold for
	 * hysteresis so the stick does not chatter near the boundary.
	 */
	axis->enter_delta = (range * input->left_deadzone_percent) / 100;
	if (axis->enter_delta < flat * 2)
		axis->enter_delta = flat * 2;

	axis->release_delta = axis->enter_delta / 2;
	if (axis->release_delta < flat)
		axis->release_delta = flat;

	log_message(
		"nav-axis path=%s name=%s code=%d inverted=%d min=%d max=%d center=%d enter=%d release=%d",
		input->path,
		input->name,
		code,
		axis->inverted ? 1 : 0,
		axis->minimum,
		axis->maximum,
		axis->center,
		axis->enter_delta,
		axis->release_delta);

	return true;
}

/* Every axis is reported normalized to -100..100 around the device centre
 * from its EVIOCGABS metadata, so no client guesses ranges. */
static int normalize_abs(const struct input_dev *input, int code, int value)
{
	const struct input_absinfo *info;
	long long numerator;
	long long denominator;
	long long normalized;
	int center;

	if (code < 0 || code > ABS_MAX ||
	    !bit_is_set(input->abs_bits, (unsigned int)code))
		return value;

	info = &input->absinfo[code];
	if (info->maximum <= info->minimum)
		return 0;

	center = info->minimum + (info->maximum - info->minimum) / 2;
	numerator = (long long)value - center;
	denominator = value >= center
		? (long long)info->maximum - center
		: (long long)center - info->minimum;
	if (denominator <= 0)
		return 0;
	normalized = numerator * 100LL / denominator;
	if (normalized < -100)
		normalized = -100;
	if (normalized > 100)
		normalized = 100;
	return (int)normalized;
}

static void load_absinfo(struct input_dev *input)
{
	unsigned long props[NBITS(INPUT_PROP_MAX + 1)];
	unsigned int code;

	memset(props, 0, sizeof(props));
	if (ioctl(input->fd, EVIOCGPROP(sizeof(props)), props) >= 0)
		input->accelerometer = bit_is_set(props, INPUT_PROP_ACCELEROMETER);

	/* Motion sensors share a pad's id but are never mappable controls. */
	memset(input->abs_bits, 0, sizeof(input->abs_bits));
	if (input->accelerometer ||
	    ioctl(input->fd, EVIOCGBIT(EV_ABS, sizeof(input->abs_bits)),
		  input->abs_bits) < 0)
		return;

	for (code = 0; code <= ABS_MAX; code++) {
		if (bit_is_set(input->abs_bits, code) &&
		    ioctl(input->fd, EVIOCGABS(code), &input->absinfo[code]) < 0)
			input->abs_bits[code / BITS_PER_LONG] &=
				~(1UL << (code % BITS_PER_LONG));
	}
}

static void probe_rumble(struct input_dev *input)
{
	unsigned long ff_bits[NBITS(FF_MAX + 1)];
	size_t e;

	memset(ff_bits, 0, sizeof(ff_bits));
	input->ff_rumble = !input->accelerometer &&
			   ioctl(input->fd, EVIOCGBIT(EV_FF, sizeof(ff_bits)), ff_bits) >= 0 &&
			   bit_is_set(ff_bits, FF_RUMBLE);
	input->ff_player = 0;
	for (e = 0; e < VPAD_FF_EFFECTS; e++)
		input->ff_ids[e] = -1;
}

static void configure_input_mapping(struct input_dev *input)
{
	int stick_code[2];
	int stick_dir[2];

	load_controller_mapping(input, stick_code, stick_dir);
	(void)configure_nav_axis(input, &input->abs_x,
				 stick_code[0], stick_dir[0], true);
	(void)configure_nav_axis(input, &input->abs_y,
				 stick_code[1], stick_dir[1], false);
}

/*
 * BIND SET/RESET only update the global `bindings` table; each already-open
 * input's own `mapped_codes` cache (read by action_for_code() on every key
 * event) was derived from it once, at open/rescan time, and does not notice
 * a later change on its own (user report 2026-10-24: a bind swap persisted
 * and the hint icons updated at once through BIND GET, but physically
 * pressing the new button did nothing until inputd was restarted). Re-run
 * the same per-input setup a rescan would.
 */
static void refresh_all_controller_mappings(void)
{
	size_t i;

	for (i = 0; i < input_count; i++)
		configure_input_mapping(&inputs[i]);
}

static bool input_has_abs_binding(const struct input_dev *input)
{
	size_t i;

	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		const struct abs_binding *binding = &input->abs_bindings[i];

		if (binding->present &&
		    bit_is_set(input->abs_bits, (unsigned int)binding->code))
			return true;
	}
	return false;
}

static bool input_has_navigation_axis(const struct input_dev *input)
{
	return input->abs_x.present ||
	       input->abs_y.present ||
	       input_has_abs_binding(input);
}

static bool input_has_menu_capability(const struct input_dev *input)
{
	return input_has_mapped_key(input) ||
	       input_has_navigation_axis(input);
}

static size_t analog_navigation_device_count(void)
{
	size_t i;
	size_t count = 0;

	for (i = 0; i < input_count; i++) {
		if (input_has_navigation_axis(&inputs[i]))
			count++;
	}

	return count;
}

static size_t subscriber_count(void)
{
	size_t i;
	size_t count = 0;

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd >= 0 && clients[i].subscribed)
			count++;
	}

	return count;
}

static size_t role_subscriber_count(enum client_role role)
{
	size_t i;
	size_t count = 0;

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd >= 0 &&
		    clients[i].subscribed &&
		    clients[i].role == role)
			count++;
	}

	return count;
}

static bool lid_closed;
static void set_lid(bool closed);

static bool capture_active(void)
{
	return menu_open || settings_open;
}

static void sync_input_grab(void)
{
	size_t i;
	bool capture = capture_active();

	log_message(
		"capture-sync quick-menu=%d settings=%d capture=%d gamepads=%d inputs=%zu",
		menu_open ? 1 : 0,
		settings_open ? 1 : 0,
		capture ? 1 : 0,
		gamepads_forwarding() ? 1 : 0,
		input_count);

	for (i = 0; i < input_count; i++) {
		int rc;
		/* While a game runs every controller is grabbed: its events
		 * reach the game only through the player's game gamepad. */
		bool enabled = (capture && input_has_menu_capability(&inputs[i])) ||
			       (gamepads_forwarding() && input_is_pad(&inputs[i]));

		if (inputs[i].grabbed == enabled)
			continue;

		rc = ioctl(inputs[i].fd, EVIOCGRAB, enabled ? 1 : 0);

		log_message("grab path=%s name=%s on=%d rc=%d errno=%d",
			    inputs[i].path,
			    inputs[i].name,
			    enabled ? 1 : 0,
			    rc,
			    rc < 0 ? errno : 0);

		if (rc == 0)
			inputs[i].grabbed = enabled;
	}

	if (!capture) {
		repeat_action[0] = '\0';
		repeat_next_ms = 0;
	}
}

static void release_all_vpads(void);
static void reset_pad_navigation(void);

static void set_menu_grab(bool enabled)
{
	if (enabled != menu_open && gamepads_forwarding())
		reset_pad_navigation();
	menu_open = enabled;
	/* The Quick Menu takes the controllers: nothing stays held in the
	 * game underneath it. */
	if (enabled)
		release_all_vpads();
	sync_input_grab();
}

static void set_settings_grab(bool enabled)
{
	settings_open = enabled;
	sync_input_grab();
}

static void close_inputs(void)
{
	size_t i;

	for (i = 0; i < input_count; i++) {
		if (inputs[i].grabbed)
			(void)ioctl(inputs[i].fd, EVIOCGRAB, 0);

		close(inputs[i].fd);
	}

	input_count = 0;
}

/* An input of the last scan that is still the device at @path: the kernel
 * answers on its fd (a removed device gives ENODEV) and the node is the
 * same one. */
/*
 * A uinput device another program created (its sysfs device is under
 * /devices/virtual/input; Bluetooth pads come through uhid, under
 * /devices/virtual/misc): an output of that program, never a controller.
 * PortMaster's gptokeyb turns the game gamepad into a "Fake Keyboard" for
 * the port's window (or a fake Xbox 360 pad the port reads): grabbed here,
 * its keys reached nobody (2026-10-25, ports without controls). nuubOS's
 * own development pads ("nuubOS bench pad") stay inputs.
 */
static bool foreign_uinput(const char *event, const char *name)
{
	char link[PATH_MAX];
	char target[PATH_MAX];

	if (strncmp(name, "nuubOS ", 7) == 0)
		return false;
	snprintf(link, sizeof(link), "/sys/class/input/%s/device", event);
	if (!realpath(link, target))
		return false;
	return strncmp(target, "/sys/devices/virtual/input/", 27) == 0;
}

static bool input_still_there(const struct input_dev *input, const char *path)
{
	struct stat by_fd, by_path;
	char name[128];

	if (strcmp(input->path, path) != 0)
		return false;
	memset(name, 0, sizeof(name));
	if (ioctl(input->fd, EVIOCGNAME(sizeof(name)), name) < 0 ||
	    strcmp(name, input->name) != 0)
		return false;
	return fstat(input->fd, &by_fd) == 0 && stat(path, &by_path) == 0 &&
	       by_fd.st_rdev == by_path.st_rdev;
}

/*
 * Any node created or removed in /dev/input. Inputs still there stay open
 * with their state: closing and reopening them all lost the events of the
 * gap (a release then left a button or direction held in the game; a
 * Bluetooth device connecting or going to sleep is enough).
 */
static void rescan_inputs(void)
{
	static struct input_dev previous[MAX_INPUTS];
	size_t previous_count = input_count;
	DIR *dir;
	struct dirent *entry;
	bool restore_grab = capture_active() || gamepads_forwarding();
	size_t i;

	memcpy(previous, inputs, previous_count * sizeof(inputs[0]));
	input_count = 0;

	dir = opendir(INPUT_DIR);
	if (!dir) {
		log_message("rescan opendir failed errno=%d", errno);
		memcpy(inputs, previous, previous_count * sizeof(inputs[0]));
		input_count = previous_count;
		return;
	}

	while ((entry = readdir(dir)) != NULL && input_count < MAX_INPUTS) {
		char path[512];
		char name[128];
		bool kept = false;
		int fd;

		if (strncmp(entry->d_name, "event", 5) != 0)
			continue;

		snprintf(path, sizeof(path), "%s/%s",
			 INPUT_DIR, entry->d_name);

		for (i = 0; i < previous_count; i++) {
			if (previous[i].fd < 0 ||
			    !input_still_there(&previous[i], path))
				continue;
			inputs[input_count++] = previous[i];
			previous[i].fd = -1;
			kept = true;
			break;
		}
		if (kept)
			continue;

		/* Write access plays rumble effects (EV_FF). */
		fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) {
			log_message("open failed path=%s errno=%d",
				    path, errno);
			continue;
		}

		memset(name, 0, sizeof(name));

		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0)
			snprintf(name, sizeof(name), "unknown");

		/* Our own game gamepads and browser input are outputs,
		 * never inputs. */
		if (strncmp(name, VPAD_NAME, strlen(VPAD_NAME)) == 0 ||
		    strcmp(name, WEB_DEV_NAME) == 0 ||
		    strcmp(name, STREAM_KEYS_NAME) == 0) {
			close(fd);
			continue;
		}
		if (foreign_uinput(entry->d_name, name)) {
			log_message("input-skip path=%s name=%s (uinput output)", path, name);
			close(fd);
			continue;
		}

		memset(&inputs[input_count], 0, sizeof(inputs[input_count]));
		inputs[input_count].fd = fd;
		inputs[input_count].grabbed = false;

		snprintf(inputs[input_count].path,
			 sizeof(inputs[input_count].path), "%s", path);
		snprintf(inputs[input_count].name,
			 sizeof(inputs[input_count].name), "%s", name);
		compute_controller_id(fd, name,
				      inputs[input_count].controller_id,
				      sizeof(inputs[input_count].controller_id));
		load_absinfo(&inputs[input_count]);
		configure_input_mapping(&inputs[input_count]);
		probe_rumble(&inputs[input_count]);
		/* Keys already held when it opens are not presses seen here. */
		if (ioctl(fd, EVIOCGKEY(sizeof(inputs[input_count].keys)), inputs[input_count].keys) < 0)
			memset(inputs[input_count].keys, 0, sizeof(inputs[input_count].keys));

		log_message(
			 "input-open index=%zu path=%s name=%s id=%s key-capability=%d stick-x=%d stick-y=%d abs-bindings=%d accelerometer=%d",
			input_count, path, name,
			inputs[input_count].controller_id,
			input_has_mapped_key(&inputs[input_count]) ? 1 : 0,
			inputs[input_count].abs_x.present ? 1 : 0,
			inputs[input_count].abs_y.present ? 1 : 0,
			input_has_abs_binding(&inputs[input_count]) ? 1 : 0,
			inputs[input_count].accelerometer ? 1 : 0);

		input_count++;
	}

	closedir(dir);

	for (i = 0; i < previous_count; i++) {
		if (previous[i].fd < 0)
			continue;
		log_message("input-close path=%s name=%s", previous[i].path,
			    previous[i].name);
		if (previous[i].grabbed)
			(void)ioctl(previous[i].fd, EVIOCGRAB, 0);
		close(previous[i].fd);
	}

	log_message("rescan complete inputs=%zu", input_count);
	for (i = 0; i < input_count; i++) {
		unsigned long has[NBITS(SW_MAX + 1)] = { 0 }, now[NBITS(SW_MAX + 1)] = { 0 };

		if (ioctl(inputs[i].fd, EVIOCGBIT(EV_SW, sizeof(has)), has) >= 0 &&
		    bit_is_set(has, SW_LID) &&
		    ioctl(inputs[i].fd, EVIOCGSW(sizeof(now)), now) >= 0)
			set_lid(bit_is_set(now, SW_LID));
	}
	apply_stick_poll();

	reconcile_start_wake_guard();

	if (restore_grab)
		sync_input_grab();
}

static int write_all(int fd, const char *text)
{
	const char *p = text;
	size_t remaining = strlen(text);

	while (remaining > 0) {
		ssize_t n = write(fd, p, remaining);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}

		p += n;
		remaining -= (size_t)n;
	}

	return 0;
}

static bool action_is_navigation(const char *action)
{
	return strcmp(action, "menu_up") == 0 ||
	       strcmp(action, "menu_down") == 0 ||
	       strcmp(action, "menu_left") == 0 ||
	       strcmp(action, "menu_right") == 0 ||
	       strcmp(action, "menu_confirm") == 0 ||
	       strcmp(action, "menu_back") == 0 ||
	       strcmp(action, "face_north") == 0 ||
	       strcmp(action, "face_west") == 0 ||
	       strcmp(action, "select") == 0 ||
	       strcmp(action, "tab_prev") == 0 ||
	       strcmp(action, "tab_next") == 0 ||
	       strcmp(action, "page_prev") == 0 ||
	       strcmp(action, "page_next") == 0;
}

static bool client_wants_action(const struct client *client,
				const char *action)
{
	if (client->role == CLIENT_ROLE_CONTROLLERS)
		return false;

	if (action_is_navigation(action)) {
		if (menu_open)
			return client->role == CLIENT_ROLE_QUICK_MENU ||
			       client->role == CLIENT_ROLE_GENERIC;

		if (settings_open)
			return client->role == CLIENT_ROLE_HOME ||
			       client->role == CLIENT_ROLE_GENERIC;
	}

	if (strcmp(action, "quick_menu") == 0)
		return client->role == CLIENT_ROLE_QUICK_MENU ||
		       client->role == CLIENT_ROLE_GENERIC;

	if (strcmp(action, "settings") == 0) {
		/* Under the Quick Menu (or its keyboard) Start is its own:
		 * the keyboard's Done / Enter (user request 2026-10-27). */
		if (menu_open)
			return client->role == CLIENT_ROLE_QUICK_MENU;

		return client->role == CLIENT_ROLE_HOME ||
		       client->role == CLIENT_ROLE_GENERIC;
	}

	return true;
}

static void reconcile_capture_owners(void)
{
	if (menu_open &&
	    role_subscriber_count(CLIENT_ROLE_QUICK_MENU) == 0)
		set_menu_grab(false);

	if (settings_open &&
	    role_subscriber_count(CLIENT_ROLE_HOME) == 0)
		set_settings_grab(false);
}

static void broadcast_action_state(const char *action, const char *state)
{
	char message[128];
	size_t i;

	snprintf(message, sizeof(message),
		 "EVENT 1 %s %s\n", action, state);

	if (diag_verbose())
		log_message(
		"emit action=%s state=%s subscribers=%zu quick-menu=%d settings=%d",
		action,
		state,
		subscriber_count(),
		menu_open ? 1 : 0,
		settings_open ? 1 : 0);

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd < 0 || !clients[i].subscribed)
			continue;

		if (!client_wants_action(&clients[i], action))
			continue;

		if (write_all(clients[i].fd, message) != 0) {
			close(clients[i].fd);
			clients[i].fd = -1;
			clients[i].subscribed = false;
			clients[i].role = CLIENT_ROLE_GENERIC;
			clients[i].used = 0;
		}
	}

	reconcile_capture_owners();
}


static void broadcast_raw_event(const struct input_dev *input,
				const struct input_event *event)
{
	char message[320];
	size_t i;
	int value = event->value;

	/* Input Tester and remapping consume device-normalized EV_ABS values;
	 * the input service owns the EVIOCGABS metadata. */
	if (event->type == EV_ABS)
		value = normalize_abs(input, event->code, event->value);

	snprintf(message, sizeof(message),
		 "RAW %s %u %u %d\n",
		 input->controller_id,
		 (unsigned int)event->type,
		 (unsigned int)event->code,
		 value);

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd < 0 ||
		    !clients[i].subscribed ||
		    clients[i].role != CLIENT_ROLE_CONTROLLERS)
			continue;

		if (write_all(clients[i].fd, message) != 0) {
			close(clients[i].fd);
			clients[i].fd = -1;
			clients[i].subscribed = false;
			clients[i].role = CLIENT_ROLE_GENERIC;
			clients[i].used = 0;
		}
	}
}

static long long monotonic_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;

	return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static bool repeatable_navigation_action(const char *action)
{
	return strcmp(action, "menu_up") == 0 ||
	       strcmp(action, "menu_down") == 0 ||
	       strcmp(action, "menu_left") == 0 ||
	       strcmp(action, "menu_right") == 0;
}

static void emit_action_state(const char *action, const char *state)
{
	broadcast_action_state(action, state);

	if (!repeatable_navigation_action(action))
		return;

	if (strcmp(state, "pressed") == 0) {
		snprintf(repeat_action, sizeof(repeat_action), "%s", action);
		repeat_next_ms = monotonic_ms() + NAV_REPEAT_DELAY_MS;
	} else if (strcmp(state, "released") == 0 &&
		   strcmp(repeat_action, action) == 0) {
		repeat_action[0] = '\0';
		repeat_next_ms = 0;
	}
}

static int navigation_repeat_timeout_ms(void)
{
	long long remaining;

	if (repeat_action[0] == '\0')
		return -1;

	remaining = repeat_next_ms - monotonic_ms();
	if (remaining <= 0)
		return 0;
	if (remaining > 1000)
		return 1000;

	return (int)remaining;
}

/*
 * Thresholds on the binding's travel (0..100): a hat reports 0 or 100, an
 * analog half axis or trigger needs a deliberate press and releases with
 * hysteresis so it does not chatter.
 */
#define ABS_BINDING_PRESS 50
#define ABS_BINDING_RELEASE 30

static int abs_binding_travel(const struct abs_binding *binding, int normalized)
{
	switch (binding->dir) {
	case 1:
		return normalized;
	case -1:
		return -normalized;
	case 2:
		return (normalized + 100) / 2;
	default:
		return (100 - normalized) / 2;
	}
}

/* The device's live value of an axis, false when it cannot be read. */
static bool live_abs_value(const struct input_dev *input, int code, int *value)
{
	struct input_absinfo info;

	if (ioctl(input->fd, EVIOCGABS(code), &info) < 0)
		return false;
	*value = info.value;
	return true;
}

/*
 * Whether a navigation action is still held on some controller right now:
 * its key in the device's live key state, its axis binding or the stick's
 * navigation direction, both confirmed by the live axis value. A repeat
 * whose release never arrived (it took another route: game, Quick Menu,
 * remapping...) stops by itself instead of scrolling forever. The cached
 * direction alone is not enough: while a game owns the controllers the
 * stick's events go to the game only, so a direction set in the Quick Menu
 * stayed set after it closed and kept the menus scrolling by themselves
 * (user report 2026-10-22, CubeXX). A device that cannot be read holds
 * nothing.
 */
static bool navigation_action_held(const char *action)
{
	size_t b, i;

	for (b = 0; b < sizeof(bindings) / sizeof(bindings[0]); b++)
		if (strcmp(bindings[b].name, action) == 0)
			break;
	for (i = 0; i < input_count; i++) {
		const struct input_dev *input = &inputs[i];
		const struct nav_axis *axes[2] = { &input->abs_x, &input->abs_y };

		if (b < sizeof(bindings) / sizeof(bindings[0])) {
			int code = input->mapped_codes[b];

			if (code >= 0 && code <= KEY_MAX) {
				unsigned long keys[NBITS(KEY_MAX + 1)];

				if (ioctl(input->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0 &&
				    bit_is_set(keys, (unsigned int)code))
					return true;
			}
			if (input->abs_bindings[b].present && input->abs_bindings[b].pressed) {
				const struct abs_binding *binding = &input->abs_bindings[b];
				int value;

				if (live_abs_value(input, binding->code, &value) &&
				    abs_binding_travel(binding,
						       normalize_abs(input, binding->code, value)) >=
					    ABS_BINDING_RELEASE)
					return true;
			}
		}
		for (size_t a = 0; a < 2; a++) {
			const struct nav_axis *axis = axes[a];
			const char *held;
			int value;

			if (!axis->present || axis->direction == 0 ||
			    !live_abs_value(input, axis->code, &value))
				continue;
			if (axis->inverted)
				value = 2 * axis->center - value;
			if (axis->direction < 0 ? value >= axis->center - axis->release_delta
						: value <= axis->center + axis->release_delta)
				continue;
			if (axis->horizontal)
				held = axis->direction < 0 ? "menu_left" : "menu_right";
			else
				held = axis->direction < 0 ? "menu_up" : "menu_down";
			if (strcmp(held, action) == 0)
				return true;
		}
	}
	return false;
}

static void navigation_repeat_tick(void)
{
	long long now;

	if (repeat_action[0] == '\0')
		return;

	now = monotonic_ms();
	if (now < repeat_next_ms)
		return;

	/* With the Quick Menu closed a running game owns the controllers:
	 * nothing navigates the UI underneath it. */
	if (!navigation_action_held(repeat_action) ||
	    (gamepads_forwarding() && !menu_open)) {
		log_message("navigation-repeat stop action=%s reason=%s", repeat_action,
			    menu_open || !gamepads_forwarding() ? "not-held" : "game");
		broadcast_action_state(repeat_action, "released");
		repeat_action[0] = '\0';
		repeat_next_ms = 0;
		return;
	}

	mapped_press_count++;
	if (diag_verbose())
		log_message("navigation-repeat action=%s", repeat_action);
	snprintf(last_action, sizeof(last_action), "%s", repeat_action);
	snprintf(last_device, sizeof(last_device), "%s", "repeat-timer");
	last_value = 2;
	broadcast_action_state(repeat_action, "pressed");
	repeat_next_ms = now + NAV_REPEAT_INTERVAL_MS;
}

/*
 * The controllers change hands between a running game and the Quick Menu
 * (or a game starts or ends): from here their stick and hat events reach
 * process_nav_axis() / process_abs_binding() only while the Quick Menu is
 * open, so a direction remembered now would never see its release. Forget
 * it, and end a repeat in progress with its release to the current owner.
 */
static void reset_pad_navigation(void)
{
	size_t i, b;

	for (i = 0; i < input_count; i++) {
		if (!input_is_pad(&inputs[i]))
			continue;
		inputs[i].abs_x.direction = 0;
		inputs[i].abs_y.direction = 0;
		for (b = 0; b < sizeof(bindings) / sizeof(bindings[0]); b++)
			inputs[i].abs_bindings[b].pressed = false;
	}
	if (repeat_action[0] == '\0')
		return;
	log_message("navigation-repeat stop action=%s reason=owner-change", repeat_action);
	broadcast_action_state(repeat_action, "released");
	repeat_action[0] = '\0';
	repeat_next_ms = 0;
}

/*
 * Game gamepads (EPIC-013 controller bridge).
 *
 * nuubos-controllersd owns mappings, defaults and player assignment and
 * pushes the resolved table here (PADMAP). While the Emulation Service has
 * gamepads on, every controller is grabbed and each assigned player gets
 * one uinput "nuubOS Gamepad" with a fixed Linux gamepad layout: positional
 * face buttons, shoulders, triggers, stick clicks, Start/Select, D-pad on
 * hat 0 and both sticks. Games therefore see the user's mapping and player
 * order without knowing physical devices; the Quick Menu button stays a
 * nuubOS action and never reaches the game. While the Quick Menu is open
 * nothing is forwarded and every game input is released.
 */
enum pad_control {
	PAD_SOUTH, PAD_EAST, PAD_NORTH, PAD_WEST,
	PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
	PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3,
	PAD_START, PAD_SELECT, PAD_MODE,
	PAD_LX, PAD_LY, PAD_RX, PAD_RY,
	PAD_CONTROL_COUNT
};

#define PAD_AXIS_FIRST PAD_LX
#define PAD_AXIS_MAX 32767

struct pad_control_def {
	const char *name; /* nuubos-controllersd control id */
	int code;         /* output EV_KEY / EV_ABS code, -1 = hat or none */
};

static const struct pad_control_def pad_controls[PAD_CONTROL_COUNT] = {
	{ "menu_back", BTN_EAST },
	{ "menu_confirm", BTN_SOUTH },
	{ "face_north", BTN_NORTH },
	{ "face_west", BTN_WEST },
	{ "menu_up", -1 },
	{ "menu_down", -1 },
	{ "menu_left", -1 },
	{ "menu_right", -1 },
	{ "l1", BTN_TL },
	{ "r1", BTN_TR },
	{ "l2", BTN_TL2 },
	{ "r2", BTN_TR2 },
	{ "l3", BTN_THUMBL },
	{ "r3", BTN_THUMBR },
	{ "settings", BTN_START },
	{ "select", BTN_SELECT },
	{ "quick_menu", -1 },
	{ "left_x", ABS_X },
	{ "left_y", ABS_Y },
	{ "right_x", ABS_RX },
	{ "right_y", ABS_RY },
};

struct pad_source {
	bool is_key;
	int code; /* -1 = unassigned */
	int dir;
};

struct padmap {
	char id[160];
	int player;
	int deadzone[2];
	struct pad_source src[PAD_CONTROL_COUNT];
};

struct vpad {
	int fd;
	int player;
	bool pressed[PAD_CONTROL_COUNT];
	int axis[4];
	/* The sticks before the deadzone (LX LY RX RY), so it is applied to
	 * each stick as a whole. */
	int raw[4];
	int hat_x;
	int hat_y;
	bool dirty;
	/* Rumble effects the game uploaded (uinput FF), forwarded to the
	 * player's physical controllers; gen counts updates. */
	struct ff_effect ff[VPAD_FF_EFFECTS];
	bool ff_used[VPAD_FF_EFFECTS];
	bool ff_playing[VPAD_FF_EFFECTS];
	unsigned int ff_gen[VPAD_FF_EFFECTS];
};

static struct padmap padmaps[MAX_PADMAPS];
static size_t padmap_count;
static struct padmap padmaps_next[MAX_PADMAPS];
static size_t padmap_next_count;
static bool padmap_receiving;
static struct vpad vpads[MAX_VPADS];
static bool gamepads_on;
/* GAMEPADS ON guide (Steam Link): the pads also have BTN_MODE, which
 * Valve's app sends to the PC as the Steam button. Emulated games never
 * get it: it would renumber L3/R3 in RetroArch's and SDL's button order.
 * GAMEPADS ON menu (PortMaster's sessions, mod_nuubOS.txt maps it): the
 * same pads without Steam Link's F6 keyboard; the Quick Menu's Game Menu
 * row taps it through portsd. Only PADPRESS sends it: the physical Menu
 * button stays the Quick Menu's. */
static bool vpad_guide;
/* MENUKEY game (a port's option, Discord TraceFractal 2026-12): a short
 * press of the physical Menu button is the game's guide button, holding it
 * opens the Quick Menu. Chords work as ever. */
#define MENU_HOLD_MS 600
#define MENU_TAP_MS 100
static bool menu_key_game;
static long long menu_hold_at; /* when the held button opens the menu, 0 no */
static long long menu_tap_end; /* when the tapped guide is let go, 0 no */
static bool vpad_stream_keys;
/* PADPRESS: buttons the owner holds on player 1 on top of the controller
 * (Steam button sequences sent by nuubos-streamd). */
#define PADPRESS_MODE 0x1
#define PADPRESS_SOUTH 0x2
#define PADPRESS_NORTH 0x4
static unsigned int pad_inject;
/* PADKEY: a uinput keyboard that lives with GAMEPADS ON guide. Valve's
 * statistics chord (modifier + Y) takes its modifier from the PC's
 * controller configuration; F6 always works. The Quick Menu never takes the
 * Wayland keyboard focus, so the key reaches Valve's window under it. */
static int stream_keys_fd = -1;
/*
 * Game hotkeys (CLAUDE §18.2): the Quick Menu button is a modifier while a
 * game runs. Held with a chord control it triggers an Emulation Service
 * action; released alone it opens the Quick Menu (on release, so a chord
 * never flashes the menu).
 */
static bool hotkey_held;
static bool hotkey_used;
/* The same modifier outside games (ui_screenshot_event). */
static bool ui_mod_held, ui_mod_used, ui_mod_sent;

struct game_hotkey {
	int control; /* enum pad_control, -1 = off */
	const char *action;
};

#define GAME_HOTKEY_COUNT 9

/* Defaults; the Emulation Service sends the user's chords (HOTKEYS) when it
 * takes the gamepads, and again when the user changes them. */
static const struct game_hotkey default_game_hotkeys[GAME_HOTKEY_COUNT] = {
	{ PAD_R1, "save_state" },
	{ PAD_L1, "load_state" },
	{ PAD_UP, "slot_next" },
	{ PAD_DOWN, "slot_prev" },
	{ PAD_NORTH, "fast_forward" },
	{ PAD_START, "quit" },
	{ PAD_L2, "screenshot" },
	{ PAD_SELECT, "screen_layout" },
	{ PAD_R2, "stylus" },
};
static struct game_hotkey game_hotkeys[GAME_HOTKEY_COUNT];

/* Controls of the running game (REMAP from the gamepad owner, user request
 * 2026-10-29): the game pad control each controller control drives, -1 =
 * none. Identity outside a game's session; chords stay physical. */
static int game_remap[PAD_AXIS_FIRST];
static void reset_game_remap(void);
/* Chord controls held through an axis (hat D-pad, analog trigger): edge
 * detection while the modifier is held. */
static bool hotkey_axis_down[PAD_CONTROL_COUNT];

static bool web_on;

/* Controllers are grabbed and translated: a game or the browser runs. */
static bool gamepads_forwarding(void)
{
	return gamepads_on || web_on;
}

static bool input_is_pad(const struct input_dev *input)
{
	size_t i;

	for (i = 0; i < padmap_count; i++)
		if (strcmp(padmaps[i].id, input->controller_id) == 0)
			return true;
	return false;
}

static const struct padmap *padmap_for(const char *controller_id)
{
	size_t i;

	for (i = 0; i < padmap_count; i++)
		if (strcmp(padmaps[i].id, controller_id) == 0)
			return &padmaps[i];
	return NULL;
}

static struct vpad *vpad_for_player(int player)
{
	size_t i;

	for (i = 0; i < MAX_VPADS; i++)
		if (vpads[i].fd >= 0 && vpads[i].player == player)
			return &vpads[i];
	return NULL;
}

static void vpad_write(struct vpad *pad, int type, int code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = (unsigned short)type;
	ev.code = (unsigned short)code;
	ev.value = value;
	if (write(pad->fd, &ev, sizeof(ev)) != (ssize_t)sizeof(ev))
		log_message("vpad write failed player=%d errno=%d", pad->player, errno);
	if (type != EV_SYN)
		pad->dirty = true;
}

static void vpad_sync(struct vpad *pad)
{
	if (!pad->dirty)
		return;
	vpad_write(pad, EV_SYN, SYN_REPORT, 0);
	pad->dirty = false;
}

/*
 * Rumble: games, Moonlight and Steam Link drive the game gamepad's FF_RUMBLE
 * effects; inputd plays them on the physical controllers of that player
 * that have FF_RUMBLE (the kernel driver's force feedback, the built-in
 * motor for "builtin"). Controllers without kernel force feedback get none.
 */
/*
 * Vibration Intensity (user decision 2026-10-27, GitHub #20): rumbled's
 * per-user RUMBLE= for every controller. Light drops requests below
 * RUMBLE_LIGHT_MIN, the faint pulses some games keep sending (Crazy Taxi's
 * road feel: ~70 ms at 1/7 every 0.1-0.5 s while driving, a constant buzz
 * on the motors); strong plays everything. A former INTERNAL_RUMBLE=0
 * counts as off.
 */
enum rumble_mode { RUMBLE_OFF, RUMBLE_LIGHT, RUMBLE_STRONG };
#define RUMBLE_LIGHT_MIN 0x3333 /* 20 % */

static enum rumble_mode rumble_mode_value = RUMBLE_LIGHT;
static char rumble_mode_user[128];
static struct timespec rumble_mode_mtime;

static void input_ff_reset(struct input_dev *input);

/* Re-read when the file or the active user changes. */
static enum rumble_mode rumble_mode(void)
{
	enum rumble_mode next = RUMBLE_LIGHT;
	char user[128];
	char path[384];
	char line[128];
	char value[16];
	bool found = false;
	struct stat st;
	FILE *fp;
	size_t i;

	read_active_user(user, sizeof(user));
	snprintf(path, sizeof(path), "/state/users/%s/" INPUT_FEEDBACK_CONF, user);
	if (stat(path, &st) != 0)
		memset(&st, 0, sizeof(st));
	if (strcmp(user, rumble_mode_user) == 0 &&
	    st.st_mtim.tv_sec == rumble_mode_mtime.tv_sec &&
	    st.st_mtim.tv_nsec == rumble_mode_mtime.tv_nsec)
		return rumble_mode_value;

	snprintf(rumble_mode_user, sizeof(rumble_mode_user), "%s", user);
	rumble_mode_mtime = st.st_mtim;
	fp = fopen(path, "r");
	if (fp) {
		while (fgets(line, sizeof(line), fp)) {
			int old;

			if (sscanf(line, "RUMBLE=%15s", value) == 1) {
				found = true;
				next = !strcmp(value, "off") ? RUMBLE_OFF
				     : !strcmp(value, "strong") ? RUMBLE_STRONG : RUMBLE_LIGHT;
			} else if (!found && sscanf(line, "INTERNAL_RUMBLE=%d", &old) == 1 && old == 0) {
				next = RUMBLE_OFF;
			}
		}
		fclose(fp);
	}
	if (next != rumble_mode_value) {
		log_message("rumble mode=%s", next == RUMBLE_OFF ? "off"
			    : next == RUMBLE_STRONG ? "strong" : "light");
		/* Effects are uploaded again, filtered the new way. */
		for (i = 0; i < input_count; i++)
			if (inputs[i].ff_player)
				input_ff_reset(&inputs[i]);
		rumble_mode_value = next;
	}
	return rumble_mode_value;
}

/* The effect as the intensity plays it; false when nothing is left. */
static bool rumble_filter(struct ff_effect *effect, enum rumble_mode mode)
{
	if (mode == RUMBLE_OFF)
		return false;
	if (mode == RUMBLE_LIGHT) {
		if (effect->u.rumble.strong_magnitude < RUMBLE_LIGHT_MIN)
			effect->u.rumble.strong_magnitude = 0;
		if (effect->u.rumble.weak_magnitude < RUMBLE_LIGHT_MIN)
			effect->u.rumble.weak_magnitude = 0;
	}
	return effect->u.rumble.strong_magnitude || effect->u.rumble.weak_magnitude;
}

static bool input_is_motor(const struct input_dev *input)
{
	return strcmp(input->name, RUMBLE_MOTOR_NAME) == 0;
}

static bool rumble_target(const struct input_dev *input, int player,
			  enum rumble_mode mode)
{
	const struct padmap *map;

	if (!input->ff_rumble)
		return false;
	map = padmap_for(input_is_motor(input) ? "builtin" : input->controller_id);
	if (!map || map->player != player)
		return false;
	return mode != RUMBLE_OFF;
}

static void input_ff_write(struct input_dev *input, int id, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = EV_FF;
	ev.code = (unsigned short)id;
	ev.value = value;
	if (write(input->fd, &ev, sizeof(ev)) != (ssize_t)sizeof(ev))
		log_message("rumble write failed path=%s errno=%d", input->path, errno);
}

/* Drops the effects of the player the controller rumbled for before. */
static void input_ff_reset(struct input_dev *input)
{
	size_t e;

	for (e = 0; e < VPAD_FF_EFFECTS; e++) {
		if (input->ff_ids[e] >= 0)
			(void)ioctl(input->fd, EVIOCRMFF, input->ff_ids[e]);
		input->ff_ids[e] = -1;
	}
	input->ff_player = 0;
}

static void vpad_ff_play(struct vpad *pad, int e, int value)
{
	enum rumble_mode mode = rumble_mode();
	struct ff_effect filtered = pad->ff[e];
	bool audible = rumble_filter(&filtered, mode);
	size_t i;

	for (i = 0; i < input_count; i++) {
		struct input_dev *input = &inputs[i];
		struct ff_effect effect;

		if (value == 0 || !audible || !rumble_target(input, pad->player, mode)) {
			if (input->ff_player == pad->player && input->ff_ids[e] >= 0)
				input_ff_write(input, input->ff_ids[e], 0);
			continue;
		}
		if (input->ff_player != pad->player) {
			input_ff_reset(input);
			input->ff_player = pad->player;
			log_message("rumble target player=%d path=%s name=%s",
				    pad->player, input->path, input->name);
		}
		if (input->ff_ids[e] < 0 || input->ff_gen[e] != pad->ff_gen[e]) {
			effect = filtered;
			effect.id = (short)input->ff_ids[e];
			if (ioctl(input->fd, EVIOCSFF, &effect) < 0) {
				log_message("rumble upload failed path=%s errno=%d",
					    input->path, errno);
				continue;
			}
			input->ff_ids[e] = effect.id;
			input->ff_gen[e] = pad->ff_gen[e];
		}
		input_ff_write(input, input->ff_ids[e], value);
	}
	pad->ff_playing[e] = value != 0;
}

static void vpad_ff_erase(struct vpad *pad, int e)
{
	size_t i;

	if (e < 0 || e >= VPAD_FF_EFFECTS || !pad->ff_used[e])
		return;
	vpad_ff_play(pad, e, 0);
	for (i = 0; i < input_count; i++) {
		struct input_dev *input = &inputs[i];

		if (input->ff_player != pad->player || input->ff_ids[e] < 0)
			continue;
		(void)ioctl(input->fd, EVIOCRMFF, input->ff_ids[e]);
		input->ff_ids[e] = -1;
	}
	pad->ff_used[e] = false;
}

/* Quick Menu opened, controller lost or session end: nothing keeps rumbling. */
static void vpad_ff_stop(struct vpad *pad)
{
	int e;

	for (e = 0; e < VPAD_FF_EFFECTS; e++)
		if (pad->ff_playing[e])
			vpad_ff_play(pad, e, 0);
}

/* The game's requests on its gamepad: effect uploads/erases (the kernel
 * waits for the END ioctl) and plays. */
static void vpad_process(struct vpad *pad)
{
	struct input_event events[16];
	ssize_t n;
	size_t count;
	size_t i;

	n = read(pad->fd, events, sizeof(events));
	if (n <= 0)
		return;
	count = (size_t)n / sizeof(events[0]);

	for (i = 0; i < count; i++) {
		const struct input_event *ev = &events[i];

		if (ev->type == EV_UINPUT && ev->code == UI_FF_UPLOAD) {
			struct uinput_ff_upload up;
			int e;

			memset(&up, 0, sizeof(up));
			up.request_id = (unsigned int)ev->value;
			if (ioctl(pad->fd, UI_BEGIN_FF_UPLOAD, &up) < 0)
				continue;
			e = up.effect.id;
			if (up.effect.type == FF_RUMBLE && e >= 0 && e < VPAD_FF_EFFECTS) {
				pad->ff[e] = up.effect;
				pad->ff_used[e] = true;
				pad->ff_gen[e]++;
				up.retval = 0;
				if (pad->ff_playing[e] && !menu_open)
					vpad_ff_play(pad, e, 1);
			} else {
				up.retval = -EINVAL;
			}
			(void)ioctl(pad->fd, UI_END_FF_UPLOAD, &up);
		} else if (ev->type == EV_UINPUT && ev->code == UI_FF_ERASE) {
			struct uinput_ff_erase erase;

			memset(&erase, 0, sizeof(erase));
			erase.request_id = (unsigned int)ev->value;
			if (ioctl(pad->fd, UI_BEGIN_FF_ERASE, &erase) < 0)
				continue;
			vpad_ff_erase(pad, (int)erase.effect_id);
			erase.retval = 0;
			(void)ioctl(pad->fd, UI_END_FF_ERASE, &erase);
		} else if (ev->type == EV_FF && ev->code < VPAD_FF_EFFECTS &&
			   pad->ff_used[ev->code]) {
			/* Nothing rumbles under the Quick Menu. */
			vpad_ff_play(pad, ev->code, menu_open ? 0 : ev->value);
		}
	}
}

static int vpad_create(int player)
{
	static const int keys[] = {
		BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
		BTN_TL2, BTN_TR2, BTN_SELECT, BTN_START, BTN_THUMBL, BTN_THUMBR,
	};
	static const int axes[] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };
	struct uinput_setup setup;
	struct uinput_abs_setup abs;
	size_t i;
	int fd;

	/* Read access: the game's rumble requests (UI_FF_UPLOAD/ERASE, EV_FF). */
	fd = open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return -1;

	(void)ioctl(fd, UI_SET_EVBIT, EV_KEY);
	(void)ioctl(fd, UI_SET_EVBIT, EV_ABS);
	(void)ioctl(fd, UI_SET_EVBIT, EV_FF);
	(void)ioctl(fd, UI_SET_FFBIT, FF_RUMBLE);
	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		(void)ioctl(fd, UI_SET_KEYBIT, keys[i]);
	if (vpad_guide)
		(void)ioctl(fd, UI_SET_KEYBIT, BTN_MODE);

	memset(&abs, 0, sizeof(abs));
	abs.absinfo.minimum = -PAD_AXIS_MAX;
	abs.absinfo.maximum = PAD_AXIS_MAX;
	for (i = 0; i < sizeof(axes) / sizeof(axes[0]); i++) {
		abs.code = (unsigned short)axes[i];
		(void)ioctl(fd, UI_SET_ABSBIT, axes[i]);
		(void)ioctl(fd, UI_ABS_SETUP, &abs);
	}
	abs.absinfo.minimum = -1;
	abs.absinfo.maximum = 1;
	abs.code = ABS_HAT0X;
	(void)ioctl(fd, UI_SET_ABSBIT, ABS_HAT0X);
	(void)ioctl(fd, UI_ABS_SETUP, &abs);
	abs.code = ABS_HAT0Y;
	(void)ioctl(fd, UI_SET_ABSBIT, ABS_HAT0Y);
	(void)ioctl(fd, UI_ABS_SETUP, &abs);

	/* The product id is the player number: RetroArch reserves port N
	 * for 0000:000N, so its player order never depends on enumeration. */
	memset(&setup, 0, sizeof(setup));
	setup.id.bustype = BUS_VIRTUAL;
	setup.id.vendor = 0;
	setup.id.product = (unsigned short)player;
	setup.id.version = 1;
	setup.ff_effects_max = VPAD_FF_EFFECTS;
	snprintf(setup.name, sizeof(setup.name), "%s", VPAD_NAME);

	if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 ||
	    ioctl(fd, UI_DEV_CREATE) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

/* Releases every game input (Quick Menu opened, controller lost, end). */
static void vpad_release(struct vpad *pad)
{
	size_t c;
	int a;

	vpad_ff_stop(pad);
	for (c = 0; c < PAD_CONTROL_COUNT; c++) {
		int target = c < PAD_AXIS_FIRST ? game_remap[c] : -1;

		if (!pad->pressed[c])
			continue;
		pad->pressed[c] = false;
		if (target >= 0 && pad_controls[target].code >= 0)
			vpad_write(pad, EV_KEY, pad_controls[target].code, 0);
	}
	for (a = 0; a < 4; a++) {
		pad->raw[a] = 0;
		if (pad->axis[a] == 0)
			continue;
		pad->axis[a] = 0;
		vpad_write(pad, EV_ABS, pad_controls[PAD_AXIS_FIRST + a].code, 0);
	}
	if (pad->hat_x) {
		pad->hat_x = 0;
		vpad_write(pad, EV_ABS, ABS_HAT0X, 0);
	}
	if (pad->hat_y) {
		pad->hat_y = 0;
		vpad_write(pad, EV_ABS, ABS_HAT0Y, 0);
	}
	if (pad->player == 1 && pad_inject) {
		if ((pad_inject & PADPRESS_MODE) && vpad_guide)
			vpad_write(pad, EV_KEY, BTN_MODE, 0);
		if (pad_inject & PADPRESS_SOUTH)
			vpad_write(pad, EV_KEY, BTN_SOUTH, 0);
		if (pad_inject & PADPRESS_NORTH)
			vpad_write(pad, EV_KEY, BTN_NORTH, 0);
		pad_inject = 0;
	}
	vpad_sync(pad);
}

static void web_release(void);

static void release_all_vpads(void)
{
	size_t i;

	if (web_on)
		web_release();

	for (i = 0; i < MAX_VPADS; i++)
		if (vpads[i].fd >= 0)
			vpad_release(&vpads[i]);
}

static void destroy_vpads(void)
{
	size_t i;

	for (i = 0; i < MAX_VPADS; i++) {
		int e;

		if (vpads[i].fd < 0)
			continue;
		for (e = 0; e < VPAD_FF_EFFECTS; e++)
			vpad_ff_erase(&vpads[i], e);
		(void)ioctl(vpads[i].fd, UI_DEV_DESTROY);
		close(vpads[i].fd);
		vpads[i].fd = -1;
	}
}

/*
 * One game gamepad per assigned player, created in player order. Pads of
 * players whose controller disappeared stay, so a reconnecting controller
 * finds its player again; pads are only destroyed when gamepads go off.
 */
static void sync_vpads(void)
{
	int player;

	if (!gamepads_on)
		return;

	for (player = 1; player <= MAX_VPADS; player++) {
		bool wanted = false;
		size_t i;

		for (i = 0; i < padmap_count; i++)
			if (padmaps[i].player == player)
				wanted = true;
		if (!wanted || vpad_for_player(player))
			continue;
		for (i = 0; i < MAX_VPADS; i++) {
			if (vpads[i].fd >= 0)
				continue;
			memset(&vpads[i], 0, sizeof(vpads[i]));
			vpads[i].fd = vpad_create(player);
			vpads[i].player = player;
			log_message("vpad create player=%d fd=%d errno=%d", player,
				    vpads[i].fd, vpads[i].fd < 0 ? errno : 0);
			break;
		}
	}
}

static bool screen_off;

/* Writes the analog sticks' poll interval for the current state; only
 * when it differs (sysfs write restarts the poller). */
static void apply_stick_poll(void)
{
	int ms = gamepads_on ? STICK_POLL_GAME_MS :
		 screen_off ? STICK_POLL_SCREEN_OFF_MS : STICK_POLL_MENU_MS;
	size_t i;

	for (i = 0; i < input_count; i++) {
		const char *event = strrchr(inputs[i].path, '/');
		char attr[256], value[32] = "";
		FILE *fp;

		if (!event || strcmp(inputs[i].name, STICK_NAME) != 0)
			continue;
		snprintf(attr, sizeof(attr), "/sys/class/input%s/device/poll", event);
		fp = fopen(attr, "r");
		if (!fp)
			continue;
		if (!fgets(value, sizeof(value), fp))
			value[0] = '\0';
		fclose(fp);
		if (atoi(value) == ms)
			continue;
		fp = fopen(attr, "w");
		if (!fp)
			continue;
		fprintf(fp, "%d\n", ms);
		if (fclose(fp) == 0)
			log_message("stick poll %s %d ms", event + 1, ms);
	}
}

/* /run/nuubos/screen-off exists while the screen is off (displayctl). */
static void refresh_screen_off(void)
{
	screen_off = access(RUN_DIR "/" SCREEN_OFF_NAME, F_OK) == 0;
	apply_stick_poll();
}

static void stream_keys_set(bool enabled)
{
	struct uinput_setup setup;
	int fd;

	if (!enabled) {
		if (stream_keys_fd >= 0) {
			(void)ioctl(stream_keys_fd, UI_DEV_DESTROY);
			close(stream_keys_fd);
			stream_keys_fd = -1;
		}
		return;
	}
	if (stream_keys_fd >= 0)
		return;
	fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	(void)ioctl(fd, UI_SET_EVBIT, EV_KEY);
	(void)ioctl(fd, UI_SET_KEYBIT, KEY_F6);
	memset(&setup, 0, sizeof(setup));
	setup.id.bustype = BUS_VIRTUAL;
	setup.id.product = 0x101;
	setup.id.version = 1;
	snprintf(setup.name, sizeof(setup.name), "%s", STREAM_KEYS_NAME);
	if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
		log_message("stream keys create failed errno=%d", errno);
		close(fd);
		return;
	}
	stream_keys_fd = fd;
}

/* PADKEY <name>: one press and release on the stream keyboard. */
static void stream_key_tap(int code)
{
	struct input_event ev[4];
	int i;

	if (stream_keys_fd < 0)
		return;
	memset(ev, 0, sizeof(ev));
	for (i = 0; i < 4; i++) {
		ev[i].type = (i % 2) ? EV_SYN : EV_KEY;
		ev[i].code = (i % 2) ? SYN_REPORT : (unsigned short)code;
		ev[i].value = (i == 0) ? 1 : 0;
	}
	if (write(stream_keys_fd, ev, sizeof(ev)) != (ssize_t)sizeof(ev))
		log_message("stream keys write failed errno=%d", errno);
}

static void set_gamepads(bool enabled)
{
	if (gamepads_on == enabled)
		return;
	reset_pad_navigation();
	gamepads_on = enabled;
	pad_inject = 0;
	hotkey_held = false;
	hotkey_used = false;
	menu_key_game = false;
	menu_hold_at = menu_tap_end = 0;
	ui_mod_held = false;
	/* Every session starts with its controls as they are (REMAP). */
	reset_game_remap();
	log_message("gamepads %s", enabled ? "on" : "off");
	if (enabled)
		sync_vpads();
	else
		destroy_vpads();
	stream_keys_set(enabled && vpad_stream_keys);
	sync_input_grab();
	apply_stick_poll();
}

/* -32767..32767 around the device centre, from its EVIOCGABS range. */
static int scale_abs(const struct input_dev *input, int code, int value)
{
	const struct input_absinfo *info = &input->absinfo[code];
	long long center;
	long long span;
	long long scaled;

	if (!bit_is_set(input->abs_bits, (unsigned int)code) ||
	    info->maximum <= info->minimum)
		return 0;

	center = info->minimum + ((long long)info->maximum - info->minimum) / 2;
	span = value >= center ? info->maximum - center : center - info->minimum;
	if (span <= 0)
		return 0;
	scaled = ((long long)value - center) * PAD_AXIS_MAX / span;
	if (scaled > PAD_AXIS_MAX)
		scaled = PAD_AXIS_MAX;
	if (scaled < -PAD_AXIS_MAX)
		scaled = -PAD_AXIS_MAX;
	return (int)scaled;
}

static long long isqrt(long long v)
{
	long long r = 0, bit = 1LL << 62;

	while (bit > v)
		bit >>= 2;
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return r;
}

/*
 * Radial deadzone of one stick (GitHub #19, 2026-10-27): the deadzone is
 * a circle and the travel beyond it is rescaled along the stick's own
 * direction. The per-axis deadzone before zeroed the small axis near the
 * cardinal directions, so the stick snapped to them (PSP Zuma, any free
 * aiming); a square gate's corners are limited to full deflection.
 */
static void radial_deadzone(int x, int y, int percent, int *ox, int *oy)
{
	long long dz = (long long)PAD_AXIS_MAX * percent / 100;
	long long m = isqrt((long long)x * x + (long long)y * y);
	long long scaled;

	if (m <= dz || dz >= PAD_AXIS_MAX) {
		*ox = *oy = 0;
		return;
	}
	scaled = (m - dz) * PAD_AXIS_MAX / (PAD_AXIS_MAX - dz);
	if (scaled > PAD_AXIS_MAX)
		scaled = PAD_AXIS_MAX;
	*ox = (int)((long long)x * scaled / m);
	*oy = (int)((long long)y * scaled / m);
}

/* Held by PADPRESS on player 1 (only the buttons it can hold). */
static bool vpad_injected(const struct vpad *pad, size_t c)
{
	int code = pad_controls[c].code;

	if (pad->player != 1 || c >= PAD_AXIS_FIRST)
		return false;
	return (code == BTN_SOUTH && (pad_inject & PADPRESS_SOUTH)) ||
	       (code == BTN_NORTH && (pad_inject & PADPRESS_NORTH));
}

/* Whether a control of the controller drives the game pad control t. */
static bool vpad_out(const struct vpad *pad, int t)
{
	for (size_t c = 0; c < PAD_AXIS_FIRST; c++)
		if (game_remap[c] == t && pad->pressed[c])
			return true;
	return false;
}

/* Whether the controller itself holds the button emitted as `code`. */
static bool vpad_held(const struct vpad *pad, int code)
{
	size_t c;

	for (c = 0; c < PAD_AXIS_FIRST; c++)
		if (pad_controls[c].code == code && vpad_out(pad, (int)c))
			return true;
	return false;
}

/* Control c of the controller pressed or released: the game pad control
 * it drives (game_remap) follows every control bound to it. */
static void vpad_set_button(struct vpad *pad, size_t c, bool pressed)
{
	int t;

	if (pad->pressed[c] == pressed)
		return;
	pad->pressed[c] = pressed;
	t = c < PAD_AXIS_FIRST ? game_remap[c] : -1;
	if (t < 0)
		return;
	pressed = vpad_out(pad, t);

	if (t >= PAD_UP && t <= PAD_RIGHT) {
		int x = (vpad_out(pad, PAD_RIGHT) ? 1 : 0) - (vpad_out(pad, PAD_LEFT) ? 1 : 0);
		int y = (vpad_out(pad, PAD_DOWN) ? 1 : 0) - (vpad_out(pad, PAD_UP) ? 1 : 0);

		if (x != pad->hat_x) {
			pad->hat_x = x;
			vpad_write(pad, EV_ABS, ABS_HAT0X, x);
		}
		if (y != pad->hat_y) {
			pad->hat_y = y;
			vpad_write(pad, EV_ABS, ABS_HAT0Y, y);
		}
		return;
	}
	if (pad_controls[t].code >= 0)
		vpad_write(pad, EV_KEY, pad_controls[t].code,
			   pressed || vpad_injected(pad, (size_t)t) ? 1 : 0);
}

/* PADPRESS <hex>: the buttons player 1 holds from now on, on top of the
 * controller; 0 releases them (each one only if not physically held). */
static void set_pad_inject(unsigned int mask)
{
	struct vpad *pad = vpad_for_player(1);
	unsigned int changed = mask ^ pad_inject;

	pad_inject = mask;
	if (!pad || !changed)
		return;
	if ((changed & PADPRESS_MODE) && vpad_guide)
		vpad_write(pad, EV_KEY, BTN_MODE, (mask & PADPRESS_MODE) ? 1 : 0);
	if (changed & PADPRESS_SOUTH)
		vpad_write(pad, EV_KEY, BTN_SOUTH,
			   vpad_held(pad, BTN_SOUTH) || (mask & PADPRESS_SOUTH) ? 1 : 0);
	if (changed & PADPRESS_NORTH)
		vpad_write(pad, EV_KEY, BTN_NORTH,
			   vpad_held(pad, BTN_NORTH) || (mask & PADPRESS_NORTH) ? 1 : 0);
	vpad_sync(pad);
}

static void emit_action_state(const char *action, const char *state);

/* Hotkey actions go to the connection that owns the game gamepads (the
 * Emulation Service), the same API the Quick Menu uses. */
static void send_game_hotkey(const char *action)
{
	char message[64];
	size_t i;

	snprintf(message, sizeof(message), "HOTKEY %s\n", action);
	if (diag_verbose())
		log_message("game-hotkey action=%s", action);
	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd < 0 || !clients[i].owns_gamepads)
			continue;
		(void)write_all(clients[i].fd, message);
	}
}

/* The screen as shown, into the active profile's screenshots folder
 * (nuubos-screenshot posts the same notification as a game screenshot).
 * Detached: a double fork, so no child is left to reap. At most one a
 * second. */
static void run_screenshot(void)
{
	static struct timespec last;
	struct timespec now;
	pid_t pid;

	clock_gettime(CLOCK_MONOTONIC, &now);
	if (last.tv_sec && (now.tv_sec - last.tv_sec) * 1000 +
	    (now.tv_nsec - last.tv_nsec) / 1000000 < 1000)
		return;
	last = now;
	if (diag_verbose())
		log_message("screenshot: nuubos-screenshot");
	pid = fork();
	if (pid == 0) {
		if (fork() == 0) {
			setsid();
			execl("/usr/bin/nuubos-screenshot", "nuubos-screenshot", (char *)NULL);
			_exit(127);
		}
		_exit(0);
	}
	if (pid > 0)
		(void)waitpid(pid, NULL, 0);
	else
		log_message("screenshot: fork failed: %s", strerror(errno));
}

/* The screenshot chord: to the gamepad owner when it takes screenshots
 * itself (games), otherwise the screen as shown. */
static void screenshot_hotkey(void)
{
	size_t i;

	for (i = 0; i < MAX_CLIENTS; i++)
		if (clients[i].fd >= 0 && clients[i].owns_gamepads && clients[i].takes_screenshots) {
			send_game_hotkey("screenshot");
			return;
		}
	run_screenshot();
}

/* The Quick Menu button of a game controller. Returns true if consumed. */
static bool game_modifier_event(const struct input_dev *input,
				const struct input_event *ev)
{
	const struct padmap *map = padmap_for(input->controller_id);
	const struct pad_source *src;

	if (!map || ev->type != EV_KEY)
		return false;
	src = &map->src[PAD_MODE];
	if (!src->is_key || src->code != ev->code)
		return false;

	if (ev->value == 1) {
		hotkey_held = true;
		hotkey_used = false;
		memset(hotkey_axis_down, 0, sizeof(hotkey_axis_down));
		release_all_vpads();
		menu_hold_at = menu_key_game && vpad_guide ? monotonic_ms() + MENU_HOLD_MS : 0;
	} else if (ev->value == 0 && hotkey_held) {
		hotkey_held = false;
		menu_hold_at = 0;
		if (!hotkey_used && menu_key_game && vpad_guide) {
			mapped_press_count++;
			set_pad_inject(pad_inject | PADPRESS_MODE);
			menu_tap_end = monotonic_ms() + MENU_TAP_MS;
		} else if (!hotkey_used) {
			mapped_press_count++;
			emit_action_state("quick_menu", "pressed");
			emit_action_state("quick_menu", "released");
		}
	}
	return true;
}

/* Milliseconds to the next step of the Menu button in MENUKEY game, -1 none. */
static int menu_key_timeout_ms(void)
{
	long long at = menu_hold_at && (!menu_tap_end || menu_hold_at < menu_tap_end) ?
		       menu_hold_at : menu_tap_end;
	long long left;

	if (!at)
		return -1;
	left = at - monotonic_ms();
	return left <= 0 ? 0 : (int)left;
}

static void menu_key_tick(void)
{
	long long now;

	if (!menu_hold_at && !menu_tap_end)
		return;
	now = monotonic_ms();
	if (menu_tap_end && now >= menu_tap_end) {
		menu_tap_end = 0;
		set_pad_inject(pad_inject & ~(unsigned int)PADPRESS_MODE);
	}
	if (menu_hold_at && now >= menu_hold_at) {
		menu_hold_at = 0;
		if (hotkey_held && !hotkey_used && !menu_open) {
			/* The menu gets the release: nothing stays held. */
			hotkey_held = false;
			mapped_press_count++;
			emit_action_state("quick_menu", "pressed");
			emit_action_state("quick_menu", "released");
		}
	}
}

/* "stylus <control>": the control of this controller that moves the
 * stylus cursor (Nintendo DS touch screen): the right stick, else the left
 * stick, else the D-pad. */
static const char *stylus_hotkey(const struct padmap *map)
{
	if (map->src[PAD_RX].code >= 0 && map->src[PAD_RY].code >= 0)
		return "stylus right";
	if (map->src[PAD_LX].code >= 0 && map->src[PAD_LY].code >= 0)
		return "stylus left";
	return "stylus dpad";
}

/* While the modifier is held, game controls are chords and never reach the
 * game. Returns true if consumed. */
static bool game_hotkey_event(const struct input_dev *input,
			      const struct input_event *ev)
{
	const struct padmap *map = padmap_for(input->controller_id);
	size_t i;

	if (!hotkey_held || !map)
		return false;
	if (ev->type != EV_KEY && ev->type != EV_ABS)
		return true;
	for (i = 0; i < GAME_HOTKEY_COUNT; i++) {
		int c = game_hotkeys[i].control;
		const struct pad_source *src = c < 0 ? NULL : &map->src[c];
		bool fire = false;

		if (!src) /* off */
			continue;

		/* Browser and terminal: only Quit closes them like a game
		 * (and the screenshot chord works everywhere). */
		if (web_on && strcmp(game_hotkeys[i].action, "quit") != 0 &&
		    strcmp(game_hotkeys[i].action, "screenshot") != 0)
			continue;
		if (src->code < 0 || src->code != ev->code)
			continue;
		if (ev->type == EV_KEY && src->is_key) {
			fire = ev->value == 1;
		} else if (ev->type == EV_ABS && !src->is_key) {
			/* Same thresholds as a half axis bound to a button. */
			int n = normalize_abs(input, ev->code, ev->value);
			int travel = src->dir == 1 ? n : src->dir == -1 ? -n :
				     src->dir == 2 ? (n + 100) / 2 : (100 - n) / 2;
			bool down = hotkey_axis_down[c] ? travel >= 30 : travel >= 50;

			fire = down && !hotkey_axis_down[c];
			hotkey_axis_down[c] = down;
		}
		if (fire) {
			hotkey_used = true;
			if (!strcmp(game_hotkeys[i].action, "stylus"))
				send_game_hotkey(stylus_hotkey(map));
			else if (!strcmp(game_hotkeys[i].action, "screenshot"))
				screenshot_hotkey();
			else
				send_game_hotkey(game_hotkeys[i].action);
		}
	}
	return true;
}

static void reset_game_hotkeys(void)
{
	memcpy(game_hotkeys, default_game_hotkeys, sizeof(game_hotkeys));
}

/* HOTKEYS <action>=<control> ...: the user's chords from the gamepad owner.
 * Controls are nuubos-controllersd ids, or off; unknown words are ignored. */
static void set_game_hotkeys(const char *spec)
{
	char copy[512];
	char *save = NULL;

	reset_game_hotkeys();
	snprintf(copy, sizeof(copy), "%s", spec);
	for (char *item = strtok_r(copy, " ", &save); item; item = strtok_r(NULL, " ", &save)) {
		char *eq = strchr(item, '=');

		if (!eq)
			continue;
		*eq++ = '\0';
		for (size_t i = 0; i < GAME_HOTKEY_COUNT; i++) {
			if (strcmp(game_hotkeys[i].action, item) != 0)
				continue;
			if (strcmp(eq, "off") == 0)
				game_hotkeys[i].control = -1;
			for (int c = 0; c < PAD_AXIS_FIRST; c++)
				if (c != PAD_MODE && strcmp(pad_controls[c].name, eq) == 0)
					game_hotkeys[i].control = c;
		}
	}
	log_message("game-hotkeys %s", spec);
}

static int pad_control_named(const char *name)
{
	for (int c = 0; c < PAD_AXIS_FIRST; c++)
		if (c != PAD_MODE && strcmp(pad_controls[c].name, name) == 0)
			return c;
	return -2;
}

static void reset_game_remap(void)
{
	for (int c = 0; c < PAD_AXIS_FIRST; c++)
		game_remap[c] = c == PAD_MODE ? -1 : c;
}

/* REMAP <control>:<target|none>,...: the game's Controls from the gamepad
 * owner; nothing listed = every control is itself. Held buttons are
 * released first (their targets change). */
static void set_game_remap(const char *spec)
{
	char copy[512];
	char *save = NULL;

	release_all_vpads();
	reset_game_remap();
	snprintf(copy, sizeof(copy), "%s", spec);
	for (char *item = strtok_r(copy, ", ", &save); item; item = strtok_r(NULL, ", ", &save)) {
		char *colon = strchr(item, ':');
		int c, target;

		if (!colon)
			continue;
		*colon++ = '\0';
		c = pad_control_named(item);
		target = strcmp(colon, "none") ? pad_control_named(colon) : -1;
		if (c >= 0 && target >= -1)
			game_remap[c] = target;
	}
	log_message("game-remap %s", spec);
}

/*
 * Routes one physical event to the player's game gamepad. Returns true
 * when the event belongs to a game control (consumed); the Quick Menu
 * control and unmapped inputs fall through to the nuubOS action path.
 */
static bool forward_game_event(const struct input_dev *input,
			       const struct input_event *ev)
{
	const struct padmap *map;
	struct vpad *pad;
	bool consumed = false;
	size_t c;

	if (ev->type != EV_KEY && ev->type != EV_ABS)
		return false;
	map = padmap_for(input->controller_id);
	if (!map)
		return false;
	pad = vpad_for_player(map->player);

	for (c = 0; c < PAD_CONTROL_COUNT; c++) {
		const struct pad_source *src = &map->src[c];

		if (src->code < 0 || src->code != ev->code ||
		    src->is_key != (ev->type == EV_KEY))
			continue;
		if (c == PAD_MODE)
			return false;
		consumed = true;
		if (!pad)
			continue;

		if (ev->type == EV_KEY) {
			if (ev->value != 2 && c < PAD_AXIS_FIRST)
				vpad_set_button(pad, c, ev->value != 0);
			continue;
		}

		if (c >= PAD_AXIS_FIRST) {
			int value = scale_abs(input, ev->code, ev->value);
			int a = (int)(c - PAD_AXIS_FIRST);

			if (src->dir == 2)
				value = (value + PAD_AXIS_MAX) / 2;
			else if (src->dir == -2)
				value = (PAD_AXIS_MAX - value) / 2;
			else if (src->dir < 0)
				value = -value;
			{
				int s = a & ~1, out[2];

				pad->raw[a] = value;
				radial_deadzone(pad->raw[s], pad->raw[s + 1], map->deadzone[a / 2],
						&out[0], &out[1]);
				for (int k = 0; k < 2; k++)
					if (out[k] != pad->axis[s + k]) {
						pad->axis[s + k] = out[k];
						vpad_write(pad, EV_ABS, pad_controls[PAD_AXIS_FIRST + s + k].code, out[k]);
					}
			}
		} else {
			/* Half axis or trigger bound to a button/D-pad. */
			int n = normalize_abs(input, ev->code, ev->value);
			int travel = src->dir == 1 ? n : src->dir == -1 ? -n :
				     src->dir == 2 ? (n + 100) / 2 : (100 - n) / 2;
			bool pressed = pad->pressed[c] ? travel >= 30 : travel >= 50;

			vpad_set_button(pad, c, pressed);
		}
	}
	return consumed;
}


/*
 * Web Mode (EPIC-030). While nuubos-webd holds WEB ON, every controller is
 * grabbed as for a game but drives one uinput "nuubOS Web Input" keyboard
 * and pointer for the browser, following the user's mapping: D-pad = arrow
 * keys (WebKit spatial navigation), confirm = Enter, back = history back
 * (Alt+Left), north = pointer click, west = Escape, L1/R1 = Page Up/Down,
 * Start/Select = Tab/Shift+Tab, left stick = pointer, right stick =
 * scroll. L2/R2/L3 zoom through nuubos-webd (HOTKEY zoom_out|zoom_in|
 * zoom_reset: Ctrl+= depends on the keyboard layout). Only layout-neutral
 * keys are sent; text goes through the Quick Menu input method. The Quick
 * Menu button opens the Quick Menu on release. Sticks are sampled by a
 * timer that exists only while one is deflected.
 */
#define WEB_TICK_MS 16
#define WEB_POINTER_MAX 12 /* px per tick at full deflection */
#define WEB_SCROLL_MAX 90  /* hi-res wheel units (120 = one notch) per tick */

struct web_key {
	int mod;
	int code;
	const char *hotkey;
};

static const struct web_key web_keys[PAD_CONTROL_COUNT] = {
	[PAD_SOUTH] = { KEY_LEFTALT, KEY_LEFT, NULL },
	[PAD_EAST] = { 0, KEY_ENTER, NULL },
	[PAD_NORTH] = { 0, BTN_LEFT, NULL },
	[PAD_WEST] = { 0, KEY_ESC, NULL },
	[PAD_UP] = { 0, KEY_UP, NULL },
	[PAD_DOWN] = { 0, KEY_DOWN, NULL },
	[PAD_LEFT] = { 0, KEY_LEFT, NULL },
	[PAD_RIGHT] = { 0, KEY_RIGHT, NULL },
	[PAD_L1] = { 0, KEY_PAGEUP, NULL },
	[PAD_R1] = { 0, KEY_PAGEDOWN, NULL },
	[PAD_L2] = { 0, 0, "zoom_out" },
	[PAD_R2] = { 0, 0, "zoom_in" },
	[PAD_L3] = { 0, 0, "zoom_reset" },
	[PAD_START] = { 0, KEY_TAB, NULL },
	[PAD_SELECT] = { KEY_LEFTSHIFT, KEY_TAB, NULL },
};

/* Terminal (nuubos-termd holds TERMINAL ON; user decision 2026-10-27):
 * the same keyboard device with terminal keys. Confirm = Enter, back =
 * Escape, north = the on-screen keyboard (HOTKEY keyboard to termd), west
 * = Tab, D-pad = arrows, L1/R1 = scrollback (foot Shift+Page Up/Down),
 * L2/R2/L3 = text size (Ctrl+keypad -, +, 0: layout-neutral), Select =
 * Ctrl+C. Right stick = scrollback wheel; no pointer. */
static const struct web_key term_keys[PAD_CONTROL_COUNT] = {
	[PAD_SOUTH] = { 0, KEY_ESC, NULL },
	[PAD_EAST] = { 0, KEY_ENTER, NULL },
	[PAD_NORTH] = { 0, 0, "keyboard" },
	[PAD_WEST] = { 0, KEY_TAB, NULL },
	[PAD_UP] = { 0, KEY_UP, NULL },
	[PAD_DOWN] = { 0, KEY_DOWN, NULL },
	[PAD_LEFT] = { 0, KEY_LEFT, NULL },
	[PAD_RIGHT] = { 0, KEY_RIGHT, NULL },
	[PAD_L1] = { KEY_LEFTSHIFT, KEY_PAGEUP, NULL },
	[PAD_R1] = { KEY_LEFTSHIFT, KEY_PAGEDOWN, NULL },
	[PAD_L2] = { KEY_LEFTCTRL, KEY_KPMINUS, NULL },
	[PAD_R2] = { KEY_LEFTCTRL, KEY_KPPLUS, NULL },
	[PAD_L3] = { KEY_LEFTCTRL, KEY_KP0, NULL },
	[PAD_SELECT] = { KEY_LEFTCTRL, KEY_C, NULL },
};

/* The key table of the mode that owns the device. */
static const struct web_key *web_map = web_keys;
static bool web_terminal;

static int web_fd = -1;
static bool web_pressed[PAD_CONTROL_COUNT];
static int web_axis[4];  /* -100..100 after deadzone: LX LY RX RY */
static int web_raw[4];   /* before the (radial) deadzone */
static int web_rest[4];  /* sub-unit remainders (x1000) */
static long long web_next_ms;

static void web_write(int type, int code, int value)
{
	struct input_event ev;

	if (web_fd < 0)
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = (unsigned short)type;
	ev.code = (unsigned short)code;
	ev.value = value;
	if (write(web_fd, &ev, sizeof(ev)) != (ssize_t)sizeof(ev))
		log_message("web write failed errno=%d", errno);
}

static int web_create(void)
{
	struct uinput_setup setup;
	size_t c;
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return -1;
	(void)ioctl(fd, UI_SET_EVBIT, EV_KEY);
	(void)ioctl(fd, UI_SET_EVBIT, EV_REL);
	for (c = 0; c < PAD_CONTROL_COUNT; c++) {
		if (web_map[c].mod)
			(void)ioctl(fd, UI_SET_KEYBIT, web_map[c].mod);
		if (web_map[c].code)
			(void)ioctl(fd, UI_SET_KEYBIT, web_map[c].code);
	}
	(void)ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
	(void)ioctl(fd, UI_SET_RELBIT, REL_X);
	(void)ioctl(fd, UI_SET_RELBIT, REL_Y);
	(void)ioctl(fd, UI_SET_RELBIT, REL_WHEEL);
	(void)ioctl(fd, UI_SET_RELBIT, REL_HWHEEL);
	(void)ioctl(fd, UI_SET_RELBIT, REL_WHEEL_HI_RES);
	(void)ioctl(fd, UI_SET_RELBIT, REL_HWHEEL_HI_RES);

	memset(&setup, 0, sizeof(setup));
	setup.id.bustype = BUS_VIRTUAL;
	setup.id.vendor = 0;
	setup.id.product = 0x100;
	setup.id.version = 1;
	snprintf(setup.name, sizeof(setup.name), "%s", WEB_DEV_NAME);
	if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static void web_set_button(size_t c, bool pressed)
{
	const struct web_key *k = &web_map[c];

	if (web_pressed[c] == pressed)
		return;
	web_pressed[c] = pressed;
	if (k->hotkey) {
		if (pressed)
			send_game_hotkey(k->hotkey);
		return;
	}
	if (!k->code)
		return;
	if (pressed) {
		if (k->mod)
			web_write(EV_KEY, k->mod, 1);
		web_write(EV_KEY, k->code, 1);
	} else {
		web_write(EV_KEY, k->code, 0);
		if (k->mod)
			web_write(EV_KEY, k->mod, 0);
	}
	web_write(EV_SYN, SYN_REPORT, 0);
}

static bool web_sticks_active(void)
{
	return web_axis[0] || web_axis[1] || web_axis[2] || web_axis[3];
}

/* Releases everything held (Quick Menu opened, mapping changed, end). */
static void web_release(void)
{
	size_t c;

	for (c = 0; c < PAD_CONTROL_COUNT; c++)
		web_set_button(c, false);
	memset(web_axis, 0, sizeof(web_axis));
	memset(web_raw, 0, sizeof(web_raw));
	memset(web_rest, 0, sizeof(web_rest));
}

static void set_web(bool enabled, bool terminal)
{
	if (web_on == enabled)
		return;
	reset_pad_navigation();
	web_on = enabled;
	hotkey_held = false;
	hotkey_used = false;
	ui_mod_held = false;
	if (enabled) {
		web_terminal = terminal;
		web_map = terminal ? term_keys : web_keys;
		web_fd = web_create();
		log_message("%s on fd=%d errno=%d", terminal ? "terminal" : "web", web_fd, web_fd < 0 ? errno : 0);
	} else {
		web_release();
		if (web_fd >= 0) {
			(void)ioctl(web_fd, UI_DEV_DESTROY);
			close(web_fd);
		}
		web_fd = -1;
		log_message("web off");
	}
	sync_input_grab();
}

/* Quadratic response: fine control near the centre, speed at the edge. */
static int web_motion(int a, int max)
{
	long long v = web_axis[a];
	long long scaled = v * (v < 0 ? -v : v) * max / 10; /* x1000 units */
	long long total = scaled + web_rest[a];
	int units = (int)(total / 1000);

	web_rest[a] = (int)(total % 1000);
	return units;
}

static void web_tick(void)
{
	int dx, dy, sx, sy;

	if (!web_on || menu_open || !web_sticks_active() || monotonic_ms() < web_next_ms)
		return;
	web_next_ms = monotonic_ms() + WEB_TICK_MS;
	dx = web_terminal ? 0 : web_motion(0, WEB_POINTER_MAX);
	dy = web_terminal ? 0 : web_motion(1, WEB_POINTER_MAX);
	sx = web_motion(2, WEB_SCROLL_MAX);
	sy = web_motion(3, WEB_SCROLL_MAX);
	if (dx)
		web_write(EV_REL, REL_X, dx);
	if (dy)
		web_write(EV_REL, REL_Y, dy);
	/* Wheel: positive = up, the stick pushed up is negative. */
	if (sy)
		web_write(EV_REL, REL_WHEEL_HI_RES, -sy);
	if (sx)
		web_write(EV_REL, REL_HWHEEL_HI_RES, sx);
	if (dx || dy || sx || sy)
		web_write(EV_SYN, SYN_REPORT, 0);
}

static int web_timeout_ms(void)
{
	long long left;

	if (!web_on || menu_open || !web_sticks_active())
		return -1;
	left = web_next_ms - monotonic_ms();
	return left <= 0 ? 0 : (int)left;
}

/* One physical event of a controller in Web Mode. Returns true when it is
 * a browser control (consumed); the Quick Menu control falls through. */
static bool forward_web_event(const struct input_dev *input,
			      const struct input_event *ev)
{
	const struct padmap *map;
	bool consumed = false;
	size_t c;

	if (ev->type != EV_KEY && ev->type != EV_ABS)
		return false;
	map = padmap_for(input->controller_id);
	if (!map)
		return false;

	for (c = 0; c < PAD_CONTROL_COUNT; c++) {
		const struct pad_source *src = &map->src[c];

		if (src->code < 0 || src->code != ev->code ||
		    src->is_key != (ev->type == EV_KEY))
			continue;
		if (c == PAD_MODE)
			return false;
		consumed = true;

		if (ev->type == EV_KEY) {
			if (ev->value != 2 && c < PAD_AXIS_FIRST)
				web_set_button(c, ev->value != 0);
			continue;
		}
		if (c >= PAD_AXIS_FIRST) {
			int value = scale_abs(input, ev->code, ev->value);
			int a = (int)(c - PAD_AXIS_FIRST);
			bool was_active = web_sticks_active();

			if (src->dir == 2)
				value = (value + PAD_AXIS_MAX) / 2;
			else if (src->dir == -2)
				value = (PAD_AXIS_MAX - value) / 2;
			else if (src->dir < 0)
				value = -value;
			{
				int s = a & ~1, out[2];

				web_raw[a] = value;
				radial_deadzone(web_raw[s], web_raw[s + 1], map->deadzone[a / 2], &out[0], &out[1]);
				for (int k = 0; k < 2; k++) {
					web_axis[s + k] = (int)((long long)out[k] * 100 / PAD_AXIS_MAX);
					if (!web_axis[s + k])
						web_rest[s + k] = 0;
				}
			}
			if (!was_active && web_sticks_active())
				web_next_ms = monotonic_ms();
		} else {
			int n = normalize_abs(input, ev->code, ev->value);
			int travel = src->dir == 1 ? n : src->dir == -1 ? -n :
				     src->dir == 2 ? (n + 100) / 2 : (100 - n) / 2;

			web_set_button(c, web_pressed[c] ? travel >= 30 : travel >= 50);
		}
	}
	return consumed;
}

static void flush_vpads(void)
{
	size_t i;

	for (i = 0; i < MAX_VPADS; i++)
		if (vpads[i].fd >= 0)
			vpad_sync(&vpads[i]);
}

/* PADMAP <controller-id> player=<n> left_deadzone=<n> right_deadzone=<n>
 * <control>=<source> ... (nuubos-controllersd format) */
static bool parse_padmap(const char *line, struct padmap *map)
{
	char copy[MAX_LINE];
	char *save = NULL;
	char *token;
	size_t c;

	memset(map, 0, sizeof(*map));
	for (c = 0; c < PAD_CONTROL_COUNT; c++)
		map->src[c].code = -1;
	map->deadzone[0] = 20;
	map->deadzone[1] = 20;

	snprintf(copy, sizeof(copy), "%s", line);
	token = strtok_r(copy, " ", &save);
	if (!token)
		return false;
	snprintf(map->id, sizeof(map->id), "%s", token);

	while ((token = strtok_r(NULL, " ", &save)) != NULL) {
		char *value = strchr(token, '=');
		bool is_key;
		int code;
		int dir;

		if (!value)
			continue;
		*value++ = '\0';
		if (strcmp(token, "player") == 0) {
			map->player = atoi(value);
			continue;
		}
		if (strcmp(token, "left_deadzone") == 0 ||
		    strcmp(token, "right_deadzone") == 0) {
			int percent = atoi(value);

			if (percent >= 0 && percent <= 50)
				map->deadzone[token[0] == 'l' ? 0 : 1] = percent;
			continue;
		}
		for (c = 0; c < PAD_CONTROL_COUNT; c++) {
			if (strcmp(token, pad_controls[c].name) != 0)
				continue;
			if (parse_mapping_source(value, &is_key, &code, &dir)) {
				map->src[c].is_key = is_key;
				map->src[c].code = code;
				map->src[c].dir = dir;
			}
			break;
		}
	}
	return map->id[0] != '\0' && map->player >= 1 && map->player <= MAX_VPADS;
}

/*
 * After the game gamepads were released for a mapping change: what the
 * players still hold goes back on them through the new mapping. A held
 * direction used to stay released until pressed again (on the hat D-pad
 * the opposite one then looked dead; Reddit report 2026-10-21).
 */
static void replay_held_controls(void)
{
	size_t i;
	unsigned int code;

	if (!gamepads_on || web_on || menu_open || hotkey_held)
		return;
	for (i = 0; i < input_count; i++) {
		struct input_dev *input = &inputs[i];
		struct input_event ev;

		if (input->accelerometer || !input_is_pad(input))
			continue;
		memset(&ev, 0, sizeof(ev));
		ev.type = EV_KEY;
		ev.value = 1;
		for (code = 0; code <= KEY_MAX; code++) {
			if (!bit_is_set(input->keys, code))
				continue;
			ev.code = (unsigned short)code;
			(void)forward_game_event(input, &ev);
		}
		ev.type = EV_ABS;
		for (code = 0; code <= ABS_MAX; code++) {
			struct input_absinfo info;

			if (!bit_is_set(input->abs_bits, code) ||
			    ioctl(input->fd, EVIOCGABS(code), &info) < 0)
				continue;
			ev.code = (unsigned short)code;
			ev.value = info.value;
			(void)forward_game_event(input, &ev);
		}
	}
	flush_vpads();
}

static void commit_padmaps(void)
{
	/* controllersd sends the whole table on every device or assignment
	 * change, often twice in a row: an identical one changes nothing. */
	bool changed = padmap_next_count != padmap_count ||
		       memcmp(padmaps, padmaps_next,
			      padmap_count * sizeof(padmaps[0])) != 0;

	memcpy(padmaps, padmaps_next, sizeof(padmaps));
	padmap_count = padmap_next_count;
	log_message("padmaps updated count=%zu changed=%d", padmap_count,
		    changed ? 1 : 0);
	if (gamepads_on || web_on) {
		/* A remapped or reassigned control must not stay held. */
		if (changed)
			release_all_vpads();
		sync_vpads();
		sync_input_grab();
		if (changed)
			replay_held_controls();
	}
}

static void status_reply(int fd)
{
	char reply[1024];

	snprintf(reply, sizeof(reply),
		 "protocol=1\n"
		 "menu_open=%d\n"
		 "settings_open=%d\n"
		 "inputs=%zu\n"
		 "subscribers=%zu\n"
		 "analog_navigation_devices=%zu\n"
		 "key_events=%llu\n"
		 "mapped_presses=%llu\n"
		 "last_code=%d\n"
		 "last_value=%d\n"
		 "last_action=%s\n"
		 "last_device=%s\n"
		 "quick_menu=%d\n"
		 "settings=%d\n"
		 "menu_up=%d\n"
		 "menu_down=%d\n"
		 "menu_left=%d\n"
		 "menu_right=%d\n"
		 "menu_confirm=%d\n"
		 "menu_back=%d\n"
		 "power=%d\n"
		 "gamepads=%d\n"
		 "menu_key=%s\n"
		 "web=%d\n"
		 "padmaps=%zu\n"
		 "stylus_control=%s\n",
		 menu_open ? 1 : 0,
		 settings_open ? 1 : 0,
		 input_count,
		 subscriber_count(),
		 analog_navigation_device_count(),
		 key_event_count,
		 mapped_press_count,
		 last_code,
		 last_value,
		 last_action,
		 last_device,
		 binding_by_name("quick_menu")->code,
		 binding_by_name("settings")->code,
		 binding_by_name("menu_up")->code,
		 binding_by_name("menu_down")->code,
		 binding_by_name("menu_left")->code,
		 binding_by_name("menu_right")->code,
		 binding_by_name("menu_confirm")->code,
		 binding_by_name("menu_back")->code,
		 binding_by_name("power")->code,
		 gamepads_on ? 1 : 0,
		 menu_key_game ? "game" : "system",
		 web_on ? 1 : 0,
		 padmap_count,
		 last_controller[0] && padmap_for(last_controller)
			 ? stylus_hotkey(padmap_for(last_controller)) + 7 : "right");

	(void)write_all(fd, reply);
}

/*
 * Current normalized value of every axis of one controller, followed by
 * RAWREADY: remapping uses it to tell a centred stick from a trigger resting
 * at one extreme before it interprets the next RAW events.
 */
static void send_raw_baseline(struct client *client, const char *controller_id)
{
	char message[256];
	size_t i;
	unsigned int code;

	for (i = 0; i < input_count; i++) {
		struct input_dev *input = &inputs[i];

		if (input->accelerometer ||
		    strcmp(input->controller_id, controller_id) != 0)
			continue;

		for (code = 0; code <= ABS_MAX; code++) {
			struct input_absinfo info;

			if (!bit_is_set(input->abs_bits, code) ||
			    ioctl(input->fd, EVIOCGABS(code), &info) < 0)
				continue;
			snprintf(message, sizeof(message), "RAWBASE %s %u %d\n",
				 controller_id, code,
				 normalize_abs(input, (int)code, info.value));
			(void)write_all(client->fd, message);
		}
	}

	snprintf(message, sizeof(message), "RAWREADY %s\n", controller_id);
	(void)write_all(client->fd, message);
}

static void handle_command(struct client *client, const char *line)
{
	char action[64];
	int code;
	struct binding *binding;

	if (strcmp(line, "SUBSCRIBE") == 0 ||
	    strcmp(line, "SUBSCRIBE GENERIC") == 0) {
		client->subscribed = true;
		client->role = CLIENT_ROLE_GENERIC;
		(void)write_all(client->fd, "OK protocol=1\n");
		return;
	}

	if (strcmp(line, "SUBSCRIBE HOME") == 0) {
		client->subscribed = true;
		client->role = CLIENT_ROLE_HOME;
		(void)write_all(client->fd, "OK protocol=1 role=home\n");
		return;
	}

	if (strcmp(line, "SUBSCRIBE QUICK_MENU") == 0) {
		client->subscribed = true;
		client->role = CLIENT_ROLE_QUICK_MENU;
		(void)write_all(client->fd, "OK protocol=1 role=quick-menu\n");
		return;
	}

	if (strcmp(line, "SUBSCRIBE CONTROLLERS") == 0) {
		client->subscribed = true;
		client->role = CLIENT_ROLE_CONTROLLERS;
		(void)write_all(client->fd, "OK protocol=1 role=controllers\n");
		return;
	}

	if (strcmp(line, "STATUS") == 0) {
		status_reply(client->fd);
		return;
	}

	/* Emulation Service: game gamepads for the lifetime of this
	 * connection (a crashed session never leaves controllers grabbed). */
	if (strcmp(line, "GAMEPADS ON") == 0 ||
	    strcmp(line, "GAMEPADS ON guide") == 0 ||
	    strcmp(line, "GAMEPADS ON menu") == 0) {
		client->owns_gamepads = true;
		if (!gamepads_on) {
			vpad_guide = line[11] != '\0';
			vpad_stream_keys = strcmp(line + 11, " guide") == 0;
		}
		set_gamepads(true);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if ((strcmp(line, "REMAP") == 0 || strncmp(line, "REMAP ", 6) == 0) && client->owns_gamepads) {
		set_game_remap(line[5] ? line + 6 : "");
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "SCREENSHOTS OWN") == 0 && client->owns_gamepads) {
		client->takes_screenshots = true;
		(void)write_all(client->fd, "OK\n");
		return;
	}

	/* From the running session, and for Home (the screenshot chord). */
	if (strncmp(line, "HOTKEYS ", 8) == 0) {
		set_game_hotkeys(line + 8);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strncmp(line, "PADPRESS ", 9) == 0 && client->owns_gamepads) {
		set_pad_inject((unsigned int)strtoul(line + 9, NULL, 16) &
			       (PADPRESS_MODE | PADPRESS_SOUTH | PADPRESS_NORTH));
		(void)write_all(client->fd, "OK\n");
		return;
	}

	/* MENUKEY game|system: whose the physical Menu button is. */
	if ((strcmp(line, "MENUKEY game") == 0 || strcmp(line, "MENUKEY system") == 0) &&
	    client->owns_gamepads) {
		menu_key_game = line[8] == 'g';
		menu_hold_at = 0;
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "PADKEY F6") == 0 && client->owns_gamepads) {
		stream_key_tap(KEY_F6);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "GAMEPADS OFF") == 0) {
		client->owns_gamepads = false;
		client->takes_screenshots = false;
		set_gamepads(false);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	/* Web Mode Service (EPIC-030): browser keyboard/pointer for the
	 * lifetime of this connection. Games and the browser never overlap. */
	if (strcmp(line, "WEB ON") == 0 || strcmp(line, "TERMINAL ON") == 0) {
		client->owns_web = true;
		client->owns_gamepads = true; /* receives the zoom/keyboard HOTKEYs */
		set_web(true, line[0] == 'T');
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "WEB OFF") == 0 || strcmp(line, "TERMINAL OFF") == 0) {
		client->owns_web = false;
		client->owns_gamepads = false;
		set_web(false, false);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	/* nuubos-controllersd: resolved mapping + player table. */
	if (strcmp(line, "PADMAP BEGIN") == 0) {
		padmap_next_count = 0;
		padmap_receiving = true;
		return;
	}

	if (strcmp(line, "PADMAP END") == 0) {
		if (padmap_receiving)
			commit_padmaps();
		padmap_receiving = false;
		return;
	}

	if (strncmp(line, "PADMAP ", 7) == 0) {
		if (padmap_receiving && padmap_next_count < MAX_PADMAPS &&
		    parse_padmap(line + 7, &padmaps_next[padmap_next_count]))
			padmap_next_count++;
		return;
	}

	/* The game's owner (emud, Menu on Sleep) opens the Quick Menu as the
	 * Quick Menu button would, only when it is not open already. */
	if (strcmp(line, "MENU SHOW") == 0 && client->owns_gamepads) {
		if (!menu_open) {
			emit_action_state("quick_menu", "pressed");
			emit_action_state("quick_menu", "released");
		}
		(void)write_all(client->fd, "OK\n");
		return;
	}
	/* TAP <action>: one press and release of a menu action, as if the
	 * button was used (the web Theme Studio's remote, nuubos-admind):
	 * routed like the real button to Home or the Quick Menu. Never while
	 * a session owns the controllers. */
	if (strncmp(line, "TAP ", 4) == 0) {
		const char *action = line + 4;

		if (gamepads_on || !(action_is_navigation(action) ||
				     strcmp(action, "quick_menu") == 0 ||
				     strcmp(action, "settings") == 0)) {
			(void)write_all(client->fd, "ERR action\n");
			return;
		}
		emit_action_state(action, "pressed");
		emit_action_state(action, "released");
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "MENU OPEN") == 0) {
		set_menu_grab(true);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "MENU CLOSE") == 0) {
		set_menu_grab(false);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "SETTINGS OPEN") == 0) {
		set_settings_grab(true);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (strcmp(line, "SETTINGS CLOSE") == 0) {
		set_settings_grab(false);
		(void)write_all(client->fd, "OK\n");
		return;
	}

	{
		char controller_id[160];
		int enabled;

		if (sscanf(line, "RAW CAPTURE %159s %d", controller_id, &enabled) == 2) {
			if (enabled)
				snprintf(raw_capture_controller,
					 sizeof(raw_capture_controller), "%s",
					 controller_id);
			else
				raw_capture_controller[0] = '\0';
			(void)write_all(client->fd, "OK\n");
			if (enabled)
				send_raw_baseline(client, controller_id);
			return;
		}
	}

	if (strcmp(line, "BIND RESET") == 0) {
		/* Reset System Settings: drop the persistent overrides and
		 * fall back to the image defaults. */
		if (unlink(STATE_CONFIG) != 0 && errno != ENOENT) {
			(void)write_all(client->fd,
					"ERR persist failed\n");
			return;
		}

		load_bindings();
		refresh_all_controller_mappings();

		if (menu_open) {
			set_menu_grab(false);
			set_menu_grab(true);
		}

		(void)write_all(client->fd, "OK\n");
		return;
	}

	if (sscanf(line, "BIND GET %63s", action) == 1) {
		binding = binding_by_name(action);

		if (!binding) {
			(void)write_all(client->fd,
					"ERR unknown action\n");
			return;
		}

		{
			char reply[64];

			snprintf(reply, sizeof(reply),
				 "%d\n", binding->code);
			(void)write_all(client->fd, reply);
		}

		return;
	}

	if (sscanf(line, "BIND SET %63s %d", action, &code) == 2) {
		binding = binding_by_name(action);

		if (!binding || code < 0 || code > KEY_MAX) {
			(void)write_all(client->fd,
					"ERR invalid binding\n");
			return;
		}

		binding->code = code;

		if (persist_bindings() != 0) {
			(void)write_all(client->fd,
					"ERR persist failed\n");
			return;
		}

		refresh_all_controller_mappings();

		if (menu_open) {
			set_menu_grab(false);
			set_menu_grab(true);
		}

		(void)write_all(client->fd, "OK\n");
		return;
	}

	(void)write_all(client->fd, "ERR unknown command\n");
}

static void process_client(struct client *client)
{
	char temp[128];
	ssize_t n;
	size_t i;

	n = read(client->fd, temp, sizeof(temp));

	if (n <= 0) {
		enum client_role role = client->role;
		bool owned_gamepads = client->owns_gamepads;
		bool owned_web = client->owns_web;

		close(client->fd);
		client->fd = -1;
		client->owns_gamepads = false;
		client->owns_web = false;
		client->takes_screenshots = false;
		client->subscribed = false;
		client->role = CLIENT_ROLE_GENERIC;
		client->used = 0;

		if (role == CLIENT_ROLE_QUICK_MENU &&
		    role_subscriber_count(CLIENT_ROLE_QUICK_MENU) == 0 &&
		    menu_open)
			set_menu_grab(false);

		if (role == CLIENT_ROLE_HOME &&
		    role_subscriber_count(CLIENT_ROLE_HOME) == 0 &&
		    settings_open)
			set_settings_grab(false);

		if (owned_web)
			set_web(false, false);
		else if (owned_gamepads)
			set_gamepads(false);

		return;
	}

	for (i = 0; i < (size_t)n; i++) {
		char c = temp[i];

		if (c == '\n') {
			client->buf[client->used] = '\0';
			handle_command(client, client->buf);
			client->used = 0;
			continue;
		}

		if (client->used + 1 < sizeof(client->buf))
			client->buf[client->used++] = c;
		else
			client->used = 0;
	}
}

static int make_server_socket(void)
{
	int fd;
	struct sockaddr_un addr;

	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;

	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;

	snprintf(addr.sun_path, sizeof(addr.sun_path),
		 "%s", SOCKET_PATH);

	unlink(SOCKET_PATH);

	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		close(fd);
		return -1;
	}

	if (chmod(SOCKET_PATH, 0660) != 0 ||
	    listen(fd, 8) != 0) {
		close(fd);
		unlink(SOCKET_PATH);
		return -1;
	}

	return fd;
}

static void accept_client(int server_fd)
{
	int fd;
	size_t i;

	fd = accept4(server_fd, NULL, NULL,
		     SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (fd < 0)
		return;

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd < 0) {
			clients[i].fd = fd;
			clients[i].subscribed = false;
			clients[i].owns_gamepads = false;
			clients[i].owns_web = false;
			clients[i].takes_screenshots = false;
			clients[i].role = CLIENT_ROLE_GENERIC;
			clients[i].used = 0;
			return;
		}
	}

	close(fd);
}

static void process_nav_axis(struct input_dev *input,
			     struct nav_axis *axis,
			     int value)
{
	int previous;
	int next;
	int enter_low;
	int enter_high;
	int release_low;
	int release_high;
	const char *action;

	if (!axis->present)
		return;

	previous = axis->direction;
	next = previous;

	/* An inverted axis is mirrored around its centre. */
	if (axis->inverted)
		value = 2 * axis->center - value;

	enter_low = axis->center - axis->enter_delta;
	enter_high = axis->center + axis->enter_delta;
	release_low = axis->center - axis->release_delta;
	release_high = axis->center + axis->release_delta;

	if (value <= enter_low)
		next = -1;
	else if (value >= enter_high)
		next = 1;
	else if (previous < 0 && value < release_low)
		next = -1;
	else if (previous > 0 && value > release_high)
		next = 1;
	else
		next = 0;

	if (next == previous)
		return;

	axis->direction = next;

	if (diag_verbose())
		log_message(
		"nav-axis-event device=%s code=%d value=%d previous=%d next=%d quick-menu=%d settings=%d",
		input->name,
		axis->code,
		value,
		previous,
		next,
		menu_open ? 1 : 0,
		settings_open ? 1 : 0);

	/*
	 * Analog/hat navigation belongs to the active controller UI capture
	 * domain. Quick Menu has routing priority over Settings. A held axis
	 * is represented as one logical press followed by one logical release.
	 */
	if (!capture_active())
		return;

	if (previous != 0) {
		if (axis->horizontal)
			action = previous < 0 ? "menu_left" : "menu_right";
		else
			action = previous < 0 ? "menu_up" : "menu_down";

		emit_action_state(action, "released");
	}

	if (next == 0)
		return;

	if (axis->horizontal)
		action = next < 0 ? "menu_left" : "menu_right";
	else
		action = next < 0 ? "menu_up" : "menu_down";

	mapped_press_count++;

	snprintf(last_action, sizeof(last_action), "%s", action);
	snprintf(last_device, sizeof(last_device), "%s", input->name);
	last_code = axis->code;
	last_value = value;
	emit_action_state(action, "pressed");
}

static void process_abs_binding(struct input_dev *input, size_t index,
				int normalized)
{
	struct abs_binding *binding = &input->abs_bindings[index];
	const char *action = bindings[index].name;
	int travel = abs_binding_travel(binding, normalized);
	bool pressed;

	pressed = binding->pressed ? travel >= ABS_BINDING_RELEASE
				   : travel >= ABS_BINDING_PRESS;
	if (pressed == binding->pressed)
		return;
	binding->pressed = pressed;

	log_message(
		"abs-action device=%s code=%d value=%d action=%s pressed=%d quick-menu=%d settings=%d",
		input->name, binding->code, normalized, action, pressed ? 1 : 0,
		menu_open ? 1 : 0, settings_open ? 1 : 0);

	snprintf(last_action, sizeof(last_action), "%s", action);
	snprintf(last_device, sizeof(last_device), "%s", input->name);
	last_code = binding->code;
	last_value = normalized;

	if (pressed) {
		mapped_press_count++;
		emit_action_state(action, "pressed");
	} else {
		emit_action_state(action, "released");
	}
}

static void process_navigation_abs(struct input_dev *input,
				   const struct input_event *event)
{
	int normalized;
	size_t i;

	if (input->abs_x.present && event->code == input->abs_x.code)
		process_nav_axis(input, &input->abs_x, event->value);
	if (input->abs_y.present && event->code == input->abs_y.code)
		process_nav_axis(input, &input->abs_y, event->value);

	normalized = normalize_abs(input, event->code, event->value);
	for (i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (input->abs_bindings[i].present &&
		    input->abs_bindings[i].code == event->code)
			process_abs_binding(input, i, normalized);
	}
}

/*
 * The screenshot chord outside games (Home, Settings, the Quick Menu over
 * them): the Quick Menu button is held back until it is released; the
 * screenshot control pressed meanwhile takes a screenshot and the menu
 * does not open. Any other control while it is held lets the press
 * through first (the menu opens on press as before). The control is the
 * user's screenshot chord (HOTKEYS), an axis with the game thresholds.
 */
static bool ui_screenshot_event(const struct input_dev *input,
				const struct input_event *ev)
{
	const struct padmap *map = padmap_for(input->controller_id);
	const struct pad_source *mode, *shot = NULL;
	size_t i;

	if (!map || (ev->type != EV_KEY && ev->type != EV_ABS))
		return false;
	mode = &map->src[PAD_MODE];
	if (ev->type == EV_KEY && mode->is_key && mode->code == ev->code) {
		if (ev->value == 1) {
			ui_mod_held = true;
			ui_mod_used = false;
			ui_mod_sent = false;
			memset(hotkey_axis_down, 0, sizeof(hotkey_axis_down));
		} else if (ev->value == 0 && ui_mod_held) {
			ui_mod_held = false;
			if (!ui_mod_used && !ui_mod_sent) {
				mapped_press_count++;
				emit_action_state("quick_menu", "pressed");
			}
			if (!ui_mod_used)
				emit_action_state("quick_menu", "released");
		} else if (ev->value == 0) {
			return false;
		}
		return true;
	}
	if (!ui_mod_held)
		return false;
	for (i = 0; i < GAME_HOTKEY_COUNT; i++)
		if (!strcmp(game_hotkeys[i].action, "screenshot") && game_hotkeys[i].control >= 0)
			shot = &map->src[game_hotkeys[i].control];
	if (shot && shot->code >= 0 && shot->code == ev->code &&
	    (ev->type == EV_KEY) == shot->is_key) {
		bool fire;

		if (ev->type == EV_KEY) {
			fire = ev->value == 1;
		} else {
			enum pad_control c = (enum pad_control)(shot - map->src);
			int n = normalize_abs(input, ev->code, ev->value);
			int travel = shot->dir == 1 ? n : shot->dir == -1 ? -n :
				     shot->dir == 2 ? (n + 100) / 2 : (100 - n) / 2;
			bool down = hotkey_axis_down[c] ? travel >= 30 : travel >= 50;

			fire = down && !hotkey_axis_down[c];
			hotkey_axis_down[c] = down;
		}
		if (fire && !ui_mod_sent) {
			ui_mod_used = true;
			run_screenshot();
			return true;
		}
		if (!ui_mod_sent)
			return true;
	}
	if (ev->type == EV_KEY && ev->value == 1 && !ui_mod_used && !ui_mod_sent) {
		/* another control: the menu opens now, as it always did */
		ui_mod_sent = true;
		mapped_press_count++;
		emit_action_state("quick_menu", "pressed");
	}
	return false;
}

static void process_events(struct input_dev *input,
			   const struct input_event *events, size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		const char *action;

		if (input->accelerometer)
			continue;

		/*
		 * Remapping owns the next raw key from one controller. Keep that
		 * physical press from also navigating Settings while the Product
		 * Service is waiting to bind it.
		 */
		if ((events[i].type == EV_KEY || events[i].type == EV_ABS) &&
		    raw_capture_controller[0] != '\0' &&
		    strcmp(raw_capture_controller, input->controller_id) == 0)
			continue;

		/*
		 * A running game owns the controllers: game controls go to
		 * the game gamepads (nothing while the Quick Menu is open) and
		 * never navigate the nuubUI underneath it. Only the Quick Menu
		 * button, power and volume keys stay nuubOS actions.
		 */
		if ((gamepads_on || web_on) && input_is_pad(input) &&
		    !(events[i].type == EV_KEY && events[i].code == BTN_START &&
		      suppress_start_marker_present())) {
			if (!menu_open) {
				if (game_modifier_event(input, &events[i]) ||
				    game_hotkey_event(input, &events[i]) ||
				    (web_on ? forward_web_event(input, &events[i])
					    : forward_game_event(input, &events[i])) ||
				    events[i].type == EV_ABS)
					continue;
			} else if (events[i].type == EV_ABS) {
				process_navigation_abs(input, &events[i]);
				continue;
			}
			if (events[i].type == EV_KEY && !menu_open) {
				action = action_for_code(input, events[i].code);
				if (!action || strcmp(action, "quick_menu") != 0)
					continue;
			}
		}

		if (!gamepads_on && !web_on && input_is_pad(input) &&
		    ui_screenshot_event(input, &events[i]))
			continue;

		if (events[i].type == EV_ABS) {
			process_navigation_abs(input, &events[i]);
			continue;
		}

		if (events[i].type != EV_KEY)
			continue;

		key_event_count++;
		last_code = events[i].code;
		last_value = events[i].value;

		snprintf(last_device, sizeof(last_device),
			 "%s", input->name);
		snprintf(last_controller, sizeof(last_controller),
			 "%s", input->controller_id);

		/*
		 * Qualified M2.5.3.7/v0.4 wake-key suppression:
		 * when START was the s2idle wake source, consume its press/repeat/
		 * release sequence.  The physical release ends the session-bound
		 * guard and is not forwarded to Quick Menu/Home.
		 */
		if (events[i].code == BTN_START &&
		    wake_guard_takes(SUPPRESS_START_PATH, events[i].value)) {
			log_message(
				"wake-guard suppress-start value=%d device=%s",
				events[i].value,
				input->name);

			snprintf(last_action, sizeof(last_action),
				 "suppressed_start");

			if (events[i].value == 0)
				clear_suppress_start_marker("physical-start-release");

			continue;
		}

		/*
		 * Same guard for the power key: when it woke the device
		 * (nuubos-suspend keeps the marker only then), its press and
		 * release would otherwise open the Power OSD on resume.
		 */
		if (events[i].code == KEY_POWER &&
		    wake_guard_takes(SUPPRESS_POWER_PATH, events[i].value)) {
			log_message(
				"wake-guard suppress-power value=%d device=%s",
				events[i].value,
				input->name);

			snprintf(last_action, sizeof(last_action),
				 "suppressed_power");

			if (events[i].value == 0)
				clear_suppress_power_marker("physical-power-release");

			continue;
		}

		/*
		 * Physical volume keys are product/system actions, not remappable
		 * controller bindings. Keep them globally available even when neither
		 * Settings nor Quick Menu owns controller capture.
		 */
		if (events[i].code == KEY_VOLUMEUP ||
		    events[i].code == KEY_VOLUMEDOWN) {
			action = events[i].code == KEY_VOLUMEUP
				? "volume_up" : "volume_down";

			snprintf(last_action, sizeof(last_action), "%s", action);

			log_message(
				"volume-key device=%s code=%d value=%d action=%s",
				input->name,
				events[i].code,
				events[i].value,
				action);

			if (events[i].value == 1 || events[i].value == 2) {
				mapped_press_count++;
				broadcast_action_state(action, "pressed");
			} else if (events[i].value == 0) {
				broadcast_action_state(action, "released");
			}
			continue;
		}

		action = action_for_code(input, events[i].code);

		snprintf(last_action, sizeof(last_action),
			 "%s", action ? action : "none");

		if (!action)
			continue;

		if (diag_verbose())
			log_message(
			"key-action device=%s code=%d value=%d action=%s quick-menu=%d settings=%d",
			input->name,
			events[i].code,
			events[i].value,
			action,
			menu_open ? 1 : 0,
			settings_open ? 1 : 0);

		if (events[i].value == 1) {
			mapped_press_count++;
			emit_action_state(action, "pressed");
		} else if (events[i].value == 0) {
			emit_action_state(action, "released");
		}
	}

	/* The game gamepads first: the raw stream (controllersd: activity,
	 * Input Tester, remapping) is socket writes the game need not wait
	 * for. */
	flush_vpads();
	if (!input->accelerometer)
		for (i = 0; i < count; i++)
			if (events[i].type == EV_KEY || events[i].type == EV_ABS)
				broadcast_raw_event(input, &events[i]);
}

/*
 * After a SYN_DROPPED: the device's real state, replayed as the events
 * that differ from what was last seen (keys), and the current value of
 * every axis (axis handling only reacts to threshold crossings).
 */
static void resync_input(struct input_dev *input)
{
	unsigned long now[NBITS(KEY_MAX + 1)];
	struct input_event events[64];
	size_t count = 0;
	unsigned int code;

	/* Read again when the lid opens. */
	if (lid_closed && strcmp(input->controller_id, "builtin") == 0)
		return;
	memset(now, 0, sizeof(now));
	if (ioctl(input->fd, EVIOCGKEY(sizeof(now)), now) < 0)
		memcpy(now, input->keys, sizeof(now));
	for (code = 0; code <= KEY_MAX; code++) {
		bool was = bit_is_set(input->keys, code), is = bit_is_set(now, code);

		if (was == is)
			continue;
		if (count == sizeof(events) / sizeof(events[0])) {
			process_events(input, events, count);
			count = 0;
		}
		memset(&events[count], 0, sizeof(events[count]));
		events[count].type = EV_KEY;
		events[count].code = (unsigned short)code;
		events[count].value = is ? 1 : 0;
		count++;
	}
	memcpy(input->keys, now, sizeof(now));
	for (code = 0; code <= ABS_MAX; code++) {
		struct input_absinfo info;

		if (!bit_is_set(input->abs_bits, code) ||
		    ioctl(input->fd, EVIOCGABS(code), &info) < 0)
			continue;
		if (count == sizeof(events) / sizeof(events[0])) {
			process_events(input, events, count);
			count = 0;
		}
		memset(&events[count], 0, sizeof(events[count]));
		events[count].type = EV_ABS;
		events[count].code = (unsigned short)code;
		events[count].value = info.value;
		count++;
	}
	log_message("input-resync path=%s name=%s replayed=%zu", input->path, input->name, count);
	process_events(input, events, count);
}

/*
 * A clamshell's lid (SW_LID, only read here). While it is closed whatever
 * lies on the console's own controls is not a player: the lid presses them as
 * it closes, a bag afterwards. Power and volume are outside and go on, other
 * controllers too.
 */
static bool lid_covers(const struct input_dev *input, const struct input_event *ev)
{
	if (!lid_closed || strcmp(input->controller_id, "builtin") != 0)
		return false;
	if (ev->type == EV_ABS)
		return true;
	/* START's release ends its wake guard. */
	return ev->type == EV_KEY && ev->code != KEY_POWER && ev->code != KEY_VOLUMEUP &&
	       ev->code != KEY_VOLUMEDOWN &&
	       !(ev->code == BTN_START && suppress_start_marker_present());
}

/* Nothing stays held on the console's own controls: a game must not go on
 * running to the left while it is put away. */
static void let_go(struct input_dev *input)
{
	struct input_event events[64];
	size_t count = 0;
	unsigned int code;

	memset(events, 0, sizeof(events));
	for (code = BTN_MISC; code <= KEY_MAX && count < 64; code++) {
		if (!bit_is_set(input->keys, code))
			continue;
		events[count].type = EV_KEY;
		events[count++].code = (unsigned short)code;
	}
	process_events(input, events, count);
	memset(events, 0, sizeof(events));
	for (code = 0, count = 0; code <= ABS_MAX && count < 64; code++) {
		const struct input_absinfo *a = &input->absinfo[code];

		if (!bit_is_set(input->abs_bits, code))
			continue;
		events[count].type = EV_ABS;
		events[count].code = (unsigned short)code;
		events[count++].value = a->minimum + (a->maximum - a->minimum) / 2;
	}
	process_events(input, events, count);
}

static void set_lid(bool closed)
{
	size_t i;

	if (closed == lid_closed)
		return;
	log_message("lid closed=%d", closed ? 1 : 0);
	for (i = 0; i < input_count; i++) {
		if (strcmp(inputs[i].controller_id, "builtin") != 0)
			continue;
		if (closed) {
			let_go(&inputs[i]);
			continue;
		}
		/* What is held as it opens was not pressed by anyone; the
		 * sticks are read again. */
		lid_closed = false;
		if (ioctl(inputs[i].fd, EVIOCGKEY(sizeof(inputs[i].keys)), inputs[i].keys) < 0)
			memset(inputs[i].keys, 0, sizeof(inputs[i].keys));
		resync_input(&inputs[i]);
	}
	lid_closed = closed;
}

static void process_input(struct input_dev *input)
{
	struct input_event events[16];
	ssize_t n;
	size_t count, first = 0, i;

	n = read(input->fd, events, sizeof(events));
	if (n <= 0)
		return;

	count = (size_t)n / sizeof(events[0]);
	for (i = 0; i < count; i++) {
		struct input_event *ev = &events[i];

		if (ev->type == EV_SW && ev->code == SW_LID)
			set_lid(ev->value != 0);
		if (lid_covers(input, ev)) {
			memset(ev, 0, sizeof(*ev));
			ev->type = EV_MSC;
			continue;
		}
		if (ev->type == EV_SYN && ev->code == SYN_DROPPED) {
			/* What came before the drop is still valid. */
			process_events(input, events + first, i - first);
			if (!input->dropping)
				log_message("input-dropped path=%s name=%s", input->path, input->name);
			input->dropping = true;
			first = i + 1;
		} else if (input->dropping) {
			/* Everything up to the next report is incomplete. */
			if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
				input->dropping = false;
				resync_input(input);
			}
			first = i + 1;
		} else if (ev->type == EV_KEY && (ev->value == 0 || ev->value == 1) && ev->code <= KEY_MAX) {
			if (ev->value)
				input->keys[ev->code / BITS_PER_LONG] |= 1UL << (ev->code % BITS_PER_LONG);
			else
				input->keys[ev->code / BITS_PER_LONG] &= ~(1UL << (ev->code % BITS_PER_LONG));
		}
	}
	process_events(input, events + first, count - first);
}

static void cleanup_runtime(int server_fd,
			    int inotify_fd,
			    int watch_fd)
{
	size_t i;

	menu_open = false;
	settings_open = false;
	gamepads_on = false;
	destroy_vpads();
	set_web(false, false);
	sync_input_grab();
	close_inputs();

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd >= 0)
			close(clients[i].fd);
	}

	if (watch_fd >= 0 && inotify_fd >= 0)
		inotify_rm_watch(inotify_fd, watch_fd);

	if (inotify_fd >= 0)
		close(inotify_fd);

	if (server_fd >= 0)
		close(server_fd);

	/*
	 * The service lock is still held here. A --handoff successor cannot
	 * acquire it and bind the same path until all old-runtime cleanup,
	 * including socket removal, has completed.
	 */
	unlink(SOCKET_PATH);
	remove_own_pidfile();

	if (service_lock_fd >= 0) {
		flock(service_lock_fd, LOCK_UN);
		close(service_lock_fd);
		service_lock_fd = -1;
	}
}

int main(int argc, char **argv)
{
	int server_fd = -1;
	int inotify_fd = -1;
	int run_watch_fd = -1;
	int user_watch_fd = -1;
	int watch_fd = -1;
	size_t i;
	bool handoff = false;

	if (argc == 2 && strcmp(argv[1], "--handoff") == 0)
		handoff = true;
	else if (argc != 1) {
		fprintf(stderr,
			"Usage: %s [--handoff]\n", argv[0]);
		return 2;
	}
	reset_game_hotkeys();
	reset_game_remap();

	if (mkdir("/run/nuubos", 0755) != 0 && errno != EEXIST) {
		perror("nuubos-inputd: mkdir /run/nuubos");
		return 1;
	}

	if (acquire_service_lock(handoff) != 0) {
		if (!handoff && errno == EWOULDBLOCK)
			return 0;

		perror("nuubos-inputd: service lock");
		return 1;
	}

	/*
	 * A normal start is single-instance and non-blocking. A restart starts
	 * a --handoff successor: the kernel blocks it on flock until the old
	 * generation has completely cleaned up and released the service lock.
	 * No sleep/retry/rebind loop is required.
	 */
	log_message("nuubos-inputd start pid=%ld handoff=%d",
		    (long)getpid(), handoff ? 1 : 0);

	if (write_pidfile() != 0) {
		perror("nuubos-inputd: pidfile");
		cleanup_runtime(server_fd, inotify_fd, watch_fd);
		return 1;
	}

	for (i = 0; i < MAX_CLIENTS; i++) {
		clients[i].fd = -1;
		clients[i].role = CLIENT_ROLE_GENERIC;
	}
	for (i = 0; i < MAX_VPADS; i++)
		vpads[i].fd = -1;

	signal(SIGTERM, handle_signal);
	signal(SIGINT, handle_signal);
	signal(SIGHUP, handle_signal);
	/* A subscriber that goes away (UI restart or crash) must not kill the
	 * service on the next write: write() then fails with EPIPE and the
	 * client is dropped. */
	signal(SIGPIPE, SIG_IGN);

	/*
	 * Real-time priority (low): with a game on every core (Saturn,
	 * Dreamcast) a press used to wait for the scheduler before reaching the
	 * game gamepad: under Virtua Fighter 2 on the CubeXX p99 3.1 ms, max
	 * 5.0 ms; SCHED_FIFO 10: p99 0.8 ms, max 1.4 ms (2026-10-24). The work
	 * per event is microseconds; the kernel's RT throttling still bounds
	 * a runaway loop.
	 */
	{
		struct sched_param sp = { .sched_priority = 10 };

		if (sched_setscheduler(0, SCHED_FIFO | SCHED_RESET_ON_FORK, &sp) != 0)
			log_message("sched_fifo failed errno=%d", errno);
	}

	load_bindings();
	rescan_inputs();

	server_fd = make_server_socket();
	if (server_fd < 0) {
		perror("nuubos-inputd: socket");
		cleanup_runtime(server_fd, inotify_fd, watch_fd);
		return 1;
	}

	inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (inotify_fd < 0) {
		perror("nuubos-inputd: inotify");
		cleanup_runtime(server_fd, inotify_fd, watch_fd);
		return 1;
	}

	watch_fd = inotify_add_watch(inotify_fd, INPUT_DIR,
				    IN_CREATE | IN_DELETE |
				    IN_MOVED_FROM | IN_MOVED_TO);
	if (watch_fd < 0) {
		perror("nuubos-inputd: inotify watch");
		cleanup_runtime(server_fd, inotify_fd, watch_fd);
		return 1;
	}
	/* The screen-off mark (stick poll rate); best effort. */
	run_watch_fd = inotify_add_watch(inotify_fd, RUN_DIR,
					 IN_CREATE | IN_DELETE |
					 IN_MOVED_FROM | IN_MOVED_TO);
	/* The active user (usersd renames user/active into place): their
	 * own bindings. The folder may appear after inputd starts. */
	user_watch_fd = inotify_add_watch(inotify_fd, USER_DIR, IN_MOVED_TO | IN_CLOSE_WRITE);
	refresh_screen_off();

	while (!stop_requested) {
		struct pollfd pfds[2 + MAX_INPUTS + MAX_CLIENTS + MAX_VPADS];
		size_t kinds[2 + MAX_INPUTS + MAX_CLIENTS + MAX_VPADS];
		size_t indexes[2 + MAX_INPUTS + MAX_CLIENTS + MAX_VPADS];
		nfds_t count = 0;
		int timeout;
		int rc;

		if (reload_requested) {
			reload_requested = 0;
			load_bindings();
			reload_controller_mappings();

			if (menu_open) {
				set_menu_grab(false);
				set_menu_grab(true);
			}
		}

		pfds[count].fd = server_fd;
		pfds[count].events = POLLIN;
		kinds[count] = 0;
		indexes[count] = 0;
		count++;

		pfds[count].fd = inotify_fd;
		pfds[count].events = POLLIN;
		kinds[count] = 1;
		indexes[count] = 0;
		count++;

		for (i = 0; i < input_count; i++) {
			pfds[count].fd = inputs[i].fd;
			pfds[count].events = POLLIN;
			kinds[count] = 2;
			indexes[count] = i;
			count++;
		}

		for (i = 0; i < MAX_CLIENTS; i++) {
			if (clients[i].fd < 0)
				continue;

			pfds[count].fd = clients[i].fd;
			pfds[count].events = POLLIN | POLLHUP | POLLERR;
			kinds[count] = 3;
			indexes[count] = i;
			count++;
		}

		for (i = 0; i < MAX_VPADS; i++) {
			if (vpads[i].fd < 0)
				continue;

			pfds[count].fd = vpads[i].fd;
			pfds[count].events = POLLIN;
			kinds[count] = 4;
			indexes[count] = i;
			count++;
		}

		timeout = navigation_repeat_timeout_ms();
		if (web_timeout_ms() >= 0 &&
		    (timeout < 0 || web_timeout_ms() < timeout))
			timeout = web_timeout_ms();
		if (menu_key_timeout_ms() >= 0 &&
		    (timeout < 0 || menu_key_timeout_ms() < timeout))
			timeout = menu_key_timeout_ms();
		rc = poll(pfds, count, timeout);
		if (rc < 0) {
			if (errno == EINTR)
				continue;
			break;
		}

		navigation_repeat_tick();
		web_tick();
		menu_key_tick();

		for (i = 0; i < (size_t)count; i++) {
			if (pfds[i].revents == 0)
				continue;

			switch (kinds[i]) {
			case 0:
				accept_client(server_fd);
				break;
			case 1: {
				char buffer[4096]
					__attribute__((aligned(__alignof__(struct inotify_event))));
				bool rescan = false, screen = false, user_changed = false;
				ssize_t len;

				while ((len = read(inotify_fd, buffer,
						   sizeof(buffer))) > 0) {
					char *p = buffer;

					while (p < buffer + len) {
						const struct inotify_event *ev =
							(const struct inotify_event *)p;

						if (ev->wd == run_watch_fd) {
							if (ev->len && !strcmp(ev->name, SCREEN_OFF_NAME))
								screen = true;
							if (ev->len && !strcmp(ev->name, "user") && user_watch_fd < 0)
								user_watch_fd = inotify_add_watch(inotify_fd, USER_DIR,
												  IN_MOVED_TO | IN_CLOSE_WRITE);
						} else if (ev->wd == user_watch_fd) {
							if (ev->len && !strcmp(ev->name, "active"))
								user_changed = true;
						} else {
							rescan = true;
						}
						p += sizeof(*ev) + ev->len;
					}
				}

				if (rescan)
					rescan_inputs();
				if (screen)
					refresh_screen_off();
				if (user_changed) {
					load_bindings();
					refresh_all_controller_mappings();
				}
				break;
			}
			case 2:
				if (indexes[i] < input_count)
					process_input(&inputs[indexes[i]]);
				break;
			case 3:
				if (indexes[i] < MAX_CLIENTS)
					process_client(&clients[indexes[i]]);
				break;
			case 4:
				if (indexes[i] < MAX_VPADS && vpads[indexes[i]].fd >= 0)
					vpad_process(&vpads[indexes[i]]);
				break;
			default:
				break;
			}
		}
	}

	log_message("nuubos-inputd stop pid=%ld",
		    (long)getpid());

	cleanup_runtime(server_fd, inotify_fd, watch_fd);

	if (log_file)
		fclose(log_file);

	return 0;
}
