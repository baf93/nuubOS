/*
 * Third-party applications the image downloads on request (KOReader, 4.14):
 * the nuubUI page of one of them, under its own name like Steam Link (user
 * decision 2026-12-22: nuubOS does not hide that it is someone else's
 * application).
 *
 * nuubos-portsd owns everything: its manifest in the image names the
 * official release (GET=), portsd downloads it with nuubos-app-get, checks
 * for a newer one, removes it and runs it in its sandbox like a port. This
 * page only shows the portsd snapshot (its app_get= lines, handed over by
 * library.rs's ports listener) and sends APP_* commands.
 *
 * Application page (AppPage) at the PortMaster page's settings-view 74,
 * rows in gen-index: absent → Download; installing → progress (A cancels);
 * installed → Open, Update / Check for Updates, Remove (second press; the
 * user's files stay).
 */

use crate::{move_model_selection, navigate_settings_view, play_ui_sound, tr, tr_arg, write_ui_context, DetailAction,
    DetailChip, HomeWindow};
use slint::{ComponentHandle, ModelRc, SharedString, VecModel};
use std::cmp::Ordering as CmpOrdering;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;
use std::thread;

const VIEW: i32 = crate::portmasterui::VIEW;

/* The page owns Home input. */
pub static ACTIVE: AtomicBool = AtomicBool::new(false);
static REMOVE_ARMED: AtomicBool = AtomicBool::new(false);
/* The application the page shows. */
static CURRENT: Mutex<String> = Mutex::new(String::new());

/* app_get=<id>\t<installed>\t<latest>\t<job>\t<progress>\t<error> */
#[derive(Clone, Default, PartialEq)]
pub struct GetApp {
    pub id: String,
    pub version: String,
    pub latest: String,
    pub job: String,
    pub progress: i32,
    pub error: String,
}

pub static APPS: Mutex<Vec<GetApp>> = Mutex::new(Vec::new());

pub fn parse(block: &str) -> Vec<GetApp> {
    block
        .lines()
        .filter_map(|l| l.strip_prefix("app_get="))
        .map(|v| {
            let f: Vec<&str> = v.split('\t').collect();
            let at = |i: usize| f.get(i).copied().unwrap_or("").to_owned();
            GetApp {
                id: at(0),
                version: at(1),
                latest: at(2),
                job: at(3),
                progress: at(4).parse().unwrap_or(-1),
                error: at(5),
            }
        })
        .collect()
}

/* A Home card of one of them (its page opens instead of a launch). */
pub fn is_get_app(id: &str) -> bool {
    APPS.lock().unwrap().iter().any(|a| a.id == id)
}

fn current() -> Option<GetApp> {
    let id = CURRENT.lock().unwrap().clone();
    APPS.lock().unwrap().iter().find(|a| a.id == id).cloned()
}

/* Release tags: "v2026.07.1" > "v2026.06.3", numerically per component. */
fn compare_versions(a: &str, b: &str) -> CmpOrdering {
    let parse = |v: &str| {
        v.trim_start_matches('v').split(['.', '-']).map(|p| p.parse::<u64>().unwrap_or(0)).collect::<Vec<_>>()
    };
    parse(a).cmp(&parse(b))
}

fn update_available(a: &GetApp) -> bool {
    !a.latest.is_empty() && !a.version.is_empty() && compare_versions(&a.latest, &a.version) == CmpOrdering::Greater
}

fn page_state(a: &GetApp) -> &'static str {
    if a.job == "installing" {
        "installing"
    } else if !a.version.is_empty() {
        "installed"
    } else {
        "absent"
    }
}

fn page_actions(a: &GetApp) -> Vec<&'static str> {
    match page_state(a) {
        "installing" => vec!["cancel"],
        "installed" => vec!["open", "update", "remove"],
        _ => vec!["download"],
    }
}

/* The application's name as its manifest gives it (not translated). */
fn app_name(id: &str) -> String {
    match id {
        "koreader" => "KOReader".to_owned(),
        _ => id.to_owned(),
    }
}

fn description(ui: &HomeWindow, id: &str) -> String {
    let about = match id {
        "koreader" => tr(
            ui,
            1591,
            "Open-source e-book reader for EPUB, PDF, comics and more. Each profile keeps its own reading progress.",
        ),
        _ => String::new(),
    };
    let third = tr(ui, 1590, "Third-party application: nuubOS downloads its official release and does not change it");
    if about.is_empty() {
        third
    } else {
        format!("{about}\n{third}")
    }
}

fn open_caption(ui: &HomeWindow, id: &str) -> String {
    match id {
        "koreader" => tr(ui, 1592, "Books from the books folder of the SD card or from the web interface"),
        _ => String::new(),
    }
}

fn remove_caption(ui: &HomeWindow, id: &str) -> String {
    match id {
        "koreader" => tr(ui, 1593, "The books stay in the books folder"),
        _ => String::new(),
    }
}

fn error_text(ui: &HomeWindow, name: &str, error: &str) -> String {
    match error {
        "" => String::new(),
        "space" => tr(ui, 493, "Not enough free space"),
        "network" => tr(ui, 494, "Check the network connection"),
        _ => tr_arg(ui, 1587, "{0} could not be downloaded", name),
    }
}

fn action(icon: i32, label: String, primary: bool) -> DetailAction {
    DetailAction { icon, label: label.into(), primary, on: false, enabled: true, armed: false, busy: false }
}

fn send(command: String) {
    thread::spawn(move || {
        let _ = crate::library::ports_command(&command);
    });
}

/* A new snapshot from portsd. */
pub fn apply(ui: &HomeWindow, apps: Vec<GetApp>) {
    let changed = {
        let mut cur = APPS.lock().unwrap();
        let changed = *cur != apps;
        *cur = apps;
        changed
    };
    if !changed || !ACTIVE.load(Ordering::SeqCst) {
        return;
    }
    let Some(a) = current() else { return };
    let count = page_actions(&a).len() as i32;
    if ui.get_gen_index() >= count {
        ui.set_gen_index(count - 1);
        REMOVE_ARMED.store(false, Ordering::SeqCst);
    }
    refresh(ui);
}

/* The page from the snapshot (AppPage). */
pub fn refresh(ui: &HomeWindow) {
    if !ACTIVE.load(Ordering::SeqCst) {
        return;
    }
    let id = CURRENT.lock().unwrap().clone();
    let a = current().unwrap_or(GetApp { id: id.clone(), progress: -1, ..Default::default() });
    let name = app_name(&id);
    let mut meta = String::new();
    let mut chips: Vec<DetailChip> = Vec::new();
    let mut actions: Vec<DetailAction> = Vec::new();
    let mut captions: Vec<SharedString> = Vec::new();
    let mut progress = -1.0;
    let mut progress_label = String::new();
    match page_state(&a) {
        "installing" => {
            let percent = a.progress.max(0);
            progress = percent as f32 / 100.0;
            progress_label = format!("{} • {}%", tr_arg(ui, 1586, "Downloading {0}", &name), percent);
            actions.push(action(7, tr(ui, 482, "Press to cancel"), true));
            captions.push(SharedString::new());
        }
        "installed" => {
            let version = format!("{} {}", tr(ui, 485, "Version"), a.version.trim_start_matches('v'));
            meta = version.clone();
            if a.job == "checking" {
                chips.push(DetailChip { icon: 6, text: tr(ui, 488, "Checking…").into(), warn: false });
            } else if !a.latest.is_empty() && !update_available(&a) {
                chips.push(DetailChip { icon: 6, text: tr(ui, 489, "Up to date").into(), warn: false });
            }
            /* An update that failed. */
            if !a.error.is_empty() {
                chips.push(DetailChip { icon: 13, text: error_text(ui, &name, &a.error).into(), warn: true });
            }
            actions.push(action(0, tr_arg(ui, 1588, "Open {0}", &name), true));
            captions.push(open_caption(ui, &id).into());
            let update = if update_available(&a) {
                tr_arg(ui, 486, "Update to {0}", a.latest.trim_start_matches('v'))
            } else {
                tr(ui, 487, "Check for Updates")
            };
            actions.push(action(5, update, false));
            captions.push(version.into());
            let armed = REMOVE_ARMED.load(Ordering::SeqCst);
            let mut remove = action(10, tr_arg(ui, 1589, "Remove {0}", &name), false);
            remove.armed = armed;
            remove.busy = a.job == "removing";
            actions.push(remove);
            captions.push(if armed { tr(ui, 191, "Press again to confirm") } else { remove_caption(ui, &id) }.into());
        }
        _ => {
            let detail = error_text(ui, &name, &a.error);
            if !detail.is_empty() {
                chips.push(DetailChip { icon: 13, text: detail.clone().into(), warn: true });
            }
            actions.push(action(4, tr_arg(ui, 1585, "Download {0}", &name), true));
            captions.push(detail.into());
        }
    }
    ui.set_app_page_kicker(name.to_uppercase().into());
    ui.set_app_page_title(name.into());
    ui.set_app_page_meta(meta.into());
    ui.set_app_page_description(description(ui, &id).into());
    ui.set_app_page_chips(ModelRc::from(Rc::new(VecModel::from(chips))));
    ui.set_app_page_entries(ModelRc::default());
    ui.set_app_page_actions(ModelRc::from(Rc::new(VecModel::from(actions))));
    ui.set_app_page_captions(ModelRc::from(Rc::new(VecModel::from(captions))));
    ui.set_app_page_pin("".into());
    ui.set_app_page_progress(progress);
    ui.set_app_page_progress_label(progress_label.into());
}

pub fn open(ui: &HomeWindow, id: &str) {
    *CURRENT.lock().unwrap() = id.to_owned();
    ACTIVE.store(true, Ordering::SeqCst);
    REMOVE_ARMED.store(false, Ordering::SeqCst);
    ui.set_getapp_active(true);
    ui.set_gen_index(0);
    ui.set_gen_notice("".into());
    navigate_settings_view(ui, VIEW);
    ui.set_settings_open(true);
    write_ui_context(id);
    refresh(ui);
    /* One request to its releases: is there a newer one? */
    if let Some(a) = current() {
        if !a.version.is_empty() && a.job == "idle" {
            send(format!("APP_CHECK\t{id}"));
        }
    }
}

/* Back to Home (also when the user picker takes over). */
pub fn leave(ui: &HomeWindow) {
    ACTIVE.store(false, Ordering::SeqCst);
    navigate_settings_view(ui, 0);
    ui.set_settings_selected_index(0);
    ui.set_settings_open(false);
    ui.set_getapp_active(false);
    write_ui_context("home");
}

fn launch(ui: &HomeWindow, id: String) {
    let weak = ui.as_weak();
    ui.set_gen_notice("".into());
    thread::spawn(move || {
        let reply = crate::library::ports_command(&format!("LAUNCH_APP\t{id}")).unwrap_or_default();
        if reply.trim() == "OK" || reply.trim() == "ERR busy" {
            /* Started (Home hides under it), or a double press. */
            return;
        }
        eprintln!("home: {id} launch failed={}", reply.trim());
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                play_ui_sound("error");
                ui.set_gen_notice(tr(&ui, 1571, "The application could not be started").into());
            }
        });
    });
}

pub fn handle_action(ui: &HomeWindow, action: &str) {
    let id = CURRENT.lock().unwrap().clone();
    let a = current().unwrap_or(GetApp { id: id.clone(), progress: -1, ..Default::default() });
    let index = ui.get_gen_index();
    let count = page_actions(&a).len() as i32;
    play_ui_sound(action);
    match action {
        "menu_up" | "menu_down" | "menu_left" | "menu_right" => {
            let back = action == "menu_up" || action == "menu_left";
            ui.set_gen_index(move_model_selection(index, count, if back { -1 } else { 1 }));
            REMOVE_ARMED.store(false, Ordering::SeqCst);
            ui.set_gen_notice("".into());
            refresh(ui);
            return;
        }
        "menu_back" => {
            leave(ui);
            return;
        }
        "menu_confirm" => {}
        _ => return,
    }
    ui.set_gen_notice("".into());
    let key = page_actions(&a).get(index.max(0) as usize).copied().unwrap_or("");
    match key {
        "download" => send(format!("APP_INSTALL\t{id}")),
        "cancel" => send(format!("APP_CANCEL\t{id}")),
        "open" => launch(ui, id),
        "update" if a.job != "idle" => {}
        "update" if update_available(&a) => send(format!("APP_INSTALL\t{id}")),
        "update" => send(format!("APP_CHECK\t{id}")),
        "remove" if a.job != "idle" => {}
        "remove" if REMOVE_ARMED.load(Ordering::SeqCst) => {
            REMOVE_ARMED.store(false, Ordering::SeqCst);
            ui.set_gen_index(0);
            send(format!("APP_REMOVE\t{id}"));
        }
        "remove" => REMOVE_ARMED.store(true, Ordering::SeqCst),
        _ => {}
    }
    refresh(ui);
}
