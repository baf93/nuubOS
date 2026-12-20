/*
 * ZeroTier in nuubUI (GitHub #63): Settings → Connectivity, SERVICES row
 * ZeroTier and its page (settings-view 79, generic rows).
 *
 * nuubos-ztd owns the capability: this module subscribes to its snapshot
 * (/run/nuubos/ztd.sock, SUBSCRIBE), shows it and sends its commands. No
 * polling: networks, their status and addresses arrive as new snapshots.
 *
 * Rows: ZeroTier on/off (status) | Node ID (what a network's admin
 * approves) | Join Network (the system keyboard asks for the 16-character
 * Network ID) | one row per joined network: name or ID, its address, its
 * status; A arms Leave, a second A leaves.
 */

use crate::gameui::{apply_rows, arm_or, armed, armed_detail, nav, notice, row, toggle};
use crate::{open_system_keyboard, tr, tr_arg, GenRow, HomeWindow};
use slint::ComponentHandle;
use std::cell::RefCell;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixStream;
use std::thread;
use std::time::Duration;

const SOCKET: &str = "/run/nuubos/ztd.sock";
pub const VIEW: i32 = 79;
pub const KEYBOARD_NETWORK: i32 = 40;

#[derive(Clone, Default)]
struct Network {
    id: String,
    name: String,
    status: String,
    addresses: Vec<String>,
}

#[derive(Clone, Default)]
struct Snapshot {
    enabled: bool,
    ready: bool,
    failed: bool,
    node: String,
    online: bool,
    networks: Vec<Network>,
}

thread_local! {
    static STATE: RefCell<Snapshot> = RefCell::new(Snapshot::default());
}

fn parse(text: &str) -> Snapshot {
    let mut s = Snapshot::default();
    for line in text.lines() {
        let Some((k, v)) = line.split_once('=') else { continue };
        match k {
            "enabled" => s.enabled = v == "1",
            "ready" => s.ready = v == "1",
            "failed" => s.failed = v == "1",
            "node" => s.node = v.to_owned(),
            "online" => s.online = v == "1",
            "network" => {
                let f: Vec<&str> = v.split('\t').collect();
                if f.len() >= 4 {
                    s.networks.push(Network {
                        id: f[0].to_owned(),
                        name: f[1].to_owned(),
                        status: f[2].to_owned(),
                        addresses: f[3].split(',').filter(|a| !a.is_empty()).map(str::to_owned).collect(),
                    });
                }
            }
            _ => {}
        }
    }
    s
}

/* ---------------------------------------------------------------- */
/* Service                                                          */
/* ---------------------------------------------------------------- */

/* Follows the snapshot for the whole session (nuubos-ztd only writes when
 * something changed). Reconnects with a growing pause if ztd is absent. */
pub fn start_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let mut pause = 500;
        loop {
            if let Ok(mut s) = UnixStream::connect(SOCKET) {
                if s.write_all(b"SUBSCRIBE\n").is_ok() {
                    pause = 500;
                    let mut buf = String::new();
                    for line in BufReader::new(s).lines() {
                        let Ok(l) = line else { break };
                        if l == "end=1" {
                            let snap = parse(&buf);
                            buf.clear();
                            let w = weak.clone();
                            let _ = slint::invoke_from_event_loop(move || {
                                if let Some(ui) = w.upgrade() {
                                    apply(&ui, snap);
                                }
                            });
                        } else {
                            buf.push_str(&l);
                            buf.push('\n');
                        }
                    }
                }
            }
            thread::sleep(Duration::from_millis(pause));
            pause = (pause * 2).min(30_000);
        }
    });
}

fn request(line: &str) -> String {
    let Ok(mut s) = UnixStream::connect(SOCKET) else { return "ERR service".into() };
    /* DISABLE waits for zerotier-one to stop. */
    s.set_read_timeout(Some(Duration::from_secs(20))).ok();
    if s.write_all(line.as_bytes()).and_then(|_| s.write_all(b"\n")).is_err() {
        return "ERR service".into();
    }
    s.shutdown(std::net::Shutdown::Write).ok();
    let mut reply = String::new();
    let _ = BufReader::new(s).read_line(&mut reply);
    if reply.is_empty() { "ERR service".into() } else { reply.trim().to_owned() }
}

/* Errors show as the page notice; the change itself comes back as a
 * snapshot. */
fn command(ui: &HomeWindow, line: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let reply = request(&line);
        if reply.starts_with("ERR") {
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    let text = if reply == "ERR network-id" {
                        tr(&ui, 1559, "Invalid Network ID")
                    } else {
                        tr(&ui, 93, "Failed")
                    };
                    notice(&ui, text);
                }
            });
        }
    });
}

fn apply(ui: &HomeWindow, snap: Snapshot) {
    STATE.with(|st| *st.borrow_mut() = snap);
    if ui.get_settings_open() && ui.get_settings_view() == VIEW {
        render(ui);
    } else if ui.get_settings_open() && (ui.get_settings_view() == 1 || ui.get_settings_view() == 0) {
        crate::gameui::render(ui);
    }
}

/* ---------------------------------------------------------------- */
/* Status                                                           */
/* ---------------------------------------------------------------- */

fn status_line(ui: &HomeWindow, s: &Snapshot) -> String {
    if s.failed {
        tr(ui, 93, "Failed")
    } else if !s.enabled {
        tr(ui, 1551, "Reach this console from anywhere through your ZeroTier networks")
    } else if !s.ready {
        tr(ui, 1025, "Starting…")
    } else if !s.online {
        tr(ui, 445, "Offline")
    } else if s.networks.iter().any(|n| n.status == "OK") {
        tr(ui, 198, "Connected")
    } else {
        tr(ui, 444, "Online")
    }
}

fn network_status(ui: &HomeWindow, n: &Network) -> String {
    match n.status.as_str() {
        "OK" => tr(ui, 198, "Connected"),
        "REQUESTING_CONFIGURATION" => tr_arg(ui, 254, "Connecting to {0}…", &n.id),
        "ACCESS_DENIED" => tr(ui, 1556, "Waiting for approval in the network"),
        "NOT_FOUND" => tr(ui, 1557, "Network not found"),
        _ => tr(ui, 93, "Failed"),
    }
}

/* The ZeroTier row of Connectivity → SERVICES: (value, detail). */
pub fn summary(ui: &HomeWindow) -> (String, String) {
    STATE.with(|st| {
        let s = &st.borrow();
        let value = if s.enabled { tr(ui, 222, "On") } else { tr(ui, 54, "Off") };
        let address = s.networks.iter().filter(|n| n.status == "OK").find_map(|n| n.addresses.first().cloned());
        let detail = match address {
            Some(a) if s.enabled && s.ready => a,
            _ => status_line(ui, s),
        };
        (value, detail)
    })
}

/* ---------------------------------------------------------------- */
/* Page                                                             */
/* ---------------------------------------------------------------- */

pub fn render(ui: &HomeWindow) {
    let s = STATE.with(|st| st.borrow().clone());
    let armed = armed();
    let mut rows: Vec<(String, GenRow, bool)> = Vec::new();
    rows.push(("zt-enabled".into(), toggle(tr(ui, 1550, "ZeroTier"), s.enabled, status_line(ui, &s)), true));
    if s.enabled && s.ready {
        /* Selectable (A does nothing) so its hint scrolls when cut. */
        rows.push(("zt-node".into(), row(tr(ui, 1554, "Node ID"), s.node.clone(),
            tr(ui, 1555, "Approve this ID in your network's settings if it asks")), true));
        rows.push(("zt-join".into(), nav(tr(ui, 1552, "Join Network"), String::new()), true));
        for n in &s.networks {
            let key = format!("zt-leave:{}", n.id);
            let title = if n.name.is_empty() { n.id.clone() } else { n.name.clone() };
            let detail = armed_detail(&armed, &key, tr(ui, 1558, "Press again to leave this network"),
                network_status(ui, n));
            rows.push((key, row(title, n.addresses.first().cloned().unwrap_or_default(), detail), true));
        }
    }
    apply_rows(ui, rows, tr(ui, 1550, "ZeroTier").to_uppercase());
}

pub fn page_confirm(ui: &HomeWindow, key: &str) {
    let s = STATE.with(|st| st.borrow().clone());
    match key {
        "zt-enabled" => command(ui, if s.enabled { "DISABLE".into() } else { "ENABLE".into() }),
        "zt-join" => open_system_keyboard(ui, &tr(ui, 1553, "Network ID (16 characters)"), KEYBOARD_NETWORK, VIEW, "text", ""),
        k => {
            if let Some(id) = k.strip_prefix("zt-leave:") {
                if arm_or(ui, k) {
                    command(ui, format!("LEAVE {id}"));
                }
            }
        }
    }
}

/* The Network ID typed on the system keyboard: 16 hex digits (spaces
 * ignored, any case). */
pub fn keyboard_done(ui: &HomeWindow, value: String) {
    let id: String = value.chars().filter(|c| !c.is_whitespace()).collect::<String>().to_ascii_lowercase();
    crate::navigate_settings_view(ui, VIEW);
    render(ui);
    if id.len() != 16 || !id.chars().all(|c| c.is_ascii_hexdigit()) {
        notice(ui, tr(ui, 1559, "Invalid Network ID"));
        return;
    }
    command(ui, format!("JOIN {id}"));
}
