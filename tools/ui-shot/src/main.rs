slint::include_modules!();

#[path = "/workspace/package/nuubos/nuubui-home/src/src/qr.rs"]
mod qr;

/* The console's own theme code (THEME_PREVIEWS): Home wearing each
 * compiled theme exactly as nuubui-home applies it, for the gallery's
 * pictures. The few nuubui-home calls it makes are stubbed below. */
#[path = "/workspace/package/nuubos/nuubui-home/src/src/themes.rs"]
#[allow(dead_code)]
mod themes;
#[path = "/workspace/package/nuubos/nuubui-home/src/src/themelists.rs"]
#[allow(dead_code)]
mod themelists;
mod library {
    use crate::{HomeCard, HomeWindow};
    use slint::{Model, ModelRc, VecModel};
    pub(crate) const KIND_COLLECTION: i32 = 2;
    pub(crate) const KIND_SYSTEM: i32 = 3;
    pub fn relocalize(_ui: &HomeWindow) {}
    pub(crate) fn drop_covers(_ui: &HomeWindow) {}
    pub(crate) fn refresh_theme_rows(_ui: &HomeWindow) {}
    pub fn follow_background(_ui: &HomeWindow) {}
    /* Any scope: the scene's recent games (no libraryd here). */
    pub(crate) fn fetch_scope_cards(ui: &HomeWindow, scope: String, done: fn(&HomeWindow, String, Vec<HomeCard>)) {
        let cards: Vec<HomeCard> = ui.get_home_recent().iter().collect();
        done(ui, scope, cards);
    }
    pub(crate) fn with_cover(_ui: &HomeWindow, card: HomeCard) -> HomeCard {
        card
    }
    /* library.rs set_home_rows without rebuilding Home's models. */
    pub fn set_home_rows(ui: &HomeWindow, mut rows: Vec<i32>) {
        rows.retain(|r| (0..=3).contains(r));
        rows.dedup();
        if !rows.contains(&1) {
            rows = vec![0, 1, 2, 3];
        }
        let mut at = rows.clone();
        at.extend((0..=3).filter(|r| !rows.contains(r)));
        let pos: Vec<i32> = (0..=3).map(|r| at.iter().position(|x| *x == r).unwrap_or(0) as i32).collect();
        let on: Vec<bool> = (0..=3).map(|r| rows.contains(&r)).collect();
        ui.set_home_row_at(ModelRc::new(VecModel::from(at)));
        ui.set_home_row_pos(ModelRc::new(VecModel::from(pos)));
        ui.set_home_row_on(ModelRc::new(VecModel::from(on)));
        ui.set_home_row(rows[0]);
    }
}
#[allow(dead_code)]
mod underlay {
    #[derive(Clone, Default)]
    pub enum Background {
        #[default]
        None,
        Gradient([f32; 3], [f32; 3], f32),
        Picture(std::rc::Rc<(u32, u32, Vec<u8>)>, String),
    }
    /* The software renderer: Home draws the background itself. */
    pub fn available() -> bool {
        false
    }
    pub fn set(_ui: &crate::HomeWindow, _bg: Background) {}
}
/* No kept start here. */
mod warm {
    pub fn load_theme(_user: &str) -> Option<(String, String)> { None }
    pub fn save_theme(_user: &str, _tokens: &str, _name: &str) {}
    pub fn reach(_path: &str) {}
    pub fn after_home() {}
}
fn tr(ui: &HomeWindow, index: usize, fallback: &str) -> String {
    let t = s(ui, index);
    if t.is_empty() { fallback.to_owned() } else { t }
}
fn open_settings_choice(_ui: &HomeWindow, _context: &str, _title: &str, _options: Vec<(String, String)>, _current: &str) {}
pub(crate) fn apply_text_size(ui: &HomeWindow, size: i32) {
    ui.set_text_size(size);
    ui.global::<Theme>().set_text_scale(themes::font_scale());
}

use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType, PremultipliedRgbaColor};
use slint::platform::{Platform, WindowAdapter};
use slint::{Model, ModelRc, SharedString, VecModel};
use std::rc::Rc;

/* Mock clock (tests/qa UI-H): Slint's time moves only when shot() advances
 * it, so every snapshot is identical from run to run (finite animations end,
 * endless ones land on the same frame) and no real time is spent waiting. */
static MOCK_MS: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
fn advance_clock(ms: u64) {
    MOCK_MS.fetch_add(ms, std::sync::atomic::Ordering::SeqCst);
}

struct P(Rc<MinimalSoftwareWindow>);
impl Platform for P {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, slint::PlatformError> {
        Ok(self.0.clone())
    }
    fn duration_since_start(&self) -> core::time::Duration {
        core::time::Duration::from_millis(MOCK_MS.load(std::sync::atomic::Ordering::SeqCst))
    }
}

fn scopes(labels: &[String]) -> ModelRc<SharedString> {
    let v: Vec<SharedString> = labels.iter().map(|l| l.into()).collect();
    ModelRc::from(Rc::new(VecModel::from(v)))
}

fn gen(rows: &[(&str, &str, &str, bool, i32)]) -> ModelRc<GenRow> {
    /* (title, value, detail, navigates, toggle: -1 none, 0 off, 1 on) */
    let v: Vec<GenRow> = rows
        .iter()
        .map(|(t, v, d, n, tg)| GenRow {
            title: (*t).into(),
            value: (*v).into(),
            detail: (*d).into(),
            navigates: *n,
            toggle: *tg >= 0,
            toggle_on: *tg == 1,
            enabled: true,
            armed: false,
            progress_shown: false,
            progress: 0.0,
        })
        .collect();
    ModelRc::from(Rc::new(VecModel::from(v)))
}

/* Game Details page: (icon, label, primary, on, armed). */
fn actions(items: &[(i32, String, bool, bool, bool)]) -> ModelRc<DetailAction> {
    let v: Vec<DetailAction> = items
        .iter()
        .map(|(icon, label, primary, on, armed)| DetailAction {
            icon: *icon, label: label.into(), primary: *primary, on: *on, enabled: true, armed: *armed, busy: false,
        })
        .collect();
    ModelRc::from(Rc::new(VecModel::from(v)))
}

fn chips(items: &[(i32, &str, bool)]) -> ModelRc<DetailChip> {
    let v: Vec<DetailChip> = items.iter().map(|(i, t, w)| DetailChip { icon: *i, text: (*t).into(), warn: *w }).collect();
    ModelRc::from(Rc::new(VecModel::from(v)))
}

/* Synthetic art (no third-party images): a box-art-like vertical gradient
 * with a band, and a soft two-colour backdrop. */
fn art(w: u32, h: u32, top: (u8, u8, u8), bottom: (u8, u8, u8), band: bool) -> slint::Image {
    let mut b = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(w, h);
    for (i, p) in b.make_mut_slice().iter_mut().enumerate() {
        let (x, y) = (i as u32 % w, i as u32 / w);
        let t = y as f32 / h as f32;
        let mix = |a: u8, c: u8| (a as f32 * (1.0 - t) + c as f32 * t) as u8;
        let on_band = band && y > h * 6 / 100 && y < h * 22 / 100 && x > w / 10 && x < w * 9 / 10;
        *p = if on_band {
            slint::Rgba8Pixel { r: 250, g: 210, b: 60, a: 255 }
        } else {
            slint::Rgba8Pixel { r: mix(top.0, bottom.0), g: mix(top.1, bottom.1), b: mix(top.2, bottom.2), a: 255 }
        };
    }
    slint::Image::from_rgba8(b)
}

fn s(ui: &HomeWindow, i: usize) -> String {
    ui.get_i18n_strings().row_data(i).unwrap_or_default().to_string()
}

/* The strings by their number, as nuubui-home loads them (main.rs
 * load_i18n_catalog): a number the file skips is empty, not the next line's
 * string (en.lang has no 1498-1501, and every string after them was shown
 * four places off). */
fn strings() -> ModelRc<SharedString> {
    let lang = std::env::var("LANG_FILE").unwrap_or("/i18n/en.lang".into());
    let mut v: Vec<SharedString> = Vec::new();
    for l in std::fs::read_to_string(lang).unwrap().lines() {
        if l.trim().is_empty() || l.starts_with('#') { continue; }
        let Some((k, s)) = l.split_once('=') else { continue };
        let Ok(i) = k.trim().parse::<usize>() else { continue };
        if v.len() <= i { v.resize(i + 1, SharedString::default()); }
        v[i] = s.into();
    }
    ModelRc::from(Rc::new(VecModel::from(v)))
}

/* Output scale of each target screen (nuubos-wl-output-apply): the CubeXX
 * 720x720 and RG34XX 720x480 panels are denser than the RG40XX-V; 1.125
 * gives the UI the 640 px width it is laid out for (640x640 / 640x427
 * logical) with larger text. */
fn output_scale(w: u32, h: u32) -> f32 {
    if w == 720 && (h == 720 || h == 480) { 1.125 }
    /* Mini Flip: 644x480 logical */
    else if (w, h) == (752, 560) { 140.0 / 120.0 }
    else { 1.0 }
}

/* SIZES="752x560 ...": other screens than the usual five */
fn sizes() -> Vec<(u32, u32)> {
    let v: Vec<(u32, u32)> = std::env::var("SIZES").unwrap_or_default().split_whitespace()
        .filter_map(|s| s.split_once('x').and_then(|(w, h)| Some((w.parse().ok()?, h.parse().ok()?)))).collect();
    if v.is_empty() { vec![(640, 480), (720, 720), (720, 480), (1280, 720), (1920, 1080)] } else { v }
}

fn shot(win: &Rc<MinimalSoftwareWindow>, w: u32, h: u32, name: &str) {
    win.dispatch_event(slint::platform::WindowEvent::ScaleFactorChanged { scale_factor: output_scale(w, h) });
    win.set_size(slint::PhysicalSize::new(w, h));
    // Every snapshot starts on a boundary of the mock clock that every
    // endless animation's period divides (60 s, and 1.3 s for the launch
    // progress bar: 780 s), so they show the same frame whatever scenes come
    // before it (a new scene used to shift `launch`); then 180 ms Home
    // scroll animations settle (mock time: no real wait).
    const BOUNDARY_MS: u64 = 780_000;
    let now = MOCK_MS.load(std::sync::atomic::Ordering::SeqCst);
    MOCK_MS.store((now / BOUNDARY_MS + 1) * BOUNDARY_MS, std::sync::atomic::Ordering::SeqCst);
    slint::platform::update_timers_and_animations();
    for _ in 0..4 {
        advance_clock(250);
        slint::platform::update_timers_and_animations();
    }
    win.request_redraw();
    let mut buf = vec![PremultipliedRgbaColor::default(); (w * h) as usize];
    win.draw_if_needed(|r| {
        r.render(&mut buf, w as usize);
    });
    let f = std::fs::File::create(format!("/out/{name}_{w}x{h}.png")).unwrap();
    let mut e = png::Encoder::new(std::io::BufWriter::new(f), w, h);
    e.set_color(png::ColorType::Rgb);
    e.set_depth(png::BitDepth::Eight);
    let mut wr = e.write_header().unwrap();
    let raw: Vec<u8> = buf.iter().flat_map(|p| [p.red, p.green, p.blue]).collect();
    wr.write_image_data(&raw).unwrap();
}

fn quick_menu(win: &Rc<MinimalSoftwareWindow>) {
    let qm = QuickMenuWindow::new().unwrap();
    if let Some(k) = forced_text_scale() {
        qm.global::<Theme>().set_text_scale(k);
    }
    qm.show().unwrap();
    qm.set_i18n_strings(strings());
    qm.set_lifecycle_active(false);
    qm.set_battery_percent(78);
    qm.set_battery_label("78%".into());
    qm.set_clock_label("14:32".into());
    /* Battery Saver active: the glyph takes the warning colour. */
    qm.set_battery_saver(true);
    qm.set_audio_output_label("Speaker • 64%".into());
    qm.set_audio_volume_fraction(0.64);
    qm.set_brightness_visible(true);
    qm.set_brightness_label("60%".into());
    qm.set_brightness_fraction(0.6);
    qm.set_switch_user_visible(true);
    qm.set_confirm_face_position(2);
    qm.set_back_face_position(1);
    let sizes = sizes();
    /* SYSTEM Wi-Fi on, Bluetooth off (rows 53/54). */
    qm.set_wifi_row_visible(true);
    qm.set_wifi_on(true);
    qm.set_bluetooth_row_visible(true);
    qm.set_bluetooth_on(false);
    for (name, sel, music, dropdown) in [("qm_audio", 3, false, false), ("qm_music", 7, true, false), ("qm_poweroff", 2, true, false), ("qm_dropdown", 3, false, true), ("qm_bluetooth", 54, false, false)] {
        qm.set_selected_index(sel);
        qm.set_home_music_playing(music);
        qm.set_audio_output_dropdown_open(dropdown);
        let o: Vec<SharedString> = ["Automatic", "Bluetooth Audio", "Speaker", "HDMI"].iter().map(|s| (*s).into()).collect();
        qm.set_audio_output_options(ModelRc::from(Rc::new(VecModel::from(o))));
        qm.set_audio_output_dropdown_index(2);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }

    /* Power OSD (power key, every context): Sleep, then Restart and Power
     * Off armed. */
    qm.set_power_osd_open(true);
    qm.set_menu_panel_visible(false);
    for (name, index, confirm) in [("power_menu", 0, false), ("power_armed", 2, true)] {
        qm.set_power_osd_index(index);
        qm.set_power_osd_confirm(confirm);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_power_osd_open(false);
    qm.set_menu_panel_visible(true);

    /* Over a running game: GAME section first (Resume selected), the
     * State Slot row (dropdown), the Performance Overlay switch and Quit
     * waiting for its second press. */
    qm.set_audio_output_dropdown_open(false);
    qm.set_home_music_playing(false);
    qm.set_switch_user_visible(false);
    qm.set_game_section_visible(true);
    qm.set_game_slot_label("Slot 3".into());
    qm.set_game_overlay_on(true);
    for (name, sel, confirm) in [("qm_game", 8, -1), ("qm_game_slot", 11, -1), ("qm_game_overlay", 28, -1), ("qm_game_quit", 14, 14)] {
        qm.set_selected_index(sel);
        qm.set_game_confirm_index(confirm);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    /* The RetroArch row, shown with the user's Settings → Gaming switch. */
    qm.set_game_retroarch(true);
    qm.set_game_confirm_index(-1);
    for (name, sel) in [("qm_game_retroarch", 13), ("qm_game_retroarch_quit", 14)] {
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_game_retroarch(false);
    /* State Slot dropdown (every slot, save time or Empty). */
    qm.set_selected_index(11);
    let slot_options: Vec<slint::SharedString> = (0..10)
        .map(|n| if n < 3 { format!("Slot {n} • today 21:0{n}") } else { format!("Slot {n} • Empty") }.into())
        .collect();
    qm.set_game_slot_options(ModelRc::from(Rc::new(VecModel::from(slot_options))));
    qm.set_game_slot_dropdown_index(2);
    qm.set_game_slot_dropdown_scroll(0);
    qm.set_game_slot_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_slot_dropdown");
    }
    qm.set_game_slot_dropdown_open(false);
    /* NDS game: Stylus (42, on) and Screen Layout (43) before Restart Game,
     * then the layout dropdown. */
    qm.set_game_nds(true);
    qm.set_game_confirm_index(-1);
    qm.set_game_stylus_on(true);
    qm.set_game_nds_layout(1);
    for (name, sel) in [("qm_game_nds_stylus", 42), ("qm_game_nds_layout", 43), ("qm_game_nds_restart", 12)] {
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_selected_index(43);
    qm.set_game_layout_dropdown_index(2);
    qm.set_game_layout_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_nds_layout_dropdown");
    }
    qm.set_game_layout_dropdown_open(false);
    /* Picture in Picture: Small Screen Position (52) under Screen Layout
     * (GitHub #5). */
    qm.set_game_nds_layout(2);
    qm.set_game_nds_corner(3);
    qm.set_selected_index(52);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_nds_corner");
    }
    qm.set_game_nds_corner(0);
    qm.set_game_nds_layout(1);
    qm.set_game_nds(false);
    /* Multi-disc game: Disc (51) where Stylus would be, then its dropdown. */
    qm.set_game_discs(3);
    qm.set_game_disc_label("2 of 3".into());
    qm.set_selected_index(51);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_disc");
    }
    let disc_options: Vec<slint::SharedString> = (1..=3).map(|n| format!("Disc {n}").into()).collect();
    qm.set_game_slot_options(ModelRc::from(Rc::new(VecModel::from(disc_options))));
    qm.set_game_slot_dropdown_disc(true);
    qm.set_game_slot_dropdown_index(1);
    qm.set_game_slot_dropdown_scroll(0);
    qm.set_game_slot_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_disc_dropdown");
    }
    qm.set_game_slot_dropdown_open(false);
    qm.set_game_slot_dropdown_disc(false);
    qm.set_game_discs(0);
    qm.set_game_stylus_on(false);
    /* Cheats (40) and Netplay (41) with their sheets. */
    let model = |v: Vec<&str>| ModelRc::from(Rc::new(VecModel::from(v.into_iter().map(SharedString::from).collect::<Vec<_>>())));
    let kinds = |v: Vec<i32>| ModelRc::from(Rc::new(VecModel::from(v)));
    qm.set_game_cheats_value("2 on".into());
    qm.set_game_net_value("Hosting • 1 connected".into());
    qm.set_selected_index(40);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_cheats_row");
    }
    qm.set_game_sheet_row(40);
    qm.set_game_sheet_title("Cheats".into());
    qm.set_game_sheet_titles(model(vec!["Cheat List", "Infinite Maximum Coins", "Powerup Always In Level",
        "In-level music mod", "Spare Item Type (In-Level)", "Spare Item Type (On Map)", "Invincibility", "Moon Jump"]));
    qm.set_game_sheet_values(model(vec!["Tobu Tobu Girl Deluxe", "", "", "", "", "", "", ""]));
    qm.set_game_sheet_kinds(kinds(vec![0, 2, 1, 1, 2, 1, 1, 1]));
    qm.set_game_sheet_index(1);
    qm.set_game_sheet_scroll(0);
    qm.set_game_sheet_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_cheats");
    }
    qm.set_selected_index(41);
    qm.set_game_sheet_row(41);
    qm.set_game_sheet_title("Netplay".into());
    qm.set_game_sheet_titles(model(vec!["Hosting • 1 connected", "Stop Hosting"]));
    qm.set_game_sheet_values(model(vec!["", ""]));
    qm.set_game_sheet_kinds(kinds(vec![3, 0]));
    qm.set_game_sheet_index(1);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_netplay");
    }
    qm.set_game_sheet_open(false);
    qm.set_game_net_value("".into());
    qm.set_game_cheats_value("".into());
    /* Hardcore session: no state rows. */
    qm.set_game_hardcore(true);
    qm.set_game_cheats_value("Not available in Hardcore Mode".into());
    qm.set_game_net_value("Not available in Hardcore Mode".into());
    for (name, sel) in [("qm_game_hardcore", 8), ("qm_game_hardcore_quit", 14), ("qm_game_hardcore_cheats", 40)] {
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_game_sheet_row(40);
    qm.set_game_sheet_title("Cheats".into());
    qm.set_game_sheet_titles(model(vec!["Not available in Hardcore Mode"]));
    qm.set_game_sheet_values(model(vec![""]));
    qm.set_game_sheet_kinds(kinds(vec![3]));
    qm.set_game_sheet_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_hardcore_cheats_sheet");
    }
    qm.set_game_sheet_open(false);
    qm.set_game_cheats_value("".into());
    qm.set_game_net_value("".into());
    qm.set_game_hardcore(false);
    /* Audio output dropdown over a game: the row is near the bottom, the
     * dropdown opens above it. */
    qm.set_selected_index(3);
    qm.set_audio_output_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_audio_dropdown");
    }
    qm.set_audio_output_dropdown_open(false);
    qm.set_game_section_visible(false);
    qm.set_game_confirm_index(-1);
    /* PC stream (EPIC-025): STREAM section with the sampled statistics. */
    qm.set_stream_section_visible(true);
    qm.set_stream_latency_label("4 ms".into());
    qm.set_stream_decode_label("1.6 ms".into());
    qm.set_stream_video_label("640×480 • 60 fps".into());
    for (name, sel, confirm, overlay) in [
        ("qm_stream", 15, -1, false),
        ("qm_stream_overlay", 38, -1, true),
        ("qm_stream_close", 17, 17, false),
    ] {
        qm.set_stream_overlay_on(overlay);
        qm.set_selected_index(sel);
        qm.set_game_confirm_index(confirm);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    /* Steam Link session (EPIC-026): Resume and Quit Steam Link only. */
    qm.set_stream_steamlink(true);
    qm.set_selected_index(16);
    qm.set_game_confirm_index(-1);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_steamlink");
    }
    qm.set_stream_steamlink(false);
    qm.set_stream_section_visible(false);
    qm.set_game_confirm_index(-1);
    /* PortMaster port (EPIC-058): Resume and Quit Game; PortMaster's own
     * interface: Quit PortMaster. */
    qm.set_port_section_visible(true);
    for (name, sel, portmaster) in [("qm_port", 57, false), ("qm_portmaster", 45, true)] {
        qm.set_port_portmaster(portmaster);
        qm.set_port_game_menu(!portmaster);
        qm.set_port_menu_key(!portmaster);
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_port_portmaster(false);
    qm.set_port_game_menu(false);
    qm.set_port_menu_key(false);
    qm.set_port_section_visible(false);
    /* RetroArch's own menu without a game (the RetroArch app). */
    qm.set_ra_section_visible(true);
    for (name, sel) in [("qm_retroarch", 49), ("qm_retroarch_quit", 50)] {
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_ra_section_visible(false);
    /* Game closing screen (surface-mode 3): with a cover (a synthetic
     * 3:4 gradient), then without. */
    let mut cover = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(300, 400);
    let cw = cover.width();
    for (i, px) in cover.make_mut_slice().iter_mut().enumerate() {
        let (x, y) = (i as u32 % cw, i as u32 / cw);
        *px = slint::Rgba8Pixel { r: (40 + x / 3) as u8, g: (60 + y / 4) as u8, b: 150, a: 255 };
    }
    qm.set_menu_panel_visible(false);
    qm.set_surface_mode(3);
    qm.set_closing_title("Adventure Island II - Aliens in Paradise".into());
    qm.set_closing_system("Game Boy".into());
    qm.set_closing_accent(slint::Color::from_rgb_u8(0x8b, 0x95, 0x6d));
    qm.set_closing_has_cover(true);
    qm.set_closing_cover(slint::Image::from_rgba8(cover));
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_closing");
    }
    qm.set_closing_has_cover(false);
    qm.set_closing_cover(slint::Image::default());
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_game_closing_nocover");
    }
    qm.set_surface_mode(0);
    qm.set_menu_panel_visible(true);
    /* Web Mode (EPIC-030): WEB section (Zoom adjustable), then the
     * keyboard bottom sheet surface (270 logical px high). */
    qm.set_web_section_visible(true);
    qm.set_web_zoom_label("110%".into());
    qm.set_web_ime_active(false);
    qm.set_selected_index(24);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_web");
    }
    qm.set_web_section_visible(false);
    /* MUSIC (2026-10-12): the user's music over Home, then over a game
     * with the mixer (Music / Game volume). */
    qm.set_music_section_visible(true);
    qm.set_music_playing(true);
    qm.set_music_title("Airport Lounge • Kevin MacLeod".into());
    qm.set_music_volume(65);
    qm.set_game_volume(80);
    for (name, game, sel) in [("qm_music_home", false, 31), ("qm_music_game", true, 34)] {
        qm.set_game_section_visible(game);
        qm.set_selected_index(sel);
        for (w, h) in sizes.iter().copied() {
            shot(win, w, h, name);
        }
    }
    qm.set_game_section_visible(false);
    qm.set_music_section_visible(false);
    /* Cast Screen (EPIC-029): the row while casting, the receiver
     * dropdown over Home, then over a game (low-delay receivers only). */
    qm.set_cast_row_visible(true);
    qm.set_cast_label("Living Room TV".into());
    qm.set_selected_index(39);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_cast");
    }
    let opts = |items: &[&str]| -> ModelRc<SharedString> {
        ModelRc::from(Rc::new(VecModel::from(items.iter().map(|k| SharedString::from(*k)).collect::<Vec<_>>())))
    };
    qm.set_cast_options(opts(&[
        "Stop Casting",
        "Living Room TV • Google Cast",
        "Office PC • Miracast",
        "Bedroom TV • DLNA • with delay",
    ]));
    qm.set_cast_dropdown_index(1);
    qm.set_cast_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_cast_dropdown");
    }
    qm.set_game_section_visible(true);
    qm.set_cast_label("Off".into());
    qm.set_cast_options(opts(&["Living Room TV • Google Cast", "Office PC • Miracast"]));
    qm.set_cast_dropdown_index(0);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "qm_cast_game");
    }
    qm.set_cast_dropdown_open(false);
    qm.set_cast_row_visible(false);
    qm.set_game_section_visible(false);
    qm.set_menu_panel_visible(false);
    qm.set_surface_mode(2);
    let row = |keys: &[&str]| -> ModelRc<SharedString> {
        ModelRc::from(Rc::new(VecModel::from(keys.iter().map(|k| SharedString::from(*k)).collect::<Vec<_>>())))
    };
    qm.set_kb_row_zero(row(&["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"]));
    qm.set_kb_row_one(row(&["a", "s", "d", "f", "g", "h", "j", "k", "l", "⌫"]));
    qm.set_kb_row_two(row(&["z", "x", "c", "v", "b", "n", "m", ".", "-", "_"]));
    qm.set_kb_row_three(row(&["⇧", "123", "#+=", "@", "/", ":", ";", "'", "␣", "Done"]));
    qm.set_kb_preview("nuubos handheld".into());
    qm.set_kb_caret_prefix("nuubos handheld".into());
    qm.set_kb_index(14);
    for w in [640u32, 720, 1280] {
        shot(win, w, 270, "qm_keyboard");
    }
    /* The terminal's: shell keys, Caps Lock on. */
    qm.set_kb_terminal(true);
    qm.set_kb_shift(true); qm.set_kb_caps(true);
    qm.set_kb_row_three(row(&["⇧", "123", "#+=", "Ctrl", "/", ":", "|", "'", "␣", "↵"]));
    qm.set_kb_preview("ls -la".into()); qm.set_kb_caret_prefix("ls -la".into());
    for w in [640u32, 720, 1280] {
        shot(win, w, 270, "qm_keyboard_terminal");
    }
    qm.set_kb_terminal(false);
    qm.set_kb_shift(false); qm.set_kb_caps(false);
    qm.set_surface_mode(0);
    qm.set_menu_panel_visible(true);
    qm.set_switch_user_visible(true);

    /* Notifications: the copy drawn over the open Quick Menu, then the
     * persistent 416x88 notification surface (NotificationWindow). */
    let s = strings();
    let t = |i: usize| s.row_data(i).unwrap_or_default();
    qm.set_selected_index(3);
    qm.set_home_music_playing(false);
    qm.set_audio_output_dropdown_open(false);
    qm.set_toast_visible(true);
    qm.set_toast_icon(2);
    qm.set_toast_severity(0);
    qm.set_toast_title(t(370));
    qm.set_toast_detail(format!("Xbox Wireless Controller • {}1", t(220)).into());
    qm.set_toast_battery(64);
    qm.set_toast_progress(-1.0);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "notif_over_menu");
    }
    /* A theme with a red accent (Jingle): good news is green, not red. */
    let menu_theme = qm.global::<QmTheme>();
    let accent = menu_theme.get_accent();
    menu_theme.set_accent(slint::Color::from_rgb_u8(0xe6, 0x39, 0x46));
    qm.set_toast_battery(-1);
    qm.set_toast_severity(1);
    qm.set_toast_icon(10);
    shot(win, 640, 480, "notif_red_theme");
    menu_theme.set_accent(accent);
    qm.set_toast_battery(64);
    qm.set_toast_severity(0);
    qm.set_toast_icon(2);
    /* A theme's Quick Menu and notification style (components quick_menu,
     * toast, list_row, section_title, focus), then nuubOS's again. */
    let look = qm.global::<QmLook>();
    let c = |r, g, b| slint::Color::from_rgb_u8(r, g, b);
    look.set_focus_color(c(0xff, 0xb3, 0x47));
    look.set_focus_color_set(true);
    look.set_row_pill(true);
    look.set_row_focus(c(0x3a, 0x2a, 0x12));
    look.set_row_focus_set(true);
    look.set_section_upper(true);
    look.set_section_size(12.0);
    look.set_section_weight(800);
    look.set_section_color(c(0xff, 0xb3, 0x47));
    look.set_section_color_set(true);
    look.set_panel_radius(0.0);
    look.set_panel_fill(c(0x1a, 0x14, 0x10));
    look.set_panel_fill_set(true);
    look.set_toast_pill(true);
    look.set_toast_icon(1);
    look.set_toast_position(2);
    look.set_toast_fill(c(0x2a, 0x1d, 0x10));
    look.set_toast_fill_set(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm");
    }
    look.set_toast_icon(2);
    look.set_toast_pill(false);
    look.set_row_flat(true);
    look.set_row_pill(false);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm_flat");
    }
    look.set_toggle_square(true);
    look.set_toggle_color(c(0xff, 0xb3, 0x47));
    look.set_toggle_color_set(true);
    look.set_slider_thin(true);
    look.set_slider_color(c(0xff, 0xb3, 0x47));
    look.set_slider_color_set(true);
    look.set_popup_radius(4.0);
    qm.set_toast_visible(false);
    qm.set_audio_output_dropdown_open(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm_controls");
    }
    /* Controls style of the Quick Menu: row text, border, size and
     * weight, switch / slider parts, panel and popup borders. */
    look.set_row_text(c(0xff, 0xe6, 0xc0));
    look.set_row_focus_text(c(0xff, 0xff, 0xff));
    look.set_row_value(c(0xff, 0xb3, 0x47));
    look.set_row_border(c(0x5a, 0x40, 0x20));
    look.set_row_border_w(2.0);
    look.set_row_size(18.0);
    look.set_row_weight(700);
    look.set_toggle_off(c(0x40, 0x30, 0x20));
    look.set_toggle_knob(c(0x1a, 0x10, 0x05));
    look.set_slider_track(c(0x40, 0x30, 0x20));
    look.set_slider_knob(c(0xff, 0xe6, 0xc0));
    look.set_slider_knob_shape(2);
    look.set_slider_thickness(8.0);
    look.set_panel_border(c(0xff, 0xb3, 0x47));
    look.set_panel_border_w(2.0);
    look.set_popup_border(c(0xff, 0xb3, 0x47));
    look.set_popup_border_w(2.0);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm_style");
    }
    /* quick_menu.side right: the panel and its dropdowns on the right. */
    look.set_panel_right(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm_right");
    }
    look.set_panel_right(false);
    /* quick_menu.variant sheet: a floating card with a margin. */
    look.set_panel_sheet(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_qm_sheet");
    }
    look.set_panel_sheet(false);
    qm.set_audio_output_dropdown_open(false);
    /* The volume indicator (component osd): the card, a pill at the top,
     * a bare bar in the centre. */
    qm.set_menu_panel_visible(false);
    qm.set_volume_osd_title(t(240));
    qm.set_volume_osd_detail("64%".into());
    qm.set_volume_osd_fraction(0.64);
    qm.set_volume_osd_visible(true);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_osd_card");
    }
    look.set_osd_variant(1);
    look.set_osd_position(1);
    look.set_osd_fill(c(0x2a, 0x1d, 0x10));
    look.set_osd_border(c(0xff, 0xb3, 0x47));
    look.set_osd_border_w(2.0);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_osd_pill");
    }
    look.set_osd_variant(2);
    look.set_osd_position(2);
    for (w, h) in sizes.iter().copied() {
        shot(win, w, h, "theme_osd_bar");
    }
    qm.set_volume_osd_visible(false);
    qm.set_menu_panel_visible(true);
    qm.hide().unwrap();
    drop(qm);
    let card = NotificationWindow::new().unwrap();
    card.show().unwrap();
    let pct = |i: usize, v: &str| SharedString::from(t(i).replace("{0}", v));
    let cards: [(&str, i32, i32, SharedString, SharedString, i32, f32); 9] = [
        ("music", 1, 0, t(369), "Airport Lounge — Kevin MacLeod".into(), -1, -1.0),
        ("headphones", 3, 0, t(372), "Beats Studio3 Wireless".into(), 80, -1.0),
        ("saver", 6, 0, t(376), pct(377, "20"), -1, -1.0),
        ("low", 5, 2, t(378), pct(379, "15"), -1, -1.0),
        ("critical", 5, 3, t(380), pct(381, "5"), -1, -1.0),
        ("pad_low", 2, 2, t(378), "8BitDo Ultimate 2C Wireless Controller".into(), 12, -1.0),
        ("wifi_lost", 8, 2, t(385), "MyHome-5G".into(), -1, -1.0),
        ("backup", 9, 0, t(97), t(91), -1, 0.42),
        ("game_saved", 10, 1, t(424), pct(423, "3"), -1, -1.0),
    ];
    for (name, icon, severity, title, detail, battery, progress) in cards {
        card.set_toast_icon(icon);
        card.set_toast_severity(severity);
        card.set_toast_title(title);
        card.set_toast_detail(detail);
        card.set_toast_battery(battery);
        card.set_toast_progress(progress);
        shot(win, 416, 88, &format!("notif_{name}"));
    }
    card.hide().unwrap();
    drop(card);
    /* Stream performance overlay: the bottom strip surface (58 px). */
    let hud = StreamHudWindow::new().unwrap();
    hud.show().unwrap();
    hud.set_line_one("14:32   BAT 78%   1280×720   60 fps   18.4 Mbps".into());
    hud.set_line_two(format!("{} 4 ms ±1   {} 5.1 ms   {} 3.2 ms   {} 0.0%", t(1190), t(1191), t(1192), t(1193)).into());
    for w in [640u32, 720, 1280] {
        shot(win, w, 58, "stream_overlay");
    }
}

fn main() {
    let win = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(P(win.clone()))).unwrap();
    if std::env::var("SCENES").as_deref() == Ok("qm") {
        quick_menu(&win);
        return;
    }
    engine_fit_checks();
    window_checks();
    let ui = HomeWindow::new().unwrap();
    mood_checks(&ui);
    ui.show().unwrap();
    ui.set_i18n_strings(strings());
    ui.set_lifecycle_on(false);
    std::thread::sleep(std::time::Duration::from_millis(600));
    slint::platform::update_timers_and_animations();

    ui.set_topbar_time("14:32".into());
    ui.set_battery_percent(78);
    ui.set_battery_label("78%".into());
    ui.set_wifi_state("connected".into());
    ui.set_current_user_name("Player 1".into());
    ui.set_user_count(2);
    ui.set_ui_language_name("Italiano".into());
    ui.set_timezone("Europe/Rome".into());
    ui.set_keyboard_layout_label("Italiano".into());
    ui.set_last_time_sync_label("14:02".into());
    ui.set_manual_date_label("2026-10-05".into());
    ui.set_manual_time_label("14:32".into());
    ui.set_wifi_enabled(true);
    ui.set_bluetooth_enabled(true);
    ui.set_connectivity_wifi_active(true);
    ui.set_wifi_current_ssid("MyHome-5G".into());
    ui.set_system_storage_summary("SD1 • SD2".into());
    ui.set_system_version("1.1.0-20261224 • \"Beacon\"".into());
    ui.set_system_device_model("Anbernic RG40XX-V".into());
    ui.set_system_kernel("Linux 7.2.8".into());
    ui.set_system_cpu_clock("1.51 GHz".into());
    ui.set_system_cpu_temperature("47 °C".into());
    ui.set_system_sleep_after_min(5);
    ui.set_battery_percent(78);
    ui.set_battery_state("discharging".into());
    ui.set_battery_health("good".into());
    ui.set_power_devices(slint::ModelRc::new(slint::VecModel::from(vec![
        PowerDevice { name: "Xbox Wireless Controller".into(), kind: "controller".into(), battery: 64 },
        PowerDevice { name: "Beats Studio3".into(), kind: "headphones".into(), battery: -1 },
    ])));
    ui.set_audio_output_label("Automatic • Speaker".into());
    let nets = vec![
        WifiNetworkEntry { ssid: "MyHome-5G".into(), security: "WPA2".into(), signal_dbm: -48, saved: true, current: true },
        WifiNetworkEntry { ssid: "Vodafone-A1B2C3D4E5 Extended Network Name".into(), security: "WPA2".into(), signal_dbm: -70, saved: false, current: false },
        WifiNetworkEntry { ssid: "Guest".into(), security: "Open".into(), signal_dbm: -80, saved: true, current: false },
    ];
    ui.set_wifi_networks(ModelRc::from(Rc::new(VecModel::from(nets))));

    /* Models for the views tests/qa UI-H added (2026-11-30): saved Wi-Fi
     * networks, Bluetooth devices, controllers, player assignment. */
    let wn = |ssid: &str, sec: &str, dbm: i32, saved: bool, current: bool| WifiNetworkEntry {
        ssid: ssid.into(), security: sec.into(), signal_dbm: dbm, saved, current };
    ui.set_wifi_saved_networks(ModelRc::from(Rc::new(VecModel::from(vec![
        wn("MyHome-5G", "WPA2", -48, true, true), wn("Office", "WPA3", -67, true, false), wn("Garden AP", "WPA2", -80, true, false)]))));
    let bt = |addr: &str, name: &str, kind: &str, paired: bool, connected: bool, rssi: i32| BluetoothDeviceEntry {
        address: addr.into(), name: name.into(), kind: kind.into(), paired, connected, trusted: paired, rssi };
    ui.set_bluetooth_devices(ModelRc::from(Rc::new(VecModel::from(vec![
        bt("AA:BB:CC:00:11:22", "Xbox Wireless Controller", "gamepad", false, false, -52),
        bt("AA:BB:CC:00:11:23", "Beats Studio3", "headphones", false, false, -61),
        bt("AA:BB:CC:00:11:24", "Keyboard K380", "keyboard", false, false, -75)]))));
    ui.set_bluetooth_known_devices(ModelRc::from(Rc::new(VecModel::from(vec![
        bt("AA:BB:CC:00:22:01", "8BitDo Pro 2", "gamepad", true, true, -50),
        bt("AA:BB:CC:00:22:02", "JBL Go 3", "audio", true, false, 0)]))));
    let ce = |id: &str, name: &str, tr: &str, conn: bool, builtin: bool, pref: i32, eff: i32| ControllerEntry {
        id: id.into(), name: name.into(), transport: tr.into(), connected: conn, builtin, preferred_player: pref, effective_player: eff };
    ui.set_controllers(ModelRc::from(Rc::new(VecModel::from(vec![
        ce("builtin", "Built-in Controls", "builtin", true, true, 1, 1),
        ce("usb-045e-028e", "Xbox 360 Controller", "usb", true, false, 0, 2),
        ce("bt-8bitdo", "8BitDo Pro 2", "bluetooth", false, false, 3, 0)]))));
    let pa = |p: i32, id: &str, name: &str, av: bool| PlayerAssignmentEntry {
        player: p, controller_id: id.into(), controller_name: name.into(), available: av };
    ui.set_player_assignments(ModelRc::from(Rc::new(VecModel::from((1..=8).map(|p| match p {
        1 => pa(1, "builtin", "Built-in Controls", true),
        2 => pa(2, "usb-045e-028e", "Xbox 360 Controller", true),
        3 => pa(3, "bt-8bitdo", "8BitDo Pro 2", false),
        n => pa(n, "", "", false) }).collect::<Vec<_>>()))));

    let sizes = sizes();
    let mut scenes: Vec<(&str, Box<dyn Fn(&HomeWindow)>)> = vec![
        ("home", Box::new(|ui| { ui.set_settings_open(false); })),
        ("general_preview", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_view(0); ui.set_settings_selected_index(0); ui.set_general_scroll_offset(0); })),
        ("general_toggle", Box::new(|ui| { ui.set_settings_view(23); ui.set_general_index(5); ui.set_general_scroll_offset(2); })),
        ("general_profile", Box::new(|ui| { ui.set_settings_view(24); ui.set_profile_index(0); })),
        ("general_users", Box::new(|ui| { ui.set_settings_view(25); ui.set_user_list_index(0); })),
        ("connectivity", Box::new(|ui| { ui.set_settings_selected_index(1); ui.set_settings_view(1); ui.set_connectivity_selected_index(4); })),
        /* Consoles without some of it (nuubos-capabilities). */
        ("connectivity_none", Box::new(|ui| {
            ui.set_settings_open(true);
            ui.set_wifi_fitted(false); ui.set_bluetooth_fitted(false);
            ui.set_connectivity_services(gen(&[(&s(ui, 600), "", "", false, 0), (&s(ui, 602), "", "", false, 0)]));
            ui.set_settings_selected_index(1); ui.set_settings_view(1); ui.set_connectivity_selected_index(6);
        })),
        ("connectivity_no_bt", Box::new(|ui| {
            ui.set_settings_open(true);
            ui.set_wifi_fitted(true); ui.set_bluetooth_fitted(false);
            ui.set_connectivity_services(gen(&[(&s(ui, 600), "", "", false, 0), (&s(ui, 602), "", "", false, 0)]));
            ui.set_settings_selected_index(1); ui.set_settings_view(1); ui.set_connectivity_selected_index(6);
        })),
        ("connectivity_services", Box::new(|ui| {
            ui.set_wifi_fitted(true); ui.set_bluetooth_fitted(true);
            ui.set_connectivity_services(gen(&[(&s(ui, 600), "", "root@192.168.5.36", false, 1), (&s(ui, 602), "", "\\\\192.168.5.36\\nuubOS", false, 0),
                (&s(ui, 603), "", "http://192.168.5.36", false, 0), (&s(ui, 172), "••••-••••-••••", &s(ui, 608), false, -1),
                (&s(ui, 606), "", &s(ui, 607), false, -1), (&s(ui, 669), &s(ui, 54), &s(ui, 670), true, -1)]));
            ui.set_settings_selected_index(1); ui.set_settings_view(1); ui.set_connectivity_selected_index(9); ui.set_connectivity_scroll(6);
        })),
        ("wifi_list", Box::new(|ui| { ui.set_settings_view(2); ui.set_wifi_network_index(2); ui.set_wifi_network_scroll_offset(0); })),
        ("wifi_saved", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(1); ui.set_settings_view(3); ui.set_wifi_saved_index(1); })),
        ("wifi_detail", Box::new(|ui| {
            ui.set_settings_selected_index(1); ui.set_settings_view(4); ui.set_wifi_selected_ssid("MyHome-5G".into()); ui.set_wifi_selected_security("WPA2".into());
            ui.set_wifi_selected_saved(true); ui.set_wifi_selected_current(true); ui.set_wifi_ip_mode("manual".into());
            ui.set_wifi_ip_address("192.168.1.42".into()); ui.set_wifi_ip_gateway("192.168.1.1".into()); ui.set_wifi_ip_dns("1.1.1.1".into());
            ui.set_wifi_ip_prefix(24); ui.set_wifi_detail_index(4); ui.set_wifi_detail_scroll_offset(0);
        })),
        ("bt_devices", Box::new(|ui| { ui.set_settings_selected_index(1); ui.set_settings_view(7); ui.set_bluetooth_enabled(true); ui.set_bluetooth_device_index(0); ui.set_bluetooth_device_scroll_offset(0); })),
        ("bt_known", Box::new(|ui| { ui.set_settings_selected_index(1); ui.set_settings_view(8); ui.set_bluetooth_enabled(true); ui.set_bluetooth_known_index(0); ui.set_bluetooth_known_scroll_offset(0); })),
        ("bt_pairing", Box::new(|ui| { ui.set_settings_selected_index(1); ui.set_settings_view(9); ui.set_bluetooth_enabled(true); })),
        ("bt_no_answer", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_settings_selected_index(1); ui.set_settings_view(9); ui.set_bluetooth_enabled(true);
            ui.set_bluetooth_selected_name("8BitDo Pro 2".into()); ui.set_bluetooth_selected_paired(true);
            ui.set_bluetooth_notice(s(ui, 1618).into());
        })),
        ("players", Box::new(|ui| { ui.set_bluetooth_notice("".into()); ui.set_settings_selected_index(2); ui.set_settings_view(11); ui.set_player_assignment_index(1); ui.set_player_assignment_scroll_offset(0); })),
        ("controllers_list", Box::new(|ui| { ui.set_settings_selected_index(2); ui.set_settings_view(12); ui.set_controller_list_index(1); ui.set_controller_list_scroll_offset(0); })),
        ("controller_detail", Box::new(|ui| { ui.set_settings_selected_index(2); ui.set_settings_view(13); ui.set_controller_list_index(1); ui.set_controller_detail_index(0); })),
        ("system_info", Box::new(|ui| { ui.set_settings_selected_index(7); ui.set_settings_view(21); ui.set_system_info_index(0); ui.set_system_info_scroll_offset(0); })),
        ("profile_avatar", Box::new(|ui| { ui.set_settings_selected_index(0); ui.set_settings_view(26); ui.set_profile_index(0); })),
        ("bios_empty", Box::new(|ui| { ui.set_settings_selected_index(4); ui.set_settings_view(53); })),
        ("collections", Box::new(|ui| {
            /* Library → Collections (findui.rs view 71). */
            ui.set_settings_selected_index(4); ui.set_settings_view(71); ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 537).to_uppercase().into()); ui.set_gen_select(true); ui.set_gen_split(0); ui.set_gen_split2(0);
            ui.set_gen_rows(gen(&[(&s(ui, 538), "", "", true, -1), ("Favorites of the year", "12 games", "", true, -1),
                ("Platformers", "5 games", "", true, -1), ("Couch co-op", &s(ui, 401), "", true, -1)]));
        })),
        ("keyboard", Box::new(|ui| {
            /* System keyboard bottom sheet (settings-view 6) entering a Wi-Fi password. */
            let row = |keys: &[&str]| -> ModelRc<SharedString> {
                ModelRc::from(Rc::new(VecModel::from(keys.iter().map(|k| SharedString::from(*k)).collect::<Vec<_>>())))
            };
            ui.set_keyboard_return_view(2);
            ui.set_keyboard_row_zero(row(&["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"]));
            ui.set_keyboard_row_one(row(&["a", "s", "d", "f", "g", "h", "j", "k", "l", "⌫"]));
            ui.set_keyboard_row_two(row(&["z", "x", "c", "v", "b", "n", "m", ".", "-", "_"]));
            ui.set_keyboard_row_three(row(&["⇧", "123", "#+=", "@", "/", ":", ";", "'", "␣", &s(ui, 697)]));
            ui.set_keyboard_title(format!("{} • MyHome-5G", s(ui, 172)).into());
            ui.set_keyboard_value("nuubos handheld".into());
            ui.set_keyboard_shown_text("nuubos handheld".into()); ui.set_keyboard_caret_prefix("nuubos hand".into());
            ui.set_keyboard_index(14);
            ui.set_keyboard_input_kind("password".into());
            ui.set_launch_open(false); ui.set_settings_open(true); ui.set_settings_selected_index(1);
            ui.set_settings_view(6);
        })),
        ("keyboard_caps", Box::new(|ui| {
            /* Password field, Caps Lock on: the letters show their case. */
            let row = |keys: &[&str]| -> ModelRc<SharedString> {
                ModelRc::from(Rc::new(VecModel::from(keys.iter().map(|k| SharedString::from(*k)).collect::<Vec<_>>())))
            };
            ui.set_settings_open(true); ui.set_settings_selected_index(3);
            ui.set_keyboard_row_zero(row(&["Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"]));
            ui.set_keyboard_row_one(row(&["A", "S", "D", "F", "G", "H", "J", "K", "L", "⌫"]));
            ui.set_keyboard_row_two(row(&["Z", "X", "C", "V", "B", "N", "M", ".", "-", "_"]));
            ui.set_keyboard_row_three(row(&["⇧", "123", "#+=", "@", "/", ":", ";", "'", "␣", &s(ui, 697)]));
            ui.set_keyboard_title(s(ui, 172).into());
            ui.set_keyboard_input_kind("password".into()); ui.set_keyboard_secret(true);
            ui.set_keyboard_shift(true); ui.set_keyboard_caps(true);
            ui.set_keyboard_value("Secret".into());
            ui.set_keyboard_shown_text("●●●●●●".into()); ui.set_keyboard_caret_prefix("●●●●●●".into());
            ui.set_keyboard_index(30);
            ui.set_settings_view(6);
        })),
        ("display_audio", Box::new(|ui| { ui.set_settings_selected_index(5); ui.set_settings_view(18); ui.set_display_audio_index(3); ui.set_display_audio_scroll_offset(0); })),
        /* Home Music off (user request 2026-10-28): the toggle focused, the volume dimmed. */
        ("display_audio_music_off", Box::new(|ui| { ui.set_home_music_enabled(false); ui.set_display_audio_index(6); })),
        /* Volume Button Step (GitHub #6) focused. */
        ("display_audio_volume_step", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(5); ui.set_settings_view(18); ui.set_volume_step(5); ui.set_display_audio_index(4); ui.set_display_audio_scroll_offset(0); })),
        ("display_audio_sounds", Box::new(|ui| { ui.set_home_music_enabled(true); ui.set_display_color_temperature_available(true); ui.set_display_audio_index(16); ui.set_display_audio_scroll_offset(12); })),
        /* Night Light (gamma ramp on the LCD): Scheduled, Strength focused. */
        ("display_night_light", Box::new(|ui| {
            ui.set_display_color_temperature_available(true); ui.set_night_light_mode("auto".into());
            ui.set_night_light_strength(60); ui.set_display_audio_index(3); ui.set_display_audio_scroll_offset(0);
        })),
        /* Night Light off (Strength and the times ignore input). */
        ("display_night_light_off", Box::new(|ui| {
            ui.set_night_light_mode("off".into()); ui.set_night_light_strength(50); ui.set_display_audio_index(2);
        })),
        ("display_text_size", Box::new(|ui| {
            /* GitHub #64: Text Size on Extra Large, focused. */
            ui.set_display_color_temperature_available(false); ui.set_display_audio_index(1); ui.set_display_audio_scroll_offset(0);
            ui.set_text_size(2); ui.global::<Theme>().set_text_scale(1.25);
        })),
        ("display_text_size_home", Box::new(|ui| {
            ui.set_settings_open(false);
        })),
        ("connectivity_cast", Box::new(|ui| {
            ui.set_text_size(0); ui.global::<Theme>().set_text_scale(1.0);
            ui.set_settings_open(true); ui.set_settings_selected_index(1); ui.set_settings_view(1);
            ui.set_cast_available(true); ui.set_cast_audio(true); ui.set_cast_latency("low".into());
            ui.set_cast_h264("installed".into()); ui.set_cast_encoder_value(s(ui, 1220).into());
            ui.set_connectivity_selected_index(7); ui.set_connectivity_scroll(4);
        })),
        ("connectivity_cast_download", Box::new(|ui| {
            ui.set_cast_latency("normal".into());
            ui.set_cast_h264("installing".into()); ui.set_cast_encoder_value(s(ui, 1221).replace("{0}", "42").into());
        })),
        ("system", Box::new(|ui| { ui.set_display_color_temperature_available(false); ui.set_settings_selected_index(7); ui.set_settings_view(19); ui.set_system_index(5); ui.set_system_scroll_offset(0); })),
        ("power", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_power_index(3); ui.set_power_scroll_offset(0); })),
        ("power_hold", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_system_power_on_hold(512); ui.set_power_index(5); ui.set_power_scroll_offset(2); })),
        ("system_experimental", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(7); ui.set_settings_view(19); ui.set_system_fast_startup(false); ui.set_system_index(6); ui.set_system_scroll_offset(3); })),
        ("system_experimental_armed", Box::new(|ui| { ui.set_fast_startup_armed(true); })),
        ("system_lid", Box::new(|ui| { ui.set_fast_startup_armed(false); ui.set_system_lid_switch(true); ui.set_system_lid_wake(true); ui.set_system_index(7); ui.set_system_scroll_offset(4); })),
        ("system_lid_off", Box::new(|ui| { ui.set_system_lid_wake(false); })),
        /* Power HDMI Adapters (kernel hdmi-5v): row 7 without a lid, 8 after Open Lid to Wake. */
        ("system_hdmi_5v", Box::new(|ui| { ui.set_system_lid_switch(false); ui.set_system_hdmi_5v_supported(true); ui.set_system_hdmi_5v(true); ui.set_system_index(7); ui.set_system_scroll_offset(4); })),
        ("system_hdmi_5v_off", Box::new(|ui| { ui.set_system_hdmi_5v(false); })),
        ("system_hdmi_5v_lid", Box::new(|ui| { ui.set_system_lid_switch(true); ui.set_system_index(8); ui.set_system_scroll_offset(5); })),
        ("system_tv_signal", Box::new(|ui| { ui.set_system_lid_switch(false); ui.set_system_hdmi_5v_supported(true); ui.set_tv_signal_value(s(ui, 52).into()); ui.set_tv_signal_detail(s(ui, 1595).into()); ui.set_system_index(8); ui.set_system_scroll_offset(5); })),
        ("system_tv_signal_480i", Box::new(|ui| { ui.set_tv_signal_value(s(ui, 1598).into()); ui.set_tv_signal_detail(s(ui, 1596).replace("{0}", "480i").into()); })),
        ("system_tv_signal_missing", Box::new(|ui| { ui.set_tv_signal_value(s(ui, 1599).into()); ui.set_tv_signal_detail(s(ui, 1597).replace("{0}", "576i").into()); })),
        /* Short screens (720x480): the fixed offset above leaves the last row below the fold. */
        ("system_tv_signal_scrolled", Box::new(|ui| { ui.set_system_scroll_offset(7); })),
        ("system_no_hdmi", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(7); ui.set_settings_view(19); ui.set_hdmi_fitted(false); ui.set_system_lid_switch(false); ui.set_system_hdmi_5v_supported(false); ui.set_system_index(6); ui.set_system_scroll_offset(3); })),
        ("system_lid_end", Box::new(|ui| { ui.set_hdmi_fitted(true); ui.set_system_lid_switch(false); ui.set_system_lid_wake(true); ui.set_system_hdmi_5v_supported(false); ui.set_system_hdmi_5v(false); ui.set_system_index(0); ui.set_system_scroll_offset(0); })),
        ("power_quick", Box::new(|ui| { ui.set_settings_open(true); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_system_hypersleep(false); ui.set_power_index(3); ui.set_power_scroll_offset(0); })),
        ("rumble", Box::new(|ui| { ui.set_settings_open(true); ui.set_cast_available(false); ui.set_settings_selected_index(2); ui.set_rumble_supported(true); ui.set_rumble_mode("light".into()); ui.set_settings_view(10); ui.set_controllers_menu_index(4); ui.set_controllers_menu_scroll_offset(1); })),
        ("power_key", Box::new(|ui| { ui.set_settings_open(true); ui.set_system_hypersleep(true); ui.set_system_power_key_sleep(1); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_power_index(4); ui.set_power_scroll_offset(1); })),
        ("power_key_off", Box::new(|ui| { ui.set_settings_open(true); ui.set_system_hypersleep(true); ui.set_system_power_key_sleep(2); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_power_index(4); ui.set_power_scroll_offset(1); })),
        ("power_devices", Box::new(|ui| { ui.set_settings_open(true); ui.set_system_hypersleep(true); ui.set_settings_selected_index(6); ui.set_settings_view(69); ui.set_system_charge_limit_supported(false); ui.set_power_index(7); ui.set_power_scroll_offset(5); })),
        ("controllers", Box::new(|ui| { ui.set_settings_selected_index(2); ui.set_settings_view(0); })),
        ("lighting", Box::new(|ui| {
            ui.set_lighting_supported(true); ui.set_lighting_effect("orbit".into()); ui.set_lighting_color("theme".into());
            ui.set_lighting_brightness(60); ui.set_lighting_speed("normal".into()); ui.set_lighting_signals(0b10111);
            ui.set_settings_selected_index(2); ui.set_settings_view(17); ui.set_lighting_index(1); ui.set_lighting_scroll(0);
        })),
        ("lighting_signals", Box::new(|ui| {
            ui.set_lighting_effect("spectrum".into()); ui.set_lighting_index(7); ui.set_lighting_scroll(4);
        })),
        ("gaming_preview", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_details_active(false);
            ui.set_settings_selected_index(3); ui.set_settings_view(0);
            ui.set_gaming_split(2); ui.set_gaming_split2(6); ui.set_gaming_split3(11);
            ui.set_gaming_label0(s(ui, 703).into()); ui.set_gaming_label1(s(ui, 1481).into());
            ui.set_gaming_label2(s(ui, 1482).into()); ui.set_gaming_label3(s(ui, 1619).into());
            ui.set_gaming_scope(s(ui, 312).into()); ui.set_gaming_scroll(0);
            ui.set_gaming_rows(gen(&[(&s(ui, 1454), "", &s(ui, 1455), true, -1), (&s(ui, 584), "alice", "", true, -1),
                (&s(ui, 1408), &s(ui, 1411), &s(ui, 1409), true, -1), (&s(ui, 775), "", &s(ui, 776), false, 1),
                (&s(ui, 777), "", &s(ui, 778), false, 1), (&s(ui, 774), &s(ui, 54), "", true, -1),
                (&s(ui, 769), "10", "", true, -1), (&s(ui, 770), "", &s(ui, 771), false, 1),
                (&s(ui, 1509), &s(ui, 1513), &s(ui, 1510), true, -1),
                (&s(ui, 1511), &s(ui, 1513), &s(ui, 1512), true, -1),
                (&s(ui, 669), &s(ui, 54), &s(ui, 670), true, -1),
                (&s(ui, 1614), "", &s(ui, 1615), false, 0), (&s(ui, 767), "", &s(ui, 768), false, 0),
                (&s(ui, 1538), "", &s(ui, 1539), false, 0), (&s(ui, 1519), "", &s(ui, 1520), false, 0),
                (&s(ui, 1391), "", &s(ui, 1392), false, 0)]));
        })),
        ("gaming", Box::new(|ui| { ui.set_settings_selected_index(3); ui.set_settings_view(68); ui.set_gaming_index(0); ui.set_gaming_scroll(0); })),
        ("gaming_saves", Box::new(|ui| { ui.set_gaming_index(7); ui.set_gaming_scroll(4); })),
        /* Save File Folders: the four groupings (emud save_sort). */
        ("gaming_save_sort", Box::new(|ui| {
            ui.set_gaming_index(8);
            ui.set_settings_choice_open(true); ui.set_settings_choice_title(s(ui, 1509).into());
            let o = vec![SettingsChoiceEntry { value: "system".into(), label: s(ui, 1513).into() },
                SettingsChoiceEntry { value: "core".into(), label: s(ui, 1514).into() },
                SettingsChoiceEntry { value: "folder".into(), label: s(ui, 1561).into() },
                SettingsChoiceEntry { value: "flat".into(), label: s(ui, 1560).into() }];
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(3);
        })),
        ("gaming_extras", Box::new(|ui| { ui.set_settings_choice_open(false); ui.set_gaming_index(11); ui.set_gaming_scroll(9); })),
        ("library_preview", Box::new(|ui| {
            ui.set_settings_selected_index(4); ui.set_settings_view(0); ui.set_gaming_index(0); ui.set_gaming_scroll(0);
            ui.set_gaming_split(2); ui.set_gaming_split2(5); ui.set_gaming_split3(12);
            ui.set_gaming_label0(s(ui, 704).into()); ui.set_gaming_label1(s(ui, 1620).into());
            ui.set_gaming_label2(s(ui, 1484).into()); ui.set_gaming_label3(s(ui, 1485).into());
            ui.set_gaming_scope(s(ui, 313).into());
            ui.set_gaming_rows(gen(&[(&s(ui, 804), "", &s(ui, 805), false, -1), (&s(ui, 1319), "", &s(ui, 1320), false, 0),
                (&s(ui, 1527), &s(ui, 1528), &s(ui, 1530), true, -1), (&s(ui, 1574), "", &s(ui, 1575), false, 0),
                (&s(ui, 1467), "", &s(ui, 1468), false, 1), (&s(ui, 792), "ScreenScraper", "", true, -1),
                (&s(ui, 1419), &s(ui, 1421), "", true, -1), (&s(ui, 565), &s(ui, 566), &s(ui, 803), false, -1),
                (&s(ui, 568), "", &s(ui, 569), false, -1), (&s(ui, 798), "", &s(ui, 799), false, -1),
                (&s(ui, 868), "", &s(ui, 869), false, -1),
                (&s(ui, 1544), "", &s(ui, 1545), false, -1), (&s(ui, 576), "", &s(ui, 581), true, -1),
                (&s(ui, 1257), &s(ui, 1258), &s(ui, 1260), false, -1)]));
        })),
        ("library", Box::new(|ui| { ui.set_settings_view(78); ui.set_gaming_index(0); })),
        ("library_reset", Box::new(|ui| { ui.set_gaming_index(11); ui.set_gaming_scroll(9); })),
        ("library_files", Box::new(|ui| { ui.set_gaming_index(12); ui.set_gaming_scroll(10); })),
        ("game_hotkeys", Box::new(|ui| {
            ui.set_settings_view(55); ui.set_gen_index(1); ui.set_gen_scroll(0); ui.set_gen_split(0);
            ui.set_gen_section(s(ui, 772).into()); ui.set_gen_select(true);
            ui.set_gen_rows(gen(&[(&s(ui, 773), "", "", false, -1), (&s(ui, 417), &s(ui, 346), "", true, -1),
                (&s(ui, 418), &s(ui, 345), "", true, -1), (&s(ui, 779), &s(ui, 341), "", true, -1),
                (&s(ui, 780), &s(ui, 342), "", true, -1), (&s(ui, 781), &s(ui, 339), "", true, -1),
                (&s(ui, 422), &s(ui, 351), "", true, -1), (&s(ui, 592), &s(ui, 347), "", true, -1),
                (&s(ui, 1302), &s(ui, 352), "", true, -1), (&s(ui, 1307), &s(ui, 348), "", true, -1)]));
        })),
        ("game_hotkeys_end", Box::new(|ui| {
            ui.set_gen_index(9); ui.set_gen_scroll(5);
        })),
        ("perf_overlay", Box::new(|ui| {
            ui.set_settings_view(56); ui.set_gen_index(0); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 774).into());
            ui.set_gen_rows(gen(&[(&s(ui, 782), "", "", false, 1), (&s(ui, 783), "", "", false, 1),
                ("CPU", "", "", false, 1), ("GPU", "", "", false, 0), (&s(ui, 784), "", "", false, 1),
                (&s(ui, 785), "", "", false, 0), (&s(ui, 786), "", "", false, 1), (&s(ui, 787), "", "", false, 1)]));
        })),
        ("restore", Box::new(|ui| { ui.set_settings_view(22); })),
        ("game_details", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_details_active(true); ui.set_settings_view(50); ui.set_gen_index(0);
            ui.set_details_title("Tobu Tobu Girl Deluxe".into()); ui.set_details_subtitle("Game Boy Color".into());
            ui.set_details_meta("Platform  •  Tangram Games".into());
            ui.set_details_description("An arcade platformer for the Game Boy Color: bounce off enemies, dash through the clouds and climb as high as you can. A chiptune jukebox and high scores to chase. Free, open-source homebrew: code MIT, graphics and music CC BY 4.0.".into());
            ui.set_details_cover(slint::Image::load_from_path(std::path::Path::new("/shot/covers/tobu-tobu-girl-deluxe.png")).unwrap_or_default()); ui.set_details_has_cover(true);
            ui.set_details_backdrop(art(96, 72, (30, 110, 60), (20, 40, 110), false)); ui.set_details_has_backdrop(true);
            ui.set_details_chips(chips(&[(35, &s(ui, 1233), false), (11, "1", false),
                (1, &s(ui, 789).replace("{0}", "90"), false), (12, &format!("{}  •  12 h 05 min", s(ui, 403)), false), (5, &s(ui, 1642), false)]));
            ui.set_details_actions(actions(&[(0, s(ui, 413), true, false, false), (37, s(ui, 764), false, false, false),
                (38, s(ui, 674), false, false, false), (3, s(ui, 524), false, false, false), (2, s(ui, 537), false, false, false),
                (35, s(ui, 1230), false, false, false), (39, s(ui, 1131), false, false, false)]));
            ui.set_details_caption("gbc/Tobu Tobu Girl Deluxe.gbc".into()); ui.set_details_caption_armed(false);
            ui.set_details_desc_step(0); ui.set_gen_notice("".into());
        })),
        ("game_details_scrolled", Box::new(|ui| {
            ui.set_gen_index(2); ui.set_details_desc_step(1);
            ui.set_details_caption("Platformers, Favorites of the year".into());
        })),
        ("game_details_tags", Box::new(|ui| {
            ui.set_gen_index(3); ui.set_details_desc_step(0);
            ui.set_details_caption(format!("{}, {}", s(ui, 1233), s(ui, 1236)).into());
        })),
        ("game_details_options", Box::new(|ui| {
            /* 2026-12-17: metadata, search, BIOS, statistics and delete
             * moved into Options (the bar was cut on the CubeXX). */
            ui.set_gen_index(6); ui.set_details_desc_step(0);
            ui.set_details_caption(format!("{}, {}, {}, {}, {}", s(ui, 560), s(ui, 1473), s(ui, 617), s(ui, 549), s(ui, 544)).into());
            ui.set_details_caption_armed(false);
        })),
        ("game_details_advanced_search", Box::new(|ui| {
            /* GitHub #29: one Advanced Search action for the search name,
             * system and Cover Region (page 51, game_settings_search). */
            ui.set_gen_index(1); ui.set_details_desc_step(0);
            ui.set_details_caption(s(ui, 801).replace("{0}", "Daytona USA").into()); ui.set_details_caption_armed(false);
        })),
        ("game_details_long", Box::new(|ui| {
            /* Discord 2026-12-27, RG34XX SP: a long title beside a square
             * cover left one line of the description. */
            ui.set_gen_index(0); ui.set_details_desc_step(0);
            ui.set_details_title("The Curious Adventure : Chapter III : Return of the Cube".into());
            ui.set_details_cover(art(96, 96, (110, 60, 30), (110, 20, 40), false)); ui.set_details_has_cover(true);
            ui.set_details_chips(chips(&[(35, &s(ui, 1233), false), (11, "2", false), (10, "65%", false), (12, &format!("{}  •  8 h 37 min", s(ui, 403)), false), (5, &s(ui, 1644).replace("{0}", "Living Room PC"), true)]));
        })),
        ("game_details_bare", Box::new(|ui| {
            ui.set_gen_index(0);
            ui.set_details_title("cube".into()); ui.set_details_subtitle("PlayStation Portable".into());
            ui.set_details_meta("".into()); ui.set_details_description("".into());
            ui.set_details_has_cover(false); ui.set_details_has_backdrop(false);
            ui.set_details_chips(chips(&[(13, &s(ui, 561), true), (12, &s(ui, 405), false)]));
            ui.set_details_actions(actions(&[(0, s(ui, 413), true, false, false), (37, s(ui, 764), false, false, false),
                (38, s(ui, 674), false, false, false), (3, s(ui, 524), false, false, false), (2, s(ui, 537), false, false, false),
                (35, s(ui, 1230), false, false, false), (6, s(ui, 562), false, false, false), (7, s(ui, 563), false, false, false),
                (39, s(ui, 1131), false, false, false)]));
            ui.set_details_caption("psp/cube.cso".into()); ui.set_details_caption_armed(false);
            ui.set_gen_notice(s(ui, 572).into());
        })),
        ("game_details_port", Box::new(|ui| {
            ui.set_gen_index(3); ui.set_gen_notice("".into());
            ui.set_details_title("A Meta Data Game".into()); ui.set_details_subtitle("Ports".into());
            ui.set_details_meta("2020  •  Luis Zuno".into());
            ui.set_details_description("Embark on a short yet captivating journey of self-discovery.".into());
            ui.set_details_actions(actions(&[(0, s(ui, 413), true, false, false), (2, s(ui, 537), false, false, false),
                (35, s(ui, 1230), false, false, false), (23, s(ui, 1376), false, true, false),
                (39, s(ui, 1131), false, false, false)]));
            ui.set_details_caption(s(ui, 1378).into()); ui.set_details_caption_armed(false);
        })),
        ("game_settings", Box::new(|ui| {
            ui.set_gen_notice("".into()); ui.set_details_has_cover(false);
            ui.set_details_active(true); ui.set_settings_view(51); ui.set_gen_index(0); ui.set_gen_scroll(0);
            ui.set_details_title("Tobu Tobu Girl Deluxe".into()); ui.set_gen_section(s(ui, 1481).into());
            ui.set_details_subtitle("Nintendo Entertainment System".into());
            ui.set_gen_split(4); ui.set_gen_split_label(s(ui, 1486).into());
            ui.set_gen_split2(6); ui.set_gen_split2_label(s(ui, 1487).into());
            ui.set_gen_split3(8); ui.set_gen_split3_label(s(ui, 1488).into());
            ui.set_gen_rows(gen(&[(&s(ui, 526), "4:3", "", true, -1), (&s(ui, 531), &s(ui, 1479), "", true, -1),
                (&s(ui, 527), &s(ui, 534), "", true, -1), (&s(ui, 775), "Grid 720x720", "", true, -1),
                (&s(ui, 454), &s(ui, 1381), "", true, -1),
                (&s(ui, 1464), &s(ui, 528).replace("{0}", "Auto"), "", true, -1),
                (&s(ui, 525), &s(ui, 528).replace("{0}", "snes9x"), "", true, -1),
                (&s(ui, 765), &s(ui, 528).replace("{0}", &s(ui, 222)), &s(ui, 1641), true, -1),
                (&s(ui, 1456), "", &s(ui, 1457), true, -1),
                (&s(ui, 1452).replace("{0}", "Nintendo"), "", &s(ui, 1453), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        ("game_settings_controls", Box::new(|ui| { ui.set_gen_index(8); ui.set_gen_scroll(6); })),
        ("game_settings_end", Box::new(|ui| {
            ui.set_gen_split(0); ui.set_gen_split2(0); ui.set_gen_split3(0); ui.set_gen_index(0); ui.set_gen_scroll(0);
        })),
        ("game_settings_search", Box::new(|ui| {
            ui.set_gen_index(1); ui.set_gen_section(s(ui, 1473).into()); ui.set_settings_search_page(true);
            ui.set_details_title("Daytona USA".into()); ui.set_details_subtitle("PlayStation Portable".into());
            ui.set_gen_rows(gen(&[(&s(ui, 800), "Daytona USA", &s(ui, 1474), true, -1),
                (&s(ui, 1469), "Dreamcast", &s(ui, 1470), true, -1),
                (&s(ui, 1419), &s(ui, 122), &s(ui, 1471).replace("{0}", &s(ui, 122)), true, -1)]));
        })),
        ("game_settings_nds", Box::new(|ui| {
            ui.set_gen_index(4); ui.set_gen_section(s(ui, 524).into()); ui.set_settings_search_page(false);
            ui.set_details_title("Mario Kart DS".into());
            ui.set_details_subtitle("Nintendo DS".into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), &s(ui, 528).replace("{0}", "melonds_nuubos"), "", true, -1),
                (&s(ui, 1253), "", "", true, -1),
                (&s(ui, 526), &s(ui, 528).replace("{0}", &s(ui, 531)), "", true, -1), (&s(ui, 527), &s(ui, 534), "", true, -1),
                (&s(ui, 1314), &s(ui, 528).replace("{0}", &s(ui, 1315)), &s(ui, 1317), true, -1),
                (&s(ui, 1464), &s(ui, 1465), &s(ui, 1466), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        ("game_settings_psx", Box::new(|ui| {
            ui.set_gen_index(4);
            ui.set_details_title("Ape Escape".into());
            ui.set_details_subtitle("PlayStation".into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), &s(ui, 528).replace("{0}", "pcsx_rearmed"), "", true, -1),
                (&s(ui, 1253), "", "", true, -1),
                (&s(ui, 526), &s(ui, 528).replace("{0}", &s(ui, 531)), "", true, -1), (&s(ui, 527), &s(ui, 534), "", true, -1),
                (&s(ui, 454), &s(ui, 528).replace("{0}", &s(ui, 52)), &s(ui, 1381), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        /* System Settings (GitHub #12): a game inheriting its system, then
         * the system's page inside the shell. */
        ("game_settings_system", Box::new(|ui| {
            ui.set_gen_index(0);
            let sys = s(ui, 1448);
            ui.set_gen_rows(gen(&[(&s(ui, 1452).replace("{0}", "PlayStation"), "", &s(ui, 1453), true, -1),
                (&s(ui, 525), &sys.replace("{0}", "swanstation"), "", true, -1),
                (&s(ui, 1253), "", "", true, -1),
                (&s(ui, 526), &sys.replace("{0}", "4:3"), "", true, -1), (&s(ui, 527), &s(ui, 534), "", true, -1),
                (&s(ui, 454), &sys.replace("{0}", &s(ui, 1380)), &s(ui, 1381), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        ("game_settings_system_page", Box::new(|ui| {
            ui.set_gen_index(5); ui.set_settings_system_scope(true);
            ui.set_gen_section(s(ui, 1452).replace("{0}", "PlayStation").into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), "swanstation", "", true, -1),
                (&s(ui, 526), "4:3", "", true, -1), (&s(ui, 527), &s(ui, 528).replace("{0}", &s(ui, 532)), "", true, -1),
                (&s(ui, 454), &s(ui, 1380), &s(ui, 1381), true, -1),
                (&s(ui, 1450), "", &s(ui, 1449).replace("{0}", "3"), false, -1),
                (&s(ui, 1451), "", &s(ui, 536), false, -1)]));
        })),
        /* Controls (user request 2026-10-29): a NES game whose top and
         * left buttons press A and B, the B button following its system. */
        ("game_controls", Box::new(|ui| {
            ui.set_gen_index(2); ui.set_settings_system_scope(false);
            ui.set_gen_section(s(ui, 1456).into());
            let sys = s(ui, 1448);
            let none = s(ui, 173);
            ui.set_gen_rows(gen(&[(&s(ui, 337), &s(ui, 528).replace("{0}", "B"), "", true, -1),
                (&s(ui, 338), &s(ui, 528).replace("{0}", "A"), "", true, -1),
                (&s(ui, 339), "A", "", true, -1), (&s(ui, 340), &sys.replace("{0}", "B"), "", true, -1),
                (&s(ui, 341), &s(ui, 528).replace("{0}", "↑"), "", true, -1),
                (&s(ui, 342), &s(ui, 528).replace("{0}", "↓"), "", true, -1),
                (&s(ui, 345), &s(ui, 528).replace("{0}", &none), "", true, -1),
                (&s(ui, 1458), "", &s(ui, 536), false, -1)]));
        })),
        ("game_controls_choice", Box::new(|ui| {
            ui.set_settings_choice_title(s(ui, 339).into());
            let labels = [s(ui, 528).replace("{0}", &s(ui, 173)), "A".into(), "B".into(), s(ui, 352),
                s(ui, 351), s(ui, 341), s(ui, 342), s(ui, 343), s(ui, 344), s(ui, 173)];
            let o: Vec<SettingsChoiceEntry> = labels.iter()
                .map(|l| SettingsChoiceEntry { value: "".into(), label: l.as_str().into() }).collect();
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o))));
            ui.set_settings_choice_index(1);
            ui.set_settings_choice_open(true);
        })),
        ("game_controls_psx", Box::new(|ui| {
            ui.set_settings_choice_open(false);
            ui.set_gen_index(0);
            let d = s(ui, 528);
            ui.set_gen_rows(gen(&[(&s(ui, 337), &d.replace("{0}", &s(ui, 1459)), "", true, -1),
                (&s(ui, 338), &d.replace("{0}", &s(ui, 1460)), "", true, -1),
                (&s(ui, 339), &d.replace("{0}", &s(ui, 1461)), "", true, -1),
                (&s(ui, 340), &d.replace("{0}", &s(ui, 1462)), "", true, -1),
                (&s(ui, 351), &d.replace("{0}", &s(ui, 351)), "", true, -1)]));
        })),
        ("game_settings_dreamcast", Box::new(|ui| {
            ui.set_gen_section(s(ui, 524).into()); ui.set_settings_system_scope(false);
            ui.set_gen_index(4);
            ui.set_details_title("Dead or Alive 2".into());
            ui.set_details_subtitle("Dreamcast".into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), &s(ui, 528).replace("{0}", "flycast_nuubos"), "", true, -1),
                (&s(ui, 1253), "", "", true, -1),
                (&s(ui, 526), &s(ui, 528).replace("{0}", &s(ui, 531)), "", true, -1), (&s(ui, 527), &s(ui, 534), "", true, -1),
                (&s(ui, 1314), &s(ui, 528).replace("{0}", &s(ui, 1316)), &s(ui, 1383), true, -1),
                (&s(ui, 454), &s(ui, 528).replace("{0}", &s(ui, 1379)), &s(ui, 1382), true, -1),
                (&s(ui, 1464), &s(ui, 528).replace("{0}", &s(ui, 1465)), &s(ui, 1466), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        /* Video Driver (2026-12-22): Auto, Vulkan or OpenGL, under the
         * Emulator, its long detail selected. */
        ("game_settings_video", Box::new(|ui| {
            ui.set_gen_index(1);
            ui.set_details_title("Crazy Taxi".into());
            ui.set_details_subtitle("Dreamcast".into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), &s(ui, 528).replace("{0}", "flycast_nuubos"), "", true, -1),
                (&s(ui, 1581), &s(ui, 528).replace("{0}", &s(ui, 1583)), &s(ui, 1582), true, -1),
                (&s(ui, 1456), "", &s(ui, 1457), true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]));
        })),
        ("game_settings_core_download", Box::new(|ui| {
            ui.set_gen_index(1);
            let rows = gen(&[(&s(ui, 525), "bsnes", "", true, -1),
                (&s(ui, 1254), "42%", "", false, -1),
                (&s(ui, 526), "4:3", "", true, -1), (&s(ui, 527), &s(ui, 534), "", true, -1),
                (&s(ui, 535), "", &s(ui, 536), false, -1)]);
            let mut r = rows.row_data(1).unwrap();
            r.progress_shown = true;
            r.progress = 0.42;
            rows.set_row_data(1, r);
            ui.set_gen_rows(rows);
        })),
        ("bios", Box::new(|ui| {
            ui.set_details_active(false); ui.set_settings_selected_index(3); ui.set_settings_view(52); ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 760).into()); ui.set_gen_notice("".into());
            ui.set_gen_split(3); ui.set_gen_split_label(s(ui, 761).into());
            let p = s(ui, 582).replace("{0}", "0").replace("{1}", "1");
            ui.set_gen_rows(gen(&[("PlayStation", &s(ui, 66), "", true, -1), ("Sega Saturn", &s(ui, 577), &p, true, -1),
                ("Game Boy", &s(ui, 579), "", true, -1), ("Mega-CD / Sega CD", &s(ui, 577), &p, true, -1),
                ("Neo Geo", &s(ui, 578), &p, true, -1), ("Atari Lynx", &s(ui, 579), "", true, -1)]));
        })),
        /* Settings → Gaming → System Settings (76) and a system (77). */
        ("systems_list", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_gen_select(true); ui.set_details_active(false);
            ui.set_settings_selected_index(3); ui.set_settings_view(76); ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_split(0); ui.set_gen_notice("".into());
            ui.set_gen_section(s(ui, 1454).into());
            ui.set_gen_rows(gen(&[("Game Boy Advance", "mgba", "", true, -1), ("PlayStation", "swanstation", "", true, -1),
                ("Nintendo 64", "parallel_n64", "", true, -1), ("Dreamcast", "flycast_nuubos", "", true, -1),
                ("Nintendo DS", "melonds_nuubos", "", true, -1)]));
        })),
        ("systems_list_position", Box::new(|ui| {
            /* nightly 3: the position chip after a move in a long list. */
            ui.set_list_pos_text("2 / 24".into()); ui.set_list_pos_shown(true);
        })),
        ("system_settings", Box::new(|ui| {
            ui.set_list_pos_shown(false);
            ui.set_settings_view(77); ui.set_gen_index(3);
            ui.set_gen_section("Nintendo 64".into());
            ui.set_gen_rows(gen(&[(&s(ui, 525), &s(ui, 528).replace("{0}", "parallel_n64"), "", true, -1),
                (&s(ui, 526), &s(ui, 528).replace("{0}", &s(ui, 531)), "", true, -1),
                (&s(ui, 527), &s(ui, 528).replace("{0}", &s(ui, 532)), "", true, -1),
                (&s(ui, 1339), &s(ui, 1341), &s(ui, 1342), true, -1),
                (&s(ui, 454), &s(ui, 528).replace("{0}", &s(ui, 1379)), &s(ui, 1382), true, -1),
                (&s(ui, 1451), "", &s(ui, 536), false, -1)]));
        })),
        ("achievements", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_gen_select(true); ui.set_details_active(false); ui.set_settings_selected_index(3); ui.set_settings_view(54); ui.set_gen_index(2); ui.set_gen_scroll(0); ui.set_gen_split(0);
            ui.set_gen_section(s(ui, 584).into()); ui.set_gen_notice("".into());
            ui.set_gen_rows(gen(&[(&s(ui, 588), "alice", "", false, -1), (&s(ui, 112), "", "", false, 1),
                (&s(ui, 585), "", &s(ui, 586), false, 0), (&s(ui, 1445), "", &s(ui, 1446), false, 1),
                (&s(ui, 567), "", "", false, -1)]));
        })),
        ("achievements_hardcore", Box::new(|ui| {
            ui.set_settings_dialog_title(s(ui, 907).into()); ui.set_settings_dialog_body(s(ui, 908).into());
            ui.set_settings_dialog_confirm(s(ui, 909).into()); ui.set_settings_dialog_index(1); ui.set_settings_dialog_open(true);
        })),
        ("web", Box::new(|ui| {
            ui.set_settings_dialog_open(false);
            ui.set_details_active(true); ui.set_details_has_cover(false); ui.set_settings_view(67); ui.set_gen_index(0); ui.set_gen_scroll(0);
            ui.set_details_shell_title(s(ui, 678).into()); ui.set_details_title(s(ui, 678).into()); ui.set_details_subtitle("".into());
            ui.set_details_description(s(ui, 698).into()); ui.set_gen_section(s(ui, 678).into()); ui.set_gen_select(true); ui.set_gen_notice("".into());
            ui.set_gen_rows(gen(&[(&s(ui, 679), "", "", true, -1), (&s(ui, 681), "3", "", true, -1), (&s(ui, 682), "", "", true, -1),
                (&s(ui, 686), "", "", false, -1), (&s(ui, 687), "", &s(ui, 688), false, -1)]));
        })),
        ("web_bookmarks", Box::new(|ui| {
            ui.set_settings_view(67); ui.set_gen_index(1); ui.set_gen_section(s(ui, 681).into());
            ui.set_settings_north_hint(s(ui, 644).into());
            ui.set_gen_rows(gen(&[("Wikipedia, the free encyclopedia", "", "en.wikipedia.org", false, -1),
                ("Libretro Docs", "", "docs.libretro.com", false, -1), ("nuubOS on GitHub", "", "github.com/nuubos/nuubOS", false, -1)]));
        })),
        ("diagnostics", Box::new(|ui| {
            ui.set_details_active(false); ui.set_settings_north_hint("".into()); ui.set_settings_selected_index(6); ui.set_settings_view(27); ui.set_diag_index(0); ui.set_recovery_notice("nuubos-support-20261007-101500.tar.gz".into()); })),
        ("safe_screen", Box::new(|ui| { ui.set_recovery_notice("".into()); ui.set_recovery_armed(-1); ui.set_recovery_stage(0); ui.set_active_user_id("u".into()); ui.set_safe_index(0); ui.set_safe_screen_open(true); })),
        ("safe_screen_armed", Box::new(|ui| { ui.set_safe_index(5); ui.set_recovery_armed(5); ui.set_recovery_stage(0); })),
        ("safe_screen_notice", Box::new(|ui| { ui.set_safe_index(2); ui.set_recovery_armed(-1); ui.set_recovery_stage(0); ui.set_recovery_notice("Support bundle saved: nuubos-support-20261008-070500.tar.gz".into()); })),
        /* SD2 restore screen and release notes viewer (2026-10-12). */
        ("restore_running", Box::new(|ui| {
            ui.set_safe_screen_open(false); ui.set_op_oob(true); ui.set_op_failed(false); ui.set_op_progress(42);
            ui.set_op_index(0); ui.set_op_screen_open(true); })),
        ("restore_failed", Box::new(|ui| { ui.set_op_failed(true); ui.set_op_index(1); })),
        ("update_screen", Box::new(|ui| { ui.set_op_kind(1); ui.set_op_oob(false); ui.set_op_failed(false); ui.set_op_progress(63); ui.set_op_index(0); })),
        ("update_screen_failed", Box::new(|ui| { ui.set_op_failed(true); ui.set_op_index(0); })),
        ("notes_view", Box::new(|ui| {
            ui.set_op_screen_open(false); ui.set_op_kind(0);
            ui.set_notes_title(format!("{} • nuubOS 0.6", s(ui, 1005)).into());
            ui.set_notes_text(["OTA updates with two system slots and an automatic return to the previous version when the new one does not start",
                "Update channels (Stable, RC, Nightly) and a daily check with a notification", "Full-screen SD2 restore with progress",
                "Fix: Wi-Fi gets its address by itself after every boot", "Fix: CPU stability under load (1416 MHz maximum)",
                "Release notes on their own screen, scrolled with the D-pad", "Faster library scan on large SD2 cards",
                "New themes: Lagoon and Ember", "Smaller fixes and translations"].iter().map(|l| format!("•  {l}")).collect::<Vec<_>>().join("\n\n").into());
            ui.set_notes_scroll(0.0); ui.set_notes_open(true); })),
        ("notes_view_scrolled", Box::new(|ui| { ui.set_notes_scroll(2000.0); })),
        /* Software Update while the installation runs: the row is its bar. */
        ("update_installing", Box::new(|ui| {
            ui.set_notes_open(false);
            ui.set_settings_open(true); ui.set_details_active(false);
            ui.set_settings_selected_index(7); ui.set_settings_view(63); ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 732).into()); ui.set_gen_select(true); ui.set_gen_split(0); ui.set_gen_split2(0);
            let mut rows: Vec<GenRow> = gen(&[("Version", "0.5 • 3ddd1b61d1b1", "", false, -1), (&s(ui, 985), &s(ui, 988), &s(ui, 989), true, -1),
                (&s(ui, 992), "", &s(ui, 993), false, 1), (&s(ui, 487), "nuubOS 0.6", "", false, -1),
                (&s(ui, 984), "42%", "", false, -1), (&s(ui, 1005), "", "", true, -1)]).iter().collect();
            rows[4].progress_shown = true; rows[4].progress = 0.42;
            ui.set_gen_rows(ModelRc::from(Rc::new(VecModel::from(rows))));
        })),
        /* Settings → System → Storage (storageui.rs page 64), Backup and
         * Recovery (filesui.rs pages 62 and 28, rows from storageui.rs),
         * Backup Content 59. */
        ("storage", Box::new(|ui| {
            ui.set_safe_screen_open(false); ui.set_recovery_notice("".into());
            ui.set_notes_open(false); ui.set_op_screen_open(false);
            ui.set_settings_open(true); ui.set_details_active(false);
            ui.set_settings_selected_index(7); ui.set_settings_view(64); ui.set_gen_index(2); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 19).to_uppercase().into()); ui.set_gen_select(true);
            ui.set_gen_split(0); ui.set_gen_split2(0);
            ui.set_gen_rows(gen(&[
                (&s(ui, 912), &s(ui, 914).replace("{0}", "41.1 GB").replace("{1}", "60.2 GB"), &s(ui, 913), false, -1),
                (&s(ui, 64), &s(ui, 914).replace("{0}", "214.3 GB").replace("{1}", "255.8 GB"), "SANDISK", false, -1),
                (&s(ui, 924), "", "", false, -1),
                (&s(ui, 926), "", &s(ui, 927), false, -1),
                (&s(ui, 928), "", &s(ui, 929), false, -1),
                (&s(ui, 1435), &s(ui, 54), &s(ui, 1439), true, -1),
                (&s(ui, 625), "", "", true, -1)]));
        })),
        ("storage_format_armed", Box::new(|ui| {
            ui.set_gen_index(4); ui.set_gen_scroll(0);
            let rows = ui.get_gen_rows();
            if let Some(mut r) = rows.row_data(4) { r.armed = true; r.detail = s(ui, 930).into(); rows.set_row_data(4, r); }
        })),
        ("storage_empty", Box::new(|ui| {
            ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_rows(gen(&[
                (&s(ui, 912), &s(ui, 914).replace("{0}", "41.1 GB").replace("{1}", "60.2 GB"), &s(ui, 913), false, -1),
                (&s(ui, 64), &s(ui, 916), "", false, -1),
                (&s(ui, 625), "", "", true, -1)]));
        })),
        /* Data on SD2 (storageui.rs page 75, GitHub #24). */
        ("storage_data", Box::new(|ui| {
            ui.set_settings_open(true); ui.set_details_active(false); ui.set_settings_selected_index(7);
            ui.set_gen_select(true); ui.set_gen_split(0); ui.set_gen_split2(0);
            ui.set_settings_view(75); ui.set_gen_index(2); ui.set_gen_scroll(0);
            ui.set_gen_section(s(ui, 1435).to_uppercase().into());
            ui.set_gen_rows(gen(&[
                (&s(ui, 576), &s(ui, 912), "", false, -1), (&s(ui, 947), &s(ui, 64), "", false, -1),
                (&s(ui, 948), &s(ui, 64), "", false, -1), (&s(ui, 951), &s(ui, 912), "", false, -1),
                (&s(ui, 953), &s(ui, 912), &s(ui, 954), false, -1)]));
        })),
        ("storage_data_moving", Box::new(|ui| {
            let rows = ui.get_gen_rows();
            for i in 0..rows.row_count() {
                if let Some(mut r) = rows.row_data(i) { r.enabled = false; rows.set_row_data(i, r); }
            }
            if let Some(mut r) = rows.row_data(4) {
                r.value = s(ui, 1436).into(); r.progress_shown = true; r.progress = 0.37; rows.set_row_data(4, r);
            }
        })),
        ("storage_data_offline", Box::new(|ui| {
            ui.set_gen_rows(gen(&[
                (&s(ui, 576), &s(ui, 912), "", false, -1), (&s(ui, 947), &s(ui, 64), &s(ui, 1437), false, -1),
                (&s(ui, 948), &s(ui, 64), &s(ui, 1437), false, -1), (&s(ui, 951), &s(ui, 912), "", false, -1),
                (&s(ui, 953), &s(ui, 912), &s(ui, 954), false, -1)]));
            ui.set_gen_notice(s(ui, 1438).replace("{0}", "3").into());
        })),
        ("storage_data_forget", Box::new(|ui| {
            ui.set_gen_notice("".into());
            ui.set_settings_choice_open(true); ui.set_settings_choice_title(s(ui, 1440).into());
            let o = vec![SettingsChoiceEntry { value: "forget".into(), label: s(ui, 1441).into() },
                SettingsChoiceEntry { value: "cancel".into(), label: s(ui, 619).into() }];
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(1);
        })),
        /* Backup (filesui.rs page 62): the console backup only (storageui.rs). */
        ("backup", Box::new(|ui| {
            ui.set_settings_choice_open(false);
            ui.set_settings_view(62); ui.set_gen_index(1); ui.set_gen_scroll(0);
            ui.set_gen_scopes(scopes(&[s(ui, 313)]));
            ui.set_gen_section(s(ui, 1024).into());
            ui.set_gen_split(0); ui.set_gen_split2(0);
            ui.set_gen_rows(gen(&[
                (&s(ui, 69), "", &s(ui, 933).replace("{0}", &s(ui, 402)), false, 1),
                (&s(ui, 1015), &s(ui, 64), "", true, -1),
                (&s(ui, 936), &s(ui, 937), "", true, -1),
                (&s(ui, 88), "", "", false, -1)]));
        })),
        ("backup_sd1", Box::new(|ui| {
            ui.set_gen_rows(gen(&[
                (&s(ui, 69), "", &s(ui, 933).replace("{0}", &s(ui, 402)), false, 1),
                (&s(ui, 1015), &s(ui, 912), &s(ui, 1022), true, -1),
                (&s(ui, 936), &s(ui, 937), "", true, -1),
                (&s(ui, 88), "", "", false, -1)]));
        })),
        ("backup_dest", Box::new(|ui| {
            ui.set_settings_choice_open(true); ui.set_settings_choice_title(s(ui, 1015).into());
            let o: Vec<SettingsChoiceEntry> = [(64, "sd2"), (912, "sd1"), (1016, "usb")].iter()
                .map(|(i, v)| SettingsChoiceEntry { value: (*v).into(), label: s(ui, *i).into() }).collect();
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(1);
        })),
        /* Recovery (filesui.rs page 28): RESTORE (storageui.rs) | REPAIR &
         * RESET (main.rs recovery_rows). */
        ("recovery", Box::new(|ui| {
            ui.set_settings_choice_open(false);
            ui.set_settings_view(28); ui.set_gen_index(0); ui.set_gen_scroll(0);
            ui.set_gen_scopes(scopes(&[s(ui, 313), s(ui, 313)]));
            ui.set_gen_section(s(ui, 1014).into());
            ui.set_gen_split(1); ui.set_gen_split_label(s(ui, 983).into()); ui.set_gen_split2(0);
            ui.set_gen_rows(gen(&[
                (&s(ui, 1017), "", &s(ui, 1020), true, -1),
                (&s(ui, 505), "", &s(ui, 512), false, -1),
                (&s(ui, 508), "", &s(ui, 513), false, -1),
                (&s(ui, 1396), "", &s(ui, 1397), false, -1),
                (&s(ui, 510), "", &s(ui, 514), false, -1),
                (&s(ui, 511), "", &s(ui, 515), false, -1)]));
        })),
        ("recovery_retroarch", Box::new(|ui| {
            ui.set_gen_index(3); ui.set_gen_scroll(1);
            let rows = ui.get_gen_rows();
            if let Some(mut r) = rows.row_data(3) { r.armed = true; r.detail = s(ui, 191).into(); rows.set_row_data(3, r); }
        })),
        ("recovery_scope", Box::new(|ui| {
            ui.set_settings_choice_open(true); ui.set_settings_choice_title(s(ui, 1019).into());
            let o = vec![SettingsChoiceEntry { value: "all".into(), label: s(ui, 1018).into() },
                SettingsChoiceEntry { value: "a".into(), label: "Player 1".into() },
                SettingsChoiceEntry { value: "b".into(), label: "Player 2".into() }];
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(0);
        })),
        ("recovery_reset_armed", Box::new(|ui| {
            ui.set_settings_choice_open(false);
            ui.set_gen_index(5); ui.set_gen_scroll(2);
            let rows = ui.get_gen_rows();
            if let Some(mut r) = rows.row_data(5) { r.armed = true; r.detail = s(ui, 517).into(); rows.set_row_data(5, r); }
        })),
        ("recovery_none", Box::new(|ui| {
            ui.set_gen_index(1); ui.set_gen_scroll(0);
            let mut rows: Vec<GenRow> = gen(&[
                (&s(ui, 634), "", "", false, -1),
                (&s(ui, 505), "", &s(ui, 512), false, -1),
                (&s(ui, 508), "", &s(ui, 513), false, -1),
                (&s(ui, 510), "", &s(ui, 514), false, -1),
                (&s(ui, 511), "", &s(ui, 515), false, -1)]).iter().collect();
            rows[0].enabled = false;
            ui.set_gen_rows(ModelRc::from(Rc::new(VecModel::from(rows))));
        })),
        ("storage_content", Box::new(|ui| {
            ui.set_gen_select_label("".into()); ui.set_settings_north_hint("".into()); ui.set_gen_scopes(scopes(&[]));
            ui.set_settings_view(59); ui.set_gen_index(6); ui.set_gen_scroll(0); ui.set_gen_split(0); ui.set_gen_split2(0);
            ui.set_gen_section(s(ui, 936).to_uppercase().into());
            ui.set_gen_rows(gen(&[
                (&s(ui, 945), "", &s(ui, 946), false, 1),
                (&s(ui, 947), "", "", false, 1), (&s(ui, 948), "", "", false, 1),
                (&s(ui, 949), "", &s(ui, 950), false, 1), (&s(ui, 951), "", "", false, 1),
                (&s(ui, 576), "", "", false, 1), (&s(ui, 953), "", &s(ui, 954), false, 0)]));
        })),
        ("storage_prompt", Box::new(|ui| {
            ui.set_settings_view(64); ui.set_gen_index(0); ui.set_gen_split(0);
            ui.set_gen_rows(gen(&[
                (&s(ui, 912), &s(ui, 914).replace("{0}", "41.1 GB").replace("{1}", "60.2 GB"), &s(ui, 913), false, -1),
                (&s(ui, 64), &s(ui, 914).replace("{0}", "63.8 GB").replace("{1}", "63.9 GB"), "SD64", false, -1),
                (&s(ui, 924), "", "", false, -1), (&s(ui, 926), "", &s(ui, 927), false, -1),
                (&s(ui, 928), "", &s(ui, 929), false, -1), (&s(ui, 625), "", "", true, -1)]));
            ui.set_settings_choice_open(true);
            ui.set_settings_choice_title(format!("{} • SD64", s(ui, 955)).into());
            let o = vec![SettingsChoiceEntry { value: "prepare".into(), label: s(ui, 926).into() },
                SettingsChoiceEntry { value: "keep".into(), label: s(ui, 956).into() }];
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(0);
        })),
        ("dropdown", Box::new(|ui| {
            ui.set_settings_choice_open(false);
            ui.set_safe_screen_open(false); ui.set_recovery_notice("".into());
            ui.set_settings_view(19); ui.set_settings_choice_open(true); ui.set_settings_choice_title("Sleep After".into());
            let o: Vec<SettingsChoiceEntry> = ["Off","1 min","2 min","5 min","10 min","15 min","30 min","60 min"].iter().map(|s| SettingsChoiceEntry{ value: (*s).into(), label: (*s).into() }).collect();
            ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(2);
        })),
    ];
    /* Controller Mapping as built by nuubui-home apply_mapping_rows():
     * 17 buttons, sticks with their deadzones, Restore Default Mapping. */
    let st = strings();
    let tr = |i: usize| st.row_data(i).unwrap_or_default();
    let mut rows: Vec<ControllerMappingEntry> = (337..354)
        .map(|i| ControllerMappingEntry { control: "".into(), kind: 0, label: tr(i), value: tr(i), customized: false })
        .collect();
    rows[10].value = tr(359).replace("{0}", "Z").into();
    for (label, value, kind, control) in [
        (tr(354), tr(359).replace("{0}", "X"), 1, ""),
        (tr(355), tr(359).replace("{0}", "Y"), 1, ""),
        (tr(123), "".into(), 2, "left_deadzone"),
        (tr(356), tr(361).to_string(), 1, ""),
        (tr(357), format!("{}  •  {}", tr(359).replace("{0}", "RY"), tr(360)), 1, ""),
        (tr(124), "".into(), 2, "right_deadzone"),
        (tr(365), "".into(), 3, ""),
    ] {
        rows.push(ControllerMappingEntry { control: control.into(), kind, label, value: value.into(), customized: false });
    }
    ui.set_controller_mapping(ModelRc::from(Rc::new(VecModel::from(rows))));
    scenes.push(("mapping", Box::new(|ui| {
        ui.set_settings_selected_index(2); ui.set_settings_view(15);
        ui.set_controller_mapping_index(1); ui.set_controller_mapping_scroll_offset(0);
    })));
    scenes.push(("mapping_sticks", Box::new(|ui| {
        ui.set_settings_view(15); ui.set_controller_mapping_index(21);
        ui.set_controller_mapping_scroll_offset(18);
    })));
    scenes.push(("mapping_capture", Box::new(|ui| {
        ui.set_settings_view(15); ui.set_controller_mapping_index(18);
        ui.set_controller_mapping_scroll_offset(14);
        ui.set_controller_remap_prompt(ui.get_i18n_strings().row_data(364).unwrap_or_default());
        ui.set_controller_remap_waiting(true);
    })));
    scenes.push(("tester", Box::new(|ui| {
        ui.set_controller_remap_waiting(false);
        ui.set_settings_view(14);
        ui.set_tester_face_east(true); ui.set_tester_dpad_left(true); ui.set_tester_l1(true);
        ui.set_tester_left_trigger(40); ui.set_tester_left_x(70); ui.set_tester_left_y(-50);
        ui.set_tester_r3(true); ui.set_tester_hotkey(true);
        ui.set_tester_action("Face East  •  Button BTN_EAST".into());
    })));
    scenes.push(("user_picker", Box::new(|ui| {
        ui.set_controller_remap_waiting(false);
        ui.set_tester_face_east(false); ui.set_tester_dpad_left(false); ui.set_tester_l1(false);
        ui.set_tester_left_trigger(0); ui.set_tester_left_x(0); ui.set_tester_left_y(0);
        ui.set_tester_r3(false); ui.set_tester_hotkey(false);
        ui.set_settings_open(false);
        let users: Vec<UserProfileEntry> = [("Player 1", 2), ("Player 2", 6), ("Guest", 11)].iter().enumerate().map(|(i, (n, a))| UserProfileEntry {
            id: format!("u{i}").into(), name: (*n).into(), avatar_spec: format!("builtin:{a:02}").into(), avatar_path: "".into(),
            avatar: slint::Image::load_from_path(std::path::Path::new(
                &format!("/workspace/package/nuubos/nuubos-users/src/avatars/{a:02}.png"))).unwrap_or_default(),
            active: i == 0, default_user: i == 0 }).collect();
        ui.set_users(ModelRc::from(Rc::new(VecModel::from(users))));
        ui.set_user_picker_index(1);
        ui.set_user_picker_open(true);
    })));
    /* Initial setup (OOB): Language/Ready full-screen, steps in the shell. */
    scenes.push(("oob_language", Box::new(|ui| {
        ui.set_user_picker_open(false);
        ui.set_settings_open(true); ui.set_oob_active(true); ui.set_oob_step(0); ui.set_settings_view(30);
    })));
    scenes.push(("oob_buttons", Box::new(|ui| { ui.set_oob_step(1); })));
    scenes.push(("oob_datetime", Box::new(|ui| {
        ui.set_oob_step(2); ui.set_settings_view(30); ui.set_oob_index(1); ui.set_automatic_time(false);
    })));
    /* Manual Date & Time picker (datetime.rs), focus on Month. */
    scenes.push(("datetime_picker", Box::new(|ui| {
        let s = ui.get_i18n_strings();
        let t = |i: usize| s.row_data(i).unwrap_or_default();
        let f = |l: usize, a: SharedString, v: SharedString, b: SharedString| DateTimeField { label: t(l), above: a, value: v, below: b };
        ui.set_datetime_fields(ModelRc::new(Rc::new(VecModel::from(vec![
            f(894, "11".into(), "10".into(), "09".into()),
            f(895, t(885), t(884), t(883)),
            f(896, "2027".into(), "2026".into(), "2025".into()),
            f(897, "15".into(), "14".into(), "13".into()),
            f(898, "33".into(), "32".into(), "31".into()),
        ]))));
        ui.set_datetime_preview(format!("{} 10 {} 2026", t(892), t(884)).into());
        ui.set_datetime_field_index(1);
        ui.set_datetime_picker_open(true);
    })));
    scenes.push(("oob_wifi", Box::new(|ui| {
        ui.set_datetime_picker_open(false);
        ui.set_oob_step(3); ui.set_settings_view(31); ui.set_oob_index(2); ui.set_connectivity_wifi_active(false);
    })));
    scenes.push(("oob_users_no_wifi", Box::new(|ui| {
        ui.set_wifi_fitted(false); ui.set_oob_step(4); ui.set_settings_view(32);
    })));
    scenes.push(("oob_users", Box::new(|ui| {
        ui.set_wifi_fitted(true);
        ui.set_oob_step(4); ui.set_settings_view(32); ui.set_user_count(3); ui.set_user_login_mode("default".into());
        ui.set_default_user_name("Player 1".into()); ui.set_oob_index(5); ui.set_oob_scroll(0);
    })));
    scenes.push(("oob_users_one", Box::new(|ui| {
        let users: Vec<UserProfileEntry> = vec![UserProfileEntry { id: "u0".into(), name: "Player 1".into(), avatar_spec: "".into(),
            avatar_path: "".into(), avatar: Default::default(), active: false, default_user: true }];
        ui.set_users(ModelRc::from(Rc::new(VecModel::from(users))));
        ui.set_user_count(1); ui.set_oob_index(1);
    })));
    /* Avatar picker over the Users step: the shipped built-in avatars. */
    scenes.push(("oob_avatar_picker", Box::new(|ui| {
        let choices: Vec<AvatarChoiceEntry> = (1..=20).map(|n| AvatarChoiceEntry {
            spec: format!("builtin:{n:02}").into(), label: format!("Avatar {n}").into(), path: "".into(),
            avatar: slint::Image::load_from_path(std::path::Path::new(
                &format!("/workspace/package/nuubos/nuubos-users/src/avatars/{n:02}.png"))).unwrap_or_default(),
        }).collect();
        ui.set_avatar_choices(ModelRc::from(Rc::new(VecModel::from(choices))));
        ui.set_profile_edit_user_id("u0".into());
        ui.set_current_user_avatar(ui.get_avatar_choices().row_data(9).map(|a| a.avatar).unwrap_or_default());
        ui.set_current_user_avatar_available(true);
        ui.set_avatar_picker_index(5); ui.set_avatar_picker_scroll(0); ui.set_avatar_picker_open(true);
    })));
    scenes.push(("oob_ready", Box::new(|ui| { ui.set_avatar_picker_open(false); ui.set_oob_step(5); })));
    /* Moonlight (EPIC-025): the Settings shell with the PCs rail. */
    fn ml_host(id: &str, name: &str, address: &str, paired: bool, online: &str, probing: bool) -> MoonlightHostEntry {
        MoonlightHostEntry { id: id.into(), name: name.into(), address: address.into(), paired, online: online.into(), probing, wol: false, waking: false }
    }
    fn ml_hosts() -> ModelRc<MoonlightHostEntry> {
        ModelRc::from(Rc::new(VecModel::from(vec![
            ml_host("a", "GAMING-PC", "192.168.1.20", true, "online", false),
            ml_host("b", "Living Room Desktop With A Long Name", "192.168.1.31", false, "unknown", true),
        ])))
    }
    scenes.push(("moonlight_hosts", Box::new(|ui| {
        ui.set_oob_active(false);
        ui.set_settings_open(true); ui.set_moonlight_active(true); ui.set_settings_view(40);
        ui.set_moonlight_hosts(ml_hosts()); ui.set_moonlight_discovering(true);
        ui.set_moonlight_index(0); ui.set_moonlight_scroll(0);
    })));
    scenes.push(("moonlight_empty", Box::new(|ui| {
        ui.set_moonlight_hosts(ModelRc::from(Rc::new(VecModel::<MoonlightHostEntry>::default())));
        ui.set_moonlight_discovering(false); ui.set_moonlight_index(1);
    })));
    scenes.push(("moonlight_pairing", Box::new(|ui| {
        ui.set_moonlight_hosts(ml_hosts());
        ui.set_moonlight_host(ml_host("b", "Living Room Desktop", "192.168.1.31", false, "online", false));
        ui.set_settings_view(41); ui.set_moonlight_index(0); ui.set_moonlight_pairing_pin("4821".into());
    })));
    scenes.push(("moonlight_apps", Box::new(|ui| {
        ui.set_moonlight_pairing_pin("".into());
        ui.set_moonlight_host(ml_host("a", "GAMING-PC", "192.168.1.20", true, "online", false));
        let apps: Vec<SharedString> = ["Desktop", "Steam Big Picture", "Cyberpunk 2077", "Elden Ring", "Hades II", "Forza Horizon 5", "Baldur's Gate 3"]
            .iter().map(|a| SharedString::from(*a)).collect();
        ui.set_moonlight_apps(ModelRc::from(Rc::new(VecModel::from(apps))));
        ui.set_moonlight_apps_state("ready".into()); ui.set_moonlight_index(1);
    })));
    scenes.push(("moonlight_apps_loading", Box::new(|ui| {
        ui.set_moonlight_apps(ModelRc::from(Rc::new(VecModel::<SharedString>::default())));
        ui.set_moonlight_apps_state("loading".into()); ui.set_moonlight_index(0);
    })));
    scenes.push(("moonlight_settings", Box::new(|ui| {
        ui.set_settings_view(42); ui.set_moonlight_index(2);
        let s = ui.get_i18n_strings();
        ui.set_moonlight_resolution_label(s.row_data(122).unwrap_or_default());
        ui.set_moonlight_fps_label(s.row_data(460).unwrap_or_default().replace("{0}", "60").into());
        ui.set_moonlight_codec_label("H.264".into());
        ui.set_moonlight_bitrate_label(s.row_data(461).unwrap_or_default().replace("{0}", "20").into());
        ui.set_moonlight_bitrate_fraction(20000.0 / 150000.0);
        ui.set_moonlight_audio_label(s.row_data(860).unwrap_or_default());
    })));
    scenes.push(("moonlight_settings_pc", Box::new(|ui| { ui.set_moonlight_index(7); ui.set_moonlight_scroll(4); })));
    /* Steam Link page (settings-view 45, EPIC-026). */
    scenes.push(("steamlink_absent", Box::new(|ui| {
        ui.set_moonlight_active(false);
        ui.set_steamlink_active(true);
        ui.set_settings_view(45);
        ui.set_steamlink_state("absent".into());
        ui.set_steamlink_download_detail("".into());
        ui.set_steamlink_index(0);
    })));
    scenes.push(("steamlink_downloading", Box::new(|ui| {
        ui.set_steamlink_state("installing".into());
        ui.set_steamlink_progress_label("42%".into());
    })));
    scenes.push(("steamlink_installed", Box::new(|ui| {
        let s = strings();
        ui.set_steamlink_state("installed".into());
        ui.set_steamlink_version_label(format!("{} 1.3.32.316", s.row_data(485).unwrap_or_default()).into());
        ui.set_steamlink_update_title(s.row_data(487).unwrap_or_default());
        ui.set_steamlink_update_value(s.row_data(489).unwrap_or_default());
        ui.set_steamlink_index(1);
    })));
    scenes.push(("steamlink_remove", Box::new(|ui| {
        ui.set_steamlink_index(2);
        ui.set_steamlink_remove_confirm(true);
    })));
    /* Top bar with connected controllers (battery dots) and BT headphones. */
    scenes.push(("topbar_controllers_2", Box::new(|ui| {
        ui.set_moonlight_active(false);
        ui.set_steamlink_active(false);
        ui.set_oob_active(false);
        ui.set_settings_open(false);
        ui.set_audio_bluetooth_available(true);
        ui.set_topbar_controllers(ModelRc::from(Rc::new(VecModel::from(vec![
            TopbarController { player: 1, battery: 38 },
            TopbarController { player: 2, battery: -1 },
        ]))));
    })));
    scenes.push(("topbar_controllers_8", Box::new(|ui| {
        let batteries = [85, 38, 12, -1, 64, 20, 5, 100];
        ui.set_topbar_controllers(ModelRc::from(Rc::new(VecModel::from(
            (0..8).map(|i| TopbarController { player: i + 1, battery: batteries[i as usize] })
                .collect::<Vec<_>>(),
        ))));
    })));
    /* Home carousels as built by nuubui-home library.rs (x-units are the
     * running sum of aspects). Covers are synthetic gradients. */
    /* Covers of free homebrew games (tools/ui-shot/covers, README there). */
    fn hbo(name: &str) -> Option<slint::Image> {
        slint::Image::load_from_path(std::path::Path::new(&format!("/shot/covers/{name}.png"))).ok()
    }
    fn cover(w: u32, h: u32, rgb: (u8, u8, u8)) -> slint::Image {
        let mut buf = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(w, h);
        for (i, p) in buf.make_mut_slice().iter_mut().enumerate() {
            let y = (i as u32 / w) as f32 / h as f32;
            let k = 1.0 - 0.6 * y;
            *p = slint::Rgba8Pixel { r: (rgb.0 as f32 * k) as u8, g: (rgb.1 as f32 * k) as u8, b: (rgb.2 as f32 * k) as u8, a: 255 };
        }
        slint::Image::from_rgba8(buf)
    }
    fn card(kind: i32, title: &str, detail: &str, system: &str, aspect: f32, accent: u32, img: Option<slint::Image>, available: bool, _unused: bool) -> HomeCard {
        HomeCard {
            key: title.into(), kind, title: title.into(), detail: detail.into(), system_name: system.into(),
            last_played: detail.split("  •  ").nth(1).unwrap_or("").into(),
            play_time: detail.split("  •  ").nth(2).map(|t| t.trim_start_matches("Played ")).unwrap_or("").into(),
            cover_path: "".into(), has_cover: img.is_some(), cover: img.unwrap_or_default(),
            /* A theme's one shape for every game card (library.rs game_card). */
            aspect: if kind == 0 { crate::themes::card_aspect().unwrap_or(aspect) } else { aspect }, x_units: 0.0,
            accent: slint::Color::from_rgb_u8((accent >> 16) as u8, (accent >> 8) as u8, accent as u8),
            available, focused: false, ..Default::default()
        }
    }
    /* Game tags on the cover (library.rs tag_label/tag_color). */
    fn tagged(mut c: HomeCard, t1: &str, c1: u32, t2: &str, c2: u32) -> HomeCard {
        let col = |v: u32| slint::Color::from_rgb_u8((v >> 16) as u8, (v >> 8) as u8, v as u8);
        c.tag1 = t1.into(); c.tag1_color = col(c1); c.tag2 = t2.into(); c.tag2_color = col(c2);
        c
    }
    fn units(mut v: Vec<HomeCard>) -> ModelRc<HomeCard> {
        let mut u = 0.0;
        for c in v.iter_mut() {
            c.title_word = c.title.split_whitespace().max_by_key(|w| w.chars().count()).unwrap_or("").into();
            c.x_units = u; u += c.aspect;
        }
        ModelRc::from(Rc::new(VecModel::from(v)))
    }
    let recent = units(vec![
        tagged(card(0, "Tobu Tobu Girl Deluxe", "Game Boy Color  •  Last played today  •  Played 2 h 05 min", "Game Boy Color", 1.11, 0x8b4fd8, hbo("tobu-tobu-girl-deluxe"), true, true),
            "Playing", 0x4f9cf9, "", 0),
        tagged(card(0, "µCity", "Game Boy Color  •  Last played yesterday", "Game Boy Color", 1.11, 0x8b4fd8, hbo("ucity"), true, false),
            "Completed", 0x3ec27a, "", 0),
        tagged(card(0, "Concentration Room", "Nintendo Entertainment System  •  Last played 3 days ago", "Nintendo Entertainment System", 1.29, 0xb03a2e, hbo("concentration-room"), true, false),
            "100%", 0xf2c94c, "", 0),
        card(0, "Libbet and the Magic Floor", "Game Boy  •  Last played 5 days ago", "Game Boy", 1.11, 0x6f7f5a, hbo("libbet"), true, false),
        tagged(card(0, "Thwaite", "Unavailable  •  Nintendo Entertainment System", "Nintendo Entertainment System", 1.14, 0xb03a2e, hbo("thwaite"), false, false),
            "Backlog", 0x8e9aaf, "", 0),
        card(0, "Tobu Tobu Girl", "Game Boy  •  Last played 12 days ago", "Game Boy", 1.11, 0x6f7f5a, hbo("tobu-tobu-girl"), true, true),
    ]);
    /* System icons as shipped by nuubos-library. */
    let icon = |id: &str| slint::Image::load_from_path(std::path::Path::new(
        &format!("/workspace/package/nuubos/nuubos-library/src/systems/{id}.png"))).ok();
    fn previews(mut c: HomeCard, imgs: Vec<slint::Image>) -> HomeCard {
        c.previews = imgs.len() as i32;
        let mut it = imgs.into_iter();
        c.p0 = it.next().unwrap_or_default(); c.p1 = it.next().unwrap_or_default();
        c.p2 = it.next().unwrap_or_default();
        c
    }
    let collections = units(vec![
        previews(card(2, "Homebrew Favorites", "7 games", "", 1.6, 0x2d3f66, None, true, false), vec![hbo("tobu-tobu-girl-deluxe").unwrap_or_default(), hbo("ucity").unwrap_or_default(), hbo("concentration-room").unwrap_or_default()]),
        card(2, "Couch Co-op", "3 games", "", 1.6, 0x2d3f66, None, true, false),
        card(1, "New Collection", "", "", 1.6, 0x2d3f66, None, true, false),
    ]);
    let hbi = |n: &str| hbo(n).unwrap_or_default();
    let shelf = units(vec![
        previews(card(3, "Game Boy Color", "2 games", "", 1.6, 0x8b4fd8, icon("gbc"), true, false), vec![hbi("tobu-tobu-girl-deluxe"), hbi("ucity")]),
        previews(card(3, "Game Boy", "2 games", "", 1.6, 0x6f7f5a, icon("gb"), true, false), vec![hbi("libbet"), hbi("tobu-tobu-girl")]),
        previews(card(3, "Nintendo Entertainment System", "10 games", "", 1.6, 0xb03a2e, icon("nes"), true, false), vec![hbi("concentration-room"), hbi("thwaite-title"), hbi("thwaite")]),
        card(3, "Mega Drive / Genesis", "1 game", "", 1.6, 0x1f4fa8, icon("megadrive"), true, false),
        card(3, "PICO-8", "3 games", "", 1.6, 0xff004d, None, true, false),
    ]);
    let apps = units(vec![
        card(4, "Moonlight", "", "", 1.0, 0x1a1d22, Some(cover(96, 96, (90, 160, 255))), true, false),
        card(4, "Steam Link", "", "", 1.0, 0x1a1d22, None, true, false),
        card(4, "Media Player", "", "", 1.0, 0x1a1d22, None, true, false),
    ]);
    let grid = units((0..7).map(|i| {
        let (t, sys, c, acc) = [("Tobu Tobu Girl Deluxe", "Game Boy Color", "tobu-tobu-girl-deluxe", 0x8b4fd8),
            ("Concentration Room", "Nintendo Entertainment System", "concentration-room", 0xb03a2e),
            ("µCity", "Game Boy Color", "ucity", 0x8b4fd8),
            ("Libbet and the Magic Floor", "Game Boy", "libbet", 0x6f7f5a),
            ("Thwaite", "Nintendo Entertainment System", "thwaite-title", 0xb03a2e),
            ("Tobu Tobu Girl", "Game Boy", "tobu-tobu-girl", 0x6f7f5a),
            ("Thwaite (Practice)", "Nintendo Entertainment System", "thwaite", 0xb03a2e)][i];
        /* The longest chip row (NES name, both play chips) on the focused card. */
        if i == 2 {
            return card(0, t, "Game Boy Color  •  Last played 3 days ago  •  Played 12 h 40 min", sys, 1.11, acc, hbo(c), true, true);
        }
        let card = card(0, t, &format!("{sys}  •  Never played"), sys, 1.11, acc, hbo(c), true, false);
        match i { 1 => tagged(card, "Completed", 0x3ec27a, "", 0), 3 => tagged(card, "Backlog", 0x8e9aaf, "", 0), _ => card }
    }).collect());
    let favorites_tile = previews(card(2, "Homebrew Favorites", "7 games", "", 1.6, 0x2d3f66, None, true, false),
        vec![hbi("tobu-tobu-girl-deluxe"), hbi("ucity"), hbi("concentration-room")]);
    /* Games copied but none played yet: the empty Recently Played card. */
    let (shelf_only, apps_only, collections_only) = (shelf.clone(), apps.clone(), collections.clone());
    let find_cards = recent.clone();
    scenes.push(("home_unplayed", Box::new(move |ui| {
        ui.set_topbar_controllers(ModelRc::default());
        ui.set_audio_bluetooth_available(false);
        ui.set_home_recent(ModelRc::default()); ui.set_home_systems(shelf_only.clone()); ui.set_home_collections(collections_only.clone()); ui.set_home_apps(apps_only.clone());
        ui.set_home_row(0); ui.set_home_empty_variant(2); ui.set_select_face_position(1);
    })));
    scenes.push(("home_recent", Box::new(move |ui| {
        ui.set_home_empty_variant(0);
        ui.set_home_recent(recent.clone()); ui.set_home_systems(shelf.clone()); ui.set_home_collections(collections.clone()); ui.set_home_apps(apps.clone());
        ui.set_home_row(0); ui.set_home_recent_index(0); ui.set_context_face_position(0); ui.set_select_face_position(1);
    })));
    scenes.push(("home_recent_end", Box::new(|ui| { ui.set_home_recent_index(5); })));
    /* "Everything is an element" (theming.md): Home without nuubOS's
     * bars, every piece placed by the theme: user, clock, Wi-Fi,
     * controllers, battery, the focused game's cover and texts, hints;
     * the rows without section titles and info panel. */
    scenes.push(("home_theme_elements", Box::new(|ui| {
        let mk = |kind: &str, x: f32, y: f32, w: f32, h: f32| ThemeEl {
            kind: kind.into(), page: "home".into(), id: kind.into(), x, y, w, h, front: true,
            ink: slint::Color::from_rgb_u8(0xff, 0xff, 0xff), size: 16.0, ..Default::default() };
        let mut name = mk("text", 250.0, 300.0, 370.0, 30.0); name.bind = "game.name".into(); name.size = 24.0; name.weight = 700;
        let mut sys = mk("text", 250.0, 334.0, 370.0, 24.0); sys.bind = "game.system".into();
        let mut last = mk("text", 250.0, 360.0, 370.0, 24.0); last.bind = "game.last_played".into();
        let mut clock = mk("clock", 270.0, 8.0, 100.0, 34.0); clock.align = 1; clock.size = 20.0;
        let mut pct = mk("battery_percent", 520.0, 8.0, 60.0, 34.0); pct.align = 2;
        let mut cover = mk("cover", 20.0, 290.0, 210.0, 140.0); cover.radius = 12.0; cover.front = false;
        let mut hints = vec![];
        for (i, b) in ["confirm", "details", "back", "settings"].iter().enumerate() {
            let mut hn = mk("hint", 20.0 + i as f32 * 150.0, 440.0, 140.0, 34.0); hn.bind = (*b).into(); hn.id = format!("hint-{b}").into();
            hints.push(hn);
        }
        let mut els = vec![
            ThemeEl { kind: "rect".into(), page: "home".into(), x: 0.0, y: 280.0, w: 640.0, h: 200.0,
                      fill: slint::Color::from_argb_u8(0xc0, 0x10, 0x12, 0x20), ..Default::default() },
            cover, mk("user", 16.0, 8.0, 220.0, 34.0), clock, mk("wifi", 470.0, 8.0, 40.0, 34.0),
            mk("controllers", 400.0, 8.0, 60.0, 34.0), mk("battery", 580.0, 8.0, 44.0, 34.0), pct, name, sys, last];
        els.extend(hints);
        ui.set_theme_home(ModelRc::from(Rc::new(VecModel::from(els))));
        ui.set_theme_rows_x(0.0); ui.set_theme_rows_y(50.0); ui.set_theme_rows_w(640.0); ui.set_theme_rows_h(230.0);
        ui.set_theme_rows_set(true); ui.set_theme_rows_id("rows".into());
        ui.set_theme_rows_info(false); ui.set_theme_rows_titles(false); ui.set_theme_bars_home(true);
    })));
    /* The Home engine (theming.md "Home engine"): the theme's own lists,
     * three very different Homes from the same parts. */
    fn tel(kind: &str, bind: &str, x: f32, y: f32, w: f32, h: f32) -> ThemeEl {
        ThemeEl { kind: kind.into(), bind: bind.into(), x, y, w, h, size: 15.0, id: format!("{kind}-{bind}").into(),
                  ink: slint::Color::from_rgb_u8(0xff, 0xff, 0xff), ..Default::default() }
    }
    fn spec(id: &str, bind: &str, layout: i32, r: (f32, f32, f32, f32)) -> themelists::ListSpec {
        themelists::ListSpec { id: id.into(), bind: bind.into(), layout, x: r.0, y: r.1, w: r.2, h: r.3,
                               gap: 12.0, scale: 1.0, ring: true, covers: true, ..Default::default() }
    }
    scenes.push(("home_engine_wheel", Box::new(|ui| {
        ui.set_theme_home(ModelRc::default()); ui.set_theme_bars_home(false);
        let mut wheel = spec("systems", "systems", themelists::WHEEL, (0.0, 50.0, 250.0, 378.0));
        wheel.iw = 200.0; wheel.ih = 60.0; wheel.scale = 1.1;
        let mut games = spec("games", "games", themelists::GRID, (260.0, 60.0, 370.0, 360.0));
        games.scope = "follow:systems".into(); games.cols = 3; games.iw = 110.0; games.ih = 160.0;
        let mut title = tel("text", "item.title", 0.0, 132.0, 110.0, 26.0); title.size = 12.0; title.align = 1;
        let mut band = tel("rect", "", 0.0, 130.0, 110.0, 30.0);
        band.fill = slint::Color::from_argb_u8(0xcc, 0x10, 0x10, 0x18); band.radius = 0.0;
        let mut cover = tel("cover", "", 0.0, 0.0, 110.0, 160.0); cover.radius = 10.0;
        games.tmpl = vec![cover, band, title];
        themelists::configure(ui, vec![wheel, games], 1.0);
    })));
    scenes.push(("home_engine_wheel_games", Box::new(|ui| {
        crate::themelists::move_focus(ui, "menu_right");
        crate::themelists::move_focus(ui, "menu_down");
    })));
    scenes.push(("home_engine_hero", Box::new(|ui| {
        let hero = spec("hero", "recent", themelists::HERO, (0.0, 0.0, 640.0, 330.0));
        let mut apps = spec("apps", "apps", themelists::CAROUSEL, (16.0, 340.0, 608.0, 130.0));
        apps.iw = 100.0; apps.ih = 110.0; apps.scale = 1.12;
        themelists::configure(ui, vec![hero, apps], 1.0);
    })));
    scenes.push(("home_engine_list", Box::new(|ui| {
        let mut list = spec("games", "recent", themelists::LIST, (20.0, 60.0, 300.0, 360.0));
        list.ih = 54.0; list.gap = 6.0; list.ring = false;
        let mut bg = tel("rect", "", 0.0, 0.0, 300.0, 54.0);
        bg.fill = slint::Color::from_argb_u8(0x30, 0xff, 0xff, 0xff); bg.radius = 27.0;
        let mut on = tel("rect", "", 0.0, 0.0, 300.0, 54.0);
        on.fill = slint::Color::from_rgb_u8(0xff, 0x7a, 0x2f); on.radius = 27.0; on.when = 1;
        let mut t = tel("text", "item.title", 22.0, 4.0, 260.0, 28.0); t.size = 17.0; t.weight = 700;
        let mut sub = tel("text", "item.system", 22.0, 28.0, 260.0, 22.0); sub.size = 12.0;
        list.tmpl = vec![bg, on, t, sub];
        let mut cover = tel("cover", "", 350.0, 70.0, 260.0, 300.0); cover.radius = 18.0; cover.page = "home".into();
        let mut name = tel("text", "game.name", 350.0, 380.0, 270.0, 30.0); name.size = 20.0; name.weight = 700; name.page = "home".into(); name.front = true;
        ui.set_theme_home(ModelRc::from(Rc::new(VecModel::from(vec![cover, name]))));
        themelists::configure(ui, vec![list], 1.0);
    })));
    scenes.push(("home_shelf", Box::new(|ui| {
        ui.set_theme_home(ModelRc::default()); ui.set_theme_rows_set(false); ui.set_theme_rows_id("".into());
        ui.set_theme_rows_info(true); ui.set_theme_rows_titles(true); ui.set_theme_bars_home(false);
        themelists::configure(ui, vec![], 1.0);
        ui.set_home_row(1); ui.set_home_systems_index(0);
    })));
    scenes.push(("home_collections", Box::new(|ui| { ui.set_home_row(2); ui.set_home_collections_index(0); })));
    scenes.push(("home_collections_new", Box::new(|ui| { ui.set_home_collections_index(2); })));
    scenes.push(("home_sheet", Box::new(|ui| {
        ui.set_home_row(0);
        ui.set_home_sheet_title("Add to Collection • Tobu Tobu Girl Deluxe".into());
        ui.set_home_sheet_items(ModelRc::from(Rc::new(VecModel::from(vec![
            HomeSheetItem { label: "RPG Classics".into(), detail: "".into(), check: 1, armed: false },
            HomeSheetItem { label: "Couch Co-op".into(), detail: "".into(), check: 0, armed: false },
            HomeSheetItem { label: "New Collection".into(), detail: "".into(), check: -1, armed: false },
        ]))));
        ui.set_home_sheet_index(1); ui.set_home_sheet_open(true);
    })));
    scenes.push(("start_game", Box::new(|ui| {
        ui.set_home_sheet_open(false);
        ui.set_start_sheet_title("Tobu Tobu Girl Deluxe".into()); ui.set_start_sheet_system(format!("Game Boy Color  •  {}", s(ui, 1643).replace("{0}", &format!("{} 21:40", s(ui, 403)))).into());
        ui.set_start_sheet_cover(art(72, 96, (40, 90, 200), (120, 40, 160), true)); ui.set_start_sheet_has_cover(true);
        let saved = |t: &str| s(ui, 766).replace("{0}", t);
        /* Synthetic save pictures (no game art). */
        let pic = |a: (u8, u8, u8), b: (u8, u8, u8)| art(160, 144, a, b, true);
        let item = |label: String, when: &str, tile: &str, latest: bool, thumb: Option<slint::Image>| StartSheetItem {
            label: label.into(), detail: saved(when).into(), tile: tile.into(), short: when.replace(" • ", " ").into(), latest,
            deleting: false, has_thumb: thumb.is_some(), thumb: thumb.unwrap_or_default() };
        ui.set_start_sheet_items(ModelRc::from(Rc::new(VecModel::from(vec![
            item(s(ui, 423).replace("{0}", "3"), "today • 21:14", "3", true, Some(pic((60, 140, 220), (20, 40, 90)))),
            item(s(ui, 765), "today • 20:58", "", false, Some(pic((220, 120, 60), (90, 30, 40)))),
            /* Saved with another emulator. */
            item(s(ui, 423).replace("{0}", "2") + " • mGBA", "today • 20:40", "2", false, Some(pic((90, 200, 120), (20, 70, 50)))),
            item(s(ui, 423).replace("{0}", "1"), "yesterday • 18:02", "1", false, None),
            item(s(ui, 423).replace("{0}", "0"), "3 days ago • 22:31", "0", false, None),
        ]))));
        ui.set_start_sheet_index(0); ui.set_start_sheet_scroll(0); ui.set_start_sheet_open(true);
    })));
    scenes.push(("start_game_older", Box::new(|ui| {
        ui.set_start_sheet_index(4); ui.set_start_sheet_scroll(2);
    })));
    scenes.push(("start_game_fresh", Box::new(|ui| {
        ui.set_start_sheet_index(5); ui.set_start_sheet_scroll(3);
    })));
    scenes.push(("start_game_empty", Box::new(|ui| {
        ui.set_start_sheet_title("Tobu Tobu Girl Deluxe".into()); ui.set_start_sheet_system("Game Boy Color".into());
        ui.set_start_sheet_has_cover(false);
        ui.set_start_sheet_items(ModelRc::default());
        ui.set_start_sheet_index(0); ui.set_start_sheet_scroll(0); ui.set_start_sheet_open(true);
    })));
    scenes.push(("start_game_hardcore", Box::new(|ui| {
        ui.set_start_sheet_hardcore(true);
    })));
    scenes.push(("home_find", Box::new(move |ui| {
        ui.set_start_sheet_hardcore(false);
        ui.set_home_sheet_open(false);
        ui.set_start_sheet_open(false);
        ui.set_find_open(true); ui.set_find_zone(1); ui.set_find_query("mario".into());
        ui.set_find_chips(ModelRc::from(Rc::new(VecModel::from(vec![
            FindChip { label: "Game Boy Color".into(), active: true },
            FindChip { label: "Decade".into(), active: false },
            FindChip { label: "Genre".into(), active: false },
            FindChip { label: "Players".into(), active: false },
            FindChip { label: "Never Played Only".into(), active: false },
            FindChip { label: "Clear Filters".into(), active: false },
        ]))));
        ui.set_find_chip_index(1);
        ui.set_find_results(find_cards.clone()); ui.set_find_status("6 games".into());
    })));
    scenes.push(("home_find_results", Box::new(|ui| { ui.set_find_zone(2); ui.set_find_result_index(1); })));
    scenes.push(("home_find_surprise", Box::new(|ui| { ui.set_find_zone(3); ui.set_find_surprise_index(0); })));
    /* The one keyboard over Find a Game: same keys, same hints. */
    scenes.push(("keyboard_find", Box::new(|ui| {
        ui.set_find_zone(0); ui.set_settings_view(6);
        ui.set_keyboard_title(s(ui, 831).into()); ui.set_keyboard_input_kind("text".into());
        ui.set_keyboard_value("mario".into());
        ui.set_keyboard_shown_text("mario".into()); ui.set_keyboard_caret_prefix("mario".into());
    })));
    scenes.push(("home_apps", Box::new(|ui| { ui.set_settings_view(0); ui.set_find_open(false); ui.set_home_sheet_open(false); ui.set_home_row(3); ui.set_home_apps_index(0); ui.set_library_scanning(true); ui.set_library_scan_told(true); })));
    scenes.push(("home_apps_notice", Box::new(|ui| {
        ui.set_library_scanning(false); ui.set_library_scan_told(false);
        ui.set_home_notice(ui.get_i18n_strings().row_data(411).unwrap_or_default());
    })));
    scenes.push(("home_grid", Box::new(move |ui| {
        ui.set_library_scanning(false); ui.set_library_scan_told(false); ui.set_home_notice("".into());
        ui.set_library_card(favorites_tile.clone());
        ui.set_library_games(grid.clone()); ui.set_library_aspect(1.11); ui.set_library_title("Homebrew Favorites".into());
        ui.set_library_detail("7 games".into()); ui.set_library_index(2); ui.set_library_open(true);
        /* A collection grid by release year: West switches the order. */
        let s = ui.get_i18n_strings();
        ui.set_library_sort_hint(s.row_data(896).unwrap_or_default());
    })));
    scenes.push(("home_grid_scrolled", Box::new(|ui| { ui.set_library_index(6); })));
    /* Game View List (GitHub #48): titles left, the focused cover right. */
    scenes.push(("home_grid_list", Box::new(|ui| { ui.set_library_list(true); ui.set_library_index(3); })));
    scenes.push(("home_grid_list_end", Box::new(|ui| { ui.set_library_index(6); })));
    scenes.push(("home_notice", Box::new(|ui| {
        ui.set_library_list(false);
        ui.set_library_open(false); ui.set_home_row(0); ui.set_home_recent_index(1);
        ui.set_home_notice(ui.get_i18n_strings().row_data(411).unwrap_or_default());
    })));
    /* Last: a theme from the built-in set (EPIC-008) on the Home screen. */
    scenes.push(("theme_ember", Box::new(|ui| {
        ui.set_home_notice("".into());
        ui.set_library_open(false);
        ui.set_home_row(0);
        let t = ui.global::<Theme>();
        let c = |v: u32| slint::Color::from_rgb_u8((v >> 16) as u8, (v >> 8) as u8, v as u8);
        t.set_accent(c(0xff7a2f)); t.set_accent_light(c(0xffa36b)); t.set_accent_muted(c(0xd46a2e));
        t.set_accent_text(c(0xffe2cf)); t.set_focus_fill(c(0x3a2214)); t.set_text(c(0xf7f4f2));
        t.set_text_secondary(c(0xb3aaa4)); t.set_text_dim(c(0x988f89)); t.set_text_faint(c(0x857c76));
        t.set_background(c(0x100d0c)); t.set_surface(c(0x2b2522)); t.set_border(c(0x3b332f));
    })));
    /* The system keyboard follows the theme too. */
    scenes.push(("keyboard_ember", Box::new(|ui| {
        ui.set_battery_state("charging".into());
        ui.set_settings_open(true); ui.set_settings_selected_index(1); ui.set_settings_view(6);
    })));
    /* Application pages (apppage.rs fills them on the device). */
    fn entries(items: &[(&str, &str, &str, bool)]) -> ModelRc<AppEntry> {
        let v: Vec<AppEntry> = items.iter().map(|(t, d, v, g)| AppEntry {
            title: (*t).into(), detail: (*d).into(), value: (*v).into(), icon: if d.is_empty() { 0 } else { 18 },
            good: *g, caption: "".into(),
        }).collect();
        ModelRc::from(Rc::new(VecModel::from(v)))
    }
    fn captions(items: &[&str]) -> ModelRc<SharedString> {
        ModelRc::from(Rc::new(VecModel::from(items.iter().map(|c| SharedString::from(*c)).collect::<Vec<_>>())))
    }
    let app_icon = cover(96, 96, (90, 160, 255));
    let app_page = move |ui: &HomeWindow, kicker: &str, title: &str, meta: &str| {
        ui.set_details_active(false); ui.set_library_open(false);
        ui.set_settings_open(true);
        ui.set_app_page_icon(app_icon.clone()); ui.set_app_page_has_icon(true);
        ui.set_app_page_kicker(kicker.into()); ui.set_app_page_title(title.into()); ui.set_app_page_meta(meta.into());
        ui.set_app_page_pin("".into()); ui.set_app_page_progress(-1.0); ui.set_app_page_description("".into());
        ui.set_app_page_chips(chips(&[]));
    };
    let ap = app_page.clone();
    scenes.push(("moonlight_pcs", Box::new(move |ui| {
        ap(ui, "STREAM", "Moonlight", "");
        ui.set_moonlight_active(true); ui.set_settings_view(40); ui.set_moonlight_index(0);
        ui.set_app_page_entries(entries(&[("GAMING-PC", "192.168.5.20 • Paired", "Online", true),
            ("Office laptop", "192.168.5.31 • Not paired", "Offline", false)]));
        ui.set_app_page_actions(actions(&[(17, "Search for PCs".into(), false, false, false),
            (19, "Add PC by Address".into(), false, false, false), (3, "Stream Settings".into(), false, false, false)]));
        ui.set_app_page_captions(captions(&["", "PC address", "Automatic • 60 fps • H.264 • Automatic"]));
    })));
    scenes.push(("moonlight_actions", Box::new(|ui| { ui.set_moonlight_index(4); })));
    let ap = app_page.clone();
    scenes.push(("moonlight_pin", Box::new(move |ui| {
        ap(ui, "STREAM", "Office laptop", "192.168.5.31");
        ui.set_settings_view(41); ui.set_moonlight_index(0);
        ui.set_app_page_chips(chips(&[(13, "Not paired", true), (18, "Online", false)]));
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_pin("4831".into());
        ui.set_app_page_actions(actions(&[(7, "Cancel Pairing".into(), true, false, false), (10, "Remove PC".into(), false, false, false)]));
        ui.set_app_page_captions(captions(&["Waiting for the PC…", ""]));
    })));
    let ap = app_page.clone();
    scenes.push(("moonlight_wake", Box::new(move |ui| {
        ap(ui, "STREAM", "GAMING-PC", "192.168.5.20");
        ui.set_app_page_pin("".into());
        ui.set_settings_view(41); ui.set_moonlight_index(0);
        ui.set_app_page_chips(chips(&[(6, "Paired", false), (18, "Offline", true)]));
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_description("The PC could not be reached".into());
        ui.set_app_page_actions(actions(&[(34, "Wake PC".into(), true, false, false), (10, "Remove PC".into(), false, false, false)]));
        ui.set_app_page_captions(captions(&["Sends a Wake-on-LAN signal to the PC", ""]));
    })));
    let ap = app_page.clone();
    scenes.push(("steamlink_absent", Box::new(move |ui| {
        ap(ui, "STEAM LINK", "Steam Link", "");
        ui.set_moonlight_active(false); ui.set_steamlink_active(true); ui.set_settings_view(45); ui.set_steamlink_index(0);
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_description("Valve's application, about 35 MB. Downloading it means you accept the Steam Subscriber Agreement.".into());
        ui.set_app_page_actions(actions(&[(4, "Download Steam Link".into(), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    scenes.push(("steamlink_installing", Box::new(|ui| {
        ui.set_app_page_progress(0.42); ui.set_app_page_progress_label("Downloading Steam Link • 42%".into());
        ui.set_app_page_actions(actions(&[(7, "Press to cancel".into(), true, false, false)]));
    })));
    let ap = app_page.clone();
    scenes.push(("steamlink_installed", Box::new(move |ui| {
        ap(ui, "STEAM LINK", "Steam Link", "Version 1.3.9.300");
        ui.set_app_page_chips(chips(&[(6, "Up to date", false)]));
        ui.set_app_page_description("Choose and pair your PC in Steam Link".into());
        ui.set_app_page_actions(actions(&[(0, "Open Steam Link".into(), true, false, false),
            (5, "Check for Updates".into(), false, false, false), (10, "Remove Steam Link".into(), false, false, false)]));
        ui.set_app_page_captions(captions(&["Choose and pair your PC in Steam Link", "Version 1.3.9.300", ""]));
        ui.set_steamlink_index(1);
    })));
    /* PortMaster (EPIC-058, settings-view 74). */
    let ap = app_page.clone();
    scenes.push(("portmaster_installed", Box::new(move |ui| {
        ap(ui, "PORTMASTER", "PortMaster", &format!("{} 2026.06.23-0015", s(ui, 485)));
        ui.set_steamlink_active(false); ui.set_moonlight_active(false); ui.set_netplay_active(false);
        ui.set_portmaster_active(true); ui.set_settings_view(74); ui.set_gen_index(0); ui.set_gen_notice("".into());
        ui.set_app_page_chips(chips(&[(6, &s(ui, 489), false)]));
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_description(s(ui, 1367).into());
        ui.set_app_page_actions(actions(&[(0, s(ui, 1362), true, false, false), (5, s(ui, 487), false, false, false),
            (4, s(ui, 852), false, true, false), (27, s(ui, 1430), false, false, false), (4, s(ui, 1502), false, false, false),
            (10, s(ui, 1364), false, false, false)]));
        ui.set_app_page_captions(captions(&[&s(ui, 1363), "", &s(ui, 1368), &s(ui, 1431), &s(ui, 1504).replace("{0}", "74 MB"),
            &s(ui, 1365)]));
    })));
    /* Ports on SD2 (GitHub #21) focused. */
    scenes.push(("portmaster_location", Box::new(|ui| { ui.set_gen_index(3); })));
    /* 32-bit Support (docs/dev/ports-armhf.md): opened by a 32-bit port
     * launch without it, then downloading, then installed. */
    scenes.push(("portmaster_armhf", Box::new(|ui| {
        ui.set_gen_index(4); ui.set_gen_notice(s(ui, 1507).into());
    })));
    scenes.push(("portmaster_armhf_downloading", Box::new(|ui| {
        ui.set_gen_notice("".into()); ui.set_gen_index(0);
        ui.set_app_page_progress(0.58);
        ui.set_app_page_progress_label(format!("{} • 58%", s(ui, 1506)).into());
        ui.set_app_page_actions(actions(&[(7, s(ui, 482), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    scenes.push(("portmaster_armhf_installed", Box::new(|ui| {
        ui.set_app_page_progress(-1.0); ui.set_app_page_progress_label("".into());
        ui.set_app_page_actions(actions(&[(0, s(ui, 1362), true, false, false), (5, s(ui, 487), false, false, false),
            (4, s(ui, 852), false, true, false), (27, s(ui, 1430), false, false, false), (10, s(ui, 1503), false, false, false),
            (10, s(ui, 1364), false, false, false)]));
        ui.set_app_page_captions(captions(&[&s(ui, 1363), "", &s(ui, 1368), &s(ui, 1431), &s(ui, 1505), &s(ui, 1365)]));
        ui.set_gen_index(4);
    })));
    let ap = app_page.clone();
    scenes.push(("portmaster_absent", Box::new(move |ui| {
        ap(ui, "PORTMASTER", "PortMaster", "");
        ui.set_portmaster_active(true); ui.set_settings_view(74); ui.set_gen_index(0);
        ui.set_app_page_chips(chips(&[(13, &s(ui, 494), true)]));
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_description(s(ui, 1367).into());
        ui.set_app_page_actions(actions(&[(4, s(ui, 1359), true, false, false)]));
        ui.set_app_page_captions(captions(&[&s(ui, 494)]));
    })));
    /* Ports on SD2 being moved (GitHub #21). */
    scenes.push(("portmaster_moving", Box::new(|ui| {
        ui.set_app_page_chips(chips(&[]));
        ui.set_app_page_progress(0.37);
        ui.set_app_page_progress_label(format!("{} • 37%", s(ui, 1432)).into());
        ui.set_app_page_actions(actions(&[(7, s(ui, 482), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
        ui.set_gen_index(0);
    })));
    scenes.push(("portmaster_moved", Box::new(|ui| {
        ui.set_app_page_progress(-1.0); ui.set_app_page_progress_label("".into());
        ui.set_app_page_actions(actions(&[(0, s(ui, 1362), true, false, false), (5, s(ui, 487), false, false, false),
            (4, s(ui, 852), false, true, false), (27, s(ui, 1430), false, true, false), (4, s(ui, 1502), false, false, false),
            (10, s(ui, 1364), false, false, false)]));
        ui.set_app_page_captions(captions(&[&s(ui, 1363), "", &s(ui, 1368), &s(ui, 1433).replace("{0}", "2"),
            &s(ui, 1504).replace("{0}", "74 MB"), &s(ui, 1365)]));
        ui.set_gen_index(3);
    })));
    /* Ports on SD2 with the card out: Insert SD2. */
    scenes.push(("portmaster_sd2_out", Box::new(|ui| {
        ui.set_app_page_chips(chips(&[(13, &s(ui, 81), true)]));
        ui.set_app_page_actions(actions(&[(4, s(ui, 1359), true, false, false), (27, s(ui, 1430), false, true, false)]));
        ui.set_app_page_captions(captions(&["", &s(ui, 1431)]));
        ui.set_gen_index(1);
    })));
    scenes.push(("portmaster_leave", Box::new(|ui| {
        ui.set_portmaster_active(false);
    })));
    /* A third-party application the image downloads (KOReader, getappui.rs,
     * settings-view 74): absent, downloading, installed (Remove armed). */
    let ap = app_page.clone();
    scenes.push(("koreader_absent", Box::new(move |ui| {
        ap(ui, "KOREADER", "KOReader", "");
        ui.set_getapp_active(true); ui.set_settings_view(74); ui.set_gen_index(0); ui.set_gen_notice("".into());
        ui.set_app_page_chips(chips(&[]));
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_description(format!("{}\n{}", s(ui, 1591), s(ui, 1590)).into());
        ui.set_app_page_actions(actions(&[(4, s(ui, 1585).replace("{0}", "KOReader"), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    scenes.push(("koreader_downloading", Box::new(|ui| {
        ui.set_app_page_progress(0.42);
        ui.set_app_page_progress_label(format!("{} • 42%", s(ui, 1586).replace("{0}", "KOReader")).into());
        ui.set_app_page_actions(actions(&[(7, s(ui, 482), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    let ap = app_page.clone();
    scenes.push(("koreader_installed", Box::new(move |ui| {
        ap(ui, "KOREADER", "KOReader", &format!("{} 2026.07.1", s(ui, 485)));
        ui.set_app_page_progress(-1.0); ui.set_app_page_progress_label("".into());
        ui.set_app_page_chips(chips(&[(6, &s(ui, 489), false)]));
        ui.set_app_page_description(format!("{}\n{}", s(ui, 1591), s(ui, 1590)).into());
        ui.set_app_page_actions(actions(&[(0, s(ui, 1588).replace("{0}", "KOReader"), true, false, false),
            (5, s(ui, 487), false, false, false), (10, s(ui, 1589).replace("{0}", "KOReader"), false, false, false)]));
        ui.set_app_page_captions(captions(&[&s(ui, 1592), &format!("{} 2026.07.1", s(ui, 485)), &s(ui, 1593)]));
        ui.set_gen_index(0);
    })));
    scenes.push(("koreader_remove", Box::new(|ui| {
        ui.set_app_page_actions(actions(&[(0, s(ui, 1588).replace("{0}", "KOReader"), true, false, false),
            (5, s(ui, 487), false, false, false), (10, s(ui, 1589).replace("{0}", "KOReader"), false, false, true)]));
        ui.set_app_page_captions(captions(&[&s(ui, 1592), &format!("{} 2026.07.1", s(ui, 485)), &s(ui, 191)]));
        ui.set_gen_index(2);
    })));
    scenes.push(("koreader_leave", Box::new(|ui| {
        ui.set_getapp_active(false);
    })));
    let ap = app_page.clone();
    scenes.push(("netplay", Box::new(move |ui| {
        ap(ui, "NETPLAY", "Netplay", "");
        ui.set_steamlink_active(false); ui.set_moonlight_active(false);
        ui.set_netplay_active(true); ui.set_settings_view(72); ui.set_gen_index(0); ui.set_gen_notice("".into());
        ui.set_app_page_description(s(ui, 1262).into());
        let v: Vec<AppEntry> = vec![
            AppEntry { title: "Concentration Room".into(), detail: "Hosted by Player 2 • Nintendo Entertainment System".into(), value: s(ui, 1269).into(),
                icon: 11, good: true, caption: "Hosted by Player 2 • Nintendo Entertainment System • 192.168.5.40:55435".into() },
            AppEntry { title: "Super Tilt Bro.".into(), detail: "Hosted by Living Room PC".into(), value: s(ui, 1266).into(),
                icon: 11, good: false, caption: "".into() },
            AppEntry { title: "Bomberman '94".into(), detail: "Hosted by Bob • PC Engine".into(),
                value: s(ui, 1267).replace("{0}", "Beetle PCE").into(), icon: 11, good: false, caption: "".into() },
        ];
        ui.set_app_page_entries(ModelRc::from(Rc::new(VecModel::from(v))));
        ui.set_app_page_actions(actions(&[(17, s(ui, 1263), false, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    let ap = app_page.clone();
    scenes.push(("netplay_empty", Box::new(move |ui| {
        ap(ui, "NETPLAY", "Netplay", "");
        ui.set_netplay_active(true); ui.set_settings_view(72); ui.set_gen_index(0);
        ui.set_app_page_description(s(ui, 1265).into());
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_actions(actions(&[(17, s(ui, 1263), true, false, false)]));
        ui.set_app_page_captions(captions(&[""]));
    })));
    /* A direct network: found, opened here (its code), someone in it. */
    let ap = app_page.clone();
    scenes.push(("netplay_direct_found", Box::new(move |ui| {
        ap(ui, "NETPLAY", "Netplay", "");
        ui.set_netplay_active(true); ui.set_settings_view(72); ui.set_gen_index(0);
        let v: Vec<AppEntry> = vec![AppEntry { title: "nuubOS-0042".into(), detail: s(ui, 1624).into(), value: s(ui, 1269).into(),
            icon: 40, good: true, caption: s(ui, 1624).into() }];
        ui.set_app_page_entries(ModelRc::from(Rc::new(VecModel::from(v))));
        ui.set_app_page_actions(actions(&[(17, s(ui, 1263), false, false, false), (40, s(ui, 1625), false, false, false)]));
        ui.set_app_page_captions(captions(&["", &s(ui, 1628)]));
    })));
    let ap = app_page.clone();
    scenes.push(("netplay_direct_host", Box::new(move |ui| {
        ap(ui, "NETPLAY", "Netplay", &format!("{} • nuubOS-0042", s(ui, 1624)));
        ui.set_wifi_state("hotspot".into());
        ui.set_netplay_active(true); ui.set_settings_view(72); ui.set_gen_index(1);
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_pin("004 213".into());
        ui.set_app_page_pin_label(s(ui, 1629).replace("{0}", "nuubOS-0042").into());
        ui.set_app_page_actions(actions(&[(17, s(ui, 1263), true, false, false), (40, s(ui, 1626), true, false, false)]));
        ui.set_app_page_captions(captions(&["", &s(ui, 1640)]));
    })));
    let ap = app_page.clone();
    scenes.push(("netplay_direct_together", Box::new(move |ui| {
        ap(ui, "NETPLAY", "Netplay", &format!("{} • nuubOS-0042", s(ui, 1624)));
        ui.set_app_page_pin("".into());
        ui.set_netplay_active(true); ui.set_settings_view(72); ui.set_gen_index(0);
        ui.set_app_page_description(s(ui, 1638).into());
        ui.set_app_page_entries(entries(&[]));
        ui.set_app_page_actions(actions(&[(17, s(ui, 1263), true, false, false), (40, s(ui, 1627), true, false, false)]));
        ui.set_app_page_captions(captions(&["", &s(ui, 1640)]));
    })));
    scenes.push(("home_hotspot", Box::new(|ui| {
        ui.set_netplay_active(false); ui.set_settings_open(false); ui.set_settings_view(0);
    })));
    scenes.push(("app_page_done", Box::new(|ui| {
        ui.set_wifi_state("connected".into());
        ui.set_netplay_active(false);
        ui.set_steamlink_active(false); ui.set_moonlight_active(false); ui.set_settings_open(false); ui.set_settings_view(0);
    })));
    scenes.push(("launch", Box::new(|ui| {
        ui.set_library_open(false);
        ui.set_launch_title("Tobu Tobu Girl Deluxe".into());
        ui.set_launch_system("Game Boy Color".into());
        ui.set_launch_accent(slint::Color::from_rgb_u8(0x6b, 0x5b, 0xc4));
        ui.set_launch_cover(slint::Image::load_from_path(std::path::Path::new("/shot/covers/tobu-tobu-girl-deluxe.png")).unwrap_or_default());
        ui.set_launch_has_cover(true);
        ui.set_launch_busy(true);
        ui.set_launch_open(true);
    })));
    /* Wait for Sync After Sleep (2026-12-19): the loading screen waits for
     * the saves, countdown, Confirm plays now, Back cancels. */
    scenes.push(("launch_sync_wait", Box::new(|ui| {
        ui.set_launch_sync_left(7);
        ui.set_launch_sync_wait(true);
        ui.set_select_face_position(1); ui.set_back_face_position(2);
    })));
    scenes.push(("launch_closed", Box::new(|ui| {
        ui.set_launch_sync_wait(false);
        ui.set_select_face_position(1); ui.set_back_face_position(-1);
        ui.set_launch_open(false); ui.set_launch_busy(false);
    })));
    /* Syncthing (2026-10-12): page 66 and the setup guide. */
    const SID: &str = "3ULBXAD-LZEBDFS-BDH7UDD-ST45XXC-FCF2M4O-Q62OCH5-LFBD5PZ-5EXXOAP";
    scenes.push(("sync_page", Box::new(|ui| {
        ui.set_launch_open(false);
        ui.set_settings_open(true); ui.set_details_active(false);
        ui.set_settings_selected_index(3); ui.set_settings_view(66); ui.set_gen_index(3); ui.set_gen_scroll(0);
        ui.set_gen_section("SYNCTHING".into()); ui.set_gen_select(true);
        ui.set_gen_split(3); ui.set_gen_split_label(s(ui, 1030).into());
        ui.set_gen_split2(6); ui.set_gen_split2_label(s(ui, 1031).into());
        ui.set_gen_rows(gen(&[
            (&s(ui, 669), "", &s(ui, 323), false, 1),
            (&s(ui, 1028), "", &s(ui, 1029), true, -1),
            (&s(ui, 1037), "Player 1 · RG CubeXX", &s(ui, 1038).replace("{0}", "3ULBXAD"), false, -1),
            ("Player 2 · RG40XX-V", "", &s(ui, 1032), false, -1),
            ("DESKTOP-NAS", &s(ui, 1039).replace("{0}", "42"), "192.168.1.20", false, -1),
            ("Pixel 8", &s(ui, 159), "", false, -1),
            (&s(ui, 673), "", &s(ui, 1324).replace("{0}", "retro-saves"), false, 1),
            (&s(ui, 674), "", "", false, 0),
            (&s(ui, 675), "", "", false, 0),
            (&s(ui, 1089), "", &s(ui, 1090), false, 1),
            (&s(ui, 1091), "", &s(ui, 1092), false, 1),
            ("ROMS / GBA", "nuubos-roms-gba", "", false, -1),
            (&s(ui, 1607), "", &s(ui, 1608), true, -1),
            (&s(ui, 1035), "", &s(ui, 1036), false, 1),
            (&s(ui, 1087), "", &s(ui, 1088), false, 0),
            ("RetroArch Saves", "retro-saves", &s(ui, 1325).replace("{0}", "DESKTOP-NAS"), false, -1),
            ("Screenshots", "x7k2p-shots", &s(ui, 1325).replace("{0}", "Pixel 8"), false, -1)]));
        ui.set_gen_split3(15);
        ui.set_gen_split3_label(s(ui, 1343).into());
    })));
    scenes.push(("sync_page_bottom", Box::new(|ui| { ui.set_gen_index(11); ui.set_gen_scroll(6);
    })));
    /* AVAILABLE FOLDERS (2026-10-21) and what one syncs as. */
    scenes.push(("sync_page_offers", Box::new(|ui| { ui.set_gen_index(15); ui.set_gen_scroll(11);
    })));
    scenes.push(("sync_page_offer_choice", Box::new(|ui| {
        let o: Vec<SettingsChoiceEntry> = [(674, "states"), (675, "screenshots"), (1610, "other"), (1034, "decline")].iter()
            .map(|(i, v)| SettingsChoiceEntry { value: (*v).into(), label: s(ui, *i).into() }).collect();
        ui.set_settings_choice_title(s(ui, 1344).replace("{0}", "RetroArch Saves").into());
        ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o)))); ui.set_settings_choice_index(0);
        ui.set_settings_choice_open(true);
    })));
    scenes.push(("sync_page_choice_closed", Box::new(|ui| { ui.set_settings_choice_open(false);
    })));
    scenes.push(("sync_guide_intro", Box::new(|ui| {
        ui.set_sync_guide_title(s(ui, 1040).into());
        ui.set_sync_guide_body(format!("{}\n\n{}", s(ui, 1041), s(ui, 1042)).into());
        ui.set_sync_guide_code("".into()); ui.set_sync_guide_id("".into()); ui.set_sync_guide_show_qr(false);
        ui.set_sync_guide_waiting("".into()); ui.set_sync_guide_error("".into());
        ui.set_sync_guide_items(gen(&[(&s(ui, 1043), "", &s(ui, 1044), true, -1), (&s(ui, 1045), "", &s(ui, 1046), true, -1),
            (&s(ui, 1047), "", &s(ui, 1048), true, -1)]));
        ui.set_sync_guide_index(1); ui.set_sync_guide_step(0); ui.set_sync_guide_open(true);
    })));
    scenes.push(("sync_guide_folders", Box::new(|ui| {
        ui.set_sync_guide_title(s(ui, 1049).into()); ui.set_sync_guide_body(format!("{} {}", s(ui, 1050), s(ui, 1093)).into());
        ui.set_sync_guide_items(gen(&[(&s(ui, 673), "", "", false, 1), (&s(ui, 674), "", "", false, 0),
            (&s(ui, 675), "", "", false, 0), (&s(ui, 1089), "", &s(ui, 1090), false, 0),
            (&s(ui, 1091), "", &s(ui, 1092), false, 1), (&s(ui, 1414), "", &s(ui, 1415), false, 0),
            (&s(ui, 1416), "", &s(ui, 1417), false, 0), (&s(ui, 391), "", "", false, -1)]));
        ui.set_sync_guide_index(7); ui.set_sync_guide_step(1);
    })));
    scenes.push(("sync_guide_console", Box::new(|ui| {
        let path = [s(ui, 3), s(ui, 702), s(ui, 669), s(ui, 1028), s(ui, 1043)].join(" → ");
        ui.set_sync_guide_title(s(ui, 1051).into());
        ui.set_sync_guide_body(format!("1. {}\n2. {}\n3. {}\n\n{}", s(ui, 1052), s(ui, 1053), s(ui, 1054).replace("{0}", &path),
            s(ui, 1055).replace("{0}", "Player 1 · RG CubeXX")).into());
        ui.set_sync_guide_code("3ULBXAD".into());
        ui.set_sync_guide_items(gen(&[(&s(ui, 391), "", "", false, -1)]));
        ui.set_sync_guide_index(0); ui.set_sync_guide_step(2);
    })));
    scenes.push(("sync_guide_pick", Box::new(|ui| {
        ui.set_sync_guide_title(s(ui, 1056).into()); ui.set_sync_guide_body(s(ui, 1057).into()); ui.set_sync_guide_code("".into());
        ui.set_sync_guide_waiting(s(ui, 1058).into());
        ui.set_sync_guide_items(gen(&[("Player 2 · RG40XX-V", "192.168.1.31", &s(ui, 1032), false, -1),
            (&s(ui, 1059).replace("{0}", "GBA3TN7"), "192.168.1.30", "", false, -1),
            (&s(ui, 1059).replace("{0}", "MZ2KQ4P"), "192.168.1.44", "", false, -1)]));
        ui.set_sync_guide_index(1); ui.set_sync_guide_step(3);
    })));
    scenes.push(("sync_guide_computer", Box::new(|ui| {
        ui.set_sync_guide_title(s(ui, 1067).into()); ui.set_sync_guide_body(s(ui, 1068).replace("{0}", "3ULBXAD").into());
        ui.set_sync_guide_id("3ULBXAD-LZEBDFS-BDH7UDD-ST45XXC-\nFCF2M4O-Q62OCH5-LFBD5PZ-5EXXOAP".into());
        ui.set_sync_guide_waiting(s(ui, 1069).into());
        ui.set_sync_guide_items(gen(&[("DESKTOP-NAS", "192.168.1.20", &s(ui, 1032), false, -1)]));
        ui.set_sync_guide_index(0); ui.set_sync_guide_step(3);
    })));
    scenes.push(("sync_guide_phone", Box::new(|ui| {
        let (size, dark) = qr::encode(SID).unwrap();
        let side = size + 8;
        let mut px = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(side as u32, side as u32);
        for (i, p) in px.make_mut_slice().iter_mut().enumerate() {
            let (x, y) = (i % side, i / side);
            let on = x >= 4 && y >= 4 && x < size + 4 && y < size + 4 && dark[(y - 4) * size + (x - 4)];
            let v = if on { 0 } else { 255 };
            *p = slint::Rgba8Pixel { r: v, g: v, b: v, a: 255 };
        }
        ui.set_sync_guide_qr(slint::Image::from_rgba8(px));
        ui.set_sync_guide_title(s(ui, 1076).into()); ui.set_sync_guide_body(s(ui, 1077).into());
        ui.set_sync_guide_id("".into()); ui.set_sync_guide_code("3ULBXAD".into()); ui.set_sync_guide_show_qr(true);
        ui.set_sync_guide_waiting(s(ui, 1078).into());
        ui.set_sync_guide_items(gen(&[]));
        ui.set_sync_guide_index(-1); ui.set_sync_guide_step(3);
    })));
    scenes.push(("sync_guide_done", Box::new(|ui| {
        ui.set_sync_guide_show_qr(false); ui.set_sync_guide_code("".into()); ui.set_sync_guide_waiting("".into());
        ui.set_sync_guide_title(s(ui, 1080).into()); ui.set_sync_guide_body(s(ui, 1081).replace("{0}", "Player 2 · RG40XX-V").into());
        ui.set_sync_guide_items(gen(&[(&s(ui, 697), "", "", false, -1)]));
        ui.set_sync_guide_index(0); ui.set_sync_guide_step(5);
    })));
    scenes.push(("sync_closed", Box::new(|ui| { ui.set_sync_guide_open(false); ui.set_settings_open(false); })));
    /* Tailscale (2026-10-21): page 73 and the sign-in screen. */
    scenes.push(("ts_page_download", Box::new(|ui| {
        ui.set_launch_open(false);
        ui.set_settings_open(true); ui.set_details_active(false);
        ui.set_settings_selected_index(1); ui.set_settings_view(73); ui.set_gen_index(0); ui.set_gen_scroll(0);
        ui.set_gen_section(s(ui, 1328).to_uppercase().into()); ui.set_gen_select(true);
        ui.set_gen_split(0); ui.set_gen_split2(0);
        ui.set_gen_rows(gen(&[(&s(ui, 653), "", &s(ui, 1330), true, -1)]));
    })));
    scenes.push(("ts_page_running", Box::new(|ui| {
        let version = format!("{} 1.104.2", s(ui, 485));
        ui.set_gen_rows(gen(&[
            (&s(ui, 1328), "", &s(ui, 198), false, 1),
            ("nuubos-rg-cubexx.tail1234.ts.net", "100.101.102.103", &s(ui, 1336), false, -1),
            (&s(ui, 567), "", "mario@example.com", false, -1),
            (&s(ui, 487), &version, &s(ui, 489), false, -1),
            (&s(ui, 644), "", &s(ui, 1335), false, -1)]));
    })));
    scenes.push(("ts_signin", Box::new(|ui| {
        let (size, dark) = qr::encode("https://login.tailscale.com/a/1b2a93e301d978").unwrap();
        let side = size + 8;
        let mut px = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(side as u32, side as u32);
        for (i, p) in px.make_mut_slice().iter_mut().enumerate() {
            let (x, y) = (i % side, i / side);
            let on = x >= 4 && y >= 4 && x < size + 4 && y < size + 4 && dark[(y - 4) * size + (x - 4)];
            let v = if on { 0 } else { 255 };
            *p = slint::Rgba8Pixel { r: v, g: v, b: v, a: 255 };
        }
        ui.set_sync_guide_qr(slint::Image::from_rgba8(px));
        ui.set_sync_guide_title(s(ui, 587).into()); ui.set_sync_guide_body(s(ui, 1332).into());
        ui.set_sync_guide_id("https://login.tailscale.com/a/1b2a93e301d978".into()); ui.set_sync_guide_code("".into());
        ui.set_sync_guide_show_qr(true); ui.set_sync_guide_waiting("".into()); ui.set_sync_guide_error("".into());
        ui.set_sync_guide_items(gen(&[]));
        ui.set_sync_guide_index(-1); ui.set_sync_guide_step(-1); ui.set_sync_guide_open(true);
    })));
    scenes.push(("ts_closed", Box::new(|ui| { ui.set_sync_guide_open(false); ui.set_settings_open(false); })));
    /* ZeroTier (GitHub #63): page 79 with a connected network and one
     * waiting for approval. */
    scenes.push(("zt_page", Box::new(|ui| {
        ui.set_launch_open(false);
        ui.set_settings_open(true); ui.set_details_active(false);
        ui.set_settings_selected_index(1); ui.set_settings_view(79); ui.set_gen_index(0); ui.set_gen_scroll(0);
        ui.set_gen_section(s(ui, 1550).to_uppercase().into()); ui.set_gen_select(true);
        ui.set_gen_split(0); ui.set_gen_split2(0);
        ui.set_gen_rows(gen(&[
            (&s(ui, 1550), "", &s(ui, 198), false, 1),
            (&s(ui, 1554), "8bb37b5f6e", &s(ui, 1555), false, -1),
            (&s(ui, 1552), "", "", true, -1),
            ("home-lan", "10.147.17.5", &s(ui, 198), false, -1),
            ("d3ecf5726d1a2b3c", "", &s(ui, 1556), false, -1)]));
    })));
    scenes.push(("zt_closed", Box::new(|ui| { ui.set_settings_open(false); })));
    /* Media (2026-10-12): shelves, grid, album, Now Playing. */
    fn mtile(title: &str, sub: &str, kind: i32, art: Option<slint::Image>, progress: f32, badge: &str, tint: (u8, u8, u8)) -> MediaTile {
        MediaTile { title: title.into(), subtitle: sub.into(), has_art: art.is_some(), art: art.unwrap_or_default(), kind, progress,
            badge: badge.into(), tint: slint::Color::from_rgb_u8(tint.0, tint.1, tint.2) }
    }
    fn hints(items: &[(&str, i32, &str)]) -> ModelRc<AppHint> {
        ModelRc::from(Rc::new(VecModel::from(items.iter().map(|(k, r, l)| AppHint { kind: (*k).into(), role: *r, label: (*l).into() }).collect::<Vec<_>>())))
    }
    fn tracks(items: &[(&str, &str, &str, bool)]) -> ModelRc<MediaTrack> {
        ModelRc::from(Rc::new(VecModel::from(items.iter().map(|(n, t, d, c)| MediaTrack { number: (*n).into(), title: (*t).into(), detail: (*d).into(), current: *c }).collect::<Vec<_>>())))
    }
    let media_base = |ui: &HomeWindow| {
        ui.set_details_active(true); ui.set_library_open(false); ui.set_settings_choice_open(false);
        ui.set_details_shell_title("Media".into()); ui.set_settings_view(65); ui.set_settings_open(true);
        ui.set_moonlight_active(false); ui.set_steamlink_active(false); ui.set_files_open(false); ui.set_media_open(true);
        ui.set_app_kicker("MEDIA".into());
        ui.set_select_face_position(2); ui.set_back_face_position(1); ui.set_context_face_position(0); ui.set_details_face_position(3);
        ui.set_media_notice("".into());
    };
    let mb = media_base.clone();
    scenes.push(("media_home", Box::new(move |ui| {
        mb(ui);
        let shelf = |title: &str, tiles: Vec<MediaTile>, shape: i32| MediaShelf { title: title.into(), tiles: ModelRc::from(Rc::new(VecModel::from(tiles))), shape };
        let cont = vec![mtile("Big Buck Bunny", "Resume from 4:12", 0, Some(cover(320, 180, (230, 140, 60))), 0.42, "", (0, 0, 0)),
            mtile("Sintel", "Resume from 31:05", 0, None, 0.7, "", (140, 90, 230)), mtile("Tears of Steel", "", 0, None, 0.1, "", (60, 180, 140))];
        let videos = vec![mtile("Cosmos Laundromat", "", 0, Some(cover(200, 300, (60, 120, 220))), -1.0, "", (0, 0, 0)),
            mtile("Agent 327", "3 videos", 1, None, -1.0, "3", (220, 90, 120)), mtile("Spring", "", 0, Some(cover(200, 300, (90, 200, 120))), -1.0, "", (0, 0, 0)),
            mtile("Caminandes Llamigos", "", 0, None, -1.0, "", (240, 150, 60)), mtile("Elephants Dream", "", 0, None, -1.0, "", (60, 160, 200)),
            mtile("Coffee Run", "", 0, None, -1.0, "", (200, 160, 40))];
        let music = vec![mtile("Shuffle All", "", 4, None, -1.0, "", (58, 134, 255)),
            mtile("Jazz Lounge", "Kevin MacLeod • 8 tracks", 2, Some(cover(240, 240, (200, 60, 160))), -1.0, "", (0, 0, 0)),
            mtile("Cinematic Moods", "Kevin MacLeod • 12 tracks", 2, None, -1.0, "", (210, 170, 60)),
            mtile("In Rainbows", "Radiohead • 10 tracks", 2, Some(cover(240, 240, (240, 120, 40))), -1.0, "", (0, 0, 0)),
            mtile("Songs", "8 tracks", 2, None, -1.0, "", (80, 170, 140))];
        let lists = vec![mtile("Road Trip", "24 tracks", 2, None, -1.0, "", (140, 90, 230)), mtile("New Playlist", "", 4, None, -1.0, "", (58, 134, 255))];
        let browse = vec![mtile("Internal Storage", "56.5 GB free", 6, None, -1.0, "", (100, 110, 140)), mtile("SD2", "60.2 GB free", 6, None, -1.0, "", (100, 110, 140)),
            mtile("NAS", "Network Share", 6, None, -1.0, "", (100, 110, 140)), mtile("Jellyfin", "Signed in as eli", 3, None, -1.0, "", (110, 80, 200))];
        let _ = (music, lists);
        let shelves = vec![shelf("Continue Watching", cont, 2), shelf("Videos", videos, 0), shelf("Browse", browse, 1)];
        ui.set_media_shelves(ModelRc::from(Rc::new(VecModel::from(shelves))));
        ui.set_media_shelf_indices(ModelRc::from(Rc::new(VecModel::from(vec![0, 2, 0]))));
        ui.set_media_section(1);
        ui.set_media_shelf_index(0);
        ui.set_media_screen(0);
        ui.set_media_hero_title("Big Buck Bunny".into()); ui.set_media_hero_subtitle("Resume from 4:12".into());
        ui.set_media_backdrop(cover(24, 14, (230, 140, 60))); ui.set_media_has_backdrop(true);
        ui.set_media_np_active(false);
        ui.set_app_hints(hints(&[("face", 0, "Play"), ("face", 1, "Back"), ("face", 3, "Options")]));
    })));
    scenes.push(("media_home_music", Box::new(|ui| {
        let shelf = |title: &str, tiles: Vec<MediaTile>, shape: i32| MediaShelf { title: title.into(), tiles: ModelRc::from(Rc::new(VecModel::from(tiles))), shape };
        let albums = vec![mtile("Shuffle All", "", 9, None, -1.0, "", (58, 134, 255)),
            mtile("Jazz Lounge", "Kevin MacLeod • 8 tracks", 2, Some(cover(240, 240, (200, 60, 160))), -1.0, "", (0, 0, 0)),
            mtile("Cinematic Moods", "Kevin MacLeod • 12 tracks", 2, None, -1.0, "", (210, 170, 60)),
            mtile("In Rainbows", "Radiohead • 10 tracks", 2, Some(cover(240, 240, (240, 120, 40))), -1.0, "", (0, 0, 0))];
        let lists = vec![mtile("Road Trip", "24 tracks", 2, None, -1.0, "", (140, 90, 230)), mtile("New Playlist", "", 4, None, -1.0, "", (58, 134, 255))];
        ui.set_media_shelves(ModelRc::from(Rc::new(VecModel::from(vec![shelf("Albums", albums, 1), shelf("Playlists", lists, 1)]))));
        ui.set_media_shelf_indices(ModelRc::from(Rc::new(VecModel::from(vec![1, 0]))));
        ui.set_media_section(0);
        ui.set_media_shelf_index(0);
        ui.set_media_hero_title("Jazz Lounge".into()); ui.set_media_hero_subtitle("Kevin MacLeod • 8 tracks".into());
        ui.set_media_backdrop(cover(24, 24, (200, 60, 160)));
        ui.set_media_np_active(true); ui.set_media_np_playing(true);
        ui.set_media_np_title("Airport Lounge".into()); ui.set_media_np_artist("Kevin MacLeod".into());
        ui.set_media_np_has_art(true); ui.set_media_np_art(cover(64, 64, (200, 60, 160)));
        ui.set_media_np_position(83.0); ui.set_media_np_duration(320.0);
        ui.set_app_hints(hints(&[("face", 0, "Open"), ("face", 1, "Back"), ("face", 3, "Options"), ("face", 2, "Now Playing")]));
    })));
    scenes.push(("media_grid", Box::new(|ui| {
        let t: Vec<MediaTile> = (0..14).map(|i| mtile(&format!("Episode {}", i + 1), "", 0, if i % 3 == 0 { Some(cover(200, 300, (60 + i * 10, 120, 200))) } else { None },
            if i == 2 { 0.5 } else { -1.0 }, "", ((40 + i * 15) as u8, 120, 200))).collect();
        ui.set_media_grid_tiles(ModelRc::from(Rc::new(VecModel::from(t))));
        ui.set_media_grid_title("AGENT 327".into()); ui.set_media_grid_shape(0); ui.set_media_grid_index(6);
        ui.set_media_hero_title("Episode 7".into()); ui.set_media_hero_subtitle("Agent 327 • 3:52".into());
        ui.set_media_screen(1);
    })));
    scenes.push(("media_album", Box::new(|ui| {
        ui.set_media_album_title("Jazz Lounge".into()); ui.set_media_album_artist("Kevin MacLeod".into()); ui.set_media_album_meta("8 tracks".into());
        ui.set_media_album_art(cover(300, 300, (200, 60, 160))); ui.set_media_album_has_art(true);
        ui.set_media_album_tracks(tracks(&[("1", "Airport Lounge", "5:20", true), ("2", "Backbay Lounge", "3:27", false), ("3", "Bossa Antigua", "4:58", false),
            ("4", "Cool Vibes", "3:44", false), ("5", "Jazz Brunch", "3:31", false), ("6", "Laid Back Guitars", "1:44", false),
            ("7", "Lobby Time", "3:57", false), ("8", "Smooth Lovin", "3:21", false)]));
        ui.set_media_album_index(3); ui.set_media_screen(2);
        ui.set_media_backdrop(cover(24, 24, (200, 60, 160)));
        ui.set_app_hints(hints(&[("face", 0, "Play"), ("face", 1, "Back"), ("face", 3, "Options"), ("face", 2, "Now Playing")]));
    })));
    scenes.push(("media_album_buttons", Box::new(|ui| { ui.set_media_album_index(-2); ui.set_media_album_has_art(false); })));
    scenes.push(("media_np", Box::new(|ui| {
        ui.set_media_screen(3);
        ui.set_media_np_album("Jazz Lounge • FLAC • 24-bit • 96 kHz".into());
        ui.set_media_np_elapsed("1:23".into()); ui.set_media_np_total("5:20".into());
        ui.set_media_np_shuffle(true); ui.set_media_np_repeat(2);
        ui.set_media_np_queue(tracks(&[("1", "Airport Lounge", "", true), ("2", "Backbay Lounge", "", false), ("3", "Bossa Antigua", "", false),
            ("4", "Cool Vibes", "", false), ("5", "Jazz Brunch", "", false), ("6", "Laid Back Guitars", "", false)]));
        ui.set_media_np_zone(1); ui.set_media_np_control(2); ui.set_media_np_queue_index(0);
        ui.set_app_hints(hints(&[("face", 0, "Select"), ("face", 1, "Back"), ("face", 3, "Screen Off")]));
    })));
    scenes.push(("media_np_paused", Box::new(|ui| { ui.set_media_np_zone(1); ui.set_media_np_has_art(false); ui.set_media_np_playing(false); })));
    scenes.push(("media_empty", Box::new(|ui| {
        ui.set_media_screen(0); ui.set_media_np_active(false); ui.set_media_has_backdrop(false);
        ui.set_media_shelves(ModelRc::default()); ui.set_media_hero_title("".into()); ui.set_media_hero_subtitle("".into());
        ui.set_media_empty_text(ui.get_i18n_strings().row_data(1121).unwrap_or_default());
    })));
    /* Settings tab (2026-10-14): rows like Moonlight's Stream Settings. */
    scenes.push(("media_settings", Box::new(|ui| {
        ui.set_media_shelves(ModelRc::default());
        ui.set_media_section(2); ui.set_media_screen(0);
        ui.set_media_has_backdrop(false); ui.set_media_np_active(false);
        ui.set_lighting_supported(true);
        ui.set_media_rgb_follow(true); ui.set_media_rgb_keep(false); ui.set_media_settings_index(0);
        ui.set_app_hints(hints(&[("face", 0, "Select"), ("face", 1, "Back")]));
    })));
    /* Files (2026-10-12): two-pane commander. */
    fn frow(name: &str, detail: &str, icon: i32, marked: bool, usage: f32) -> FileRow {
        FileRow { name: name.into(), detail: detail.into(), icon, marked, dim: false, usage }
    }
    scenes.push(("files_commander", Box::new(|ui| {
        ui.set_media_open(false); ui.set_files_open(true); ui.set_app_kicker("FILES".into()); ui.set_details_shell_title("Files".into()); ui.set_settings_view(58);
        ui.set_details_active(true); ui.set_settings_open(true);
        ui.set_select_face_position(2); ui.set_back_face_position(1); ui.set_context_face_position(0); ui.set_details_face_position(3);
        let rows = |v: Vec<FileRow>| ModelRc::from(Rc::new(VecModel::from(v)));
        ui.set_files_left(FilePane { title: "Places".into(), path: "".into(), places: true, loading: false, index: 0, rows: rows(vec![
            frow("Internal Storage", "56.5 GB free / 58.1 GB", 6, false, 0.03), frow("SD2", "60.2 GB free / 62.5 GB", 7, false, 0.04),
            frow("KINGSTON", "3.1 GB free / 15.9 GB", 8, false, 0.81), frow("NAS", "//nas/media • Connect to open it", 9, false, -1.0),
            frow("Add Share", "", 10, false, -1.0)]) });
        ui.set_files_right(FilePane { title: "Internal Storage".into(), path: "/roms/nes".into(), places: false, loading: false, index: 3, rows: rows(vec![
            frow("..", "", 11, false, -1.0), frow("Hacks", "", 0, false, -1.0), frow("Concentration Room.nes", "40 KB", 12, true, -1.0),
            frow("Lawn Mower.nes", "24 KB", 12, true, -1.0), frow("RHDE - Furniture Fight.nes", "256 KB", 12, false, -1.0),
            frow("Russian Roulette.nes", "40 KB", 12, false, -1.0), frow("Super Tilt Bro.nes", "512 KB", 12, false, -1.0),
            frow("Thwaite.nes", "40 KB", 12, false, -1.0), frow("cover.png", "312 KB", 2, false, -1.0), frow("notes.txt", "2 KB", 1, false, -1.0),
            frow("Zap Ruder.nes", "40 KB", 12, false, -1.0), frow("robotfindskitten.nes", "24 KB", 12, false, -1.0)]) });
        ui.set_files_active(1);
        ui.set_files_status("Lawn Mower.nes • 24 KB • 12 October 2026 14:02".into());
        ui.set_files_status_right("2 selected • 56.5 GB free".into());
        ui.set_files_progress(-1.0); ui.set_files_notice("".into()); ui.set_files_sort_label("Sort: Name".into());
        ui.set_app_hints(hints(&[("face", 1, "Back"), ("face", 2, "Mark"), ("face", 3, "Actions"), ("select", 0, "Sort")]));
    })));
    scenes.push(("files_copying", Box::new(|ui| {
        ui.set_files_active(0);
        ui.set_files_progress(0.46); ui.set_files_progress_label("Copying Concentration Room.nes (1/2)".into());
    })));
    scenes.push(("files_actions", Box::new(|ui| {
        ui.set_files_progress(-1.0); ui.set_files_active(1);
        let o: Vec<SettingsChoiceEntry> = [1139, 1140, 1275, 618, 523, 612, 1144]
            .iter().map(|&k| SettingsChoiceEntry { value: k.to_string().into(), label: s(ui, k).into() }).collect();
        ui.set_settings_choice_title("2 selected".into());
        ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o))));
        ui.set_settings_choice_index(2); ui.set_settings_choice_scroll(0); ui.set_settings_choice_open(true);
    })));
    /* Add to Library (2026-10-14): the one question of a PS1 .m3u + .chd set, then the job. */
    scenes.push(("files_import_ask", Box::new(|ui| {
        let o: Vec<SettingsChoiceEntry> = ["Dreamcast", "Neo Geo CD", "PC Engine", "PC Engine CD", "PlayStation", "Sega CD", "Sega Saturn"]
            .iter().map(|l| SettingsChoiceEntry { value: (*l).into(), label: (*l).into() }).collect();
        ui.set_settings_choice_title(s(ui, 1276).replace("{0}", "Homebrew Disc Set.m3u (+3)").into());
        ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(o))));
        ui.set_settings_choice_index(4); ui.set_settings_choice_scroll(0); ui.set_settings_choice_open(true);
    })));
    scenes.push(("files_importing", Box::new(|ui| {
        ui.set_files_progress(0.37); ui.set_files_progress_label(s(ui, 1277).replace("{0}", "Homebrew Disc Set").into());
    })));
    scenes.push(("files_closed", Box::new(|ui| { ui.set_files_open(false); ui.set_settings_open(false); ui.set_app_hints(ModelRc::default()); })));
    /* A theme's components (themes.rs sets them from components.conf):
     * last, so every other scene keeps nuubOS's look. The software
     * renderer draws the background itself (no GL underlay). */
    scenes.push(("theme_look", Box::new(|ui| {
        let l = ui.global::<Look>();
        let v = |x: &[&str]| ModelRc::from(Rc::new(VecModel::from(x.iter().map(|s| SharedString::from(*s)).collect::<Vec<_>>())));
        l.set_top_bar_slots(true);
        l.set_top_left(v(&["clock"]));
        l.set_top_center(v(&["user"]));
        l.set_top_right(v(&["wifi", "battery", "battery_percent"]));
        l.set_top_bar_minimal(true);
        l.set_background_kind(1);
        l.set_background_from(slint::Color::from_rgb_u8(0x2a, 0x14, 0x50));
        l.set_background_to(slint::Color::from_rgb_u8(0x0d, 0x0e, 0x10));
        l.set_background_angle(180.0);
        l.set_card_radius(0.0);
        l.set_focus_border(true);
        l.set_focus_width(4.0);
        l.set_bottom_bar_minimal(true);
        l.set_bottom_bar_slots(true);
        l.set_bottom_left(v(&["confirm", "details"]));
        l.set_bottom_right(v(&["menu"]));
    })));
    /* screens.home.rows = [systems, apps]: no Recently Played; then the
     * applications page of a theme that keeps them in a submenu. */
    scenes.push(("theme_rows", Box::new(|ui| {
        let ints = |x: &[i32]| ModelRc::from(Rc::new(VecModel::from(x.to_vec())));
        ui.set_home_row_at(ints(&[1, 3, 0, 2]));
        ui.set_home_row_pos(ints(&[2, 0, 3, 1]));
        ui.set_home_row_on(ModelRc::from(Rc::new(VecModel::from(vec![false, true, false, true]))));
        ui.set_home_row(1);
    })));
    /* system_logo.images: a system's own logo picture on its card
     * (theming.md "Per-system art"). */
    scenes.push(("theme_system_logo", Box::new(|ui| {
        let logo = slint::Image::load_from_path(std::path::Path::new(
            "/workspace/package/nuubos/nuubos-emulation/src/shaders/bezel-logo.png")).unwrap_or_default();
        let m = ui.get_home_systems();
        if let Some(mut c) = m.row_data(0) { c.has_logo = true; c.logo = logo; m.set_row_data(0, c); }
    })));
    scenes.push(("theme_apps_page", Box::new(|ui| {
        let m = ui.get_home_systems();
        if let Some(mut c) = m.row_data(0) { c.has_logo = false; c.logo = slint::Image::default(); m.set_row_data(0, c); }
        ui.set_home_apps_page(true);
        ui.set_home_row(3);
    })));
    /* Settings style: flat rows, triangle arrows, upper-case section
     * titles, square buttons (list_row, chevron, section_title, button). */
    scenes.push(("theme_settings", Box::new(|ui| {
        ui.set_home_apps_page(false);
        let l = ui.global::<Look>();
        l.set_row_flat(true);
        l.set_row_radius(4.0);
        l.set_chevron(1);
        l.set_section_upper(true);
        l.set_section_size(12.0);
        l.set_section_weight(700);
        l.set_button_radius(4.0);
        ui.set_settings_open(true); ui.set_settings_view(1); ui.set_settings_selected_index(1); ui.set_connectivity_selected_index(4);
    })));
    /* Login screen of a theme: list, then grid with round avatars over
     * a gradient background. */
    scenes.push(("theme_login_list", Box::new(|ui| {
        ui.set_settings_open(false);
        let users: Vec<UserProfileEntry> = [("Player 1", 2), ("Player 2", 6), ("Guest", 11), ("Ana", 3), ("Leo", 8), ("Mia", 14), ("Kai", 5)].iter().enumerate().map(|(i, (n, a))| UserProfileEntry {
            id: format!("u{i}").into(), name: (*n).into(), avatar_spec: format!("builtin:{a:02}").into(), avatar_path: "".into(),
            avatar: slint::Image::load_from_path(std::path::Path::new(
                &format!("/workspace/package/nuubos/nuubos-users/src/avatars/{a:02}.png"))).unwrap_or_default(),
            active: i == 0, default_user: i == 0 }).collect();
        ui.set_users(ModelRc::from(Rc::new(VecModel::from(users))));
        ui.set_user_picker_index(5);
        ui.set_user_picker_open(true);
        let l = ui.global::<Look>();
        l.set_picker_variant(1);
        l.set_picker_avatar(2);
        l.set_picker_radius(6.0);
    })));
    scenes.push(("theme_login_grid", Box::new(|ui| {
        let l = ui.global::<Look>();
        l.set_picker_variant(2);
        l.set_picker_avatar(1);
        l.set_picker_radius(20.0);
        l.set_picker_focus(slint::Color::from_rgb_u8(0x3a, 0x2a, 0x12));
        l.set_picker_focus_set(true);
        l.set_background_from(slint::Color::from_rgb_u8(0x1b, 0x10, 0x30));
        l.set_background_to(slint::Color::from_rgb_u8(0x06, 0x1a, 0x20));
        l.set_background_angle(160.0);
        l.set_background_kind(1);
        ui.set_user_picker_index(4);
    })));
    /* Toggles, sliders and a dialog of a theme (square switches, thin
     * sliders, small popup corners). */
    scenes.push(("theme_controls", Box::new(|ui| {
        ui.set_user_picker_open(false);
        let l = ui.global::<Look>();
        l.set_background_kind(0);
        l.set_toggle_square(true);
        l.set_toggle_color(slint::Color::from_rgb_u8(0xff, 0xb3, 0x47));
        l.set_toggle_color_set(true);
        l.set_slider_thin(true);
        l.set_popup_radius(4.0);
        ui.set_settings_open(true); ui.set_gen_select(true); ui.set_details_active(false); ui.set_settings_selected_index(3); ui.set_settings_view(54); ui.set_gen_index(2); ui.set_gen_scroll(0); ui.set_gen_split(0);
        ui.set_gen_section(s(ui, 584).into()); ui.set_gen_notice("".into());
        ui.set_gen_rows(gen(&[(&s(ui, 588), "alice", "", false, -1), (&s(ui, 112), "", "", false, 1),
            (&s(ui, 585), "", &s(ui, 586), false, 0), (&s(ui, 1445), "", &s(ui, 1446), false, 1),
            (&s(ui, 567), "", "", false, -1)]));
        ui.set_settings_dialog_title(s(ui, 907).into()); ui.set_settings_dialog_body(s(ui, 908).into());
        ui.set_settings_dialog_confirm(s(ui, 909).into()); ui.set_settings_dialog_index(1); ui.set_settings_dialog_open(true);
    })));
    /* Controls style (theming.md "Controls style"): row text, borders,
     * size, weight and the title font; switch and slider parts; popup
     * border. */
    scenes.push(("theme_controls_style", Box::new(|ui| {
        let l = ui.global::<Look>();
        let c = |r, g, b| slint::Color::from_rgb_u8(r, g, b);
        l.set_row_text(c(0xff, 0xe6, 0xc0)); l.set_row_focus_text(c(0x1a, 0x10, 0x05)); l.set_row_value(c(0xff, 0xb3, 0x47));
        l.set_row_detail(c(0xc0, 0x90, 0x60)); l.set_row_border(c(0xff, 0xb3, 0x47)); l.set_row_border_w(2.0);
        l.set_row_size(19.0); l.set_row_weight(700); l.set_row_focus(c(0xff, 0xb3, 0x47)); l.set_row_focus_set(true);
        l.set_chevron_size(28.0);
        l.set_toggle_off(c(0x40, 0x30, 0x20)); l.set_toggle_knob(c(0x1a, 0x10, 0x05)); l.set_toggle_knob_off(c(0xa0, 0x80, 0x60));
        l.set_slider_track(c(0x40, 0x30, 0x20)); l.set_slider_knob(c(0xff, 0xe6, 0xc0)); l.set_slider_knob_shape(3); l.set_slider_thickness(8.0);
        l.set_popup_border(c(0xff, 0xb3, 0x47)); l.set_popup_border_w(3.0);
        l.set_button_text(c(0xff, 0xe6, 0xc0)); l.set_button_border(c(0xff, 0xb3, 0x47)); l.set_button_border_w(2.0); l.set_button_weight(800);
        ui.set_settings_dialog_open(false);
    })));
    /* Inner pages of a theme: a game grid with 3 columns and no info
     * panel, Game Details with the cover on the right. */
    scenes.push(("theme_pages_grid", Box::new(|ui| {
        ui.set_settings_dialog_open(false); ui.set_settings_open(false); ui.set_details_active(false);
        let l = ui.global::<Look>();
        let none = slint::Color::from_argb_u8(0, 0, 0, 0);
        for f in [Look::set_row_text, Look::set_row_focus_text, Look::set_row_value, Look::set_row_detail, Look::set_row_border,
                  Look::set_toggle_off, Look::set_toggle_knob, Look::set_toggle_knob_off, Look::set_slider_track, Look::set_slider_knob,
                  Look::set_popup_border, Look::set_button_text, Look::set_button_border] { f(&l, none); }
        l.set_row_border_w(-1.0); l.set_row_size(17.0); l.set_row_weight(0); l.set_row_focus_set(false); l.set_chevron_size(22.0);
        l.set_slider_knob_shape(0); l.set_slider_thickness(-1.0); l.set_popup_border_w(0.0); l.set_button_border_w(0.0); l.set_button_weight(600);
        l.set_list_columns(3);
        l.set_list_info(false);
        ui.set_library_list(false); ui.set_library_index(4); ui.set_library_open(true);
    })));
    scenes.push(("theme_pages_details", Box::new(|ui| {
        ui.set_library_open(false);
        ui.global::<Look>().set_details_cover_right(true);
        ui.set_settings_open(true); ui.set_details_active(true); ui.set_settings_view(50); ui.set_gen_index(0);
        ui.set_details_title("Tobu Tobu Girl Deluxe".into()); ui.set_details_subtitle("Game Boy Color".into());
        ui.set_details_meta("Platform  •  Tangram Games".into());
        ui.set_details_cover(slint::Image::load_from_path(std::path::Path::new("/shot/covers/tobu-tobu-girl-deluxe.png")).unwrap_or_default()); ui.set_details_has_cover(true);
    })));
    /* Free layouts of the inner pages: the games in a framed box with a
     * banner and a label, Game Details and Start Game in a smaller box
     * (window coordinates, so the rest of the screen shows the ground). */
    fn el(page: &str, kind: &str, x: f32, y: f32, w: f32, h: f32, fill: (u8, u8, u8), front: bool) -> ThemeEl {
        ThemeEl { kind: kind.into(), page: page.into(), x, y, w, h, fill: slint::Color::from_rgb_u8(fill.0, fill.1, fill.2),
                  ink: slint::Color::from_rgb_u8(0xff, 0xff, 0xff), size: 16.0, radius: 10.0, front, ..Default::default() }
    }
    scenes.push(("theme_pages_free_list", Box::new(|ui| {
        ui.set_settings_open(false); ui.set_details_active(false);
        let l = ui.global::<Look>();
        l.set_list_columns(0); l.set_list_info(true); l.set_details_cover_right(false);
        let mut label = el("game_list", "text", 40.0, 56.0, 300.0, 24.0, (0, 0, 0), true);
        label.text = "Free layout".into();
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![
            el("game_list", "rect", 24.0, 84.0, 592.0, 330.0, (0x2a, 0x1b, 0x55), false), label]))));
        ui.set_theme_list(ThemeRect { x: 32.0, y: 92.0, w: 576.0, h: 314.0, ..Default::default() });
        ui.set_library_list(false); ui.set_library_index(1); ui.set_library_open(true);
    })));
    /* The game list with bars "theme": the list from the top edge, its
     * hints as elements. */
    scenes.push(("theme_pages_free_list_bars", Box::new(|ui| {
        let mut back = el("game_list", "hint", 470.0, 440.0, 150.0, 34.0, (0, 0, 0), true);
        back.bind = "back".into(); back.align = 2;
        let mut play = el("game_list", "hint", 16.0, 440.0, 150.0, 34.0, (0, 0, 0), true);
        play.bind = "confirm".into();
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![back, play]))));
        ui.set_theme_list(ThemeRect { x: 24.0, y: 12.0, w: 592.0, h: 420.0, id: "content".into() });
        ui.set_theme_list_columns(3); ui.set_theme_bars_list(true);
    })));
    scenes.push(("theme_pages_free_details", Box::new(|ui| {
        ui.set_theme_list_columns(0); ui.set_theme_bars_list(false);
        ui.set_library_open(false);
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![
            el("game_details", "rect", 0.0, 50.0, 140.0, 378.0, (0x2a, 0x1b, 0x55), false),
            el("game_details", "rect", 150.0, 60.0, 8.0, 360.0, (0xff, 0xd2, 0x3f), true)]))));
        ui.set_theme_details(ThemeRect { x: 160.0, y: 50.0, w: 480.0, h: 378.0, ..Default::default() });
        ui.set_settings_open(true); ui.set_details_active(true); ui.set_settings_view(50); ui.set_gen_index(0);
    })));
    /* Game Details as the theme's own parts: a backdrop, the cover,
     * texts, chips, a description box and the actions one under the
     * other with every label (theming.md "Game Details parts"). */
    scenes.push(("theme_details_parts", Box::new(|ui| {
        ui.set_theme_details(ThemeRect::default());
        let mut back = el("game_details", "backdrop", 0.0, 0.0, 640.0, 480.0, (0, 0, 0), false); back.fade = 0.6; back.radius = 0.0;
        let mut paper = el("game_details", "rect", 196.0, 150.0, 420.0, 180.0, (0xf1, 0xe3, 0xc2), false); paper.radius = 6.0;
        paper.border = slint::Color::from_rgb_u8(0x6b, 0x3e, 0x1e); paper.border_w = 3.0;
        let mut cover = el("game_details", "cover", 24.0, 40.0, 150.0, 210.0, (0, 0, 0), false); cover.rot = -4.0;
        let mut title = el("game_details", "text", 196.0, 40.0, 420.0, 44.0, (0, 0, 0), false);
        title.bind = "game.name".into(); title.size = 28.0; title.weight = 900; title.ink = slint::Color::from_rgb_u8(0xff, 0xd2, 0x3f);
        let mut meta = el("game_details", "text", 196.0, 84.0, 420.0, 22.0, (0, 0, 0), false); meta.bind = "game.meta".into(); meta.size = 14.0;
        let mut chips = el("game_details", "chips", 196.0, 112.0, 420.0, 30.0, (0, 0, 0), false);
        /* No fill of its own: nuubOS's chips (a set fill styles them). */
        chips.fill = slint::Color::from_argb_u8(0, 0, 0, 0);
        let mut desc = el("game_details", "description", 212.0, 162.0, 390.0, 156.0, (0, 0, 0), false);
        desc.size = 14.0; desc.ink = slint::Color::from_rgb_u8(0x3a, 0x22, 0x10); desc.id = "desc".into();
        let mut acts = el("game_details", "actions", 24.0, 262.0, 160.0, 166.0, (0, 0, 0), false);
        acts.dir = 1; acts.labels = true; acts.gap = 5.0; acts.size = 11.5; acts.id = "acts".into();
        let mut cap = el("game_details", "caption", 196.0, 340.0, 420.0, 20.0, (0, 0, 0), false); cap.size = 13.0;
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![back, paper, cover, title, meta, chips, cap]))));
        ui.set_theme_details_parts(true); ui.set_theme_details_desc_on(true);
        ui.set_theme_details_desc(desc); ui.set_theme_details_actions(acts);
        ui.set_settings_open(true); ui.set_details_active(true); ui.set_settings_view(50); ui.set_gen_index(1);
    })));
    /* The same actions across, icons only but the focused one. */
    scenes.push(("theme_details_parts_across", Box::new(|ui| {
        let mut acts = el("game_details", "actions", 196.0, 380.0, 420.0, 60.0, (0, 0, 0), false);
        acts.dir = 0; acts.gap = 10.0; acts.size = 16.0; acts.id = "acts".into();
        ui.set_theme_details_actions(acts); ui.set_gen_index(0);
    })));
    scenes.push(("theme_pages_free_start", Box::new(|ui| {
        ui.set_theme_details_parts(false); ui.set_theme_details_desc_on(false);
        ui.set_settings_open(false); ui.set_details_active(false);
        ui.set_theme_details(ThemeRect::default());
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![
            el("start_game", "rect", 0.0, 330.0, 640.0, 98.0, (0x0e, 0x3b, 0x2c), false)]))));
        ui.set_theme_start(ThemeRect { x: 40.0, y: 70.0, w: 560.0, h: 300.0, ..Default::default() });
        ui.set_start_sheet_title("Tobu Tobu Girl Deluxe".into()); ui.set_start_sheet_system("Game Boy Color".into());
        ui.set_start_sheet_open(true);
    })));
    /* Start Game as parts (theming.md "Start Game parts"): the save
     * cards in a strip at the bottom, the large preview in a framed box,
     * the game's name as the theme's text. */
    scenes.push(("theme_start_parts", Box::new(|ui| {
        let mut title = el("start_game", "text", 24.0, 56.0, 592.0, 40.0, (0, 0, 0), true);
        title.bind = "game.name".into(); title.size = 26.0; title.weight = 800; title.align = 1;
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(vec![
            el("start_game", "rect", 0.0, 300.0, 640.0, 128.0, (0x1a, 0x14, 0x30), false), title]))));
        ui.set_theme_start(ThemeRect { x: 0.0, y: 300.0, w: 640.0, h: 128.0, ..Default::default() });
        let mut pv = el("start_game", "save_preview", 120.0, 100.0, 400.0, 190.0, (0, 0, 0), false); pv.radius = 18.0;
        ui.set_theme_start_preview(pv);
        ui.set_theme_start_parts(true);
        ui.set_start_sheet_index(1);
    })));
    /* A system's games by the engine: a wheel of wide cards with the
     * theme's own card design (theming.md "Game list engine"). */
    scenes.push(("theme_library_engine", Box::new(|ui| {
        ui.set_start_sheet_open(false); ui.set_theme_start_parts(false);
        ui.set_theme_start(ThemeRect::default());
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(Vec::<ThemeEl>::new()))));
        let mut wheel = spec("games", "games", themelists::WHEEL, (180.0, 50.0, 440.0, 378.0));
        wheel.iw = 360.0; wheel.ih = 64.0; wheel.scale = 1.08;
        let mut back = tel("rect", "", 0.0, 0.0, 360.0, 64.0); back.fill = slint::Color::from_rgb_u8(0x24, 0x1c, 0x40); back.radius = 14.0;
        let mut cover = tel("cover", "", 8.0, 6.0, 40.0, 52.0); cover.radius = 6.0;
        let mut title = tel("text", "item.title", 60.0, 10.0, 290.0, 26.0); title.size = 16.0; title.weight = 700;
        let mut sys = tel("text", "item.detail", 60.0, 36.0, 290.0, 20.0); sys.size = 12.0;
        sys.ink = slint::Color::from_rgb_u8(0xb0, 0xa8, 0xd0);
        wheel.tmpl = vec![back, cover, title, sys];
        themelists::configure_library(ui, Some(wheel), 1.0);
        ui.set_library_index(3); ui.set_library_open(true);
    })));
    /* Settings → General → Theme: the gallery (themes.rs builds it). */
    scenes.push(("theme_gallery", Box::new(|ui| {
        themelists::configure_library(ui, None, 1.0);
        ui.set_library_open(false);
        ui.set_start_sheet_open(false);
        ui.set_theme_start(ThemeRect::default());
        ui.set_theme_pages(ModelRc::from(Rc::new(VecModel::from(Vec::<ThemeEl>::new()))));
        let c = |v: u32| slint::Color::from_rgb_u8((v >> 16) as u8, (v >> 8) as u8, v as u8);
        let pic = slint::Image::load_from_path(std::path::Path::new(
            "/workspace/package/nuubos/nuubos-themes/src/themes/jingle/compiled/background-4x3.jpg")).unwrap_or_default();
        let card = |name: &str, author: &str, desc: &str, badge: &str, cur: bool, store: bool, pic: Option<slint::Image>, bg: u32, sf: u32, ac: u32, r: f32| ThemeCardData {
            value: name.into(), name: name.into(), author: author.into(), description: desc.into(), badge: badge.into(),
            current: cur, store, preview: slint::Image::default(), has_preview: false,
            variant: Default::default(), swatches: Default::default(),
            has_picture: pic.is_some(), picture: pic.unwrap_or_default(), dim: 0.15,
            bg: c(bg), surface: c(sf), accent: c(ac), text: c(0xf5f6f8), text_dim: c(0x8e949d), radius: r,
        };
        ui.set_theme_gallery(ModelRc::from(Rc::new(VecModel::from(vec![
            card("nuubOS", "nuubOS", "The classic nuubOS look.", "In Use", true, false, None, 0x0d0e10, 0x24272d, 0x3a86ff, 12.0),
            card("Jingle", "nuubOS", "A snowy winter night with warm lights. Happy holidays!", "", false, false, Some(pic), 0x0b1424, 0x1a2a3e, 0xe63946, 16.0),
            card("Ember", "nuubOS", "Warm orange on charcoal.", "", false, false, None, 0x100d0c, 0x2b2522, 0xff7a2f, 12.0),
            card("Kapow!", "nuubOS", "", "Download", false, true, None, 0x1b1e24, 0x2c3038, 0x8a92a0, 12.0),
        ]))));
        /* The built-ins carry real pictures of Home (themes.rs card_source). */
        let model = ui.get_theme_gallery();
        for (i, id) in [(0usize, "nuubos"), (1, "jingle"), (2, "ember")] {
            if let (Some(mut c), Ok(img)) = (model.row_data(i), slint::Image::load_from_path(std::path::Path::new(
                &format!("/workspace/package/nuubos/nuubos-themes/src/themes/{id}/previews/4x3.jpg")))) {
                /* Colour variants: nuubOS's own twelve, Jingle's two. */
                let v: &[(u32, u32)] = match id {
                    "nuubos" => &[(0x3a86ff, 0x0d0e10), (0xa06bff, 0x0e0c12), (0xff6f61, 0x110d0d), (0xe5484d, 0x100b0c),
                        (0xff7a2f, 0x100d0c), (0xf2b84b, 0x100e0a), (0x9aa0a8, 0x0d0d0e), (0x5b6cff, 0x0c0d13),
                        (0x2bb8c4, 0x0a0f11), (0x8bbf5a, 0x0c0f0a), (0x4fd1a5, 0x0a100e), (0xf08bb4, 0x110d0f)],
                    "jingle" => &[(0xe63946, 0x0b1424), (0x3fb37f, 0x0b1a14)],
                    _ => &[],
                };
                c.variant = if id == "jingle" { "Snow".into() } else { "nuubOS".into() };
                c.swatches = ModelRc::from(Rc::new(VecModel::from(v.iter().enumerate().map(|(i, (a, b))| ThemeSwatch {
                    accent: slint::Color::from_rgb_u8((a >> 16) as u8, (a >> 8) as u8, *a as u8),
                    bg: slint::Color::from_rgb_u8((b >> 16) as u8, (b >> 8) as u8, *b as u8), shown: i == 0,
                }).collect::<Vec<_>>())));
                c.preview = img;
                c.has_preview = true;
                model.set_row_data(i, c);
            }
        }
        ui.set_theme_gallery_index(0);
        ui.set_settings_open(true);
        ui.set_theme_gallery_open(true);
    })));
    /* THEME_PREVIEWS="dir dir ...": Home (Recently Played) wearing each
     * compiled theme, preview_<id>_<WxH>.png, then stop. */
    if let Some(list) = std::env::var("THEME_PREVIEWS").ok().filter(|l| !l.trim().is_empty()) {
        for (name, f) in &scenes {
            if *name == "home" || *name == "home_recent" {
                f(&ui);
            }
        }
        let base = list.split_whitespace().find(|d| d.ends_with("/nuubos")).unwrap_or("").to_owned();
        let original: Vec<HomeCard> = ui.get_home_recent().iter().collect();
        /* "<dir>#<mood>": a colour variant, preview_<id>-<mood>. */
        for entry in list.split_whitespace() {
            let (dir, mood) = entry.split_once('#').unwrap_or((entry, ""));
            let id = &dir.rsplit('/').next().unwrap_or("theme").to_owned();
            let id = if mood.is_empty() { id.clone() } else { format!("{id}-{mood}") };
            let file = if mood.is_empty() { themes::tokens_file(dir) } else { format!("{dir}/compiled/tokens-{mood}.conf") };
            /* nuubOS's own look first: what a theme leaves out is the default. */
            if !base.is_empty() {
                themes::apply(&ui, &themes::load(&themes::tokens_file(&base)));
            }
            themes::apply(&ui, &themes::load(&file));
            /* The theme may give every game card one shape (library.rs
             * game_card): the Recently Played cards again, laid out anew. */
            let mut cards = original.clone();
            if !cards.is_empty() {
                let mut u = 0.0;
                for c in cards.iter_mut() {
                    if c.kind == 0 {
                        c.aspect = themes::card_aspect().unwrap_or(c.aspect);
                    }
                    c.x_units = u;
                    u += c.aspect;
                }
                ui.set_home_recent(ModelRc::from(Rc::new(VecModel::from(cards))));
            }
            sync_focus(&ui);
            for (w, h) in sizes.iter().copied() {
                if w == 1920 {
                    continue;
                }
                /* As nuubui-home does on a resize: the theme laid out
                 * for this screen's class (else the previews kept the
                 * layout of the size before, 16:9 places on a 4:3
                 * screen). Only here: the scenes apply their themes
                 * without a theme folder of their own. */
                win.dispatch_event(slint::platform::WindowEvent::ScaleFactorChanged { scale_factor: output_scale(w, h) });
                win.set_size(slint::PhysicalSize::new(w, h));
                themes::relayout(&ui);
                shot(&win, w, h, &format!("preview_{id}"));
            }
            /* THEME_TOUR=1: the theme's other screens too (review aid):
             * every list of Home focused and scrolled, a system's games,
             * Game Details, Settings, the login screen. */
            if std::env::var("THEME_TOUR").is_ok() {
                let each = |name: &str| for (w, h) in sizes.iter().copied() {
                    if w == 1920 {
                        continue;
                    }
                    win.dispatch_event(slint::platform::WindowEvent::ScaleFactorChanged { scale_factor: output_scale(w, h) });
                    win.set_size(slint::PhysicalSize::new(w, h));
                    themes::relayout(&ui);
                    shot(&win, w, h, &format!("tour_{id}_{name}"));
                };
                let run = |scene: &str| for (name, f) in &scenes {
                    if *name == scene {
                        f(&ui);
                        sync_focus(&ui);
                    }
                };
                if themelists::active() {
                    for n in 1..5 {
                        if n > 1 {
                            themelists::jump_list(&ui, 1);
                        }
                        for _ in 0..n {
                            themelists::move_focus(&ui, "menu_right");
                            themelists::move_focus(&ui, "menu_down");
                        }
                        each(&format!("home{n}"));
                    }
                } else {
                    for n in 1..4 {
                        ui.set_home_row(n);
                        sync_focus(&ui);
                        each(&format!("home{n}"));
                    }
                }
                run("home_grid");
                each("grid");
                run("home_grid_scrolled");
                each("grid2");
                ui.set_library_open(false);
                run("game_details");
                each("details");
                ui.set_details_active(false);
                ui.set_settings_open(false);
                run("start_game");
                each("start");
                ui.set_start_sheet_open(false);
                run("general_preview");
                each("settings");
                ui.set_settings_open(false);
                run("user_picker");
                each("users");
                ui.set_user_picker_open(false);
                run("home");
                run("home_recent");
            }
        }
        return;
    }
    let only = std::env::var("ONLY").unwrap_or_default();
    for (name, f) in &scenes {
        if !only.is_empty() && !only.split(',').any(|o| name.starts_with(o)) {
            continue;
        }
        f(&ui);
        if let Some(k) = forced_text_scale() {
            ui.global::<Theme>().set_text_scale(k);
        }
        sync_focus(&ui);
        for (w, h) in sizes.iter().copied() {
            shot(&win, w, h, name);
        }
        ui.set_settings_choice_open(false);
        ui.set_theme_gallery_open(false);
    }
}

/* The Home engine's lists (themelists.rs fit): whole cards only inside the
 * screen, tiles filling their list, rows of words never shrunk in height,
 * room for the focus ring. A wrong number stops the run (UI-H fails). */
/* A list's window follows the focus without building its cards again: the
 * model keeps the ones in both, in order, whatever the step. */
fn window_checks() {
    let cards = |first: usize, n: usize| (first..first + n).map(|i| HomeCard { key: format!("g{i}").into(), ..Default::default() }).collect::<Vec<_>>();
    let m = VecModel::default();
    let mut was = 0;
    for (first, n) in [(0, 9), (1, 9), (3, 9), (2, 9), (0, 9), (40, 9), (41, 7), (38, 12), (0, 0), (5, 4)] {
        themelists::move_window(&m, was, first, cards(first, n));
        was = first;
        let got: Vec<String> = m.iter().map(|c| c.key.to_string()).collect();
        assert_eq!(got, (first..first + n).map(|i| format!("g{i}")).collect::<Vec<_>>(), "window at {first}");
    }
}

/* What a theme draws on Home has the colours of the mood on screen, not of
 * the first one (Terminal in Amber was green, 2026-12-26). */
fn mood_checks(ui: &HomeWindow) {
    let dir = std::env::temp_dir().join("ui-shot-mood");
    std::fs::create_dir_all(dir.join("compiled")).unwrap();
    for class in ["4x3", "3x2", "1x1", "16x9"] {
        std::fs::write(dir.join(format!("compiled/layout-{class}.tsv")),
            "E\thome\ta\t\ttext\t10\t60\t100\t20\t0\t1\nP\thome\ta\tcolor\taccent\nE\thome\tb\t\ttext\t10\t90\t100\t20\t0\t2\n").unwrap();
    }
    for (accent, text) in [(0xff_ff_b0_00u32, 0xff_33_ff_66u32), (0xff_1f_4e_8c, 0xff_1d_1a_16)] {
        let hex = |c: u32| format!("#{:06x}", c & 0xff_ffff);
        themes::apply(ui, &[("dir".into(), dir.to_string_lossy().into_owned()), ("accent".into(), hex(accent)), ("text".into(), hex(text))]);
        for (id, want) in [("a", accent), ("b", text)] {
            let got = ui.get_theme_home().iter().find(|e| e.id.as_str() == id).map(|e| e.ink.as_argb_encoded());
            assert_eq!(got, Some(want), "element {id}: not the mood's colour");
        }
    }
    let _ = std::fs::remove_dir_all(&dir);
    themes::apply(ui, &themes::load(""));
}

fn engine_fit_checks() {
    use themelists::{ListSpec, CAROUSEL, GRID, HERO, LIST, SHELF};
    let row = |kind: &str| ThemeEl { kind: kind.into(), size: 13.0, h: 48.0, w: 200.0, ..Default::default() };
    let base = |bind: &str, layout: i32, w: f32, h: f32, iw: f32, ih: f32, gap: f32| ListSpec {
        id: "l".into(), bind: bind.into(), layout, x: 20.0, y: 50.0, w, h, iw, ih, gap,
        scale: 1.0, ring: true, covers: true, screen: (640.0, 480.0), ..Default::default() };
    for w in [180.0, 282.0, 288.0, 371.0, 400.0, 589.0, 600.0] {
        for iw in [104.0, 112.0, 124.0, 173.0] {
            for (bind, layout) in [("apps", CAROUSEL), ("systems", CAROUSEL), ("recent", SHELF), ("games", CAROUSEL)] {
                let l = base(bind, layout, w, 90.0, iw, 60.0, 8.0);
                let f = l.fit(1.0);
                let used = f.per as f32 * (f.iw + f.gap) - f.gap;
                assert!(f.per >= 1, "{bind} {w} {iw}: no card");
                let next = f.pad + f.per as f32 * (f.iw + f.gap);
                assert!((w - 2.0 * f.pad - used).abs() < 1.5 || next >= w - 1.0, "{bind} {w} {iw}: {f:?} leaves a cut card");
                assert!(f.pad >= 8.0, "no room for the focus ring: {f:?}");
            }
            /* Up to the screen's edge: the next card may show there. */
            let mut l = base("games", SHELF, w, 90.0, iw, 60.0, 8.0);
            l.x = 640.0 - w;
            assert_eq!((l.fit(1.0).gap, l.fit(1.0).iw), (8.0, l.fit(1.0).iw.min(iw)));
        }
    }
    let mut l = base("systems", LIST, 217.0, 376.0, 266.0, 48.0, 6.0);
    l.ring = false;
    l.tmpl = vec![row("rect"), row("text")];
    let f = l.fit(1.0);
    assert!(f.ih == 48.0 && f.ky == 1.0 && f.kx < 1.0 && f.iw == 209.0, "rows of words shrunk: {f:?}");
    assert!((376.0 - 2.0 * f.pad - (f.per as f32 * (f.ih + f.gap) - f.gap)).abs() < 1.5, "a row cut: {f:?}");
    l.tmpl.push(row("cover"));
    let f = l.fit(1.0);
    assert!(f.kx == f.ky && f.ky < 1.0, "a cover squeezed: {f:?}");
    let f = base("recent", HERO, 280.0, 228.0, 0.0, 0.0, 8.0).fit(1.0);
    assert!(f.iw <= 264.0 && f.ih <= 212.0 && f.per == 0, "hero without room for its ring: {f:?}");
    let mut l = base("games", GRID, 370.0, 360.0, 110.0, 160.0, 12.0);
    l.cols = 3;
    assert!(l.fit(1.0).per >= 1);
}

/* TEXT_SCALE=1.25 (review aid, not for UI-H): every scene at that Text
 * Size, to look for clipped or overlapping text. */
fn forced_text_scale() -> Option<f32> {
    std::env::var("TEXT_SCALE").ok().and_then(|v| v.parse().ok())
}

/* Same as nuubui-home library.rs sync_focus: card focus lives in the models. */
fn sync_focus(ui: &HomeWindow) {
    let row = ui.get_home_row();
    for (model, active, index) in [
        (ui.get_home_recent(), row == 0, ui.get_home_recent_index()),
        (ui.get_home_systems(), row == 1, ui.get_home_systems_index()),
        (ui.get_home_collections(), row == 2, ui.get_home_collections_index()),
        (ui.get_home_apps(), row == 3, ui.get_home_apps_index()),
        (ui.get_library_games(), true, ui.get_library_index()),
    ] {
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
}
