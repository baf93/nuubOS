/*
 * Themes (EPIC-008): the active user's theme package sets the Theme
 * tokens of home.slint. nuubos-themectl owns packages, validation and the
 * per-user selection; this module only reads the selected package's color
 * tokens. Anything invalid keeps the built-in values; safe mode always uses
 * them (EPIC-050).
 */

use crate::{tr, HomeWindow, Look, Motion, Shape, Theme, ThemeCardData, ThemeEl, ThemeRect};
use slint::{Model, VecModel};
use slint::{Color, ComponentHandle};
use std::process::Command;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::thread;

const THEMECTL: &str = "/usr/bin/nuubos-themectl";

/* Built-in nuubOS values (the default theme's compiled tokens hold the
 * same): every token is reset to these first, so a theme that sets fewer
 * keys (a format 1 Mood file read directly) never keeps the previous
 * theme's values. */
const DEFAULTS: &[(&str, &str)] = &[
    ("accent", "#3a86ff"), ("accent-light", "#73a8ff"), ("accent-muted", "#5b86d6"),
    ("accent-text", "#cfe2ff"), ("focus-fill", "#18283c"), ("text", "#f5f6f8"),
    ("text-secondary", "#a8adb5"), ("text-dim", "#8e949d"), ("text-faint", "#7f858e"),
    ("text-disabled", "#555b64"), ("background", "#0d0e10"), ("surface", "#24272d"),
    ("border", "#30343b"), ("border-soft", "#2c3036"), ("warning", "#f2b84b"),
    ("success", "#43d17a"), ("danger", "#ff5c5c"), ("notice", "#ffc94a"),
    ("dimmed", "#6f757e"), ("avatar-fill", "#11151a"),
    ("shape.radius-xs", "4"), ("shape.radius-s", "8"), ("shape.radius-m", "12"),
    ("shape.radius-l", "16"), ("shape.radius-xl", "28"),
    ("motion.speed", "1"), ("font.scale", "1"),
];

/* The theme's font scale, multiplied into the device Text Size
 * (apply_text_size). f32 bits. */
static FONT_SCALE: AtomicU32 = AtomicU32::new(0x3f80_0000);

pub fn font_scale() -> f32 {
    f32::from_bits(FONT_SCALE.load(Ordering::Relaxed))
}

fn parse_color(v: &str) -> Option<Color> {
    let hex = v.strip_prefix('#')?;
    if hex.len() != 6 {
        return None;
    }
    let n = u32::from_str_radix(hex, 16).ok()?;
    Some(Color::from_rgb_u8((n >> 16) as u8, (n >> 8) as u8, n as u8))
}

/* The tokens file of a theme folder: compiled (themectl build; its
 * default mood), else a format 1 theme.conf. */
pub fn tokens_file(dir: &str) -> String {
    let compiled = format!("{dir}/compiled/tokens.conf");
    if std::path::Path::new(&compiled).is_file() { compiled } else { format!("{dir}/theme.conf") }
}

/* Every token of a tokens file, the built-in value where it is missing
 * or invalid (checked again in apply). */
pub fn load(file: &str) -> Vec<(String, String)> {
    let text = std::fs::read_to_string(file).unwrap_or_default();
    /* Asset paths are relative to the theme folder (the one holding
     * compiled/), or absolute for a base theme's. */
    let dir = std::path::Path::new(file)
        .parent()
        .map(|p| if p.ends_with("compiled") { p.parent().unwrap_or(p) } else { p })
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_default();
    let font = text
        .lines()
        .find_map(|l| l.strip_prefix("font.ui="))
        .map(|f| if f.starts_with('/') { f.to_owned() } else { format!("{dir}/{f}") })
        .unwrap_or_default();
    let title = text
        .lines()
        .find_map(|l| l.strip_prefix("font.title="))
        .map(|f| if f.starts_with('/') { f.to_owned() } else { format!("{dir}/{f}") })
        .unwrap_or_default();
    std::iter::once(("font.ui".to_owned(), font))
        .chain(std::iter::once(("font.title".to_owned(), title)))
        .chain(std::iter::once(("dir".to_owned(), dir.clone())))
        .chain(DEFAULTS
        .iter()
        .map(|(k, d)| {
            let v = text
                .lines()
                .find_map(|l| l.strip_prefix(*k).and_then(|r| r.strip_prefix('=')))
                .map(|v| v.trim().to_owned())
                .unwrap_or_else(|| (*d).to_owned());
            ((*k).to_owned(), v)
        }))
        .collect()
}

thread_local! {
    /* Font files registered with Slint (path -> family), once each. */
    static FONTS: std::cell::RefCell<Vec<(String, String)>> = const { std::cell::RefCell::new(Vec::new()) };
}

/* The family name of a theme font, registered on first use; None for no
 * font or one that does not load (the built-in Cantarell stays). */
fn font_family(path: &str) -> Option<String> {
    if path.is_empty() {
        return None;
    }
    if let Some(f) = FONTS.with(|c| c.borrow().iter().find(|(p, _)| p == path).map(|(_, f)| f.clone())) {
        return Some(f);
    }
    let data = std::fs::read(path).ok()?;
    use slint::fontique_011::fontique;
    let mut collection = slint::fontique_011::shared_collection();
    let fonts = collection.register_fonts(fontique::Blob::new(std::sync::Arc::new(data)), None);
    let family = fonts.first().and_then(|(id, _)| collection.family_name(*id)).map(str::to_owned)?;
    FONTS.with(|c| c.borrow_mut().push((path.to_owned(), family.clone())));
    Some(family)
}

/* The theme's free layout of Home (compiled layout-<class>.tsv, the class
 * of this window): decorations behind / in front of the native rows (array
 * order = z order), and the rows' own rectangle when the theme places a
 * list bound to rows. No layout file = the built-in Home, untouched. */
/* The screen class of this window (the theme compiler's 4:3, 3:2, 1:1,
 * 16:9), its logical size and the window's. */
fn class(ui: &HomeWindow) -> (&'static str, f32, f32, f32, f32) {
    let size = ui.window().size().to_logical(ui.window().scale_factor());
    let (w, h) = (size.width.max(1.0), size.height.max(1.0));
    let aspect = w / h;
    let (class, cw, ch) = if aspect > 1.65 {
        ("16x9", 1280.0, 720.0)
    } else if aspect > 1.42 {
        ("3x2", 720.0, 480.0)
    } else if aspect > 1.15 {
        ("4x3", 640.0, 480.0)
    } else {
        ("1x1", 640.0, 640.0)
    };
    (class, cw, ch, w, h)
}

/* The pages a theme lays out freely: Home and its inner pages (a system's
 * games, Game Details, Start Game). Each page's list element is where its
 * native content goes; the other elements decorate it, behind or (after
 * the list in the array) in front. */
const PAGES: &[&str] = &["home", "game_list", "game_details", "start_game"];

fn apply_home_layout(ui: &HomeWindow, dir: &str) {
    /* A colour named by its token has the value of the mood on screen
     * (until 2026-12-26 the compiler wrote the first mood's: Terminal in
     * Amber kept a green Home). */
    let colors = LAYOUT_COLORS.with(|c| c.borrow().clone());
    let ink0 = colors.iter().find(|(n, _)| n == "text").and_then(|(_, c)| parse_color(c)).or_else(|| parse_color(DEFAULTS[5].1)).unwrap_or_default();
    let el_prop = |el: &mut ThemeEl, k: &str, v: &str, dir: &str, us: f32| {
        let named = matches!(k, "color" | "fill" | "fill2" | "border" | "text_shadow" | "shadow_color")
            .then(|| colors.iter().find(|(n, _)| n == v)).flatten();
        el_prop(el, k, named.map_or(v, |(_, c)| c.as_str()), dir, us);
    };
    let (class, cw, ch, w, h) = class(ui);
    let (sx, sy) = (w / cw, h / ch);
    let u = ch / 480.0;
    /* nuubOS's bars keep their height (50 and 52 px) on a screen shorter
     * than its class (720x480 is 427 px high): what the theme placed
     * between them stays between them (Kapow's last row was under the
     * bottom bar, 2026-12-26). */
    let down = |y: f32| {
        let (top, end) = (50.0 * u, ch - 52.0 * u);
        if sy >= 0.999 || h < 200.0 {
            y * sy
        } else if y <= top {
            y / u
        } else if y <= end {
            50.0 + (y - top) * (h - 102.0) / (end - top)
        } else {
            h - 52.0 + (y - end) / u
        }
    };
    let text = if dir.is_empty() { String::new() } else { std::fs::read_to_string(format!("{dir}/compiled/layout-{class}.tsv")).unwrap_or_default() };
    let mut els: Vec<(String, String, ThemeEl)> = vec![];
    let mut rects: [Option<(f32, f32, f32, f32)>; 4] = [None; 4];
    /* Each page's list: its element id (the Theme Studio drags it by its
     * map entry) and whether its info panel / section titles are drawn. */
    let mut list_ids: [String; 4] = Default::default();
    let mut list_info = [true; 4];
    let mut list_titles = [true; 4];
    let mut list_columns = 0;
    /* The Home engine (themelists.rs): every list of Home (id, rect,
     * its properties) and the elements of the card templates (parent =
     * the list; rectangles relative to the card). */
    let mut home_lists: Vec<(String, (f32, f32, f32, f32), Vec<(String, String)>)> = vec![];
    let mut tmpl: Vec<(String, String, ThemeEl)> = vec![];
    /* A system's games (game_list) drawn by the engine too: its list,
     * props and card template (theming.md "Game list engine"). */
    let mut lib_list: Option<(String, (f32, f32, f32, f32), Vec<(String, String)>)> = None;
    let mut lib_tmpl: Vec<ThemeEl> = vec![];
    for line in text.lines() {
        let f: Vec<&str> = line.split('\t').collect();
        let page = f.get(1).and_then(|p| PAGES.iter().position(|x| x == p));
        if f.len() >= 11 && f[0] == "E" && f[1] == "home" && f[3].is_empty() && f[4] == "list" {
            let n = |i: usize| f[i].parse::<f32>().unwrap_or(0.0);
            home_lists.push((f[2].to_owned(), (n(5) * sx, down(n(6)), n(7) * sx, down(n(6) + n(8)) - down(n(6))), vec![]));
        }
        if f.len() >= 11 && f[0] == "E" && f[1] == "game_list" && f[3].is_empty() && f[4] == "list" && lib_list.is_none() {
            let n = |i: usize| f[i].parse::<f32>().unwrap_or(0.0);
            lib_list = Some((f[2].to_owned(), (n(5) * sx, down(n(6)), n(7) * sx, down(n(6) + n(8)) - down(n(6))), vec![]));
        }
        if f.len() >= 11 && f[0] == "E" && f[1] == "game_list" && !f[3].is_empty() && lib_list.as_ref().is_some_and(|(id, ..)| id == f[3]) {
            let n = |i: usize| f[i].parse::<f32>().unwrap_or(0.0);
            lib_tmpl.push(ThemeEl {
                kind: f[4].into(),
                page: f[1].into(),
                x: n(5) * sx, y: n(6) * sy, w: n(7) * sx, h: n(8) * sy,
                rot: n(9),
                ink: ink0,
                size: 16.0 * u * sy,
                id: f[2].into(),
                ..Default::default()
            });
            continue;
        }
        if f.len() >= 5 && f[0] == "P" && f[1] == "game_list" {
            if let Some((id, _, props)) = lib_list.as_mut() {
                if id == f[2] {
                    props.push((f[3].to_owned(), f[4].to_owned()));
                } else if let Some(el) = lib_tmpl.iter_mut().find(|e| e.id.as_str() == f[2]) {
                    el_prop(el, f[3], f[4], dir, u * sy);
                    continue;
                }
            }
        }
        if f.len() >= 11 && f[0] == "E" && f[1] == "home" && !f[3].is_empty() && home_lists.iter().any(|(id, ..)| id == f[3]) {
            let n = |i: usize| f[i].parse::<f32>().unwrap_or(0.0);
            tmpl.push((f[3].to_owned(), f[2].to_owned(), ThemeEl {
                kind: f[4].into(),
                page: f[1].into(),
                x: n(5) * sx, y: n(6) * sy, w: n(7) * sx, h: n(8) * sy,
                rot: n(9),
                ink: ink0,
                size: 16.0 * u * sy,
                id: f[2].into(),
                ..Default::default()
            }));
            continue;
        }
        if f.len() >= 5 && f[0] == "P" && f[1] == "home" {
            if let Some((.., props)) = home_lists.iter_mut().find(|(id, ..)| id == f[2]) {
                props.push((f[3].to_owned(), f[4].to_owned()));
            } else if let Some((_, _, el)) = tmpl.iter_mut().find(|(_, id, _)| id == f[2]) {
                el_prop(el, f[3], f[4], dir, u * sy);
                continue;
            }
        }
        if f.len() >= 11 && f[0] == "E" && f[3].is_empty() && page.is_some() {
            let pi = page.unwrap_or(0);
            let n = |i: usize| f[i].parse::<f32>().unwrap_or(0.0);
            let (x, y, ew, eh) = (n(5) * sx, down(n(6)), n(7) * sx, down(n(6) + n(8)) - down(n(6)));
            if f[4] == "list" {
                if rects[pi].is_none() {
                    rects[pi] = Some((x, y, ew, eh));
                    list_ids[pi] = f[2].to_owned();
                }
                continue;
            }
            els.push((f[1].to_owned(), f[2].to_owned(), ThemeEl {
                kind: f[4].into(),
                page: f[1].into(),
                x, y, w: ew, h: eh,
                rot: n(9),
                front: rects[pi].is_some(),
                ink: ink0,
                size: 16.0 * u * sy,
                gap: -1.0,
                id: f[2].into(),
                ..Default::default()
            }));
        } else if f.len() >= 5 && f[0] == "P" && page.is_some() {
            let pi = page.unwrap_or(0);
            if !list_ids[pi].is_empty() && list_ids[pi] == f[2] {
                match f[3] {
                    "info" => list_info[pi] = f[4] != "false",
                    "titles" => list_titles[pi] = f[4] != "false",
                    "columns" if pi == 1 => list_columns = f[4].parse::<i32>().ok().filter(|c| (2..=6).contains(c)).unwrap_or(0),
                    _ => {}
                }
                continue;
            }
            let Some((_, _, el)) = els.iter_mut().find(|(p, id, _)| p == f[1] && id == f[2]) else { continue };
            el_prop(el, f[3], f[4], dir, u * sy);
        }
    }
    /* Home lists bound to anything but nuubOS's rows: the engine. */
    let us = u * sy;
    let specs: Vec<crate::themelists::ListSpec> = home_lists
        .iter()
        .filter_map(|(id, rect, props)| {
            let get = |k: &str| props.iter().find(|(p, _)| p == k).map(|(_, v)| v.as_str());
            if get("bind").unwrap_or("rows") == "rows" {
                return None;
            }
            Some(list_spec(id, *rect, props, tmpl.iter().filter(|(p, ..)| p == id).map(|(.., e)| e.clone()).collect(), us, (w, h)))
        })
        .collect();
    let engine = !specs.is_empty();
    crate::themelists::configure(ui, specs, us);
    /* The game list by the engine: any layout but nuubOS's grid, or the
     * grid with the theme's own card (a template or a card size). */
    let lib = lib_list.and_then(|(id, rect, props)| {
        let get = |k: &str| props.iter().find(|(p, _)| p == k).map(|(_, v)| v.as_str());
        let own = get("layout").is_some_and(|l| l != "grid") || !lib_tmpl.is_empty() || get("item.0").is_some();
        own.then(|| list_spec(&id, rect, &props, lib_tmpl, us, (w, h)))
    });
    if lib.is_some() {
        rects[1] = None;
    }
    crate::themelists::configure_library(ui, lib, us);
    if engine {
        rects[0] = None;
        list_ids[0].clear();
    }
    /* Game Details as the theme's parts (an actions element): the
     * actions and the description are single pieces with state, drawn
     * by their own views (theming.md "Game Details parts"). */
    let part = |els: &mut Vec<(String, String, ThemeEl)>, kind: &str| {
        let i = els.iter().position(|(p, _, e)| p == "game_details" && e.kind == kind)?;
        let (.., e) = els.remove(i);
        els.retain(|(p, _, e)| !(p == "game_details" && e.kind == kind));
        Some(e)
    };
    let actions = part(&mut els, "actions");
    let desc = part(&mut els, "description");
    ui.set_theme_details_parts(actions.is_some());
    ui.set_theme_details_desc_on(desc.is_some());
    let gap0 = 10.0 * us;
    ui.set_theme_details_actions(actions.map(|mut e| { if e.gap < 0.0 { e.gap = gap0; } e }).unwrap_or_default());
    ui.set_theme_details_desc(desc.unwrap_or_default());
    if ui.get_theme_details_parts() {
        rects[2] = None;
        list_ids[2].clear();
    }
    /* Start Game as parts: its large preview placed by the theme; the
     * `saves` list then holds only the save cards. */
    let preview = els.iter().position(|(p, _, e)| p == "start_game" && e.kind == "save_preview").map(|i| els.remove(i).2);
    els.retain(|(p, _, e)| !(p == "start_game" && e.kind == "save_preview"));
    ui.set_theme_start_parts(preview.is_some() && rects[3].is_some());
    ui.set_theme_start_preview(preview.unwrap_or_default());
    let (home, pages): (Vec<_>, Vec<_>) = els.into_iter().map(|(p, _, e)| (p, e)).partition(|(p, _)| p == "home");
    ui.set_theme_home(slint::ModelRc::new(VecModel::from(home.into_iter().map(|(_, e)| e).collect::<Vec<_>>())));
    ui.set_theme_pages(slint::ModelRc::new(VecModel::from(pages.into_iter().map(|(_, e)| e).collect::<Vec<_>>())));
    match rects[0] {
        Some((x, y, rw, rh)) => {
            ui.set_theme_rows_x(x);
            ui.set_theme_rows_y(y);
            ui.set_theme_rows_w(rw);
            ui.set_theme_rows_h(rh);
            ui.set_theme_rows_set(true);
        }
        None => ui.set_theme_rows_set(false),
    }
    ui.set_theme_rows_id(list_ids[0].as_str().into());
    ui.set_theme_rows_info(list_info[0]);
    ui.set_theme_rows_titles(list_titles[0]);
    ui.set_theme_list_info(list_info[1]);
    ui.set_theme_list_columns(list_columns);
    /* The inner pages' content rectangles (x, y, w, h; w = 0: nuubOS's). */
    let r = |i: usize| rects[i].map(|(x, y, rw, rh)| ThemeRect { x, y, w: rw, h: rh, id: list_ids[i].as_str().into() }).unwrap_or_default();
    ui.set_theme_list(r(1));
    ui.set_theme_details(r(2));
    ui.set_theme_start(r(3));
}

/* An engine list from its layout rows (theming.md "Home engine"). */
fn list_spec(id: &str, (x, y, w, h): (f32, f32, f32, f32), props: &[(String, String)], tmpl: Vec<ThemeEl>, us: f32, screen: (f32, f32)) -> crate::themelists::ListSpec {
    let get = |k: &str| props.iter().find(|(p, _)| p == k).map(|(_, v)| v.as_str());
    let num = |k: &str| get(k).and_then(|v| v.parse::<f32>().ok());
    let layout = crate::themelists::ListSpec::layout_of(get("layout").unwrap_or("carousel"));
    let flag = |k: &str| get(k).map(|v| v == "true");
    crate::themelists::ListSpec {
        id: id.to_owned(),
        bind: get("bind").unwrap_or("games").to_owned(),
        scope: get("scope").unwrap_or("").to_owned(),
        layout,
        x, y, w, h,
        iw: num("item.0").or_else(|| num("params.item.0")).unwrap_or(0.0) * us,
        ih: num("item.1").or_else(|| num("params.item.1")).unwrap_or(0.0) * us,
        gap: num("gap").unwrap_or(12.0).clamp(0.0, 200.0) * us,
        cols: num("columns").map(|c| c as i32).unwrap_or(0),
        scale: num("focus_scale").unwrap_or(if matches!(layout, 0 | 5) { 1.06 } else { 1.0 }).clamp(0.5, 1.6),
        ring: flag("ring").unwrap_or(true),
        covers: flag("covers").unwrap_or(true),
        center: flag("center"),
        vertical: get("direction") == Some("vertical"),
        wrap: flag("wrap"),
        nav: ["up", "down", "left", "right"].map(|d| get(&format!("nav.{d}")).unwrap_or("").to_owned()),
        tmpl,
        screen,
    }
}

/* One property of a theme element (layout P row); lengths in u. */
fn el_prop(el: &mut ThemeEl, k: &str, v: &str, dir: &str, us: f32) {
    match k {
        "fill" => el.fill = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or_default(),
        "color" => {
            el.ink = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or(el.ink);
            el.inked = true;
        }
        "show" => el.show = match v { "icon" => 2, "label" => 3, _ => 1 },
        "shape" => el.shape = match v {
            "ellipse" => 1, "line" => 2, "triangle" => 3, "diamond" => 4, "arrow" => 5, "star" => 6, "chevron" => 7, "hexagon" => 8,
            _ => 0,
        },
        "fill2" => el.fill2 = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or_default(),
        /* Round 4 (theming.md): image fit, text box, shadows' colours. */
        "fit" => el.fit = match v { "cover" => 1, "stretch" => 2, "contain" => 3, _ => 0 },
        "valign" => el.valign = match v { "top" => 1, "bottom" => 2, _ => 0 },
        "wrap" => el.wrap = v == "true",
        "letter_spacing" => el.spacing = v.parse::<f32>().unwrap_or(0.0).clamp(0.0, 8.0) * us,
        "text_shadow" => el.tshadow = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or_default(),
        "shadow_color" => el.shadow_color = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or_default(),
        "gradient" => el.grad = match v { "down" => 1, "across" => 2, "diagonal" => 3, _ => 0 },
        "text" => el.text = v.into(),
        "bind" => el.bind = v.into(),
        "font_size" => {
            el.size = v.parse::<f32>().unwrap_or(16.0) * us;
            el.sized = true;
        }
        "radius" => {
            el.radius = v.parse::<f32>().unwrap_or(0.0) * us;
            el.cornered = true;
        }
        /* Theme Studio's basics: opacity 0.05..1, a border, a
         * shadow (u), text weight and alignment. */
        "opacity" => el.fade = 1.0 - v.parse::<f32>().unwrap_or(1.0).clamp(0.05, 1.0),
        "border" => el.border = parse_color(v).or_else(|| parse_rgba(v)).unwrap_or_default(),
        "border_w" => el.border_w = v.parse::<f32>().unwrap_or(0.0).clamp(0.0, 16.0) * us,
        "shadow" => el.shadow = v.parse::<f32>().unwrap_or(0.0).clamp(0.0, 32.0) * us,
        "weight" => el.weight = v.parse::<i32>().unwrap_or(400).clamp(100, 900),
        "align" => el.align = match v { "center" => 1, "right" => 2, _ => 0 },
        /* ui | title, or a font file of the theme (the Studio's catalogue
         * copies its pick into the theme's fonts/). */
        "font" => {
            el.title_font = v == "title";
            el.family = if v == "ui" || v == "title" {
                Default::default()
            } else {
                let p = if v.starts_with('/') { v.to_owned() } else { format!("{dir}/{v}") };
                font_family(&p).unwrap_or_default().into()
            };
        }
        /* A bar piece's own icon in place of nuubOS's. */
        "icon" => {
            let p = if v.starts_with('/') { v.to_owned() } else { format!("{dir}/{v}") };
            el.img = slint::Image::load_from_path(std::path::Path::new(&p)).unwrap_or_default();
            el.icon_ok = el.img.size().width > 0;
        }
        "uppercase" => el.upper = v == "true",
        /* In a card template: on the focused card only, or the others. */
        "visible_when" | "visible_when.0" => el.when = match v { "focused" | "selected" => 1, "unfocused" => 2, _ => el.when },
        /* Game Details' actions part. */
        "direction" => el.dir = i32::from(v == "vertical"),
        "gap" => el.gap = v.parse::<f32>().unwrap_or(10.0).clamp(0.0, 100.0) * us,
        "labels" => el.labels = v == "true",
        "image" => {
            let p = if v.starts_with('/') { v.to_owned() } else { format!("{dir}/{v}") };
            el.img = slint::Image::load_from_path(std::path::Path::new(&p)).unwrap_or_default();
        }
        _ => {}
    }
}

fn parse_rgba(v: &str) -> Option<Color> {
    let hex = v.strip_prefix('#')?;
    if hex.len() != 8 {
        return None;
    }
    let n = u32::from_str_radix(hex, 16).ok()?;
    Some(Color::from_argb_u8(n as u8, (n >> 24) as u8, (n >> 16) as u8, (n >> 8) as u8))
}

thread_local! {
    /* The folder of the theme on screen, for a re-layout on resize. */
    static LAYOUT_COLORS: std::cell::RefCell<Vec<(String, String)>> = const { std::cell::RefCell::new(Vec::new()) };
    static LAYOUT_DIR: std::cell::RefCell<String> = const { std::cell::RefCell::new(String::new()) };
}

/* The window changed size (HDMI, first show): the layout of its class. */
pub fn relayout(ui: &HomeWindow) {
    let dir = LAYOUT_DIR.with(|d| d.borrow().clone());
    apply_home_layout(ui, &dir);
    apply_background(ui, &dir);
}

/* game_card.radius in logical px (f32 bits, negative = nuubOS's) and
 * Shape.medium: the cover loaders round covers with them. */
static CARD_RADIUS: AtomicU32 = AtomicU32::new(0xbf80_0000);
static SHAPE_MEDIUM: AtomicU32 = AtomicU32::new(0x4140_0000);
/* game_card.aspect: one shape for every game card (f32 bits, 0 = the cover's). */
static CARD_ASPECT: AtomicU32 = AtomicU32::new(0);

pub fn card_aspect() -> Option<f32> {
    let a = f32::from_bits(CARD_ASPECT.load(Ordering::Relaxed));
    (0.5..=1.8).contains(&a).then_some(a)
}

/* Corner radius of a cover `target_px` high, in physical px: the theme's,
 * else Shape.medium but at least `frac` of the height (Look.cover-radius). */
pub fn cover_radius(scale: f32, target_px: u32, frac: f32) -> f32 {
    let r = f32::from_bits(CARD_RADIUS.load(Ordering::Relaxed));
    if r >= 0.0 {
        r * scale
    } else {
        (f32::from_bits(SHAPE_MEDIUM.load(Ordering::Relaxed)) * scale).max(target_px as f32 * frac)
    }
}

/* Cover cache key part: covers shaped for another radius are not reused. */
pub fn cover_radius_tag() -> u32 {
    CARD_RADIUS.load(Ordering::Relaxed) ^ SHAPE_MEDIUM.load(Ordering::Relaxed) ^ CARD_ASPECT.load(Ordering::Relaxed).rotate_left(7)
}

/* The theme's components (compiled/components.conf): card corners, the
 * focus look, the background and the top bar. Colours may name a token of
 * the mood on screen. Missing file or key = nuubOS's. */
fn apply_components(ui: &HomeWindow, dir: &str, tokens: &[(String, String)]) -> bool {
    let text = if dir.is_empty() { String::new() } else { std::fs::read_to_string(format!("{dir}/compiled/components.conf")).unwrap_or_default() };
    let get = |k: &str| text.lines().find_map(|l| l.strip_prefix(k).and_then(|r| r.strip_prefix('='))).map(str::trim);
    let color = |k: &str| {
        let v = get(k)?;
        parse_color(v).or_else(|| tokens.iter().find(|(t, _)| t == v).and_then(|(_, c)| parse_color(c)))
    };
    let look = ui.global::<Look>();
    let before = cover_radius_tag();
    let radius = get("game_card.radius.px").and_then(|v| v.parse::<f32>().ok()).filter(|r| (0.0..=48.0).contains(r));
    CARD_RADIUS.store(radius.unwrap_or(-1.0).to_bits(), Ordering::Relaxed);
    let medium = tokens.iter().find(|(k, _)| k == "shape.radius-m").and_then(|(_, v)| v.parse::<f32>().ok()).unwrap_or(12.0);
    SHAPE_MEDIUM.store(medium.to_bits(), Ordering::Relaxed);
    look.set_card_radius(radius.unwrap_or(-1.0));
    /* Comic-panel parts of the game cards. */
    let num = |k: &str, lo: f32, hi: f32| get(k).and_then(|v| v.parse::<f32>().ok()).filter(|x| (lo..=hi).contains(x));
    let picture = |k: &str| -> Option<slint::Image> {
        let v = get(k).filter(|v| !v.is_empty() && !dir.is_empty() && !v.contains(".."))?;
        slint::Image::load_from_path(std::path::Path::new(&format!("{dir}/{v}"))).ok()
    };
    let ink = color("game_card.ink");
    look.set_card_ink(ink.unwrap_or_default());
    look.set_card_ink_w(if ink.is_some() { num("game_card.ink_width", 0.0, 8.0).unwrap_or(3.0) } else { 0.0 });
    look.set_card_offset(if ink.is_some() { num("game_card.offset", 0.0, 12.0).unwrap_or(0.0) } else { 0.0 });
    let tex = picture("game_card.texture");
    look.set_card_texture_on(tex.is_some());
    look.set_card_texture(tex.unwrap_or_default());
    look.set_card_caption(get("game_card.caption") == Some("true"));
    look.set_card_caption_fill(color("game_card.caption_fill").or_else(|| tokens.iter().find(|(t, _)| t == "accent").and_then(|(_, c)| parse_color(c))).unwrap_or_else(|| Color::from_rgb_u8(0xff, 0xd2, 0x3f)));
    look.set_card_caption_ink(color("game_card.caption_ink").or(ink).unwrap_or_else(|| Color::from_rgb_u8(0, 0, 0)));
    let sticker = picture("game_card.sticker");
    look.set_card_sticker_on(sticker.is_some());
    look.set_card_sticker(sticker.unwrap_or_default());
    look.set_card_tilt(num("game_card.tilt", -6.0, 6.0).unwrap_or(0.0));
    let frame = picture("game_card.frame");
    look.set_card_frame_on(frame.is_some());
    look.set_card_frame(frame.unwrap_or_default());
    look.set_card_frame_top(get("game_card.frame_on_top") == Some("true"));
    let win: Vec<f32> = (0..4).filter_map(|i| num(&format!("game_card.window.{i}"), 0.0, 100.0)).collect();
    let win = if win.len() == 4 { win } else { vec![0.0, 0.0, 100.0, 100.0] };
    look.set_card_window(slint::ModelRc::new(VecModel::from(win.iter().map(|v| v / 100.0).collect::<Vec<f32>>())));
    look.set_card_lift(num("game_card.lift", -24.0, 24.0).unwrap_or(0.0));
    CARD_ASPECT.store(num("game_card.aspect", 0.5, 1.8).unwrap_or(0.0).to_bits(), Ordering::Relaxed);
    look.set_focus_border(get("focus.variant") == Some("border"));
    match color("focus.color") {
        Some(c) => {
            look.set_focus_color(c);
            look.set_focus_color_set(true);
        }
        None => look.set_focus_color_set(false),
    }
    look.set_focus_width(get("focus.width").and_then(|v| v.parse::<f32>().ok()).filter(|w| (1.0..=8.0).contains(w)).unwrap_or(3.0));
    let kind = match get("background.variant") {
        Some("gradient") => match (color("background.from"), color("background.to")) {
            (Some(from), Some(to)) => {
                look.set_background_from(from);
                look.set_background_to(to);
                look.set_background_angle(get("background.angle").and_then(|v| v.parse().ok()).unwrap_or(180.0));
                1
            }
            _ => 0,
        },
        Some("image") => 2,
        _ => 0,
    };
    look.set_background_kind(kind);
    BG_BASE.with(|b| b.set(kind));
    BACKGROUND.with(|b| *b.borrow_mut() = (text.clone(), String::new()));
    apply_background(ui, dir);
    look.set_top_bar_minimal(get("top_bar.variant") == Some("minimal"));
    /* Zones: top_bar.<zone>.<n>=item, in order. */
    let zone = |z: &str| -> Vec<slint::SharedString> {
        (0..16).map_while(|i| get(&format!("top_bar.{z}.{i}"))).map(Into::into).collect()
    };
    let slots = get("top_bar.zones") == Some("1");
    look.set_top_left(slint::ModelRc::new(VecModel::from(zone("left"))));
    look.set_top_center(slint::ModelRc::new(VecModel::from(zone("center"))));
    look.set_top_right(slint::ModelRc::new(VecModel::from(zone("right"))));
    look.set_top_bar_slots(slots);
    look.set_bottom_bar_minimal(get("bottom_bar.variant") == Some("minimal"));
    let zone = |z: &str| -> Vec<slint::SharedString> {
        (0..16).map_while(|i| get(&format!("bottom_bar.{z}.{i}"))).map(Into::into).collect()
    };
    look.set_bottom_left(slint::ModelRc::new(VecModel::from(zone("left"))));
    look.set_bottom_center(slint::ModelRc::new(VecModel::from(zone("center"))));
    look.set_bottom_right(slint::ModelRc::new(VecModel::from(zone("right"))));
    look.set_bottom_bar_slots(get("bottom_bar.zones") == Some("1"));
    /* Settings rows, arrows, section titles, buttons. */
    let px = |k: &str, lo: f32, hi: f32| get(k).and_then(|v| v.parse::<f32>().ok()).filter(|x| (lo..=hi).contains(x));
    let variant = get("list_row.variant");
    look.set_row_flat(variant == Some("flat"));
    look.set_row_pill(variant == Some("pill"));
    look.set_row_radius(px("list_row.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    let set_color = |c: Option<Color>, set: &dyn Fn(Color), flag: &dyn Fn(bool)| match c {
        Some(c) => {
            set(c);
            flag(true);
        }
        None => flag(false),
    };
    set_color(color("list_row.fill"), &|c| look.set_row_fill(c), &|b| look.set_row_fill_set(b));
    set_color(color("list_row.focus_fill"), &|c| look.set_row_focus(c), &|b| look.set_row_focus_set(b));
    look.set_chevron(match get("chevron.variant") { Some("triangle") => 1, Some("plus") => 2, Some("none") => 3, _ => 0 });
    set_color(color("chevron.color"), &|c| look.set_chevron_color(c), &|b| look.set_chevron_color_set(b));
    look.set_section_size(px("section_title.size", 11.0, 20.0).unwrap_or(13.0));
    look.set_section_weight(px("section_title.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(600));
    look.set_section_upper(get("section_title.uppercase") == Some("true"));
    set_color(color("section_title.color"), &|c| look.set_section_color(c), &|b| look.set_section_color_set(b));
    set_color(color("section_title.fill"), &|c| look.set_section_fill(c), &|b| look.set_section_fill_set(b));
    look.set_button_radius(px("button.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    set_color(color("button.fill"), &|c| look.set_button_fill(c), &|b| look.set_button_fill_set(b));
    set_color(color("button.focus_fill"), &|c| look.set_button_focus(c), &|b| look.set_button_focus_set(b));
    look.set_toggle_square(get("toggle.variant") == Some("square"));
    set_color(color("toggle.color"), &|c| look.set_toggle_color(c), &|b| look.set_toggle_color_set(b));
    look.set_slider_thin(get("slider.variant") == Some("thin"));
    set_color(color("slider.color"), &|c| look.set_slider_color(c), &|b| look.set_slider_color_set(b));
    /* Controls style (theming.md "Controls style"): unset = nuubOS's. */
    let none = Color::from_argb_u8(0, 0, 0, 0);
    let ink = |k: &str| color(k).unwrap_or(none);
    look.set_row_text(ink("list_row.text"));
    look.set_row_focus_text(ink("list_row.focus_text"));
    look.set_row_detail(ink("list_row.detail"));
    look.set_row_value(ink("list_row.value"));
    look.set_row_border(ink("list_row.border"));
    look.set_row_border_w(px("list_row.border_w", 0.0, 6.0).unwrap_or(-1.0));
    look.set_row_size(px("list_row.size", 12.0, 24.0).unwrap_or(17.0));
    look.set_row_weight(px("list_row.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(0));
    look.set_row_font_title(get("list_row.font") == Some("title"));
    look.set_button_text(ink("button.text"));
    look.set_button_focus_text(ink("button.focus_text"));
    look.set_button_border(ink("button.border"));
    look.set_button_border_w(px("button.border_w", 0.0, 6.0).unwrap_or(0.0));
    look.set_button_weight(px("button.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(600));
    look.set_button_font_title(get("button.font") == Some("title"));
    look.set_section_font_title(get("section_title.font") != Some("ui"));
    look.set_chevron_size(px("chevron.size", 12.0, 32.0).unwrap_or(22.0));
    look.set_toggle_off(ink("toggle.off"));
    look.set_toggle_knob(ink("toggle.knob"));
    look.set_toggle_knob_off(ink("toggle.knob_off"));
    look.set_slider_track(ink("slider.track"));
    look.set_slider_knob(ink("slider.knob"));
    look.set_slider_knob_shape(match get("slider.knob_shape") { Some("bar") => 1, Some("round") => 2, Some("square") => 3, Some("none") => 4, _ => 0 });
    look.set_slider_thickness(px("slider.thickness", 2.0, 14.0).unwrap_or(-1.0));
    /* More control options (theming.md "Controls style", round 3). */
    look.set_toggle_variant(match get("toggle.variant") { Some("square") => 1, Some("checkbox") => 2, Some("radio") => 3, _ => 0 });
    look.set_toggle_w(px("toggle.width", 28.0, 80.0).unwrap_or(-1.0));
    look.set_toggle_h(px("toggle.height", 14.0, 40.0).unwrap_or(-1.0));
    look.set_toggle_knob_size(px("toggle.knob_size", 4.0, 36.0).unwrap_or(-1.0));
    look.set_toggle_knob_off_size(px("toggle.knob_off_size", 4.0, 36.0).unwrap_or(-1.0));
    look.set_toggle_border(ink("toggle.border"));
    look.set_toggle_border_w(px("toggle.border_w", 0.0, 4.0).unwrap_or(-1.0));
    look.set_toggle_icon(match get("toggle.icon") { Some("check") => 1, Some("dot") => 2, _ => 0 });
    look.set_toggle_shadow(px("toggle.shadow", 0.0, 8.0).unwrap_or(0.0));
    look.set_slider_knob_size(px("slider.knob_size", 6.0, 32.0).unwrap_or(-1.0));
    look.set_slider_radius(px("slider.radius", 0.0, 12.0).unwrap_or(-1.0));
    look.set_slider_knob_border(ink("slider.knob_border"));
    look.set_slider_knob_border_w(px("slider.knob_border_w", 0.0, 4.0).unwrap_or(0.0));
    look.set_row_separator(ink("list_row.separator"));
    look.set_row_upper(get("list_row.uppercase") == Some("true"));
    look.set_section_deco(match get("section_title.decoration") { Some("line") => 1, Some("underline") => 2, _ => 0 });
    look.set_section_deco_color(ink("section_title.decoration_color"));
    look.set_section_spacing(px("section_title.letter_spacing", 0.0, 4.0).unwrap_or(0.0));
    look.set_button_size(px("button.size", 12.0, 22.0).unwrap_or(-1.0));
    look.set_button_upper(get("button.uppercase") == Some("true"));
    look.set_button_shadow(px("button.shadow", 0.0, 12.0).unwrap_or(0.0));
    look.set_popup_border(ink("popup.border"));
    look.set_popup_border_w(px("popup.border_w", 0.0, 6.0).unwrap_or(0.0));
    /* Settings' category menu and page titles, an app page's header, the
     * on-screen keyboard (theming.md "Controls style"). */
    look.set_menu_fill(ink("settings_menu.fill"));
    look.set_menu_focus_fill(ink("settings_menu.focus_fill"));
    look.set_menu_text(ink("settings_menu.text"));
    look.set_menu_focus_text(ink("settings_menu.focus_text"));
    look.set_menu_radius(px("settings_menu.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    look.set_menu_font_title(get("settings_menu.font") == Some("title"));
    look.set_title_color(ink("page_title.color"));
    look.set_title_size(px("page_title.size", 18.0, 36.0).unwrap_or(26.0));
    look.set_title_weight(px("page_title.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(700));
    look.set_title_font_title(get("page_title.font") != Some("ui"));
    look.set_app_header(match get("app_page.variant") { Some("solid") => 1, Some("none") => 2, _ => 0 });
    look.set_app_color(ink("app_page.color"));
    look.set_kb_fill(ink("keyboard.fill"));
    look.set_kb_key(ink("keyboard.key"));
    look.set_kb_key_focus(ink("keyboard.key_focus"));
    look.set_kb_text(ink("keyboard.text"));
    look.set_kb_radius(px("keyboard.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    /* The bars' words (theming.md "Elements styled"). */
    look.set_bar_text(ink("top_bar.text"));
    look.set_bar_size(px("top_bar.size", 12.0, 28.0).unwrap_or(-1.0));
    look.set_bar_weight(px("top_bar.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(0));
    look.set_bar_font_title(get("top_bar.font") == Some("title"));
    look.set_bar_upper(get("top_bar.uppercase") == Some("true"));
    look.set_hint_text(ink("bottom_bar.text"));
    look.set_hint_size(px("bottom_bar.size", 11.0, 24.0).unwrap_or(-1.0));
    look.set_hint_weight(px("bottom_bar.weight", 300.0, 900.0).map(|w| w as i32).unwrap_or(0));
    look.set_hint_font_title(get("bottom_bar.font") == Some("title"));
    look.set_hint_upper(get("bottom_bar.uppercase") == Some("true"));
    look.set_hint_show(match get("bottom_bar.show") { Some("icon") => 1, Some("label") => 2, _ => 0 });
    look.set_popup_radius(px("popup.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    set_color(color("popup.fill"), &|c| look.set_popup_fill(c), &|b| look.set_popup_fill_set(b));
    /* user_picker: the login screen. */
    look.set_picker_variant(match get("user_picker.variant") { Some("list") => 1, Some("grid") => 2, _ => 0 });
    look.set_picker_avatar(match get("user_picker.avatar") { Some("circle") => 1, Some("square") => 2, _ => 0 });
    look.set_picker_radius(px("user_picker.radius.px", 0.0, 48.0).unwrap_or(-1.0));
    set_color(color("user_picker.fill"), &|c| look.set_picker_fill(c), &|b| look.set_picker_fill_set(b));
    set_color(color("user_picker.focus_fill"), &|c| look.set_picker_focus(c), &|b| look.set_picker_focus_set(b));
    /* system_logo: the glyph, the name only, or the theme's pictures
     * (system_logo.images.<system id>=path, relative to the theme). */
    look.set_system_logo(match get("system_logo.variant") { Some("text") => 1, Some("image") => 2, _ => 0 });
    let logos: Vec<(String, String)> = if get("system_logo.variant") == Some("image") {
        text.lines()
            .filter_map(|l| l.strip_prefix("system_logo.images."))
            .filter_map(|l| l.split_once('='))
            .filter(|(_, p)| !p.contains(".."))
            .map(|(id, p)| (id.to_owned(), format!("{dir}/{}", p.trim())))
            .collect()
    } else {
        vec![]
    };
    let logos_changed = LOGOS.with(|l| {
        let mut l = l.borrow_mut();
        let same = l.len() == logos.len() && l.iter().zip(&logos).all(|((a, _), b)| a == &b.0);
        if !same {
            *l = logos.iter().map(|(id, p)| (id.clone(), slint::Image::load_from_path(std::path::Path::new(p)).ok())).collect();
        }
        !same
    });
    if cover_radius_tag() != before { crate::library::drop_covers(ui); }
    cover_radius_tag() != before || logos_changed
}

thread_local! {
    /* The theme's system logos, decoded once per theme. */
    static LOGOS: std::cell::RefCell<Vec<(String, Option<slint::Image>)>> = const { std::cell::RefCell::new(Vec::new()) };
}

/* A system's logo from the theme (system_logo image). */
pub fn system_logo(id: &str) -> Option<slint::Image> {
    LOGOS.with(|l| l.borrow().iter().find(|(k, _)| k == id).and_then(|(_, i)| i.clone()))
}

thread_local! {
    /* components.conf of an image background, and what is on screen
     * (picture path + how it is drawn), so a re-apply or a resize within
     * the class reloads nothing. */
    static BACKGROUND: std::cell::RefCell<(String, String)> = const { std::cell::RefCell::new((String::new(), String::new())) };
    /* The theme's own background kind, and the system on screen whose
     * picture replaces it (background.systems). */
    static BG_BASE: std::cell::Cell<i32> = const { std::cell::Cell::new(0) };
    static BG_SYSTEM: std::cell::RefCell<String> = const { std::cell::RefCell::new(String::new()) };
}

/* The system on screen changed (library.rs follow_background): its own
 * picture when the theme has one, else the theme's background. */
pub fn background_system(ui: &HomeWindow, sys: &str) {
    if BG_SYSTEM.with(|s| s.borrow().as_str() == sys) {
        return;
    }
    BG_SYSTEM.with(|s| *s.borrow_mut() = sys.to_owned());
    let has = BACKGROUND.with(|b| b.borrow().0.contains("background.system."));
    if has {
        let dir = LAYOUT_DIR.with(|d| d.borrow().clone());
        apply_background(ui, &dir);
    }
}

/* Home's rows of the theme (screens.home.rows: recent, systems,
 * collections, apps in its order); missing = nuubOS's four. */
fn apply_home_rows(ui: &HomeWindow, dir: &str) {
    let text = if dir.is_empty() { String::new() } else { std::fs::read_to_string(format!("{dir}/compiled/screens.conf")).unwrap_or_default() };
    let get = |k: &str| text.lines().find_map(|l| l.strip_prefix(k).and_then(|r| r.strip_prefix('='))).map(str::trim);
    let rows: Vec<i32> = (0..8)
        .map_while(|i| get(&format!("home.rows.{i}")))
        .filter_map(|r| match r { "recent" => Some(0), "systems" => Some(1), "collections" => Some(2), "apps" => Some(3), _ => None })
        .collect();
    crate::library::set_home_rows(ui, if rows.is_empty() { vec![0, 1, 2, 3] } else { rows });
    /* Inner pages: the parameters of game_list and game_details. */
    let look = ui.global::<Look>();
    look.set_list_columns(get("game_list.params.columns").and_then(|v| v.parse::<i32>().ok()).filter(|c| (2..=6).contains(c)).unwrap_or(0));
    look.set_list_info(get("game_list.params.info") != Some("false"));
    look.set_details_cover_right(get("game_details.params.cover") == Some("right"));
    /* bars "theme": the page draws its bar items itself (elements). */
    let bars = |p: &str| get(&format!("{p}.bars")) == Some("theme");
    ui.set_theme_bars_home(bars("home"));
    ui.set_theme_bars_list(bars("game_list"));
    ui.set_theme_bars_details(bars("game_details"));
    ui.set_theme_bars_start(bars("start_game"));
}

/* The renderer has (or no longer has) its OpenGL underlay. */
pub fn underlay_ready(ui: &HomeWindow) {
    BACKGROUND.with(|b| b.borrow_mut().1.clear());
    let dir = LAYOUT_DIR.with(|d| d.borrow().clone());
    apply_background(ui, &dir);
}

/* A picture larger than the window is made smaller once, not at each drawing
 * (4 times slower than a copy): themes compiled before 2026-12-27 have
 * 1920x1080 for a TV, where Home is 1280x720. */
fn fit_background(img: image::RgbImage, w: u32, h: u32) -> image::RgbImage {
    let (iw, ih) = img.dimensions();
    let scale = (w as f32 / iw as f32).max(h as f32 / ih as f32);
    if w == 0 || h == 0 || scale >= 1.0 {
        return img;
    }
    let to = |v: u32, least: u32| ((v as f32 * scale).round() as u32).max(least);
    image::imageops::thumbnail(&img, to(iw, w), to(ih, h))
}

#[cfg(test)]
mod background_tests {
    #[test]
    fn a_background_is_never_larger_than_it_has_to_be() {
        let size = |iw, ih, w, h| super::fit_background(image::RgbImage::new(iw, ih), w, h).dimensions();
        assert_eq!(size(1920, 1080, 1280, 720), (1280, 720));
        assert_eq!(size(720, 720, 720, 720), (720, 720));
        assert_eq!(size(640, 480, 1280, 720), (640, 480));
        assert_eq!(size(1920, 1080, 720, 480), (853, 480));
        assert_eq!(size(1920, 1080, 0, 0), (1920, 1080));
    }
}

/* The background of this window's class: drawn by the OpenGL underlay
 * when there is one (underlay.rs: a FemtoVG fill of the window costs the
 * Mali-G31 ~5 ms a frame), else by Home's own elements (Look). */
fn apply_background(ui: &HomeWindow, dir: &str) {
    use crate::underlay::{self, Background};
    let look = ui.global::<Look>();
    let gl = underlay::available();
    look.set_background_underlay(gl);
    let (class, ..) = class(ui);
    let sys = BG_SYSTEM.with(|s| s.borrow().clone());
    let sys_rel = if sys.is_empty() { None } else {
        BACKGROUND.with(|b| b.borrow().0.lines().find_map(|l| l.strip_prefix(&format!("background.system.{sys}.{class}=")).map(str::to_owned)))
    };
    let kind = if sys_rel.is_some() { 2 } else { BG_BASE.with(|b| b.get()) };
    look.set_background_kind(kind);
    match kind {
        1 => {
            let rgb = |c: Color| [c.red() as f32 / 255.0, c.green() as f32 / 255.0, c.blue() as f32 / 255.0];
            if gl {
                underlay::set(ui, Background::Gradient(rgb(look.get_background_from()), rgb(look.get_background_to()), look.get_background_angle()));
            }
            BACKGROUND.with(|b| b.borrow_mut().1.clear());
        }
        2 => {
            let (conf, shown) = BACKGROUND.with(|b| b.borrow().clone());
            let rel = sys_rel.or_else(|| conf.lines().find_map(|l| l.strip_prefix(&format!("background.file.{class}=")).map(str::to_owned)));
            let path = rel.map(|r| format!("{dir}/{r}")).unwrap_or_default();
            /* The file's time too: a theme updated in place (the store, a
             * Studio save) keeps its path but not its picture. */
            let stamp = std::fs::metadata(&path).and_then(|m| m.modified()).ok()
                .and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map(|d| d.as_secs()).unwrap_or(0);
            let size = ui.window().size();
            let key = format!("{path}|{gl}|{stamp}|{}x{}", size.width, size.height);
            if key == shown {
                return;
            }
            let ok = if path.is_empty() {
                false
            } else if gl {
                match image::open(&path).map(|i| i.to_rgb8()) {
                    Ok(img) => {
                        let (w, h) = img.dimensions();
                        /* Slint's copy too, for the screens that cover Home
                         * (the user picker draws it itself). */
                        let px = slint::SharedPixelBuffer::<slint::Rgb8Pixel>::clone_from_slice(img.as_raw(), w, h);
                        look.set_background_image(slint::Image::from_rgb8(px));
                        underlay::set(ui, Background::Picture(std::rc::Rc::new((w, h, img.into_raw())), path.clone()));
                        true
                    }
                    Err(_) => false,
                }
            } else {
                match image::open(&path).map(|i| fit_background(i.to_rgb8(), size.width, size.height)) {
                    Ok(img) => {
                        let (w, h) = img.dimensions();
                        look.set_background_image(slint::Image::from_rgb8(slint::SharedPixelBuffer::clone_from_slice(img.as_raw(), w, h)));
                        true
                    }
                    Err(_) => false,
                }
            };
            if !ok {
                look.set_background_kind(0);
                underlay::set(ui, Background::None);
            }
            BACKGROUND.with(|b| b.borrow_mut().1 = key);
        }
        _ => {
            underlay::set(ui, Background::None);
            BACKGROUND.with(|b| b.borrow_mut().1.clear());
        }
    }
}

pub fn apply(ui: &HomeWindow, tokens: &[(String, String)]) {
    let dir = tokens.iter().find(|(k, _)| k == "dir").map(|(_, d)| d.clone()).unwrap_or_default();
    LAYOUT_DIR.with(|d| *d.borrow_mut() = dir.clone());
    LAYOUT_COLORS.with(|c| *c.borrow_mut() = tokens.iter().filter(|(_, v)| v.starts_with('#')).cloned().collect());
    /* The covers' shape first: the lists ask for them. */
    let cards = apply_components(ui, &dir, tokens);
    apply_home_layout(ui, &dir);
    apply_home_rows(ui, &dir);
    if cards { crate::library::relocalize(ui); }
    let t = ui.global::<Theme>();
    let shape = ui.global::<Shape>();
    for (k, v) in tokens {
        let default = DEFAULTS.iter().find(|d| d.0 == k).map(|d| d.1).unwrap_or("");
        if let Some(name) = k.strip_prefix("shape.") {
            let px = v.parse::<f32>().ok().filter(|x| (0.0..=64.0).contains(x)).unwrap_or_else(|| default.parse().unwrap_or(0.0));
            match name {
                "radius-xs" => shape.set_extra_small(px),
                "radius-s" => shape.set_small(px),
                "radius-m" => shape.set_medium(px),
                "radius-l" => shape.set_large(px),
                "radius-xl" => shape.set_extra_large(px),
                _ => {}
            }
            continue;
        }
        match k.as_str() {
            "font.ui" => {
                let family = font_family(v).unwrap_or_else(|| "Cantarell".to_owned());
                ui.global::<Look>().set_font_ui(family.as_str().into());
                ui.set_theme_font_family(family.into());
                continue;
            }
            /* fonts.title: section titles, and rows / buttons that ask
             * for it ("" = the UI's font). */
            "font.title" => {
                ui.global::<Look>().set_font_title(font_family(v).unwrap_or_default().into());
                continue;
            }
            "motion.speed" => {
                let speed = v.parse::<f32>().ok().filter(|x| (0.5..=2.0).contains(x)).unwrap_or(1.0);
                ui.global::<Motion>().set_factor(1.0 / speed);
                continue;
            }
            "font.scale" => {
                let scale = v.parse::<f32>().ok().filter(|x| (0.8..=1.3).contains(x)).unwrap_or(1.0);
                FONT_SCALE.store(scale.to_bits(), Ordering::Relaxed);
                crate::apply_text_size(ui, ui.get_text_size());
                continue;
            }
            _ => {}
        }
        let Some(c) = parse_color(v).or_else(|| parse_color(default)) else { continue };
        match k.as_str() {
            "accent" => t.set_accent(c),
            "accent-light" => t.set_accent_light(c),
            "accent-muted" => t.set_accent_muted(c),
            "accent-text" => t.set_accent_text(c),
            "focus-fill" => t.set_focus_fill(c),
            "text" => t.set_text(c),
            "text-secondary" => t.set_text_secondary(c),
            "text-dim" => t.set_text_dim(c),
            "text-faint" => t.set_text_faint(c),
            "text-disabled" => t.set_text_disabled(c),
            "background" => t.set_background(c),
            "surface" => t.set_surface(c),
            "border" => t.set_border(c),
            "border-soft" => t.set_border_soft(c),
            "warning" => t.set_warning(c),
            "success" => t.set_success(c),
            "danger" => t.set_danger(c),
            "notice" => t.set_notice(c),
            "dimmed" => t.set_dimmed(c),
            "avatar-fill" => t.set_avatar_fill(c),
            _ => {}
        }
    }
}

fn tool(args: &[&str]) -> String {
    Command::new(THEMECTL)
        .args(args)
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
        .unwrap_or_default()
}

/* With nobody signed in (user picker at boot), the Mood of the last user
 * (else the default user), so the picker matches the boot splash. */
fn last_user() -> String {
    use std::io::{Read, Write};
    let Ok(mut s) = std::os::unix::net::UnixStream::connect("/run/nuubos/usersd.sock") else {
        return String::new();
    };
    let _ = s.set_read_timeout(Some(std::time::Duration::from_secs(2)));
    let _ = s.write_all(b"STATUS\n");
    let _ = s.shutdown(std::net::Shutdown::Write);
    let mut out = String::new();
    let _ = s.read_to_string(&mut out);
    let get = |k: &str| out.lines().find_map(|l| l.strip_prefix(k)).unwrap_or("").to_owned();
    let last = get("last_user=");
    if last.is_empty() { get("default_user=") } else { last }
}

fn safe_mode() -> bool {
    std::env::var("NUUBOS_SAFE_MODE").as_deref() == Ok("1")
}

/* The active user's selected theme (startup, user switch, closed preview). */
pub fn apply_active(ui: &HomeWindow) {
    let user = ui.get_active_user_id().to_string();
    let weak = ui.as_weak();
    /* At start the kept one at once; whether it is still that is asked when
     * Home is on screen. */
    static STARTED: AtomicBool = AtomicBool::new(false);
    let kept = if STARTED.swap(true, Ordering::SeqCst) || safe_mode() { None } else { crate::warm::load_theme(&user) };
    let kept = kept.filter(|(file, name)| {
        crate::warm::reach(file);
        if !std::path::Path::new(file).is_file() { return false; }
        apply(ui, &load(file));
        ui.set_theme_name(name.as_str().into());
        true
    });
    thread::spawn(move || {
        if kept.is_some() { crate::warm::after_home(); }
        let who = if user.is_empty() { last_user() } else { user.clone() };
        let out = if who.is_empty() || safe_mode() { String::new() } else { tool(&["selected", &who]) };
        let get = |k: &str| out.lines().find_map(|l| l.strip_prefix(k)).unwrap_or("").to_owned();
        let file = get("tokens=");
        let name = get("name=");
        let name = if name.is_empty() { "nuubOS".to_owned() } else { name };
        if !file.is_empty() && !safe_mode() { crate::warm::save_theme(&user, &file, &name); }
        /* The lifecycle splash (kernel, labwc, nuubUI) wears this Mood
         * from the next restart or power off on. */
        if !safe_mode() && !user.is_empty() {
            let _ = tool(&["splash-palette"]);
        }
        /* Its sounds and Home music (audiod reads the links); in safe mode
         * or with no user at all, nuubOS's own. */
        let _ = tool(&["assets", if safe_mode() || who.is_empty() { "none" } else { &who }]);
        if kept.is_some_and(|k| k == (file.clone(), name.clone())) { return; }
        let tokens = load(&file);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                apply(&ui, &tokens);
                ui.set_theme_name(name.into());
            }
        });
    });
}

const THEMESTORE: &str = "/usr/bin/nuubos-themestore";
/* A theme of the catalogue is downloading (one at a time). */
static STORE_BUSY: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

/* Confirmed: the theme folder's id becomes the user's selection. */
pub fn select(ui: &HomeWindow, path: String, mood: String) {
    let user = ui.get_active_user_id().to_string();
    let id = path.rsplit('/').next().unwrap_or("").to_owned();
    let weak = ui.as_weak();
    thread::spawn(move || {
        let _ = tool(&["select", &user, &id, &mood]);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                apply_active(&ui);
            }
        });
    });
}

/* ------------------------------------------------------------ gallery */

/* One colour variant of a card: a mood of the theme or, on nuubOS's card,
 * one of the built-in colour themes (their own ids since 1.0). */
#[derive(Clone)]
struct Variant {
    path: String,
    /* "" = the theme's first mood. */
    mood: String,
    name: String,
    accent: Color,
    background: Color,
}

thread_local! {
    /* The colour variants of the gallery's cards, card by card, and the one
     * shown on each (none for the catalogue's). */
    static VARIANTS: std::cell::RefCell<Vec<(Vec<Variant>, usize)>> = const { std::cell::RefCell::new(Vec::new()) };
}

/* The tokens of one mood of a compiled theme ("" = its first). */
fn mood_tokens(path: &str, mood: &str) -> String {
    let own = format!("{path}/compiled/tokens-{mood}.conf");
    if !mood.is_empty() && std::path::Path::new(&own).is_file() { own } else { tokens_file(path) }
}

/* A theme's moods in its own order. */
fn variants_of(path: &str, manifest: &str) -> Vec<Variant> {
    let moods = kv(manifest, "moods").unwrap_or_default();
    moods
        .split(',')
        .filter(|m| !m.is_empty())
        .map(|m| {
            let tokens = std::fs::read_to_string(mood_tokens(path, m)).unwrap_or_default();
            let col = |k: &str, d: u8| kv(&tokens, k).and_then(|v| parse_color(v.trim())).unwrap_or(Color::from_rgb_u8(d, d, d));
            let name = kv(manifest, &format!("mood.{m}.name")).unwrap_or_else(|| m.to_owned());
            Variant {
                path: path.to_owned(),
                mood: m.to_owned(),
                name: name.strip_prefix("nuubOS ").unwrap_or(&name).to_owned(),
                accent: col("accent", 0x90),
                background: col("background", 0x10),
            }
        })
        .collect()
}

/* What a gallery card needs, read off the UI thread (pictures decoded and
 * scaled to the card's size there too). */
struct CardSource {
    value: String,
    name: String,
    author: String,
    description: String,
    current: bool,
    store: bool,
    preview: Option<(u32, u32, Vec<u8>)>,
    picture: Option<(u32, u32, Vec<u8>)>,
    dim: f32,
    colors: [Color; 5],
    radius: f32,
}

fn kv(text: &str, key: &str) -> Option<String> {
    text.lines().find_map(|l| l.strip_prefix(key).and_then(|v| v.strip_prefix('=')).map(str::to_owned))
}

/* A picture scaled to at most `max` pixels wide, RGBA. */
fn card_picture(path: &str, max: u32) -> Option<(u32, u32, Vec<u8>)> {
    let img = image::open(path).ok()?;
    let img = if img.width() > max { img.resize(max, max * 4, image::imageops::FilterType::Triangle) } else { img };
    let rgba = img.into_rgba8();
    let (w, h) = rgba.dimensions();
    Some((w, h, rgba.into_raw()))
}

fn card_image(p: &Option<(u32, u32, Vec<u8>)>) -> (slint::Image, bool) {
    match p {
        Some((w, h, px)) => {
            let buf = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(px, *w, *h);
            (slint::Image::from_rgba8(buf), true)
        }
        None => (slint::Image::default(), false),
    }
}

fn card_source(path: &str, mood: &str, class: &str, current: bool) -> Option<CardSource> {
    let manifest = std::fs::read_to_string(format!("{path}/compiled/manifest.conf")).ok()?;
    let tokens = load(&mood_tokens(path, mood));
    let first = kv(&manifest, "moods").is_none_or(|m| mood.is_empty() || m.split(',').next() == Some(mood));
    let tok = |k: &str| {
        tokens.iter().find(|(n, _)| n == k).map(|(_, v)| v.clone())
            .or_else(|| DEFAULTS.iter().find(|(n, _)| *n == k).map(|(_, v)| (*v).to_owned()))
            .unwrap_or_default()
    };
    let col = |k: &str| parse_color(&tok(k)).unwrap_or(Color::from_rgb_u8(0x24, 0x27, 0x2d));
    let components = std::fs::read_to_string(format!("{path}/compiled/components.conf")).unwrap_or_default();
    let picture = kv(&components, &format!("background.file.{class}"))
        .or_else(|| kv(&components, "background.file.4x3"))
        .and_then(|rel| card_picture(&format!("{path}/{rel}"), 480));
    /* A picture of Home wearing the theme: the built-ins carry one per
     * screen shape (tools/theme-art/previews.sh), else the theme's own
     * preview; without either the card draws a miniature from its colours. */
    let preview = if first { format!("{path}/previews/{class}.jpg") } else { format!("{path}/previews/{class}-{mood}.jpg") };
    let preview = card_picture(&preview, 720)
        .or_else(|| {
            kv(&manifest, "preview")
                .filter(|_| first)
                .filter(|p| !p.is_empty())
                .and_then(|rel| card_picture(&format!("{path}/{rel}"), 480))
        });
    Some(CardSource {
        value: path.to_owned(),
        name: kv(&manifest, "name").unwrap_or_default(),
        author: kv(&manifest, "author").unwrap_or_default(),
        description: kv(&manifest, "description").unwrap_or_default(),
        current,
        store: false,
        preview,
        picture,
        dim: kv(&components, "background.dim").and_then(|v| v.parse().ok()).unwrap_or(0.0),
        colors: [col("background"), col("surface"), col("accent"), col("text"), col("text-dim")],
        radius: tok("shape.radius-m").parse().unwrap_or(12.0),
    })
}

fn card_data(ui: &HomeWindow, c: &CardSource, variants: &[Variant], shown: usize) -> ThemeCardData {
    let several = variants.len() > 1;
    let swatches: Vec<crate::ThemeSwatch> = variants
        .iter()
        .filter(|_| several)
        .enumerate()
        .map(|(i, v)| crate::ThemeSwatch { accent: v.accent, bg: v.background, shown: i == shown })
        .collect();
    let (preview, has_preview) = card_image(&c.preview);
    let (picture, has_picture) = card_image(&c.picture);
    let badge = if c.current {
        tr(ui, 1602, "In Use")
    } else if c.store {
        tr(ui, 653, "Download")
    } else {
        String::new()
    };
    ThemeCardData {
        value: c.value.clone().into(),
        name: c.name.clone().into(),
        author: c.author.clone().into(),
        description: c.description.clone().into(),
        badge: badge.into(),
        variant: variants.get(shown).filter(|_| several).map(|v| v.name.clone()).unwrap_or_default().into(),
        swatches: slint::ModelRc::new(VecModel::from(swatches)),
        current: c.current,
        store: c.store,
        preview,
        has_preview,
        picture,
        has_picture,
        dim: c.dim,
        bg: c.colors[0],
        surface: c.colors[1],
        accent: c.colors[2],
        text: c.colors[3],
        text_dim: c.colors[4],
        radius: c.radius,
    }
}

/* General → Theme: the gallery, opened on the user's theme; the
 * catalogue's themes not installed join at the end when it arrives. One
 * card per theme: up/down go through its colour variants (Discord
 * crathiin 2026-12), and nuubOS's card has the built-in
 * colour themes as its own. */
pub fn open_gallery(ui: &HomeWindow) {
    let user = ui.get_active_user_id().to_string();
    let (class, ..) = class(ui);
    ui.set_theme_gallery_status("".into());
    let weak = ui.as_weak();
    thread::spawn(move || {
        let list = tool(&["list"]);
        let current = CurrentTheme::of(&user);
        let mut ids = Vec::new();
        let mut groups: Vec<Vec<Variant>> = Vec::new();
        let mut colours: Vec<Variant> = Vec::new();
        let mut base = None;
        for v in list.lines().filter_map(|l| l.strip_prefix("theme=")) {
            let f: Vec<&str> = v.split('\t').collect();
            if f.len() < 6 {
                continue;
            }
            ids.push(f[0].to_owned());
            let manifest = std::fs::read_to_string(format!("{}/compiled/manifest.conf", f[5])).unwrap_or_default();
            let variants = variants_of(f[5], &manifest);
            if variants.is_empty() {
                continue;
            }
            /* Built in and colours only: a variant of nuubOS's look. */
            if f[4] == "1" && kv(&manifest, "format").as_deref() == Some("1") {
                colours.extend(variants);
                continue;
            }
            if f[0] == "nuubos" {
                base = Some(groups.len());
            }
            groups.push(variants);
        }
        match base {
            Some(i) => groups[i].extend(colours),
            None => groups.extend(colours.into_iter().map(|v| vec![v])),
        }
        let groups: Vec<(Vec<Variant>, usize)> = groups
            .into_iter()
            .map(|g| {
                let shown = g.iter().position(|v| current.is(v)).unwrap_or(0);
                (g, shown)
            })
            .collect();
        let (groups, cards): (Vec<_>, Vec<_>) = groups
            .into_iter()
            .filter_map(|(g, shown)| {
                let c = card_source(&g[shown].path, &g[shown].mood, class, current.is(&g[shown]))?;
                Some(((g, shown), c))
            })
            .unzip();
        let shown = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = shown.upgrade() else { return };
            let index = cards.iter().position(|c| c.current).unwrap_or(0);
            let rows: Vec<ThemeCardData> = cards.iter().zip(&groups).map(|(c, (g, shown))| card_data(&ui, c, g, *shown)).collect();
            VARIANTS.with(|v| *v.borrow_mut() = groups);
            ui.set_theme_gallery(slint::ModelRc::new(VecModel::from(rows)));
            ui.set_theme_gallery_index(index as i32);
            ui.set_theme_gallery_open(true);
        });
        gallery_store_entries(weak, ids);
    });
}

/* The theme and mood the user wears. */
struct CurrentTheme {
    path: String,
    mood: String,
}

impl CurrentTheme {
    fn of(user: &str) -> Self {
        let out = tool(&["selected", user]);
        CurrentTheme { path: kv(&out, "path").unwrap_or_default(), mood: kv(&out, "mood").unwrap_or_default() }
    }

    /* No mood chosen is the theme's first. */
    fn is(&self, v: &Variant) -> bool {
        let first = || {
            let m = std::fs::read_to_string(format!("{}/compiled/manifest.conf", v.path)).unwrap_or_default();
            kv(&m, "moods").and_then(|m| m.split(',').next().map(str::to_owned)).unwrap_or_default()
        };
        v.path == self.path && (v.mood == self.mood || (self.mood.is_empty() && v.mood == first()))
    }
}

/* Up/down: the next or previous colour variant of the card in the middle.
 * Its name and dot change at once, its picture when it is decoded. */
fn gallery_variant(ui: &HomeWindow, index: usize, step: isize) {
    let Some((variants, shown)) = VARIANTS.with(|v| {
        let mut v = v.borrow_mut();
        let (g, shown) = v.get_mut(index)?;
        let next = shown.checked_add_signed(step).filter(|n| *n < g.len())?;
        *shown = next;
        Some((g.clone(), next))
    }) else { return };
    let model = ui.get_theme_gallery();
    if let Some(mut card) = model.row_data(index) {
        card.variant = variants[shown].name.clone().into();
        for i in 0..card.swatches.row_count() {
            if let Some(mut s) = card.swatches.row_data(i) {
                s.shown = i == shown;
                card.swatches.set_row_data(i, s);
            }
        }
        model.set_row_data(index, card);
    }
    let (class, ..) = class(ui);
    let user = ui.get_active_user_id().to_string();
    let weak = ui.as_weak();
    thread::spawn(move || {
        let v = &variants[shown];
        let Some(card) = card_source(&v.path, &v.mood, class, CurrentTheme::of(&user).is(v)) else { return };
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            /* Another press came meanwhile: its own card follows. */
            if VARIANTS.with(|v| v.borrow().get(index).map(|(_, s)| *s)) == Some(shown) && ui.get_theme_gallery_open() {
                ui.get_theme_gallery().set_row_data(index, card_data(&ui, &card, &variants, shown));
            }
        });
    });
}

fn gallery_store_entries(weak: slint::Weak<HomeWindow>, ids: Vec<String>) {
    let out = Command::new(THEMESTORE)
        .arg("list")
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
        .unwrap_or_default();
    let cards: Vec<CardSource> = out
        .lines()
        .filter_map(|l| l.strip_prefix("theme="))
        .filter_map(|v| {
            let f: Vec<&str> = v.split('\t').collect();
            (f.len() >= 8 && !ids.iter().any(|i| i == f[0])).then(|| CardSource {
                value: format!("store:{}", f[0]),
                name: f[2].to_owned(),
                author: f[3].to_owned(),
                description: String::new(),
                current: false,
                store: true,
                preview: None,
                picture: None,
                dim: 0.0,
                colors: [
                    Color::from_rgb_u8(0x1b, 0x1e, 0x24), Color::from_rgb_u8(0x2c, 0x30, 0x38),
                    Color::from_rgb_u8(0x8a, 0x92, 0xa0), Color::from_rgb_u8(0xd8, 0xdc, 0xe2),
                    Color::from_rgb_u8(0x8e, 0x94, 0x9d),
                ],
                radius: 12.0,
            })
        })
        .collect();
    if cards.is_empty() {
        return;
    }
    let _ = slint::invoke_from_event_loop(move || {
        let Some(ui) = weak.upgrade() else { return };
        if !ui.get_theme_gallery_open() {
            return;
        }
        let model = ui.get_theme_gallery();
        let mut rows: Vec<ThemeCardData> = (0..model.row_count()).filter_map(|i| model.row_data(i)).collect();
        rows.extend(cards.iter().map(|c| card_data(&ui, c, &[], 0)));
        ui.set_theme_gallery(slint::ModelRc::new(VecModel::from(rows)));
    });
}

/* Closed: its pictures go (about 1 MB each). */
fn close_gallery(ui: &HomeWindow) {
    ui.set_theme_gallery_open(false);
    ui.set_theme_gallery(slint::ModelRc::default());
    VARIANTS.with(|v| v.borrow_mut().clear());
}

/* Input while the gallery is open. */
pub fn gallery_action(ui: &HomeWindow, action: &str) {
    let count = ui.get_theme_gallery().row_count() as i32;
    let index = ui.get_theme_gallery_index();
    match action {
        "menu_back" if !STORE_BUSY.load(Ordering::SeqCst) => close_gallery(ui),
        "menu_up" => gallery_variant(ui, index.max(0) as usize, -1),
        "menu_down" => gallery_variant(ui, index.max(0) as usize, 1),
        "menu_left" | "page_prev" if index > 0 => {
            ui.set_theme_gallery_index(index - 1);
            ui.set_theme_gallery_status("".into());
        }
        "menu_right" | "page_next" if index + 1 < count => {
            ui.set_theme_gallery_index(index + 1);
            ui.set_theme_gallery_status("".into());
        }
        "menu_confirm" => {
            let Some(card) = ui.get_theme_gallery().row_data(index.max(0) as usize) else { return };
            if card.current {
                close_gallery(ui);
            } else if card.store {
                gallery_get(ui, card.value.to_string());
            } else {
                let mood = VARIANTS.with(|v| v.borrow().get(index.max(0) as usize).map(|(g, s)| g[*s].mood.clone()));
                close_gallery(ui);
                select(ui, card.value.to_string(), mood.unwrap_or_default());
            }
        }
        _ => {}
    }
}

/* A catalogue theme: download, install, wear it; the gallery says so. */
fn gallery_get(ui: &HomeWindow, value: String) {
    let Some(id) = value.strip_prefix("store:").map(str::to_owned) else { return };
    if STORE_BUSY.swap(true, Ordering::SeqCst) {
        return;
    }
    ui.set_theme_gallery_status(tr(ui, 1600, "Downloading…").into());
    let user = ui.get_active_user_id().to_string();
    let weak = ui.as_weak();
    thread::spawn(move || {
        let out = Command::new(THEMESTORE)
            .args(["get", &id])
            .output()
            .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
            .unwrap_or_default();
        let ok = out.lines().any(|l| l == "ok=1");
        if ok {
            let _ = tool(&["select", &user, &id]);
        }
        STORE_BUSY.store(false, Ordering::SeqCst);
        let _ = slint::invoke_from_event_loop(move || {
            let Some(ui) = weak.upgrade() else { return };
            if ok {
                close_gallery(&ui);
                apply_active(&ui);
            } else {
                ui.set_theme_gallery_status(tr(&ui, 1601, "Not available right now").into());
            }
        });
    });
}
