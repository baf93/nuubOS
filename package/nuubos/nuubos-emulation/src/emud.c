/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-emud — Emulation Service (EPIC-013 RetroArch Integration,
 * EPIC-019 Saves & Save States, EPIC-020 sessions, EPIC-005 game actions).
 *
 * Owns the running game session. A Library game is launched in RetroArch
 * (the emulation backend) with:
 *   - the qualified core for its system (cores.conf: bundled cores first,
 *     then cores the user downloaded with the RetroArch Online Updater);
 *   - the active user's RetroArch configuration, seeded once from the
 *     nuubOS H700 defaults and freely editable in RetroArch Advanced;
 *   - a session configuration written at every launch with what nuubOS
 *     must control: per-user/per-system save and state directories, shared
 *     BIOS and cores, drivers, the nuubOS game gamepads, the stdin command
 *     interface and the UI language.
 *
 * The session is controlled through RetroArch's stdin command interface
 * (never the UDP network interface). Every client (Quick Menu, controller
 * hotkeys, lifecycle hooks) uses this service, so pause, save/load state,
 * slot, reset, quit and RetroArch Advanced have a single implementation.
 * Controllers reach the game only through nuubos-inputd game gamepads,
 * switched on for the lifetime of the session connection.
 *
 * Protocol (/run/nuubos/emud.sock, one command per line, tab separated
 * arguments): STATUS and SUBSCRIBE return the session snapshot (SUBSCRIBE
 * pushes a new one on every change); LAUNCH <game> [resume|new|slot:N],
 * STATES [game], SAVE_FILES <game>, SETTINGS, SET <key> <value>, PAUSE, RESUME,
 * SAVE_STATE, LOAD_STATE, SLOT <n|+1|-1>, RESET, FAST_FORWARD, ADVANCED,
 * QUIT, SCREENSHOT, OVERLAY_TEXT <line> reply OK or ERR <reason>; PRE_POWER <sleep|restart|poweroff>
 * replies once the game state is safe. MENU starts RetroArch's own menu
 * without a game (menu=1 in the snapshot; only QUIT, PAUSE and RESUME
 * apply), RESET_RETROARCH puts the user's RetroArch configuration back to
 * the defaults (no session running). DISC <index> changes the disc of a
 * multi-disc game (disc=, discs= in the snapshot; discs is read from
 * RetroArch at every PAUSE, i.e. when the Quick Menu opens). STORAGE_LOST <mount point> (from
 * nuubos-storagectl when the games card is pulled out): a game whose ROM
 * was on it is saved in the automatic state and closed, with a notice.
 *
 * LAUNCH takes a third argument for netplay on the local network: "host",
 * or "connect:<address>:<port>:<core>" (a host found by NETPLAY_HOSTS, the
 * LAN discovery of RetroArch hosts, with the host's emulator). Over a
 * running game NETPLAY_HOST restarts it as a host from its saved progress,
 * NETPLAY_STOP ends netplay (the game goes on); the snapshot follows
 * RetroArch's netplay events (netplay=off|starting|host|client,
 * netplay_peers=, netplay_peer=). CHEATS lists the running game's cheat
 * lists and cheats, CHEAT_SET <k> <0|1> and CHEAT_FILE <path> change them
 * (kept per user and game, applied at once; never in hardcore mode or with
 * netplay). Cores the user downloaded for a system (its libretro databases,
 * libretro.conf) are emulators of that system like the cores.conf ones.
 *
 * Per-game configuration (EPIC-018): GAME_SETTINGS <game> <system> [<content path>] lists the
 * effective values and the user's explicit overrides; GAME_SET <game>
 * <system> <key> <value> (empty value = inherit) and GAME_RESET <game>
 * change them. Only overrides are stored, per user, in
 * /userdata/users/<id>/appdata/nuubos-emulation/games/<game>.conf. They
 * apply at the next launch. System Settings (GitHub #12): the same keys
 * per system in .../nuubos-emulation/systems/<system>.conf; a key the game
 * leaves unset follows its system: core choice, aspect ratio and video filter on
 * top of the user's RetroArch configuration, and the emulation accuracy of
 * melonDS-nuubOS and Flycast (translucent sorting) and the 3D render resolution (resolution_options) in the
 * user's core options for the session. RetroArch saves its whole
 * configuration on exit, so the keys a session overrode are put back to
 * the user's own values when it ends.
 *
 * RetroAchievements (EPIC-017): a user logged in with
 * nuubos-achievementsctl has /state/users/<id>/secrets/retroachievements.conf
 * (user name and API token, never the password); the session enables
 * RetroArch's achievements with that token, and hardcore mode when chosen.
 * In hardcore mode (user request 2026-10-11) the session has no save
 * states at all: SAVE_STATE, LOAD_STATE, SLOT and FAST_FORWARD (and their
 * hotkeys) are refused with game.hardcore, the game starts from the
 * beginning and nothing is saved when it closes. Outcomes the user must
 * see (state saved, empty slot, launch failure...) are typed notifications
 * (EPIC-006).
 *
 * Idle: poll() without timeout. A timeout is armed only while a save or a
 * quit is pending.
 */

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <sched.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include <nuubos/notify.h>
#include <nuubos/platform.h>

/* Roots are overridable at build time for host tests. */
#ifndef RUN_ROOT
#define RUN_ROOT "/run/nuubos"
#endif
#ifndef QUICK_MENU_SHOWN
#define QUICK_MENU_SHOWN RUN_ROOT "/quick-menu-mapped" /* written once its picture is on the screen */
#endif
#define UI_READY RUN_ROOT "/ui-ready"
#define SOCKET_PATH RUN_ROOT "/emud.sock"
#define PIDFILE RUN_ROOT "/emud.pid"
#define SESSION_DIR RUN_ROOT "/emulation"
#define SESSION_CFG SESSION_DIR "/session.cfg"
#define SESSION_SHADER SESSION_DIR "/session.glslp"
#define SESSION_SHADER_VK SESSION_DIR "/session.slangp"
#define RETROARCH_LOG RUN_ROOT "/retroarch.log"
#define DIAG_ACTIVE RUN_ROOT "/diagnostics/active"
#define DIAG_RETROARCH_LOG RUN_ROOT "/diagnostics/retroarch.log"
#define LIBRARY_SOCKET RUN_ROOT "/libraryd.sock"
#define INPUT_SOCKET RUN_ROOT "/inputd.sock"
#define ACTIVE_USER_FILE RUN_ROOT "/user/active"
#define WAYLAND_RUNTIME RUN_ROOT "/wayland-runtime"
#define PIPEWIRE_RUNTIME RUN_ROOT "/pipewire"

#ifndef RETROARCH_BIN
#define RETROARCH_BIN "/usr/bin/retroarch"
#endif
#ifndef SHARE_DIR
#define SHARE_DIR "/usr/share/nuubos/emulation"
#endif
#define CORES_CONF SHARE_DIR "/cores.conf"
/* nuubOS systems in the libretro databases (core-info "database"). */
#define LIBRETRO_CONF SHARE_DIR "/libretro.conf"
#define DEFAULT_RA_CFG SHARE_DIR "/retroarch.cfg"
#define DEFAULT_CORE_OPTIONS SHARE_DIR "/retroarch-core-options.cfg"
#define CORE_OPTION_UPDATES SHARE_DIR "/core-option-updates.conf"
#define DEFAULT_SHADER_PRESET SHARE_DIR "/shaders/global.glslp"
#define DEFAULT_SHADER_PRESET_VK SHARE_DIR "/shaders/global.slangp"
/* The seed of global.glslp before nightly 3 (sharp bilinear): a user's
 * copy still equal to it is nuubOS's, replaced by the current seed. */
#define OLD_SHADER_PRESET SHARE_DIR "/shaders/global-1.glslp"
#define SHADER_DIR SHARE_DIR "/shaders"
/* Performance overlay font (RetroArch patch 0004 draws with the OSD font). */
#define OSD_FONT "/usr/share/fonts/cantarell/Cantarell-Bold.otf"
#define OSD_FONT_DIR_NOTO "/usr/share/fonts/noto/"
#define DISPLAY_CONF SHARE_DIR "/display.conf"
#define BEZELS_CONF SHARE_DIR "/bezels.conf"
/* NES releases that exist only as PAL carts (CRC32 without the iNES header). */
#define NES_PAL_CONF SHARE_DIR "/nes-pal.conf"
/* Game render height on HDMI: RetroArch (patch 0005) draws a buffer of
 * this many lines, never more than its logical window (1280x720 on a
 * 1080p TV at the HDMI output scale 1.5), and the display engine scales it
 * to the mode on its plane (kernel patch 0031). 720: 240p content at an
 * integer 3x (GBA 4x) inside the buffer, full speed measured 2026-10-18 on
 * nes snes megadrive pcengine psx gba gbc n64 psp nds (GPU fragment
 * 36-60 %); a true 1920x1080 buffer saturates the GPU (CRT systems 38-42
 * fps). display.conf field 3 overrides it per system (0 = native
 * resolution, lower = cheaper for 3D-heavy systems). The panel never
 * uses it. */
#define GAME_HDMI_LINES 720
#ifndef HDMI_ENABLED
#define HDMI_ENABLED nuubos_hdmi("enabled")
#endif
#ifndef PLATFORM_CONF
#define PLATFORM_CONF NUUBOS_PLATFORM_CONF
#endif
#ifndef DRM_CLASS
#define DRM_CLASS "/sys/class/drm"
#endif
#ifndef SYSTEM_ICONS
#define SYSTEM_ICONS "/usr/share/nuubos/systems"
#endif
#ifndef SYSTEMS_CONF
#define SYSTEMS_CONF "/usr/share/nuubos/systems.conf"
#endif
/* Support files some cores load from the system directory (PPSSPP fonts
 * and UI atlas, ScummVM engine data and themes). */
#define SYSTEM_FILES SHARE_DIR "/system"
#ifndef BUNDLED_CORES
#define BUNDLED_CORES "/usr/lib/libretro"
#endif
#ifndef CORE_INFO_DIR
#define CORE_INFO_DIR "/usr/share/libretro/info"
#endif
#define RA_ASSETS_DIR "/usr/share/retroarch/assets"
/* Standalone emulators (nightly 4, GitHub #46): an executable per
 * emulator id, chosen like a core (cores.conf, Emulator setting). emud
 * drives it like RetroArch: the same stdin commands and replies (the
 * emulator's nuubOS patch), the same pipes, log and environment, plus
 * NUUBOS_* variables with the session's folders (exec_session). Its
 * description (corename, display_name) is <id>.info in STANDALONE_INFO. */
#ifndef STANDALONE_DIR
#define STANDALONE_DIR "/usr/lib/nuubos/standalone"
#endif
/* SDL mapping of inputd's "nuubOS Gamepad" (same as streamd's). */
#define NUUBOS_GAMEPAD_MAPPING \
	"060000006e7575624f532047616d6500,nuubOS Gamepad," \
	"a:b0,b:b1,y:b2,x:b3,leftshoulder:b4,rightshoulder:b5," \
	"lefttrigger:b6,righttrigger:b7,back:b8,start:b9," \
	"leftstick:b10,rightstick:b11,leftx:a0,lefty:a1,rightx:a2,righty:a3," \
	"dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,platform:Linux,"
#define STANDALONE_INFO SHARE_DIR "/standalone"
#define RA_AUTOCONFIG_DIR "/usr/share/retroarch/autoconfig"

#ifndef USERDATA
#define USERDATA "/userdata"
#endif
#define DOWNLOADED_CORES USERDATA "/retroarch/cores"
#define BIOS_DIR USERDATA "/bios"
#define USER_SHADERS USERDATA "/shaders" /* user_filter() */
#define USER_BEZELS USERDATA "/bezels" /* user_bezel() */
#define CHEATS_DIR USERDATA "/cheats"
/* The libretro cheat collection (nuubos-libretroctl cheats update): an
 * archive with an index of its files; the files of a game played are
 * extracted into one folder per database. */
#define CHEATS_LIBRETRO CHEATS_DIR "/libretro"
#define CHEATS_ARCHIVE CHEATS_LIBRETRO "/cheats.zip"
#define CHEATS_INDEX CHEATS_LIBRETRO "/index.txt"
#define SESSION_CHEATS SESSION_DIR "/session.cht"
#define CACHE_DIR USERDATA "/cache/retroarch"
#define USERS_DIR USERDATA "/users"
/* Emulators the user adds (nightly 4, item 4.10): a folder
 * <USER_EMULATORS>/<id> with emulator.conf (NAME=, SYSTEMS=, EXEC=). Their
 * emulator id is "user_<id>"; nuubos-portsd runs them in the ports
 * sandbox (LAUNCH_EMULATOR), never emud: a program the user copied never
 * runs with emud's rights. */
#define USER_EMULATORS USERDATA "/emulators"
#define USER_EMU_PREFIX "user_"
/* The same kind of emulator defined by nuubOS for an engine the user
 * copies (Pocket Native for 3DS, 2026-12-22): its manifest and launcher
 * ship in the image, the program it runs is the user's, so it runs in the
 * same sandbox. A user folder of the same id wins. */
#define SYS_EMULATORS "/usr/share/nuubos/emulators"
/* Less than this free: some systems' states alone take as much. */
#ifndef SAVES_MIN_FREE
#define SAVES_MIN_FREE (32ULL * 1024 * 1024)
#endif
#ifndef PORTS_SOCKET
#define PORTS_SOCKET RUN_ROOT "/portsd.sock"
#endif
#ifndef STATE_USERS
#define STATE_USERS "/state/users"
#ifndef LAST_GAME_FILE
#define LAST_GAME_FILE "/state/cache/last-game"
#endif
#endif
#define GAME_SETTINGS_SUBDIR "appdata/nuubos-emulation/games"
/* System Settings (GitHub #12): the same keys for every game of a system. */
#define SYSTEM_SETTINGS_SUBDIR "appdata/nuubos-emulation/systems"
#define EMU_SETTINGS_FILE "appdata/nuubos-emulation/settings.conf"
#define ACHIEVEMENTS_FILE "secrets/retroachievements.conf"
#define PROFILE_FILE "profile.conf"

#include "core-check.h"
#include "frag-shader.h"

#define MAX_CLIENTS 16
#define MAX_LINE 1024
#define MAX_PLAYERS 8
/* Save state slots per game: user setting (default 10, at most 99). */
#define DEFAULT_SLOTS 10
#define MAX_SLOTS 99
/* RetroArch's automatic slot (.state.auto), used before power actions. */
#define AUTO_SLOT -1
#define SAVE_TIMEOUT_MS 10000
#define QUIT_TIMEOUT_MS 10000
#define KILL_TIMEOUT_MS 4000
/* A session ending this early with an error never really started. */
#define START_FAILURE_MS 5000
#define LIBRARY_TIMEOUT_MS 3000
#define SCREENSHOT_TIMEOUT_MS 5000
#define MAX_RESTORE_KEYS 64
#define MAX_PREF_KEYS 16
/* The RetroArch preferences a user changed in RetroArch's own menu
 * (learned at the end of a session; pref_key), next to retroarch.cfg. */
#define LEARNED_CFG "nuubos-user-changes.cfg"
/* Performance overlay: RetroArch frame rate sampled once a second. */
#define OVERLAY_TICK_MS 1000
/* Disc change: how long the game runs with the tray open before the new
 * disc goes in (games notice a disc change by the open lid). */
#define DISC_INSERT_MS 1000
/* Netplay (RetroArch's protocol): TCP game port and LAN discovery port,
 * how long a discovery listens for hosts. */
#define NETPLAY_PORT 55435
#define DISCOVERY_MS 1500
/* Cheat lists offered for a game (its own files, the collection's). */
#define MAX_CHEAT_LISTS 12

enum session_state {
	SESSION_IDLE = 0,
	SESSION_RUNNING,
	SESSION_EXITING,
};

enum pending_kind {
	PENDING_NONE = 0,
	PENDING_SAVE,
	PENDING_LOAD,
};

/*
 * The user's emulation settings (Settings -> Gaming), stored in
 * /userdata/users/<id>/appdata/nuubos-emulation/settings.conf:
 *   boot_screens  start with the console's own boot sequence (BIOS logo)
 *   slots         save state slots per game
 *   slot_rotation each save goes to the next slot, wrapping to 0
 *   save_sort     how save files are grouped: system, core, folder (the
 *                 games' folder under roms, e.g. genesis) or flat (one folder)
 *   state_sort    how save states are grouped: the same choices
 *   bezels, crt   picture presentation (RetroArch patch 0010, crt.glsl)
 *   position      top, center or bottom: where a picture lower than the
 *                 screen sits (GitHub #13, user decision 2026-10-28:
 *                 center by default)
 *   overlay       performance overlay over games, overlay_items its fields
 *   retroarch_menu the Quick Menu's RetroArch row in a game (hidden by
 *                 default, user decision 2026-10-27)
 *   quiet_notifications only important notifications (warnings, errors)
 *                 while a game runs (off by default, user decision
 *                 2026-12-13); the Quick Menu filters its cards
 *   resume_at_start the game a Power Off closed opens at the next start
 *   menu_on_sleep going to sleep during a game opens the Quick Menu, so
 *                 the game waits paused at the wake (off by default;
 *                 Discord TraceFractal 2026-12-14, nightly 4)
 *   hotkey_<action> chord control, held with the Quick Menu button, or off
 */
enum hotkey_index {
	HK_SAVE,
	HK_LOAD,
	HK_SLOT_NEXT,
	HK_SLOT_PREV,
	HK_FAST_FORWARD,
	HK_QUIT,
	HK_SCREENSHOT,
	HK_SCREEN_LAYOUT,
	HK_STYLUS,
	HK_COUNT,
};

static const char *const hotkey_actions[HK_COUNT] = {
	"save_state", "load_state", "slot_next", "slot_prev",
	"fast_forward", "quit", "screenshot", "screen_layout", "stylus",
};

/* nuubos-controllersd control ids (the user's mapping applies). */
static const char *const hotkey_defaults[HK_COUNT] = {
	"r1", "l1", "menu_up", "menu_down", "face_north", "settings", "l2",
	"select", "r2",
};

static const char *const hotkey_controls[] = {
	"menu_confirm", "menu_back", "face_north", "face_west",
	"menu_up", "menu_down", "menu_left", "menu_right",
	"l1", "r1", "l2", "r2", "l3", "r3", "settings", "select", NULL,
};

/* melonDS-nuubOS (patches 0010+): the screen layouts the hotkey cycles
 * through (core option melonds_screen_layout; R2 in the game swaps the
 * two screens of each) and their notification names. */
#define MELONDS_NUUBOS "melonds_nuubos"
/* Native PICO-8 (EPIC-057): Lexaloffle's own engine, brought by the user
 * as pico8_64 + pico8.dat in /userdata/bios/pico-8. It runs as a session
 * like a libretro game, driven directly (no RetroArch): pause/resume with
 * SIGSTOP/SIGCONT, quit with SIGTERM (PICO-8 saves its config and exits),
 * screenshots with its own F6 key through inputd's stream keyboard. It
 * has no save states, RetroAchievements, cheats or netplay. */
#define PICO8_NATIVE "pico8_native"
#define PICO8_DIR BIOS_DIR "/pico-8"
#define PICO8_BIN PICO8_DIR "/pico8_64"
#define PICO8_DAT PICO8_DIR "/pico8.dat"

static bool native_core(const char *core)
{
	return core && !strcmp(core, PICO8_NATIVE);
}

static const struct {
	const char *value;
	const char *name;
} nds_layouts[] = {
	{ "Top/Bottom", "two" },
	{ "Large Top", "large" },
	{ "Picture in Picture Top", "pip" },
	{ "Top Only", "single" },
};
#define NDS_LAYOUTS (int)(sizeof(nds_layouts) / sizeof(nds_layouts[0]))
/* Picture in Picture: the small screen's corner (GitHub #5, core option
 * melonds_nuubos_pip_corner, patch 0023); the first is the default. */
static const char *const nds_corners[] = { "bottom-right", "bottom-left", "top-right", "top-left" };
#define NDS_CORNERS (int)(sizeof(nds_corners) / sizeof(nds_corners[0]))

static const char *const overlay_fields[] = {
	"fps", "cpu", "gpu", "ram", "temp", "power", "battery", "clock", NULL,
};
#define DEFAULT_OVERLAY_ITEMS "fps,cpu,ram,temp,battery,clock"

struct emu_settings {
	bool boot_screens;
	int slots;
	bool slot_rotation;
	char save_sort[16];
	char state_sort[16];
	bool bezels;
	bool crt;
	char position[8];
	bool overlay;
	char overlay_items[96];
	bool retroarch_menu;
	bool quiet_notifications;
	bool menu_on_sleep;
	bool resume_at_start;
	char hotkey[HK_COUNT][16];
};

struct client {
	int fd;
	bool subscribed;
	char buf[MAX_LINE];
	size_t used;
};

/* Netplay of the session, from RetroArch's events (patch 0008). */
enum netplay_mode {
	NET_OFF = 0,
	NET_HOST,
	NET_CLIENT,
};

struct session {
	enum session_state state;
	pid_t pid;
	int stdin_fd;
	int stdout_fd;
	int input_fd;
	/* Controls of the game (REMAP to inputd), "control:target,...". */
	char remap[512];
	char out_buf[MAX_LINE];
	size_t out_used;
	char user[64];
	char game[32];
	char system[64];
	char core[64];
	/* The core is a standalone emulator (STANDALONE_DIR). */
	bool standalone;
	/* RetroArch's own menu without a game (MENU, the RetroArch app). */
	bool menu;
	/* Native PICO-8 started with -splore (no game, Splore app). */
	bool splore;
	/* Native PICO-8 Restart Game: start the same game again after exit. */
	bool relaunch_native;
	char content[PATH_MAX];
	/* The ROM file itself (content may be a generated MAME .cmd). */
	char rom[PATH_MAX];
	char states_dir[PATH_MAX];
	char state_base[PATH_MAX];
	/* Standalone emulators: the save folder and the state to start from. */
	char saves_dir[PATH_MAX];
	char entry_state[PATH_MAX];
	/* A PSP game in a folder of its own: the folder and where RetroArch
	 * sees it on the memory stick (psp_folder_game). */
	char game_dir[PATH_MAX];
	char game_mount[PATH_MAX];
	int slot;
	bool paused;
	bool fast_forward;
	/* RetroAchievements hardcore: no save states, no fast-forward. */
	bool hardcore;
	long long started_ms;
	long long quit_deadline_ms;
	bool term_sent;
	bool kill_sent;
	/* One state operation at a time: RetroArch replies once the state is
	 * serialized; a save is complete when its file is closed. */
	enum pending_kind pending;
	int pending_slot;
	bool pending_replied;
	bool pending_quiet;
	char pending_name[NAME_MAX + 1];
	long long pending_deadline_ms;
	int inotify_fd;
	int inotify_wd;
	char input_buf[128];
	size_t input_used;
	/* Slot rotation: the progress of a closing game goes into the next
	 * slot, saved by emud before RetroArch is asked to quit. */
	bool quit_requested;
	bool quit_saved;
	/* A lifecycle hook waiting for PRE_POWER completion. */
	int power_client;
	char power_action[16];
	/* Until then the sleep waits for the Quick Menu to be on the screen
	 * (Quick Menu on Sleep); 0: it does not. */
	long long menu_deadline_ms;
	/* Screenshot confirmation: a new PNG closed in the screenshot folder. */
	int shot_fd;
	long long shot_deadline_ms;
	char screenshots_dir[PATH_MAX];
	/* User RetroArch keys this session overrode, restored at exit
	 * (value NULL = the key was absent). */
	char ra_cfg[PATH_MAX];
	int restore_count;
	/* Preference keys of the session (pref_key): the value given to
	 * RetroArch, compared with what it saves at exit. */
	char pref_key[MAX_PREF_KEYS][48];
	char pref_value[MAX_PREF_KEYS][256];
	int pref_count;
	char learned_cfg[PATH_MAX];
	struct timespec ra_cfg_mtime;  /* retroarch.cfg before the session */
	char restore_key[MAX_RESTORE_KEYS][48];
	char *restore_value[MAX_RESTORE_KEYS];
	/* The user's settings when the game started (hotkeys and overlay
	 * follow later changes). */
	struct emu_settings settings;
	/* Performance overlay: last RetroArch frame rate, next sample. */
	double fps;
	long long overlay_tick_ms;
	/* Frame-rate aware CPU limit: step in game_cpu_caps, uncapped until
	 * cpu_grace_ms. */
	int cpu_level;
	int cpu_behind, cpu_good; /* game_cpu_behind */
	long long cpu_grace_ms;
	/* Cheats turned on in the session (0 = none loaded). */
	int cheats_on;
	/* Netplay: what the launch asked for ("host", "connect"), the state
	 * RetroArch reports, the players connected to this host, the other
	 * side's nickname; host again once the game has closed (Host Game
	 * over a running game restarts it as a host from its saved
	 * progress). */
	char net_launch[16];
	enum netplay_mode netplay;
	int net_peers;
	char net_peer[40];
	bool relaunch_host;
	/* melonDS-nuubOS: the user's core options file, the screen layout the
	 * hotkey cycles through (nds_layouts), the stylus mode, and the
	 * user's accuracy to put back at exit when the game overrides it. */
	char core_options[PATH_MAX];
	/* NUUBOS_RA_BEZEL for RetroArch (patch 0010), "" = no bezel. */
	char bezel_env[1024];
	/* NUUBOS_RA_BEZEL_CONSOLE: the system's line of bezels.conf. */
	char bezel_console[256];
	/* NUUBOS_RA_FILTER: the CPU's CRT or LCD Grid look (patch 0020). */
	char filter_env[16];
	/* SESSION_BEZEL holds the theme's bezel parts (NUUBOS_RA_THEME_BEZEL). */
	bool bezel_theme;
	/* The picture for a standalone emulator (write_presentation): shape
	 * (aspect value or "core"), integer scaling, filter (sharp, smooth,
	 * pixel, grid, crt or custom = the user's RetroArch preset). */
	char picture_aspect[8];
	bool picture_integer;
	char picture_filter[8];
	char picture_explicit[32];  /* the ones nuubOS's settings name: aspect,integer,filter */
	char video[8];  /* the game's Video Driver, "" = Auto (NUUBOS_VIDEO) */
	/* Emulation Accuracy, 3D Resolution and Frameskip chosen in nuubOS's
	 * settings, "" = Auto: NUUBOS_ACCURACY... for a standalone emulator. */
	char accuracy[16], resolution[16], frameskip[16];
	/* Automatic Save: the state at quit, sleep and power off, and the
	 * start from it. Off: the game starts from the beginning. */
	bool auto_state;
	/* Per-game Square Pixels: NUUBOS_RA_PIXEL_CROP (patch 0014). */
	bool pixel_crop;
	/* RetroArch draws with Vulkan (PanVK): every core but the ones with a
	 * GL-only renderer (vulkan_core()). Shader presets are then .slangp. */
	bool vulkan;
	int nds_layout;
	int nds_corner;
	/* The screen with the 3D stays the main one (melonDS patch 0028). */
	bool nds_autoswap;
	bool stylus;
	char stylus_control[8];
	/* Disc control (multi-disc games, RetroArch patch 0013): the disc
	 * in use and how many (0 = no disc control), from GET_DISK; while a
	 * change is under way the tray closes at disc_insert_ms. */
	int disc;
	int discs;
	long long disc_insert_ms;
	/* Core options this session set in the user's file (per-game
	 * accuracy) and their values to put back at exit. */
	int opt_restore_count;
	char opt_restore_key[8][64];
	char opt_restore_value[8][128];
};

/* LAN discovery of netplay hosts (NETPLAY_HOSTS): one at a time, every
 * client asking meanwhile gets the same answer. */
struct discovery {
	int fd;
	long long deadline_ms;
	bool waiting[MAX_CLIENTS];
	int count;
	struct {
		char address[INET_ADDRSTRLEN];
		int port;
		bool password;
		char nick[32];
		char core[32];
		char content[256];
	} hosts[16];
};

/* Controls (user request 2026-10-29): what each control of the console
 * sends to the game's pad, per game over per system ("" = inherited, the
 * control itself; "none" = nothing). Ids are the Controllers service's, in
 * Game Hotkeys order; inputd applies them on the game gamepads (REMAP),
 * the hotkey chords stay on the physical controls. */
#define REMAP_COUNT 16
static const char *const remap_controls[REMAP_COUNT] = {
	"menu_confirm", "menu_back", "face_north", "face_west", "menu_up", "menu_down", "menu_left",
	"menu_right", "l1", "r1", "l2", "r2", "l3", "r3", "settings", "select",
};

/* The buttons of each system's pad, as RetroArch's pad controls the cores
 * map them to (their input descriptors, 2026-10-29): control:label, an
 * empty label = the control's own name (Start, Select), "#<n>" = string n.
 * The D-pad is every system's. Systems not listed use RetroArch's names.
 * A core that maps its system's pad another way has a row of its own. */
static const struct pad_layout {
	const char *systems; /* space separated, with a space at both ends */
	const char *buttons;
} pad_layouts[] = {
	{ " nes fds ", "menu_back:A,menu_confirm:B,select:,settings:" },
	{ " snes satellaview sufami nds ",
	  "menu_back:A,menu_confirm:B,face_north:X,face_west:Y,l1:L,r1:R,select:,settings:" },
	{ " gb gbc megaduck ", "menu_back:A,menu_confirm:B,select:,settings:" },
	{ " gba ", "menu_back:A,menu_confirm:B,l1:L,r1:R,select:,settings:" },
	/* The cores' independent C buttons (alt-map, our default since
	 * 2026-10-21): test EMU-12 holds the table against the cores. */
	{ " n64 ", "menu_confirm:A,face_west:B,menu_back:C \u2193,face_north:C \u2191,l1:C \u2190,"
		   "r1:C \u2192,l2:Z,r2:R,select:L,settings:" },
	{ " megadrive segacd sega32x ",
	  "face_west:A,menu_confirm:B,menu_back:C,l1:X,face_north:Y,r1:Z,select:Mode,settings:" },
	{ " mastersystem gamegear sg1000 ", "menu_confirm:1,menu_back:2,settings:" },
	{ " psx ", "menu_confirm:#1459,menu_back:#1460,face_north:#1461,face_west:#1462,"
		   "l1:L1,r1:R1,l2:L2,r2:R2,l3:L3,r3:R3,select:,settings:" },
	{ " psp ", "menu_confirm:#1459,menu_back:#1460,face_north:#1461,face_west:#1462,l1:L,r1:R,select:,settings:" },
	{ " saturn ", "menu_confirm:A,menu_back:B,l1:C,face_west:X,face_north:Y,r1:Z,l2:L,r2:R,settings:" },
	{ " dreamcast ", "menu_confirm:A,menu_back:B,face_west:X,face_north:Y,l2:L,r2:R,settings:" },
	{ " ngp ", "menu_confirm:A,menu_back:B,settings:Option" },
	{ " pico8 ", "menu_confirm:O,menu_back:X,settings:" },
	{ " pcengine pcecd ", "menu_back:I,menu_confirm:II,select:,settings:Run" },	{ " arq_n64 ", "menu_confirm:A,face_west:B,menu_back:C \u2193,face_north:C \u2190,l1:L,r1:R,l2:Z,settings:" },
	{ " arq_sat ", "menu_confirm:A,menu_back:B,r1:C,face_west:X,face_north:Y,l1:Z,l2:L,r2:R,settings:" },
};

static const char pad_generic[] =
	"menu_back:A,menu_confirm:B,face_north:X,face_west:Y,l1:L,r1:R,l2:L2,r2:R2,l3:L3,r3:R3,select:,settings:";

static const char *pad_buttons(const char *name)
{
	char word[72];

	snprintf(word, sizeof(word), " %s ", name);
	for (size_t i = 0; i < sizeof(pad_layouts) / sizeof(pad_layouts[0]); i++)
		if (strstr(pad_layouts[i].systems, word))
			return pad_layouts[i].buttons;
	return NULL;
}

static const char *system_pad(const char *system, const char *core)
{
	const char *buttons = pad_buttons(core);

	if (!buttons)
		buttons = pad_buttons(system);
	return buttons ? buttons : pad_generic;
}

static int remap_index(const char *control)
{
	for (int i = 0; i < REMAP_COUNT; i++)
		if (!strcmp(remap_controls[i], control))
			return i;
	return -1;
}

/* Explicit per-game overrides; empty = inherited. The cheats are the
 * user's choice for the game: the list (a .cht file) and the indices of
 * the cheats turned on in it ("0,4,7"). */
struct game_overrides {
	char core[64];
	char aspect[16];
	/* The scaling policy, independent of aspect: "" (the default: fit
	 * the screen with the aspect kept, see write_presentation()), "smart"
	 * (RetroArch's Smart integer policy, the default until nightly 3),
	 * "integer" (always the floor factor), "overscale" (always the ceiling
	 * factor, a modest crop instead of a bigger margin) or "off" (no
	 * integer snapping). */
	char scaling[16];
	char filter[128]; /* valid_filter() */
	/* "" (Settings > Bezels), "on", "off" or "user:<image>" (valid_bezel()). */
	char bezel[128];
	char accuracy[16];
	char cheat_file[PATH_MAX];
	char cheats[512];
	/* melonDS-nuubOS: the screen layout (nds_layouts name) and stylus
	 * (off|right|left|dpad) the user last chose in this game, restored at
	 * its next launch (user request 2026-10-18). */
	char nds_layout[16];
	char stylus[8];
	/* Picture in Picture corner (nds_corners), "" = bottom right. */
	char nds_corner[16];
	/* Auto Swap Screens: "1" on, "" off (the default). */
	char nds_autoswap[4];
	/* Nintendo 64: the accessory in the controllers' slot, rumble (the
	 * default, empty) or memory (Controller Pak saves). One slot, as on the
	 * console (user request 2026-10-21: "scelta per gioco"). */
	char n64_pak[8];
	/* Resolution: "" (Auto), "1x"/"2x" for 3D cores, "auto" or a phone
	 * WxH for FreeJ2ME-Plus. */
	char resolution[16];
	/* Frameskip: "" (the user's core option), "off", "auto" or "max". */
	char frameskip[8];
	/* Video driver of a RetroArch core with a Vulkan renderer: "" (Auto,
	 * session_vulkan()), "vulkan" or "gl" (user decision 2026-12-22). */
	char video[8];
	/* Automatic Save (Discord 2026-12-30): "" (on), "off" or, for a game
	 * whose system is off, "on" (session.auto_state). */
	char autosave[4];
	/* Frame-rate aware CPU limit: the step the game needed, its next
	 * launch starts there (no stutter at every launch while it climbs). */
	char cpu_level[4];
	/* Controls: the target of each of remap_controls. */
	char remap[REMAP_COUNT][16];
};

static bool remap_set(const struct game_overrides *o)
{
	for (int i = 0; i < REMAP_COUNT; i++)
		if (o->remap[i][0])
			return true;
	return false;
}

/* "control:target,..." of the controls set. */
static void remap_list(const struct game_overrides *o, char *out, size_t size)
{
	size_t len = 0;

	out[0] = '\0';
	for (int i = 0; i < REMAP_COUNT; i++) {
		int n;

		if (!o->remap[i][0])
			continue;
		n = snprintf(out + len, size - len, "%s%s:%s", len ? "," : "", remap_controls[i], o->remap[i]);
		if (n < 0 || (size_t)n >= size - len)
			break;
		len += (size_t)n;
	}
}

/* Cores whose 3D render resolution Game Settings chooses (user decision
 * 2026-10-27): the option and its 1x (native) and 2x values, matched by the
 * prefix of the core id (bundled and downloaded builds share the keys).
 * Auto keeps the user's core option, except PCSX ReARMed: 1x on the
 * handheld screen, 2x on HDMI (`auto_hdmi`). */
static const struct resolution_option {
	const char *core;
	const char *key;
	const char *x1;
	const char *x2;
	bool auto_hdmi;
} resolution_options[] = {
	{ "pcsx_rearmed", "pcsx_rearmed_neon_enhancement_enable", "disabled", "enabled", true },
	{ "ppsspp", "ppsspp_internal_resolution", "480x272", "960x544", false },
	{ "flycast", "reicast_internal_resolution", "640x480", "1280x960", false },
	{ "yabasanshiro", "yabasanshiro_resolution_mode", "original", "2x", false },
	{ "parallel_n64", "parallel-n64-screensize", "320x240", "640x480", false },
	{ "mupen64plus_next", "mupen64plus-43screensize", "320x240", "640x480", false },
};

/* Flycast's translucent polygon sorting is its emulation accuracy (user
 * decision 2026-10-27, GitHub #16): Fast = per strip (cheaper, smoke, glass
 * and water can be drawn in the wrong order), Accurate = per triangle, the
 * nuubOS default. */
#define FLYCAST_SORTING "reicast_alpha_sorting"
#define FLYCAST_SORTING_FAST "per-strip (fast, least accurate)"
#define FLYCAST_SORTING_ACCURATE "per-triangle (normal)"
/* ...and its shadows (Beacon, 2026-12-07): Accurate draws the polygons in a
 * modifier volume again as the chip shades them; Fast only darkens the
 * picture there, as 1.0 did (~4 ms a frame on the H700 in Crazy Taxi). The
 * core's default on the H700 is off. */
#define FLYCAST_SHADOWS "reicast_accurate_shadows"

static bool flycast_core(const char *core)
{
	return !strncmp(core, "flycast", 7);
}

static const struct resolution_option *resolution_option(const char *core)
{
	for (size_t i = 0; i < sizeof(resolution_options) / sizeof(resolution_options[0]); i++)
		if (!strncmp(core, resolution_options[i].core, strlen(resolution_options[i].core)))
			return &resolution_options[i];
	return NULL;
}

/* Cores whose frameskip Game Settings chooses (user decision 2026-10-29,
 * GitHub #23): Off, Auto (a frame skipped only while the emulation falls
 * behind, at most one in a row) or Max (the same, up to three in a row).
 * Up to two options per core, their values for off/auto/max, and the value
 * a key RetroArch has not written yet holds (the core's default). */
enum { FRAMESKIP_OFF, FRAMESKIP_AUTO, FRAMESKIP_MAX, FRAMESKIP_MODES };
static const char *const frameskip_modes[FRAMESKIP_MODES] = { "off", "auto", "max" };

static const struct frameskip_option {
	const char *core;
	const char *key[2];
	const char *value[2][FRAMESKIP_MODES];
	const char *initial[2];
} frameskip_options[] = {
	{ MELONDS_NUUBOS, { "melonds_frameskip", NULL },
	  { { "disabled", "auto", "auto_max" } }, { "disabled" } },
	{ "flycast", { "reicast_frame_skipping", NULL },
	  { { "disabled", "auto", "auto_max" } }, { "disabled" } },
	{ "ppsspp", { "ppsspp_auto_frameskip", "ppsspp_frameskip" },
	  { { "disabled", "enabled", "enabled" }, { "disabled", "1", "3" } }, { "disabled", "disabled" } },
	{ "pcsx_rearmed", { "pcsx_rearmed_frameskip_type", "pcsx_rearmed_frameskip_interval" },
	  { { "disabled", "auto", "auto" }, { NULL, "1", "3" } }, { "disabled", "3" } },
};

static const struct frameskip_option *frameskip_option(const char *core)
{
	for (size_t i = 0; i < sizeof(frameskip_options) / sizeof(frameskip_options[0]); i++)
		if (!strncmp(core, frameskip_options[i].core, strlen(frameskip_options[i].core)))
			return &frameskip_options[i];
	return NULL;
}

static int frameskip_mode(const char *name)
{
	for (int m = 0; m < FRAMESKIP_MODES; m++)
		if (!strcmp(name, frameskip_modes[m]))
			return m;
	return -1;
}



static volatile sig_atomic_t stop_requested;
static int sigchld_pipe[2] = { -1, -1 };
static struct client clients[MAX_CLIENTS];
static struct session session;
static struct discovery discovery = { .fd = -1 };

static long long monotonic_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void log_msg(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	fflush(stderr);
}

static void handle_stop(int sig)
{
	(void)sig;
	stop_requested = 1;
}

static void handle_sigchld(int sig)
{
	int saved = errno;

	(void)sig;
	if (sigchld_pipe[1] >= 0 && write(sigchld_pipe[1], "c", 1) < 0) {
		/* Pipe full: a wakeup is already pending. */
	}
	errno = saved;
}

/* fork() for a program to start: until its exec the child would have emud's
 * own handlers, and a SIGTERM sent in that moment (a game closed as soon as
 * it was opened) was lost: a wait of QUIT_TIMEOUT_MS instead. Held back
 * around the fork, it ends the child. */
static pid_t fork_child(void)
{
	sigset_t block, old;
	pid_t pid;

	sigemptyset(&block);
	sigaddset(&block, SIGTERM);
	sigaddset(&block, SIGINT);
	sigprocmask(SIG_BLOCK, &block, &old);
	pid = fork();
	if (pid == 0) {
		signal(SIGTERM, SIG_DFL);
		signal(SIGINT, SIG_DFL);
	}
	sigprocmask(SIG_SETMASK, &old, NULL);
	return pid;
}

/* PPSSPP (its own program and RetroArch's core) counts its running copies in
 * shared memory and mutes every one after the first. A copy that crashed or
 * was killed stays on the count: all PSP games were silent until the next
 * restart. emud runs one game at a time, so nobody else is using it. */
static void forget_ppsspp_copies(void)
{
	(void)unlink("/dev/shm/PPSSPP_ID");
}

static void copy_text(char *dst, size_t size, const char *src)
{
	snprintf(dst, size, "%s", src ? src : "");
}

static void trim(char *text)
{
	size_t len = strlen(text);

	while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r' ||
			   isspace((unsigned char)text[len - 1])))
		text[--len] = '\0';
}

/* fclose() after the data reached the card. /userdata is exFAT: a file
 * renamed over the old one before its data was written comes back empty
 * after a crash or a power loss (the emulation settings, 2026-10-29). */
static int close_synced(FILE *fp)
{
	int rc = fflush(fp) != 0 || fsync(fileno(fp)) != 0 ? -1 : 0;

	if (fclose(fp) != 0)
		rc = -1;
	return rc;
}

static int write_all(int fd, const char *data, size_t len)
{
	while (len > 0) {
		ssize_t n = send(fd, data, len, MSG_NOSIGNAL);

		if (n < 0 && errno == ENOTSOCK)
			n = write(fd, data, len);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		data += n;
		len -= (size_t)n;
	}
	return 0;
}

static int mkdir_p(const char *path)
{
	char tmp[PATH_MAX];
	char *p;

	copy_text(tmp, sizeof(tmp), path);
	for (p = tmp + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
			return -1;
		*p = '/';
	}
	if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
		return -1;
	return 0;
}

static bool file_exists(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* The user's own PICO-8 files (EPIC-057): both files, dropped into
 * /userdata/bios/pico-8, enable the native engine at once (no restart). */
static bool pico8_engine_present(void)
{
	return file_exists(PICO8_BIN) && file_exists(PICO8_DAT);
}

/* Copies a nuubOS default into the user's configuration once; the user's
 * own changes (RetroArch Advanced) are never overwritten. */
static int seed_file(const char *src, const char *dst)
{
	char tmp[PATH_MAX];
	char buf[8192];
	int in;
	int out;
	ssize_t n;
	int rc = 0;

	if (file_exists(dst))
		return 0;
	in = open(src, O_RDONLY | O_CLOEXEC);
	if (in < 0)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
	out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (out < 0) {
		close(in);
		return -1;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		if (write(out, buf, (size_t)n) != n) {
			rc = -1;
			break;
		}
	}
	if (n < 0 || fsync(out) != 0)
		rc = -1;
	close(in);
	if (close(out) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, dst) != 0)
		rc = -1;
	if (rc != 0)
		unlink(tmp);
	return rc;
}

/* melonDS-nuubOS on melonDS 1.x (nightly 3) keeps a game's save memory
 * through RetroArch, <rom name>.srm; the old core wrote <rom name>.sav
 * itself into the same folder. The same bytes: copied once when there is
 * no .srm yet, the .sav stays as it is (also for going back). */
static void migrate_nds_save(const char *saves, const char *content)
{
	char name[NAME_MAX + 1];
	char sav[PATH_MAX];
	char srm[PATH_MAX];
	const char *base = strrchr(content, '/');
	char *dot;

	copy_text(name, sizeof(name), base ? base + 1 : content);
	dot = strrchr(name, '.');
	if (dot && dot != name)
		*dot = '\0';
	if (snprintf(sav, sizeof(sav), "%s/%s.sav", saves, name) >= (int)sizeof(sav) ||
	    snprintf(srm, sizeof(srm), "%s/%s.srm", saves, name) >= (int)sizeof(srm))
		return;
	if (!file_exists(sav) || file_exists(srm))
		return;
	if (seed_file(sav, srm) == 0)
		log_msg("nds save %s.sav copied to %s.srm", name, name);
	else
		log_msg("nds save %s.sav could not be copied: %s", name, strerror(errno));
}

/* Appends to dst the "key = value" lines of src whose key dst does not
 * have yet: options of cores added by a newer image reach existing users,
 * values the user already has are never changed. */
static void merge_missing_keys(const char *src, const char *dst)
{
	char line[512];
	char key[128];
	FILE *in = fopen(src, "r");
	FILE *cur;
	FILE *out;

	if (!in)
		return;
	while (fgets(line, sizeof(line), in)) {
		bool present = false;
		char other[512];

		if (sscanf(line, " %127[^ =#] =", key) != 1)
			continue;
		cur = fopen(dst, "r");
		while (cur && !present && fgets(other, sizeof(other), cur)) {
			char k[128];

			present = sscanf(other, " %127[^ =#] =", k) == 1 && !strcmp(k, key);
		}
		if (cur)
			fclose(cur);
		if (present)
			continue;
		out = fopen(dst, "a");
		if (!out)
			break;
		fputs(line, out);
		fclose(out);
	}
	fclose(in);
}

/* Sets key to new_value in the core options file at path when it holds
 * old_value; true when the file was readable. */
static bool update_core_option(const char *path, const char *key,
			       const char *old_value, const char *new_value)
{
	char tmp[PATH_MAX + 8];
	char line[1024];
	bool changed = false;
	FILE *in = fopen(path, "r");
	FILE *out;

	if (!in)
		return false;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	out = fopen(tmp, "w");
	if (!out) {
		fclose(in);
		return false;
	}
	while (fgets(line, sizeof(line), in)) {
		char k[128], v[256];

		if (sscanf(line, " %127[^ =#] = \"%255[^\"]\"", k, v) == 2 &&
		    !strcmp(k, key) && !strcmp(v, old_value)) {
			fprintf(out, "%s = \"%s\"\n", key, new_value);
			changed = true;
		} else {
			fputs(line, out);
		}
	}
	fclose(in);
	if (close_synced(out) != 0 || (changed && rename(tmp, path) != 0)) {
		unlink(tmp);
		return false;
	}
	if (!changed)
		unlink(tmp);
	else
		log_msg("emud: core option %s %s -> %s", key, old_value, new_value);
	return true;
}

/* One-time updates of core option defaults (core-option-updates.conf: id|
 * key|old|new): a key still holding the old default gets the new one, a
 * value the user chose is kept; applied ids are listed in done_path so each
 * runs once per user. */
static void apply_core_option_updates(const char *path, const char *done_path)
{
	char line[512];
	FILE *in = fopen(CORE_OPTION_UPDATES, "r");

	if (!in)
		return;
	while (fgets(line, sizeof(line), in)) {
		char id[96], key[128], old_value[128], new_value[128];
		char done[128];
		bool applied = false;
		FILE *fp;

		if (line[0] == '#' ||
		    sscanf(line, "%95[^|\n]|%127[^|\n]|%127[^|\n]|%127[^|\n]",
			   id, key, old_value, new_value) != 4)
			continue;
		fp = fopen(done_path, "r");
		while (fp && !applied && fgets(done, sizeof(done), fp)) {
			trim(done);
			applied = !strcmp(done, id);
		}
		if (fp)
			fclose(fp);
		if (applied || !update_core_option(path, key, old_value, new_value))
			continue;
		fp = fopen(done_path, "a");
		if (fp) {
			fprintf(fp, "%s\n", id);
			fclose(fp);
		}
	}
	fclose(in);
}

/* The value of key in a core options file. */
static bool read_core_option(const char *path, const char *key, char *out, size_t size)
{
	char line[1024];
	bool found = false;
	FILE *in = fopen(path, "r");

	if (!in)
		return false;
	while (!found && fgets(line, sizeof(line), in)) {
		char k[128], v[256];

		if (sscanf(line, " %127[^ =#] = \"%255[^\"]\"", k, v) == 2 && !strcmp(k, key)) {
			copy_text(out, size, v);
			found = true;
		}
	}
	fclose(in);
	return found;
}

/* Sets key to value in a core options file (appended when missing). */
static void write_core_option(const char *path, const char *key, const char *value)
{
	char tmp[PATH_MAX + 8];
	char line[1024];
	bool done = false;
	FILE *in = fopen(path, "r");
	FILE *out;

	if (!in)
		return;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	out = fopen(tmp, "w");
	if (!out) {
		fclose(in);
		return;
	}
	while (fgets(line, sizeof(line), in)) {
		char k[128];

		if (sscanf(line, " %127[^ =#] =", k) == 1 && !strcmp(k, key)) {
			if (!done)
				fprintf(out, "%s = \"%s\"\n", key, value);
			done = true;
		} else {
			fputs(line, out);
		}
	}
	if (!done)
		fprintf(out, "%s = \"%s\"\n", key, value);
	fclose(in);
	if (close_synced(out) != 0 || rename(tmp, path) != 0)
		unlink(tmp);
}

/* The mode the user's core options give: off, auto, max or custom. */
static const char *frameskip_default(const struct frameskip_option *fs, const char *options)
{
	char value[2][64];

	for (int k = 0; k < 2 && fs->key[k]; k++)
		if (!read_core_option(options, fs->key[k], value[k], sizeof(value[k])))
			copy_text(value[k], sizeof(value[k]), fs->initial[k]);
	for (int m = 0; m < FRAMESKIP_MODES; m++) {
		bool match = true;

		for (int k = 0; k < 2 && fs->key[k]; k++)
			if (fs->value[k][m] && strcmp(value[k], fs->value[k][m]))
				match = false;
		if (match)
			return frameskip_modes[m];
	}
	return "custom";
}

/* Sets a core option for this session only: the user's value comes back
 * when the game ends (after RetroArch wrote its options). */
static void session_core_option(const char *key, const char *value)
{
	int n = session.opt_restore_count;

	if (n >= 8 || !read_core_option(session.core_options, key,
					 session.opt_restore_value[n],
					 sizeof(session.opt_restore_value[n])))
		return;
	copy_text(session.opt_restore_key[n], sizeof(session.opt_restore_key[n]), key);
	session.opt_restore_count++;
	write_core_option(session.core_options, key, value);
}

static void restore_session_core_options(void)
{
	for (int i = session.opt_restore_count - 1; i >= 0; i--)
		write_core_option(session.core_options, session.opt_restore_key[i],
				  session.opt_restore_value[i]);
	session.opt_restore_count = 0;
}

static bool bios_present(const char *name)
{
	char path[PATH_MAX];

	snprintf(path, sizeof(path), "%s/%s", BIOS_DIR, name);
	return access(path, R_OK) == 0;
}

/* A core option's value, the core's default when RetroArch has not written
 * it yet (then written, so session_core_option can restore it). */
static void core_option_or_default(const char *path, const char *key, const char *def,
				   char *out, size_t size)
{
	if (!read_core_option(path, key, out, size)) {
		write_core_option(path, key, def);
		copy_text(out, size, def);
	}
}

/* Amiga (PUAE), QA 2026-11-30: with the model and Kickstart on
 * Automatic, PUAE picks the model by the content (floppy A500, hard disk /
 * WHDLoad A1200) and needs that model's Kickstart; a missing one left a dark
 * screen ("Kickstart ROM not found") although bios.conf calls the Kickstart
 * optional. For this session: the floppy model whose Kickstart is present
 * (A500 KS 1.3, A500+ KS 2.04, A1200 KS 3.1, in that order; hard disks need
 * KS 3.1), else the built-in AROS. A model or Kickstart the user chose stays. */
static const struct {
	const char *model;
	const char *file;
	const char *alt;
} amiga_kickstarts[] = {
	{ "A500", "kick34005.A500", "amiga-os-130.rom" },
	{ "A500PLUS", "kick37175.A500", "amiga-os-204.rom" },
	{ "A1200", "kick40068.A1200", "amiga-os-310-a1200.rom" },
};
#define AMIGA_KICKSTARTS (int)(sizeof(amiga_kickstarts) / sizeof(amiga_kickstarts[0]))

static bool amiga_kickstart(int i)
{
	return bios_present(amiga_kickstarts[i].file) || bios_present(amiga_kickstarts[i].alt);
}

static void amiga_platform(const char *path)
{
	const char *ext = strrchr(session.content, '.');
	bool hd = ext && (!strcasecmp(ext, ".hdf") || !strcasecmp(ext, ".hdz") || !strcasecmp(ext, ".lha"));
	const char *key = hd ? "puae_model_hd" : "puae_model_fd";
	char value[64];
	int need = -1;

	core_option_or_default(path, "puae_model", "auto", value, sizeof(value));
	if (strcmp(value, "auto"))
		return;
	core_option_or_default(path, "puae_kickstart", "auto", value, sizeof(value));
	if (strcmp(value, "auto"))
		return;
	core_option_or_default(path, key, hd ? "A1200" : "A500", value, sizeof(value));
	if (!strcmp(value, "A500") || !strcmp(value, "A500OG") || !strcmp(value, "A2000OG"))
		need = 0;
	else if (!strcmp(value, "A500PLUS"))
		need = 1;
	else if (!strcmp(value, "A1200") || !strcmp(value, "A1200OG"))
		need = 2;
	if (need < 0 || amiga_kickstart(need))
		return;	/* another model the user set, or its Kickstart is there */
	for (int i = hd ? 2 : 0; i < AMIGA_KICKSTARTS; i++)
		if (amiga_kickstart(i)) {
			session_core_option(key, amiga_kickstarts[i].model);
			log_msg("emud: amiga: no Kickstart for %s, %s for this session", value,
				amiga_kickstarts[i].model);
			return;
		}
	session_core_option("puae_kickstart", "aros");
	log_msg("emud: amiga: no Kickstart, AROS for this session");
}

/* Neo Geo (Geolith), QA 2026-11-30: bios.conf accepts either BIOS, but the
 * core starts the system its option names (default AES, aes.zip) and fails
 * without that file. For this session: the system whose BIOS is present
 * (MVS = neogeo.zip). The Universe BIOS or a system whose BIOS is there
 * stays. */
static void neogeo_platform(const char *path)
{
	char value[16];

	core_option_or_default(path, "geolith_system_type", "aes", value, sizeof(value));
	if (!strcmp(value, "aes") && !bios_present("aes.zip") && bios_present("neogeo.zip")) {
		session_core_option("geolith_system_type", "mvs");
		log_msg("emud: geolith: no aes.zip, MVS for this session");
	} else if (!strcmp(value, "mvs") && !bios_present("neogeo.zip") && bios_present("aes.zip")) {
		session_core_option("geolith_system_type", "aes");
		log_msg("emud: geolith: no neogeo.zip, AES for this session");
	}
}

/* Copies every file of src missing in dst (recursively). Existing files are
 * the user's and are never replaced. */
static void seed_tree(const char *src, const char *dst)
{
	DIR *dir = opendir(src);
	struct dirent *entry;

	if (!dir)
		return;
	if (mkdir_p(dst) != 0) {
		closedir(dir);
		return;
	}
	while ((entry = readdir(dir)) != NULL) {
		char from[PATH_MAX];
		char to[PATH_MAX];
		struct stat st;

		if (entry->d_name[0] == '.')
			continue;
		snprintf(from, sizeof(from), "%s/%s", src, entry->d_name);
		snprintf(to, sizeof(to), "%s/%s", dst, entry->d_name);
		if (stat(from, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			seed_tree(from, to);
		else if (S_ISREG(st.st_mode) && seed_file(from, to) != 0)
			log_msg("emud: could not provide %s", to);
	}
	closedir(dir);
}

/* Support files of the image (SYSTEM_FILES, ~110 MB / 600 files: PPSSPP
 * assets, ScummVM data, blueMSX databases, EmuTOS) are copied to BIOS_DIR
 * by a low-priority child once per service start: a new image brings new
 * files. Done inside LAUNCH it held the reply for tens of seconds after a
 * flash (fsync per file on exFAT), past Home's 8 s wait: "could not be
 * started", then the game came up anyway (user report 2026-10-17). */
#define SYSTEM_FILE_CORES "ppsspp_nuubos,ppsspp,scummvm,hatari,bluemsx"

static bool list_has(const char *list, const char *name);

static pid_t seed_pid = -1;

static void start_system_seed(void)
{
	pid_t pid = fork_child();

	if (pid == 0) {
		if (nice(19) == -1) {
			/* copies at normal priority */
		}
		/* At boot not before nuubUI is ready (at the latest 60 s on):
		 * even with nothing to copy, the walk (a lookup per file on the
		 * image and on exFAT) read ~27 MB from the card during the UI's
		 * own start (CubeXX 2026-10-22; nice is no I/O priority with
		 * mq-deadline; docs/dev/platform.md "Boot time"). */
		for (int i = 0; i < 300 && access(UI_READY, F_OK) != 0; i++)
			usleep(200000);
		seed_tree(SYSTEM_FILES, BIOS_DIR);
		_exit(0);
	}
	if (pid < 0)
		seed_tree(SYSTEM_FILES, BIOS_DIR);
	else
		seed_pid = pid;
}

/* A core that reads those files waits for a copy still running. */
static void wait_system_seed(const char *core)
{
	if (seed_pid <= 0 || !list_has(SYSTEM_FILE_CORES, core))
		return;
	while (waitpid(seed_pid, NULL, 0) < 0 && errno == EINTR)
		;
	seed_pid = -1;
}

/* ------------------------------------------------------------------ */
/* Notifications (EPIC-006): typed events, the renderer localizes.     */
/* ------------------------------------------------------------------ */

static void notify_state(const char *event, int slot, const char *op)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.state", event);
	if (slot != AUTO_SLOT)
		nuubos_notify_int(&n, "slot", slot);
	if (op)
		nuubos_notify_str(&n, "op", op);
	(void)nuubos_notify_send(&n);
}

static void notify_failed(const char *reason)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.session", "game.failed");
	nuubos_notify_str(&n, "reason", reason);
	(void)nuubos_notify_send(&n);
}

static void notify_storage_lost(void)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.session", "game.storage_lost");
	(void)nuubos_notify_send(&n);
}

/* The game's saves and states have nowhere to go: said before playing, not
 * after hours of it (audit 2026-12-28). exFAT turns read-only by itself after
 * an error. */
static void notify_no_saving(void)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.session", "game.no_saving");
	(void)nuubos_notify_send(&n);
}

static bool can_save(const char *dir)
{
	struct statvfs v;

	if (statvfs(dir, &v) != 0)
		return true;
	return !(v.f_flag & ST_RDONLY) &&
	       (unsigned long long)v.f_bavail * v.f_frsize >= SAVES_MIN_FREE;
}

static void notify_slot(int slot)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.state", "game.slot");
	nuubos_notify_int(&n, "slot", slot);
	(void)nuubos_notify_send(&n);
}

static void notify_screenshot(bool ok)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.screenshot",
			    ok ? "game.screenshot.saved" : "game.screenshot.failed");
	(void)nuubos_notify_send(&n);
}

/* An action hardcore mode does not allow (save/load state, slot,
 * fast-forward). */
static void notify_hardcore(void)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.state", "game.hardcore");
	(void)nuubos_notify_send(&n);
}

static void notify_fast_forward(bool on)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.fastforward", "game.fastforward");
	nuubos_notify_str(&n, "state", on ? "on" : "off");
	(void)nuubos_notify_send(&n);
}

static void notify_screens(int layout)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.screens", "game.screens");
	nuubos_notify_str(&n, "layout", nds_layouts[layout].name);
	(void)nuubos_notify_send(&n);
}

/* state=off|right|left|dpad: the control moving the stylus. */
static void notify_stylus(const char *state)
{
	struct nuubos_notify n;

	nuubos_notify_begin(&n, "POST", "game.stylus", "game.stylus");
	nuubos_notify_str(&n, "state", state);
	(void)nuubos_notify_send(&n);
}

/* ------------------------------------------------------------------ */
/* Snapshot                                                            */
/* ------------------------------------------------------------------ */

static const char *state_name(void)
{
	switch (session.state) {
	case SESSION_RUNNING:
		return "running";
	case SESSION_EXITING:
		return "exiting";
	default:
		return "idle";
	}
}

static size_t build_status(char *out, size_t size)
{
	int n = snprintf(out, size,
			 "state=%s\n"
			 "game=%s\n"
			 "system=%s\n"
			 "core=%s\n"
			 "native=%d\n"
			 "paused=%d\n"
			 "slot=%d\n"
			 "fast_forward=%d\n"
			 "state_busy=%d\n"
			 "slots=%d\n"
			 "overlay=%d\n"
			 "overlay_items=%s\n"
			 "retroarch_menu=%d\n"
			 "quiet_notifications=%d\n"
			 "menu=%d\n"
			 "fps=%.1f\n"
			 "hardcore=%d\n"
			 "cheats_on=%d\n"
			 "netplay=%s\n"
			 "netplay_peers=%d\n"
			 "netplay_peer=%s\n"
			 "nds_layout=%d\n"
			 "nds_corner=%d\n"
			 "nds_autoswap=%d\n"
			 "stylus=%s\n"
			 "disc=%d\n"
			 "discs=%d\n"
			 "quitting=%d\n"
			 "standalone=%d\n"
			 "end=1\n",
			 state_name(),
			 session.state == SESSION_IDLE ? "" : session.game,
			 session.state == SESSION_IDLE ? "" : session.system,
			 session.state == SESSION_IDLE ? "" : session.core,
			 session.state != SESSION_IDLE && native_core(session.core) ? 1 : 0,
			 session.paused ? 1 : 0,
			 session.slot,
			 session.fast_forward ? 1 : 0,
			 session.pending != PENDING_NONE ? 1 : 0,
			 session.state == SESSION_IDLE ? DEFAULT_SLOTS : session.settings.slots,
			 session.state != SESSION_IDLE && session.settings.overlay ? 1 : 0,
			 session.state == SESSION_IDLE ? "" : session.settings.overlay_items,
			 session.state != SESSION_IDLE && session.settings.retroarch_menu &&
			 !native_core(session.core) ? 1 : 0,
			 session.state != SESSION_IDLE && session.settings.quiet_notifications ? 1 : 0,
			 session.menu ? 1 : 0,
			 session.fps,
			 session.state != SESSION_IDLE && session.hardcore ? 1 : 0,
			 session.cheats_on,
			 session.state == SESSION_IDLE ? "off"
			 : session.netplay == NET_HOST ? "host"
			 : session.netplay == NET_CLIENT ? "client"
			 : session.net_launch[0] ? "starting" : "off",
			 session.net_peers, session.net_peer,
			 /* melonDS-nuubOS only (Quick Menu rows), else -1/off. */
			 session.state != SESSION_IDLE && !strcmp(session.core, MELONDS_NUUBOS)
			 ? session.nds_layout : -1,
			 session.nds_corner,
			 session.state != SESSION_IDLE && session.nds_autoswap ? 1 : 0,
			 session.state != SESSION_IDLE && session.stylus ? session.stylus_control : "off",
			 session.disc, session.discs,
			 /* The game is closing: quit asked (its automatic save may
			 * still run) or RetroArch exiting. The Quick Menu covers it
			 * with the closing screen; not when it restarts as netplay
			 * host. */
			 !session.relaunch_host && !session.relaunch_native &&
			 (session.state == SESSION_EXITING ||
			  (session.state == SESSION_RUNNING && session.quit_requested)) ? 1 : 0,
			 session.state != SESSION_IDLE && session.standalone ? 1 : 0);

	return n < 0 ? 0 : (size_t)n < size ? (size_t)n : size - 1;
}

static void close_client(struct client *c)
{
	if (c->fd >= 0)
		close(c->fd);
	c->fd = -1;
	c->subscribed = false;
	c->used = 0;
	if (session.power_client >= 0 && &clients[session.power_client] == c)
		session.power_client = -1;
	discovery.waiting[c - clients] = false;
}

static void reply(struct client *c, const char *text)
{
	if (c->fd >= 0 && write_all(c->fd, text, strlen(text)) != 0)
		close_client(c);
}

/* Low-latency Wi-Fi (radio power save off) while a netplay session runs:
 * nuubos-wifid watches this directory (battery audit 2026-10-14). */
#define LOW_LATENCY_MARK RUN_ROOT "/low-latency/emud"

static void sync_low_latency(void)
{
	static int marked = -1;
	int want = session.state != SESSION_IDLE &&
		   (session.net_launch[0] || session.netplay != NET_OFF);

	if (want == marked)
		return;
	if (want) {
		int fd;

		(void)mkdir(RUN_ROOT "/low-latency", 0755);
		fd = open(LOW_LATENCY_MARK, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
		if (fd >= 0)
			close(fd);
	} else {
		(void)unlink(LOW_LATENCY_MARK);
	}
	marked = want;
}

static void notify_subscribers(void)
{
	char status[768];

	sync_low_latency();
	size_t len = build_status(status, sizeof(status));
	int i;

	for (i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd < 0 || !clients[i].subscribed)
			continue;
		if (write_all(clients[i].fd, status, len) != 0)
			close_client(&clients[i]);
	}
}

/* ------------------------------------------------------------------ */
/* Other services                                                      */
/* ------------------------------------------------------------------ */

static int connect_socket(const char *path, int timeout_ms)
{
	struct sockaddr_un addr;
	struct timeval tv;
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

	if (fd < 0)
		return -1;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	copy_text(addr.sun_path, sizeof(addr.sun_path), path);
	tv.tv_sec = timeout_ms / 1000;
	tv.tv_usec = (timeout_ms % 1000) * 1000;
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	(void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static int read_line_fd(int fd, char *out, size_t size)
{
	size_t used = 0;

	while (used + 1 < size) {
		char c;
		ssize_t n = read(fd, &c, 1);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return -1;
		if (c == '\n')
			break;
		out[used++] = c;
	}
	out[used] = '\0';
	return 0;
}

/* One request/one line reply to nuubos-libraryd. */
static int library_request(const char *command, char *reply_out, size_t size)
{
	int fd = connect_socket(LIBRARY_SOCKET, LIBRARY_TIMEOUT_MS);
	int rc;

	if (fd < 0)
		return -1;
	if (write_all(fd, command, strlen(command)) != 0 ||
	    write_all(fd, "\n", 1) != 0) {
		close(fd);
		return -1;
	}
	rc = read_line_fd(fd, reply_out, size);
	close(fd);
	return rc;
}

static void library_session(const char *verb, const char *game)
{
	char command[128];
	char answer[128];

	if (session.menu || session.splore || !game || !game[0])
		return;
	snprintf(command, sizeof(command), "%s\t%s", verb, game);
	if (library_request(command, answer, sizeof(answer)) != 0 ||
	    strcmp(answer, "OK") != 0)
		log_msg("emud: libraryd %s %s failed: %s", verb, game,
			answer[0] ? answer : "no reply");
}

/* Splore keeps its downloaded carts in the user's PICO-8 BBS cache
 * ($HOME/.lexaloffle/pico-8/bbs/carts). Copy carts the shared library
 * does not have yet into USERDATA/roms/pico8 and ask libraryd to scan,
 * so a cart downloaded in Splore is in the PICO-8 library too. Existing
 * library files are never replaced. A per-user marker remembers carts
 * already offered, so a game deleted from the library stays deleted.
 * PICO-8 .p8.png carts carry a 128x128 label at (16, 24): the missing
 * library cover is cropped from it (same shape as the scraped covers). */
#define PICO8_SPLORE_SYNC_DIR "appdata/nuubos-emulation/pico8-splore-synced"
#define PICO8_COVER_DIR USERDATA "/library/covers/pico8"
#define PICO8_LABEL_X 16
#define PICO8_LABEL_Y 24
#define PICO8_LABEL_SIZE 128
#define PICO8_PNG_MAX (16U * 1024U * 1024U)

static bool pico8_cart_name(const char *name)
{
	size_t len = strlen(name);

	if (!len || name[0] == '.')
		return false;
	for (const char *p = name; *p; p++)
		if (*p == '\t' || *p == '\n' || *p == '\r')
			return false;
	return (len > 7 && !strcasecmp(name + len - 7, ".p8.png")) ||
	       (len > 3 && !strcasecmp(name + len - 3, ".p8"));
}

static bool pico8_cart_has_label(const char *name)
{
	size_t len = strlen(name);

	return len > 7 && !strcasecmp(name + len - 7, ".p8.png");
}

static bool pico8_cover_path(const char *cart_name, char *out, size_t size)
{
	return pico8_cart_has_label(cart_name) &&
	       snprintf(out, size, PICO8_COVER_DIR "/%s", cart_name) < (int)size;
}

static bool pico8_splore_synced(const char *dir, const char *name)
{
	char path[PATH_MAX];

	return snprintf(path, sizeof(path), "%s/%s.synced", dir, name) < (int)sizeof(path) &&
	       file_exists(path);
}

static void pico8_mark_splore_synced(const char *dir, const char *name)
{
	char path[PATH_MAX];
	int fd;

	if (snprintf(path, sizeof(path), "%s/%s.synced", dir, name) >= (int)sizeof(path))
		return;
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd >= 0)
		close(fd);
}

static uint32_t png_be32(const unsigned char *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void png_put32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

static int png_put_chunk(FILE *fp, const char *type, const unsigned char *data, uLong len)
{
	unsigned char hdr[4];
	unsigned char crc_bytes[4];
	uLong crc;

	png_put32(hdr, (uint32_t)len);
	if (fwrite(hdr, 1, 4, fp) != 4 || fwrite(type, 1, 4, fp) != 4)
		return -1;
	if (len && fwrite(data, 1, (size_t)len, fp) != (size_t)len)
		return -1;
	crc = crc32(0L, Z_NULL, 0);
	crc = crc32(crc, (const Bytef *)type, 4);
	if (len)
		crc = crc32(crc, data, (uInt)len);
	png_put32(crc_bytes, (uint32_t)crc);
	return fwrite(crc_bytes, 1, 4, fp) == 4 ? 0 : -1;
}

static int pico8_read_file(const char *path, unsigned char **out, size_t *out_len)
{
	struct stat st;
	unsigned char *buf;
	size_t len;
	size_t got = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    (unsigned long long)st.st_size > PICO8_PNG_MAX) {
		close(fd);
		return -1;
	}
	len = (size_t)st.st_size;
	buf = malloc(len);
	if (!buf) {
		close(fd);
		return -1;
	}
	while (got < len) {
		ssize_t n = read(fd, buf + got, len - got);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			free(buf);
			close(fd);
			return -1;
		}
		got += (size_t)n;
	}
	close(fd);
	*out = buf;
	*out_len = len;
	return 0;
}

static int png_paeth(int a, int b, int c)
{
	int p = a + b - c;
	int pa = abs(p - a);
	int pb = abs(p - b);
	int pc = abs(p - c);

	if (pa <= pb && pa <= pc)
		return a;
	return pb <= pc ? b : c;
}

/* Reads the 128x128 RGB label of a PICO-8 160x205 .p8.png into rgb
 * (128*128*3 bytes). Returns 0 on success, -1 on anything unexpected. */
static int pico8_png_label(const char *path, unsigned char *rgb)
{
	static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	unsigned char *file = NULL;
	size_t file_len = 0;
	unsigned char *idat = NULL;
	size_t idat_len = 0;
	size_t idat_cap = 0;
	uint32_t width = 0, height = 0;
	int bit_depth = 0, color_type = 0, interlace = 0;
	bool seen_ihdr = false;
	unsigned char *raw = NULL;
	int rc = -1;
	size_t pos;
	size_t rowbytes, expected, bpp;
	int channels;
	z_stream strm;
	int zr;

	if (pico8_read_file(path, &file, &file_len) != 0)
		return -1;
	if (file_len < 8 || memcmp(file, sig, sizeof(sig)) != 0)
		goto out;
	for (pos = 8; pos + 12 <= file_len;) {
		uint32_t len = png_be32(file + pos);
		const unsigned char *type = file + pos + 4;
		const unsigned char *data = file + pos + 8;

		if ((size_t)len > file_len - pos - 12)
			goto out;
		if (!memcmp(type, "IHDR", 4)) {
			if (len != 13)
				goto out;
			width = png_be32(data);
			height = png_be32(data + 4);
			bit_depth = data[8];
			color_type = data[9];
			if (data[10] != 0 || data[11] != 0)
				goto out;
			interlace = data[12];
			seen_ihdr = true;
		} else if (!memcmp(type, "IDAT", 4)) {
			size_t need;

			if (!seen_ihdr)
				goto out;
			need = idat_len + len;
			if (need > PICO8_PNG_MAX || need < idat_len)
				goto out;
			if (need > idat_cap) {
				size_t cap = idat_cap ? idat_cap : 4096;
				unsigned char *grown;

				while (cap < need)
					cap *= 2;
				if (cap > PICO8_PNG_MAX)
					cap = need;
				grown = realloc(idat, cap);
				if (!grown)
					goto out;
				idat = grown;
				idat_cap = cap;
			}
			memcpy(idat + idat_len, data, len);
			idat_len += len;
		} else if (!memcmp(type, "IEND", 4)) {
			break;
		}
		pos += (size_t)len + 12;
	}
	if (!seen_ihdr || !idat_len || interlace != 0 || bit_depth != 8 ||
	    (color_type != 2 && color_type != 6) ||
	    width < PICO8_LABEL_X + PICO8_LABEL_SIZE ||
	    height < PICO8_LABEL_Y + PICO8_LABEL_SIZE ||
	    width > 2048 || height > 2048)
		goto out;
	channels = color_type == 6 ? 4 : 3;
	rowbytes = (size_t)width * (size_t)channels;
	expected = (size_t)height * (rowbytes + 1);
	if (expected > PICO8_PNG_MAX - 1)
		goto out;
	raw = malloc(expected + 1);
	if (!raw)
		goto out;
	memset(&strm, 0, sizeof(strm));
	if (inflateInit(&strm) != Z_OK)
		goto out;
	strm.next_in = idat;
	strm.avail_in = (uInt)idat_len;
	strm.next_out = raw;
	strm.avail_out = (uInt)(expected + 1);
	zr = inflate(&strm, Z_FINISH);
	{
		size_t produced = (size_t)strm.total_out;

		inflateEnd(&strm);
		if (zr != Z_STREAM_END || produced != expected)
			goto out;
	}
	bpp = (size_t)channels;
	for (uint32_t y = 0; y < height; y++) {
		unsigned char *row = raw + (size_t)y * (rowbytes + 1);
		unsigned char *cur = row + 1;
		unsigned char *prev = y ? raw + (size_t)(y - 1) * (rowbytes + 1) + 1 : NULL;

		switch (row[0]) {
		case 0:
			break;
		case 1:
			for (size_t i = bpp; i < rowbytes; i++)
				cur[i] = (unsigned char)(cur[i] + cur[i - bpp]);
			break;
		case 2:
			if (prev)
				for (size_t i = 0; i < rowbytes; i++)
					cur[i] = (unsigned char)(cur[i] + prev[i]);
			break;
		case 3:
			for (size_t i = 0; i < rowbytes; i++) {
				unsigned a = i >= bpp ? cur[i - bpp] : 0;
				unsigned b = prev ? prev[i] : 0;

				cur[i] = (unsigned char)(cur[i] + ((a + b) >> 1));
			}
			break;
		case 4:
			for (size_t i = 0; i < rowbytes; i++) {
				int a = i >= bpp ? cur[i - bpp] : 0;
				int b = prev ? prev[i] : 0;
				int c = prev && i >= bpp ? prev[i - bpp] : 0;

				cur[i] = (unsigned char)(cur[i] + png_paeth(a, b, c));
			}
			break;
		default:
			goto out;
		}
	}
	for (int y = 0; y < PICO8_LABEL_SIZE; y++) {
		const unsigned char *src = raw + (size_t)(PICO8_LABEL_Y + y) * (rowbytes + 1) + 1 +
					   (size_t)PICO8_LABEL_X * (size_t)channels;
		unsigned char *dst = rgb + (size_t)y * PICO8_LABEL_SIZE * 3;

		if (channels == 4) {
			for (int x = 0; x < PICO8_LABEL_SIZE; x++) {
				dst[x * 3] = src[x * 4];
				dst[x * 3 + 1] = src[x * 4 + 1];
				dst[x * 3 + 2] = src[x * 4 + 2];
			}
		} else {
			memcpy(dst, src, PICO8_LABEL_SIZE * 3);
		}
	}
	rc = 0;
out:
	free(raw);
	free(idat);
	free(file);
	return rc;
}

static int pico8_write_cover(const char *cart, const char *out)
{
	static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	unsigned char rgb[PICO8_LABEL_SIZE * PICO8_LABEL_SIZE * 3];
	unsigned char ihdr[13];
	unsigned char *raw = NULL;
	unsigned char *comp = NULL;
	size_t raw_len = (size_t)PICO8_LABEL_SIZE * (1 + PICO8_LABEL_SIZE * 3);
	uLongf comp_len;
	char tmp[PATH_MAX];
	FILE *fp = NULL;
	int ok;
	int rc = -1;

	if (pico8_png_label(cart, rgb) != 0 || mkdir_p(PICO8_COVER_DIR) != 0)
		return -1;
	raw = malloc(raw_len);
	if (!raw)
		return -1;
	for (int y = 0; y < PICO8_LABEL_SIZE; y++) {
		unsigned char *row = raw + (size_t)y * (1 + PICO8_LABEL_SIZE * 3);

		row[0] = 0;
		memcpy(row + 1, rgb + (size_t)y * PICO8_LABEL_SIZE * 3, PICO8_LABEL_SIZE * 3);
	}
	comp_len = compressBound((uLong)raw_len);
	comp = malloc((size_t)comp_len);
	if (!comp || compress2(comp, &comp_len, raw, (uLong)raw_len, Z_DEFAULT_COMPRESSION) != Z_OK)
		goto out;
	png_put32(ihdr, PICO8_LABEL_SIZE);
	png_put32(ihdr + 4, PICO8_LABEL_SIZE);
	ihdr[8] = 8;
	ihdr[9] = 2;
	ihdr[10] = 0;
	ihdr[11] = 0;
	ihdr[12] = 0;
	if (snprintf(tmp, sizeof(tmp), "%s.tmp", out) >= (int)sizeof(tmp))
		goto out;
	fp = fopen(tmp, "wb");
	if (!fp)
		goto out;
	ok = fwrite(sig, 1, sizeof(sig), fp) == sizeof(sig) &&
	     png_put_chunk(fp, "IHDR", ihdr, sizeof(ihdr)) == 0 &&
	     png_put_chunk(fp, "IDAT", comp, comp_len) == 0 &&
	     png_put_chunk(fp, "IEND", NULL, 0) == 0;
	if (close_synced(fp) != 0)
		ok = 0;
	fp = NULL;
	if (!ok || rename(tmp, out) != 0) {
		unlink(tmp);
		goto out;
	}
	rc = 0;
out:
	if (fp)
		fclose(fp);
	free(comp);
	free(raw);
	return rc;
}

static void sync_splore_carts(const char *user)
{
	char src[PATH_MAX];
	char dst[PATH_MAX];
	char synced[PATH_MAX];
	char answer[128] = "";
	DIR *dir;
	struct dirent *de;
	int added_carts = 0;
	int added_covers = 0;

	if (!user || !user[0])
		return;
	snprintf(src, sizeof(src), USERS_DIR "/%s/appdata/pico8/.lexaloffle/pico-8/bbs/carts", user);
	snprintf(dst, sizeof(dst), USERDATA "/roms/pico8");
	snprintf(synced, sizeof(synced), USERS_DIR "/%s/" PICO8_SPLORE_SYNC_DIR, user);
	dir = opendir(src);
	if (!dir)
		return;
	if (mkdir_p(dst) != 0 || mkdir_p(synced) != 0) {
		closedir(dir);
		return;
	}
	while ((de = readdir(dir)) != NULL) {
		char from[PATH_MAX];
		char to[PATH_MAX];
		char cover[PATH_MAX];
		struct stat st;
		bool marked;

		if (!pico8_cart_name(de->d_name))
			continue;
		if (snprintf(from, sizeof(from), "%s/%s", src, de->d_name) >= (int)sizeof(from) ||
		    snprintf(to, sizeof(to), "%s/%s", dst, de->d_name) >= (int)sizeof(to))
			continue;
		if (stat(from, &st) != 0 || !S_ISREG(st.st_mode))
			continue;
		marked = pico8_splore_synced(synced, de->d_name);
		if (!file_exists(to)) {
			if (marked)
				continue; /* deleted from the library by the user */
			if (seed_file(from, to) != 0) {
				log_msg("emud: could not add Splore cart %s to the library", de->d_name);
				continue;
			}
			added_carts++;
		}
		if (pico8_cover_path(de->d_name, cover, sizeof(cover)) && !file_exists(cover)) {
			if (pico8_write_cover(from, cover) == 0)
				added_covers++;
			else
				log_msg("emud: could not make a cover for Splore cart %s", de->d_name);
		}
		if (!marked)
			pico8_mark_splore_synced(synced, de->d_name);
	}
	closedir(dir);
	if (added_carts || added_covers) {
		log_msg("emud: Splore sync added %d cart(s), %d cover(s) to the library",
			added_carts, added_covers);
		if (library_request("SCAN", answer, sizeof(answer)) != 0 ||
		    strcmp(answer, "OK") != 0)
			log_msg("emud: libraryd SCAN failed: %s", answer[0] ? answer : "no reply");
	}
}

/* Game gamepads stay on for as long as this connection is open: if emud
 * dies, inputd gives the controllers back to the nuubUI by itself. */
static int input_gamepads_on(bool guide)
{
	char answer[64];
	const char *on = guide ? "GAMEPADS ON guide\n" : "GAMEPADS ON\n";
	int fd = connect_socket(INPUT_SOCKET, 1000);

	if (fd < 0)
		return -1;
	if (write_all(fd, on, strlen(on)) != 0 ||
	    read_line_fd(fd, answer, sizeof(answer)) != 0 ||
	    strcmp(answer, "OK") != 0) {
		close(fd);
		return -1;
	}
	/* The screenshot chord comes here (RetroArch's own picture of the
	 * game); without this inputd captures the screen as shown. */
	if (write_all(fd, "SCREENSHOTS OWN\n", 16) != 0 ||
	    read_line_fd(fd, answer, sizeof(answer)) != 0) {
		close(fd);
		return -1;
	}
	(void)fcntl(fd, F_SETFL, O_NONBLOCK);
	return fd;
}

static bool read_active_user(char *out, size_t size)
{
	FILE *fp = fopen(ACTIVE_USER_FILE, "r");

	out[0] = '\0';
	if (!fp)
		return false;
	if (!fgets(out, (int)size, fp))
		out[0] = '\0';
	fclose(fp);
	trim(out);
	/* Users are UUIDs: never build paths from anything else. */
	for (const char *p = out; *p; p++)
		if (!isxdigit((unsigned char)*p) && *p != '-')
			return false;
	return out[0] != '\0';
}

/* Data on SD2 (nuubos-storagectl, GitHub #24): BIOS files, saves or states
 * on the SD2 card while it is away (or moving): a game would start without
 * them and write nowhere, so it waits for the card. */
static bool data_away(void)
{
	FILE *fp = fopen("/run/nuubos/storage/data.status", "r");
	char line[256], on[160] = "", state[32] = "";

	if (!fp)
		return false;
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (!strncmp(line, "DATA_ON=", 8))
			copy_text(on, sizeof(on), line + 8);
		else if (!strncmp(line, "DATA_STATE=", 11))
			copy_text(state, sizeof(state), line + 11);
	}
	fclose(fp);
	if (strcmp(state, "offline") && strcmp(state, "moving"))
		return false;
	for (char *tok = strtok(on, ","); tok; tok = strtok(NULL, ","))
		if (!strcmp(tok, "bios") || !strcmp(tok, "saves") || !strcmp(tok, "states"))
			return true;
	return false;
}

/* Systems whose cores finish a frame early enough for Mesa's commit-first
 * swap (see NUUBOS_SWAP_WAIT_AFTER at the launch). A list of the light
 * ones, not of the heavy ones (2026-12-12, CubeXX in Battery Saver,
 * seconds under 58 fps with / without it): Out Run (FBNeo) 55/60 avg 45 ->
 * 0/60, Street Fighter Alpha 3 11/45 -> 0, Star Fox (SNES Super FX) 38/45
 * avg 51 -> 0, Virtua Racing (32X) 26/45 -> 0, Double Dragon 5/75 -> 0;
 * Mega Drive, PC Engine, GBA, MSX, NES unchanged with it. The emulation of
 * frame N+1 cannot overlap the GPU drawing N, so a core that needs more
 * than a few ms a frame repeats frames; a system missing here only keeps
 * the default swap order (about one frame more of input latency). */
/* Cores whose frames keep PanVK busy for about a refresh or more (3D
 * hardware renderers): they need a deeper Vulkan swap chain. */
static bool gpu_heavy_core(const char *core)
{
	return !strncmp(core, "flycast", 7) || !strncmp(core, "ppsspp", 6);
}

static bool commit_first_system(const char *system)
{
	static const char *const light[] = {
		"nes", "fds", "gb", "gbc", "gba", "megaduck", "pokemini", "supervision",
		"mastersystem", "gamegear", "sg1000", "megadrive", "pcengine", "pcecd",
		"ngp", "wonderswan", "lynx", "virtualboy", "msx", "coleco",
		"intellivision", "vectrex", "channelf", "odyssey2", "atari2600",
		"atari5200", "atari7800", "zxspectrum", "amstradcpc", "gamate",
		"gamecom", "pico8", "tic80", "lutro", NULL
	};
	int i;

	for (i = 0; light[i]; i++)
		if (!strcmp(system, light[i]))
			return true;
	return false;
}

/* Frame-rate aware CPU limit (docs/dev/perf-power.md 3.1). Up to 1032 MHz
 * the H700 runs at 900 mV, 1416 MHz needs ~1.1 V; schedutil still spent
 * 35-70 % of the time at 1416 MHz in SNES, GBA, PS1, N64 and NDS games that
 * keep their full frame rate at 1032 (CubeXX 2026-10-28). A game starts
 * capped at the lowest step and goes up a step in the first second with
 * RetroArch's audio buffer running low (the emulation falls behind real
 * time: the same signal the cores' auto frameskip uses) or with fewer
 * frames than the core's nominal rate (cores that drop frames to keep real
 * time, e.g. parallel-n64 at 480 MHz: 30 of 50 fps with the audio intact);
 * it never goes back down in a session (a needless step costs a little
 * power, a late one a visible stutter), and the game's next launch starts at
 * the step it reached (games/<game>.conf cpu_step; Reset in Game Settings
 * forgets it). One bad second is not enough: a single hiccup (a load, the
 * limit itself arriving) took a step for ever, and after some evenings every
 * game was at the full clock (2026-12-25; the steps saved then, cpu_level,
 * are ignored). Launch, state loads, resume from pause and
 * fast-forward run uncapped. power.sh applies the file as one more upper
 * limit next to the profile and the screen-off cap.
 * The last step holds the full clock ("hold" in the file): schedutil goes down
 * after every light frame, and the heavy one after it starts at 1032 MHz.
 * LEGO Star Wars (GBA) took half a core and had 50-55 of 60 fps while moving,
 * 60 with the clock held (CubeXX, 2026-12-26). */
#define GAME_CPU_FILE RUN_ROOT "/game-cpu-max"
#define GAME_CPU_LEVELS 4
#define GAME_CPU_FULL 2	/* no limit */
#define GAME_CPU_HOLD -1
/* Frames with the audio buffer below 33 % in a one-second check. */
#define GAME_CPU_LOW_FRAMES 3
/* Frames presented below this share of the core's nominal rate (0.9 left an
 * NDS game at 55 of 60 for good at 1032 MHz, 0.95 one at 57, 2026-12-26). */
#define GAME_CPU_MIN_FPS_RATIO 0.97
/* A second behind counts 1, one far behind (below this share) 2; five good
 * seconds take 1 away; the limit goes up at GAME_CPU_BEHIND. */
#define GAME_CPU_FAR_RATIO 0.7
#define GAME_CPU_BEHIND 3
#define GAME_CPU_FORGIVE_S 5
#define GAME_CPU_START_GRACE_MS 10000
#define GAME_CPU_GRACE_MS 3000

/* The first two from platform.conf; without it a game is never limited. */
static int game_cpu_caps[GAME_CPU_LEVELS] = { 0, 0, 0, GAME_CPU_HOLD };

static void load_game_cpu_caps(void)
{
	char line[256];
	FILE *f = fopen(PLATFORM_CONF, "re");

	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		int low, high;

		if (sscanf(line, "GAME_CPU_STEPS=\"%d %d\"", &low, &high) == 2 && low > 0 && high >= low) {
			game_cpu_caps[0] = low;
			game_cpu_caps[1] = high;
		}
	}
	fclose(f);
}

/* Systems that need the full clock from the start (PSP: God of War at
 * 20 instead of 30 fps at 1032 MHz). */
static bool full_clock_system(const char *system)
{
	static const char *const full[] = {
		"psp", "dreamcast", "naomi", "atomiswave", "saturn", "amiga", NULL
	};
	int i;

	for (i = 0; full[i]; i++)
		if (!strcmp(system, full[i]))
			return true;
	return false;
}

/* The step a session starts at: the one the game reached before. */
static int first_cpu_level(const char *system, const char *remembered)
{
	int level = atoi(remembered);

	if (level >= GAME_CPU_LEVELS)
		return GAME_CPU_LEVELS - 1;
	if (full_clock_system(system) && level < GAME_CPU_FULL)
		return GAME_CPU_FULL;
	return level > 0 ? level : 0;
}

/* Pictures RetroArch may have in hand (write_session_cfg says why). FILTER is
 * the look on the screen: sharp, grid, crt, custom... */
static int swap_images(bool vulkan, bool gpu_heavy, const char *system, int cpu_level, const char *filter)
{
	if (!vulkan)
		return 3;
	if (gpu_heavy || !strcmp(system, "nds"))
		return 4;
	return cpu_level >= GAME_CPU_FULL || !strcmp(filter, "crt") || !strcmp(filter, "custom") ? 3 : 2;
}

/* 0 = no game limit, GAME_CPU_HOLD = the full clock all the time. */
static void game_cpu_apply(int khz)
{
	static int applied = -1;
	pid_t pid;

	if (khz == applied)
		return;
	applied = khz;
	if (khz) {
		char tmp[] = GAME_CPU_FILE ".tmp";
		FILE *f = fopen(tmp, "w");

		if (!f)
			return;
		if (khz == GAME_CPU_HOLD)
			fputs("hold\n", f);
		else
			fprintf(f, "%d\n", khz);
		if (fclose(f) != 0 || rename(tmp, GAME_CPU_FILE) != 0) {
			unlink(tmp);
			return;
		}
	} else {
		unlink(GAME_CPU_FILE);
	}
	/* Reaped by the main loop like any other child. */
	pid = fork_child();
	if (pid == 0) {
		int null = open("/dev/null", O_RDWR | O_CLOEXEC);

		if (null >= 0) {
			dup2(null, STDIN_FILENO);
			dup2(null, STDOUT_FILENO);
			dup2(null, STDERR_FILENO);
		}
		execl("/usr/sbin/nuubos-power-mode", "nuubos-power-mode", "refresh", (char *)NULL);
		_exit(127);
	}
}

/* BIOS files left in the root of the bios folder (as other systems keep
 * them) copied where the core looks (GitHub #26, nuubos-biosctl place). */
static void place_bios(const char *system)
{
	int status;
	pid_t pid = fork_child();

	if (pid == 0) {
		int null = open("/dev/null", O_RDWR | O_CLOEXEC);

		if (null >= 0) {
			dup2(null, STDIN_FILENO);
			dup2(null, STDOUT_FILENO);
			dup2(null, STDERR_FILENO);
		}
		execl("/usr/bin/nuubos-biosctl", "nuubos-biosctl", "place", system, (char *)NULL);
		_exit(127);
	}
	/* Waited for here, before RetroArch starts (the main loop's reaper
	 * never sees this child first). */
	while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
}

static void game_cpu_grace(long long ms)
{
	long long until = monotonic_ms() + ms;

	if (until > session.cpu_grace_ms)
		session.cpu_grace_ms = until;
}

static void game_cpu_update(void)
{
	int khz = 0;

	if (session.state == SESSION_RUNNING && !session.menu && !session.fast_forward)
		khz = game_cpu_caps[session.cpu_level];
	/* The full clock held needs no grace, and a game that stands still does
	 * not need it. */
	if (khz == GAME_CPU_HOLD ? session.paused : monotonic_ms() < session.cpu_grace_ms)
		khz = 0;
	game_cpu_apply(khz);
}

static void load_overrides(const char *user, const char *game, struct game_overrides *o);
static int save_overrides(const char *user, const char *game, const struct game_overrides *o);

/* The step the game reached, for its next launch. */
static void game_cpu_remember(void)
{
	struct game_overrides o;

	if (!session.game[0])
		return;
	load_overrides(session.user, session.game, &o);
	snprintf(o.cpu_level, sizeof(o.cpu_level), "%d", session.cpu_level);
	if (save_overrides(session.user, session.game, &o) != 0)
		log_msg("emud: saving the CPU step of %s failed", session.game);
}

/* A game below the top step is asked for its frame rate once a second. */
static bool game_cpu_watching(void)
{
	return !session.menu && !native_core(session.core) &&
	       session.cpu_level < GAME_CPU_LEVELS - 1;
}

/* One second of the game: true when it has been behind long enough. */
static bool game_cpu_behind(int *behind, int *good, double fps, unsigned low, double nominal)
{
	if (low < GAME_CPU_LOW_FRAMES && !(nominal > 0 && fps < nominal * GAME_CPU_MIN_FPS_RATIO)) {
		if (*behind > 0 && ++*good >= GAME_CPU_FORGIVE_S) {
			--*behind;
			*good = 0;
		}
		return false;
	}
	*good = 0;
	*behind += nominal > 0 && fps < nominal * GAME_CPU_FAR_RATIO ? 2 : 1;
	if (*behind < GAME_CPU_BEHIND)
		return false;
	*behind = 0;
	return true;
}

/* One GET_FPS reply a second: frames presented, frames that ran with the
 * audio buffer low, the core's nominal frame rate. */
static void game_cpu_check(double fps, unsigned low, double nominal)
{
	if (session.state != SESSION_RUNNING || session.menu || session.paused ||
	    session.fast_forward || session.cpu_level >= GAME_CPU_LEVELS - 1 ||
	    monotonic_ms() < session.cpu_grace_ms)
		return;
	if (!game_cpu_behind(&session.cpu_behind, &session.cpu_good, fps, low, nominal))
		return;
	session.cpu_level++;
	game_cpu_remember();
	log_msg("emud: %s behind (%.1f of %.2f fps, %u low audio frames), CPU limit %d kHz (0 none, -1 full clock held)",
		session.system, fps, nominal, low, game_cpu_caps[session.cpu_level]);
	game_cpu_grace(GAME_CPU_GRACE_MS);
	game_cpu_update();
}

/* The user's nuubOS language ("en", "pt-br"). */
static void user_language(const char *user, char *out, size_t size)
{
	char path[PATH_MAX];
	char line[128];
	FILE *fp;

	copy_text(out, size, "en");
	snprintf(path, sizeof(path), STATE_USERS "/%s/localization.conf", user);
	fp = fopen(path, "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (strncmp(line, "LANGUAGE=", 9) == 0 && line[9])
			copy_text(out, size, line + 9);
	}
	fclose(fp);
}

/* RetroArch user_language for the user's nuubOS language. */
static int retroarch_language(const char *user)
{
	static const struct {
		const char *code;
		int retro;
	} langs[] = {
		{ "en", 0 }, { "fr", 2 }, { "es", 3 }, { "de", 4 },
		{ "it", 5 }, { "nl", 6 }, { "pt", 8 }, { "ja", 1 },
		{ "ru", 9 }, { "ko", 10 }, { "zh-tw", 11 }, { "zh-cn", 12 },
		{ "pl", 14 }, { "el", 17 }, { "tr", 18 }, { "fi", 23 },
		{ "sv", 25 }, { "uk", 26 }, { "cs", 27 }, { "hu", 31 },
		{ "nb", 34 }, { "es-419", 3 }, { "pt-br", 7 }, { "id", 24 },
		/* RetroArch has no Danish or Romanian: English. */
	};
	char code[16];

	user_language(user, code, sizeof(code));
	for (size_t i = 0; i < sizeof(langs) / sizeof(langs[0]); i++)
		if (strcmp(code, langs[i].code) == 0)
			return langs[i].retro;
	return 0;
}

/* OSD font of the user's UI language: Cantarell has no CJK, Thai, Devanagari
 * or Greek glyphs and RetroArch's OSD has no font fallback (they showed as
 * squares). A .ttc is read at face 0 = Noto Sans CJK JP (Han characters of
 * zh-* use the JP forms). A missing file falls back to Cantarell. */
static const char *osd_font(const char *user)
{
	static const struct {
		const char *code;
		const char *path;
	} fonts[] = {
		{ "ja", OSD_FONT_DIR_NOTO "NotoSansCJK-Bold.ttc" },
		{ "ko", OSD_FONT_DIR_NOTO "NotoSansCJK-Bold.ttc" },
		{ "zh-tw", OSD_FONT_DIR_NOTO "NotoSansCJK-Bold.ttc" },
		{ "zh-cn", OSD_FONT_DIR_NOTO "NotoSansCJK-Bold.ttc" },
		{ "th", OSD_FONT_DIR_NOTO "NotoSansThai-Bold.ttf" },
		{ "hi", OSD_FONT_DIR_NOTO "NotoSansDevanagari-Bold.ttf" },
		{ "el", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf" },
	};
	char path[PATH_MAX];
	char line[128];
	const char *result = OSD_FONT;
	FILE *fp;

	snprintf(path, sizeof(path), STATE_USERS "/%s/localization.conf", user);
	fp = fopen(path, "r");
	if (!fp)
		return OSD_FONT;
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (strncmp(line, "LANGUAGE=", 9) != 0)
			continue;
		for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++)
			if (strcmp(line + 9, fonts[i].code) == 0 &&
			    access(fonts[i].path, R_OK) == 0)
				result = fonts[i].path;
	}
	fclose(fp);
	return result;
}

/*
 * cores.conf: "<system>|<core>[,<core>...]" in order of preference. A
 * bundled (qualified) core wins over a downloaded one; a system without a
 * bundled core uses a core the user downloaded from RetroArch.
 */
static void content_base_name(const char *content, char *out, size_t size);
static bool list_has(const char *list, const char *name);
static bool user_emulator(const char *core, const char *system, char *name, size_t name_size);
static void user_emulator_value(const char *core, const char *key, char *out, size_t size);

/* A field ("key = "value"") of a core's libretro core-info file; "" when
 * the file or the field is missing. */
static void core_info_value(const char *core, const char *key, char *out, size_t size)
{
	char path[PATH_MAX];
	char line[1024];
	size_t klen = strlen(key);
	FILE *fp;

	out[0] = '\0';
	/* A user emulator: its NAME is its name and its folder name. */
	if (!strncmp(core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX))) {
		if (!strcmp(key, "display_name") || !strcmp(key, "corename"))
			(void)user_emulator(core, NULL, out, size);
		/* VIDEO= (its default driver, "gl" or "vulkan") and
		 * VIDEO_SETTING= ("<file in its config folder> <key>") stand
		 * for a standalone emulator's info fields. */
		else if (!strcmp(key, "nuubos_video_driver"))
			user_emulator_value(core, "VIDEO", out, size);
		else if (!strcmp(key, "nuubos_video_setting"))
			user_emulator_value(core, "VIDEO_SETTING", out, size);
		return;
	}
	snprintf(path, sizeof(path), CORE_INFO_DIR "/%s_libretro.info", core);
	fp = fopen(path, "r");
	if (!fp) {
		snprintf(path, sizeof(path), STANDALONE_INFO "/%s.info", core);
		fp = fopen(path, "r");
	}
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *p = line;
		char *end;

		if (strncmp(p, key, klen))
			continue;
		p += klen;
		while (*p == ' ')
			p++;
		if (*p++ != '=')
			continue;
		while (*p == ' ')
			p++;
		if (*p == '"')
			p++;
		trim(p);
		if ((end = strrchr(p, '"')))
			*end = '\0';
		copy_text(out, size, p);
		break;
	}
	fclose(fp);
}

/* libretro.conf: the libretro databases of a system, "|" separated ("" =
 * none). */
static void system_databases(const char *system, char *out, size_t size)
{
	char line[1024];
	FILE *fp = fopen(LIBRETRO_CONF, "r");
	size_t len = strlen(system);

	out[0] = '\0';
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (line[0] == '#' || strncmp(line, system, len) || line[len] != '|')
			continue;
		copy_text(out, size, line + len + 1);
		break;
	}
	fclose(fp);
}

/* "a|b|c" has name. */
static bool pipe_list_has(const char *list, const char *name)
{
	size_t len = strlen(name);

	for (const char *p = list; *p;) {
		const char *bar = strchr(p, '|');
		size_t n = bar ? (size_t)(bar - p) : strlen(p);

		if (n == len && !strncmp(p, name, len))
			return true;
		if (!bar)
			break;
		p = bar + 1;
	}
	return false;
}

/* The core's core-info names one of the databases dbs ("a|b"). */
static bool core_for_databases(const char *core, const char *dbs)
{
	char info[1024];
	char *save = NULL;

	if (!dbs[0])
		return false;
	core_info_value(core, "database", info, sizeof(info));
	for (char *db = strtok_r(info, "|", &save); db; db = strtok_r(NULL, "|", &save))
		if (pipe_list_has(dbs, db))
			return true;
	return false;
}

static int core_file_filter(const struct dirent *e)
{
	size_t len = strlen(e->d_name);

	return e->d_name[0] != '.' && len > 12 && !strcmp(e->d_name + len - 12, "_libretro.so");
}

/* Cores the user downloaded for the system beyond cores.conf (Get More
 * Emulators, or RetroArch's own Online Updater): a core in
 * /userdata/retroarch/cores whose core-info names one of the system's
 * libretro databases and that nuubOS can run (core-check.h), appended to
 * out ("a,b") in name order. */
static void downloaded_cores(const char *system, char *out, size_t size)
{
	struct dirent **names = NULL;
	char dbs[512];
	int n;

	system_databases(system, dbs, sizeof(dbs));
	if (!dbs[0])
		return;
	n = scandir(DOWNLOADED_CORES, &names, core_file_filter, alphasort);
	for (int i = 0; i < n; i++) {
		char core[NAME_MAX + 1];
		char bundled[PATH_MAX];
		char path[PATH_MAX];

		copy_text(core, sizeof(core), names[i]->d_name);
		core[strlen(core) - 12] = '\0';
		snprintf(bundled, sizeof(bundled), BUNDLED_CORES "/%s_libretro.so", core);
		snprintf(path, sizeof(path), DOWNLOADED_CORES "/%s", names[i]->d_name);
		if (!list_has(out, core) && !file_exists(bundled) &&
		    core_for_databases(core, dbs) && core_runs(core, path) &&
		    strlen(out) + strlen(core) + 2 < size) {
			if (out[0])
				strcat(out, ",");
			strcat(out, core);
		}
		free(names[i]);
	}
	free(names);
}

/* MAME machine and media switches of a system ("apple2e",
 * "dsk:-flop1,woz:-flop1"), from the optional cores.conf fields 3-4. */
static char resolved_machine[64];
static char resolved_media[256];

/* One KEY= of a user (or nuubOS-defined) emulator's manifest; "" when
 * missing. */
static void user_emulator_value(const char *core, const char *key, char *out, size_t size)
{
	char path[PATH_MAX], line[512];
	const char *id = core + strlen(USER_EMU_PREFIX);
	size_t klen = strlen(key);
	FILE *fp;

	out[0] = '\0';
	if (strncmp(core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)) || !id[0] || strchr(id, '/') || strstr(id, ".."))
		return;
	snprintf(path, sizeof(path), USER_EMULATORS "/%s/emulator.conf", id);
	if (!(fp = fopen(path, "r"))) {
		snprintf(path, sizeof(path), SYS_EMULATORS "/%s/emulator.conf", id);
		if (!(fp = fopen(path, "r")))
			return;
	}
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (!strncmp(line, key, klen) && line[klen] == '=') {
			copy_text(out, size, line + klen + 1);
			trim(out);
			break;
		}
	}
	fclose(fp);
}

/* A user emulator: "user_<id>" with a manifest that has EXEC and, when
 * system is given, lists it in SYSTEMS. name gets NAME (or the id). */
static bool user_emulator(const char *core, const char *system, char *name, size_t name_size)
{
	char path[PATH_MAX], line[512], systems[256] = "", exec[PATH_MAX] = "", title[128] = "";
	const char *id = core + strlen(USER_EMU_PREFIX);
	size_t len;
	bool listed = !system;
	FILE *fp;

	if (strncmp(core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)))
		return false;
	len = strlen(id);
	if (!len || len > 63 || id[0] == '-' || strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789_-") != len)
		return false;
	snprintf(path, sizeof(path), USER_EMULATORS "/%s/emulator.conf", id);
	if (!(fp = fopen(path, "r"))) {
		snprintf(path, sizeof(path), SYS_EMULATORS "/%s/emulator.conf", id);
		if (!(fp = fopen(path, "r")))
			return false;
	}
	while (fgets(line, sizeof(line), fp)) {
		char *eq, *key;

		trim(line);
		if (line[0] == '#' || !(eq = strchr(line, '=')))
			continue;
		*eq++ = '\0';
		trim(line);
		trim(eq);
		key = line;
		if (!strcmp(key, "NAME"))
			copy_text(title, sizeof(title), eq);
		else if (!strcmp(key, "SYSTEMS"))
			copy_text(systems, sizeof(systems), eq);
		else if (!strcmp(key, "EXEC"))
			copy_text(exec, sizeof(exec), eq);
	}
	fclose(fp);
	if (!exec[0])
		return false;
	if (system) {
		char *save = NULL;

		for (char *w = strtok_r(systems, " ,", &save); w && !listed; w = strtok_r(NULL, " ,", &save))
			listed = !strcmp(w, system);
	}
	if (listed && name)
		copy_text(name, name_size, title[0] ? title : id);
	return listed;
}


/* The user emulators of a system, appended to a comma list. */
static void user_emulators(const char *system, char *out, size_t size)
{
	static const char *const dirs[] = { SYS_EMULATORS, USER_EMULATORS };

	for (size_t d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
		struct dirent **names = NULL;
		int n = scandir(dirs[d], &names, NULL, alphasort);

		for (int i = 0; i < n; i++) {
			char core[80];

			snprintf(core, sizeof(core), USER_EMU_PREFIX "%s", names[i]->d_name);
			if (names[i]->d_name[0] != '.' && user_emulator(core, system, NULL, 0) &&
			    !list_has(out, core) && strlen(out) + strlen(core) + 2 < size) {
				if (out[0])
					strcat(out, ",");
				strcat(out, core);
			}
			free(names[i]);
		}
		free(names);
	}
}

/* "core_name=user_<id>\t<NAME>" lines (GAME_SETTINGS) for the user
 * emulators of a cores list: the Emulator setting shows their names. */
static void user_emulator_names(const char *cores, char *out, size_t size)
{
	char list[512], name[128];
	char *word, *save;
	size_t used = 0;

	out[0] = '\0';
	copy_text(list, sizeof(list), cores);
	for (word = strtok_r(list, ",", &save); word; word = strtok_r(NULL, ",", &save)) {
		int n;

		if (strncmp(word, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)) ||
		    !user_emulator(word, NULL, name, sizeof(name)) || !name[0])
			continue;
		for (char *p = name; *p; p++)
			if (*p == '\t' || *p == '\n')
				*p = ' ';
		n = snprintf(out + used, size - used, "core_name=%s\t%s\n", word, name);
		if (n < 0 || (size_t)n >= size - used) {
			out[used] = '\0';
			break;
		}
		used += (size_t)n;
	}
}

/* A standalone emulator of that id is installed (path = its executable). */
static bool standalone_core(const char *core, char *path, size_t size)
{
	if (!core[0] || strchr(core, '/') || core[0] == '.')
		return false;
	snprintf(path, size, STANDALONE_DIR "/%s", core);
	return access(path, X_OK) == 0;
}

static bool resolve_core_ex(const char *system, char *core, size_t core_size,
			    char *path, size_t path_size, bool update_machine)
{
	static const char *const roots[] = { BUNDLED_CORES, DOWNLOADED_CORES };
	char line[512];
	FILE *fp = fopen(CORES_CONF, "r");
	bool found = false;

	if (!fp)
		return false;
	while (!found && fgets(line, sizeof(line), fp)) {
		char *sep;
		char *save = NULL;
		char *name;
		char *extra;
		char list[512];

		trim(line);
		if (!line[0] || line[0] == '#')
			continue;
		sep = strchr(line, '|');
		if (!sep)
			continue;
		*sep = '\0';
		if (strcmp(line, system) != 0)
			continue;
		if (update_machine) {
			resolved_machine[0] = '\0';
			resolved_media[0] = '\0';
		}
		extra = strchr(sep + 1, '|');
		if (extra) {
			char *media;

			*extra++ = '\0';
			media = strchr(extra, '|');
			if (media)
				*media++ = '\0';
			if (update_machine) {
				copy_text(resolved_machine, sizeof(resolved_machine), extra);
				copy_text(resolved_media, sizeof(resolved_media), media ? media : "");
			}
		}
		for (size_t r = 0; r < 2 && !found; r++) {
			copy_text(list, sizeof(list), sep + 1);
			for (name = strtok_r(list, ",", &save); name && !found;
			     name = strtok_r(NULL, ",", &save)) {
				if (r == 0 && standalone_core(name, path, path_size)) {
					copy_text(core, core_size, name);
					found = true;
					break;
				}
				if (native_core(name)) {
					if (pico8_engine_present()) {
						copy_text(core, core_size, name);
						copy_text(path, path_size, PICO8_BIN);
						found = true;
					}
					continue;
				}
				snprintf(path, path_size, "%s/%s_libretro.so",
					 roots[r], name);
				if (file_exists(path) && (r == 0 || core_runs(name, path))) {
					copy_text(core, core_size, name);
					found = true;
				}
			}
		}
	}
	fclose(fp);
	/* No core of cores.conf: one the user downloaded for the system. */
	if (!found) {
		char extra[512] = "";
		char *comma;

		downloaded_cores(system, extra, sizeof(extra));
		if ((comma = strchr(extra, ',')))
			*comma = '\0';
		if (extra[0]) {
			copy_text(core, core_size, extra);
			snprintf(path, path_size, DOWNLOADED_CORES "/%s_libretro.so", extra);
			if (update_machine) {
				resolved_machine[0] = '\0';
				resolved_media[0] = '\0';
			}
			found = true;
		}
	}
	/* Still none: the system's first user (or nuubOS-defined) emulator,
	 * the only kind a system like 3DS (Pocket Native) has. */
	if (!found) {
		char extra[512] = "";
		char *comma;

		user_emulators(system, extra, sizeof(extra));
		if ((comma = strchr(extra, ',')))
			*comma = '\0';
		if (extra[0]) {
			copy_text(core, core_size, extra);
			if (path_size)
				path[0] = '\0';
			if (update_machine) {
				resolved_machine[0] = '\0';
				resolved_media[0] = '\0';
			}
			found = true;
		}
	}
	return found;
}

static bool resolve_core(const char *system, char *core, size_t core_size,
			 char *path, size_t path_size)
{
	return resolve_core_ex(system, core, core_size, path, path_size, true);
}

/* ------------------------------------------------------------------ */
/* Per-game overrides (EPIC-018)                                       */
/* ------------------------------------------------------------------ */

static bool valid_game(const char *game)
{
	size_t len = strlen(game);

	if (!len || len >= 32)
		return false;
	for (const char *p = game; *p; p++)
		if (!isxdigit((unsigned char)*p))
			return false;
	return true;
}

static void overrides_path(const char *user, const char *game, char *out, size_t size)
{
	snprintf(out, size, USERS_DIR "/%s/" GAME_SETTINGS_SUBDIR "/%s.conf", user, game);
}

/* Bundled cores that lost their -nuubOS build when an update made all
 * of nuubOS's patches unnecessary (emulation.md, naming): a game or
 * system set to the old id gets the same emulator under its upstream id,
 * and RetroArch's folders named after the old core name move once. */
static const struct {
	const char *old_id, *new_id, *old_name, *new_name;
} renamed_cores[] = {
	{ "parallel_n64_nuubos", "parallel_n64", "ParaLLEl N64-nuubOS", "ParaLLEl N64" },
};

static const char *renamed_core(const char *core)
{
	for (size_t i = 0; i < sizeof(renamed_cores) / sizeof(renamed_cores[0]); i++)
		if (!strcmp(core, renamed_cores[i].old_id))
			return renamed_cores[i].new_id;
	return core;
}

/* config/<core name> (overrides) and config/remaps/<core name> under the
 * user's RetroArch folder; a folder already there under the new name
 * wins (left as it is). */
static void move_renamed_core_dirs(const char *ra_dir)
{
	static const char *const subdirs[] = { "config", "config/remaps" };

	for (size_t i = 0; i < sizeof(renamed_cores) / sizeof(renamed_cores[0]); i++)
		for (size_t s = 0; s < 2; s++) {
			char from[PATH_MAX];
			char to[PATH_MAX];

			snprintf(from, sizeof(from), "%s/%s/%s", ra_dir, subdirs[s], renamed_cores[i].old_name);
			snprintf(to, sizeof(to), "%s/%s/%s", ra_dir, subdirs[s], renamed_cores[i].new_name);
			if (access(from, F_OK) == 0 && access(to, F_OK) != 0 && rename(from, to) != 0)
				log_msg("emud: cannot move %s: %s", from, strerror(errno));
		}
}

static void load_overrides_at(const char *path, struct game_overrides *o)
{
	char line[PATH_MAX + 32];
	FILE *fp;

	memset(o, 0, sizeof(*o));
	fp = fopen(path, "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *eq;

		trim(line);
		if (!(eq = strchr(line, '=')))
			continue;
		*eq++ = '\0';
		if (!strcmp(line, "core"))
			copy_text(o->core, sizeof(o->core), renamed_core(eq));
		else if (!strcmp(line, "aspect"))
			copy_text(o->aspect, sizeof(o->aspect), eq);
		else if (!strcmp(line, "scaling"))
			copy_text(o->scaling, sizeof(o->scaling), eq);
		else if (!strcmp(line, "filter"))
			copy_text(o->filter, sizeof(o->filter), eq);
		else if (!strcmp(line, "bezel"))
			copy_text(o->bezel, sizeof(o->bezel), eq);
		else if (!strcmp(line, "accuracy"))
			copy_text(o->accuracy, sizeof(o->accuracy), eq);
		else if (!strcmp(line, "cheat_file"))
			copy_text(o->cheat_file, sizeof(o->cheat_file), eq);
		else if (!strcmp(line, "cheats"))
			copy_text(o->cheats, sizeof(o->cheats), eq);
		else if (!strcmp(line, "nds_layout"))
			copy_text(o->nds_layout, sizeof(o->nds_layout), eq);
		else if (!strcmp(line, "stylus"))
			copy_text(o->stylus, sizeof(o->stylus), eq);
		else if (!strcmp(line, "nds_corner"))
			copy_text(o->nds_corner, sizeof(o->nds_corner), eq);
		else if (!strcmp(line, "nds_autoswap"))
			copy_text(o->nds_autoswap, sizeof(o->nds_autoswap), !strcmp(eq, "1") ? "1" : "");
		else if (!strcmp(line, "n64_pak"))
			copy_text(o->n64_pak, sizeof(o->n64_pak), eq);
		else if (!strcmp(line, "resolution"))
			copy_text(o->resolution, sizeof(o->resolution), eq);
		else if (!strcmp(line, "frameskip"))
			copy_text(o->frameskip, sizeof(o->frameskip), eq);
		else if (!strcmp(line, "video"))
			copy_text(o->video, sizeof(o->video), eq);
		else if (!strcmp(line, "autosave"))
			copy_text(o->autosave, sizeof(o->autosave), eq);
		else if (!strcmp(line, "cpu_step"))
			copy_text(o->cpu_level, sizeof(o->cpu_level), eq);
		else if (!strncmp(line, "remap_", 6) && remap_index(line + 6) >= 0)
			copy_text(o->remap[remap_index(line + 6)], sizeof(o->remap[0]), eq);
	}
	fclose(fp);
	/* "integer" was an Aspect Ratio value before Scaling existed. */
	if (!strcmp(o->aspect, "integer")) {
		o->aspect[0] = '\0';
		if (!o->scaling[0])
			copy_text(o->scaling, sizeof(o->scaling), "integer");
	}
}

static void load_overrides(const char *user, const char *game, struct game_overrides *o)
{
	char path[PATH_MAX];

	overrides_path(user, game, path, sizeof(path));
	load_overrides_at(path, o);
}

static void system_overrides_path(const char *user, const char *system, char *out, size_t size)
{
	snprintf(out, size, USERS_DIR "/%s/" SYSTEM_SETTINGS_SUBDIR "/%s.conf", user, system);
}

static void load_system_overrides(const char *user, const char *system, struct game_overrides *o)
{
	char path[PATH_MAX];

	system_overrides_path(user, system, path, sizeof(path));
	load_overrides_at(path, o);
}

/* The keys a system can set (System Settings, Controls); the rest are the
 * game's own (layout, stylus, cheats, CPU step). */
static bool system_keys_set(const struct game_overrides *o)
{
	return o->core[0] || o->aspect[0] || o->scaling[0] || o->filter[0] || o->bezel[0] || o->accuracy[0] || o->n64_pak[0] ||
	       o->resolution[0] || o->frameskip[0] || o->video[0] || o->autosave[0] || remap_set(o);
}

static void clear_system_keys(struct game_overrides *o)
{
	o->core[0] = o->aspect[0] = o->scaling[0] = o->filter[0] = o->bezel[0] = o->accuracy[0] = o->n64_pak[0] =
		o->resolution[0] = '\0';
	o->frameskip[0] = o->video[0] = o->autosave[0] = '\0';
	memset(o->remap, 0, sizeof(o->remap));
}

/* What a game inherits: its own value, else its system's. */
static void inherit_system(struct game_overrides *o, const struct game_overrides *sys)
{
	if (!o->core[0])
		copy_text(o->core, sizeof(o->core), sys->core);
	if (!o->aspect[0])
		copy_text(o->aspect, sizeof(o->aspect), sys->aspect);
	if (!o->scaling[0])
		copy_text(o->scaling, sizeof(o->scaling), sys->scaling);
	if (!o->filter[0])
		copy_text(o->filter, sizeof(o->filter), sys->filter);
	if (!o->bezel[0])
		copy_text(o->bezel, sizeof(o->bezel), sys->bezel);
	if (!o->accuracy[0])
		copy_text(o->accuracy, sizeof(o->accuracy), sys->accuracy);
	if (!o->n64_pak[0])
		copy_text(o->n64_pak, sizeof(o->n64_pak), sys->n64_pak);
	if (!o->resolution[0])
		copy_text(o->resolution, sizeof(o->resolution), sys->resolution);
	if (!o->frameskip[0])
		copy_text(o->frameskip, sizeof(o->frameskip), sys->frameskip);
	if (!o->video[0])
		copy_text(o->video, sizeof(o->video), sys->video);
	if (!o->autosave[0])
		copy_text(o->autosave, sizeof(o->autosave), sys->autosave);
	for (int i = 0; i < REMAP_COUNT; i++)
		if (!o->remap[i][0])
			copy_text(o->remap[i], sizeof(o->remap[i]), sys->remap[i]);
}

static int save_overrides_at(const char *dir, const char *path, const struct game_overrides *o)
{
	char tmp[PATH_MAX + 8];
	FILE *fp;
	int rc = 0;

	/* Nothing overridden: no file, everything is inherited. */
	if (!o->core[0] && !o->aspect[0] && !o->scaling[0] && !o->filter[0] && !o->bezel[0] && !o->accuracy[0] &&
	    !o->cheat_file[0] && !o->cheats[0] && !o->nds_layout[0] && !o->stylus[0] && !o->nds_corner[0] &&
	    !o->nds_autoswap[0] &&
	    !o->n64_pak[0] && !o->resolution[0] && !o->frameskip[0] && !o->video[0] && !o->autosave[0] && !o->cpu_level[0] &&
	    !remap_set(o))
		return unlink(path) == 0 || errno == ENOENT ? 0 : -1;
	if (mkdir_p(dir) != 0)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	fp = fopen(tmp, "w");
	if (!fp)
		return -1;
	if (o->core[0])
		fprintf(fp, "core=%s\n", o->core);
	if (o->aspect[0])
		fprintf(fp, "aspect=%s\n", o->aspect);
	if (o->scaling[0])
		fprintf(fp, "scaling=%s\n", o->scaling);
	if (o->filter[0])
		fprintf(fp, "filter=%s\n", o->filter);
	if (o->bezel[0])
		fprintf(fp, "bezel=%s\n", o->bezel);
	if (o->accuracy[0])
		fprintf(fp, "accuracy=%s\n", o->accuracy);
	if (o->cheat_file[0])
		fprintf(fp, "cheat_file=%s\n", o->cheat_file);
	if (o->cheats[0])
		fprintf(fp, "cheats=%s\n", o->cheats);
	if (o->nds_layout[0])
		fprintf(fp, "nds_layout=%s\n", o->nds_layout);
	if (o->stylus[0])
		fprintf(fp, "stylus=%s\n", o->stylus);
	if (o->nds_corner[0])
		fprintf(fp, "nds_corner=%s\n", o->nds_corner);
	if (o->nds_autoswap[0])
		fprintf(fp, "nds_autoswap=%s\n", o->nds_autoswap);
	if (o->n64_pak[0])
		fprintf(fp, "n64_pak=%s\n", o->n64_pak);
	if (o->resolution[0])
		fprintf(fp, "resolution=%s\n", o->resolution);
	if (o->frameskip[0])
		fprintf(fp, "frameskip=%s\n", o->frameskip);
	if (o->video[0])
		fprintf(fp, "video=%s\n", o->video);
	if (o->autosave[0])
		fprintf(fp, "autosave=%s\n", o->autosave);
	if (o->cpu_level[0])
		fprintf(fp, "cpu_step=%s\n", o->cpu_level);
	for (int i = 0; i < REMAP_COUNT; i++)
		if (o->remap[i][0])
			fprintf(fp, "remap_%s=%s\n", remap_controls[i], o->remap[i]);
	if (ferror(fp))
		rc = -1;
	if (close_synced(fp) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, path) != 0)
		rc = -1;
	if (rc != 0)
		unlink(tmp);
	return rc;
}

static int save_overrides(const char *user, const char *game, const struct game_overrides *o)
{
	char path[PATH_MAX];
	char dir[PATH_MAX];

	overrides_path(user, game, path, sizeof(path));
	snprintf(dir, sizeof(dir), USERS_DIR "/%s/" GAME_SETTINGS_SUBDIR, user);
	return save_overrides_at(dir, path, o);
}

static int save_system_overrides(const char *user, const char *system, const struct game_overrides *o)
{
	char path[PATH_MAX];
	char dir[PATH_MAX];

	system_overrides_path(user, system, path, sizeof(path));
	snprintf(dir, sizeof(dir), USERS_DIR "/%s/" SYSTEM_SETTINGS_SUBDIR, user);
	return save_overrides_at(dir, path, o);
}

static bool valid_aspect(const char *v)
{
	return !strcmp(v, "core") || !strcmp(v, "4:3") || !strcmp(v, "16:9") ||
	       !strcmp(v, "full") || !strcmp(v, "square");
}

/* The scaling policy (struct game_overrides.scaling), independent of
 * aspect (shape): see the struct's own comment. */
static bool valid_scaling(const char *v)
{
	return !strcmp(v, "smart") || !strcmp(v, "integer") || !strcmp(v, "overscale") ||
	       !strcmp(v, "off");
}

/*
 * The user's own shaders (Discord K1aus 2026-12): RetroArch presets copied
 * into USER_SHADERS, folders included, are Video Filters named "user:<path
 * without extension>"; .slangp is Vulkan's, .glslp GL's. A .frag is a shader
 * made for muOS's players (user, 2027-01-01): either driver, converted at
 * the launch (frag-shader.h).
 */
#define USER_FILTER "user:"
#define USER_FILTER_MAX 200

static bool user_filter(const char *v)
{
	return !strncmp(v, USER_FILTER, strlen(USER_FILTER));
}

static bool user_filter_file(const char *v, bool vulkan, char *out, size_t size)
{
	int n = snprintf(out, size, USER_SHADERS "/%s.%s", v + strlen(USER_FILTER),
			 vulkan ? "slangp" : "glslp");

	if (n > 0 && (size_t)n < size && file_exists(out))
		return true;
	n = snprintf(out, size, USER_SHADERS "/%s.frag", v + strlen(USER_FILTER));
	return n > 0 && (size_t)n < size && file_exists(out);
}

/* The file RetroArch loads for PRESET (user_filter_file()): itself, or the
 * .frag converted for the driver. */
static bool user_filter_ready(char *preset, size_t size, bool vulkan)
{
	const char *dot = strrchr(preset, '.');
	const char *out = vulkan ? SESSION_DIR "/user-shader.slang" : SESSION_DIR "/user-shader.glsl";
	FILE *fp;

	if (!dot || strcmp(dot, ".frag"))
		return true;
	if (mkdir_p(SESSION_DIR) != 0 || !frag_shader_convert(preset, out, vulkan))
		return false;
	/* RetroArch's Vulkan driver loads presets only. */
	snprintf(preset, size, "%sp", out);
	if (!(fp = fopen(preset, "w")))
		return false;
	fprintf(fp, "shaders = \"1\"\nshader0 = \"%s\"\nfilter_linear0 = \"false\"\n"
		    "scale_type0 = \"viewport\"\nscale0 = \"1.0\"\n", strrchr(out, '/') + 1);
	return fclose(fp) == 0;
}

struct user_filters {
	char *names[USER_FILTER_MAX];
	int count;
	bool slang;
	bool bezels;  /* images of USER_BEZELS instead of USER_SHADERS */
	bool cfg;     /* bezels: RetroArch's .cfg too */
	float aspect; /* bezels: the screen's */
};

/* Width / height of a PNG, 0 when it is none. */
static float png_aspect(const char *path)
{
	unsigned char b[24];
	FILE *fp = fopen(path, "rb");
	size_t n = fp ? fread(b, 1, sizeof(b), fp) : 0;
	unsigned long w, h;

	if (fp)
		fclose(fp);
	if (n != sizeof(b) || memcmp(b, "\x89PNG\r\n\x1a\n", 8) || memcmp(b + 12, "IHDR", 4))
		return 0.0f;
	w = (unsigned long)b[16] << 24 | (unsigned long)b[17] << 16 | (unsigned long)b[18] << 8 | b[19];
	h = (unsigned long)b[20] << 24 | (unsigned long)b[21] << 16 | (unsigned long)b[22] << 8 | b[23];
	return w && h ? (float)w / (float)h : 0.0f;
}

/* "640x480": a folder of images for one resolution (muOS's packs). */
static float resolution_folder(const char *name)
{
	unsigned w, h;
	char end;

	return sscanf(name, "%4ux%4u%c", &w, &h, &end) == 2 && w && h ? (float)w / (float)h : 0.0f;
}

static bool same_aspect(float a, float b)
{
	return a > 0.0f && b > 0.0f && a < b * 1.03f && b < a * 1.03f;
}

/* sub is "" or "<folder>/". */
static void user_filters_add(struct user_filters *l, const char *sub, int depth)
{
	char path[PATH_MAX], rel[PATH_MAX];
	struct dirent *de;
	struct stat st;
	DIR *dir;

	snprintf(path, sizeof(path), "%s/%s", l->bezels ? USER_BEZELS : USER_SHADERS, sub);
	dir = opendir(path);
	while (dir && (de = readdir(dir)) != NULL) {
		size_t len = strlen(de->d_name);
		const char *dot = strrchr(de->d_name, '.');
		const char *name = rel;
		int i = 0;

		if (de->d_name[0] == '.' ||
		    snprintf(rel, sizeof(rel), "%s%s", sub, de->d_name) >= (int)sizeof(rel) ||
		    snprintf(path, sizeof(path), "%s/%s", l->bezels ? USER_BEZELS : USER_SHADERS, rel) >=
			    (int)sizeof(path) ||
		    stat(path, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			float own = l->bezels && !depth ? resolution_folder(de->d_name) : 0.0f;

			len = strlen(rel);
			/* Images for another shape of screen would be stretched. */
			if (own > 0.0f && !same_aspect(own, l->aspect))
				continue;
			if (depth < 3 && len + 1 < sizeof(rel)) {
				memcpy(rel + len, "/", 2);
				user_filters_add(l, rel, depth + 1);
			}
			continue;
		}
		if (!dot || !(l->bezels ? !strcmp(dot, ".png") || (l->cfg && !strcmp(dot, ".cfg")) :
			      !strcasecmp(dot, ".glslp") || !strcmp(dot, ".frag") ||
			      (l->slang && !strcasecmp(dot, ".slangp"))))
			continue;
		rel[strlen(rel) - (len - (size_t)(dot - de->d_name))] = '\0';
		/* A bezel is the same one in the folder of every resolution. */
		if (l->bezels) {
			char top[NAME_MAX + 1];

			snprintf(top, sizeof(top), "%.*s", (int)strcspn(rel, "/"), rel);
			if (strchr(rel, '/') && resolution_folder(top) > 0.0f)
				name = strchr(rel, '/') + 1;
			else if (!strcmp(dot, ".png") && !same_aspect(png_aspect(path), l->aspect))
				continue;
		}
		if (strlen(name) + strlen(USER_FILTER) >= sizeof(((struct game_overrides *)0)->filter))
			continue;
		for (; i < l->count && strcasecmp(l->names[i], name) < 0; i++)
			;
		/* The same preset for the other driver is one filter. */
		if (l->count == USER_FILTER_MAX || (i < l->count && !strcmp(l->names[i], name)))
			continue;
		memmove(&l->names[i + 1], &l->names[i], (size_t)(l->count - i) * sizeof(l->names[0]));
		l->names[i] = strdup(name);
		if (!l->names[i])
			abort();
		l->count++;
	}
	if (dir)
		closedir(dir);
}

/* A "user:" name that stays below its folder. */
static bool valid_user_name(const char *v)
{
	return user_filter(v) && v[strlen(USER_FILTER)] && v[strlen(USER_FILTER)] != '/' && !strstr(v, "..") &&
	       strlen(v) < sizeof(((struct game_overrides *)0)->filter);
}

static bool valid_bezel(const char *v)
{
	return !strcmp(v, "on") || !strcmp(v, "off") || valid_user_name(v);
}

static bool valid_filter(const char *v)
{
	if (user_filter(v))
		return valid_user_name(v);
	return !strcmp(v, "sharp") || !strcmp(v, "smooth") || !strcmp(v, "pixel") ||
	       !strcmp(v, "grid");
}

/* J2ME phone resolutions FreeJ2ME-Plus offers (freej2me_resolution); the
 * UI's list follows the same values. "auto" selects asset detection. */
static const char *const j2me_resolutions[] = {
	"96x65", "101x64", "101x80", "128x128", "130x130", "120x160",
	"128x160", "160x128", "132x176", "208x173", "176x208", "176x220",
	"220x176", "208x208", "220x220", "180x320", "320x180", "240x240",
	"240x260", "208x320", "240x320", "320x240", "240x400", "400x240",
	"320x320", "240x432", "240x480", "360x360", "352x416", "480x320",
	"360x480", "480x360", "360x640", "640x360", "480x640", "640x480",
	"345x800", "800x345", "480x800", "800x480", "480x854", "854x480",
};

static bool j2me_core(const char *core)
{
	return !strncmp(core, "freej2me_plus", 13);
}

static bool valid_j2me_resolution(const char *v)
{
	for (size_t i = 0; i < sizeof(j2me_resolutions) / sizeof(j2me_resolutions[0]); i++)
		if (!strcmp(v, j2me_resolutions[i]))
			return true;
	return false;
}

/* Cores of a system that can be loaded (bundled or downloaded), in
 * cores.conf preference order, then the other cores the user downloaded
 * for it, as "a,b,c". */
static void available_cores(const char *system, char *out, size_t size)
{
	static const char *const roots[] = { BUNDLED_CORES, DOWNLOADED_CORES };
	char line[512];
	FILE *fp = fopen(CORES_CONF, "r");

	out[0] = '\0';
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *sep, *end, *save = NULL;

		trim(line);
		if (!line[0] || line[0] == '#' || !(sep = strchr(line, '|')))
			continue;
		*sep++ = '\0';
		if (strcmp(line, system) != 0)
			continue;
		if ((end = strchr(sep, '|')))
			*end = '\0';
		for (char *name = strtok_r(sep, ",", &save); name; name = strtok_r(NULL, ",", &save)) {
			char path[PATH_MAX];
			bool ok = standalone_core(name, path, sizeof(path));

			if (native_core(name))
				ok = pico8_engine_present();
			else
				for (size_t r = 0; r < 2 && !ok; r++) {
					snprintf(path, sizeof(path), "%s/%s_libretro.so", roots[r], name);
					ok = file_exists(path) && (r == 0 || core_runs(name, path));
				}
			if (ok && strlen(out) + strlen(name) + 2 < size) {
				if (out[0])
					strcat(out, ",");
				strcat(out, name);
			}
		}
		break;
	}
	fclose(fp);
	downloaded_cores(system, out, size);
	user_emulators(system, out, size);
}

static bool list_has(const char *list, const char *name)
{
	size_t len = strlen(name);

	for (const char *p = list; *p;) {
		const char *comma = strchr(p, ',');
		size_t n = comma ? (size_t)(comma - p) : strlen(p);

		if (n == len && !strncmp(p, name, len))
			return true;
		if (!comma)
			break;
		p = comma + 1;
	}
	return false;
}

static void core_file(const char *core, char *out, size_t size)
{
	if (standalone_core(core, out, size))
		return;
	if (native_core(core)) {
		copy_text(out, size, PICO8_BIN);
		return;
	}
	snprintf(out, size, BUNDLED_CORES "/%s_libretro.so", core);
	if (!file_exists(out))
		snprintf(out, size, DOWNLOADED_CORES "/%s_libretro.so", core);
}

/* Per-core folder name (corename from .info, sanitized for paths/exFAT). */
static void core_dir_name(const char *core, char *out, size_t size)
{
	core_info_value(core, "corename", out, size);
	if (!out[0])
		copy_text(out, size, core);
	for (char *p = out; *p; p++) {
		if (strchr("/\\:*?\"<>|", *p))
			*p = '_';
	}
	if (!out[0] || !strcmp(out, ".") || !strcmp(out, ".."))
		copy_text(out, size, core);
}

/* Subdirectory under saves/ or states/ for the selected sort mode. */
/* The folder below saves/ or states/ for a mode (save_sort/state_sort):
 * "" = flat, RetroArch's default (Syncthing with other devices, Discord
 * 2026-12-09); folder = the games' folder name under roms (genesis, sfc:
 * the Batocera/Knulli layout; was always our system id). */
static void sort_subdir(const char *mode, const char *system, const char *core,
			const char *content, char *out, size_t size)
{
	if (!strcmp(mode, "flat")) {
		copy_text(out, size, "");
	} else if (!strcmp(mode, "core") && core && core[0]) {
		if (native_core(core))
			copy_text(out, size, core);
		else
			core_dir_name(core, out, size);
	} else if (!strcmp(mode, "folder") && content) {
		const char *p = content, *hit = NULL, *end;

		while ((p = strstr(p, "/roms/"))) {
			hit = p + 6;
			p++;
		}
		if (!hit) {
			/* Not under a roms folder: the game's own folder. */
			end = strrchr(content, '/');
			hit = end;
			while (hit && hit > content && hit[-1] != '/')
				hit--;
		}
		end = hit ? strchr(hit, '/') : NULL;
		if (end && end > hit && (size_t)(end - hit) < size && hit[0] != '.') {
			memcpy(out, hit, (size_t)(end - hit));
			out[end - hit] = '\0';
		} else {
			copy_text(out, size, system);
		}
	} else {
		copy_text(out, size, system);
	}
}

/* base/kind or base/kind/sub (no trailing slash when flat). */
static void sorted_dir(char *out, size_t size, const char *base, const char *kind, const char *sub)
{
	if (sub[0])
		snprintf(out, size, "%s/%s/%s", base, kind, sub);
	else
		snprintf(out, size, "%s/%s", base, kind);
}

/* Resolves the effective core after system and per-game overrides. */
static bool resolve_effective_core(const char *user, const char *game, const char *system,
				   char *core, size_t core_size)
{
	char path[PATH_MAX];
	struct game_overrides o, sys;

	core[0] = '\0';
	if (!resolve_core_ex(system, core, core_size, path, sizeof(path), false))
		return false;
	load_overrides(user, game, &o);
	load_system_overrides(user, system, &sys);
	inherit_system(&o, &sys);
	if (o.core[0] && strcmp(o.core, core)) {
		char cores[512];

		available_cores(system, cores, sizeof(cores));
		if (list_has(cores, o.core))
			copy_text(core, core_size, o.core);
	}
	return true;
}

/* ------------------------------------------------------------------ */
/* User emulation settings (Settings -> Gaming)                        */
/* ------------------------------------------------------------------ */

static bool word_in(const char *const *list, const char *word)
{
	for (; *list; list++)
		if (!strcmp(*list, word))
			return true;
	return false;
}

/* "a,b,c" made only of known overlay fields (empty allowed). */
static bool valid_overlay_items(const char *v)
{
	char copy[96];
	char *save = NULL;

	if (strlen(v) >= sizeof(copy))
		return false;
	copy_text(copy, sizeof(copy), v);
	for (char *w = strtok_r(copy, ",", &save); w; w = strtok_r(NULL, ",", &save))
		if (!word_in(overlay_fields, w))
			return false;
	return true;
}

static void default_settings(struct emu_settings *e)
{
	memset(e, 0, sizeof(*e));
	e->slots = DEFAULT_SLOTS;
	e->slot_rotation = true;
	copy_text(e->save_sort, sizeof(e->save_sort), "system");
	copy_text(e->state_sort, sizeof(e->state_sort), "system");
	e->bezels = true; /* user decision 2026-10-15 */
	e->crt = false; /* user decision 2026-12-13 (#41: PS1 stuttered on the RG40XX-V) */
	copy_text(e->position, sizeof(e->position), "center");
	copy_text(e->overlay_items, sizeof(e->overlay_items), DEFAULT_OVERLAY_ITEMS);
	for (int i = 0; i < HK_COUNT; i++)
		copy_text(e->hotkey[i], sizeof(e->hotkey[i]), hotkey_defaults[i]);
}

/* Applies key=value to e; false when the key or value is not valid. */
static bool settings_set(struct emu_settings *e, const char *key, const char *v)
{
	bool flag = !strcmp(v, "1");

	if (!strcmp(key, "boot_screens") || !strcmp(key, "slot_rotation") ||
	    !strcmp(key, "bezels") || !strcmp(key, "crt") || !strcmp(key, "overlay") ||
	    !strcmp(key, "retroarch_menu") || !strcmp(key, "quiet_notifications") ||
	    !strcmp(key, "menu_on_sleep") || !strcmp(key, "resume_at_start")) {
		if (strcmp(v, "0") && strcmp(v, "1"))
			return false;
		if (!strcmp(key, "boot_screens"))
			e->boot_screens = flag;
		else if (!strcmp(key, "slot_rotation"))
			e->slot_rotation = flag;
		else if (!strcmp(key, "bezels"))
			e->bezels = flag;
		else if (!strcmp(key, "crt"))
			e->crt = flag;
		else if (!strcmp(key, "retroarch_menu"))
			e->retroarch_menu = flag;
		else if (!strcmp(key, "quiet_notifications"))
			e->quiet_notifications = flag;
		else if (!strcmp(key, "menu_on_sleep"))
			e->menu_on_sleep = flag;
		else if (!strcmp(key, "resume_at_start"))
			e->resume_at_start = flag;
		else
			e->overlay = flag;
		return true;
	}
	if (!strcmp(key, "slots")) {
		char *end;
		long n = strtol(v, &end, 10);

		if (*end || n < 1 || n > MAX_SLOTS)
			return false;
		e->slots = (int)n;
		return true;
	}
	if (!strcmp(key, "save_sort") || !strcmp(key, "state_sort")) {
		if (strcmp(v, "system") && strcmp(v, "core") && strcmp(v, "folder") && strcmp(v, "flat"))
			return false;
		if (!strcmp(key, "save_sort"))
			copy_text(e->save_sort, sizeof(e->save_sort), v);
		else
			copy_text(e->state_sort, sizeof(e->state_sort), v);
		return true;
	}
	if (!strcmp(key, "position")) {
		if (strcmp(v, "top") && strcmp(v, "center") && strcmp(v, "bottom"))
			return false;
		copy_text(e->position, sizeof(e->position), v);
		return true;
	}
	if (!strcmp(key, "overlay_items")) {
		if (!valid_overlay_items(v))
			return false;
		copy_text(e->overlay_items, sizeof(e->overlay_items), v);
		return true;
	}
	if (!strncmp(key, "hotkey_", 7)) {
		for (int i = 0; i < HK_COUNT; i++) {
			if (strcmp(key + 7, hotkey_actions[i]))
				continue;
			if (strcmp(v, "off") && !word_in(hotkey_controls, v))
				return false;
			copy_text(e->hotkey[i], sizeof(e->hotkey[i]), v);
			return true;
		}
	}
	return false;
}

static void settings_path(const char *user, char *out, size_t size)
{
	snprintf(out, size, USERS_DIR "/%s/" EMU_SETTINGS_FILE, user);
}

static void load_settings(const char *user, struct emu_settings *e)
{
	char path[PATH_MAX];
	char line[256];
	FILE *fp;

	default_settings(e);
	settings_path(user, path, sizeof(path));
	fp = fopen(path, "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *eq;

		trim(line);
		if (!(eq = strchr(line, '=')))
			continue;
		*eq++ = '\0';
		(void)settings_set(e, line, eq);
	}
	fclose(fp);
}

static size_t format_settings(const struct emu_settings *e, char *out, size_t size)
{
	size_t len;
	int n = snprintf(out, size,
			 "boot_screens=%d\nslots=%d\nslot_rotation=%d\n"
			 "save_sort=%s\nstate_sort=%s\nbezels=%d\ncrt=%d\n"
			 "position=%s\noverlay=%d\noverlay_items=%s\nretroarch_menu=%d\n"
			 "quiet_notifications=%d\nmenu_on_sleep=%d\nresume_at_start=%d\n",
			 e->boot_screens, e->slots, e->slot_rotation,
			 e->save_sort, e->state_sort, e->bezels, e->crt,
			 e->position, e->overlay, e->overlay_items, e->retroarch_menu,
			 e->quiet_notifications, e->menu_on_sleep, e->resume_at_start);

	len = n < 0 ? 0 : (size_t)n < size ? (size_t)n : size - 1;
	for (int i = 0; i < HK_COUNT && len < size; i++) {
		n = snprintf(out + len, size - len, "hotkey_%s=%s\n",
			     hotkey_actions[i], e->hotkey[i]);
		if (n > 0)
			len = (size_t)n < size - len ? len + (size_t)n : size - 1;
	}
	return len;
}

static int save_settings(const char *user, const struct emu_settings *e)
{
	char path[PATH_MAX];
	char tmp[PATH_MAX + 8];
	char dir[PATH_MAX];
	char text[1024];
	size_t len = format_settings(e, text, sizeof(text));
	FILE *fp;
	int rc = 0;

	snprintf(dir, sizeof(dir), USERS_DIR "/%s/appdata/nuubos-emulation", user);
	if (mkdir_p(dir) != 0)
		return -1;
	settings_path(user, path, sizeof(path));
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	fp = fopen(tmp, "w");
	if (!fp)
		return -1;
	if (fwrite(text, 1, len, fp) != len)
		rc = -1;
	if (close_synced(fp) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, path) != 0)
		rc = -1;
	if (rc != 0)
		unlink(tmp);
	return rc;
}

static size_t hotkeys_line(const struct emu_settings *e, char *line, size_t size)
{
	size_t len = (size_t)snprintf(line, size, "HOTKEYS");

	for (int i = 0; i < HK_COUNT; i++) {
		int n = snprintf(line + len, size - len, " %s=%s", hotkey_actions[i], e->hotkey[i]);

		if (n > 0 && (size_t)n < size - len)
			len += (size_t)n;
	}
	line[len++] = '\n';
	return len;
}

/* The active user's chords outside games: the screenshot chord is on Home
 * too, also when it is another control or off. At the start, when the
 * active user changes and when a chord does. */
static void send_home_hotkeys(void)
{
	struct emu_settings e;
	char user[64], line[512], answer[64];
	size_t len;
	int fd;

	if (!read_active_user(user, sizeof(user)) || (fd = connect_socket(INPUT_SOCKET, 1000)) < 0)
		return;
	load_settings(user, &e);
	len = hotkeys_line(&e, line, sizeof(line));
	if (write_all(fd, line, len) != 0 || read_line_fd(fd, answer, sizeof(answer)) != 0)
		log_msg("emud: hotkeys for Home to inputd failed");
	close(fd);
}

/* The chords inputd applies while this session holds the gamepads. */
static void send_hotkeys(void)
{
	char line[512];
	size_t len;

	if (session.input_fd < 0)
		return;
	len = hotkeys_line(&session.settings, line, sizeof(line));
	if (write_all(session.input_fd, line, len) != 0)
		log_msg("emud: hotkeys to inputd failed");
	/* The game's Controls ("REMAP" alone = every control is itself). */
	snprintf(line, sizeof(line), "REMAP %s\n", session.remap);
	if (write_all(session.input_fd, line, strlen(line)) != 0)
		log_msg("emud: controls to inputd failed");
}

/* ------------------------------------------------------------------ */
/* Display: screen type, bezel colour and the session shader           */
/* ------------------------------------------------------------------ */

/* display.conf field (1 = screen type, 2 = HDMI lines) of a system; ""
 * when the system or the field is missing. */
static void display_field(const char *system, int field, char *out, size_t size)
{
	char line[128];
	FILE *fp = fopen(DISPLAY_CONF, "r");

	copy_text(out, size, "");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *sep;

		trim(line);
		if (line[0] == '#' || !(sep = strchr(line, '|')))
			continue;
		*sep++ = '\0';
		if (strcmp(line, system))
			continue;
		for (int i = 1; i < field && sep; i++)
			if ((sep = strchr(sep, '|')))
				sep++;
		if (sep) {
			char *end = strchr(sep, '|');

			if (end)
				*end = '\0';
			copy_text(out, size, sep);
		}
		break;
	}
	fclose(fp);
}

/* The system's line of bezels.conf after its name ("" = none): the console the
 * bezel draws. */
static void console_bezel(const char *system, char *out, size_t size)
{
	char line[256];
	size_t n = strlen(system);
	FILE *fp = fopen(BEZELS_CONF, "r");

	copy_text(out, size, "");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		trim(line);
		if (!strncmp(line, system, n) && line[n] == '|') {
			copy_text(out, size, line + n + 1);
			break;
		}
	}
	fclose(fp);
}

/* display.conf screen type of a system: "crt", "lcd" or "monitor". */
static void system_screen(const char *system, char *out, size_t size)
{
	display_field(system, 1, out, size);
	if (!out[0])
		copy_text(out, size, "monitor");
}

/* Render height of a game of the system on the current output: the system's
 * HDMI lines while HDMI is the active output (the output policy turns the
 * panel off then), else 0 = native. */
static bool hdmi_active(void)
{
	char value[16] = "";
	FILE *fp = fopen(HDMI_ENABLED, "r");

	if (!fp)
		return false;
	if (!fgets(value, sizeof(value), fp))
		value[0] = '\0';
	fclose(fp);
	trim(value);
	return strcmp(value, "enabled") == 0;
}

/* True when the content is a dump of a PAL-only NES release (nes-pal.conf):
 * CRC32 of the file without its 16-byte iNES header, as No-Intro lists it.
 * Archives are not looked into (FCEUmm sees them through RetroArch). */
static bool nes_pal_dump(const char *content)
{
	static const size_t max_size = 8u << 20;
	uint32_t table[256], crc = 0xffffffffu;
	unsigned char buf[16384];
	char line[256], hex[9];
	const char *dot = strrchr(content, '.');
	size_t n, total = 0;
	bool first = true, found = false;
	FILE *fp;

	if (!dot || (strcasecmp(dot, ".nes") && strcasecmp(dot, ".unh")))
		return false;
	for (uint32_t i = 0; i < 256; i++) {
		uint32_t c = i;

		for (int k = 0; k < 8; k++)
			c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
		table[i] = c;
	}
	if (!(fp = fopen(content, "rb")))
		return false;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0 && total <= max_size) {
		size_t skip = 0;

		if (first && n >= 16 && !memcmp(buf, "NES\x1a", 4))
			skip = 16;
		first = false;
		for (size_t i = skip; i < n; i++)
			crc = table[(crc ^ buf[i]) & 0xff] ^ (crc >> 8);
		total += n;
	}
	fclose(fp);
	if (total == 0 || total > max_size)
		return false;
	snprintf(hex, sizeof(hex), "%08x", crc ^ 0xffffffffu);
	if (!(fp = fopen(NES_PAL_CONF, "r")))
		return false;
	while (!found && fgets(line, sizeof(line), fp))
		found = !strncasecmp(line, hex, 8) && (line[8] == ' ' || line[8] == '\n' ||
						       line[8] == '\0');
	fclose(fp);
	return found;
}

static int game_render_height(const char *system)
{
	char value[16] = "";

	if (!hdmi_active())
		return 0;
	display_field(system, 2, value, sizeof(value));
	return value[0] ? atoi(value) : GAME_HDMI_LINES;
}

/* The screen in use: the first (preferred) mode of the enabled connector,
 * HDMI's while HDMI is the output. False when there is none. */
static bool screen_size(unsigned *w, unsigned *h)
{
	bool hdmi = hdmi_active();
	DIR *dir = opendir(DRM_CLASS);
	struct dirent *e;
	bool found = false;

	if (!dir)
		return false;
	while (!found && (e = readdir(dir)) != NULL) {
		char path[PATH_MAX];
		char value[32] = "";
		FILE *fp;

		if (strncmp(e->d_name, "card", 4) || !strchr(e->d_name, '-') ||
		    (strstr(e->d_name, "HDMI") != NULL) != hdmi)
			continue;
		snprintf(path, sizeof(path), DRM_CLASS "/%s/enabled", e->d_name);
		if (!(fp = fopen(path, "r")))
			continue;
		if (!fgets(value, sizeof(value), fp))
			value[0] = '\0';
		fclose(fp);
		trim(value);
		if (strcmp(value, "enabled"))
			continue;
		snprintf(path, sizeof(path), DRM_CLASS "/%s/modes", e->d_name);
		if (!(fp = fopen(path, "r")))
			continue;
		found = fscanf(fp, "%ux%u", w, h) == 2 && *w && *h;
		fclose(fp);
	}
	closedir(dir);
	return found;
}

/* The active output is a square built-in panel (RG CubeXX 720x720). */
static bool square_panel(void)
{
	unsigned w, h;

	return !hdmi_active() && screen_size(&w, &h) && w == h;
}

/* The user's own bezels (user, 2027-01-01): images with a transparent
 * middle, or a grid over the picture, in USER_BEZELS. A pack for several
 * screens keeps them in folders named by resolution, as muOS's do. */

/* The file of "user:<name>" for the screen in use; a .cfg is a RetroArch
 * overlay, for RetroArch only. */
static bool user_bezel_file(const char *v, bool cfg, char *out, size_t size)
{
	const char *name = v + strlen(USER_FILTER);
	unsigned w, h;
	float aspect;
	DIR *dir;
	struct dirent *e;
	bool found = false;

	if (!valid_user_name(v) || strchr(name, '"') || !screen_size(&w, &h))
		return false;
	aspect = (float)w / (float)h;
	for (int i = 0; i <= cfg && !found; i++) {
		const char *ext = i ? "cfg" : "png";
		int n = snprintf(out, size, USER_BEZELS "/%ux%u/%s.%s", w, h, name, ext);

		found = n > 0 && (size_t)n < size && file_exists(out);
		dir = found ? NULL : opendir(USER_BEZELS);
		while (dir && !found && (e = readdir(dir)) != NULL) {
			if (!same_aspect(resolution_folder(e->d_name), aspect))
				continue;
			n = snprintf(out, size, USER_BEZELS "/%s/%s.%s", e->d_name, name, ext);
			found = n > 0 && (size_t)n < size && file_exists(out);
		}
		if (dir)
			closedir(dir);
		if (found)
			break;
		n = snprintf(out, size, USER_BEZELS "/%s.%s", name, ext);
		found = n > 0 && (size_t)n < size && file_exists(out) &&
			(i || same_aspect(png_aspect(out), aspect));
	}
	return found;
}

/* A TV system's picture fills a square handheld screen's height as far as
 * at most a share of its width (a TV's overscan) is cropped (RetroArch patch
 * 0006, NUUBOS_RA_OVERSCAN_X): with the default 8 %
 * (4 % a side) a 4:3 game on the 720x720 RG CubeXX is 783x587, not an
 * integer 2x with large margins. User decisions 2026-10-11: square screens only, never HDMI or 4:3/3:2
 * panels; integer 3x cropped PS1 too much. display.conf field 4 sets the
 * share per system (PS1 5 %, user request 2026-10-14: 8 % cut its borders
 * a little too much). Only with the default presentation, neither Aspect
 * Ratio nor Scaling overridden: patch 0006 takes over RetroArch's integer
 * scale even at 0 %, so an explicit Scaling on the square panel depends on
 * this. 0 crops nothing: the picture is as wide as the screen, any
 * margin at the bottom (Dreamcast, NAOMI, Atomiswave: user request
 * 2026-10-21, their games use the whole 640 pixels). Since 2026-10-22 0 is
 * the default for every system (user: "too much overscan on Saturn too,
 * remove it from all cores"); a display.conf field 4 can still set a share
 * for one system. Returns the percentage of the width that may be cropped,
 * -1 = off. */
#define TV_OVERSCAN_DEFAULT_PCT 0

static int tv_overscan(const char *system, const struct game_overrides *o)
{
	char screen[16], pct[16];
	int value;

	if (o->aspect[0] || o->scaling[0]) /* only the default presentation */
		return -1;
	if (!square_panel()) /* HDMI turns the panel off */
		return -1;
	system_screen(system, screen, sizeof(screen));
	if (strcmp(screen, "crt"))
		return -1;
	display_field(system, 3, pct, sizeof(pct));
	if (!pct[0])
		return TV_OVERSCAN_DEFAULT_PCT;
	value = atoi(pct);
	return value >= 0 && value < 50 ? value : TV_OVERSCAN_DEFAULT_PCT;
}

/* systems.conf colour (field 6, #rrggbb) as 0..1 components. */
static void system_colour(const char *system, float rgb[3])
{
	char line[512];
	FILE *fp = fopen(SYSTEMS_CONF, "r");

	rgb[0] = 0.25f;
	rgb[1] = 0.45f;
	rgb[2] = 0.90f;
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *field[7] = { line };
		int n = 1;
		unsigned int r, g, b;

		if (line[0] == '#')
			continue;
		for (char *p = line; *p && n < 7; p++)
			if (*p == '|') {
				*p = '\0';
				field[n++] = p + 1;
			}
		if (n < 6 || strcmp(field[0], system))
			continue;
		if (sscanf(field[5], "#%02x%02x%02x", &r, &g, &b) == 3) {
			rgb[0] = (float)r / 255.0f;
			rgb[1] = (float)g / 255.0f;
			rgb[2] = (float)b / 255.0f;
		}
		break;
	}
	fclose(fp);
}

/* The Mood colours of the bezel (logo, matte): the lifecycle splash cache
 * /etc/nuubos/splash.palette, written by nuubos-themectl for the active
 * user; built-in nuubOS colours without it. */
struct mood_colours {
	float background[3], text[3], accent[3];
};

static void set_hex_rgb(float out[3], const char *v)
{
	unsigned int r, g, b;

	if (sscanf(v, "#%02x%02x%02x", &r, &g, &b) == 3) {
		out[0] = (float)r / 255.0f;
		out[1] = (float)g / 255.0f;
		out[2] = (float)b / 255.0f;
	}
}

static void mood_colours(struct mood_colours *m)
{
	char line[128];
	FILE *fp;

	set_hex_rgb(m->background, "#0d0e10");
	set_hex_rgb(m->text, "#f5f6f8");
	set_hex_rgb(m->accent, "#3a86ff");
	fp = fopen("/etc/nuubos/splash.palette", "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		if (!strncmp(line, "background=", 11))
			set_hex_rgb(m->background, line + 11);
		else if (!strncmp(line, "text=", 5))
			set_hex_rgb(m->text, line + 5);
		else if (!strncmp(line, "accent=", 7))
			set_hex_rgb(m->accent, line + 7);
	}
	fclose(fp);
}

/*
 * The game look of the user's theme (format 2, docs/dev/theming.md
 * "Bezels and shaders made simple"): compiled/games.conf of the theme
 * folder, flattened by nuubos-theme-build ("default.<part>..." for every
 * system, "systems.<id>.<part>..." for one). A system's bezel replaces the
 * default bezel and its shader the default shader, each as a whole.
 */
#ifndef THEMES_BUILTIN
#define THEMES_BUILTIN "/usr/share/nuubos/themes"
#endif
#ifndef THEMES_INSTALLED
#define THEMES_INSTALLED USERDATA "/themes"
#endif
#define SESSION_BEZEL SESSION_DIR "/bezel-theme.conf"
#define THEME_KV_MAX 96

struct theme_game {
	char dir[PATH_MAX];
	char mood[40];
	int n;
	struct {
		char key[80];
		char value[200];
	} kv[THEME_KV_MAX];
};

static bool valid_theme_id(const char *s)
{
	size_t n = strlen(s);

	if (!n || n > 32 || !((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9')))
		return false;
	for (size_t i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-'))
			return false;
	return true;
}

/* The user's theme folder and Mood, as nuubos-themectl resolves them
 * (THEME=/MOOD= of the profile; a built-in theme wins over an installed
 * one of the same id; nuubOS's own theme without a valid one). */
static void user_theme(const char *user, char *dir, size_t size, char *mood, size_t msize)
{
	char path[PATH_MAX], line[160], id[40] = "";
	FILE *fp;

	mood[0] = '\0';
	snprintf(path, sizeof(path), STATE_USERS "/%s/settings.conf", user);
	if ((fp = fopen(path, "r"))) {
		while (fgets(line, sizeof(line), fp)) {
			line[strcspn(line, "\r\n")] = '\0';
			if (!strncmp(line, "THEME=", 6))
				copy_text(id, sizeof(id), line + 6);
			else if (!strncmp(line, "MOOD=", 5))
				copy_text(mood, msize, line + 5);
		}
		fclose(fp);
	}
	if (!valid_theme_id(id))
		copy_text(id, sizeof(id), "nuubos");
	snprintf(dir, size, THEMES_BUILTIN "/%s", id);
	snprintf(path, sizeof(path), "%s/compiled/manifest.conf", dir);
	if (file_exists(path))
		return;
	snprintf(dir, size, THEMES_INSTALLED "/%s", id);
	snprintf(path, sizeof(path), "%s/compiled/manifest.conf", dir);
	if (!file_exists(path))
		snprintf(dir, size, THEMES_BUILTIN "/nuubos");
}

/* The parts of SYSTEM's game look (keys "bezel...", "shader..."). */
static void load_theme_game(const char *user, const char *system, struct theme_game *g)
{
	char path[PATH_MAX + 32], line[320], sys[64];
	bool has_sys[2] = { false, false };
	size_t ls;
	FILE *fp;

	g->n = 0;
	user_theme(user, g->dir, sizeof(g->dir), g->mood, sizeof(g->mood));
	snprintf(path, sizeof(path), "%s/compiled/games.conf", g->dir);
	snprintf(sys, sizeof(sys), "systems.%s.", system ? system : "");
	ls = strlen(sys);
	if (!(fp = fopen(path, "r")))
		return;
	/* first pass: which parts the system has of its own */
	while (fgets(line, sizeof(line), fp)) {
		if (strncmp(line, sys, ls))
			continue;
		if (!strncmp(line + ls, "bezel.", 6))
			has_sys[0] = true;
		else if (!strncmp(line + ls, "shader.", 7))
			has_sys[1] = true;
	}
	rewind(fp);
	while (fgets(line, sizeof(line), fp) && g->n < THEME_KV_MAX) {
		char *key, *eq;
		bool own = !strncmp(line, sys, ls);

		line[strcspn(line, "\r\n")] = '\0';
		if (own)
			key = line + ls;
		else if (!strncmp(line, "default.", 8))
			key = line + 8;
		else
			continue;
		if (!(eq = strchr(key, '=')))
			continue;
		*eq = '\0';
		if (!strncmp(key, "bezel.", 6) ? has_sys[0] != own :
		    !strncmp(key, "shader.", 7) ? has_sys[1] != own : true)
			continue;
		copy_text(g->kv[g->n].key, sizeof(g->kv[0].key), key);
		copy_text(g->kv[g->n].value, sizeof(g->kv[0].value), eq + 1);
		g->n++;
	}
	fclose(fp);
}

static const char *theme_get(const struct theme_game *g, const char *key)
{
	for (int i = 0; i < g->n; i++)
		if (!strcmp(g->kv[i].key, key))
			return g->kv[i].value;
	return NULL;
}

/* A colour of the theme: #rrggbb or a token of the user's Mood. */
static bool theme_colour(const struct theme_game *g, const char *v, float rgb[3])
{
	char path[PATH_MAX + 64], line[160];
	size_t n;
	FILE *fp;

	if (!v)
		return false;
	if (v[0] == '#') {
		rgb[0] = -1.0f;
		set_hex_rgb(rgb, v);
		return rgb[0] >= 0.0f;
	}
	snprintf(path, sizeof(path), "%s/compiled/tokens-%s.conf", g->dir, g->mood);
	if (!g->mood[0] || !(fp = fopen(path, "r"))) {
		snprintf(path, sizeof(path), "%s/compiled/tokens.conf", g->dir);
		if (!(fp = fopen(path, "r")))
			return false;
	}
	n = strlen(v);
	rgb[0] = -1.0f;
	while (fgets(line, sizeof(line), fp))
		if (!strncmp(line, v, n) && line[n] == '=' && line[n + 1] == '#')
			set_hex_rgb(rgb, line + n + 1);
	fclose(fp);
	return rgb[0] >= 0.0f;
}

/* An asset of the theme as an absolute path RetroArch can read in one
 * word: inside the theme folder, no spaces. */
static bool theme_asset(const struct theme_game *g, const char *rel, char *out, size_t size)
{
	if (!rel || !rel[0] || rel[0] == '/' || strstr(rel, "..") || strpbrk(rel, " \t") ||
	    strpbrk(g->dir, " \t"))
		return false;
	snprintf(out, size, "%s/%s", g->dir, rel);
	return file_exists(out);
}

/* The theme's bezel for RetroArch (patch 0019), SESSION_BEZEL:
 *   matte solid R G B | matte gradient R G B R G B ANGLE
 *   matte texture PATH            (over the colours where transparent)
 *   frame PATH T R B L
 *   decor SIDE MIN_GAP WHAT ALT [stand]  (WHAT/ALT: a path, "logo" or "-")
 *   edge top|bottom HEIGHT PATH
 *   tint R G B                    (for the images after it)
 *   full ASPECT PATH
 * Returns true when the theme has any bezel part. */
static bool write_theme_bezel(const struct theme_game *g, const char *out)
{
	static const struct {
		const char *name;
		float aspect;
	} classes[] = { { "4:3", 4.0f / 3.0f }, { "3:2", 1.5f }, { "1:1", 1.0f }, { "16:9", 16.0f / 9.0f } };
	char tmp[PATH_MAX], a[PATH_MAX], b[PATH_MAX], key[96];
	float c0[3], c1[3];
	const char *v;
	bool any = false;
	FILE *fp;

	snprintf(tmp, sizeof(tmp), "%s.tmp", out);
	if (!(fp = fopen(tmp, "w")))
		return false;
	if (theme_colour(g, theme_get(g, "bezel.matte.from"), c0) &&
		   theme_colour(g, theme_get(g, "bezel.matte.to"), c1)) {
		v = theme_get(g, "bezel.matte.angle");
		fprintf(fp, "matte gradient %.3f %.3f %.3f %.3f %.3f %.3f %.1f\n", c0[0], c0[1], c0[2],
			c1[0], c1[1], c1[2], v ? atof(v) : 180.0);
		any = true;
	} else if (theme_colour(g, theme_get(g, "bezel.matte.color"), c0)) {
		fprintf(fp, "matte solid %.3f %.3f %.3f\n", c0[0], c0[1], c0[2]);
		any = true;
	}
	if (theme_colour(g, theme_get(g, "bezel.tint"), c0))
		fprintf(fp, "tint %.3f %.3f %.3f\n", c0[0], c0[1], c0[2]);
	if (theme_asset(g, theme_get(g, "bezel.matte.texture"), a, sizeof(a))) {
		fprintf(fp, "matte texture %s\n", a);
		any = true;
	}
	for (int i = 0; i < 2; i++) {
		const char *side = i ? "bottom" : "top";

		snprintf(key, sizeof(key), "bezel.edge.%s.image", side);
		if (!theme_asset(g, theme_get(g, key), a, sizeof(a)))
			continue;
		snprintf(key, sizeof(key), "bezel.edge.%s.height", side);
		v = theme_get(g, key);
		fprintf(fp, "edge %s %d %s\n", side, v ? atoi(v) : 40, a);
		any = true;
	}
	if (theme_asset(g, theme_get(g, "bezel.frame.image"), a, sizeof(a)) &&
	    theme_get(g, "bezel.frame.slice.3")) {
		fprintf(fp, "frame %s %d %d %d %d\n", a, atoi(theme_get(g, "bezel.frame.slice.0")),
			atoi(theme_get(g, "bezel.frame.slice.1") ? theme_get(g, "bezel.frame.slice.1") : "0"),
			atoi(theme_get(g, "bezel.frame.slice.2") ? theme_get(g, "bezel.frame.slice.2") : "0"),
			atoi(theme_get(g, "bezel.frame.slice.3")));
		any = true;
	}
	for (int i = 0; i < 8; i++) {
		const char *at, *gap;
		bool logo, stand;

		snprintf(key, sizeof(key), "bezel.decor.%d.at", i);
		if (!(at = theme_get(g, key)))
			break;
		snprintf(key, sizeof(key), "bezel.decor.%d.min_gap", i);
		gap = theme_get(g, key);
		snprintf(key, sizeof(key), "bezel.decor.%d.logo", i);
		logo = (v = theme_get(g, key)) && !strcmp(v, "true");
		snprintf(key, sizeof(key), "bezel.decor.%d.image", i);
		if (!logo && !theme_asset(g, theme_get(g, key), a, sizeof(a)))
			continue;
		snprintf(key, sizeof(key), "bezel.decor.%d.alt", i);
		v = theme_get(g, key);
		if (v && !strcmp(v, "logo"))
			copy_text(b, sizeof(b), "logo");
		else if (!theme_asset(g, v, b, sizeof(b)))
			copy_text(b, sizeof(b), "-");
		snprintf(key, sizeof(key), "bezel.decor.%d.stand", i);
		stand = (v = theme_get(g, key)) && !strcmp(v, "true");
		fprintf(fp, "decor %s %d %s %s%s\n", at, gap ? atoi(gap) : 0, logo ? "logo" : a, b, stand ? " stand" : "");
		any = true;
	}
	for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
		snprintf(key, sizeof(key), "bezel.full.%s", classes[i].name);
		if (theme_asset(g, theme_get(g, key), a, sizeof(a))) {
			fprintf(fp, "full %.4f %s\n", classes[i].aspect, a);
			any = true;
		}
	}
	if (fclose(fp) != 0 || !any || rename(tmp, out) != 0) {
		(void)unlink(tmp);
		return false;
	}
	return true;
}

/* The theme's shader for the game: an id of valid_filter() or "crt",
 * STRENGTH its scanline strength (crt only, < 0 = the shader's own). */
static bool theme_shader(const struct theme_game *g, char *out, size_t size, float *strength)
{
	const char *id = theme_get(g, "shader.id");
	const char *s = theme_get(g, "shader.strength");

	*strength = s ? (float)atof(s) : -1.0f;
	if (!id || user_filter(id) || !(valid_filter(id) || !strcmp(id, "crt")))
		return false;
	copy_text(out, size, id);
	return true;
}

/* Boot sequence: the core options that skip or show the console's own
 * start-up (BIOS logo), set at every launch from the user's setting. */
static const struct {
	const char *key;
	const char *on;
	const char *off;
	/* Files the start-up needs in the BIOS folder ("" = none). */
	const char *const needs[3];
} boot_options[] = {
	{ "pcsx_rearmed_show_bios_bootlogo", "enabled", "disabled", { "" } },
	{ "mgba_skip_bios", "OFF", "ON", { "" } },
	{ "gambatte_gb_bootloader", "enabled", "disabled", { "" } },
	{ "genesis_plus_gx_bios", "enabled", "disabled", { "" } },
	/* melonDS boots the console's menu only from the real BIOS and
	 * firmware; with its FreeBIOS that start-up never reaches the game
	 * (white screen, 2026-10-25 on the CubeXX with the boot screens on). */
	{ "melonds_boot_directly", "disabled", "enabled", { "bios7.bin", "bios9.bin", "firmware.bin" } },
	/* the same for melonDS-nuubOS on melonDS 1.x (melonDS DS options) */
	{ "melonds_boot_mode", "native", "direct", { "bios7.bin", "bios9.bin", "firmware.bin" } },
};

/* The console start-up for option i: wanted, and possible. */
static bool boot_option_on(size_t i, bool boot)
{
	char path[PATH_MAX];

	if (!boot)
		return false;
	for (size_t k = 0; k < 3 && boot_options[i].needs[k] && boot_options[i].needs[k][0]; k++) {
		snprintf(path, sizeof(path), BIOS_DIR "/%s", boot_options[i].needs[k]);
		if (!file_exists(path))
			return false;
	}
	return true;
}

/* Rewrites the boot keys of the user's core options file. */
static void apply_boot_options(const char *path, bool boot)
{
	char tmp[PATH_MAX + 8];
	char line[1024];
	bool done[sizeof(boot_options) / sizeof(boot_options[0])] = { false };
	FILE *in = fopen(path, "r");
	FILE *out;

	if (!in)
		return;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	out = fopen(tmp, "w");
	if (!out) {
		fclose(in);
		return;
	}
	while (fgets(line, sizeof(line), in)) {
		char key[128];
		size_t i;

		for (i = 0; i < sizeof(boot_options) / sizeof(boot_options[0]); i++)
			if (sscanf(line, " %127[^ =#] =", key) == 1 &&
			    !strcmp(key, boot_options[i].key))
				break;
		if (i == sizeof(boot_options) / sizeof(boot_options[0])) {
			fputs(line, out);
			continue;
		}
		if (!done[i])
			fprintf(out, "%s = \"%s\"\n", boot_options[i].key,
				boot_option_on(i, boot) ? boot_options[i].on : boot_options[i].off);
		done[i] = true;
	}
	for (size_t i = 0; i < sizeof(boot_options) / sizeof(boot_options[0]); i++)
		if (!done[i])
			fprintf(out, "%s = \"%s\"\n", boot_options[i].key,
				boot_option_on(i, boot) ? boot_options[i].on : boot_options[i].off);
	fclose(in);
	if (close_synced(out) != 0 || rename(tmp, path) != 0)
		unlink(tmp);
}

/* ------------------------------------------------------------------ */
/* RetroAchievements (EPIC-017)                                        */
/* ------------------------------------------------------------------ */

struct achievements {
	bool enabled;
	bool hardcore;
	bool offline;
	/* RAOfflineProxy is up for this session: RetroArch talks to it. */
	bool proxy;
	char username[64];
	char token[128];
};

static bool cfg_value_safe(const char *v)
{
	return strpbrk(v, "\"\\\r\n") == NULL;
}

static void load_achievements(const char *user, struct achievements *a)
{
	char path[PATH_MAX];
	char line[256];
	FILE *fp;

	memset(a, 0, sizeof(*a));
	a->offline = true;
	snprintf(path, sizeof(path), STATE_USERS "/%s/" ACHIEVEMENTS_FILE, user);
	fp = fopen(path, "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *eq;

		trim(line);
		if (!(eq = strchr(line, '=')))
			continue;
		*eq++ = '\0';
		if (!strcmp(line, "USERNAME"))
			copy_text(a->username, sizeof(a->username), eq);
		else if (!strcmp(line, "TOKEN"))
			copy_text(a->token, sizeof(a->token), eq);
		else if (!strcmp(line, "ENABLED"))
			a->enabled = !strcmp(eq, "1");
		else if (!strcmp(line, "HARDCORE"))
			a->hardcore = !strcmp(eq, "1");
		else if (!strcmp(line, "OFFLINE"))
			a->offline = !strcmp(eq, "1");
	}
	fclose(fp);
	if (!a->username[0] || !a->token[0] || !cfg_value_safe(a->username) ||
	    !cfg_value_safe(a->token))
		a->enabled = false;
}

/* ------------------------------------------------------------------ */
/* Offline achievements (RAOfflineProxy, GitHub #18)                    */
/* ------------------------------------------------------------------ */

/*
 * RAOfflineProxy (GPL-3.0, its own process) sits between RetroArch and
 * retroachievements.org for casual sessions of a user with Offline
 * Achievements on (default): online it forwards and caches each game's
 * data, offline it serves the cache and queues the unlocks, which it sends
 * (backdated) once the server answers again. Hardcore never goes through
 * it. Started at the first such launch and left running so the queue can
 * drain after the game; restarted for another user or new credentials,
 * stopped when not wanted. Its data (cache, queue, login) is the user's,
 * in STATE: /state/users/<id>/secrets/raofflineproxy. RetroArch's
 * credentials are in the session config only, so the proxy gets its own
 * root-only copy in /run.
 */
#define RAPROXY_PORT 47380
#define RAPROXY_RUN RUN_ROOT "/raproxy"
#define RAPROXY_CFG RAPROXY_RUN "/retroarch.cfg"

static pid_t raproxy_pid = -1;
static char raproxy_user[64];

static void raproxy_kill(pid_t pid)
{
	kill(pid, SIGTERM);
	for (int i = 0; i < 40 && waitpid(pid, NULL, WNOHANG) == 0; i++)
		usleep(50000);
	if (waitpid(pid, NULL, WNOHANG) == 0) {
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
	}
}

static void raproxy_stop(void)
{
	if (raproxy_pid > 0) {
		raproxy_kill(raproxy_pid);
		log_msg("emud: offline achievements proxy stopped");
	}
	raproxy_pid = -1;
	raproxy_user[0] = '\0';
	unlink(RAPROXY_RUN "/pid");
}

/* One left by an earlier nuubos-emud (restarted): its pid file. */
static void raproxy_stop_stale(void)
{
	char path[64], cmd[256] = "";
	FILE *fp = fopen(RAPROXY_RUN "/pid", "r");
	long pid = 0;
	size_t n;

	if (!fp)
		return;
	if (fscanf(fp, "%ld", &pid) != 1)
		pid = 0;
	fclose(fp);
	unlink(RAPROXY_RUN "/pid");
	snprintf(path, sizeof(path), "/proc/%ld/cmdline", pid);
	if (pid <= 1 || !(fp = fopen(path, "r")))
		return;
	n = fread(cmd, 1, sizeof(cmd) - 1, fp);
	fclose(fp);
	for (size_t i = 0; i < n; i++)
		if (!cmd[i])
			cmd[i] = ' ';
	cmd[n] = '\0';
	if (strstr(cmd, "raofflineproxy"))
		kill((pid_t)pid, SIGTERM);
}

static bool raproxy_listening(void)
{
	struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(RAPROXY_PORT) };
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	bool ok;

	if (fd < 0)
		return false;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ok = connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0;
	close(fd);
	return ok;
}

/* The proxy's port, open before the proxy is: Python takes 1.5 s to start on
 * the H700 and the first game after a start waited for it. Connections made
 * meanwhile wait in the queue; the proxy takes the socket over (its boot.py).
 * An earlier proxy may still be closing it. -1: no port. */
static int raproxy_port_open(void)
{
	struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(RAPROXY_PORT) };
	int one = 1;
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);

	if (fd < 0)
		return -1;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	for (int i = 0; i < 40; i++) {
		if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(fd, 32) == 0)
			return fd;
		if (errno != EADDRINUSE)
			break;
		usleep(50000);
	}
	close(fd);
	return -1;
}

/* The credentials file the proxy reads (root only); *changed when it was
 * different (a new login). */
static bool raproxy_write_cfg(const struct achievements *a, bool *changed)
{
	char text[512], old[512] = "";
	FILE *fp;
	size_t n;

	snprintf(text, sizeof(text),
		 "cheevos_enable = \"true\"\ncheevos_username = \"%s\"\ncheevos_token = \"%s\"\n"
		 "cheevos_hardcore_mode_enable = \"false\"\n", a->username, a->token);
	if ((fp = fopen(RAPROXY_CFG, "r"))) {
		n = fread(old, 1, sizeof(old) - 1, fp);
		old[n] = '\0';
		fclose(fp);
	}
	*changed = strcmp(old, text) != 0;
	if (!*changed)
		return true;
	if (mkdir(RAPROXY_RUN, 0700) != 0 && errno != EEXIST)
		return false;
	umask(077);
	fp = fopen(RAPROXY_CFG ".tmp", "w");
	umask(022);
	if (!fp)
		return false;
	fputs(text, fp);
	return fclose(fp) == 0 && rename(RAPROXY_CFG ".tmp", RAPROXY_CFG) == 0;
}

/* Up for this user's casual session, or stopped when not wanted. True when
 * RetroArch should talk to it. */
static bool raproxy_ensure(const char *user, const struct achievements *a)
{
	char dir[PATH_MAX], path[PATH_MAX], port[16];
	bool changed = false;
	FILE *fp;
	pid_t pid;
	int fd;

	if (raproxy_pid < 0)
		raproxy_stop_stale();
	if (!a->enabled || a->hardcore || !a->offline || access("/usr/bin/python3", X_OK) != 0) {
		raproxy_stop();
		unlink(RAPROXY_CFG);
		return false;
	}
	if (raproxy_pid > 0 && (strcmp(raproxy_user, user) || waitpid(raproxy_pid, NULL, WNOHANG) != 0))
		raproxy_stop();
	if (!raproxy_write_cfg(a, &changed)) {
		raproxy_stop();
		return false;
	}
	if (raproxy_pid > 0 && !changed && raproxy_listening())
		return true;
	raproxy_stop();
	snprintf(dir, sizeof(dir), STATE_USERS "/%s/secrets/raofflineproxy", user);
	if (mkdir_p(dir) != 0)
		return false;
	chmod(dir, 0700);
	/* Its own settings: this port, these credentials, never usage reports
	 * (the uploads are also taken out of the nuubOS build). */
	snprintf(path, sizeof(path), "%s/config.json", dir);
	if ((fp = fopen(path, "w"))) {
		fprintf(fp, "{\"proxy_host\": \"127.0.0.1\", \"proxy_port\": %d, \"retroarch_cfg\": \"%s\", "
			    "\"usage_report_url\": \"\", \"usage_stats_consent\": false}\n", RAPROXY_PORT, RAPROXY_CFG);
		fclose(fp);
	}
	fd = raproxy_port_open();
	if (fd < 0) {
		log_msg("emud: offline achievements proxy: port %d: %s, direct connection",
			RAPROXY_PORT, strerror(errno));
		return false;
	}
	snprintf(port, sizeof(port), "%d", fd);
	pid = fork_child();
	if (pid == 0) {
		int null = open("/dev/null", O_RDWR);

		setsid();
		if (null >= 0) {
			dup2(null, 0);
			dup2(null, 1);
			dup2(null, 2);
		}
		fcntl(fd, F_SETFD, 0);
		setenv("RAOFFLINEPROXY_LISTEN_FD", port, 1);
		/* Never in the way of the game. */
		setpriority(PRIO_PROCESS, 0, 10);
		setenv("RAOFFLINEPROXY_CONFIG_DIR", dir, 1);
		setenv("RAOFFLINEPROXY_RETROARCH_CFG", RAPROXY_CFG, 1);
		setenv("HOME", dir, 1);
		execl("/usr/bin/python3", "python3", "-m", "raofflineproxy.main", "run-service", (char *)NULL);
		_exit(127);
	}
	close(fd);
	if (pid < 0)
		return false;
	raproxy_pid = pid;
	copy_text(raproxy_user, sizeof(raproxy_user), user);
	if ((fp = fopen(RAPROXY_RUN "/pid", "w"))) {
		fprintf(fp, "%d\n", (int)pid);
		fclose(fp);
	}
	log_msg("emud: offline achievements proxy started for %s", user);
	return true;
}

/* ------------------------------------------------------------------ */
/* User RetroArch keys restored after a session                         */
/* ------------------------------------------------------------------ */

static void remember_key(const char *key);

/* A "key = "value"" line of a RetroArch config file; false without one. */
static bool cfg_value(const char *path, const char *key, char *out, size_t size)
{
	char line[1024];
	size_t klen = strlen(key);
	bool found = false;
	FILE *fp = fopen(path, "r");

	if (!fp)
		return false;
	while (fgets(line, sizeof(line), fp)) {
		char *p = line, *end;

		if (strncmp(p, key, klen) != 0)
			continue;
		p += klen;
		while (*p == ' ')
			p++;
		if (*p++ != '=')
			continue;
		while (*p == ' ')
			p++;
		if (*p == '"')
			p++;
		trim(p);
		if ((end = strrchr(p, '"')))
			*end = '\0';
		copy_text(out, size, p);
		found = true;
	}
	fclose(fp);
	return found;
}

/*
 * A preference of the session (user decision 2026-12-21: nuubOS's tested
 * defaults, but a change the user makes in the emulator wins; Reset
 * Emulator Settings is the way back): nuubOS's value, or the one the user
 * chose in RetroArch's menu (LEARNED_CFG) unless nuubOS's Game or System
 * Settings name one (explicit). learn_user_changes() keeps what the user
 * changes during the session.
 */
static void pref_key(FILE *fp, const char *key, const char *value, bool explicit)
{
	char learned[256];
	int n = session.pref_count;

	remember_key(key);
	if (!explicit && session.learned_cfg[0] && cfg_value(session.learned_cfg, key, learned, sizeof(learned)))
		value = learned;
	fprintf(fp, "%s = \"%s\"\n", key, value);
	for (int i = 0; i < n; i++)
		if (!strcmp(session.pref_key[i], key)) {
			copy_text(session.pref_value[i], sizeof(session.pref_value[i]), value);
			return;
		}
	if (n >= MAX_PREF_KEYS)
		return;
	copy_text(session.pref_key[n], sizeof(session.pref_key[n]), key);
	copy_text(session.pref_value[n], sizeof(session.pref_value[n]), value);
	session.pref_count++;
}

/* A key of LEARNED_CFG set to value (the file rewritten). */
static void learn_key(const char *key, const char *value)
{
	char tmp[PATH_MAX + 8], line[1024];
	size_t klen = strlen(key);
	bool done = false;
	FILE *in = fopen(session.learned_cfg, "r"), *out;

	snprintf(tmp, sizeof(tmp), "%s.tmp", session.learned_cfg);
	out = fopen(tmp, "w");
	if (!out) {
		if (in)
			fclose(in);
		return;
	}
	while (in && fgets(line, sizeof(line), in)) {
		const char *p = line + klen;

		if (!strncmp(line, key, klen) && (*p == ' ' || *p == '=')) {
			if (!done)
				fprintf(out, "%s = \"%s\"\n", key, value);
			done = true;
		} else {
			fputs(line, out);
		}
	}
	if (in)
		fclose(in);
	if (!done)
		fprintf(out, "%s = \"%s\"\n", key, value);
	if (close_synced(out) != 0 || rename(tmp, session.learned_cfg) != 0)
		unlink(tmp);
}

/* After RetroArch saved its configuration at exit: a preference it saved
 * with another value than the session gave was changed by the user in
 * RetroArch's menu, and wins from now on (pref_key). */
static void learn_user_changes(void)
{
	char saved[256];
	struct stat st;

	/* Only what RetroArch itself saved at its exit: not after a crash or
	 * a kill (the file still holds the user's values from before), never
	 * for a standalone emulator. */
	if (session.standalone || stat(session.ra_cfg, &st) != 0 ||
	    (st.st_mtim.tv_sec == session.ra_cfg_mtime.tv_sec &&
	     st.st_mtim.tv_nsec == session.ra_cfg_mtime.tv_nsec)) {
		session.pref_count = 0;
		return;
	}
	for (int i = 0; i < session.pref_count; i++) {
		if (!session.learned_cfg[0] || !session.ra_cfg[0] ||
		    !cfg_value(session.ra_cfg, session.pref_key[i], saved, sizeof(saved)) ||
		    !strcmp(saved, session.pref_value[i]))
			continue;
		learn_key(session.pref_key[i], saved);
		log_msg("emud: %s changed in RetroArch: %s -> %s", session.pref_key[i],
			session.pref_value[i], saved);
	}
	session.pref_count = 0;
}

static void free_restore(void)
{
	for (int i = 0; i < session.restore_count; i++)
		free(session.restore_value[i]);
	session.restore_count = 0;
}

/* Remember the user's value of key before the session overrides it. */
static void remember_key(const char *key)
{
	char line[1024];
	FILE *fp;
	size_t klen = strlen(key);
	int i;

	for (i = 0; i < session.restore_count; i++)
		if (!strcmp(session.restore_key[i], key))
			return;
	if (session.restore_count >= MAX_RESTORE_KEYS)
		return;
	i = session.restore_count++;
	copy_text(session.restore_key[i], sizeof(session.restore_key[i]), key);
	session.restore_value[i] = NULL;
	fp = fopen(session.ra_cfg, "r");
	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char *p = line;

		if (strncmp(p, key, klen) != 0)
			continue;
		p += klen;
		while (*p == ' ')
			p++;
		if (*p != '=')
			continue;
		free(session.restore_value[i]);
		session.restore_value[i] = strdup(line);
	}
	fclose(fp);
}

/* Put the remembered keys back into the user's retroarch.cfg. */
static void restore_user_keys(void)
{
	char tmp[PATH_MAX + 8];
	char line[2048];
	bool written[MAX_RESTORE_KEYS] = { false };
	FILE *in, *out;

	if (!session.restore_count || !session.ra_cfg[0])
		return;
	in = fopen(session.ra_cfg, "r");
	if (!in) {
		free_restore();
		return;
	}
	snprintf(tmp, sizeof(tmp), "%s.tmp", session.ra_cfg);
	out = fopen(tmp, "w");
	if (!out) {
		fclose(in);
		free_restore();
		return;
	}
	while (fgets(line, sizeof(line), in)) {
		int match = -1;

		for (int i = 0; i < session.restore_count && match < 0; i++) {
			size_t klen = strlen(session.restore_key[i]);
			const char *p = line + klen;

			if (strncmp(line, session.restore_key[i], klen) != 0)
				continue;
			while (*p == ' ')
				p++;
			if (*p == '=')
				match = i;
		}
		if (match < 0) {
			fputs(line, out);
		} else if (session.restore_value[match] && !written[match]) {
			fputs(session.restore_value[match], out);
			written[match] = true;
		}
	}
	fclose(in);
	if (close_synced(out) == 0 && rename(tmp, session.ra_cfg) == 0)
		log_msg("emud: restored %d user RetroArch keys", session.restore_count);
	else
		unlink(tmp);
	free_restore();
}

/* Shader preset of the session: one pass (.slangp with Vulkan). */
static int write_session_shader(const char *shader, float strength)
{
	const char *preset = session.vulkan ? SESSION_SHADER_VK : SESSION_SHADER;
	char tmp[PATH_MAX];
	FILE *fp;

	snprintf(tmp, sizeof(tmp), "%s.tmp", preset);
	fp = fopen(tmp, "w");
	int rc;

	if (!fp)
		return -1;
	fprintf(fp, "shaders = \"1\"\nshader0 = \"%s\"\nfilter_linear0 = \"false\"\n", shader);
	/* a theme's CRT strength (crt.glsl/.slang's scanline parameter) */
	if (strength >= 0.0f && strength <= 1.0f)
		fprintf(fp, "parameters = \"CRT_SCANLINES\"\nCRT_SCANLINES = \"%.2f\"\n", strength);
	rc = ferror(fp) ? -1 : 0;
	if (fclose(fp) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, preset) != 0)
		rc = -1;
	return rc;
}

/*
 * Vulkan for RetroArch (open item 4.12, user 2026-12-21: "Vulkan come
 * default ovunque", Home excepted): PanVK with nuubOS's Mesa patches
 * 0012/0013 draws Flycast faster than GL (Shenmue II 58 vs 54 fps) and
 * software cores the same. The cores whose renderer is GL only keep GL
 * (RetroArch would switch for them anyway, driver_switch_enable, after
 * a first Vulkan context).
 */
static bool has_gpu(void);

static bool vulkan_core(const char *core)
{
	static const char *const gl_only[] = {
		"mupen64plus_next_nuubos", "parallel_n64", "yabasanshiro_nuubos", NULL,
	};

	for (int i = 0; gl_only[i]; i++)
		if (!strcmp(core, gl_only[i]))
			return false;
	return has_gpu();
}

/* A console without a 3D GPU (Mini Flip): RetroArch draws with the CPU
 * (patch 0020, no shaders: its scaling is the sharp filter's) and RGUI is
 * its menu, the others need a GPU. */
#ifndef RENDER_NODE /* the test's own */
#define RENDER_NODE "/dev/dri/renderD128"
#endif
static bool has_gpu(void)
{
	return access(RENDER_NODE, F_OK) == 0;
}

/* nuubOS's presets for the core's driver: .glslp (GL), .slangp. */
static const char *default_shader_preset(bool vulkan)
{
	return vulkan ? DEFAULT_SHADER_PRESET_VK : DEFAULT_SHADER_PRESET;
}

/*
 * Picture presentation (A, B, I, L). Two independent per-game choices:
 * Aspect Ratio is the shape (o->aspect: core's own, 4:3, 16:9, full/stretch, or
 * square pixels); Scaling is the policy (o->scaling: the default fits
 * the screen, Smart, Integer always the floor factor, Integer Overscale
 * always the ceiling factor, or Off — no integer snapping at all, plain
 * aspect-fit). Without either override the game fills the screen at the
 * core's own aspect (nightly 3, Thiago + TraceFractal on Discord: the
 * integer margins wasted the small screens), through the sharp-shimmerless
 * shader so no pixel is uneven and nothing shimmers while scrolling; on
 * square panels tv_overscan() decides the default picture of the TV
 * systems as before (patch 0006 lives in the integer path, so they keep
 * it). Smart (the default until nightly 3) is whole vertical scale, width
 * from the aspect; content that would leave more than 12 % of the screen
 * unused (GBA or PSP on 640x480) is scaled to fit with its aspect instead
 * (RetroArch's Smart policy). The picture is
 * centred horizontally and, when lower than the screen, at the user's
 * Picture Position (top, center or bottom; RetroArch patch 0003 still
 * crops an overscaled picture evenly). Square Pixels (8:7 for a
 * 256-pixel-wide NES/SNES picture, GitHub #15) combines with any Scaling
 * choice too, and with the default Scaling it stays Smart (its point is
 * even pixels); with Smart, RetroArch patch 0014 lets it take
 * the next vertical factor when that crops at most 8 of the game's
 * pixels a side (SNES 3x on 720x720 = 768x672, 720 wide) — that allowance
 * is Smart-specific, Integer/Overscale use their own plain floor/ceiling
 * either way. RetroArch's own Crop Overscan (video_crop_overscan, every
 * core's standard RETRO_ENVIRONMENT_GET_OVERSCAN answer) is off: the whole
 * picture (Discord K1aus, nightly 5), the user's own change wins; with
 * Overscale always, or a core would crop twice. A bezel (only with both choices at their default) leaves
 * the picture as it is: RetroArch (patch 0010) draws it into the rest of
 * the screen from NUUBOS_RA_BEZEL (session.bezel_env); the CRT look
 * applies to TV systems (display.conf) unless the game has its own
 * filter. Returns the --set-shader argument ("" = none).
 */
/*
 * A shader preset the user saved in RetroArch (Quick Menu → Shaders →
 * Save; Discord 2026-12-11, a Dot Matrix shader reset after every game).
 * emud always passes --set-shader, which turns RetroArch's automatic
 * presets off, so such a preset was never loaded. User decision
 * 2026-12-12: it wins over nuubOS's filter unless the game or its system
 * has a Video Filter of its own; the Video Filter row then shows Custom
 * (filter_default=custom). Searched like RetroArch's automatic presets
 * (gfx/video_shader_parse.c, menu config folder, gl driver = .glslp):
 * config/<core>/<game>, config/<core>/<content folder>, config/<core>/<core>,
 * then config/global unless it is still nuubOS's seeded copy. CONTENT may
 * be NULL (a system's settings: core and global presets only).
 */
static bool same_content(const char *a, const char *b)
{
	char ba[4096], bb[4096];
	FILE *fa = fopen(a, "r");
	FILE *fb = fopen(b, "r");
	size_t na = 0, nb = 0;

	if (fa) {
		na = fread(ba, 1, sizeof(ba), fa);
		fclose(fa);
	}
	if (fb) {
		nb = fread(bb, 1, sizeof(bb), fb);
		fclose(fb);
	}
	return fa && fb && na == nb && !memcmp(ba, bb, na);
}

/* config/global.glslp (.slangp with Vulkan): nuubOS's default preset,
 * seeded once, so RetroArch's own Shaders menu starts from it; an
 * unchanged older seed is updated. */
static void seed_shader_preset(const char *ra_dir)
{
	char path[PATH_MAX];

	snprintf(path, sizeof(path), "%s/config/global.glslp", ra_dir);
	if (same_content(path, OLD_SHADER_PRESET))
		(void)unlink(path);
	(void)seed_file(DEFAULT_SHADER_PRESET, path);
	snprintf(path, sizeof(path), "%s/config/global.slangp", ra_dir);
	(void)seed_file(DEFAULT_SHADER_PRESET_VK, path);
}

/* A shader preset the user saved in RetroArch for the game, its folder,
 * the core or everything: .slangp (Vulkan driver) or .glslp (GL). */
static bool user_shader_preset_ext(const char *ra_dir, const char *core, const char *content,
				   bool vulkan, char *out, size_t size)
{
	char cname[128];
	char names[3][PATH_MAX];
	const char *ext = vulkan ? "slangp" : "glslp";
	int n = 0;

	core_dir_name(core, cname, sizeof(cname));
	if (content && content[0]) {
		const char *slash = strrchr(content, '/');

		content_base_name(content, names[n++], sizeof(names[0]));
		if (slash && slash != content) {
			char parent[PATH_MAX];
			const char *p;

			snprintf(parent, sizeof(parent), "%.*s", (int)(slash - content), content);
			p = strrchr(parent, '/');
			copy_text(names[n++], sizeof(names[0]), p ? p + 1 : parent);
		}
	}
	copy_text(names[n++], sizeof(names[0]), cname);
	seed_shader_preset(ra_dir); /* an old seed is never the user's */
	for (int i = 0; i < n; i++) {
		if (!names[i][0])
			continue;
		snprintf(out, size, "%s/config/%s/%s.%s", ra_dir, cname, names[i], ext);
		if (file_exists(out))
			return true;
	}
	snprintf(out, size, "%s/config/global.%s", ra_dir, ext);
	if (file_exists(out) && !same_content(out, default_shader_preset(vulkan)))
		return true;
	out[0] = '\0';
	return false;
}

/* The driver of a session of the core: Vulkan unless the core's renderer
 * is GL only, or the user has GLSL presets of their own and no slang one
 * (Vulkan cannot load them; the user's changes win, so their shader keeps
 * GL). GAME_SETTINGS runs without a session too. */
static bool session_wants_vulkan(const char *ra_dir, const char *core, const char *content)
{
	char path[PATH_MAX];

	if (!vulkan_core(core))
		return false;
	if (user_shader_preset_ext(ra_dir, core, content, true, path, sizeof(path)))
		return true;
	return !user_shader_preset_ext(ra_dir, core, content, false, path, sizeof(path));
}

/* The driver of a session: the game's Video Driver (Game Settings) if the
 * core can use Vulkan, else Auto: Vulkan for a game Video Filter (it beats
 * the user's presets, write_presentation), else session_wants_vulkan(). */
static bool session_vulkan(const char *ra_dir, const char *core, const char *content,
			   const char *video, const char *filter)
{
	if (!vulkan_core(core) || !strcmp(video, "gl"))
		return false;
	if (!strcmp(video, "vulkan"))
		return true;
	if (user_filter(filter)) {
		char path[PATH_MAX];

		return user_filter_file(filter, true, path, sizeof(path)) ||
		       !user_filter_file(filter, false, path, sizeof(path));
	}
	if (filter[0])
		return true;
	return session_wants_vulkan(ra_dir, core, content);
}

/* Game Settings offers a Video Driver: a RetroArch core that can use
 * Vulkan, or a bundled standalone emulator whose info file names its
 * default driver (nuubos_video_driver, "vulkan" or "gl"; its wrapper takes
 * the game's choice as NUUBOS_VIDEO). Not native PICO-8 or a user
 * emulator: their drivers are their own. */
static bool video_supported(const char *core)
{
	char path[PATH_MAX];

	if (native_core(core) || !has_gpu())
		return false;
	if (!strncmp(core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)) || standalone_core(core, path, sizeof(path))) {
		core_info_value(core, "nuubos_video_driver", path, sizeof(path));
		return !strcmp(path, "vulkan") || !strcmp(path, "gl");
	}
	return vulkan_core(core);
}

/* What Auto gives: a standalone emulator's own setting (its default as the
 * info file names it), else session_vulkan() with the Video Filter the
 * session will have. */
static const char *video_default(const char *ra_dir, const char *core, const char *content,
				 const char *filter)
{
	char path[PATH_MAX];

	if (!video_supported(core))
		return "";
	/* A user emulator's config folder is appdata/user_<id>, next to
	 * RetroArch's like a standalone emulator's appdata/<core>. */
	if (!strncmp(core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)) || standalone_core(core, path, sizeof(path))) {
		char setting[128];
		char *key;

		/* The emulator's own setting where the info file says
		 * (nuubos_video_setting = "<file in its config folder> <key>"),
		 * so Auto shows what the user chose in the emulator. */
		core_info_value(core, "nuubos_video_setting", setting, sizeof(setting));
		if ((key = strchr(setting, ' ')) && !strchr(setting, '/')) {
			char line[256];
			const char *slash = strrchr(ra_dir, '/');
			FILE *fp;

			*key++ = '\0';
			snprintf(path, sizeof(path), "%.*s/%s/%s",
				 slash ? (int)(slash - ra_dir) : 0, ra_dir, core, setting);
			if ((fp = fopen(path, "r"))) {
				const char *found = NULL;
				size_t klen = strlen(key);

				while (!found && fgets(line, sizeof(line), fp)) {
					char *v = line;

					if (strncmp(v, key, klen) || (v[klen] != ' ' && v[klen] != '='))
						continue;
					if (!(v = strchr(v, '=')))
						continue;
					for (char *c = v; *c; c++)
						*c = (char)toupper((unsigned char)*c);
					if (strstr(v, "VULKAN"))
						found = "vulkan";
					else if (strstr(v, "OPENGL") || strstr(v, "GLES"))
						found = "gl";
				}
				fclose(fp);
				if (found)
					return found;
			}
		}
		core_info_value(core, "nuubos_video_driver", path, sizeof(path));
		return !strcmp(path, "gl") ? "gl" : "vulkan";
	}
	return session_vulkan(ra_dir, core, content, "", filter) ? "vulkan" : "gl";
}

/* A shader preset of the user's for the driver the session will use. */
static bool user_shader_preset(const char *ra_dir, const char *core, const char *content,
			       const char *video, char *out, size_t size)
{
	return user_shader_preset_ext(ra_dir, core, content,
				      session_vulkan(ra_dir, core, content, video, ""), out, size);
}

/* The user's image (or RetroArch overlay .cfg) for RetroArch. */
static void write_user_overlay(FILE *fp, const char *path)
{
	static const char *const keys[][2] = {
		{ "input_overlay_enable", "true" }, { "input_overlay_opacity", "1.000000" },
		{ "input_overlay_hide_in_menu", "true" },
		{ "input_overlay_hide_when_gamepad_connected", "false" },
		{ "input_overlay_scale_landscape", "1.000000" },
		{ "input_overlay_aspect_adjust_landscape", "0.000000" },
		{ "input_overlay_x_separation_landscape", "0.000000" },
		{ "input_overlay_y_separation_landscape", "0.000000" },
		{ "input_overlay_x_offset_landscape", "0.000000" },
		{ "input_overlay_y_offset_landscape", "0.000000" },
		{ "input_overlay_auto_scale", "false" },
	};
	const char *cfg = path;

	if (strcmp(strrchr(path, '.'), ".cfg")) {
		FILE *out;

		cfg = SESSION_DIR "/bezel.cfg";
		if (!(out = fopen(cfg, "w")))
			return;
		fprintf(out, "overlays = 1\noverlay0_overlay = \"%s\"\n"
			     "overlay0_full_screen = true\noverlay0_descs = 0\n", path);
		if (fclose(out) != 0)
			return;
	}
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		remember_key(keys[i][0]);
		fprintf(fp, "%s = \"%s\"\n", keys[i][0], keys[i][1]);
	}
	remember_key("input_overlay");
	fprintf(fp, "input_overlay = \"%s\"\n", cfg);
}

/* The user's image as the only bezel part (write_theme_bezel()). */
static bool write_user_bezel(const char *path, const char *out)
{
	unsigned w, h;
	FILE *fp;

	if (!screen_size(&w, &h) || !(fp = fopen(out, "w")))
		return false;
	/* Black where the image lets through, as with RetroArch. */
	fprintf(fp, "matte solid 0 0 0\nfull %.4f %s\n", (double)w / h, path);
	return fclose(fp) == 0;
}

static const char *write_presentation(FILE *fp, const struct game_overrides *o,
				      const char *ra_dir)
{
	char user_preset[PATH_MAX];
	static char shader[PATH_MAX];
	static struct theme_game theme;
	char theme_filter[16] = "";
	float theme_strength = -1.0f;
	const char *filter;
	struct game_overrides fallback;
	/* Always nuubOS's: the axis and Picture Position. The others are
	 * preferences (pref_key). */
	static const char *const keys[] = {
		"video_scale_integer_axis",
		"video_viewport_bias_x", "video_viewport_bias_y",
		"video_viewport_bias_portrait_x", "video_viewport_bias_portrait_y", NULL,
	};
	char number[16];
	char screen[16];
	bool crt;
	bool bezel = false;
	bool overlay = false;
	char own_bezel[PATH_MAX] = "";
	bool custom = false;
	bool integer = true;
	int index = 22; /* the core's aspect */
	const char *scaling = "2"; /* VIDEO_SCALE_INTEGER_SCALING_SMART */
	const char *bias_y = !strcmp(session.settings.position, "top") ? "0.000000"
			   : !strcmp(session.settings.position, "bottom") ? "1.000000"
			   : "0.500000";

	for (int i = 0; keys[i]; i++)
		remember_key(keys[i]);
	/* A preset of the user's gone from the card, or for the other driver:
	 * as if no filter was chosen. */
	if (user_filter(o->filter) &&
	    (!has_gpu() || !user_filter_file(o->filter, session.vulkan, user_preset, sizeof(user_preset)) ||
	     !user_filter_ready(user_preset, sizeof(user_preset), session.vulkan))) {
		log_msg("emud: no shader for %s here", o->filter);
		fallback = *o;
		fallback.filter[0] = '\0';
		o = &fallback;
	}
	filter = o->filter;
	system_screen(session.system, screen, sizeof(screen));
	crt = session.settings.crt && !strcmp(screen, "crt") && !o->filter[0];
	/* The theme's shader stands in for nuubOS's default one only: never
	 * over the game's or system's Video Filter, the user's RetroArch
	 * preset or the CRT look of the TV systems. */
	load_theme_game(session.user, session.system, &theme);
	if (!o->filter[0] && !crt &&
	    theme_shader(&theme, theme_filter, sizeof(theme_filter), &theme_strength) &&
	    !user_shader_preset(ra_dir, session.core, session.content, o->video,
				user_preset, sizeof(user_preset))) {
		if (!strcmp(theme_filter, "crt"))
			crt = true;
		else
			filter = theme_filter;
	}

	/* Shape. */
	session.pixel_crop = !strcmp(o->aspect, "square");
	if (session.pixel_crop)
		index = 21; /* square pixels */
	else if (!strcmp(o->aspect, "4:3"))
		index = 0;
	else if (!strcmp(o->aspect, "16:9"))
		index = 1;
	else if (!strcmp(o->aspect, "full"))
		index = 24;
	/* else "core" or unset: index stays 22, the core's own aspect. */

	/* Scaling policy. Overscale already crops a little of the picture to
	 * reach a bigger integer factor. */
	if (!strcmp(o->scaling, "integer")) {
		scaling = "0"; /* VIDEO_SCALE_INTEGER_SCALING_UNDERSCALE */
	} else if (!strcmp(o->scaling, "overscale")) {
		scaling = "1"; /* VIDEO_SCALE_INTEGER_SCALING_OVERSCALE */
	} else if (!strcmp(o->scaling, "off")) {
		integer = false;
	} else if (!o->scaling[0] && !session.pixel_crop &&
		   tv_overscan(session.system, o) < 0) {
		integer = false; /* the default: fit the screen */
	}

	if (!strcmp(o->bezel, "on"))
		bezel = true;
	else if (strcmp(o->bezel, "off") && !o->aspect[0] && !o->scaling[0] && session.settings.bezels)
		bezel = true;
	/* The user's own image: RetroArch's overlay, over the picture too (a
	 * grid) and with any shape and scaling. A standalone emulator and a
	 * console without a GPU draw it as a theme's full image, around the
	 * picture. */
	if (user_filter(o->bezel)) {
		overlay = has_gpu() && !session.standalone;
		if (user_bezel_file(o->bezel, overlay, own_bezel, sizeof(own_bezel)))
			bezel = !overlay;
		else {
			log_msg("emud: no bezel for %s here", o->bezel);
			own_bezel[0] = '\0';
		}
	}
	if (own_bezel[0] && strcmp(strrchr(own_bezel, '.'), ".cfg")) {
		(void)mkdir_p(SESSION_DIR);
		(void)unlink(SESSION_DIR "/bezel.png");
		if (symlink(own_bezel, SESSION_DIR "/bezel.png") != 0)
			own_bezel[0] = '\0';
		else
			copy_text(own_bezel, sizeof(own_bezel), SESSION_DIR "/bezel.png");
	}
	if (own_bezel[0] && overlay)
		write_user_overlay(fp, own_bezel);

	/* Shape, scaling and filter: nuubOS's choice when the Game or System
	 * Settings name one, else the user's change in RetroArch, else
	 * nuubOS's default (pref_key). */
	snprintf(number, sizeof(number), "%d", index);
	pref_key(fp, "aspect_ratio_index", number, o->aspect[0]);
	pref_key(fp, "video_scale_integer", integer ? "true" : "false", o->scaling[0] || session.pixel_crop);
	pref_key(fp, "video_scale_integer_scaling", scaling, o->scaling[0] || session.pixel_crop);
	pref_key(fp, "video_crop_overscan", "false", !strcmp(o->scaling, "overscale"));
	pref_key(fp, "video_smooth", !strcmp(filter, "smooth") ? "true" : "false", o->filter[0]);
	fprintf(fp,
		"video_scale_integer_axis = \"0\"\n"
		"video_viewport_bias_x = \"0.500000\"\n"
		"video_viewport_bias_y = \"%s\"\n"
		"video_viewport_bias_portrait_x = \"0.500000\"\n"
		"video_viewport_bias_portrait_y = \"%s\"\n",
		bias_y, bias_y);

	shader[0] = '\0';
	session.bezel_env[0] = '\0';
	session.bezel_console[0] = '\0';
	session.filter_env[0] = '\0';
	session.bezel_theme = false;
	(void)unlink(SESSION_BEZEL);
	if (bezel) {
		char icon[PATH_MAX];
		struct mood_colours mood;
		float rgb[3];

		system_colour(session.system, rgb);
		mood_colours(&mood);
		snprintf(icon, sizeof(icon), SYSTEM_ICONS "/%s.png", session.system);
		if (!file_exists(icon))
			copy_text(icon, sizeof(icon), "-");
		snprintf(session.bezel_env, sizeof(session.bezel_env),
			 "%.3f %.3f %.3f %d %s " SHADER_DIR "/bezel-logo.png "
			 "%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
			 rgb[0], rgb[1], rgb[2], !strcmp(screen, "lcd") ? 1 : 0, icon,
			 mood.background[0], mood.background[1], mood.background[2],
			 mood.text[0], mood.text[1], mood.text[2],
			 mood.accent[0], mood.accent[1], mood.accent[2]);
		console_bezel(session.system, session.bezel_console, sizeof(session.bezel_console));
		/* the theme's bezel parts over (or instead of) nuubOS's (0019) */
		session.bezel_theme = own_bezel[0] ? write_user_bezel(own_bezel, SESSION_BEZEL) :
						     write_theme_bezel(&theme, SESSION_BEZEL);
	}
	/* One CRT strength everywhere, HDMI below 720 lines too: the stronger
	 * 0.55 used there since 2026-10-17 answered scanlines that were missing
	 * because crt.glsl dropped them at exactly 2x (user, 2026-10-24: 0.25 at
	 * 540 lines "ora meglio decisamente"). */
	if (user_filter(filter)) {
		copy_text(shader, sizeof(shader), user_preset);
		custom = true;
	} else if (!o->filter[0] && user_shader_preset(ra_dir, session.core, session.content, o->video,
						 user_preset, sizeof(user_preset))) {
		log_msg("emud: the user's RetroArch shader preset %s", user_preset);
		copy_text(shader, sizeof(shader), user_preset);
		custom = true;
	} else if (crt) {
		if (write_session_shader(session.vulkan ? SHADER_DIR "/crt.slang"
							: SHADER_DIR "/crt.glsl",
					 theme_filter[0] ? theme_strength : -1.0f) == 0)
			copy_text(shader, sizeof(shader),
				  session.vulkan ? SESSION_SHADER_VK : SESSION_SHADER);
	} else if (!filter[0] || !strcmp(filter, "sharp")) {
		copy_text(shader, sizeof(shader), default_shader_preset(session.vulkan));
	} else if (!strcmp(filter, "grid")) {
		/* LCD Grid: the sharp filter with a faint pixel grid (nightly 3). */
		copy_text(shader, sizeof(shader), session.vulkan ? SHADER_DIR "/lcd-grid.slangp"
								 : SHADER_DIR "/lcd-grid.glslp");
	}
	if (!has_gpu()) {
		shader[0] = '\0';
		custom = false;
		if (crt)
			snprintf(session.filter_env, sizeof(session.filter_env), "crt %.2f",
				 theme_filter[0] && theme_strength >= 0.0f && theme_strength <= 1.0f ? theme_strength : 0.25f);
		else if (!strcmp(filter, "grid"))
			copy_text(session.filter_env, sizeof(session.filter_env), "grid");
	}
	pref_key(fp, "video_shader_enable", shader[0] ? "true" : "false", o->filter[0] || crt || custom);
	copy_text(session.picture_aspect, sizeof(session.picture_aspect), o->aspect[0] ? o->aspect : "core");
	/* On a square panel a TV system's default is "integer" here only for
	 * RetroArch's patch 0006, which fits it to the width (tv_overscan). */
	session.picture_integer = integer && (o->scaling[0] || session.pixel_crop);
	snprintf(session.picture_explicit, sizeof(session.picture_explicit), "%s%s%s",
		 o->aspect[0] ? "aspect," : "", o->scaling[0] || session.pixel_crop ? "integer," : "",
		 o->filter[0] || crt || custom ? "filter," : "");
	copy_text(session.video, sizeof(session.video), o->video);
	copy_text(session.picture_filter, sizeof(session.picture_filter),
		  custom ? "custom" :
		  crt ? "crt" : filter[0] ? filter : "sharp");
	return shader;
}

/* Achievements, appended to the session config. */
static void write_session_overrides(FILE *fp, const struct achievements *a)
{
	/* The token is written for every session of a logged-in user and
	 * removed from the user's file afterwards: USERDATA is exFAT and has
	 * no permissions, the token lives only in STATE. */
	remember_key("cheevos_enable");
	remember_key("cheevos_username");
	remember_key("cheevos_token");
	remember_key("cheevos_password");
	remember_key("cheevos_hardcore_mode_enable");
	remember_key("cheevos_custom_host");
	if (a->enabled) {
		fprintf(fp,
			"cheevos_enable = \"true\"\n"
			"cheevos_username = \"%s\"\n"
			"cheevos_token = \"%s\"\n"
			"cheevos_password = \"\"\n"
			"cheevos_hardcore_mode_enable = \"%s\"\n",
			a->username, a->token, a->hardcore ? "true" : "false");
		/* Offline achievements: through the local proxy (casual only). */
		if (a->proxy && !a->hardcore)
			fprintf(fp, "cheevos_custom_host = \"127.0.0.1:%d\"\n", RAPROXY_PORT);
		else
			fprintf(fp, "cheevos_custom_host = \"\"\n");
	} else {
		fprintf(fp, "cheevos_enable = \"false\"\n"
			    "cheevos_token = \"\"\n"
			    "cheevos_password = \"\"\n");
	}
}

/* Netplay: the user's nuubOS name, the local network only (no public
 * lobby, relay or UPnP), the default port, everyone plays. */
static void write_session_netplay(FILE *fp)
{
	static const char *const keys[] = {
		"netplay_nickname", "netplay_public_announce", "netplay_use_mitm_server",
		"netplay_nat_traversal", "netplay_start_as_spectator", "netplay_password",
		"netplay_spectate_password", "netplay_ip_port", NULL,
	};
	char path[PATH_MAX];
	char line[256];
	char nick[32] = "nuubOS";
	FILE *profile;

	snprintf(path, sizeof(path), STATE_USERS "/%s/" PROFILE_FILE, session.user);
	if ((profile = fopen(path, "r"))) {
		while (fgets(line, sizeof(line), profile)) {
			trim(line);
			if (strncmp(line, "USER_NAME=", 10) || !line[10] || !cfg_value_safe(line + 10))
				continue;
			copy_text(nick, sizeof(nick), line + 10);
			/* A name cut to RetroArch's 31 bytes never ends in half a
			 * UTF-8 character. */
			if (strlen(line + 10) >= sizeof(nick)) {
				size_t n = strlen(nick);

				while (n > 0 && ((unsigned char)nick[n - 1] & 0xc0) == 0x80)
					n--;
				if (n > 0 && ((unsigned char)nick[n - 1] & 0xc0) == 0xc0)
					n--;
				nick[n] = '\0';
			}
		}
		fclose(profile);
	}
	for (int i = 0; keys[i]; i++)
		remember_key(keys[i]);
	fprintf(fp,
		"netplay_nickname = \"%s\"\n"
		"netplay_public_announce = \"false\"\n"
		"netplay_use_mitm_server = \"false\"\n"
		"netplay_nat_traversal = \"false\"\n"
		"netplay_start_as_spectator = \"false\"\n"
		"netplay_password = \"\"\n"
		"netplay_spectate_password = \"\"\n"
		"netplay_ip_port = \"%d\"\n",
		nick, NETPLAY_PORT);
}

/* ------------------------------------------------------------------ */
/* RetroArch session                                                   */
/* ------------------------------------------------------------------ */

static void ra_command(const char *fmt, ...)
{
	char line[256];
	va_list ap;
	int n;

	if (session.stdin_fd < 0)
		return;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	if ((size_t)n > sizeof(line) - 2)
		n = (int)sizeof(line) - 2;
	line[n++] = '\n';
	if (write(session.stdin_fd, line, (size_t)n) != n)
		log_msg("emud: command to RetroArch failed: %s", strerror(errno));
}

/* RetroArch's state file names: <base>.state, .stateN, .state.auto. */
static void state_path(const char *base, int slot, char *out, size_t size)
{
	if (slot == AUTO_SLOT)
		snprintf(out, size, "%s.state.auto", base);
	else if (slot == 0)
		snprintf(out, size, "%s.state", base);
	else
		snprintf(out, size, "%s.state%d", base, slot);
}

static void state_file_name(int slot, char *out, size_t size)
{
	state_path(session.state_base, slot, out, size);
}

/* Modification time of a state, -1 when there is none. */
static long long state_mtime(const char *base, int slot)
{
	char path[PATH_MAX];
	struct stat st;

	state_path(base, slot, path, sizeof(path));
	if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
		return -1;
	return (long long)st.st_mtime;
}

/* ---- Which emulator wrote a state ----
 * RetroArch patch 0024 writes the core's id (NUUBOS_STATE_CORE) in the first
 * block of a state, so it travels with the file. A standalone emulator's
 * states are known by their first bytes (nuubos_state_magic), or because they
 * are not RetroArch's. "" = not known (an older state, another console's):
 * treated as the current emulator's, as before 1.1. */
struct state_owners {
	char libretro[64];	/* the system's only libretro core, else "" */
	char standalone[64];	/* its first standalone emulator, else "" */
	char magic[16];		/* the first bytes of its states, "" = not declared */
};

static bool valid_core_id(const char *id)
{
	size_t n = strlen(id);

	return n > 0 && n < 64 &&
	       strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-+") == n;
}

static void state_owners_of(const char *system, struct state_owners *o)
{
	char cores[512], exe[PATH_MAX], *item, *save = NULL;
	int libretro = 0;

	memset(o, 0, sizeof(*o));
	available_cores(system, cores, sizeof(cores));
	for (item = strtok_r(cores, ",", &save); item; item = strtok_r(NULL, ",", &save)) {
		if (native_core(item) || !strncmp(item, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)))
			continue;
		if (!standalone_core(item, exe, sizeof(exe))) {
			if (!libretro++)
				copy_text(o->libretro, sizeof(o->libretro), item);
		} else if (!o->standalone[0]) {
			copy_text(o->standalone, sizeof(o->standalone), item);
			core_info_value(item, "nuubos_state_magic", o->magic, sizeof(o->magic));
		}
	}
	if (libretro != 1)
		o->libretro[0] = '\0';
}

/* The id of the emulator that wrote the state at path, "" = not known. */
static void state_core(const struct state_owners *o, const char *path, char *out, size_t size)
{
	unsigned char raw[1024], plain[8 + 8 + 64];
	const unsigned char *head = raw;
	char id[64];
	size_t n, have, len;
	FILE *fp = fopen(path, "r");

	out[0] = '\0';
	if (!fp)
		return;
	setvbuf(fp, NULL, _IONBF, 0);
	have = n = fread(raw, 1, sizeof(raw), fp);
	fclose(fp);
	if (n < 8)
		return;
	/* RetroArch's compressed file: a header of 20 bytes, then chunks, each
	 * its size (4 bytes) and a zlib stream. */
	if (!memcmp(raw, "#RZIPv", 6)) {
		z_stream z = { 0 };

		if (n <= 24 || inflateInit(&z) != Z_OK)
			return;
		z.next_in = raw + 24;
		z.avail_in = (uInt)(n - 24);
		z.next_out = plain;
		z.avail_out = sizeof(plain);
		(void)inflate(&z, Z_SYNC_FLUSH);
		have = sizeof(plain) - z.avail_out;
		inflateEnd(&z);
		head = plain;
	}
	if (have >= 8 && !memcmp(head, "RASTATE", 7)) {
		if (have >= 16 && !memcmp(head + 8, "NCOR", 4)) {
			len = head[12] | (size_t)head[13] << 8 | (size_t)head[14] << 16 |
			      (size_t)head[15] << 24;
			if (len && len < sizeof(id) && 16 + len <= have) {
				memcpy(id, head + 16, len);
				id[len] = '\0';
				if (valid_core_id(id))
					copy_text(out, size, renamed_core(id));
			}
		}
		if (!out[0])
			copy_text(out, size, o->libretro);
	} else if (head == raw && o->standalone[0] &&
		   (!o->magic[0] || !strncmp((const char *)raw, o->magic, strlen(o->magic)))) {
		copy_text(out, size, o->standalone);
	}
}

/* The same emulator: a core and our patched build of it (_nuubos) read each
 * other's states. */
static bool same_emulator(const char *a, const char *b)
{
	static const char ours[] = "_nuubos";
	size_t la = strlen(a), lb = strlen(b), n = sizeof(ours) - 1;

	if (la > n && !strcmp(a + la - n, ours))
		la -= n;
	if (lb > n && !strcmp(b + lb - n, ours))
		lb -= n;
	return la == lb && !strncmp(a, b, la);
}

/* The state of a slot was written by another emulator than core (theirs =
 * its id, may be NULL). */
static bool foreign_state(const struct state_owners *o, const char *base, int slot,
			  const char *core, char *theirs, size_t size)
{
	char path[PATH_MAX], id[64];

	state_path(base, slot, path, sizeof(path));
	state_core(o, path, id, sizeof(id));
	if (theirs)
		copy_text(theirs, size, id);
	return id[0] && !same_emulator(id, core);
}

/* The automatic state has one name for every emulator of the system: the one
 * of an emulator not in use waits as <base>.state.auto.<its id>. */
#define MAX_PARKED 8
static int parked_autos(const char *base, char ids[MAX_PARKED][64])
{
	char dir[PATH_MAX], prefix[NAME_MAX + 16];
	const char *name = strrchr(base, '/');
	struct dirent *e;
	size_t plen;
	DIR *d;
	int n = 0;

	if (!name || snprintf(prefix, sizeof(prefix), "%s.state.auto.", name + 1) >= (int)sizeof(prefix))
		return 0;
	plen = strlen(prefix);
	snprintf(dir, sizeof(dir), "%.*s", (int)(name - base), base);
	d = opendir(dir);
	while (d && n < MAX_PARKED && (e = readdir(d)) != NULL)
		/* The pictures have a dot more, not valid in an id. */
		if (!strncmp(e->d_name, prefix, plen) && valid_core_id(e->d_name + plen) &&
		    strcmp(e->d_name + plen, "png") && strcmp(e->d_name + plen, "tmp"))
			copy_text(ids[n++], 64, e->d_name + plen);
	if (d)
		closedir(d);
	return n;
}

static void parked_path(const char *base, const char *id, char *out, size_t size)
{
	snprintf(out, size, "%s.state.auto.%s", base, id);
}

/* A state and its picture under another name. */
static bool move_state(const char *from, const char *to)
{
	char a[PATH_MAX + 8], b[PATH_MAX + 8];

	if (rename(from, to) != 0) {
		log_msg("emud: %s: %s", to, strerror(errno));
		return false;
	}
	snprintf(a, sizeof(a), "%s.png", from);
	snprintf(b, sizeof(b), "%s.png", to);
	if (rename(a, b) != 0)
		(void)unlink(b);
	return true;
}

/* Before a game starts with core: another emulator's automatic state steps
 * aside (this session's would overwrite it) and core's own comes back. */
static void swap_auto(const struct state_owners *o, const char *base, const char *core)
{
	char path[PATH_MAX], other[PATH_MAX], id[64], ids[MAX_PARKED][64];
	int n;

	state_path(base, AUTO_SLOT, path, sizeof(path));
	if (state_mtime(base, AUTO_SLOT) >= 0 &&
	    foreign_state(o, base, AUTO_SLOT, core, id, sizeof(id))) {
		parked_path(base, id, other, sizeof(other));
		if (!move_state(path, other))
			return;
		log_msg("emud: the automatic state of %s kept aside", id);
	}
	n = parked_autos(base, ids);
	for (int i = 0; i < n; i++) {
		struct stat st;

		if (!same_emulator(ids[i], core))
			continue;
		parked_path(base, ids[i], other, sizeof(other));
		/* Both there (two synced consoles): the newer one. */
		if (stat(other, &st) == 0 && (long long)st.st_mtime > state_mtime(base, AUTO_SLOT))
			(void)move_state(other, path);
	}
}

/* core has a state of its own (or one not known to be another's). */
static bool has_own_state(const struct state_owners *o, const char *base, int slots, const char *core)
{
	char ids[MAX_PARKED][64];
	int n;

	for (int slot = AUTO_SLOT; slot < slots; slot++)
		if (state_mtime(base, slot) >= 0 && !foreign_state(o, base, slot, core, NULL, 0))
			return true;
	n = parked_autos(base, ids);
	for (int i = 0; i < n; i++)
		if (same_emulator(ids[i], core))
			return true;
	return false;
}

/* The most recent state (a slot or AUTO_SLOT) that is not another
 * emulator's, NO_STATE when none; the most recent numbered slot of those in
 * *manual (none: the first empty one, else 0). core NULL = anyone's. */
#define NO_STATE -2
static int newest_state(const struct state_owners *o, const char *base, int slots,
			const char *core, int *manual)
{
	long long best = -1;
	long long best_manual = -1;
	int newest = NO_STATE;
	int empty = -1;

	*manual = 0;
	for (int slot = AUTO_SLOT; slot < slots; slot++) {
		long long t = state_mtime(base, slot);

		if (t < 0) {
			if (slot != AUTO_SLOT && empty < 0)
				empty = slot;
			continue;
		}
		/* The file is read only when it could be the one. */
		if (t <= best && (slot == AUTO_SLOT || t <= best_manual))
			continue;
		if (core && foreign_state(o, base, slot, core, NULL, 0))
			continue;
		if (t > best) {
			best = t;
			newest = slot;
		}
		if (slot != AUTO_SLOT && t > best_manual) {
			best_manual = t;
			*manual = slot;
		}
	}
	if (best_manual < 0 && empty >= 0)
		*manual = empty;
	return newest;
}

/* The newest save of the game's own (its memory card or battery: <name>.srm,
 * .sav, .mcr, ...), -1 when there is none. Clock files change by themselves. */
static long long battery_mtime(const char *dir, const char *name)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	size_t n = strlen(name);
	long long best = -1;

	while (d && (e = readdir(d)) != NULL) {
		char path[PATH_MAX];
		struct stat st;

		if (strncmp(e->d_name, name, n) || e->d_name[n] != '.' ||
		    strchr(e->d_name + n + 1, '.') || !strcasecmp(e->d_name + n, ".rtc") ||
		    snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path) ||
		    stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0)
			continue;
		if ((long long)st.st_mtime > best)
			best = (long long)st.st_mtime;
	}
	if (d)
		closedir(d);
	return best;
}
/* A state is written up to this long after the save it belongs to, or before
 * it (RetroArch writes both at the exit). */
#define BATTERY_NEWER_S 120

/* Where the next save goes: the selected slot, or with rotation the slot
 * after it once it holds a state (wrapping to 0 after the last), passing over
 * those of another emulator unless all are. */
static int save_target(void)
{
	struct state_owners o;
	int slots = session.settings.slots;

	if (!session.settings.slot_rotation || state_mtime(session.state_base, session.slot) < 0)
		return session.slot;
	state_owners_of(session.system, &o);
	for (int i = 1; i <= slots; i++) {
		int slot = (session.slot + i) % slots;

		if (state_mtime(session.state_base, slot) < 0 ||
		    !foreign_state(&o, session.state_base, slot, session.core, NULL, 0))
			return slot;
	}
	return (session.slot + 1) % slots;
}

/* Saves into save_target() and selects that slot. */
static bool begin_save(int slot, bool quiet);
static bool save_next(bool quiet)
{
	int target = save_target();

	if (!begin_save(target, quiet))
		return false;
	session.slot = target;
	return true;
}

static void stop_watch(void)
{
	if (session.inotify_fd >= 0)
		close(session.inotify_fd);
	session.inotify_fd = -1;
	session.inotify_wd = -1;
}

static void finish_power_wait(void);
static void finish_screenshot(bool ok);
static void request_quit(void);

static void finish_pending(bool ok)
{
	enum pending_kind kind = session.pending;
	int slot = session.pending_slot;
	bool quiet = session.pending_quiet;

	session.pending = PENDING_NONE;
	stop_watch();
	if (!quiet) {
		if (kind == PENDING_SAVE)
			notify_state(ok ? "game.state.saved" : "game.state.failed",
				     slot, ok ? NULL : "save");
		else if (kind == PENDING_LOAD)
			notify_state(ok ? "game.state.loaded" : "game.state.failed",
				     slot, ok ? NULL : "load");
	}
	if (kind == PENDING_LOAD && ok)
		game_cpu_grace(GAME_CPU_GRACE_MS);
	if (kind == PENDING_SAVE)
		log_msg("emud: save slot %d %s", slot, ok ? "written" : "failed");
	finish_power_wait();
	if (session.quit_requested)
		request_quit();
	notify_subscribers();
}

static bool begin_save(int slot, bool quiet)
{
	char path[PATH_MAX];

	if (session.state != SESSION_RUNNING || session.pending != PENDING_NONE)
		return false;
	state_file_name(slot, path, sizeof(path));
	session.inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (session.inotify_fd >= 0)
		session.inotify_wd = inotify_add_watch(session.inotify_fd,
						       session.states_dir,
						       IN_CLOSE_WRITE | IN_MOVED_TO);
	if (session.inotify_fd < 0 || session.inotify_wd < 0) {
		stop_watch();
		return false;
	}
	copy_text(session.pending_name, sizeof(session.pending_name),
		  strrchr(path, '/') + 1);
	session.pending = PENDING_SAVE;
	session.pending_slot = slot;
	session.pending_quiet = quiet;
	session.pending_replied = false;
	session.pending_deadline_ms = monotonic_ms() + SAVE_TIMEOUT_MS;
	ra_command("SAVE_STATE_SLOT %d", slot);
	notify_subscribers();
	return true;
}

static void begin_load(int slot)
{
	char path[PATH_MAX], theirs[64];
	struct state_owners owners;

	state_file_name(slot, path, sizeof(path));
	if (!file_exists(path)) {
		notify_state("game.state.empty", slot, NULL);
		return;
	}
	/* Another emulator's: it opens from Start Game, with that emulator. */
	state_owners_of(session.system, &owners);
	if (foreign_state(&owners, session.state_base, slot, session.core, theirs, sizeof(theirs))) {
		log_msg("emud: slot %d is a state of %s", slot, theirs);
		notify_state("game.state.failed", slot, "load");
		return;
	}
	session.pending = PENDING_LOAD;
	session.pending_slot = slot;
	session.pending_quiet = false;
	session.pending_replied = false;
	session.pending_deadline_ms = monotonic_ms() + SAVE_TIMEOUT_MS;
	ra_command("LOAD_STATE_SLOT %d", slot);
	notify_subscribers();
}

static void handle_ra_reply(char *line)
{
	int slot;
	char result[16];

	if (sscanf(line, "SAVE_STATE_SLOT %d %15s", &slot, result) == 2) {
		if (session.pending != PENDING_SAVE || slot != session.pending_slot)
			return;
		if (strcmp(result, "OK") != 0)
			finish_pending(false);
		else
			session.pending_replied = true;
		return;
	}
	if (sscanf(line, "LOAD_STATE_SLOT %d %15s", &slot, result) == 2) {
		if (session.pending == PENDING_LOAD && slot == session.pending_slot)
			finish_pending(strcmp(result, "OK") == 0);
		return;
	}
	if (!strcmp(line, "SAVE_FAILED")) {
		/* RetroArch patch 0021: the old save is still there. */
		log_msg("emud: retroarch could not write a save");
		notify_no_saving();
		return;
	}
	if (!strcmp(line, "CHEATS_LOAD FAILED") || !strcmp(line, "NETPLAY_STOP FAILED") ||
	    !strcmp(line, "SET_CORE_OPTION FAILED")) {
		log_msg("emud: retroarch refused %s", line);
		return;
	}
	if (!strncmp(line, "NETPLAY ", 8)) {
		/* Netplay state (RetroArch patch 0008). */
		const char *ev = line + 8;
		const char *nick = strchr(ev, ' ');

		nick = nick ? nick + 1 : "";
		if (!strcmp(ev, "hosting")) {
			session.netplay = NET_HOST;
			session.net_peers = 0;
			session.net_peer[0] = '\0';
		} else if (!strncmp(ev, "joined", 6)) {
			session.net_peers++;
			copy_text(session.net_peer, sizeof(session.net_peer), nick);
		} else if (!strncmp(ev, "left", 4)) {
			if (session.net_peers > 0)
				session.net_peers--;
		} else if (!strncmp(ev, "connected", 9)) {
			session.netplay = NET_CLIENT;
			session.net_peers = 1;
			copy_text(session.net_peer, sizeof(session.net_peer), nick);
		} else if (!strcmp(ev, "disconnected") && session.netplay == NET_CLIENT) {
			session.netplay = NET_OFF;
			session.net_launch[0] = '\0';
		} else if (!strcmp(ev, "off") || !strcmp(ev, "failed")) {
			session.netplay = NET_OFF;
			session.net_launch[0] = '\0';
			session.net_peers = 0;
		}
		log_msg("emud: netplay %s", ev);
		notify_subscribers();
		return;
	}
	{
		unsigned index, count;
		int ejected;

		if (sscanf(line, "GET_DISK %u %u %d", &index, &count, &ejected) == 3) {
			/* While a change is under way the chosen disc stays shown. */
			if (!session.disc_insert_ms)
				session.disc = (int)index;
			session.discs = (int)count;
			notify_subscribers();
			return;
		}
	}
	if (!strncmp(line, "SET_DISK_", 9) && strstr(line, "FAILED")) {
		log_msg("emud: retroarch refused %s", line);
		return;
	}
	if (!strncmp(line, "GET_FPS ", 8)) {
		/* "GET_FPS <fps> <frames with the audio buffer low> <nominal
		 * fps>" (RetroArch patches 0003 and 0015). The snapshot changes
		 * only for the overlay: no Quick Menu wakeup a second otherwise. */
		double fps = 0, nominal = 0;
		unsigned low = 0;

		if (sscanf(line + 8, "%lf %u %lf", &fps, &low, &nominal) >= 1 &&
		    session.settings.overlay) {
			session.fps = fps;
			notify_subscribers();
		}
		game_cpu_check(fps, low, nominal);
		return;
	}
	if (sscanf(line, "SET_PAUSED %d", &slot) == 1) {
		bool paused = slot != 0;

		if (paused != session.paused) {
			session.paused = paused;
			if (!paused)
				game_cpu_grace(GAME_CPU_GRACE_MS);
			game_cpu_update();
			notify_subscribers();
		}
	}
}

static void process_ra_output(void)
{
	char buf[512];
	ssize_t n = read(session.stdout_fd, buf, sizeof(buf));

	if (n <= 0) {
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			return;
		close(session.stdout_fd);
		session.stdout_fd = -1;
		return;
	}
	for (ssize_t i = 0; i < n; i++) {
		if (buf[i] == '\n') {
			session.out_buf[session.out_used] = '\0';
			handle_ra_reply(session.out_buf);
			session.out_used = 0;
		} else if (session.out_used + 1 < sizeof(session.out_buf)) {
			session.out_buf[session.out_used++] = buf[i];
		} else {
			session.out_used = 0;
		}
	}
}

static void process_watch(void)
{
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	ssize_t n;
	bool done = false;

	while ((n = read(session.inotify_fd, buf, sizeof(buf))) > 0) {
		for (char *p = buf; p < buf + n;) {
			struct inotify_event *ev = (struct inotify_event *)p;

			if (ev->len && strcmp(ev->name, session.pending_name) == 0)
				done = true;
			p += sizeof(*ev) + ev->len;
		}
	}
	if (done && session.pending == PENDING_SAVE)
		finish_pending(true);
}

/* ------------------------------------------------------------------ */
/* Cheats                                                              */
/* ------------------------------------------------------------------ */

/*
 * A game's cheats are a .cht file of the user's (/userdata/cheats) or of
 * the libretro cheat collection (nuubos-libretroctl: an archive and its
 * index; the game's files are extracted when its cheats are listed into
 * /userdata/cheats/libretro/<database>). The user picks the list and turns cheats on per
 * game (game overrides cheat_file/cheats); the session gets a copy of the
 * list with those cheats on (session.cht) through RetroArch's CHEATS_LOAD
 * (patch 0008), at launch and at every change. No cheats in hardcore mode
 * or with netplay (RetroArch refuses them there).
 */
struct cheat_list {
	char path[PATH_MAX];
	char name[NAME_MAX + 1];
	int rank;
};

/* A file name's title for matching: letters and digits in lower case,
 * without its (...) [...] {...} tags. */
static void title_key(const char *name, char *out, size_t size)
{
	int depth = 0;
	size_t n = 0;

	for (const char *p = name; *p && n + 1 < size; p++) {
		if (*p == '(' || *p == '[' || *p == '{')
			depth++;
		else if ((*p == ')' || *p == ']' || *p == '}') && depth)
			depth--;
		else if (!depth && isalnum((unsigned char)*p))
			out[n++] = (char)tolower((unsigned char)*p);
	}
	out[n] = '\0';
}

/* First word of a name's first (...) tag: the region ("USA"). */
static void region_tag(const char *name, char *out, size_t size)
{
	const char *open = strchr(name, '(');
	size_t n = 0;

	out[0] = '\0';
	if (!open)
		return;
	for (const char *p = open + 1; *p && *p != ')' && *p != ',' && n + 1 < size; p++)
		out[n++] = *p;
	out[n] = '\0';
}

/* Inserts a list by rank, then name, keeping at most MAX_CHEAT_LISTS. */
static void add_cheat_list(struct cheat_list *lists, int *count, const char *path,
			   const char *name, int rank)
{
	int at = *count;

	for (int i = 0; i < *count; i++)
		if (!strcmp(lists[i].path, path))
			return;
	while (at > 0 && (lists[at - 1].rank > rank ||
			  (lists[at - 1].rank == rank && strcasecmp(lists[at - 1].name, name) > 0)))
		at--;
	if (at >= MAX_CHEAT_LISTS)
		return;
	if (*count < MAX_CHEAT_LISTS)
		(*count)++;
	memmove(&lists[at + 1], &lists[at], (size_t)(*count - 1 - at) * sizeof(*lists));
	copy_text(lists[at].path, sizeof(lists[at].path), path);
	copy_text(lists[at].name, sizeof(lists[at].name), name);
	lists[at].rank = rank;
}

/* Whether a name has a word (letters and digits between other characters),
 * case-insensitive. */
static bool has_word(const char *name, const char *word)
{
	size_t len = strlen(word);

	for (const char *p = name; *p; p++) {
		if (strncasecmp(p, word, len) || (p > name && isalnum((unsigned char)p[-1])) ||
		    isalnum((unsigned char)p[len]))
			continue;
		return true;
	}
	return false;
}

/* Whether a list is of the ROM's region: the region's name or its short
 * forms ("(Europe)", "[EU]"; the PSP lists use the short ones). */
static bool same_region(const char *name, const char *region)
{
	static const char *const aliases[][4] = {
		{ "Europe", "EU", "EUR", NULL }, { "USA", "US", NULL },
		{ "Japan", "JP", "JPN", NULL }, { "Korea", "KR", NULL },
		{ "China", "CN", NULL }, { "Asia", "AS", NULL },
	};

	if (!region[0])
		return false;
	if (has_word(name, region))
		return true;
	for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++) {
		if (strcasecmp(aliases[i][0], region))
			continue;
		for (int k = 1; aliases[i][k]; k++)
			if (has_word(name, aliases[i][k]))
				return true;
	}
	return false;
}

/* Whether a list is of another release than the ROM (a demo, a beta, the
 * PlayStation Store version of a disc): its addresses differ. */
static bool other_release(const char *name, const char *stem)
{
	static const char *const tags[] = { "Demo", "Kiosk", "Beta", "Proto", "Prototype", "Sample" };

	for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++)
		if (has_word(name, tags[i]) && !has_word(stem, tags[i]))
			return true;
	return strcasestr(name, "PlayStation Store") && !has_word(stem, "PSN") &&
	       !strcasestr(stem, "PlayStation Store");
}

/* Rank of a list for the ROM: the one named exactly like the ROM first,
 * then those of its region, then the others (Game Genie, Action
 * Replay...), lists of another release (demos...) last; -1 when its title
 * is another. */
static int cheat_rank(const char *name, const char *stem, const char *key, const char *region)
{
	char other[NAME_MAX + 1];

	title_key(name, other, sizeof(other));
	if (strcmp(other, key))
		return -1;
	if (!strcasecmp(name, stem))
		return 0;
	return (same_region(name, region) ? 1 : 2) + (other_release(name, stem) ? 2 : 0);
}

/* The collection's files of the ROM's title in the system's databases
 * (index.txt lines "<database>/<name>.cht"). */
static void scan_cheat_index(const char *dbs, const char *stem, const char *key,
			     const char *region, int base, struct cheat_list *lists, int *count)
{
	char line[PATH_MAX];
	FILE *fp = fopen(CHEATS_INDEX, "r");

	if (!fp)
		return;
	while (fgets(line, sizeof(line), fp)) {
		char name[NAME_MAX + 1];
		char path[PATH_MAX];
		char *slash;
		size_t len;
		int rank;

		trim(line);
		len = strlen(line);
		if (!(slash = strchr(line, '/')) || len < 5 || strcasecmp(line + len - 4, ".cht"))
			continue;
		*slash = '\0';
		if (!pipe_list_has(dbs, line))
			continue;
		copy_text(name, sizeof(name), slash + 1);
		name[strlen(name) - 4] = '\0';
		if ((rank = cheat_rank(name, stem, key, region)) < 0)
			continue;
		snprintf(path, sizeof(path), CHEATS_LIBRETRO "/%s/%s", line, slash + 1);
		add_cheat_list(lists, count, path, name, base + rank);
	}
	fclose(fp);
}

/* Extracts collection files (paths under CHEATS_LIBRETRO) from the
 * archive, all in one run of unzip; its names are patterns there. */
static void extract_cheats(const char *const *paths, int n)
{
	char names[MAX_CHEAT_LISTS][PATH_MAX];
	char *argv[8 + MAX_CHEAT_LISTS];
	int argc = 0;
	int status;
	pid_t pid;

	argv[argc++] = (char *)"unzip";
	argv[argc++] = (char *)"-o";
	argv[argc++] = (char *)"-q";
	argv[argc++] = (char *)CHEATS_ARCHIVE;
	for (int i = 0; i < n && i < MAX_CHEAT_LISTS; i++) {
		const char *entry = paths[i] + strlen(CHEATS_LIBRETRO "/");
		size_t len = 0;

		for (const char *p = entry; *p && len + 2 < sizeof(names[i]); p++) {
			if (strchr("[]*?\\", *p))
				names[i][len++] = '\\';
			names[i][len++] = *p;
		}
		names[i][len] = '\0';
		argv[argc++] = names[i];
	}
	argv[argc++] = (char *)"-d";
	argv[argc++] = (char *)CHEATS_LIBRETRO;
	argv[argc] = NULL;
	if (argc == 6 || !file_exists(CHEATS_ARCHIVE))
		return;
	pid = fork_child();
	if (pid == 0) {
		int null = open("/dev/null", O_RDWR | O_CLOEXEC);

		if (null >= 0) {
			dup2(null, STDIN_FILENO);
			dup2(null, STDOUT_FILENO);
			dup2(null, STDERR_FILENO);
		}
		execvp("unzip", argv);
		_exit(127);
	}
	/* A few small files: waited for here (the main loop's reaper never
	 * sees this child first). */
	while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
}

/* The .cht files of a folder with the ROM's title. */
static void scan_cheat_dir(const char *dir, const char *stem, const char *key,
			   const char *region, int base, struct cheat_list *lists, int *count)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d)) != NULL) {
		char name[NAME_MAX + 1];
		char path[PATH_MAX];
		size_t len = strlen(e->d_name);
		int rank;

		if (e->d_name[0] == '.' || len < 5 || strcasecmp(e->d_name + len - 4, ".cht"))
			continue;
		copy_text(name, sizeof(name), e->d_name);
		name[len - 4] = '\0';
		if ((rank = cheat_rank(name, stem, key, region)) < 0)
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		add_cheat_list(lists, count, path, name, base + rank);
	}
	closedir(d);
}

/* The cheat lists for a game, best first: the user's own files
 * (/userdata/cheats/<system>/<rom>.cht, /userdata/cheats/<rom>.cht, then
 * files of the same title in /userdata/cheats/<system>), then the libretro
 * collection's files of the same title in the system's databases. */
static int cheat_lists(const char *system, const char *rom, struct cheat_list *lists)
{
	char stem[NAME_MAX + 1];
	char key[NAME_MAX + 1];
	char region[32];
	char dbs[512];
	char path[PATH_MAX];
	int count = 0;

	const char *missing[MAX_CHEAT_LISTS];
	int n = 0;

	content_base_name(rom, stem, sizeof(stem));
	title_key(stem, key, sizeof(key));
	region_tag(stem, region, sizeof(region));
	snprintf(path, sizeof(path), CHEATS_DIR "/%s/%s.cht", system, stem);
	if (file_exists(path))
		add_cheat_list(lists, &count, path, stem, 0);
	snprintf(path, sizeof(path), CHEATS_DIR "/%s.cht", stem);
	if (file_exists(path))
		add_cheat_list(lists, &count, path, stem, 0);
	if (!key[0])
		return count;
	snprintf(path, sizeof(path), CHEATS_DIR "/%s", system);
	scan_cheat_dir(path, stem, key, region, 1, lists, &count);
	system_databases(system, dbs, sizeof(dbs));
	if (dbs[0])
		scan_cheat_index(dbs, stem, key, region, 10, lists, &count);
	/* The collection's lists are extracted the first time they are
	 * offered; one that could not be is left out. */
	for (int i = 0; i < count; i++)
		if (!file_exists(lists[i].path))
			missing[n++] = lists[i].path;
	if (n)
		extract_cheats(missing, n);
	for (int i = 0; i < count;) {
		if (file_exists(lists[i].path)) {
			i++;
			continue;
		}
		memmove(&lists[i], &lists[i + 1], (size_t)(count - i - 1) * sizeof(*lists));
		count--;
	}
	return count;
}

/* The game's list: the user's choice while it exists, else the best one
 * ("" when there is none). */
static void current_cheat_file(const struct game_overrides *o, const struct cheat_list *lists,
			       int count, char *out, size_t size)
{
	if (o->cheat_file[0] && !file_exists(o->cheat_file) &&
	    !strncmp(o->cheat_file, CHEATS_LIBRETRO "/", strlen(CHEATS_LIBRETRO "/"))) {
		/* A new collection replaced the extracted files. */
		const char *path = o->cheat_file;

		extract_cheats(&path, 1);
	}
	if (o->cheat_file[0] && file_exists(o->cheat_file))
		copy_text(out, size, o->cheat_file);
	else
		copy_text(out, size, count > 0 ? lists[0].path : "");
}

/* Cheat k of a .cht line "cheat<k>_<field> = ...": the field, NULL when
 * the line is something else. */
static char *cheat_line(char *line, int *k)
{
	char *p = line;
	char *end;
	long n;

	while (*p == ' ')
		p++;
	if (strncmp(p, "cheat", 5) || !isdigit((unsigned char)p[5]))
		return NULL;
	n = strtol(p + 5, &end, 10);
	if (*end != '_' || n < 0 || n > 100000)
		return NULL;
	*k = (int)n;
	return end + 1;
}

/* The session's copy of the list with the user's cheats on, loaded by
 * RetroArch; nothing on clears the session's cheats. */
static void apply_session_cheats(const struct game_overrides *o, const char *file)
{
	char tmp[] = SESSION_CHEATS ".tmp";
	char line[2048];
	char list[sizeof(o->cheats)];
	char *save = NULL;
	FILE *in;
	FILE *out;
	int on = 0;

	if (!file[0] || !o->cheats[0] || mkdir_p(SESSION_DIR) != 0 || !(in = fopen(file, "r"))) {
		ra_command("CHEATS_LOAD");
		session.cheats_on = 0;
		notify_subscribers();
		return;
	}
	out = fopen(tmp, "w");
	if (!out) {
		fclose(in);
		return;
	}
	while (fgets(line, sizeof(line), in)) {
		int k;
		char *field = cheat_line(line, &k);

		/* Every cheat off, then the user's on. */
		if (field && !strncmp(field, "enable", 6) && (field[6] == ' ' || field[6] == '='))
			continue;
		fputs(line, out);
	}
	fclose(in);
	copy_text(list, sizeof(list), o->cheats);
	fputc('\n', out);
	for (char *k = strtok_r(list, ",", &save); k; k = strtok_r(NULL, ",", &save)) {
		fprintf(out, "cheat%d_enable = \"true\"\n", atoi(k));
		on++;
	}
	if (fclose(out) != 0 || rename(tmp, SESSION_CHEATS) != 0) {
		unlink(tmp);
		return;
	}
	ra_command("CHEATS_LOAD %s", SESSION_CHEATS);
	session.cheats_on = on;
	notify_subscribers();
}

/* Writes the settings nuubOS enforces at every launch; RetroArch appends
 * them over the user's configuration (--appendconfig). */
/* RetroArch notifications switched off for every session. */
static const char *const ra_notification_keys[] = {
	"notification_show_autoconfig", "notification_show_autoconfig_fails",
	"notification_show_cheats_applied", "notification_show_patch_applied",
	"notification_show_remap_load", "notification_show_config_override_load",
	"notification_show_set_initial_disk", "notification_show_disk_control",
	"notification_show_save_state", "notification_show_fast_forward",
	"notification_show_screenshot", "notification_show_refresh_rate",
	"notification_show_netplay_extra", "menu_show_load_content_animation",
	NULL,
};

/*
 * UI confirm/back swap (2026-10-24, user request): nuubos-input's own
 * BIND SET/GET keeps this a preference for which face button confirms in
 * nuubOS's own menus (Home, Settings, Quick Menu), entirely decoupled from
 * the per-controller game mapping controllersd sends as the padmap - a
 * game's own buttons never change either way. RetroArch gets the matching
 * menu_swap_ok_cancel_buttons so its own menu agrees with nuubOS's; actual
 * gameplay input is read straight from the padmap and is unaffected.
 */
static bool ui_confirm_is_east(void)
{
	/* inputd's effective binding: the active user's file over the
	 * device's (it alone knows the layers). */
	static const char command[] = "BIND GET menu_confirm\n";
	char answer[32];
	int fd = connect_socket(INPUT_SOCKET, 500);
	bool east = false;

	if (fd < 0)
		return false;
	if (write_all(fd, command, strlen(command)) == 0 &&
	    read_line_fd(fd, answer, sizeof(answer)) == 0)
		east = atoi(answer) == 305; /* BTN_EAST */
	close(fd);
	return east;
}

static int write_session_cfg(const char *ra_dir, const char *saves,
			     const char *states, const char *screenshots,
			     const struct game_overrides *o, const struct achievements *a,
			     bool auto_load, const char **shader)
{
	char tmp[] = SESSION_CFG ".tmp";
	bool auto_save = !session.settings.slot_rotation && !session.hardcore && session.auto_state;
	const char *sysdir = j2me_core(session.core) ? SHARE_DIR "/freej2me" : BIOS_DIR;
	FILE *fp;
	int player;
	int rc;
	int i;

	if (mkdir_p(SESSION_DIR) != 0)
		return -1;
	/* a game Video Filter beats the user's presets (write_presentation) */
	session.vulkan = session_vulkan(ra_dir, session.core, session.content, o->video, o->filter);
	if (!session.vulkan && vulkan_core(session.core))
		log_msg(!strcmp(o->video, "gl") ? "emud: GL, the game's Video Driver" :
			"emud: GL for the user's GLSL shader preset");
	snprintf(session.learned_cfg, sizeof(session.learned_cfg), "%s/" LEARNED_CFG, ra_dir);
	session.pref_count = 0;
	{
		struct stat st;

		memset(&session.ra_cfg_mtime, 0, sizeof(session.ra_cfg_mtime));
		if (session.ra_cfg[0] && stat(session.ra_cfg, &st) == 0)
			session.ra_cfg_mtime = st.st_mtim;
	}
	fp = fopen(tmp, "w");
	if (!fp)
		return -1;
	/* builtin_imageviewer_enable off: with it on, RetroArch opens .png
	 * content in its own image viewer even with a core given by -L, so
	 * every PICO-8 cartridge (.p8.png) showed its label picture instead
	 * of running in FAKE-08/Retro8. nuubOS never uses that viewer. */
	fprintf(fp,
		"# Written by nuubos-emud for the running session.\n"
		"builtin_imageviewer_enable = \"false\"\n"
		/* A picture of each save state (<state>.png), shown by Home's
		 * Start Game page (2026-12-17). */
		"savestate_thumbnail_enable = \"true\"\n"
		"libretro_directory = \"" DOWNLOADED_CORES "\"\n"
		"libretro_info_path = \"" CORE_INFO_DIR "\"\n"
		"assets_directory = \"" RA_ASSETS_DIR "\"\n"
		"joypad_autoconfig_dir = \"" RA_AUTOCONFIG_DIR "\"\n"
		"system_directory = \"%s\"\n"
		"cheat_database_path = \"" CHEATS_DIR "\"\n"
		"cache_directory = \"" CACHE_DIR "\"\n"
		"video_shader_dir = \"" SHADER_DIR "\"\n"
		"savefile_directory = \"%s\"\n"
		"savestate_directory = \"%s\"\n"
		"screenshot_directory = \"%s\"\n"
		"sort_savefiles_enable = \"%s\"\n"
		"sort_savestates_enable = \"%s\"\n"
		"sort_savefiles_by_content_enable = \"%s\"\n"
		"sort_savestates_by_content_enable = \"%s\"\n"
		"savefiles_in_content_dir = \"false\"\n"
		"savestates_in_content_dir = \"false\"\n"
		"systemfiles_in_content_dir = \"false\"\n"
		"global_core_options = \"true\"\n"
		"core_options_path = \"%s/retroarch-core-options.cfg\"\n"
		"rgui_config_directory = \"%s/config\"\n"
		"input_remapping_directory = \"%s/config/remaps\"\n"
		"playlist_directory = \"%s/playlists\"\n"
		"content_database_path = \"%s/database\"\n"
		"thumbnails_directory = \"%s/thumbnails\"\n"
		"log_dir = \"%s/logs\"\n"
		"video_driver = \"%s\"\n"
		"video_fullscreen = \"true\"\n"
		"input_driver = \"wayland\"\n"
		"input_joypad_driver = \"udev\"\n"
		"input_autodetect_enable = \"true\"\n"
		"stdin_cmd_enable = \"true\"\n"
		"network_cmd_enable = \"false\"\n"
		"pause_nonactive = \"false\"\n"
		"quit_on_close_content = \"1\"\n"
		"input_menu_toggle_gamepad_combo = \"0\"\n"
		"input_quit_gamepad_combo = \"0\"\n"
		"quit_press_twice = \"false\"\n"
		/* RetroArch's own unswapped default already uses East (A) as
		 * its menu OK: swap only to follow nuubOS to South (B). */
		"menu_swap_ok_cancel_buttons = \"%s\"\n"
		"config_save_on_exit = \"true\"\n"
		"user_language = \"%d\"\n",
		sysdir, saves, states, screenshots,
		session.menu && !strcmp(session.settings.save_sort, "core") ? "true" : "false",
		session.menu && !strcmp(session.settings.state_sort, "core") ? "true" : "false",
		session.menu && !strcmp(session.settings.save_sort, "folder") ? "true" : "false",
		session.menu && !strcmp(session.settings.state_sort, "folder") ? "true" : "false",
		ra_dir, ra_dir, ra_dir, ra_dir,
		ra_dir, ra_dir, ra_dir, !has_gpu() ? "wayland_shm" : session.vulkan ? "vulkan" : "gl",
		ui_confirm_is_east() ? "false" : "true",
		retroarch_language(session.user));
	/* Vulkan swap chain depth (PanVK, FIFO on labwc; docs/dev/input.md
	 * "Input latency, Vulkan", 2026-12-22). Two images: press to picture
	 * NES 31 -> 12.5 ms, SNES 46 -> 12 ms, PS1 39 -> 16 ms against
	 * RetroArch's three / our former four, with the same frame pacing
	 * (NDS even fewer repeats). Cores whose frame takes the GPU about a
	 * refresh or more keep four: with fewer the swap chain blocks and
	 * the game locks at 40 or 30 fps (Crazy Taxi 52/40/24 fps,
	 * Shenmue II 55/40/30 with 4/3/2 images). */
	if (!has_gpu())
		fprintf(fp, "menu_driver = \"rgui\"\n");
	/* Written for GL sessions too, and the user's value comes back at
	 * the end (user report 2026-12-24, nightly 4: fast-forward stuck at
	 * 60 fps in GL): retroarch.cfg is saved on exit, so a Vulkan
	 * session's 2 stayed for the next GL session, and RetroArch's
	 * Wayland GL context waits for the frame callback after every swap
	 * with 2 or fewer, even unsynced. GL keeps RetroArch's default 3
	 * (its latency comes from Mesa's commit-first swap instead).
	 * RetroArch patch 0020 gives an unsynced Vulkan swap chain at least
	 * three images, so fast-forward runs with 2 here too.
	 * 3 for a game that needs the full clock: its frames have no room to
	 * spare, and with 2 images one that ends late waits a whole refresh
	 * more (2026-12-25, Amiga 1200 games on the CubeXX: 30 fps with 2, 38
	 * with 3, 50 in the light parts).
	 * 4 for NDS too: its pictures come unevenly from the video thread
	 * (LEGO Harry Potter, 60 fps emulated, 2026-12-26: 49 pictures a
	 * second reach the screen with 2, 54 with 3, 56 with 4; press to
	 * picture 31, 42, 44 ms).
	 * 3 with the CRT look or a shader of the user's: the CPU at the game
	 * limit and that shader together no longer fit in a refresh, and with 2
	 * images the game falls to 30 of 50 or 60 and stays there, the limit
	 * lifted or not (Addams Family Values, SNES, 2026-12-26: the first
	 * launch only, the next ones had learnt the full clock and with it 3).
	 * Not for all: SNES press to picture 15 ms with 2, 25 with 3. The LCD
	 * Grid keeps 60 fps with 2. */
	*shader = write_presentation(fp, o, ra_dir);
	remember_key("video_max_swapchain_images");
	fprintf(fp, "video_max_swapchain_images = \"%d\"\n",
		swap_images(session.vulkan, gpu_heavy_core(session.core), session.system,
			    first_cpu_level(session.system, o->cpu_level), session.picture_filter));
	/* Port N is reserved for nuubOS game gamepad N (product id N), so
	 * player order always follows nuubOS player assignment. */
	for (player = 1; player <= MAX_PLAYERS; player++)
		fprintf(fp,
			"input_player%d_device_reservation_type = \"2\"\n"
			"input_player%d_reserved_device = \"0000:%04x\"\n",
			player, player, player);
	/* Threaded video for CPU-bound systems (2026-10-17, Mario Kart DS on the
	 * CubeXX 39 -> 44 fps): the emulation thread no longer waits in
	 * eglSwapBuffers for the display (3.6 -> 0.8 ms a frame), at the cost
	 * of one frame of latency. Everything else keeps the user's value. */
	if (!strcmp(session.system, "nds"))
		pref_key(fp, "video_threaded", "true", false);
	/* Every system runs the core late in the refresh, closer to the
	 * vblank, so it reads the input later: RetroArch's automatic frame
	 * delay (0 = target 3/4 of a frame) lowers the delay by itself when
	 * the core's time no longer fits. Heavy systems too since Beacon
	 * (2026-12-08, CubeXX): probe 45.3 -> 33.8 ms, frame pacing of real
	 * games unchanged (docs/dev/input.md "Input latency, heavy systems"). */
	pref_key(fp, "video_frame_delay", "0", false);
	/* nuubUI's own compositor (gamewl.c) already starts each frame as late
	 * as it fits: two of them would fight, so not there. */
	pref_key(fp, "video_frame_delay_auto", access(WAYLAND_RUNTIME "/late-frames", F_OK) == 0 ? "false" : "true", false);
	/* The performance overlay line is drawn into the frame with the OSD
	 * font (RetroArch notifications use widgets, not this font); the font
	 * follows the user's UI language (osd_font). */
	pref_key(fp, "video_font_enable", "true", false);
	pref_key(fp, "video_font_path", osd_font(session.user), false);
	pref_key(fp, "video_font_size", "32.000000", false);
	/* RetroArch's own notifications are off (nuubOS notifies save/load/
	 * slot/fast-forward/screenshot itself); RetroAchievements popups are
	 * separate widgets and stay (user request 2026-10-11). */
	for (i = 0; ra_notification_keys[i]; i++) {
		remember_key(ra_notification_keys[i]);
		fprintf(fp, "%s = \"false\"\n", ra_notification_keys[i]);
	}
	remember_key("notification_show_screenshot_flash");
	fprintf(fp, "notification_show_screenshot_flash = \"2\"\n");
	/* Progress is kept when the game closes (.state.auto, or with slot
	 * rotation the next slot, saved by emud: request_quit); auto_load
	 * resumes from it when it is the most recent state. */
	remember_key("savestate_auto_save");
	remember_key("savestate_auto_load");
	fprintf(fp, "savestate_auto_save = \"%s\"\nsavestate_auto_load = \"%s\"\n",
		auto_save ? "true" : "false", auto_load ? "true" : "false");
	write_session_overrides(fp, a);
	write_session_netplay(fp);
	rc = ferror(fp) ? -1 : 0;
	if (fclose(fp) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, SESSION_CFG) != 0)
		rc = -1;
	return rc;
}

/*
 * MAME computers/consoles: the core starts "<machine> <media switch> file"
 * from a .cmd file. It is named after the game so states and saves stay
 * per game. The switch is picked by extension from the system's media map
 * ("dsk:-flop1,cas:-cass"); the first entry is the default.
 */
static int write_mame_cmd(const char *content, char *cmd_path, size_t size)
{
	char base[NAME_MAX + 1];
	char media[256];
	char chosen[32] = "";
	const char *ext = strrchr(content, '.');
	char *save = NULL;
	char *item;
	FILE *fp;

	content_base_name(content, base, sizeof(base));
	copy_text(media, sizeof(media), resolved_media);
	for (item = strtok_r(media, ",", &save); item; item = strtok_r(NULL, ",", &save)) {
		char *colon = strchr(item, ':');

		if (!colon)
			continue;
		*colon = '\0';
		if (!chosen[0])
			copy_text(chosen, sizeof(chosen), colon + 1);
		if (ext && !strcasecmp(ext + 1, item)) {
			copy_text(chosen, sizeof(chosen), colon + 1);
			break;
		}
	}
	if (!chosen[0] || strchr(content, '"'))
		return -1;
	snprintf(cmd_path, size, SESSION_DIR "/%s.cmd", base);
	fp = fopen(cmd_path, "w");
	if (!fp)
		return -1;
	fprintf(fp, "%s %s \"%s\"\n", resolved_machine, chosen, content);
	return fclose(fp) == 0 ? 0 : -1;
}

static void content_base_name(const char *content, char *out, size_t size)
{
	const char *base = strrchr(content, '/');
	char *dot;

	copy_text(out, size, base ? base + 1 : content);
	dot = strrchr(out, '.');
	if (dot && dot != out)
		*dot = '\0';
}

/*
 * GitHub #30: a PSP game in a folder of its own ("<Folder>/EBOOT.PBP",
 * homebrew and PSN games) runs from ms0:/PSP/GAME/<Folder>/ as on a PSP.
 * PPSSPP starts a game outside its memory stick from umd0:/, and some
 * ports need the memory stick path (JGR Portable prepares its data only
 * from there). Its states go to states/psp/<Folder>/: every such game is
 * called EBOOT.
 */
static bool psp_folder_game(const char *system, const char *content, char *folder, size_t size)
{
	const char *name = strrchr(content, '/');
	const char *start;

	if (strcmp(system, "psp") || !name || name == content || strcasecmp(name + 1, "EBOOT.PBP"))
		return false;
	start = name;
	while (start > content && start[-1] != '/')
		start--;
	if (start == name || (size_t)(name - start) >= size)
		return false;
	snprintf(folder, size, "%.*s", (int)(name - start), start);
	return true;
}

/*
 * In the RetroArch child: the game's folder bound on the memory stick, in
 * <saves>/psp/GAME/<Folder> (PPSSPP's memory stick is RetroArch's save
 * directory; named psp, it is the stick's PSP folder itself: STRIP_PSP,
 * PPSSPP patch 0006), in RetroArch's own mount namespace: Syncthing, the backup and the rest
 * of the system never see it, and it goes away with RetroArch. The content
 * path then names the game there. Without it the game still starts, from
 * umd0:/ as before.
 */
static void bind_game_folder(char *content, size_t size)
{
	const char *name = strrchr(content, '/');
	char path[PATH_MAX];

	if (!session.game_mount[0] || !name)
		return;
	if (unshare(CLONE_NEWNS) != 0 ||
	    mount(NULL, "/", NULL, MS_REC | MS_SLAVE, NULL) != 0 ||
	    mount(session.game_dir, session.game_mount, NULL, MS_BIND | MS_REC, NULL) != 0) {
		log_msg("emud: game folder not on the memory stick: %s", strerror(errno));
		return;
	}
	snprintf(path, sizeof(path), "%s%s", session.game_mount, name);
	copy_text(content, size, path);
}

static void reset_session(void)
{
	stop_watch();
	/* The empty mount point of psp_folder_game (RetroArch is gone). */
	if (session.game_mount[0])
		(void)rmdir(session.game_mount);
	if (session.shot_fd > 0)
		close(session.shot_fd);
	free_restore();
	if (session.stdin_fd >= 0)
		close(session.stdin_fd);
	if (session.stdout_fd >= 0)
		close(session.stdout_fd);
	if (session.input_fd >= 0)
		close(session.input_fd);
	memset(&session, 0, sizeof(session));
	session.state = SESSION_IDLE;
	session.pid = -1;
	session.stdin_fd = -1;
	session.stdout_fd = -1;
	session.input_fd = -1;
	session.inotify_fd = -1;
	session.inotify_wd = -1;
	session.power_client = -1;
	session.shot_fd = -1;
	game_cpu_apply(0);
}

/*
 * mode: "resume" (default) starts from the most recent state (a slot or the
 * automatic state written when the game last closed), "new" from the
 * beginning, "slot:N" from slot N ("slot:-1" = the automatic state,
 * "slot:-1:<emulator>" = the one of an emulator not in use, set aside). A
 * state of another emulator starts the game with that emulator, this time.
 * net: "" alone, "host" hosts a netplay game on the local network,
 * "connect:<address>:<port>:<core>" joins one (from the beginning: the
 * host sends its game; with the host's emulator, NETPLAY_HOSTS).
 */
static const char *cheats_blocked(void);

/*
 * The child side of a session: RetroArch with the session's pipes, log
 * and environment (the user's directories, Wayland, PipeWire, the
 * per-system tuning of the running game). Never returns.
 */
static void exec_session(const char *bin, char **argv, const char *base, const char *ra_dir,
			 const int in_pipe[2], const int out_pipe[2],
			 int overscan, int render_height) __attribute__((noreturn));

static void exec_retroarch(char **argv, const char *base, const char *ra_dir,
			   const int in_pipe[2], const int out_pipe[2],
			   int overscan, int render_height)
{
	exec_session(RETROARCH_BIN, argv, base, ra_dir, in_pipe, out_pipe,
		     overscan, render_height);
}

static void exec_session(const char *bin, char **argv, const char *base, const char *ra_dir,
			 const int in_pipe[2], const int out_pipe[2],
			 int overscan, int render_height)
{
	bool diag = access(DIAG_ACTIVE, F_OK) == 0;
	char dir[PATH_MAX];
	int log_fd;
	sigset_t none;

	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_DFL);
	setsid();
	dup2(in_pipe[0], STDIN_FILENO);
	dup2(out_pipe[1], STDOUT_FILENO);
	log_fd = diag ? open(DIAG_RETROARCH_LOG, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600)
		      : open(RETROARCH_LOG, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (log_fd >= 0)
		dup2(log_fd, STDERR_FILENO);
	clearenv();
	setenv("PATH", "/usr/bin:/bin:/usr/sbin:/sbin", 1);
	setenv("HOME", ra_dir, 1);
	/* RetroArch's own default directories ($XDG_CONFIG_HOME/
	 * retroarch) are the user's RetroArch directory. */
	snprintf(dir, sizeof(dir), "%s/appdata", base);
	setenv("XDG_CONFIG_HOME", dir, 1);
	setenv("XDG_RUNTIME_DIR", WAYLAND_RUNTIME, 1);
	setenv("WAYLAND_DISPLAY", "wayland-0", 1);
	setenv("PIPEWIRE_RUNTIME_DIR", PIPEWIRE_RUNTIME, 1);
	setenv("LANG", "C.UTF-8", 1);
	/* Written in its states (RetroArch patch 0024). */
	if (session.core[0] && !session.menu)
		setenv("NUUBOS_STATE_CORE", session.core, 1);
	if (overscan >= 0) {
		char pct[16];

		snprintf(pct, sizeof(pct), "%d", overscan);
		setenv("NUUBOS_RA_OVERSCAN_X", pct, 1);
	}
	if (render_height > 0) {
		char lines[16];

		snprintf(lines, sizeof(lines), "%d", render_height);
		setenv("NUUBOS_RA_RENDER_HEIGHT", lines, 1);
	}
	if (session.filter_env[0])
		setenv("NUUBOS_RA_FILTER", session.filter_env, 1);
	if (session.bezel_env[0])
		setenv("NUUBOS_RA_BEZEL", session.bezel_env, 1);
	if (session.bezel_console[0])
		setenv("NUUBOS_RA_BEZEL_CONSOLE", session.bezel_console, 1);
	if (session.bezel_theme)
		setenv("NUUBOS_RA_THEME_BEZEL", SESSION_BEZEL, 1);
	/* PanVK on Bifrost (Mali-G31) is not conformant: Mesa asks for this
	 * to enable it. Mesa patch 0012: indexed draws with their index
	 * bounds found on the CPU (RetroArch, Flycast and PPSSPP fill their
	 * indices before recording the draw). */
	if (session.vulkan) {
		setenv("PAN_I_WANT_A_BROKEN_VULKAN_DRIVER", "1", 1);
		setenv("PANVK_CPU_INDEX_BOUNDS", "1", 1);
	}
	if (session.pixel_crop)
		setenv("NUUBOS_RA_PIXEL_CROP", "8", 1);
	/* Saturn: YabaSanshiro uploads its texture atlas by regions; Mesa
	 * patch 0008 makes such textures linear (no staging copy and
	 * software tiling per upload). Virtua Fighter 2 fight 27.3-27.8
	 * -> 28.4 fps (2026-10-23); neutral on Dreamcast, so Saturn only. */
	if (!strcmp(session.system, "saturn"))
		setenv("NUUBOS_PAN_LINEAR_UPLOADS", "1", 1);
	/* Dreamcast family (Flycast-nuubOS draws each frame at the start of
	 * the next retro_run, so it reaches the GPU late): a swap may wait
	 * two frames back instead of one (Mesa patch 0005). Crazy Taxi
	 * while driving 53-56 -> 59.6 fps (2026-10-21). It first waits up to
	 * 8 ms for the frame before (Mesa patch 0006): frames the GPU had
	 * not finished missed their vblank and went out in pairs. Frames
	 * over 20 ms, 3 x 20 s per game (2026-10-22): depth 1 / 2 / 2+8 ms
	 * DoA2 41 / 136 / 68, Le Mans 183 / 22 / 32, Crazy Taxi 12 / 4 /
	 * 11, Shenmue II 13 / 11 / 10, same frame rates. */
	if (!strcmp(session.system, "dreamcast") || !strcmp(session.system, "naomi") ||
	    !strcmp(session.system, "atomiswave")) {
		setenv("NUUBOS_THROTTLE_DEPTH", "2", 1);
		setenv("NUUBOS_THROTTLE_SOFT_MS", "8", 1);
	}
	/* Light systems: every frame is committed at the start of its swap
	 * and the swap then waits for its frame callback (Mesa patch
	 * 0007); before, the wait came first and each frame reached labwc
	 * one refresh later. Input -> screen 57 -> 40.6 ms with the
	 * latency probe core on the CubeXX (2026-10-23, docs/dev/input.md).
	 * Other systems keep the wait first: their frames reach the GPU
	 * late, committed at once they missed the vblank (Crazy Taxi
	 * while driving ~60 -> 40 fps, user 2026-10-23; arcade, SNES and
	 * 32X games 2026-12-12, commit_first_system()). */
	if (commit_first_system(session.system))
		setenv("NUUBOS_SWAP_WAIT_AFTER", "1", 1);
	if (session.standalone) {
		/* The session's folders for the standalone emulator; its own
		 * settings in <user>/appdata/<emulator id>. */
		char path[PATH_MAX];
		const char *slash = strrchr(session.state_base, '/');

		setenv("NUUBOS_SYSTEM", session.system, 1);
		setenv("NUUBOS_STATE_BASE", session.state_base, 1);
		setenv("NUUBOS_SAVES", session.saves_dir, 1);
		setenv("NUUBOS_SCREENSHOTS", session.screenshots_dir, 1);
		setenv("NUUBOS_BIOS", BIOS_DIR, 1);
		/* Picture Position (top, center, bottom): RetroArch gets it as
		 * its viewport bias (write_presentation). */
		setenv("NUUBOS_PICTURE_POSITION", session.settings.position, 1);
		/* Aspect, Scaling and Filter as RetroArch gets them. */
		setenv("NUUBOS_PICTURE_ASPECT", session.picture_aspect, 1);
		setenv("NUUBOS_PICTURE_INTEGER", session.picture_integer ? "1" : "0", 1);
		setenv("NUUBOS_PICTURE_FILTER", session.picture_filter, 1);
		/* nuubOS's defaults give way to the user's changes in the
		 * emulator; these are choices of nuubOS's settings (they win). */
		setenv("NUUBOS_PICTURE_EXPLICIT", session.picture_explicit, 1);
		snprintf(path, sizeof(path), "%s/appdata/%s", base, session.core);
		setenv("NUUBOS_CONFIG", path, 1);
		if (session.entry_state[0])
			setenv("NUUBOS_ENTRY_STATE", session.entry_state, 1);
		/* The game's Video Driver, for a wrapper that offers one
		 * (video_supported); empty = the emulator's own setting. */
		if (session.video[0] && video_supported(session.core))
			setenv("NUUBOS_VIDEO", session.video, 1);
		if (session.accuracy[0])
			setenv("NUUBOS_ACCURACY", session.accuracy, 1);
		if (session.resolution[0])
			setenv("NUUBOS_RESOLUTION", session.resolution, 1);
		if (session.frameskip[0])
			setenv("NUUBOS_FRAMESKIP", session.frameskip, 1);
		if (slash)
			setenv("NUUBOS_GAME_NAME", slash + 1, 1);
		user_language(session.user, path, sizeof(path));
		setenv("NUUBOS_LANGUAGE", path, 1);
		setenv("NUUBOS_OSD_FONT", osd_font(session.user), 1);
		setenv("SDL_JOYSTICK_HIDAPI", "0", 1);
		/* inputd's game gamepad by its role (as streamd gives Moonlight):
		 * without it SDL guessed and swapped west and north (PSP Square
		 * and Triangle, user 2026-12-20). */
		setenv("SDL_GAMECONTROLLERCONFIG", NUUBOS_GAMEPAD_MAPPING, 1);
		setenv("SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR", "0", 1);
	}
	/* 2 MB pages again (nuubos-first turns them off for the services). */
	prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
	execv(bin, argv);
	_exit(127);
}

/* A state opens in the emulator that wrote it: a standalone emulator's info
 * file names the first eight bytes of its states (nuubos_state_magic) and
 * the libretro core that had the system before it (nuubos_state_core). A
 * launch from a state of the other one of the two changes the emulator for
 * this session (Dreamcast, beacon nightly 5: the states of Flycast-nuubOS do
 * not load in the standalone Flycast). path = the state. */
static void follow_state(const struct state_owners *o, const char *path,
			 char *core_path, size_t core_path_size)
{
	char cores[512], exe[PATH_MAX], pair[64], theirs[64];

	state_core(o, path, theirs, sizeof(theirs));
	if (!theirs[0] || same_emulator(theirs, session.core))
		return;
	/* The standalone one of the two names the other. */
	core_info_value(session.standalone ? session.core : theirs, "nuubos_state_core",
			pair, sizeof(pair));
	available_cores(session.system, cores, sizeof(cores));
	if (!pair[0] || strcmp(pair, session.standalone ? theirs : session.core) ||
	    !list_has(cores, theirs))
		return;
	log_msg("emud: %s wrote the state, not %s", theirs, session.core);
	copy_text(session.core, sizeof(session.core), theirs);
	core_file(session.core, core_path, core_path_size);
	session.standalone = standalone_core(theirs, exe, sizeof(exe));
}

/* The emulator of system that reads the states of id (id itself, or our
 * build of it / the plain one), false when it is not installed. */
static bool installed_emulator(const char *system, const char *id, char *out, size_t size)
{
	char cores[512], *item, *save = NULL;

	available_cores(system, cores, sizeof(cores));
	if (list_has(cores, id)) {
		copy_text(out, size, id);
		return true;
	}
	for (item = strtok_r(cores, ",", &save); item; item = strtok_r(NULL, ",", &save))
		if (same_emulator(item, id)) {
			copy_text(out, size, item);
			return true;
		}
	return false;
}

/* LAUNCH_EMULATOR to nuubos-portsd for the resolved game (session.core
 * is "user_<id>"). Nothing of emud's session is started. */
static const char *launch_user_emulator(const char *saves, const char *states)
{
	char command[4 * PATH_MAX];
	char answer[128];
	int fd;

	if (!user_emulator(session.core, session.system, NULL, 0))
		return "no-core";
	/* The game's Video Driver (empty = the emulator's own setting), for
	 * an emulator whose manifest names VIDEO=. */
	snprintf(command, sizeof(command), "LAUNCH_EMULATOR\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n",
		 session.core + strlen(USER_EMU_PREFIX), session.game, session.system,
		 session.content, saves, states, video_supported(session.core) ? session.video : "");
	fd = connect_socket(PORTS_SOCKET, 5000);
	if (fd < 0)
		return "emulator";
	if (write_all(fd, command, strlen(command)) != 0 || read_line_fd(fd, answer, sizeof(answer)) != 0) {
		close(fd);
		return "emulator";
	}
	close(fd);
	if (strcmp(answer, "OK")) {
		log_msg("emud: user emulator %s refused by portsd: %s", session.core, answer);
		return !strcmp(answer, "ERR busy") ? "busy" : "emulator";
	}
	log_msg("emud: %s started by portsd for %s", session.core, session.game);
	/* portsd's session from here: emud stays idle. */
	reset_session();
	return NULL;
}

/* Native PICO-8 child (EPIC-057): its own program with the user's
 * directories, Wayland and PipeWire/ALSA, on the nuubOS virtual gamepad.
 * PICO-8 finds pico8.dat next to its executable and reads its config and
 * controller mapping under $HOME/.lexaloffle/pico-8; the cart root,
 * cartridge data and screenshots are the user's nuubOS folders. Never
 * returns. */
#define PICO8_CONTROLLER_MAPPING \
	"0600198e6e7575624f532047616d6500,nuubOS Gamepad,a:b0,b:b1,x:b2,y:b3," \
	"back:b8,start:b9,leftx:a0,lefty:a1,dpup:h0.1,dpdown:h0.4," \
	"dpleft:h0.8,dpright:h0.2,platform:Linux,\n"

static void exec_pico8(const char *content, const char *carts, const char *cdata,
		       const char *desktop, const char *home, bool splore)
{
	bool diag = access(DIAG_ACTIVE, F_OK) == 0;
	char *argv[20];
	int argc = 0;
	int log_fd;
	int null_fd;
	sigset_t none;

	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_DFL);
	setsid();
	null_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
	if (null_fd >= 0) {
		dup2(null_fd, STDIN_FILENO);
		if (null_fd > STDIN_FILENO)
			close(null_fd);
	}
	log_fd = diag ? open(DIAG_RETROARCH_LOG, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600)
		      : open(RETROARCH_LOG, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (log_fd >= 0) {
		dup2(log_fd, STDOUT_FILENO);
		dup2(log_fd, STDERR_FILENO);
		if (log_fd > STDERR_FILENO)
			close(log_fd);
	}
	clearenv();
	/* PICO-8's downloader shells out to wget; BusyBox wget has no HTTPS.
	 * /usr/libexec/nuubos-pico8/wget is a libcurl helper (pico8-wget.c). */
	setenv("PATH", "/usr/libexec/nuubos-pico8:/usr/bin:/bin:/usr/sbin:/sbin", 1);
	setenv("HOME", home, 1);
	setenv("XDG_RUNTIME_DIR", WAYLAND_RUNTIME, 1);
	setenv("WAYLAND_DISPLAY", "wayland-0", 1);
	setenv("PIPEWIRE_RUNTIME_DIR", PIPEWIRE_RUNTIME, 1);
	setenv("LANG", "C.UTF-8", 1);
	setenv("SDL_VIDEODRIVER", "wayland", 1);
	setenv("SDL_AUDIODRIVER", "alsa", 1);
	if (chdir(PICO8_DIR) != 0 && chdir("/") != 0)
		_exit(127);

	argv[argc++] = (char *)PICO8_BIN;
	if (splore) {
		argv[argc++] = (char *)"-splore";
	} else {
		argv[argc++] = (char *)"-run";
		argv[argc++] = (char *)content;
	}
	argv[argc++] = (char *)"-root_path";
	argv[argc++] = (char *)carts;
	argv[argc++] = (char *)"-cdata_path";
	argv[argc++] = (char *)cdata;
	argv[argc++] = (char *)"-desktop";
	argv[argc++] = (char *)desktop;
	argv[argc] = NULL;
	prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
	execv(PICO8_BIN, argv);
	_exit(127);
}

/* Starts a native PICO-8 session (game or Splore) with session.user,
 * session.system, session.game and session.core already set. */
static const char *launch_native(bool splore, const char *content)
{
	char base[160];
	char home[PATH_MAX];
	char state_dir[PATH_MAX];
	char carts[PATH_MAX];
	char cdata[PATH_MAX];
	char screenshots[PATH_MAX];
	char carts_arg[PATH_MAX + 2];
	char cdata_arg[PATH_MAX + 2];
	char desktop_arg[PATH_MAX + 2];
	char mapping[PATH_MAX];
	pid_t pid;

	if (!pico8_engine_present())
		return "no-core";
	if (access(PICO8_BIN, X_OK) != 0 && chmod(PICO8_BIN, 0755) != 0)
		return "no-core";
	snprintf(base, sizeof(base), USERS_DIR "/%s", session.user);
	snprintf(home, sizeof(home), "%s/appdata/pico8", base);
	snprintf(state_dir, sizeof(state_dir), "%s/.lexaloffle/pico-8", home);
	snprintf(carts, sizeof(carts), "%s/saves/pico8/carts", base);
	snprintf(cdata, sizeof(cdata), "%s/saves/pico8/cdata", base);
	snprintf(screenshots, sizeof(screenshots), "%s/screenshots", base);
	snprintf(carts_arg, sizeof(carts_arg), "%s/", carts);
	snprintf(cdata_arg, sizeof(cdata_arg), "%s/", cdata);
	snprintf(desktop_arg, sizeof(desktop_arg), "%s/", screenshots);
	if (mkdir_p(state_dir) != 0 || mkdir_p(carts) != 0 ||
	    mkdir_p(cdata) != 0 || mkdir_p(screenshots) != 0)
		return "storage";
	/* The nuubOS controller mapping for PICO-8's sdl_controllers.txt; a
	 * user's own copy stays. */
	snprintf(mapping, sizeof(mapping), "%s/sdl_controllers.txt", state_dir);
	if (!file_exists(mapping)) {
		char tmp[PATH_MAX];
		FILE *fp;

		snprintf(tmp, sizeof(tmp), "%s.tmp", mapping);
		fp = fopen(tmp, "w");
		if (fp) {
			fputs("// add SDL2 game controller mappings to this file\n", fp);
			fputs(PICO8_CONTROLLER_MAPPING, fp);
			if (close_synced(fp) == 0)
				(void)rename(tmp, mapping);
			else
				(void)unlink(tmp);
		}
	}
	copy_text(session.screenshots_dir, sizeof(session.screenshots_dir), screenshots);
	session.splore = splore;
	session.input_fd = input_gamepads_on(true);
	if (session.input_fd < 0)
		log_msg("emud: inputd game gamepads unavailable");
	send_hotkeys();

	forget_ppsspp_copies();
	pid = fork_child();
	if (pid < 0)
		return "spawn";
	if (pid == 0)
		exec_pico8(content, carts_arg, cdata_arg, desktop_arg, home, splore);
	session.pid = pid;
	session.stdin_fd = -1;
	session.stdout_fd = -1;
	session.state = SESSION_RUNNING;
	session.slot = 0;
	session.paused = false;
	session.fps = 0;
	session.overlay_tick_ms = monotonic_ms() + OVERLAY_TICK_MS;
	session.fast_forward = false;
	session.cpu_level = full_clock_system(session.system) ? GAME_CPU_FULL : 0;
	game_cpu_grace(GAME_CPU_START_GRACE_MS);
	game_cpu_update();
	session.started_ms = monotonic_ms();
	log_msg("emud: launch game=%s system=%s core=%s pid=%d user=%s native=1 splore=%d",
		session.game, session.system, session.core, (int)pid, session.user,
		splore ? 1 : 0);
	library_session("SESSION_BEGIN", session.game);
	notify_subscribers();
	return NULL;
}

/* A port, an application or a user's emulator is on the screen: portsd's
 * session. A game started over it (from the web, a notification) had both
 * drawing and reading the buttons. portsd asks emud the same way. */
static bool ports_running(void)
{
	char line[128];
	int fd = connect_socket(PORTS_SOCKET, 500);
	bool running = false;

	if (fd < 0)
		return false;
	if (write_all(fd, "STATUS\n", 7) == 0)
		while (read_line_fd(fd, line, sizeof(line)) == 0)
			if (!strncmp(line, "state=", 6)) {
				running = !strcmp(line + 6, "running");
				break;
			}
	close(fd);
	return running;
}

/* SPLORE: PICO-8's own BBS browser, no game (EPIC-057). */
static const char *launch_splore(void)
{
	struct game_overrides sys;

	if (session.state != SESSION_IDLE || ports_running())
		return "busy";
	if (!pico8_engine_present())
		return "no-core";
	if (!read_active_user(session.user, sizeof(session.user)))
		return "no-user";
	if (data_away())
		return "data";
	sync_splore_carts(session.user);
	load_settings(session.user, &session.settings);
	copy_text(session.system, sizeof(session.system), "pico8");
	copy_text(session.core, sizeof(session.core), PICO8_NATIVE);
	session.game[0] = '\0';
	session.content[0] = '\0';
	session.rom[0] = '\0';
	/* No game of the library: the Controls of PICO-8's System Settings. */
	load_system_overrides(session.user, session.system, &sys);
	remap_list(&sys, session.remap, sizeof(session.remap));
	session.hardcore = false;
	return launch_native(true, "");
}

static const char *launch(const char *game, const char *mode, const char *net)
{
	char answer[2 * PATH_MAX + 128];
	char command[64];
	char core_path[PATH_MAX];
	char base[160];
	char ra_dir[256];
	char saves[PATH_MAX];
	char screenshots[PATH_MAX];
	char path[PATH_MAX];
	char *tab;
	char *rom;
	int in_pipe[2];
	int out_pipe[2];
	pid_t pid;
	struct game_overrides overrides;
	struct achievements achievements;
	const char *shader = "";
	char entry_arg[16] = "";
	bool auto_load = false;
	int manual = 0;
	int start = NO_STATE;
	int render_height;
	int overscan;
	char net_address[INET_ADDRSTRLEN] = "";
	char net_port[8] = "";
	char net_core[64] = "";
	bool user_emu;
	struct state_owners owners;

	if (session.state != SESSION_IDLE || ports_running())
		return "busy";
	if (!net)
		net = "";
	if (!strncmp(net, "connect:", 8)) {
		struct in_addr ip;
		char *p;
		char *q;
		long port;

		copy_text(net_address, sizeof(net_address), net + 8);
		if (!(p = strchr(net_address, ':')))
			return "net";
		*p = '\0';
		port = strtol(strchr(net + 8, ':') + 1, &q, 10);
		if (inet_pton(AF_INET, net_address, &ip) != 1 || *q != ':' || port < 1 || port > 65535)
			return "net";
		snprintf(net_port, sizeof(net_port), "%ld", port);
		copy_text(net_core, sizeof(net_core), q + 1);
		mode = "new";
	} else if (net[0] && strcmp(net, "host")) {
		return "net";
	}
	if (!mode || !mode[0])
		mode = "resume";
	if (strcmp(mode, "resume") && strcmp(mode, "continue") && strcmp(mode, "new") &&
	    strncmp(mode, "slot:", 5))
		return "mode";
	for (const char *p = game; *p; p++)
		if (!isxdigit((unsigned char)*p))
			return "game";
	if (!game[0] || strlen(game) >= sizeof(session.game))
		return "game";
	if (!read_active_user(session.user, sizeof(session.user)))
		return "no-user";
	if (data_away())
		return "data";
	load_settings(session.user, &session.settings);

	snprintf(command, sizeof(command), "RESOLVE\t%s", game);
	if (library_request(command, answer, sizeof(answer)) != 0)
		return "library";
	if (strncmp(answer, "ERR ", 4) == 0)
		return strcmp(answer + 4, "unavailable") == 0 ? "unavailable" : "game";
	if (strncmp(answer, "OK ", 3) != 0 || !(tab = strchr(answer + 3, '\t')))
		return "library";
	*tab = '\0';
	/* A disc set: the playlist of all its discs, then the ROM itself. */
	rom = strchr(tab + 1, '\t');
	if (rom)
		*rom++ = '\0';
	copy_text(session.game, sizeof(session.game), game);
	copy_text(session.system, sizeof(session.system), answer + 3);
	copy_text(session.content, sizeof(session.content), tab + 1);
	copy_text(session.rom, sizeof(session.rom), rom ? rom : tab + 1);
	if (!file_exists(session.content))
		return "unavailable";
	if (!resolve_core(session.system, session.core, sizeof(session.core),
			  core_path, sizeof(core_path)))
		return "no-core";
	load_overrides(session.user, game, &overrides);
	{
		struct game_overrides sys;

		/* What the game leaves unset comes from its System Settings. */
		load_system_overrides(session.user, session.system, &sys);
		inherit_system(&overrides, &sys);
		remap_list(&overrides, session.remap, sizeof(session.remap));
	}
	load_achievements(session.user, &achievements);
	session.hardcore = achievements.enabled && achievements.hardcore;
	/* Joining: the host's emulator, whatever the game's choice. */
	if (net_core[0]) {
		char cores[512];

		available_cores(session.system, cores, sizeof(cores));
		if (!list_has(cores, net_core))
			return "no-core";
		copy_text(overrides.core, sizeof(overrides.core), net_core);
	}
	/* Automatic Save off: a plain start is from the beginning, never from
	 * an old state (the player's own are in Start Game). */
	session.auto_state = strcmp(overrides.autosave, "off") != 0;
	if (!strcmp(mode, "resume") && !session.auto_state)
		mode = "new";
	else if (!strcmp(mode, "continue"))
		mode = "resume";
	if (overrides.core[0] && strcmp(overrides.core, session.core)) {
		char cores[512];

		/* An override naming a core that is gone falls back to the
		 * system default instead of failing the launch. */
		available_cores(session.system, cores, sizeof(cores));
		if (list_has(cores, overrides.core)) {
			copy_text(session.core, sizeof(session.core), overrides.core);
			core_file(session.core, core_path, sizeof(core_path));
		} else {
			log_msg("emud: core override %s unavailable", overrides.core);
		}
	}
	/* The system default may be a standalone emulator (PSP, beacon
	 * nightly 4): a launch that needs RetroArch (netplay,
	 * RetroAchievements) and names no emulator takes the first libretro
	 * core of the system instead. An explicit choice stays as it is. */
	if (!overrides.core[0] && (net[0] || achievements.enabled)) {
		char exe[PATH_MAX], cores[512], *item, *save = NULL;

		if (standalone_core(session.core, exe, sizeof(exe))) {
			available_cores(session.system, cores, sizeof(cores));
			for (item = strtok_r(cores, ",", &save); item;
			     item = strtok_r(NULL, ",", &save)) {
				if (standalone_core(item, exe, sizeof(exe)) ||
				    !strncmp(item, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)))
					continue;
				copy_text(session.core, sizeof(session.core), item);
				core_file(session.core, core_path, sizeof(core_path));
				log_msg("emud: %s for %s (netplay/achievements)", item, game);
				break;
			}
		}
	}
	user_emu = !strncmp(session.core, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX));
	if (user_emu && net[0])
		return "net";
	/* Native PICO-8 (EPIC-057): no libretro, states, netplay or
	 * RetroAchievements; it always starts from the beginning (PICO-8's
	 * own cartdata saves stay). */
	if (native_core(session.core)) {
		if (net[0] || net_core[0])
			return "no-core";
		if (!strncmp(mode, "slot:", 5))
			return "state";
		session.hardcore = false;
		session.menu = false;
		memset(&achievements, 0, sizeof(achievements));
		return launch_native(false, session.content);
	}
	{
		char exe[PATH_MAX];

		session.standalone = standalone_core(session.core, exe, sizeof(exe));
	}
	/* Which state the game starts from is decided further down; which
	 * emulator reads it, here: a state chosen in Start Game opens in the
	 * emulator that wrote it, for this session only. Resume goes on with
	 * the emulator in use; with none of its own, the other one of a pair
	 * (follow_state: the same corename, so the same states folder). */
	state_owners_of(session.system, &owners);
	if (!net[0] && !session.hardcore && strcmp(mode, "new")) {
		char state_sub[128], dir[PATH_MAX], name[NAME_MAX + 1], from[PATH_MAX];
		char folder[NAME_MAX + 1], theirs[64] = "";
		int slot, last = -1;

		snprintf(base, sizeof(base), USERS_DIR "/%s", session.user);
		sort_subdir(session.settings.state_sort, session.system, session.core,
			    session.content, state_sub, sizeof(state_sub));
		sorted_dir(dir, sizeof(dir), base, "states", state_sub);
		content_base_name(session.content, name, sizeof(name));
		if (psp_folder_game(session.system, session.content, folder, sizeof(folder))) {
			size_t n = strlen(dir);

			snprintf(dir + n, sizeof(dir) - n, "/%s", folder);
		}
		if (snprintf(from, sizeof(from), "%s/%s", dir, name) >= (int)sizeof(from)) {
			/* No state has such a name. */
		} else if (!strncmp(mode, "slot:", 5)) {
			const char *id = strchr(mode + 5, ':');

			slot = atoi(mode + 5);
			if (id) {
				/* slot:-1:<id>: an automatic state set aside. */
				parked_path(from, id + 1, path, sizeof(path));
				if (slot != AUTO_SLOT || !valid_core_id(id + 1) || !file_exists(path))
					return "state";
				copy_text(theirs, sizeof(theirs), id + 1);
			} else if (slot >= AUTO_SLOT && slot < session.settings.slots) {
				(void)foreign_state(&owners, from, slot, session.core, theirs, sizeof(theirs));
			}
			if (theirs[0] && !same_emulator(theirs, session.core)) {
				char cores[512], exe[PATH_MAX];

				if (!installed_emulator(session.system, theirs, cores, sizeof(cores)))
					return "state-core";
				log_msg("emud: the state is of %s, not %s", cores, session.core);
				copy_text(session.core, sizeof(session.core), cores);
				core_file(session.core, core_path, sizeof(core_path));
				session.standalone = standalone_core(session.core, exe, sizeof(exe));
				user_emu = false;
			}
		} else if (!has_own_state(&owners, from, session.settings.slots, session.core)) {
			slot = newest_state(&owners, from, session.settings.slots, NULL, &last);
			state_path(from, slot, path, sizeof(path));
			if (slot >= AUTO_SLOT)
				follow_state(&owners, path, core_path, sizeof(core_path));
		}
	}
	/* A standalone emulator: no netplay, no RetroAchievements (hardcore
	 * would only take the save states away). */
	if (session.standalone && net[0])
		return "net";
	if (session.standalone)
		session.hardcore = false;
	if (session.hardcore && !strncmp(mode, "slot:", 5))
		return "hardcore";
	if (net[0] && session.hardcore)
		return "hardcore";
	achievements.proxy = raproxy_ensure(session.user, &achievements);
	if (!strcmp(session.core, "mame") && resolved_machine[0]) {
		char cmd[PATH_MAX];

		if (mkdir_p(SESSION_DIR) != 0 ||
		    write_mame_cmd(session.content, cmd, sizeof(cmd)) != 0)
			return "storage";
		copy_text(session.content, sizeof(session.content), cmd);
	}

	/* Per-user configuration and progress; device-global cores, BIOS
	 * and cache (EPIC-003 ownership model). */
	snprintf(base, sizeof(base), USERS_DIR "/%s", session.user);
	snprintf(ra_dir, sizeof(ra_dir), "%s/appdata/retroarch", base);
	{
		char save_sub[128];
		char state_sub[128];
		char folder[NAME_MAX + 1];
		const char *slash = strrchr(session.content, '/');

		sort_subdir(session.settings.save_sort, session.system, session.core,
			    session.content, save_sub, sizeof(save_sub));
		sort_subdir(session.settings.state_sort, session.system, session.core,
			    session.content, state_sub, sizeof(state_sub));
		sorted_dir(saves, sizeof(saves), base, "saves", save_sub);
		sorted_dir(session.states_dir, sizeof(session.states_dir), base, "states", state_sub);
		if (psp_folder_game(session.system, session.content, folder, sizeof(folder))) {
			size_t len = strlen(session.states_dir);

			snprintf(session.states_dir + len, sizeof(session.states_dir) - len, "/%s", folder);
			snprintf(session.game_dir, sizeof(session.game_dir), "%.*s",
				 (int)(slash - session.content), session.content);
			/* PPSSPP's STRIP_PSP mode applies only when the save dir is named psp; otherwise use PSP/GAME/. */
			if (!strcasecmp(save_sub, "psp"))
				snprintf(session.game_mount, sizeof(session.game_mount), "%s/GAME/%s",
					 saves, folder);
			else
				snprintf(session.game_mount, sizeof(session.game_mount), "%s/PSP/GAME/%s",
					 saves, folder);
			if (mkdir_p(session.game_mount) != 0)
				return "storage";
		}
	}
	snprintf(screenshots, sizeof(screenshots), "%s/screenshots", base);
	snprintf(path, sizeof(path), "%s/config/remaps", ra_dir);
	if (mkdir_p(path) != 0 || mkdir_p(saves) != 0 ||
	    mkdir_p(session.states_dir) != 0 || mkdir_p(screenshots) != 0 ||
	    mkdir_p(DOWNLOADED_CORES) != 0 || mkdir_p(CACHE_DIR) != 0 ||
	    mkdir_p(BIOS_DIR) != 0)
		return "storage";
	if (!can_save(saves) || !can_save(session.states_dir)) {
		log_msg("emud: %s full or read-only", saves);
		notify_no_saving();
	}
	/* A user emulator: portsd runs it in the ports sandbox with these
	 * folders; the session is portsd's (Quick Menu pause/quit, play time). */
	if (user_emu) {
		place_bios(session.system);
		/* RetroArch sessions take it in their config writer. */
		copy_text(session.video, sizeof(session.video), overrides.video);
		return launch_user_emulator(saves, session.states_dir);
	}
	move_renamed_core_dirs(ra_dir);
	if (!strcmp(session.core, MELONDS_NUUBOS))
		migrate_nds_save(saves, session.content);
	wait_system_seed(session.core);
	place_bios(session.system);
	snprintf(path, sizeof(path), "%s/retroarch.cfg", ra_dir);
	if (seed_file(DEFAULT_RA_CFG, path) != 0)
		return "storage";
	copy_text(session.ra_cfg, sizeof(session.ra_cfg), path);
	copy_text(session.screenshots_dir, sizeof(session.screenshots_dir), screenshots);
	snprintf(path, sizeof(path), "%s/retroarch-core-options.cfg", ra_dir);
	if (seed_file(DEFAULT_CORE_OPTIONS, path) == 0) {
		char done[PATH_MAX];

		merge_missing_keys(DEFAULT_CORE_OPTIONS, path);
		snprintf(done, sizeof(done), "%s/core-option-updates", ra_dir);
		apply_core_option_updates(path, done);
	}
	copy_text(session.accuracy, sizeof(session.accuracy), overrides.accuracy);
	copy_text(session.resolution, sizeof(session.resolution), overrides.resolution);
	copy_text(session.frameskip, sizeof(session.frameskip), overrides.frameskip);
	apply_boot_options(path, session.settings.boot_screens);
	copy_text(session.core_options, sizeof(session.core_options), path);
	if (!strcmp(session.core, MELONDS_NUUBOS)) {
		char value[64];

		/* Layout and stylus as last chosen in this game; else the
		 * user's last layout and the stylus off. */
		for (int i = 0; i < NDS_LAYOUTS; i++)
			if (!strcmp(overrides.nds_layout, nds_layouts[i].name))
				write_core_option(path, "melonds_screen_layout", nds_layouts[i].value);
		if (!strcmp(overrides.stylus, "right") || !strcmp(overrides.stylus, "left") ||
		    !strcmp(overrides.stylus, "dpad")) {
			session.stylus = true;
			copy_text(session.stylus_control, sizeof(session.stylus_control), overrides.stylus);
		}
		write_core_option(path, "melonds_nuubos_stylus",
				  session.stylus ? session.stylus_control : "off");
		session.nds_corner = 0;
		for (int i = 0; i < NDS_CORNERS; i++)
			if (!strcmp(overrides.nds_corner, nds_corners[i]))
				session.nds_corner = i;
		write_core_option(path, "melonds_nuubos_pip_corner", nds_corners[session.nds_corner]);
		session.nds_autoswap = overrides.nds_autoswap[0] == '1';
		write_core_option(path, "melonds_nuubos_auto_swap", session.nds_autoswap ? "on" : "off");
		if (read_core_option(path, "melonds_screen_layout", value, sizeof(value)))
			for (int i = 0; i < NDS_LAYOUTS; i++)
				if (!strcmp(value, nds_layouts[i].value))
					session.nds_layout = i;
		if (overrides.accuracy[0])
			session_core_option("melonds_accuracy", overrides.accuracy);
	}
	if (!strncmp(session.core, "pcsx_rearmed", 12)) {
		/* PlayStation: a DualShock in every port (the core's default is
		 * the digital pad, which never vibrates). Games that do not know
		 * the DualShock see a digital pad: it starts in digital mode until
		 * the game asks for analog. A RetroArch core override, so other
		 * cores keep the plain joypad; a device the user chose is kept. */
		char override[PATH_MAX], value[16];
		FILE *fp;

		snprintf(override, sizeof(override), "%s/config/PCSX-ReARMed", ra_dir);
		if (mkdir_p(override) == 0) {
			snprintf(override, sizeof(override), "%s/config/PCSX-ReARMed/PCSX-ReARMed.cfg", ra_dir);
			if (access(override, F_OK) != 0 && (fp = fopen(override, "w")))
				fclose(fp);
			for (int port = 1; port <= 4; port++) {
				char key[32];

				snprintf(key, sizeof(key), "input_libretro_device_p%d", port);
				/* RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 1) */
				if (!read_core_option(override, key, value, sizeof(value)))
					write_core_option(override, key, "517");
			}
		}
	}
	if (!strcmp(session.core, "fuse")) {
		/* ZX Spectrum (user 2026-12-12: "no button mapping"): Fuse reads
		 * the pad only when its port is one of the Spectrum joysticks;
		 * RetroArch's default RetroPad device (1) left every button and
		 * the Select keyboard overlay dead. Kempston on port 1, the
		 * joystick most games know (A/X/Y fire, B up, L Enter, R Space,
		 * Select the keyboard overlay: the core's own map). A RetroArch
		 * core override; a device the user chose is kept. */
		char override[PATH_MAX], value[16];
		FILE *fp;

		snprintf(override, sizeof(override), "%s/config/Fuse", ra_dir);
		if (mkdir_p(override) == 0) {
			snprintf(override, sizeof(override), "%s/config/Fuse/Fuse.cfg", ra_dir);
			if (access(override, F_OK) != 0 && (fp = fopen(override, "w")))
				fclose(fp);
			/* RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 1) */
			if (!read_core_option(override, "input_libretro_device_p1", value, sizeof(value)))
				write_core_option(override, "input_libretro_device_p1", "513");
		}
	}
	if (!strcmp(session.system, "n64")) {
		/* The game's accessory in every player's slot, for both N64
		 * cores (ParaLLEl and Mupen64Plus, bundled or downloaded):
		 * Rumble Pak unless the game keeps Controller Pak saves. */
		const char *pak = !strcmp(overrides.n64_pak, "memory") ? "memory" : "rumble";
		static const char *const prefixes[] = { "parallel-n64-pak", "mupen64plus-pak" };

		for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++)
			for (int player = 1; player <= 4; player++) {
				char key[32];

				snprintf(key, sizeof(key), "%s%d", prefixes[i], player);
				write_core_option(path, key, pak);
			}
	}
	{
		/* 3D render resolution for this session: the game's choice, or
		 * Auto (PCSX ReARMed by the output; the others keep the user's
		 * option). A key RetroArch has not written yet holds the core's
		 * default, its native value, so that is what comes back. */
		const struct resolution_option *res = session.standalone ? NULL : resolution_option(session.core);
		const char *choice = overrides.resolution;
		char value[64];

		if (!session.standalone && flycast_core(session.core) && overrides.accuracy[0]) {
			if (!read_core_option(path, FLYCAST_SORTING, value, sizeof(value)))
				write_core_option(path, FLYCAST_SORTING, FLYCAST_SORTING_FAST);
			session_core_option(FLYCAST_SORTING, !strcmp(overrides.accuracy, "fast") ?
					    FLYCAST_SORTING_FAST : FLYCAST_SORTING_ACCURATE);
			if (!read_core_option(path, FLYCAST_SHADOWS, value, sizeof(value)))
				write_core_option(path, FLYCAST_SHADOWS, "disabled");
			session_core_option(FLYCAST_SHADOWS, !strcmp(overrides.accuracy, "fast") ?
					    "disabled" : "enabled");
		}

		if (res && !choice[0] && res->auto_hdmi)
			choice = hdmi_active() ? "2x" : "1x";
		if (res && choice[0]) {
			if (!read_core_option(path, res->key, value, sizeof(value)))
				write_core_option(path, res->key, res->x1);
			session_core_option(res->key, !strcmp(choice, "2x") ? res->x2 : res->x1);
		}
		if (j2me_core(session.core) && choice[0]) {
			core_option_or_default(path, "freej2me_resolution", "Auto",
					       value, sizeof(value));
			session_core_option("freej2me_resolution",
					    !strcmp(choice, "auto") ? "Auto" : choice);
		}
	}
	{
		/* Frameskip for this session: the game's (or its system's)
		 * choice; none = the user's core options. */
		const struct frameskip_option *fs = session.standalone ? NULL : frameskip_option(session.core);
		int mode = frameskip_mode(overrides.frameskip);
		char value[64];

		for (int k = 0; fs && mode >= 0 && k < 2 && fs->key[k]; k++) {
			if (!fs->value[k][mode])
				continue;
			if (!read_core_option(path, fs->key[k], value, sizeof(value)))
				write_core_option(path, fs->key[k], fs->initial[k]);
			session_core_option(fs->key[k], fs->value[k][mode]);
		}
	}
	if (!strncmp(session.core, "fceumm", 6) && nes_pal_dump(session.content)) {
		/* A PAL-only NES game whose file name has no region tag: FCEUmm's
		 * Auto would run it at the NTSC 60 Hz, 20 % fast. PAL for this
		 * session; a region the user chose stays. */
		char value[64];

		if (!read_core_option(path, "fceumm_region", value, sizeof(value))) {
			write_core_option(path, "fceumm_region", "Auto");
			copy_text(value, sizeof(value), "Auto");
		}
		if (!strcmp(value, "Auto")) {
			session_core_option("fceumm_region", "PAL");
			log_msg("emud: PAL-only NES dump, fceumm_region PAL for this session");
		}
	}
	if (!strcmp(session.core, "puae"))
		amiga_platform(path);
	if (!strcmp(session.core, "geolith"))
		neogeo_platform(path);

	seed_shader_preset(ra_dir);
	content_base_name(session.content, path, sizeof(path));
	snprintf(session.state_base, sizeof(session.state_base), "%s/%s",
		 session.states_dir, path);

	/* Starting point: RetroArch loads an entry slot (--entryslot) or the
	 * automatic state (savestate_auto_load). Hardcore always starts from
	 * the beginning. */
	if (!session.hardcore)
		swap_auto(&owners, session.state_base, session.core);
	if (session.hardcore) {
		(void)newest_state(&owners, session.state_base, session.settings.slots, session.core, &manual);
	} else if (!strcmp(mode, "resume")) {
		start = newest_state(&owners, session.state_base, session.settings.slots, session.core, &manual);
		/* Played on without leaving a state (another emulator, whose
		 * states are its own; hardcore): the old state would take the
		 * player back, and its save with it (TraceFractal, 2026-12-31).
		 * The states stay in Start Game. */
		if (start != NO_STATE &&
		    battery_mtime(saves, path) > state_mtime(session.state_base, start) + BATTERY_NEWER_S) {
			log_msg("emud: the game's own save is newer than its last state, no state loaded");
			start = NO_STATE;
		}
	} else if (!strncmp(mode, "slot:", 5)) {
		start = atoi(mode + 5);
		if (start < AUTO_SLOT || start >= session.settings.slots ||
		    state_mtime(session.state_base, start) < 0)
			return "state";
		(void)newest_state(&owners, session.state_base, session.settings.slots, session.core, &manual);
	} else if (!session.auto_state || session.settings.slot_rotation) {
		/* The player's own saves go on from the last one, not from slot 1. */
		(void)newest_state(&owners, session.state_base, session.settings.slots, session.core, &manual);
	}
	if (start == AUTO_SLOT)
		auto_load = true;
	else if (start >= 0)
		snprintf(entry_arg, sizeof(entry_arg), "%d", start);
	session.entry_state[0] = '\0';
	if (start >= 0 || start == AUTO_SLOT)
		state_path(session.state_base, start, session.entry_state, sizeof(session.entry_state));
	copy_text(session.saves_dir, sizeof(session.saves_dir), saves);
	if (write_session_cfg(ra_dir, saves, session.states_dir, screenshots,
			      &overrides, &achievements, auto_load, &shader) != 0)
		return "storage";

	session.input_fd = input_gamepads_on(false);
	if (session.input_fd < 0)
		log_msg("emud: inputd game gamepads unavailable");
	send_hotkeys();

	if (pipe2(in_pipe, O_CLOEXEC) != 0)
		return "spawn";
	if (pipe2(out_pipe, O_CLOEXEC) != 0) {
		close(in_pipe[0]);
		close(in_pipe[1]);
		return "spawn";
	}

	render_height = game_render_height(session.system);
	overscan = tv_overscan(session.system, &overrides);
	forget_ppsspp_copies();
	pid = fork_child();
	if (pid < 0) {
		close(in_pipe[0]);
		close(in_pipe[1]);
		close(out_pipe[0]);
		close(out_pipe[1]);
		return "spawn";
	}
	if (pid == 0) {
		char cfg[PATH_MAX];
		char *argv[24] = {
			(char *)RETROARCH_BIN, (char *)"--config", cfg,
			(char *)"--appendconfig", (char *)SESSION_CFG,
			/* "" disables RetroArch's automatic shader presets. */
			(char *)"--set-shader", (char *)shader,
		};
		int argc = 7;

		if (entry_arg[0]) {
			argv[argc++] = (char *)"--entryslot";
			argv[argc++] = entry_arg;
		}
		if (!strcmp(net, "host")) {
			argv[argc++] = (char *)"--host";
		} else if (net_address[0]) {
			argv[argc++] = (char *)"--connect";
			argv[argc++] = net_address;
			argv[argc++] = (char *)"--port";
			argv[argc++] = net_port;
		}
		/* Diagnostic mode (docs/dev/system.md): RetroArch logs everything,
		 * every session of the boot kept for the support bundle. */
		if (access(DIAG_ACTIVE, F_OK) == 0)
			argv[argc++] = (char *)"--verbose";
		argv[argc++] = (char *)"-L";
		argv[argc++] = core_path;
		bind_game_folder(session.content, sizeof(session.content));
		argv[argc++] = session.content;
		argv[argc] = NULL;
		snprintf(cfg, sizeof(cfg), "%s/retroarch.cfg", ra_dir);
		if (session.standalone) {
			char *sa_argv[] = { core_path, session.content, NULL };

			exec_session(core_path, sa_argv, base, ra_dir, in_pipe, out_pipe,
				     overscan, render_height);
		}
		exec_retroarch(argv, base, ra_dir, in_pipe, out_pipe, overscan, render_height);
	}

	close(in_pipe[0]);
	close(out_pipe[1]);
	session.pid = pid;
	session.stdin_fd = in_pipe[1];
	session.stdout_fd = out_pipe[0];
	(void)fcntl(session.stdin_fd, F_SETFL, O_NONBLOCK);
	(void)fcntl(session.stdout_fd, F_SETFL, O_NONBLOCK);
	session.state = SESSION_RUNNING;
	/* Load State and the slot shown follow the state the game started
	 * from, else the most recent numbered slot. */
	session.slot = start >= 0 ? start : manual;
	session.paused = false;
	session.fps = 0;
	session.overlay_tick_ms = monotonic_ms() + OVERLAY_TICK_MS;
	session.fast_forward = false;
	session.cpu_level = first_cpu_level(session.system, overrides.cpu_level);
	session.cpu_behind = session.cpu_good = 0;
	game_cpu_grace(GAME_CPU_START_GRACE_MS);
	game_cpu_update();
	session.started_ms = monotonic_ms();
	copy_text(session.net_launch, sizeof(session.net_launch), net_address[0] ? "connect" : net);
	/* The user's cheats for the game (never with netplay or hardcore).
	 * RetroArch restores the cheats it saved in its own file of the game
	 * when it last closed (<core>/<game>.cht, those turned on included):
	 * without cheats of the user's they are cleared. */
	if (!cheats_blocked() && overrides.cheats[0]) {
		struct cheat_list lists[MAX_CHEAT_LISTS];
		int count = cheat_lists(session.system, session.rom, lists);
		char file[PATH_MAX];

		current_cheat_file(&overrides, lists, count, file, sizeof(file));
		apply_session_cheats(&overrides, file);
	} else {
		ra_command("CHEATS_LOAD");
	}
	log_msg("emud: launch game=%s system=%s core=%s pid=%d user=%s start=%d shader=%s render=%d hardcore=%d net=%s cheats=%d",
		session.game, session.system, session.core, (int)pid,
		session.user, start, shader[0] ? shader : "none", render_height,
		session.hardcore ? 1 : 0, net[0] ? net : "-", session.cheats_on);
	library_session("SESSION_BEGIN", session.game);
	notify_subscribers();
	return NULL;
}

/* The active user's RetroArch directory, configuration seeded from the
 * nuubOS defaults (first use, or after RESET_RETROARCH). */
static const char *prepare_user_retroarch(char *base, size_t base_size,
					  char *ra_dir, size_t ra_size)
{
	char path[PATH_MAX];

	snprintf(base, base_size, USERS_DIR "/%s", session.user);
	snprintf(ra_dir, ra_size, "%s/appdata/retroarch", base);
	snprintf(path, sizeof(path), "%s/config/remaps", ra_dir);
	if (mkdir_p(path) != 0 || mkdir_p(DOWNLOADED_CORES) != 0 ||
	    mkdir_p(CACHE_DIR) != 0 || mkdir_p(BIOS_DIR) != 0)
		return "storage";
	move_renamed_core_dirs(ra_dir);
	snprintf(path, sizeof(path), "%s/retroarch.cfg", ra_dir);
	if (seed_file(DEFAULT_RA_CFG, path) != 0)
		return "storage";
	copy_text(session.ra_cfg, sizeof(session.ra_cfg), path);
	snprintf(path, sizeof(path), "%s/retroarch-core-options.cfg", ra_dir);
	if (seed_file(DEFAULT_CORE_OPTIONS, path) == 0) {
		char done[PATH_MAX];

		merge_missing_keys(DEFAULT_CORE_OPTIONS, path);
		snprintf(done, sizeof(done), "%s/core-option-updates", ra_dir);
		apply_core_option_updates(path, done);
	}
	copy_text(session.core_options, sizeof(session.core_options), path);
	seed_shader_preset(ra_dir);
	return NULL;
}

/*
 * MENU (the RetroArch application, user request 2026-10-27): RetroArch's
 * own menu without a game, with the active user's configuration, for what
 * is not per game (drivers, core downloads, RetroArch's own options). The
 * session has no states, no library entry and no hotkey but Quit; the
 * session configuration (paths, drivers, input ports) is the games' one,
 * with the plain integer picture (no bezel, no CRT) for content started
 * from RetroArch's menu.
 */
static const char *launch_menu(void)
{
	char base[160];
	char ra_dir[256];
	char saves[PATH_MAX];
	char states[PATH_MAX];
	char screenshots[PATH_MAX];
	struct game_overrides overrides;
	struct achievements achievements;
	const char *shader = "";
	const char *error;
	int in_pipe[2];
	int out_pipe[2];
	pid_t pid;

	if (session.state != SESSION_IDLE)
		return "busy";
	if (!read_active_user(session.user, sizeof(session.user)))
		return "no-user";
	load_settings(session.user, &session.settings);
	session.menu = true;
	if ((error = prepare_user_retroarch(base, sizeof(base), ra_dir, sizeof(ra_dir)))) {
		reset_session();
		return error;
	}
	snprintf(saves, sizeof(saves), "%s/saves", base);
	snprintf(states, sizeof(states), "%s/states", base);
	snprintf(screenshots, sizeof(screenshots), "%s/screenshots", base);
	if (mkdir_p(saves) != 0 || mkdir_p(states) != 0 || mkdir_p(screenshots) != 0) {
		reset_session();
		return "storage";
	}
	memset(&overrides, 0, sizeof(overrides));
	copy_text(overrides.aspect, sizeof(overrides.aspect), "integer");
	load_achievements(session.user, &achievements);
	if (write_session_cfg(ra_dir, saves, states, screenshots, &overrides,
			      &achievements, false, &shader) != 0) {
		reset_session();
		return "storage";
	}

	session.input_fd = input_gamepads_on(false);
	if (session.input_fd < 0)
		log_msg("emud: inputd game gamepads unavailable");
	send_hotkeys();

	if (pipe2(in_pipe, O_CLOEXEC) != 0) {
		reset_session();
		return "spawn";
	}
	if (pipe2(out_pipe, O_CLOEXEC) != 0) {
		close(in_pipe[0]);
		close(in_pipe[1]);
		reset_session();
		return "spawn";
	}
	pid = fork_child();
	if (pid < 0) {
		close(in_pipe[0]);
		close(in_pipe[1]);
		close(out_pipe[0]);
		close(out_pipe[1]);
		reset_session();
		return "spawn";
	}
	if (pid == 0) {
		char *argv[10] = {
			(char *)RETROARCH_BIN, (char *)"--config", session.ra_cfg,
			(char *)"--appendconfig", (char *)SESSION_CFG,
			(char *)"--set-shader", (char *)shader, (char *)"--menu",
		};
		int argc = 8;

		if (access(DIAG_ACTIVE, F_OK) == 0)
			argv[argc++] = (char *)"--verbose";
		argv[argc] = NULL;
		exec_retroarch(argv, base, ra_dir, in_pipe, out_pipe, -1, 0);
	}

	close(in_pipe[0]);
	close(out_pipe[1]);
	session.pid = pid;
	session.stdin_fd = in_pipe[1];
	session.stdout_fd = out_pipe[0];
	(void)fcntl(session.stdin_fd, F_SETFL, O_NONBLOCK);
	(void)fcntl(session.stdout_fd, F_SETFL, O_NONBLOCK);
	session.state = SESSION_RUNNING;
	session.started_ms = monotonic_ms();
	session.overlay_tick_ms = monotonic_ms() + OVERLAY_TICK_MS;
	log_msg("emud: launch retroarch menu pid=%d user=%s", (int)pid, session.user);
	notify_subscribers();
	return NULL;
}

/*
 * RESET_RETROARCH (Settings → System → Recovery, user request 2026-10-27):
 * the active user's own emulator configuration back to the nuubOS
 * defaults: retroarch.cfg, the core options, the changes learned from
 * RetroArch's menu (LEARNED_CFG), config/ (core and game overrides,
 * remaps, the shader preset) and the standalone emulators' settings
 * (appdata/<id>) go, and the next session seeds them again. Saves, states, screenshots, playlists and nuubOS's Game
 * Settings stay.
 */
static void reset_retroarch(struct client *c)
{
	static const char *const files[] = {
		"retroarch.cfg", "retroarch-core-options.cfg", "core-option-updates", LEARNED_CFG, NULL,
	};
	char user[64];
	char path[PATH_MAX];
	pid_t pid;
	int status = -1;

	if (session.state != SESSION_IDLE) {
		reply(c, "ERR busy\n");
		return;
	}
	if (!read_active_user(user, sizeof(user))) {
		reply(c, "ERR no-user\n");
		return;
	}
	for (int i = 0; files[i]; i++) {
		snprintf(path, sizeof(path), USERS_DIR "/%s/appdata/retroarch/%s", user, files[i]);
		if (unlink(path) != 0 && errno != ENOENT) {
			reply(c, "ERR storage\n");
			return;
		}
	}
	snprintf(path, sizeof(path), USERS_DIR "/%s/appdata/retroarch/config", user);
	pid = fork_child();
	if (pid == 0) {
		/* With the settings of the standalone emulators (appdata/<id>,
		 * seeded again at their next start). */
		char *argv[40] = { "rm", "-rf", path };
		int n = 3;
		DIR *dir = opendir(STANDALONE_DIR);
		struct dirent *de;

		while (dir && n < 39 && (de = readdir(dir)) != NULL) {
			char *dirpath;

			if (de->d_name[0] == '.' ||
			    asprintf(&dirpath, USERS_DIR "/%s/appdata/%s", user, de->d_name) < 0)
				continue;
			argv[n++] = dirpath;
		}
		argv[n] = NULL;
		execv("/bin/rm", argv);
		_exit(127);
	}
	while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		reply(c, "ERR storage\n");
		return;
	}
	sync();
	log_msg("emud: retroarch configuration of %s reset", user);
	reply(c, "OK\n");
}

/* The end of a disc change: the new disc goes in. */
static void close_disc_tray(void)
{
	session.disc_insert_ms = 0;
	ra_command("SET_DISK_EJECTED 0");
	ra_command("GET_DISK");
}

/* Host Game over a running game goes on from here whatever Automatic Save
 * says: its quit is not the player's. */
static bool saves_by_itself(void)
{
	return !session.hardcore && (session.auto_state || session.relaunch_host);
}

static void request_quit(void)
{
	if (session.state != SESSION_RUNNING)
		return;
	if (native_core(session.core)) {
		/* No save states: let a screenshot finish, then SIGTERM makes
		 * PICO-8 save its config and exit cleanly. */
		if (session.shot_fd > 0) {
			session.quit_requested = true;
			notify_subscribers();
			return;
		}
		session.state = SESSION_EXITING;
		session.quit_deadline_ms = monotonic_ms() + QUIT_TIMEOUT_MS;
		if (session.paused) {
			kill(session.pid, SIGCONT);
			session.paused = false;
		}
		if (session.pid > 0)
			kill(session.pid, SIGTERM);
		notify_subscribers();
		return;
	}
	/* Never save or close with the tray open. */
	if (session.disc_insert_ms)
		close_disc_tray();
	/* Silent from here on (RetroArch patch 0011): the game runs unpaused
	 * while the quit state is written and the content closes, and its
	 * audio stuttered meanwhile (user report 2026-10-18). */
	ra_command("SET_MUTED 1");
	/* Not while a screenshot is being written: RetroArch's state save
	 * (whose thumbnail goes through the same screenshot path) then never
	 * completed, the quit waited for its 10 s timeout and the progress was
	 * not saved (2 of 3 quits right after a screenshot, 2026-10-22).
	 * finish_screenshot() comes back here once the PNG is written (or its
	 * 5 s timeout ran out). */
	if (session.shot_fd > 0) {
		session.quit_requested = true;
		notify_subscribers();
		return;
	}
	/* With slot rotation RetroArch's automatic slot is off: the progress
	 * goes into the next slot first (once; a failed save still quits).
	 * A standalone emulator has no automatic slot of its own: without
	 * rotation the automatic state is asked for here; RetroArch's is off
	 * without Automatic Save too. */
	if ((session.settings.slot_rotation || session.standalone || !session.auto_state) && saves_by_itself() &&
	    !session.menu && !session.quit_saved) {
		session.quit_requested = true;
		notify_subscribers();
		if (session.pending != PENDING_NONE)
			return;
		session.quit_saved = true;
		if (session.settings.slot_rotation ? save_next(true) : begin_save(AUTO_SLOT, true))
			return;
	}
	session.state = SESSION_EXITING;
	session.quit_deadline_ms = monotonic_ms() + QUIT_TIMEOUT_MS;
	/* Unpause first: a paused RetroArch still reads commands, but the
	 * quit must also flush SRAM through the normal content close. */
	ra_command("SET_PAUSED 0");
	ra_command("QUIT");
	notify_subscribers();
}

/* Continue Last Game at Start (user, 2026-12-27; off by default): the game a
 * Power Off closes, for nuubUI at the next start (LAST_GAME). One line for the
 * console, "<user>\t<game>", not one per user: whoever comes in, it is good
 * for one start only. */
static void remember_last_game(void)
{
	FILE *fp;

	(void)unlink(LAST_GAME_FILE);
	if (session.state == SESSION_IDLE || session.menu || session.splore ||
	    !session.game[0] || session.netplay != NET_OFF ||
	    !session.settings.resume_at_start)
		return;
	fp = fopen(LAST_GAME_FILE, "w");
	if (!fp) {
		log_msg("emud: last game not kept: %s", strerror(errno));
		return;
	}
	fprintf(fp, "%s\t%s\n", session.user, session.game);
	(void)fflush(fp);
	(void)fsync(fileno(fp));
	fclose(fp);
}

/* LAST_GAME: "OK <game>" once after the Power Off that closed it, if it was
 * the active user's and the setting is still on. Forgotten before it starts:
 * a game that hangs the console cannot do it again. */
static void last_game(struct client *c)
{
	struct emu_settings e;
	char line[256] = "", user[64], out[128];
	char *game;
	FILE *fp;

	/* The user picker is still open: ask again. */
	if (!read_active_user(user, sizeof(user))) {
		reply(c, "ERR wait\n");
		return;
	}
	fp = fopen(LAST_GAME_FILE, "r");
	if (fp) {
		if (!fgets(line, sizeof(line), fp))
			line[0] = '\0';
		fclose(fp);
		(void)unlink(LAST_GAME_FILE);
		sync();
	}
	line[strcspn(line, "\n")] = '\0';
	game = strchr(line, '\t');
	if (!game) {
		reply(c, "ERR none\n");
		return;
	}
	*game++ = '\0';
	load_settings(user, &e);
	if (strcmp(line, user) || !*game || !e.resume_at_start) {
		reply(c, "ERR none\n");
		return;
	}
	snprintf(out, sizeof(out), "OK %.100s\n", game);
	reply(c, out);
}

/* A PRE_POWER hook waits for the automatic state (and, before
 * restart/poweroff, for RetroArch to exit and write its save files). */
static void finish_power_wait(void)
{
	struct client *c;

	if (session.power_client < 0)
		return;
	if (session.pending != PENDING_NONE)
		return;
	/* Else the menu came up after the wake (Discord, TraceFractal
	 * 2026-12-29): the answer was 50 ms earlier than it, once in three. */
	if (session.menu_deadline_ms && monotonic_ms() < session.menu_deadline_ms &&
	    session.state == SESSION_RUNNING && access(QUICK_MENU_SHOWN, F_OK) != 0)
		return;
	session.menu_deadline_ms = 0;
	if (strcmp(session.power_action, "sleep") != 0) {
		if (session.state == SESSION_RUNNING)
			request_quit();
		if (session.state != SESSION_IDLE)
			return;
	}
	c = &clients[session.power_client];
	session.power_client = -1;
	reply(c, "OK\n");
}

/* Saves and states just changed: the automatic backup to the games card
 * runs now if it is on (docs/dev/platform.md "SD2 = games card"). The
 * helper only submits a job; it is reaped like any child. */
static void trigger_backup(void)
{
	pid_t pid = fork_child();

	if (pid == 0) {
		int null = open("/dev/null", O_RDWR | O_CLOEXEC);

		if (null >= 0) {
			dup2(null, STDIN_FILENO);
			dup2(null, STDOUT_FILENO);
			dup2(null, STDERR_FILENO);
		}
		execl("/usr/sbin/nuubos-sd2-backup", "nuubos-sd2-backup", "trigger",
		      "session-end", (char *)NULL);
		_exit(127);
	}
}

static void child_exited(int status)
{
	long long ran = monotonic_ms() - session.started_ms;
	bool failed = (WIFEXITED(status) && WEXITSTATUS(status) != 0) ||
		      WIFSIGNALED(status);
	int power_client = session.power_client;
	bool native = native_core(session.core);
	bool splore = session.splore;
	bool relaunch_native = session.relaunch_native && power_client < 0;
	/* Host Game: the same game again, from the progress its quit just
	 * saved, as a netplay host. Native PICO-8 Restart Game starts the
	 * same game (or Splore) again from the beginning. */
	bool relaunch = (session.relaunch_host && !failed && power_client < 0) ||
			relaunch_native;
	char game[sizeof(session.game)];

	log_msg("emud: %s exited pid=%d status=%d after %lld ms",
		native ? "pico8" : "retroarch", (int)session.pid, status, ran);
	if (session.pending != PENDING_NONE && !session.pending_quiet)
		notify_state("game.state.failed", session.pending_slot,
			     session.pending == PENDING_SAVE ? "save" : "load");
	library_session("SESSION_END", session.game);
	if (native && splore)
		sync_splore_carts(session.user);
	if (failed && session.state == SESSION_RUNNING)
		notify_failed(ran < START_FAILURE_MS ? "start" : "crash");
	if (session.shot_fd > 0)
		notify_screenshot(false);
	if (!native) {
		learn_user_changes();
		restore_user_keys();
		/* After RetroArch wrote its options at exit. */
		restore_session_core_options();
	}
	copy_text(game, sizeof(game), session.game);
	reset_session();
	if (relaunch) {
		const char *error;

		if (relaunch_native && splore)
			error = launch_splore();
		else if (relaunch_native)
			error = launch(game, "new", "");
		else
			error = launch(game, "continue", "host");
		if (!error)
			return;
		log_msg("emud: relaunch refused: %s", error);
		reset_session();
		notify_failed("start");
	}
	notify_subscribers();
	if (power_client >= 0 && clients[power_client].fd >= 0)
		reply(&clients[power_client], "OK\n");
	else
		trigger_backup();
}

static void reap_children(void)
{
	char drain[32];
	int status;
	pid_t pid;

	while (read(sigchld_pipe[0], drain, sizeof(drain)) > 0)
		;
	while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
		if (pid == session.pid)
			child_exited(status);
		else if (pid == seed_pid)
			seed_pid = -1;
		else if (pid == raproxy_pid) {
			log_msg("emud: offline achievements proxy exited");
			raproxy_pid = -1;
			raproxy_user[0] = '\0';
		}
	}
}

static int session_timeout_ms(void)
{
	long long now = monotonic_ms();
	long long deadline = -1;

	if (session.pending != PENDING_NONE)
		deadline = session.pending_deadline_ms;
	if (session.state == SESSION_EXITING &&
	    (deadline < 0 || session.quit_deadline_ms < deadline))
		deadline = session.quit_deadline_ms;
	if (session.shot_fd > 0 && (deadline < 0 || session.shot_deadline_ms < deadline))
		deadline = session.shot_deadline_ms;
	if (discovery.fd >= 0 && (deadline < 0 || discovery.deadline_ms < deadline))
		deadline = discovery.deadline_ms;
	if (session.state == SESSION_RUNNING && (session.settings.overlay || game_cpu_watching()) &&
	    (deadline < 0 || session.overlay_tick_ms < deadline))
		deadline = session.overlay_tick_ms;
	if (session.state == SESSION_RUNNING && session.disc_insert_ms && !session.paused &&
	    (deadline < 0 || session.disc_insert_ms < deadline))
		deadline = session.disc_insert_ms;
	/* Quick Menu on Sleep: a look every 20 ms, a second at most. */
	if (session.menu_deadline_ms && session.power_client >= 0 &&
	    session.pending == PENDING_NONE && (deadline < 0 || now + 20 < deadline))
		deadline = now + 20;
	if (deadline < 0)
		return -1;
	if (deadline <= now)
		return 0;
	return deadline - now > INT_MAX ? INT_MAX : (int)(deadline - now);
}

static void finish_discovery(void);

static void session_timers(void)
{
	long long now = monotonic_ms();

	if (session.shot_fd > 0 && now >= session.shot_deadline_ms)
		finish_screenshot(false);
	if (discovery.fd >= 0 && now >= discovery.deadline_ms)
		finish_discovery();
	/* Performance overlay: ask RetroArch for its frame rate; the reply
	 * updates the snapshot the Quick Menu draws from. Not while paused
	 * (the Quick Menu hides the overlay then). */
	if (session.state == SESSION_RUNNING && (session.settings.overlay || game_cpu_watching()) &&
	    now >= session.overlay_tick_ms) {
		if (!session.paused)
			ra_command("GET_FPS");
		session.overlay_tick_ms = now + OVERLAY_TICK_MS;
		game_cpu_update();
	}
	if (session.state == SESSION_RUNNING && session.disc_insert_ms && !session.paused &&
	    now >= session.disc_insert_ms)
		close_disc_tray();
	if (session.pending != PENDING_NONE && now >= session.pending_deadline_ms) {
		log_msg("emud: state operation slot %d timed out", session.pending_slot);
		finish_pending(false);
	}
	if (session.menu_deadline_ms && session.power_client >= 0)
		finish_power_wait();
	if (session.state == SESSION_EXITING && now >= session.quit_deadline_ms) {
		if (!session.term_sent) {
			log_msg("emud: retroarch did not quit, SIGTERM");
			kill(session.pid, SIGTERM);
			session.term_sent = true;
			session.quit_deadline_ms = now + KILL_TIMEOUT_MS;
		} else if (!session.kill_sent) {
			log_msg("emud: retroarch did not terminate, SIGKILL");
			kill(-session.pid, SIGKILL);
			session.kill_sent = true;
			session.quit_deadline_ms = now + KILL_TIMEOUT_MS;
		}
	}
}

/* ------------------------------------------------------------------ */
/* Screenshots (EPIC-021)                                              */
/* ------------------------------------------------------------------ */

static void finish_screenshot(bool ok)
{
	if (session.shot_fd > 0)
		close(session.shot_fd);
	session.shot_fd = -1;
	notify_screenshot(ok);
	log_msg("emud: screenshot %s", ok ? "saved" : "failed");
	if (session.quit_requested && session.state == SESSION_RUNNING)
		request_quit();
}

/* RetroArch writes the PNG of its own rendering (never the composited
 * screen, so the Quick Menu is not in it); success is reported only once a
 * new PNG is closed in the user's screenshot folder. */
static bool begin_screenshot(void)
{
	if (session.state != SESSION_RUNNING || session.shot_fd > 0)
		return false;
	session.shot_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (session.shot_fd < 0 ||
	    inotify_add_watch(session.shot_fd, session.screenshots_dir,
			      IN_CLOSE_WRITE | IN_MOVED_TO) < 0) {
		if (session.shot_fd >= 0)
			close(session.shot_fd);
		session.shot_fd = -1;
		notify_screenshot(false);
		return false;
	}
	session.shot_deadline_ms = monotonic_ms() + SCREENSHOT_TIMEOUT_MS;
	if (native_core(session.core)) {
		/* PICO-8's own screenshot key (F6) on inputd's stream keyboard;
		 * it writes to desktop_path (the user's screenshots folder). */
		if (session.input_fd < 0 ||
		    write_all(session.input_fd, "PADKEY F6\n", 10) != 0) {
			finish_screenshot(false);
			return false;
		}
	} else {
		ra_command("SCREENSHOT");
	}
	return true;
}

static void process_shot_watch(void)
{
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	ssize_t n;
	bool done = false;

	while ((n = read(session.shot_fd, buf, sizeof(buf))) > 0) {
		for (char *p = buf; p < buf + n;) {
			struct inotify_event *ev = (struct inotify_event *)p;
			size_t len = ev->len ? strlen(ev->name) : 0;

			if (len > 4 && !strcasecmp(ev->name + len - 4, ".png"))
				done = true;
			p += sizeof(*ev) + ev->len;
		}
	}
	if (done)
		finish_screenshot(true);
}

/* ------------------------------------------------------------------ */
/* Commands                                                            */
/* ------------------------------------------------------------------ */

static int step_slot(int slot, int delta)
{
	int last = session.settings.slots - 1;

	slot += delta;
	if (slot > last)
		return 0;
	if (slot < 0)
		return last;
	return slot;
}

/* Controller hotkeys from nuubos-inputd (Quick Menu button + chord): the
 * same session actions as the Quick Menu, with the outcome as an OSD
 * notification. */
/* melonDS-nuubOS screen layout, live (RetroArch 0009): the hotkey's next
 * one or the Quick Menu's Screen Layout choice. */
/* The game's layout and stylus as the user left them, for its next launch. */
static void save_nds_choice(void)
{
	struct game_overrides o;

	load_overrides(session.user, session.game, &o);
	copy_text(o.nds_layout, sizeof(o.nds_layout), nds_layouts[session.nds_layout].name);
	copy_text(o.stylus, sizeof(o.stylus), session.stylus ? session.stylus_control : "off");
	copy_text(o.nds_corner, sizeof(o.nds_corner), session.nds_corner ? nds_corners[session.nds_corner] : "");
	copy_text(o.nds_autoswap, sizeof(o.nds_autoswap), session.nds_autoswap ? "1" : "");
	if (save_overrides(session.user, session.game, &o) != 0)
		log_msg("emud: saving the NDS layout of %s failed", session.game);
}

static void set_nds_layout(int layout)
{
	if (layout < 0 || layout >= NDS_LAYOUTS)
		return;
	session.nds_layout = layout;
	save_nds_choice();
	ra_command("SET_CORE_OPTION melonds_screen_layout %s",
		   nds_layouts[layout].value);
	notify_screens(layout);
	notify_subscribers();
}

/* Picture in Picture corner, live (Quick Menu, GitHub #5). */
static void set_nds_corner(int corner)
{
	if (corner < 0 || corner >= NDS_CORNERS)
		return;
	session.nds_corner = corner;
	save_nds_choice();
	ra_command("SET_CORE_OPTION melonds_nuubos_pip_corner %s", nds_corners[corner]);
	notify_subscribers();
}

/* Auto Swap Screens, live (Quick Menu, melonDS patch 0028). */
static void set_nds_autoswap(bool on)
{
	session.nds_autoswap = on;
	save_nds_choice();
	ra_command("SET_CORE_OPTION melonds_nuubos_auto_swap %s", on ? "on" : "off");
	notify_subscribers();
}

static void handle_hotkey(const char *action)
{
	if (session.state != SESSION_RUNNING)
		return;
	log_msg("emud: hotkey %s", action);
	if (session.menu && strcmp(action, "quit") != 0)
		return;
	if (native_core(session.core)) {
		if (!strcmp(action, "quit"))
			request_quit();
		else if (!strcmp(action, "screenshot"))
			(void)begin_screenshot();
		return;
	}
	if (session.hardcore &&
	    (!strcmp(action, "save_state") || !strcmp(action, "load_state") ||
	     !strcmp(action, "slot_next") || !strcmp(action, "slot_prev") ||
	     !strcmp(action, "fast_forward"))) {
		notify_hardcore();
		return;
	}
	if (!strcmp(action, "save_state")) {
		if (save_next(false))
			notify_subscribers();
	} else if (!strcmp(action, "quit")) {
		request_quit();
	} else if (!strcmp(action, "load_state")) {
		if (session.pending == PENDING_NONE)
			begin_load(session.slot);
	} else if (!strcmp(action, "slot_next") || !strcmp(action, "slot_prev")) {
		session.slot = step_slot(session.slot,
					 !strcmp(action, "slot_next") ? 1 : -1);
		notify_slot(session.slot);
		notify_subscribers();
	} else if (!strcmp(action, "screenshot")) {
		(void)begin_screenshot();
	} else if (!strcmp(action, "screen_layout")) {
		/* melonDS-nuubOS only: the next layout, live (RetroArch 0009). */
		if (strcmp(session.core, MELONDS_NUUBOS) != 0)
			return;
		set_nds_layout((session.nds_layout + 1) % NDS_LAYOUTS);
	} else if (!strncmp(action, "stylus", 6)) {
		/* "stylus <right|left|dpad>": inputd names the control of the
		 * controller used; the hotkey turns the stylus on and off. */
		const char *control = action[6] == ' ' ? action + 7 : "right";

		if (strcmp(session.core, MELONDS_NUUBOS) != 0) {
			log_msg("stylus hotkey ignored: core %s", session.core);
			return;
		}
		if (strcmp(control, "right") && strcmp(control, "left") && strcmp(control, "dpad"))
			control = "right";
		session.stylus = !session.stylus;
		copy_text(session.stylus_control, sizeof(session.stylus_control), control);
		ra_command("SET_CORE_OPTION melonds_nuubos_stylus %s",
			   session.stylus ? control : "off");
		notify_stylus(session.stylus ? control : "off");
		/* Community report 2026-10-25 ("the DS stylus does not work"): the
		 * control inputd chose for this controller is the first suspect. */
		log_msg("stylus %s (requested control %s)", session.stylus ? control : "off", action + 6);
		save_nds_choice();
		notify_subscribers();
	} else if (!strcmp(action, "fast_forward")) {
		session.fast_forward = !session.fast_forward;
		ra_command("FAST_FORWARD");
		if (!session.fast_forward)
			game_cpu_grace(GAME_CPU_GRACE_MS);
		game_cpu_update();
		notify_fast_forward(session.fast_forward);
		notify_subscribers();
	}
}

static void process_input_link(void)
{
	char buf[128];
	ssize_t n = read(session.input_fd, buf, sizeof(buf));

	if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
		/* inputd restarted: take the gamepads again. */
		close(session.input_fd);
		session.input_used = 0;
		session.input_fd = input_gamepads_on(native_core(session.core));
		send_hotkeys();
		return;
	}
	for (ssize_t i = 0; i < n; i++) {
		if (buf[i] == '\n') {
			session.input_buf[session.input_used] = '\0';
			if (!strncmp(session.input_buf, "HOTKEY ", 7))
				handle_hotkey(session.input_buf + 7);
			session.input_used = 0;
		} else if (session.input_used + 1 < sizeof(session.input_buf)) {
			session.input_buf[session.input_used++] = buf[i];
		} else {
			session.input_used = 0;
		}
	}
}

static bool running(struct client *c)
{
	if (session.state == SESSION_RUNNING && !session.menu)
		return true;
	reply(c, session.menu ? "ERR menu\n" : "ERR no-session\n");
	return false;
}

/* Any running session, the RetroArch menu included (QUIT, PAUSE, RESUME). */
static bool session_running(struct client *c)
{
	if (session.state == SESSION_RUNNING)
		return true;
	reply(c, "ERR no-session\n");
	return false;
}

/* Games of a system with their own value for a System Settings key; with
 * reset those values go (the game follows its system again; its layout,
 * stylus, cheats stay). */
static int system_games(const char *user, const char *system, bool reset)
{
	char dir[PATH_MAX];
	char path[PATH_MAX + 300];
	char command[96];
	char answer[PATH_MAX + 128];
	struct dirent *e;
	DIR *d;
	int n = 0;

	snprintf(dir, sizeof(dir), USERS_DIR "/%s/" GAME_SETTINGS_SUBDIR, user);
	if (!(d = opendir(dir)))
		return 0;
	while ((e = readdir(d))) {
		struct game_overrides o;
		char game[64];
		char *dot;
		size_t len;

		copy_text(game, sizeof(game), e->d_name);
		if (!(dot = strstr(game, ".conf")) || dot[5])
			continue;
		*dot = '\0';
		if (!valid_game(game))
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		load_overrides_at(path, &o);
		if (!system_keys_set(&o))
			continue;
		snprintf(command, sizeof(command), "RESOLVE\t%s", game);
		len = strlen(system);
		if (library_request(command, answer, sizeof(answer)) != 0 || strncmp(answer, "OK ", 3) ||
		    strncmp(answer + 3, system, len) || answer[3 + len] != '\t')
			continue;
		n++;
		if (reset) {
			clear_system_keys(&o);
			if (save_overrides(user, game, &o) != 0)
				log_msg("emud: resetting the settings of %s failed", game);
		}
	}
	closedir(d);
	return n;
}

/* GAME_SETTINGS <game> <system> [<content path>] | GAME_SET <game> <system> <key> <value> |
 * GAME_RESET <game>; System Settings (GitHub #12): SYSTEM_SETTINGS
 * <system> | SYSTEM_SET <system> <key> <value> | SYSTEM_RESET <system> |
 * SYSTEM_RESET_GAMES <system> (the games' own values of these keys go);
 * for the active user. A game's unset key follows its system, a system's
 * the default. GAME_SETTINGS also lists the system's values (system_*),
 * SYSTEM_SETTINGS the games with their own values (games=). Controls:
 * pad= the system's buttons (pad_layouts), remap= / system_remap= the
 * controls set ("control:target,..."), keys remap_<control> and remap. */
/* Whether the core a game or system would run is FreeJ2ME-Plus: its
 * Resolution override takes a phone WxH (or "auto"). */
static bool override_core_j2me(const char *system, const struct game_overrides *o,
			       const struct game_overrides *sys)
{
	char cores[512], core[64], path[PATH_MAX];

	available_cores(system, cores, sizeof(cores));
	if (o->core[0] && list_has(cores, o->core))
		copy_text(core, sizeof(core), o->core);
	else if (sys->core[0] && list_has(cores, sys->core))
		copy_text(core, sizeof(core), sys->core);
	else if (resolve_core(system, core, sizeof(core), path, sizeof(path)))
		;
	else
		return false;
	return j2me_core(core);
}

static void handle_game_settings(struct client *c, const char *verb, char *arg)
{
	char *fields[4] = { arg, NULL, NULL, NULL };
	bool scope_system = !strncmp(verb, "SYSTEM_", 7);
	const char *game = NULL, *system;
	char *key, *value;
	char user[64];
	char cores[512];
	char def_core[64];
	char def_path[PATH_MAX];
	struct game_overrides o, sys;
	int n = 1;

	for (char *p = arg; *p && n < 4; p++)
		if (*p == '\t') {
			*p = '\0';
			fields[n++] = p + 1;
		}
	if (scope_system) {
		system = fields[0];
		key = fields[1];
		value = fields[2];
	} else {
		game = fields[0];
		system = fields[1];
		key = fields[2];
		value = fields[3];
		if (!valid_game(game)) {
			reply(c, "ERR game\n");
			return;
		}
	}
	if (!read_active_user(user, sizeof(user))) {
		reply(c, "ERR no-user\n");
		return;
	}
	if (!strcmp(verb, "GAME_RESET")) {
		memset(&o, 0, sizeof(o));
		reply(c, save_overrides(user, game, &o) == 0 ? "OK\n" : "ERR storage\n");
		return;
	}
	if (!system || !system[0] || strchr(system, '/') || system[0] == '.') {
		reply(c, "ERR system\n");
		return;
	}
	memset(&sys, 0, sizeof(sys));
	if (scope_system) {
		load_system_overrides(user, system, &o);
	} else {
		load_overrides(user, game, &o);
		load_system_overrides(user, system, &sys);
	}
	if (!strcmp(verb, "SYSTEM_RESET")) {
		memset(&o, 0, sizeof(o));
		reply(c, save_system_overrides(user, system, &o) == 0 ? "OK\n" : "ERR storage\n");
		return;
	}
	if (!strcmp(verb, "SYSTEM_RESET_GAMES")) {
		char out[32];

		snprintf(out, sizeof(out), "OK %d\n", system_games(user, system, true));
		reply(c, out);
		return;
	}
	available_cores(system, cores, sizeof(cores));
	if (!strcmp(verb, "GAME_SETTINGS") || !strcmp(verb, "SYSTEM_SETTINGS")) {
		static char out[4096 + 2 * USER_FILTER_MAX * 160];
		struct user_filters own = { 0 };
		bool own_screen;
		unsigned w, h;
		char remap[512], system_remap[512];
		char accuracy_default[16];
		char fs_default[16] = "", exe[PATH_MAX];
		char res_value[64];
		const char *res_default = "";
		const struct resolution_option *res;
		const struct frameskip_option *fs;
		const char *effective;
		struct emu_settings settings;
		char screen[16];
		int len;

		char preset[PATH_MAX];
		char ra_dir[PATH_MAX];
		char names[1024];
		const char *filter_default;
		static struct theme_game theme;
		char theme_filter[16];
		float theme_strength;

		/* filter_default: what an empty filter gives (write_presentation) */
		load_settings(user, &settings);
		system_screen(system, screen, sizeof(screen));
		def_core[0] = '\0';
		(void)resolve_core(system, def_core, sizeof(def_core), def_path, sizeof(def_path));
		/* A game's default emulator is its system's choice. */
		if (sys.core[0] && list_has(cores, sys.core))
			copy_text(def_core, sizeof(def_core), sys.core);
		effective = o.core[0] && list_has(cores, o.core) ? o.core : def_core;
		/* Emulation accuracy: melonDS-nuubOS and Flycast; the default is
		 * the user's core option (nuubOS ships "fast" for melonDS, per
		 * triangle sorting = "accurate" for Flycast, which ships per strip). */
		snprintf(def_path, sizeof(def_path),
			 USERS_DIR "/%s/appdata/retroarch/retroarch-core-options.cfg", user);
		if (flycast_core(effective)) {
			char option[64];

			copy_text(accuracy_default, sizeof(accuracy_default),
				  read_core_option(def_path, FLYCAST_SORTING, option, sizeof(option)) &&
				  !strcmp(option, FLYCAST_SORTING_ACCURATE) ? "accurate" : "fast");
		} else if (!read_core_option(def_path, "melonds_accuracy", accuracy_default,
					     sizeof(accuracy_default))) {
			copy_text(accuracy_default, sizeof(accuracy_default), "fast");
		}
		/* Render resolution: what Auto gives (auto = by the output, else
		 * the user's core option as 1x, 2x or custom; missing = the core's
		 * native default). */
		res = resolution_option(effective);
		if (j2me_core(effective)) {
			if (read_core_option(def_path, "freej2me_resolution", res_value, sizeof(res_value)) &&
			    strcmp(res_value, "Auto"))
				res_default = valid_j2me_resolution(res_value) ? res_value : "custom";
			else
				res_default = "auto";
		} else if (res && res->auto_hdmi)
			res_default = "auto";
		else if (res && read_core_option(def_path, res->key, res_value, sizeof(res_value)))
			res_default = !strcmp(res_value, res->x1) ? "1x" :
				      !strcmp(res_value, res->x2) ? "2x" : "custom";
		else if (res)
			res_default = "1x";
		fs = frameskip_option(effective);
		if (fs)
			copy_text(fs_default, sizeof(fs_default), frameskip_default(fs, def_path));
		/* A standalone emulator has its own settings file; what Auto gives
		 * there is in its info file. */
		if (standalone_core(effective, exe, sizeof(exe))) {
			copy_text(accuracy_default, sizeof(accuracy_default), "fast");
			res_default = "1x";
			core_info_value(effective, "nuubos_frameskip", fs_default, sizeof(fs_default));
		}
		/* A RetroArch shader preset of the user's (user_shader_preset):
		 * GAME_SETTINGS may give the game's content path as a third
		 * field, for its game and folder presets. */
		snprintf(ra_dir, sizeof(ra_dir), USERS_DIR "/%s/appdata/retroarch", user);
		load_theme_game(user, system, &theme);
		filter_default = user_shader_preset(ra_dir, effective, scope_system ? NULL : key, o.video,
						    preset, sizeof(preset)) ? "custom" :
				 settings.crt && !strcmp(screen, "crt") ? "crt" :
				 theme_shader(&theme, theme_filter, sizeof(theme_filter), &theme_strength) ?
				 theme_filter : "sharp";
		remap_list(&o, remap, sizeof(remap));
		remap_list(&sys, system_remap, sizeof(system_remap));
		user_emulator_names(cores, names, sizeof(names));
		/* nuubOS draws around this emulator's picture. */
		own_screen = cores[0] && !native_core(effective) &&
			     strncmp(effective, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX));
		len = snprintf(out, sizeof(out),
			       "core=%s\ncore_default=%s\ncore_override=%s\ncores=%s\n"
			       "aspect=%s\nscaling=%s\nfilter=%s\nfilter_default=%s\n"
			       "accuracy_supported=%d\naccuracy=%s\naccuracy_default=%s\n"
			       "pak_supported=%d\npak=%s\n"
			       "resolution_supported=%d\nresolution=%s\nresolution_default=%s\n"
			       "frameskip_supported=%d\nframeskip=%s\nframeskip_default=%s\n"
			       "video_supported=%d\nvideo=%s\nvideo_default=%s\n"
			       "autosave_supported=%d\nautosave=%s\n"
			       "system_core=%s\nsystem_aspect=%s\nsystem_scaling=%s\nsystem_filter=%s\nsystem_accuracy=%s\n"
			       "system_pak=%s\nsystem_resolution=%s\nsystem_frameskip=%s\nsystem_video=%s\nsystem_autosave=%s\n"
			       "bezel_supported=%d\nbezel=%s\nbezel_default=%s\nsystem_bezel=%s\n"
			       "games=%d\n"
			       "pad=%s\nremap=%s\nsystem_remap=%s\n%s",
			       effective, def_core, o.core, cores, o.aspect, o.scaling, o.filter,
			       filter_default,
			       !strcmp(effective, MELONDS_NUUBOS) || flycast_core(effective),
			       o.accuracy, accuracy_default,
			       !strcmp(system, "n64"), o.n64_pak,
			       res != NULL || j2me_core(effective), o.resolution, res_default,
			       fs != NULL, o.frameskip, fs_default,
			       video_supported(effective), o.video,
			       video_default(ra_dir, effective, scope_system ? NULL : key,
					     o.filter[0] ? o.filter : sys.filter),
			       cores[0] && !native_core(effective) &&
			       strncmp(effective, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX)), o.autosave,
			       sys.core[0] && list_has(cores, sys.core) ? sys.core : "", sys.aspect, sys.scaling, sys.filter,
			       sys.accuracy, sys.n64_pak, sys.resolution, sys.frameskip, sys.video, sys.autosave,
			       own_screen, o.bezel, settings.bezels ? "on" : "off", sys.bezel,
			       scope_system ? system_games(user, system, false) : 0,
			       system_pad(system, effective), remap, system_remap, names);
		if (has_gpu() && !native_core(effective) && !standalone_core(effective, exe, sizeof(exe)) &&
		    strncmp(effective, USER_EMU_PREFIX, strlen(USER_EMU_PREFIX))) {
			own.slang = vulkan_core(effective);
			user_filters_add(&own, "", 0);
		}
		for (int i = 0; i < own.count; i++) {
			if (len > 0 && (size_t)len < sizeof(out))
				len += snprintf(out + len, sizeof(out) - (size_t)len, "user_filter=%s\n", own.names[i]);
			free(own.names[i]);
		}
		memset(&own, 0, sizeof(own));
		if (own_screen && screen_size(&w, &h)) {
			own.bezels = true;
			own.cfg = has_gpu() && !standalone_core(effective, exe, sizeof(exe));
			own.aspect = (float)w / (float)h;
			user_filters_add(&own, "", 0);
		}
		for (int i = 0; i < own.count; i++) {
			if (len > 0 && (size_t)len < sizeof(out))
				len += snprintf(out + len, sizeof(out) - (size_t)len, "user_bezel=%s\n", own.names[i]);
			free(own.names[i]);
		}
		if (len > 0 && (size_t)len < sizeof(out))
			len += snprintf(out + len, sizeof(out) - (size_t)len, "end=1\n");
		if (len > 0 && write_all(c->fd, out, (size_t)len) != 0)
			close_client(c);
		return;
	}
	/* GAME_SET / SYSTEM_SET; an empty value (inherit) arrives without its
	 * field: the request line loses its trailing tab with the other white
	 * space. */
	if (!key) {
		reply(c, "ERR args\n");
		return;
	}
	if (!value)
		value = key + strlen(key);
	if (!strcmp(key, "core") && (!value[0] || list_has(cores, value)))
		copy_text(o.core, sizeof(o.core), value);
	else if (!strcmp(key, "aspect") && (!value[0] || valid_aspect(value)))
		copy_text(o.aspect, sizeof(o.aspect), value);
	else if (!strcmp(key, "scaling") && (!value[0] || valid_scaling(value)))
		copy_text(o.scaling, sizeof(o.scaling), value);
	else if (!strcmp(key, "filter") && (!value[0] || valid_filter(value)))
		copy_text(o.filter, sizeof(o.filter), value);
	else if (!strcmp(key, "bezel") && (!value[0] || valid_bezel(value)))
		copy_text(o.bezel, sizeof(o.bezel), value);
	else if (!strcmp(key, "accuracy") &&
		 (!value[0] || !strcmp(value, "fast") || !strcmp(value, "accurate")))
		copy_text(o.accuracy, sizeof(o.accuracy), value);
	else if (!strcmp(key, "pak") &&
		 (!value[0] || !strcmp(value, "rumble") || !strcmp(value, "memory")))
		/* A game under a system set to Controller Pak keeps an explicit
		 * Rumble Pak; a system's rumble is the default (empty). */
		copy_text(o.n64_pak, sizeof(o.n64_pak),
			  !strcmp(value, "rumble") && (scope_system || !sys.n64_pak[0]) ? "" : value);
	else if (!strcmp(key, "resolution") &&
		 (!value[0] ||
		  (override_core_j2me(system, &o, &sys) ?
		   (!strcmp(value, "auto") || valid_j2me_resolution(value)) :
		   (!strcmp(value, "1x") || !strcmp(value, "2x")))))
		copy_text(o.resolution, sizeof(o.resolution), value);
	else if (!strcmp(key, "frameskip") && (!value[0] || frameskip_mode(value) >= 0))
		copy_text(o.frameskip, sizeof(o.frameskip), value);
	else if (!strcmp(key, "video") &&
		 (!value[0] || !strcmp(value, "vulkan") || !strcmp(value, "gl")))
		copy_text(o.video, sizeof(o.video), value);
	else if (!strcmp(key, "autosave") && (!value[0] || !strcmp(value, "on") || !strcmp(value, "off")))
		/* On is the default: only a game under a system set to off keeps it. */
		copy_text(o.autosave, sizeof(o.autosave),
			  !strcmp(value, "on") && (scope_system || strcmp(sys.autosave, "off")) ? "" : value);
	/* Controls: "remap" clears them all (Reset Controls); remap_<control>
	 * takes another control, "none" or "" (inherited). */
	else if (!strcmp(key, "remap") && !value[0])
		memset(o.remap, 0, sizeof(o.remap));
	else if (!strncmp(key, "remap_", 6) && remap_index(key + 6) >= 0 &&
		 (!value[0] || !strcmp(value, "none") || remap_index(value) >= 0))
		copy_text(o.remap[remap_index(key + 6)], sizeof(o.remap[0]), value);
	else {
		reply(c, "ERR value\n");
		return;
	}
	if (scope_system)
		reply(c, save_system_overrides(user, system, &o) == 0 ? "OK\n" : "ERR storage\n");
	else
		reply(c, save_overrides(user, game, &o) == 0 ? "OK\n" : "ERR storage\n");
}

/* Cheats are refused in hardcore mode and with netplay. */
static const char *cheats_blocked(void)
{
	if (session.hardcore)
		return "hardcore";
	if (session.net_launch[0] || session.netplay != NET_OFF)
		return "netplay";
	if (session.standalone)
		return "standalone";
	if (native_core(session.core))
		return "native";
	return NULL;
}

/* CHEATS: the running game's cheat lists and the cheats of the current
 * one: "available=0|1", "reason=" (hardcore|netplay), "file=<path>",
 * "list=<path>\t<name>" per list, "cheat=<k>\t<0|1>\t<description>" per
 * cheat, "end=1". */
static void handle_cheats(struct client *c)
{
	struct cheat_list lists[MAX_CHEAT_LISTS];
	struct game_overrides o;
	char file[PATH_MAX];
	char line[2048];
	const char *blocked = cheats_blocked();
	int count;
	int total = 0;
	bool *seen = NULL;
	FILE *fp;

	if (!running(c))
		return;
	if (native_core(session.core)) {
		static const char native_cheats[] = "available=0\nreason=native\nend=1\n";

		if (write_all(c->fd, native_cheats, sizeof(native_cheats) - 1) != 0)
			close_client(c);
		return;
	}
	count = cheat_lists(session.system, session.rom, lists);
	load_overrides(session.user, session.game, &o);
	current_cheat_file(&o, lists, count, file, sizeof(file));
	snprintf(line, sizeof(line), "available=%d\nreason=%s\nfile=%s\n", blocked ? 0 : 1,
		 blocked ? blocked : "", file);
	if (write_all(c->fd, line, strlen(line)) != 0)
		goto gone;
	for (int i = 0; i < count; i++) {
		snprintf(line, sizeof(line), "list=%s\t%s\n", lists[i].path, lists[i].name);
		if (write_all(c->fd, line, strlen(line)) != 0)
			goto gone;
	}
	if (file[0] && (fp = fopen(file, "r"))) {
		char buf[1024];

		while (fgets(buf, sizeof(buf), fp))
			if (sscanf(buf, " cheats = %d", &total) == 1 || sscanf(buf, " cheats = \"%d\"", &total) == 1)
				break;
		/* A list of at most 1000 cheats is shown. */
		if (total > 1000)
			total = 1000;
		if (total > 0)
			seen = calloc((size_t)total, sizeof(*seen));
		rewind(fp);
		while (seen && fgets(buf, sizeof(buf), fp)) {
			int k;
			char *field = cheat_line(buf, &k);
			char *desc;
			char *end;
			char key[16];

			if (!field || strncmp(field, "desc", 4) || k >= total || seen[k] ||
			    !(desc = strchr(field, '"')))
				continue;
			desc++;
			trim(desc);
			if ((end = strrchr(desc, '"')))
				*end = '\0';
			for (char *q = desc; *q; q++)
				if (*q == '\t' || (unsigned char)*q < 0x20)
					*q = ' ';
			if (strlen(desc) > 120)
				desc[120] = '\0';
			seen[k] = true;
			snprintf(key, sizeof(key), "%d", k);
			snprintf(line, sizeof(line), "cheat=%d\t%d\t%s\n", k, list_has(o.cheats, key) ? 1 : 0, desc);
			if (write_all(c->fd, line, strlen(line)) != 0) {
				fclose(fp);
				free(seen);
				goto gone;
			}
		}
		fclose(fp);
		/* Cheats without a description still count. */
		for (int k = 0; seen && k < total; k++) {
			char key[16];

			if (seen[k])
				continue;
			snprintf(key, sizeof(key), "%d", k);
			snprintf(line, sizeof(line), "cheat=%d\t%d\t\n", k, list_has(o.cheats, key) ? 1 : 0);
			if (write_all(c->fd, line, strlen(line)) != 0) {
				free(seen);
				goto gone;
			}
		}
		free(seen);
	}
	if (write_all(c->fd, "end=1\n", 6) == 0)
		return;
gone:
	close_client(c);
}

/* CHEAT_SET <k> <0|1>: turns cheat k of the current list on or off for
 * the running game (kept for the user and the game), applied at once.
 * CHEAT_FILE <path>: picks another of the game's lists (its cheats start
 * off). */
static void handle_cheat_change(struct client *c, const char *verb, char *arg)
{
	struct cheat_list lists[MAX_CHEAT_LISTS];
	struct game_overrides o;
	char file[PATH_MAX];
	const char *blocked;
	int count;

	if (!running(c))
		return;
	if (native_core(session.core)) {
		reply(c, "ERR native\n");
		return;
	}
	if ((blocked = cheats_blocked())) {
		char text[32];

		snprintf(text, sizeof(text), "ERR %s\n", blocked);
		reply(c, text);
		return;
	}
	count = cheat_lists(session.system, session.rom, lists);
	load_overrides(session.user, session.game, &o);
	if (!strcmp(verb, "CHEAT_FILE")) {
		bool known = false;

		for (int i = 0; i < count && !known; i++)
			known = !strcmp(lists[i].path, arg);
		if (!known) {
			reply(c, "ERR list\n");
			return;
		}
		copy_text(o.cheat_file, sizeof(o.cheat_file), arg);
		o.cheats[0] = '\0';
	} else {
		char *value = strchr(arg, '\t');
		char *end;
		long k = strtol(arg, &end, 10);
		char list[sizeof(o.cheats)];
		char *save = NULL;
		char key[16];
		size_t len = 0;

		if (value)
			*value++ = '\0';
		current_cheat_file(&o, lists, count, file, sizeof(file));
		if (*end || k < 0 || k >= 1000 || !value || (strcmp(value, "0") && strcmp(value, "1"))) {
			reply(c, "ERR args\n");
			return;
		}
		if (!file[0]) {
			reply(c, "ERR none\n");
			return;
		}
		/* The list the cheats belong to is kept with them. */
		copy_text(o.cheat_file, sizeof(o.cheat_file), file);
		snprintf(key, sizeof(key), "%ld", k);
		copy_text(list, sizeof(list), o.cheats);
		o.cheats[0] = '\0';
		for (char *w = strtok_r(list, ",", &save); w; w = strtok_r(NULL, ",", &save)) {
			if (!strcmp(w, key))
				continue;
			len += (size_t)snprintf(o.cheats + len, sizeof(o.cheats) - len, "%s%s", len ? "," : "", w);
		}
		if (!strcmp(value, "1")) {
			if (len + strlen(key) + 2 >= sizeof(o.cheats)) {
				reply(c, "ERR full\n");
				return;
			}
			snprintf(o.cheats + len, sizeof(o.cheats) - len, "%s%s", len ? "," : "", key);
		}
	}
	if (save_overrides(session.user, session.game, &o) != 0) {
		reply(c, "ERR storage\n");
		return;
	}
	current_cheat_file(&o, lists, count, file, sizeof(file));
	apply_session_cheats(&o, file);
	reply(c, "OK\n");
}

/* SETTINGS (key, value NULL) lists the active user's settings; SET key
 * value changes one. Hotkeys, the overlay and the RetroArch row follow at
 * once in a running game of that user; the rest applies at the next launch. */
static void handle_settings(struct client *c, const char *key, const char *value)
{
	char user[64];
	char out[1100];
	struct emu_settings e;
	size_t len;

	if (!read_active_user(user, sizeof(user))) {
		reply(c, "ERR no-user\n");
		return;
	}
	load_settings(user, &e);
	if (!key) {
		len = format_settings(&e, out, sizeof(out) - 8);
		memcpy(out + len, "end=1\n", 7);
		if (write_all(c->fd, out, len + 6) != 0)
			close_client(c);
		return;
	}
	if (!settings_set(&e, key, value)) {
		reply(c, "ERR value\n");
		return;
	}
	if (save_settings(user, &e) != 0) {
		reply(c, "ERR storage\n");
		return;
	}
	reply(c, "OK\n");
	if (session.state != SESSION_RUNNING && !strncmp(key, "hotkey_", 7))
		send_home_hotkeys();
	if (session.state != SESSION_RUNNING || strcmp(user, session.user))
		return;
	memcpy(session.settings.hotkey, e.hotkey, sizeof(e.hotkey));
	session.settings.overlay = e.overlay;
	copy_text(session.settings.overlay_items, sizeof(session.settings.overlay_items),
		  e.overlay_items);
	session.settings.retroarch_menu = e.retroarch_menu;
	session.settings.quiet_notifications = e.quiet_notifications;
	session.settings.menu_on_sleep = e.menu_on_sleep;
	session.settings.resume_at_start = e.resume_at_start;
	if (!strncmp(key, "hotkey_", 7))
		send_hotkeys();
	session.overlay_tick_ms = monotonic_ms();
	notify_subscribers();
}

/* Where the save states of game live (the running game's when game is
 * empty), with the slot count, hardcore mode, the system and the emulator in
 * use: NULL, or the error to reply. saves (PATH_MAX, may be NULL): the same for
 * the game's own saves; a folder with its final slash when its files do not
 * have the game's name (PSP). Only for a game given. */
static const char *states_base(const char *game, char *base, size_t size, int *slots,
			       bool *hardcore, bool *native, char system[64], char core[64],
			       char *saves)
{
	*native = false;
	system[0] = core[0] = '\0';
	if (game && game[0]) {
		char user[64];
		char command[64];
		char answer[2 * PATH_MAX + 128];
		char name[NAME_MAX + 1];
		char folder[NAME_MAX + 1];
		char state_sub[128];
		char *tab;
		char *rom;
		struct emu_settings e;
		struct achievements a;

		if (!valid_game(game))
			return "ERR game\n";
		if (!read_active_user(user, sizeof(user)))
			return "ERR no-user\n";
		snprintf(command, sizeof(command), "RESOLVE\t%s", game);
		if (library_request(command, answer, sizeof(answer)) != 0 ||
		    strncmp(answer, "OK ", 3) != 0 || !(tab = strchr(answer + 3, '\t')))
			return "ERR game\n";
		*tab = '\0';
		rom = strchr(tab + 1, '\t');
		if (rom)
			*rom = '\0';
		load_settings(user, &e);
		*slots = e.slots;
		load_achievements(user, &a);
		*hardcore = a.enabled && a.hardcore;
		content_base_name(tab + 1, name, sizeof(name));
		(void)resolve_effective_core(user, game, answer + 3, core, 64);
		copy_text(system, 64, answer + 3);
		if (native_core(core)) {
			*native = true;
			*hardcore = false;
			snprintf(base, size, USERS_DIR "/%s/states/pico8/%s", user, name);
			return NULL;
		}
		sort_subdir(e.state_sort, answer + 3, core, tab + 1, state_sub, sizeof(state_sub));
		{
			char user_dir[PATH_MAX], dir[PATH_MAX];

			snprintf(user_dir, sizeof(user_dir), USERS_DIR "/%s", user);
			if (saves) {
				char save_sub[128];

				sort_subdir(e.save_sort, answer + 3, core, tab + 1, save_sub, sizeof(save_sub));
				sorted_dir(dir, sizeof(dir), user_dir, "saves", save_sub);
				snprintf(saves, PATH_MAX, "%s/%s", dir, strcmp(answer + 3, "psp") ? name : "");
			}
			sorted_dir(dir, sizeof(dir), user_dir, "states", state_sub);
			if (psp_folder_game(answer + 3, tab + 1, folder, sizeof(folder)))
				snprintf(base, size, "%s/%s/%s", dir, folder, name);
			else
				snprintf(base, size, "%s/%s", dir, name);
		}
	} else if (session.state == SESSION_RUNNING) {
		*slots = session.settings.slots;
		*hardcore = session.hardcore;
		*native = native_core(session.core);
		if (*native)
			*hardcore = false;
		copy_text(base, size, session.state_base);
		copy_text(system, 64, session.system);
		copy_text(core, 64, session.core);
	} else {
		return "ERR no-session\n";
	}
	return NULL;
}

/* STATES [game]: the save states of the running game, or of a game before
 * it starts (Home's start menu): "slots=N", then "state=<slot>\t<mtime>\t
 * <HH:MM local>\t<picture path or empty>" for each existing state (slot -1
 * = the automatic state; the picture is RetroArch's <state>.png),
 * "end=1". A state of another emulator has two more fields: that emulator's
 * name, and what LAUNCH takes after "slot:" and DELETE_STATE as the slot (the
 * number, "-1:<emulator>" for an automatic state set aside); no name = the emulator in use. In hardcore mode "hardcore=1" and no states (none can be
 * loaded). */
static void field_safe(char *text);

/* The emulator's own title, what its info file's display_name has in
 * brackets ("Sony - PlayStation Portable (PPSSPP Standalone)"); the id
 * without one. */
static void emulator_title(const char *core, char *out, size_t size)
{
	char title[256], *open, *end;

	core_info_value(core, "display_name", title, sizeof(title));
	open = strrchr(title, '(');
	end = open ? strchr(open, ')') : NULL;
	if (end && end > open + 1) {
		*end = '\0';
		copy_text(out, size, open + 1);
	} else {
		copy_text(out, size, core);
	}
}

/* One line of STATES; false when it does not fit. */
static bool state_line(char *out, size_t size, size_t *len, const char *path, int slot,
		       const char *core, const char *theirs, bool parked)
{
	char thumb[PATH_MAX + 8], line[PATH_MAX + 256], extra[160] = "";
	struct stat st;
	struct tm tm;
	time_t tt;
	int n;

	if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
		return true;
	/* Local time of the save, for display. */
	tt = st.st_mtime;
	if (!localtime_r(&tt, &tm))
		memset(&tm, 0, sizeof(tm));
	snprintf(thumb, sizeof(thumb), "%s.png", path);
	if (access(thumb, R_OK) != 0)
		thumb[0] = '\0';
	if (theirs[0]) {
		char name[64], ours[64], key[80];

		core_info_value(theirs, "corename", name, sizeof(name));
		core_info_value(core, "corename", ours, sizeof(ours));
		/* The two of a pair share the name: their titles differ. */
		if (same_emulator(theirs, core))
			name[0] = '\0';
		else if (!name[0] || !strcmp(name, ours))
			emulator_title(theirs, name, sizeof(name));
		field_safe(name);
		if (parked)
			snprintf(key, sizeof(key), "%d:%s", slot, theirs);
		else
			snprintf(key, sizeof(key), "%d", slot);
		snprintf(extra, sizeof(extra), "\t%s\t%s", name, key);
	}
	n = snprintf(line, sizeof(line), "state=%d\t%lld\t%02d:%02d\t%s%s\n", slot,
		     (long long)st.st_mtime, tm.tm_hour, tm.tm_min, thumb, extra);
	if (n < 0 || (size_t)n >= sizeof(line) || *len + (size_t)n + 8 >= size)
		return false;
	memcpy(out + *len, line, (size_t)n + 1);
	*len += (size_t)n;
	return true;
}

static void handle_states(struct client *c, const char *game)
{
	char base[PATH_MAX], path[PATH_MAX];
	char out[32768];
	char system[64], core[64], theirs[64], ids[MAX_PARKED][64];
	struct state_owners owners;
	int slots, parked;
	bool hardcore, native;
	size_t len;
	const char *err = states_base(game, base, sizeof(base), &slots, &hardcore, &native, system, core, NULL);

	if (err) {
		reply(c, err);
		return;
	}
	if (native) {
		snprintf(out, sizeof(out), "slots=%d\nnative=1\nend=1\n", slots);
		if (write_all(c->fd, out, strlen(out)) != 0)
			close_client(c);
		return;
	}
	len = (size_t)snprintf(out, sizeof(out), "slots=%d\n%s", slots,
			       hardcore ? "hardcore=1\n" : "");
	state_owners_of(system, &owners);
	for (int slot = AUTO_SLOT; !hardcore && slot < slots; slot++) {
		if (state_mtime(base, slot) < 0)
			continue;
		if (!foreign_state(&owners, base, slot, core, theirs, sizeof(theirs)))
			theirs[0] = '\0';
		state_path(base, slot, path, sizeof(path));
		if (!state_line(out, sizeof(out), &len, path, slot, core, theirs, false))
			break;
	}
	/* Automatic states set aside: only before a game starts. */
	parked = !hardcore && game && game[0] ? parked_autos(base, ids) : 0;
	for (int i = 0; i < parked; i++) {
		parked_path(base, ids[i], path, sizeof(path));
		/* Its own comes back at the start, unless there is a newer one. */
		if (same_emulator(ids[i], core)) {
			struct stat st;

			if (state_mtime(base, AUTO_SLOT) >= 0 &&
			    !foreign_state(&owners, base, AUTO_SLOT, core, NULL, 0) &&
			    stat(path, &st) == 0 &&
			    (long long)st.st_mtime <= state_mtime(base, AUTO_SLOT))
				continue;
		}
		if (!state_line(out, sizeof(out), &len, path, AUTO_SLOT, core, ids[i], true))
			break;
	}
	len += (size_t)snprintf(out + len, sizeof(out) - len, "end=1\n");
	if (write_all(c->fd, out, len) != 0)
		close_client(c);
}

/* SAVE_FILES game: where its files are, for nuubos-syncd's GAME:
 * "OK <saves>\t<states>", each a path without the extension or a folder with
 * its final slash. ERR native: PICO-8's own player has none of its own. */
static void handle_save_files(struct client *c, const char *game)
{
	char base[PATH_MAX], saves[PATH_MAX], out[2 * PATH_MAX + 8], system[64], core[64];
	int slots;
	bool hardcore, native;
	const char *err;

	if (!game || !game[0]) {
		reply(c, "ERR game\n");
		return;
	}
	err = states_base(game, base, sizeof(base), &slots, &hardcore, &native, system, core, saves);
	if (!err && native)
		err = "ERR native\n";
	if (err) {
		reply(c, err);
		return;
	}
	snprintf(out, sizeof(out), "OK %s\t%s\n", saves, base);
	reply(c, out);
}

/* DELETE_STATE slot [game]: removes one save state (slot -1 = the
 * automatic one) of the running game or of a game before it starts (X in
 * Home's Start Game sheet and the Quick Menu's state list, Discord
 * 2026-12-14). Not while that game's state is being saved or loaded. */
static void handle_delete_state(struct client *c, char *arg)
{
	char base[PATH_MAX];
	char path[PATH_MAX];
	char system[64], core[64];
	const char *aside = NULL;
	char *game = strchr(arg, '\t');
	char *end;
	long slot;
	int slots;
	bool hardcore, native;
	const char *err;

	if (game)
		*game++ = '\0';
	errno = 0;
	slot = strtol(arg, &end, 10);
	if (slot == AUTO_SLOT && *end == ':' && valid_core_id(end + 1)) {
		aside = end + 1;
		end += strlen(end);
	}
	if (errno || end == arg || *end || slot < AUTO_SLOT || slot >= MAX_SLOTS) {
		reply(c, "ERR slot\n");
		return;
	}
	err = states_base(game, base, sizeof(base), &slots, &hardcore, &native, system, core, NULL);
	if (err) {
		reply(c, err);
		return;
	}
	if (native) {
		reply(c, "ERR native\n");
		return;
	}
	if (hardcore) {
		reply(c, "ERR hardcore\n");
		return;
	}
	if (session.state != SESSION_IDLE && session.pending != PENDING_NONE &&
	    !strcmp(base, session.state_base)) {
		reply(c, "ERR busy\n");
		return;
	}
	if (aside)
		parked_path(base, aside, path, sizeof(path));
	else
		state_path(base, (int)slot, path, sizeof(path));
	if (unlink(path) != 0) {
		reply(c, errno == ENOENT ? "ERR none\n" : "ERR storage\n");
		return;
	}
	/* Its picture too (RetroArch's <state>.png). */
	if (strlen(path) + 5 <= sizeof(path)) {
		strcat(path, ".png");
		(void)unlink(path);
		path[strlen(path) - 4] = '\0';
	}
	log_msg("emud: save state %ld deleted (%s)", slot, path);
	reply(c, "OK\n");
	if (session.state != SESSION_IDLE && !strcmp(base, session.state_base))
		notify_subscribers();
}

/* ------------------------------------------------------------------ */
/* Netplay hosts on the local network                                  */
/* ------------------------------------------------------------------ */

/* RetroArch's LAN discovery: a "RANQ" broadcast to the netplay port, each
 * host answers with this packet (network/netplay/netplay_frontend.c). */
#define DISCOVERY_QUERY 0x52414E51u
#define DISCOVERY_RESPONSE 0x52414E53u
struct ad_packet {
	uint32_t header;
	int32_t content_crc;
	int32_t port;
	uint32_t has_password;
	char nick[32];
	char frontend[32];
	char core[32];
	char core_version[32];
	char retroarch_version[32];
	char content[256];
	char subsystem_name[256];
};

/* To everyone on the network. The console that joined a direct network has no
 * router: without a default route the kernel refuses 255.255.255.255
 * (ENETUNREACH), so the query goes to the broadcast address of each network. */
static bool discovery_send(int fd, struct sockaddr_in *to, uint32_t query)
{
	struct ifaddrs *list = NULL;
	bool sent = false;

	to->sin_addr.s_addr = htonl(INADDR_BROADCAST);
	if (sendto(fd, &query, sizeof(query), 0, (struct sockaddr *)to, sizeof(*to)) == (ssize_t)sizeof(query))
		return true;
	if (getifaddrs(&list) != 0)
		return false;
	for (struct ifaddrs *i = list; i; i = i->ifa_next) {
		struct sockaddr_in address, mask;

		if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET ||
		    !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_BROADCAST))
			continue;
		memcpy(&address, i->ifa_addr, sizeof(address));
		memcpy(&mask, i->ifa_netmask, sizeof(mask));
		to->sin_addr.s_addr = address.sin_addr.s_addr | ~mask.sin_addr.s_addr;
		if (sendto(fd, &query, sizeof(query), 0, (struct sockaddr *)to, sizeof(*to)) == (ssize_t)sizeof(query))
			sent = true;
	}
	freeifaddrs(list);
	return sent;
}

static void start_discovery(struct client *c)
{
	if (discovery.fd < 0) {
		struct sockaddr_in to;
		uint32_t query = htonl(DISCOVERY_QUERY);
		int on = 1;
		int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);

		memset(&to, 0, sizeof(to));
		to.sin_family = AF_INET;
		to.sin_port = htons(NETPLAY_PORT);
		if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) != 0 ||
		    !discovery_send(fd, &to, query)) {
			if (fd >= 0)
				close(fd);
			reply(c, "ERR network\n");
			return;
		}
		memset(discovery.waiting, 0, sizeof(discovery.waiting));
		discovery.fd = fd;
		discovery.count = 0;
		discovery.deadline_ms = monotonic_ms() + DISCOVERY_MS;
	}
	discovery.waiting[c - clients] = true;
}

static void process_discovery(void)
{
	struct ad_packet ad;
	struct sockaddr_in from;
	socklen_t len = sizeof(from);
	ssize_t n;

	while ((n = recvfrom(discovery.fd, &ad, sizeof(ad), 0, (struct sockaddr *)&from, &len)) >= 0) {
		char address[INET_ADDRSTRLEN];
		int port = (int)ntohl((uint32_t)ad.port);
		bool known = false;

		len = sizeof(from);
		if (n != (ssize_t)sizeof(ad) || ntohl(ad.header) != DISCOVERY_RESPONSE ||
		    from.sin_family != AF_INET || port < 1 || port > 65535 ||
		    !inet_ntop(AF_INET, &from.sin_addr, address, sizeof(address)))
			continue;
		for (int i = 0; i < discovery.count && !known; i++)
			known = !strcmp(discovery.hosts[i].address, address) && discovery.hosts[i].port == port;
		if (known || discovery.count >= (int)(sizeof(discovery.hosts) / sizeof(discovery.hosts[0])))
			continue;
		ad.nick[sizeof(ad.nick) - 1] = '\0';
		ad.core[sizeof(ad.core) - 1] = '\0';
		ad.content[sizeof(ad.content) - 1] = '\0';
		copy_text(discovery.hosts[discovery.count].address, INET_ADDRSTRLEN, address);
		discovery.hosts[discovery.count].port = port;
		discovery.hosts[discovery.count].password = ntohl(ad.has_password) & 1;
		copy_text(discovery.hosts[discovery.count].nick, 32, ad.nick);
		copy_text(discovery.hosts[discovery.count].core, 32, ad.core);
		copy_text(discovery.hosts[discovery.count].content, 256, ad.content);
		discovery.count++;
	}
}

/* Text safe for one tab separated field. */
static void field_safe(char *text)
{
	for (char *p = text; *p; p++)
		if (*p == '\t' || (unsigned char)*p < 0x20)
			*p = ' ';
}

/* NETPLAY_HOSTS answer, once the hosts had DISCOVERY_MS to reply:
 * "host=<address>\t<port>\t<nick>\t<emulator name>\t<content file>\t
 * <game id>\t<system>\t<our core>\t<password 0|1>" per host ("" game: not
 * in this library; "" core: the host's emulator is not on this console),
 * then "end=1". */
static void finish_discovery(void)
{
	char out[8192];
	size_t len = 0;

	if (discovery.fd >= 0)
		process_discovery();
	for (int i = 0; i < discovery.count; i++) {
		char command[300];
		char answer[256] = "";
		char game[32] = "";
		char system[64] = "";
		char core[64] = "";
		char *tab;

		field_safe(discovery.hosts[i].nick);
		field_safe(discovery.hosts[i].core);
		field_safe(discovery.hosts[i].content);
		snprintf(command, sizeof(command), "MATCH\t%s", discovery.hosts[i].content);
		if (library_request(command, answer, sizeof(answer)) == 0 &&
		    !strncmp(answer, "OK ", 3) && (tab = strchr(answer + 3, '\t'))) {
			char cores[512];
			char *save = NULL;

			*tab = '\0';
			copy_text(game, sizeof(game), answer + 3);
			copy_text(system, sizeof(system), tab + 1);
			/* Netplay needs the host's emulator (its core name). */
			available_cores(system, cores, sizeof(cores));
			for (char *name = strtok_r(cores, ",", &save); name && !core[0];
			     name = strtok_r(NULL, ",", &save)) {
				char corename[64];

				core_info_value(name, "corename", corename, sizeof(corename));
				if (corename[0] && !strcasecmp(corename, discovery.hosts[i].core))
					copy_text(core, sizeof(core), name);
			}
		}
		len += (size_t)snprintf(out + len, sizeof(out) - len,
					"host=%s\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%d\n",
					discovery.hosts[i].address, discovery.hosts[i].port,
					discovery.hosts[i].nick, discovery.hosts[i].core,
					discovery.hosts[i].content, game, system, core,
					discovery.hosts[i].password ? 1 : 0);
		if (len >= sizeof(out) - 16)
			break;
	}
	len += (size_t)snprintf(out + len, sizeof(out) - len, "end=1\n");
	if (discovery.fd >= 0)
		close(discovery.fd);
	discovery.fd = -1;
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (!discovery.waiting[i])
			continue;
		discovery.waiting[i] = false;
		if (clients[i].fd >= 0 && write_all(clients[i].fd, out, len) != 0)
			close_client(&clients[i]);
	}
}

static void handle_command(struct client *c, char *line)
{
	char *arg = strchr(line, '\t');
	char status[768];

	trim(line);
	if (arg)
		*arg++ = '\0';

	if (!strcmp(line, "STATUS")) {
		size_t len = build_status(status, sizeof(status));

		if (write_all(c->fd, status, len) != 0)
			close_client(c);
	} else if (!strcmp(line, "SUBSCRIBE")) {
		size_t len = build_status(status, sizeof(status));

		c->subscribed = true;
		if (write_all(c->fd, status, len) != 0)
			close_client(c);
	} else if (!strcmp(line, "MENU")) {
		const char *error = launch_menu();

		if (error) {
			char text[64];

			log_msg("emud: menu refused: %s", error);
			snprintf(text, sizeof(text), "ERR %s\n", error);
			reply(c, text);
		} else {
			reply(c, "OK\n");
		}
	} else if (!strcmp(line, "RESET_RETROARCH")) {
		reset_retroarch(c);
	} else if (!strcmp(line, "LAUNCH") && arg) {
		char *mode = strchr(arg, '\t');
		char *net = NULL;
		const char *error;

		if (mode) {
			*mode++ = '\0';
			if ((net = strchr(mode, '\t')))
				*net++ = '\0';
		}
		error = launch(arg, mode, net);

		if (error) {
			char text[64];

			log_msg("emud: launch %s refused: %s", arg, error);
			if (session.state == SESSION_IDLE)
				reset_session();
			snprintf(text, sizeof(text), "ERR %s\n", error);
			reply(c, text);
		} else {
			reply(c, "OK\n");
		}
	} else if (!strcmp(line, "SPLORE")) {
		const char *error = launch_splore();

		if (error) {
			char text[64];

			log_msg("emud: splore refused: %s", error);
			if (session.state == SESSION_IDLE)
				reset_session();
			snprintf(text, sizeof(text), "ERR %s\n", error);
			reply(c, text);
		} else {
			reply(c, "OK\n");
		}
	} else if (!strcmp(line, "OVERLAY_TEXT")) {
		/* The performance overlay line built by the Quick Menu, drawn by
		 * RetroArch into the frame ("" hides it). */
		if (!running(c))
			return;
		ra_command("OSD_TEXT %s", arg ? arg : "");
		reply(c, "OK\n");
	} else if (!strcmp(line, "PAUSE") || !strcmp(line, "RESUME")) {
		if (!session_running(c))
			return;
		if (native_core(session.core)) {
			bool pause = !strcmp(line, "PAUSE");

			if (session.pid > 0)
				kill(session.pid, pause ? SIGSTOP : SIGCONT);
			session.paused = pause;
			reply(c, "OK\n");
			notify_subscribers();
			return;
		}
		ra_command("SET_PAUSED %d", !strcmp(line, "PAUSE") ? 1 : 0);
		/* The Quick Menu opens: its Disc row follows the reply. */
		if (!strcmp(line, "PAUSE") && !session.menu)
			ra_command("GET_DISK");
		/* A disc change waits for the game to run with the tray open. */
		if (!strcmp(line, "RESUME") && session.disc_insert_ms)
			session.disc_insert_ms = monotonic_ms() + DISC_INSERT_MS;
		reply(c, "OK\n");
	} else if (!strcmp(line, "DISC") && arg) {
		/* DISC <index> (Quick Menu Disc row): open the tray, change the
		 * disc, close it once the game has run DISC_INSERT_MS (unpaused). */
		char *end;
		long index = strtol(arg, &end, 10);

		if (!running(c))
			return;
		if (*end || index < 0 || index >= session.discs) {
			reply(c, "ERR disc\n");
			return;
		}
		reply(c, "OK\n");
		if (index == session.disc && !session.disc_insert_ms)
			return;
		ra_command("SET_DISK_EJECTED 1");
		ra_command("SET_DISK_INDEX %ld", index);
		session.disc = (int)index;
		session.disc_insert_ms = monotonic_ms() + DISC_INSERT_MS;
		log_msg("emud: disc %ld", index + 1);
		notify_subscribers();
	} else if (session.hardcore && session.state == SESSION_RUNNING &&
		   (!strcmp(line, "SAVE_STATE") || !strcmp(line, "LOAD_STATE") ||
		    !strcmp(line, "SLOT") || !strcmp(line, "FAST_FORWARD"))) {
		notify_hardcore();
		reply(c, "ERR hardcore\n");
	} else if (!strcmp(line, "SAVE_STATE")) {
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		if (!save_next(false)) {
			reply(c, "ERR busy\n");
			return;
		}
		reply(c, "OK\n");
		notify_subscribers();
	} else if (!strcmp(line, "LOAD_STATE")) {
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		if (session.pending != PENDING_NONE) {
			reply(c, "ERR busy\n");
			return;
		}
		begin_load(session.slot);
		reply(c, "OK\n");
	} else if (!strcmp(line, "SLOT") && arg) {
		int slot = session.slot;

		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		if (!strcmp(arg, "+1"))
			slot = step_slot(slot, 1);
		else if (!strcmp(arg, "-1"))
			slot = step_slot(slot, -1);
		else if (isdigit((unsigned char)arg[0]) && atoi(arg) < session.settings.slots)
			slot = atoi(arg);
		else {
			reply(c, "ERR slot\n");
			return;
		}
		session.slot = slot;
		reply(c, "OK\n");
		notify_subscribers();
	} else if (!strcmp(line, "RESET")) {
		if (!running(c))
			return;
		if (native_core(session.core)) {
			session.relaunch_native = true;
			request_quit();
			reply(c, "OK\n");
			return;
		}
		ra_command("RESET");
		ra_command("SET_PAUSED 0");
		reply(c, "OK\n");
	} else if (!strcmp(line, "FAST_FORWARD")) {
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		handle_hotkey("fast_forward");
		reply(c, "OK\n");
	} else if (!strcmp(line, "ADVANCED")) {
		/* RetroArch Advanced: RetroArch's own menu over the game, for
		 * power users; it pauses the content itself. */
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		ra_command("SET_PAUSED 0");
		ra_command("MENU_TOGGLE");
		reply(c, "OK\n");
	} else if (!strcmp(line, "QUIT")) {
		if (!session_running(c))
			return;
		request_quit();
		reply(c, "OK\n");
	} else if (!strcmp(line, "CHEATS")) {
		handle_cheats(c);
	} else if ((!strcmp(line, "CHEAT_SET") || !strcmp(line, "CHEAT_FILE")) && arg) {
		handle_cheat_change(c, line, arg);
	} else if (!strcmp(line, "NETPLAY_HOST")) {
		/* Host Game over a running game: it closes (its progress saved
		 * like at every quit) and starts again from there as a host. */
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		if (session.hardcore) {
			notify_hardcore();
			reply(c, "ERR hardcore\n");
			return;
		}
		if (session.net_launch[0] || session.netplay != NET_OFF) {
			reply(c, "ERR busy\n");
			return;
		}
		session.relaunch_host = true;
		request_quit();
		reply(c, "OK\n");
	} else if (!strcmp(line, "NETPLAY_STOP")) {
		/* Stop hosting or leave the host; the game goes on alone. */
		if (!running(c))
			return;
		if (native_core(session.core)) {
			reply(c, "ERR native\n");
			return;
		}
		if (!session.net_launch[0] && session.netplay == NET_OFF) {
			reply(c, "ERR netplay\n");
			return;
		}
		ra_command("SET_PAUSED 0");
		ra_command("NETPLAY_STOP");
		reply(c, "OK\n");
	} else if (!strcmp(line, "NETPLAY_HOSTS")) {
		start_discovery(c);
	} else if (!strcmp(line, "SCREENSHOT")) {
		if (!running(c))
			return;
		reply(c, begin_screenshot() ? "OK\n" : "ERR busy\n");
	} else if (!strcmp(line, "NDS_LAYOUT") && arg) {
		/* NDS_LAYOUT <index of nds_layouts> (Quick Menu Screen Layout). */
		if (!running(c))
			return;
		if (strcmp(session.core, MELONDS_NUUBOS) != 0) {
			reply(c, "ERR core\n");
			return;
		}
		set_nds_layout(atoi(arg));
		reply(c, "OK\n");
	} else if (!strcmp(line, "NDS_CORNER") && arg) {
		/* NDS_CORNER <index of nds_corners> (Quick Menu, Picture in
		 * Picture only). */
		if (!running(c))
			return;
		if (strcmp(session.core, MELONDS_NUUBOS) != 0) {
			reply(c, "ERR core\n");
			return;
		}
		set_nds_corner(atoi(arg));
		reply(c, "OK\n");
	} else if (!strcmp(line, "NDS_AUTOSWAP") && arg && (!strcmp(arg, "0") || !strcmp(arg, "1"))) {
		/* NDS_AUTOSWAP 0|1: the screen with the 3D stays the main one. */
		if (!running(c))
			return;
		if (strcmp(session.core, MELONDS_NUUBOS) != 0) {
			reply(c, "ERR core\n");
			return;
		}
		set_nds_autoswap(arg[0] == '1');
		reply(c, "OK\n");
	} else if (!strcmp(line, "HOTKEY") && arg) {
		/* A game hotkey by name, as inputd sends it (tests, remote). */
		if (!running(c))
			return;
		handle_hotkey(arg);
		reply(c, "OK\n");
	} else if ((!strcmp(line, "GAME_SETTINGS") || !strcmp(line, "GAME_SET") ||
		    !strcmp(line, "GAME_RESET") || !strcmp(line, "SYSTEM_SETTINGS") ||
		    !strcmp(line, "SYSTEM_SET") || !strcmp(line, "SYSTEM_RESET") ||
		    !strcmp(line, "SYSTEM_RESET_GAMES")) && arg) {
		handle_game_settings(c, line, arg);
	} else if (!strcmp(line, "SETTINGS")) {
		handle_settings(c, NULL, NULL);
	} else if (!strcmp(line, "SET") && arg) {
		char *value = strchr(arg, '\t');

		if (value)
			*value++ = '\0';
		handle_settings(c, arg, value ? value : "");
	} else if (!strcmp(line, "STATES")) {
		handle_states(c, arg);
	} else if (!strcmp(line, "SAVE_FILES")) {
		handle_save_files(c, arg);
	} else if (!strcmp(line, "DELETE_STATE") && arg) {
		handle_delete_state(c, arg);
	} else if (!strcmp(line, "STORAGE_LOST") && arg) {
		size_t len = strlen(arg);

		reply(c, "OK\n");
		if (session.state != SESSION_RUNNING || !len ||
		    strncmp(session.rom, arg, len) || session.rom[len] != '/')
			return;
		log_msg("emud: the ROM's storage %s went away, saving and closing", arg);
		notify_storage_lost();
		/* Saves and states live on SD1: the core still has the game in
		 * memory, so the automatic state is taken first (not in
		 * hardcore), then the session ends like before a power off.
		 * A core stuck reading the missing card is killed by the quit
		 * timeout. */
		if (saves_by_itself() && !native_core(session.core) &&
		    session.pending == PENDING_NONE) {
			if (!session.settings.slot_rotation)
				(void)begin_save(AUTO_SLOT, true);
			else if (save_next(true))
				session.quit_saved = true;
		}
		session.quit_requested = true;
		if (session.pending == PENDING_NONE)
			request_quit();
	} else if (!strcmp(line, "LAST_GAME")) {
		last_game(c);
	} else if (!strcmp(line, "PRE_POWER") && arg) {
		if (strcmp(arg, "sleep") && strcmp(arg, "restart") &&
		    strcmp(arg, "poweroff")) {
			reply(c, "ERR action\n");
			return;
		}
		if (!strcmp(arg, "poweroff"))
			remember_last_game();
		if (session.state == SESSION_IDLE) {
			reply(c, "OK\n");
			return;
		}
		if (session.power_client >= 0) {
			reply(c, "ERR busy\n");
			return;
		}
		session.power_client = (int)(c - clients);
		copy_text(session.power_action, sizeof(session.power_action), arg);
		if (session.disc_insert_ms)
			close_disc_tray();
		/* Menu on Sleep: the Quick Menu opens over the game (which it
		 * pauses) before the console sleeps, so the wake finds it
		 * waiting. inputd opens it only when it is closed. */
		session.menu_deadline_ms = 0;
		if (!strcmp(arg, "sleep") && session.settings.menu_on_sleep &&
		    session.state == SESSION_RUNNING && !session.menu &&
		    session.input_fd >= 0) {
			if (write_all(session.input_fd, "MENU SHOW\n", 10) == 0)
				session.menu_deadline_ms = monotonic_ms() + 1000;
			else
				log_msg("emud: Quick Menu on sleep to inputd failed");
		}
		/* Progress is safe before every power action (CLAUDE §20.1):
		 * in the automatic slot, or with slot rotation in the next slot
		 * (the quit before restart/poweroff then does not save again);
		 * a state operation already running completes first. Hardcore
		 * sessions have no states: SRAM is written by the quit. */
		if (session.state == SESSION_RUNNING && saves_by_itself() &&
		    !native_core(session.core) && !session.menu && session.pending == PENDING_NONE) {
			if (!session.settings.slot_rotation)
				(void)begin_save(AUTO_SLOT, true);
			else if (save_next(true) && strcmp(arg, "sleep") != 0)
				session.quit_saved = true;
		}
		finish_power_wait();
	} else {
		reply(c, "ERR unknown\n");
	}
}

static void process_client(struct client *c)
{
	char buf[512];
	ssize_t n = read(c->fd, buf, sizeof(buf));

	if (n <= 0) {
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			return;
		close_client(c);
		return;
	}
	for (ssize_t i = 0; i < n && c->fd >= 0; i++) {
		if (buf[i] == '\n') {
			c->buf[c->used] = '\0';
			handle_command(c, c->buf);
			c->used = 0;
		} else if (c->used + 1 < sizeof(c->buf)) {
			c->buf[c->used++] = buf[i];
		} else {
			c->used = 0;
		}
	}
}

static int make_server(void)
{
	struct sockaddr_un addr;
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);

	if (fd < 0)
		return -1;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	copy_text(addr.sun_path, sizeof(addr.sun_path), SOCKET_PATH);
	unlink(SOCKET_PATH);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
	    chmod(SOCKET_PATH, 0660) != 0 || listen(fd, 8) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static void accept_client(int server)
{
	int fd = accept4(server, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);

	if (fd < 0)
		return;
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (clients[i].fd >= 0)
			continue;
		clients[i].fd = fd;
		clients[i].subscribed = false;
		clients[i].used = 0;
		return;
	}
	close(fd);
}

/* EPIC-057: /userdata/bios/pico-8 is always there with a short readme
 * naming the two files of the user's own PICO-8 copy. */
static void ensure_pico8_folder(void)
{
	if (mkdir_p(PICO8_DIR) != 0)
		return;
	(void)seed_file(SHARE_DIR "/pico8/README.txt", PICO8_DIR "/README.txt");
}

int main(void)
{
	struct sigaction sa;
	int server;
	int user_watch;
	FILE *pid_fp;

	for (int i = 0; i < MAX_CLIENTS; i++)
		clients[i].fd = -1;
	reset_session();

	if (mkdir_p(RUN_ROOT) != 0 || pipe2(sigchld_pipe, O_CLOEXEC | O_NONBLOCK) != 0) {
		perror("nuubos-emud: init");
		return 1;
	}
	load_game_cpu_caps();
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handle_sigchld;
	sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGCHLD, &sa, NULL);
	sa.sa_handler = handle_stop;
	sa.sa_flags = 0;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	server = make_server();
	if (server < 0) {
		perror("nuubos-emud: socket");
		return 1;
	}
	pid_fp = fopen(PIDFILE, "w");
	if (pid_fp) {
		fprintf(pid_fp, "%ld\n", (long)getpid());
		fclose(pid_fp);
	}
	log_msg("emud: started pid=%ld", (long)getpid());
	sync_low_latency(); /* a mark left by a crashed emud */
	(void)mkdir_p(USER_SHADERS);
	(void)mkdir_p(USER_BEZELS);
	if (mkdir_p(BIOS_DIR) == 0) {
		ensure_pico8_folder();
		start_system_seed();
	}
	(void)mkdir_p(RUN_ROOT "/user");
	user_watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
	if (user_watch >= 0)
		(void)inotify_add_watch(user_watch, RUN_ROOT "/user", IN_CLOSE_WRITE | IN_MOVED_TO);
	send_home_hotkeys();

	while (!stop_requested) {
		struct pollfd pfd[8 + MAX_CLIENTS];
		int who[8 + MAX_CLIENTS];
		nfds_t count = 0;
		int rc;

		pfd[count] = (struct pollfd){ server, POLLIN, 0 };
		who[count++] = -1;
		pfd[count] = (struct pollfd){ sigchld_pipe[0], POLLIN, 0 };
		who[count++] = -2;
		if (session.stdout_fd >= 0) {
			pfd[count] = (struct pollfd){ session.stdout_fd, POLLIN, 0 };
			who[count++] = -3;
		}
		if (session.inotify_fd >= 0) {
			pfd[count] = (struct pollfd){ session.inotify_fd, POLLIN, 0 };
			who[count++] = -4;
		}
		if (session.input_fd >= 0) {
			pfd[count] = (struct pollfd){ session.input_fd, POLLIN, 0 };
			who[count++] = -5;
		}
		if (session.shot_fd > 0) {
			pfd[count] = (struct pollfd){ session.shot_fd, POLLIN, 0 };
			who[count++] = -6;
		}
		if (discovery.fd >= 0) {
			pfd[count] = (struct pollfd){ discovery.fd, POLLIN, 0 };
			who[count++] = -7;
		}
		if (user_watch >= 0) {
			pfd[count] = (struct pollfd){ user_watch, POLLIN, 0 };
			who[count++] = -8;
		}
		for (int i = 0; i < MAX_CLIENTS; i++) {
			if (clients[i].fd < 0)
				continue;
			pfd[count] = (struct pollfd){ clients[i].fd, POLLIN, 0 };
			who[count++] = i;
		}

		rc = poll(pfd, count, session_timeout_ms());
		if (rc < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		session_timers();
		for (nfds_t i = 0; i < count; i++) {
			if (!pfd[i].revents)
				continue;
			switch (who[i]) {
			case -1:
				accept_client(server);
				break;
			case -2:
				reap_children();
				break;
			case -3:
				if (session.stdout_fd >= 0)
					process_ra_output();
				break;
			case -4:
				if (session.inotify_fd >= 0)
					process_watch();
				break;
			case -5:
				if (session.input_fd >= 0)
					process_input_link();
				break;
			case -6:
				if (session.shot_fd > 0)
					process_shot_watch();
				break;
			case -7:
				if (discovery.fd >= 0)
					process_discovery();
				break;
			case -8: {
				char events[4096] __attribute__((aligned(8)));
				ssize_t n = read(user_watch, events, sizeof(events));
				bool active = false;

				for (ssize_t at = 0; at + (ssize_t)sizeof(struct inotify_event) <= n;) {
					const struct inotify_event *ev = (const struct inotify_event *)(events + at);

					active |= ev->len && !strcmp(ev->name, "active");
					at += (ssize_t)(sizeof(*ev) + ev->len);
				}
				if (active && session.state != SESSION_RUNNING)
					send_home_hotkeys();
				break;
			}
			default:
				if (clients[who[i]].fd >= 0)
					process_client(&clients[who[i]]);
				break;
			}
		}
	}

	if (session.state != SESSION_IDLE && session.pid > 0) {
		/* Service stop (shutdown): let RetroArch close the content and
		 * write its save files, woken by SIGCHLD, bounded. */
		long long deadline = monotonic_ms() + QUIT_TIMEOUT_MS;
		bool exited = false;

		if (native_core(session.core)) {
			if (session.paused)
				kill(session.pid, SIGCONT);
			kill(session.pid, SIGTERM);
		} else {
			ra_command("SET_MUTED 1");
			ra_command("SET_PAUSED 0");
			ra_command("QUIT");
		}
		while (!exited && monotonic_ms() < deadline) {
			struct pollfd p = { sigchld_pipe[0], POLLIN, 0 };
			char drain[32];

			(void)poll(&p, 1, (int)(deadline - monotonic_ms()));
			while (read(sigchld_pipe[0], drain, sizeof(drain)) > 0)
				;
			exited = waitpid(session.pid, NULL, WNOHANG) == session.pid;
		}
		if (!exited)
			kill(-session.pid, SIGKILL);
		if (native_core(session.core) && session.splore)
			sync_splore_carts(session.user);
		library_session("SESSION_END", session.game);
	}
	unlink(SOCKET_PATH);
	unlink(PIDFILE);
	return 0;
}
