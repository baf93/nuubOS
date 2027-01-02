/*
 * Home carousels and Game Library browsing (EPIC-001 Home, EPIC-011).
 *
 * nuubos-libraryd owns the catalog, play history, collections, Find and
 * the application registry; this module only subscribes to its
 * snapshot, turns it into HomeCard models and sends user commands back.
 * Pixel geometry lives in home.slint.
 *
 * Covers are decoded off the UI thread, downscaled once to the card height
 * in physical pixels and given rounded corners (the software renderer
 * does not clip images to border-radius). Only covers near the visible
 * part of a library grid are kept in memory.
 */

use crate::{on_game_session, play_ui_sound, tr, tr_arg, HomeCard, HomeSheetItem, HomeWindow};
use slint::{Color, ComponentHandle, Image, Model, ModelRc, SharedPixelBuffer, Rgba8Pixel, Timer, VecModel};
use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet, VecDeque};
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixStream;
use std::path::Path;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{mpsc, Mutex, OnceLock};
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

const LIBRARY_SOCKET: &str = "/run/nuubos/libraryd.sock";
const EMULATION_SOCKET: &str = "/run/nuubos/emud.sock";
const PORTS_SOCKET: &str = "/run/nuubos/portsd.sock";

/* A game session runs (nuubos-emud): RetroArch is fullscreen above Home and
 * owns the controllers through the nuubOS game gamepads. */
pub static GAME_RUNNING: AtomicBool = AtomicBool::new(false);
/* A PortMaster port (nuubos-portsd session) runs. */
pub static PORT_RUNNING: AtomicBool = AtomicBool::new(false);
/* libraryd lists unavailable games (Settings → Gaming → LIBRARY). */
pub static SHOW_UNAVAILABLE: AtomicBool = AtomicBool::new(false);
/* Home's rows go round from the last item to the first (GitHub #28;
 * libraryd device setting, on by default). */
pub static WRAP_ROWS: AtomicBool = AtomicBool::new(true);
/* Regional and hack folders as their own sections (libraryd, device). */
pub static SEPARATE_VARIANTS: AtomicBool = AtomicBool::new(false);
/* Game View (GitHub #48): system and collection games as a list. */
pub static LIST_VIEW: AtomicBool = AtomicBool::new(false);
/* The first library snapshot reached Home (home_covers_settled). */
static SNAPSHOT_SEEN: AtomicBool = AtomicBool::new(false);
/* Native PICO-8's Splore entry (EPIC-057): present in the PICO-8 system
 * grid while libraryd lists the pico8_splore app (the user's files). */
static SPLORE_AVAILABLE: AtomicBool = AtomicBool::new(false);
const SPLORE_GAME_ID: &str = "__pico8_splore";
/* Decoded covers kept in memory (LRU). */
const COVER_CACHE_LIMIT: usize = 64;
/* And at most this much of them besides what is on screen: 1/256 of the
 * memory, 2 to 6 MB (the pack gives one back in a few ms). */
fn cover_cache_bytes() -> usize {
    static BYTES: std::sync::OnceLock<usize> = std::sync::OnceLock::new();
    *BYTES.get_or_init(|| {
        let info = std::fs::read_to_string("/proc/meminfo").unwrap_or_default();
        let kb = info.split_whitespace().nth(1).and_then(|v| v.parse::<usize>().ok()).unwrap_or(1 << 20);
        (kb * 1024 / 256).clamp(2 << 20, 6 << 20)
    })
}
/* Grid rows above/below the visible ones whose covers are loaded. */
const GRID_COVER_MARGIN_ROWS: i32 = 1;
const SHELF_ASPECT: f32 = 1.6;
const APP_ASPECT: f32 = 1.0;
const NOTICE_MS: u64 = 2500;

const KIND_GAME: i32 = 0;
const KIND_NEW_COLLECTION: i32 = 1;
pub(crate) const KIND_COLLECTION: i32 = 2;
pub(crate) const KIND_SYSTEM: i32 = 3;
const KIND_APP: i32 = 4;
pub(crate) const KIND_RESULTS: i32 = 5;

/* Home rows. */
const ROW_RECENT: i32 = 0;
const ROW_SYSTEMS: i32 = 1;
const ROW_COLLECTIONS: i32 = 2;
const ROW_APPS: i32 = 3;

#[derive(Clone, Default)]
struct LibGame {
    id: String,
    system: String,
    title: String,
    cover: String,
    aspect: f32,
    last: i64,
    time: i64,
    available: bool,
    /* On the games card (libraryd field 9 = 2). */
    on_sd2: bool,
    /* The user's tags (field 13), libraryd order: status, then broken. */
    tags: Vec<String>,
}

#[derive(Clone, Default)]
struct LibSystem {
    id: String,
    name: String,
    count: i64,
    aspect: f32,
    color: String,
    icon: String,
    previews: Vec<String>,
}

#[derive(Clone, Default)]
pub(crate) struct LibCollection {
    pub id: String,
    pub name: String,
    pub count: i64,
    previews: Vec<String>,
}

#[derive(Clone, Default)]
struct LibApp {
    id: String,
    name: String,
    icon: String,
}

#[derive(Clone, Default)]
struct LibSnapshot {
    user: String,
    scanning: bool,
    /* Games added or available again since the last requested scan. */
    scan_new: usize,
    /* Favorites of an older nuubOS still to become a collection. */
    favorites_pending: bool,
    recent: Vec<LibGame>,
    collections: Vec<LibCollection>,
    systems: Vec<LibSystem>,
    apps: Vec<LibApp>,
}

enum CoverState {
    Loading,
    /* Picture, aspect, and the file's (size, mtime) when it was decoded. */
    Ready(Image, f32, Option<CoverStamp>),
    Failed,
}

type CoverStamp = (u64, i64, i64);

fn cover_stamp(path: &str) -> Option<CoverStamp> {
    use std::os::unix::fs::MetadataExt;
    let meta = std::fs::metadata(path.strip_suffix(TRIM_SUFFIX).unwrap_or(path)).ok()?;
    Some((meta.len(), meta.mtime(), meta.mtime_nsec()))
}

/* A new library snapshot (a scrape, Advanced Search, a cover the user
 * replaced): forget decoded covers whose file changed under the same path,
 * and failed ones (the file may exist now), so the lists show the new
 * picture without a restart. At most COVER_CACHE_LIMIT stats. */
fn drop_changed_covers() {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        let stale: Vec<String> = st
            .covers
            .iter()
            .filter(|(key, c)| match c {
                CoverState::Ready(_, _, stamp) => {
                    let path = key.rsplit_once('@').map_or(key.as_str(), |(p, _)| p);
                    cover_stamp(path) != *stamp
                }
                CoverState::Failed => true,
                CoverState::Loading => false,
            })
            .map(|(key, _)| key.clone())
            .collect();
        for key in stale {
            st.covers.remove(&key);
            st.lru.retain(|k| k != &key);
        }
    });
}

#[derive(Default)]
struct LibraryState {
    snap: LibSnapshot,
    /* Open grid: scope, title, aspect and its games. */
    grid_scope: String,
    grid: Vec<LibGame>,
    /* Order of a system or collection grid, "title" or "year" (libraryd
     * SORT, per list and user); empty for search results. */
    grid_sort: String,
    /* Find view: the results strip and its search. */
    find: Vec<LibGame>,
    find_spec: String,
    find_more: String,
    covers: HashMap<String, CoverState>,
    lru: VecDeque<String>,
    /* Shapes of the covers dropped for a game: the cards keep their widths
     * until the pictures are back, no row slides. */
    lent_shapes: HashMap<String, f32>,
    /* Shapes of Recently Played's covers seen so far, by path: the cards
     * outside the row's window keep their widths too. */
    recent_shapes: HashMap<String, f32>,
    notice_serial: u64,
}

thread_local! {
    static STATE: RefCell<LibraryState> = RefCell::new(LibraryState::default());
}

/* A game has the screen (minimal stack): no decoded cover is kept. */
static COVERS_LENT: AtomicBool = AtomicBool::new(false);

/* ~460 KB each at 720x720, up to COVER_CACHE_LIMIT of them. The cards stay,
 * with their places; the covers come back from the cover pack. */
pub(crate) fn lend_covers(ui: &HomeWindow, lent: bool) {
    if COVERS_LENT.swap(lent, Ordering::SeqCst) == lent {
        return;
    }
    if lent {
        STATE.with(|st| {
            let mut st = st.borrow_mut();
            for key in st.covers.keys() { cover_wanted(key, false); }
            let covers = std::mem::take(&mut st.covers);
            st.lent_shapes = covers.into_iter().filter_map(|(k, c)| if let CoverState::Ready(_, a, _) = c { Some((k, a)) } else { None }).collect();
            st.lru.clear();
        });
    }
    build_home(ui);
    if ui.get_library_open() {
        if lent {
            let snap = STATE.with(|st| st.borrow().snap.clone());
            let model = ui.get_library_games();
            let games = STATE.with(|st| st.borrow().grid.clone());
            for (i, g) in games.iter().enumerate().take(model.row_count()) {
                if model.row_data(i).is_some_and(|c| c.has_cover) {
                    model.set_row_data(i, game_card(ui, &snap, g, false));
                }
            }
            sync_focus(ui);
        } else {
            refresh_grid_window(ui);
        }
    }
    if ui.get_find_open() {
        build_find(ui);
    }
    crate::themelists::covers_changed(ui);
}

fn lent_shape(ui: &HomeWindow, path: &str) -> Option<f32> {
    STATE.with(|st| {
        let st = st.borrow();
        if let Some(a) = st.recent_shapes.get(path) { return Some(*a); }
        if st.lent_shapes.is_empty() { return None; }
        st.lent_shapes.get(&cover_key(path, cover_target(ui, false))).copied()
    })
}

static COVER_QUEUE: OnceLock<Mutex<mpsc::Sender<(String, u32, f32)>>> = OnceLock::new();
/* Cover keys still wanted by the UI: a grid cover that leaves the grid
 * window before its turn is dropped from this set and the loader skips it,
 * so fast scrolling through a big system does not decode a backlog of
 * covers nobody sees any more. */
static COVER_WANTED: Mutex<Option<HashSet<String>>> = Mutex::new(None);

fn cover_wanted(key: &str, wanted: bool) {
    let mut set = COVER_WANTED.lock().unwrap();
    let set = set.get_or_insert_with(HashSet::new);
    if wanted {
        set.insert(key.to_owned());
    } else {
        set.remove(key);
    }
}

fn cover_still_wanted(key: &str) -> bool {
    COVER_WANTED.lock().unwrap().as_ref().is_some_and(|s| s.contains(key))
}

fn library_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(LIBRARY_SOCKET)?;
    stream.set_read_timeout(Some(Duration::from_secs(3)))?;
    stream.write_all(command.as_bytes())?;
    stream.write_all(b"\n")?;
    let multi = command.starts_with("GAMES") || command.starts_with("SEARCH") || command == "FILTERS"
        || command.starts_with("DETAILS") || command == "STATUS";
    let mut reply = String::new();
    let mut reader = BufReader::new(stream);
    loop {
        let mut line = String::new();
        if reader.read_line(&mut line)? == 0 {
            break;
        }
        let done = !multi || line.trim_end() == "end=1" || line.starts_with("ERR");
        reply.push_str(&line);
        if done {
            break;
        }
    }
    Ok(reply)
}

/* Games of the Ports system (EPIC-058) seen in any libraryd list: they
 * launch through nuubos-portsd, not emud. */
static PORT_GAMES: OnceLock<Mutex<HashSet<String>>> = OnceLock::new();

fn port_games() -> &'static Mutex<HashSet<String>> {
    PORT_GAMES.get_or_init(|| Mutex::new(HashSet::new()))
}

fn is_port_game(id: &str) -> bool {
    port_games().lock().unwrap().contains(id)
}

fn parse_game(value: &str) -> Option<LibGame> {
    let f: Vec<&str> = value.split('\t').collect();
    if f.len() < 9 {
        return None;
    }
    if f[1] == "ports" {
        port_games().lock().unwrap().insert(f[0].to_owned());
    }
    Some(LibGame {
        id: f[0].into(),
        system: f[1].into(),
        title: f[2].into(),
        cover: f[3].into(),
        aspect: f[4].parse::<f32>().unwrap_or(1000.0) / 1000.0,
        last: f[5].parse().unwrap_or(0),
        time: f[6].parse().unwrap_or(0),
        available: f[7] == "1",
        on_sd2: f.get(8) == Some(&"2"),
        tags: f.get(12).map(|t| t.split(',').filter(|t| !t.is_empty()).map(String::from).collect()).unwrap_or_default(),
    })
}

/* Game tags (libraryd TAG_SET/TAG_CLEAR), in libraryd order: the status
 * tags (one at a time), then Broken. */
pub(crate) const TAGS: [&str; 6] = ["backlog", "playing", "completed", "mastered", "dropped", "broken"];

pub(crate) fn tag_label(ui: &HomeWindow, tag: &str) -> String {
    match tag {
        "backlog" => tr(ui, 1231, "Backlog"),
        "playing" => tr(ui, 1232, "Playing"),
        "completed" => tr(ui, 1233, "Completed"),
        "mastered" => tr(ui, 1234, "100%"),
        "dropped" => tr(ui, 1235, "Dropped"),
        "broken" => tr(ui, 1236, "Broken"),
        _ => tag.to_owned(),
    }
}

pub(crate) fn tag_color(tag: &str) -> Color {
    parse_color(match tag {
        "backlog" => "#8e9aaf",
        "playing" => "#4f9cf9",
        "completed" => "#3ec27a",
        "mastered" => "#f2c94c",
        "dropped" => "#a08679",
        _ => "#ef5350",
    })
}

fn parse_snapshot(reply: &str) -> LibSnapshot {
    let mut s = LibSnapshot::default();
    for line in reply.lines() {
        let Some((key, value)) = line.split_once('=') else { continue };
        match key {
            "user" => s.user = value.into(),
            "scanning" => s.scanning = value == "1",
            "scan_new" => s.scan_new = value.parse().unwrap_or(0),
            "show_unavailable" => SHOW_UNAVAILABLE.store(value == "1", Ordering::Relaxed),
            "wrap_rows" => WRAP_ROWS.store(value == "1", Ordering::Relaxed),
            "separate_variants" => SEPARATE_VARIANTS.store(value == "1", Ordering::Relaxed),
            "game_view" => LIST_VIEW.store(value == "1", Ordering::Relaxed),
            "recent" => s.recent.extend(parse_game(value)),
            "favorites_pending" => s.favorites_pending = value != "0",
            "collection" => {
                let f: Vec<&str> = value.split('\t').collect();
                if f.len() >= 3 && f[0] != "favorites" {
                    s.collections.push(LibCollection {
                        id: f[0].into(),
                        name: f[1].into(),
                        count: f[2].parse().unwrap_or(0),
                        previews: f[3..].iter().filter(|p| !p.is_empty()).map(|p| p.to_string()).collect(),
                    });
                }
            }
            "system" => {
                let f: Vec<&str> = value.split('\t').collect();
                if f.len() >= 5 {
                    s.systems.push(LibSystem {
                        id: f[0].into(),
                        name: f[1].into(),
                        count: f[2].parse().unwrap_or(0),
                        aspect: f[3].parse::<f32>().unwrap_or(1000.0) / 1000.0,
                        color: f[4].into(),
                        icon: f.get(5).map(|v| v.to_string()).unwrap_or_default(),
                        previews: f.iter().skip(6).filter(|p| !p.is_empty()).map(|p| p.to_string()).collect(),
                    });
                }
            }
            "app" => {
                let f: Vec<&str> = value.split('\t').collect();
                if f.len() >= 3 {
                    s.apps.push(LibApp { id: f[0].into(), name: f[1].into(), icon: f[2].into() });
                }
            }
            _ => {}
        }
    }
    s
}

fn parse_games(reply: &str) -> Vec<LibGame> {
    reply
        .lines()
        .filter_map(|l| l.strip_prefix("game="))
        .filter_map(parse_game)
        .collect()
}

/* The Splore card in the PICO-8 system grid: an application card, not a
 * game (no library session, details or save states). */
fn pico8_splore_game() -> LibGame {
    LibGame {
        id: SPLORE_GAME_ID.into(),
        system: "pico8".into(),
        title: "PICO-8 Splore".into(),
        cover: "/usr/share/nuubos/systems/pico8.png".into(),
        aspect: 1.0,
        available: true,
        ..Default::default()
    }
}

fn parse_color(hex: &str) -> Color {
    let v = u32::from_str_radix(hex.trim_start_matches('#'), 16).unwrap_or(0x2a3140);
    Color::from_rgb_u8((v >> 16) as u8, (v >> 8) as u8, v as u8)
}

/* ---------------------------------------------------------------- */
/* Localized detail lines                                           */
/* ---------------------------------------------------------------- */

fn count_label(ui: &HomeWindow, n: i64) -> String {
    if n == 1 {
        tr(ui, 401, "1 game")
    } else {
        tr_arg(ui, 400, "{0} games", &n.to_string())
    }
}

/* The count of a system's games; the Ports system counts ports. */
fn system_count_label(ui: &HomeWindow, system: &str, n: i64) -> String {
    if system != "ports" {
        count_label(ui, n)
    } else if n == 1 {
        tr(ui, 1374, "1 port")
    } else {
        tr_arg(ui, 1375, "{0} ports", &n.to_string())
    }
}

fn duration_label(ui: &HomeWindow, seconds: i64) -> String {
    let minutes = (seconds / 60).max(1);
    if minutes >= 60 {
        tr(ui, 407, "{0} h {1} min")
            .replace("{0}", &(minutes / 60).to_string())
            .replace("{1}", &format!("{:02}", minutes % 60))
    } else {
        tr_arg(ui, 408, "{0} min", &minutes.to_string())
    }
}

/* Local day boundaries come from the top-bar clock (statusd, local time),
 * so "today"/"yesterday" follow the user's timezone without a tz library. */
fn capitalized(text: &str) -> String {
    let mut chars = text.chars();
    match chars.next() {
        Some(first) => first.to_uppercase().chain(chars).collect(),
        None => String::new(),
    }
}

fn last_played_label(ui: &HomeWindow, last: i64) -> String {
    tr_arg(ui, 409, "Last played {0}", &last_played_day(ui, last))
}

fn last_played_day(ui: &HomeWindow, last: i64) -> String {
    let now = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0);
    let elapsed = (now - last).max(0);
    let since_midnight = ui
        .get_topbar_time()
        .split_once(':')
        .and_then(|(h, m)| Some(h.trim().parse::<i64>().ok()? * 3600 + m.trim().parse::<i64>().ok()? * 60))
        .unwrap_or(elapsed.min(86399));
    let day = if elapsed <= since_midnight {
        tr(ui, 402, "today")
    } else {
        let days = (elapsed - since_midnight + 86399) / 86400;
        if days <= 1 {
            tr(ui, 403, "yesterday")
        } else {
            tr_arg(ui, 404, "{0} days ago", &days.to_string())
        }
    };
    day
}

fn game_detail(ui: &HomeWindow, g: &LibGame, system_name: &str) -> String {
    let mut parts: Vec<String> = Vec::new();
    if !g.available {
        parts.push(if g.on_sd2 { tr(ui, 974, "Insert the SD2 card with this game") } else { tr(ui, 205, "Unavailable") });
    }
    parts.push(system_name.to_owned());
    if g.last > 0 {
        parts.push(last_played_label(ui, g.last));
        if g.time > 0 {
            parts.push(tr_arg(ui, 406, "Played {0}", &duration_label(ui, g.time)));
        }
    } else {
        parts.push(tr(ui, 405, "Never played"));
    }
    parts.join("  •  ")
}

/* ---------------------------------------------------------------- */
/* Cover loading                                                    */
/* ---------------------------------------------------------------- */

fn cover_key(path: &str, height: u32) -> String {
    format!("{}@{}r{:x}", path, height, crate::themes::cover_radius_tag())
}

/* Decode height in physical pixels, bucketed so a resize does not
 * re-decode everything for a few pixels. */
fn cover_target(ui: &HomeWindow, small: bool) -> u32 {
    let logical = if small { ui.get_home_cover_h() * 0.5 } else { ui.get_home_cover_h() };
    let px = (logical * ui.window().scale_factor()).max(64.0) as u32;
    px.div_ceil(32) * 32
}

/* Area-average downscale to `target` rows + anti-aliased rounded corners
 * (radius 0: square corners). */
pub(crate) fn shape_cover(src: &Image, target: u32, radius_px: f32) -> Option<(SharedPixelBuffer<Rgba8Pixel>, f32)> {
    let b = src.to_rgba8_premultiplied()?;
    let (w, h) = (b.width(), b.height());
    if w == 0 || h == 0 {
        return None;
    }
    let aspect = w as f32 / h as f32;
    let oh = target.min(h).max(1);
    let ow = ((w as f32 * oh as f32 / h as f32).round() as u32).max(1);
    let px = b.as_slice();
    let mut out = SharedPixelBuffer::<Rgba8Pixel>::new(ow, oh);
    let r = radius_px.max(1.0).min(ow.min(oh) as f32 / 2.0);
    for (i, o) in out.make_mut_slice().iter_mut().enumerate() {
        let (x, y) = (i as u32 % ow, i as u32 / ow);
        let (x0, x1) = (x * w / ow, ((x + 1) * w / ow).max(x * w / ow + 1).min(w));
        let (y0, y1) = (y * h / oh, ((y + 1) * h / oh).max(y * h / oh + 1).min(h));
        let mut acc = [0u32; 4];
        for sy in y0..y1 {
            for sx in x0..x1 {
                let p = px[(sy * w + sx) as usize];
                acc[0] += p.r as u32;
                acc[1] += p.g as u32;
                acc[2] += p.b as u32;
                acc[3] += p.a as u32;
            }
        }
        let cnt = ((x1 - x0) * (y1 - y0)) as f32;
        /* Distance to the nearest corner centre decides coverage. */
        let (fx, fy) = (x as f32 + 0.5, y as f32 + 0.5);
        let cx = if fx < r { r } else if fx > ow as f32 - r { ow as f32 - r } else { fx };
        let cy = if fy < r { r } else if fy > oh as f32 - r { oh as f32 - r } else { fy };
        let d = ((fx - cx).powi(2) + (fy - cy).powi(2)).sqrt();
        let cov = if radius_px <= 0.0 { 1.0 } else { (r - d + 0.5).clamp(0.0, 1.0) } / cnt;
        let c = |v: u32| (v as f32 * cov + 0.5) as u8;
        *o = Rgba8Pixel { r: c(acc[0]), g: c(acc[1]), b: c(acc[2]), a: c(acc[3]) };
    }
    Some((out, aspect))
}

/* Covers scaled to a card height, made once: scraped covers are full size
 * (often 0.5-1 MB PNGs, 720 rows) and decoding one took most of a card's
 * load time. Kept in one pack file (USERDATA is exFAT with 128 KB
 * clusters: a file per cover would take 128 KB each); records are
 * appended as `key u64 | length u32 | JPEG or PNG`, the key hashing the
 * cover's path, size, mtime and the height, so a new cover gets a new
 * record. Never backed up; started over past COVER_PACK_MAX. */
const COVER_PACK: &str = "/userdata/library/cache/home-covers.pack";
const COVER_PACK_MAX: u64 = 192 << 20;
/* One record per packed cover: key u64, offset u64, length u32 (LE). */
const COVER_PACK_INDEX: &str = "/userdata/library/cache/home-covers.idx";
const COVER_INDEX_RECORD: usize = 20;
/* Covers decoded at once: the H700 has four cores, one stays for the UI. */
const COVER_DECODERS: usize = 3;

struct CoverPack {
    file: std::fs::File,
    index_file: Option<std::fs::File>,
    index_file_len: u64,
    index: HashMap<u64, (u64, u32)>,
    len: u64,
}

fn index_record(key: u64, off: u64, n: u32) -> [u8; COVER_INDEX_RECORD] {
    let mut rec = [0u8; COVER_INDEX_RECORD];
    rec[..8].copy_from_slice(&key.to_le_bytes());
    rec[8..16].copy_from_slice(&off.to_le_bytes());
    rec[16..].copy_from_slice(&n.to_le_bytes());
    rec
}

static COVER_PACK_STATE: Mutex<Option<CoverPack>> = Mutex::new(None);
/* Closed for good when the console powers off or restarts: nuubUI lives on
 * for the final splash, and a file open read-write kept init's `umount -a
 * -r` from making USERDATA read-only, so exFAT came up dirty (fsck at the
 * next boot, about one boot in three). */
static COVER_PACK_CLOSED: AtomicBool = AtomicBool::new(false);

pub(crate) fn close_cover_pack() {
    COVER_PACK_CLOSED.store(true, Ordering::SeqCst);
    let mut guard = COVER_PACK_STATE.lock().unwrap();
    if let Some(pack) = guard.take() {
        let _ = pack.file.sync_data();
        if let Some(idx) = pack.index_file.as_ref() {
            let _ = idx.sync_data();
        }
    }
}

/* Opens the pack and reads its index once; a torn last record (power cut
 * while writing) is cut off. The index comes from COVER_PACK_INDEX, read in
 * one go: rebuilding it from the pack's own record headers costs a small
 * read per cover spread over up to 192 MB (~7 MB from the card and seconds
 * at boot, docs/dev/platform.md "Boot time"). Covers packed after its last
 * valid record (an older nuubUI, a power cut) are read from the headers and
 * added to it. */
fn with_pack<T>(f: impl FnOnce(&mut CoverPack) -> Option<T>) -> Option<T> {
    use std::os::unix::fs::FileExt;
    let mut guard = COVER_PACK_STATE.lock().unwrap();
    if COVER_PACK_CLOSED.load(Ordering::SeqCst) {
        return None;
    }
    if guard.is_none() {
        let _ = std::fs::create_dir_all(Path::new(COVER_PACK).parent()?);
        let file = std::fs::OpenOptions::new().read(true).write(true).create(true).truncate(false).open(COVER_PACK).ok()?;
        let size = file.metadata().ok()?.len();
        let mut index = HashMap::new();
        let mut pos = 0u64;
        let index_file = std::fs::OpenOptions::new().read(true).write(true).create(true).truncate(false).open(COVER_PACK_INDEX).ok();
        let mut valid = 0u64;
        if let Some(idx) = index_file.as_ref() {
            let mut data = Vec::new();
            let _ = std::io::Read::read_to_end(&mut &*idx, &mut data);
            for rec in data.chunks_exact(COVER_INDEX_RECORD) {
                let key = u64::from_le_bytes(rec[..8].try_into().ok()?);
                let off = u64::from_le_bytes(rec[8..16].try_into().ok()?);
                let n = u32::from_le_bytes(rec[16..].try_into().ok()?);
                if n == 0 || off != pos + 12 || off + n as u64 > size {
                    break;
                }
                index.insert(key, (off, n));
                pos = off + n as u64;
                valid += COVER_INDEX_RECORD as u64;
            }
            if valid < data.len() as u64 {
                let _ = idx.set_len(valid);
            }
        }
        let mut head = [0u8; 12];
        while pos + 12 <= size && file.read_exact_at(&mut head, pos).is_ok() {
            let key = u64::from_le_bytes(head[..8].try_into().ok()?);
            let n = u32::from_le_bytes(head[8..].try_into().ok()?);
            if n == 0 || pos + 12 + n as u64 > size {
                break;
            }
            index.insert(key, (pos + 12, n));
            if let Some(idx) = index_file.as_ref() {
                let _ = idx.write_all_at(&index_record(key, pos + 12, n), valid);
                valid += COVER_INDEX_RECORD as u64;
            }
            pos += 12 + n as u64;
        }
        if pos < size {
            let _ = file.set_len(pos);
        }
        *guard = Some(CoverPack { file, index_file, index_file_len: valid, index, len: pos });
    }
    f(guard.as_mut()?)
}

fn cover_pack_key(path: &str, target: u32) -> Option<u64> {
    use std::hash::{Hash, Hasher};
    use std::os::unix::fs::MetadataExt;
    let meta = std::fs::metadata(path.strip_suffix(TRIM_SUFFIX).unwrap_or(path)).ok()?;
    let mut h = std::collections::hash_map::DefaultHasher::new();
    (path, meta.len(), meta.mtime(), meta.mtime_nsec(), target).hash(&mut h);
    Some(h.finish())
}

fn pack_get(key: u64) -> Option<Vec<u8>> {
    use std::os::unix::fs::FileExt;
    let (file, off, n) = with_pack(|p| {
        let (off, n) = *p.index.get(&key)?;
        Some((p.file.try_clone().ok()?, off, n))
    })?;
    let mut data = vec![0u8; n as usize];
    file.read_exact_at(&mut data, off).ok()?;
    Some(data)
}

fn pack_put(key: u64, data: &[u8]) {
    use std::os::unix::fs::FileExt;
    let _ = with_pack(|p| {
        if p.len + 12 + data.len() as u64 > COVER_PACK_MAX {
            p.file.set_len(0).ok()?;
            if let Some(idx) = p.index_file.as_ref() {
                let _ = idx.set_len(0);
            }
            p.index_file_len = 0;
            p.index.clear();
            p.len = 0;
        }
        let mut rec = Vec::with_capacity(12 + data.len());
        rec.extend_from_slice(&key.to_le_bytes());
        rec.extend_from_slice(&(data.len() as u32).to_le_bytes());
        rec.extend_from_slice(data);
        p.file.write_all_at(&rec, p.len).ok()?;
        if let Some(idx) = p.index_file.as_ref() {
            let _ = idx.write_all_at(&index_record(key, p.len + 12, data.len() as u32), p.index_file_len);
            p.index_file_len += COVER_INDEX_RECORD as u64;
        }
        p.index.insert(key, (p.len + 12, data.len() as u32));
        p.len += rec.len() as u64;
        Some(())
    });
}

/* JPEG when the scaled cover is opaque (~25 KB for 300 rows, decodes
 * faster), PNG otherwise. */
fn encode_cover(small: &image::RgbaImage) -> Option<Vec<u8>> {
    use image::ImageEncoder;
    let mut out = Vec::new();
    if small.pixels().all(|p| p.0[3] == 255) {
        let rgb = image::DynamicImage::ImageRgba8(small.clone()).into_rgb8();
        image::codecs::jpeg::JpegEncoder::new_with_quality(&mut out, 90)
            .write_image(rgb.as_raw(), rgb.width(), rgb.height(), image::ExtendedColorType::Rgb8)
            .ok()?;
    } else {
        image::codecs::png::PngEncoder::new(&mut out)
            .write_image(small.as_raw(), small.width(), small.height(), image::ExtendedColorType::Rgba8)
            .ok()?;
    }
    Some(out)
}

fn rgba_image(img: image::RgbaImage) -> Image {
    let buf = SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(img.as_raw(), img.width(), img.height());
    Image::from_rgba8(buf)
}

/* The cover at most `target` rows high: the packed copy, else the original
 * decoded, scaled (area average) and packed for the next time. */
/* An app icon from another project (PortMaster's 300x300 icon holds its
 * 170x170 picture off centre): asked with this suffix, its transparent
 * margins go and the picture is centred in a square. */
const TRIM_SUFFIX: &str = "#trim";

fn trim_transparent(src: image::DynamicImage) -> image::DynamicImage {
    let rgba = src.to_rgba8();
    let (w, h) = rgba.dimensions();
    let (mut x0, mut y0, mut x1, mut y1) = (w, h, 0u32, 0u32);
    for (x, y, p) in rgba.enumerate_pixels() {
        if p[3] > 8 {
            x0 = x0.min(x);
            y0 = y0.min(y);
            x1 = x1.max(x);
            y1 = y1.max(y);
        }
    }
    if x0 > x1 || y0 > y1 {
        return src;
    }
    let (cw, ch) = (x1 - x0 + 1, y1 - y0 + 1);
    let side = cw.max(ch);
    let mut out = image::RgbaImage::new(side, side);
    let crop = image::imageops::crop_imm(&rgba, x0, y0, cw, ch).to_image();
    image::imageops::overlay(&mut out, &crop, ((side - cw) / 2) as i64, ((side - ch) / 2) as i64);
    image::DynamicImage::ImageRgba8(out)
}

fn load_cover_scaled(path: &str, target: u32) -> Option<Image> {
    let key = cover_pack_key(path, target);
    if let Some(data) = key.and_then(pack_get) {
        if let Ok(img) = image::load_from_memory(&data) {
            return Some(rgba_image(img.into_rgba8()));
        }
    }
    let (file, trim) = match path.strip_suffix(TRIM_SUFFIX) {
        Some(file) => (file, true),
        None => (path, false),
    };
    let mut reader = image::ImageReader::open(file).ok()?.with_guessed_format().ok()?;
    let mut limits = image::Limits::default();
    limits.max_alloc = Some(96 << 20);
    reader.limits(limits);
    let src = reader.decode().ok()?;
    let src = if trim { trim_transparent(src) } else { src };
    let (w, h) = (src.width(), src.height());
    if w == 0 || h == 0 {
        return None;
    }
    let small = if h > target {
        let ow = ((w as f32 * target as f32 / h as f32).round() as u32).max(1);
        src.thumbnail_exact(ow, target)
    } else {
        src
    }
    .into_rgba8();
    if let (Some(k), Some(data)) = (key, encode_cover(&small)) {
        pack_put(k, &data);
    }
    Some(rgba_image(small))
}

/* Boot (main.rs): Home has its first library snapshot and no cover it
 * asked for is still being decoded, so the first picture has its covers. */
pub fn home_covers_settled() -> bool {
    SNAPSHOT_SEEN.load(Ordering::SeqCst)
        && STATE.with(|st| !st.borrow().covers.values().any(|c| matches!(c, CoverState::Loading)))
}

/* Warm start: the covers one sees first are there (the first games of
 * Recently Played; the rows below and what is off screen come after). */
pub fn first_covers_ready(ui: &HomeWindow) -> bool {
    let target = cover_target(ui, false);
    SNAPSHOT_SEEN.load(Ordering::SeqCst)
        && STATE.with(|st| {
            let st = st.borrow();
            st.snap.recent.iter().take(FIRST_COVERS).all(|g| !matches!(st.covers.get(&cover_key(&g.cover, target)), Some(CoverState::Loading)))
        })
}

/* ---- The first covers of Recently Played, ready to draw, beside the kept
 * library (warm.rs): USERDATA is slow to answer at start (a big exFAT, its
 * folders, the pack's index), these are one short read from STATE. ---- */

const FIRST_COVERS: usize = 4;
const KEPT_MAGIC: &[u8; 8] = b"nuubcov1";

#[derive(Clone, PartialEq, Debug)]
struct KeptCover { key: String, stamp: Option<CoverStamp>, aspect: f32, width: u32, height: u32, pixels: Vec<u8> }

fn pack_kept(covers: &[KeptCover]) -> Vec<u8> {
    let mut out = KEPT_MAGIC.to_vec();
    for c in covers {
        out.extend((c.key.len() as u32).to_le_bytes());
        out.extend(c.key.as_bytes());
        out.push(c.stamp.is_some() as u8);
        let (size, s, ns) = c.stamp.unwrap_or_default();
        out.extend(size.to_le_bytes());
        out.extend(s.to_le_bytes());
        out.extend(ns.to_le_bytes());
        out.extend(c.aspect.to_le_bytes());
        out.extend(c.width.to_le_bytes());
        out.extend(c.height.to_le_bytes());
        out.extend(&c.pixels);
    }
    out
}

/* Whole covers only: a file cut short or of another kind gives fewer or none. */
fn unpack_kept(data: &[u8]) -> Vec<KeptCover> {
    fn take<'a>(data: &mut &'a [u8], n: usize) -> Option<&'a [u8]> {
        if n > data.len() { return None; }
        let (a, b) = data.split_at(n);
        *data = b;
        Some(a)
    }
    fn one(d: &mut &[u8]) -> Option<KeptCover> {
        let u = |d: &mut &[u8]| Some(u32::from_le_bytes(take(d, 4)?.try_into().ok()?));
        let n = u(d)? as usize;
        let key = String::from_utf8(take(d, n)?.to_vec()).ok()?;
        let has = take(d, 1)?[0] != 0;
        let size = u64::from_le_bytes(take(d, 8)?.try_into().ok()?);
        let s = i64::from_le_bytes(take(d, 8)?.try_into().ok()?);
        let ns = i64::from_le_bytes(take(d, 8)?.try_into().ok()?);
        let aspect = f32::from_le_bytes(take(d, 4)?.try_into().ok()?);
        let (width, height) = (u(d)?, u(d)?);
        if width == 0 || height == 0 || width > 4096 || height > 4096 || !aspect.is_finite() { return None; }
        let pixels = take(d, width as usize * height as usize * 4)?.to_vec();
        Some(KeptCover { key, stamp: has.then_some((size, s, ns)), aspect, width, height, pixels })
    }
    let Some(mut rest) = data.strip_prefix(KEPT_MAGIC) else { return Vec::new() };
    let mut out = Vec::new();
    while let Some(c) = one(&mut rest) { out.push(c); }
    out
}

type KeptReader = thread::JoinHandle<(String, Vec<KeptCover>)>;
static KEPT_READER: Mutex<Option<KeptReader>> = Mutex::new(None);
thread_local! {
    /* What the file holds: (key, stamp), and the wait before it is written. */
    static KEPT: RefCell<Vec<(String, Option<CoverStamp>)>> = const { RefCell::new(Vec::new()) };
    static KEPT_TIMER: slint::Timer = slint::Timer::default();
}
/* The start has better things to read and write. Later soon: who turns the
 * console off right after a game found the old ones at the next start, 0.5 s
 * slower (2026-12-29). */
fn kept_wait(up: Duration) -> Duration { if up < Duration::from_secs(20) { Duration::from_secs(8) } else { Duration::from_secs(1) } }

/* What to keep of the first covers, None while one is still to come: half of
 * them in the file cost the next start as much as none. */
fn whole<T>(first: impl Iterator<Item = Option<Option<T>>>) -> Option<Vec<T>> {
    Some(first.collect::<Option<Vec<_>>>()?.into_iter().flatten().collect())
}

/* First thing in main(): read while the display opens. */
pub fn read_first_covers() {
    let user = crate::warm::signed_in();
    let Some(file) = crate::warm::covers_file(&user) else { return };
    *KEPT_READER.lock().unwrap() = Some(thread::spawn(move || (user, unpack_kept(&std::fs::read(file).unwrap_or_default()))));
}

/* As if just decoded; the live library looks at their files (drop_changed_covers). */
fn use_first_covers(user: &str) {
    let Some(reader) = KEPT_READER.lock().unwrap().take() else { return };
    let Ok((of, covers)) = reader.join() else { return };
    if of != user { return; }
    KEPT.with(|k| *k.borrow_mut() = covers.iter().map(|c| (c.key.clone(), c.stamp)).collect());
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        for c in covers {
            let pixels = SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(&c.pixels, c.width, c.height);
            st.lru.push_back(c.key.clone());
            st.covers.insert(c.key, CoverState::Ready(Image::from_rgba8_premultiplied(pixels), c.aspect, c.stamp));
        }
    });
}

/* Written some seconds later, only when they are others than in the file. */
fn keep_first_covers(ui: &HomeWindow) {
    if !crate::warm::on() { return; }
    KEPT_TIMER.with(|t| {
        if t.running() { return; }
        let weak = ui.as_weak();
        static START: OnceLock<std::time::Instant> = OnceLock::new();
        t.start(slint::TimerMode::SingleShot, kept_wait(START.get_or_init(std::time::Instant::now).elapsed()), move || {
            if let Some(ui) = weak.upgrade() { write_first_covers(&ui); }
        });
    });
}

fn write_first_covers(ui: &HomeWindow) {
    if COVERS_LENT.load(Ordering::SeqCst) { return; } // a game has their memory: Home asks again after it
    let target = cover_target(ui, false);
    let covers = STATE.with(|st| {
        let st = st.borrow();
        whole(st.snap.recent.iter().take(FIRST_COVERS).filter(|g| !g.cover.is_empty()).map(|g| {
            let key = cover_key(&g.cover, target);
            match st.covers.get(&key)? {
                CoverState::Ready(img, aspect, stamp) => Some(img.to_rgba8_premultiplied().map(|p| KeptCover { key, stamp: *stamp,
                    aspect: *aspect, width: p.width(), height: p.height(), pixels: p.as_bytes().to_vec() })),
                CoverState::Failed => Some(None),
                CoverState::Loading => None,
            }
        }))
    });
    /* Its arrival asks again (cover_arrived). */
    let Some(covers) = covers else { return };
    let now: Vec<_> = covers.iter().map(|c| (c.key.clone(), c.stamp)).collect();
    if covers.is_empty() || KEPT.with(|k| *k.borrow() == now) { return; }
    let Some(file) = crate::warm::covers_file(ui.get_active_user_id().as_str()) else { return };
    KEPT.with(|k| *k.borrow_mut() = now);
    thread::spawn(move || {
        let tmp = file.with_extension("tmp");
        if std::fs::write(&tmp, pack_kept(&covers)).and_then(|_| std::fs::rename(&tmp, &file)).is_err() {
            let _ = std::fs::remove_file(&tmp);
        }
    });
}

#[cfg(test)]
mod kept_tests {
    use super::*;
    #[test]
    fn only_whole_and_soon() {
        assert_eq!(whole([Some(Some(1)), None, Some(Some(3))].into_iter()), None); // one still loading
        assert_eq!(whole([Some(Some(1)), Some(None), Some(Some(3))].into_iter()), Some(vec![1, 3])); // one has no picture
        assert_eq!(kept_wait(Duration::from_secs(5)), Duration::from_secs(8));
        assert_eq!(kept_wait(Duration::from_secs(60)), Duration::from_secs(1));
    }
    #[test]
    fn kept_covers_come_back() {
        let a = KeptCover { key: "/c/à.png@320r1".into(), stamp: Some((7, -1, 9)), aspect: 0.7, width: 2, height: 1, pixels: vec![1, 2, 3, 4, 5, 6, 7, 8] };
        let b = KeptCover { stamp: None, key: "b".into(), ..a.clone() };
        let file = pack_kept(&[a.clone(), b.clone()]);
        assert_eq!(unpack_kept(&file), [a.clone(), b]);
        assert_eq!(unpack_kept(&file[..file.len() - 1]), [a]); // cut short: the whole ones
        assert!(unpack_kept(b"another file").is_empty());
        assert!(unpack_kept(&[]).is_empty());
        let mut huge = KEPT_MAGIC.to_vec();
        huge.extend([0xff; 60]);
        assert!(unpack_kept(&huge).is_empty());
    }
}

pub fn start_cover_loader(ui: &HomeWindow) {
    let (tx, rx) = mpsc::channel::<(String, u32, f32)>();
    let _ = COVER_QUEUE.set(Mutex::new(tx));
    let rx = std::sync::Arc::new(Mutex::new(rx));
    for _ in 0..COVER_DECODERS {
        spawn_cover_decoder(ui, rx.clone());
    }
}

fn spawn_cover_decoder(ui: &HomeWindow, rx: std::sync::Arc<Mutex<mpsc::Receiver<(String, u32, f32)>>>) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        loop {
            let Ok((path, target, radius)) = rx.lock().unwrap().recv() else { break };
            crate::warm::storage();
            let key = cover_key(&path, target);
            if !cover_still_wanted(&key) {
                continue;
            }
            let stamp = cover_stamp(&path);
            let img = load_cover_scaled(&path, target);
            let shaped = img.as_ref().and_then(|i| shape_cover(i, target, radius));
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                let Some(ui) = weak.upgrade() else { return };
                let accepted = STATE.with(|st| {
                    let mut st = st.borrow_mut();
                    /* Cancelled while decoding: the UI no longer wants it. */
                    if !matches!(st.covers.get(&key), Some(CoverState::Loading)) {
                        return false;
                    }
                    cover_wanted(&key, false);
                    if let Some((_, aspect)) = &shaped {
                        if st.snap.recent.iter().any(|g| g.cover == path) {
                            st.recent_shapes.insert(path.clone(), *aspect);
                        }
                    }
                    let entry = match shaped {
                        Some((buf, aspect)) => CoverState::Ready(Image::from_rgba8_premultiplied(buf), aspect, stamp),
                        None => CoverState::Failed,
                    };
                    st.covers.insert(key.clone(), entry);
                    st.lru.retain(|k| k != &key);
                    st.lru.push_back(key);
                    true
                });
                if accepted {
                    cover_arrived(&ui, &path);
                }
            });
        }
    });
}

/* Cached cover or None; queues a decode the first time a path is seen. */
fn request_cover(ui: &HomeWindow, path: &str, small: bool) -> Option<(Image, f32)> {
    if path.is_empty() || COVERS_LENT.load(Ordering::SeqCst) {
        return None;
    }
    let target = cover_target(ui, small);
    let key = cover_key(path, target);
    let scale = ui.window().scale_factor();
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        match st.covers.get(&key) {
            Some(CoverState::Ready(img, aspect, _)) => {
                let out = Some((img.clone(), *aspect));
                st.lru.retain(|k| k != &key);
                st.lru.push_back(key);
                out
            }
            Some(CoverState::Loading) | Some(CoverState::Failed) => None,
            None => {
                cover_wanted(&key, true);
                st.covers.insert(key, CoverState::Loading);
                let radius = crate::themes::cover_radius(scale, target, 0.06);
                if let Some(q) = COVER_QUEUE.get() {
                    let _ = q.lock().unwrap().send((path.to_owned(), target, radius));
                }
                None
            }
        }
    })
}

/* Forget a grid cover still queued or decoding (it left the grid window);
 * a later request queues it again. */
fn cancel_cover(ui: &HomeWindow, path: &str) {
    if path.is_empty() {
        return;
    }
    let key = cover_key(path, cover_target(ui, false));
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        if matches!(st.covers.get(&key), Some(CoverState::Loading)) {
            st.covers.remove(&key);
            cover_wanted(&key, false);
        }
    });
}

/* Drop decoded covers beyond the cache limit, oldest first, except the
 * ones currently on screen. */
fn trim_cover_cache(keep: &HashSet<String>) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        let mut scan = st.lru.len();
        let size = |c: Option<&CoverState>| match c {
            Some(CoverState::Ready(img, ..)) => (img.size().width * img.size().height * 4) as usize,
            _ => 0,
        };
        let mut bytes: usize = st.covers.values().map(|c| size(Some(c))).sum();
        while (st.lru.len() > COVER_CACHE_LIMIT || bytes > cover_cache_bytes()) && scan > 0 {
            scan -= 1;
            let Some(key) = st.lru.pop_front() else { break };
            if keep.contains(&key) {
                st.lru.push_back(key);
                continue;
            }
            bytes -= size(st.covers.get(&key));
            st.covers.remove(&key);
        }
    });
}

/* ---------------------------------------------------------------- */
/* Models                                                           */
/* ---------------------------------------------------------------- */

fn system_lookup(snap: &LibSnapshot, id: &str) -> (String, f32, Color) {
    snap.systems
        .iter()
        .find(|s| s.id == id)
        .map(|s| (s.name.clone(), s.aspect, parse_color(&s.color)))
        .unwrap_or_else(|| (id.to_uppercase(), 1.0, parse_color("#2a3140")))
}

fn game_card(ui: &HomeWindow, snap: &LibSnapshot, g: &LibGame, load: bool) -> HomeCard {
    if g.id == SPLORE_GAME_ID {
        let cover = if load { request_cover(ui, &g.cover, false) } else { None };
        let (system_name, _, accent) = system_lookup(snap, &g.system);
        return HomeCard {
            key: "pico8_splore".into(),
            kind: KIND_APP,
            title: tr(ui, 1577, "PICO-8 Splore").into(),
            detail: system_name.clone().into(),
            system_name: system_name.into(),
            cover_path: g.cover.clone().into(),
            has_cover: cover.is_some(),
            cover: cover.map(|(i, _)| i).unwrap_or_default(),
            aspect: g.aspect,
            accent,
            available: true,
            ..Default::default()
        };
    }
    SD2_GAMES.with(|s| {
        let mut s = s.borrow_mut();
        if g.on_sd2 { s.insert(g.id.clone()); } else { s.remove(&g.id); }
    });
    let (system_name, system_aspect, accent) = system_lookup(snap, &g.system);
    let cover = if load { request_cover(ui, &g.cover, false) } else { None };
    let aspect = match &cover {
        Some((_, a)) => a.clamp(0.5, 1.8),
        None => if let Some(a) = lent_shape(ui, &g.cover) { a.clamp(0.5, 1.8) } else if g.aspect > 0.0 { g.aspect } else { system_aspect },
    };
    /* A theme may give every game card one shape (game_card.aspect). */
    let aspect = crate::themes::card_aspect().unwrap_or(aspect);
    HomeCard {
        key: g.id.clone().into(),
        kind: KIND_GAME,
        title: g.title.clone().into(),
        detail: game_detail(ui, g, &system_name).into(),
        /* The chip says only when ("Today"), user request 2026-10-10. */
        last_played: if g.last > 0 { capitalized(&last_played_day(ui, g.last)) } else { tr(ui, 405, "Never played") }.into(),
        play_time: if g.last > 0 && g.time > 0 { duration_label(ui, g.time) } else { String::new() }.into(),
        system_name: system_name.into(),
        cover_path: g.cover.clone().into(),
        has_cover: cover.is_some(),
        cover: cover.map(|(i, _)| i).unwrap_or_default(),
        aspect,
        x_units: 0.0,
        accent,
        available: g.available,
        tag1: g.tags.first().map(|t| tag_label(ui, t)).unwrap_or_default().into(),
        tag1_color: g.tags.first().map(|t| tag_color(t)).unwrap_or_default(),
        tag2: g.tags.get(1).map(|t| tag_label(ui, t)).unwrap_or_default().into(),
        tag2_color: g.tags.get(1).map(|t| tag_color(t)).unwrap_or_default(),
        focused: false,
        ..Default::default()
    }
}

thread_local! {
    /* Games of the snapshot on screen that live on the games card. */
    static SD2_GAMES: RefCell<std::collections::HashSet<String>> = RefCell::new(Default::default());
}

/* "Insert the SD2 card…" for a missing games-card game, else the usual. */
fn unavailable_text(ui: &HomeWindow, id: &str) -> String {
    if SD2_GAMES.with(|s| s.borrow().contains(id)) {
        tr(ui, 974, "Insert the SD2 card with this game")
    } else {
        tr(ui, 434, "This game is not available")
    }
}

/* Previews a card draws (HomeCard has a fourth, nothing shows it). */
const PREVIEWS: usize = 3;

/* Home rows keep the covers of the cards around their focus only: the ones
 * on screen, on both sides and round the ends (Wrap Around Rows). The rest
 * comes from the cover pack when the focus gets near. A theme's own lists
 * have their own focus: they get them all. */
fn row_span(ui: &HomeWindow, row: i32) -> i32 {
    if row == ROW_APPS {
        return i32::MAX;
    }
    if crate::themelists::active() {
        return crate::themelists::row_window(bind_of(row)).1;
    }
    let (height, aspect) = if row == ROW_RECENT { (1.0, 0.66) } else { (0.5, SHELF_ASPECT) };
    let card = (ui.get_home_cover_h() * height * aspect).max(1.0);
    let width = ui.window().size().width as f32 / ui.window().scale_factor();
    (width / card).ceil().clamp(2.0, 12.0) as i32
}

/* What a theme's list of this row is bound to. */
fn bind_of(row: i32) -> &'static str {
    match row {
        ROW_RECENT => "recent",
        ROW_SYSTEMS => "systems",
        ROW_COLLECTIONS => "collections",
        _ => "apps",
    }
}

/* Cover previews a card of this row shows: nuubOS's tiles three, a theme's
 * lists what they draw. With a theme's Home every system had its three
 * decoded, seen or not (15 MB, 2026-12-26). */
fn row_previews(row: i32) -> usize {
    if crate::themelists::active() { crate::themelists::row_window(bind_of(row)).2 } else { PREVIEWS }
}

/* The focus moved in one of the theme's lists: covers near it. */
pub(crate) fn refresh_theme_rows(ui: &HomeWindow) {
    for row in [ROW_RECENT, ROW_SYSTEMS, ROW_COLLECTIONS] { refresh_home_row(ui, row); }
}

/* Another theme cuts covers to another shape: the old ones go at once, from
 * the cards too, before the new ones come. */
pub(crate) fn drop_covers(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        for key in st.covers.keys() { cover_wanted(key, false); }
        st.covers.clear();
        st.lru.clear();
    });
    for model in [ui.get_home_recent(), ui.get_home_systems(), ui.get_home_collections(), ui.get_home_apps()] {
        for i in 0..model.row_count() {
            let Some(c) = model.row_data(i) else { continue };
            if c.has_cover || c.previews > 0 {
                model.set_row_data(i, HomeCard {
                    cover: Default::default(), p0: Default::default(), p1: Default::default(), p2: Default::default(),
                    has_cover: false, previews: 0, ..c
                });
            }
        }
    }
}

fn row_index(ui: &HomeWindow, row: i32) -> i32 {
    if row != ROW_APPS && crate::themelists::active() {
        return crate::themelists::row_window(bind_of(row)).0;
    }
    match row {
        ROW_RECENT => ui.get_home_recent_index(),
        ROW_SYSTEMS => ui.get_home_systems_index(),
        ROW_COLLECTIONS => ui.get_home_collections_index(),
        _ => ui.get_home_apps_index(),
    }
}

fn near(at: usize, index: i32, count: usize, span: i32) -> bool {
    let away = (at as i32 - index).abs();
    away.min(count as i32 - away) <= span
}

/* The focus moved along a row: covers entering its window are asked for,
 * the ones that left are let go. Only the cards that change are written. */
fn refresh_home_row(ui: &HomeWindow, row: i32) {
    let span = row_span(ui, row);
    let index = row_index(ui, row);
    let model = match row {
        ROW_RECENT => ui.get_home_recent(),
        ROW_SYSTEMS => ui.get_home_systems(),
        ROW_COLLECTIONS => ui.get_home_collections(),
        _ => ui.get_home_apps(),
    };
    let count = model.row_count();
    for i in 0..count {
        let Some(card) = model.row_data(i) else { continue };
        let inside = near(i, index, count, span);
        if row == ROW_RECENT {
            /* PICO-8 Splore's tile keeps its picture. */
            if card.kind != KIND_GAME { continue; }
            if inside && !card.has_cover {
                let card = with_cover(ui, card);
                if card.has_cover { model.set_row_data(i, card); }
            } else if !inside && card.has_cover {
                model.set_row_data(i, HomeCard { cover: Default::default(), has_cover: false, ..card });
            }
        } else if row == ROW_SYSTEMS || row == ROW_COLLECTIONS {
            let paths = STATE.with(|st| {
                let st = st.borrow();
                let paths = if row == ROW_SYSTEMS { st.snap.systems.get(i).map(|s| &s.previews) } else { st.snap.collections.get(i).map(|c| &c.previews) };
                paths.map(|p| p[..p.len().min(row_previews(row))].to_vec()).unwrap_or_default()
            });
            let before = (card.previews, card.has_cover);
            let mut card = card;
            if (inside && (card.previews as usize) < paths.len()) || (!inside && card.previews > 0) {
                card = with_previews(ui, card, if inside { &paths } else { &[] });
            }
            /* A system's icon. */
            if inside && !card.has_cover {
                if let Some((icon, _)) = request_cover(ui, card.cover_path.as_str(), true) {
                    card.cover = icon;
                    card.has_cover = true;
                }
            } else if !inside && card.has_cover {
                card.cover = Default::default();
                card.has_cover = false;
            }
            if (card.previews, card.has_cover) != before { model.set_row_data(i, card); }
        }
    }
}

/* Cover previews of a system or collection card (small decode). */
fn with_previews(ui: &HomeWindow, mut card: HomeCard, paths: &[String]) -> HomeCard {
    let mut images: Vec<Image> = Vec::new();
    for p in paths.iter().take(PREVIEWS) {
        if let Some((img, _)) = request_cover(ui, p, true) {
            images.push(img);
        }
    }
    card.previews = images.len() as i32;
    let mut it = images.into_iter();
    card.p0 = it.next().unwrap_or_default();
    card.p1 = it.next().unwrap_or_default();
    card.p2 = it.next().unwrap_or_default();
    card
}

fn longest_word(title: &str) -> String {
    title.split_whitespace().max_by_key(|w| w.chars().count()).unwrap_or("").to_string()
}

fn with_x_units(mut cards: Vec<HomeCard>) -> Vec<HomeCard> {
    let mut units = 0.0;
    for c in cards.iter_mut() {
        c.title_word = longest_word(&c.title).into();
        c.x_units = units;
        units += c.aspect;
    }
    cards
}

/* Same card for the UI. Images are compared by size, not pixels (comparing
 * pixel buffers would memcmp every cover): a cover or preview that loads,
 * unloads or is decoded at another size changes `has_cover`/`previews` or
 * its size. */
fn same_card(a: &HomeCard, b: &HomeCard) -> bool {
    let bare = |c: &HomeCard| HomeCard {
        cover: Default::default(),
        p0: Default::default(),
        p1: Default::default(),
        p2: Default::default(),
        ..c.clone()
    };
    bare(a) == bare(b)
        && a.cover.size() == b.cover.size()
        && a.p0.size() == b.p0.size()
        && a.p1.size() == b.p1.size()
        && a.p2.size() == b.p2.size()
}

fn set_model(current: ModelRc<HomeCard>, cards: Vec<HomeCard>) -> Option<ModelRc<HomeCard>> {
    /* Same length: update rows in place so Slint keeps item state, and only
     * the rows that changed: every set_row_data re-renders that card's cached
     * layer, and every decoded cover rebuilds Home (cover_arrived), which
     * re-rendered all the cards of every row while a strip filled in. Focus
     * is kept here; sync_focus() owns it. */
    if current.row_count() == cards.len() {
        for (i, mut c) in cards.into_iter().enumerate() {
            if let Some(cur) = current.row_data(i) {
                c.focused = cur.focused;
                if same_card(&cur, &c) {
                    continue;
                }
            }
            current.set_row_data(i, c);
        }
        return None;
    }
    Some(ModelRc::from(Rc::new(VecModel::from(cards))))
}

fn build_home(ui: &HomeWindow) {
    let snap = STATE.with(|st| st.borrow().snap.clone());

    /* Which cards of a row get their covers (refresh_home_row). */
    let window = |row: i32, count: usize| {
        let (span, index) = (row_span(ui, row), row_index(ui, row).clamp(0, (count as i32 - 1).max(0)));
        move |i: usize| near(i, index, count, span)
    };
    let inside = window(ROW_RECENT, snap.recent.len());
    let recent = with_x_units(snap.recent.iter().enumerate().map(|(i, g)| game_card(ui, &snap, g, inside(i) || g.id == SPLORE_GAME_ID)).collect());

    /* As refresh_home_row counts them: Applications' tile at the end. */
    let inside = window(ROW_SYSTEMS, snap.systems.len() + usize::from(!home_rows().contains(&ROW_APPS)));

    let systems = with_x_units(
        snap.systems
            .iter()
            .enumerate()
            .map(|(i, s)| {
                let icon = if inside(i) { request_cover(ui, &s.icon, true) } else { None };
                with_previews(ui, HomeCard {
                    key: s.id.clone().into(),
                    kind: KIND_SYSTEM,
                    title: s.name.clone().into(),
                    detail: system_count_label(ui, &s.id, s.count).into(),
                    cover_path: s.icon.clone().into(),
                    has_cover: icon.is_some(),
                    cover: icon.map(|(i, _)| i).unwrap_or_default(),
                    aspect: SHELF_ASPECT,
                    accent: parse_color(&s.color),
                    available: true,
                    has_logo: crate::themes::system_logo(&s.id).is_some(),
                    logo: crate::themes::system_logo(&s.id).unwrap_or_default(),
                    ..Default::default()
                }, if inside(i) { &s.previews[..s.previews.len().min(row_previews(ROW_SYSTEMS))] } else { &[] })
            })
            .collect(),
    );
    let inside = window(ROW_COLLECTIONS, snap.collections.len() + usize::from(!snap.user.is_empty()));
    let mut collections: Vec<HomeCard> = snap
        .collections
        .iter()
        .enumerate()
        .map(|(i, c)| {
            with_previews(ui, HomeCard {
                key: c.id.clone().into(),
                kind: KIND_COLLECTION,
                title: c.name.clone().into(),
                detail: count_label(ui, c.count).into(),
                aspect: SHELF_ASPECT,
                accent: parse_color("#2d3f66"),
                available: true,
                ..Default::default()
            }, if inside(i) { &c.previews[..c.previews.len().min(row_previews(ROW_COLLECTIONS))] } else { &[] })
        })
        .collect();
    /* The row always ends with New Collection: never empty. */
    if !snap.user.is_empty() {
        collections.push(HomeCard {
            key: "new".into(),
            kind: KIND_NEW_COLLECTION,
            title: tr(ui, 538, "New Collection").into(),
            aspect: SHELF_ASPECT,
            available: true,
            ..Default::default()
        });
    }
    let collections = with_x_units(collections);

    let apps = with_x_units(
        snap.apps
            .iter()
            .map(|a| {
                /* Icons outside /usr/share (PortMaster's) may carry
                 * transparent margins. */
                let icon_path = if a.icon.starts_with("/usr/") { a.icon.clone() } else { format!("{}{TRIM_SUFFIX}", a.icon) };
                let icon = request_cover(ui, &icon_path, true);
                HomeCard {
                    key: a.id.clone().into(),
                    kind: KIND_APP,
                    /* Built-in nuubOS applications have localized names. */
                    title: match a.id.as_str() {
                        "files" => tr(ui, 609, "Files").into(),
                        "media" => tr(ui, 665, "Media").into(),
                        "web" => tr(ui, 678, "Web").into(),
                        "netplay" => tr(ui, 1239, "Netplay").into(),
                        "portmaster" => tr(ui, 1358, "PortMaster").into(),
                        "terminal" => tr(ui, 1384, "Terminal").into(),
                        "pico8_splore" => tr(ui, 1577, "PICO-8 Splore").into(),
                        _ => a.name.clone().into(),
                    },
                    cover_path: icon_path.clone().into(),
                    full_icon: icon_path.ends_with(TRIM_SUFFIX),
                    has_cover: icon.is_some(),
                    cover: icon.map(|(i, _)| i).unwrap_or_default(),
                    aspect: APP_ASPECT,
                    accent: parse_color("#1a1d22"),
                    available: true,
                    ..Default::default()
                }
            })
            .collect(),
    );

    /* A theme that keeps the applications in a submenu: one tile at the
     * end of Systems opens their page. */
    let systems = if home_rows().contains(&ROW_APPS) {
        systems
    } else {
        let mut v = systems;
        v.push(HomeCard {
            key: APPS_TILE.into(),
            kind: KIND_APP,
            title: tr(ui, 135, "Applications").into(),
            aspect: SHELF_ASPECT,
            available: true,
            ..Default::default()
        });
        with_x_units(v)
    };
    let counts = [recent.len() as i32, systems.len() as i32, collections.len() as i32, apps.len() as i32];
    /* A newly played game becomes the first recent: focus it, and bring the
     * focus back to Recently Played when that row appears. */
    let old_recent = ui.get_home_recent();
    let old_first = old_recent.row_data(0).map(|c| c.key);
    let new_first = recent.first().map(|c| c.key.clone());
    if old_first != new_first && new_first.is_some() {
        ui.set_home_recent_index(0);
        if old_recent.row_count() == 0 && home_rows().contains(&ROW_RECENT) && !APPS_PAGE.with(|p| p.get()) {
            ui.set_home_row(ROW_RECENT);
        }
    }
    if let Some(m) = set_model(ui.get_home_recent(), recent) {
        ui.set_home_recent(m);
    }
    if let Some(m) = set_model(ui.get_home_systems(), systems) {
        ui.set_home_systems(m);
    }
    if let Some(m) = set_model(ui.get_home_collections(), collections) {
        ui.set_home_collections(m);
    }
    if let Some(m) = set_model(ui.get_home_apps(), apps) {
        ui.set_home_apps(m);
    }
    ui.set_home_recent_index(ui.get_home_recent_index().clamp(0, (counts[0] - 1).max(0)));
    ui.set_home_systems_index(ui.get_home_systems_index().clamp(0, (counts[1] - 1).max(0)));
    ui.set_home_collections_index(ui.get_home_collections_index().clamp(0, (counts[2] - 1).max(0)));
    ui.set_home_apps_index(ui.get_home_apps_index().clamp(0, (counts[3] - 1).max(0)));
    ui.set_library_scanning(snap.scanning);
    ui.set_library_scan_told(scan_told(snap.scanning, crate::gameui::scan_asked(), snap.systems.is_empty()));
    sync_focus(ui);
    /* The focus may have moved just above (a new first game). */
    for row in [ROW_RECENT, ROW_SYSTEMS, ROW_COLLECTIONS] { refresh_home_row(ui, row); }
    crate::themelists::refresh(ui);
}

/// "Searching for games" on Home: only for somebody who waits for it. Every
/// start looks for new files, and said so for a moment (2026-12-26).
fn scan_told(scanning: bool, asked: bool, empty: bool) -> bool {
    scanning && (asked || empty)
}

/* Card focus lives in the models (HomeCard.focused) and changes only on
 * the cards it moves between: Slint marks every binding on a shared index
 * dirty when it changes, and with it every cached card layer that read it
 * (18-22 layer re-renders per row change, a missed frame on each move). */
/* The system on screen for the theme's per-system background: an open
 * system's games, else a focused system card on Home. */
pub fn follow_background(ui: &HomeWindow) {
    let (sys, _) = system_on_screen(ui);
    crate::themes::background_system(ui, &sys);
}

/* The system on screen (id, name): an open system's games, else a
 * focused system card on Home; ("", "") elsewhere. The Theme Studio
 * offers its own pictures for it (studio.rs). */
pub fn system_on_screen(ui: &HomeWindow) -> (String, String) {
    if ui.get_library_open() {
        let id = STATE.with(|st| st.borrow().grid_scope.strip_prefix("system:").unwrap_or("").to_owned());
        let name = if id.is_empty() { String::new() } else { ui.get_library_title().to_string() };
        return (id, name);
    }
    if ui.get_settings_open() || ui.get_find_open() {
        return (String::new(), String::new());
    }
    let card = if crate::themelists::active() {
        crate::themelists::focused_owner(ui)
    } else if ui.get_home_row() == ROW_SYSTEMS {
        ui.get_home_systems().row_data(ui.get_home_systems_index().max(0) as usize)
    } else {
        None
    };
    card.filter(|c| c.kind == KIND_SYSTEM).map(|c| (c.key.to_string(), c.title.to_string())).unwrap_or_default()
}

fn sync_focus(ui: &HomeWindow) {
    follow_background(ui);
    let row = ui.get_home_row();
    let models = [
        (ui.get_home_recent(), row == ROW_RECENT, ui.get_home_recent_index()),
        (ui.get_home_systems(), row == ROW_SYSTEMS, ui.get_home_systems_index()),
        (ui.get_home_collections(), row == ROW_COLLECTIONS, ui.get_home_collections_index()),
        (ui.get_home_apps(), row == ROW_APPS, ui.get_home_apps_index()),
        (ui.get_find_results(), ui.get_find_zone() == 2, ui.get_find_result_index()),
    ];
    for (model, active, index) in models {
        for i in 0..model.row_count() {
            let want = active && i as i32 == index;
            if let Some(mut card) = model.row_data(i) {
                if card.focused != want {
                    card.focused = want;
                    model.set_row_data(i, card);
                }
            }
        }
    }
    /* The open list may hold thousands of games: only the card that had the
     * focus and the one that gets it (a new model starts with none). */
    let games = ui.get_library_games();
    let index = ui.get_library_index().max(0) as usize;
    for i in [GRID_FOCUS.with(|f| f.replace(index)), index] {
        if let Some(mut card) = games.row_data(i) {
            if card.focused != (i == index) {
                card.focused = i == index;
                games.set_row_data(i, card);
            }
        }
    }
}

thread_local! {
    /* The open list's focused card and the window its covers were asked for. */
    static GRID_FOCUS: std::cell::Cell<usize> = const { std::cell::Cell::new(0) };
    static GRID_WINDOW: std::cell::Cell<(usize, usize)> = const { std::cell::Cell::new((0, 0)) };
}

/* A new playful message for empty sections, per user session. */
fn pick_empty_variant(ui: &HomeWindow) {
    let nanos = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.subsec_nanos())
        .unwrap_or(0);
    ui.set_home_empty_variant((nanos % 12) as i32);
}

/* Grid rows whose covers should be decoded now. */
fn grid_window(ui: &HomeWindow) -> (usize, usize) {
    if crate::themelists::library_active() {
        return crate::themelists::library_window(ui.get_library_index());
    }
    let cols = ui.get_library_columns().max(1);
    let rows = ui.get_library_visible_rows().max(1);
    let focus_row = ui.get_library_index().max(0) / cols;
    let first = (focus_row - GRID_COVER_MARGIN_ROWS).max(0);
    let last = focus_row + rows + GRID_COVER_MARGIN_ROWS;
    ((first * cols) as usize, ((last + 1) * cols) as usize)
}

fn build_grid(ui: &HomeWindow, reset: bool) {
    let (snap, games) = STATE.with(|st| {
        let st = st.borrow();
        (st.snap.clone(), st.grid.clone())
    });
    let (lo, hi) = grid_window(ui);
    GRID_WINDOW.with(|w| w.set((lo, hi)));
    let cards: Vec<HomeCard> = games
        .iter()
        .enumerate()
        .map(|(i, g)| game_card(ui, &snap, g, i >= lo && i < hi))
        .collect();
    let n = cards.len() as i32;
    if reset {
        ui.set_library_games(ModelRc::from(Rc::new(VecModel::from(cards))));
    } else if let Some(m) = set_model(ui.get_library_games(), cards) {
        ui.set_library_games(m);
    }
    ui.set_library_index(ui.get_library_index().clamp(0, (n - 1).max(0)));
    let all_ports = !games.is_empty() && games.iter().all(|g| g.system == "ports");
    let shown = games.iter().filter(|g| g.id != SPLORE_GAME_ID).count() as i64;
    ui.set_library_detail(system_count_label(ui, if all_ports { "ports" } else { "" }, shown).into());
    ui.set_library_sort_hint(grid_sort_hint(ui).into());
    sync_focus(ui);
    keep_visible_covers(ui);
}

/* Covers on screen (Home rows + grid window) survive cache trimming. */
fn keep_visible_covers(ui: &HomeWindow) {
    let big = cover_target(ui, false);
    let small = cover_target(ui, true);
    let mut keep = HashSet::new();
    let recent = ui.get_home_recent();
    let (span, index, count) = (row_span(ui, ROW_RECENT), ui.get_home_recent_index(), recent.row_count());
    for i in (0..count).filter(|i| near(*i, index, count, span)) {
        if let Some(c) = recent.row_data(i) {
            keep.insert(cover_key(&c.cover_path, big));
        }
    }
    for (row, model) in [(ROW_APPS, ui.get_home_apps()), (ROW_SYSTEMS, ui.get_home_systems())] {
        let (span, index, count) = (row_span(ui, row), row_index(ui, row), model.row_count());
        for i in (0..count).filter(|i| near(*i, index, count, span)) {
            if let Some(c) = model.row_data(i) {
                keep.insert(cover_key(&c.cover_path, small));
            }
        }
    }
    /* Showcase previews (paths from the snapshot) in their rows' windows. */
    let shown = |row: i32, count: usize| {
        let (span, index) = (row_span(ui, row), row_index(ui, row));
        move |i: usize| near(i, index, count, span)
    };
    let systems = shown(ROW_SYSTEMS, ui.get_home_systems().row_count());
    let collections = shown(ROW_COLLECTIONS, ui.get_home_collections().row_count());
    STATE.with(|st| {
        let st = st.borrow();
        for p in st.snap.systems.iter().enumerate().filter(|(i, _)| systems(*i)).flat_map(|(_, s)| s.previews.iter().take(row_previews(ROW_SYSTEMS)))
            .chain(st.snap.collections.iter().enumerate().filter(|(i, _)| collections(*i)).flat_map(|(_, c)| c.previews.iter().take(row_previews(ROW_COLLECTIONS))))
        {
            keep.insert(cover_key(p, small));
        }
    });
    STATE.with(|st| {
        for g in st.borrow().find.iter() {
            keep.insert(cover_key(&g.cover, big));
        }
    });
    /* The theme's Home lists (themelists.rs). */
    for p in crate::themelists::cover_paths() {
        keep.insert(cover_key(&p, big));
    }
    if ui.get_library_open() {
        let (lo, hi) = grid_window(ui);
        let model = ui.get_library_games();
        for i in lo..hi.min(model.row_count()) {
            if let Some(c) = model.row_data(i) {
                keep.insert(cover_key(&c.cover_path, big));
            }
        }
    }
    trim_cover_cache(&keep);
}

thread_local! {
    /* Decoded covers no card shows yet, and the timer that will show them. */
    static ARRIVED: RefCell<Vec<String>> = const { RefCell::new(Vec::new()) };
    static ARRIVED_TIMER: slint::Timer = slint::Timer::default();
}
const ARRIVED_MS: u64 = 40;

/* A decoded cover arrived: the cards are refreshed for all that came within
 * a moment. One by one, a Home with a hundred covers was rebuilt a hundred
 * times at start, 2.5 s without a picture (CubeXX, 2026-12-24). */
fn cover_arrived(ui: &HomeWindow, path: &str) {
    ARRIVED.with(|a| a.borrow_mut().push(path.to_owned()));
    ARRIVED_TIMER.with(|t| {
        if t.running() { return; }
        let weak = ui.as_weak();
        t.start(slint::TimerMode::SingleShot, Duration::from_millis(ARRIVED_MS), move || {
            if let Some(ui) = weak.upgrade() { show_arrived_covers(&ui); }
        });
    });
}

/* Home rows are rebuilt (their x-units depend on the cover shape); grid rows
 * change in place. */
pub fn show_arrived_covers(ui: &HomeWindow) {
    let paths: HashSet<String> = ARRIVED.with(|a| a.borrow_mut().drain(..).collect());
    if paths.is_empty() { return; }
    crate::themelists::covers_arrived(ui, &paths);
    let in_home = [ui.get_home_recent(), ui.get_home_systems(), ui.get_home_collections(), ui.get_home_apps()]
        .iter()
        .any(|m| (0..m.row_count()).any(|i| m.row_data(i).is_some_and(|c| paths.contains(c.cover_path.as_str()))))
        || STATE.with(|st| {
            let st = st.borrow();
            st.snap.systems.iter().any(|s| s.previews.iter().any(|p| paths.contains(p)))
                || st.snap.collections.iter().any(|c| c.previews.iter().any(|p| paths.contains(p)))
        });
    if in_home {
        /* Everything again only when a card changes its width (or an
         * application's icon came): else just the cards that show these pictures. */
        let moves = ui.get_home_recent().iter().any(|c| {
            paths.contains(c.cover_path.as_str())
                && crate::themes::card_aspect().is_none()
                && lent_shape(ui, &c.cover_path).is_some_and(|a| (a.clamp(0.5, 1.8) - c.aspect).abs() > 0.001)
        }) || ui.get_home_apps().iter().any(|c| !c.has_cover && paths.contains(c.cover_path.as_str()));
        if moves || crate::themelists::active() {
            build_home(ui);
        } else {
            for row in [ROW_RECENT, ROW_SYSTEMS, ROW_COLLECTIONS] { refresh_home_row(ui, row); }
        }
        keep_first_covers(ui);
    }
    if ui.get_library_open() {
        refresh_grid_window(ui);
    }
    if ui.get_find_open() && STATE.with(|st| st.borrow().find.iter().any(|g| paths.contains(&g.cover))) {
        build_find(ui);
    }
}

/* Load covers entering the grid window, release the ones leaving it. */
fn refresh_grid_window(ui: &HomeWindow) {
    let (lo, hi) = grid_window(ui);
    let (was_lo, was_hi) = GRID_WINDOW.with(|w| w.replace((lo, hi)));
    let model = ui.get_library_games();
    /* Copied once a card needs it: most steps change nothing here. */
    let mut snap: Option<LibSnapshot> = None;
    let mut card_of = |g: &LibGame, load: bool| {
        let snap = snap.get_or_insert_with(|| STATE.with(|st| st.borrow().snap.clone()));
        game_card(ui, snap, g, load)
    };
    /* The cards of this window and of the last one, not the whole list. */
    for i in (was_lo..was_hi).filter(|i| !(lo..hi).contains(i)).chain(lo..hi) {
        let Some(cur) = model.row_data(i) else { continue };
        let Some(g) = STATE.with(|st| st.borrow().grid.get(i).cloned()) else { continue };
        if (lo..hi).contains(&i) {
            if !cur.has_cover && !g.cover.is_empty() {
                let card = card_of(&g, true);
                if card.has_cover {
                    model.set_row_data(i, card);
                }
            }
        } else if cur.has_cover {
            model.set_row_data(i, card_of(&g, false));
        } else {
            cancel_cover(ui, &g.cover);
        }
    }
    sync_focus(ui);
    keep_visible_covers(ui);
}

/* ---------------------------------------------------------------- */
/* Service snapshot                                                 */
/* ---------------------------------------------------------------- */

fn apply_snapshot(ui: &HomeWindow, snap: LibSnapshot) {
    let scan = (snap.scanning, snap.scan_new);
    SPLORE_AVAILABLE.store(snap.apps.iter().any(|a| a.id == "pico8_splore"), Ordering::Relaxed);
    set_list_view(ui, LIST_VIEW.load(Ordering::Relaxed));
    if snap.favorites_pending {
        /* Favorites are gone as a concept (user request 2026-10-09): an
         * older list becomes a collection named in the user's language. */
        let command = format!("MIGRATE_FAVORITES\t{}", tr(ui, 399, "Favorites").replace(['\t', '\n', '|'], " "));
        thread::spawn(move || {
            let _ = library_command(&command);
        });
    }
    let user_changed = STATE.with(|st| {
        let mut st = st.borrow_mut();
        let changed = st.snap.user != snap.user;
        st.snap = snap;
        changed
    });
    /* The kept covers of a warm start are looked at with the live library. */
    if SNAPSHOT_SEEN.load(Ordering::SeqCst) { drop_changed_covers(); }
    if user_changed {
        /* Another user's Home starts at the top, on Recently Played
         * even while it is empty (user request 2026-10-08); on the first
         * row of a theme without it. */
        close_apps_page(ui);
        ui.set_home_row(home_rows()[0]);
        ui.set_home_recent_index(0);
        ui.set_home_systems_index(0);
        ui.set_home_collections_index(0);
        ui.set_home_apps_index(0);
        ui.set_home_sheet_open(false);
        crate::gameui::close_start_sheet(ui);
        ui.set_find_open(false);
        close_grid(ui);
        pick_empty_variant(ui);
    }
    build_home(ui);
    keep_first_covers(ui);
    crate::findui::library_changed(ui);
    crate::gameui::library_scan_state(ui, scan.0, scan.1);
    let scope = STATE.with(|st| st.borrow().grid_scope.clone());
    if ui.get_library_open() && !scope.is_empty() {
        fetch_grid(ui, scope, false);
    }
}

/* Rebuild detail lines after a language change. */
pub fn relocalize(ui: &HomeWindow) {
    build_home(ui);
    if ui.get_library_open() {
        build_grid(ui, false);
    }
}

/* ---------------------------------------------------------------- */
/* Game sessions (EPIC-013): launching belongs to nuubos-emud        */
/* ---------------------------------------------------------------- */

fn emulation_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(EMULATION_SOCKET)?;
    /* A launch resolves the game and starts RetroArch before replying. */
    stream.set_read_timeout(Some(Duration::from_secs(8)))?;
    stream.write_all(command.as_bytes())?;
    stream.write_all(b"\n")?;
    let mut reply = String::new();
    BufReader::new(stream).read_line(&mut reply)?;
    Ok(reply)
}

fn launch_game(ui: &HomeWindow, card: &HomeCard) {
    launch_by_id(ui, card.key.as_str(), card.available);
}

/* Confirm held on a game card: the Start Game sheet (fresh start, states) after
 * LONG_PRESS_MS; released before, the game resumes (EPIC-019). */
const LONG_PRESS_MS: u64 = 600;

thread_local! {
    static GAME_PRESS: RefCell<Option<(slint::Timer, HomeCard)>> = RefCell::new(None);
}

fn press_game(ui: &HomeWindow, card: &HomeCard) {
    let timer = slint::Timer::default();
    let weak = ui.as_weak();
    let held = card.clone();
    timer.start(slint::TimerMode::SingleShot, Duration::from_millis(LONG_PRESS_MS), move || {
        GAME_PRESS.with(|p| p.borrow_mut().take());
        let Some(ui) = weak.upgrade() else { return };
        if !held.available {
            play_ui_sound("error");
            show_notice(&ui, unavailable_text(&ui, held.key.as_str()));
            return;
        }
        play_ui_sound("menu_confirm");
        crate::gameui::open_start_sheet(&ui, &held);
    });
    GAME_PRESS.with(|p| *p.borrow_mut() = Some((timer, card.clone())));
}

pub fn release_confirm(ui: &HomeWindow) {
    if let Some((timer, card)) = GAME_PRESS.with(|p| p.borrow_mut().take()) {
        timer.stop();
        launch_game(ui, &card);
    }
}

/* Also Play in Game Details. */
pub fn launch_by_id(ui: &HomeWindow, id: &str, available: bool) {
    launch_with_mode(ui, id, available, "resume");
}

const LAUNCH_SCREEN_TIMEOUT_MS: u64 = 60_000;

thread_local! {
    /* Closes the loading screen if no session ever starts. */
    static LAUNCH_TIMER: Timer = Timer::default();
    /* The game on the loading screen. */
    static LAUNCH_ID: RefCell<String> = RefCell::default();
}

/* Wait for Sync After Sleep (user request 2026-12-19): a game started
 * while syncd settles after a wake waits on its loading screen until the
 * saves are in sync, at most SYNC_WAIT_S seconds counted down on the
 * screen (user decision 2026-12-20: 10 s); Confirm starts it at once,
 * Back cancels the launch. The first second shows the plain loading
 * screen: an already synced console settles in about that (user
 * 2026-12-20: wait only when needed), so the countdown is rarely seen. */
const SYNC_WAIT_S: i32 = 10;
pub static SYNC_WAIT: AtomicBool = AtomicBool::new(false);

thread_local! {
    /* (game id, launch mode) waiting for the sync. */
    static SYNC_PENDING: RefCell<Option<(String, String)>> = const { RefCell::new(None) };
    static SYNC_TIMER: Timer = Timer::default();
    /* Seconds left before the game starts anyway. */
    static SYNC_LEFT: Cell<i32> = const { Cell::new(0) };
}

/* Loading screen for the game being launched, from the card Home shows
 * for it (Recently Played, the open grid); what no card has (a netplay game
 * joined, a cover not read yet) comes from the library a moment later. */
fn show_launch_screen(ui: &HomeWindow, id: &str) {
    let card = [ui.get_home_recent(), ui.get_library_games()]
        .into_iter()
        .find_map(|m| (0..m.row_count()).filter_map(|i| m.row_data(i)).find(|c| c.key.as_str() == id));
    let snap = STATE.with(|st| st.borrow().snap.clone());
    match card {
        Some(c) => {
            ui.set_launch_title(c.title.clone());
            ui.set_launch_system(c.system_name.clone());
            ui.set_launch_accent(c.accent);
            ui.set_launch_has_cover(c.has_cover);
            ui.set_launch_cover(c.cover.clone());
        }
        None => {
            let game = snap.recent.iter().find(|g| g.id == id);
            ui.set_launch_title(game.map(|g| g.title.clone()).unwrap_or_default().into());
            ui.set_launch_system(Default::default());
            ui.set_launch_has_cover(false);
        }
    }
    LAUNCH_ID.with(|l| *l.borrow_mut() = id.to_owned());
    if !ui.get_launch_has_cover() {
        fill_launch_screen(ui, id.to_owned());
    }
    ui.set_launch_busy(true);
    ui.set_launch_open(true);
    arm_launch_timer(ui);
}

/* The opening screen still shows this game. */
fn launching(ui: &HomeWindow, id: &str) -> bool {
    ui.get_launch_open() && LAUNCH_ID.with(|l| *l.borrow() == id)
}

/* The loading screen from libraryd's DETAILS: the title and the system at
 * once, then the cover, read and shaped off the UI thread. */
fn fill_launch_screen(ui: &HomeWindow, id: String) {
    let weak = ui.as_weak();
    let target = cover_target(ui, false);
    let radius = crate::themes::cover_radius(ui.window().scale_factor(), target, 0.06);
    thread::spawn(move || {
        let reply = library_command(&format!("DETAILS\t{id}")).unwrap_or_default();
        let Some(game) = reply.lines().find_map(|l| l.strip_prefix("game=")).and_then(parse_game) else { return };
        let path = game.cover.clone();
        let (w, i) = (weak.clone(), id.clone());
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = w.upgrade().filter(|ui| launching(ui, &i)) else { return };
            let snap = STATE.with(|st| st.borrow().snap.clone());
            let (system, _, accent) = system_lookup(&snap, &game.system);
            ui.set_launch_title(game.title.into());
            ui.set_launch_system(system.into());
            ui.set_launch_accent(accent);
        });
        if path.is_empty() {
            return;
        }
        let Some(cover) = Image::load_from_path(std::path::Path::new(&path)).ok()
            .and_then(|i| shape_cover(&i, target, radius)) else { return };
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade().filter(|ui| launching(ui, &id)) else { return };
            ui.set_launch_cover(Image::from_rgba8_premultiplied(cover.0));
            ui.set_launch_has_cover(true);
        });
    });
}

fn arm_launch_timer(ui: &HomeWindow) {
    let weak = ui.as_weak();
    LAUNCH_TIMER.with(|t| {
        t.start(slint::TimerMode::SingleShot, Duration::from_millis(LAUNCH_SCREEN_TIMEOUT_MS), move || {
            if let Some(ui) = weak.upgrade() {
                if !GAME_RUNNING.load(Ordering::SeqCst) {
                    hide_launch_screen(&ui);
                }
            }
        })
    });
}

fn hide_launch_screen(ui: &HomeWindow) {
    LAUNCH_TIMER.with(|t| t.stop());
    ui.set_launch_sync_wait(false);
    ui.set_launch_busy(false);
    ui.set_launch_open(false);
    ui.set_launch_cover(Image::default());
}

/* Session start: the game covers Home, stop animating under it; end:
 * back to Home. */
fn launch_session(ui: &HomeWindow, running: bool) {
    if running {
        LAUNCH_TIMER.with(|t| t.stop());
        ui.set_launch_busy(false);
    } else if ui.get_launch_open() {
        hide_launch_screen(ui);
    }
}

/* The RetroArch application (user request 2026-10-27): RetroArch's own
 * menu without a game, as the active user (nuubos-emud MENU). Its session
 * covers Home like a game. */
fn open_retroarch(ui: &HomeWindow) {
    if GAME_RUNNING.load(Ordering::SeqCst) || PORT_RUNNING.load(Ordering::SeqCst) {
        return;
    }
    play_ui_sound("launch");
    let weak = ui.as_weak();
    thread::spawn(move || {
        crate::warm::wait_for(EMULATION_SOCKET);
        let reason = match emulation_command("MENU") {
            Ok(reply) if reply.trim() == "OK" => return,
            Ok(reply) => reply.trim().strip_prefix("ERR ").unwrap_or("").to_owned(),
            Err(error) => {
                eprintln!("home: retroarch menu failed={error}");
                String::new()
            }
        };
        if reason == "busy" {
            return;
        }
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            play_ui_sound("error");
            show_notice(&ui, tr(&ui, 1393, "RetroArch could not be opened"));
        });
    });
}

/* PICO-8 Splore (EPIC-057): the user's own PICO-8 in BBS mode, as the
 * active user (nuubos-emud SPLORE). Only listed while its files exist. */
fn open_pico8_splore(ui: &HomeWindow) {
    if GAME_RUNNING.load(Ordering::SeqCst) || PORT_RUNNING.load(Ordering::SeqCst) {
        return;
    }
    play_ui_sound("launch");
    let weak = ui.as_weak();
    thread::spawn(move || {
        crate::warm::wait_for(EMULATION_SOCKET);
        let reason = match emulation_command("SPLORE") {
            Ok(reply) if reply.trim() == "OK" => return,
            Ok(reply) => reply.trim().strip_prefix("ERR ").unwrap_or("").to_owned(),
            Err(error) => {
                eprintln!("home: pico8 splore failed={error}");
                String::new()
            }
        };
        if reason == "busy" {
            return;
        }
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            play_ui_sound("error");
            show_notice(&ui, tr(&ui, 1580, "PICO-8 could not be opened"));
        });
    });
}

/* mode: resume | new | slot:N (nuubos-emud LAUNCH). */
pub fn launch_with_mode(ui: &HomeWindow, id: &str, available: bool, mode: &str) {
    if !available {
        play_ui_sound("error");
        show_notice(ui, unavailable_text(ui, id));
        return;
    }
    if GAME_RUNNING.load(Ordering::SeqCst) || PORT_RUNNING.load(Ordering::SeqCst) || SYNC_WAIT.load(Ordering::SeqCst) {
        return;
    }
    play_ui_sound("launch");
    show_launch_screen(ui, id);
    /* Saves from another device may still be on their way (ports keep
     * theirs elsewhere, Syncthing does not carry them). */
    if !is_port_game(id) && crate::syncui::waiting_for_sync() {
        LAUNCH_TIMER.with(|t| t.stop());
        SYNC_PENDING.with(|p| *p.borrow_mut() = Some((id.to_owned(), mode.to_owned())));
        SYNC_WAIT.store(true, Ordering::SeqCst);
        SYNC_LEFT.with(|l| l.set(SYNC_WAIT_S));
        ui.set_launch_sync_left(SYNC_WAIT_S);
        let weak = ui.as_weak();
        SYNC_TIMER.with(|t| {
            t.start(slint::TimerMode::Repeated, Duration::from_secs(1), move || {
                let Some(ui) = weak.upgrade() else { return };
                let left = SYNC_LEFT.with(|l| {
                    l.set(l.get() - 1);
                    l.get()
                });
                if left <= 0 {
                    end_sync_wait(&ui, true);
                } else {
                    ui.set_launch_sync_left(left);
                    ui.set_launch_sync_wait(true);
                }
            })
        });
        return;
    }
    send_launch(ui, id, mode);
}

/* The sync is over (syncd), or the user stopped waiting (Back, or the
 * wait ran out: syncd stops settling for this wake). */
fn end_sync_wait(ui: &HomeWindow, skip: bool) {
    let Some((id, mode)) = SYNC_PENDING.with(|p| p.borrow_mut().take()) else { return };
    SYNC_TIMER.with(|t| t.stop());
    SYNC_WAIT.store(false, Ordering::SeqCst);
    ui.set_launch_sync_wait(false);
    if skip {
        crate::syncui::skip_wait();
    }
    arm_launch_timer(ui);
    send_launch(ui, &id, &mode);
}

pub fn sync_settled(ui: &HomeWindow) {
    end_sync_wait(ui, false);
}

/* Confirm on the waiting screen: play now. */
pub fn skip_sync_wait(ui: &HomeWindow) {
    end_sync_wait(ui, true);
}

/* Back on the waiting screen: no game, back to Home. syncd keeps
 * settling, so the next game started waits again. */
pub fn cancel_sync_wait(ui: &HomeWindow) {
    if SYNC_PENDING.with(|p| p.borrow_mut().take()).is_none() {
        return;
    }
    SYNC_TIMER.with(|t| t.stop());
    SYNC_WAIT.store(false, Ordering::SeqCst);
    hide_launch_screen(ui);
}

fn send_launch(ui: &HomeWindow, id: &str, mode: &str) {
    /* A port has no save states: always its own start. */
    let port = is_port_game(id);
    let on_card = SD2_GAMES.with(|s| s.borrow().contains(id));
    let command = if port { format!("LAUNCH_GAME\t{}", id) } else { format!("LAUNCH\t{}\t{}", id, mode) };
    let weak = ui.as_weak();
    thread::spawn(move || {
        crate::warm::wait_for(if port { PORTS_SOCKET } else { EMULATION_SOCKET });
        /* Both ask libraryd what the game is, and it may be the last one up. */
        crate::warm::wait_for(LIBRARY_SOCKET);
        crate::warm::wait_for_card(on_card);
        let reply = if port { ports_command(&command) } else { emulation_command(&command) };
        let reason = match reply {
            Ok(reply) if reply.trim() == "OK" => return,
            Ok(reply) => reply.trim().strip_prefix("ERR ").unwrap_or("").to_owned(),
            Err(error) => {
                eprintln!("home: launch failed={error}");
                String::new()
            }
        };
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            if reason != "busy" {
                hide_launch_screen(&ui);
            }
            /* portsd: a 32-bit port and no 32-bit runtime yet: the
             * PortMaster page on its Download row. */
            if reason == "armhf" && port {
                play_ui_sound("error");
                crate::portmasterui::open_armhf(&ui);
                return;
            }
            let text = match reason.as_str() {
                /* A double press while the game is starting. */
                "busy" => return,
                "state-core" => tr(&ui, 1645, "The emulator that made this save is not installed"),
                "no-core" => tr(&ui, 433, "No emulator is installed for this system"),
                /* portsd: PortMaster is missing or being installed. */
                "unavailable" if port => tr(&ui, 1357, "Install PortMaster first"),
                "unavailable" | "game" => tr(&ui, 434, "This game is not available"),
                /* nuubos-emud: BIOS, saves or states on an SD2 card that is out. */
                "data" => tr(&ui, 1443, "Insert the SD2 card with your data"),
                _ => tr(&ui, 431, "The game could not be started"),
            };
            play_ui_sound("error");
            show_notice(&ui, text);
        });
    });
}

/* An external application through portsd (LAUNCH_APP); portsd's session
 * then covers Home like a port's. */
fn launch_external_app(ui: &HomeWindow, id: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        crate::warm::wait_for(PORTS_SOCKET);
        crate::warm::wait_for(LIBRARY_SOCKET);
        let reason = match ports_command(&format!("LAUNCH_APP\t{id}")) {
            Ok(reply) if reply.trim() == "OK" => return,
            Ok(reply) => reply.trim().strip_prefix("ERR ").unwrap_or("").to_owned(),
            Err(error) => {
                eprintln!("home: app launch failed={error}");
                String::new()
            }
        };
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let text = match reason.as_str() {
                /* A double press while it starts. */
                "busy" => return,
                /* No EXEC: nothing nuubOS can run. */
                "app" => tr(&ui, 411, "Launching is not available yet"),
                _ => tr(&ui, 1571, "The application could not be started"),
            };
            play_ui_sound("error");
            show_notice(&ui, text);
        });
    });
}

pub(crate) fn ports_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(PORTS_SOCKET)?;
    /* A start answers once portsd has looked through the port's folder: on a
     * slow card with thousands of files that is more than a moment, and a
     * port that starts must not be called failed. */
    let wait = if command.starts_with("LAUNCH") { 30 } else { 8 };
    stream.set_read_timeout(Some(Duration::from_secs(wait)))?;
    stream.write_all(command.as_bytes())?;
    stream.write_all(b"\n")?;
    let mut reply = String::new();
    BufReader::new(stream).read_line(&mut reply)?;
    Ok(reply)
}

/* Follows nuubos-portsd: a port (or PortMaster's interface) covers Home
 * like a game. */
pub fn start_ports_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        if let Ok(mut stream) = UnixStream::connect(PORTS_SOCKET) {
            if stream.write_all(b"SUBSCRIBE\n").is_ok() {
                let mut running = false;
                let mut block = String::new();
                for line in BufReader::new(stream).lines() {
                    let Ok(line) = line else { break };
                    block.push_str(&line);
                    block.push('\n');
                    if let Some(state) = line.strip_prefix("state=") {
                        running = state != "idle";
                        continue;
                    }
                    if line != "end=1" {
                        continue;
                    }
                    let snapshot = crate::portmasterui::parse(&block);
                    let get_apps = crate::getappui::parse(&block);
                    block.clear();
                    let changed = PORT_RUNNING.swap(running, Ordering::SeqCst) != running;
                    let weak = weak.clone();
                    let _ = slint::invoke_from_event_loop(move || {
                        if let Some(ui) = weak.upgrade() {
                            crate::portmasterui::apply(&ui, snapshot);
                            crate::getappui::apply(&ui, get_apps);
                            if changed {
                                launch_session(&ui, running);
                                on_game_session(&ui, running);
                            }
                        }
                    });
                }
            }
        }
        /* portsd restarted or absent (an image without ports). */
        if PORT_RUNNING.swap(false, Ordering::SeqCst) {
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    launch_session(&ui, false);
                    on_game_session(&ui, false);
                }
            });
        }
        thread::sleep(Duration::from_secs(2));
    });
}

/* Follows the session state; Home reacts to start/end in on_game_session. */
pub fn start_game_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        if let Ok(mut stream) = UnixStream::connect(EMULATION_SOCKET) {
            if stream.write_all(b"SUBSCRIBE\n").is_ok() {
                let mut running = false;
                let mut quitting = false;
                for line in BufReader::new(stream).lines() {
                    let Ok(line) = line else { break };
                    if let Some(state) = line.strip_prefix("state=") {
                        /* "exiting" still covers Home until RetroArch is gone. */
                        running = state != "idle";
                        continue;
                    }
                    /* A quit was asked: the Quick Menu's closing screen now
                     * covers the game, so the launch screen under it goes
                     * (it flashed between RetroArch's exit and the session
                     * end, user report 2026-10-20). */
                    if let Some(q) = line.strip_prefix("quitting=") {
                        let now = q == "1";
                        if now && !quitting {
                            let weak = weak.clone();
                            let _ = slint::invoke_from_event_loop(move || {
                                if let Some(ui) = weak.upgrade() {
                                    crate::home_window_shown(&ui, true);
                                    if ui.get_launch_open() {
                                        hide_launch_screen(&ui);
                                    }
                                }
                            });
                        }
                        quitting = now;
                        continue;
                    }
                    if line != "end=1" || GAME_RUNNING.swap(running, Ordering::SeqCst) == running {
                        continue;
                    }
                    let weak = weak.clone();
                    let _ = slint::invoke_from_event_loop(move || {
                        if let Some(ui) = weak.upgrade() {
                            launch_session(&ui, running);
                            on_game_session(&ui, running);
                        }
                    });
                }
            }
        }
        /* emud restarted or not up yet: no session survives it. */
        if GAME_RUNNING.swap(false, Ordering::SeqCst) {
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    launch_session(&ui, false);
                    on_game_session(&ui, false);
                }
            });
        }
        thread::sleep(Duration::from_millis(500));
    });
}

/* Home from the library's last known snapshot (warm.rs). */
pub fn warm_start(ui: &HomeWindow) {
    let Some(block) = crate::warm::load_library(&ui.get_active_user_id()) else { return };
    let snap = parse_snapshot(&block);
    /* The library of the last session's user, not of who is in now. */
    if ui.get_active_user_id().as_str() != snap.user { return; }
    use_first_covers(&snap.user);
    apply_snapshot(ui, snap);
    SNAPSHOT_SEEN.store(true, Ordering::SeqCst);
    ui.set_library_known(true);
}

/* Continue Last Game at Start (Settings → Gaming, off by default): the game a
 * Power Off closed opens again by itself. nuubos-emud keeps it and gives it out
 * once (LAST_GAME). A button pressed on Home meanwhile keeps Home; after the
 * user picker it is that user's game or nothing. A game that does not turn up
 * (its card is out) is let go without a word. */
pub static START_TOUCHED: AtomicBool = AtomicBool::new(false);
/* libraryd itself has answered: the snapshot kept for the start (warm_start)
 * shows a games card that may not be mounted yet. */
static LIVE_SNAPSHOT: AtomicBool = AtomicBool::new(false);
const LAST_GAME_WAIT: Duration = Duration::from_secs(20);
/* One try per start of the console, not per start of nuubUI. */
const LAST_GAME_TRIED: &str = "/run/nuubos/last-game-tried";

pub fn resume_last_game(ui: &HomeWindow, picker: std::sync::Arc<AtomicBool>) {
    if std::fs::OpenOptions::new().write(true).create_new(true).open(LAST_GAME_TRIED).is_err() {
        return;
    }
    let weak = ui.as_weak();
    thread::spawn(move || {
        crate::warm::wait_for(EMULATION_SOCKET);
        while picker.load(Ordering::SeqCst) || !crate::USERS_KNOWN.load(Ordering::SeqCst) {
            thread::sleep(Duration::from_millis(100));
        }
        let id = loop {
            match emulation_command("LAST_GAME") {
                Ok(reply) if reply.trim() == "ERR wait" => thread::sleep(Duration::from_millis(200)),
                Ok(reply) => match reply.trim().strip_prefix("OK ") {
                    Some(id) => break id.to_owned(),
                    None => return,
                },
                Err(_) => return,
            }
        };
        let end = std::time::Instant::now() + LAST_GAME_WAIT;
        let done = std::sync::Arc::new(AtomicBool::new(false));
        while std::time::Instant::now() < end && !done.load(Ordering::SeqCst) {
            if START_TOUCHED.load(Ordering::SeqCst) {
                eprintln!("home: last game not opened, a button was pressed");
                return;
            }
            if LIVE_SNAPSHOT.load(Ordering::SeqCst) {
                let (weak, id, done) = (weak.clone(), id.clone(), done.clone());
                let _ = slint::invoke_from_event_loop(move || {
                    let Some(ui) = weak.upgrade() else { return };
                    let there = STATE.with(|st| st.borrow().snap.recent.iter().any(|g| g.id == id && g.available));
                    if there && !START_TOUCHED.load(Ordering::SeqCst) && !done.swap(true, Ordering::SeqCst) {
                        launch_by_id(&ui, &id, true);
                    }
                });
            }
            thread::sleep(Duration::from_millis(100));
        }
    });
}

pub fn start_library_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        match UnixStream::connect(LIBRARY_SOCKET) {
            Ok(mut stream) => {
                if stream.write_all(b"SUBSCRIBE\n").is_err() {
                    thread::sleep(Duration::from_millis(500));
                    continue;
                }
                let mut block = String::new();
                for line in BufReader::new(stream).lines() {
                    let Ok(line) = line else { break };
                    block.push_str(&line);
                    block.push('\n');
                    if line == "end=1" {
                        let snap = parse_snapshot(&block);
                        crate::warm::save_library(&snap.user, &block);
                        block.clear();
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                apply_snapshot(&ui, snap);
                                SNAPSHOT_SEEN.store(true, Ordering::SeqCst);
                                LIVE_SNAPSHOT.store(true, Ordering::SeqCst);
                                ui.set_library_known(true);
                            }
                        });
                    }
                }
            }
            Err(_) => thread::sleep(Duration::from_millis(500)),
        }
        /* libraryd restarted or not up yet. */
        thread::sleep(Duration::from_millis(500));
    });
}

/* ---------------------------------------------------------------- */
/* Grid                                                             */
/* ---------------------------------------------------------------- */

fn fetch_grid(ui: &HomeWindow, scope: String, reset: bool) {
    fetch_grid_then(ui, scope, reset, None, None);
}

/* The grid's games from libraryd; `sort` first stores a new order of the
 * list, `keep` refocuses that game in the reordered grid. */
fn fetch_grid_then(ui: &HomeWindow, scope: String, reset: bool, sort: Option<String>, keep: Option<String>) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        if let Some(order) = &sort {
            let _ = library_command(&format!("SORT\t{scope}\t{order}"));
        }
        let command = match scope.strip_prefix("search:") {
            Some(spec) => format!("SEARCH\t{spec}"),
            None => format!("GAMES\t{scope}"),
        };
        let Ok(reply) = library_command(&command) else { return };
        let mut games = parse_games(&reply);
        if scope == "system:pico8" && SPLORE_AVAILABLE.load(Ordering::Relaxed)
            && !games.iter().any(|g| g.id == SPLORE_GAME_ID) {
            games.insert(0, pico8_splore_game());
        }
        let order = reply.lines().find_map(|l| l.strip_prefix("sort=")).unwrap_or("").to_owned();
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let current = STATE.with(|st| st.borrow().grid_scope.clone());
            if current != scope {
                return;
            }
            if let Some(pos) = keep.and_then(|id| games.iter().position(|g| g.id == id)) {
                ui.set_library_index(pos as i32);
            }
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.grid = games;
                st.grid_sort = order;
            });
            build_grid(&ui, reset);
        });
    });
}

/* "Title" / "Year" in a system or collection grid header (West changes
 * it; user 2026-12-09: plain text, no "Sort:" and no button hint). */
fn grid_sort_hint(ui: &HomeWindow) -> String {
    match STATE.with(|st| st.borrow().grid_sort.clone()).as_str() {
        "title" => tr(ui, 831, "Title"),
        "year" => tr(ui, 896, "Year"),
        _ => String::new(),
    }
}

/* West on a system or collection grid: title <-> release year (user
 * request 2026-12-09: a choice per list), the focused game stays focused. */
fn toggle_grid_sort(ui: &HomeWindow) -> bool {
    let (scope, sort) = STATE.with(|st| {
        let st = st.borrow();
        (st.grid_scope.clone(), st.grid_sort.clone())
    });
    if sort.is_empty() || !(scope.starts_with("system:") || scope.starts_with("collection:")) {
        return false;
    }
    let next = if sort == "year" { "title" } else { "year" };
    STATE.with(|st| st.borrow_mut().grid_sort = next.to_owned());
    ui.set_library_sort_hint(grid_sort_hint(ui).into());
    let keep = focused_card(ui).filter(|c| c.kind == KIND_GAME).map(|c| c.key.to_string());
    fetch_grid_then(ui, scope, false, Some(next.to_owned()), keep);
    true
}

pub(crate) fn open_grid(ui: &HomeWindow, card: &HomeCard) {
    let snap = STATE.with(|st| st.borrow().snap.clone());
    let (scope, aspect) = match card.kind {
        KIND_SYSTEM => {
            let aspect = snap.systems.iter().find(|s| s.id == card.key.as_str()).map(|s| s.aspect).unwrap_or(0.75);
            (format!("system:{}", card.key), aspect)
        }
        KIND_COLLECTION => (format!("collection:{}", card.key), 0.75),
        KIND_RESULTS => (format!("search:{}", card.key), 0.75),
        _ => return,
    };
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.grid_scope = scope.clone();
        st.grid.clear();
        st.grid_sort.clear();
    });
    ui.set_library_sort_hint("".into());
    ui.set_library_title(card.title.clone());
    ui.set_library_detail(card.detail.clone());
    ui.set_library_card(card.clone());
    ui.set_library_aspect(aspect);
    ui.set_library_index(0);
    ui.set_library_games(ModelRc::default());
    ui.set_library_open(true);
    fetch_grid(ui, scope, true);
}

/* The games of a scope as cards without covers (the theme's Home lists,
 * themelists.rs); `done` runs on the UI thread. */
pub(crate) fn fetch_scope_cards(ui: &HomeWindow, scope: String, done: fn(&HomeWindow, String, Vec<HomeCard>)) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let Ok(reply) = library_command(&format!("GAMES\t{scope}")) else { return };
        let games = parse_games(&reply);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            let snap = STATE.with(|st| st.borrow().snap.clone());
            let cards = games.iter().map(|g| game_card(&ui, &snap, g, false)).collect();
            done(&ui, scope, cards);
        });
    });
}

/* A game card with its cover, once decoded (asks for it otherwise:
 * cover_arrived follows). */
pub(crate) fn with_cover(ui: &HomeWindow, mut card: HomeCard) -> HomeCard {
    if card.has_cover || card.kind != KIND_GAME || card.cover_path.is_empty() {
        return card;
    }
    if let Some((img, _)) = request_cover(ui, card.cover_path.as_str(), false) {
        card.cover = img;
        card.has_cover = true;
    }
    card
}

/* The application page shows the icon of the tile it was opened from. */
fn app_page_icon(ui: &HomeWindow, card: &HomeCard) {
    ui.set_app_page_icon(card.cover.clone());
    ui.set_app_page_has_icon(card.has_cover);
}

fn close_grid(ui: &HomeWindow) {
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.grid_scope.clear();
        st.grid.clear();
        st.grid_sort.clear();
    });
    ui.set_library_sort_hint("".into());
    ui.set_library_open(false);
    ui.set_library_games(ModelRc::default());
    /* L1/R1 in the list moved the focus of Home's row. */
    for row in [ROW_SYSTEMS, ROW_COLLECTIONS] { refresh_home_row(ui, row); }
    keep_visible_covers(ui);
    follow_background(ui);
}

/* ---------------------------------------------------------------- */
/* Input                                                            */
/* ---------------------------------------------------------------- */

/* Systems with at least one available game for the active user (the
 * libraryd snapshot), e.g. for the BIOS Files sections. */
pub fn system_ids() -> Vec<String> {
    STATE.with(|st| st.borrow().snap.systems.iter().filter(|s| s.count > 0).map(|s| s.id.clone()).collect())
}

/* (id, name) of the systems with games, for the Find page. */
pub fn system_names() -> Vec<(String, String)> {
    STATE.with(|st| st.borrow().snap.systems.iter().filter(|s| s.count > 0).map(|s| (s.id.clone(), s.name.clone())).collect())
}

/* Home notice for other modules (e.g. after Delete Game). */
pub fn notice(ui: &HomeWindow, text: String) {
    show_notice(ui, text);
}

pub(crate) fn show_notice(ui: &HomeWindow, text: String) {
    let serial = STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.notice_serial += 1;
        st.notice_serial
    });
    ui.set_home_notice(text.into());
    let weak = ui.as_weak();
    Timer::single_shot(Duration::from_millis(NOTICE_MS), move || {
        let Some(ui) = weak.upgrade() else { return };
        if STATE.with(|st| st.borrow().notice_serial) == serial {
            ui.set_home_notice("".into());
        }
    });
}

fn focused_card(ui: &HomeWindow) -> Option<HomeCard> {
    if ui.get_library_open() {
        return ui.get_library_games().row_data(ui.get_library_index().max(0) as usize);
    }
    if crate::themelists::active() {
        return crate::themelists::focused(ui);
    }
    match ui.get_home_row() {
        ROW_RECENT => ui.get_home_recent().row_data(ui.get_home_recent_index().max(0) as usize),
        ROW_SYSTEMS => ui.get_home_systems().row_data(ui.get_home_systems_index().max(0) as usize),
        ROW_COLLECTIONS => ui.get_home_collections().row_data(ui.get_home_collections_index().max(0) as usize),
        _ => ui.get_home_apps().row_data(ui.get_home_apps_index().max(0) as usize),
    }
}

/* Every section is reachable, empty ones included (empty-state card). */
fn move_row(ui: &HomeWindow, delta: i32) -> bool {
    if APPS_PAGE.with(|p| p.get()) {
        return false;
    }
    let rows = home_rows();
    let at = rows.iter().position(|r| *r == ui.get_home_row()).unwrap_or(0) as i32 + delta;
    let Some(row) = usize::try_from(at).ok().and_then(|i| rows.get(i)) else { return false };
    ui.set_home_row(*row);
    sync_focus(ui);
    true
}

/* Home rows of the theme (screens.home rows): row ids in order; Systems
 * always among them (the compiler refuses a Home without). */
const APPS_TILE: &str = "@applications";
thread_local! {
    static HOME_ROWS: RefCell<Vec<i32>> = RefCell::new(vec![ROW_RECENT, ROW_SYSTEMS, ROW_COLLECTIONS, ROW_APPS]);
    static APPS_PAGE: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

fn home_rows() -> Vec<i32> {
    HOME_ROWS.with(|r| r.borrow().clone())
}

pub fn set_home_rows(ui: &HomeWindow, mut rows: Vec<i32>) {
    rows.retain(|r| (ROW_RECENT..=ROW_APPS).contains(r));
    rows.dedup();
    if !rows.contains(&ROW_SYSTEMS) {
        rows = vec![ROW_RECENT, ROW_SYSTEMS, ROW_COLLECTIONS, ROW_APPS];
    }
    if rows == home_rows() {
        return;
    }
    let mut at = rows.clone();
    at.extend((ROW_RECENT..=ROW_APPS).filter(|r| !rows.contains(r)));
    let pos: Vec<i32> = (ROW_RECENT..=ROW_APPS).map(|r| at.iter().position(|x| *x == r).unwrap_or(0) as i32).collect();
    let on: Vec<bool> = (ROW_RECENT..=ROW_APPS).map(|r| rows.contains(&r)).collect();
    ui.set_home_row_at(ModelRc::new(VecModel::from(at)));
    ui.set_home_row_pos(ModelRc::new(VecModel::from(pos)));
    ui.set_home_row_on(ModelRc::new(VecModel::from(on)));
    HOME_ROWS.with(|r| *r.borrow_mut() = rows.clone());
    close_apps_page(ui);
    /* Home starts at the top: the theme's first row. */
    ui.set_home_row(rows[0]);
    build_home(ui);
}

/* The applications page of a theme that keeps them in a submenu. */
fn open_apps_page(ui: &HomeWindow) {
    APPS_PAGE.with(|p| p.set(true));
    ui.set_home_apps_page(true);
    ui.set_home_row(ROW_APPS);
    sync_focus(ui);
}

fn close_apps_page(ui: &HomeWindow) -> bool {
    if !APPS_PAGE.with(|p| p.replace(false)) {
        return false;
    }
    ui.set_home_apps_page(false);
    ui.set_home_row(ROW_SYSTEMS);
    sync_focus(ui);
    true
}

fn move_column(ui: &HomeWindow, delta: i32) -> bool {
    let (count, index) = match ui.get_home_row() {
        ROW_RECENT => (ui.get_home_recent().row_count(), ui.get_home_recent_index()),
        ROW_SYSTEMS => (ui.get_home_systems().row_count(), ui.get_home_systems_index()),
        ROW_COLLECTIONS => (ui.get_home_collections().row_count(), ui.get_home_collections_index()),
        _ => (ui.get_home_apps().row_count(), ui.get_home_apps_index()),
    };
    let count = count as i32;
    let mut next = index + delta;
    if count > 1 && (next < 0 || next >= count) && WRAP_ROWS.load(Ordering::Relaxed) {
        next = next.rem_euclid(count);
    }
    if count == 0 || next < 0 || next >= count {
        return false;
    }
    match ui.get_home_row() {
        ROW_RECENT => ui.set_home_recent_index(next),
        ROW_SYSTEMS => ui.set_home_systems_index(next),
        ROW_COLLECTIONS => ui.set_home_collections_index(next),
        _ => ui.set_home_apps_index(next),
    }
    sync_focus(ui);
    refresh_home_row(ui, ui.get_home_row());
    keep_visible_covers(ui);
    true
}

/* Switches the game lists between covers and the list (one column: the
 * grid's navigation, paging and cover window work unchanged). */
pub fn set_list_view(ui: &HomeWindow, on: bool) {
    if ui.get_library_list() == on {
        return;
    }
    ui.set_library_list(on);
    if ui.get_library_open() {
        refresh_grid_window(ui);
    }
}

fn move_grid(ui: &HomeWindow, delta: i32, sideways: bool) -> bool {
    let count = ui.get_library_games().row_count() as i32;
    let next = ui.get_library_index() + delta;
    if count == 0 || next < 0 || next >= count {
        return false;
    }
    /* Left/right stay on the current grid row. Up/down in the one-column
     * list also move by one: they were taken for left/right and never
     * moved (nightly 3, found 2026-12-18). */
    let cols = ui.get_library_columns().max(1);
    if sideways && next / cols != ui.get_library_index() / cols {
        return false;
    }
    ui.set_library_index(next);
    refresh_grid_window(ui);
    if !sideways || ui.get_library_list() {
        flash_grid_position(ui, next, count);
    }
    true
}

/* "12 / 58" for a moment, as in the Settings lists. */
fn flash_grid_position(ui: &HomeWindow, index: i32, count: i32) {
    let visible = ui.get_library_visible_rows().max(1) * ui.get_library_columns().max(1);
    crate::flash_list_position(ui, index, count, visible);
}

/* L2/R2 in a game list (GitHub #14): one screen of rows up or down,
 * stopping at the first or last game. */
fn page_grid(ui: &HomeWindow, delta: i32) -> bool {
    let count = ui.get_library_games().row_count() as i32;
    let index = ui.get_library_index();
    if count == 0 {
        return false;
    }
    let cols = ui.get_library_columns().max(1);
    /* The last visible row is often cut: a page keeps one row in view. */
    let rows = (ui.get_library_visible_rows() - 1).max(1);
    let next = (index + delta * rows * cols).clamp(0, count - 1);
    if next == index {
        return false;
    }
    ui.set_library_index(next);
    refresh_grid_window(ui);
    flash_grid_position(ui, next, count);
    true
}

/* L1/R1 in a system's (or collection's) game list (GitHub #14): the
 * previous / next one in Home's row, wrapping around; Back then returns to
 * it on Home. */
fn switch_grid(ui: &HomeWindow, delta: i32) -> bool {
    let card = ui.get_library_card();
    let (model, systems) = match card.kind {
        KIND_SYSTEM => (ui.get_home_systems(), true),
        KIND_COLLECTION => (ui.get_home_collections(), false),
        _ => return false,
    };
    let cards: Vec<(usize, HomeCard)> = (0..model.row_count())
        .filter_map(|i| model.row_data(i).map(|c| (i, c)))
        .filter(|(_, c)| c.kind == card.kind)
        .collect();
    let Some(pos) = cards.iter().position(|(_, c)| c.key == card.key) else { return false };
    if cards.len() < 2 {
        return false;
    }
    let (index, next) = cards[(pos as i32 + delta).rem_euclid(cards.len() as i32) as usize].clone();
    if systems {
        ui.set_home_systems_index(index as i32);
    } else {
        ui.set_home_collections_index(index as i32);
    }
    open_grid(ui, &next);
    true
}

/* Home / library navigation. Returns nothing: every press is consumed. */
pub fn handle_home_action(ui: &HomeWindow, action: &str) {
    if ui.get_start_sheet_open() {
        crate::gameui::start_sheet_action(ui, action);
        return;
    }
    if ui.get_home_sheet_open() {
        sheet_action(ui, action);
        return;
    }
    if ui.get_find_open() && !ui.get_library_open() {
        crate::findui::find_action(ui, action);
        return;
    }
    let grid = ui.get_library_open();
    let cols = ui.get_library_columns().max(1);
    let moved = match action {
        /* The theme's own Home lists (themelists.rs). */
        "menu_up" | "menu_down" | "menu_left" | "menu_right" if !grid && crate::themelists::active() => {
            crate::themelists::move_focus(ui, action)
        }
        /* The theme's game list (themelists.rs library_step). */
        "menu_up" | "menu_down" | "menu_left" | "menu_right" if grid && crate::themelists::library_active() => {
            let count = ui.get_library_games().row_count() as i32;
            match crate::themelists::library_step(action, ui.get_library_index(), count) {
                Some(next) => {
                    ui.set_library_index(next);
                    refresh_grid_window(ui);
                    flash_grid_position(ui, next, count);
                    true
                }
                None => false,
            }
        }
        "menu_up" => if grid { move_grid(ui, -cols, false) } else { move_row(ui, -1) },
        "menu_down" => if grid { move_grid(ui, cols, false) } else { move_row(ui, 1) },
        /* The list has one column: left/right page it. */
        "menu_left" if grid && ui.get_library_list() => page_grid(ui, -1),
        "menu_right" if grid && ui.get_library_list() => page_grid(ui, 1),
        "menu_left" => if grid { move_grid(ui, -1, true) } else { move_column(ui, -1) },
        "menu_right" => if grid { move_grid(ui, 1, true) } else { move_column(ui, 1) },
        /* An engine Home: L1/R1 go from list to list, L2/R2 page the
         * focused one (themelists.rs jump_list, page_list). */
        "page_prev" | "page_next" if !grid && crate::themelists::active() => {
            if crate::themelists::jump_list(ui, if action == "page_prev" { -1 } else { 1 }) {
                play_ui_sound("menu_right");
            }
            return;
        }
        "tab_prev" | "tab_next" if !grid && crate::themelists::active() => {
            if crate::themelists::page_list(ui, if action == "tab_prev" { -1 } else { 1 }) {
                play_ui_sound("menu_down");
            }
            return;
        }
        "page_prev" | "page_next" if grid => {
            if switch_grid(ui, if action == "page_prev" { -1 } else { 1 }) {
                play_ui_sound("menu_right");
            }
            return;
        }
        "tab_prev" | "tab_next" if grid => {
            if page_grid(ui, if action == "tab_prev" { -1 } else { 1 }) {
                play_ui_sound("menu_down");
                ui.set_home_notice("".into());
            }
            return;
        }
        "menu_back" => {
            if grid {
                play_ui_sound(action);
                close_grid(ui);
            } else if close_apps_page(ui) {
                play_ui_sound(action);
            }
            return;
        }
        "menu_confirm" => {
            let Some(card) = focused_card(ui) else { return };
            play_ui_sound(action);
            match card.kind {
                KIND_APP if card.key.as_str() == APPS_TILE => open_apps_page(ui),
                KIND_COLLECTION | KIND_SYSTEM => open_grid(ui, &card),
                KIND_NEW_COLLECTION => crate::findui::new_collection(ui, None),
                KIND_GAME => press_game(ui, &card),
                /* Built-in nuubUI applications (EPIC-025, EPIC-026). */
                _ if card.key.as_str() == "moonlight" => {
                    app_page_icon(ui, &card);
                    crate::moonlight::open(ui)
                }
                _ if card.key.as_str() == "steamlink" => {
                    app_page_icon(ui, &card);
                    crate::steamlink::open(ui)
                }
                _ if card.key.as_str() == "files" => {
                    app_page_icon(ui, &card);
                    crate::filesui::open(ui)
                }
                _ if card.key.as_str() == "media" => {
                    app_page_icon(ui, &card);
                    crate::mediaui::open(ui)
                }
                _ if card.key.as_str() == "web" => crate::webui::open(ui),
                _ if card.key.as_str() == "portmaster" => {
                    app_page_icon(ui, &card);
                    crate::portmasterui::open(ui)
                }
                _ if card.key.as_str() == "netplay" => {
                    app_page_icon(ui, &card);
                    crate::netplayui::open(ui)
                }
                _ if card.key.as_str() == "terminal" => crate::terminalui::open(ui),
                _ if card.key.as_str() == "retroarch" => open_retroarch(ui),
                _ if card.key.as_str() == "pico8_splore" => open_pico8_splore(ui),
                /* Third-party applications the image downloads on request
                 * (KOReader): their page (Download, Open, ...). */
                _ if crate::getappui::is_get_app(card.key.as_str()) => {
                    app_page_icon(ui, &card);
                    crate::getappui::open(ui, card.key.as_str())
                }
                /* Applications the user installed (an EXEC in their
                 * /userdata/applications manifest): portsd runs them in
                 * its sandbox like a port (GitHub #36). */
                _ => launch_external_app(ui, card.key.to_string()),
            }
            return;
        }
        /* Game Details (EPIC-016, North since 2026-10-10; A still
         * launches at once); on a collection: Manage. */
        "face_north" => {
            match focused_card(ui) {
                Some(card) if card.kind == KIND_GAME => {
                    play_ui_sound("menu_confirm");
                    let cover = card.has_cover.then(|| card.cover.clone());
                    crate::gameui::open_details(ui, card.key.as_str(), card.title.as_str(), cover);
                }
                Some(card) if card.kind == KIND_COLLECTION => {
                    play_ui_sound("menu_confirm");
                    open_manage_sheet(ui, &card);
                }
                Some(card) if card.kind == KIND_SYSTEM => {
                    play_ui_sound("menu_confirm");
                    crate::gameui::open_system_from_home(ui, card.key.as_str(), card.title.as_str());
                }
                _ => {}
            }
            return;
        }
        "face_west" => {
            if grid && toggle_grid_sort(ui) {
                play_ui_sound("menu_confirm");
            }
            return;
        }
        /* Find a Game (EPIC-011 browsing); on a system or collection
         * page, limited to it. A results grid goes back to its Find. */
        "select" => {
            play_ui_sound("menu_confirm");
            let card = ui.get_library_card();
            if !grid {
                crate::findui::open(ui);
            } else if card.kind == KIND_SYSTEM || card.kind == KIND_COLLECTION {
                close_grid(ui);
                crate::findui::open_scoped(ui, card.clone(), card.kind == KIND_SYSTEM);
            } else {
                close_grid(ui);
            }
            return;
        }
        _ => return,
    };
    if moved {
        play_ui_sound(action);
        ui.set_home_notice("".into());
    }
}

/* ---------------------------------------------------------------- */
/* Home sheet: Manage a collection (Rename, Delete)                 */
/* ---------------------------------------------------------------- */

#[derive(Clone, Default)]
enum Sheet {
    #[default]
    None,
    /* Collection id + name; rows = Rename, Delete. */
    Manage(String, String),
    /* Find filter: context, (value, label) options, current value. */
    Choice(String, String, Vec<(String, String)>, String),
}

thread_local! {
    static SHEET: RefCell<(Sheet, i32)> = RefCell::new((Sheet::None, -1));
}

pub(crate) fn collections() -> Vec<LibCollection> {
    STATE.with(|st| st.borrow().snap.collections.clone())
}

fn show_sheet(ui: &HomeWindow, title: String, items: Vec<HomeSheetItem>, index: i32) {
    let count = items.len() as i32;
    ui.set_home_sheet_title(title.into());
    ui.set_home_sheet_items(ModelRc::from(Rc::new(VecModel::from(items))));
    let index = index.clamp(0, (count - 1).max(0));
    ui.set_home_sheet_index(index);
    let visible = ui.get_home_sheet_visible_rows().max(1);
    ui.set_home_sheet_scroll((index - visible + 1).clamp(0, (count - visible).max(0)));
    ui.set_home_sheet_open(true);
}

fn render_sheet(ui: &HomeWindow) {
    let (sheet, armed) = SHEET.with(|s| s.borrow().clone());
    let index = ui.get_home_sheet_index();
    match sheet {
        Sheet::Manage(_, name) => {
            let items = vec![
                HomeSheetItem { label: tr(ui, 843, "Rename Collection").into(), check: -1, ..Default::default() },
                HomeSheetItem {
                    label: tr(ui, 839, "Delete Collection").into(),
                    detail: if armed == 1 { tr(ui, 290, "Press again to delete") } else { tr(ui, 850, "Games stay in your library; only the collection goes away") }.into(),
                    check: -1,
                    armed: armed == 1,
                },
            ];
            show_sheet(ui, name, items, index);
        }
        Sheet::Choice(_, title, options, current) => {
            let items = options
                .iter()
                .map(|(v, l)| HomeSheetItem { label: l.clone().into(), check: if *v == current { 1 } else { -1 }, ..Default::default() })
                .collect();
            show_sheet(ui, title, items, index);
        }
        Sheet::None => ui.set_home_sheet_open(false),
    }
}

pub(crate) fn open_choice_sheet(ui: &HomeWindow, context: String, title: String, options: Vec<(String, String)>, current: String) {
    let index = options.iter().position(|(v, _)| *v == current).unwrap_or(0) as i32;
    SHEET.with(|s| *s.borrow_mut() = (Sheet::Choice(context, title, options, current), -1));
    ui.set_home_sheet_index(index);
    render_sheet(ui);
}

fn open_manage_sheet(ui: &HomeWindow, card: &HomeCard) {
    SHEET.with(|s| *s.borrow_mut() = (Sheet::Manage(card.key.to_string(), card.title.to_string()), -1));
    ui.set_home_sheet_index(0);
    render_sheet(ui);
}

pub(crate) fn close_sheet(ui: &HomeWindow) {
    SHEET.with(|s| *s.borrow_mut() = (Sheet::None, -1));
    ui.set_home_sheet_open(false);
}

fn sheet_action(ui: &HomeWindow, action: &str) {
    let count = ui.get_home_sheet_items().row_count() as i32;
    match action {
        "menu_up" | "menu_down" if count > 0 => {
            play_ui_sound(action);
            let next = (ui.get_home_sheet_index() + if action == "menu_up" { -1 } else { 1 }).rem_euclid(count);
            ui.set_home_sheet_index(next);
            SHEET.with(|s| s.borrow_mut().1 = -1);
            render_sheet(ui);
        }
        "menu_back" => {
            play_ui_sound(action);
            close_sheet(ui);
        }
        "menu_confirm" => {
            play_ui_sound(action);
            let index = ui.get_home_sheet_index();
            let (sheet, armed) = SHEET.with(|s| s.borrow().clone());
            match sheet {
                Sheet::Manage(cid, name) => match index {
                    0 => {
                        close_sheet(ui);
                        crate::findui::rename_collection(ui, cid, name);
                    }
                    _ if armed == 1 => {
                        close_sheet(ui);
                        show_notice(ui, tr(ui, 848, "Collection deleted"));
                        thread::spawn(move || {
                            let _ = library_command(&format!("COLLECTION_DELETE\t{cid}"));
                        });
                    }
                    _ => {
                        SHEET.with(|s| s.borrow_mut().1 = 1);
                        render_sheet(ui);
                    }
                },
                Sheet::Choice(context, _, options, _) => {
                    close_sheet(ui);
                    if let Some((value, _)) = options.get(index as usize) {
                        crate::findui::apply_choice(ui, &context, value.clone());
                    }
                }
                Sheet::None => close_sheet(ui),
            }
        }
        _ => {}
    }
}

/* Find results / a picked game, opened from the Find page. */
pub(crate) fn open_results(ui: &HomeWindow, spec: String, title: String) {
    let card = HomeCard {
        key: spec.into(),
        kind: KIND_RESULTS,
        title: title.into(),
        available: true,
        ..Default::default()
    };
    open_grid(ui, &card);
}

/* ---------------------------------------------------------------- */
/* Find view results                                                */
/* ---------------------------------------------------------------- */

/* Covers in the strip: the first ones (the rest is in the grid). */
const FIND_STRIP: usize = 40;

pub(crate) fn set_find_results(ui: &HomeWindow, reply: &str, spec: &str, more: String) {
    let games = parse_games(reply);
    STATE.with(|st| {
        let mut st = st.borrow_mut();
        st.find = games.into_iter().take(FIND_STRIP).collect();
        st.find_spec = spec.to_owned();
        st.find_more = if reply.lines().filter(|l| l.starts_with("game=")).count() > 0 { more } else { String::new() };
    });
    ui.set_find_result_index(0);
    build_find(ui);
}

fn build_find(ui: &HomeWindow) {
    let (snap, games, more, spec) = STATE.with(|st| {
        let st = st.borrow();
        (st.snap.clone(), st.find.clone(), st.find_more.clone(), st.find_spec.clone())
    });
    let mut cards: Vec<HomeCard> = games.iter().map(|g| game_card(ui, &snap, g, true)).collect();
    /* The last card opens every result in the library grid. */
    if !more.is_empty() {
        cards.push(HomeCard {
            key: spec.into(),
            kind: KIND_RESULTS,
            title: more.into(),
            aspect: 0.75,
            available: true,
            ..Default::default()
        });
    }
    let n = cards.len() as i32;
    let cards = with_x_units(cards);
    if let Some(m) = set_model(ui.get_find_results(), cards) {
        ui.set_find_results(m);
    }
    ui.set_find_result_index(ui.get_find_result_index().clamp(0, (n - 1).max(0)));
    sync_focus(ui);
}

pub(crate) fn sync_find_focus(ui: &HomeWindow) {
    sync_focus(ui);
}

fn find_card(ui: &HomeWindow) -> Option<HomeCard> {
    ui.get_find_results().row_data(ui.get_find_result_index().max(0) as usize)
}

/* A on a result: play it; on the last card: every result in the grid. */
pub(crate) fn find_confirm(ui: &HomeWindow) {
    let Some(card) = find_card(ui) else { return };
    if card.kind == KIND_RESULTS {
        open_results(ui, card.key.to_string(), tr(ui, 837, "Results"));
    } else {
        launch_by_id(ui, card.key.as_str(), card.available);
    }
}

pub(crate) fn find_details(ui: &HomeWindow) {
    if let Some(card) = find_card(ui).filter(|c| c.kind == KIND_GAME) {
        let cover = card.has_cover.then(|| card.cover.clone());
        crate::gameui::open_details(ui, card.key.as_str(), card.title.as_str(), cover);
    }
}

pub(crate) fn library_request(command: &str) -> String {
    library_command(command).unwrap_or_default()
}
