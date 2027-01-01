/*
 * Game pages of nuubUI, all built from the owning services' data on the
 * generic rows of home.slint (GenRow):
 *
 *   50 Game Details (EPIC-016)      nuubos-libraryd DETAILS + nuubos-emud
 *   51 Game Settings (EPIC-018)     nuubos-emud GAME_SETTINGS / GAME_SET,
 *                                   Get More Emulators (nuubos-libretroctl
 *                                   cores, job core-install)
 *   52/53 BIOS Files (EPIC-033)     nuubos-biosctl
 *   54 RetroAchievements (EPIC-017) nuubos-achievementsctl
 *   55 Game Hotkeys, 56 Performance Overlay   nuubos-emud SETTINGS / SET
 *   Start Game (a Home bottom sheet) nuubos-emud STATES, LAUNCH <mode>
 *   63 Software Update (EPIC-048)   nuubos-updatectl, nuubos-update-apply
 *   66 Syncthing (EPIC-034)         syncui.rs (nuubos-syncd)
 *
 * Settings → Gaming (68) itself is built here too (gaming-rows): the
 * RetroAchievements account, the ScreenScraper account and bulk scraping
 * (EPIC-015, nuubos-scraper, nuubos-jobd), BIOS Files and the libretro
 * cheat collection (job cheats-update).
 *
 * The optional network services (Remote Services EPIC-037/039 through
 * nuubos-remotectl) are also rows of Settings → Connectivity,
 * section SERVICES (connectivity-services), built here from the same
 * replies.
 *
 * 50 is the console game page GameDetailsPage (details-page: hero cover,
 * blurred backdrop, metadata chips, description, a row of actions), 51
 * a Settings shell of its own (details-active), both opened from Home; 52-54 are Settings pages. This module keeps
 * no product state: every row reflects the last service reply and every
 * action is a service request. Long work (scraping) is a nuubos-jobd job
 * whose progress is the job's Live Notification.
 */

use crate::{
    guarded_scroll_offset, handle_settings_action, move_model_selection, navigate_settings_view, sectioned_scroll,
    open_settings_choice, open_system_keyboard, play_ui_sound, tr, tr_arg, write_ui_context,
    DetailAction, DetailChip, GenRow, HomeWindow,
};
use slint::{ComponentHandle, Image, Model, ModelRc, Rgba8Pixel, SharedPixelBuffer, VecModel};
use std::cell::RefCell;
use std::io::{BufRead, BufReader, Read, Write};
use std::os::unix::net::UnixStream;
use std::process::{Command, Stdio};
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

const LIBRARY_SOCKET: &str = "/run/nuubos/libraryd.sock";
const EMULATION_SOCKET: &str = "/run/nuubos/emud.sock";

/* System keyboard purposes owned by this module. */
pub const KEYBOARD_COLLECTION: i32 = 11;
pub const KEYBOARD_RA_NAME: i32 = 12;
pub const KEYBOARD_RA_PASSWORD: i32 = 13;
pub const KEYBOARD_SS_NAME: i32 = 14;
pub const KEYBOARD_SS_PASSWORD: i32 = 15;
pub const KEYBOARD_TGDB_KEY: i32 = 26;
pub const KEYBOARD_SEARCH: i32 = 27;
pub const KEYBOARD_GAME_NAME: i32 = 33;

/* The Details shell owns Home input. */
pub static ACTIVE: AtomicBool = AtomicBool::new(false);

#[derive(Clone, Default)]
struct Member {
    id: String,
    name: String,
    member: bool,
}

#[derive(Clone, Default)]
struct Details {
    id: String,
    system: String,
    system_name: String,
    title: String,
    /* The list name the user gave the game (empty: automatic). */
    list_name: String,
    /* Cover art path (libraryd). */
    cover: String,
    available: bool,
    last: i64,
    time: i64,
    sessions: i64,
    path: String,
    /* The game's file on the console (libraryd file=), for emud. */
    file: String,
    /* A game in a folder of its own: Delete Game removes the folder. */
    folder: bool,
    /* Ports: whether the user let this port read Music and Videos
     * (nuubos-portsd MEDIA_ACCESS). */
    media_access: bool,
    members: Vec<Member>,
    /* The user's tags of the game (libraryd field 13). */
    tags: Vec<String>,
    meta: Vec<(String, String)>,
    /* Search System (GitHub #29): (id, name) of every system and the ids
     * the metadata source can search; the source and its Cover Region. */
    all_systems: Vec<(String, String)>,
    search_systems: Vec<String>,
    source: String,
    source_region: String,
    /* nuubos-emud */
    core: String,
    core_default: String,
    core_override: String,
    cores: Vec<String>,
    /* A user emulator's NAME by its id (emud core_name lines). */
    core_names: Vec<(String, String)>,
    aspect: String,
    scaling: String,
    filter: String,
    filter_default: String,
    /* The user's own shader presets (/userdata/shaders), path without
     * extension. */
    user_filters: Vec<String>,
    bezel_supported: bool,
    /* "" (inherited), "on", "off" or "user:<image>" (emud). */
    bezel: String,
    bezel_default: String,
    system_bezel: String,
    /* The user's own images in /userdata/bezels. */
    user_bezels: Vec<String>,
    /* Emulation accuracy (melonDS-nuubOS only): override and default. */
    accuracy_supported: bool,
    accuracy: String,
    accuracy_default: String,
    /* Nintendo 64 accessory: "" = Rumble Pak (default), "memory". */
    pak_supported: bool,
    pak: String,
    /* Resolution: 3D render resolution "" = Auto, "1x", "2x"; J2ME ""
     * (Auto), "auto" or a phone WxH like "360x640". The default is "auto"
     * (by the output or the core option), "1x", "2x", a WxH or "custom". */
    resolution_supported: bool,
    resolution: String,
    resolution_default: String,
    /* Frameskip: "" = the user's core option, "off", "auto", "max"; the
     * default is one of those or "custom". */
    frameskip_supported: bool,
    frameskip: String,
    frameskip_default: String,
    /* Video Driver (RetroArch cores that can use Vulkan): "" = Auto,
     * "vulkan" or "gl"; the default is the one Auto gives. */
    video_supported: bool,
    video: String,
    video_default: String,
    /* Automatic Save: "" = on, "off" (a game under a system set to off can
     * be "on"). */
    autosave_supported: bool,
    autosave: String,
    /* System Settings (GitHub #12): the system's own values a game
     * inherits ("" = none), and for a system the games with their own. */
    system_core: String,
    system_aspect: String,
    system_scaling: String,
    system_filter: String,
    system_accuracy: String,
    system_pak: String,
    system_resolution: String,
    system_frameskip: String,
    system_video: String,
    system_autosave: String,
    games: i32,
    /* Controls (user request 2026-10-29): the system's pad buttons
     * (control, label: "" = the control's name, "#n" = string n) and the
     * controls set, own and the system's (control, target). */
    pad: Vec<(String, String)>,
    remap: Vec<(String, String)>,
    system_remap: Vec<(String, String)>,
    /* nuubos-biosctl: missing required firmware for the system. */
    bios_missing: bool,
}

impl Details {
    fn meta(&self, key: &str) -> &str {
        self.meta.iter().find(|(k, _)| k == key).map(|(_, v)| v.as_str()).unwrap_or("")
    }
}

#[derive(Clone, Default)]
struct BiosSystem {
    id: String,
    name: String,
    state: String,
    present: i64,
    total: i64,
}

#[derive(Clone, Default)]
struct BiosFile {
    system: String,
    path: String,
    required: bool,
    state: String,
    desc: String,
}

#[derive(Default)]
struct State {
    details: Details,
    /* syncd's answer about a game's saves: (game, answer). */
    sync: (String, String),
    /* System Settings (GitHub #12): the system's page, on its own (77,
     * from Settings → Gaming → System Settings, 76) or inside the Details
     * shell from a game's settings (51 with sys_scope). */
    sys: Details,
    sys_scope: bool,
    /* The system page was opened from a system tile on Home: Back returns there. */
    sys_from_home: bool,
    /* The Controls sub-page of Game Settings (51) or a system's page (77). */
    controls: bool,
    /* Advanced Search (GitHub #29) on page 51: search name, system and
     * Cover Region of the game. */
    search: bool,
    /* Page 76: (id, name, effective emulator) of the systems with games. */
    systems: Vec<(String, String, String)>,
    /* The row page 76 lands on once loaded (back from a system). */
    systems_focus: String,
    bios: Vec<BiosSystem>,
    bios_files: Vec<BiosFile>,
    bios_system: String,
    ra_user: String,
    ra_enabled: bool,
    ra_hardcore: bool,
    /* Offline Achievements (RAOfflineProxy, GitHub #18): casual only. */
    ra_offline: bool,
    ra_name_pending: String,
    ss_user: String,
    ss_available: bool,
    /* Metadata source (nuubos-scraper provider) and the end of the user's
     * TheGamesDB key. */
    ss_provider: String,
    /* Cover Region (GitHub #10): auto | us | eu | jp | wor. */
    ss_region: String,
    ss_apikey: String,
    ss_name_pending: String,
    /* A bulk scrape job is running. */
    ss_busy: bool,
    /* Scan for New Games: 1 = requested, 2 = libraryd reported it running. */
    lib_scan: u8,
    /* The library is being read again: Game Details looks again at its end. */
    details_stale: bool,
    /* Row keys of Settings → Gaming, in order. */
    gaming_keys: Vec<String>,
    /* The user's emulation settings (nuubos-emud SETTINGS). */
    emu: Vec<(String, String)>,
    remote: Vec<(String, String)>,
    remote_password: String,
    update: Vec<(String, String)>,
    update_result: String,
    /* The update job running from this page ("download" | "install"), its
     * progress 0..100: its row becomes a progress bar. */
    update_job: String,
    update_progress: i32,
    /* Row keys of Connectivity's SERVICES section, in order. */
    service_keys: Vec<String>,
    /* Row keys of the page on screen, in GenRow order. */
    keys: Vec<String>,
    actionable: Vec<bool>,
    /* The destructive row waiting for its confirming press. */
    armed: String,
    /* The action waiting on the generic settings_dialog's confirm press
     * ("hardcore", or "slots:<value>" for a Save State Slots decrease -
     * see dialog_action()). Whatever opens the dialog sets it first; it
     * is cleared on Back/confirm, but closing Settings closes the dialog
     * from home.slint without clearing it, so a stale value can remain
     * until the next opener overwrites it. */
    dialog_pending: String,
    busy: bool,
    /* Where Back goes from pages 52-54, 63 and 66. */
    back: i32,
    /* Get More Emulators: the buildbot list is being fetched; the core
     * being downloaded (job core-install) and its progress. */
    cores_loading: bool,
    core_job: String,
    core_progress: i32,
    /* Where the list was asked for (settings view, System Settings), and
     * the system whose emulator the download becomes (None: the game). */
    core_offer_page: (i32, bool),
    core_job_system: Option<String>,
    /* The libretro cheat collection (nuubos-libretroctl cheats status):
     * downloaded, when; its update job runs, its progress. */
    cheats_present: bool,
    cheats_updated: i64,
    cheats_job: bool,
    cheats_progress: i32,
}

thread_local! {
    static STATE: RefCell<State> = RefCell::new(State::default());
}

/* ---------------------------------------------------------------- */
/* Service requests                                                 */
/* ---------------------------------------------------------------- */

fn request(socket: &str, line: &str, multi: bool, timeout: u64) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(socket)?;
    stream.set_read_timeout(Some(Duration::from_secs(timeout)))?;
    stream.write_all(line.as_bytes())?;
    stream.write_all(b"\n")?;
    let mut reply = String::new();
    let mut reader = BufReader::new(stream);
    loop {
        let mut l = String::new();
        if reader.read_line(&mut l)? == 0 {
            break;
        }
        let done = !multi || l.trim_end() == "end=1" || l.starts_with("ERR");
        reply.push_str(&l);
        if done {
            break;
        }
    }
    Ok(reply)
}

fn library(line: &str, multi: bool) -> String {
    request(LIBRARY_SOCKET, line, multi, 3).unwrap_or_default()
}

pub(crate) fn emulation(line: &str, multi: bool) -> String {
    request(EMULATION_SOCKET, line, multi, 3).unwrap_or_default()
}

/* Puts `items` into the model behind `current`: in place when the row
 * count is unchanged, writing only the rows that differ, else a new model
 * (returned for the caller to set). A new model re-instantiates every row
 * (layout, text shaping, animations restarted): Game Details rebuilt all its
 * buttons and chips on each left/right, ~50 ms of UI thread per press on the
 * H700 (2026-10-15). */
pub(crate) fn sync_model<T: Clone + PartialEq + 'static>(current: ModelRc<T>, items: Vec<T>) -> Option<ModelRc<T>> {
    if current.row_count() == items.len() && current.as_any().is::<VecModel<T>>() {
        for (i, item) in items.into_iter().enumerate() {
            if current.row_data(i).as_ref() != Some(&item) {
                current.set_row_data(i, item);
            }
        }
        return None;
    }
    Some(ModelRc::from(Rc::new(VecModel::from(items))))
}

/* A product CLI (the service contract of these features), optionally fed
 * one secret line on stdin so it never appears in a process list. */
pub(crate) fn run_tool(program: &str, args: &[&str], stdin_line: Option<String>) -> String {
    let mut cmd = Command::new(program);
    cmd.args(args).stdout(Stdio::piped()).stderr(Stdio::null());
    cmd.stdin(if stdin_line.is_some() { Stdio::piped() } else { Stdio::null() });
    let Ok(mut child) = cmd.spawn() else { return String::new() };
    if let (Some(line), Some(mut input)) = (stdin_line, child.stdin.take()) {
        let _ = input.write_all(line.as_bytes());
        let _ = input.write_all(b"\n");
    }
    let mut out = String::new();
    if let Some(mut stdout) = child.stdout.take() {
        let _ = stdout.read_to_string(&mut out);
    }
    let _ = child.wait();
    out
}

fn active_user() -> String {
    std::fs::read_to_string("/run/nuubos/user/active").map(|s| s.trim().to_owned()).unwrap_or_default()
}

/* ---------------------------------------------------------------- */
/* Parsing                                                          */
/* ---------------------------------------------------------------- */

fn parse_details(reply: &str, d: &mut Details) {
    for line in reply.lines() {
        let Some((key, value)) = line.split_once('=') else { continue };
        match key {
            "game" => {
                let f: Vec<&str> = value.split('\t').collect();
                if f.len() >= 9 {
                    d.id = f[0].into();
                    d.system = f[1].into();
                    d.title = f[2].into();
                    d.cover = f[3].into();
                    d.last = f[5].parse().unwrap_or(0);
                    d.time = f[6].parse().unwrap_or(0);
                    d.available = f[7] == "1";
                    d.tags = f.get(12).map(|t| t.split(',').filter(|t| !t.is_empty()).map(String::from).collect())
                        .unwrap_or_default();
                }
            }
            "system_name" => d.system_name = value.into(),
            "list_name" => d.list_name = value.into(),
            "sessions" => d.sessions = value.parse().unwrap_or(0),
            "folder" => d.folder = value == "1",
            "file" => d.file = value.into(),
            /* Games-card games are "sd2:<path>" (libraryd): shown as SD2 › <path>. */
            "path" => d.path = match value.strip_prefix("sd2:") {
                Some(rest) => format!("SD2 › {rest}"),
                None => value.into(),
            },
            "member" => {
                let f: Vec<&str> = value.split('\t').collect();
                if f.len() >= 3 {
                    d.members.push(Member { id: f[0].into(), name: f[1].into(), member: f[2] == "1" });
                }
            }
            k if k.starts_with("meta_") => d.meta.push((k[5..].to_owned(), value.to_owned())),
            _ => {}
        }
    }
}

fn parse_game_settings(reply: &str, d: &mut Details) {
    for line in reply.lines() {
        let Some((key, value)) = line.split_once('=') else { continue };
        match key {
            "core" => d.core = value.into(),
            "core_default" => d.core_default = value.into(),
            "core_override" => d.core_override = value.into(),
            "cores" => {
                d.cores = value.split(',').filter(|c| !c.is_empty()).map(str::to_owned).collect();
                d.core_names.clear();
            }
            "core_name" => if let Some((id, name)) = value.split_once('\t') {
                d.core_names.push((id.to_owned(), name.to_owned()));
            },
            "aspect" => d.aspect = value.into(),
            "scaling" => d.scaling = value.into(),
            "filter" => d.filter = value.into(),
            "filter_default" => {
                d.filter_default = value.into();
                d.user_filters.clear();
            }
            "user_filter" => d.user_filters.push(value.into()),
            "bezel_supported" => d.bezel_supported = value == "1",
            "bezel" => d.bezel = value.into(),
            "bezel_default" => {
                d.bezel_default = value.into();
                d.user_bezels.clear();
            }
            "system_bezel" => d.system_bezel = value.into(),
            "user_bezel" => d.user_bezels.push(value.into()),
            "accuracy_supported" => d.accuracy_supported = value == "1",
            "accuracy" => d.accuracy = value.into(),
            "accuracy_default" => d.accuracy_default = value.into(),
            "pak_supported" => d.pak_supported = value == "1",
            "pak" => d.pak = value.into(),
            "resolution_supported" => d.resolution_supported = value == "1",
            "resolution" => d.resolution = value.into(),
            "resolution_default" => d.resolution_default = value.into(),
            "frameskip_supported" => d.frameskip_supported = value == "1",
            "frameskip" => d.frameskip = value.into(),
            "frameskip_default" => d.frameskip_default = value.into(),
            "video_supported" => d.video_supported = value == "1",
            "video" => d.video = value.into(),
            "video_default" => d.video_default = value.into(),
            "autosave_supported" => d.autosave_supported = value == "1",
            "autosave" => d.autosave = value.into(),
            "system_core" => d.system_core = value.into(),
            "system_aspect" => d.system_aspect = value.into(),
            "system_scaling" => d.system_scaling = value.into(),
            "system_filter" => d.system_filter = value.into(),
            "system_accuracy" => d.system_accuracy = value.into(),
            "system_pak" => d.system_pak = value.into(),
            "system_resolution" => d.system_resolution = value.into(),
            "system_frameskip" => d.system_frameskip = value.into(),
            "system_video" => d.system_video = value.into(),
            "system_autosave" => d.system_autosave = value.into(),
            "games" => d.games = value.parse().unwrap_or(0),
            "pad" => d.pad = pairs_list(value),
            "remap" => d.remap = pairs_list(value),
            "system_remap" => d.system_remap = pairs_list(value),
            _ => {}
        }
    }
}

/* "a:b,c:d" -> [(a, b), (c, d)] */
fn pairs_list(value: &str) -> Vec<(String, String)> {
    value.split(',').filter_map(|p| p.split_once(':')).map(|(a, b)| (a.to_owned(), b.to_owned())).collect()
}

fn parse_bios(reply: &str) -> (Vec<BiosSystem>, Vec<BiosFile>) {
    let mut systems = Vec::new();
    let mut files = Vec::new();
    for line in reply.lines() {
        if let Some(v) = line.strip_prefix("system=") {
            let f: Vec<&str> = v.split('\t').collect();
            if f.len() >= 6 {
                systems.push(BiosSystem {
                    id: f[0].into(),
                    name: f[1].into(),
                    state: f[3].into(),
                    present: f[4].parse().unwrap_or(0),
                    total: f[5].parse().unwrap_or(0),
                });
            }
        } else if let Some(v) = line.strip_prefix("file=") {
            let f: Vec<&str> = v.split('\t').collect();
            if f.len() >= 5 {
                files.push(BiosFile {
                    system: f[0].into(),
                    path: f[1].into(),
                    required: f[2] == "1",
                    state: f[3].into(),
                    desc: f[4].into(),
                });
            }
        }
    }
    (systems, files)
}

fn kv<'a>(reply: &'a str, key: &str) -> &'a str {
    reply
        .lines()
        .find_map(|l| l.strip_prefix(key).and_then(|r| r.strip_prefix('=')))
        .unwrap_or("")
}

fn pairs(reply: &str) -> Vec<(String, String)> {
    reply
        .lines()
        .filter_map(|l| l.split_once('='))
        .filter(|(k, _)| *k != "end")
        .map(|(k, v)| (k.to_owned(), v.to_owned()))
        .collect()
}

fn emu_get(st: &State, key: &str) -> String {
    st.emu.iter().find(|(k, _)| k == key).map(|(_, v)| v.clone()).unwrap_or_default()
}

/* Game hotkey actions in page order, with their labels. */
const HOTKEYS: [(&str, usize, &str); 9] = [
    ("save_state", 417, "Save State"),
    ("load_state", 418, "Load State"),
    ("slot_next", 779, "Next Slot"),
    ("slot_prev", 780, "Previous Slot"),
    ("fast_forward", 781, "Fast Forward"),
    ("quit", 422, "Quit Game"),
    ("screenshot", 592, "Screenshot"),
    /* Nintendo DS (melonDS-nuubOS) */
    ("screen_layout", 1302, "Screen Layout"),
    ("stylus", 1307, "Stylus"),
];

/* Controls a hotkey can use (Quick Menu button + this control). */
const HOTKEY_CONTROLS: [&str; 16] = [
    "menu_confirm", "menu_back", "face_north", "face_west", "menu_up", "menu_down", "menu_left",
    "menu_right", "l1", "r1", "l2", "r2", "l3", "r3", "settings", "select",
];

/* Performance overlay fields, in overlay order. */
const OVERLAY_FIELDS: [(&str, usize, &str); 8] = [
    ("fps", 783, "Frame Rate"),
    ("cpu", 0, "CPU"),
    ("gpu", 0, "GPU"),
    ("ram", 0, "RAM"),
    ("temp", 784, "Temperature"),
    ("power", 785, "Power Draw"),
    ("battery", 786, "Battery"),
    ("clock", 787, "Clock"),
];

/* "today • 15:32" for a state saved at mtime (local hh:mm from emud). */
fn saved_when(ui: &HomeWindow, mtime: i64, hhmm: &str) -> String {
    format!("{} • {}", days_ago(ui, mtime), hhmm)
}

/* ---------------------------------------------------------------- */
/* Labels                                                           */
/* ---------------------------------------------------------------- */

pub(crate) fn row(title: String, value: String, detail: String) -> GenRow {
    GenRow { title: title.into(), value: value.into(), detail: detail.into(), enabled: true, ..Default::default() }
}

pub(crate) fn nav(title: String, value: String) -> GenRow {
    GenRow { navigates: true, ..row(title, value, String::new()) }
}

pub(crate) fn toggle(title: String, on: bool, detail: String) -> GenRow {
    GenRow { toggle: true, toggle_on: on, ..row(title, String::new(), detail) }
}

fn duration(ui: &HomeWindow, seconds: i64) -> String {
    let minutes = (seconds / 60).max(1);
    if minutes >= 60 {
        tr(ui, 407, "{0} h {1} min")
            .replace("{0}", &(minutes / 60).to_string())
            .replace("{1}", &format!("{:02}", minutes % 60))
    } else {
        tr_arg(ui, 408, "{0} min", &minutes.to_string())
    }
}

pub(crate) fn days_ago(ui: &HomeWindow, last: i64) -> String {
    let now = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0);
    let days = (now - last).max(0) / 86400;
    match days {
        0 => tr(ui, 402, "today"),
        1 => tr(ui, 403, "yesterday"),
        n => tr_arg(ui, 404, "{0} days ago", &n.to_string()),
    }
}

fn aspect_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "core" => tr(ui, 529, "As the game"),
        "4:3" => "4:3".into(),
        "16:9" => "16:9".into(),
        "full" => tr(ui, 530, "Full Screen"),
        "square" => tr(ui, 1413, "Square Pixels"),
        _ => String::new(),
    }
}

/* The scaling policy (game_overrides.scaling in emud.c), independent of
 * Aspect Ratio (shape): combines freely, e.g. "4:3" + "integer"
 * (2026-10-30, split out of Aspect Ratio, which used to conflate the two
 * into one choice). */
fn scaling_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "smart" => tr(ui, 1479, "Smart"),
        "integer" => tr(ui, 1477, "Integer"),
        "overscale" => tr(ui, 1478, "Integer (Overscale)"),
        "off" => tr(ui, 54, "Off"),
        _ => String::new(),
    }
}

fn bezel_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "on" => tr(ui, 222, "On"),
        "off" | "" => tr(ui, 54, "Off"),
        v => v.rsplit([':', '/']).next().unwrap_or(v).to_owned(),
    }
}

fn filter_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "sharp" => tr(ui, 532, "Sharp"),
        "smooth" => tr(ui, 533, "Smooth"),
        "pixel" => tr(ui, 534, "Pixel Perfect"),
        "grid" => tr(ui, 1531, "LCD Grid"),
        "crt" => tr(ui, 777, "CRT Effect"),
        /* A RetroArch shader preset the user saved (emud filter_default). */
        "custom" => tr(ui, 1515, "Custom"),
        _ => v.strip_prefix("user:").map(|p| p.rsplit('/').next().unwrap_or(p).to_owned()).unwrap_or_default(),
    }
}

fn bios_state_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "ready" | "ok" => tr(ui, 66, "Ready"),
        "missing" => tr(ui, 577, "Missing"),
        "invalid" => tr(ui, 578, "Invalid"),
        "optional" => tr(ui, 579, "Optional"),
        "unverified" => tr(ui, 580, "Not verifiable"),
        other => other.to_owned(),
    }
}

fn default_label(ui: &HomeWindow, inherited: &str) -> String {
    tr_arg(ui, 528, "Default ({0})", inherited)
}

/* What an unset key gives: the system's value when it has one, else the
 * default. */
/* An emulator id as shown: a user emulator by its NAME. */
fn core_label(ui: &HomeWindow, d: &Details, id: &str) -> String {
    if id == "pico8_native" {
        return tr(ui, 1576, "PICO-8 (native)").into();
    }
    d.core_names.iter().find(|(c, _)| c == id).map(|(_, n)| n.clone()).unwrap_or_else(|| id.to_owned())
}

fn inherited_label(ui: &HomeWindow, system_value: &str, system_label: String, default: String) -> String {
    if system_value.is_empty() { default_label(ui, &default) } else { tr_arg(ui, 1448, "System ({0})", &system_label) }
}

pub const SYSTEMS_VIEW: i32 = 76;
pub const SYSTEM_VIEW: i32 = 77;

/* The page shows a system's settings, not a game's. */
fn system_scope(ui: &HomeWindow) -> bool {
    let view = ui.get_settings_view();
    view == SYSTEM_VIEW || (view == 51 && STATE.with(|st| st.borrow().sys_scope))
}

/* The details the Game/System Settings rows and dropdowns work on. */
fn scope_details(ui: &HomeWindow) -> Details {
    let system = system_scope(ui);
    STATE.with(|st| { let st = st.borrow(); if system { st.sys.clone() } else { st.details.clone() } })
}

/* Rows of Game Settings (a game) or System Settings (system). */
/* Advanced Search (GitHub #29): how the metadata source looks the game
 * up. A port is another system's game (Daytona USA for PSP is a
 * Dreamcast game); each row stores its choice and runs Update. */
fn search_rows(ui: &HomeWindow, st: &State, d: &Details, rows: &mut Vec<(String, GenRow, bool)>) {
    let on = !st.busy && d.available;
    let searched = if d.meta("search").is_empty() { d.title.clone() } else { d.meta("search").to_owned() };
    let mut name = row(tr(ui, 800, "Search Name"), searched,
        tr(ui, 1474, "Change it if the game is not found or the match is wrong."));
    name.navigates = true;
    name.enabled = on;
    rows.push(("search-name".into(), name, on));
    let mut system = row(tr(ui, 1469, "Search System"), search_system_name(d),
        tr(ui, 1470, "Change it for a port of a game from another system."));
    system.navigates = true;
    system.enabled = on;
    rows.push(("search-system".into(), system, on));
    if d.source != "thegamesdb" {
        /* The region alone as the value (640x480: room for the title). */
        let own = d.meta("search_region");
        let mut region = if own.is_empty() {
            row(tr(ui, 1419, "Cover Region"), region_label(ui, &d.source_region),
                tr_arg(ui, 1471, "As in Settings ({0})", &region_label(ui, &d.source_region)))
        } else {
            row(tr(ui, 1419, "Cover Region"), region_label(ui, own), String::new())
        };
        region.navigates = true;
        region.enabled = on;
        rows.push(("search-region".into(), region, on));
    }
}

/* The emulator name shown in Settings; internal ids of nuubOS engines get a
 * readable name (native PICO-8, EPIC-057). */
fn settings_rows(ui: &HomeWindow, st: &State, d: &Details, system: bool, rows: &mut Vec<(String, GenRow, bool)>) {
    if !system && !d.cores.is_empty() {
        /* At the end of the page (GAME_SETTINGS_ORDER). */
        let mut all = nav(tr_arg(ui, 1452, "{0} Settings", &d.system_name), String::new());
        all.detail = tr(ui, 1453, "Settings shared by every game of this system").into();
        rows.push(("sys-open".into(), all, true));
    }
    let effective_core = if !d.core_override.is_empty() { d.core_override.clone() }
        else if !d.system_core.is_empty() { d.system_core.clone() }
        else { d.core_default.clone() };
    let core = if !d.core_override.is_empty() { core_label(ui, d, &d.core_override) }
        else { inherited_label(ui, &d.system_core, core_label(ui, d, &d.system_core), core_label(ui, d, &d.core_default)) };
    /* Other libretro emulators, from the buildbot: the last entry of its list. */
    if system || st.core_job.is_empty() {
        let mut r = nav(tr(ui, 525, "Emulator"), core);
        if effective_core == "pico8_native" {
            r.detail = tr(ui, 1578, "Native PICO-8 has no save states or RetroAchievements").into();
        }
        rows.push(("core".into(), r, d.cores.len() > 1 || !system));
    } else {
        rows.push(("core".into(), progress_row(tr(ui, 1254, "Downloading emulator"), st.core_progress), false));
    }
    let aspect = if !d.aspect.is_empty() { aspect_label(ui, &d.aspect) }
        else { inherited_label(ui, &d.system_aspect, aspect_label(ui, &d.system_aspect), tr(ui, 529, "As the game")) };
    rows.push(("aspect".into(), nav(tr(ui, 526, "Aspect Ratio"), aspect), true));
    let scaling = if !d.scaling.is_empty() { scaling_label(ui, &d.scaling) }
        else { inherited_label(ui, &d.system_scaling, scaling_label(ui, &d.system_scaling), tr(ui, 54, "Off")) };
    rows.push(("scaling".into(), nav(tr(ui, 531, "Scaling"), scaling), true));
    let filter = if !d.filter.is_empty() { filter_label(ui, &d.filter) }
        else { inherited_label(ui, &d.system_filter, filter_label(ui, &d.system_filter), filter_label(ui, &d.filter_default)) };
    rows.push(("filter".into(), nav(tr(ui, 527, "Video Filter"), filter), true));
    if d.bezel_supported {
        let bezel = if !d.bezel.is_empty() { bezel_label(ui, &d.bezel) }
            else { inherited_label(ui, &d.system_bezel, bezel_label(ui, &d.system_bezel), bezel_label(ui, &d.bezel_default)) };
        rows.push(("bezel".into(), nav(tr(ui, 775, "Bezels"), bezel), true));
    }
    if d.accuracy_supported {
        let accuracy = if !d.accuracy.is_empty() { accuracy_label(ui, &d.accuracy) }
            else { inherited_label(ui, &d.system_accuracy, accuracy_label(ui, &d.system_accuracy), accuracy_label(ui, &d.accuracy_default)) };
        let mut r = nav(tr(ui, 1314, "Emulation Accuracy"), accuracy);
        /* Flycast (translucent sorting, default Accurate) or melonDS-nuubOS. */
        r.detail = if matches!(d.system.as_str(), "dreamcast" | "naomi" | "atomiswave") {
            tr(ui, 1383, "Fast can draw smoke and glass wrong")
        } else {
            tr(ui, 1317, "Choose Accurate if the game misbehaves")
        }
        .into();
        rows.push(("accuracy".into(), r, true));
    }
    if d.pak_supported {
        let value = if !d.pak.is_empty() { pak_label(ui, &d.pak) }
            else if !d.system_pak.is_empty() { tr_arg(ui, 1448, "System ({0})", &pak_label(ui, &d.system_pak)) }
            else { pak_label(ui, "") };
        let mut r = nav(tr(ui, 1339, "Controller Accessory"), value);
        r.detail = tr(ui, 1342, "One fits at a time: choose Controller Pak if the game saves on it").into();
        rows.push(("pak".into(), r, true));
    }
    if d.resolution_supported {
        let value = if !d.resolution.is_empty() { resolution_label(ui, &d.resolution) }
            else { inherited_label(ui, &d.system_resolution, resolution_label(ui, &d.system_resolution), resolution_label(ui, &d.resolution_default)) };
        let mut r = nav(tr(ui, 454, "Resolution"), value);
        r.detail = if d.core.starts_with("freej2me_plus") {
            tr(ui, 536, "Changes apply the next time the game starts")
        } else if d.resolution_default == "auto" {
            tr(ui, 1381, "Auto: 1x on the console, 2x on a TV")
        } else {
            tr(ui, 1382, "2x is sharper but can slow the game down")
        }
        .into();
        rows.push(("resolution".into(), r, true));
    }
    if d.frameskip_supported {
        let value = if !d.frameskip.is_empty() { frameskip_label(ui, &d.frameskip) }
            else { inherited_label(ui, &d.system_frameskip, frameskip_label(ui, &d.system_frameskip), frameskip_label(ui, &d.frameskip_default)) };
        let mut r = nav(tr(ui, 1464, "Frameskip"), value);
        r.detail = tr(ui, 1466, "Auto skips frames only when the game slows down").into();
        rows.push(("frameskip".into(), r, true));
    }
    if d.video_supported {
        let value = if !d.video.is_empty() { video_label(ui, &d.video) }
            else { inherited_label(ui, &d.system_video, video_label(ui, &d.system_video), video_label(ui, &d.video_default)) };
        let mut r = nav(tr(ui, 1581, "Video Driver"), value);
        r.detail = tr(ui, 1582, "Choose OpenGL if the game looks wrong").into();
        rows.push(("video".into(), r, true));
    }
    if d.autosave_supported {
        let value = if !d.autosave.is_empty() { autosave_label(ui, &d.autosave) }
            else { inherited_label(ui, &d.system_autosave, autosave_label(ui, &d.system_autosave), autosave_label(ui, "on")) };
        let mut r = nav(tr(ui, 765, "Automatic Save"), value);
        r.detail = tr(ui, 1641, "Resume where you left off").into();
        rows.push(("autosave".into(), r, true));
    }
    /* Emulated games only (ports and applications have no game pad). */
    if !d.cores.is_empty() {
        let custom = tr(ui, 1463, "Custom");
        let value = if !d.remap.is_empty() { custom }
            else if !d.system_remap.is_empty() { tr_arg(ui, 1448, "System ({0})", &custom) }
            else { String::new() };
        let mut r = nav(tr(ui, 1456, "Controls"), value);
        r.detail = tr(ui, 1457, "Choose what each button does in the game").into();
        rows.push(("controls".into(), r, true));
    }
    if system {
        if d.games > 0 {
            rows.push(("sys-games".into(), row(tr(ui, 1450, "Apply to All Games"), String::new(),
                armed_detail(&st.armed, "sys-games", tr(ui, 191, "Press again to confirm"),
                    tr_arg(ui, 1449, "{0} games use their own settings", &d.games.to_string()))), true));
        }
        rows.push(("sys-reset".into(), row(tr(ui, 1451, "Reset System Settings"), String::new(),
            armed_detail(&st.armed, "sys-reset", tr(ui, 598, "Press again to reset"),
                tr(ui, 536, "Changes apply the next time the game starts"))), true));
    } else {
        rows.push(("reset".into(), row(tr(ui, 535, "Reset Game Settings"), String::new(),
            armed_detail(&st.armed, "reset", tr(ui, 598, "Press again to reset"),
                tr(ui, 536, "Changes apply the next time the game starts"))), true));
    }
    rows.sort_by_key(|r| GAME_SETTINGS_ORDER.iter().position(|k| *k == r.0).unwrap_or(GAME_SETTINGS_ORDER.len()));
}

/* The page's order; the sections start at "aspect", SPEED_ROWS, "core" and
 * "pak" or "controls". */
const GAME_SETTINGS_ORDER: [&str; 16] = ["aspect", "scaling", "filter", "bezel", "resolution", "frameskip", "accuracy", "core",
    "video", "autosave", "pak", "controls", "sys-open", "sys-games", "sys-reset", "reset"];
const SPEED_ROWS: [&str; 3] = ["resolution", "frameskip", "accuracy"];

/* PICTURE (J2ME also keeps its phone Resolution here), SPEED (only
 * where the core has such options), EMULATOR, CONTROLS. */
fn game_settings_sections(ui: &HomeWindow, rows: Vec<(String, GenRow, bool)>, j2me: bool) {
    let at = |pred: &dyn Fn(&str) -> bool| rows.iter().position(|r| pred(&r.0)).unwrap_or(0) as i32;
    /* Phone Resolution is a picture choice; the 3D render resolution is a
     * performance choice (its detail says it can slow the game down). */
    let speed = if j2me {
        at(&|k| k == "frameskip" || k == "accuracy")
    } else {
        at(&|k| SPEED_ROWS.contains(&k))
    };
    let core = at(&|k| k == "core");
    let controls = at(&|k| k == "pak" || k == "controls" || k == "reset" || k == "sys-reset");
    let mut sections: Vec<(i32, String)> = Vec::new();
    if speed > 0 {
        sections.push((speed, tr(ui, 1486, "SPEED")));
    }
    if core > 0 {
        sections.push((core, tr(ui, 1487, "EMULATOR")));
    }
    if controls > 0 {
        sections.push((controls, tr(ui, 1488, "CONTROLS")));
    }
    let mut next = sections.into_iter();
    let (a, b, c) = (next.next().unwrap_or_default(), next.next().unwrap_or_default(), next.next().unwrap_or_default());
    apply_rows_sections3(ui, rows, tr(ui, 1481, "PICTURE"), a, b, c, &[]);
}

/* Controls: the D-pad is every system's. */
const DPAD: [&str; 4] = ["menu_up", "menu_down", "menu_left", "menu_right"];

/* The name on the system's pad of the game control `target`; the D-pad
 * as arrows (row values stay short: "Default (D-Pad Up)" did not fit). */
fn pad_label(ui: &HomeWindow, d: &Details, target: &str) -> String {
    if target == "none" {
        return tr(ui, 173, "None");
    }
    if let Some(i) = DPAD.iter().position(|c| *c == target) {
        return ["↑", "↓", "←", "→"][i].to_owned();
    }
    match d.pad.iter().find(|(c, _)| c == target).map(|(_, l)| l.as_str()) {
        Some(l) if l.starts_with('#') => tr(ui, l[1..].parse().unwrap_or(0), ""),
        Some(l) if !l.is_empty() => l.to_owned(),
        _ => crate::control_label(ui, target),
    }
}

/* What a control does untouched: itself, when the system's pad has it. */
fn pad_default(ui: &HomeWindow, d: &Details, control: &str) -> String {
    if DPAD.contains(&control) || d.pad.iter().any(|(c, _)| c == control) {
        pad_label(ui, d, control)
    } else {
        tr(ui, 173, "None")
    }
}

fn remap_get<'a>(list: &'a [(String, String)], control: &str) -> &'a str {
    list.iter().find(|(c, _)| c == control).map(|(_, t)| t.as_str()).unwrap_or("")
}

/* The value of a control's row: its own target, else the system's, else
 * itself. */
fn remap_value(ui: &HomeWindow, d: &Details, control: &str) -> String {
    let own = remap_get(&d.remap, control);
    if !own.is_empty() {
        return pad_label(ui, d, own);
    }
    let sys = remap_get(&d.system_remap, control);
    inherited_label(ui, sys, pad_label(ui, d, sys), pad_default(ui, d, control))
}

/* The Controls page: each control of the console and the button of the
 * system's pad it presses. */
fn controls_rows(ui: &HomeWindow, st: &State, d: &Details, rows: &mut Vec<(String, GenRow, bool)>) {
    for control in HOTKEY_CONTROLS {
        rows.push((format!("ctl:{control}"), nav(crate::control_label(ui, control), remap_value(ui, d, control)), true));
    }
    rows.push(("ctl-reset".into(), row(tr(ui, 1458, "Reset Controls"), String::new(),
        armed_detail(&st.armed, "ctl-reset", tr(ui, 598, "Press again to reset"),
            tr(ui, 536, "Changes apply the next time the game starts"))), !d.remap.is_empty()));
}

fn open_remap_choice(ui: &HomeWindow, control: &str) {
    let d = scope_details(ui);
    let sys = remap_get(&d.system_remap, control);
    let mut options = vec![(String::new(), inherited_label(ui, sys, pad_label(ui, &d, sys), pad_default(ui, &d, control)))];
    for (c, _) in &d.pad {
        options.push((c.clone(), pad_label(ui, &d, c)));
    }
    for c in DPAD {
        options.push((c.to_owned(), crate::control_label(ui, c)));
    }
    options.push(("none".into(), tr(ui, 173, "None")));
    open_settings_choice(ui, &format!("game-remap:{control}"), &crate::control_label(ui, control), options,
        remap_get(&d.remap, control));
}

/* Into or out of the Controls sub-page. */
fn show_controls(ui: &HomeWindow, on: bool) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.controls = on;
        st.armed.clear();
    });
    ui.set_gen_index(0);
    ui.set_gen_scroll(0);
    render(ui);
    if !on {
        focus(ui, "controls");
        render(ui);
    }
}

/* ---------------------------------------------------------------- */
/* Pages                                                            */
/* ---------------------------------------------------------------- */

pub(crate) fn armed_detail(armed: &str, key: &str, prompt: String, normal: String) -> String {
    if armed == key { prompt } else { normal }
}

/* Rows of the page on screen: (key, row, actionable). */
fn build_rows(ui: &HomeWindow, st: &State, view: i32) -> Vec<(String, GenRow, bool)> {
    let mut rows: Vec<(String, GenRow, bool)> = Vec::new();
    let d = &st.details;
    match view {
        51 | SYSTEM_VIEW if st.controls => {
            controls_rows(ui, st, if view == SYSTEM_VIEW || st.sys_scope { &st.sys } else { d }, &mut rows)
        }
        51 if st.search => search_rows(ui, st, d, &mut rows),
        51 if st.sys_scope => settings_rows(ui, st, &st.sys, true, &mut rows),
        51 => settings_rows(ui, st, d, false, &mut rows),
        SYSTEM_VIEW => settings_rows(ui, st, &st.sys, true, &mut rows),
        SYSTEMS_VIEW => {
            if st.systems.is_empty() {
                let mut r = row(tr(ui, 398, "No games yet"), String::new(), String::new());
                r.enabled = false;
                rows.push(("info".into(), r, false));
            }
            for (id, name, core) in &st.systems {
                rows.push((format!("sys:{id}"), nav(name.clone(), core_label(ui, d, core)), true));
            }
        }
        52 => {
            /* YOUR SYSTEMS (at least one game in the library) first, then
             * the other supported systems (bios_split). */
            let mine = crate::library::system_ids();
            let (own, other): (Vec<&BiosSystem>, Vec<&BiosSystem>) = st.bios.iter().partition(|s| mine.contains(&s.id));
            if own.is_empty() {
                let mut r = row(tr(ui, 398, "No games yet"), String::new(), String::new());
                r.enabled = false;
                rows.push(("info".into(), r, false));
            }
            for s in own.into_iter().chain(other) {
                let mut r = nav(s.name.clone(), bios_state_label(ui, &s.state));
                /* Only a system that cannot start says how far it is. */
                if s.state == "missing" || s.state == "invalid" {
                    r.detail = tr(ui, 582, "{0} of {1} present")
                        .replace("{0}", &s.present.to_string())
                        .replace("{1}", &s.total.to_string())
                        .into();
                }
                rows.push((format!("sys:{}", s.id), r, true));
            }
        }
        53 => {
            for f in st.bios_files.iter().filter(|f| f.system == st.bios_system) {
                let mut detail = f.desc.clone();
                if !f.required {
                    detail = format!("{} • {}", tr(ui, 579, "Optional"), detail);
                }
                rows.push(("info".into(), row(f.path.clone(), bios_state_label(ui, &f.state), detail), false));
            }
        }
        54 => {
            if st.ra_user.is_empty() {
                rows.push(("ra-signin".into(), row(tr(ui, 587, "Sign In"), tr(ui, 566, "Not signed in"),
                    tr(ui, 591, "Your password is used once and never stored")), !st.busy));
            } else {
                rows.push(("info".into(), row(tr(ui, 588, "Signed in"), st.ra_user.clone(), String::new()), false));
                rows.push(("ra-enabled".into(), toggle(tr(ui, 112, "Enabled"), st.ra_enabled, String::new()), true));
                rows.push(("ra-hardcore".into(), toggle(tr(ui, 585, "Hardcore Mode"), st.ra_hardcore,
                    tr(ui, 586, "No save states or fast-forward; achievements count double")), true));
                let mut offline = toggle(tr(ui, 1445, "Offline Achievements"), st.ra_offline && !st.ra_hardcore,
                    if st.ra_hardcore { tr(ui, 1447, "Casual only: off in Hardcore Mode") }
                    else { tr(ui, 1446, "Sent when you are back online") });
                offline.enabled = !st.ra_hardcore;
                rows.push(("ra-offline".into(), offline, !st.ra_hardcore));
                rows.push(("ra-signout".into(), row(tr(ui, 567, "Sign Out"), String::new(),
                    armed_detail(&st.armed, "ra-signout", tr(ui, 191, "Press again to confirm"), String::new())), true));
            }
        }
        63 => {
            let get = |k: &str| st.update.iter().find(|(key, _)| key == k).map(|(_, v)| v.clone()).unwrap_or_default();
            rows.push(("info".into(), row(tr(ui, 485, "Version"), get("label"), String::new()), false));

            if get("provider") != "available" {
                rows.push(("info".into(), row(tr(ui, 655, "Updates are not available in this build"), String::new(), String::new()), false));
            } else {
                let available = get("available") == "1";
                let channel = get("channel");
                let mut channel_row = nav(tr(ui, 985, "Update Channel"), channel_name(ui, &channel));
                if channel != "stable" {
                    channel_row.detail = tr(ui, 989, "RC and Nightly get new versions first and may have bugs").into();
                }
                rows.push(("update-channel".into(), channel_row, !st.busy));
                rows.push(("update-auto".into(), toggle(tr(ui, 992, "Check Automatically"), get("auto") == "1",
                    tr(ui, 993, "Once a day, when connected to Wi-Fi")), true));
                let check_value = if st.busy { tr(ui, 488, "Checking…") }
                    else if available { tr_arg(ui, 652, "nuubOS {0} available", &shown_version(&get("version"))) }
                    else if !st.update_result.is_empty() { st.update_result.clone() }
                    else { String::new() };
                rows.push(("update-check".into(), row(tr(ui, 487, "Check for Updates"), check_value, String::new()), !st.busy));
                if st.update_job == "download" {
                    rows.push(("update-busy".into(), progress_row(tr(ui, 660, "Downloading update"), st.update_progress), false));
                } else if available && get("downloaded") != "1" {
                    rows.push(("update-download".into(), row(tr(ui, 653, "Download"), String::new(), String::new()), !st.busy));
                }
                if st.update_job == "install" {
                    rows.push(("update-busy".into(), progress_row(tr(ui, 984, "Installing update"), st.update_progress), false));
                } else if available && get("downloaded") == "1" {
                    let detail = if get("battery") == "low" { tr(ui, 1012, "Charge the battery above 30% to install") }
                        else if get("battery") == "absent" { tr(ui, 1353, "No battery: keep the power cable connected until the update is complete") }
                        else { tr(ui, 657, "Your games, saves and settings are kept") };
                    rows.push(("update-install".into(), row(tr(ui, 654, "Install and Restart"), String::new(),
                        armed_detail(&st.armed, "update-install", tr(ui, 191, "Press again to confirm"), detail)), !st.busy));
                }
                /* What's New: the release notes, on their own full screen. */
                if available && !release_notes(&get("notes")).is_empty() {
                    rows.push(("update-notes".into(), nav(tr(ui, 1005, "What's New"), String::new()), true));
                }
            }
        }
        55 => {
            let mut hint = row(tr(ui, 773, "Hold Hotkey and press a button"), String::new(), String::new());
            hint.enabled = false;
            rows.push(("info".into(), hint, false));
            for (action, idx, fallback) in HOTKEYS {
                let control = emu_get(st, &format!("hotkey_{action}"));
                rows.push((format!("hk:{action}"), nav(tr(ui, idx, fallback),
                    if control == "off" { tr(ui, 54, "Off") } else { crate::control_label(ui, &control) }), true));
            }
        }
        56 => {
            let on = emu_get(st, "overlay") == "1";
            rows.push(("ov-on".into(), toggle(tr(ui, 782, "Show Overlay"), on, String::new()), true));
            let items = emu_get(st, "overlay_items");
            for (field, idx, fallback) in OVERLAY_FIELDS {
                let label = if idx == 0 { fallback.to_owned() } else { tr(ui, idx, fallback) };
                let shown = items.split(',').any(|f| f == field);
                let mut r = toggle(label, shown, String::new());
                r.enabled = on;
                rows.push((format!("ov:{field}"), r, on));
            }
        }
        _ => {}
    }
    rows
}

/* ---------------------------------------------------------------- */
/* Game Details page (50)                                           */
/* ---------------------------------------------------------------- */

fn detail_action(icon: i32, label: String, primary: bool) -> DetailAction {
    DetailAction { icon, label: label.into(), primary, on: false, enabled: true, armed: false, busy: false }
}

fn detail_chip(icon: i32, text: String, warn: bool) -> DetailChip {
    DetailChip { icon, text: text.into(), warn }
}

/* The page's actions in order: (key, button, line under the actions). */
fn details_actions(ui: &HomeWindow, st: &State) -> Vec<(String, DetailAction, String)> {
    let d = &st.details;
    let mut out = Vec::new();
    if d.available {
        out.push(("play".into(), detail_action(0, tr(ui, 413, "Play"), true), String::new()));
        /* Games with save states (not ports): a fresh start and the Start
         * Game page with every save (user decision 2026-12-17). */
        if !d.cores.is_empty() {
            out.push(("fresh".into(), detail_action(37, tr(ui, 764, "Start from the Beginning"), false), tr(ui, 764, "Start from the Beginning")));
            /* Native PICO-8 has no save states (EPIC-057). */
            if d.core != "pico8_native" {
                out.push(("saves".into(), detail_action(38, tr(ui, 674, "Save States"), false), tr(ui, 674, "Save States")));
            }
        }
    }
    if !d.cores.is_empty() {
        let core = if d.core.is_empty() { String::new() } else { format!("{}: {}", tr(ui, 525, "Emulator"), core_label(ui, d, &d.core)) };
        out.push(("settings".into(), detail_action(3, tr(ui, 524, "Game Settings"), false), core));
    }
    let names: Vec<&str> = d.members.iter().filter(|m| m.member).map(|m| m.name.as_str()).collect();
    out.push(("collections".into(), detail_action(2, tr(ui, 537, "Collections"), false), names.join(", ")));
    let tags: Vec<String> = d.tags.iter().map(|t| crate::library::tag_label(ui, t)).collect();
    out.push(("tags".into(), detail_action(35, tr(ui, 1230, "Tags"), false),
        if tags.is_empty() { tr(ui, 1237, "Mark your progress, or a game that does not work") } else { tags.join(", ") }));
    if d.system == "ports" {
        /* A port's details come from PortMaster: no metadata source, no
         * search name. Music and Videos are the user's to open to it. */
        let mut media = detail_action(23, tr(ui, 1376, "Music & Videos Access"), false);
        media.on = d.media_access;
        out.push(("media".into(), media, if d.media_access {
            tr(ui, 1378, "On: this port can read your music and videos, not change them")
        } else {
            tr(ui, 1377, "Off: this port cannot see your music and videos")
        }));
    } else if d.meta("match") == "review" {
        let mut accept = detail_action(6, tr(ui, 562, "Accept Match"), false);
        accept.enabled = !st.busy;
        out.push(("accept".into(), accept, format!("{}: {}", tr(ui, 561, "Check this match"), d.meta("title"))));
        let mut reject = detail_action(7, tr(ui, 563, "Reject Match"), false);
        reject.enabled = !st.busy;
        out.push(("reject".into(), reject, String::new()));
    } else {
        let mut get = if d.meta("match").is_empty() {
            detail_action(4, tr(ui, 559, "Get Metadata"), false)
        } else {
            detail_action(5, tr(ui, 560, "Update Metadata"), false)
        };
        get.enabled = !st.busy && d.available;
        get.busy = st.busy;
        let caption = if st.busy {
            tr(ui, 571, "Getting metadata")
        } else if !d.meta("provider").is_empty() {
            tr_arg(ui, 802, "Source: {0}", source_name(d.meta("provider")))
        } else {
            String::new()
        };
        out.push(("metadata".into(), get, caption));
    }
    if d.system != "ports" {
        /* Search name, system and Cover Region on their own page (user
         * 2026-10-30: three buttons crowded the page). */
        let mut search = detail_action(17, tr(ui, 1473, "Advanced Search"), false);
        search.enabled = !st.busy && d.available;
        let searched = if d.meta("search").is_empty() { d.title.clone() } else { d.meta("search").to_owned() };
        out.push(("search".into(), search, tr_arg(ui, 801, "Searched as \"{0}\". Change it if the game is not found or the match is wrong.", &searched)));
    }
    /* The name in the game lists, the user's own (Discord TraceFractal
     * 2026-12-10); cleared, the file name or scraped title comes back. */
    out.push(("rename".into(), detail_action(21, tr(ui, 617, "Rename"), false), d.title.clone()));
    if d.available && d.bios_missing {
        out.push(("bios".into(), detail_action(8, tr(ui, 576, "BIOS Files"), false),
            tr(ui, 583, "BIOS missing for this system")));
    }
    if d.last > 0 {
        let mut reset = detail_action(9, tr(ui, 549, "Reset Play Statistics"), false);
        reset.armed = st.armed == "stats";
        out.push(("stats".into(), reset,
            armed_detail(&st.armed, "stats", tr(ui, 598, "Press again to reset"), String::new())));
    }
    /* An unavailable game can be deleted too: libraryd then removes only
     * its library entry, cover and metadata (user request 2026-10-20). */
    let mut delete = detail_action(10, tr(ui, 544, "Delete Game"), false);
    delete.armed = st.armed == "delete";
    out.push(("delete".into(), delete, armed_detail(&st.armed, "delete",
        tr(ui, 546, "Press again to delete permanently"),
        if d.available && d.folder {
            tr(ui, 1475, "Permanently deletes the game's folder and everything in it for every user. Saves are kept.")
        } else if d.available {
            tr(ui, 545, "Permanently deletes the game file for every user. Saves are kept.")
        } else {
            tr(ui, 1318, "Removes the game, its cover and details from the library for every user. Saves are kept.")
        })));
    out
}

/* Warnings first, then players, rating and play time. */
fn details_chips(ui: &HomeWindow, d: &Details, sync: &(String, String)) -> Vec<DetailChip> {
    let mut chips = Vec::new();
    if !d.available {
        chips.push(detail_chip(13, tr(ui, 205, "Unavailable"), true));
    }
    if d.meta("match") == "review" {
        chips.push(detail_chip(13, tr(ui, 561, "Check this match"), true));
    }
    for t in &d.tags {
        chips.push(detail_chip(if t == "broken" { 13 } else { 35 }, crate::library::tag_label(ui, t), t == "broken"));
    }
    if !d.meta("players").is_empty() {
        chips.push(detail_chip(11, d.meta("players").to_owned(), false));
    }
    if let Ok(rating) = d.meta("rating").parse::<u32>() {
        chips.push(detail_chip(1, tr_arg(ui, 789, "{0}%", &rating.min(100).to_string()), false));
    }
    let played = if d.last > 0 {
        format!("{}  •  {}", days_ago(ui, d.last), duration(ui, d.time))
    } else {
        tr(ui, 405, "Never played")
    };
    chips.push(detail_chip(12, played, false));
    if sync.0 == d.id {
        let (text, warn) = crate::syncui::game_text(ui, &sync.1);
        if !text.is_empty() {
            chips.push(detail_chip(5, text, warn));
        }
    }
    chips
}

/* Year, genre and developer (else publisher) on one line. */
fn details_meta(d: &Details) -> String {
    let mut parts: Vec<String> = Vec::new();
    let year: String = d.meta("release").chars().take(4).collect();
    if year.len() == 4 && year.chars().all(|c| c.is_ascii_digit()) {
        parts.push(year);
    }
    for key in ["genre", if d.meta("developer").is_empty() { "publisher" } else { "developer" }] {
        if !d.meta(key).is_empty() {
            parts.push(d.meta(key).to_owned());
        }
    }
    parts.join("  •  ")
}

/* Actions that go into Options (user 2026-12-17: the action bar had up
 * to eleven buttons, the last ones cut on the CubeXX already). */
const DETAILS_MORE: [&str; 6] = ["metadata", "search", "rename", "bios", "stats", "delete"];

/* The action bar: everything but DETAILS_MORE, which Options lists. */
fn details_bar(ui: &HomeWindow, st: &State) -> Vec<(String, DetailAction, String)> {
    let all = details_actions(ui, st);
    let more: Vec<String> = all.iter().filter(|a| DETAILS_MORE.contains(&a.0.as_str())).map(|a| a.1.label.to_string()).collect();
    let mut bar: Vec<_> = all.into_iter().filter(|a| !DETAILS_MORE.contains(&a.0.as_str())).collect();
    if !more.is_empty() {
        bar.push(("more".into(), detail_action(39, tr(ui, 1131, "Options"), false), more.join(", ")));
    }
    bar
}

/* Options: the actions of DETAILS_MORE that can run now. */
fn open_details_more(ui: &HomeWindow) {
    let options: Vec<(String, String)> = STATE.with(|st| {
        let st = st.borrow();
        details_actions(ui, &st)
            .into_iter()
            .filter(|a| DETAILS_MORE.contains(&a.0.as_str()) && a.1.enabled)
            .map(|a| (a.0, a.1.label.to_string()))
            .collect()
    });
    open_settings_choice(ui, "game-more", &tr(ui, 1131, "Options"), options, "");
}

fn render_details(ui: &HomeWindow) {
    let (items, chips, meta, path) = STATE.with(|st| {
        let st = st.borrow();
        (details_bar(ui, &st), details_chips(ui, &st.details, &st.sync), details_meta(&st.details), st.details.path.clone())
    });
    let count = items.len() as i32;
    let index = ui.get_gen_index().clamp(0, (count - 1).max(0));
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.keys = items.iter().map(|i| i.0.clone()).collect();
        st.actionable = items.iter().map(|i| i.1.enabled).collect();
    });
    /* The focused action explains itself; otherwise the game's file. */
    let (caption, armed, select) = items
        .get(index as usize)
        .map(|(_, a, c)| (if c.is_empty() { path.clone() } else { c.clone() }, a.armed, a.enabled))
        .unwrap_or_default();
    let actions: Vec<DetailAction> = items.into_iter().map(|i| i.1).collect();
    if let Some(m) = sync_model(ui.get_details_actions(), actions) {
        ui.set_details_actions(m);
    }
    if let Some(m) = sync_model(ui.get_details_chips(), chips) {
        ui.set_details_chips(m);
    }
    ui.set_details_meta(meta.into());
    /* A theme's texts game.year / game.genre / game.players. */
    let (year, genre, players) = STATE.with(|st| {
        let st = st.borrow();
        let d = &st.details;
        let y: String = d.meta("release").chars().take(4).collect();
        (if y.len() == 4 && y.chars().all(|c| c.is_ascii_digit()) { y } else { String::new() }, d.meta("genre").to_owned(), d.meta("players").to_owned())
    });
    ui.set_details_year(year.into());
    ui.set_details_genre(genre.into());
    ui.set_details_players(players.into());
    ui.set_details_caption(caption.into());
    ui.set_details_caption_armed(armed);
    ui.set_gen_index(index);
    ui.set_gen_select(select);
    ui.set_gen_select_label("".into());
}

/* Backdrop: a small, box-blurred copy of the cover,
 * stretched under the page; cheap to decode and to draw. */
fn blurred(src: &Image) -> Option<SharedPixelBuffer<Rgba8Pixel>> {
    let (mut buf, _) = crate::library::shape_cover(src, 72, 0.0)?;
    let (w, h) = (buf.width() as usize, buf.height() as usize);
    let px = buf.make_mut_slice();
    let mut tmp = px.to_vec();
    const R: usize = 3;
    for _ in 0..2 {
        for horizontal in [true, false] {
            let (outer, inner) = if horizontal { (h, w) } else { (w, h) };
            for o in 0..outer {
                let at = |i: usize| if horizontal { o * w + i } else { i * w + o };
                for i in 0..inner {
                    let (lo, hi) = (i.saturating_sub(R), (i + R).min(inner - 1));
                    let mut acc = [0u32; 4];
                    for j in lo..=hi {
                        let p = px[at(j)];
                        acc[0] += p.r as u32;
                        acc[1] += p.g as u32;
                        acc[2] += p.b as u32;
                        acc[3] += p.a as u32;
                    }
                    let n = (hi - lo + 1) as u32;
                    tmp[at(i)] = Rgba8Pixel {
                        r: (acc[0] / n) as u8, g: (acc[1] / n) as u8, b: (acc[2] / n) as u8, a: (acc[3] / n) as u8,
                    };
                }
            }
            px.copy_from_slice(&tmp);
        }
    }
    Some(buf)
}

/* Left/right: actions; up/down: the description. A theme's actions
 * one under the other swap them (theming.md "Game Details parts"). */
fn details_move(ui: &HomeWindow, action: &str) {
    let down = ui.get_theme_details_parts() && ui.get_theme_details_actions().dir == 1;
    let action = if down {
        match action {
            "menu_up" => "menu_left",
            "menu_down" => "menu_right",
            "menu_left" => "menu_up",
            "menu_right" => "menu_down",
            other => other,
        }
    } else {
        action
    };
    match action {
        "menu_left" | "menu_right" => {
            let count = STATE.with(|st| st.borrow().keys.len()) as i32;
            let index = ui.get_gen_index() + if action == "menu_left" { -1 } else { 1 };
            if count == 0 || !(0..count).contains(&index) {
                return;
            }
            ui.set_gen_index(index);
            STATE.with(|st| st.borrow_mut().armed.clear());
            render(ui);
        }
        _ => {
            let step = ui.get_details_desc_step() + if action == "menu_up" { -1 } else { 1 };
            ui.set_details_desc_step(step.clamp(0, ui.get_details_desc_steps()));
        }
    }
}

pub(crate) fn render(ui: &HomeWindow) {
    let view = ui.get_settings_view();
    /* Before Files: Backup Content (59) sits inside its range. */
    if view == crate::storageui::STORAGE_VIEW || view == crate::storageui::CONTENT_VIEW
        || view == crate::storageui::DATA_VIEW {
        crate::storageui::render(ui);
        return;
    }
    if (58..=62).contains(&view) || view == crate::filesui::RECOVERY_VIEW {
        crate::filesui::render(ui);
        return;
    }
    if view == 65 {
        crate::mediaui::render(ui);
        return;
    }
    if view == crate::webui::VIEW {
        crate::webui::render(ui);
        return;
    }
    if view == crate::findui::COLLECTIONS_VIEW {
        crate::findui::render(ui);
        return;
    }
    if view == 1 || (view == 0 && ui.get_settings_selected_index() == 1) {
        render_services(ui);
        return;
    }
    if is_gaming_page(view) || (view == 0 && matches!(ui.get_settings_selected_index(), 3 | 4)) {
        render_gaming(ui);
        return;
    }
    if view == 50 {
        render_details(ui);
        return;
    }
    if view == crate::syncui::VIEW {
        crate::syncui::render_page(ui);
        return;
    }
    if view == crate::tsui::VIEW {
        crate::tsui::render(ui);
        return;
    }
    if view == crate::ztui::VIEW {
        crate::ztui::render(ui);
        return;
    }
    if !(50..=56).contains(&view) && view != 63 && view != SYSTEMS_VIEW && view != SYSTEM_VIEW {
        return;
    }
    ui.set_settings_search_page(view == 51 && STATE.with(|st| st.borrow().search));
    let rows = STATE.with(|st| build_rows(ui, &st.borrow(), view));
    if (view == 51 || view == SYSTEM_VIEW) && rows.iter().any(|r| r.0 == "aspect") {
        let j2me = STATE.with(|st| {
            let st = st.borrow();
            let d = if view == SYSTEM_VIEW || st.sys_scope { &st.sys } else { &st.details };
            d.core.starts_with("freej2me_plus")
        });
        game_settings_sections(ui, rows, j2me);
        return;
    }
    let section = match view {
        50 => STATE.with(|st| st.borrow().details.system_name.clone()),
        51 | SYSTEM_VIEW if STATE.with(|st| st.borrow().controls) => tr(ui, 1456, "Controls"),
        51 if STATE.with(|st| st.borrow().search) => tr(ui, 1473, "Advanced Search"),
        51 if STATE.with(|st| st.borrow().sys_scope) =>
            STATE.with(|st| tr_arg(ui, 1452, "{0} Settings", &st.borrow().sys.system_name)),
        51 => tr(ui, 524, "Game Settings"),
        SYSTEMS_VIEW => tr(ui, 1454, "System Settings"),
        SYSTEM_VIEW => STATE.with(|st| st.borrow().sys.system_name.clone()),
        52 => {
            /* First row of OTHER SYSTEMS; none when all are the user's. */
            let mine = crate::library::system_ids();
            let split = rows.iter().position(|r| r.0.starts_with("sys:") && !mine.contains(&r.0[4..].to_owned()))
                .unwrap_or(0) as i32;
            apply_rows_split(ui, rows, tr(ui, 760, "YOUR SYSTEMS"), split, tr(ui, 761, "OTHER SYSTEMS"));
            return;
        }
        53 => STATE.with(|st| {
            let st = st.borrow();
            st.bios.iter().find(|s| s.id == st.bios_system).map(|s| s.name.clone()).unwrap_or_default()
        }),
        54 => tr(ui, 584, "RetroAchievements"),
        55 => tr(ui, 772, "Game Hotkeys"),
        56 => tr(ui, 774, "Performance Overlay"),
        63 => tr(ui, 732, "STORAGE & SOFTWARE"),
        _ => tr(ui, 727, "SERVICES"),
    };
    apply_rows(ui, rows, section);
}

/* Show rows on the generic page: (key, row, actionable). */
pub(crate) fn apply_rows(ui: &HomeWindow, rows: Vec<(String, GenRow, bool)>, section: String) {
    apply_rows_split(ui, rows, section, 0, String::new());
}

/* The same with a second section from row `split` (0 = none). */
pub(crate) fn apply_rows_split(ui: &HomeWindow, rows: Vec<(String, GenRow, bool)>, section: String, split: i32,
    split_label: String) {
    apply_rows_sections(ui, rows, section, (split, split_label), (0, String::new()), &[]);
}

/* The same with up to three sections: the second from row `split.0`, the
 * third from `split2.0` (0 = none); `scopes` = the USER/DEVICE chip of each
 * section when they differ (empty = the page's own). */
pub(crate) fn apply_rows_sections(ui: &HomeWindow, rows: Vec<(String, GenRow, bool)>, section: String,
    first: (i32, String), second: (i32, String), scopes: &[String]) {
    apply_rows_sections3(ui, rows, section, first, second, (0, String::new()), scopes);
}

/* Up to four sections: the top one and three inline headers (Syncthing:
 * DEVICES, WHAT TO SYNC, AVAILABLE FOLDERS). */
pub(crate) fn apply_rows_sections3(ui: &HomeWindow, rows: Vec<(String, GenRow, bool)>, section: String,
    (split, split_label): (i32, String), (split2, split2_label): (i32, String),
    (split3, split3_label): (i32, String), scopes: &[String]) {
    let count = rows.len() as i32;
    let index = ui.get_gen_index().clamp(0, (count - 1).max(0));
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.keys = rows.iter().map(|r| r.0.clone()).collect();
        st.actionable = rows.iter().map(|r| r.2).collect();
    });
    let select = rows.get(index as usize).map(|r| r.2).unwrap_or(false);
    /* The row waiting for its confirming press shows the armed style. */
    let armed = armed();
    let rows: Vec<GenRow> = rows
        .into_iter()
        .map(|(key, mut row, _)| {
            row.armed = !armed.is_empty() && key == armed;
            row
        })
        .collect();
    if let Some(m) = sync_model(ui.get_gen_rows(), rows) {
        ui.set_gen_rows(m);
    }
    ui.set_gen_index(index);
    ui.set_gen_select(select);
    ui.set_gen_select_label("".into());
    ui.set_gen_split(split);
    ui.set_gen_split_label(split_label.into());
    ui.set_gen_split2(split2);
    ui.set_gen_split2_label(split2_label.into());
    ui.set_gen_split3(split3);
    ui.set_gen_split3_label(split3_label.into());
    let scopes: Vec<slint::SharedString> = scopes.iter().map(|s| s.into()).collect();
    if let Some(m) = sync_model(ui.get_gen_scopes(), scopes) {
        ui.set_gen_scopes(m);
    }
    ui.set_gen_scroll(if split > 0 {
        sectioned_scroll(ui, index, count, ui.get_gen_scroll(), (split, split2, split3))
    } else {
        guarded_scroll_offset(index, count, ui.get_settings_list_visible_rows(), ui.get_gen_scroll())
    });
    ui.set_gen_section(section.into());
}

pub(crate) fn show(ui: &HomeWindow, view: i32) {
    STATE.with(|st| st.borrow_mut().armed.clear());
    ui.set_gen_index(0);
    ui.set_gen_scroll(0);
    ui.set_gen_notice("".into());
    navigate_settings_view(ui, view);
    render(ui);
}

/* Focus the row with this key (back on the row that opened a page). */
pub(crate) fn focus(ui: &HomeWindow, key: &str) {
    if let Some(i) = STATE.with(|st| st.borrow().keys.iter().position(|k| k == key)) {
        ui.set_gen_index(i as i32);
    }
}

pub(crate) fn focused_key(ui: &HomeWindow) -> String {
    let i = ui.get_gen_index().max(0) as usize;
    STATE.with(|st| st.borrow().keys.get(i).cloned().unwrap_or_default())
}

/* ---------------------------------------------------------------- */
/* Game Details shell                                               */
/* ---------------------------------------------------------------- */

/* Fetch everything the Details page aggregates, off the UI thread. */
/* open: the page appears only once everything is ready (user request
 * 2026-10-10: it built itself piece by piece). */
fn load_details(ui: &HomeWindow, id: String) {
    load_details_then(ui, id, false);
}

/* Are the game's saves in sync? One more chip once syncd has answered. */
fn ask_details_sync(ui: &HomeWindow, id: String) {
    STATE.with(|st| st.borrow_mut().sync = Default::default());
    if !crate::syncui::on() {
        return;
    }
    let weak = ui.as_weak();
    thread::spawn(move || {
        let state = crate::syncui::game_state(&id);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| st.borrow_mut().sync = (id.clone(), state));
            if ui.get_details_active() && STATE.with(|st| st.borrow().details.id == id) {
                render(&ui);
            }
        });
    });
}

fn load_details_then(ui: &HomeWindow, id: String, open: bool) {
    let weak = ui.as_weak();
    /* The hero cover is decoded at its on-screen height (physical px). */
    let scale = ui.window().scale_factor();
    let target = ((ui.window().size().height as f32 * 0.62) as u32).max(64).div_ceil(32) * 32;
    let radius = crate::themes::cover_radius(scale, target, 0.04);
    thread::spawn(move || {
        let mut d = Details::default();
        parse_details(&library(&format!("DETAILS\t{id}"), true), &mut d);
        if d.id.is_empty() {
            return;
        }
        /* The content path lets emud find a RetroArch shader preset saved for
         * this game or its folder (Video Filter "Custom"). */
        parse_game_settings(&emulation(&format!("GAME_SETTINGS\t{}\t{}\t{}", d.id, d.system, d.file), true), &mut d);
        if d.system == "ports" {
            d.media_access = crate::library::ports_command(&format!("MEDIA_ACCESS\t{}", port_script(&d)))
                .is_ok_and(|r| r.trim() == "OK 1");
        }
        if d.system != "ports" {
            let ss = run_tool("/usr/bin/nuubos-scraper", &["provider", "status"], None);
            d.source = kv(&ss, "provider").to_owned();
            d.source_region = kv(&ss, "region").to_owned();
            d.search_systems = kv(&ss, "systems").split(',').filter(|s| !s.is_empty()).map(str::to_owned).collect();
            d.all_systems = library("SYSTEMS", true).lines().filter_map(|l| l.strip_prefix("system="))
                .filter_map(|l| l.split_once('\t')).map(|(i, n)| (i.to_owned(), n.to_owned())).collect();
            /* Consoles nuubOS does not emulate, for recompiled games and
             * ports (nuubos-scraper search_only=id:name,...). */
            d.all_systems.extend(kv(&ss, "search_only").split(',').filter_map(|e| e.split_once(':'))
                .map(|(i, n)| (i.to_owned(), n.to_owned())));
        }
        let bios = run_tool("/usr/bin/nuubos-biosctl", &["status", &d.system], None);
        d.bios_missing = parse_bios(&bios).0.iter().any(|s| s.state == "missing" || s.state == "invalid");
        let load = |p: &str| if p.is_empty() { None } else { Image::load_from_path(std::path::Path::new(p)).ok() };
        let cover_src = load(&d.cover);
        let cover = cover_src.as_ref().and_then(|i| crate::library::shape_cover(i, target, radius)).map(|c| c.0);
        let backdrop = cover_src.as_ref().and_then(blurred);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            if (!open && !ACTIVE.load(Ordering::SeqCst)) || STATE.with(|st| st.borrow().details.id != d.id) {
                return;
            }
            if open {
                /* A newer request (another game, or the user moved on to a
                 * game or Settings meanwhile) wins. */
                if ui.get_settings_open() || crate::library::GAME_RUNNING.load(Ordering::SeqCst) {
                    return;
                }
                /* Back from the Start Game page: only if still on it. */
                if ui.get_start_sheet_open() && START.with(|s| s.borrow().0.id != d.id) {
                    return;
                }
                ACTIVE.store(true, Ordering::SeqCst);
                ui.set_details_active(true);
                ui.set_details_meta("".into());
                ui.set_details_desc_step(0);
            }
            let title = if d.meta("title").is_empty() { d.title.clone() } else { d.meta("title").to_owned() };
            ui.set_details_title(title.into());
            ui.set_details_subtitle(d.system_name.clone().into());
            ui.set_details_description(d.meta("description").replace("\\n", "\n").into());
            if let Some(c) = cover {
                ui.set_details_cover(Image::from_rgba8_premultiplied(c));
                ui.set_details_has_cover(true);
            }
            ui.set_details_has_backdrop(backdrop.is_some());
            ui.set_details_backdrop(backdrop.map(Image::from_rgba8_premultiplied).unwrap_or_default());
            if open && d.system != "ports" {
                ask_details_sync(&ui, d.id.clone());
            }
            STATE.with(|st| st.borrow_mut().details = d);
            if open {
                if ui.get_start_sheet_open() {
                    close_start_sheet(&ui);
                }
                show(&ui, 50);
                ui.set_settings_open(true);
                write_ui_context("settings");
            }
            render(&ui);
        });
    });
}

/* Home: the system tile's settings, without going through Settings. */
pub fn open_system_from_home(ui: &HomeWindow, id: &str, name: &str) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.sys = Details { system: id.to_owned(), system_name: name.to_owned(), ..Default::default() };
        st.controls = false;
        st.sys_from_home = true;
    });
    /* The input goes to this page as to Game Details. */
    ACTIVE.store(true, Ordering::SeqCst);
    ui.set_settings_selected_index(3);
    show(ui, SYSTEM_VIEW);
    ui.set_settings_open(true);
    write_ui_context("settings");
    load_system(ui, id.to_owned(), name.to_owned());
}

/* Home: the Details action on a game card. */
pub fn open_details(ui: &HomeWindow, id: &str, title: &str, cover: Option<Image>) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.details = Details { id: id.to_owned(), title: title.to_owned(), available: true, ..Default::default() };
        st.search = false;
        st.busy = false;
    });
    /* The Home card's cover stands in until the hero is decoded. */
    ui.set_details_has_cover(cover.is_some());
    ui.set_details_cover(cover.unwrap_or_default());
    ui.set_details_has_backdrop(false);
    ui.set_details_backdrop(Image::default());
    load_details_then(ui, id.to_owned(), true);
}

/* ---------------------------------------------------------------- */
/* Start Game sheet (Confirm held on a game card)                   */
/* ---------------------------------------------------------------- */

/* A save state as emud lists it: slot (-1 = automatic), mtime, local
 * HH:MM, RetroArch's picture (empty path = none). */
#[derive(Clone)]
struct SaveState {
    slot: i32,
    /* Written by another emulator: its name, and the save as LAUNCH and
     * DELETE_STATE want it ("3", "-1:mgba"). */
    emulator: String,
    key: String,
    mtime: i64,
    hhmm: String,
    thumb: String,
}

/* The game whose Start Game page is open. */
#[derive(Clone, Default)]
struct StartGame {
    id: String,
    title: String,
    system: String,
    /* Opened from Game Details: Back goes there again. */
    from_details: bool,
}

thread_local! {
    /* The game and its save states, newest first. */
    static START: RefCell<(StartGame, Vec<SaveState>)> = RefCell::new((StartGame::default(), Vec::new()));
    /* Their pictures, decoded once per listing (index as START's). */
    static START_THUMBS: RefCell<Vec<Option<Image>>> = RefCell::new(Vec::new());
    /* The game while emud lists its states (images stay on this thread). */
    static START_PENDING: RefCell<Option<(StartGame, Option<Image>)>> = RefCell::new(None);
    /* The save North armed for deleting: a second North deletes it, any
     * other key disarms it. -1 = none. */
    static START_ARMED: std::cell::Cell<i32> = const { std::cell::Cell::new(-1) };
}

/* emud's STATES reply: hardcore, and the states newest first. */
fn parse_states(reply: &str) -> (bool, Vec<SaveState>) {
    let hardcore = reply.lines().any(|l| l == "hardcore=1");
    let mut states: Vec<SaveState> = reply
        .lines()
        .filter_map(|l| l.strip_prefix("state="))
        .filter_map(|v| {
            let f: Vec<&str> = v.split('\t').collect();
            let key = f.get(5).filter(|k| !k.is_empty()).unwrap_or(f.first()?).to_string();
            Some(SaveState {
                slot: f.first()?.parse().ok()?,
                emulator: f.get(4).unwrap_or(&"").to_string(),
                key,
                mtime: f.get(1)?.parse().ok()?,
                hhmm: f.get(2).unwrap_or(&"").to_string(),
                thumb: f.get(3).unwrap_or(&"").to_string(),
            })
        })
        .collect();
    states.sort_by(|a, b| b.mtime.cmp(&a.mtime));
    /* The first one is Continue: what a plain start takes, the newest of the
     * emulator in use (another emulator's only when there is no other). */
    if let Some(own) = states.iter().position(|s| s.emulator.is_empty()) {
        let first = states.remove(own);
        states.insert(0, first);
    }
    (hardcore, states)
}

fn set_start_states(states: Vec<SaveState>) {
    let thumbs = states
        .iter()
        .map(|st| (!st.thumb.is_empty()).then(|| Image::load_from_path(std::path::Path::new(&st.thumb)).ok()).flatten())
        .collect();
    START_THUMBS.with(|t| *t.borrow_mut() = thumbs);
    START.with(|s| s.borrow_mut().1 = states);
}

fn show_start_sheet_items(ui: &HomeWindow) {
    let armed = START_ARMED.with(|a| a.get());
    let items: Vec<crate::StartSheetItem> = START.with(|s| {
        START_THUMBS.with(|t| {
            let t = t.borrow();
            let newest = s.borrow().1.iter().map(|st| st.mtime).max();
            s.borrow()
                .1
                .iter()
                .enumerate()
                .map(|(i, st)| {
                    let thumb = t.get(i).cloned().flatten();
                    let mut label = if st.slot < 0 { tr(ui, 765, "Automatic Save") } else { tr_arg(ui, 423, "Slot {0}", &st.slot.to_string()) };
                    /* Saved with another emulator: it opens with that one. */
                    if !st.emulator.is_empty() {
                        label = format!("{label} • {}", st.emulator);
                    }
                    crate::StartSheetItem {
                        label: label.into(),
                        detail: if armed == i as i32 {
                            tr(ui, 290, "Press again to delete")
                        } else {
                            tr_arg(ui, 766, "Saved {0}", &saved_when(ui, st.mtime, &st.hhmm))
                        }
                        .into(),
                        tile: if st.slot < 0 { String::new() } else { st.slot.to_string() }.into(),
                        short: if armed == i as i32 { tr(ui, 290, "Press again to delete") } else { saved_when(ui, st.mtime, &st.hhmm) }.into(),
                        latest: Some(st.mtime) == newest,
                        deleting: armed == i as i32,
                        has_thumb: thumb.is_some(),
                        thumb: thumb.unwrap_or_default(),
                    }
                })
                .collect()
        })
    });
    ui.set_start_sheet_items(ModelRc::from(Rc::new(VecModel::from(items))));
}

/* Opens once emud has listed the states, so the page comes up complete. */
pub fn open_start_sheet(ui: &HomeWindow, card: &crate::HomeCard) {
    let game = StartGame { id: card.key.to_string(), title: card.title.to_string(), system: card.system_name.to_string(), from_details: false };
    open_start_page(ui, game, card.has_cover.then(|| card.cover.clone()));
}

fn open_start_page(ui: &HomeWindow, game: StartGame, cover: Option<Image>) {
    let weak = ui.as_weak();
    let id = game.id.clone();
    START_PENDING.with(|c| *c.borrow_mut() = Some((game, cover)));
    thread::spawn(move || {
        let (hardcore, states) = parse_states(&emulation(&format!("STATES\t{id}"), true));
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let Some((game, cover)) = START_PENDING.with(|c| c.borrow_mut().take()).filter(|c| c.0.id == id) else { return };
            if crate::library::GAME_RUNNING.load(Ordering::SeqCst) {
                return;
            }
            /* From Game Details: it closes in the same frame the page opens
             * (no Home in between); from Home, Settings opened meanwhile wins. */
            if game.from_details {
                if !ACTIVE.load(Ordering::SeqCst) {
                    return;
                }
                leave_details(&ui);
            } else if ui.get_settings_open() {
                return;
            }
            START_ARMED.with(|a| a.set(-1));
            ui.set_start_sheet_title(game.title.clone().into());
            ui.set_start_sheet_system(game.system.clone().into());
            ask_start_sync(&ui, &game);
            START.with(|s| s.borrow_mut().0 = game);
            set_start_states(states);
            ui.set_start_sheet_has_cover(cover.is_some());
            ui.set_start_sheet_cover(cover.unwrap_or_default());
            show_start_sheet_items(&ui);
            ui.set_start_sheet_hardcore(hardcore);
            /* The latest save first (or Start from the Beginning alone). */
            ui.set_start_sheet_index(0);
            ui.set_start_sheet_scroll(0);
            ui.set_start_sheet_open(true);
            write_ui_context("start-game");
        });
    });
}

/* Are the game's saves in sync? Said next to the system's name. */
fn ask_start_sync(ui: &HomeWindow, game: &StartGame) {
    if !crate::syncui::on() {
        return;
    }
    let (weak, id, system) = (ui.as_weak(), game.id.clone(), game.system.clone());
    thread::spawn(move || {
        let state = crate::syncui::game_state(&id);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let (text, _) = crate::syncui::game_text(&ui, &state);
            if !text.is_empty() && ui.get_start_sheet_open() && START.with(|s| s.borrow().0.id == id) {
                ui.set_start_sheet_system(format!("{system}  •  {text}").into());
            }
        });
    });
}

/* The page fades out with its content: the next opening replaces it. */
pub fn close_start_sheet(ui: &HomeWindow) {
    START_ARMED.with(|a| a.set(-1));
    ui.set_start_sheet_open(false);
    write_ui_context("home");
}

/* Keeps the selected card in view. */
fn start_sheet_select(ui: &HomeWindow, next: i32) {
    ui.set_start_sheet_index(next);
    let visible = ui.get_start_sheet_visible_rows().max(1);
    let count = START.with(|s| s.borrow().1.len()) as i32 + 1;
    let scroll = ui.get_start_sheet_scroll().min((count - visible).max(0));
    ui.set_start_sheet_scroll(if next < scroll { next } else if next >= scroll + visible { next - visible + 1 } else { scroll });
}

/* North on a save: the first press arms it, the second deletes it
 * (DELETE_STATE, Discord 2026-12-14), then the list is read again. */
fn start_sheet_delete(ui: &HomeWindow) {
    let index = ui.get_start_sheet_index();
    let (id, slot) = START.with(|s| {
        let s = s.borrow();
        (s.0.id.clone(), s.1.get(index.max(0) as usize).map(|st| st.key.clone()))
    });
    let Some(slot) = slot else { return };
    play_ui_sound("menu_confirm");
    if START_ARMED.with(|a| a.get()) != index {
        START_ARMED.with(|a| a.set(index));
        show_start_sheet_items(ui);
        return;
    }
    START_ARMED.with(|a| a.set(-1));
    let weak = ui.as_weak();
    thread::spawn(move || {
        let reply = emulation(&format!("DELETE_STATE\t{slot}\t{id}"), false);
        if !reply.starts_with("OK") {
            eprintln!("home: delete state {slot} of {id} failed={}", reply.trim());
        }
        let (_, states) = parse_states(&emulation(&format!("STATES\t{id}"), true));
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            if !ui.get_start_sheet_open() || START.with(|s| s.borrow().0.id != id) {
                return;
            }
            let count = states.len() as i32;
            set_start_states(states);
            show_start_sheet_items(&ui);
            /* The next card moves into its place (the last save: the one
             * before it; none left: Start from the Beginning). */
            start_sheet_select(&ui, if index < count { index } else { (count - 1).max(0).min(count) });
        });
    });
}

/* Home input while the page is open: Left/Right (Up/Down too) move along
 * the cards, Confirm starts, North deletes a save, Back closes. */
pub fn start_sheet_action(ui: &HomeWindow, action: &str) {
    let count = START.with(|s| s.borrow().1.len()) as i32 + 1;
    if action != "face_north" && START_ARMED.with(|a| a.replace(-1)) >= 0 {
        show_start_sheet_items(ui);
    }
    match action {
        "menu_left" | "menu_right" | "menu_up" | "menu_down" | "page_prev" | "page_next" => {
            let back = matches!(action, "menu_left" | "menu_up" | "page_prev");
            let next = (ui.get_start_sheet_index() + if back { -1 } else { 1 }).clamp(0, count - 1);
            if next != ui.get_start_sheet_index() {
                play_ui_sound(if back { "menu_left" } else { "menu_right" });
                start_sheet_select(ui, next);
            }
        }
        "face_north" => {
            if !ui.get_start_sheet_hardcore() {
                start_sheet_delete(ui);
            }
        }
        "menu_back" => {
            play_ui_sound(action);
            let game = START.with(|s| s.borrow().0.clone());
            if game.from_details {
                /* The page stays until Game Details is ready (it closes
                 * the page in the same frame): no Home in between. */
                let cover = ui.get_start_sheet_has_cover().then(|| ui.get_start_sheet_cover());
                open_details(ui, &game.id, &game.title, cover);
            } else {
                close_start_sheet(ui);
            }
        }
        "menu_confirm" => {
            play_ui_sound(action);
            let index = ui.get_start_sheet_index();
            let (game, states) = START.with(|s| s.borrow().clone());
            let mode = match states.get(index.max(0) as usize) {
                Some(st) => format!("slot:{}", st.key),
                None => "new".to_owned(),
            };
            close_start_sheet(ui);
            crate::library::launch_with_mode(ui, &game.id, true, &mode);
        }
        _ => {}
    }
}

pub fn leave_details(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.sys_scope = false;
        st.controls = false;
    });
    ui.set_settings_system_scope(false);
    ACTIVE.store(false, Ordering::SeqCst);
    navigate_settings_view(ui, 0);
    ui.set_settings_selected_index(0);
    ui.set_settings_open(false);
    ui.set_details_active(false);
    ui.set_details_cover(Image::default());
    ui.set_details_backdrop(Image::default());
    ui.set_details_has_backdrop(false);
    ui.set_details_actions(ModelRc::default());
    ui.set_details_chips(ModelRc::default());
    ui.set_gen_rows(ModelRc::default());
    write_ui_context("home");
}

fn reload(ui: &HomeWindow) {
    let id = STATE.with(|st| st.borrow().details.id.clone());
    load_details(ui, id);
}

pub(crate) fn notice(ui: &HomeWindow, text: String) {
    ui.set_gen_notice(text.into());
}

fn details_command(ui: &HomeWindow, line: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = library(&line, false);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                reload(&ui);
            }
        });
    });
}

/* Scraping one game is a job; its Live Notification shows progress. */
fn scrape_game(ui: &HomeWindow, id: String, force: bool) {
    STATE.with(|st| st.borrow_mut().busy = true);
    render(ui);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut args = vec!["run", "scrape-game", id.as_str()];
        if force {
            args.push("force");
        }
        let out = run_tool("/usr/bin/nuubos-jobctl", &args, None);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            /* The texts are there now, the cover when the library has read
             * its files again (library_scan_state). */
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.busy = false;
                st.details_stale = true;
            });
            let text = scrape_outcome(&ui, out.trim());
            notice(&ui, text);
            reload(&ui);
        });
    });
}

fn scrape_outcome(ui: &HomeWindow, out: &str) -> String {
    if out == "scraped" || out == "review" || out.starts_with(|c: char| c.is_ascii_digit()) {
        return tr(ui, 572, "Metadata updated");
    }
    let reason = out.rsplit(' ').next().unwrap_or("");
    match reason {
        "not-found" => tr(ui, 573, "No metadata found for this game"),
        "quota" => tr(ui, 574, "Daily metadata limit reached, try again later"),
        "auth" => tr(ui, 575, "Check the account"),
        "busy" | "service" => tr(ui, 790, "The metadata service is busy, try again later"),
        "unavailable" => tr(ui, 570, "The metadata service is not available in this build"),
        "network" => tr(ui, 494, "Check the network connection"),
        "cancelled" => tr(ui, 596, "Cancelled"),
        "complete" | "matched" => tr(ui, 572, "Metadata updated"),
        _ => tr(ui, 93, "Failed"),
    }
}

fn open_collections(ui: &HomeWindow) {
    let d = STATE.with(|st| st.borrow().details.clone());
    let mut options: Vec<(String, String)> = d
        .members
        .iter()
        .map(|m| (m.id.clone(), format!("{}  •  {}", m.name, if m.member { tr(ui, 222, "On") } else { tr(ui, 54, "Off") })))
        .collect();
    options.push(("new".into(), tr(ui, 538, "New Collection")));
    open_settings_choice(ui, "game-collection", &tr(ui, 537, "Collections"), options, "");
}

/* Each tag On/Off; a status tag replaces the other one (libraryd). */
fn open_tags(ui: &HomeWindow) {
    let d = STATE.with(|st| st.borrow().details.clone());
    let options: Vec<(String, String)> = crate::library::TAGS
        .iter()
        .map(|t| {
            let on = d.tags.iter().any(|x| x == t);
            (t.to_string(), format!("{}  •  {}", crate::library::tag_label(ui, t), if on { tr(ui, 222, "On") } else { tr(ui, 54, "Off") }))
        })
        .collect();
    open_settings_choice(ui, "game-tag", &tr(ui, 1230, "Tags"), options, "");
}

fn open_core_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_core, core_label(ui, &d, &d.system_core), core_label(ui, &d, &d.core_default)))];
    options.extend(d.cores.iter().map(|c| (c.clone(), core_label(ui, &d, c))));
    /* Game and System Settings alike (Discord 2026-12-05: from System
     * Settings it closed without doing anything). */
    /* Not on a 32-bit console: the buildbot's cores for it stopped in 2020. */
    if cfg!(target_pointer_width = "64") && STATE.with(|st| { let st = st.borrow(); !st.cores_loading && st.core_job.is_empty() }) {
        options.push(("__more".to_owned(), tr(ui, 1253, "Get More Emulators")));
    }
    open_settings_choice(ui, "game-core", &tr(ui, 525, "Emulator"), options, &d.core_override);
}

fn open_aspect_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(),
        inherited_label(ui, &d.system_aspect, aspect_label(ui, &d.system_aspect), tr(ui, 529, "As the game")))];
    for v in ["core", "4:3", "16:9", "full", "square"] {
        options.push((v.to_owned(), aspect_label(ui, v)));
    }
    open_settings_choice(ui, "game-aspect", &tr(ui, 526, "Aspect Ratio"), options, &d.aspect);
}

fn open_scaling_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(),
        inherited_label(ui, &d.system_scaling, scaling_label(ui, &d.system_scaling), tr(ui, 54, "Off")))];
    for v in ["smart", "integer", "overscale", "off"] {
        options.push((v.to_owned(), scaling_label(ui, v)));
    }
    open_settings_choice(ui, "game-scaling", &tr(ui, 531, "Scaling"), options, &d.scaling);
}

fn accuracy_label(ui: &HomeWindow, v: &str) -> String {
    if v == "accurate" { tr(ui, 1316, "Accurate") } else { tr(ui, 1315, "Fast") }
}

fn pak_label(ui: &HomeWindow, v: &str) -> String {
    if v == "memory" { tr(ui, 1341, "Controller Pak") } else { tr(ui, 1340, "Rumble Pak") }
}

/* Phone resolutions FreeJ2ME-Plus accepts (same values as
 * freej2me_resolution in emud.c); common ones first. */
const J2ME_RESOLUTIONS: &[&str] = &[
    "240x320", "360x640", "480x800", "480x854",
    "320x240", "640x360", "800x480", "854x480",
    "240x400", "400x240", "240x432", "240x480",
    "320x320", "360x360", "352x416", "480x320",
    "360x480", "480x360", "480x640", "640x480",
    "345x800", "800x345", "208x320", "180x320",
    "320x180", "240x240", "240x260", "220x220",
    "208x208", "176x220", "220x176", "176x208",
    "208x173", "132x176", "128x160", "160x128",
    "128x128", "130x130", "120x160", "101x80",
    "101x64", "96x65",
];

fn resolution_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "auto" => tr(ui, 52, "Auto"),
        "2x" => tr(ui, 1380, "2x"),
        "1x" => tr(ui, 1379, "1x"),
        "custom" => tr(ui, 315, "Custom"),
        "" => String::new(),
        _ if v.contains('x') => v.replace('x', "×"),
        _ => tr(ui, 1379, "1x"),
    }
}

fn open_resolution_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_resolution,
        resolution_label(ui, &d.system_resolution), resolution_label(ui, &d.resolution_default)))];
    if d.core.starts_with("freej2me_plus") {
        options.push(("auto".to_owned(), resolution_label(ui, "auto")));
        for v in J2ME_RESOLUTIONS {
            options.push(((*v).to_owned(), resolution_label(ui, v)));
        }
    } else {
        for v in ["1x", "2x"] {
            options.push((v.to_owned(), resolution_label(ui, v)));
        }
    }
    open_settings_choice(ui, "game-resolution", &tr(ui, 454, "Resolution"), options, &d.resolution);
}

fn frameskip_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "auto" => tr(ui, 52, "Auto"),
        "max" => tr(ui, 1465, "Auto (up to 3)"),
        "custom" => tr(ui, 315, "Custom"),
        _ => tr(ui, 54, "Off"),
    }
}

fn open_frameskip_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_frameskip,
        frameskip_label(ui, &d.system_frameskip), frameskip_label(ui, &d.frameskip_default)))];
    for v in ["off", "auto", "max"] {
        options.push((v.to_owned(), frameskip_label(ui, v)));
    }
    open_settings_choice(ui, "game-frameskip", &tr(ui, 1464, "Frameskip"), options, &d.frameskip);
}

fn autosave_label(ui: &HomeWindow, v: &str) -> String {
    if v == "off" { tr(ui, 54, "Off") } else { tr(ui, 222, "On") }
}

fn open_autosave_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let options = vec![
        (String::new(), inherited_label(ui, &d.system_autosave, autosave_label(ui, &d.system_autosave), autosave_label(ui, "on"))),
        if d.system_autosave == "off" { ("on".to_owned(), autosave_label(ui, "on")) }
        else { ("off".to_owned(), autosave_label(ui, "off")) },
    ];
    open_settings_choice(ui, "game-autosave", &tr(ui, 765, "Automatic Save"), options, &d.autosave);
}

fn video_label(ui: &HomeWindow, v: &str) -> String {
    if v == "gl" { tr(ui, 1584, "OpenGL") } else { tr(ui, 1583, "Vulkan") }
}

/* Auto (inherited), Vulkan or OpenGL: offered only where the core can use
 * Vulkan (emud video_supported). */
fn open_video_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_video,
        video_label(ui, &d.system_video), video_label(ui, &d.video_default)))];
    for v in ["vulkan", "gl"] {
        options.push((v.to_owned(), video_label(ui, v)));
    }
    open_settings_choice(ui, "game-video", &tr(ui, 1581, "Video Driver"), options, &d.video);
}

/* Nintendo 64: Rumble Pak (the default, stored empty) or Controller Pak. */
fn open_pak_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    /* Under a system set to Controller Pak a game can still choose Rumble. */
    let options = if d.system_pak.is_empty() {
        vec![(String::new(), pak_label(ui, "")), ("memory".to_owned(), pak_label(ui, "memory"))]
    } else {
        vec![(String::new(), tr_arg(ui, 1448, "System ({0})", &pak_label(ui, &d.system_pak))),
             ("rumble".to_owned(), pak_label(ui, "")), ("memory".to_owned(), pak_label(ui, "memory"))]
    };
    open_settings_choice(ui, "game-pak", &tr(ui, 1339, "Controller Accessory"), options, &d.pak);
}

fn open_accuracy_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_accuracy,
        accuracy_label(ui, &d.system_accuracy), accuracy_label(ui, &d.accuracy_default)))];
    for v in ["fast", "accurate"] {
        options.push((v.to_owned(), accuracy_label(ui, v)));
    }
    open_settings_choice(ui, "game-accuracy", &tr(ui, 1314, "Emulation Accuracy"), options, &d.accuracy);
}

fn open_bezel_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_bezel,
        bezel_label(ui, &d.system_bezel), bezel_label(ui, &d.bezel_default)))];
    for v in ["on", "off"] {
        options.push((v.to_owned(), bezel_label(ui, v)));
    }
    options.extend(d.user_bezels.iter().map(|p| (format!("user:{p}"), p.replace('/', "  •  "))));
    open_settings_choice(ui, "game-bezel", &tr(ui, 775, "Bezels"), options, &d.bezel);
}

fn open_filter_choice(ui: &HomeWindow) {
    let d = scope_details(ui);
    let mut options = vec![(String::new(), inherited_label(ui, &d.system_filter,
        filter_label(ui, &d.system_filter), filter_label(ui, &d.filter_default)))];
    for v in ["sharp", "grid", "smooth", "pixel"] {
        options.push((v.to_owned(), filter_label(ui, v)));
    }
    /* With its folder: packs have presets of the same name. */
    options.extend(d.user_filters.iter().map(|p| (format!("user:{p}"), p.replace('/', "  •  "))));
    open_settings_choice(ui, "game-filter", &tr(ui, 527, "Video Filter"), options, &d.filter);
}

fn game_set(ui: &HomeWindow, key: &str, value: String) {
    if system_scope(ui) {
        let system = STATE.with(|st| st.borrow().sys.system.clone());
        system_command(ui, format!("SYSTEM_SET\t{system}\t{key}\t{value}"));
        return;
    }
    let (id, system) = STATE.with(|st| {
        let st = st.borrow();
        (st.details.id.clone(), st.details.system.clone())
    });
    let line = format!("GAME_SET\t{id}\t{system}\t{key}\t{value}");
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = emulation(&line, false);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                reload(&ui);
            }
        });
    });
}

/* System Settings: the system's values (and its games with their own). */
fn load_system(ui: &HomeWindow, system: String, name: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut d = Details { system: system.clone(), system_name: name, ..Default::default() };
        parse_game_settings(&emulation(&format!("SYSTEM_SETTINGS\t{system}"), true), &mut d);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| st.borrow_mut().sys = d);
            render(&ui);
        });
    });
}

fn system_command(ui: &HomeWindow, line: String) {
    let (system, name) = STATE.with(|st| { let st = st.borrow(); (st.sys.system.clone(), st.sys.system_name.clone()) });
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = emulation(&line, false);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                load_system(&ui, system, name);
            }
        });
    });
}

/* Settings → Gaming → System Settings: the systems with games and the
 * emulator each one uses. */
pub fn open_systems(ui: &HomeWindow) {
    set_back(ui, GAMING_VIEW);
    STATE.with(|st| st.borrow_mut().systems.clear());
    show(ui, SYSTEMS_VIEW);
    let names = crate::library::system_names();
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut list = Vec::new();
        for (id, name) in names {
            let mut d = Details::default();
            parse_game_settings(&emulation(&format!("SYSTEM_SETTINGS\t{id}"), true), &mut d);
            /* Ports and applications have no emulator to set. */
            if !d.cores.is_empty() {
                list.push((id, name, d.core));
            }
        }
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| st.borrow_mut().systems = list);
            render(&ui);
            let target = STATE.with(|st| std::mem::take(&mut st.borrow_mut().systems_focus));
            if !target.is_empty() {
                focus(&ui, &target);
                render(&ui);
            }
        });
    });
}

/* Confirm on a Game/System Settings row; false when the key is not one. */
fn settings_confirm(ui: &HomeWindow, key: &str) -> bool {
    match key {
        "core" => open_core_choice(ui),
        "aspect" => open_aspect_choice(ui),
        "scaling" => open_scaling_choice(ui),
        "filter" => open_filter_choice(ui),
        "bezel" => open_bezel_choice(ui),
        "accuracy" => open_accuracy_choice(ui),
        "pak" => open_pak_choice(ui),
        "resolution" => open_resolution_choice(ui),
        "frameskip" => open_frameskip_choice(ui),
        "video" => open_video_choice(ui),
        "autosave" => open_autosave_choice(ui),
        "controls" => show_controls(ui, true),
        k if k.starts_with("ctl:") => open_remap_choice(ui, &k[4..]),
        "ctl-reset" => {
            if arm_or(ui, "ctl-reset") {
                game_set(ui, "remap", String::new());
            }
        }
        "sys-games" => {
            if arm_or(ui, "sys-games") {
                let system = STATE.with(|st| st.borrow().sys.system.clone());
                system_command(ui, format!("SYSTEM_RESET_GAMES\t{system}"));
            } else {
                render(ui);
            }
        }
        "sys-reset" => {
            if arm_or(ui, "sys-reset") {
                let system = STATE.with(|st| st.borrow().sys.system.clone());
                system_command(ui, format!("SYSTEM_RESET\t{system}"));
            } else {
                render(ui);
            }
        }
        _ => return false,
    }
    true
}

/* A choice made in a dropdown opened by this module. */
pub fn apply_choice(ui: &HomeWindow, context: &str, value: String) {
    match context {
        "game-core" if value == "__more" => open_core_offer(ui),
        "game-core" => game_set(ui, "core", value),
        "game-core-get" => install_core(ui, value),
        "game-aspect" => game_set(ui, "aspect", value),
        "game-scaling" => game_set(ui, "scaling", value),
        "game-filter" => game_set(ui, "filter", value),
        "game-bezel" => game_set(ui, "bezel", value),
        "game-accuracy" => game_set(ui, "accuracy", value),
        "game-pak" => game_set(ui, "pak", value),
        "game-resolution" => game_set(ui, "resolution", value),
        "game-frameskip" => game_set(ui, "frameskip", value),
        "game-video" => game_set(ui, "video", value),
        "game-autosave" => game_set(ui, "autosave", value),
        c if c.starts_with("game-remap:") => game_set(ui, &format!("remap_{}", &c[11..]), value),
        "emu-slots" => {
            let current: i32 = STATE.with(|st| emu_get(&st.borrow(), "slots")).parse().unwrap_or(0);
            let next: i32 = value.parse().unwrap_or(0);
            /* A lower limit doesn't delete any save, but it drops slots
             * above it out of the Quick Menu's slot list until the limit
             * is raised again, so this warns first (user request
             * 2026-11-11). Slots are numbered from 0 as in the Quick Menu
             * ("Slot 0"), so the ones dropped are next..current-1. */
            if next > 0 && next < current {
                STATE.with(|st| st.borrow_mut().dialog_pending = format!("slots:{value}"));
                ui.set_settings_dialog_title(tr(ui, 1498, "Fewer Save State Slots?").into());
                let body = if next == current - 1 {
                    tr(ui, 1501, "The save state in slot {0} stays on the SD card, but won't be reachable from the slot list until you raise this limit again.")
                } else {
                    tr(ui, 1499, "Save states in slots {0} through {1} stay on the SD card, but won't be reachable from the slot list until you raise this limit again.")
                };
                ui.set_settings_dialog_body(
                    body.replace("{0}", &next.to_string())
                        .replace("{1}", &(current - 1).to_string())
                        .into(),
                );
                ui.set_settings_dialog_confirm(tr(ui, 1500, "Reduce").into());
                ui.set_settings_dialog_index(0);
                ui.set_settings_dialog_open(true);
            } else {
                emu_set(ui, "slots", value);
            }
        }
        "emu-position" => emu_set(ui, "position", value),
        "emu-save-sort" => emu_set(ui, "save_sort", value),
        "emu-state-sort" => emu_set(ui, "state_sort", value),
        "game-fill" => start_bulk(ui, value),
        "game-view" => {
            let on = value == "1";
            crate::library::LIST_VIEW.store(on, std::sync::atomic::Ordering::Relaxed);
            crate::library::set_list_view(ui, on);
            render_gaming(ui);
            thread::spawn(move || { let _ = library(&format!("GAME_VIEW\t{}", if on { 1 } else { 0 }), false); });
        }
        "update-channel" => {
            STATE.with(|st| st.borrow_mut().update_result.clear());
            tool_then(ui, "/usr/bin/nuubos-updatectl", vec!["channel".into(), value], None, |ui, _| refresh_update(ui));
        }
        "game-source" => tool_then(ui, "/usr/bin/nuubos-scraper", vec!["provider".into(), "set".into(), value],
            None, |ui, _| refresh_gaming(ui)),
        "game-region" => tool_then(ui, "/usr/bin/nuubos-scraper", vec!["region".into(), "set".into(), value],
            None, |ui, _| refresh_gaming(ui)),
        "game-search-match" => {
            let id = STATE.with(|st| st.borrow().details.id.clone());
            store_search_name(ui, id, value);
        }
        /* Store the game's choice, then look it up again (as Search Name). */
        "game-search-system" | "game-search-region" => {
            let id = STATE.with(|st| st.borrow().details.id.clone());
            let verb = if context == "game-search-system" { "search-system" } else { "search-region" };
            tool_then(ui, "/usr/bin/nuubos-scraper", vec![verb.into(), id, value], None, |ui, out| {
                if out.starts_with("OK") {
                    let id = STATE.with(|st| st.borrow().details.id.clone());
                    scrape_game(ui, id, true);
                } else {
                    play_ui_sound("error");
                }
            });
        }
        c if c.starts_with("emu-hotkey:") => emu_set(ui, &format!("hotkey_{}", &c[11..]), value),
        /* Options: a reset or a delete asks first (Cancel first). */
        "game-more" if value == "stats" || value == "delete" => {
            let title = STATE.with(|st| st.borrow().details.title.clone());
            let (heading, yes) = if value == "stats" {
                (tr(ui, 549, "Reset Play Statistics"), tr(ui, 549, "Reset Play Statistics"))
            } else {
                (tr_arg(ui, 620, "Delete \"{0}\"?", &title), tr(ui, 544, "Delete Game"))
            };
            open_settings_choice(ui, &format!("game-more-confirm:{value}"), &heading,
                vec![("cancel".into(), tr(ui, 619, "Cancel")), (value.clone(), yes)], "cancel");
        }
        "game-more" => details_confirm(ui, &value),
        c if c.starts_with("game-more-confirm:") => {
            if value != "cancel" {
                /* Confirmed in the dialog: the action's own second press. */
                STATE.with(|st| st.borrow_mut().armed = value.clone());
                details_confirm(ui, &value);
            }
        }
        "game-tag" => {
            let (id, on) = STATE.with(|st| {
                let st = st.borrow();
                (st.details.id.clone(), st.details.tags.iter().any(|t| *t == value))
            });
            let verb = if on { "TAG_CLEAR" } else { "TAG_SET" };
            details_command(ui, format!("{verb}\t{id}\t{value}"));
        }
        "game-collection" => {
            if value == "new" {
                open_system_keyboard(ui, &tr(ui, 539, "Collection name"), KEYBOARD_COLLECTION, 50, "text", "");
                return;
            }
            let (id, member) = STATE.with(|st| {
                let st = st.borrow();
                (st.details.id.clone(), st.details.members.iter().any(|m| m.id == value && m.member))
            });
            let verb = if member { "COLLECTION_REMOVE" } else { "COLLECTION_ADD" };
            details_command(ui, format!("{verb}\t{value}\t{id}"));
        }
        _ => {}
    }
}

/* The armed (waiting for its confirming press) row key. */
pub(crate) fn armed() -> String {
    STATE.with(|st| st.borrow().armed.clone())
}

pub(crate) fn arm_or(ui: &HomeWindow, key: &str) -> bool {
    let armed = STATE.with(|st| st.borrow().armed == key);
    if armed {
        STATE.with(|st| st.borrow_mut().armed.clear());
        return true;
    }
    STATE.with(|st| st.borrow_mut().armed = key.to_owned());
    render(ui);
    false
}

/* The port's script name, as nuubos-portsd knows it. */
fn port_script(d: &Details) -> String {
    d.path.rsplit('/').next().unwrap_or_default().to_owned()
}

fn details_confirm(ui: &HomeWindow, key: &str) {
    let d = STATE.with(|st| st.borrow().details.clone());
    match key {
        "play" => {
            let id = d.id.clone();
            leave_details(ui);
            crate::library::launch_by_id(ui, &id, d.available);
        }
        "fresh" => {
            let id = d.id.clone();
            leave_details(ui);
            crate::library::launch_with_mode(ui, &id, d.available, "new");
        }
        "saves" => {
            let cover = ui.get_details_has_cover().then(|| ui.get_details_cover());
            let game = StartGame { id: d.id.clone(), title: d.title.clone(), system: d.system_name.clone(), from_details: true };
            open_start_page(ui, game, cover);
        }
        "collections" => open_collections(ui),
        "tags" => open_tags(ui),
        "more" => open_details_more(ui),
        "rename" => open_system_keyboard(ui, &tr(ui, 617, "Rename"), KEYBOARD_GAME_NAME, 50, "text", &d.title),
        "settings" => {
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.sys_scope = false;
                st.controls = false;
                st.search = false;
            });
            ui.set_settings_system_scope(false);
            show(ui, 51);
        }
        "bios" => {
            STATE.with(|st| st.borrow_mut().bios_system = d.system.clone());
            leave_details(ui);
            open_bios(ui);
        }
        "metadata" => scrape_game(ui, d.id.clone(), !d.meta("match").is_empty()),
        "media" => {
            let on = !d.media_access;
            let ok = crate::library::ports_command(&format!("MEDIA_ACCESS\t{}\t{}", port_script(&d), if on { 1 } else { 0 }))
                .is_ok_and(|r| r.trim() == "OK");
            if ok {
                STATE.with(|st| st.borrow_mut().details.media_access = on);
                play_ui_sound("select");
            } else {
                play_ui_sound("error");
            }
            render(ui);
        }
        "search" => {
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.search = true;
                st.controls = false;
                st.sys_scope = false;
            });
            ui.set_settings_system_scope(false);
            show(ui, 51);
        }
        "search-name" => {
            let current = if d.meta("search").is_empty() { d.title.clone() } else { d.meta("search").to_owned() };
            open_system_keyboard(ui, &tr(ui, 800, "Search Name"), KEYBOARD_SEARCH, 51, "text", &current);
        }
        "search-system" => {
            let mut options: Vec<(String, String)> = d.all_systems.iter()
                .filter(|(id, _)| *id != d.system && d.search_systems.contains(id))
                .map(|(id, name)| (id.clone(), name.clone())).collect();
            options.sort_by_key(|(_, name)| name.to_lowercase());
            options.insert(0, ("default".into(), tr_arg(ui, 1472, "Same as the game ({0})", &d.system_name)));
            let current = if d.meta("search_system").is_empty() { "default" } else { d.meta("search_system") };
            open_settings_choice(ui, "game-search-system", &tr(ui, 1469, "Search System"), options, current);
        }
        "search-region" => {
            let mut options = vec![("default".to_owned(), tr_arg(ui, 1471, "As in Settings ({0})", &region_label(ui, &d.source_region)))];
            options.extend(REGIONS.iter().map(|id| (id.to_string(), region_label(ui, id))));
            let current = if d.meta("search_region").is_empty() { "default" } else { d.meta("search_region") };
            open_settings_choice(ui, "game-search-region", &tr(ui, 1419, "Cover Region"), options, current);
        }
        "accept" | "reject" => {
            let verb = key.to_owned();
            let id = d.id.clone();
            STATE.with(|st| st.borrow_mut().busy = true);
            render(ui);
            let weak = ui.as_weak();
            thread::spawn(move || {
                let _ = run_tool("/usr/bin/nuubos-scraper", &[&verb, &id], None);
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        STATE.with(|st| st.borrow_mut().busy = false);
                        reload(&ui);
                    }
                });
            });
        }
        "stats" => {
            if arm_or(ui, "stats") {
                details_command(ui, format!("STATS_RESET\t{}", d.id));
            }
        }
        "delete" => {
            if !arm_or(ui, "delete") {
                return;
            }
            let id = d.id.clone();
            let weak = ui.as_weak();
            thread::spawn(move || {
                let ok = library(&format!("DELETE\t{id}\tCONFIRM"), false).starts_with("OK");
                let _ = slint::invoke_from_event_loop(move || {
                    let Some(ui) = weak.upgrade() else { return };
                    if ok {
                        leave_details(&ui);
                        crate::library::notice(&ui, tr(&ui, 547, "Game deleted"));
                    } else {
                        notice(&ui, tr(&ui, 548, "The game could not be deleted"));
                        render(&ui);
                    }
                });
            });
        }
        "sys-open" => {
            /* The game's system, inside the shell; Back returns here. */
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.sys_scope = true;
                st.armed.clear();
            });
            ui.set_settings_system_scope(true);
            ui.set_gen_index(0);
            ui.set_gen_scroll(0);
            load_system(ui, d.system.clone(), d.system_name.clone());
        }
        k if settings_confirm(ui, k) => {}
        "reset" => {
            if arm_or(ui, "reset") {
                let line = format!("GAME_RESET\t{}", d.id);
                let weak = ui.as_weak();
                thread::spawn(move || {
                    let _ = emulation(&line, false);
                    let _ = slint::invoke_from_event_loop(move || {
                        if let Some(ui) = weak.upgrade() {
                            reload(&ui);
                        }
                    });
                });
            }
        }
        _ => {}
    }
}

pub(crate) fn move_selection(ui: &HomeWindow, action: &str) {
    let count = STATE.with(|st| st.borrow().keys.len()) as i32;
    if count == 0 {
        return;
    }
    ui.set_gen_index(move_model_selection(ui.get_gen_index(), count, if action == "menu_up" { -1 } else { 1 }));
    STATE.with(|st| st.borrow_mut().armed.clear());
    render(ui);
}

/* Input while the Details shell is open (views 50, 51 and its keyboard
 * and dropdowns). */
pub fn handle_details_action(ui: &HomeWindow, action: &str, settings_active: &Arc<AtomicBool>) {
    if ui.get_settings_choice_open() || ui.get_settings_view() == 6 {
        handle_settings_action(ui, action, settings_active);
        return;
    }
    play_ui_sound(action);
    let page = ui.get_settings_view() == 50;
    match action {
        "menu_up" | "menu_down" | "menu_left" | "menu_right" if page => details_move(ui, action),
        "menu_up" | "menu_down" => move_selection(ui, action),
        "menu_back" => {
            if ui.get_settings_view() == 51 && STATE.with(|st| st.borrow().controls) {
                show_controls(ui, false);
            } else if ui.get_settings_view() == 51 && STATE.with(|st| st.borrow().search) {
                STATE.with(|st| st.borrow_mut().search = false);
                show(ui, 50);
                focus(ui, "search");
                render(ui);
            } else if ui.get_settings_view() == 51 && STATE.with(|st| st.borrow().sys_scope) {
                /* Back from the system to the game, its values reloaded. */
                STATE.with(|st| st.borrow_mut().sys_scope = false);
                ui.set_settings_system_scope(false);
                reload(ui);
                show(ui, 51);
                if let Some(i) = STATE.with(|st| st.borrow().keys.iter().position(|k| k == "sys-open")) {
                    ui.set_gen_index(i as i32);
                    render(ui);
                }
            } else if ui.get_settings_view() == 51 {
                show(ui, 50);
                /* Back on the action that opened Game Settings. */
                if let Some(i) = STATE.with(|st| st.borrow().keys.iter().position(|k| k == "settings")) {
                    ui.set_gen_index(i as i32);
                    render(ui);
                }
            } else {
                leave_details(ui);
            }
        }
        "menu_confirm" => {
            let i = ui.get_gen_index().max(0) as usize;
            if page && !STATE.with(|st| st.borrow().actionable.get(i).copied().unwrap_or(false)) {
                return;
            }
            let key = focused_key(ui);
            details_confirm(ui, &key);
        }
        _ => {}
    }
}

/* ---------------------------------------------------------------- */
/* Settings → Gaming, pages 52-54, 63, 66                           */
/* ---------------------------------------------------------------- */

/* Settings → Gaming: RetroAchievements (USER), then LIBRARY (DEVICE) with
 * the ScreenScraper account and bulk scraping on the page itself and BIOS
 * Files (user request 2026-10-08: no Game Metadata sub-page, no Hidden
 * Games). */
pub const GAMING_VIEW: i32 = 68;
pub const LIBRARY_VIEW: i32 = 78;

/* Metadata sources (nuubos-scraper providers), product names. */
const SOURCES: [&str; 3] = ["screenscraper", "thegamesdb", "libretro"];

fn source_name(id: &str) -> &'static str {
    match id {
        "thegamesdb" => "TheGamesDB",
        "libretro" => "libretro",
        _ => "ScreenScraper",
    }
}

fn source_detail(ui: &HomeWindow, id: &str) -> String {
    match id {
        "thegamesdb" => tr(ui, 794, "Covers and descriptions in English. A free private API key gives more requests."),
        "libretro" => tr(ui, 795, "Covers only. No account needed."),
        _ => tr(ui, 793, "Covers, descriptions and ratings in your language. A free ScreenScraper account gives more requests."),
    }
}

/* The system a game is searched as: its own, or the one the user chose
 * (GitHub #29). */
fn search_system_name(d: &Details) -> String {
    let id = d.meta("search_system");
    if id.is_empty() {
        return d.system_name.clone();
    }
    d.all_systems.iter().find(|(i, _)| i == id).map(|(_, n)| n.clone()).unwrap_or_else(|| id.to_owned())
}

/* Cover Regions (nuubos-scraper region ids). */
const REGIONS: [&str; 5] = ["auto", "us", "eu", "jp", "wor"];

fn region_label(ui: &HomeWindow, id: &str) -> String {
    match id {
        "us" => tr(ui, 1421, "USA"),
        "eu" => tr(ui, 1422, "Europe"),
        "jp" => tr(ui, 1423, "Japan"),
        "wor" => tr(ui, 1424, "World"),
        _ => tr(ui, 122, "Automatic"),
    }
}

fn position_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "top" => tr(ui, 1410, "Top"),
        "bottom" => tr(ui, 1412, "Bottom"),
        _ => tr(ui, 1411, "Center"),
    }
}

fn save_sort_label(ui: &HomeWindow, v: &str) -> String {
    match v {
        "core" => tr(ui, 1514, "By Core"),
        "folder" => tr(ui, 1561, "By Game Folder"),
        "flat" => tr(ui, 1560, "One Folder"),
        _ => tr(ui, 1513, "By System"),
    }
}

/* save_sort / state_sort choices (emud): system, core, the games' folder
 * under roms, or one folder (RetroArch's default). */
const SORT_MODES: [&str; 4] = ["system", "core", "folder", "flat"];

fn sort_current(v: &str) -> &'static str {
    SORT_MODES.iter().copied().find(|m| *m == v).unwrap_or("system")
}

fn gaming_rows(ui: &HomeWindow, st: &State) -> Vec<(String, GenRow, bool)> {
    let mut rows = Vec::new();
    let on = |k: &str| emu_get(st, k) == "1";
    rows.push(("ra".into(), nav(tr(ui, 584, "RetroAchievements"),
        if st.ra_user.is_empty() { tr(ui, 566, "Not signed in") } else { st.ra_user.clone() }), true));
    /* The user's emulation settings (nuubos-emud). */
    rows.push(("boot_screens".into(), toggle(tr(ui, 767, "Console Boot Screens"), on("boot_screens"),
        tr(ui, 768, "Shows the console's start-up logo when its BIOS is available")), true));
    rows.push(("slots".into(), nav(tr(ui, 769, "Save State Slots"), emu_get(st, "slots")), true));
    rows.push(("slot_rotation".into(), toggle(tr(ui, 770, "Rotate Save Slots"), on("slot_rotation"),
        tr(ui, 771, "Each save goes to the next slot, then starts again from slot 0")), true));
    /* How save files and save states are grouped. */
    rows.push(("save_sort".into(), GenRow { navigates: true, ..row(tr(ui, 1509, "Save File Folders"),
        save_sort_label(ui, &emu_get(st, "save_sort")),
        tr(ui, 1510, "Choose how save files are grouped. Existing saves are not moved.")) }, true));
    rows.push(("state_sort".into(), GenRow { navigates: true, ..row(tr(ui, 1511, "Save State Folders"),
        save_sort_label(ui, &emu_get(st, "state_sort")),
        tr(ui, 1512, "Choose how save states are grouped. Existing states are not moved.")) }, true));
    rows.push(("overlay".into(), nav(tr(ui, 774, "Performance Overlay"),
        if on("overlay") { tr(ui, 222, "On") } else { tr(ui, 54, "Off") }), true));
    /* Where a picture lower than the screen sits (GitHub #13). */
    rows.push(("position".into(), GenRow { navigates: true, ..row(tr(ui, 1408, "Picture Position"),
        position_label(ui, &emu_get(st, "position")), tr(ui, 1409, "Where the game sits when it does not fill the screen")) }, true));
    rows.push(("bezels".into(), toggle(tr(ui, 775, "Bezels"), on("bezels"),
        tr(ui, 776, "Frames the game when it does not fill the screen")), true));
    rows.push(("crt".into(), toggle(tr(ui, 777, "CRT Effect"), on("crt"),
        tr(ui, 778, "Scanlines for consoles played on TVs")), true));
    /* The Quick Menu's GAME → RetroArch row (hidden by default). */
    rows.push(("retroarch_menu".into(), toggle(tr(ui, 1391, "RetroArch in the Quick Menu"), on("retroarch_menu"),
        tr(ui, 1392, "Opens RetroArch's own menu during a game")), true));
    /* Quick Menu cards during a game: warnings and errors only (user decision 2026-12-13). */
    rows.push(("quiet_notifications".into(), toggle(tr(ui, 1519, "Only Important Notifications"), on("quiet_notifications"),
        tr(ui, 1520, "While you play, only warnings such as low battery are shown")), true));
    /* Sleep in a game opens the Quick Menu first (Discord TraceFractal 2026-12-14). */
    rows.push(("menu_on_sleep".into(), toggle(tr(ui, 1538, "Quick Menu on Sleep"), on("menu_on_sleep"),
        tr(ui, 1539, "Sleeping during a game opens the Quick Menu, so the game waits paused")), true));
    /* Continue Last Game at Start (user, 2026-12-27). */
    rows.push(("resume_at_start".into(), toggle(tr(ui, 1614, "Continue Last Game at Start"), on("resume_at_start"),
        tr(ui, 1615, "Reopens the game that was running at Power Off. Press any button at the start to stay on Home.")), true));
    /* Per system (GitHub #12): emulator and picture for all its games. */
    let mut systems = nav(tr(ui, 1454, "System Settings"), String::new());
    systems.detail = tr(ui, 1455, "Emulator and picture for all the games of a system").into();
    rows.push(("systems".into(), systems, true));
    /* LIBRARY (DEVICE): the library scan, the metadata source, its optional
     * account or key, then the two scraping runs. */
    let scanning = ui.get_library_scanning();
    rows.push(("scan".into(), row(tr(ui, 804, "Scan for New Games"),
        if scanning { tr(ui, 410, "Searching for games…") } else { String::new() },
        tr(ui, 805, "Finds games copied to the SD card since the last scan")), !scanning));
    /* Device-wide, owned by libraryd (user request 2026-10-20). */
    rows.push(("unavailable".into(), toggle(tr(ui, 1319, "Show Unavailable Games"),
        crate::library::SHOW_UNAVAILABLE.load(std::sync::atomic::Ordering::Relaxed),
        tr(ui, 1320, "Games whose file is missing or on an SD2 card that is not inserted")), true));
    rows.push(("wrap-rows".into(), toggle(tr(ui, 1467, "Wrap Around Rows"),
        crate::library::WRAP_ROWS.load(std::sync::atomic::Ordering::Relaxed),
        tr(ui, 1468, "On Home, going past the last item returns to the first")), true));
    /* Famicom, Super Famicom, hack folders...: their own sections, or in
     * their system (the default; open-items 4.15). */
    rows.push(("variants".into(), toggle(tr(ui, 1574, "Separate Regional and Hack Folders"),
        crate::library::SEPARATE_VARIANTS.load(std::sync::atomic::Ordering::Relaxed),
        tr(ui, 1575, "Folders such as Famicom or SNES Hacks get their own section")), true));
    let list = crate::library::LIST_VIEW.load(std::sync::atomic::Ordering::Relaxed);
    let mut view = nav(tr(ui, 1527, "Game View"), if list { tr(ui, 1529, "List") } else { tr(ui, 1528, "Covers") });
    view.detail = tr(ui, 1530, "How systems and collections show their games").into();
    rows.push(("game-view".into(), view, true));
    let mut source = nav(tr(ui, 792, "Metadata Source"), source_name(&st.ss_provider).to_owned());
    source.detail = source_detail(ui, &st.ss_provider).into();
    rows.push(("ss-source".into(), source, true));
    /* TheGamesDB has one cover a game. */
    if st.ss_provider != "thegamesdb" {
        let mut region = nav(tr(ui, 1419, "Cover Region"), region_label(ui, &st.ss_region));
        region.detail = tr(ui, 1420, "Box art from this region when there is one. Fill Missing Data changes the covers already downloaded.").into();
        rows.push(("ss-region".into(), region, true));
    }
    match st.ss_provider.as_str() {
        "screenscraper" => if st.ss_user.is_empty() {
            rows.push(("ss-signin".into(), row(tr(ui, 565, "ScreenScraper Account"), tr(ui, 566, "Not signed in"),
                tr(ui, 803, "Optional: more requests per day")), true));
        } else {
            rows.push(("ss-signout".into(), row(tr(ui, 565, "ScreenScraper Account"), st.ss_user.clone(),
                armed_detail(&st.armed, "ss-signout", tr(ui, 191, "Press again to confirm"), tr(ui, 567, "Sign Out"))), true));
        },
        "thegamesdb" => rows.push(("tgdb-key".into(), row(tr(ui, 796, "TheGamesDB API Key"),
            if st.ss_apikey.is_empty() { tr(ui, 797, "Not set") } else { format!("•••• {}", st.ss_apikey) },
            tr(ui, 803, "Optional: more requests per day")), true)),
        _ => {}
    }
    let busy = if st.ss_busy { tr(ui, 571, "Getting metadata") } else { String::new() };
    let mut bulk = row(tr(ui, 568, "Get Metadata for All Games"), busy.clone(),
        if st.ss_available {
            tr(ui, 569, "Uses the Internet only when you ask. Games without metadata keep their file name.")
        } else {
            tr(ui, 570, "The metadata service is not available")
        });
    bulk.enabled = st.ss_available;
    rows.push(("bulk".into(), bulk, st.ss_available && !st.ss_busy));
    let mut fill = row(tr(ui, 798, "Fill Missing Data"), String::new(),
        tr(ui, 799, "Adds only what is missing, such as covers or descriptions. What is already there is kept."));
    fill.enabled = st.ss_available;
    rows.push(("fill".into(), fill, st.ss_available && !st.ss_busy));
    /* Text in the user's language (ScreenScraper/TheGamesDB keep one per
     * language; libretro has no text). */
    if st.ss_provider != "libretro" {
        let mut lang = row(tr(ui, 868, "Metadata in Your Language"), String::new(),
            tr(ui, 869, "Gets descriptions and genres in your language; the languages already downloaded stay saved"));
        lang.enabled = st.ss_available;
        rows.push(("lang".into(), lang, st.ss_available && !st.ss_busy));
    }
    let mut reset = row(tr(ui, 1544, "Re-download All Metadata"), String::new(),
        armed_detail(&st.armed, "reset", tr(ui, 191, "Press again to confirm"),
            tr(ui, 1545, "Replaces every game's metadata using the current source and language. Games not found keep theirs.")));
    reset.enabled = st.ss_available;
    rows.push(("reset".into(), reset, st.ss_available && !st.ss_busy));
    let mut bios = nav(tr(ui, 576, "BIOS Files"), String::new());
    bios.detail = tr(ui, 581, "Copy BIOS files to the bios folder on the SD card. nuubOS never includes them.").into();
    rows.push(("bios".into(), bios, true));
    /* The libretro cheat collection (Quick Menu → Cheats uses it). */
    if st.cheats_job {
        rows.push(("cheats".into(), progress_row(tr(ui, 1242, "Downloading cheats"), st.cheats_progress), false));
    } else {
        let value = if st.cheats_present {
            tr_arg(ui, 1259, "Updated {0}", &days_ago(ui, st.cheats_updated))
        } else {
            tr(ui, 1258, "Not downloaded")
        };
        rows.push(("cheats".into(), row(tr(ui, 1257, "Cheat Collection"), value,
            tr(ui, 1260, "About 37 MB from libretro, with cheats for thousands of games")), true));
    }
    /* Syncthing (USER): its page, which has the devices and the guide. */
    let (value, detail) = crate::syncui::summary(ui);
    let mut sync = nav(tr(ui, 669, "Syncthing"), value);
    sync.detail = detail.into();
    rows.push(("sync".into(), sync, true));
    rows
}

/* A library scrape job (all | missing[:seconds] | lang | reset). */
fn start_bulk(ui: &HomeWindow, scope: String) {
    STATE.with(|st| st.borrow_mut().ss_busy = true);
    render_gaming(ui);
    tool_then(ui, "/usr/bin/nuubos-jobctl", vec!["run".into(), "scrape-bulk".into(), scope],
        None, |ui, out| {
            STATE.with(|st| st.borrow_mut().ss_busy = false);
            let text = scrape_outcome(ui, out.trim());
            notice(ui, text);
            render_gaming(ui);
        });
}

/* Both pages' rows in order, a section each (user request 2026-12-28: what
 * 1.1 added had piled up in EXTRAS). A row is on one page only; one that is
 * not here is said by the test below. */
const GAMING_PAGE: [&[&str]; 4] = [
    &["systems", "ra"],
    &["position", "bezels", "crt", "overlay"],
    &["slots", "slot_rotation", "save_sort", "state_sort", "sync"],
    &["resume_at_start", "boot_screens", "menu_on_sleep", "quiet_notifications", "retroarch_menu"],
];
const LIBRARY_PAGE: [&[&str]; 4] = [
    &["scan", "unavailable"],
    &["game-view", "variants", "wrap-rows"],
    &["ss-source", "ss-region", "ss-signin", "ss-signout", "tgdb-key", "bulk", "fill", "lang", "reset"],
    &["bios", "cheats"],
];

/* The rows of a page and where its second to fourth section start. */
fn ordered<T>(page: &[&[&str]; 4], mut all: Vec<(String, T, bool)>) -> (Vec<(String, T, bool)>, [i32; 3]) {
    let (mut rows, mut starts) = (Vec::new(), [0; 3]);
    for (s, keys) in page.iter().enumerate() {
        if s > 0 {
            starts[s - 1] = rows.len() as i32;
        }
        for k in *keys {
            if let Some(i) = all.iter().position(|r| r.0 == *k) {
                rows.push(all.remove(i));
            }
        }
    }
    (rows, starts)
}

#[cfg(test)]
mod page_tests {
    use super::*;
    #[test]
    fn every_row_has_its_place() {
        /* The keys gaming_rows() gives, from its source. */
        let src = include_str!("gameui.rs");
        let from = src.find("\nfn gaming_rows(").unwrap();
        let body = &src[from..from + src[from..].find("\n}\n").unwrap()];
        let keys: Vec<&str> = body.split("rows.push((\"").skip(1).map(|p| p.split('"').next().unwrap()).collect();
        assert!(keys.len() > 25);
        for k in &keys {
            let n = GAMING_PAGE.iter().chain(&LIBRARY_PAGE).filter(|s| s.contains(k)).count();
            assert_eq!(n, 1, "{k}");
        }
        for k in GAMING_PAGE.iter().chain(&LIBRARY_PAGE).flat_map(|s| s.iter()) {
            assert!(keys.contains(k), "{k} is no row");
        }
    }
    #[test]
    fn sections_start_where_their_rows_are() {
        let all = |keys: &[&str]| keys.iter().map(|k| ((*k).to_owned(), (), true)).collect::<Vec<_>>();
        let (rows, starts) = ordered(&LIBRARY_PAGE, all(&["cheats", "bios", "ss-source", "scan", "wrap-rows", "unavailable", "ra"]));
        assert_eq!(rows.iter().map(|r| r.0.as_str()).collect::<Vec<_>>(), ["scan", "unavailable", "wrap-rows", "ss-source", "bios", "cheats"]);
        assert_eq!(starts, [2, 3, 4]);
    }
}

fn is_gaming_page(view: i32) -> bool {
    view == GAMING_VIEW || view == LIBRARY_VIEW
}

fn library_page(ui: &HomeWindow) -> bool {
    let view = ui.get_settings_view();
    view == LIBRARY_VIEW || (view == 0 && ui.get_settings_selected_index() == 4)
}

/* The rows of the page shown and its sections: Gaming (the user's) or Library
 * (the device's). */
fn page_rows(ui: &HomeWindow, all: Vec<(String, GenRow, bool)>) -> Vec<(String, GenRow, bool)> {
    let library = library_page(ui);
    let (rows, starts) = ordered(if library { &LIBRARY_PAGE } else { &GAMING_PAGE }, all);
    ui.set_gaming_split(starts[0]);
    ui.set_gaming_split2(starts[1]);
    ui.set_gaming_split3(starts[2]);
    let labels = if library {
        [tr(ui, 704, "LIBRARY"), tr(ui, 1620, "HOME SCREEN"), tr(ui, 1484, "COVERS & INFO"), tr(ui, 1485, "FILES")]
    } else {
        [tr(ui, 703, "GAMING"), tr(ui, 1481, "PICTURE"), tr(ui, 1482, "SAVES"), tr(ui, 1619, "GAME SESSION")]
    };
    let [a, b, c, d] = labels;
    ui.set_gaming_label0(a.into());
    ui.set_gaming_label1(b.into());
    ui.set_gaming_label2(c.into());
    ui.set_gaming_label3(d.into());
    ui.set_gaming_scope(if library { tr(ui, 313, "DEVICE") } else { tr(ui, 312, "USER") }.into());
    rows
}

fn render_gaming(ui: &HomeWindow) {
    let (rows, select) = STATE.with(|st| {
        let mut st = st.borrow_mut();
        let rows = page_rows(ui, gaming_rows(ui, &st));
        st.gaming_keys = rows.iter().map(|r| r.0.clone()).collect();
        ui.set_gaming_scroll(crate::sectioned_scroll(ui, ui.get_gaming_index(), rows.len() as i32, ui.get_gaming_scroll(),
            (ui.get_gaming_split(), ui.get_gaming_split2(), ui.get_gaming_split3())));
        let select = rows.get(ui.get_gaming_index().max(0) as usize).map(|r| r.2).unwrap_or(false);
        let armed = st.armed.clone();
        let rows = rows.into_iter()
            .map(|(key, mut row, _)| {
                row.armed = !armed.is_empty() && key == armed;
                row
            })
            .collect::<Vec<GenRow>>();
        (rows, select)
    });
    if let Some(m) = sync_model(ui.get_gaming_rows(), rows) {
        ui.set_gaming_rows(m);
    }
    ui.set_gaming_select(select);
}

/* Entering or previewing Gaming: both accounts from their services. */
pub fn refresh_gaming(ui: &HomeWindow) {
    STATE.with(|st| st.borrow_mut().armed.clear());
    ui.set_gen_notice("".into());
    render_gaming(ui);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let user = active_user();
        let ra = if user.is_empty() { String::new() } else { run_tool("/usr/bin/nuubos-achievementsctl", &["status", &user], None) };
        let ss = run_tool("/usr/bin/nuubos-scraper", &["account", "status"], None);
        let emu = pairs(&emulation("SETTINGS", true));
        let cheats = run_tool("/usr/bin/nuubos-libretroctl", &["cheats", "status"], None);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.emu = emu;
                st.cheats_present = kv(&cheats, "cheats") == "1";
                st.cheats_updated = kv(&cheats, "updated").parse().unwrap_or(0);
                st.ra_user = kv(&ra, "user").to_owned();
                st.ra_enabled = kv(&ra, "enabled") == "1";
                st.ra_hardcore = kv(&ra, "hardcore") == "1";
                st.ra_offline = kv(&ra, "offline") != "0";
                st.ss_user = kv(&ss, "user").to_owned();
                st.ss_available = kv(&ss, "available") == "1";
                st.ss_provider = kv(&ss, "provider").to_owned();
                st.ss_region = kv(&ss, "region").to_owned();
                st.ss_apikey = kv(&ss, "apikey").to_owned();
            });
            render_gaming(&ui);
        });
    });
}

/* Input on Settings → Gaming (from handle_settings_action). */
pub fn handle_gaming(ui: &HomeWindow, action: &str) {
    match action {
        "menu_up" | "menu_down" => {
            let count = STATE.with(|st| st.borrow().gaming_keys.len()).max(1) as i32;
            ui.set_gaming_index(move_model_selection(ui.get_gaming_index(), count, if action == "menu_up" { -1 } else { 1 }));
            /* Moving off an armed row cancels the pending confirmation. */
            STATE.with(|st| st.borrow_mut().armed.clear());
            render_gaming(ui);
        }
        "menu_confirm" => {
            let key = STATE.with(|st| st.borrow().gaming_keys.get(ui.get_gaming_index().max(0) as usize).cloned())
                .unwrap_or_default();
            if key != "ss-signout" && key != "reset" {
                STATE.with(|st| st.borrow_mut().armed.clear());
            }
            match key.as_str() {
                "ra" => open_achievements(ui),
                "sync" => open_sync(ui),
                "bios" => open_bios(ui),
                "systems" => open_systems(ui),
                "cheats" if !STATE.with(|st| st.borrow().cheats_job) => update_cheats(ui),
                "boot_screens" | "slot_rotation" | "bezels" | "crt" | "retroarch_menu" | "quiet_notifications" | "menu_on_sleep" | "resume_at_start" => {
                    let on = STATE.with(|st| emu_get(&st.borrow(), &key) == "1");
                    emu_set(ui, &key, if on { "0" } else { "1" }.to_owned());
                }
                "slots" => {
                    let current = STATE.with(|st| emu_get(&st.borrow(), "slots"));
                    let options = ["3", "5", "10", "20", "50", "99"].iter().map(|n| (n.to_string(), n.to_string())).collect();
                    open_settings_choice(ui, "emu-slots", &tr(ui, 769, "Save State Slots"), options, &current);
                }
                "position" => {
                    let current = STATE.with(|st| emu_get(&st.borrow(), "position"));
                    let options = ["top", "center", "bottom"].iter().map(|v| (v.to_string(), position_label(ui, v))).collect();
                    open_settings_choice(ui, "emu-position", &tr(ui, 1408, "Picture Position"), options, &current);
                }
                "save_sort" => {
                    let current = sort_current(&STATE.with(|st| emu_get(&st.borrow(), "save_sort")));
                    let options = SORT_MODES.iter().map(|v| (v.to_string(), save_sort_label(ui, v))).collect();
                    open_settings_choice(ui, "emu-save-sort", &tr(ui, 1509, "Save File Folders"), options, current);
                }
                "state_sort" => {
                    let current = sort_current(&STATE.with(|st| emu_get(&st.borrow(), "state_sort")));
                    let options = SORT_MODES.iter().map(|v| (v.to_string(), save_sort_label(ui, v))).collect();
                    open_settings_choice(ui, "emu-state-sort", &tr(ui, 1511, "Save State Folders"), options, current);
                }
                "overlay" => {
                    set_back(ui, GAMING_VIEW);
                    show(ui, 56);
                }
                "ss-signin" => {
                    open_system_keyboard(ui, &tr(ui, 285, "Username"), KEYBOARD_SS_NAME, GAMING_VIEW, "text", "");
                }
                "ss-signout" => {
                    if arm_or(ui, "ss-signout") {
                        tool_then(ui, "/usr/bin/nuubos-scraper", vec!["account".into(), "clear".into()],
                            None, |ui, _| refresh_gaming(ui));
                    }
                }
                /* Fill Missing Data: optionally skip the games tried
                 * recently (user request 2026-10-10). */
                "fill" if !STATE.with(|st| st.borrow().ss_busy) => {
                    let options = vec![
                        ("missing".to_owned(), tr(ui, 870, "Every game with missing data")),
                        ("missing:3600".to_owned(), tr(ui, 871, "Not tried in the last hour")),
                        ("missing:86400".to_owned(), tr(ui, 872, "Not tried in the last day")),
                        ("missing:604800".to_owned(), tr(ui, 873, "Not tried in the last week")),
                        ("missing:2592000".to_owned(), tr(ui, 874, "Not tried in the last month")),
                    ];
                    open_settings_choice(ui, "game-fill", &tr(ui, 798, "Fill Missing Data"), options, "");
                }
                "bulk" | "lang" if !STATE.with(|st| st.borrow().ss_busy) => {
                    start_bulk(ui, if key == "lang" { "lang" } else { "all" }.to_owned());
                }
                "reset" if !STATE.with(|st| st.borrow().ss_busy) => {
                    if arm_or(ui, "reset") {
                        start_bulk(ui, "reset".to_owned());
                    }
                }
                "unavailable" => {
                    let on = !crate::library::SHOW_UNAVAILABLE.load(std::sync::atomic::Ordering::Relaxed);
                    crate::library::SHOW_UNAVAILABLE.store(on, std::sync::atomic::Ordering::Relaxed);
                    render_gaming(ui);
                    thread::spawn(move || { let _ = library(&format!("SHOW_UNAVAILABLE\t{}", if on { 1 } else { 0 }), false); });
                }
                "game-view" => {
                    let list = crate::library::LIST_VIEW.load(std::sync::atomic::Ordering::Relaxed);
                    let options = vec![("0".to_owned(), tr(ui, 1528, "Covers")), ("1".to_owned(), tr(ui, 1529, "List"))];
                    open_settings_choice(ui, "game-view", &tr(ui, 1527, "Game View"), options, if list { "1" } else { "0" });
                }
                "wrap-rows" => {
                    let on = !crate::library::WRAP_ROWS.load(std::sync::atomic::Ordering::Relaxed);
                    crate::library::WRAP_ROWS.store(on, std::sync::atomic::Ordering::Relaxed);
                    render_gaming(ui);
                    thread::spawn(move || { let _ = library(&format!("WRAP_ROWS\t{}", if on { 1 } else { 0 }), false); });
                }
                "variants" => {
                    let on = !crate::library::SEPARATE_VARIANTS.load(std::sync::atomic::Ordering::Relaxed);
                    crate::library::SEPARATE_VARIANTS.store(on, std::sync::atomic::Ordering::Relaxed);
                    render_gaming(ui);
                    thread::spawn(move || { let _ = library(&format!("SEPARATE_VARIANTS\t{}", if on { 1 } else { 0 }), false); });
                }
                "scan" if !ui.get_library_scanning() => {
                    STATE.with(|st| st.borrow_mut().lib_scan = 1);
                    thread::spawn(|| { let _ = library("SCAN", false); });
                }
                "ss-source" => {
                    let current = STATE.with(|st| st.borrow().ss_provider.clone());
                    let options = SOURCES.iter().map(|id| (id.to_string(), source_name(id).to_owned())).collect();
                    open_settings_choice(ui, "game-source", &tr(ui, 792, "Metadata Source"), options, &current);
                }
                "ss-region" => {
                    let current = STATE.with(|st| st.borrow().ss_region.clone());
                    let options = REGIONS.iter().map(|id| (id.to_string(), region_label(ui, id))).collect();
                    open_settings_choice(ui, "game-region", &tr(ui, 1419, "Cover Region"), options, &current);
                }
                "tgdb-key" => {
                    open_system_keyboard(ui, &tr(ui, 796, "TheGamesDB API Key"), KEYBOARD_TGDB_KEY, LIBRARY_VIEW, "text", "");
                }
                _ => {}
            }
        }
        _ => {}
    }
}

/* The libretro cheat collection: a job with its progress on the row. */
fn update_cheats(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.cheats_job = true;
        st.cheats_progress = 0;
    });
    render_gaming(ui);
    job_with_progress(ui, vec!["cheats-update".into()], |ui, p| {
        STATE.with(|st| st.borrow_mut().cheats_progress = p);
        if is_gaming_page(ui.get_settings_view()) {
            render_gaming(ui);
        }
    }, |ui, out| {
        STATE.with(|st| st.borrow_mut().cheats_job = false);
        if out.starts_with("ERR") {
            notice(ui, job_failure(ui, &out));
        }
        refresh_gaming(ui);
    });
}

/* "ERR <state> <reason>" of a download job, for the user. */
fn job_failure(ui: &HomeWindow, out: &str) -> String {
    match out.rsplit(' ').next().unwrap_or("") {
        "network" => tr(ui, 494, "Check the network connection"),
        "space" => tr(ui, 493, "Not enough free space"),
        "cancelled" => tr(ui, 596, "Cancelled"),
        _ => tr(ui, 93, "Failed"),
    }
}

/* Get More Emulators: the buildbot's cores for the system of the page
 * (the game's in Game Settings, the system's in System Settings) that are
 * not on the console (nuubos-libretroctl), as a dropdown. */
fn open_core_offer(ui: &HomeWindow) {
    let system = scope_details(ui).system;
    let page = (ui.get_settings_view(), system_scope(ui));
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.cores_loading = true;
        st.core_offer_page = page;
    });
    render(ui);
    tool_then(ui, "/usr/bin/nuubos-libretroctl", vec!["cores".into(), system], None, |ui, out| {
        let page = STATE.with(|st| {
            let mut st = st.borrow_mut();
            st.cores_loading = false;
            st.core_offer_page
        });
        render(ui);
        /* The user left the page meanwhile: no dropdown over another one. */
        if (ui.get_settings_view(), system_scope(ui)) != page {
            return;
        }
        if !out.contains("end=1") {
            notice(ui, tr(ui, 494, "Check the network connection"));
            return;
        }
        let options: Vec<(String, String)> = out
            .lines()
            .filter_map(|l| l.strip_prefix("core="))
            .filter_map(|v| {
                let f: Vec<&str> = v.split('\t').collect();
                Some((f.first()?.to_string(), f.get(1).unwrap_or(f.first()?).to_string()))
            })
            .collect();
        if options.is_empty() {
            notice(ui, tr(ui, 1255, "No other emulators for this system"));
            return;
        }
        open_settings_choice(ui, "game-core-get", &tr(ui, 1253, "Get More Emulators"), options, "");
    });
}

/* Downloads the chosen core (job core-install, progress on its row), then
 * makes it the emulator of the game or system the page was for. */
fn install_core(ui: &HomeWindow, core: String) {
    let system = system_scope(ui).then(|| STATE.with(|st| st.borrow().sys.system.clone()));
    notice(ui, String::new());
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.core_job_system = system;
        st.core_job = core.clone();
        st.core_progress = 0;
    });
    render(ui);
    job_with_progress(ui, vec!["core-install".into(), core], |ui, p| {
        STATE.with(|st| st.borrow_mut().core_progress = p);
        render(ui);
    }, |ui, out| {
        let (core, system) = STATE.with(|st| {
            let mut st = st.borrow_mut();
            (std::mem::take(&mut st.core_job), st.core_job_system.take())
        });
        if out.starts_with("ERR") {
            notice(ui, job_failure(ui, &out));
            render(ui);
            return;
        }
        notice(ui, tr(ui, 1256, "Emulator installed"));
        match &system {
            Some(system) => system_command(ui, format!("SYSTEM_SET\t{system}\tcore\t{core}")),
            None => game_set(ui, "core", core),
        }
    });
}

/// The user asked for the scan that is running.
pub fn scan_asked() -> bool {
    STATE.with(|st| st.borrow().lib_scan != 0)
}

/* Every libraryd snapshot: the Scan row follows `scanning`, and the end of a
 * scan the user asked for reports how many games it found. An open Game
 * Details page shows what the scan found: after Get Metadata it kept the old
 * cover until one left and came back (2027-01-01). */
pub fn library_scan_state(ui: &HomeWindow, scanning: bool, found: usize) {
    let again = STATE.with(|st| std::mem::replace(&mut st.borrow_mut().details_stale, scanning)) && !scanning;
    if again && ui.get_details_active() {
        reload(ui);
    }
    let done = STATE.with(|st| {
        let mut st = st.borrow_mut();
        match (st.lib_scan, scanning) {
            (1, true) => st.lib_scan = 2,
            (2, false) => { st.lib_scan = 0; return true; }
            _ => {}
        }
        false
    });
    if !is_gaming_page(ui.get_settings_view()) {
        return;
    }
    if done {
        notice(ui, if found == 0 { tr(ui, 807, "No new games found") }
            else { tr_arg(ui, 806, "New games found: {0}", &found.to_string()) });
    }
    render_gaming(ui);
}

/* SET one emulation setting, then show the stored values again. */
fn emu_set(ui: &HomeWindow, key: &str, value: String) {
    let line = format!("SET\t{key}\t{value}");
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = emulation(&line, false);
        let emu = pairs(&emulation("SETTINGS", true));
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| st.borrow_mut().emu = emu);
            if is_gaming_page(ui.get_settings_view()) {
                render_gaming(&ui);
            } else {
                render(&ui);
            }
        });
    });
}

/* Back from these pages returns to their category page. */
fn set_back(_ui: &HomeWindow, category: i32) {
    STATE.with(|st| st.borrow_mut().back = category);
}

pub fn open_bios(ui: &HomeWindow) {
    set_back(ui, LIBRARY_VIEW);
    if !ui.get_settings_open() {
        ui.set_settings_selected_index(4);
        ui.set_settings_open(true);
        write_ui_context("settings");
    }
    let target = STATE.with(|st| st.borrow().bios_system.clone());
    show(ui, 52);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let (systems, files) = parse_bios(&run_tool("/usr/bin/nuubos-biosctl", &["status"], None));
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let open_system = STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.bios = systems;
                st.bios_files = files;
                !target.is_empty() && st.bios.iter().any(|s| s.id == target)
            });
            if open_system {
                show(&ui, 53);
            } else {
                render(&ui);
            }
        });
    });
}

/* Settings → Controllers & Input → Game Hotkeys. */
pub fn open_hotkeys(ui: &HomeWindow) {
    set_back(ui, 10);
    show(ui, 55);
}

pub fn open_achievements(ui: &HomeWindow) {
    set_back(ui, GAMING_VIEW);
    show(ui, 54);
    refresh_achievements(ui);
}

fn refresh_achievements(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let user = active_user();
        let out = if user.is_empty() { String::new() } else { run_tool("/usr/bin/nuubos-achievementsctl", &["status", &user], None) };
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.ra_user = kv(&out, "user").to_owned();
                st.ra_enabled = kv(&out, "enabled") == "1";
                st.ra_hardcore = kv(&out, "hardcore") == "1";
                st.ra_offline = kv(&out, "offline") != "0";
                st.busy = false;
            });
            render(&ui);
        });
    });
}

/* ---------------------------------------------------------------- */
/* Connectivity → SERVICES                                          */
/* ---------------------------------------------------------------- */

/* First row of the SERVICES section on the Connectivity page. */
/* First SERVICES row: SCREEN CASTING (3 rows) comes before while castd runs. */
pub fn services_first(ui: &HomeWindow) -> i32 {
    ui.get_conn_services_start()
}

fn service_rows(ui: &HomeWindow, st: &State) -> Vec<(String, GenRow, bool)> {
    let get = |k: &str| st.remote.iter().find(|(key, _)| key == k).map(|(_, v)| v.clone()).unwrap_or_default();
    let address = get("address");
    let mut rows = Vec::new();
    rows.push(("svc:ssh".into(), toggle(tr(ui, 600, "SSH, SCP and SFTP"), get("ssh") == "1",
        if address.is_empty() { tr(ui, 601, "Sign in as root with the device password") } else { format!("root@{address}") }), true));
    rows.push(("svc:smb".into(), toggle(tr(ui, 602, "File Sharing (SMB)"), get("smb") == "1",
        if address.is_empty() { String::new() } else { format!("\\\\{address}\\nuubOS") }), true));
    rows.push(("svc:web".into(), toggle(tr(ui, 603, "Web Administration"), get("web") == "1",
        if address.is_empty() { String::new() } else { format!("https://{address}") }), true));
    /* USB device mode (nightly 4, nuubos-remotectl mtp|adb). */
    rows.push(("svc:mtp".into(), toggle(tr(ui, 1566, "USB File Transfer (MTP)"), get("mtp") == "1",
        if get("mtp") == "1" && get("usb_connected") == "1" { tr(ui, 1568, "Connected to a computer") }
        else { tr(ui, 1567, "Copy games and files from a computer over the USB cable") }), true));
    rows.push(("svc:adb".into(), toggle(tr(ui, 1569, "USB Debugging (ADB)"), get("adb") == "1",
        tr(ui, 1570, "A root shell for anyone with the cable. For developers.")), true));
    /* Tailscale: its own page (nuubos-tsd). */
    let (ts_value, ts_detail) = crate::tsui::summary(ui);
    rows.push(("tailscale".into(), GenRow { navigates: true, ..row(tr(ui, 1328, "Tailscale"), ts_value, ts_detail) }, true));
    /* ZeroTier: its own page (nuubos-ztd, GitHub #63). */
    let (zt_value, zt_detail) = crate::ztui::summary(ui);
    rows.push(("zerotier".into(), GenRow { navigates: true, ..row(tr(ui, 1550, "ZeroTier"), zt_value, zt_detail) }, true));
    rows.push(("password".into(), row(tr(ui, 172, "Password"),
        if st.remote_password.is_empty() { "••••-••••-••••".into() } else { st.remote_password.clone() },
        if st.remote_password.is_empty() { tr(ui, 608, "Press to show") }
        else { tr(ui, 604, "Only on networks you trust. Never exposed to the Internet.") }), true));
    rows.push(("regen".into(), row(tr(ui, 606, "Regenerate Password"), String::new(),
        armed_detail(&st.armed, "regen", tr(ui, 191, "Press again to confirm"),
            tr(ui, 607, "The old password stops working"))), true));
    rows
}

fn render_services(ui: &HomeWindow) {
    let rows = STATE.with(|st| {
        let mut st = st.borrow_mut();
        let rows = service_rows(ui, &st);
        st.service_keys = rows.iter().map(|r| r.0.clone()).collect();
        let armed = st.armed.clone();
        rows.into_iter()
            .map(|(key, mut row, _)| {
                row.armed = !armed.is_empty() && key == armed;
                row
            })
            .collect::<Vec<GenRow>>()
    });
    if let Some(m) = sync_model(ui.get_connectivity_services(), rows) {
        ui.set_connectivity_services(m);
    }
}

/* Number of SERVICES rows (Connectivity's row count is services_first() + this). */
pub fn service_count() -> i32 {
    STATE.with(|st| st.borrow().service_keys.len()) as i32
}

/* Entering or previewing Connectivity: the password is hidden again. */
pub fn reset_services(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.remote_password.clear();
        st.armed.clear();
    });
    refresh_services(ui);
}

pub fn refresh_services(ui: &HomeWindow) {
    if ui.get_connectivity_services().row_count() == 0 {
        render_services(ui);
    }
    let weak = ui.as_weak();
    thread::spawn(move || {
        let pairs = |out: String| -> Vec<(String, String)> {
            out.lines().filter_map(|l| l.split_once('=').map(|(k, v)| (k.to_owned(), v.to_owned()))).collect()
        };
        let remote = pairs(run_tool("/usr/sbin/nuubos-remotectl", &["status"], None));
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.remote = remote;
            });
            render_services(&ui);
        });
    });
}

/* Moving off an armed row cancels the pending confirmation. */
pub fn services_disarm(ui: &HomeWindow) {
    if STATE.with(|st| std::mem::take(&mut st.borrow_mut().armed)).is_empty() {
        return;
    }
    render_services(ui);
}

pub fn services_confirm(ui: &HomeWindow, index: i32) {
    let key = STATE.with(|st| st.borrow().service_keys.get((index - services_first(ui)).max(0) as usize).cloned())
        .unwrap_or_default();
    if key != "regen" {
        STATE.with(|st| st.borrow_mut().armed.clear());
    }
    match key.as_str() {
        k if k.starts_with("svc:") => {
            let svc = k[4..].to_owned();
            let on = STATE.with(|st| st.borrow().remote.iter().any(|(key, v)| *key == svc && v == "1"));
            tool_then(ui, "/usr/sbin/nuubos-remotectl", vec!["set".into(), svc, if on { "0".into() } else { "1".into() }],
                None, |ui, _| refresh_services(ui));
        }
        "tailscale" => open_tailscale(ui),
        "zerotier" => {
            set_back(ui, 1);
            show(ui, crate::ztui::VIEW);
        }
        "password" => {
            /* The local console is the trusted place to read it (EPIC-039). */
            tool_then(ui, "/usr/sbin/nuubos-remotectl", vec!["credential".into(), "show".into()], None, |ui, out| {
                STATE.with(|st| st.borrow_mut().remote_password = out.trim().to_owned());
                render_services(ui);
            });
        }
        "regen" => {
            if arm_or(ui, "regen") {
                render_services(ui);
                tool_then(ui, "/usr/sbin/nuubos-remotectl", vec!["credential".into(), "regenerate".into()], None, |ui, _| {
                    STATE.with(|st| st.borrow_mut().remote_password.clear());
                    refresh_services(ui);
                });
            }
        }
        _ => {}
    }
}

pub fn open_update(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        /* A download or installation still running keeps its bar. */
        if st.update_job.is_empty() {
            st.busy = false;
        }
        st.update_result.clear();
    });
    set_back(ui, 19);
    show(ui, 63);
    refresh_update(ui);
}

/* A version as scripts/version-label.sh writes it. */
fn shown_version(v: &str) -> String {
    v.replace("-nightly.", "-").replace("-rc.", "-rc")
}

/* Release notes from the manifest (one line, "\n" = new line, "\\" = \):
 * the non-empty lines. Only what is a point of a list there has the dot, not
 * the headings and the greeting. */
fn release_notes(escaped: &str) -> Vec<String> {
    let mut text = String::new();
    let mut chars = escaped.chars();
    while let Some(c) = chars.next() {
        match (c, chars.clone().next()) {
            ('\\', Some('n')) => { text.push('\n'); chars.next(); }
            ('\\', Some('\\')) => { text.push('\\'); chars.next(); }
            _ => text.push(c),
        }
    }
    text.lines()
        .filter_map(|l| {
            let text = l.trim().trim_start_matches(['-', '*', '•']).trim();
            let dot = if text.len() < l.trim().len() { "•  " } else { "" };
            (!text.is_empty()).then(|| format!("{dot}{text}"))
        })
        .collect()
}

#[cfg(test)]
#[test]
fn notes_have_dots_on_points_only() {
    assert_eq!(release_notes("Welcome!\\n\\nNEW\\n- One \\\\ two\\n* Three\\n-\\n\\nFIXED\\n• Four"),
        ["Welcome!", "NEW", "•  One \\ two", "•  Three", "FIXED", "•  Four"]);
}

fn channel_name(ui: &HomeWindow, id: &str) -> String {
    match id {
        "rc" => tr(ui, 987, "RC"),
        "nightly" => tr(ui, 988, "Nightly"),
        _ => tr(ui, 986, "Stable"),
    }
}

fn refresh_update(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut pairs: Vec<(String, String)> = run_tool("/usr/bin/nuubos-updatectl", &["status"], None)
            .lines()
            .filter_map(|l| l.split_once('=').map(|(k, v)| (k.to_owned(), v.to_owned())))
            .collect();
        /* The last installation outcome (rolled back, installed...). */
        let apply = run_tool("/usr/sbin/nuubos-update-apply", &["status"], None);
        if let Some(r) = apply.lines().find_map(|l| l.strip_prefix("result=")) {
            pairs.push(("result".into(), r.to_owned()));
        }
        /* An installation needs the battery above 30 %. */
        if let Some(b) = apply.lines().find_map(|l| l.strip_prefix("battery=")) {
            pairs.push(("battery".into(), b.to_owned()));
        }
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            STATE.with(|st| st.borrow_mut().update = pairs);
            render(&ui);
        });
    });
}

pub fn open_sync(ui: &HomeWindow) {
    set_back(ui, GAMING_VIEW);
    show(ui, crate::syncui::VIEW);
}

/* Connectivity → SERVICES → Tailscale. */
pub fn open_tailscale(ui: &HomeWindow) {
    set_back(ui, 1);
    show(ui, crate::tsui::VIEW);
}

/* A row whose operation is running: a bar in place of its detail line,
 * the percentage as its value. */
fn progress_row(title: String, percent: i32) -> GenRow {
    GenRow {
        progress_shown: true,
        progress: percent.clamp(0, 100) as f32 / 100.0,
        ..row(title, format!("{}%", percent.clamp(0, 100)), String::new())
    }
}

/* Install and Restart (or Try Again): the job backs the console up to SD2,
 * writes the inactive system slot and restarts into it (EPIC-048), on the
 * full-screen operation screen (user request 2026-10-12: no game or other
 * action meanwhile); the restart takes over from the screen. */
pub fn start_install(ui: &HomeWindow) {
    start_update_job(ui, "install");
    crate::storageui::show_op_screen(ui, crate::storageui::OP_UPDATE);
    job_with_progress(ui, vec!["update-install".into()], |ui, p| {
        update_job_progress(ui, p);
        ui.set_op_progress(p);
    }, |ui, out| {
        if out.starts_with("ERR") {
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.busy = false;
                st.update_job.clear();
            });
            crate::storageui::op_failed(ui);
            if out.contains("battery") {
                notice(ui, tr(ui, 1012, "Charge the battery above 30% to install"));
            }
        } else {
            ui.set_op_progress(100);
        }
        refresh_update(ui);
    });
}

fn start_update_job(ui: &HomeWindow, job: &str) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.busy = true;
        st.update_job = job.to_owned();
        st.update_progress = 0;
    });
    render(ui);
}

fn update_job_progress(ui: &HomeWindow, percent: i32) {
    STATE.with(|st| st.borrow_mut().update_progress = percent);
    render(ui);
}

/* Run a job and follow its progress (`jobctl run --progress`: jobd's own
 * events, no polling): `progress` gets 0..100 on each change, `done` the
 * job's final line (its result, or "ERR <state> <reason>"). */
pub(crate) fn job_with_progress(ui: &HomeWindow, args: Vec<String>, progress: fn(&HomeWindow, i32),
                                done: fn(&HomeWindow, String)) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut result = String::new();
        let mut all = vec!["run".to_owned(), "--progress".to_owned()];
        all.extend(args);
        if let Ok(mut child) = Command::new("/usr/bin/nuubos-jobctl").args(&all)
            .stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()
        {
            if let Some(out) = child.stdout.take() {
                for line in BufReader::new(out).lines().map_while(Result::ok) {
                    match line.strip_prefix("@progress ").and_then(|p| p.trim().parse::<i32>().ok()) {
                        Some(p) if p >= 0 => {
                            let weak = weak.clone();
                            let _ = slint::invoke_from_event_loop(move || {
                                if let Some(ui) = weak.upgrade() { progress(&ui, p.min(100)); }
                            });
                        }
                        Some(_) => {}
                        None => result = line.trim().to_owned(),
                    }
                }
            }
            let _ = child.wait();
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() { done(&ui, result); }
        });
    });
}

pub(crate) fn tool_then(ui: &HomeWindow, program: &'static str, args: Vec<String>, secret: Option<String>,
             done: fn(&HomeWindow, String)) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let refs: Vec<&str> = args.iter().map(String::as_str).collect();
        let out = run_tool(program, &refs, secret);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                done(&ui, out);
            }
        });
    });
}

fn page_confirm(ui: &HomeWindow, view: i32, key: &str) {
    match (view, key) {
        (55, k) if k.starts_with("hk:") => {
            let action = k[3..].to_owned();
            let (label, current) = STATE.with(|st| {
                let st = st.borrow();
                let label = HOTKEYS.iter().find(|h| h.0 == action).map(|h| tr(ui, h.1, h.2)).unwrap_or_default();
                (label, emu_get(&st, &format!("hotkey_{action}")))
            });
            let mut options = vec![("off".to_owned(), tr(ui, 54, "Off"))];
            options.extend(HOTKEY_CONTROLS.iter().map(|c| (c.to_string(), crate::control_label(ui, c))));
            open_settings_choice(ui, &format!("emu-hotkey:{action}"), &label, options, &current);
        }
        (56, "ov-on") => {
            let on = STATE.with(|st| emu_get(&st.borrow(), "overlay") == "1");
            emu_set(ui, "overlay", if on { "0" } else { "1" }.to_owned());
        }
        (56, k) if k.starts_with("ov:") => {
            let field = &k[3..];
            let items = STATE.with(|st| emu_get(&st.borrow(), "overlay_items"));
            let mut list: Vec<&str> = items.split(',').filter(|f| !f.is_empty()).collect();
            if list.contains(&field) {
                list.retain(|f| *f != field);
            } else {
                list.push(field);
            }
            /* Kept in overlay order. */
            let ordered: Vec<&str> = OVERLAY_FIELDS.iter().map(|f| f.0).filter(|f| list.contains(f)).collect();
            emu_set(ui, "overlay_items", ordered.join(","));
        }
        (52, k) if k.starts_with("sys:") => {
            STATE.with(|st| st.borrow_mut().bios_system = k[4..].to_owned());
            show(ui, 53);
        }
        (SYSTEMS_VIEW, k) if k.starts_with("sys:") => {
            let id = k[4..].to_owned();
            let name = STATE.with(|st| st.borrow().systems.iter().find(|s| s.0 == id).map(|s| s.1.clone()))
                .unwrap_or_default();
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.sys = Details { system: id.clone(), system_name: name.clone(), ..Default::default() };
                st.controls = false;
            });
            show(ui, SYSTEM_VIEW);
            load_system(ui, id, name);
        }
        (SYSTEM_VIEW, k) => {
            settings_confirm(ui, k);
        }
        (54, "ra-signin") => {
            open_system_keyboard(ui, &tr(ui, 285, "Username"), KEYBOARD_RA_NAME, 54, "text", "");
        }
        (54, "ra-enabled") | (54, "ra-hardcore") => {
            let (field, on) = STATE.with(|st| {
                let st = st.borrow();
                if key == "ra-enabled" { ("enabled", !st.ra_enabled) } else { ("hardcore", !st.ra_hardcore) }
            });
            /* Turning Hardcore on first explains what it takes away. */
            if field == "hardcore" && on {
                STATE.with(|st| st.borrow_mut().dialog_pending = "hardcore".into());
                ui.set_settings_dialog_title(tr(ui, 907, "Turn On Hardcore Mode?").into());
                ui.set_settings_dialog_body(tr(ui, 908, "Achievements are earned as on the original console, with no help. While Hardcore Mode is on, save states and fast-forward are off: every game starts from the beginning and only the game's own saves are kept. RetroArch also blocks cheats, rewind and slow motion. You can turn it off at any time.").into());
                ui.set_settings_dialog_confirm(tr(ui, 909, "Turn On").into());
                ui.set_settings_dialog_index(0);
                ui.set_settings_dialog_open(true);
                return;
            }
            set_achievements(ui, field, on);
        }
        (54, "ra-offline") => {
            let on = STATE.with(|st| !st.borrow().ra_offline);
            set_achievements(ui, "offline", on);
        }
        (54, "ra-signout") => {
            if arm_or(ui, "ra-signout") {
                tool_then(ui, "/usr/bin/nuubos-achievementsctl", vec!["logout".into(), active_user()],
                    None, |ui, _| refresh_achievements(ui));
            }
        }
        (66, k) => crate::syncui::page_confirm(ui, k),
        (crate::tsui::VIEW, k) => crate::tsui::page_confirm(ui, k),
        (crate::ztui::VIEW, k) => crate::ztui::page_confirm(ui, k),
        (63, "update-notes") => {
            let (version, notes) = STATE.with(|st| {
                let st = st.borrow();
                let get = |k: &str| st.update.iter().find(|(key, _)| key == k).map(|(_, v)| v.clone()).unwrap_or_default();
                (shown_version(&get("version")), get("notes"))
            });
            let text = release_notes(&notes).join("\n\n");
            ui.set_notes_title(format!("{} • nuubOS {version}", tr(ui, 1005, "What's New")).into());
            ui.set_notes_text(text.into());
            ui.set_notes_scroll(0.0);
            ui.set_notes_open(true);
        }
        (63, "update-channel") => {
            let current = STATE.with(|st| st.borrow().update.iter().find(|(k, _)| k == "channel").map(|(_, v)| v.clone()))
                .unwrap_or_default();
            let options = ["stable", "rc", "nightly"].iter().map(|id| (id.to_string(), channel_name(ui, id))).collect();
            open_settings_choice(ui, "update-channel", &tr(ui, 985, "Update Channel"), options, &current);
        }
        (63, "update-auto") => {
            let on = STATE.with(|st| st.borrow().update.iter().any(|(k, v)| k == "auto" && v == "1"));
            tool_then(ui, "/usr/bin/nuubos-updatectl", vec!["auto".into(), if on { "off".into() } else { "on".into() }], None,
                |ui, _| refresh_update(ui));
        }
        (63, "update-check") => {
            STATE.with(|st| st.borrow_mut().busy = true);
            render(ui);
            tool_then(ui, "/usr/bin/nuubos-updatectl", vec!["check".into()], None, |ui, out| {
                /* "OK none": nothing published on the channel yet. */
                let text = if out.starts_with("OK current") || out.starts_with("OK none") { tr(ui, 489, "Up to date") }
                    else if out.contains("server") { tr(ui, 1013, "The update service cannot be reached. Try again later") }
                    else if out.contains("signature") { tr(ui, 656, "The update could not be verified") }
                    else if out.contains("network") { tr(ui, 494, "Check the network connection") }
                    else if out.contains("unavailable") { tr(ui, 655, "Updates are not available in this build") }
                    else { String::new() };
                STATE.with(|st| {
                    let mut st = st.borrow_mut();
                    st.busy = false;
                    st.update_result = text;
                });
                refresh_update(ui);
            });
        }
        (63, "update-download") => {
            start_update_job(ui, "download");
            job_with_progress(ui, vec!["update-download".into()], update_job_progress, |ui, out| {
                STATE.with(|st| {
                    let mut st = st.borrow_mut();
                    st.busy = false;
                    st.update_job.clear();
                });
                if out.starts_with("ERR") {
                    notice(ui, if out.contains("checksum") || out.contains("signature") {
                        tr(ui, 656, "The update could not be verified") }
                        else if out.contains("space") { tr(ui, 493, "Not enough free space") }
                        else if out.contains("server") { tr(ui, 1013, "The update service cannot be reached. Try again later") }
                        else { tr(ui, 93, "Failed") });
                }
                refresh_update(ui);
            });
        }
        (63, "update-install") if STATE.with(|st| st.borrow().update.iter().any(|(k, v)| k == "battery" && v == "low")) => {
            notice(ui, tr(ui, 1012, "Charge the battery above 30% to install"));
            refresh_update(ui);
        }
        (63, "update-install") => {
            if arm_or(ui, "update-install") {
                start_install(ui);
            }
        }
        _ => {}
    }
}

/* Input on Settings pages 52-62 (from handle_settings_action). */
pub fn handle_page(ui: &HomeWindow, view: i32, action: &str) {
    if view == crate::storageui::STORAGE_VIEW || view == crate::storageui::CONTENT_VIEW
        || view == crate::storageui::DATA_VIEW {
        crate::storageui::handle_page(ui, view, action);
        return;
    }
    if (58..=62).contains(&view) || view == crate::filesui::RECOVERY_VIEW {
        crate::filesui::handle_page(ui, view, action);
        return;
    }
    match action {
        "menu_up" | "menu_down" => move_selection(ui, action),
        "menu_back" => {
            STATE.with(|st| st.borrow_mut().bios_system.clear());
            match view {
                53 => show(ui, 52),
                SYSTEM_VIEW if STATE.with(|st| st.borrow().controls) => show_controls(ui, false),
                SYSTEM_VIEW if STATE.with(|st| std::mem::take(&mut st.borrow_mut().sys_from_home)) => leave_details(ui),
                SYSTEM_VIEW => {
                    /* Back on the system's row, its emulator refreshed. */
                    let id = STATE.with(|st| st.borrow().sys.system.clone());
                    open_systems(ui);
                    STATE.with(|st| st.borrow_mut().systems_focus = format!("sys:{id}"));
                }
                _ => {
                    let back = STATE.with(|st| st.borrow().back);
                    navigate_settings_view(ui, if back > 0 { back } else { 19 });
                    if back == 1 {
                        /* The SERVICES rows. */
                        refresh_services(ui);
                    } else if is_gaming_page(back) {
                        /* The RetroAchievements account on its row. */
                        refresh_gaming(ui);
                    }
                }
            }
        }
        "menu_confirm" => {
            let key = focused_key(ui);
            page_confirm(ui, view, &key);
        }
        _ => {}
    }
}

fn set_achievements(ui: &HomeWindow, field: &str, on: bool) {
    tool_then(ui, "/usr/bin/nuubos-achievementsctl",
        vec!["set".into(), active_user(), field.into(), if on { "1".into() } else { "0".into() }],
        None, |ui, _| refresh_achievements(ui));
}

/* The release notes screen: Up/Down scroll a few lines, Left/Right a page,
 * Back or A closes. */
pub fn notes_action(ui: &HomeWindow, action: &str) {
    let line = 60.0;
    let page = (ui.get_notes_page() - line).max(line);
    let max = ui.get_notes_scroll_max();
    let scroll = ui.get_notes_scroll().min(max);
    let next = match action {
        "menu_up" => scroll - line,
        "menu_down" => scroll + line,
        "menu_left" => scroll - page,
        "menu_right" => scroll + page,
        "menu_back" | "menu_confirm" => {
            ui.set_notes_open(false);
            return;
        }
        _ => return,
    };
    ui.set_notes_scroll(next.clamp(0.0, max));
}

/* Settings confirmation dialog (Turn On Hardcore Mode, Reduce Save State
 * Slots): left/right/up/down move between Cancel and the action, Back
 * cancels. The pending action itself is in STATE.dialog_pending, set by
 * whoever opened the dialog. */
pub fn dialog_action(ui: &HomeWindow, action: &str) {
    match action {
        "menu_left" | "menu_right" | "menu_up" | "menu_down" => {
            ui.set_settings_dialog_index(1 - ui.get_settings_dialog_index());
        }
        "menu_back" => {
            ui.set_settings_dialog_open(false);
            STATE.with(|st| st.borrow_mut().dialog_pending.clear());
        }
        "menu_confirm" => {
            ui.set_settings_dialog_open(false);
            let pending = STATE.with(|st| std::mem::take(&mut st.borrow_mut().dialog_pending));
            if ui.get_settings_dialog_index() == 1 {
                if let Some(value) = pending.strip_prefix("slots:") {
                    emu_set(ui, "slots", value.to_owned());
                } else if pending == "hardcore" {
                    set_achievements(ui, "hardcore", true);
                }
            }
        }
        _ => {}
    }
}

/* System keyboard results for this module's purposes. */
pub fn keyboard_done(ui: &HomeWindow, purpose: i32, value: String) {
    /* Passwords are taken exactly as typed (spaces included). */
    let value = if matches!(purpose, KEYBOARD_RA_PASSWORD | KEYBOARD_SS_PASSWORD) { value } else { value.trim().to_owned() };
    match purpose {
        KEYBOARD_GAME_NAME => {
            navigate_settings_view(ui, 50);
            render(ui);
            let (id, title, own) = STATE.with(|st| {
                let d = &st.borrow().details;
                (d.id.clone(), d.title.clone(), d.list_name.clone())
            });
            /* Unchanged automatic title: nothing to store. Empty: automatic. */
            if own.is_empty() && value == title {
                return;
            }
            details_command(ui, format!("GAME_NAME\t{id}\t{value}"));
        }
        KEYBOARD_COLLECTION => {
            navigate_settings_view(ui, 50);
            render(ui);
            if value.is_empty() {
                return;
            }
            let id = STATE.with(|st| st.borrow().details.id.clone());
            let weak = ui.as_weak();
            thread::spawn(move || {
                let reply = library(&format!("COLLECTION_CREATE\t{value}"), false);
                if let Some(cid) = reply.trim().strip_prefix("OK ") {
                    let _ = library(&format!("COLLECTION_ADD\t{cid}\t{id}"), false);
                }
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        reload(&ui);
                    }
                });
            });
        }
        KEYBOARD_RA_NAME | KEYBOARD_SS_NAME => {
            if value.is_empty() {
                navigate_settings_view(ui, if purpose == KEYBOARD_RA_NAME { 54 } else { LIBRARY_VIEW });
                render(ui);
                return;
            }
            let ra = purpose == KEYBOARD_RA_NAME;
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                if ra { st.ra_name_pending = value.clone() } else { st.ss_name_pending = value.clone() }
            });
            open_system_keyboard(ui, &tr(ui, 172, "Password"),
                if ra { KEYBOARD_RA_PASSWORD } else { KEYBOARD_SS_PASSWORD }, if ra { 54 } else { LIBRARY_VIEW }, "password", "");
        }
        KEYBOARD_RA_PASSWORD => {
            ui.set_keyboard_value("".into());
            navigate_settings_view(ui, 54);
            let name = STATE.with(|st| std::mem::take(&mut st.borrow_mut().ra_name_pending));
            if value.is_empty() || name.is_empty() {
                render(ui);
                return;
            }
            STATE.with(|st| st.borrow_mut().busy = true);
            notice(ui, tr(ui, 590, "Signing in…"));
            render(ui);
            tool_then(ui, "/usr/bin/nuubos-achievementsctl", vec!["login".into(), active_user(), name], Some(value),
                |ui, out| {
                    let ok = out.starts_with("OK");
                    notice(ui, if ok { tr(ui, 588, "Signed in") } else if out.contains("network") {
                        tr(ui, 494, "Check the network connection") } else { tr(ui, 589, "Sign-in failed") });
                    refresh_achievements(ui);
                });
        }
        KEYBOARD_TGDB_KEY => {
            ui.set_keyboard_value("".into());
            navigate_settings_view(ui, LIBRARY_VIEW);
            if value.is_empty() {
                render_gaming(ui);
                return;
            }
            tool_then(ui, "/usr/bin/nuubos-scraper", vec!["apikey".into(), "set".into()], Some(value),
                |ui, out| {
                    refresh_gaming(ui);
                    notice(ui, if out.starts_with("OK") { tr(ui, 199, "Saved") } else { tr(ui, 93, "Failed") });
                });
        }
        KEYBOARD_SEARCH => {
            ui.set_keyboard_value("".into());
            navigate_settings_view(ui, 51);
            render(ui);
            focus(ui, "search-name");
            render(ui);
            let id = STATE.with(|st| st.borrow().details.id.clone());
            if value.trim().is_empty() {
                store_search_name(ui, id, value);
                return;
            }
            /* Titles of the system that hold the typed words (Discord
             * 2026-12-10: the exact title was needed): the user picks one,
             * or keeps the name as typed. None (or no network): as typed. */
            notice(ui, tr(ui, 1516, "Looking for matching titles…"));
            let weak = ui.as_weak();
            thread::spawn(move || {
                let out = run_tool("/usr/bin/nuubos-scraper", &["matches", &id], Some(value.clone()));
                let _ = slint::invoke_from_event_loop(move || {
                    let Some(ui) = weak.upgrade() else { return };
                    let titles: Vec<String> = if out.starts_with("OK ") {
                        out.lines().skip(1).filter(|l| !l.is_empty()).map(str::to_owned).collect()
                    } else {
                        Vec::new()
                    };
                    let same = titles.len() == 1 && titles[0].eq_ignore_ascii_case(value.trim());
                    if titles.is_empty() || same {
                        store_search_name(&ui, id, if same { titles[0].clone() } else { value });
                        return;
                    }
                    let mut options = vec![(value.clone(), tr_arg(&ui, 1517, "As typed: \"{0}\"", &value))];
                    options.extend(titles.into_iter().filter(|t| *t != value).map(|t| (t.clone(), t)));
                    let first = options.get(1).map(|o| o.0.clone()).unwrap_or_default();
                    open_settings_choice(&ui, "game-search-match", &tr(&ui, 800, "Search Name"), options, &first);
                });
            });
        }
        KEYBOARD_SS_PASSWORD => {
            ui.set_keyboard_value("".into());
            navigate_settings_view(ui, LIBRARY_VIEW);
            let name = STATE.with(|st| std::mem::take(&mut st.borrow_mut().ss_name_pending));
            if value.is_empty() || name.is_empty() {
                render(ui);
                return;
            }
            notice(ui, tr(ui, 590, "Signing in…"));
            render_gaming(ui);
            tool_then(ui, "/usr/bin/nuubos-scraper", vec!["account".into(), "set".into(), name], Some(value),
                |ui, out| {
                    refresh_gaming(ui);
                    notice(ui, if out.starts_with("OK") { tr(ui, 588, "Signed in") } else if out.contains("network") {
                        tr(ui, 494, "Check the network connection") } else { tr(ui, 589, "Sign-in failed") });
                });
        }
        _ => {}
    }
}

/* Store the search name, then look the game up with it. */
fn store_search_name(ui: &HomeWindow, id: String, value: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = run_tool("/usr/bin/nuubos-scraper", &["search", &id], Some(value));
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                scrape_game(&ui, id, true);
            }
        });
    });
}

/* Re-render after a language change. */
pub fn relocalize(ui: &HomeWindow) {
    render(ui);
}
