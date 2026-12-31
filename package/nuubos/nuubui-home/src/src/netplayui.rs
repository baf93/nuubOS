/*
 * Netplay (Home application "Netplay"): RetroArch netplay games hosted on
 * the local network, to join from Home without RetroArch's menu.
 *
 * nuubos-emud owns netplay: NETPLAY_HOSTS is its LAN discovery (RetroArch's
 * protocol, so a RetroArch on a PC is found too), matched to this library
 * (libraryd MATCH) and to the host's emulator; joining is a LAUNCH with
 * "connect:<address>:<port>:<core>". Hosting is the Quick Menu's GAME →
 * Netplay → Host Game over a running game. The page is the application
 * page (AppPage, apppage.rs look) at settings-view 72: the games found
 * (entries), then Search Again; it searches when it opens.
 *
 * Direct network (nuubos-wifid, direct.h): two consoles without a router.
 * One opens it here and shows its name and code, the other one finds it among
 * the entries and joins with the code; from there on the page works as at
 * home. It stays open when the page closes, for the game.
 */

use crate::{
    move_model_selection, navigate_settings_view, open_system_keyboard, play_ui_sound, tr, tr_arg, write_ui_context,
    AppEntry, DetailAction, HomeWindow,
};
use slint::{ComponentHandle, ModelRc, SharedString, VecModel};
use std::cell::RefCell;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixStream;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::thread;
use std::time::Duration;

pub const VIEW: i32 = 72;
pub const KEYBOARD_CODE: i32 = 41;

/* The Netplay page owns Home input. */
pub static ACTIVE: AtomicBool = AtomicBool::new(false);
/* One more every time the page opens: the watcher of the one before ends. */
static OPENED: AtomicU32 = AtomicU32::new(0);

#[derive(Clone, Default)]
struct Host {
    address: String,
    port: String,
    nick: String,
    emulator: String,
    content: String,
    game: String,
    core: String,
    password: bool,
    title: String,
    system_name: String,
}

impl Host {
    fn joinable(&self) -> bool {
        !self.game.is_empty() && !self.core.is_empty() && !self.password
    }
}

/* GetDirect of nuubos-wifid. */
#[derive(Clone, Default, PartialEq)]
struct Direct {
    supported: bool,
    role: String,
    up: bool,
    name: String,
    code: String,
    guests: i32,
    ended: String,
}

#[derive(Default)]
struct State {
    hosts: Vec<Host>,
    /* The other consoles' direct networks. */
    networks: Vec<String>,
    direct: Direct,
    /* The one being joined: its code is typed, or it did not work. */
    joining: String,
    searching: bool,
    searched: bool,
}

thread_local! {
    static STATE: RefCell<State> = RefCell::new(State::default());
}

fn request(socket: &str, line: &str, timeout: u64) -> String {
    let Ok(mut stream) = UnixStream::connect(socket) else { return String::new() };
    let _ = stream.set_read_timeout(Some(Duration::from_secs(timeout)));
    if stream.write_all(format!("{line}\n").as_bytes()).is_err() {
        return String::new();
    }
    let mut reply = String::new();
    for line in BufReader::new(stream).lines().map_while(Result::ok) {
        let done = line == "end=1" || line.starts_with("ERR") || line.starts_with("OK");
        reply.push_str(&line);
        reply.push('\n');
        if done {
            break;
        }
    }
    reply
}

/* emud's discovery, then each matched game's title from libraryd. */
fn discover() -> Vec<Host> {
    let reply = request("/run/nuubos/emud.sock", "NETPLAY_HOSTS", 6);
    reply
        .lines()
        .filter_map(|l| l.strip_prefix("host="))
        .filter_map(|v| {
            let f: Vec<&str> = v.split('\t').collect();
            if f.len() < 9 {
                return None;
            }
            let mut h = Host {
                address: f[0].into(),
                port: f[1].into(),
                nick: f[2].into(),
                emulator: f[3].into(),
                content: f[4].into(),
                game: f[5].into(),
                core: f[7].into(),
                password: f[8] == "1",
                ..Default::default()
            };
            if !h.game.is_empty() {
                let details = request("/run/nuubos/libraryd.sock", &format!("DETAILS\t{}", h.game), 3);
                for line in details.lines() {
                    if let Some(g) = line.strip_prefix("game=") {
                        h.title = g.split('\t').nth(2).unwrap_or("").to_owned();
                    } else if let Some(n) = line.strip_prefix("system_name=") {
                        h.system_name = n.to_owned();
                    }
                }
            }
            if h.title.is_empty() {
                /* Not in this library: the host's file name. */
                h.title = h.content.rsplit_once('.').map(|(s, _)| s).unwrap_or(&h.content).to_owned();
            }
            Some(h)
        })
        .collect()
}

/* A method of nuubos-wifid; its error's text when it refuses. */
fn wifi<A, R>(method: &str, arguments: &A) -> Result<R, String>
where
    A: zbus::export::serde::Serialize + zbus::zvariant::DynamicType,
    R: for<'d> zbus::zvariant::DynamicDeserialize<'d>,
{
    let connection = crate::bus::system().map_err(|e| e.to_string())?;
    let proxy = crate::wifi_proxy(&connection).map_err(|e| e.to_string())?;
    proxy.call::<_, _, R>(method, arguments).map_err(|e| e.to_string())
}

fn read_direct() -> Direct {
    match wifi::<_, (bool, String, bool, String, String, i32, String)>("GetDirect", &()) {
        Ok((supported, role, up, name, code, guests, ended)) => Direct { supported, role, up, name, code, guests, ended },
        Err(_) => Direct::default(),
    }
}

/* The networks nearby; a scan first, which takes the radio away from the
 * network it is on for some seconds: after the search for games. */
fn direct_networks() -> Vec<String> {
    if wifi::<_, ()>("Scan", &()).is_ok() {
        thread::sleep(Duration::from_secs(4));
    }
    wifi::<_, Vec<(String, String, i32, bool, bool)>>("GetDirectNetworks", &())
        .map(|rows| rows.into_iter().map(|r| r.0).collect())
        .unwrap_or_default()
}

/* Follows the direct network while the page is open. */
fn watch(ui: &HomeWindow) {
    let opened = OPENED.fetch_add(1, Ordering::SeqCst) + 1;
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut last: Option<Direct> = None;
        while ACTIVE.load(Ordering::SeqCst) && OPENED.load(Ordering::SeqCst) == opened {
            let now = read_direct();
            if last.as_ref() != Some(&now) {
                let (weak, next) = (weak.clone(), now.clone());
                let first = last.is_none();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        direct_changed(&ui, next, first);
                    }
                });
                last = Some(now);
            }
            thread::sleep(Duration::from_secs(1));
        }
    });
}

fn direct_changed(ui: &HomeWindow, now: Direct, first: bool) {
    let (before, joining) = STATE.with(|st| {
        let mut st = st.borrow_mut();
        if !now.role.is_empty() {
            st.networks.clear();
        }
        (std::mem::replace(&mut st.direct, now.clone()), st.joining.clone())
    });
    if !first && now.role.is_empty() && !before.role.is_empty() {
        let text = match now.ended.as_str() {
            "code" => tr(ui, 1632, "Wrong code"),
            "lost" => tr(ui, 1634, "The other console closed the direct network"),
            "alone" => tr(ui, 1635, "Nobody joined: the direct network was closed"),
            "failed" if before.role == "guest" => tr_arg(ui, 1633, "Could not connect to {0}", &joining),
            "failed" => tr(ui, 1636, "The direct network could not be opened"),
            _ => String::new(),
        };
        if !text.is_empty() {
            play_ui_sound("error");
        }
        ui.set_gen_notice(text.into());
        STATE.with(|st| st.borrow_mut().hosts.clear());
    }
    keep_index(ui);
    refresh(ui);
    /* Connected: the other console's games. */
    if !first && now.up && (!before.up || now.guests > before.guests) && (now.role == "guest" || now.guests > 0) {
        search(ui);
    }
}

/* What the page asks nuubos-wifid for, off the UI thread. */
fn direct_command(ui: &HomeWindow, method: &'static str, name: String, code: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = if method == "DirectJoin" {
            wifi::<_, ()>(method, &(name.as_str(), code.as_str()))
        } else {
            wifi::<_, ()>(method, &())
        };
        let Err(error) = result else { return };
        eprintln!("home: {method} failed={error}");
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                play_ui_sound("error");
                ui.set_gen_notice(
                    if error.contains("Wi-Fi is disabled") {
                        tr(&ui, 1637, "Turn on Wi-Fi first")
                    } else {
                        tr(&ui, 1636, "The direct network could not be opened")
                    }
                    .into(),
                );
            }
        });
    });
}

/* The code, typed on the system keyboard. */
pub fn keyboard_done(ui: &HomeWindow, value: String) {
    let code: String = value.chars().filter(|c| !c.is_whitespace()).collect();
    navigate_settings_view(ui, VIEW);
    ui.set_keyboard_value("".into());
    if code.len() != 6 || !code.bytes().all(|c| c.is_ascii_digit()) {
        play_ui_sound("error");
        ui.set_gen_notice(tr(ui, 1631, "The code has 6 digits").into());
    } else {
        let name = STATE.with(|st| st.borrow().joining.clone());
        ui.set_gen_notice(tr_arg(ui, 254, "Connecting to {0}…", &name).into());
        direct_command(ui, "DirectJoin", name, code);
    }
    refresh(ui);
}

fn search(ui: &HomeWindow) {
    if STATE.with(|st| std::mem::replace(&mut st.borrow_mut().searching, true)) {
        return;
    }
    ui.set_gen_notice("".into());
    refresh(ui);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let hosts = discover();
        let direct = read_direct();
        let nearby = direct.supported && direct.role.is_empty();
        let found = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.hosts = hosts;
                st.searching = nearby;
                st.searched = true;
            });
            if let Some(ui) = found.upgrade() {
                keep_index(&ui);
                refresh(&ui);
            }
        });
        if !nearby {
            return;
        }
        let networks = direct_networks();
        let _ = slint::invoke_from_event_loop(move || {
            STATE.with(|st| {
                let mut st = st.borrow_mut();
                st.searching = false;
                if st.direct.role.is_empty() {
                    st.networks = networks;
                }
            });
            if let Some(ui) = weak.upgrade() {
                keep_index(&ui);
                refresh(&ui);
            }
        });
    });
}

/* Games, direct networks, Search Again, and the direct network's button. */
#[derive(Clone, Copy, PartialEq, Debug)]
enum Row {
    Game(usize),
    Network(usize),
    Search,
    Direct,
}

fn row_at(games: usize, networks: usize, index: i32) -> Row {
    let i = index.max(0) as usize;
    if i < games {
        Row::Game(i)
    } else if i < games + networks {
        Row::Network(i - games)
    } else if i == games + networks {
        Row::Search
    } else {
        Row::Direct
    }
}

fn row_count() -> i32 {
    STATE.with(|st| {
        let st = st.borrow();
        (st.hosts.len() + st.networks.len()) as i32 + if st.direct.supported { 2 } else { 1 }
    })
}

fn keep_index(ui: &HomeWindow) {
    if ACTIVE.load(Ordering::SeqCst) {
        ui.set_gen_index(ui.get_gen_index().clamp(0, (row_count() - 1).max(0)));
    }
}

/* "123456" as it is read out. */
fn spaced(code: &str) -> String {
    if code.len() == 6 { format!("{} {}", &code[..3], &code[3..]) } else { code.to_owned() }
}

/* The page from the state (AppPage). */
pub fn refresh(ui: &HomeWindow) {
    if !ACTIVE.load(Ordering::SeqCst) {
        return;
    }
    let (hosts, networks, direct, searching, searched) = STATE.with(|st| {
        let st = st.borrow();
        (st.hosts.clone(), st.networks.clone(), st.direct.clone(), st.searching, st.searched)
    });
    let mut entries: Vec<AppEntry> = hosts
        .iter()
        .map(|h| {
            let state = if h.game.is_empty() {
                tr(ui, 1266, "Not in your library")
            } else if h.core.is_empty() {
                tr_arg(ui, 1267, "Needs the emulator {0}", &h.emulator)
            } else if h.password {
                tr(ui, 1274, "Needs a password")
            } else {
                tr(ui, 1269, "Join")
            };
            let hosted = tr_arg(ui, 1268, "Hosted by {0}", &h.nick);
            let detail = if h.system_name.is_empty() { hosted.clone() } else { format!("{hosted} • {}", h.system_name) };
            AppEntry {
                title: h.title.clone().into(),
                detail: detail.clone().into(),
                value: state.clone().into(),
                icon: 11,
                good: h.joinable(),
                caption: format!("{detail} • {}:{}", h.address, h.port).into(),
            }
        })
        .collect();
    let direct_label = tr(ui, 1624, "Direct Network");
    entries.extend(networks.iter().map(|name| AppEntry {
        title: name.clone().into(),
        detail: direct_label.clone().into(),
        value: tr(ui, 1269, "Join").into(),
        icon: 40,
        good: true,
        caption: direct_label.clone().into(),
    }));
    let mut again = DetailAction {
        icon: 17,
        label: tr(ui, 1263, "Search Again").into(),
        primary: entries.is_empty(),
        on: false,
        enabled: !searching,
        armed: false,
        busy: searching,
    };
    if searching {
        again.label = tr(ui, 1264, "Searching for netplay games…").into();
    }
    let mut actions = vec![again];
    let mut captions = vec![SharedString::new()];
    if direct.supported {
        let label = match direct.role.as_str() {
            "host" => tr(ui, 1626, "Close Direct Network"),
            "guest" => tr(ui, 1627, "Leave Direct Network"),
            _ => tr(ui, 1625, "Create Direct Network"),
        };
        actions.push(DetailAction { icon: 40, label: label.into(), primary: entries.is_empty(), on: false, enabled: true, armed: false, busy: false });
        captions.push(
            if direct.role.is_empty() {
                tr(ui, 1628, "Without a router: this console becomes a Wi-Fi network for the other one")
            } else {
                tr(ui, 1640, "Your usual Wi-Fi comes back by itself")
            }
            .into(),
        );
    }
    let together = direct.up && (direct.role == "guest" || direct.guests > 0);
    let pin = if direct.role == "host" && direct.up && direct.guests == 0 { spaced(&direct.code) } else { String::new() };
    let description = if direct.role == "host" && !direct.up {
        tr(ui, 1639, "Opening the direct network…")
    } else if direct.role == "guest" && !direct.up {
        tr_arg(ui, 254, "Connecting to {0}…", &direct.name)
    } else if together && entries.is_empty() && !searching {
        tr(ui, 1638, "The two consoles are connected. Start a game on one of them and choose Host Game in its Quick Menu; it then appears here on the other one.")
    } else if searching && entries.is_empty() {
        tr(ui, 1264, "Searching for netplay games…")
    } else if searched && entries.is_empty() {
        tr(ui, 1265, "No games found. On the other console, start a game and choose Host Game in its Quick Menu.")
    } else {
        tr(ui, 1262, "Play together with consoles on the same network running nuubOS or RetroArch.")
    };
    ui.set_app_page_kicker(tr(ui, 1239, "Netplay").to_uppercase().into());
    ui.set_app_page_title(tr(ui, 1239, "Netplay").into());
    ui.set_app_page_meta(if direct.role.is_empty() { String::new() } else { format!("{direct_label} • {}", direct.name) }.into());
    ui.set_app_page_description(description.into());
    ui.set_app_page_chips(ModelRc::default());
    ui.set_app_page_entries(ModelRc::from(Rc::new(VecModel::from(entries))));
    ui.set_app_page_actions(ModelRc::from(Rc::new(VecModel::from(actions))));
    ui.set_app_page_captions(ModelRc::from(Rc::new(VecModel::from(captions))));
    ui.set_app_page_pin(pin.into());
    ui.set_app_page_pin_label(
        tr_arg(ui, 1629, "On the other console open Netplay, choose {0} and enter this code", &direct.name).into(),
    );
    ui.set_app_page_progress(-1.0);
    ui.set_app_page_progress_label("".into());
}

pub fn open(ui: &HomeWindow) {
    ACTIVE.store(true, Ordering::SeqCst);
    ui.set_netplay_active(true);
    ui.set_gen_index(0);
    ui.set_gen_notice("".into());
    navigate_settings_view(ui, VIEW);
    ui.set_settings_open(true);
    write_ui_context("netplay");
    STATE.with(|st| st.borrow_mut().networks.clear());
    refresh(ui);
    watch(ui);
    search(ui);
}

/* Back to Home (also when the user picker takes over). */
pub fn leave(ui: &HomeWindow) {
    ACTIVE.store(false, Ordering::SeqCst);
    navigate_settings_view(ui, 0);
    ui.set_settings_selected_index(0);
    ui.set_settings_open(false);
    ui.set_netplay_active(false);
    write_ui_context("home");
}

fn join(ui: &HomeWindow, h: &Host) {
    if !h.joinable() {
        play_ui_sound("error");
        ui.set_gen_notice(tr(ui, 1270, "The game could not be joined").into());
        return;
    }
    let mode = format!("new\tconnect:{}:{}:{}", h.address, h.port, h.core);
    let game = h.game.clone();
    leave(ui);
    crate::library::launch_with_mode(ui, &game, true, &mode);
}

pub fn handle_action(ui: &HomeWindow, action: &str) {
    /* The keyboard for the code owns the buttons (the list behind took them:
     * user, 2026-12-31); Back closes it and the page stays. */
    if ui.get_settings_view() == 6 {
        play_ui_sound(action);
        if !crate::keyboard_press(ui, action) && action == "menu_back" {
            ui.set_keyboard_value("".into());
            navigate_settings_view(ui, VIEW);
        }
        return;
    }
    let count = row_count();
    let index = ui.get_gen_index();
    match action {
        "menu_up" | "menu_down" | "menu_left" | "menu_right" => {
            play_ui_sound(action);
            let back = action == "menu_up" || action == "menu_left";
            ui.set_gen_index(move_model_selection(index, count, if back { -1 } else { 1 }));
            ui.set_gen_notice("".into());
        }
        "menu_back" => {
            play_ui_sound(action);
            leave(ui);
        }
        "menu_confirm" => {
            let (games, networks) = STATE.with(|st| (st.borrow().hosts.len(), st.borrow().networks.len()));
            match row_at(games, networks, index) {
                Row::Game(i) => {
                    let Some(h) = STATE.with(|st| st.borrow().hosts.get(i).cloned()) else { return };
                    if h.joinable() {
                        play_ui_sound(action);
                    }
                    join(ui, &h);
                }
                Row::Network(i) => {
                    play_ui_sound(action);
                    let name = STATE.with(|st| {
                        let mut st = st.borrow_mut();
                        st.joining = st.networks.get(i).cloned().unwrap_or_default();
                        st.joining.clone()
                    });
                    ui.set_gen_notice("".into());
                    open_system_keyboard(ui, &tr_arg(ui, 1630, "6-digit code of {0}", &name), KEYBOARD_CODE, VIEW, "number", "");
                }
                Row::Search => {
                    play_ui_sound(action);
                    search(ui);
                }
                Row::Direct => {
                    play_ui_sound(action);
                    ui.set_gen_notice("".into());
                    let open = STATE.with(|st| st.borrow().direct.role.is_empty());
                    direct_command(ui, if open { "DirectHost" } else { "DirectLeave" }, String::new(), String::new());
                }
            }
        }
        _ => {}
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rows_in_their_order() {
        assert_eq!([0, 1, 2, 3, 4].map(|i| row_at(1, 2, i)), [Row::Game(0), Row::Network(0), Row::Network(1), Row::Search, Row::Direct]);
        assert_eq!([0, 1].map(|i| row_at(0, 0, i)), [Row::Search, Row::Direct]);
    }

    #[test]
    fn a_code_is_shown_in_two_halves() {
        assert_eq!(spaced("004213"), "004 213");
    }
}
