/*
 * nuubos-theme-build: the theme compiler and validator (EPIC-008,
 * docs/dev/theming.md "Compilation on install").
 *
 *   nuubos-theme-build [--themes DIR]... [--strip PREFIX] [--check] SRC [OUT]
 *
 * SRC is a theme folder: theme.json (format 2) or theme.conf (format 1,
 * a Mood: read as a colour variant of the default theme). `extends` is
 * looked up in the --themes folders (built-ins first). Without --check
 * the compiled theme is written to OUT (default SRC/compiled); --strip
 * removes a prefix from the absolute paths of a base theme's assets
 * (the image build compiles inside the target folder):
 *
 *   manifest.conf        id, name, author, version, license, moods ...
 *   tokens-<mood>.conf   every token resolved: colours (bare names, as
 *                        Moods had them), shape.*, font.*, motion.*,
 *                        sound.*, music.* (paths relative to SRC)
 *   components.conf      variant + parameters + states, flattened
 *   screens.conf         presets and their parameters, flattened
 *   layout-<class>.tsv   free-layout elements resolved to rectangles for
 *                        each screen class (4:3, 3:2, 1:1, 16:9)
 *   games.conf           bezels and shaders, flattened
 *
 * stdout: "WARN <text>" lines, then "OK <id> <version>" or one
 * "ERR <code> <text>" per error. Exit status 0 only for OK. A theme is
 * data: nothing in it is executed, every path stays inside SRC.
 */

use serde_json::{Map, Value};
use std::collections::{BTreeMap, HashSet};
use std::fmt::Write as _;
use std::fs;
use std::path::{Path, PathBuf};

/* The nuubOS version this compiler belongs to: `min_nuubos` above it is
 * refused. */
const NUUBOS_VERSION: &str = "1.1";
const DEFAULT_THEME: &str = "nuubos";
const MAX_EXTENDS: usize = 4;
const MAX_PACKAGE: u64 = 64 << 20;
const MAX_FONT: u64 = 8 << 20;
const MAX_SOUND: u64 = 1 << 20;
const MAX_MUSIC: u64 = 16 << 20;
const MAX_IMAGE_SIDE: u32 = 4096;

/* Colour tokens: the 15 of format 1 (theme.slint `Theme`), then the ones
 * format 2 adds. Every one must be set once `extends` is resolved: the
 * default theme sets them all. */
const COLORS: &[&str] = &[
    "accent", "accent-light", "accent-muted", "accent-text", "focus-fill", "text",
    "text-secondary", "text-dim", "text-faint", "text-disabled", "background", "surface",
    "border", "border-soft", "warning",
    /* format 2 */
    "success", "danger", "notice", "dimmed", "avatar-fill",
];
const FORMAT1_COLORS: usize = 15;

/* Readability (format 2 refuses, format 1 warns: Moods installed before
 * keep working). Today's twelve Moods clear these by a wide margin. */
const CONTRAST: &[(&str, &str, f64, bool)] = &[
    ("text", "background", 7.0, true),
    ("text", "surface", 7.0, true),
    ("text", "focus-fill", 4.5, true),
    ("text-secondary", "surface", 4.5, true),
    ("accent-text", "focus-fill", 4.5, true),
    ("accent", "background", 3.0, true),
    ("text-dim", "background", 4.5, false),
    ("text-faint", "surface", 3.0, false),
    ("notice", "background", 3.0, false),
    ("danger", "background", 3.0, false),
    ("success", "background", 3.0, false),
];

/* Numbers: (key, min, max). */
/* "shape": { "corners": { "small": 8, ... }, "border": 1 }: (name in the
 * file, compiled token, min, max). */
const CORNERS: &[(&str, &str, f64, f64)] = &[
    ("tiny", "radius-xs", 0.0, 48.0), ("small", "radius-s", 0.0, 48.0), ("medium", "radius-m", 0.0, 48.0),
    ("large", "radius-l", 0.0, 48.0), ("huge", "radius-xl", 0.0, 64.0),
];
/* The system cues audiod plays (/usr/share/nuubos/audio/system/<cue>.wav);
 * boot/restart/poweroff stay nuubOS's (they play with nobody signed in). */
const SOUNDS: &[&str] = &["navigation", "select", "back", "error", "launch", "quick-settings", "screenshot"];
const PAGE_TRANSITIONS: &[&str] = &["slide", "fade", "none"];
const EASINGS: &[&str] = &["ease", "ease-in", "ease-out", "ease-in-out", "linear"];

/* Components and their variants (what nuubUI draws natively). */
const COMPONENTS: &[(&str, &[&str])] = &[
    ("game_card", &["cover"]),
    ("focus", &["ring", "border"]),
    ("system_logo", &["glyph", "text", "image"]),
    ("list_row", &["card", "flat", "pill"]),
    ("chevron", &["arrow", "triangle", "plus", "none"]),
    ("section_title", &["default"]),
    ("button", &["default"]),
    ("background", &["solid", "gradient", "image", "per_system"]),
    ("top_bar", &["default", "minimal"]),
    ("bottom_bar", &["default", "minimal"]),
    ("quick_menu", &["panel", "sheet"]),
    ("popup", &["card"]),
    ("toast", &["pill", "card"]),
    ("user_picker", &["carousel", "list", "grid"]),
    ("toggle", &["switch", "square", "checkbox", "radio"]),
    ("slider", &["line", "thin"]),
    ("keyboard", &["default"]),
    /* Settings' category menu and page titles, an app's page header, the
     * volume / brightness indicator (theming.md "Controls style"). */
    ("settings_menu", &["default"]),
    ("page_title", &["default"]),
    ("app_page", &["gradient", "solid", "none"]),
    ("osd", &["card", "pill", "bar"]),
];
/* Top bar items and their smallest width (logical px; the user's name
 * elides, controllers turn compact). */
const TOP_BAR_ITEMS: &[(&str, f64)] = &[
    ("user", 88.0), ("clock", 76.0), ("controllers", 60.0), ("audio", 52.0),
    ("wifi", 25.0), ("battery", 32.0), ("battery_percent", 48.0),
];
const TOP_BAR_GAP: f64 = 8.0;
/* Bottom bar (Home and a system's games; elsewhere its hints are the
 * page's own): the hints, at their English width. */
const BOTTOM_BAR_ITEMS: &[(&str, f64)] = &[
    ("confirm", 70.0), ("details", 90.0), ("back", 70.0), ("find", 100.0), ("settings", 130.0), ("menu", 80.0),
];
const BOTTOM_BAR_GAP: f64 = 20.0;
const BAR_W: f64 = 640.0;

const SCREENS: &[&str] =
    &["home", "system_list", "game_list", "game_details", "start_game", "quick_menu"];
const HOME_ROWS: &[&str] = &["recent", "systems", "collections", "apps"];
const PRESETS: &[&str] = &["carousel", "grid", "list", "shelf", "showcase", "fullart", "wheel"];
const KINDS: &[&str] = &[
    "rect", "image", "text", "list", "clock", "battery", "wifi", "logo", "cover", "video", "hints",
    /* Every piece of nuubOS's bars as an element of its own (the Theme
     * Studio's "everything is an element", the user 2026-12-23). */
    "user", "controllers", "audio", "battery_percent", "hint",
    /* Game Details as base parts the theme places and styles itself
     * (theming.md "Game Details parts", the user 2026-12-23). */
    "actions", "chips", "description", "caption", "backdrop",
    /* Start Game's large preview of the chosen save (theming.md "Start
     * Game parts"): the `saves` list then holds only the save cards. */
    "save_preview",
];
const DETAIL_PARTS: &[&str] = &["actions", "chips", "description", "caption", "backdrop"];
/* The button hints a `hint` element can show (bind). */
const HINT_BINDS: &[&str] = &["confirm", "details", "back", "find", "settings", "menu"];
const LIST_LAYOUTS: &[&str] = &["carousel", "grid", "list", "wheel", "shelf", "hero"];
const LIST_BINDS: &[&str] = &["systems", "games", "rows", "collections", "recent", "apps", "details", "saves"];
const TEXT_BINDS: &[&str] = &[
    "game.name", "game.meta", "game.system", "game.year", "game.players", "game.genre", "game.playtime", "game.last_played",
    "system.name", "system.count", "section.title", "clock", "battery", "wifi", "user.name",
    /* Inside a list's card template: the card's own data. */
    "item.title", "item.detail", "item.system", "item.last_played", "item.playtime", "item.tag",
];
const CONDITIONS: &[&str] = &["focused", "unfocused", "selected", "has_art", "no_art", "battery_low"];
/* Words, not codes: a theme file is read by people (theming.md). */
const ANCHORS: &[(&str, f64, f64)] = &[
    ("top-left", 0.0, 0.0), ("top", 0.5, 0.0), ("top-right", 1.0, 0.0),
    ("left", 0.0, 0.5), ("center", 0.5, 0.5), ("right", 1.0, 0.5),
    ("bottom-left", 0.0, 1.0), ("bottom", 0.5, 1.0), ("bottom-right", 1.0, 1.0),
];
/* Screen classes: logical size nuubUI lays out (720x720 is 640x640 at
 * scale 1.125; HDMI is 1280x720). u = height / 480. */
const CLASSES: &[(&str, f64, f64)] =
    &[("4:3", 640.0, 480.0), ("3:2", 720.0, 480.0), ("1:1", 640.0, 640.0), ("16:9", 1280.0, 720.0)];
/* Text smaller than this (logical px, at text size 1.0) is refused. */
const MIN_TEXT_PX: f64 = 11.0;

const SHADERS: &[&str] = &["sharp", "smooth", "pixel", "grid", "crt"];
const DECOR_SIDES: &[&str] = &["left", "right", "top", "bottom"];

const TOP_KEYS: &[&str] = &[
    "format", "id", "name", "author", "version", "license", "min_nuubos", "extends",
    "description", "preview", "moods", "fonts", "shape", "motion", "sounds", "music",
    "components", "screens", "games", "overrides",
];

struct Report {
    errors: Vec<(String, String)>,
    warnings: Vec<String>,
}

impl Report {
    /* Taste is the author's (the user 2026-12-23: "flessibilità massima"):
     * contrast, small text and elements past the edge are advice the
     * editor shows, not a refusal. What would break the console (no game
     * list, bad files, out-of-range values) stays an error. */
    fn err(&mut self, code: &str, text: impl Into<String>) {
        if matches!(code, "contrast" | "readability" | "offscreen") {
            self.warnings.push(format!("{code}: {}", text.into()));
        } else {
            self.errors.push((code.to_owned(), text.into()));
        }
    }
    fn warn(&mut self, text: impl Into<String>) {
        self.warnings.push(text.into());
    }
}

/* ------------------------------------------------------------------ */
/* Loading                                                            */
/* ------------------------------------------------------------------ */

struct Source {
    dir: PathBuf,
    format: u64,
    doc: Map<String, Value>,
}

fn valid_id(s: &str) -> bool {
    let b = s.as_bytes();
    !b.is_empty()
        && b.len() <= 32
        && (b[0].is_ascii_lowercase() || b[0].is_ascii_digit())
        && b.iter().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || *c == b'-')
}

fn valid_version(s: &str) -> bool {
    let parts: Vec<&str> = s.split('.').collect();
    (1..=3).contains(&parts.len())
        && parts.iter().all(|p| !p.is_empty() && p.len() <= 5 && p.bytes().all(|c| c.is_ascii_digit()))
}

fn version_ge(a: &str, b: &str) -> bool {
    let pa: Vec<u64> = a.split('.').map(|p| p.parse().unwrap_or(0)).collect();
    let pb: Vec<u64> = b.split('.').map(|p| p.parse().unwrap_or(0)).collect();
    for i in 0..pa.len().max(pb.len()) {
        let (x, y) = (pa.get(i).copied().unwrap_or(0), pb.get(i).copied().unwrap_or(0));
        if x != y {
            return x > y;
        }
    }
    true
}

/* A format 1 Mood as format 2 data: one mood, its colours. */
fn read_format1(dir: &Path, r: &mut Report) -> Option<Map<String, Value>> {
    let text = fs::read_to_string(dir.join("theme.conf")).ok()?;
    let mut doc = Map::new();
    let mut colors = Map::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some((k, v)) = line.split_once('=') else {
            r.err("syntax", format!("theme.conf: {line}"));
            continue;
        };
        let v = v.trim();
        match k.trim() {
            "FORMAT" => {
                if v != "1" {
                    r.err("format", "theme.conf FORMAT is not 1");
                }
            }
            "ID" => drop(doc.insert("id".into(), v.into())),
            "NAME" => drop(doc.insert("name".into(), v.into())),
            "AUTHOR" => drop(doc.insert("author".into(), v.into())),
            "VERSION" => drop(doc.insert("version".into(), v.into())),
            "DESCRIPTION" => drop(doc.insert("description".into(), v.into())),
            "LICENSE" => drop(doc.insert("license".into(), v.into())),
            "PREVIEW" => drop(doc.insert("preview".into(), v.into())),
            /* nuubUI 0.5 = nuubOS 1.0/1.1: the last nuubUI version of
             * format 1; a Mood needing a later one is not for us. */
            "MIN_NUUBUI" => {
                if !valid_version(v) || !version_ge("0.5", v) {
                    r.err("incompatible", format!("theme.conf: MIN_NUUBUI {v}"));
                }
            }
            k if COLORS[..FORMAT1_COLORS].contains(&k) => drop(colors.insert(k.into(), v.into())),
            k => r.err("token", format!("theme.conf: unknown key {k}")),
        }
    }
    let id = doc.get("id").and_then(Value::as_str).unwrap_or_default().to_owned();
    let name = doc.get("name").cloned().unwrap_or(Value::from(id.clone()));
    if id != DEFAULT_THEME {
        doc.insert("extends".into(), DEFAULT_THEME.into());
    }
    let mut mood = Map::new();
    mood.insert("name".into(), name);
    mood.insert("colors".into(), Value::Object(colors));
    let mut moods = Map::new();
    moods.insert(if id.is_empty() { "default".into() } else { id }, Value::Object(mood));
    doc.insert("moods".into(), Value::Object(moods));
    Some(doc)
}

fn load(dir: &Path, r: &mut Report) -> Option<Source> {
    let json = dir.join("theme.json");
    if json.is_file() {
        let text = match fs::read_to_string(&json) {
            Ok(t) => t,
            Err(e) => {
                r.err("manifest", format!("theme.json: {e}"));
                return None;
            }
        };
        match serde_json::from_str::<Value>(&text) {
            Ok(Value::Object(doc)) => {
                let format = doc.get("format").and_then(Value::as_u64).unwrap_or(0);
                if format != 2 {
                    r.err("format", "theme.json needs \"format\": 2");
                    return None;
                }
                Some(Source { dir: dir.to_owned(), format, doc })
            }
            Ok(_) => {
                r.err("syntax", "theme.json is not an object");
                None
            }
            Err(e) => {
                r.err("syntax", format!("theme.json: {e}"));
                None
            }
        }
    } else if dir.join("theme.conf").is_file() {
        read_format1(dir, r).map(|doc| Source { dir: dir.to_owned(), format: 1, doc })
    } else {
        r.err("manifest", format!("no theme.json or theme.conf in {}", dir.display()));
        None
    }
}

/* ------------------------------------------------------------------ */
/* extends                                                            */
/* ------------------------------------------------------------------ */

/* Objects merge key by key, anything else is replaced. */
fn merge(base: &mut Value, over: &Value) {
    match (base, over) {
        (Value::Object(b), Value::Object(o)) => {
            for (k, v) in o {
                match b.get_mut(k) {
                    Some(bv) => merge(bv, v),
                    None => drop(b.insert(k.clone(), v.clone())),
                }
            }
        }
        (b, o) => *b = o.clone(),
    }
}

/* Asset paths stay relative to the theme that named them: a theme that
 * extends another keeps the base's assets in the base's folder. */
fn rebase_assets(v: &mut Value, prefix: &str) {
    match v {
        Value::Object(m) => {
            for (k, x) in m.iter_mut() {
                if let Value::String(s) = x {
                    if is_asset_key(k) && !s.is_empty() && !s.starts_with('@') {
                        *s = format!("@{prefix}/{s}");
                    }
                } else {
                    rebase_assets(x, prefix);
                }
            }
        }
        Value::Array(a) => a.iter_mut().for_each(|x| rebase_assets(x, prefix)),
        _ => {}
    }
}

fn is_asset_key(k: &str) -> bool {
    matches!(k, "ui" | "title" | "image" | "frame" | "texture" | "preview" | "file")
        || SOUNDS.contains(&k)
        || k == "home"
}

fn find_theme(id: &str, roots: &[PathBuf]) -> Option<PathBuf> {
    roots.iter().map(|r| r.join(id)).find(|d| d.join("theme.json").is_file() || d.join("theme.conf").is_file())
}

/* The theme with every base below it merged, the moods of the nearest
 * theme that names any (each mood's colours on top of the base's first). */
fn resolve(src: &Source, roots: &[PathBuf], r: &mut Report) -> Map<String, Value> {
    let mut chain: Vec<Map<String, Value>> = vec![src.doc.clone()];
    let mut seen: HashSet<String> = HashSet::new();
    if let Some(id) = src.doc.get("id").and_then(Value::as_str) {
        seen.insert(id.to_owned());
    }
    let mut next = src.doc.get("extends").and_then(Value::as_str).map(str::to_owned);
    if next.is_none() && src.doc.get("id").and_then(Value::as_str) != Some(DEFAULT_THEME) {
        next = Some(DEFAULT_THEME.into());
    }
    while let Some(id) = next.take() {
        if !valid_id(&id) {
            r.err("extends", format!("bad base id {id}"));
            break;
        }
        if !seen.insert(id.clone()) {
            r.err("extends", format!("{id} extends itself"));
            break;
        }
        if chain.len() > MAX_EXTENDS {
            r.err("extends", "more than 4 bases");
            break;
        }
        let Some(dir) = find_theme(&id, roots) else {
            r.err("extends", format!("base theme {id} is not installed"));
            break;
        };
        let mut sub = Report { errors: vec![], warnings: vec![] };
        let Some(base) = load(&dir, &mut sub) else {
            r.err("extends", format!("base theme {id} does not load"));
            break;
        };
        let mut doc = base.doc;
        let mut v = Value::Object(doc);
        rebase_assets(&mut v, &dir.to_string_lossy());
        doc = match v {
            Value::Object(m) => m,
            _ => unreachable!(),
        };
        next = doc.get("extends").and_then(Value::as_str).map(str::to_owned);
        if next.is_none() && id != DEFAULT_THEME {
            next = Some(DEFAULT_THEME.into());
        }
        chain.push(doc);
    }
    /* Base first. */
    let mut out = Value::Object(Map::new());
    let mut base_colors = Value::Object(Map::new());
    let mut moods: Option<Map<String, Value>> = None;
    for doc in chain.iter().rev() {
        let mut d = doc.clone();
        if let Some(Value::Object(m)) = d.remove("moods") {
            let mut resolved = Map::new();
            for (mid, mood) in &m {
                let mut colors = base_colors.clone();
                if let Some(c) = mood.get("colors") {
                    merge(&mut colors, c);
                }
                let mut mv = mood.clone();
                if let Value::Object(mm) = &mut mv {
                    mm.insert("colors".into(), colors);
                }
                resolved.insert(mid.clone(), mv);
            }
            if let Some((_, first)) = resolved.iter().next() {
                base_colors = first.get("colors").cloned().unwrap_or(Value::Object(Map::new()));
            }
            moods = Some(resolved);
        }
        for meta in ["id", "name", "author", "version", "license", "min_nuubos", "description", "preview", "extends"] {
            if let Value::Object(o) = &mut out {
                o.remove(meta);
            }
        }
        merge(&mut out, &Value::Object(d));
    }
    let mut out = match out {
        Value::Object(m) => m,
        _ => unreachable!(),
    };
    out.insert("moods".into(), Value::Object(moods.unwrap_or_default()));
    out
}

/* ------------------------------------------------------------------ */
/* Values                                                             */
/* ------------------------------------------------------------------ */

fn parse_hex(s: &str) -> Option<[u8; 4]> {
    let h = s.strip_prefix('#')?;
    if !(h.len() == 6 || h.len() == 8) || !h.bytes().all(|c| c.is_ascii_hexdigit()) {
        return None;
    }
    let n = |i: usize| u8::from_str_radix(&h[i..i + 2], 16).ok();
    Some([n(0)?, n(2)?, n(4)?, if h.len() == 8 { n(6)? } else { 255 }])
}

/* A colour value: #RRGGBB(AA) or the name of a colour token. */
fn color_value(v: &str, colors: &BTreeMap<String, String>) -> Option<String> {
    if parse_hex(v).is_some() {
        return Some(v.to_ascii_lowercase());
    }
    colors.get(v).cloned()
}

fn luminance(c: [u8; 4]) -> f64 {
    let ch = |x: u8| {
        let v = x as f64 / 255.0;
        if v <= 0.03928 { v / 12.92 } else { ((v + 0.055) / 1.055).powf(2.4) }
    };
    0.2126 * ch(c[0]) + 0.7152 * ch(c[1]) + 0.0722 * ch(c[2])
}

fn contrast(a: [u8; 4], b: [u8; 4]) -> f64 {
    let (x, y) = (luminance(a), luminance(b));
    (x.max(y) + 0.05) / (x.min(y) + 0.05)
}

/* The extra style keys of a component (theming.md "Controls style"). */
enum Style {
    Color,
    Num(f64, f64),
    Words(&'static [&'static str]),
    Bool,
}
const FONT_PICK: &[&str] = &["ui", "title"];
/* Bar pieces that take a picture of their own (`icon`). */
const BAR_ICON_KINDS: &[&str] = &["user", "controllers", "audio", "wifi", "battery"];
fn style_keys(name: &str) -> &'static [(&'static str, Style)] {
    match name {
        "list_row" => &[
            ("text", Style::Color), ("focus_text", Style::Color), ("detail", Style::Color), ("value", Style::Color),
            ("border", Style::Color), ("border_w", Style::Num(0.0, 6.0)), ("size", Style::Num(12.0, 24.0)),
            ("weight", Style::Num(300.0, 900.0)), ("font", Style::Words(FONT_PICK)),
            ("separator", Style::Color), ("uppercase", Style::Bool),
        ],
        "button" => &[
            ("text", Style::Color), ("focus_text", Style::Color), ("border", Style::Color), ("border_w", Style::Num(0.0, 6.0)),
            ("weight", Style::Num(300.0, 900.0)), ("font", Style::Words(FONT_PICK)),
            ("size", Style::Num(12.0, 22.0)), ("uppercase", Style::Bool), ("shadow", Style::Num(0.0, 12.0)),
        ],
        "section_title" => &[
            ("font", Style::Words(FONT_PICK)), ("decoration", Style::Words(&["none", "line", "underline"])),
            ("decoration_color", Style::Color), ("letter_spacing", Style::Num(0.0, 4.0)),
        ],
        "top_bar" => &[
            ("text", Style::Color), ("size", Style::Num(12.0, 28.0)), ("weight", Style::Num(300.0, 900.0)),
            ("font", Style::Words(FONT_PICK)), ("uppercase", Style::Bool),
        ],
        "bottom_bar" => &[
            ("text", Style::Color), ("size", Style::Num(11.0, 24.0)), ("weight", Style::Num(300.0, 900.0)),
            ("font", Style::Words(FONT_PICK)), ("uppercase", Style::Bool), ("show", Style::Words(&["both", "icon", "label"])),
        ],
        "chevron" => &[("size", Style::Num(12.0, 32.0))],
        "toggle" => &[
            ("off", Style::Color), ("knob", Style::Color), ("knob_off", Style::Color),
            ("width", Style::Num(28.0, 80.0)), ("height", Style::Num(14.0, 40.0)), ("knob_size", Style::Num(4.0, 36.0)),
            ("knob_off_size", Style::Num(4.0, 36.0)), ("border", Style::Color), ("border_w", Style::Num(0.0, 4.0)),
            ("icon", Style::Words(&["none", "check", "dot"])), ("shadow", Style::Num(0.0, 8.0)),
        ],
        "slider" => &[
            ("track", Style::Color), ("knob", Style::Color),
            ("knob_shape", Style::Words(&["bar", "round", "square", "none"])), ("thickness", Style::Num(2.0, 14.0)),
            ("knob_size", Style::Num(6.0, 32.0)), ("radius", Style::Num(0.0, 12.0)),
            ("knob_border", Style::Color), ("knob_border_w", Style::Num(0.0, 4.0)),
        ],
        "popup" => &[("border", Style::Color), ("border_w", Style::Num(0.0, 6.0))],
        "quick_menu" => &[("border", Style::Color), ("border_w", Style::Num(0.0, 6.0)), ("side", Style::Words(&["left", "right"]))],
        "settings_menu" => &[
            ("fill", Style::Color), ("focus_fill", Style::Color), ("text", Style::Color), ("focus_text", Style::Color),
            ("font", Style::Words(FONT_PICK)),
        ],
        "page_title" => &[
            ("color", Style::Color), ("size", Style::Num(18.0, 36.0)), ("weight", Style::Num(300.0, 900.0)),
            ("font", Style::Words(FONT_PICK)),
        ],
        "app_page" => &[("color", Style::Color)],
        "keyboard" => &[("fill", Style::Color), ("key", Style::Color), ("key_focus", Style::Color), ("text", Style::Color)],
        "osd" => &[
            ("fill", Style::Color), ("text", Style::Color), ("border", Style::Color), ("border_w", Style::Num(0.0, 6.0)),
            ("position", Style::Words(&["bottom", "top", "center"])),
        ],
        "toast" => &[("text", Style::Color), ("border", Style::Color), ("border_w", Style::Num(0.0, 6.0))],
        _ => &[],
    }
}

fn num(v: &Value) -> Option<f64> {
    v.as_f64()
}

fn text_ok(s: &str, max: usize) -> bool {
    !s.is_empty() && s.chars().count() <= max && !s.chars().any(char::is_control)
}

/* ------------------------------------------------------------------ */
/* Assets                                                             */
/* ------------------------------------------------------------------ */

struct Assets {
    root: PathBuf,
    total: u64,
    seen: HashSet<PathBuf>,
    /* Image build: the target folder prefix of a base theme's path. */
    strip: String,
    /* The file the last successful check() resolved. */
    last: Option<PathBuf>,
}

impl Assets {
    /* A file a theme names: relative, inside its own folder (or a base's,
     * "@<dir>/<file>" after rebase), a regular file, not a link. Returns
     * the path as written into the compiled tokens. */
    fn check(&mut self, what: &str, v: &str, exts: &[&str], max: u64, r: &mut Report) -> Option<String> {
        let (base, rel) = match v.strip_prefix('@') {
            Some(rest) => {
                let (d, f) = rest.rsplit_once('/').unwrap_or(("", rest));
                /* "@/x" = the theme being compiled, after a rebase of
                 * itself; else a base theme's folder. */
                let d = if d.is_empty() { self.root.clone() } else { PathBuf::from(d) };
                (d, f.to_owned())
            }
            None => (self.root.clone(), v.to_owned()),
        };
        let p = Path::new(&rel);
        if rel.is_empty()
            || p.is_absolute()
            || p.components().any(|c| !matches!(c, std::path::Component::Normal(_)))
        {
            r.err("asset", format!("{what}: {v} is not a path inside the theme"));
            return None;
        }
        let ext = p.extension().and_then(|e| e.to_str()).unwrap_or("").to_ascii_lowercase();
        if !exts.contains(&ext.as_str()) {
            r.err("asset", format!("{what}: {v} is not one of {}", exts.join(", ")));
            return None;
        }
        let full = base.join(p);
        let meta = match fs::symlink_metadata(&full) {
            Ok(m) => m,
            Err(_) => {
                r.err("asset", format!("{what}: {v} is missing"));
                return None;
            }
        };
        if !meta.file_type().is_file() {
            r.err("asset", format!("{what}: {v} is not a file"));
            return None;
        }
        if meta.len() > max {
            r.err("budget", format!("{what}: {v} is larger than {} KiB", max >> 10));
            return None;
        }
        self.last = Some(full.clone());
        if full.starts_with(&self.root) && self.seen.insert(full.clone()) {
            self.total += meta.len();
        }
        /* audiod's player takes PCM WAV, 16 bit, mono or stereo. */
        if ext == "wav" && !pcm_wav(&full) {
            r.err("asset", format!("{what}: {v} is not a 16 bit PCM WAV"));
        }
        if matches!(ext.as_str(), "png" | "jpg" | "jpeg") {
            match image::image_dimensions(&full) {
                Ok((w, h)) if w <= MAX_IMAGE_SIDE && h <= MAX_IMAGE_SIDE => {}
                Ok((w, h)) => r.err("budget", format!("{what}: {v} is {w}x{h}, at most {MAX_IMAGE_SIDE} a side")),
                Err(_) => r.err("asset", format!("{what}: {v} is not a readable image")),
            }
        }
        Some(if full.starts_with(&self.root) {
            full.strip_prefix(&self.root).unwrap().to_string_lossy().into_owned()
        } else {
            let f = full.to_string_lossy().into_owned();
            match f.strip_prefix(self.strip.as_str()) {
                Some(rest) if !self.strip.is_empty() && rest.starts_with('/') => rest.to_owned(),
                _ => f,
            }
        })
    }
}

/* A radius: a corner name (resolved from the theme's shape) or 0..48 px. */
fn corner_px(v: &Value, base: &[(String, String)]) -> Option<f64> {
    match v {
        Value::String(s) => CORNERS
            .iter()
            .find(|c| c.0 == s)
            .and_then(|c| base.iter().find(|b| b.0 == format!("shape.{}", c.1)))
            .and_then(|b| b.1.parse::<f64>().ok()),
        v => num(v).filter(|x| (0.0..=48.0).contains(x)),
    }
}

/* A bar's zones (top_bar, bottom_bar): ordered lists of its native items.
 * An item left out is not shown, none is essential (user 2026-12-22);
 * each at most once; they must fit the narrowest class (640 logical px)
 * at their smallest (bottom bar: English labels). */
fn bar_zones(bar: &str, m: &Map<String, Value>, items: &[(&str, f64)], gap: f64, out: &mut Vec<(String, String)>, r: &mut Report) {
    if !(m.contains_key("left") || m.contains_key("center") || m.contains_key("right")) {
        return;
    }
    let mut seen = HashSet::new();
    let mut width = |zone: &str, r: &mut Report| -> f64 {
        let Some(v) = m.get(zone) else { return 0.0 };
        let Some(list) = v.as_array() else {
            r.err("component", format!("{bar}.{zone} is a list of items"));
            return 0.0;
        };
        let mut w = 0.0;
        for it in list {
            let name = it.as_str().unwrap_or("");
            match items.iter().find(|i| i.0 == name) {
                Some(i) if seen.insert(name.to_owned()) => w += i.1 + if w > 0.0 { gap } else { 0.0 },
                Some(_) => r.err("component", format!("{bar}: {name} is used twice")),
                None => r.err("component", format!("{bar}.{zone}: {name} is not one of {}",
                    items.iter().map(|i| i.0).collect::<Vec<_>>().join(", "))),
            }
        }
        w
    };
    let (l, c, rt) = (width("left", r), width("center", r), width("right", r));
    /* Also with every zone empty (an empty list writes no line). */
    out.push((format!("{bar}.zones"), "1".into()));
    let side = if c > 0.0 { (BAR_W - c) / 2.0 - 12.0 } else { (BAR_W - 12.0) / 2.0 };
    if c > 0.0 && (l + 18.0 > side || rt + 18.0 > side) || c == 0.0 && l + rt + 36.0 + gap > BAR_W {
        r.err("offscreen", format!("{bar}: the items do not fit a 640 px wide screen"));
    }
}

/* Width of a sample line in em (sum of advances at 1 ppem), and the same
 * for Cantarell Regular, nuubUI's font (measured with --measure). */
const WIDTH_SAMPLE: &str = "The quick brown fox jumps over the lazy dog 0123456789";
const REFERENCE_WIDTH: f64 = 25.5662;

fn text_width(path: &Path) -> Option<f64> {
    use skrifa::instance::{LocationRef, Size};
    use skrifa::MetadataProvider;
    let data = fs::read(path).ok()?;
    let font = skrifa::FontRef::new(&data).ok()?;
    let charmap = font.charmap();
    let metrics = font.glyph_metrics(Size::new(1.0), LocationRef::default());
    let mut w = 0.0;
    for ch in WIDTH_SAMPLE.chars() {
        w += metrics.advance_width(charmap.map(ch)?)? as f64;
    }
    Some(w)
}

fn pcm_wav(path: &Path) -> bool {
    let Ok(d) = fs::read(path) else { return false };
    if d.len() < 12 || &d[0..4] != b"RIFF" || &d[8..12] != b"WAVE" {
        return false;
    }
    let mut i = 12;
    while i + 8 <= d.len() {
        let size = u32::from_le_bytes([d[i + 4], d[i + 5], d[i + 6], d[i + 7]]) as usize;
        if &d[i..i + 4] == b"fmt " && i + 8 + 16 <= d.len() {
            let f = &d[i + 8..];
            let format = u16::from_le_bytes([f[0], f[1]]);
            let channels = u16::from_le_bytes([f[2], f[3]]);
            let rate = u32::from_le_bytes([f[4], f[5], f[6], f[7]]);
            let bits = u16::from_le_bytes([f[14], f[15]]);
            return format == 1 && (1..=2).contains(&channels) && (8000..=48000).contains(&rate) && bits == 16;
        }
        i += 8 + size + (size & 1);
    }
    false
}

/* ------------------------------------------------------------------ */
/* Flattening (components, screens, games)                            */
/* ------------------------------------------------------------------ */

fn flatten(prefix: &str, v: &Value, out: &mut Vec<(String, String)>) {
    match v {
        Value::Object(m) => {
            for (k, x) in m {
                flatten(&if prefix.is_empty() { k.clone() } else { format!("{prefix}.{k}") }, x, out);
            }
        }
        Value::Array(a) => {
            for (i, x) in a.iter().enumerate() {
                flatten(&format!("{prefix}.{i}"), x, out);
            }
        }
        Value::String(s) => out.push((prefix.to_owned(), s.replace(['\n', '\t'], " "))),
        Value::Number(n) => out.push((prefix.to_owned(), n.to_string())),
        Value::Bool(b) => out.push((prefix.to_owned(), b.to_string())),
        Value::Null => {}
    }
}

fn conf(lines: &[(String, String)]) -> String {
    let mut s = String::new();
    for (k, v) in lines {
        let _ = writeln!(s, "{k}={v}");
    }
    s
}

/* Parameters of a component/state/preset: numbers, booleans, colour
 * tokens or literals, token names of shape. Strings that look like
 * colours must be valid ones. */
fn check_params(what: &str, m: &Map<String, Value>, skip: &[&str], colors: &BTreeMap<String, String>, assets: &mut Assets, r: &mut Report) {
    for (k, v) in m {
        if skip.contains(&k.as_str()) {
            continue;
        }
        match v {
            Value::Number(_) | Value::Bool(_) => {}
            Value::String(s) if k == "frame" || k == "image" || k == "texture" || k == "sticker" => {
                assets.check(&format!("{what}.{k}"), s, &["png", "jpg", "jpeg"], MAX_PACKAGE, r);
            }
            Value::String(s) if s.starts_with('#') => {
                if parse_hex(s).is_none() {
                    r.err("value", format!("{what}.{k}: {s} is not a colour"));
                }
            }
            Value::String(s) if colors.contains_key(s) || CORNERS.iter().any(|c| c.0 == s) => {}
            Value::String(_) => {}
            Value::Array(a) if a.iter().all(|x| x.is_number()) => {}
            _ => r.warn(format!("{what}.{k}: ignored (not a parameter)")),
        }
    }
}

/* ------------------------------------------------------------------ */
/* Free layout                                                        */
/* ------------------------------------------------------------------ */

#[derive(Clone, Copy)]
struct Rect {
    x: f64,
    y: f64,
    w: f64,
    h: f64,
}

/* A length: number = u, "N%" = of the parent's side. */
fn length(v: Option<&Value>, parent: f64, u: f64) -> Option<f64> {
    match v? {
        Value::Number(n) => n.as_f64().map(|n| n * u),
        Value::String(s) => s.strip_suffix('%')?.trim().parse::<f64>().ok().map(|p| p / 100.0 * parent),
        _ => None,
    }
}

fn pair<'a>(e: &'a Map<String, Value>, k: &str) -> Option<(Option<&'a Value>, Option<&'a Value>)> {
    match e.get(k) {
        None => None,
        Some(Value::Array(a)) if a.len() == 2 => Some((a.first(), a.get(1))),
        Some(_) => Some((None, None)),
    }
}

fn anchor(e: &Map<String, Value>, k: &str, default: (f64, f64)) -> Option<(f64, f64)> {
    match e.get(k) {
        None => Some(default),
        Some(Value::String(s)) => ANCHORS.iter().find(|a| a.0 == s).map(|a| (a.1, a.2)),
        Some(_) => None,
    }
}

struct LayoutCtx<'a> {
    screen: &'a str,
    class: &'a str,
    u: f64,
    colors: &'a BTreeMap<String, String>,
    overrides: Option<&'a Map<String, Value>>,
    ids: HashSet<String>,
    lists: Vec<String>,
    tsv: String,
    z: usize,
    /* Home's engine lists for the d-pad check (nav_reach). */
    navs: Vec<NavList>,
}

/* A Home list as the d-pad sees it (themelists.rs move_focus/neighbour). */
struct NavList {
    id: String,
    rect: Rect,
    /* up, down, left, right: a named list, "" = the nearest one. */
    nav: [String; 4],
    /* Wraps round along its axis (wheel by default, or wrap: true). */
    wrap: bool,
    /* Moves along left/right (carousel, hero, shelf unless vertical). */
    across: bool,
    grid: bool,
}

/* Every Home list must be reachable from the first one with the d-pad:
 * at its edge a list goes to the list named in that direction or the
 * nearest one that way; a list that wraps round with nothing named
 * along its axis never leaves it that way. Same rules as themelists.rs. */
fn nav_reach(lists: &[NavList]) -> Vec<String> {
    if lists.len() < 2 {
        return vec![];
    }
    let exits = |i: usize| -> Vec<usize> {
        let me = &lists[i];
        let mut out = vec![];
        for dir in 0..4 {
            let along = if me.grid { false } else if me.across { dir >= 2 } else { dir < 2 };
            if along && me.wrap && me.nav[dir].is_empty() {
                continue;
            }
            if !me.nav[dir].is_empty() {
                if let Some(j) = lists.iter().position(|l| l.id == me.nav[dir]) {
                    out.push(j);
                }
                continue;
            }
            let c = |r: &Rect| (r.x + r.w / 2.0, r.y + r.h / 2.0);
            let (mx, my) = c(&me.rect);
            let mut best: Option<(f64, usize)> = None;
            for (j, l) in lists.iter().enumerate() {
                if j == i {
                    continue;
                }
                let (x, y) = c(&l.rect);
                let (dx, dy) = (x - mx, y - my);
                let (al, side) = match dir { 0 => (-dy, dx.abs()), 1 => (dy, dx.abs()), 2 => (-dx, dy.abs()), _ => (dx, dy.abs()) };
                if al <= 1.0 {
                    continue;
                }
                let score = al + side * 2.0;
                if best.is_none_or(|(s, _)| score < s) {
                    best = Some((score, j));
                }
            }
            if let Some((_, j)) = best {
                out.push(j);
            }
        }
        out
    };
    let mut seen = vec![false; lists.len()];
    let mut todo = vec![0];
    seen[0] = true;
    while let Some(i) = todo.pop() {
        for j in exits(i) {
            if !seen[j] {
                seen[j] = true;
                todo.push(j);
            }
        }
    }
    lists.iter().zip(seen).filter(|(_, s)| !s).map(|(l, _)| l.id.clone()).collect()
}

fn layout_elements(ctx: &mut LayoutCtx, elems: &[Value], parent: Rect, parent_id: &str, screen_rect: Rect, assets: &mut Assets, r: &mut Report) {
    for ev in elems {
        let Value::Object(orig) = ev else {
            r.err("layout", format!("{}: an element is not an object", ctx.screen));
            continue;
        };
        let id = orig.get("id").and_then(Value::as_str).unwrap_or("").to_owned();
        let what = format!("{}/{}", ctx.screen, if id.is_empty() { "?" } else { &id });
        if !valid_id(&id.replace('_', "-")) {
            r.err("layout", format!("{what}: needs an id (letters, digits, - or _)"));
            continue;
        }
        if !ctx.ids.insert(id.clone()) {
            r.err("layout", format!("{what}: the id is used twice"));
            continue;
        }
        /* The class override of this element, field by field. */
        let mut e = orig.clone();
        if let Some(Value::Object(o)) = ctx.overrides.and_then(|o| o.get(&id)) {
            let mut v = Value::Object(e);
            merge(&mut v, &Value::Object(o.clone()));
            e = match v {
                Value::Object(m) => m,
                _ => unreachable!(),
            };
        }
        let kind = e.get("kind").and_then(Value::as_str).unwrap_or("");
        if !KINDS.contains(&kind) {
            r.err("layout", format!("{what}: unknown kind {kind:?}"));
            continue;
        }
        /* Hidden (the Studio's eye, also per screen shape through the
         * overrides): kept in theme.json, not laid out. */
        match e.get("hidden") {
            Some(Value::Bool(true)) => continue,
            Some(Value::Bool(false)) | None => {}
            Some(_) => r.err("value", format!("{what}.hidden is true or false")),
        }
        let Some(a) = anchor(&e, "anchor", (0.0, 0.0)) else {
            r.err("layout", format!("{what}: bad anchor"));
            continue;
        };
        let Some(p) = anchor(&e, "pivot", a) else {
            r.err("layout", format!("{what}: bad pivot"));
            continue;
        };
        let zero = Value::from(0);
        let (px, py) = pair(&e, "pos").unwrap_or((Some(&zero), Some(&zero)));
        let Some((sw, sh)) = pair(&e, "size") else {
            r.err("layout", format!("{what}: needs a size [w, h]"));
            continue;
        };
        let (Some(x), Some(y), Some(w), Some(h)) = (
            length(px, parent.w, ctx.u),
            length(py, parent.h, ctx.u),
            length(sw, parent.w, ctx.u),
            length(sh, parent.h, ctx.u),
        ) else {
            r.err("layout", format!("{what}: pos/size are numbers (u) or \"N%\""));
            continue;
        };
        if w <= 0.0 || h <= 0.0 {
            r.err("layout", format!("{what}: empty size"));
            continue;
        }
        let rot = e.get("rot").and_then(num).unwrap_or(0.0);
        if !(-360.0..=360.0).contains(&rot) {
            r.err("layout", format!("{what}: rot is -360..360"));
        }
        let rect = Rect {
            x: parent.x + a.0 * parent.w + x - p.0 * w,
            y: parent.y + a.1 * parent.h + y - p.1 * h,
            w,
            h,
        };
        /* The bounding box once rotated about the pivot. */
        let (cx, cy) = (rect.x + p.0 * w, rect.y + p.1 * h);
        let (s, c) = rot.to_radians().sin_cos();
        let (mut x0, mut y0, mut x1, mut y1) = (f64::MAX, f64::MAX, f64::MIN, f64::MIN);
        for (qx, qy) in [(rect.x, rect.y), (rect.x + w, rect.y), (rect.x, rect.y + h), (rect.x + w, rect.y + h)] {
            let (dx, dy) = (qx - cx, qy - cy);
            let (rx, ry) = (cx + dx * c - dy * s, cy + dx * s + dy * c);
            x0 = x0.min(rx);
            y0 = y0.min(ry);
            x1 = x1.max(rx);
            y1 = y1.max(ry);
        }
        let bleed = e.get("bleed").and_then(Value::as_bool).unwrap_or(false);
        let tol = 0.5;
        if !bleed
            && (x0 < screen_rect.x - tol || y0 < screen_rect.y - tol || x1 > screen_rect.x + screen_rect.w + tol || y1 > screen_rect.y + screen_rect.h + tol)
        {
            r.err("offscreen", format!("{what} is off the screen at {} ({:.0},{:.0} {:.0}x{:.0})", ctx.class, x0, y0, x1 - x0, y1 - y0));
        }
        /* Kind-specific checks. */
        match kind {
            "text" | "clock" | "battery" | "wifi" => {
                if let Some(b) = e.get("bind").and_then(Value::as_str) {
                    if !TEXT_BINDS.contains(&b) {
                        r.err("layout", format!("{what}: unknown bind {b}"));
                    }
                } else if kind == "text" && e.get("text").and_then(Value::as_str).is_none() {
                    r.err("layout", format!("{what}: a text needs bind or text"));
                }
                let fs_px = e.get("font_size").and_then(num).unwrap_or(16.0) * ctx.u;
                if fs_px < MIN_TEXT_PX {
                    r.err("readability", format!("{what}: text of {fs_px:.1} px at {} (at least {MIN_TEXT_PX})", ctx.class));
                }
            }
            "image" => match e.get("image").and_then(Value::as_str) {
                Some(s) => {
                    assets.check(&what, s, &["png", "jpg", "jpeg"], MAX_PACKAGE, r);
                }
                None => r.err("layout", format!("{what}: an image needs \"image\"")),
            },
            "save_preview" => {
                if ctx.screen != "start_game" {
                    r.err("layout", format!("{what}: save_preview is a part of Start Game (start_game only)"));
                }
            }
            k if DETAIL_PARTS.contains(&k) => {
                if ctx.screen != "game_details" {
                    r.err("layout", format!("{what}: {k} is a part of Game Details (game_details only)"));
                }
                if k == "actions" {
                    ctx.lists.push("actions".into());
                    if e.get("direction").is_some_and(|x| !matches!(x.as_str(), Some("horizontal" | "vertical"))) {
                        r.err("value", format!("{what}.direction is horizontal or vertical"));
                    }
                    if e.get("labels").is_some_and(|x| !x.is_boolean()) {
                        r.err("value", format!("{what}.labels is true or false"));
                    }
                    if e.get("gap").is_some_and(|x| !x.as_f64().is_some_and(|n| (0.0..=100.0).contains(&n))) {
                        r.err("value", format!("{what}.gap is 0 to 100"));
                    }
                }
                if k == "description" || k == "caption" {
                    let fs_px = e.get("font_size").and_then(num).unwrap_or(14.0) * ctx.u;
                    if fs_px < MIN_TEXT_PX {
                        r.err("readability", format!("{what}: text of {fs_px:.1} px at {} (at least {MIN_TEXT_PX})", ctx.class));
                    }
                }
            }
            "hint" => {
                if !e.get("bind").and_then(Value::as_str).is_some_and(|b| HINT_BINDS.contains(&b)) {
                    r.err("layout", format!("{what}: a hint shows one of {}", HINT_BINDS.join(", ")));
                }
            }
            "list" => {
                let lay = e.get("layout").and_then(Value::as_str).unwrap_or("");
                /* Game Details and Start Game draw their own content in
                 * the list's rectangle: no layout to pick there. */
                let page = matches!(e.get("bind").and_then(Value::as_str), Some("details" | "saves"));
                /* Home's rows without their info panel or section titles:
                 * the theme places those as elements of their own. */
                for k in ["info", "titles"] {
                    if e.get(k).is_some_and(|x| !x.is_boolean()) {
                        r.err("value", format!("{what}.{k} is true or false"));
                    }
                }
                /* The Home engine (theming.md "Home engine"): the card size,
                 * spacing, focus, direction, wrap, the lists beside it and
                 * which games (a system, a collection, or the card focused
                 * in another list). */
                if let Some(it) = e.get("item") {
                    let ok = it.as_array().is_some_and(|a| a.len() == 2 && a.iter().all(|v| v.as_f64().is_some_and(|n| (8.0..=1920.0).contains(&n))));
                    if !ok {
                        r.err("value", format!("{what}.item is [width, height] in u"));
                    }
                }
                for (k, lo, hi) in [("gap", 0.0, 200.0), ("focus_scale", 0.5, 1.6)] {
                    if e.get(k).is_some_and(|x| !x.as_f64().is_some_and(|n| (lo..=hi).contains(&n))) {
                        r.err("value", format!("{what}.{k} is {lo} to {hi}"));
                    }
                }
                for k in ["ring", "center", "wrap", "covers"] {
                    if e.get(k).is_some_and(|x| !x.is_boolean()) {
                        r.err("value", format!("{what}.{k} is true or false"));
                    }
                }
                if e.get("direction").is_some_and(|x| !matches!(x.as_str(), Some("horizontal" | "vertical"))) {
                    r.err("value", format!("{what}.direction is horizontal or vertical"));
                }
                if let Some(n) = e.get("nav") {
                    let ok = n.as_object().is_some_and(|m| m.iter().all(|(k, v)| matches!(k.as_str(), "up" | "down" | "left" | "right") && v.is_string()));
                    if !ok {
                        r.err("value", format!("{what}.nav names lists for up, down, left, right"));
                    }
                }
                if let Some(sc) = e.get("scope") {
                    let ok = sc.as_str().is_some_and(|v| {
                        ["system:", "collection:", "follow:"].iter().any(|p| v.strip_prefix(p).is_some_and(|x| !x.is_empty() && x.len() <= 64))
                    });
                    if !ok {
                        r.err("value", format!("{what}.scope is system:<id>, collection:<id> or follow:<list id>"));
                    }
                } else if ctx.screen == "home" && e.get("bind").and_then(Value::as_str) == Some("games") {
                    r.err("layout", format!("{what}: games on Home need a scope (system:, collection: or follow:<list>)"));
                }
                /* The game grid's columns (2..6), as game_list.params.columns. */
                if e.get("columns").is_some_and(|x| !x.as_i64().is_some_and(|c| (2..=6).contains(&c))) {
                    r.err("value", format!("{what}.columns is 2 to 6"));
                }
                /* No layout: nuubOS's (Home's carousel, the system's grid). */
                if !page && !lay.is_empty() && !LIST_LAYOUTS.contains(&lay) {
                    r.err("layout", format!("{what}: list layout is one of {}", LIST_LAYOUTS.join(", ")));
                }
                if ctx.screen == "home" && parent_id.is_empty() && e.get("bind").and_then(Value::as_str).is_some_and(|b| b != "rows") {
                    let nav = |d: &str| e.get("nav").and_then(|n| n.get(d)).and_then(Value::as_str).unwrap_or("").to_owned();
                    let vertical = e.get("direction").and_then(Value::as_str) == Some("vertical");
                    let wrap = e.get("wrap").and_then(Value::as_bool).unwrap_or(lay == "wheel");
                    ctx.navs.push(NavList {
                        id: id.clone(),
                        rect,
                        nav: [nav("up"), nav("down"), nav("left"), nav("right")],
                        wrap,
                        across: matches!(lay, "carousel" | "hero" | "shelf" | "") && !vertical,
                        grid: lay == "grid",
                    });
                }
                match e.get("bind").and_then(Value::as_str) {
                    Some(b) if LIST_BINDS.contains(&b) => ctx.lists.push(b.to_owned()),
                    _ => r.err("layout", format!("{what}: list bind is one of {}", LIST_BINDS.join(", "))),
                }
            }
            _ => {}
        }
        if let Some(v) = e.get("visible_when") {
            let conds: Vec<&Value> = match v {
                Value::Array(a) => a.iter().collect(),
                other => vec![other],
            };
            for c in conds {
                let ok = c.as_str().is_some_and(|s| {
                    CONDITIONS.contains(&s)
                        || s.strip_prefix("system:").is_some_and(|i| valid_id(i))
                        || s.strip_prefix("class:").is_some_and(|k| CLASSES.iter().any(|c| c.0 == k))
                });
                if !ok {
                    r.err("layout", format!("{what}: unknown condition {c}"));
                }
            }
        }
        if e.contains_key("states") {
            r.warn(format!("{what}.states ignored: use visible_when focused / unfocused"));
        }
        for k in ["color", "fill", "border"] {
            if let Some(s) = e.get(k).and_then(Value::as_str) {
                if color_value(s, ctx.colors).is_none() {
                    r.err("value", format!("{what}.{k}: {s} is not a colour or colour token"));
                }
            }
        }
        /* The Theme Studio's basics (theming.md "Theme Studio, live"). */
        for (k, lo, hi) in [("opacity", 0.05, 1.0), ("border_w", 0.0, 16.0), ("shadow", 0.0, 32.0), ("weight", 100.0, 900.0)] {
            if e.get(k).is_some_and(|v| !num(v).is_some_and(|v| (lo..=hi).contains(&v))) {
                r.err("value", format!("{what}.{k} is {lo}..{hi}"));
            }
        }
        if e.get("align").is_some_and(|v| !matches!(v.as_str(), Some("left" | "center" | "right"))) {
            r.err("value", format!("{what}.align is left, center or right"));
        }
        /* A text in the theme's title font, in capitals. */
        /* ui, title or a font file of the theme (the Studio copies its
         * catalogue's pick into fonts/, so a shared theme carries it). */
        match e.get("font") {
            None => {}
            Some(Value::String(f)) if FONT_PICK.contains(&f.as_str()) => {}
            Some(Value::String(f)) if f.contains('.') => {
                assets.check(&format!("{what}.font"), f, &["ttf", "otf"], MAX_FONT, r);
            }
            Some(_) => r.err("value", format!("{what}.font is ui, title or a font file of the theme")),
        }
        /* A bar piece's own icon (a picture in place of nuubOS's). */
        if let Some(v) = e.get("icon") {
            match v.as_str() {
                Some(s) if BAR_ICON_KINDS.contains(&kind) => {
                    assets.check(&format!("{what}.icon"), s, &["png", "jpg", "jpeg"], MAX_PACKAGE, r);
                }
                _ => r.err("value", format!("{what}.icon is a picture of the theme, on {}", BAR_ICON_KINDS.join(", "))),
            }
        }
        if e.get("uppercase").is_some_and(|v| !v.is_boolean()) {
            r.err("value", format!("{what}.uppercase is true or false"));
        }
        /* Shapes (theming.md "Shapes"): a rect drawn as one of these. */
        for (k, words) in [
            ("shape", &["rect", "ellipse", "line", "triangle", "diamond", "arrow", "star", "chevron", "hexagon"][..]),
            ("gradient", &["none", "down", "across", "diagonal"][..]),
            ("show", &["both", "icon", "label"][..]),
            ("fit", &["contain", "cover", "stretch"][..]),
            ("valign", &["top", "center", "bottom"][..]),
        ] {
            if e.get(k).is_some_and(|v| !v.as_str().is_some_and(|x| words.contains(&x))) {
                r.err("value", format!("{what}.{k} is one of {}", words.join(", ")));
            }
        }
        for k in ["fill2", "text_shadow", "shadow_color"] {
            if e.get(k).is_some_and(|v| !v.as_str().is_some_and(|s| color_value(s, ctx.colors).is_some() || s.len() == 9 && s.starts_with('#'))) {
                r.err("value", format!("{what}.{k} is a colour or a colour token"));
            }
        }
        if e.get("wrap").is_some_and(|v| !v.is_boolean()) && kind != "list" {
            r.err("value", format!("{what}.wrap is true or false"));
        }
        if e.get("letter_spacing").is_some_and(|v| !num(v).is_some_and(|v| (0.0..=8.0).contains(&v))) {
            r.err("value", format!("{what}.letter_spacing is 0..8"));
        }
        ctx.z += 1;
        let _ = writeln!(
            ctx.tsv,
            "E\t{}\t{}\t{}\t{}\t{:.2}\t{:.2}\t{:.2}\t{:.2}\t{:.2}\t{}",
            ctx.screen, id, parent_id, kind, rect.x, rect.y, rect.w, rect.h, rot, ctx.z
        );
        let mut props = vec![];
        for (k, v) in &e {
            if !matches!(k.as_str(), "id" | "kind" | "anchor" | "pivot" | "pos" | "size" | "rot" | "template") {
                flatten(k, v, &mut props);
            }
        }
        for (k, v) in props {
            /* A colour token stays a name: its value is the mood's on
             * screen (nuubUI's themes.rs). */
            let _ = writeln!(ctx.tsv, "P\t{}\t{}\t{}\t{}", ctx.screen, id, k, v);
        }
        /* A list's item template: elements inside one item, laid out in
         * the item's own rectangle (params.item = [w, h] in u). */
        if kind == "list" {
            if let Some(Value::Array(t)) = e.get("template") {
                let item = e.get("item").or_else(|| e.get("params").and_then(|p| p.get("item")));
                let (iw, ih) = match item {
                    Some(Value::Array(a)) if a.len() == 2 => (
                        a[0].as_f64().map(|v| v * ctx.u).unwrap_or(rect.w),
                        a[1].as_f64().map(|v| v * ctx.u).unwrap_or(rect.h),
                    ),
                    _ => (rect.w, rect.h),
                };
                let item_rect = Rect { x: 0.0, y: 0.0, w: iw, h: ih };
                /* Template rectangles are relative to the item; they must
                 * stay inside it (with its focus scale the list owns). */
                layout_elements(ctx, t, item_rect, &id, Rect { x: -iw * 0.25, y: -ih * 0.25, w: iw * 1.5, h: ih * 1.5 }, assets, r);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Compile                                                            */
/* ------------------------------------------------------------------ */

struct Compiled {
    files: Vec<(String, String)>,
    /* Pictures the compiler made (background per class). */
    images: Vec<(String, Vec<u8>)>,
    id: String,
    version: String,
}

fn compile(src: &Source, roots: &[PathBuf], strip: &str, r: &mut Report) -> Option<Compiled> {
    let doc = &src.doc;
    for k in doc.keys() {
        if !TOP_KEYS.contains(&k.as_str()) {
            r.warn(format!("unknown field {k} ignored"));
        }
    }
    /* Manifest of the theme itself (never inherited). */
    let s = |k: &str| doc.get(k).and_then(Value::as_str).unwrap_or("").to_owned();
    let id = s("id");
    if !valid_id(&id) {
        r.err("id", "id: lowercase letters, digits and -, at most 32");
    }
    let folder = src.dir.file_name().and_then(|f| f.to_str()).unwrap_or("");
    if valid_id(folder) && folder != id && !folder.starts_with('.') {
        r.warn(format!("folder {folder} is not the theme id {id}: it is installed as {id}"));
    }
    for (k, max) in [("name", 48), ("author", 64)] {
        if !text_ok(&s(k), max) {
            r.err(k, format!("{k}: 1..{max} characters, no control characters"));
        }
    }
    let version = s("version");
    if !valid_version(&version) {
        r.err("version", "version: 1 to 3 dotted numbers (1.0, 2.1.3)");
    }
    let min = if src.format == 1 { "1.0".to_owned() } else { s("min_nuubos") };
    if src.format == 2 && !valid_version(&min) {
        r.err("min_nuubos", "min_nuubos: the oldest nuubOS version it needs (1.1)");
    } else if !version_ge(NUUBOS_VERSION, &min) {
        r.err("incompatible", format!("needs nuubOS {min} (this is {NUUBOS_VERSION})"));
    }
    if doc.get("description").is_some_and(|d| !d.as_str().is_some_and(|d| d.chars().count() <= 200 && !d.chars().any(char::is_control))) {
        r.err("description", "description: text, at most 200 characters");
    }
    let mut assets = Assets { root: src.dir.clone(), total: 0, seen: HashSet::new(), strip: strip.to_owned(), last: None };
    let preview = match doc.get("preview").and_then(Value::as_str) {
        Some(p) => assets.check("preview", p, &["png", "jpg", "jpeg"], 4 << 20, r).unwrap_or_default(),
        None => String::new(),
    };

    let t = resolve(src, roots, r);

    /* Moods: colours resolved per mood. */
    let mut moods: Vec<(String, String, BTreeMap<String, String>)> = vec![];
    if let Some(Value::Object(m)) = t.get("moods") {
        for (mid, mood) in m {
            if !valid_id(mid) {
                r.err("mood", format!("mood id {mid}"));
                continue;
            }
            let name = mood.get("name").and_then(Value::as_str).unwrap_or(mid).to_owned();
            if !text_ok(&name, 48) {
                r.err("mood", format!("mood {mid}: bad name"));
            }
            let raw: BTreeMap<String, String> = mood
                .get("colors")
                .and_then(Value::as_object)
                .map(|c| c.iter().filter_map(|(k, v)| Some((k.clone(), v.as_str()?.to_owned()))).collect())
                .unwrap_or_default();
            for k in raw.keys() {
                if !COLORS.contains(&k.as_str()) {
                    r.warn(format!("mood {mid}: unknown colour {k} ignored"));
                }
            }
            /* A token may name another (one hop at a time, no loops). */
            let mut colors = BTreeMap::new();
            for k in COLORS {
                let mut v = raw.get(*k).cloned();
                let mut hops = 0;
                while let Some(x) = v.clone() {
                    if parse_hex(&x).is_some() || hops > COLORS.len() {
                        break;
                    }
                    v = raw.get(&x).cloned();
                    hops += 1;
                }
                match v.filter(|x| parse_hex(x).is_some()) {
                    Some(c) if c.len() == 7 => drop(colors.insert((*k).to_owned(), c.to_ascii_lowercase())),
                    Some(_) => r.err("token", format!("mood {mid}: {k} must be opaque #RRGGBB")),
                    None => r.err("token", format!("mood {mid}: {k} is missing or not a colour")),
                }
            }
            for (a, b, min, hard) in CONTRAST {
                if let (Some(x), Some(y)) = (colors.get(*a).and_then(|c| parse_hex(c)), colors.get(*b).and_then(|c| parse_hex(c))) {
                    let cr = contrast(x, y);
                    if cr < *min {
                        let text = format!("mood {mid}: {a} on {b} contrast {cr:.2}, needs {min}");
                        if *hard && src.format == 2 {
                            r.err("contrast", text);
                        } else {
                            r.warn(text);
                        }
                    }
                }
            }
            moods.push((mid.clone(), name, colors));
        }
    }
    if moods.is_empty() {
        r.err("mood", "no mood: a theme needs at least one");
    }

    /* Base tokens shared by every mood. */
    let mut base: Vec<(String, String)> = vec![];
    let obj = |k: &str| t.get(k).and_then(Value::as_object).cloned().unwrap_or_default();
    let fonts = obj("fonts");
    let mut ui_width: Option<f64> = None;
    let mut font_scale = 1.0;
    for (k, v) in &fonts {
        match (k.as_str(), v) {
            ("ui" | "title", Value::String(p)) => {
                if let Some(p) = assets.check(&format!("fonts.{k}"), p, &["ttf", "otf"], MAX_FONT, r) {
                    let full = assets.last.clone().unwrap_or_default();
                    match text_width(&full) {
                        Some(w) if k == "ui" => ui_width = Some(w),
                        Some(_) => {}
                        None => r.err("asset", format!("fonts.{k}: {p} is not a single font with Latin letters and digits")),
                    }
                    base.push((format!("font.{k}"), p));
                }
            }
            ("scale", v) => match num(v) {
                Some(x) if (0.8..=1.3).contains(&x) => font_scale = x,
                _ => r.err("value", "fonts.scale is 0.8..1.3"),
            },
            _ => r.warn(format!("fonts.{k} ignored")),
        }
    }
    /* nuubUI's layouts are made for Cantarell: a wider font is scaled
     * down so text never runs wider than it does today (labels with a
     * fixed width would be cut, theming.md). */
    let mut effective = font_scale;
    if let Some(w) = ui_width {
        let fit = REFERENCE_WIDTH / w;
        if fit < effective {
            r.warn(format!(
                "fonts.ui is {:.0} % wider than nuubOS's font: its text is drawn at {:.0} % instead of {:.0} %",
                (w / REFERENCE_WIDTH - 1.0) * 100.0,
                fit * 100.0,
                font_scale * 100.0
            ));
            effective = fit;
            if effective < 0.75 {
                r.err("readability", "fonts.ui is too wide: its text would be drawn below 75 %");
            }
        }
    }
    base.push(("font.scale".into(), format!("{}", (effective * 1000.0).round() / 1000.0)));
    let shape = obj("shape");
    let corners = shape.get("corners").and_then(Value::as_object).cloned().unwrap_or_default();
    for (k, token, lo, hi) in CORNERS {
        match corners.get(*k) {
            Some(v) => match num(v) {
                Some(x) if (*lo..=*hi).contains(&x) => base.push((format!("shape.{token}"), x.to_string())),
                _ => r.err("value", format!("shape.corners.{k} is {lo}..{hi}")),
            },
            None => r.err("token", format!("shape.corners.{k} is missing")),
        }
    }
    for k in corners.keys() {
        if !CORNERS.iter().any(|c| c.0 == k) {
            r.warn(format!("shape.corners.{k} ignored (tiny, small, medium, large, huge)"));
        }
    }
    match shape.get("border").map(num) {
        Some(Some(x)) if (0.0..=6.0).contains(&x) => base.push(("shape.border".into(), x.to_string())),
        Some(_) => r.err("value", "shape.border is 0..6"),
        None => r.err("token", "shape.border is missing"),
    }
    for k in shape.keys() {
        if k != "corners" && k != "border" {
            r.warn(format!("shape.{k} ignored"));
        }
    }
    let motion = obj("motion");
    for (k, v) in &motion {
        match k.as_str() {
            "speed" => match num(v) {
                Some(x) if (0.5..=2.0).contains(&x) => base.push(("motion.speed".into(), x.to_string())),
                _ => r.err("value", "motion.speed is 0.5..2 (1 = as designed, 2 = twice as fast)"),
            },
            "page" => match v.as_str() {
                Some(p) if PAGE_TRANSITIONS.contains(&p) => base.push(("motion.page".into(), p.into())),
                _ => r.err("value", format!("motion.page is one of {}", PAGE_TRANSITIONS.join(", "))),
            },
            "easing" => match v.as_str() {
                Some(p) if EASINGS.contains(&p) => base.push(("motion.easing".into(), p.into())),
                _ => r.err("value", format!("motion.easing is one of {}", EASINGS.join(", "))),
            },
            _ => r.warn(format!("motion.{k} ignored")),
        }
    }
    let sounds = obj("sounds");
    for (k, v) in &sounds {
        if !SOUNDS.contains(&k.as_str()) {
            r.warn(format!("sounds.{k} ignored"));
            continue;
        }
        if let Some(p) = v.as_str().and_then(|p| assets.check(&format!("sounds.{k}"), p, &["wav"], MAX_SOUND, r)) {
            base.push((format!("sound.{k}"), p));
        }
    }
    let music = obj("music");
    for (k, v) in &music {
        match (k.as_str(), v) {
            ("home", Value::String(p)) => {
                if let Some(p) = assets.check("music.home", p, &["mp3"], MAX_MUSIC, r) {
                    base.push(("music.home".into(), p));
                }
            }
            ("systems", Value::Object(m)) => {
                for (sys, f) in m {
                    if !valid_id(sys) {
                        r.err("value", format!("music.systems: bad system id {sys}"));
                        continue;
                    }
                    if let Some(p) = f.as_str().and_then(|p| assets.check(&format!("music.systems.{sys}"), p, &["mp3"], MAX_MUSIC, r)) {
                        base.push((format!("music.system.{sys}"), p));
                    }
                }
            }
            ("volume", v) => match num(v) {
                Some(x) if (0.0..=1.0).contains(&x) => base.push(("music.volume".into(), x.to_string())),
                _ => r.err("value", "music.volume is 0..1"),
            },
            _ => r.warn(format!("music.{k} ignored")),
        }
    }

    /* Components. */
    let first_colors = moods.first().map(|m| m.2.clone()).unwrap_or_default();
    let mut comp_lines = vec![];
    for (name, v) in &obj("components") {
        let Some((_, variants)) = COMPONENTS.iter().find(|c| c.0 == name) else {
            r.warn(format!("component {name} ignored (unknown)"));
            continue;
        };
        let Value::Object(m) = v else {
            r.err("component", format!("{name}: not an object"));
            continue;
        };
        if let Some(var) = m.get("variant") {
            if !var.as_str().is_some_and(|x| variants.contains(&x)) {
                r.err("component", format!("{name}.variant is one of {}", variants.join(", ")));
            }
        }
        check_params(name, m, &["variant", "states", "left", "center", "right", "systems", "images"], &first_colors, &mut assets, r);
        /* States were never drawn: the focused look is the component's
         * own keys (focus_fill, focus_text, focus.*). */
        if m.contains_key("states") {
            r.warn(format!("{name}.states ignored: use {name}'s focus keys (focus_fill, focus_text)"));
        }
        let mut f = vec![];
        flatten(name, v, &mut f);
        comp_lines.extend(f);
    }

    /* The components (theming.md "Components"): every variant and key
     * the format names is drawn by nuubUI or the Quick Menu, so these
     * checks only refuse values out of range. */
    let comps = obj("components");
    let mut images: Vec<(String, Vec<u8>)> = vec![];
    let color_ok = |v: &Value| v.as_str().is_some_and(|s| color_value(s, &first_colors).is_some());
    for (name, v) in &comps {
        let Some(m) = v.as_object() else { continue };
        let variant = m.get("variant").and_then(Value::as_str).unwrap_or("");
        /* The full style of Settings' and the Quick Menu's controls (the
         * user 2026-12-23: "solo stile ma devo poter cambiare il font, il
         * colore, come è renderizzata la riga, il toggle e così via"):
         * colours, sizes and the font, checked here; taste is the
         * author's, so only values out of range are refused. */
        for (k, kind) in style_keys(name) {
            let Some(x) = m.get(*k) else { continue };
            let ok = match kind {
                Style::Color => color_ok(x),
                Style::Num(lo, hi) => num(x).is_some_and(|n| (*lo..=*hi).contains(&n)),
                Style::Words(w) => x.as_str().is_some_and(|s| w.contains(&s)),
                Style::Bool => x.is_boolean(),
            };
            if !ok {
                let what = match kind {
                    Style::Color => "a colour or a colour token".to_owned(),
                    Style::Num(lo, hi) => format!("{lo}..{hi}"),
                    Style::Words(w) => format!("one of {}", w.join(", ")),
                    Style::Bool => "true or false".to_owned(),
                };
                r.err("value", format!("{name}.{k} is {what}"));
            }
        }
        /* A picture per system (theming.md "Per-system art"): the game
         * list of that system and its card on Home show it, every other
         * screen the theme's own background. */
        if name == "background" {
            if let Some(sys) = m.get("systems") {
                match sys.as_object() {
                    Some(map) if map.len() <= 64 => {
                        let dim = m.get("dim").and_then(num).filter(|d| (0.0..=0.9).contains(d)).unwrap_or(0.0);
                        for (id, p) in map {
                            let Some(p) = p.as_str().filter(|_| valid_id(id)) else {
                                r.err("value", format!("background.systems.{id}: a system id and a picture path"));
                                continue;
                            };
                            if assets.check(&format!("background.systems.{id}"), p, &["png", "jpg", "jpeg"], MAX_PACKAGE, r).is_none() {
                                continue;
                            }
                            let Some(full) = assets.last.clone() else { continue };
                            match background_images(&full, (0.5, 0.5), dim) {
                                Some((files, mean)) => {
                                    if let Some(t) = first_colors.get("text").and_then(|t| parse_hex(t)) {
                                        let c = contrast(mean, t);
                                        if c < 4.5 && src.format == 2 {
                                            r.warn(format!("contrast: background.systems.{id}: text contrast {c:.1} on its average colour (raise dim)"));
                                        }
                                    }
                                    for (class, _) in &files {
                                        comp_lines.push((format!("background.system.{id}.{class}"), format!("compiled/background-{class}-{id}.jpg")));
                                    }
                                    images.extend(files.into_iter().map(|(c, b)| (format!("background-{c}-{id}.jpg"), b)));
                                }
                                None => r.err("asset", format!("background.systems.{id} is not a readable image")),
                            }
                        }
                    }
                    _ => r.err("value", "background.systems maps system ids to pictures (at most 64)"),
                }
            }
        }
        match name.as_str() {
            "game_card" => {
                if let Some(rv) = m.get("radius") {
                    match corner_px(rv, &base) {
                        Some(px) => comp_lines.push(("game_card.radius.px".into(), px.to_string())),
                        None => r.err("value", "game_card.radius is a corner (tiny, small, medium, large, huge) or 0..48"),
                    }
                }
                /* Comic panels and the like (theming.md "Game card
                 * styling"): ink outline, hard offset shadow, a texture
                 * over the covers, the title in a caption box, a sticker
                 * on the focused card. Pictures are checked as assets. */
                for k in ["ink", "caption_fill", "caption_ink"] {
                    if m.get(k).is_some_and(|c| !color_ok(c)) {
                        r.err("value", format!("game_card.{k} is a colour or a colour token"));
                    }
                }
                for (k, hi) in [("ink_width", 8.0), ("offset", 12.0)] {
                    if m.get(k).is_some_and(|x| !num(x).is_some_and(|x| (0.0..=hi).contains(&x))) {
                        r.err("value", format!("game_card.{k} is 0..{hi}"));
                    }
                }
                if m.get("caption").is_some_and(|x| !x.is_boolean()) {
                    r.err("value", "game_card.caption is true or false");
                }
                /* Shaped cards (cartridges, discs, tapes...): a frame
                 * picture, the window of the art inside it (x, y, w, h in %
                 * of the card), the frame over or under the art, one shape
                 * for every card, and the focused card lifted or pushed. */
                if let Some(w) = m.get("window") {
                    let ok = w.as_array().is_some_and(|a| a.len() == 4 && a.iter().all(|x| num(x).is_some_and(|x| (0.0..=100.0).contains(&x))))
                        && w.as_array().is_some_and(|a| num(&a[0]).unwrap_or(0.0) + num(&a[2]).unwrap_or(0.0) <= 100.0
                            && num(&a[1]).unwrap_or(0.0) + num(&a[3]).unwrap_or(0.0) <= 100.0
                            && num(&a[2]).unwrap_or(0.0) >= 10.0 && num(&a[3]).unwrap_or(0.0) >= 10.0);
                    if !ok {
                        r.err("value", "game_card.window is [x, y, w, h] in % of the card, inside it, w and h at least 10");
                    }
                }
                if m.get("frame_on_top").is_some_and(|x| !x.is_boolean()) {
                    r.err("value", "game_card.frame_on_top is true or false");
                }
                if m.get("lift").is_some_and(|x| !num(x).is_some_and(|x| (-24.0..=24.0).contains(&x))) {
                    r.err("value", "game_card.lift is -24..24 (px up, negative = down)");
                }
                if m.get("aspect").is_some_and(|x| !num(x).is_some_and(|x| (0.5..=1.8).contains(&x))) {
                    r.err("value", "game_card.aspect is 0.5..1.8 (width / height)");
                }
                if m.get("tilt").is_some_and(|x| !num(x).is_some_and(|x| (-6.0..=6.0).contains(&x))) {
                    r.err("value", "game_card.tilt is -6..6 (degrees, the caption and sticker)");
                }
            }
            "focus" => {
                if m.get("color").is_some_and(|c| !color_ok(c)) {
                    r.err("value", "focus.color is a colour or a colour token");
                }
                if m.get("width").is_some_and(|w| !num(w).is_some_and(|w| (1.0..=8.0).contains(&w))) {
                    r.err("value", "focus.width is 1..8");
                }
                /* The focus must always be seen: against the background. */
                let ink = m.get("color").and_then(Value::as_str).unwrap_or("accent-light");
                let c = color_value(ink, &first_colors).and_then(|x| parse_hex(&x));
                let bg = first_colors.get("background").and_then(|x| parse_hex(x));
                if let (Some(c), Some(bg)) = (c, bg) {
                    if contrast(c, bg) < 3.0 && src.format == 2 {
                        r.err("contrast", format!("focus.color: contrast {:.1} on the background (at least 3)", contrast(c, bg)));
                    }
                }
            }
            "background" => match variant {
                "" | "solid" | "per_system" => {
                    if variant == "per_system" && !m.contains_key("systems") {
                        r.warn("background.variant per_system without systems: drawn as solid");
                    }
                }
                "gradient" => {
                    for k in ["from", "to"] {
                        if !m.get(k).is_some_and(color_ok) {
                            r.err("component", format!("background.{k}: a gradient needs from and to colours"));
                        }
                    }
                    if m.get("angle").is_some_and(|a| !num(a).is_some_and(|a| (0.0..=360.0).contains(&a))) {
                        r.err("value", "background.angle is 0..360 (180 = top to bottom)");
                    }
                    /* Text is read on both ends. */
                    let text = first_colors.get("text").and_then(|t| parse_hex(t));
                    for k in ["from", "to"] {
                        let c = m.get(k).and_then(Value::as_str).and_then(|s| color_value(s, &first_colors)).and_then(|s| parse_hex(&s));
                        if let (Some(c), Some(t)) = (c, text) {
                            if contrast(c, t) < 4.5 && src.format == 2 {
                                r.err("contrast", format!("background.{k}: text contrast {:.1} (at least 4.5)", contrast(c, t)));
                            }
                        }
                    }
                }
                "image" => {
                    let Some(p) = m.get("image").and_then(Value::as_str) else {
                        r.err("component", "background.image: the picture (png or jpg)");
                        continue;
                    };
                    if assets.check("background.image", p, &["png", "jpg", "jpeg"], MAX_PACKAGE, r).is_none() {
                        continue;
                    }
                    let Some(full) = assets.last.clone() else { continue };
                    let focus = match m.get("focus") {
                        None => Some((0.5, 0.5)),
                        Some(Value::Array(a)) if a.len() == 2 => match (num(&a[0]), num(&a[1])) {
                            (Some(x), Some(y)) if (0.0..=100.0).contains(&x) && (0.0..=100.0).contains(&y) => Some((x / 100.0, y / 100.0)),
                            _ => None,
                        },
                        _ => None,
                    };
                    let Some(focus) = focus else {
                        r.err("value", "background.focus is [x %, y %], the point kept in view");
                        continue;
                    };
                    let dim = match m.get("dim") {
                        None => 0.0,
                        Some(d) => match num(d) {
                            Some(d) if (0.0..=0.9).contains(&d) => d,
                            _ => {
                                r.err("value", "background.dim is 0..0.9 (how much darker)");
                                continue;
                            }
                        },
                    };
                    match background_images(&full, focus, dim) {
                        Some((files, mean)) => {
                            if let Some(t) = first_colors.get("text").and_then(|t| parse_hex(t)) {
                                let c = contrast(mean, t);
                                if c < 4.5 && src.format == 2 {
                                    r.err("contrast", format!("background.image: text contrast {c:.1} on its average colour (at least 4.5): raise dim"));
                                }
                            }
                            for (class, _) in &files {
                                comp_lines.push((format!("background.file.{class}"), format!("compiled/background-{class}.jpg")));
                            }
                            images.extend(files.into_iter().map(|(c, b)| (format!("background-{c}.jpg"), b)));
                        }
                        None => r.err("asset", "background.image is not a readable image"),
                    }
                }
                _ => {}
            },
            "list_row" | "chevron" | "section_title" | "button" => {
                /* A colour of the component and what is read on it. */
                let on = |k: &str, against: &str, min: f64, r: &mut Report| {
                    let Some(v) = m.get(k) else { return };
                    let c = v.as_str().and_then(|x| color_value(x, &first_colors)).and_then(|x| parse_hex(&x));
                    let Some(c) = c else {
                        r.err("value", format!("{name}.{k} is a colour or a colour token"));
                        return;
                    };
                    if let Some(a) = first_colors.get(against).and_then(|x| parse_hex(x)) {
                        if contrast(c, a) < min && src.format == 2 {
                            r.err("contrast", format!("{name}.{k}: contrast {:.1} with {against} (at least {min})", contrast(c, a)));
                        }
                    }
                };
                match name.as_str() {
                    "list_row" => {
                        on("fill", "text", 4.5, r);
                        on("focus_fill", "accent-text", 4.5, r);
                    }
                    "button" => {
                        on("fill", "accent-text", 4.5, r);
                        on("focus_fill", "background", 4.5, r);
                    }
                    "chevron" => on("color", "background", 3.0, r),
                    _ => {
                        /* With a fill (a caption box) the title is read on the fill. */
                        let hex = |k: &str| m.get(k).and_then(Value::as_str).and_then(|x| color_value(x, &first_colors)).and_then(|x| parse_hex(&x));
                        if m.contains_key("fill") {
                            match (hex("fill"), m.get("color").map_or_else(|| first_colors.get("text").and_then(|x| parse_hex(x)), |_| hex("color"))) {
                                (Some(f), Some(c)) if src.format == 2 && contrast(c, f) < 4.5 => {
                                    r.err("contrast", format!("section_title.color: contrast {:.1} on its fill (at least 4.5)", contrast(c, f)));
                                }
                                (Some(_), Some(_)) => {}
                                _ => r.err("value", "section_title.fill and color are colours or colour tokens"),
                            }
                        } else {
                            on("color", "background", 4.5, r);
                        }
                        if m.get("size").is_some_and(|x| !num(x).is_some_and(|x| (11.0..=20.0).contains(&x))) {
                            r.err("value", "section_title.size is 11..20");
                        }
                        if m.get("weight").is_some_and(|x| !num(x).is_some_and(|x| (300.0..=900.0).contains(&x))) {
                            r.err("value", "section_title.weight is 300..900");
                        }
                        if m.get("uppercase").is_some_and(|x| !x.is_boolean()) {
                            r.err("value", "section_title.uppercase is true or false");
                        }
                    }
                }
                if let Some(rv) = m.get("radius").filter(|_| name == "list_row" || name == "button") {
                    match corner_px(rv, &base) {
                        Some(px) => comp_lines.push((format!("{name}.radius.px"), px.to_string())),
                        None => r.err("value", format!("{name}.radius is a corner (tiny, small, medium, large, huge) or 0..48")),
                    }
                }
            }
            "top_bar" | "bottom_bar" => {
                let (items, gap) = if name == "top_bar" { (TOP_BAR_ITEMS, TOP_BAR_GAP) } else { (BOTTOM_BAR_ITEMS, BOTTOM_BAR_GAP) };
                bar_zones(name, m, items, gap, &mut comp_lines, r);
            }
            "toggle" | "slider" => {
                /* An "on" colour is seen against the rows and the background. */
                if let Some(v) = m.get("color") {
                    let c = v.as_str().and_then(|x| color_value(x, &first_colors)).and_then(|x| parse_hex(&x));
                    match (c, first_colors.get("background").and_then(|x| parse_hex(x))) {
                        (None, _) => r.err("value", format!("{name}.color is a colour or a colour token")),
                        (Some(c), Some(b)) if contrast(c, b) < 3.0 && src.format == 2 => {
                            r.err("contrast", format!("{name}.color: contrast {:.1} on the background (at least 3)", contrast(c, b)))
                        }
                        _ => {}
                    }
                }
            }
            "user_picker" => {
                /* The names are read on the cards, focused or not. */
                let text = first_colors.get("text").and_then(|x| parse_hex(x));
                for k in ["fill", "focus_fill"] {
                    let Some(v) = m.get(k) else { continue };
                    match (v.as_str().and_then(|x| color_value(x, &first_colors)).and_then(|x| parse_hex(&x)), text) {
                        (None, _) => r.err("value", format!("user_picker.{k} is a colour or a colour token")),
                        (Some(c), Some(t)) if contrast(c, t) < 4.5 && src.format == 2 => {
                            r.err("contrast", format!("user_picker.{k}: text contrast {:.1} (at least 4.5)", contrast(c, t)))
                        }
                        _ => {}
                    }
                }
                if m.get("avatar").is_some_and(|x| !matches!(x.as_str(), Some("rounded" | "circle" | "square"))) {
                    r.err("value", "user_picker.avatar is rounded, circle or square");
                }
                if let Some(rv) = m.get("radius") {
                    match corner_px(rv, &base) {
                        Some(px) => comp_lines.push(("user_picker.radius.px".into(), px.to_string())),
                        None => r.err("value", "user_picker.radius is a corner (tiny, small, medium, large, huge) or 0..48"),
                    }
                }
            }
            "quick_menu" | "toast" | "popup" => {
                if let Some(v) = m.get("fill") {
                    let c = v.as_str().and_then(|x| color_value(x, &first_colors)).and_then(|x| parse_hex(&x));
                    match (c, first_colors.get("text").and_then(|x| parse_hex(x))) {
                        (None, _) => r.err("value", format!("{name}.fill is a colour or a colour token")),
                        (Some(c), Some(t)) if contrast(c, t) < 4.5 && src.format == 2 => {
                            r.err("contrast", format!("{name}.fill: text contrast {:.1} (at least 4.5)", contrast(c, t)))
                        }
                        _ => {}
                    }
                }
                if let Some(rv) = m.get("radius") {
                    match corner_px(rv, &base) {
                        Some(px) => comp_lines.push((format!("{name}.radius.px"), px.to_string())),
                        None => r.err("value", format!("{name}.radius is a corner (tiny, small, medium, large, huge) or 0..48")),
                    }
                }
                if name == "toast" {
                    if m.get("icon").is_some_and(|x| !matches!(x.as_str(), Some("round" | "square" | "none"))) {
                        r.err("value", "toast.icon is round, square or none");
                    }
                    if m.get("position").is_some_and(|x| !matches!(x.as_str(), Some("top_right" | "top_left" | "top_center" | "bottom_left" | "bottom_center" | "bottom_right"))) {
                        r.err("value", "toast.position is top_right, top_left, top_center, bottom_left, bottom_center or bottom_right");
                    }
                }
            }
            /* A system's logo (theming.md "Per-system art"): the platform
             * glyph, the name only, or the theme's own pictures. */
            "system_logo" => {
                match m.get("images") {
                    Some(Value::Object(map)) if map.len() <= 64 => {
                        for (id, p) in map {
                            match p.as_str() {
                                Some(p) if valid_id(id) => {
                                    assets.check(&format!("system_logo.images.{id}"), p, &["png", "jpg", "jpeg"], MAX_PACKAGE, r);
                                }
                                _ => r.err("value", format!("system_logo.images.{id}: a system id and a picture path")),
                            }
                        }
                    }
                    Some(_) => r.err("value", "system_logo.images maps system ids to pictures (at most 64)"),
                    None if variant == "image" => r.warn("system_logo.variant image without images: the glyph stays"),
                    None => {}
                }
            }
            "settings_menu" | "page_title" | "app_page" | "keyboard" | "osd" => {
                if let Some(rv) = m.get("radius") {
                    match corner_px(rv, &base) {
                        Some(px) if name != "page_title" && name != "app_page" => comp_lines.push((format!("{name}.radius.px"), px.to_string())),
                        Some(_) => r.warn(format!("{name}.radius ignored (no corners)")),
                        None => r.err("value", format!("{name}.radius is a corner (tiny, small, medium, large, huge) or 0..48")),
                    }
                }
            }
            _ => {}
        }
    }

    /* Screens: a preset with parameters, or free-layout elements. */
    let screens = obj("screens");
    let overrides = obj("overrides");
    for k in overrides.keys() {
        if !CLASSES.iter().any(|c| c.0 == k) {
            r.warn(format!("overrides.{k} ignored (classes: 4:3, 3:2, 1:1, 16:9)"));
        }
    }
    let mut screen_lines = vec![];
    let mut layouts: Vec<(String, String)> = vec![];
    let mut class_tsv: BTreeMap<&str, String> = BTreeMap::new();
    let mut all_ids: HashSet<String> = HashSet::new();
    for (name, v) in &screens {
        if !SCREENS.contains(&name.as_str()) {
            r.warn(format!("screen {name} ignored (unknown)"));
            continue;
        }
        let Value::Object(m) = v else {
            r.err("screen", format!("{name}: not an object"));
            continue;
        };
        /* nuubOS has no page of its own for the systems: they are a list
         * of Home, which the theme lays out as it likes (Home engine). */
        if name == "system_list" {
            r.warn("system_list is not drawn: systems are shown on Home (place a list bound to systems there)");
        }
        /* Home's rows: which of today's sections it shows, in its order.
         * Systems is essential; applications left out become one tile in
         * Systems that opens their page (user 2026-12-22). */
        if let Some(rows) = m.get("rows") {
            if name != "home" {
                r.err("screen", format!("{name}.rows: only home has rows"));
            } else if let Some(list) = rows.as_array() {
                let mut seen = HashSet::new();
                for (i, x) in list.iter().enumerate() {
                    match x.as_str() {
                        Some(k) if HOME_ROWS.contains(&k) && seen.insert(k) => screen_lines.push((format!("home.rows.{i}"), k.to_owned())),
                        Some(k) if HOME_ROWS.contains(&k) => r.err("screen", format!("home.rows: {k} is used twice")),
                        _ => r.err("screen", format!("home.rows are {}", HOME_ROWS.join(", "))),
                    }
                }
                if !seen.contains("systems") {
                    r.err("essential", "home.rows: systems must be there (applications may go in a submenu)");
                }
            } else {
                r.err("screen", "home.rows is a list");
            }
            if !m.contains_key("preset") && !m.contains_key("elements") {
                continue;
            }
        }
        /* Inner pages tuned without a layout of their own: game_list
         * columns 2..6 and info (the panel under the grid), game_details
         * cover left/right. */
        if !m.contains_key("preset") && !m.contains_key("elements") {
            if let Some(Value::Object(pm)) = m.get("params") {
                for (k, x) in pm {
                    let ok = match (name.as_str(), k.as_str()) {
                        ("game_list", "columns") => num(x).is_some_and(|c| (2.0..=6.0).contains(&c) && c.fract() == 0.0),
                        ("game_list", "info") => x.is_boolean(),
                        ("game_details", "cover") => matches!(x.as_str(), Some("left" | "right")),
                        _ => {
                            r.warn(format!("{name}.params.{k}: ignored without a preset"));
                            continue;
                        }
                    };
                    if !ok {
                        r.err("value", format!("{name}.params.{k}: game_list columns 2..6, info true/false; game_details cover left/right"));
                    }
                }
                let mut f = vec![];
                flatten(name, v, &mut f);
                screen_lines.extend(f.into_iter().filter(|(k, _)| !k.starts_with("home.rows.")));
                continue;
            }
        }
        match (m.get("preset"), m.get("elements")) {
            (Some(p), None) => {
                if !p.as_str().is_some_and(|x| PRESETS.contains(&x)) {
                    r.err("screen", format!("{name}.preset is one of {}", PRESETS.join(", ")));
                }
                if let Some(Value::Object(pm)) = m.get("params") {
                    check_params(&format!("{name}.params"), pm, &[], &first_colors, &mut assets, r);
                }
                let mut f = vec![];
                flatten(name, v, &mut f);
                screen_lines.extend(f.into_iter().filter(|(k, _)| !k.starts_with("home.rows.")));
            }
            (None, Some(Value::Array(elems))) => {
                /* bars "theme": nuubOS's top and bottom bars are not drawn
                 * on this screen, its elements are all there is. */
                match m.get("bars").map(|b| b.as_str()) {
                    None | Some(Some("native")) => {}
                    Some(Some("theme")) => screen_lines.push((format!("{name}.bars"), "theme".into())),
                    _ => r.err("value", format!("{name}.bars is native or theme")),
                }
                if matches!(name.as_str(), "quick_menu") {
                    r.err("screen", "quick_menu takes a preset only (it must always work over a game)");
                    continue;
                }
                for (class, w, h) in CLASSES {
                    let mut ctx = LayoutCtx {
                        screen: name,
                        class,
                        u: h / 480.0,
                        colors: &first_colors,
                        overrides: overrides.get(*class).and_then(Value::as_object),
                        ids: HashSet::new(),
                        lists: vec![],
                        tsv: String::new(),
                        z: 0,
                        navs: vec![],
                    };
                    let screen = Rect { x: 0.0, y: 0.0, w: *w, h: *h };
                    /* Errors once, at the first class that shows them. */
                    let mut sub = Report { errors: vec![], warnings: vec![] };
                    layout_elements(&mut ctx, elems, screen, "", screen, &mut assets, &mut sub);
                    for (c, t) in sub.errors {
                        if !r.errors.iter().any(|(_, x)| x == &t) {
                            r.errors.push((c, t));
                        }
                    }
                    for wtext in sub.warnings {
                        if !r.warnings.contains(&wtext) {
                            r.warnings.push(wtext);
                        }
                    }
                    let need: &[&str] = match name.as_str() {
                        "home" => &["rows", "systems", "games", "recent", "collections"],
                        "system_list" => &["systems"],
                        "game_list" => &["games"],
                        /* the page's own content (cover, text, actions /
                         * the saves) in the list's rectangle */
                        "game_details" => &["details", "actions"],
                        "start_game" => &["saves"],
                        _ => &[],
                    };
                    if !need.is_empty() && !ctx.lists.iter().any(|l| need.contains(&l.as_str())) {
                        let t = format!("{name} needs a list bound to {}", need.join(" or "));
                        if !r.errors.iter().any(|(_, x)| x == &t) {
                            r.err("essential", t);
                        }
                    }
                    for id in nav_reach(&ctx.navs) {
                        let t = format!("{name}/{id}: the d-pad never reaches this list at {class} (name it in a list's nav, or turn off its neighbour's wrap)");
                        if !r.warnings.contains(&t) {
                            r.warnings.push(t);
                        }
                    }
                    all_ids.extend(ctx.ids.iter().cloned());
                    class_tsv.entry(class).or_default().push_str(&ctx.tsv);
                }
                screen_lines.push((format!("{name}.layout"), "free".into()));
            }
            _ => r.err("screen", format!("{name}: either \"preset\" or \"elements\"")),
        }
    }
    for (class, o) in &overrides {
        if let Value::Object(m) = o {
            for id in m.keys() {
                if !all_ids.contains(id) {
                    r.warn(format!("overrides.{class}.{id}: no such element"));
                }
            }
        }
    }
    for (class, tsv) in class_tsv {
        layouts.push((format!("layout-{}.tsv", class.replace(':', "x")), tsv));
    }

    /* Game look: bezels (parts) and shaders. */
    let games = obj("games");
    let mut game_lines = vec![];
    let check_game = |what: &str, g: &Value, assets: &mut Assets, r: &mut Report| {
        let Value::Object(m) = g else {
            r.err("games", format!("{what}: not an object"));
            return;
        };
        if let Some(Value::Object(b)) = m.get("bezel") {
            if let Some(Value::Object(mt)) = b.get("matte") {
                check_params(&format!("{what}.bezel.matte"), mt, &[], &first_colors, assets, r);
            }
            if let Some(Value::Object(fr)) = b.get("frame") {
                match fr.get("image").and_then(Value::as_str) {
                    Some(i) => drop(assets.check(&format!("{what}.bezel.frame"), i, &["png"], MAX_PACKAGE, r)),
                    None => r.err("games", format!("{what}.bezel.frame needs an image (9-slice PNG)")),
                }
                match fr.get("slice") {
                    Some(Value::Array(a)) if a.len() == 4 && a.iter().all(|x| x.as_u64().is_some()) => {}
                    _ => r.err("games", format!("{what}.bezel.frame.slice is [top, right, bottom, left] in image pixels")),
                }
            }
            if let Some(Value::Array(ds)) = b.get("decor") {
                for (i, d) in ds.iter().enumerate() {
                    let w = format!("{what}.bezel.decor.{i}");
                    if !d.get("at").and_then(Value::as_str).is_some_and(|a| DECOR_SIDES.contains(&a)) {
                        r.err("games", format!("{w}.at is one of {}", DECOR_SIDES.join(", ")));
                    }
                    /* What RetroArch draws (patch 0019): an image or the
                     * dot-matrix logo; alt when the gap is below min_gap. */
                    if let Some(img) = d.get("image").and_then(Value::as_str) {
                        assets.check(&w, img, &["png", "jpg", "jpeg"], MAX_PACKAGE, r);
                    } else if d.get("logo").and_then(Value::as_bool) != Some(true) {
                        r.err("games", format!("{w} needs an image or \"logo\": true"));
                    }
                    match d.get("alt").and_then(Value::as_str) {
                        Some("logo") | None => {}
                        Some(img) => drop(assets.check(&format!("{w}.alt"), img, &["png", "jpg", "jpeg"], MAX_PACKAGE, r)),
                    }
                    if d.get("stand").is_some_and(|x| !x.is_boolean()) {
                        r.err("games", format!("{w}.stand is true or false"));
                    }
                    if let Some(g) = d.get("min_gap") {
                        if !num(g).is_some_and(|x| (0.0..=480.0).contains(&x)) {
                            r.err("games", format!("{w}.min_gap is 0..480 (px at 480 lines)"));
                        }
                    }
                }
            }
            if let Some(t) = b.get("tint") {
                /* The pictures are multiplied by it: white ones follow the mood. */
                if !t.as_str().is_some_and(|t| if t.starts_with('#') { parse_hex(t).is_some() } else { first_colors.contains_key(t) }) {
                    r.err("games", format!("{what}.bezel.tint: {t} is not a colour"));
                }
            }
            if let Some(e) = b.get("edge") {
                /* A picture repeated from side to side, at the top and the
                 * bottom of the room around the game. */
                let sides = e.as_object();
                if sides.is_none() {
                    r.err("games", format!("{what}.bezel.edge is {{\"top\": {{...}}, \"bottom\": {{...}}}}"));
                }
                for (k, d) in sides.into_iter().flatten() {
                    let w = format!("{what}.bezel.edge.{k}");
                    if k != "top" && k != "bottom" {
                        r.err("games", format!("{w}: top or bottom"));
                    }
                    match d.get("image").and_then(Value::as_str) {
                        Some(i) => drop(assets.check(&w, i, &["png"], MAX_PACKAGE, r)),
                        None => r.err("games", format!("{w} needs an image")),
                    }
                    if d.get("height").is_some_and(|g| !num(g).is_some_and(|x| (4.0..=200.0).contains(&x))) {
                        r.err("games", format!("{w}.height is 4..200 (px at 480 lines)"));
                    }
                }
            }
            if let Some(Value::Object(full)) = b.get("full") {
                /* The hole is checked against the real picture rectangle
                 * by emud at session start; here only the files. */
                for (k, img) in full {
                    if !CLASSES.iter().any(|c| c.0 == k) {
                        r.warn(format!("{what}.bezel.full.{k} ignored"));
                    } else if let Some(i) = img.as_str() {
                        assets.check(&format!("{what}.bezel.full.{k}"), i, &["png"], MAX_PACKAGE, r);
                    }
                }
            }
        }
        if let Some(sh) = m.get("shader") {
            let ok = sh.get("id").and_then(Value::as_str).is_some_and(|i| SHADERS.contains(&i));
            if !ok {
                r.err("games", format!("{what}.shader.id is one of {}", SHADERS.join(", ")));
            }
            if let Some(st) = sh.get("strength") {
                if !num(st).is_some_and(|x| (0.0..=1.0).contains(&x)) {
                    r.err("games", format!("{what}.shader.strength is 0..1"));
                }
            }
        }
    };
    if let Some(d) = games.get("default") {
        check_game("games.default", d, &mut assets, r);
    }
    if let Some(Value::Object(sys)) = games.get("systems") {
        for (k, g) in sys {
            if !valid_id(k) {
                r.err("games", format!("games.systems: bad system id {k}"));
                continue;
            }
            check_game(&format!("games.systems.{k}"), g, &mut assets, r);
        }
    }
    flatten("", &Value::Object(games.clone()), &mut game_lines);

    if assets.total > MAX_PACKAGE {
        r.err("budget", format!("assets take {} MiB, at most {}", assets.total >> 20, MAX_PACKAGE >> 20));
    }

    if !r.errors.is_empty() {
        return None;
    }
    let mut files = vec![];
    let mut manifest = vec![
        ("format".to_owned(), src.format.to_string()),
        ("id".into(), id.clone()),
        /* 2: layouts name their colour tokens (themectl compiles older
         * ones again). */
        ("layout".into(), "2".into()),
        ("name".into(), s("name")),
        ("author".into(), s("author")),
        ("version".into(), version.clone()),
        ("license".into(), s("license")),
        ("min_nuubos".into(), min),
        ("extends".into(), if id == DEFAULT_THEME { String::new() } else { doc.get("extends").and_then(Value::as_str).unwrap_or(DEFAULT_THEME).to_owned() }),
        ("description".into(), s("description")),
        ("preview".into(), preview),
        ("moods".into(), moods.iter().map(|m| m.0.as_str()).collect::<Vec<_>>().join(",")),
    ];
    for (mid, name, _) in &moods {
        manifest.push((format!("mood.{mid}.name"), name.clone()));
    }
    files.push(("manifest.conf".to_owned(), conf(&manifest)));
    for (mid, _, colors) in &moods {
        let mut lines: Vec<(String, String)> = COLORS.iter().map(|k| ((*k).to_owned(), colors[*k].clone())).collect();
        lines.extend(base.iter().cloned());
        /* The default mood again under a fixed name, for readers that do
         * not know about moods (format 1 consumers read the same keys). */
        if mid == &moods[0].0 {
            files.push(("tokens.conf".into(), conf(&lines)));
        }
        files.push((format!("tokens-{mid}.conf"), conf(&lines)));
    }
    files.push(("components.conf".into(), conf(&comp_lines)));
    files.push(("screens.conf".into(), conf(&screen_lines)));
    files.push(("games.conf".into(), conf(&game_lines)));
    files.extend(layouts);
    Some(Compiled { files, images, id, version })
}

/* A background picture for each class, at the size nuubUI draws the class at
 * (1280x720 on every TV: a larger one was scaled at each drawing), cropped around `focus` (0..1), darkened by `dim` and
 * stored as JPEG: nuubUI only draws it (one image, no scaling work). Also
 * its average colour, for the contrast check. */
const BACKGROUND_SIZES: &[(&str, u32, u32)] = &[("4x3", 640, 480), ("3x2", 720, 480), ("1x1", 720, 720), ("16x9", 1280, 720)];

fn background_images(path: &Path, focus: (f64, f64), dim: f64) -> Option<(Vec<(String, Vec<u8>)>, [u8; 4])> {
    let src = image::open(path).ok()?.to_rgb8();
    let (w, h) = (src.width() as f64, src.height() as f64);
    let mut out = vec![];
    let mut sum = [0f64; 3];
    let mut n = 0f64;
    for (class, cw, ch) in BACKGROUND_SIZES {
        let scale = (*cw as f64 / w).max(*ch as f64 / h);
        let (sw, sh) = ((*cw as f64 / scale).min(w), (*ch as f64 / scale).min(h));
        let x0 = (focus.0 * w - sw / 2.0).clamp(0.0, w - sw);
        let y0 = (focus.1 * h - sh / 2.0).clamp(0.0, h - sh);
        let crop = image::imageops::crop_imm(&src, x0 as u32, y0 as u32, (sw as u32).max(1), (sh as u32).max(1)).to_image();
        let mut img = image::imageops::resize(&crop, *cw, *ch, image::imageops::FilterType::CatmullRom);
        let keep = 1.0 - dim;
        for p in img.pixels_mut() {
            for i in 0..3 {
                p.0[i] = (p.0[i] as f64 * keep).round() as u8;
                sum[i] += p.0[i] as f64;
            }
            n += 1.0;
        }
        let mut bytes = vec![];
        image::codecs::jpeg::JpegEncoder::new_with_quality(&mut bytes, 88).encode_image(&img).ok()?;
        out.push(((*class).to_owned(), bytes));
    }
    let mean = [(sum[0] / n) as u8, (sum[1] / n) as u8, (sum[2] / n) as u8, 255];
    Some((out, mean))
}

/* The compiled folder replaces the old one only when complete. */
fn write_out(out: &Path, c: &Compiled) -> std::io::Result<()> {
    let tmp = out.with_extension("new");
    let _ = fs::remove_dir_all(&tmp);
    fs::create_dir_all(&tmp)?;
    for (name, text) in &c.files {
        fs::write(tmp.join(name), text)?;
    }
    for (name, bytes) in &c.images {
        fs::write(tmp.join(name), bytes)?;
    }
    let old = out.with_extension("old");
    let _ = fs::remove_dir_all(&old);
    if out.exists() {
        fs::rename(out, &old)?;
    }
    fs::rename(&tmp, out)?;
    let _ = fs::remove_dir_all(&old);
    Ok(())
}

fn main() {
    let mut roots = vec![];
    let mut check = false;
    let mut strip = String::new();
    let mut pos = vec![];
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        match a.as_str() {
            "--themes" => roots.extend(args.next().map(PathBuf::from)),
            "--check" => check = true,
            "--measure" => {
                let f = args.next().map(PathBuf::from).unwrap_or_default();
                match text_width(&f) {
                    Some(w) => println!("{w:.4}"),
                    None => println!("ERR font"),
                }
                return;
            }
            "--strip" => strip = args.next().unwrap_or_default().trim_end_matches('/').to_owned(),
            "-h" | "--help" => {
                println!("usage: nuubos-theme-build [--themes DIR]... [--strip PREFIX] [--check] SRC [OUT]");
                return;
            }
            _ => pos.push(PathBuf::from(a)),
        }
    }
    if roots.is_empty() {
        roots = vec!["/usr/share/nuubos/themes".into(), "/userdata/themes".into()];
    }
    let Some(src_dir) = pos.first().cloned() else {
        eprintln!("usage: nuubos-theme-build [--themes DIR]... [--strip PREFIX] [--check] SRC [OUT]");
        std::process::exit(2);
    };
    let src_dir = fs::canonicalize(&src_dir).unwrap_or(src_dir);
    let out = pos.get(1).cloned().unwrap_or_else(|| src_dir.join("compiled"));
    let mut r = Report { errors: vec![], warnings: vec![] };
    let compiled = load(&src_dir, &mut r).and_then(|s| compile(&s, &roots, &strip, &mut r));
    for w in &r.warnings {
        println!("WARN {w}");
    }
    match compiled {
        Some(c) if r.errors.is_empty() => {
            if !check {
                if let Err(e) = write_out(&out, &c) {
                    println!("ERR storage {e}");
                    std::process::exit(1);
                }
            }
            println!("OK {} {}", c.id, c.version);
        }
        _ => {
            if r.errors.is_empty() {
                r.err("manifest", "theme does not load");
            }
            for (code, text) in &r.errors {
                println!("ERR {code} {text}");
            }
            std::process::exit(1);
        }
    }
}
