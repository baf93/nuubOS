mod apppage;
mod beacon;
mod bus;
mod castui;
mod datetime;
mod filesui;
mod findui;
mod gameui;
mod kmsui;
mod warm;
mod library;
mod lighting;
mod mediaui;
mod moonlight;
mod netplayui;
mod portmasterui;
mod getappui;
mod qr;
mod splash;
mod splash_core;
mod splash_words;
mod steamlink;
mod studio;
mod storageui;
mod syncui;
mod themes;
mod themelists;
mod tsui;
mod underlay;
mod ztui;
mod webui;
mod terminalui;
slint::include_modules!();

use nuubos_quick_menu::keyboard::{own_button, Keyboard, Kind, Out};

use slint::{ComponentHandle, Image, Model, ModelRc, SharedString, Timer, VecModel};
use std::fs::{self, File};
use std::rc::Rc;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::Ipv4Addr;
use std::path::Path;
use std::os::unix::net::UnixStream;
use std::process::{Command, Stdio};
use std::sync::{
    atomic::{AtomicBool, Ordering},
    Arc, Condvar, Mutex, OnceLock,
};
use std::thread;
use std::time::Duration;

const UI_READY: &str = "/run/nuubos/ui-ready";
const UI_CONTROL: &str = "/run/nuubos/ui-control";
const STATUS_STATE: &str = "/run/nuubos/statusd.state";
const STATUS_SOCKET: &str = "/run/nuubos/statusd.sock";
const SYSTEM_SOCKET: &str = "/run/nuubos/systemd.sock";
const INPUT_SOCKET: &str = "/run/nuubos/inputd.sock";
const DISPLAYCTL: &str = "/usr/bin/nuubos-displayctl";
const AUDIO_TEST_TONE: &str = "/usr/bin/nuubos-audio-test-tone";
const AUDIO_SOCKET: &str = "/run/nuubos/audiod.sock";
const LOCALIZATION_SOCKET: &str = "/run/nuubos/localizationd.sock";
const USERS_SOCKET: &str = "/run/nuubos/usersd.sock";
const REGIONAL_SOCKET: &str = "/run/nuubos/regionald.sock";
const UI_CONTEXT: &str = "/run/nuubos/ui-context";
const I18N_DIR: &str = "/usr/share/nuubos/i18n";


static SYSTEM_INFO_GATE: OnceLock<Arc<(Mutex<bool>, Condvar)>> = OnceLock::new();
/* Initial setup (OOB) is running: controller navigation belongs to it. The
 * state itself is owned by nuubos-usersd (setup_complete). */
static OOB_ACTIVE: AtomicBool = AtomicBool::new(false);
/* The Settings shell input flag of main(), for modules that open Settings
 * themselves (storageui: a new games card's question). */
static SETTINGS_FLAG: OnceLock<Arc<AtomicBool>> = OnceLock::new();
/* The OOB offers a restore from the games card once per session. */
static OOB_RESTORE_OFFERED: AtomicBool = AtomicBool::new(false);

pub(crate) fn oob_active() -> bool {
    OOB_ACTIVE.load(Ordering::SeqCst)
}


/* Open Settings on a page from outside it (Home, an application shell). */
pub(crate) fn open_settings_at(ui: &HomeWindow, view: i32) {
    if let Some(flag) = SETTINGS_FLAG.get() {
        flag.store(true, Ordering::SeqCst);
    }
    navigate_settings_view(ui, view);
    if !ui.get_settings_open() {
        ui.set_settings_open(true);
        write_ui_context("settings");
    }
}
/* The full-screen safe mode screen owns the input (EPIC-050). */
static SAFE_SCREEN: AtomicBool = AtomicBool::new(false);

fn set_system_info_live(active: bool) {
    if let Some(gate) = SYSTEM_INFO_GATE.get() {
        let (lock, cv) = &**gate;
        let mut state = lock.lock().unwrap();
        let changed = *state != active;
        *state = active;
        if changed { cv.notify_one(); }
    }
}

fn start_system_info_live(ui: &HomeWindow, gate: Arc<(Mutex<bool>, Condvar)>) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        let (lock, cv) = &*gate;
        let mut active = lock.lock().unwrap();
        while !*active {
            active = cv.wait(active).unwrap();
        }
        drop(active);

        if let Ok(reply) = system_command("STATUS") {
            let snapshot = parse_system_snapshot(&reply);
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    apply_system_snapshot(&ui, &snapshot);
                }
            });
        }

        let active = lock.lock().unwrap();
        let _ = cv.wait_timeout(active, Duration::from_secs(1)).unwrap();
    });
}

#[derive(Clone)]
struct TopbarState {
    time: String,
    user_name: String,
    wifi_state: String,
    battery_percent: i32,
    battery_state: String,
    battery_health: String,
}

impl Default for TopbarState {
    fn default() -> Self {
        Self {
            time: "--:--".to_owned(),
            user_name: String::new(),
            wifi_state: "disconnected".to_owned(),
            battery_percent: -1,
            battery_state: "unknown".to_owned(),
            battery_health: "unknown".to_owned(),
        }
    }
}

#[derive(Clone)]
struct WifiProductState {
    enabled: bool,
    state: String,
    ssid: String,
    ipv4: String,
    signal_dbm: i32,
}

impl Default for WifiProductState {
    fn default() -> Self {
        Self {
            enabled: false,
            state: "unavailable".to_owned(),
            ssid: String::new(),
            ipv4: String::new(),
            signal_dbm: 0,
        }
    }
}

#[derive(Clone)]
struct BluetoothProductState {
    present: bool,
    powered: bool,
    address: String,
    connected_count: u32,
    paired_count: u32,
}

impl Default for BluetoothProductState {
    fn default() -> Self {
        Self {
            present: false,
            powered: false,
            address: String::new(),
            connected_count: 0,
            paired_count: 0,
        }
    }
}


#[derive(Debug, Clone)]
struct SystemSnapshot {
    version: String,
    profile: String,
    effective_profile: String,
    auto_battery_threshold: i32,
    sleep_after_min: i32,
    charge_limit: i32,
    power_on_hold: i32,
    charge_limit_supported: bool,
    hypersleep: bool,
    fast_startup: bool,
    power_key_sleep: i32,
    lid_wake: bool,
    lid_present: bool,
    /* HDMI 5 V on battery for adapters (kernel 0116 hdmi-5v). */
    hdmi_5v: bool,
    hdmi_5v_supported: bool,
    text_size: i32,
    /* Diagnostic mode (nuubos-systemd): boots still to log, running boot. */
    diag_boots: i32,
    diag_active: bool,
    cpu_freq_khz: i64,
    gpu_freq_hz: i64,
    cpu_temp_millic: i64,
    gpu_temp_millic: i64,
    mem_total_kib: i64,
    mem_available_kib: i64,
    uptime_sec: i64,
    device_model: String,
    kernel: String,
    network: String,
    storage: storageui::Storage,
    idle_stage: String,
}

impl Default for SystemSnapshot {
    fn default() -> Self {
        Self {
            version: "Unavailable".into(),
            profile: "auto".into(),
            effective_profile: "auto".into(),
            auto_battery_threshold: 0,
            sleep_after_min: 0,
            charge_limit: 100,
            power_on_hold: 512,
            charge_limit_supported: false,
            hypersleep: true,
            fast_startup: true,
            power_key_sleep: 1,
            lid_wake: true,
            lid_present: false,
            hdmi_5v: false,
            hdmi_5v_supported: false,
            text_size: 0,
            diag_boots: 0,
            diag_active: false,
            cpu_freq_khz: -1,
            gpu_freq_hz: -1,
            cpu_temp_millic: -1,
            gpu_temp_millic: -1,
            mem_total_kib: -1,
            mem_available_kib: -1,
            uptime_sec: -1,
            device_model: "Unavailable".into(),
            kernel: "Unavailable".into(),
            network: "Unavailable".into(),
            storage: storageui::Storage::default(),
            idle_stage: "active".into(),
        }
    }
}

fn system_command(command: &str) -> Result<String, Box<dyn std::error::Error>> {
    let mut stream = UnixStream::connect(SYSTEM_SOCKET)?;
    stream.set_read_timeout(Some(Duration::from_millis(500)))?;
    stream.set_write_timeout(Some(Duration::from_millis(500)))?;
    stream.write_all(command.as_bytes())?;
    if !command.ends_with('\n') {
        stream.write_all(b"\n")?;
    }
    stream.shutdown(std::net::Shutdown::Write)?;
    let mut reply = String::new();
    stream.read_to_string(&mut reply)?;
    Ok(reply)
}

fn localization_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(LOCALIZATION_SOCKET)?;
    stream.set_read_timeout(Some(Duration::from_millis(500)))?;
    stream.set_write_timeout(Some(Duration::from_millis(500)))?;
    stream.write_all(command.as_bytes())?;
    if !command.ends_with('\n') {
        stream.write_all(b"\n")?;
    }
    stream.shutdown(std::net::Shutdown::Write)?;
    let mut reply = String::new();
    stream.read_to_string(&mut reply)?;
    Ok(reply)
}

fn language_name(code: &str) -> &'static str {
    match code {
        "it" => "Italiano",
        "fr" => "Français",
        "de" => "Deutsch",
        "es" => "Español",
        "es-419" => "Español (Latinoamérica)",
        "pt" => "Português",
        "pt-br" => "Português (Brasil)",
        "nl" => "Nederlands",
        "pl" => "Polski",
        "cs" => "Čeština",
        "sv" => "Svenska",
        "da" => "Dansk",
        "nb" => "Norsk",
        "fi" => "Suomi",
        "hu" => "Magyar",
        "ro" => "Română",
        "tr" => "Türkçe",
        "el" => "Ελληνικά",
        "ru" => "Русский",
        "uk" => "Українська",
        "id" => "Bahasa Indonesia",
        "vi" => "Tiếng Việt",
        "th" => "ไทย",
        "hi" => "हिन्दी",
        "ja" => "日本語",
        "zh-cn" => "简体中文",
        "zh-tw" => "繁體中文",
        "ko" => "한국어",
        _ => "English",
    }
}

fn load_i18n_catalog(code: &str) -> Vec<SharedString> {
    fn load(path: &str) -> Vec<Option<String>> {
        let Ok(file) = File::open(path) else { return Vec::new(); };
        let mut values: Vec<Option<String>> = Vec::new();
        for line in BufReader::new(file).lines() {
            let Ok(line) = line else { continue; };
            if line.trim().is_empty() || line.starts_with('#') { continue; }
            let Some((key, value)) = line.split_once('=') else { continue; };
            let Ok(index) = key.trim().parse::<usize>() else { continue; };
            if values.len() <= index { values.resize(index + 1, None); }
            if !value.is_empty() { values[index] = Some(value.to_owned()); }
        }
        values
    }

    let english = load(&format!("{}/en.lang", I18N_DIR));
    let selected = if code == "en" {
        Vec::new()
    } else {
        load(&format!("{}/{}.lang", I18N_DIR, code))
    };
    let len = english.len().max(selected.len());
    (0..len)
        .map(|index| {
            selected.get(index).and_then(|value| value.clone())
                .or_else(|| english.get(index).and_then(|value| value.clone()))
                .unwrap_or_default()
                .into()
        })
        .collect()
}

fn apply_language(ui: &HomeWindow, code: &str) {
    nuubos_quick_menu::set_language(code);
    let values = load_i18n_catalog(code);
    if !values.is_empty() {
        ui.set_i18n_strings(ModelRc::from(Rc::new(VecModel::from(values))));
    }
    ui.set_ui_language_code(code.into());
    ui.set_ui_language_name(language_name(code).into());
    library::relocalize(ui);
    gameui::relocalize(ui);
    refresh_regional(ui);
}

fn tr(ui: &HomeWindow, index: usize, fallback: &str) -> String {
    ui.get_i18n_strings()
        .row_data(index)
        .map(|value| value.to_string())
        .filter(|value| !value.is_empty())
        .unwrap_or_else(|| fallback.to_owned())
}

fn tr_arg(ui: &HomeWindow, index: usize, fallback: &str, arg: &str) -> String {
    tr(ui, index, fallback).replace("{0}", arg)
}

/* "Connect failed: {0}" for the player: the services' reasons are English and
 * technical ("org.nuubOS.Wifi.Error..."), so they go to the log only. */
fn tr_failed(ui: &HomeWindow, index: usize, fallback: &str, error: &zbus::Error) -> String {
    eprintln!("home: {}", fallback.replace("{0}", &error.to_string()));
    without_reason(&tr(ui, index, fallback)).to_owned()
}

fn without_reason(text: &str) -> &str {
    text.trim_end().trim_end_matches("{0}").trim_end_matches(|c: char| c.is_whitespace() || c == ':' || c == '\u{ff1a}')
}

fn parse_localization_snapshot(reply: &str) -> String {
    for line in reply.lines() {
        if let Some(value) = line.strip_prefix("language=") {
            return value.trim().to_owned();
        }
    }
    "en".to_owned()
}

fn start_localization_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        match UnixStream::connect(LOCALIZATION_SOCKET) {
            Ok(mut stream) => {
                if stream.write_all(b"SUBSCRIBE\n").is_err() {
                    thread::sleep(Duration::from_millis(500));
                    continue;
                }
                let reader = BufReader::new(stream);
                let mut snapshot = String::new();
                for line in reader.lines() {
                    let Ok(line) = line else { break; };
                    if line.starts_with("language=") {
                        snapshot = line;
                    } else if line.starts_with("available=") {
                        warm::save("localization", &snapshot);
                        let code = parse_localization_snapshot(&snapshot);
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                apply_language(&ui, &code);
                            }
                        });
                        snapshot.clear();
                    }
                }
            }
            Err(_) => thread::sleep(Duration::from_millis(500)),
        }
    });
}

/* Order of the Language dropdown and the OOB language selector (same order
 * as the greetings in home.slint `oob-hero`). */
const UI_LANGUAGES: [&str; 29] = [
    "en", "it", "fr", "de", "es", "es-419", "pt", "pt-br", "nl", "pl", "cs", "sv", "da", "nb", "fi", "hu", "ro", "tr", "el", "ru", "uk", "id", "vi", "th", "hi", "ja", "zh-cn", "zh-tw", "ko"
];

fn open_language_dropdown(ui: &HomeWindow) {
    open_settings_choice(
        ui,
        "ui-language",
        &tr(ui, 193, "Language"),
        UI_LANGUAGES.iter().map(|c| (c.to_string(), language_name(c).to_owned())).collect(),
        ui.get_ui_language_code().as_str(),
    );
}

/* OOB Language step: left/right picks the neighbour language. localizationd
 * stores it as the device language (no user is active yet); its snapshot
 * retranslates the UI. */
fn oob_step_language(ui: &HomeWindow, delta: i32) {
    let cur = ui.get_ui_language_code();
    let i = UI_LANGUAGES.iter().position(|c| *c == cur.as_str()).unwrap_or(0) as i32;
    let next = UI_LANGUAGES[(i + delta).rem_euclid(UI_LANGUAGES.len() as i32) as usize];
    thread::spawn(move || { let _ = localization_command(&format!("SET LANGUAGE {next}")); });
}

#[derive(Clone,Default)] struct UEntry{id:String,name:String,spec:String,path:String,active:bool,default_user:bool}
#[derive(Clone,Default)] struct USnap{active:String,mode:String,default_user:String,last_user:String,setup:bool,selection:bool,switch_requested:bool,users:Vec<UEntry>}
#[derive(Clone,Default)] struct RSnap{timezone:String,auto_time:bool,keyboard:String,last_sync:i64,local_date:String,local_time:String}
fn product_command_timeout(path:&str,cmd:&str,timeout:Duration)->std::io::Result<String>{let mut x=UnixStream::connect(path)?;x.set_read_timeout(Some(timeout))?;x.write_all(cmd.as_bytes())?;if !cmd.ends_with('\n'){x.write_all(b"\n")?;}x.shutdown(std::net::Shutdown::Write)?;let mut r=String::new();x.read_to_string(&mut r)?;Ok(r)}
fn product_command(path:&str,cmd:&str)->std::io::Result<String>{product_command_timeout(path,cmd,Duration::from_secs(2))}
fn users_command(c:&str)->std::io::Result<String>{product_command(USERS_SOCKET,c)}
fn regional_command(c:&str)->std::io::Result<String>{product_command(REGIONAL_SOCKET,c)}
fn regional_sync_command()->std::io::Result<String>{product_command_timeout(REGIONAL_SOCKET,"SYNC_NOW",Duration::from_secs(15))}
/* Profile pictures are shown as rounded squares. The software renderer clips
 * to rectangles only (border-radius is ignored), so every avatar is masked
 * here: centre square crop (cover), box downscale to at most AVATAR_MAX_PX
 * (largest tile 112 logical px x HDMI scale 3) and an anti-aliased
 * rounded-square alpha mask. Slint frames use the same corner ratio
 * (`avatar-corner` in home.slint). */
const AVATAR_MAX_PX:u32=384;
const AVATAR_CORNER:f32=0.22;
fn round_avatar(src:&Image)->Option<Image>{
    let b=src.to_rgba8_premultiplied()?;
    let (w,h)=(b.width(),b.height());
    if w==0||h==0{return None;}
    let side=w.min(h);let (ox,oy)=((w-side)/2,(h-side)/2);
    let n=side.min(AVATAR_MAX_PX);
    let px=b.as_slice();
    let mut out=slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(n,n);
    /* Rounded square (corner radius 22% of the side), anti-aliased. */
    let half=n as f32/2.0;let rr=n as f32*AVATAR_CORNER;
    for (i,o) in out.make_mut_slice().iter_mut().enumerate(){
        let (x,y)=(i as u32%n,i as u32/n);
        let (x0,x1)=(ox+x*side/n,ox+((x+1)*side/n).max(x*side/n+1));
        let (y0,y1)=(oy+y*side/n,oy+((y+1)*side/n).max(y*side/n+1));
        let mut acc=[0u32;4];
        for sy in y0..y1{for sx in x0..x1{let p=px[(sy*w+sx) as usize];acc[0]+=p.r as u32;acc[1]+=p.g as u32;acc[2]+=p.b as u32;acc[3]+=p.a as u32;}}
        let cnt=((x1-x0)*(y1-y0)) as f32;
        let qx=((x as f32+0.5-half).abs()-(half-rr)).max(0.0);
        let qy=((y as f32+0.5-half).abs()-(half-rr)).max(0.0);
        let cov=(rr-(qx*qx+qy*qy).sqrt()+0.5).clamp(0.0,1.0)/cnt;
        let c=|v:u32|(v as f32*cov+0.5) as u8;
        *o=slint::Rgba8Pixel{r:c(acc[0]),g:c(acc[1]),b:c(acc[2]),a:c(acc[3])};
    }
    Some(Image::from_rgba8_premultiplied(out))
}
fn avatar_image(p:&str)->Image{if p.is_empty(){return Image::default();}warm::reach(p);let img=Image::load_from_path(Path::new(p)).unwrap_or_default();round_avatar(&img).unwrap_or(img)}
/* A picture of the user's own is on USERDATA, which a start reaches late. */
fn user_avatar(u: &UEntry) -> Image { avatar_image(&warm::avatar(&u.id, &u.path)) }
fn parse_users(r:&str)->USnap{let mut o=USnap{mode:"select".into(),setup:true,..Default::default()};for l in r.lines(){if let Some(v)=l.strip_prefix("active="){o.active=v.into();}else if let Some(v)=l.strip_prefix("login_mode="){o.mode=v.into();}else if let Some(v)=l.strip_prefix("default_user="){o.default_user=v.into();}else if let Some(v)=l.strip_prefix("last_user="){o.last_user=v.into();}else if let Some(v)=l.strip_prefix("setup_complete="){o.setup=v!="0";}else if let Some(v)=l.strip_prefix("selection_required="){o.selection=v=="1";}else if let Some(v)=l.strip_prefix("switch_requested="){o.switch_requested=v=="1";}else if let Some(v)=l.strip_prefix("user="){let f:Vec<&str>=v.split('\t').collect();if f.len()>=6{o.users.push(UEntry{id:f[0].into(),name:f[1].into(),spec:f[2].into(),path:f[3].into(),active:f[4]=="1",default_user:f[5]=="1"});}}}o}
/* Who uses the console, or that it still has to be set up, is known: from the
 * kept block or from usersd. */
static USERS_KNOWN: AtomicBool = AtomicBool::new(false);
/* When Home may be shown although its covers are not all there: 1.5 s after
 * the users are known. Before that there is nothing to show: on a new card
 * (nothing kept, usersd not up yet) an empty Home came before the initial
 * setup, and at the first start after an update before the user's own. */
fn home_deadline(users_known: bool, booting: bool, now: std::time::Instant, began: std::time::Instant, known_at: &std::cell::Cell<Option<std::time::Instant>>) -> bool {
    if users_known && known_at.get().is_none() { known_at.set(Some(now)); }
    match known_at.get() {
        Some(at) => now.duration_since(at) >= Duration::from_millis(1500),
        /* The services come 30 s into the first start of a new card (its
         * partitions are made first): the splash stays until they are up. */
        None => !booting && now.duration_since(began) >= Duration::from_secs(20),
    }
}
fn apply_users(ui:&HomeWindow,s:&USnap,picker:&Arc<AtomicBool>){
    let rows:Vec<UserProfileEntry>=s.users.iter().map(|u|UserProfileEntry{
        id:u.id.clone().into(),
        name:u.name.clone().into(),
        avatar_spec:u.spec.clone().into(),
        avatar_path:u.path.clone().into(),
        avatar:user_avatar(u),
        active:u.active,
        default_user:u.default_user
    }).collect();
    ui.set_users(ModelRc::from(Rc::new(VecModel::from(rows))));
    ui.set_user_count(s.users.len() as i32);
    let user_changed=ui.get_active_user_id().as_str()!=s.active;
    ui.set_active_user_id(s.active.clone().into());
    if user_changed{
        themes::apply_active(ui);
        /* Swap Confirm/Back is each user's own: the hints kept the last
         * user's (2026-12-28). inputd has read the new file by now: it takes
         * the change of user before any question. */
        refresh_hint_mapping(ui);
    }
    ui.set_default_user_id(s.default_user.clone().into());
    ui.set_user_login_mode(s.mode.clone().into());
    ui.set_user_selection_required(s.selection);
    ui.set_user_switch_requested(s.switch_requested);
    ui.set_default_user_name(
        s.users.iter().find(|u|u.id==s.default_user)
            .map(|u|u.name.clone()).unwrap_or_default().into()
    );

    if let Some(a)=s.users.iter().find(|u|u.id==s.active){
        ui.set_current_user_name(a.name.clone().into());
        ui.set_current_user_avatar(user_avatar(a));
        ui.set_current_user_avatar_available(!a.path.is_empty());
        if ui.get_profile_edit_user_id().as_str().is_empty()
            || ui.get_profile_edit_user_id().as_str()==a.id
        {
            ui.set_profile_edit_user_id(a.id.clone().into());
            ui.set_profile_edit_name(a.name.clone().into());
            ui.set_profile_edit_avatar_spec(a.spec.clone().into());
            ui.set_profile_edit_avatar(user_avatar(a));
        }
    } else {
        ui.set_current_user_avatar(Image::default());
        ui.set_current_user_avatar_available(false);
    }
    /* Keep the user detail page live for a user other than the active one. */
    let edit=ui.get_profile_edit_user_id().to_string();
    if !edit.is_empty() && edit!=s.active {
        if let Some(u)=s.users.iter().find(|u|u.id==edit){
            ui.set_profile_edit_name(u.name.clone().into());
            ui.set_profile_edit_avatar_spec(u.spec.clone().into());
            ui.set_profile_edit_avatar(user_avatar(u));
        }
    }

    /* Initial setup gates the session: no user picker while the OOB runs. */
    let oob=!s.setup;
    if oob||!s.users.is_empty(){USERS_KNOWN.store(true,Ordering::SeqCst);}
    if oob!=ui.get_oob_active(){
        if oob{enter_oob(ui);}else{leave_oob(ui);}
    }
    if oob&&ui.get_settings_view()==32{
        ui.set_oob_index(ui.get_oob_index().clamp(0,oob_users_rows(ui)-1));
        update_oob_users_scroll(ui);
    }

    let open=!oob&&(s.selection||s.switch_requested);
    /* Moonlight shows the active user's PCs: it closes for a user switch. */
    if open&&moonlight::ACTIVE.load(Ordering::SeqCst){moonlight::leave(ui);}
    if open&&steamlink::ACTIVE.load(Ordering::SeqCst){steamlink::leave(ui);}
    if open&&netplayui::ACTIVE.load(Ordering::SeqCst){netplayui::leave(ui);}
    if open&&portmasterui::ACTIVE.load(Ordering::SeqCst){portmasterui::leave(ui);}
    if open&&getappui::ACTIVE.load(Ordering::SeqCst){getappui::leave(ui);}
    /* Web bookmarks and history are the active user's too. */
    if open&&webui::ACTIVE.load(Ordering::SeqCst){webui::leave(ui);}
    if open&&findui::ACTIVE.load(Ordering::SeqCst){findui::leave(ui);}
    if open&&!ui.get_user_picker_open(){
        let i=s.users.iter()
            .position(|u|u.id==s.last_user)
            .or_else(||s.users.iter().position(|u|u.active))
            .or_else(||s.users.iter().position(|u|u.default_user))
            .unwrap_or(0) as i32;
        ui.set_user_picker_index(i);
        ui.set_user_picker_scroll(0);
    }
    if open != ui.get_user_picker_open() { sync_picker_capture(ui, open); }
    picker.store(open,Ordering::SeqCst);
    ui.set_user_picker_forced(s.selection);
    ui.set_user_picker_open(open);
}
fn refresh_users(ui:&HomeWindow,p:&Arc<AtomicBool>){if let Ok(r)=users_command("STATUS"){apply_users(ui,&parse_users(&r),p);}}
fn start_users_listener(ui:&HomeWindow,picker:Arc<AtomicBool>){let weak=ui.as_weak();thread::spawn(move||loop{match UnixStream::connect(USERS_SOCKET){Ok(mut x)=>{if x.write_all(b"SUBSCRIBE\n").is_err(){thread::sleep(Duration::from_millis(500));continue;}let mut b=String::new();for l in BufReader::new(x).lines(){let Ok(l)=l else{break};b.push_str(&l);b.push('\n');if l=="end=1"{let snap=parse_users(&b);warm::save("users",&b);for u in &snap.users{warm::keep_avatar(&u.id,&u.path);}if !snap.users.is_empty(){warm::forget_others(&snap.users.iter().map(|u|u.id.as_str()).collect::<Vec<_>>());}b.clear();let w=weak.clone();let p=picker.clone();let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){apply_users(&ui,&snap,&p);});}}}Err(_)=>thread::sleep(Duration::from_millis(500))}});}
fn parse_regional(r:&str)->RSnap{let mut o=RSnap{timezone:"UTC".into(),auto_time:true,keyboard:"us".into(),last_sync:0,local_date:"---- -- --".into(),local_time:"--:--".into()};for l in r.lines(){let Some((k,v))=l.split_once('=') else{continue};match k{"timezone"=>o.timezone=v.into(),"automatic_time"=>o.auto_time=v=="1","keyboard_layout"=>o.keyboard=v.into(),"last_sync"=>o.last_sync=v.parse().unwrap_or(0),"local_date"=>o.local_date=v.into(),"local_time"=>o.local_time=v.into(),_=>{}}}o}
fn keyboard_label(c:&str)->&'static str{match c{"uk"=>"English (UK)","it"=>"Italiano","fr"=>"Français","de"=>"Deutsch","es"=>"Español","pt-latin1"=>"Português",_=>"English (US)"}}fn virtual_layout(c:&str)->&'static str{match c{"fr"=>"azerty","de"=>"qwertz",_=>"qwerty"}}
fn apply_regional(ui:&HomeWindow,s:&RSnap){ui.set_timezone(s.timezone.clone().into());ui.set_automatic_time(s.auto_time);ui.set_manual_date_label(datetime::date_label(ui,&s.local_date).into());ui.set_manual_time_label(s.local_time.clone().into());ui.set_keyboard_layout_code(s.keyboard.clone().into());ui.set_keyboard_layout_label(keyboard_label(&s.keyboard).into());ui.set_keyboard_layout(virtual_layout(&s.keyboard).into());ui.set_last_time_sync_label(if s.last_sync>0{tr(ui,299,"Time synchronized").into()}else{tr(ui,302,"Never").into()});}
fn refresh_regional(ui:&HomeWindow){if let Ok(r)=regional_command("STATUS"){apply_regional(ui,&parse_regional(&r));}}
fn start_regional_listener(ui:&HomeWindow){let weak=ui.as_weak();thread::spawn(move||loop{match UnixStream::connect(REGIONAL_SOCKET){Ok(mut x)=>{if x.write_all(b"SUBSCRIBE\n").is_err(){thread::sleep(Duration::from_millis(500));continue;}let mut b=String::new();for l in BufReader::new(x).lines(){let Ok(l)=l else{break};b.push_str(&l);b.push('\n');if l.starts_with("local_time="){let q=parse_regional(&b);warm::save("regional",&b);b.clear();let w=weak.clone();let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){apply_regional(&ui,&q);});}}}Err(_)=>thread::sleep(Duration::from_millis(500))}});}
fn update_controllers_menu_scroll(ui:&HomeWindow){
    /* Controllers & Input: CONTROLLERS (0-3), then RUMBLE & LIGHTING (4-6,
     * 4-5 without RGB hardware) - one section boundary at row 4. */
    ui.set_controllers_menu_scroll_offset(sectioned_scroll(ui,ui.get_controllers_menu_index(),controllers_menu_rows(ui),ui.get_controllers_menu_scroll_offset(),(4,0,0)));
}
fn update_general_scroll(ui:&HomeWindow){
    /* General has 12 rows in four sections (PROFILE, USERS, DATE & TIME,
     * KEYBOARD). */
    ui.set_general_scroll_offset(sectioned_scroll(ui,ui.get_general_index(),12,ui.get_general_scroll_offset(),(3,6,11)));
}
fn update_user_scroll(ui:&HomeWindow){ui.set_user_list_scroll(guarded_scroll_offset(ui.get_user_list_index(),ui.get_user_count()+1,ui.get_settings_list_visible_rows(),ui.get_user_list_scroll()));}fn update_avatar_scroll(ui:&HomeWindow){let cols=ui.get_avatar_picker_columns().max(1);let n=ui.get_avatar_choices().row_count() as i32;ui.set_avatar_picker_scroll(guarded_scroll_offset(ui.get_avatar_picker_index()/cols,(n+cols-1)/cols,ui.get_avatar_picker_rows().max(1),ui.get_avatar_picker_scroll()));}
/* Grid move: left/right by one, up/down by a row (down from a partial last
 * row lands on the last avatar). */
fn move_avatar_selection(ui:&HomeWindow,action:&str){let n=ui.get_avatar_choices().row_count() as i32;if n==0{return;}let cols=ui.get_avatar_picker_columns().max(1);let i=ui.get_avatar_picker_index();let next=match action{"menu_left"=>(i-1).max(0),"menu_right"=>(i+1).min(n-1),"menu_up" if i>=cols=>i-cols,"menu_down" if i/cols<(n-1)/cols=>(i+cols).min(n-1),_=>i};ui.set_avatar_picker_index(next);update_avatar_scroll(ui);}
fn users_page_view(ui:&HomeWindow)->i32{if ui.get_oob_active(){32}else{25}}
fn open_user(ui:&HomeWindow,u:UserProfileEntry,v:i32){ui.set_profile_edit_user_id(u.id);ui.set_profile_edit_name(u.name);ui.set_profile_edit_avatar_spec(u.avatar_spec);ui.set_profile_edit_avatar(u.avatar);ui.set_profile_index(0);ui.set_user_delete_confirm(false);navigate_settings_view(ui,v);}fn open_active_user(ui:&HomeWindow){for i in 0..ui.get_users().row_count(){if let Some(u)=ui.get_users().row_data(i){if u.active{open_user(ui,u,24);return;}}}}fn open_selected_user(ui:&HomeWindow){if let Some(u)=ui.get_users().row_data(ui.get_user_list_index().max(0) as usize){open_user(ui,u,26);}}
fn open_avatar_picker(ui:&HomeWindow){let id=ui.get_profile_edit_user_id().to_string();let weak=ui.as_weak();thread::spawn(move||if let Ok(r)=users_command(&format!("LIST_AVATARS\t{}",id)){let mut raw=Vec::new();for l in r.lines(){if let Some(v)=l.strip_prefix("avatar="){let f:Vec<&str>=v.split('\t').collect();if f.len()>=3{raw.push((f[0].to_owned(),f[1].to_owned(),f[2].to_owned()));}}}let _=slint::invoke_from_event_loop(move||if let Some(ui)=weak.upgrade(){let rows:Vec<AvatarChoiceEntry>=raw.into_iter().map(|(spec,label,path)|{let lab=if let Some(n)=spec.strip_prefix("builtin:"){tr_arg(&ui,314,"Avatar {0}",n)}else{label};AvatarChoiceEntry{spec:spec.into(),label:lab.into(),path:path.clone().into(),avatar:avatar_image(&path)}}).collect();ui.set_avatar_choices(ModelRc::from(Rc::new(VecModel::from(rows))));ui.set_avatar_picker_index(0);ui.set_avatar_picker_scroll(0);ui.set_avatar_picker_open(true);});});}
fn timezone_region(zone:&str)->String{
    if zone=="UTC"{return "UTC".into();}
    zone.split_once('/').map(|(r,_)|r.to_owned()).unwrap_or_else(||zone.to_owned())
}
fn timezone_remainder(zone:&str)->String{
    if zone=="UTC"{return "UTC".into();}
    zone.split_once('/').map(|(_,r)|r.replace('_'," ").replace('/'," / ")).unwrap_or_else(||zone.replace('_'," "))
}
fn timezone_region_rank(region:&str)->usize{
    const ORDER:[&str;10]=["Europe","America","Asia","Africa","Australia","Pacific","Atlantic","Indian","Antarctica","UTC"];
    ORDER.iter().position(|v|*v==region).unwrap_or(ORDER.len())
}
fn open_timezone_region(ui:&HomeWindow){
    let cur=ui.get_timezone().to_string();
    let w=ui.as_weak();
    thread::spawn(move||if let Ok(r)=regional_command("LIST_TIMEZONES"){
        let mut regions:Vec<String>=r.lines()
            .filter_map(|l|l.strip_prefix("zone="))
            .map(timezone_region)
            .collect();
        regions.sort_by(|a,b|{
            let ar=timezone_region_rank(a);let br=timezone_region_rank(b);
            ar.cmp(&br).then_with(||a.to_lowercase().cmp(&b.to_lowercase()))
        });
        regions.dedup();
        let current_region=timezone_region(&cur);
        let options=regions.into_iter().map(|r|(r.clone(),r)).collect();
        let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){
            open_settings_choice(&ui,"timezone-region",&tr(&ui,280,"Timezone"),options,&current_region);
        });
    });
}
fn open_timezone_city(ui:&HomeWindow,region:String){
    let cur=ui.get_timezone().to_string();
    let w=ui.as_weak();
    thread::spawn(move||if let Ok(r)=regional_command("LIST_TIMEZONES"){
        let mut options:Vec<(String,String)>=r.lines()
            .filter_map(|l|l.strip_prefix("zone="))
            .filter(|z|timezone_region(z)==region)
            .map(|z|(z.to_owned(),timezone_remainder(z)))
            .collect();
        options.sort_by(|a,b|a.1.to_lowercase().cmp(&b.1.to_lowercase()));
        let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){
            let title=format!("{} • {}",tr(&ui,280,"Timezone"),region);
            open_settings_choice(&ui,"timezone-city",&title,options,&cur);
        });
    });
}
fn open_keyboard_choice(ui:&HomeWindow){let cur=ui.get_keyboard_layout_code().to_string();let w=ui.as_weak();thread::spawn(move||if let Ok(r)=regional_command("LIST_KEYBOARDS"){let mut o=Vec::new();for l in r.lines(){if let Some(v)=l.strip_prefix("keyboard="){let f:Vec<&str>=v.split('\t').collect();if f.len()>=2{o.push((f[0].into(),f[1].into()));}}}let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){open_settings_choice(&ui,"keyboard-layout",&tr(&ui,283,"Keyboard Layout"),o,&cur);});});}
fn open_startup(ui:&HomeWindow){open_settings_choice(ui,"user-login-mode",&tr(ui,276,"Startup"),vec![("select".into(),tr(ui,277,"User Picker")),("default".into(),tr(ui,278,"Direct Login"))],ui.get_user_login_mode().as_str());}fn open_default_user(ui:&HomeWindow){let mut o=Vec::new();for i in 0..ui.get_users().row_count(){if let Some(u)=ui.get_users().row_data(i){o.push((u.id.to_string(),u.name.to_string()));}}open_settings_choice(ui,"default-user",&tr(ui,324,"Boot User"),o,ui.get_default_user_id().as_str());}
fn write_ui_context(c:&str){let _=fs::create_dir_all("/run/nuubos");let _=fs::write(UI_CONTEXT,format!("{}\n",c));}

fn parse_system_snapshot(reply: &str) -> SystemSnapshot {
    let mut s = SystemSnapshot::default();
    for line in reply.lines() {
        let Some((key, value)) = line.split_once('=') else {
            continue;
        };
        match key {
            "nuubos.version" => s.version = value.to_owned(),
            "profile.requested" => s.profile = value.to_owned(),
            "profile.effective" => s.effective_profile = value.to_owned(),
            "auto_battery.threshold" => s.auto_battery_threshold = value.parse().unwrap_or(0),
            "sleep_after_min" => s.sleep_after_min = value.parse().unwrap_or(0),
            "power_on_hold" => s.power_on_hold = value.parse().unwrap_or(512),
            "charge_limit" => s.charge_limit = value.parse().unwrap_or(100),
            "charge_limit.supported" => s.charge_limit_supported = value == "1",
            "hypersleep" => s.hypersleep = value != "0",
            "fast_startup" => s.fast_startup = value != "0",
            "power_key_sleep" => s.power_key_sleep = value.parse().unwrap_or(1),
            "lid_wake" => s.lid_wake = value != "0",
            "lifecycle.lid" => s.lid_present = value != "none",
            "hdmi_5v" => s.hdmi_5v = value == "1",
            "hdmi_5v.supported" => s.hdmi_5v_supported = value == "1",
            "text_size" => s.text_size = value.parse().unwrap_or(0),
            "diagnostics.boots" => s.diag_boots = value.parse().unwrap_or(0),
            "diagnostics.active" => s.diag_active = value == "1",
            "cpu.freq_khz" => s.cpu_freq_khz = value.parse().unwrap_or(-1),
            "gpu.freq_hz" => s.gpu_freq_hz = value.parse().unwrap_or(-1),
            "temp.cpu_millic" => s.cpu_temp_millic = value.parse().unwrap_or(-1),
            "temp.gpu_millic" => s.gpu_temp_millic = value.parse().unwrap_or(-1),
            "mem.total_kib" => s.mem_total_kib = value.parse().unwrap_or(-1),
            "mem.available_kib" => s.mem_available_kib = value.parse().unwrap_or(-1),
            "uptime_sec" => s.uptime_sec = value.parse().unwrap_or(-1),
            "device.model" => s.device_model = value.to_owned(),
            "kernel" => s.kernel = value.to_owned(),
            "network" => s.network = value.to_owned(),
            k if k.starts_with("storage.") => s.storage.parse(k, value),
            "lifecycle.stage" => s.idle_stage = value.to_owned(),
            _ => {}
        }
    }
    s
}

fn human_bytes(value: u64) -> String {
    if value >= 1024 * 1024 * 1024 {
        format!("{:.1} GiB", value as f64 / 1024.0 / 1024.0 / 1024.0)
    } else if value >= 1024 * 1024 {
        format!("{:.0} MiB", value as f64 / 1024.0 / 1024.0)
    } else {
        format!("{} KiB", value / 1024)
    }
}

fn apply_system_snapshot(ui: &HomeWindow, s: &SystemSnapshot) {
    ui.set_system_version(s.version.clone().into());
    ui.set_system_profile(s.profile.clone().into());
    ui.set_system_effective_profile(s.effective_profile.clone().into());
    ui.set_system_auto_battery_threshold(s.auto_battery_threshold);
    ui.set_system_sleep_after_min(s.sleep_after_min);
    if ui.get_system_charge_limit_supported() != s.charge_limit_supported {
        ui.set_system_charge_limit_supported(s.charge_limit_supported);
        rebuild_power_devices(ui);
    }
    ui.set_system_charge_limit(s.charge_limit);
    ui.set_system_power_on_hold(s.power_on_hold);
    ui.set_system_hypersleep(s.hypersleep);
    ui.set_system_fast_startup(s.fast_startup);
    ui.set_system_power_key_sleep(s.power_key_sleep);
    ui.set_system_lid_wake(s.lid_wake);
    ui.set_system_lid_switch(s.lid_present);
    ui.set_system_hdmi_5v(s.hdmi_5v);
    ui.set_system_hdmi_5v_supported(s.hdmi_5v_supported);
    apply_text_size(ui, s.text_size);
    /* Diagnostic Mode row: Off, or the starts still to log (1351); On (222)
     * for the last logged start. */
    ui.set_diag_mode_on(s.diag_active || s.diag_boots > 0);
    ui.set_diag_mode_value(if s.diag_boots > 0 {
        tr(ui, 1351, "Next {0} starts").replace("{0}", &s.diag_boots.to_string()).into()
    } else if s.diag_active {
        tr(ui, 222, "On").into()
    } else {
        tr(ui, 54, "Off").into()
    });

    ui.set_system_cpu_clock(if s.cpu_freq_khz >= 0 {
        format!("{:.2} GHz", s.cpu_freq_khz as f64 / 1_000_000.0).into()
    } else { "Unavailable".into() });
    ui.set_system_gpu_clock(if s.gpu_freq_hz >= 0 {
        format!("{} MHz", s.gpu_freq_hz / 1_000_000).into()
    } else { "Unavailable".into() });
    ui.set_system_cpu_temperature(if s.cpu_temp_millic >= 0 {
        format!("{:.1} °C", s.cpu_temp_millic as f64 / 1000.0).into()
    } else { "Unavailable".into() });
    ui.set_system_gpu_temperature(if s.gpu_temp_millic >= 0 {
        format!("{:.1} °C", s.gpu_temp_millic as f64 / 1000.0).into()
    } else { "Unavailable".into() });
    if s.mem_total_kib > 0 && s.mem_available_kib >= 0 {
        let used_kib = s.mem_total_kib.saturating_sub(s.mem_available_kib);
        ui.set_system_memory(format!(
            "{} used • {} available",
            human_bytes((used_kib as u64) * 1024),
            human_bytes((s.mem_available_kib as u64) * 1024)
        ).into());
    } else {
        ui.set_system_memory(tr(ui, 241, "Unavailable").into());
    }

    ui.set_system_uptime(if s.uptime_sec >= 0 {
        let hours = s.uptime_sec / 3600;
        let minutes = (s.uptime_sec % 3600) / 60;
        format!("{}h {}m", hours, minutes).into()
    } else { "Unavailable".into() });

    ui.set_system_device_model(s.device_model.clone().into());
    ui.set_system_kernel(s.kernel.clone().into());
    ui.set_system_network(s.network.clone().into());
    let st = &s.storage;
    ui.set_system_storage_summary(storageui::summary(ui, st).into());
    ui.set_system_storage_usage(if st.sd1_total > 0 {
        tr(ui, 914, "{0} free of {1}")
            .replace("{0}", &storageui::human(st.sd1_free))
            .replace("{1}", &storageui::human(st.sd1_total))
            .into()
    } else {
        tr(ui, 241, "Unavailable").into()
    });
    storageui::update(ui, st);
}

/* TV Signal (System › EXPERIMENTAL): `nuubos-displayctl tv-signal` prints
 * mode=auto|480i|576i, connected=, 480i=, 576i= (the HDMI sink offers it);
 * setting it applies the output policy at once (nuubos-wl-output-apply). */
fn tv_signal_label(ui: &HomeWindow, mode: &str) -> String {
    match mode {
        "480i" => tr(ui, 1598, "480i (60 Hz)"),
        "576i" => tr(ui, 1599, "576i (50 Hz)"),
        _ => tr(ui, 52, "Auto"),
    }
}

fn apply_tv_signal(ui: &HomeWindow, status: &str) {
    let value = |key: &str| {
        status
            .lines()
            .find_map(|l| l.strip_prefix(key).and_then(|v| v.strip_prefix('=')))
            .unwrap_or("")
            .to_owned()
    };
    let mode = match value("mode").as_str() {
        "480i" => "480i",
        "576i" => "576i",
        _ => "auto",
    };
    ui.set_tv_signal_mode(mode.into());
    let label = tv_signal_label(ui, mode);
    let detail = if mode == "auto" {
        tr(ui, 1595, "Interlaced 480i or 576i for CRT TVs connected through an HDMI adapter")
    } else if value("connected") == "1" && value(mode) != "1" {
        tr(ui, 1597, "The connected TV does not offer {0}: its best mode is used").replace("{0}", mode)
    } else {
        tr(ui, 1596, "The HDMI output sends {0} for a CRT TV").replace("{0}", mode)
    };
    ui.set_tv_signal_value(label.into());
    ui.set_tv_signal_detail(detail.into());
}

fn refresh_tv_signal(ui: &HomeWindow, set: Option<String>) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        if let Some(mode) = &set {
            let ok = Command::new(DISPLAYCTL)
                .args(["tv-signal", mode])
                .stdin(Stdio::null())
                .status()
                .map(|s| s.success())
                .unwrap_or(false);
            if !ok {
                eprintln!("home: displayctl tv-signal {mode} failed");
            }
        }
        let status = Command::new(DISPLAYCTL)
            .arg("tv-signal")
            .stdin(Stdio::null())
            .output()
            .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
            .unwrap_or_default();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                apply_tv_signal(&ui, &status);
            }
        });
    });
}

fn open_tv_signal_choice(ui: &HomeWindow) {
    let options = ["auto", "480i", "576i"]
        .iter()
        .map(|m| ((*m).to_owned(), tv_signal_label(ui, m)))
        .collect();
    open_settings_choice(ui, "tv-signal", &tr(ui, 1594, "TV Signal"), options, &ui.get_tv_signal_mode().to_string());
}

fn refresh_system(ui: &HomeWindow) {
    refresh_fitted(ui);
    refresh_tv_signal(ui, None);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let snapshot = match system_command("STATUS") {
            Ok(reply) => Some(parse_system_snapshot(&reply)),
            Err(error) => {
                eprintln!("home: System snapshot failed={error}");
                None
            }
        };

        let _ = slint::invoke_from_event_loop(move || {
            if let (Some(ui), Some(snapshot)) = (weak.upgrade(), snapshot) {
                apply_system_snapshot(&ui, &snapshot);
            }
        });
    });
}

fn system_set(ui: &HomeWindow, command: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        if let Err(error) = system_command(&command) {
            eprintln!("home: System command {:?} failed={error}", command);
        }

        let snapshot = match system_command("STATUS") {
            Ok(reply) => Some(parse_system_snapshot(&reply)),
            Err(error) => {
                eprintln!("home: System refresh after {:?} failed={error}", command);
                None
            }
        };

        let _ = slint::invoke_from_event_loop(move || {
            if let (Some(ui), Some(snapshot)) = (weak.upgrade(), snapshot) {
                apply_system_snapshot(&ui, &snapshot);
            }
        });
    });
}

fn start_system_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        match UnixStream::connect(SYSTEM_SOCKET) {
            Ok(mut stream) => {
                if stream.write_all(b"SUBSCRIBE\n").is_err() {
                    thread::sleep(Duration::from_millis(500));
                    continue;
                }
                let mut reader = BufReader::new(stream);
                let mut line = String::new();
                loop {
                    line.clear();
                    match reader.read_line(&mut line) {
                        Ok(0) => break,
                        Ok(_) => {
                            if line.trim() != "changed" && !line.starts_with("OK") {
                                continue;
                            }
                            let snapshot = system_command("STATUS")
                                .map(|reply| parse_system_snapshot(&reply));
                            if let Ok(snapshot) = snapshot {
                                let weak = weak.clone();
                                let _ = slint::invoke_from_event_loop(move || {
                                    if let Some(ui) = weak.upgrade() {
                                        apply_system_snapshot(&ui, &snapshot);
                                    }
                                });
                            }
                        }
                        Err(_) => break,
                    }
                }
            }
            Err(_) => {}
        }
        thread::sleep(Duration::from_millis(500));
    });
}

#[derive(Clone, Debug)]
struct AudioProductState {
    mode: String,
    selected: String,
    volume: i32,
    volume_supported: bool,
    bluetooth_available: bool,
    usb_available: bool,
    headphones_available: bool,
    hdmi_available: bool,
    speaker_available: bool,
    system_volume: i32,
    home_music_volume: i32,
    home_music_playing: bool,
}

impl Default for AudioProductState {
    fn default() -> Self {
        Self {
            mode: "auto".to_owned(),
            selected: "speaker".to_owned(),
            volume: 100,
            volume_supported: true,
            bluetooth_available: false,
            usb_available: false,
            headphones_available: false,
            hdmi_available: false,
            speaker_available: true,
            system_volume: 60,
            home_music_volume: 60,
            home_music_playing: false,
        }
    }
}

fn audio_output_label(ui: &HomeWindow, output: &str) -> String {
    match output {
        "auto" => tr(ui, 122, "Automatic"),
        "bluetooth" => tr(ui, 331, "Bluetooth Audio"),
        "usb" => tr(ui, 1476, "USB Audio"),
        "analog" => tr(ui, 332, "Analog Audio"),
        "headphones" => tr(ui, 330, "Headphones"),
        "hdmi" => "HDMI".to_owned(),
        "cast" => tr(ui, 1202, "Screen Cast"),
        "speaker" => tr(ui, 240, "Speaker"),
        _ => tr(ui, 211, "Unknown"),
    }
}

fn apply_audio_product_state(ui: &HomeWindow, state: AudioProductState) {
    let selected_label = audio_output_label(ui, state.selected.as_str());
    let mode_label = if state.mode == "auto" {
        format!("Automatic • {selected_label}")
    } else if state.mode == "analog" {
        format!("Analog • {selected_label}")
    } else {
        audio_output_label(ui, state.mode.as_str())
    };

    ui.set_audio_mode(state.mode.clone().into());
    ui.set_audio_selected(state.selected.clone().into());
    ui.set_audio_output_label(mode_label.into());
    ui.set_audio_volume(state.volume);
    ui.set_audio_volume_supported(state.volume_supported);
    ui.set_audio_bluetooth_available(state.bluetooth_available);
    ui.set_audio_usb_available(state.usb_available);
    ui.set_audio_headphones_available(state.headphones_available);
    ui.set_audio_hdmi_available(state.hdmi_available);
    ui.set_audio_speaker_available(state.speaker_available);
    ui.set_system_sounds_volume(state.system_volume);
    ui.set_home_music_volume(state.home_music_volume);

    /* Display capability is owned by the display path. Audio StateChanged
     * events must never overwrite the internal-panel availability flag. */
}

fn apply_wifi_product_state(ui: &HomeWindow, state: WifiProductState) {
    let status = match state.state.as_str() {
        "connected" | "hotspot" => "Connected",
        "connecting" => "Connecting",
        "off" => "Off",
        "disconnected" => "Disconnected",
        _ => "Unavailable",
    };

    let detail = if state.state == "connected" || state.state == "hotspot" {
        let mut parts = Vec::new();
        if !state.ssid.is_empty() {
            parts.push(state.ssid.clone());
        }
        if !state.ipv4.is_empty() {
            parts.push(state.ipv4.clone());
        }
        if state.signal_dbm != 0 {
            parts.push(format!("{} dBm", state.signal_dbm));
        }
        if parts.is_empty() {
            "Connected".to_owned()
        } else {
            parts.join("  •  ")
        }
    } else if state.state == "connecting" {
        if state.ssid.is_empty() {
            "Association in progress".to_owned()
        } else {
            format!("Connecting to {}", state.ssid)
        }
    } else if state.state == "off" || !state.enabled {
        "Wireless radio is disabled".to_owned()
    } else if state.state == "disconnected" {
        "No network connected".to_owned()
    } else {
        "Wi-Fi product service unavailable".to_owned()
    };

    ui.set_connectivity_wifi_status(status.into());
    ui.set_connectivity_wifi_detail(detail.into());
    let newly_connected = state.state == "connected" && !ui.get_connectivity_wifi_active();
    /* hotspot: a direct network of this console (netplayui.rs), by its name. */
    ui.set_connectivity_wifi_active(state.state == "connected" || state.state == "hotspot");
    /* OOB: once the network list/detail pages (reused from Settings) reach a
     * connection, go back to the Wi-Fi step, which shows it, on Continue. */
    if newly_connected
        && OOB_ACTIVE.load(Ordering::SeqCst)
        && matches!(ui.get_settings_view(), 2 | 4)
        && !ui.get_settings_choice_open()
    {
        wifi_notice(ui, "");
        navigate_settings_view(ui, 31);
        ui.set_oob_index(2);
    }
    ui.set_wifi_enabled(state.enabled);
    ui.set_wifi_current_ssid(state.ssid.clone().into());

    let selected_ssid = ui.get_wifi_selected_ssid().to_string();
    ui.set_wifi_selected_current(
        state.state == "connected"
            && !selected_ssid.is_empty()
            && selected_ssid == state.ssid
    );
    /* Connect, disconnect and DHCP lease changes (the snapshot carries the
     * IPv4 address) update the open network page live. */
    if ui.get_settings_view() == 4 && !selected_ssid.is_empty() {
        fetch_wifi_ip_configuration(ui, selected_ssid, true);
    }
}

fn apply_bluetooth_product_state(ui: &HomeWindow, state: BluetoothProductState) {
    let status = if !state.present {
        "Unavailable"
    } else if state.powered {
        "On"
    } else {
        "Off"
    };

    let detail = if !state.present {
        "Bluetooth adapter not available".to_owned()
    } else if !state.powered {
        "Bluetooth radio is disabled".to_owned()
    } else if state.connected_count > 0 {
        format!(
            "{} connected  •  {} paired",
            state.connected_count, state.paired_count
        )
    } else if state.paired_count > 0 {
        format!("No device connected  •  {} paired", state.paired_count)
    } else if state.address.is_empty() {
        "Ready for devices".to_owned()
    } else {
        format!("Ready  •  {}", state.address)
    };

    ui.set_connectivity_bluetooth_status(status.into());
    ui.set_connectivity_bluetooth_detail(detail.into());
    ui.set_connectivity_bluetooth_active(state.present && state.powered);
    ui.set_bluetooth_enabled(state.present && state.powered);
}

pub(crate) fn wifi_proxy(connection: &zbus::blocking::Connection) -> zbus::Result<zbus::blocking::Proxy<'_>> {
    zbus::blocking::Proxy::new(
        connection,
        "org.nuubOS.Wifi",
        "/org/nuubOS/Wifi",
        "org.nuubOS.Wifi1",
    )
}

fn bluetooth_proxy(connection: &zbus::blocking::Connection) -> zbus::Result<zbus::blocking::Proxy<'_>> {
    zbus::blocking::Proxy::new(
        connection,
        "org.nuubOS.Bluetooth",
        "/org/nuubOS/Bluetooth",
        "org.nuubOS.Bluetooth1",
    )
}

fn controllers_proxy(connection: &zbus::blocking::Connection) -> zbus::Result<zbus::blocking::Proxy<'_>> {
    zbus::blocking::Proxy::new(
        connection,
        "org.nuubOS.Controllers",
        "/org/nuubOS/Controllers",
        "org.nuubOS.Controllers1",
    )
}

fn rumble_proxy(connection: &zbus::blocking::Connection) -> zbus::Result<zbus::blocking::Proxy<'_>> {
    zbus::blocking::Proxy::new(
        connection,
        "org.nuubOS.Rumble",
        "/org/nuubOS/Rumble",
        "org.nuubOS.Rumble1",
    )
}

fn audio_proxy(connection: &zbus::blocking::Connection) -> zbus::Result<zbus::blocking::Proxy<'_>> {
    zbus::blocking::Proxy::new(
        connection,
        "org.nuubOS.Audio",
        "/org/nuubOS/Audio",
        "org.nuubOS.Audio1",
    )
}

fn string_model(values: &[&str]) -> ModelRc<SharedString> {
    let values: Vec<SharedString> = values.iter().map(|value| (*value).into()).collect();
    ModelRc::from(Rc::new(VecModel::from(values)))
}

thread_local! {
    /* The one keyboard's keys and buttons (the Quick Menu's keyboard.rs). */
    static KEYS: std::cell::RefCell<Keyboard> = std::cell::RefCell::new(Keyboard::default());
}

/* The keys as they are now, to the screen. */
fn apply_keyboard(ui: &HomeWindow) {
    KEYS.with(|k| {
        let k = k.borrow();
        let [a, b, c, d] = k.labels(&tr(ui, 697, "Done")).map(|row| {
            ModelRc::from(Rc::new(VecModel::from(row.into_iter().map(SharedString::from).collect::<Vec<_>>())))
        });
        ui.set_keyboard_row_zero(a);
        ui.set_keyboard_row_one(b);
        ui.set_keyboard_row_two(c);
        ui.set_keyboard_row_three(d);
        ui.set_keyboard_index(k.index);
        ui.set_keyboard_shift(k.shift);
        ui.set_keyboard_caps(k.caps);
        ui.set_keyboard_has_shift(k.has_shift());
        ui.set_keyboard_mode_label(k.mode().into());
    });
}

/* One button while the keyboard is on screen, whichever page opened it.
 * Closing it is the page's: false. */
pub(crate) fn keyboard_press(ui: &HomeWindow, action: &str) -> bool {
    let out = KEYS.with(|k| k.borrow_mut().button(action));
    match out {
        Some(Out::Moved) => {}
        Some(Out::Insert(text)) => keyboard_insert(ui, &text),
        Some(Out::Delete) => keyboard_backspace(ui),
        Some(Out::Cursor(by)) => keyboard_move_cursor(ui, by),
        Some(Out::Done) => {
            finish_system_keyboard(ui);
            return true;
        }
        Some(Out::Close) | None => return false,
    }
    apply_keyboard(ui);
    true
}

fn apply_wifi_network_rows(ui: &HomeWindow, rows: Vec<(String, String, i32, bool, bool)>, saved: bool) {
    let entries: Vec<WifiNetworkEntry> = rows
        .into_iter()
        .map(|(ssid, security, signal_dbm, is_saved, current)| WifiNetworkEntry {
            ssid: ssid.into(),
            security: security.into(),
            signal_dbm,
            saved: is_saved,
            current,
        })
        .collect();
    let model = ModelRc::from(Rc::new(VecModel::from(entries)));
    if saved {
        ui.set_wifi_saved_networks(model);
        let count = ui.get_wifi_saved_networks().row_count() as i32;
        if count == 0 {
            ui.set_wifi_saved_index(0);
            ui.set_wifi_saved_scroll_offset(0);
        } else if ui.get_wifi_saved_index() >= count {
            ui.set_wifi_saved_index(count - 1);
        }
    } else {
        ui.set_wifi_networks(model);
        let count = ui.get_wifi_networks().row_count() as i32;
        if count == 0 {
            ui.set_wifi_network_index(0);
            ui.set_wifi_network_scroll_offset(0);
        } else if ui.get_wifi_network_index() >= count {
            ui.set_wifi_network_index(count - 1);
        }

        let total = 5 + count;
        if ui.get_wifi_menu_index() >= total {
            ui.set_wifi_menu_index((total - 1).max(0));
        }
        update_wifi_menu_scroll(ui);
    }
}

fn refresh_wifi_networks(ui: &HomeWindow, saved: bool) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<Vec<(String, String, i32, bool, bool)>> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call(if saved { "GetSavedNetworks" } else { "GetNetworks" }, &())
        })();
        match result {
            Ok(rows) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_wifi_network_rows(&ui, rows, saved);
                    }
                });
            }
            Err(error) => {
                eprintln!("home: Wi-Fi network list failed={error}");
            }
        }
    });
}


fn apply_bluetooth_device_rows(
    ui: &HomeWindow,
    rows: Vec<(String, String, String, bool, bool, bool, i32, i32)>,
) {
    let mut nearby = Vec::new();
    let mut known = Vec::new();
    let selected = ui.get_bluetooth_selected_address().to_string();
    let mut selected_found = false;

    let mut power = Vec::new();
    for (address, name, kind, paired, connected, trusted, rssi, battery) in rows {
        if connected && kind != "Controller" {
            power.push((name.clone(), if kind == "Audio" { "headphones".to_owned() } else { "device".to_owned() }, battery));
        }
        let entry = BluetoothDeviceEntry {
            address: address.clone().into(),
            name: name.clone().into(),
            kind: kind.clone().into(),
            paired,
            connected,
            trusted,
            rssi,
        };

        if paired || connected {
            known.push(entry);
        } else {
            nearby.push(entry);
        }

        if !selected.is_empty() && selected == address {
            selected_found = true;
            ui.set_bluetooth_selected_name(name.into());
            ui.set_bluetooth_selected_kind(kind.into());
            ui.set_bluetooth_selected_paired(paired);
            ui.set_bluetooth_selected_connected(connected);
            ui.set_bluetooth_selected_trusted(trusted);
        }
    }

    if !selected.is_empty() && !selected_found {
        ui.set_bluetooth_selected_paired(false);
        ui.set_bluetooth_selected_connected(false);
        ui.set_bluetooth_selected_trusted(false);
    }

    POWER_BLUETOOTH.with(|b| *b.borrow_mut() = power);
    rebuild_power_devices(ui);
    ui.set_bluetooth_devices(ModelRc::from(Rc::new(VecModel::from(nearby))));
    ui.set_bluetooth_known_devices(ModelRc::from(Rc::new(VecModel::from(known))));

    let nearby_count = ui.get_bluetooth_devices().row_count() as i32;
    if nearby_count == 0 {
        ui.set_bluetooth_device_index(0);
        ui.set_bluetooth_device_scroll_offset(0);
    } else if ui.get_bluetooth_device_index() >= nearby_count {
        ui.set_bluetooth_device_index(nearby_count - 1);
    }

    let known_count = ui.get_bluetooth_known_devices().row_count() as i32;
    if known_count == 0 {
        ui.set_bluetooth_known_index(0);
        ui.set_bluetooth_known_scroll_offset(0);
    } else if ui.get_bluetooth_known_index() >= known_count {
        ui.set_bluetooth_known_index(known_count - 1);
    }
}

fn refresh_bluetooth_devices(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<Vec<(String, String, String, bool, bool, bool, i32, i32)>> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call("GetDevices", &())
        })();

        match result {
            Ok(rows) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_bluetooth_device_rows(&ui, rows);
                    }
                });
            }
            Err(error) => eprintln!("home: Bluetooth device list failed={error}"),
        }
    });
}

fn bluetooth_notice(ui: &HomeWindow, text: impl Into<SharedString>) {
    ui.set_bluetooth_notice(text.into());
}

fn bluetooth_set_enabled(ui: &HomeWindow, enabled: bool) {
    let weak = ui.as_weak();
    bluetooth_notice(ui, if enabled { tr(ui, 242, "Enabling Bluetooth…") } else { tr(ui, 243, "Disabling Bluetooth…") });
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call("SetEnabled", &(enabled,))
        })();

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        bluetooth_notice(&ui, "");
                        refresh_bluetooth_devices(&ui);
                    }
                    Err(error) => bluetooth_notice(&ui, tr_failed(&ui, 244, "Bluetooth toggle failed: {0}", &error)),
                }
            }
        });
    });
}

fn bluetooth_start_discovery_session(ui: &HomeWindow) {
    let weak = ui.as_weak();
    ui.set_bluetooth_scanning(true);
    bluetooth_notice(ui, "");
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call("StartDiscoverySession", &())
        })();

        if let Err(error) = result {
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    ui.set_bluetooth_scanning(false);
                    bluetooth_notice(&ui, tr_failed(&ui, 245, "Discovery failed: {0}", &error));
                }
            });
        }
    });
}

fn bluetooth_stop_discovery_session(ui: &HomeWindow) {
    ui.set_bluetooth_scanning(false);
    thread::spawn(move || {
        let _ = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call("StopDiscoverySession", &())
        })();
    });
}

fn bluetooth_device_operation(ui: &HomeWindow, method: &'static str, address: String) {
    let weak = ui.as_weak();
    let name = ui.get_bluetooth_selected_name().to_string();
    let progress = match method {
        "Disconnect" => tr(ui, 256, "Disconnecting…"),
        "Forget" => tr_arg(ui, 258, "Forgetting {0}…", &name),
        _ => tr_arg(ui, 254, "Connecting to {0}…", &name),
    };
    bluetooth_notice(ui, progress);

    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call(method, &(address.as_str(),))
        })();

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        bluetooth_notice(&ui, "");
                        refresh_bluetooth_devices(&ui);
                        if method == "Forget" {
                            ui.set_bluetooth_selected_paired(false);
                            ui.set_bluetooth_selected_connected(false);
                            navigate_settings_view(&ui, 8);
                        }
                    }
                    /* Off, or paired to something else since. */
                    Err(error) if matches!(&error, zbus::Error::MethodError(name, _, _) if name.as_str().ends_with(".NotInPairingMode")) =>
                        bluetooth_notice(&ui, tr(&ui, 1618, "No answer. Put it in pairing mode and try again.")),
                    Err(error) => bluetooth_notice(&ui, tr_failed(&ui, 246, "Bluetooth operation failed: {0}", &error)),
                }
            }
        });
    });
}

fn bluetooth_pair_with_pin(ui: &HomeWindow, address: String, pin: String) {
    let weak = ui.as_weak();
    bluetooth_notice(ui, tr(ui, 247, "Pairing with PIN…"));

    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = bluetooth_proxy(&connection)?;
            proxy.call("PairWithPin", &(address.as_str(), pin.as_str()))
        })();

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        bluetooth_notice(&ui, "");
                        refresh_bluetooth_devices(&ui);
                    }
                    Err(error) => bluetooth_notice(&ui, tr_failed(&ui, 248, "Bluetooth PIN pairing failed: {0}", &error)),
                }
            }
        });
    });
}


fn apply_controller_rows(
    ui: &HomeWindow,
    rows: Vec<(String, String, String, bool, bool, i32, i32, i32)>,
) {
    /* Top-bar controllers and their battery come from the typed Controllers
     * Product Service: every connected external controller holding a player
     * slot, in player order. */
    let mut topbar: Vec<TopbarController> = rows
        .iter()
        .filter(|(_, _, _, connected, builtin, _, player, _)| *connected && !*builtin && *player > 0)
        .map(|(_, _, _, _, _, _, player, battery)| TopbarController {
            player: *player,
            battery: *battery,
        })
        .collect();
    topbar.sort_by_key(|controller| controller.player);
    ui.set_topbar_controllers(ModelRc::from(Rc::new(VecModel::from(topbar))));
    POWER_CONTROLLERS.with(|c| {
        *c.borrow_mut() = rows
            .iter()
            .filter(|(_, _, _, connected, builtin, _, _, _)| *connected && !*builtin)
            .map(|(_, name, _, _, _, _, _, battery)| (name.clone(), "controller".to_owned(), *battery))
            .collect();
    });
    rebuild_power_devices(ui);

    let entries: Vec<ControllerEntry> = rows
        .into_iter()
        .map(
            |(id, name, transport, connected, builtin, preferred_player, effective_player, _battery)| {
                ControllerEntry {
                    id: id.into(),
                    name: name.into(),
                    transport: transport.into(),
                    connected,
                    builtin,
                    preferred_player,
                    effective_player,
                }
            },
        )
        .collect();

    ui.set_controllers(ModelRc::from(Rc::new(VecModel::from(entries))));
    let count = ui.get_controllers().row_count() as i32;
    if count == 0 {
        ui.set_controller_list_index(0);
        ui.set_controller_list_scroll_offset(0);
    } else if ui.get_controller_list_index() >= count {
        ui.set_controller_list_index(count - 1);
    }
    update_controller_list_scroll(ui);
}

fn apply_player_assignment_rows(
    ui: &HomeWindow,
    rows: Vec<(i32, String, String, bool)>,
) {
    let entries: Vec<PlayerAssignmentEntry> = rows
        .into_iter()
        .map(|(player, controller_id, controller_name, available)| PlayerAssignmentEntry {
            player,
            controller_id: controller_id.into(),
            controller_name: controller_name.into(),
            available,
        })
        .collect();

    ui.set_player_assignments(ModelRc::from(Rc::new(VecModel::from(entries))));
    let count = ui.get_player_assignments().row_count() as i32;
    if count > 0 && ui.get_player_assignment_index() >= count {
        ui.set_player_assignment_index(count - 1);
    }
    update_player_assignment_scroll(ui);
}

fn refresh_controllers(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<(
            Vec<(String, String, String, bool, bool, i32, i32, i32)>,
            Vec<(i32, String, String, bool)>,
        )> {
            let connection = crate::bus::service("org.nuubOS.Controllers")?;
            let proxy = controllers_proxy(&connection)?;
            let devices = proxy.call("GetDevices", &())?;
            let assignments = proxy.call("GetAssignments", &())?;
            Ok((devices, assignments))
        })();

        match result {
            Ok((devices, assignments)) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_controller_rows(&ui, devices);
                        apply_player_assignment_rows(&ui, assignments);
                    }
                });
            }
            Err(error) => eprintln!("home: Controllers refresh failed={error}"),
        }
    });
}

/// Localized name of a logical controller control (Controllers service ids).
pub(crate) fn control_label(ui: &HomeWindow, control: &str) -> String {
    let (index, fallback) = match control {
        "menu_confirm" => (337, "Face South"),
        "menu_back" => (338, "Face East"),
        "face_north" => (339, "Face North"),
        "face_west" => (340, "Face West"),
        "menu_up" => (341, "D-Pad Up"),
        "menu_down" => (342, "D-Pad Down"),
        "menu_left" => (343, "D-Pad Left"),
        "menu_right" => (344, "D-Pad Right"),
        "l1" => (345, "L1"),
        "r1" => (346, "R1"),
        "l2" => (347, "L2"),
        "r2" => (348, "R2"),
        "l3" => (349, "L3"),
        "r3" => (350, "R3"),
        "settings" => (351, "Start"),
        "select" => (352, "Select"),
        "quick_menu" => (353, "Hotkey"),
        "left_x" => (354, "Left Stick X"),
        "left_y" => (355, "Left Stick Y"),
        "right_x" => (356, "Right Stick X"),
        "right_y" => (357, "Right Stick Y"),
        "left_deadzone" => (123, "Left Stick Deadzone"),
        "right_deadzone" => (124, "Right Stick Deadzone"),
        _ => return control.to_owned(),
    };
    tr(ui, index, fallback)
}

/// Physical key: Linux gamepad codes carry a position semantic, so they share
/// the logical control names; anything else is a numbered button.
fn key_source_label(ui: &HomeWindow, code: i32) -> String {
    let control = match code {
        304 => "menu_confirm",
        305 => "menu_back",
        307 => "face_north",
        308 => "face_west",
        544 => "menu_up",
        545 => "menu_down",
        546 => "menu_left",
        547 => "menu_right",
        310 => "l1",
        311 => "r1",
        312 => "l2",
        313 => "r2",
        317 => "l3",
        318 => "r3",
        315 => "settings",
        314 => "select",
        316 => "quick_menu",
        _ => return tr_arg(ui, 358, "Button {0}", &code.to_string()),
    };
    control_label(ui, control)
}

fn abs_axis_name(code: i32) -> String {
    match code {
        0 => "X".to_owned(),
        1 => "Y".to_owned(),
        2 => "Z".to_owned(),
        3 => "RX".to_owned(),
        4 => "RY".to_owned(),
        5 => "RZ".to_owned(),
        6 => "THROTTLE".to_owned(),
        7 => "RUDDER".to_owned(),
        8 => "WHEEL".to_owned(),
        9 => "GAS".to_owned(),
        10 => "BRAKE".to_owned(),
        16..=23 => format!("HAT{}{}", (code - 16) / 2, if code % 2 == 0 { "X" } else { "Y" }),
        _ => code.to_string(),
    }
}

/// Mapping source as reported by the Controllers service:
/// key:CODE | abs:CODE:(+|-|>|<) | none.
fn source_label(ui: &HomeWindow, source: &str, axis_control: bool) -> String {
    if let Some(code) = source.strip_prefix("key:").and_then(|c| c.parse::<i32>().ok()) {
        return key_source_label(ui, code);
    }
    let Some((code, dir)) = source
        .strip_prefix("abs:")
        .and_then(|rest| rest.split_once(':'))
        .and_then(|(code, dir)| code.parse::<i32>().ok().map(|code| (code, dir)))
    else {
        return tr(ui, 361, "Not assigned");
    };
    if !axis_control {
        /* Hat 0 half axes are the D-pad directions. */
        match (code, dir) {
            (16, "-") => return control_label(ui, "menu_left"),
            (16, "+") => return control_label(ui, "menu_right"),
            (17, "-") => return control_label(ui, "menu_up"),
            (17, "+") => return control_label(ui, "menu_down"),
            _ => {}
        }
    }
    let axis = tr_arg(ui, 359, "Axis {0}", &abs_axis_name(code));
    match dir {
        "-" if axis_control => format!("{axis}  •  {}", tr(ui, 360, "Inverted")),
        "+" if !axis_control => format!("{axis} +"),
        "-" => format!("{axis} −"),
        _ => axis,
    }
}

/// Input Tester line: logical control resolved by the Controllers service and
/// the physical source that produced it.
fn tester_display_label(ui: &HomeWindow, control: &str, event_type: i32, code: i32, value: i32) -> String {
    let logical = if control.is_empty() {
        tr(ui, 361, "Not assigned")
    } else {
        control_label(ui, control)
    };
    if event_type == 3 {
        let axis = tr_arg(ui, 359, "Axis {0}", &abs_axis_name(code));
        let percent = if control.ends_with("_x") || control.ends_with("_y") || control.is_empty() {
            format!("{value:+}%")
        } else {
            format!("{value}%")
        };
        return format!("{logical}  •  {axis} {percent}");
    }
    format!("{logical}  •  {}", key_source_label(ui, code))
}

/// Tester values arrive as logical values: buttons 0..100, stick axes -100..100.
fn set_tester_visual_state(ui: &HomeWindow, control: &str, value: i32) {
    let pressed = value >= 50;
    let axis = value.clamp(-100, 100);
    match control {
        "menu_confirm" => ui.set_tester_face_south(pressed),
        "menu_back" => ui.set_tester_face_east(pressed),
        "face_north" => ui.set_tester_face_north(pressed),
        "face_west" => ui.set_tester_face_west(pressed),
        "menu_up" => ui.set_tester_dpad_up(pressed),
        "menu_down" => ui.set_tester_dpad_down(pressed),
        "menu_left" => ui.set_tester_dpad_left(pressed),
        "menu_right" => ui.set_tester_dpad_right(pressed),
        "l1" => ui.set_tester_l1(pressed),
        "r1" => ui.set_tester_r1(pressed),
        "l2" => {
            ui.set_tester_l2(pressed);
            ui.set_tester_left_trigger(value.clamp(0, 100));
        }
        "r2" => {
            ui.set_tester_r2(pressed);
            ui.set_tester_right_trigger(value.clamp(0, 100));
        }
        "l3" => ui.set_tester_l3(pressed),
        "r3" => ui.set_tester_r3(pressed),
        "settings" => ui.set_tester_start(pressed),
        "select" => ui.set_tester_select(pressed),
        "quick_menu" => ui.set_tester_hotkey(pressed),
        "left_x" => ui.set_tester_left_x(axis),
        "left_y" => ui.set_tester_left_y(axis),
        "right_x" => ui.set_tester_right_x(axis),
        "right_y" => ui.set_tester_right_y(axis),
        _ => {}
    }
}

fn reset_tester_visual_state(ui: &HomeWindow) {
    ui.set_tester_face_south(false);
    ui.set_tester_face_east(false);
    ui.set_tester_face_north(false);
    ui.set_tester_face_west(false);
    ui.set_tester_dpad_up(false);
    ui.set_tester_dpad_down(false);
    ui.set_tester_dpad_left(false);
    ui.set_tester_dpad_right(false);
    ui.set_tester_l1(false);
    ui.set_tester_r1(false);
    ui.set_tester_l2(false);
    ui.set_tester_r2(false);
    ui.set_tester_l3(false);
    ui.set_tester_r3(false);
    ui.set_tester_start(false);
    ui.set_tester_select(false);
    ui.set_tester_hotkey(false);
    ui.set_tester_left_x(0);
    ui.set_tester_left_y(0);
    ui.set_tester_right_x(0);
    ui.set_tester_right_y(0);
    ui.set_tester_left_trigger(0);
    ui.set_tester_right_trigger(0);
}

/// Controller Mapping rows, one list: buttons, then each stick's axes
/// followed by its deadzone, then Restore Default Mapping.
/// kind: 0 button, 1 stick axis, 2 deadzone, 3 restore.
fn apply_mapping_rows(ui: &HomeWindow, rows: Vec<(String, i32, String, bool)>) {
    let mut entries: Vec<ControllerMappingEntry> = Vec::with_capacity(rows.len() + 3);
    for (control, kind, source, customized) in rows {
        entries.push(ControllerMappingEntry {
            label: control_label(ui, &control).into(),
            value: source_label(ui, &source, kind == 1).into(),
            control: control.as_str().into(),
            kind,
            customized,
        });
        let deadzone = match control.as_str() {
            "left_y" => "left_deadzone",
            "right_y" => "right_deadzone",
            _ => continue,
        };
        entries.push(ControllerMappingEntry {
            label: control_label(ui, deadzone).into(),
            value: "".into(),
            control: deadzone.into(),
            kind: 2,
            customized: false,
        });
    }
    entries.push(ControllerMappingEntry {
        label: tr(ui, 365, "Restore Default Mapping").into(),
        value: "".into(),
        control: "".into(),
        kind: 3,
        customized: false,
    });
    ui.set_controller_mapping(ModelRc::from(Rc::new(VecModel::from(entries))));
    let count = ui.get_controller_mapping().row_count() as i32;
    if ui.get_controller_mapping_index() >= count {
        ui.set_controller_mapping_index(count - 1);
    }
    update_controller_mapping_scroll(ui);
}

fn selected_mapping_entry(ui: &HomeWindow) -> Option<ControllerMappingEntry> {
    ui.get_controller_mapping()
        .row_data(ui.get_controller_mapping_index().max(0) as usize)
}

fn refresh_controller_mapping(ui: &HomeWindow) {
    let id = ui.get_controller_selected_id().to_string();
    if id.is_empty() {
        return;
    }

    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<(Vec<(String, i32, String, bool)>, (i32, i32))> {
            let connection = crate::bus::system()?;
            let proxy = controllers_proxy(&connection)?;
            let rows: Vec<(String, i32, String, bool)> =
                proxy.call("GetMapping", &(id.as_str(),))?;
            let deadzones: (i32, i32) =
                proxy.call("GetDeadzones", &(id.as_str(),))?;
            Ok((rows, deadzones))
        })();
        match result {
            Ok((rows, (left, right))) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        ui.set_controller_left_deadzone(left);
                        ui.set_controller_right_deadzone(right);
                        apply_mapping_rows(&ui, rows);
                    }
                });
            }
            Err(error) => eprintln!("home: controller mapping refresh failed={error}"),
        }
    });
}

fn reset_controller_mapping(ui: &HomeWindow) {
    let id = ui.get_controller_selected_id().to_string();
    ui.set_controller_mapping_reset_armed(false);
    if id.is_empty() {
        return;
    }
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = controllers_proxy(&connection)?;
            proxy.call("ResetMapping", &(id.as_str(),))
        })();
        /* MappingChanged refreshes the page on success. */
        if let Err(error) = result {
            eprintln!("home: ResetMapping failed={error}");
        }
    });
}

fn set_controller_deadzone(ui: &HomeWindow, stick: &'static str, delta: i32) {
    let id = ui.get_controller_selected_id().to_string();
    if id.is_empty() {
        return;
    }
    let current = if stick == "left" {
        ui.get_controller_left_deadzone()
    } else {
        ui.get_controller_right_deadzone()
    };
    let next = (current + delta).clamp(0, 50);
    if stick == "left" {
        ui.set_controller_left_deadzone(next);
    } else {
        ui.set_controller_right_deadzone(next);
    }

    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = controllers_proxy(&connection)?;
            proxy.call("SetDeadzone", &(id.as_str(), stick, next))
        })();
        if let Err(error) = result {
            eprintln!("home: SetDeadzone failed={error}");
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                refresh_controller_mapping(&ui);
            }
        });
    });
}

fn guarded_scroll_offset(index: i32, count: i32, visible: i32, current: i32) -> i32 {
    let visible = visible.max(1);
    if count <= visible || count <= 0 {
        return 0;
    }

    let index = index.clamp(0, count - 1);
    let max_offset = (count - visible).max(0);
    let mut offset = current.clamp(0, max_offset);
    let guard = if visible >= 3 { 1 } else { 0 };
    let top_guard = offset + guard;
    let bottom_guard = offset + visible - 1 - guard;

    if index < top_guard {
        offset = (index - guard).max(0);
    } else if index > bottom_guard {
        offset = index - (visible - 1 - guard);
    }

    offset.clamp(0, max_offset)
}

/// Scroll offset for a sectioned category page (home.slint `sec-row-y`):
/// `a`, `b`, `c` are the first rows of the later sections (0 = none). Like
/// `guarded_scroll_offset`, it keeps one row of context above and below the
/// focused row, but the inline section headers decide what fits.
pub(crate) fn sectioned_scroll(ui: &HomeWindow, index: i32, count: i32, current: i32, (a, b, c): (i32, i32, i32)) -> i32 {
    if count <= 0 {
        return 0;
    }
    let index = index.clamp(0, count - 1);
    let mut offset = current.clamp(0, index);
    if index > 0 && index - 1 < offset {
        offset = index - 1;
    }
    let below = (index + 1).min(count - 1);
    while offset < index && !ui.invoke_sec_row_visible(below, offset, a, b, c) {
        offset += 1;
    }
    offset
}

/* The rows of Connectivity that are there: Wi-Fi (0-2) and Bluetooth (3-5)
 * only on a console that has them. */
fn connectivity_rows(count: i32, wifi: bool, bluetooth: bool) -> Vec<i32> {
    (0..count).filter(|k| match k { 0..=2 => wifi, 3..=5 => bluetooth, _ => true }).collect()
}

/* What the console has (nuubos-capabilities, from its device tree). Without
 * the list, or with the device there all the same (a USB one), it is shown. */
fn fitted(list: &str, name: &str, there: bool) -> bool {
    there || !list.lines().any(|l| l.strip_prefix(name) == Some("=0"))
}

pub(crate) fn refresh_fitted(ui: &HomeWindow) {
    let list = std::fs::read_to_string("/run/nuubos/capabilities").unwrap_or_default();
    ui.set_wifi_fitted(fitted(&list, "wifi", Path::new("/sys/class/net/wlan0").exists()));
    ui.set_bluetooth_fitted(fitted(&list, "bluetooth", Path::new("/sys/class/bluetooth/hci0").exists()));
    ui.set_hdmi_fitted(fitted(&list, "hdmi", false));
    ui.set_hypersleep_fitted(fitted(&list, "hypersleep", false));
    ui.set_faststart_fitted(fitted(&list, "faststart", false));
}

#[cfg(test)]
#[test]
fn a_failure_without_the_technical_reason() {
    assert_eq!(without_reason("Connect failed: {0}"), "Connect failed");
    assert_eq!(without_reason("Échec de la connexion\u{202f}: {0}"), "Échec de la connexion");
    assert_eq!(without_reason("连接失败：{0}"), "连接失败");
    assert_eq!(without_reason("Bez důvodu"), "Bez důvodu");
}

#[cfg(test)]
#[test]
fn what_is_not_there_is_not_shown() {
    assert_eq!(connectivity_rows(8, true, true), [0, 1, 2, 3, 4, 5, 6, 7]);
    assert_eq!(connectivity_rows(8, true, false), [0, 1, 2, 6, 7]);
    assert_eq!(connectivity_rows(8, false, false), [6, 7]);
    let list = "wifi=1\nbluetooth=0\n";
    assert!(fitted(list, "wifi", false) && !fitted(list, "bluetooth", false));
    assert!(fitted(list, "bluetooth", true) && fitted("", "bluetooth", false) && fitted(list, "hdmi", false));
    assert_eq!([2, 3, 4, 5].map(|p| power_row_id(p, true)), [2, 3, 4, 5]);
    assert_eq!([2, 3, 4, 5].map(|p| power_row_id(p, false)), [2, 4, 5, 6]);
    assert_eq!([oob_next(2, 3, true), oob_next(4, 3, true)], [3, 3]);
    assert_eq!([oob_next(2, 3, false), oob_next(4, 3, false), oob_next(1, 2, false)], [4, 2, 2]);
}

fn update_controller_list_scroll(ui: &HomeWindow) {
    let count = ui.get_controllers().row_count() as i32;
    ui.set_controller_list_scroll_offset(guarded_scroll_offset(
        ui.get_controller_list_index(),
        count,
        ui.get_settings_list_visible_rows(),
        ui.get_controller_list_scroll_offset(),
    ));
}

fn update_player_assignment_scroll(ui: &HomeWindow) {
    let count = ui.get_player_assignments().row_count() as i32;
    ui.set_player_assignment_scroll_offset(guarded_scroll_offset(
        ui.get_player_assignment_index(),
        count,
        ui.get_settings_list_visible_rows(),
        ui.get_player_assignment_scroll_offset(),
    ));
}

fn update_controller_mapping_scroll(ui: &HomeWindow) {
    let count = ui.get_controller_mapping().row_count() as i32;
    ui.set_controller_mapping_scroll_offset(guarded_scroll_offset(
        ui.get_controller_mapping_index(),
        count,
        ui.get_settings_list_visible_rows(),
        ui.get_controller_mapping_scroll_offset(),
    ));
}

fn open_controller_detail(ui: &HomeWindow, controller: ControllerEntry) {
    ui.set_controller_selected_id(controller.id);
    ui.set_controller_selected_name(controller.name);
    ui.set_controller_selected_transport(controller.transport);
    ui.set_controller_selected_preferred_player(controller.preferred_player);
    ui.set_controller_selected_effective_player(controller.effective_player);
    ui.set_controller_detail_index(0);
    navigate_settings_view(ui, 13);
}

fn update_settings_choice_scroll(ui: &HomeWindow) {
    let count = ui.get_settings_choice_options().row_count() as i32;
    let visible=ui.get_settings_choice_visible_rows().max(1);
    ui.set_settings_choice_scroll(guarded_scroll_offset(
        ui.get_settings_choice_index(),
        count,
        visible,
        ui.get_settings_choice_scroll(),
    ));
}

fn open_settings_choice(
    ui: &HomeWindow,
    context: &str,
    title: &str,
    options: Vec<(String, String)>,
    current_value: &str,
) {
    let entries: Vec<SettingsChoiceEntry> = options
        .into_iter()
        .map(|(value, label)| SettingsChoiceEntry {
            value: value.into(),
            label: label.into(),
        })
        .collect();

    let selected = entries
        .iter()
        .position(|entry| entry.value.as_str() == current_value)
        .unwrap_or(0) as i32;

    ui.set_settings_choice_context(context.into());
    ui.set_settings_choice_title(title.into());
    ui.set_settings_choice_options(ModelRc::from(Rc::new(VecModel::from(entries))));
    ui.set_settings_choice_index(selected);
    ui.set_settings_choice_scroll(0);
    ui.set_settings_choice_open(true);
    update_settings_choice_scroll(ui);
}

fn open_player_assignment_dropdown(ui: &HomeWindow) {
    let player_index = ui.get_player_assignment_index().max(0) as usize;
    let Some(assignment) = ui.get_player_assignments().row_data(player_index) else {
        return;
    };

    let mut options = vec![(String::new(), tr(ui, 122, "Automatic"))];
    for i in 0..ui.get_controllers().row_count() {
        if let Some(controller) = ui.get_controllers().row_data(i) {
            let label = if controller.connected {
                controller.name.to_string()
            } else {
                format!("{}{}", controller.name, tr(ui, 221, " • unavailable"))
            };
            options.push((controller.id.to_string(), label));
        }
    }

    open_settings_choice(
        ui,
        "player-assignment",
        &format!("{}{}", tr(ui, 220, "Player "), assignment.player),
        options,
        assignment.controller_id.as_str(),
    );
}

fn audio_socket_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(AUDIO_SOCKET)?;
    stream.write_all(command.as_bytes())?;
    stream.shutdown(std::net::Shutdown::Write)?;
    let mut reply = String::new();
    BufReader::new(stream).read_to_string(&mut reply)?;
    Ok(reply)
}

fn play_ui_sound(action: &str) {
    /* The steps of one page jump: its sound was the first. */
    if PAGING.with(|p| p.get()) {
        return;
    }
    let cue = match action {
        "menu_confirm" => Some("select"),
        "menu_back" => Some("back"),
        "menu_up" | "menu_down" | "menu_left" | "menu_right" => Some("navigation"),
        "settings" => Some("quick-settings"),
        /* Named cues (no input action). */
        "launch" => Some("launch"),
        "error" => Some("error"),
        _ => None,
    };

    if let Some(cue) = cue {
        let cue = cue.to_owned();
        thread::spawn(move || {
            let _ = audio_socket_command(&format!("SFX PLAY {cue}"));
        });
    }
}

fn adjust_system_sounds_volume(ui: &HomeWindow, delta: i32) {
    let requested = (ui.get_system_sounds_volume() + delta).clamp(0, 100);
    ui.set_system_sounds_volume(requested);
    thread::spawn(move || {
        let _ = audio_socket_command(&format!("SYSTEM VOLUME SET {requested}"));
    });
}

fn adjust_applications_volume(ui: &HomeWindow, delta: i32) {
    let requested = (ui.get_applications_volume() + delta).clamp(0, 100);
    ui.set_applications_volume(requested);
    thread::spawn(move || {
        let _ = audio_socket_command(&format!("APPLICATIONS VOLUME SET {requested}"));
    });
}

/// Mute/unmute Applications or Home Music (audiod remembers the level).
fn toggle_stream_mute(ui: &HomeWindow, music: bool) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let reply = audio_socket_command(if music { "MUSIC MUTE TOGGLE" } else { "APPLICATIONS MUTE TOGGLE" })
            .unwrap_or_default();
        let Some(level) = reply.trim().strip_prefix("OK ").and_then(|v| v.parse::<i32>().ok()) else { return };
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                if music {
                    ui.set_home_music_volume(level);
                } else {
                    ui.set_applications_volume(level);
                }
            }
        });
    });
}

fn set_navigation_sounds_enabled(ui: &HomeWindow, enabled: bool) {
    ui.set_navigation_sounds_enabled(enabled);
    thread::spawn(move || {
        let value = if enabled { 1 } else { 0 };
        let _ = audio_socket_command(&format!("SYSTEM NAVIGATION SET {value}"));
    });
}

fn set_notify_sounds_enabled(ui: &HomeWindow, enabled: bool) {
    ui.set_notify_sounds_enabled(enabled);
    thread::spawn(move || {
        let value = if enabled { 1 } else { 0 };
        let _ = audio_socket_command(&format!("SYSTEM NOTIFY SET {value}"));
    });
}

/* Home Music On/Off (user request 2026-10-28): audiod stops or resumes the
 * music; the volume stays as it was. */
fn set_home_music_enabled(ui: &HomeWindow, enabled: bool) {
    ui.set_home_music_enabled(enabled);
    thread::spawn(move || {
        let value = if enabled { 1 } else { 0 };
        let _ = audio_socket_command(&format!("MUSIC ENABLED SET {value}"));
    });
}

/* Volume Button Step (GitHub #6): percent per Vol+/Vol- press, applied by
 * audiod. */
const VOLUME_STEPS: [i32; 4] = [1, 2, 5, 10];

/* The choice sheet, as every multiple-choice row in Settings. */
fn open_volume_step_choice(ui: &HomeWindow) {
    let options = VOLUME_STEPS.iter().map(|v| (v.to_string(), format!("{v}%"))).collect();
    open_settings_choice(ui, "volume-step", &tr(ui, 1418, "Volume Button Step"), options, &ui.get_volume_step().to_string());
}

fn set_volume_step(ui: &HomeWindow, value: &str) {
    let Some(step) = value.parse::<i32>().ok().filter(|v| VOLUME_STEPS.contains(v)) else { return };
    ui.set_volume_step(step);
    thread::spawn(move || {
        let _ = audio_socket_command(&format!("VOLUME STEP SET {step}"));
    });
}

fn parse_audio_policy_int(command: &str, fallback: i32) -> i32 {
    audio_socket_command(command)
        .ok()
        .and_then(|reply| reply.trim().parse::<i32>().ok())
        .unwrap_or(fallback)
}

fn refresh_audio_policy(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        warm::wait_for(AUDIO_SOCKET);
        let applications = parse_audio_policy_int("APPLICATIONS VOLUME GET", 100).clamp(0, 100);
        let navigation = parse_audio_policy_int("SYSTEM NAVIGATION GET", 1) != 0;
        let notify = parse_audio_policy_int("SYSTEM NOTIFY GET", 1) != 0;
        let music = parse_audio_policy_int("MUSIC ENABLED GET", 1) != 0;
        let volume_step = parse_audio_policy_int("VOLUME STEP GET", 1);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                ui.set_applications_volume(applications);
                ui.set_volume_step(volume_step);
                ui.set_navigation_sounds_enabled(navigation);
                ui.set_notify_sounds_enabled(notify);
                ui.set_home_music_enabled(music);
            }
        });
    });
}

fn adjust_home_music_volume(ui: &HomeWindow, delta: i32) {
    let requested = (ui.get_home_music_volume() + delta).clamp(0, 100);
    ui.set_home_music_volume(requested);
    thread::spawn(move || {
        let _ = audio_socket_command(&format!("MUSIC VOLUME SET {requested}"));
    });
}

fn refresh_audio(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<AudioProductState> {
            let connection = crate::bus::service("org.nuubOS.Audio")?;
            let proxy = audio_proxy(&connection)?;
            let (mode, selected, volume, volume_supported,
                 bluetooth_available, headphones_available,
                 hdmi_available, speaker_available,
                 system_volume, home_music_volume, home_music_playing,
                 usb_available, _usb_microphone_available):
                (String, String, i32, bool, bool, bool, bool, bool, i32, i32, bool, bool, bool) =
                proxy.call("GetSnapshot2", &())?;
            Ok(AudioProductState {
                mode,
                selected,
                volume,
                volume_supported,
                bluetooth_available,
                usb_available,
                headphones_available,
                hdmi_available,
                speaker_available,
                system_volume,
                home_music_volume,
                home_music_playing,
            })
        })();

        match result {
            Ok(state) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_audio_product_state(&ui, state);
                    }
                });
            }
            Err(error) => eprintln!("home: Audio snapshot failed={error}"),
        }
    });
}

fn start_home_music_session() {
    /* The user's own music (Media) plays instead. */
    if mediaui::MUSIC.load(Ordering::SeqCst) {
        return;
    }
    if let Ok(connection) = crate::bus::system() {
        if let Ok(proxy) = audio_proxy(&connection) {
            let result: zbus::Result<()> = proxy.call("StartHomeMusic", &());
            if let Err(error) = result {
                eprintln!("home: StartHomeMusic failed={error}");
            }
        }
    }
}

/* A game session started or ended (nuubos-emud). Home Music belongs to Home
 * being foreground; the game owns audio while it runs. Controllers need
 * nothing here: inputd routes them to the game gamepads by itself. */
fn on_game_session(ui: &HomeWindow, running: bool) {
    eprintln!("home: game session running={running}");
    home_window_shown(ui, !running);
    if running {
        thread::spawn(stop_home_music_session);
    } else {
        thread::spawn(start_home_music_session);
        /* A games card inserted during the session asks now. */
        storageui::maybe_ask(ui);
    }
}

/* While a game or a port covers Home, its window is destroyed (on Wayland
 * Slint's hide() drops the surface and the GL context): FemtoVG's textures,
 * layers and glyph atlas, ~88 MB of GPU memory on the CubeXX (2026-10-29),
 * go back to the system for the game. It comes back when the game starts
 * quitting (the Quick Menu's closing screen covers it meanwhile) or at
 * the session end. */
pub(crate) fn home_window_shown(ui: &HomeWindow, shown: bool) {
    let visible = ui.window().is_visible();
    if shown && !visible {
        if let Err(error) = ui.show() {
            eprintln!("home: window show failed={error}");
        }
        ui.window().set_fullscreen(true);
        /* Under the closing screen, so they are there when Home is seen
         * (minimal stack; they went in kmsui::on_lend). */
        library::lend_covers(ui, false);
    } else if !shown && visible {
        if let Err(error) = ui.hide() {
            eprintln!("home: window hide failed={error}");
        }
    }
}

fn stop_home_music_session() {
    if let Ok(connection) = crate::bus::system() {
        if let Ok(proxy) = audio_proxy(&connection) {
            let result: zbus::Result<()> = proxy.call("StopHomeMusic", &());
            if let Err(error) = result {
                eprintln!("home: StopHomeMusic failed={error}");
            }
        }
    }
}

fn start_audio_product_listener(ui: &HomeWindow) {
    refresh_audio(ui);
    refresh_audio_policy(ui);
    let weak = ui.as_weak();

    thread::spawn(move || loop {
        let connection = match crate::bus::service("org.nuubOS.Audio") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Audio bus failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let proxy = match audio_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Audio proxy failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        if !mediaui::MUSIC.load(Ordering::SeqCst) {
            let start_music: zbus::Result<()> = proxy.call("StartHomeMusic", &());
            if let Err(error) = start_music {
                eprintln!("home: StartHomeMusic failed={error}");
            }
        }

        let mut signals = match proxy.receive_signal("StateChanged2") {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Audio signal failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        for message in &mut signals {
            let state = message
                .body()
                .deserialize::<(String, String, i32, bool, bool, bool, bool, bool, i32, i32, bool, bool, bool)>();
            let Ok((mode, selected, volume, volume_supported,
                    bluetooth_available, headphones_available,
                    hdmi_available, speaker_available,
                    system_volume, home_music_volume, home_music_playing,
                    usb_available, _usb_microphone_available)) = state else {
                eprintln!("home: invalid Audio StateChanged payload");
                continue;
            };
            let state = AudioProductState {
                mode,
                selected,
                volume,
                volume_supported,
                bluetooth_available,
                usb_available,
                headphones_available,
                hdmi_available,
                speaker_available,
                system_volume,
                home_music_volume,
                home_music_playing,
            };
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    apply_audio_product_state(&ui, state);
                }
            });
        }

        thread::sleep(Duration::from_millis(250));
    });
}

fn audio_set_output(ui: &HomeWindow, output: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = audio_proxy(&connection)?;
            proxy.call("SetOutput", &(output.as_str(),))
        })();
        if let Err(error) = result {
            eprintln!("home: Audio SetOutput failed={error}");
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                refresh_audio(&ui);
            }
        });
    });
}

fn audio_adjust_volume(ui: &HomeWindow, delta: i32) {
    if !ui.get_audio_volume_supported() {
        return;
    }

    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = audio_proxy(&connection)?;
            proxy.call("AdjustVolume", &(delta,))
        })();
        if let Err(error) = result {
            eprintln!("home: Audio AdjustVolume failed={error}");
        }
    });
}

/// Mute/unmute = audiod's hard-mute 0% master; unmuting restores the
/// previous level (audiod owns the remembered value).
fn audio_toggle_mute(ui: &HomeWindow) {
    if !ui.get_audio_volume_supported() {
        return;
    }

    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = audio_proxy(&connection)?;
            proxy.call("ToggleMute", &())
        })();
        if let Err(error) = result {
            eprintln!("home: Audio ToggleMute failed={error}");
        }
    });
}

fn audio_stop_test_tone(ui: &HomeWindow) {
    ui.set_audio_test_tone_playing(false);
    thread::spawn(move || {
        let _ = Command::new(AUDIO_TEST_TONE)
            .arg("stop")
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    });
}

fn audio_toggle_test_tone(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = Command::new(AUDIO_TEST_TONE)
            .arg("toggle")
            .stdin(Stdio::null())
            .output();

        let playing = match result {
            Ok(output) if output.status.success() => {
                String::from_utf8_lossy(&output.stdout).trim() == "playing"
            }
            Ok(output) => {
                eprintln!(
                    "home: audio test tone failed status={:?}: {}",
                    output.status.code(),
                    String::from_utf8_lossy(&output.stderr).trim()
                );
                false
            }
            Err(error) => {
                eprintln!("home: audio test tone failed={error}");
                false
            }
        };

        let weak_now = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak_now.upgrade() {
                ui.set_audio_test_tone_playing(playing);
            }
        });

        if !playing {
            return;
        }

        /* The bundled jingle is ten seconds long. Check once after it should
         * have completed; no persistent polling is introduced. */
        thread::sleep(Duration::from_millis(10_250));
        let still_playing = Command::new(AUDIO_TEST_TONE)
            .arg("status")
            .stdin(Stdio::null())
            .output()
            .ok()
            .map(|output| {
                output.status.success()
                    && String::from_utf8_lossy(&output.stdout).trim() == "playing"
            })
            .unwrap_or(false);

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                ui.set_audio_test_tone_playing(still_playing);
            }
        });
    });
}

fn open_audio_output_dropdown(ui: &HomeWindow) {
    let mut options = vec![
        ("auto".to_owned(), tr(ui, 122, "Automatic")),
    ];

    if ui.get_audio_bluetooth_available() {
        options.push(("bluetooth".to_owned(), tr(ui, 331, "Bluetooth Audio")));
    }

    if ui.get_audio_usb_available() {
        options.push(("usb".to_owned(), tr(ui, 1476, "USB Audio")));
    }

    /* Speaker/headphones are one physical analog route.  Jack insertion
     * selects the physical destination; the product UI must not imply it can
     * override that hardware routing. */
    options.push(("analog".to_owned(), tr(ui, 332, "Analog Audio")));

    if ui.get_audio_hdmi_available() {
        options.push(("hdmi".to_owned(), "HDMI".to_owned()));
    }

    open_settings_choice(
        ui,
        "audio-output",
        &tr(ui, 133, "Audio Output"),
        options,
        ui.get_audio_mode().as_str(),
    );
}


fn open_auto_battery_dropdown(ui: &HomeWindow) {
    let values = [0, 10, 15, 20, 25, 30, 40, 50];
    let options = values
        .into_iter()
        .map(|value| {
            (
                value.to_string(),
                if value == 0 { tr(ui, 54, "Off") } else { format!("≤ {}%", value) },
            )
        })
        .collect();
    open_settings_choice(
        ui,
        "system-auto-battery",
        &tr(ui, 53, "Automatic Battery Saver"),
        options,
        ui.get_system_auto_battery_threshold().to_string().as_str(),
    );
}

fn open_charge_limit_dropdown(ui: &HomeWindow) {
    let options = [80, 85, 90, 95, 100]
        .into_iter()
        .map(|value| {
            (
                value.to_string(),
                if value == 100 { tr(ui, 54, "Off") } else { format!("{}%", value) },
            )
        })
        .collect();
    open_settings_choice(
        ui,
        "system-charge-limit",
        &tr(ui, 900, "Charge Limit"),
        options,
        ui.get_system_charge_limit().to_string().as_str(),
    );
}

fn open_power_on_hold_dropdown(ui: &HomeWindow) {
    let options = [(128, "128 ms"), (512, "512 ms"), (1000, "1 s"), (2000, "2 s")]
        .into_iter()
        .map(|(value, label)| (value.to_string(), label.to_owned()))
        .collect();
    open_settings_choice(
        ui,
        "system-power-on-hold",
        &tr(ui, 1604, "Hold Power to Turn On"),
        options,
        ui.get_system_power_on_hold().to_string().as_str(),
    );
}

fn open_sleep_timeout_dropdown(ui: &HomeWindow) {
    let values = [0, 1, 2, 5, 10, 15, 30, 45, 60, 120];
    let options = values
        .into_iter()
        .map(|value| {
            (
                value.to_string(),
                if value == 0 { tr(ui, 54, "Off") } else { format!("{} min", value) },
            )
        })
        .collect();
    open_settings_choice(
        ui,
        "system-sleep",
        &tr(ui, 56, "Sleep After"),
        options,
        ui.get_system_sleep_after_min().to_string().as_str(),
    );
}

fn refresh_display_state(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let brightness = Command::new(DISPLAYCTL)
            .arg("brightness")
            .stdin(Stdio::null())
            .output()
            .ok()
            .and_then(|output| {
                String::from_utf8_lossy(&output.stdout)
                    .trim()
                    .parse::<i32>()
                    .ok()
            })
            .unwrap_or(60)
            .clamp(1, 100);

        let hdmi_connected = Command::new(DISPLAYCTL)
            .arg("hdmi")
            .stdin(Stdio::null())
            .output()
            .ok()
            .map(|output| String::from_utf8_lossy(&output.stdout).trim() == "connected")
            .unwrap_or(false);

        let temp_status = Command::new(DISPLAYCTL)
            .arg("temperature-supported")
            .stdin(Stdio::null())
            .output();
        let temp_available = temp_status
            .as_ref()
            .map(|o| o.status.success())
            .unwrap_or(false);
        let temperature = Command::new(DISPLAYCTL)
            .arg("temperature")
            .stdin(Stdio::null())
            .output()
            .ok()
            .and_then(|o| String::from_utf8_lossy(&o.stdout).trim().parse::<i32>().ok())
            .unwrap_or(6500);
        /* Night Light: mode=, strength=, start=, end= lines. */
        let night = Command::new(DISPLAYCTL)
            .arg("night-light")
            .stdin(Stdio::null())
            .output()
            .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
            .unwrap_or_default();
        let night_value = |key: &str| {
            night
                .lines()
                .find_map(|l| l.strip_prefix(key).and_then(|v| v.strip_prefix('=')))
                .unwrap_or("")
                .to_owned()
        };
        let night_mode = match night_value("mode").as_str() {
            "on" => "on",
            "auto" => "auto",
            _ => "off",
        }
        .to_owned();
        let night_strength = night_value("strength").parse::<i32>().unwrap_or(50).clamp(10, 100);
        let night_start = Some(night_value("start")).filter(|v| v.len() == 5).unwrap_or_else(|| "21:00".to_owned());
        let night_end = Some(night_value("end")).filter(|v| v.len() == 5).unwrap_or_else(|| "07:00".to_owned());

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                ui.set_display_brightness(brightness);
                ui.set_display_brightness_available(!hdmi_connected);
                /* Color Temperature and the Night Light rows come and go
                 * (HDMI has no gamma table; Off has no strength): the focus
                 * stays on the same function. */
                let focus = display_audio_row(&ui);
                ui.set_display_color_temperature_available(temp_available);
                ui.set_display_color_temperature(temperature);
                ui.set_night_light_mode(night_mode.into());
                focus_display_audio_row(&ui, focus);
                ui.set_night_light_strength(night_strength);
                ui.set_night_light_start(night_start.into());
                ui.set_night_light_end(night_end.into());
            }
        });
    });
}

fn adjust_display_brightness(ui: &HomeWindow, delta: i32) {
    if !ui.get_display_brightness_available() {
        return;
    }

    let requested = (ui.get_display_brightness() + delta).clamp(1, 100);
    ui.set_display_brightness(requested);
    let weak = ui.as_weak();

    thread::spawn(move || {
        let result = Command::new(DISPLAYCTL)
            .arg("brightness")
            .arg(requested.to_string())
            .stdin(Stdio::null())
            .output();

        if let Err(error) = result {
            eprintln!("home: brightness update failed={error}");
        }

        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                refresh_display_state(&ui);
            }
        });
    });
}

/* Text Size (GitHub #64, emiduran: "keeping the overall UI layout
 * intact"): a device setting of nuubos-systemd (`text_size` 0..2); every
 * font size of nuubUI and the Quick Menu is multiplied by Theme.text-scale,
 * the layouts keep their size. */
pub fn text_scale(size: i32) -> f32 {
    match size { 1 => 1.12, 2 => 1.25, _ => 1.0 }
}

pub(crate) fn apply_text_size(ui: &HomeWindow, size: i32) {
    let size = size.clamp(0, 2);
    ui.set_text_size(size);
    /* The device Text Size times the theme's font scale (themes.rs). */
    ui.global::<Theme>().set_text_scale(text_scale(size) * themes::font_scale());
}

fn set_text_size(ui: &HomeWindow, size: i32) {
    if size == ui.get_text_size() {
        return;
    }
    apply_text_size(ui, size);
    system_set(ui, format!("SET TEXT_SIZE {size}"));
}

fn open_text_size_choice(ui: &HomeWindow) {
    let options = vec![
        ("0".to_owned(), tr(ui, 303, "Default")),
        ("1".to_owned(), tr(ui, 1525, "Large")),
        ("2".to_owned(), tr(ui, 1526, "Extra Large")),
    ];
    open_settings_choice(ui, "text-size", &tr(ui, 1524, "Text Size"), options, &ui.get_text_size().to_string());
}

fn adjust_display_color_temperature(ui: &HomeWindow, delta: i32) {
    if !ui.get_display_color_temperature_available() {
        return;
    }
    let requested = (ui.get_display_color_temperature() + delta).clamp(3500, 7500);
    ui.set_display_color_temperature(requested);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = Command::new(DISPLAYCTL)
            .arg("temperature")
            .arg(requested.to_string())
            .stdin(Stdio::null())
            .output();
        if let Err(error) = result {
            eprintln!("home: color temperature update failed={error}");
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                refresh_display_state(&ui);
            }
        });
    });
}

/// Runs nuubos-displayctl with `args` off the UI thread, then reads the
/// display state back.
fn displayctl_then_refresh(ui: &HomeWindow, args: Vec<String>) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        if let Err(error) = Command::new(DISPLAYCTL).args(&args).stdin(Stdio::null()).output() {
            eprintln!("home: displayctl {} failed={error}", args.join(" "));
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                refresh_display_state(&ui);
            }
        });
    });
}

/// Night Light (Discord request): Off, On, Scheduled.
fn set_night_light_mode(ui: &HomeWindow, mode: &str) {
    let focus = display_audio_row(ui);
    ui.set_night_light_mode(mode.into());
    focus_display_audio_row(ui, focus);
    displayctl_then_refresh(ui, vec!["night-light".into(), mode.into()]);
}

fn cycle_night_light_mode(ui: &HomeWindow, step: i32) {
    const MODES: [&str; 3] = ["off", "on", "auto"];
    let current = MODES.iter().position(|m| *m == ui.get_night_light_mode().as_str()).unwrap_or(0) as i32;
    let next = (current + if step == 0 { 1 } else { step }).rem_euclid(3) as usize;
    set_night_light_mode(ui, MODES[next]);
}

fn open_night_light_choice(ui: &HomeWindow) {
    let options = vec![
        ("off".to_owned(), tr(ui, 54, "Off")),
        ("on".to_owned(), tr(ui, 222, "On")),
        ("auto".to_owned(), tr(ui, 1534, "Scheduled")),
    ];
    open_settings_choice(ui, "night-light", &tr(ui, 1533, "Night Light"), options, &ui.get_night_light_mode().to_string());
}

fn adjust_night_light_strength(ui: &HomeWindow, step: i32) {
    if ui.get_night_light_mode().as_str() == "off" {
        return;
    }
    let value = (ui.get_night_light_strength() + 10 * step).clamp(10, 100);
    ui.set_night_light_strength(value);
    displayctl_then_refresh(ui, vec!["night-light-strength".into(), value.to_string()]);
}

/// Schedule times move by 30 minutes and wrap around midnight.
fn adjust_night_light_time(ui: &HomeWindow, end: bool, step: i32) {
    if ui.get_night_light_mode().as_str() != "auto" {
        return;
    }
    let minutes = |t: &str| {
        let (h, m) = t.split_once(':').unwrap_or(("0", "0"));
        h.parse::<i32>().unwrap_or(0) * 60 + m.parse::<i32>().unwrap_or(0)
    };
    let format = |m: i32| format!("{:02}:{:02}", m / 60, m % 60);
    let mut start = minutes(ui.get_night_light_start().as_str());
    let mut stop = minutes(ui.get_night_light_end().as_str());
    let moved = if end { &mut stop } else { &mut start };
    *moved = ((*moved / 30 + step) * 30).rem_euclid(24 * 60);
    ui.set_night_light_start(format(start).into());
    ui.set_night_light_end(format(stop).into());
    displayctl_then_refresh(ui, vec!["night-light-schedule".into(), format(start), format(stop)]);
}

fn apply_settings_choice(ui: &HomeWindow) {
    let index = ui.get_settings_choice_index().max(0) as usize;
    let Some(entry) = ui.get_settings_choice_options().row_data(index) else {
        return;
    };
    let context = ui.get_settings_choice_context().to_string();
    let value = entry.value.to_string();
    if context.as_str() != "timezone-region" {
        ui.set_settings_choice_open(false);
    }

    match context.as_str() {
        c if c.starts_with("moonlight-") => moonlight::apply_choice(c, &value),
        "text-size" => set_text_size(ui, value.parse().unwrap_or(0)),
        "night-light" => set_night_light_mode(ui, &value),
        "tv-signal" => refresh_tv_signal(ui, Some(value.to_string())),
        c if c.starts_with("game-") || c.starts_with("emu-") || c == "update-channel" => gameui::apply_choice(ui, c, value),
        c if c.starts_with("files-") || c.starts_with("share-") || c.starts_with("backup-") => filesui::apply_choice(ui, c, value),
        c if c.starts_with("find-") => findui::apply_choice(ui, c, value),
        c if c.starts_with("media-") => mediaui::apply_choice(ui, c, value),
        c if storageui::owns_choice(c) => storageui::apply_choice(ui, c, value),
        c if syncui::owns_choice(c) => syncui::apply_choice(ui, c, value),
        "rumble-mode" => rumble_set_mode(ui, value),
        "volume-step" => set_volume_step(ui, &value),
        "player-assignment" => {
            let player_index = ui.get_player_assignment_index().max(0) as usize;
            let Some(assignment) = ui.get_player_assignments().row_data(player_index) else {
                return;
            };
            let player = assignment.player;
            let name = if value.is_empty() {
                String::new()
            } else {
                let mut found = String::new();
                for i in 0..ui.get_controllers().row_count() {
                    if let Some(controller) = ui.get_controllers().row_data(i) {
                        if controller.id.as_str() == value {
                            found = controller.name.to_string();
                            break;
                        }
                    }
                }
                found
            };
            let weak = ui.as_weak();
            thread::spawn(move || {
                let result = (|| -> zbus::Result<()> {
                    let connection = crate::bus::system()?;
                    let proxy = controllers_proxy(&connection)?;
                    proxy.call("SetPlayerPreference", &(player, value.as_str(), name.as_str()))
                })();
                if let Err(error) = result {
                    eprintln!("home: player assignment failed={error}");
                }
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        refresh_controllers(&ui);
                    }
                });
            });
        }
        c if c.starts_with("lighting-") => lighting::apply_choice(c, value),
        "audio-output" => {
            audio_set_output(ui, value);
        }
        "system-auto-battery" => {
            system_set(ui, format!("SET AUTO_BATTERY {}", value));
        }
        "system-power-key" => {
            system_set(ui, format!("SET POWER_KEY_SLEEP {}", value));
        }
        "system-power-on-hold" => {
            system_set(ui, format!("SET POWER_ON_HOLD {}", value));
        }
        "system-charge-limit" => {
            system_set(ui, format!("SET CHARGE_LIMIT {}", value));
        }
        "system-sleep" => {
            system_set(ui, format!("SET SLEEP {}", value));
        }
        "ui-language" => { let v=value.clone();thread::spawn(move||{let _=localization_command(&format!("SET LANGUAGE {}",v));}); }
        "user-login-mode" => {thread::spawn(move||{let _=users_command(&format!("SET_LOGIN_MODE	{}",value));});}
        "default-user" => {thread::spawn(move||{let _=users_command(&format!("SET_DEFAULT	{}",value));});}
        "timezone-region" => { open_timezone_city(ui,value); }
        "timezone-city" => {thread::spawn(move||{let _=regional_command(&format!("SET_TIMEZONE	{}",value));});}
        "keyboard-layout" => {thread::spawn(move||{let _=regional_command(&format!("SET_KEYBOARD	{}",value));});}
        _ => {}
    }
}

fn set_controller_tester(ui: &HomeWindow, enabled: bool) {
    let id = ui.get_controller_selected_id().to_string();
    if enabled && id.is_empty() {
        return;
    }

    if enabled {
        ui.set_tester_action(tr(ui, 249, "Press any control").into());
        reset_tester_visual_state(ui);
    }

    thread::spawn(move || {
        if let Ok(connection) = crate::bus::system() {
            if let Ok(proxy) = controllers_proxy(&connection) {
                let _: zbus::Result<()> =
                    proxy.call("SetTester", &(enabled, if enabled { id.as_str() } else { "" }));
            }
        }
    });
}

fn begin_controller_remap(ui: &HomeWindow) {
    let id = ui.get_controller_selected_id().to_string();
    let Some(entry) = selected_mapping_entry(ui) else {
        return;
    };
    if entry.kind != 0 && entry.kind != 1 {
        return;
    }
    let control = entry.control.to_string();
    let prompt = if entry.kind == 0 {
        tr(ui, 362, "Press the new control • wait 5 s to cancel")
    } else if control.ends_with("_x") {
        tr(ui, 363, "Move the stick right • any button cancels")
    } else {
        tr(ui, 364, "Move the stick down • any button cancels")
    };

    ui.set_controller_remap_waiting(true);
    ui.set_controller_remap_prompt(prompt.into());

    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = controllers_proxy(&connection)?;
            proxy.call("BeginRemap", &(id.as_str(), control.as_str()))
        })();
        if let Err(error) = result {
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    ui.set_controller_remap_waiting(false);
                    eprintln!("home: BeginRemap failed={error}");
                }
            });
        }
    });
}

fn cancel_controller_remap(ui: &HomeWindow) {
    if !ui.get_controller_remap_waiting() {
        return;
    }
    ui.set_controller_remap_waiting(false);
    thread::spawn(move || {
        if let Ok(connection) = crate::bus::system() {
            if let Ok(proxy) = controllers_proxy(&connection) {
                let _: zbus::Result<()> = proxy.call("CancelRemap", &());
            }
        }
    });
}

fn refresh_rumble(ui: &HomeWindow) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<(bool, String)> {
            let connection = crate::bus::service("org.nuubOS.Rumble")?;
            let proxy = rumble_proxy(&connection)?;
            let (supported, _enabled): (bool, bool) = proxy.call("GetState", &())?;
            let mode: String = proxy.call("GetMode", &())?;
            Ok((supported, mode))
        })();
        if let Ok((supported, mode)) = result {
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    ui.set_rumble_supported(supported);
                    ui.set_rumble_mode(mode.into());
                }
            });
        }
    });
}

/* Vibration Intensity (rumbled SetMode): off | light | strong, for every
 * controller (GitHub #20). */
fn rumble_set_mode(ui: &HomeWindow, mode: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = rumble_proxy(&connection)?;
            proxy.call("SetMode", &(mode.as_str(),))
        })();
        match result {
            Ok(()) => {
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        ui.set_rumble_mode(mode.into());
                    }
                });
            }
            Err(error) => eprintln!("home: rumble mode failed={error}"),
        }
    });
}

fn open_rumble_mode_dropdown(ui: &HomeWindow) {
    let options = vec![
        ("off".to_owned(), tr(ui, 54, "Off")),
        ("light".to_owned(), tr(ui, 1403, "Light")),
        ("strong".to_owned(), tr(ui, 1404, "Strong")),
    ];
    let current = ui.get_rumble_mode().to_string();
    open_settings_choice(ui, "rumble-mode", &tr(ui, 1402, "Vibration Intensity"), options, &current);
}

fn rumble_test() {
    thread::spawn(move || {
        if let Ok(connection) = crate::bus::system() {
            if let Ok(proxy) = rumble_proxy(&connection) {
                let result: zbus::Result<()> = proxy.call("Test", &());
                if let Err(error) = result {
                    eprintln!("home: rumble test failed={error}");
                }
            }
        }
    });
}

fn start_controller_signal_listener(ui: &HomeWindow, signal_name: &'static str) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let connection = match crate::bus::service("org.nuubOS.Controllers") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Controllers bus failed={error}");
                return;
            }
        };
        let proxy = match controllers_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Controllers proxy failed={error}");
                return;
            }
        };
        let mut signals = match proxy.receive_signal(signal_name) {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Controllers signal {signal_name} failed={error}");
                return;
            }
        };

        for message in &mut signals {
            match signal_name {
                "DevicesChanged" => {
                    let body = message
                        .body()
                        .deserialize::<(Vec<(String, String, String, bool, bool, i32, i32, i32)>,)>();
                    if let Ok((rows,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                apply_controller_rows(&ui, rows);
                            }
                        });
                    }
                }
                "AssignmentsChanged" => {
                    let body = message
                        .body()
                        .deserialize::<(Vec<(i32, String, String, bool)>,)>();
                    if let Ok((rows,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                apply_player_assignment_rows(&ui, rows);
                            }
                        });
                    }
                }
                "MappingChanged" => {
                    let body = message.body().deserialize::<(String,)>();
                    if let Ok((id,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if ui.get_controller_selected_id().as_str() == id {
                                    refresh_controller_mapping(&ui);
                                }
                            }
                        });
                    }
                }
                "InputEvent" => {
                    let body = message
                        .body()
                        .deserialize::<(String, String, i32, i32, i32)>();
                    if let Ok((id, control, event_type, code, value)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if ui.get_controller_selected_id().as_str() == id {
                                    set_tester_visual_state(&ui, &control, value);
                                    if event_type != 1 || value != 0 {
                                        let label = tester_display_label(
                                            &ui,
                                            &control,
                                            event_type,
                                            code,
                                            value,
                                        );
                                        ui.set_tester_action(label.into());
                                    }
                                }
                            }
                        });
                    }
                }
                "TesterExitRequested" => {
                    let body = message.body().deserialize::<(String,)>();
                    if let Ok((id,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if ui.get_controller_selected_id().as_str() == id
                                    && ui.get_settings_view() == 14
                                {
                                    navigate_settings_view(
                                        &ui,
                                        ui.get_controller_tester_return_view(),
                                    );
                                }
                            }
                        });
                    }
                }
                "RemapCaptured" | "RemapCancelled" => {
                    /* RemapCaptured carries (id, control, source), RemapCancelled
                     * (id, control); both end the capture. MappingChanged
                     * refreshes the rows after a capture. */
                    let id = message
                        .body()
                        .deserialize::<(String, String, String)>()
                        .map(|(id, _, _)| id)
                        .or_else(|_| {
                            message.body().deserialize::<(String, String)>().map(|(id, _)| id)
                        });
                    if let Ok(id) = id {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if ui.get_controller_selected_id().as_str() == id {
                                    ui.set_controller_remap_waiting(false);
                                }
                            }
                        });
                    }
                }
                _ => {}
            }
        }
    });
}

fn start_controllers_product_listener(ui: &HomeWindow) {
    refresh_controllers(ui);
    start_controller_signal_listener(ui, "DevicesChanged");
    start_controller_signal_listener(ui, "AssignmentsChanged");
    start_controller_signal_listener(ui, "MappingChanged");
    start_controller_signal_listener(ui, "InputEvent");
    start_controller_signal_listener(ui, "RemapCaptured");
    start_controller_signal_listener(ui, "RemapCancelled");
    start_controller_signal_listener(ui, "TesterExitRequested");
}

fn start_rumble_listener(ui: &HomeWindow) {
    refresh_rumble(ui);
    let weak = ui.as_weak();
    thread::spawn(move || {
        let Ok(connection) = crate::bus::service("org.nuubOS.Rumble") else {
            return;
        };
        let Ok(proxy) = rumble_proxy(&connection) else {
            return;
        };
        let Ok(mut signals) = proxy.receive_signal("StateChanged") else {
            return;
        };

        for message in &mut signals {
            if message.body().deserialize::<(bool, bool)>().is_ok() {
                /* The intensity is read again with the state. */
                let weak = weak.clone();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        refresh_rumble(&ui);
                    }
                });
            }
        }
    });
}

fn update_bluetooth_scroll(ui: &HomeWindow, known: bool) {
    let index = if known { ui.get_bluetooth_known_index() } else { ui.get_bluetooth_device_index() };
    let count = if known {
        ui.get_bluetooth_known_devices().row_count() as i32
    } else {
        ui.get_bluetooth_devices().row_count() as i32
    };
    let current = if known {
        ui.get_bluetooth_known_scroll_offset()
    } else {
        ui.get_bluetooth_device_scroll_offset()
    };
    let offset = guarded_scroll_offset(index, count, ui.get_settings_list_visible_rows(), current);

    if known {
        ui.set_bluetooth_known_scroll_offset(offset);
    } else {
        ui.set_bluetooth_device_scroll_offset(offset);
    }
}

fn open_bluetooth_detail(ui: &HomeWindow, device: BluetoothDeviceEntry, return_view: i32) {
    ui.set_bluetooth_selected_address(device.address);
    ui.set_bluetooth_selected_name(device.name);
    ui.set_bluetooth_selected_kind(device.kind);
    ui.set_bluetooth_selected_paired(device.paired);
    ui.set_bluetooth_selected_connected(device.connected);
    ui.set_bluetooth_selected_trusted(device.trusted);
    ui.set_bluetooth_detail_index(0);
    ui.set_bluetooth_detail_return_view(return_view);
    bluetooth_notice(ui, "");
    navigate_settings_view(ui, 9);
}

fn wifi_notice(ui: &HomeWindow, text: impl Into<SharedString>) {
    ui.set_wifi_notice(text.into());
}

fn wifi_set_enabled(ui: &HomeWindow, enabled: bool) {
    let weak = ui.as_weak();
    wifi_notice(ui, if enabled { tr(ui, 250, "Enabling Wi-Fi…") } else { tr(ui, 251, "Disabling Wi-Fi…") });
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("SetEnabled", &(enabled,))
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => wifi_notice(&ui, ""),
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 252, "Wi-Fi toggle failed: {0}", &error)),
                }
            }
        });
    });
}

fn wifi_start_scan_session(ui: &HomeWindow) {
    let weak = ui.as_weak();
    ui.set_wifi_scanning(true);
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("StartScanSession", &())
        })();
        if let Err(error) = result {
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    ui.set_wifi_scanning(false);
                    wifi_notice(&ui, tr_failed(&ui, 253, "Scan failed: {0}", &error));
                }
            });
        }
    });
}

fn wifi_stop_scan_session(ui: &HomeWindow) {
    ui.set_wifi_scanning(false);
    thread::spawn(move || {
        let _ = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("StopScanSession", &())
        })();
    });
}

/* The system keyboard (settings-view 6) is on screen: Start = Done
 * (community request 2026-10-25). */
static KEYBOARD_OPEN: AtomicBool = AtomicBool::new(false);

fn navigate_settings_view(ui: &HomeWindow, next_view: i32) {
    let previous_view = ui.get_settings_view();
    KEYBOARD_OPEN.store(next_view == 6, Ordering::SeqCst);

    if previous_view == 2 && next_view != 2 {
        wifi_stop_scan_session(ui);
    }
    if previous_view == 7 && next_view != 7 {
        bluetooth_stop_discovery_session(ui);
    }
    if previous_view == 14 && next_view != 14 {
        set_controller_tester(ui, false);
    }
    /* Recovery's Delete hint on a saved backup (filesui). */
    if previous_view == filesui::RECOVERY_VIEW && next_view != filesui::RECOVERY_VIEW {
        ui.set_settings_north_hint("".into());
    }
    if previous_view == 15 && next_view != 15 {
        cancel_controller_remap(ui);
        ui.set_controller_mapping_reset_armed(false);
    }
    if next_view == 10 && previous_view != 10 {
        /* The swap is the active user's (inputd's per-user bindings,
         * reloaded at a user switch, out of this process): resync on
         * entry so a stale toggle state can't linger. */
        refresh_hint_mapping(ui);
    }
    if previous_view == 23 && next_view == 0 {
        /* Returning to the rail previews General from the top again. */
        ui.set_general_scroll_offset(0);
    }
    if previous_view == 18 && next_view != 18 {
        /* settings-view 0 is only the category-rail focus state. The right pane
         * is the same real page. Reset its viewport when focus returns to the
         * rail so re-entering starts from the top without changing content. */
        ui.set_display_audio_scroll_offset(0);
    }
    if ui.get_settings_choice_open() {
        ui.set_settings_choice_open(false);
        if ui.get_settings_choice_context().starts_with("lighting-") {
            lighting::end_preview();
        }
    }

    ui.set_settings_view(next_view);
    set_system_info_live(next_view == 21);
    if previous_view == 6 && next_view != 6 {
        /* The physical keyboard navigates again. */
        ui.invoke_focus_navigation();
    }

    if next_view == 27 {
        ui.set_recovery_armed(-1);
        ui.set_recovery_stage(0);
        ui.set_recovery_notice("".into());
        ui.set_diag_index(0);
    }

    if previous_view != 2 && next_view == 2 {
        ui.set_wifi_network_index(0);
        ui.set_wifi_network_scroll_offset(0);
        wifi_notice(ui, "");
        refresh_wifi_networks(ui, false);
        wifi_start_scan_session(ui);
    }

    if previous_view != 7 && next_view == 7 {
        ui.set_bluetooth_device_index(0);
        ui.set_bluetooth_device_scroll_offset(0);
        bluetooth_notice(ui, "");
        refresh_bluetooth_devices(ui);
        bluetooth_start_discovery_session(ui);
    }
    if next_view == 10 {
        refresh_controllers(ui);
        refresh_rumble(ui);
        lighting::refresh(ui);
    }
    if next_view == 11 || next_view == 12 {
        refresh_controllers(ui);
    }
    if previous_view != 14 && next_view == 14 {
        set_controller_tester(ui, true);
    }
    if next_view == 15 {
        refresh_controller_mapping(ui);
    }
    if next_view == 10 {
        refresh_rumble(ui);
    }
    if next_view == 17 {
        lighting::refresh(ui);
    }
    if next_view == 18 {
        refresh_display_state(ui);
        refresh_audio(ui);
        refresh_audio_policy(ui);
    }
    if matches!(next_view, 19 | 20 | 21 | POWER_VIEW) {
        refresh_system(ui);
    }
}

fn wifi_connect(ui: &HomeWindow, ssid: String, password: String, hidden: bool) {
    let weak = ui.as_weak();
    wifi_notice(ui, tr_arg(ui, 254, "Connecting to {0}…", &ssid));
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("Connect", &(ssid.as_str(), password.as_str(), hidden))
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        wifi_notice(&ui, "");
                        refresh_wifi_networks(&ui, false);
                        refresh_wifi_networks(&ui, true);
                    }
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 255, "Connect failed: {0}", &error)),
                }
            }
        });
    });
}

fn wifi_start_wps(ui: &HomeWindow, ssid: String) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("StartWps", &(ssid.as_str(),))
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                /* The active state and its instruction come with WpsStateChanged. */
                if let Err(error) = result {
                    wifi_notice(&ui, tr_failed(&ui, 710, "WPS failed: {0}", &error));
                }
            }
        });
    });
}

fn wifi_cancel_wps() {
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("CancelWps", &())
        })();
        if let Err(error) = result {
            eprintln!("home: Wi-Fi CancelWps failed={error}");
        }
    });
}

fn apply_wifi_wps_active(ui: &HomeWindow, active: bool) {
    ui.set_wifi_wps_active(active);
    let instruction = tr(ui, 707, "Press the WPS button on your router…");
    if active {
        wifi_notice(ui, instruction);
    } else if ui.get_wifi_notice().as_str() == instruction {
        /* Failures replace the instruction through OperationFailed. */
        wifi_notice(ui, "");
    }
}

fn wifi_disconnect(ui: &HomeWindow) {
    let weak = ui.as_weak();
    wifi_notice(ui, tr(ui, 256, "Disconnecting…"));
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("Disconnect", &())
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        wifi_notice(&ui, "");
                        ui.set_wifi_selected_current(false);
                        refresh_wifi_networks(&ui, false);
                        refresh_wifi_networks(&ui, true);
                    }
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 257, "Disconnect failed: {0}", &error)),
                }
            }
        });
    });
}

fn wifi_forget(ui: &HomeWindow, ssid: String) {
    let weak = ui.as_weak();
    wifi_notice(ui, tr_arg(ui, 258, "Forgetting {0}…", &ssid));
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("Forget", &(ssid.as_str(),))
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => {
                        wifi_notice(&ui, "");
                        navigate_settings_view(&ui, 4);
                        refresh_wifi_networks(&ui, true);
                        refresh_wifi_networks(&ui, false);
                    }
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 259, "Forget failed: {0}", &error)),
                }
            }
        });
    });
}

/* runtime_only: refresh only the live lease values (address, mask, gateway,
 * DNS) and keep the configuration being edited and the focused row. */
fn fetch_wifi_ip_configuration(ui: &HomeWindow, ssid: String, runtime_only: bool) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = (|| -> zbus::Result<(String, String, u32, String, String, String, String, u32, String, String, String)> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call("GetIpConfiguration", &(ssid.as_str(),))
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok((mode, address, prefix, netmask, gateway, dns,
                        runtime_address, runtime_prefix, runtime_netmask,
                        runtime_gateway, runtime_dns)) => {
                        ui.set_wifi_runtime_address(runtime_address.into());
                        ui.set_wifi_runtime_prefix(runtime_prefix as i32);
                        ui.set_wifi_runtime_netmask(runtime_netmask.into());
                        ui.set_wifi_runtime_gateway(runtime_gateway.into());
                        ui.set_wifi_runtime_dns(runtime_dns.into());
                        if runtime_only {
                            return;
                        }
                        ui.set_wifi_ip_mode(mode.into());
                        ui.set_wifi_ip_address(address.into());
                        ui.set_wifi_ip_prefix(prefix as i32);
                        ui.set_wifi_ip_netmask(netmask.into());
                        ui.set_wifi_ip_gateway(gateway.into());
                        ui.set_wifi_ip_dns(dns.into());
                        ui.set_wifi_ip_index(0);
                        wifi_notice(&ui, "");
                    }
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 260, "IP configuration failed: {0}", &error)),
                }
            }
        });
    });
}

fn save_wifi_ip_configuration(ui: &HomeWindow) {
    let ssid = ui.get_wifi_selected_ssid().to_string();
    let mode = ui.get_wifi_ip_mode().to_string();
    let address = ui.get_wifi_ip_address().to_string();
    let prefix = ui.get_wifi_ip_prefix().clamp(0, 32) as u32;
    let gateway = ui.get_wifi_ip_gateway().to_string();
    let dns = ui.get_wifi_ip_dns().to_string();
    let weak = ui.as_weak();
    wifi_notice(ui, tr(ui, 261, "Applying network settings…"));
    thread::spawn(move || {
        let result = (|| -> zbus::Result<()> {
            let connection = crate::bus::system()?;
            let proxy = wifi_proxy(&connection)?;
            proxy.call(
                "SetIpConfiguration",
                &(ssid.as_str(), mode.as_str(), address.as_str(), prefix,
                  gateway.as_str(), dns.as_str()),
            )
        })();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                match result {
                    Ok(()) => wifi_notice(&ui, ""),
                    Err(error) => wifi_notice(&ui, tr_failed(&ui, 260, "IP configuration failed: {0}", &error)),
                }
            }
        });
    });
}

fn prefix_to_netmask(prefix: i32) -> String {
    if !(0..=32).contains(&prefix) {
        return String::new();
    }
    let mask = if prefix == 0 { 0u32 } else { u32::MAX << (32 - prefix) };
    format!("{}.{}.{}.{}",
            (mask >> 24) & 0xff,
            (mask >> 16) & 0xff,
            (mask >> 8) & 0xff,
            mask & 0xff)
}

fn netmask_to_prefix(value: &str) -> Option<i32> {
    let address: Ipv4Addr = value.parse().ok()?;
    let mask = u32::from(address);
    let prefix = mask.leading_ones() as i32;
    let expected = if prefix == 0 { 0u32 } else { u32::MAX << (32 - prefix) };
    if mask == expected { Some(prefix) } else { None }
}

fn open_system_keyboard(
    ui: &HomeWindow,
    title: &str,
    purpose: i32,
    return_view: i32,
    input_kind: &str,
    initial: &str,
) {
    ui.set_keyboard_title(title.into());
    ui.set_keyboard_purpose(purpose);
    ui.set_keyboard_return_view(return_view);
    ui.set_keyboard_input_kind(input_kind.into());
    ui.set_keyboard_secret(input_kind == "password");
    ui.set_keyboard_value(initial.into());
    KEYS.with(|k| {
        let mut keys = Keyboard::new(Kind::from_name(input_kind), &ui.get_keyboard_layout());
        /* User names start capitalized. */
        keys.shift = matches!(purpose, 8 | 9) && initial.is_empty();
        *k.borrow_mut() = keys;
    });
    apply_keyboard(ui);
    navigate_settings_view(ui, 6);
    ui.invoke_focus_system_keyboard();
    KB_CURSOR.with(|c| *c.borrow_mut() = (initial.len(), initial.to_owned()));
    keyboard_caret(ui, initial, initial.len());
    ui.invoke_system_keyboard_place_cursor(initial.len() as i32);
}

fn valid_ipv4(value: &str, allow_empty: bool) -> bool {
    (allow_empty && value.is_empty()) || value.parse::<Ipv4Addr>().is_ok()
}

fn valid_dns(value: &str) -> bool {
    if value.trim().is_empty() {
        return true;
    }
    value
        .split(|c: char| c == ',' || c.is_ascii_whitespace())
        .filter(|part| !part.is_empty())
        .all(|part| part.parse::<Ipv4Addr>().is_ok())
}

fn finish_system_keyboard(ui: &HomeWindow) {
    let purpose = ui.get_keyboard_purpose();
    let value = ui.get_keyboard_value().to_string();
    let return_view = ui.get_keyboard_return_view();

    match purpose {
        0 => {
            let ssid = ui.get_wifi_selected_ssid().to_string();
            let hidden = ui.get_wifi_pending_hidden();
            if ssid.is_empty() {
                wifi_notice(ui, tr(ui, 262, "SSID is required"));
                return;
            }
            if !value.is_empty() && value.len() < 8 {
                wifi_notice(ui, tr(ui, 263, "Password must contain at least 8 characters"));
                return;
            }
            navigate_settings_view(ui, return_view);
            ui.set_keyboard_value("".into());
            ui.set_wifi_pending_hidden(false);
            wifi_connect(ui, ssid, value, hidden);
        }
        1 => {
            if value.is_empty() {
                wifi_notice(ui, tr(ui, 262, "SSID is required"));
                return;
            }
            ui.set_wifi_selected_ssid(value.clone().into());
            ui.set_wifi_selected_security(tr(ui, 264, "Hidden").into());
            ui.set_wifi_selected_saved(false);
            ui.set_wifi_selected_current(false);
            ui.set_wifi_pending_hidden(true);
            open_system_keyboard(ui, &format!("{} • {value}", tr(ui, 172, "Password")), 0, 2, "password", "");
        }
        2 => {
            if !valid_ipv4(&value, false) {
                wifi_notice(ui, tr(ui, 265, "Enter a valid IPv4 address"));
                return;
            }
            ui.set_wifi_ip_address(value.into());
            navigate_settings_view(&ui, 4);
        }
        3 => {
            let Ok(prefix) = value.parse::<i32>() else {
                wifi_notice(ui, tr(ui, 266, "Prefix must be between 0 and 32"));
                return;
            };
            if !(0..=32).contains(&prefix) {
                wifi_notice(ui, tr(ui, 266, "Prefix must be between 0 and 32"));
                return;
            }
            ui.set_wifi_ip_prefix(prefix);
            ui.set_wifi_ip_netmask(prefix_to_netmask(prefix).into());
            navigate_settings_view(&ui, 4);
        }
        4 => {
            if !valid_ipv4(&value, true) {
                wifi_notice(ui, tr(ui, 267, "Gateway must be empty or a valid IPv4 address"));
                return;
            }
            ui.set_wifi_ip_gateway(value.into());
            navigate_settings_view(&ui, 4);
        }
        5 => {
            if !valid_dns(&value) {
                wifi_notice(ui, tr(ui, 268, "DNS must contain IPv4 addresses separated by comma or space"));
                return;
            }
            ui.set_wifi_ip_dns(value.into());
            navigate_settings_view(&ui, 4);
        }
        6 => {
            let Some(prefix) = netmask_to_prefix(&value) else {
                wifi_notice(ui, tr(ui, 269, "Enter a contiguous IPv4 subnet mask"));
                return;
            };
            ui.set_wifi_ip_prefix(prefix);
            ui.set_wifi_ip_netmask(value.into());
            navigate_settings_view(&ui, 4);
        }
        7 => {
            if value.is_empty() || value.len() > 16 {
                bluetooth_notice(ui, tr(ui, 270, "PIN/passkey must contain 1 to 16 characters"));
                return;
            }
            let address = ui.get_bluetooth_selected_address().to_string();
            navigate_settings_view(ui, return_view);
            ui.set_keyboard_value("".into());
            bluetooth_pair_with_pin(ui, address, value);
        }
        8 => { if value.trim().is_empty(){return;} let id=ui.get_profile_edit_user_id().to_string();let name=value.trim().to_owned();navigate_settings_view(ui,return_view);ui.set_keyboard_value("".into());thread::spawn(move||{let _=users_command(&format!("SET_NAME	{}	{}",id,name));}); }
        9 => {
            if value.trim().is_empty(){return;}
            let name=value.trim().to_owned();
            navigate_settings_view(ui,return_view);
            ui.set_keyboard_value("".into());
            /* A new user also needs a profile picture: open the picker on it. */
            let w=ui.as_weak();
            thread::spawn(move||{
                let id=users_command(&format!("CREATE\t{}",name)).ok()
                    .and_then(|r|r.trim().strip_prefix("OK ").map(str::to_owned));
                if let Some(id)=id{
                    let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){
                        ui.set_profile_edit_user_id(id.into());
                        ui.set_profile_edit_name(name.into());
                        open_avatar_picker(&ui);
                    });
                }
            });
        }
        moonlight::KEYBOARD_PURPOSE_ADDRESS => moonlight::add_host(ui, &value),
        gameui::KEYBOARD_COLLECTION..=gameui::KEYBOARD_SS_PASSWORD => gameui::keyboard_done(ui, purpose, value),
        gameui::KEYBOARD_TGDB_KEY | gameui::KEYBOARD_SEARCH | gameui::KEYBOARD_GAME_NAME => gameui::keyboard_done(ui, purpose, value),
        filesui::KEYBOARD_FOLDER..=filesui::KEYBOARD_SHARE_PASSWORD => filesui::keyboard_done(ui, purpose, value),
        mediaui::KEYBOARD_SERVER..=mediaui::KEYBOARD_JF_PASSWORD => mediaui::keyboard_done(ui, purpose, value),
        mediaui::KEYBOARD_PLAYLIST | mediaui::KEYBOARD_PLAYLIST_RENAME => mediaui::keyboard_done(ui, purpose, value),
        webui::KEYBOARD_ADDRESS => webui::keyboard_done(ui, value),
        ztui::KEYBOARD_NETWORK => ztui::keyboard_done(ui, value),
        netplayui::KEYBOARD_CODE => netplayui::keyboard_done(ui, value),
        findui::KEYBOARD_TITLE..=findui::KEYBOARD_RENAME_COLLECTION => findui::keyboard_done(ui, purpose, value),
        _ => navigate_settings_view(ui, return_view),
    }
}

thread_local! {
    /* The on-screen keyboard's text cursor (byte offset) and the text it
     * belongs to: text typed on a physical keyboard puts it at the end. */
    static KB_CURSOR: std::cell::RefCell<(usize, String)> = std::cell::RefCell::new((0, String::new()));
}

fn keyboard_cursor(ui: &HomeWindow) -> (String, usize) {
    let value = ui.get_keyboard_value().to_string();
    let cursor = KB_CURSOR.with(|c| {
        let c = c.borrow();
        if c.1 == value { c.0.min(value.len()) } else { value.len() }
    });
    let mut cursor = cursor;
    while !value.is_char_boundary(cursor) {
        cursor -= 1;
    }
    (value, cursor)
}

fn keyboard_set(ui: &HomeWindow, value: String, cursor: usize) {
    KB_CURSOR.with(|c| *c.borrow_mut() = (cursor, value.clone()));
    keyboard_caret(ui, &value, cursor);
    ui.set_keyboard_value(value.into());
    ui.invoke_system_keyboard_place_cursor(cursor as i32);
}

/* What the sheet draws: the text and the part before the cursor, as shown
 * (a password shows one bullet per character). */
fn keyboard_caret(ui: &HomeWindow, value: &str, cursor: usize) {
    let secret = ui.get_keyboard_secret();
    let shown = |t: &str| if secret { "\u{25CF}".repeat(t.chars().count()) } else { t.to_owned() };
    ui.set_keyboard_caret_prefix(shown(&value[..cursor.min(value.len())]).into());
    ui.set_keyboard_shown_text(shown(value).into());
}

/* Text typed at the cursor. */
fn keyboard_insert(ui: &HomeWindow, text: &str) {
    let (mut value, cursor) = keyboard_cursor(ui);
    value.insert_str(cursor, text);
    keyboard_set(ui, value, cursor + text.len());
}

/* L2/R2 on the keyboard (Discord 2026-12-10, TraceFractal): the cursor one
 * character left or right, to fix a typo without deleting what follows. */
fn keyboard_move_cursor(ui: &HomeWindow, delta: i32) {
    let (value, mut cursor) = keyboard_cursor(ui);
    if delta < 0 {
        if let Some((i, _)) = value[..cursor].char_indices().next_back() {
            cursor = i;
        }
    } else if let Some(c) = value[cursor..].chars().next() {
        cursor += c.len_utf8();
    }
    keyboard_set(ui, value, cursor);
}

/* Deletes the character before the cursor (the Back key, or West on the
 * controller). */
fn keyboard_backspace(ui: &HomeWindow) {
    let (mut value, cursor) = keyboard_cursor(ui);
    if let Some((i, _)) = value[..cursor].char_indices().next_back() {
        value.replace_range(i..cursor, "");
        keyboard_set(ui, value, i);
    }
}

fn open_network_detail(ui: &HomeWindow, network: WifiNetworkEntry, return_view: i32) {
    let ssid = network.ssid.to_string();
    ui.set_wifi_selected_ssid(network.ssid.clone());
    ui.set_wifi_selected_security(network.security.clone());
    ui.set_wifi_selected_saved(network.saved);
    ui.set_wifi_selected_current(network.current);
    ui.set_wifi_detail_index(0);
    ui.set_wifi_detail_scroll_offset(0);
    ui.set_wifi_detail_return_view(return_view);
    navigate_settings_view(&ui, 4);
    wifi_notice(ui, "");
    fetch_wifi_ip_configuration(ui, ssid, false);
}

/* Controllers & Input rows: RGB Lighting (the last) only with RGB hardware. */
/* The rail shows the real page of the focused category: its model first. */
fn preview_category(ui: &HomeWindow, index: i32) {
    match index {
        1 => {
            refresh_fitted(ui);
            gameui::reset_services(ui);
        }
        2 => refresh_rumble(ui),
        3 | 4 => {
            ui.set_gaming_index(0);
            ui.set_gaming_scroll(0);
            gameui::refresh_gaming(ui);
        }
        5 => {
            ui.set_display_audio_scroll_offset(0);
            refresh_display_state(ui);
            refresh_audio(ui);
            refresh_audio_policy(ui);
        }
        6 => {
            ui.set_power_scroll_offset(0);
            refresh_system(ui);
            refresh_controllers(ui);
            refresh_bluetooth_devices(ui);
        }
        7 => {
            ui.set_system_scroll_offset(0);
            refresh_system(ui);
        }
        _ => {}
    }
}

fn controllers_menu_rows(ui: &HomeWindow) -> i32 {
    if ui.get_lighting_supported() { 7 } else { 6 }
}

thread_local! {
    /* A page step (L1/R1) in progress: lists stop at their ends instead
     * of wrapping, and the steps make no sound of their own. */
    static PAGING: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

thread_local! {
    /* The last list move of a Settings action: (row, count), for the
     * position indicator (show_list_position). */
    /* (row, count, rows on screen; 0 = the Settings list's) */
    static LIST_POS: std::cell::Cell<Option<(i32, i32, i32)>> = const { std::cell::Cell::new(None) };
    static LIST_POS_TIMER: slint::Timer = slint::Timer::default();
}

fn move_model_selection(current: i32, count: i32, delta: i32) -> i32 {
    if count <= 0 {
        return 0;
    }
    let next = if PAGING.with(|p| p.get()) {
        (current + delta).clamp(0, count - 1)
    } else {
        (current + delta).rem_euclid(count)
    };
    LIST_POS.with(|p| p.set(Some((next, count, 0))));
    next
}

/* A list with its own row height (Files) tells how many rows fit. */
pub(crate) fn set_list_visible_rows(rows: i32) {
    LIST_POS.with(|p| {
        if let Some((i, n, _)) = p.get() {
            p.set(Some((i, n, rows)));
        }
    });
}

/* "12 / 40" for a moment after a move up or down in a list longer than
 * the screen (home.slint list-pos); a wrap shows "1 / 40". Not on the
 * keyboard (its keys move through the same function) nor in pickers. */
fn show_list_position(ui: &HomeWindow, action: &str) {
    let Some((index, count, rows)) = LIST_POS.with(|p| p.take()) else { return };
    if !matches!(action, "menu_up" | "menu_down" | "page_prev" | "page_next") || ui.get_settings_view() == 6
        || ui.get_avatar_picker_open() || ui.get_datetime_picker_open() || ui.get_notes_open() {
        return;
    }
    let visible = if rows > 0 { rows }
        else if ui.get_settings_choice_open() { ui.get_settings_choice_visible_rows() }
        else { ui.get_settings_list_visible_rows() };
    flash_list_position(ui, index, count, visible);
}

/* The chip itself, also for the game lists (library.rs: nightly 3, the
 * game list had none). */
pub(crate) fn flash_list_position(ui: &HomeWindow, index: i32, count: i32, visible: i32) {
    if count <= visible.max(1) {
        return;
    }
    ui.set_list_pos_text(format!("{} / {}", index + 1, count).into());
    ui.set_list_pos_shown(true);
    let weak = ui.as_weak();
    LIST_POS_TIMER.with(|t| t.start(slint::TimerMode::SingleShot, Duration::from_millis(1100), move || {
        if let Some(ui) = weak.upgrade() {
            ui.set_list_pos_shown(false);
        }
    }));
}

/* One input action of a page with its own router (Files, Media, Web,
 * Game Settings, PortMaster, ...): afterwards the position chip of the
 * list it moved, as handle_settings_action does for Settings (nightly 3:
 * the chip showed only in the Settings router's lists). */
fn routed(ui: &HomeWindow, action: &str, f: impl Fn(&str)) {
    if matches!(action, "page_prev" | "page_next") {
        page_routed_list(ui, action, f);
        return;
    }
    LIST_POS.with(|p| p.set(None));
    f(action);
    show_list_position(ui, action);
}

/* L1/R1 in an app's list (Files, Game Settings, Moonlight, Netplay...;
 * Discord TraceFractal 1580621582047379516): the same page step as in
 * Settings, made of the app's own up/down. The first step tells how many
 * rows that list shows; where nothing is a list it is the only one. */
fn page_routed_list(ui: &HomeWindow, action: &str, f: impl Fn(&str)) {
    /* Not over a keyboard, picker or dialog: those own the input. */
    if ui.get_settings_view() == 6 || ui.get_avatar_picker_open() || ui.get_settings_dialog_open()
        || ui.get_datetime_picker_open() || ui.get_notes_open() {
        return;
    }
    let step = if action == "page_prev" { "menu_up" } else { "menu_down" };
    play_ui_sound(step);
    LIST_POS.with(|p| p.set(None));
    PAGING.with(|p| p.set(true));
    f(step);
    let rows = match LIST_POS.with(|p| p.get()) {
        Some((_, _, own)) if own > 0 => own,
        Some(_) if ui.get_settings_choice_open() => ui.get_settings_choice_visible_rows(),
        Some(_) => ui.get_settings_list_visible_rows(),
        None => 1,
    };
    for _ in 1..rows {
        f(step);
    }
    PAGING.with(|p| p.set(false));
    show_list_position(ui, action);
}

/* L1/R1 in a Settings list (Discord 2026-12-10, TraceFractal: a faster way
 * through long lists, as in the game list): one screen of rows up or down,
 * stopping at the first or last row. Every list moves through
 * move_model_selection, so the steps are its own up/down. */
fn page_settings_list(ui: &HomeWindow, action: &str, settings_active: &Arc<AtomicBool>) {
    let step = if action == "page_prev" { "menu_up" } else { "menu_down" };
    let rows = ui.get_settings_list_visible_rows().max(1);
    play_ui_sound("menu_down");
    PAGING.with(|p| p.set(true));
    for _ in 0..rows {
        handle_settings_action(ui, step, settings_active);
    }
    PAGING.with(|p| p.set(false));
    show_list_position(ui, action);
}

fn update_wifi_menu_scroll(ui: &HomeWindow) {
    let visible_rows = ui.get_settings_list_visible_rows().max(1);
    let index = ui.get_wifi_menu_index().max(0);
    let mut offset = ui.get_wifi_menu_scroll_offset().max(0);
    if index < offset {
        offset = index;
    } else if index >= offset + visible_rows {
        offset = index - visible_rows + 1;
    }
    ui.set_wifi_menu_scroll_offset(offset.max(0));
}

fn update_scroll_offset(ui: &HomeWindow, saved: bool) {
    let index = if saved { ui.get_wifi_saved_index() } else { ui.get_wifi_network_index() };
    let count = if saved {
        ui.get_wifi_saved_networks().row_count() as i32
    } else {
        // Connect view includes Add Hidden Network at selection index 0.
        ui.get_wifi_networks().row_count() as i32 + 1
    };
    let current = if saved {
        ui.get_wifi_saved_scroll_offset()
    } else {
        ui.get_wifi_network_scroll_offset()
    };
    let offset = guarded_scroll_offset(index, count, ui.get_settings_list_visible_rows(), current);

    if saved {
        ui.set_wifi_saved_scroll_offset(offset);
    } else {
        ui.set_wifi_network_scroll_offset(offset);
    }
}

fn update_wifi_detail_scroll(ui: &HomeWindow) {
    const DETAIL_ROWS: i32 = 10;
    ui.set_wifi_detail_scroll_offset(guarded_scroll_offset(
        ui.get_wifi_detail_index(),
        DETAIL_ROWS,
        ui.get_wifi_detail_visible_rows(),
        ui.get_wifi_detail_scroll_offset(),
    ));
}

fn start_wifi_aux_signal_listener(ui: &HomeWindow, signal_name: &'static str) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        let connection = match crate::bus::service("org.nuubOS.Wifi") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Wi-Fi auxiliary bus failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let proxy = match wifi_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Wi-Fi auxiliary proxy failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let mut signals = match proxy.receive_signal(signal_name) {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Wi-Fi {signal_name} subscription failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        if signal_name == "WpsStateChanged" {
            /* Snapshot after subscribing, so no transition is missed. */
            if let Ok(active) = proxy.call::<_, _, bool>("GetWpsActive", &()) {
                let weak = weak.clone();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_wifi_wps_active(&ui, active);
                    }
                });
            }
        }
        for message in &mut signals {
            match signal_name {
                "NetworksSnapshotChanged" => {
                    let body = message
                        .body()
                        .deserialize::<(Vec<(String, String, i32, bool, bool)>,)>();
                    match body {
                        Ok((rows,)) => {
                            let weak = weak.clone();
                            let _ = slint::invoke_from_event_loop(move || {
                                if let Some(ui) = weak.upgrade() {
                                    apply_wifi_network_rows(&ui, rows, false);
                                }
                            });
                        }
                        Err(error) => {
                            eprintln!("home: invalid Wi-Fi NetworksSnapshotChanged payload={error}");
                        }
                    }
                }
                "NetworksChanged" => {
                    let weak = weak.clone();
                    let _ = slint::invoke_from_event_loop(move || {
                        if let Some(ui) = weak.upgrade() {
                            refresh_wifi_networks(&ui, true);
                        }
                    });
                }
                "ScanStateChanged" => {
                    let body = message.body().deserialize::<(bool,)>();
                    if let Ok((scanning,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                ui.set_wifi_scanning(scanning);
                                if !scanning && !ui.get_wifi_wps_active() {
                                    wifi_notice(&ui, "");
                                    refresh_wifi_networks(&ui, false);
                                }
                            }
                        });
                    }
                }
                "OperationFailed" => {
                    let body = message.body().deserialize::<(String, String)>();
                    if let Ok((operation, text)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if operation == "wps" {
                                    let notice = match text.as_str() {
                                        "timeout" => tr(&ui, 708, "WPS timed out. Press the router button and try again."),
                                        "overlap" => tr(&ui, 709, "Several routers are in WPS mode. Try again in a few minutes."),
                                        _ => tr(&ui, 711, "WPS connection failed"),
                                    };
                                    wifi_notice(&ui, notice);
                                } else {
                                    eprintln!("home: Wi-Fi {operation} failed={text}");
                                    let notice = if operation == "scan" {
                                        without_reason(&tr(&ui, 253, "Scan failed: {0}")).to_owned()
                                    } else if text.ends_with("wrong password") {
                                        tr_arg(&ui, 255, "Connect failed: {0}", &tr(&ui, 172, "Password"))
                                    } else {
                                        without_reason(&tr(&ui, 255, "Connect failed: {0}")).to_owned()
                                    };
                                    wifi_notice(&ui, notice);
                                }
                            }
                        });
                    }
                }
                "WpsStateChanged" => {
                    let body = message.body().deserialize::<(bool,)>();
                    if let Ok((active,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                apply_wifi_wps_active(&ui, active);
                            }
                        });
                    }
                }
                "IpConfigurationChanged" => {
                    let body = message.body().deserialize::<(String,)>();
                    if let Ok((ssid,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                if ui.get_settings_view() == 4 && ui.get_wifi_selected_ssid().as_str() == ssid {
                                    fetch_wifi_ip_configuration(&ui, ssid, false);
                                }
                            }
                        });
                    }
                }
                _ => {}
            }
        }
        thread::sleep(Duration::from_millis(250));
    });
}

fn start_wifi_product_listener(ui: &HomeWindow) {
    start_wifi_aux_signal_listener(ui, "NetworksSnapshotChanged");
    start_wifi_aux_signal_listener(ui, "NetworksChanged");
    start_wifi_aux_signal_listener(ui, "ScanStateChanged");
    start_wifi_aux_signal_listener(ui, "OperationFailed");
    start_wifi_aux_signal_listener(ui, "WpsStateChanged");
    start_wifi_aux_signal_listener(ui, "IpConfigurationChanged");

    let weak = ui.as_weak();
    thread::spawn(move || loop {
        let connection = match crate::bus::service("org.nuubOS.Wifi") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Wi-Fi system bus connection failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        let proxy = match wifi_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Wi-Fi product proxy failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        let initial_snapshot: zbus::Result<(bool, String, String, String, i32)> =
            proxy.call("GetSnapshot", &());
        if let Ok((enabled, state, ssid, ipv4, signal_dbm)) = initial_snapshot {
            let snapshot = WifiProductState { enabled, state, ssid, ipv4, signal_dbm };
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    apply_wifi_product_state(&ui, snapshot);
                }
            });
        }

        let mut signals = match proxy.receive_signal("StateChanged") {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Wi-Fi signal subscription failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        for message in &mut signals {
            let body = message.body();
            let snapshot = body.deserialize::<(bool, String, String, String, i32)>();
            let Ok((enabled, state, ssid, ipv4, signal_dbm)) = snapshot else {
                eprintln!("home: invalid Wi-Fi StateChanged payload");
                continue;
            };
            let snapshot = WifiProductState { enabled, state, ssid, ipv4, signal_dbm };
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    apply_wifi_product_state(&ui, snapshot);
                    refresh_wifi_networks(&ui, false);
                    refresh_wifi_networks(&ui, true);
                }
            });
        }
        thread::sleep(Duration::from_millis(250));
    });
}

fn start_bluetooth_aux_signal_listener(ui: &HomeWindow, signal_name: &'static str) {
    let weak = ui.as_weak();
    thread::spawn(move || loop {
        let connection = match crate::bus::service("org.nuubOS.Bluetooth") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Bluetooth auxiliary bus failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let proxy = match bluetooth_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Bluetooth auxiliary proxy failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let mut signals = match proxy.receive_signal(signal_name) {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Bluetooth {signal_name} subscription failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        for message in &mut signals {
            match signal_name {
                "DevicesSnapshotChanged" => {
                    let body = message
                        .body()
                        .deserialize::<(Vec<(String, String, String, bool, bool, bool, i32, i32)>,)>();
                    match body {
                        Ok((rows,)) => {
                            let weak = weak.clone();
                            let _ = slint::invoke_from_event_loop(move || {
                                if let Some(ui) = weak.upgrade() {
                                    apply_bluetooth_device_rows(&ui, rows);
                                }
                            });
                        }
                        Err(error) => eprintln!("home: invalid Bluetooth device snapshot={error}"),
                    }
                }
                "DiscoveryStateChanged" => {
                    let body = message.body().deserialize::<(bool,)>();
                    if let Ok((discovering,)) = body {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                ui.set_bluetooth_scanning(discovering);
                            }
                        });
                    }
                }
                _ => {}
            }
        }

        thread::sleep(Duration::from_millis(250));
    });
}

fn start_bluetooth_product_listener(ui: &HomeWindow) {
    start_bluetooth_aux_signal_listener(ui, "DevicesSnapshotChanged");
    start_bluetooth_aux_signal_listener(ui, "DiscoveryStateChanged");

    let weak = ui.as_weak();
    thread::spawn(move || loop {
        let connection = match crate::bus::service("org.nuubOS.Bluetooth") {
            Ok(connection) => connection,
            Err(error) => {
                eprintln!("home: Bluetooth system bus connection failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        let proxy = match bluetooth_proxy(&connection) {
            Ok(proxy) => proxy,
            Err(error) => {
                eprintln!("home: Bluetooth product proxy failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        let initial_snapshot: zbus::Result<(bool, bool, String, u32, u32)> =
            proxy.call("GetSnapshot", &());

        match initial_snapshot {
            Ok((present, powered, address, connected_count, paired_count)) => {
                let snapshot = BluetoothProductState {
                    present,
                    powered,
                    address,
                    connected_count,
                    paired_count,
                };
                let weak = weak.clone();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        apply_bluetooth_product_state(&ui, snapshot);
                        refresh_bluetooth_devices(&ui);
                    }
                });
            }
            Err(error) => eprintln!("home: Bluetooth snapshot failed={error}"),
        }

        let mut signals = match proxy.receive_signal("StateChanged") {
            Ok(signals) => signals,
            Err(error) => {
                eprintln!("home: Bluetooth signal subscription failed={error}");
                thread::sleep(Duration::from_millis(500));
                continue;
            }
        };

        for message in &mut signals {
            let body = message.body();
            let snapshot = body.deserialize::<(bool, bool, String, u32, u32)>();
            let Ok((present, powered, address, connected_count, paired_count)) = snapshot else {
                eprintln!("home: invalid Bluetooth StateChanged payload");
                continue;
            };
            let snapshot = BluetoothProductState {
                present,
                powered,
                address,
                connected_count,
                paired_count,
            };
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    apply_bluetooth_product_state(&ui, snapshot);
                }
            });
        }

        thread::sleep(Duration::from_millis(250));
    });
}

fn load_topbar_state() -> TopbarState {
    let mut state = TopbarState::default();
    let Ok(contents) = fs::read_to_string(STATUS_STATE) else {
        return state;
    };

    for line in contents.lines() {
        let Some((key, value)) = line.split_once('=') else {
            continue;
        };

        match key {
            "TIME" => state.time = value.to_owned(),
            "USER_NAME" => state.user_name = value.to_owned(),
            "WIFI_STATE" => state.wifi_state = value.to_owned(),
            "BATTERY_PERCENT" => {
                state.battery_percent = value.parse::<i32>().unwrap_or(-1);
            }
            "BATTERY_STATE" => state.battery_state = value.to_owned(),
            "BATTERY_HEALTH" => state.battery_health = value.to_owned(),
            _ => {}
        }
    }

    state
}

fn apply_topbar_state(ui: &HomeWindow, state: TopbarState) {
    ui.set_topbar_time(state.time.into());
    /* statusd not up yet: the name of the kept users (warm_start) stays. */
    if !state.user_name.is_empty() { ui.set_current_user_name(state.user_name.into()); }
    ui.set_wifi_state(state.wifi_state.into());
    ui.set_battery_percent(state.battery_percent);
    ui.set_battery_state(state.battery_state.into());
    ui.set_battery_health(state.battery_health.into());
    ui.set_battery_label(if state.battery_percent >= 0 { format!("{}%", state.battery_percent).into() } else { "--%".into() });
}

fn apply_latest_topbar_state(weak: &slint::Weak<HomeWindow>) -> bool {
    let state = load_topbar_state();
    let weak = weak.clone();
    slint::invoke_from_event_loop(move || {
        if let Some(ui) = weak.upgrade() {
            apply_topbar_state(&ui, state);
        }
    })
    .is_ok()
}

fn start_status_listener(ui: &HomeWindow) {
    apply_topbar_state(ui, load_topbar_state());

    let weak = ui.as_weak();
    thread::spawn(move || loop {
        match UnixStream::connect(STATUS_SOCKET) {
            Ok(stream) => {
                eprintln!("home: status service connected");
                let mut reader = BufReader::new(stream);
                let mut line = String::new();

                loop {
                    line.clear();
                    match reader.read_line(&mut line) {
                        Ok(0) => {
                            eprintln!("home: status stream EOF");
                            break;
                        }
                        Ok(_) if line.trim() == "changed" => {
                            /* Same event contract as Quick Menu: statusd emits
                             * changed only after atomically publishing the new
                             * state file, then Home reloads that exact snapshot. */
                            if !apply_latest_topbar_state(&weak) {
                                return;
                            }
                        }
                        Ok(_) => {}
                        Err(error) => {
                            eprintln!("home: status read failed={error}");
                            break;
                        }
                    }
                }
            }
            Err(error) => eprintln!("home: status service unavailable={error}"),
        }

        if !apply_latest_topbar_state(&weak) {
            return;
        }
        thread::sleep(Duration::from_millis(250));
    });
}


fn input_command(command: &str) -> std::io::Result<String> {
    let mut stream = UnixStream::connect(INPUT_SOCKET)?;
    stream.write_all(command.as_bytes())?;
    stream.write_all(b"\n")?;

    let mut reader = BufReader::new(stream);
    let mut reply = String::new();
    reader.read_line(&mut reply)?;
    Ok(reply)
}

/* Controller navigation capture for the foreground nuubUI (Home, library,
 * Settings, OOB). inputd still calls it the Settings capture; it is
 * released only when the UI exits (later: while a game/app runs). */
/* While the user picker is up the Quick Menu must not open (context
 * "user-picker", checked by the Quick Menu). The navigation capture is
 * Home-wide (set_ui_capture above), so closing the picker keeps it:
 * releasing it here left Home without stick navigation after a boot
 * through the picker (inputd routes the sticks only under capture). */
fn sync_picker_capture(ui: &HomeWindow, open: bool) {
    /* The Quick Menu reads the context: no menu on the picker. */
    if open {
        write_ui_context("user-picker");
    } else if !OOB_ACTIVE.load(Ordering::SeqCst) && !SAFE_SCREEN.load(Ordering::SeqCst) {
        write_ui_context(if ui.get_settings_open() { "settings" } else { "home" });
    }
    thread::spawn(|| set_ui_capture(true));
}

fn set_ui_capture(enabled: bool) {
    let command = if enabled {
        "SETTINGS OPEN"
    } else {
        "SETTINGS CLOSE"
    };

    if let Err(error) = input_command(command) {
        eprintln!(
            "home: settings capture enabled={} failed={}",
            enabled, error
        );
    }
}

fn binding_code(action: &str) -> Option<i32> {
    let reply = input_command(&format!("BIND GET {}", action)).ok()?;
    reply.trim().parse::<i32>().ok()
}

/*
 * Linux BTN_* semantic face positions, not Xbox/Nintendo letters:
 * 0 top, 1 right, 2 bottom, 3 left.
 */
fn face_position(code: i32) -> i32 {
    match code {
        307 => 0, // BTN_NORTH
        305 => 1, // BTN_EAST
        304 => 2, // BTN_SOUTH
        308 => 3, // BTN_WEST
        _ => -1,
    }
}

/*
 * UI confirm/back swap (2026-10-24, user request): a preference for which
 * face button confirms in nuubOS's own menus, entirely separate from
 * controllersd's per-controller game mapping (BIND SET only touches
 * inputd's own bindings, kept per user, never a padmap); a game's own
 * buttons are unaffected either way. nuubos-emud asks inputd (BIND GET) to
 * keep RetroArch's own menu in agreement (emud.c ui_confirm_is_east()).
 */
fn toggle_action_button_swap(ui: &HomeWindow) {
    let swapped = ui.get_action_button_swapped();
    let (confirm, back) = if swapped { (304, 305) } else { (305, 304) };
    let old_confirm = if swapped { 305 } else { 304 };

    let confirm_ok = input_command(&format!("BIND SET menu_confirm {confirm}"))
        .map(|reply| reply.trim() == "OK")
        .unwrap_or(false);

    if confirm_ok {
        let back_ok = input_command(&format!("BIND SET menu_back {back}"))
            .map(|reply| reply.trim() == "OK")
            .unwrap_or(false);

        if !back_ok {
            /* Don't leave confirm and back on the same button: undo the
             * confirm change that already went through. */
            let _ = input_command(&format!("BIND SET menu_confirm {old_confirm}"));
        }
    }

    refresh_hint_mapping(ui);
}

fn refresh_hint_mapping(ui: &HomeWindow) {
    if let Some(codes) = read_hint_mapping() { apply_hint_mapping(ui, codes); }
}

/* menu_confirm, menu_back, face_north, face_west; None: inputd is not there
 * (Home starts before it, warm.rs) and the hints stay as they are. */
fn read_hint_mapping() -> Option<[i32; 4]> {
    let codes = [binding_code("menu_confirm")?, binding_code("menu_back")?, binding_code("face_north")?, binding_code("face_west")?];
    warm::save("hints", &codes.map(|c| c.to_string()).join(" "));
    Some(codes)
}

fn apply_hint_mapping(ui: &HomeWindow, codes: [i32; 4]) {
    ui.set_action_button_swapped(codes[0] == 305); // BTN_EAST
    ui.set_select_face_position(face_position(codes[0]));
    ui.set_back_face_position(face_position(codes[1]));
    ui.set_context_face_position(face_position(codes[2]));
    ui.set_details_face_position(face_position(codes[3]));
}

fn update_display_audio_scroll(ui: &HomeWindow, count: i32) {
    ui.set_display_audio_scroll_offset(sectioned_scroll(
        ui,
        ui.get_display_audio_index(),
        count,
        ui.get_display_audio_scroll_offset(),
        (ui.get_da_audio_start(), ui.get_da_sounds_start(), 0),
    ));
}

/// Display & Audio rows by function. Color Temperature and the Night Light
/// rows (rows 1-5) exist only when the screen takes a gamma ramp; the rows
/// below them move up when it does not.
#[derive(Clone, Copy, PartialEq, Debug)]
enum DaRow { Brightness, ColorTemperature, NightLight, NightLightStrength, NightLightStart, NightLightEnd, TextSize, Output, Volume, VolumeStep, Applications, HomeMusicOn, HomeMusic, TestSound, SystemSounds, NavigationSounds, NotifySounds }

/* The rows shown, for `da-temp` (home.slint) of the Color Temperature and
 * Night Light ones. */
fn display_audio_rows(temp: i32) -> Vec<DaRow> {
    const TEMP: [DaRow; 5] = [DaRow::ColorTemperature, DaRow::NightLight, DaRow::NightLightStrength, DaRow::NightLightStart, DaRow::NightLightEnd];
    let mut rows = vec![DaRow::Brightness];
    rows.extend_from_slice(&TEMP[..temp.clamp(0, 5) as usize]);
    rows.extend([DaRow::TextSize, DaRow::Output, DaRow::Volume, DaRow::VolumeStep, DaRow::Applications,
        DaRow::HomeMusicOn, DaRow::HomeMusic, DaRow::TestSound, DaRow::SystemSounds, DaRow::NavigationSounds, DaRow::NotifySounds]);
    rows
}

/* The focus on `row` again; a row that is gone gives it to the one before. */
fn focus_display_audio_row(ui: &HomeWindow, row: DaRow) {
    let rows = display_audio_rows(ui.get_da_temp());
    let at = rows.iter().position(|r| *r == row).unwrap_or((ui.get_da_temp() as usize).min(rows.len() - 1));
    if ui.get_display_audio_index() != at as i32 {
        ui.set_display_audio_index(at as i32);
    }
    if ui.get_settings_view() == 18 {
        update_display_audio_scroll(ui, rows.len() as i32);
    }
}

#[cfg(test)]
mod display_audio_tests {
    use super::*;
    #[test]
    fn night_light_rows_come_with_what_they_set() {
        assert_eq!(display_audio_rows(0)[..2], [DaRow::Brightness, DaRow::TextSize]);
        assert_eq!(display_audio_rows(2)[1..4], [DaRow::ColorTemperature, DaRow::NightLight, DaRow::TextSize]);
        assert_eq!(display_audio_rows(3)[3..5], [DaRow::NightLightStrength, DaRow::TextSize]);
        assert_eq!(display_audio_rows(5)[4..7], [DaRow::NightLightStart, DaRow::NightLightEnd, DaRow::TextSize]);
        /* home.slint: da-audio-start and da-sounds-start. */
        for temp in [0, 2, 3, 5] {
            let rows = display_audio_rows(temp);
            assert!(rows[2 + temp as usize] == DaRow::Output && rows[9 + temp as usize] == DaRow::SystemSounds);
        }
    }
}

fn display_audio_count(ui: &HomeWindow) -> i32 {
    display_audio_rows(ui.get_da_temp()).len() as i32
}

fn display_audio_row(ui: &HomeWindow) -> DaRow {
    let rows = display_audio_rows(ui.get_da_temp());
    rows[(ui.get_display_audio_index().max(0) as usize).min(rows.len() - 1)]
}

/// Diagnostics (EPIC-052): the redacted support bundle is a nuubos-jobd job
/// (`support-bundle`, Live Notification with progress); the page shows the
/// outcome.
fn create_support_bundle(ui: &HomeWindow) {
    ui.set_diag_busy(true);
    ui.set_recovery_notice(tr(ui, 501, "Creating support bundle…").into());
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = std::process::Command::new("/usr/bin/nuubos-jobctl")
            .args(["run", "support-bundle"])
            .output();
        let path = match result {
            Ok(out) if out.status.success() => {
                String::from_utf8_lossy(&out.stdout).trim().to_owned()
            }
            _ => String::new(),
        };
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                ui.set_diag_busy(false);
                if path.is_empty() {
                    ui.set_recovery_notice(tr(&ui, 503, "The support bundle could not be created").into());
                } else {
                    let name = path.rsplit('/').next().unwrap_or(&path).to_owned();
                    ui.set_recovery_notice(format!("{}: {}", tr(&ui, 502, "Support bundle saved"), name).into());
                }
            }
        });
    });
}

/// Runs `nuubos-recoveryctl` off the UI thread. A reply that asks for a
/// reboot or restart goes through the central lifecycle path (ACTION RESTART).
fn recovery_run(ui: &HomeWindow, args: Vec<String>, ok_index: usize, ok_text: &'static str) {
    let weak = ui.as_weak();
    thread::spawn(move || {
        let result = std::process::Command::new("/usr/sbin/nuubos-recoveryctl")
            .args(&args)
            .output();
        let reply = match result {
            Ok(out) if out.status.success() => String::from_utf8_lossy(&out.stdout).trim().to_owned(),
            _ => String::new(),
        };
        let ok = reply.starts_with("OK");
        let restart = ok && (reply.contains("restart-required") || reply.contains("reboot-required"));
        if restart {
            if let Err(error) = system_command("ACTION RESTART") {
                eprintln!("home: recovery restart failed={error}");
            }
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                if ok && ok_index == 0 {
                    ui.set_recovery_notice("".into());
                } else if ok {
                    ui.set_recovery_notice(tr(&ui, ok_index, ok_text).into());
                } else {
                    ui.set_recovery_notice(tr(&ui, 507, "The recovery operation failed").into());
                }
                /* The Recovery page shows it as its notice. */
                if ui.get_settings_view() == filesui::RECOVERY_VIEW {
                    gameui::notice(&ui, ui.get_recovery_notice().to_string());
                }
            }
        });
    });
}

/* Recovery (28, filesui), REPAIR & RESET (EPIC-049/050): Repair Settings,
 * Reset User Profile, Reset RetroArch Settings, Factory Reset, Full Factory
 * Reset, and Exit Safe Mode in safe mode. The resets are armed by the first
 * press and run on the next; the full one needs one more press
 * (recovery-stage). */
const RECOVERY_KEYS: [&str; 6] = ["repair", "reset-user", "reset-retroarch", "reset-factory", "reset-all", "safe-exit"];

pub(crate) fn is_recovery_key(key: &str) -> bool {
    RECOVERY_KEYS.contains(&key)
}

pub(crate) fn recovery_rows(ui: &HomeWindow) -> Vec<(String, GenRow, bool)> {
    let armed = gameui::armed();
    let prompt = |key: &str, normal: String| {
        if armed != key {
            normal
        } else if key == "reset-all" && ui.get_recovery_stage() == 1 {
            tr(ui, 517, "Press once more to also erase all saves")
        } else if key == "reset-retroarch" {
            tr(ui, 191, "Press again to confirm")
        } else {
            tr(ui, 516, "Press again to confirm • the console restarts")
        }
    };
    let has_user = !ui.get_active_user_id().is_empty();
    let mut rows = vec![
        ("repair".to_owned(), gameui::row(tr(ui, 505, "Repair Settings"), String::new(),
            tr(ui, 512, "Finds and fixes damaged settings files. Games and saves are not touched.")), true),
        ("reset-user".to_owned(), gameui::row(tr(ui, 508, "Reset User Profile"), String::new(),
            prompt("reset-user", tr(ui, 513, "Resets the current user's preferences, controls and app settings. Saves are kept. The console restarts."))), has_user),
        /* User request 2026-10-27: only RetroArch's own configuration
         * (nuubos-emud RESET_RETROARCH). */
        ("reset-retroarch".to_owned(), gameui::row(tr(ui, 1396, "Reset Emulator Settings"), String::new(),
            prompt("reset-retroarch", tr(ui, 1397, "Puts the current user's emulator settings back to the nuubOS defaults: RetroArch and core options, remaps, changes made in the emulators' own menus and the standalone emulators. Games, saves and states are kept."))), has_user),
        ("reset-factory".to_owned(), gameui::row(tr(ui, 510, "Factory Reset"), String::new(),
            prompt("reset-factory", tr(ui, 514, "Erases users, settings, Wi-Fi networks and Bluetooth pairings, then starts the initial setup. Games and BIOS are kept."))), true),
        ("reset-all".to_owned(), gameui::row(tr(ui, 511, "Full Factory Reset"), String::new(),
            prompt("reset-all", tr(ui, 515, "Like Factory Reset, and also erases every user's saves, states, screenshots and app data. Games and BIOS are kept."))), true),
    ];
    rows[1].1.enabled = has_user;
    rows[2].1.enabled = has_user;
    if ui.get_safe_mode() {
        rows.push(("safe-exit".to_owned(), gameui::row(tr(ui, 520, "Restart Normally"), String::new(),
            tr(ui, 712, "Leaves safe mode and restarts with your theme and settings.")), true));
    }
    rows
}

/* Confirm on a REPAIR & RESET row; false when the key is not one of them. */
pub(crate) fn recovery_confirm(ui: &HomeWindow, key: &str) -> bool {
    match key {
        "repair" => recovery_run(ui, vec!["repair".into()], 506, "Configuration checked"),
        "reset-user" | "reset-factory" | "reset-all" => {
            if gameui::armed() != key {
                ui.set_recovery_stage(0);
            } else if key == "reset-all" && ui.get_recovery_stage() == 0 {
                ui.set_recovery_stage(1);
                gameui::render(ui);
                return true;
            }
            if !gameui::arm_or(ui, key) {
                return true;
            }
            ui.set_recovery_stage(0);
            gameui::render(ui);
            match key {
                "reset-user" => {
                    let id = ui.get_active_user_id().to_string();
                    if !id.is_empty() {
                        recovery_run(ui, vec!["reset-user".into(), id], 509, "Profile reset");
                    }
                }
                "reset-factory" => recovery_run(ui, vec!["factory-reset".into(), "settings".into()], 0, ""),
                _ => recovery_run(ui, vec!["factory-reset".into(), "userdata".into()], 0, ""),
            }
        }
        "reset-retroarch" => {
            if !gameui::arm_or(ui, key) {
                return true;
            }
            gameui::render(ui);
            let weak = ui.as_weak();
            thread::spawn(move || {
                let ok = gameui::emulation("RESET_RETROARCH", false).trim() == "OK";
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(ui) = weak.upgrade() {
                        let text = if ok {
                            tr(&ui, 1398, "Emulator settings reset")
                        } else {
                            tr(&ui, 507, "The recovery operation failed")
                        };
                        ui.set_recovery_notice(text.into());
                        if ui.get_settings_view() == filesui::RECOVERY_VIEW {
                            gameui::notice(&ui, ui.get_recovery_notice().to_string());
                        }
                    }
                });
            });
        }
        "safe-exit" if ui.get_safe_mode() => exit_safe_mode(),
        _ => return false,
    }
    true
}

/// Leaves safe mode: clears the flag and restarts through the central
/// lifecycle path.
fn exit_safe_mode() {
    thread::spawn(|| {
        let _ = std::process::Command::new("/usr/sbin/nuubos-recoveryctl")
            .args(["safe-mode", "clear"])
            .output();
        let _ = system_command("ACTION RESTART");
    });
}

fn show_safe_screen(ui: &HomeWindow) {
    SAFE_SCREEN.store(true, Ordering::SeqCst);
    ui.set_safe_index(0);
    ui.set_recovery_armed(-1);
    ui.set_recovery_stage(0);
    ui.set_recovery_notice("".into());
    ui.set_settings_open(false);
    ui.set_safe_screen_open(true);
    write_ui_context("safe-mode");
}

/// Safe mode screen (EPIC-050). Rows: 0 Exit Safe Mode, then two columns
/// 1 Repair | 2 Support Bundle, 3 Reset User Profile | 4 Settings,
/// 5 Factory Reset | 6 Factory Reset and Erase User Data. Rows 3, 5 and 6
/// arm on the first press and run on the next; 6 needs one more press, as on
/// the Recovery page. Any navigation disarms.
fn handle_safe_action(ui: &HomeWindow, action: &str, settings_active: &Arc<AtomicBool>) {
    play_ui_sound(action);
    let index = ui.get_safe_index();
    let next = match action {
        "menu_up" => if index <= 2 { 0 } else { index - 2 },
        "menu_down" => if index == 0 { 1 } else if index + 2 <= 6 { index + 2 } else { index },
        "menu_left" if index > 0 && index % 2 == 0 => index - 1,
        "menu_right" if index % 2 == 1 => index + 1,
        "menu_confirm" => {
            safe_confirm(ui, index, settings_active);
            return;
        }
        _ => return,
    };
    if next != index {
        ui.set_safe_index(next);
        ui.set_recovery_armed(-1);
        ui.set_recovery_stage(0);
        if !ui.get_diag_busy() {
            ui.set_recovery_notice("".into());
        }
    }
}

fn safe_confirm(ui: &HomeWindow, row: i32, settings_active: &Arc<AtomicBool>) {
    match row {
        0 => exit_safe_mode(),
        1 => recovery_run(ui, vec!["repair".into()], 506, "Configuration checked"),
        2 if !ui.get_diag_busy() => create_support_bundle(ui),
        4 => {
            /* Wi-Fi and Remote Services for remote assistance; Back from the
             * categories returns here. */
            SAFE_SCREEN.store(false, Ordering::SeqCst);
            ui.set_safe_screen_open(false);
            settings_active.store(true, Ordering::SeqCst);
            ui.set_settings_selected_index(0);
            navigate_settings_view(ui, 0);
            ui.set_settings_open(true);
        }
        3 | 5 | 6 => {
            let user = ui.get_active_user_id().to_string();
            if row == 3 && user.is_empty() {
                return;
            }
            if ui.get_recovery_armed() != row {
                ui.set_recovery_notice("".into());
                ui.set_recovery_armed(row);
                ui.set_recovery_stage(0);
                return;
            }
            if row == 6 && ui.get_recovery_stage() == 0 {
                ui.set_recovery_stage(1);
                return;
            }
            ui.set_recovery_armed(-1);
            ui.set_recovery_stage(0);
            match row {
                3 => recovery_run(ui, vec!["reset-user".into(), user], 509, "Profile reset"),
                5 => recovery_run(ui, vec!["factory-reset".into(), "settings".into()], 0, ""),
                _ => recovery_run(ui, vec!["factory-reset".into(), "userdata".into()], 0, ""),
            }
        }
        _ => {}
    }
}

/* System: STORAGE & SOFTWARE (0 Storage, 1 Backup, 2 Software Update,
 * 3 System Information) | TROUBLESHOOTING (4 Diagnostics, 5 Recovery) |
 * EXPERIMENTAL (6 Fast Startup, then Open Lid to Wake on clamshells; user
 * decision 2026-11-19; then Power HDMI Adapters where the kernel has
 * hdmi-5v, row `system-hdmi-row`, user decision 2026-12-17). The row
 * count is `system-rows`. */
const SYSTEM_FAST_STARTUP_ROW: i32 = 6;
/* Settings → Power (settings-view 69, category 5): ENERGY SAVING (0
 * Battery Saver, 1 Automatic Battery Saver, 2 Sleep After, 3 Hypersleep) |
 * POWER BUTTON (4 Power Button, 5 Hold Power to Turn On) | BATTERY (6 Charge, 7 Health, read-only; 8
 * Charge Limit when the battery driver has one) | CONNECTED DEVICES (after
 * them, read-only, at least one row: "none"). */
const POWER_VIEW: i32 = 69;
/* The numbers with every row there; power_row_id gives the one of a place. */
const POWER_HYPERSLEEP_ROW: i32 = 3;
const POWER_KEY_SLEEP_ROW: i32 = 4;
const POWER_ON_HOLD_ROW: i32 = 5;

fn power_row_id(place: i32, hypersleep: bool) -> i32 {
    if place >= POWER_HYPERSLEEP_ROW && !hypersleep { place + 1 } else { place }
}

fn power_devices_start(ui: &HomeWindow) -> i32 {
    ui.get_power_devices_start()
}

fn power_row_count(ui: &HomeWindow) -> i32 {
    power_devices_start(ui) + (ui.get_power_devices().row_count() as i32).max(1)
}

fn update_power_scroll(ui: &HomeWindow) {
    ui.set_power_scroll_offset(sectioned_scroll(
        ui,
        ui.get_power_index(),
        power_row_count(ui),
        ui.get_power_scroll_offset(),
        (ui.get_power_button_start(), ui.get_power_battery_start(), power_devices_start(ui)),
    ));
}

thread_local! {
    /* Battery sources of the Power page: connected external controllers
     * (controllersd) and connected Bluetooth devices (bluetoothd). */
    static POWER_CONTROLLERS: std::cell::RefCell<Vec<(String, String, i32)>> = std::cell::RefCell::new(Vec::new());
    static POWER_BLUETOOTH: std::cell::RefCell<Vec<(String, String, i32)>> = std::cell::RefCell::new(Vec::new());
}

/// Rebuilds the CONNECTED DEVICES rows: controllers first, then Bluetooth
/// devices that are not controllers (controllersd already lists those,
/// with the Battery1 level).
fn rebuild_power_devices(ui: &HomeWindow) {
    let mut rows: Vec<PowerDevice> = Vec::new();
    POWER_CONTROLLERS.with(|c| {
        for (name, kind, battery) in c.borrow().iter() {
            rows.push(PowerDevice { name: name.clone().into(), kind: kind.clone().into(), battery: *battery });
        }
    });
    POWER_BLUETOOTH.with(|b| {
        for (name, kind, battery) in b.borrow().iter() {
            rows.push(PowerDevice { name: name.clone().into(), kind: kind.clone().into(), battery: *battery });
        }
    });
    ui.set_power_devices(ModelRc::from(Rc::new(VecModel::from(rows))));
    let count = power_row_count(ui);
    if ui.get_power_index() >= count {
        ui.set_power_index(count - 1);
    }
    update_power_scroll(ui);
}

fn update_system_scroll(ui: &HomeWindow) {
    ui.set_system_scroll_offset(sectioned_scroll(
        ui,
        ui.get_system_index(),
        ui.get_system_rows(),
        ui.get_system_scroll_offset(),
        (ui.get_system_support_start(), ui.get_system_experimental_start(), 0),
    ));
}

fn update_system_info_scroll(ui: &HomeWindow) {
    const COUNT: i32 = 10;
    ui.set_system_info_scroll_offset(guarded_scroll_offset(
        ui.get_system_info_index(),
        COUNT,
        ui.get_settings_list_visible_rows(),
        ui.get_system_info_scroll_offset(),
    ));
}

fn handle_settings_action(
    ui: &HomeWindow,
    action: &str,
    settings_active: &Arc<AtomicBool>,
) {
    LIST_POS.with(|p| p.set(None));
    handle_settings_action_inner(ui, action, settings_active);
    if !PAGING.with(|p| p.get()) {
        show_list_position(ui, action);
    }
}

fn handle_settings_action_inner(
    ui: &HomeWindow,
    action: &str,
    settings_active: &Arc<AtomicBool>,
) {
    /* The release easter egg covers System Information and owns the input. */
    if beacon::is_open(ui) {
        if matches!(action, "menu_back" | "menu_confirm") {
            play_ui_sound(action);
        }
        beacon::action(ui, action);
        return;
    }
    play_ui_sound(action);
    let view = ui.get_settings_view();
    if ui.get_datetime_picker_open(){datetime::action(ui,action);return;}
    if ui.get_notes_open() {
        gameui::notes_action(ui, action);
        return;
    }
    /* The Syncthing guide covers Settings and owns the input. */
    if syncui::guide_open() {
        syncui::guide_action(ui, action);
        return;
    }
    if ui.get_settings_dialog_open() {
        gameui::dialog_action(ui, action);
        return;
    }
    if ui.get_avatar_picker_open(){if action=="menu_back"{ui.set_avatar_picker_open(false);return;}let n=ui.get_avatar_choices().row_count() as i32;match action{"menu_up"|"menu_down"|"menu_left"|"menu_right"=>move_avatar_selection(ui,action),"menu_confirm" if n>0=>{if let Some(a)=ui.get_avatar_choices().row_data(ui.get_avatar_picker_index().max(0) as usize){let id=ui.get_profile_edit_user_id().to_string();let spec=a.spec.to_string();ui.set_avatar_picker_open(false);thread::spawn(move||{let _=users_command(&format!("SET_AVATAR	{}	{}",id,spec));});}},_=>{}}return;}

    if ui.get_theme_gallery_open() {
        themes::gallery_action(ui, action);
        return;
    }
    if ui.get_settings_choice_open() {
        let context = ui.get_settings_choice_context().to_string();
        let lighting_choice = context.starts_with("lighting-");
        if action == "menu_back" {
            ui.set_settings_choice_open(false);
            if lighting_choice {
                lighting::end_preview();
            }
            return;
        }

        let count = ui.get_settings_choice_options().row_count() as i32;
        match action {
            "menu_up" if count > 0 => {
                ui.set_settings_choice_index(
                    move_model_selection(ui.get_settings_choice_index(), count, -1)
                );
                update_settings_choice_scroll(ui);
            }
            "menu_down" if count > 0 => {
                ui.set_settings_choice_index(
                    move_model_selection(ui.get_settings_choice_index(), count, 1)
                );
                update_settings_choice_scroll(ui);
            }
            "menu_confirm" if count > 0 => apply_settings_choice(ui),
            _ => {}
        }
        if lighting_choice && matches!(action, "menu_up" | "menu_down") {
            if let Some(e) = ui.get_settings_choice_options().row_data(ui.get_settings_choice_index().max(0) as usize) {
                lighting::preview_choice(ui, &context, e.value.as_str());
            }
        }
        return;
    }
    if (52..=66).contains(&view) || view == filesui::RECOVERY_VIEW || view == tsui::VIEW || view == ztui::VIEW
        || view == storageui::DATA_VIEW || view == gameui::SYSTEMS_VIEW || view == gameui::SYSTEM_VIEW {
        gameui::handle_page(ui, view, action);
        return;
    }

    if action == "menu_back" {
        match view {
            0 => {
                settings_active.store(false, Ordering::SeqCst);
                if ui.get_safe_mode() {
                    show_safe_screen(ui);
                    return;
                }
                ui.set_settings_open(false);
                write_ui_context("home");
            }
            1 => navigate_settings_view(ui, 0),
            2 | 3 => navigate_settings_view(ui, 1),
            4 => navigate_settings_view(ui, ui.get_wifi_detail_return_view()),
            6 => {
                /* A collection name asked from Home goes back to Home. */
                let purpose = ui.get_keyboard_purpose();
                if !((findui::KEYBOARD_NEW_COLLECTION..=findui::KEYBOARD_RENAME_COLLECTION).contains(&purpose)
                    && findui::keyboard_cancelled(ui))
                {
                    navigate_settings_view(ui, ui.get_keyboard_return_view());
                    if ui.get_keyboard_return_view() == findui::COLLECTIONS_VIEW {
                        findui::render(ui);
                    }
                }
            }
            7 | 8 => navigate_settings_view(ui, 1),
            9 => navigate_settings_view(ui, ui.get_bluetooth_detail_return_view()),
            10 => navigate_settings_view(ui, 0),
            11 | 12 | 17 => navigate_settings_view(ui, 10),
            18 => {
                audio_stop_test_tone(ui);
                navigate_settings_view(ui, 0);
            }
            19 | 23 | gameui::GAMING_VIEW | gameui::LIBRARY_VIEW => navigate_settings_view(ui, 0),
            24 | 25 => navigate_settings_view(ui, 23),
            26 => navigate_settings_view(ui, 25),
            27 => navigate_settings_view(ui, 19),
            POWER_VIEW => navigate_settings_view(ui, 0),
            21 => navigate_settings_view(ui, 19),
            13 => navigate_settings_view(ui, 12),
            15 => navigate_settings_view(ui, 13),
            14 => navigate_settings_view(ui, ui.get_controller_tester_return_view()),
            _ => navigate_settings_view(ui, 0),
        }
        return;
    }

    match view {
        0 => match action {
            "menu_up" | "menu_down" => {
                let current = ui.get_settings_selected_index();
                let next = move_model_selection(current, 8, if action == "menu_up" { -1 } else { 1 });
                ui.set_settings_selected_index(next);
                preview_category(ui, next);
            }
            "menu_confirm" => {
                if ui.get_settings_selected_index() == 0 {
                    ui.set_general_index(0);
                    ui.set_general_scroll_offset(0);
                    navigate_settings_view(ui, 23);
                } else if ui.get_settings_selected_index() == 1 {
                    refresh_fitted(ui);
                    ui.set_connectivity_selected_index(connectivity_rows(9, ui.get_wifi_fitted(), ui.get_bluetooth_fitted())[0]);
                    ui.set_connectivity_scroll(0);
                    navigate_settings_view(ui, 1);
                    wifi_notice(ui, "");
                    refresh_wifi_networks(ui, true);
                    gameui::reset_services(ui);
                } else if ui.get_settings_selected_index() == 2 {
                    ui.set_controllers_menu_index(0);
                    ui.set_controllers_menu_scroll_offset(0);
                    navigate_settings_view(ui, 10);
                } else if ui.get_settings_selected_index() == 3 {
                    ui.set_gaming_index(0);
                    navigate_settings_view(ui, gameui::GAMING_VIEW);
                    gameui::refresh_gaming(ui);
                } else if ui.get_settings_selected_index() == 4 {
                    ui.set_gaming_index(0);
                    navigate_settings_view(ui, gameui::LIBRARY_VIEW);
                    gameui::refresh_gaming(ui);
                } else if ui.get_settings_selected_index() == 5 {
                    ui.set_display_audio_index(0);
                    ui.set_display_audio_scroll_offset(0);
                    navigate_settings_view(ui, 18);
                    refresh_display_state(ui);
                    refresh_audio(ui);
                    refresh_audio_policy(ui);
                } else if ui.get_settings_selected_index() == 6 {
                    ui.set_power_index(0);
                    ui.set_power_scroll_offset(0);
                    ui.set_fast_startup_armed(false);
                    navigate_settings_view(ui, POWER_VIEW);
                    refresh_system(ui);
                    refresh_controllers(ui);
                    refresh_bluetooth_devices(ui);
                } else if ui.get_settings_selected_index() == 7 {
                    ui.set_system_index(0);
                    ui.set_system_scroll_offset(0);
                    ui.set_fast_startup_armed(false);
                    navigate_settings_view(ui, 19);
                    refresh_system(ui);
                }
            }
            _ => {}
        },
        1 => match action {
            "menu_up" | "menu_down" => {
                let count = gameui::services_first(ui) + gameui::service_count();
                let current = ui.get_connectivity_selected_index();
                let rows = connectivity_rows(count, ui.get_wifi_fitted(), ui.get_bluetooth_fitted());
                let at = rows.iter().position(|&k| k >= current).unwrap_or(0) as i32;
                let next = move_model_selection(at, rows.len() as i32, if action == "menu_up" { -1 } else { 1 });
                ui.set_connectivity_selected_index(rows.get(next as usize).copied().unwrap_or(0));
                ui.set_connectivity_scroll(sectioned_scroll(ui, next, rows.len() as i32, ui.get_connectivity_scroll(),
                    (ui.get_conn_split1(), ui.get_conn_split2(), ui.get_conn_split3())));
                gameui::services_disarm(ui);
            }
            "menu_confirm" => match ui.get_connectivity_selected_index() {
                0 => wifi_set_enabled(ui, !ui.get_wifi_enabled()),
                1 if ui.get_wifi_enabled() => {
                    navigate_settings_view(ui, 2);
                }
                2 => {
                    ui.set_wifi_saved_index(0);
                    ui.set_wifi_saved_scroll_offset(0);
                    navigate_settings_view(ui, 3);
                    refresh_wifi_networks(ui, true);
                }
                3 => bluetooth_set_enabled(ui, !ui.get_bluetooth_enabled()),
                4 if ui.get_bluetooth_enabled() => {
                    navigate_settings_view(ui, 7);
                }
                5 if ui.get_bluetooth_enabled() => {
                    ui.set_bluetooth_known_index(0);
                    ui.set_bluetooth_known_scroll_offset(0);
                    refresh_bluetooth_devices(ui);
                    navigate_settings_view(ui, 8);
                }
                6 if ui.get_cast_available() => castui::toggle_audio(ui),
                7 if ui.get_cast_available() => castui::step_latency(ui, 1),
                8 if ui.get_cast_available() => castui::encoder_action(ui),
                n if n >= gameui::services_first(ui) => gameui::services_confirm(ui, n),
                _ => {}
            },
            "menu_left" | "menu_right" if ui.get_cast_available() => match ui.get_connectivity_selected_index() {
                6 => castui::toggle_audio(ui),
                7 => castui::step_latency(ui, if action == "menu_left" { -1 } else { 1 }),
                _ => {}
            },
            _ => {}
        },
        2 => {
            let network_count = ui.get_wifi_networks().row_count() as i32;
            let total = 1 + network_count;
            match action {
                "menu_up" if total > 0 => {
                    ui.set_wifi_network_index(move_model_selection(ui.get_wifi_network_index(), total, -1));
                    update_scroll_offset(ui, false);
                }
                "menu_down" if total > 0 => {
                    ui.set_wifi_network_index(move_model_selection(ui.get_wifi_network_index(), total, 1));
                    update_scroll_offset(ui, false);
                }
                "menu_confirm" => {
                    let index = ui.get_wifi_network_index();
                    if index == 0 {
                        ui.set_wifi_pending_hidden(true);
                        open_system_keyboard(ui, &tr(ui, 739, "Network name (SSID)"), 1, 2, "text", "");
                    } else if let Some(network) = ui.get_wifi_networks().row_data((index - 1) as usize) {
                        open_network_detail(ui, network, 2);
                    }
                }
                _ => {}
            }
        }
        3 => {
            let count = ui.get_wifi_saved_networks().row_count() as i32;
            match action {
                "menu_up" if count > 0 => {
                    ui.set_wifi_saved_index(move_model_selection(ui.get_wifi_saved_index(), count, -1));
                    update_scroll_offset(ui, true);
                }
                "menu_down" if count > 0 => {
                    ui.set_wifi_saved_index(move_model_selection(ui.get_wifi_saved_index(), count, 1));
                    update_scroll_offset(ui, true);
                }
                "menu_confirm" if count > 0 => {
                    if let Some(network) = ui.get_wifi_saved_networks().row_data(ui.get_wifi_saved_index() as usize) {
                        open_network_detail(ui, network, 3);
                    }
                }
                _ => {}
            }
        }
        4 => match action {
            "menu_up" => {
                ui.set_wifi_detail_index(move_model_selection(ui.get_wifi_detail_index(), 10, -1));
                update_wifi_detail_scroll(ui);
            }
            "menu_down" => {
                ui.set_wifi_detail_index(move_model_selection(ui.get_wifi_detail_index(), 10, 1));
                update_wifi_detail_scroll(ui);
            }
            "menu_left" | "menu_right" if ui.get_wifi_detail_index() == 3 => {
                let manual = ui.get_wifi_ip_mode().as_str() != "manual";
                if manual {
                    ui.set_wifi_ip_mode("manual".into());
                    if ui.get_wifi_ip_address().is_empty() {
                        ui.set_wifi_ip_address(ui.get_wifi_runtime_address());
                        ui.set_wifi_ip_prefix(ui.get_wifi_runtime_prefix());
                        ui.set_wifi_ip_netmask(ui.get_wifi_runtime_netmask());
                        ui.set_wifi_ip_gateway(ui.get_wifi_runtime_gateway());
                        ui.set_wifi_ip_dns(ui.get_wifi_runtime_dns());
                    }
                } else {
                    ui.set_wifi_ip_mode("automatic".into());
                }
            }
            "menu_confirm" => match ui.get_wifi_detail_index() {
                0 if ui.get_wifi_selected_current() => wifi_disconnect(ui),
                0 if matches!(ui.get_wifi_selected_security().as_str(), "Enterprise" | "WEP") => {
                    wifi_notice(ui, tr(ui, 271, "This network security mode is not supported"));
                }
                0 if ui.get_wifi_selected_saved() => {
                    wifi_connect(ui, ui.get_wifi_selected_ssid().to_string(), String::new(), false);
                }
                0 if ui.get_wifi_selected_security().as_str() == "Open" => {
                    wifi_connect(ui, ui.get_wifi_selected_ssid().to_string(), String::new(), false);
                }
                0 => {
                    let ssid = ui.get_wifi_selected_ssid().to_string();
                    open_system_keyboard(ui, &format!("{} • {ssid}", tr(ui, 172, "Password")), 0, 4, "password", "");
                }
                1 if ui.get_wifi_wps_active() => wifi_cancel_wps(),
                1 if !ui.get_wifi_selected_current()
                    && !matches!(ui.get_wifi_selected_security().as_str(), "Open" | "Enterprise" | "WEP") =>
                {
                    wifi_start_wps(ui, ui.get_wifi_selected_ssid().to_string());
                }
                2 if ui.get_wifi_selected_security().as_str() != "Open" => {
                    let ssid = ui.get_wifi_selected_ssid().to_string();
                    open_system_keyboard(ui, &format!("{} • {ssid}", tr(ui, 172, "Password")), 0, 4, "password", "");
                }
                3 => {
                    let manual = ui.get_wifi_ip_mode().as_str() != "manual";
                    if manual {
                        ui.set_wifi_ip_mode("manual".into());
                        if ui.get_wifi_ip_address().is_empty() {
                            ui.set_wifi_ip_address(ui.get_wifi_runtime_address());
                            ui.set_wifi_ip_prefix(ui.get_wifi_runtime_prefix());
                            ui.set_wifi_ip_netmask(ui.get_wifi_runtime_netmask());
                            ui.set_wifi_ip_gateway(ui.get_wifi_runtime_gateway());
                            ui.set_wifi_ip_dns(ui.get_wifi_runtime_dns());
                        }
                    } else {
                        ui.set_wifi_ip_mode("automatic".into());
                    }
                }
                4 if ui.get_wifi_ip_mode().as_str() == "manual" => {
                    open_system_keyboard(ui, &tr(ui, 177, "Address"), 2, 4, "ipv4", &ui.get_wifi_ip_address());
                }
                5 if ui.get_wifi_ip_mode().as_str() == "manual" => {
                    open_system_keyboard(ui, &tr(ui, 178, "Subnet Mask"), 6, 4, "ipv4", &ui.get_wifi_ip_netmask());
                }
                6 if ui.get_wifi_ip_mode().as_str() == "manual" => {
                    open_system_keyboard(ui, &tr(ui, 179, "Gateway"), 4, 4, "ipv4", &ui.get_wifi_ip_gateway());
                }
                7 if ui.get_wifi_ip_mode().as_str() == "manual" => {
                    open_system_keyboard(ui, &tr(ui, 180, "DNS"), 5, 4, "dns", &ui.get_wifi_ip_dns());
                }
                8 => save_wifi_ip_configuration(ui),
                9 if ui.get_wifi_selected_saved() => {
                    wifi_forget(ui, ui.get_wifi_selected_ssid().to_string());
                }
                _ => {}
            },
            _ => {}
        },
        7 => {
            let count = ui.get_bluetooth_devices().row_count() as i32;
            match action {
                "menu_up" if count > 0 => {
                    ui.set_bluetooth_device_index(
                        move_model_selection(ui.get_bluetooth_device_index(), count, -1)
                    );
                    update_bluetooth_scroll(ui, false);
                }
                "menu_down" if count > 0 => {
                    ui.set_bluetooth_device_index(
                        move_model_selection(ui.get_bluetooth_device_index(), count, 1)
                    );
                    update_bluetooth_scroll(ui, false);
                }
                "menu_confirm" if count > 0 => {
                    if let Some(device) =
                        ui.get_bluetooth_devices().row_data(ui.get_bluetooth_device_index() as usize)
                    {
                        open_bluetooth_detail(ui, device, 7);
                    }
                }
                _ => {}
            }
        }
        8 => {
            let count = ui.get_bluetooth_known_devices().row_count() as i32;
            match action {
                "menu_up" if count > 0 => {
                    ui.set_bluetooth_known_index(
                        move_model_selection(ui.get_bluetooth_known_index(), count, -1)
                    );
                    update_bluetooth_scroll(ui, true);
                }
                "menu_down" if count > 0 => {
                    ui.set_bluetooth_known_index(
                        move_model_selection(ui.get_bluetooth_known_index(), count, 1)
                    );
                    update_bluetooth_scroll(ui, true);
                }
                "menu_confirm" if count > 0 => {
                    if let Some(device) =
                        ui.get_bluetooth_known_devices().row_data(ui.get_bluetooth_known_index() as usize)
                    {
                        open_bluetooth_detail(ui, device, 8);
                    }
                }
                _ => {}
            }
        }
        9 => {
            let total = 2;
            match action {
                "menu_up" => ui.set_bluetooth_detail_index(
                    move_model_selection(ui.get_bluetooth_detail_index(), total, -1)
                ),
                "menu_down" => ui.set_bluetooth_detail_index(
                    move_model_selection(ui.get_bluetooth_detail_index(), total, 1)
                ),
                "menu_confirm" => {
                    let address = ui.get_bluetooth_selected_address().to_string();
                    if ui.get_bluetooth_detail_index() == 0 {
                        if !ui.get_bluetooth_selected_paired() {
                            bluetooth_device_operation(ui, "PairAndConnect", address);
                        } else if ui.get_bluetooth_selected_connected() {
                            bluetooth_device_operation(ui, "Disconnect", address);
                        } else {
                            bluetooth_device_operation(ui, "Connect", address);
                        }
                    } else if !ui.get_bluetooth_selected_paired() {
                        open_system_keyboard(
                            ui,
                            &format!("{} • {}", tr(ui, 474, "PIN"), ui.get_bluetooth_selected_name()),
                            7,
                            9,
                            "password",
                            "",
                        );
                    } else {
                        bluetooth_device_operation(ui, "Forget", address);
                    }
                }
                _ => {}
            }
        }
        /* No RGB Lighting row without RGB hardware. */
        10 => match action {
            "menu_up" => {
                ui.set_controllers_menu_index(
                    move_model_selection(ui.get_controllers_menu_index(), controllers_menu_rows(ui), -1)
                );
                update_controllers_menu_scroll(ui);
            }
            "menu_down" => {
                ui.set_controllers_menu_index(
                    move_model_selection(ui.get_controllers_menu_index(), controllers_menu_rows(ui), 1)
                );
                update_controllers_menu_scroll(ui);
            }
            "menu_confirm" => match ui.get_controllers_menu_index() {
                0 => {
                    ui.set_player_assignment_index(0);
                    ui.set_player_assignment_scroll_offset(0);
                    navigate_settings_view(ui, 11);
                }
                1 => {
                    ui.set_controller_list_index(0);
                    ui.set_controller_list_scroll_offset(0);
                    navigate_settings_view(ui, 12);
                }
                2 => toggle_action_button_swap(ui),
                3 => gameui::open_hotkeys(ui),
                4 => open_rumble_mode_dropdown(ui),
                5 if ui.get_rumble_supported() && ui.get_rumble_mode() != "off" => rumble_test(),
                6 if ui.get_lighting_supported() => {
                    lighting::reset_page(ui);
                    navigate_settings_view(ui, 17);
                }
                _ => {}
            },
            _ => {}
        },
        11 => {
            let count = ui.get_player_assignments().row_count() as i32;
            match action {
                "menu_up" if count > 0 => {
                    ui.set_player_assignment_index(
                        move_model_selection(ui.get_player_assignment_index(), count, -1),
                    );
                    update_player_assignment_scroll(ui);
                }
                "menu_down" if count > 0 => {
                    ui.set_player_assignment_index(
                        move_model_selection(ui.get_player_assignment_index(), count, 1),
                    );
                    update_player_assignment_scroll(ui);
                }
                "menu_confirm" if count > 0 => open_player_assignment_dropdown(ui),
                _ => {}
            }
        }
        12 => {
            let count = ui.get_controllers().row_count() as i32;
            match action {
                "menu_up" if count > 0 => {
                    ui.set_controller_list_index(
                        move_model_selection(ui.get_controller_list_index(), count, -1)
                    );
                    update_controller_list_scroll(ui);
                }
                "menu_down" if count > 0 => {
                    ui.set_controller_list_index(
                        move_model_selection(ui.get_controller_list_index(), count, 1)
                    );
                    update_controller_list_scroll(ui);
                }
                "menu_confirm" if count > 0 => {
                    if let Some(controller) =
                        ui.get_controllers().row_data(ui.get_controller_list_index() as usize)
                    {
                        open_controller_detail(ui, controller);
                    }
                }
                _ => {}
            }
        }
        13 => match action {
            "menu_up" => ui.set_controller_detail_index(
                move_model_selection(ui.get_controller_detail_index(), 2, -1)
            ),
            "menu_down" => ui.set_controller_detail_index(
                move_model_selection(ui.get_controller_detail_index(), 2, 1)
            ),
            "menu_confirm" => {
                if ui.get_controller_detail_index() == 0 {
                    ui.set_controller_mapping_index(0);
                    ui.set_controller_mapping_scroll_offset(0);
                    navigate_settings_view(ui, 15);
                } else {
                    ui.set_controller_tester_return_view(13);
                    navigate_settings_view(ui, 14);
                }
            }
            _ => {}
        },
        14 => {}
        15 => {
            let count = ui.get_controller_mapping().row_count() as i32;
            if ui.get_controller_remap_waiting() || count == 0 {
                return;
            }
            let Some(entry) = selected_mapping_entry(ui) else {
                return;
            };
            let stick = if entry.control.as_str() == "left_deadzone" { "left" } else { "right" };
            match action {
                "menu_up" | "menu_down" => {
                    let step = if action == "menu_up" { -1 } else { 1 };
                    ui.set_controller_mapping_reset_armed(false);
                    ui.set_controller_mapping_index(
                        move_model_selection(ui.get_controller_mapping_index(), count, step)
                    );
                    update_controller_mapping_scroll(ui);
                }
                "menu_left" if entry.kind == 2 => set_controller_deadzone(ui, stick, -5),
                "menu_right" | "menu_confirm" if entry.kind == 2 => {
                    set_controller_deadzone(ui, stick, 5)
                }
                "menu_confirm" if entry.kind == 3 => {
                    if ui.get_controller_mapping_reset_armed() {
                        reset_controller_mapping(ui);
                    } else {
                        ui.set_controller_mapping_reset_armed(true);
                    }
                }
                "menu_confirm" => begin_controller_remap(ui),
                _ => {}
            }
        }
        /* Vibration: 0 Vibration Intensity (every controller), 1 Test
         * Rumble (the built-in motor, when there is one). */
        17 => lighting::handle_page(ui, action),
        23 => match action {"menu_up"=>{ui.set_general_index(move_model_selection(ui.get_general_index(),12,-1));update_general_scroll(ui);},"menu_down"=>{ui.set_general_index(move_model_selection(ui.get_general_index(),12,1));update_general_scroll(ui);},_ if (6..=9).contains(&ui.get_general_index())=>date_time_row_action(ui,ui.get_general_index()-6,action),"menu_confirm"=>match ui.get_general_index(){0=>open_active_user(ui),1=>open_language_dropdown(ui),2=>themes::open_gallery(ui),3=>{ui.set_user_list_index(0);ui.set_user_list_scroll(0);navigate_settings_view(ui,25);},4 if ui.get_user_count()>1=>open_startup(ui),5 if ui.get_user_count()>1&&ui.get_user_login_mode().as_str()=="default"=>open_default_user(ui),10 if ui.get_automatic_time()=>{ui.set_regional_notice(tr(ui,323,"Syncing…").into());let w=ui.as_weak();thread::spawn(move||{let ok=regional_sync_command().map(|r|r.starts_with("OK")).unwrap_or(false);let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){ui.set_regional_notice(if ok{tr(&ui,299,"Time synchronized").into()}else{tr(&ui,300,"Time synchronization failed").into()});});});},11=>open_keyboard_choice(ui),_=>{}},_=>{}},
        24 => match action {"menu_up"|"menu_down"=>{ui.set_profile_index(move_model_selection(ui.get_profile_index(),2,if action=="menu_up"{-1}else{1}));ui.set_profile_scroll(guarded_scroll_offset(ui.get_profile_index(),2,ui.get_settings_list_visible_rows(),ui.get_profile_scroll()));},"menu_confirm" if ui.get_profile_index()==0=>open_system_keyboard(ui,&tr(ui,285,"Username"),8,24,"text",ui.get_profile_edit_name().as_str()),"menu_confirm" if ui.get_profile_index()==1=>open_avatar_picker(ui),_=>{}},
        25 => {let n=ui.get_user_count()+1;match action{"menu_up"=>{ui.set_user_list_index(move_model_selection(ui.get_user_list_index(),n,-1));update_user_scroll(ui);},"menu_down"=>{ui.set_user_list_index(move_model_selection(ui.get_user_list_index(),n,1));update_user_scroll(ui);},"menu_confirm" if ui.get_user_list_index()==ui.get_user_count()=>open_system_keyboard(ui,&tr(ui,296,"Enter username"),9,25,"text",""),"menu_confirm"=>open_selected_user(ui),_=>{}}},
        26 => match action {"menu_up"=>{ui.set_profile_index(move_model_selection(ui.get_profile_index(),3,-1));ui.set_user_delete_confirm(false);},"menu_down"=>{ui.set_profile_index(move_model_selection(ui.get_profile_index(),3,1));ui.set_user_delete_confirm(false);},"menu_confirm" if ui.get_profile_index()==0=>open_system_keyboard(ui,&tr(ui,285,"Username"),8,26,"text",ui.get_profile_edit_name().as_str()),"menu_confirm" if ui.get_profile_index()==1=>open_avatar_picker(ui),"menu_confirm" if ui.get_profile_index()==2&&ui.get_profile_edit_user_id()!=ui.get_active_user_id()&&ui.get_user_count()>1=>{if ui.get_user_delete_confirm(){let id=ui.get_profile_edit_user_id().to_string();ui.set_user_delete_confirm(false);navigate_settings_view(ui,users_page_view(ui));thread::spawn(move||{let _=users_command(&format!("DELETE	{}	CONFIRM",id));});}else{ui.set_user_delete_confirm(true);}},_=>{}},
        gameui::GAMING_VIEW | gameui::LIBRARY_VIEW => gameui::handle_gaming(ui, action),
        19 => {
            match action {
                "menu_up" | "menu_down" => {
                    let step = if action == "menu_up" { -1 } else { 1 };
                    ui.set_system_index(move_model_selection(ui.get_system_index(), ui.get_system_rows(), step));
                    ui.set_fast_startup_armed(false);
                    update_system_scroll(ui);
                }
                "menu_confirm" => match ui.get_system_index() {
                    0 => {
                        storageui::open(ui);
                        refresh_system(ui);
                    },
                    1 => filesui::open_backup(ui),
                    2 => gameui::open_update(ui),
                    3 => {
                        ui.set_system_info_index(0);
                        ui.set_system_info_scroll_offset(0);
                        navigate_settings_view(ui, 21);
                    },
                    4 => navigate_settings_view(ui, 27),
                    5 => filesui::open_recovery(ui),
                    /* Fast Startup on/off: the cached DRAM training
                     * (platform.md). Experimental (user decision
                     * 2026-10-25): off at once, on only at a second press
                     * after the warning. */
                    SYSTEM_FAST_STARTUP_ROW if ui.get_faststart_fitted() => {
                        if ui.get_system_fast_startup() {
                            system_set(ui, "SET FAST_STARTUP 0".into());
                        } else if ui.get_fast_startup_armed() {
                            ui.set_fast_startup_armed(false);
                            system_set(ui, "SET FAST_STARTUP 1".into());
                        } else {
                            ui.set_fast_startup_armed(true);
                        }
                    }
                    row if row == ui.get_system_tv_row() => open_tv_signal_choice(ui),
                    row if row == ui.get_system_hdmi_row() && ui.get_system_hdmi_5v_supported() => {
                        let next = if ui.get_system_hdmi_5v() { 0 } else { 1 };
                        system_set(ui, format!("SET HDMI_5V {next}"));
                    }
                    row if row == ui.get_system_lid_row() && ui.get_system_lid_present() => {
                        let next = if ui.get_system_lid_wake() { 0 } else { 1 };
                        system_set(ui, format!("SET LID_WAKE {next}"));
                    }
                    _ => {}
                },
                _ => {}
            }
        }
        POWER_VIEW => match action {
            "menu_up" | "menu_down" => {
                let count = power_row_count(ui);
                ui.set_power_index(move_model_selection(ui.get_power_index(), count, if action == "menu_up" { -1 } else { 1 }));
                update_power_scroll(ui);
            }
            "menu_confirm" => match power_row_id(ui.get_power_index(), ui.get_hypersleep_fitted()) {
                /* Battery Saver on/off (the Quick Menu's switch). */
                0 => {
                    let next = if ui.get_system_profile() == "battery-saver" { "auto" } else { "battery-saver" };
                    system_set(ui, format!("SET PROFILE {next}"));
                }
                1 => open_auto_battery_dropdown(ui),
                2 => open_sleep_timeout_dropdown(ui),
                /* Hypersleep on/off (nuubos-systemd, platform.md). */
                POWER_HYPERSLEEP_ROW => {
                    let next = if ui.get_system_hypersleep() { 0 } else { 1 };
                    system_set(ui, format!("SET HYPERSLEEP {next}"));
                }
                /* Power Button (EPIC-045): Sleep, Power Off or the power menu; the Quick Menu reads it
                 * at each power key press. */
                POWER_KEY_SLEEP_ROW => {
                    let options = [("1", tr(ui, 189, "Sleep")), ("2", tr(ui, 58, "Power Off")), ("0", tr(ui, 1613, "Power Menu"))]
                        .into_iter()
                        .map(|(value, label)| (value.to_owned(), label))
                        .collect();
                    open_settings_choice(ui, "system-power-key", &tr(ui, 1388, "Power Button"), options,
                        ui.get_system_power_key_sleep().to_string().as_str());
                }
                POWER_ON_HOLD_ROW => open_power_on_hold_dropdown(ui),
                n if n == power_row_id(ui.get_power_battery_start() + 2, ui.get_hypersleep_fitted()) && ui.get_system_charge_limit_supported() => open_charge_limit_dropdown(ui),
                /* Battery and device rows are read-only. */
                _ => {}
            },
            _ => {}
        },
        21 => match action {
            "menu_up" => {
                ui.set_system_info_index(
                    move_model_selection(ui.get_system_info_index(), 10, -1)
                );
                update_system_info_scroll(ui);
            }
            "menu_down" => {
                ui.set_system_info_index(
                    move_model_selection(ui.get_system_info_index(), 10, 1)
                );
                update_system_info_scroll(ui);
            }
            /* System Information is read-only by design; five presses on
             * the nuubOS row open the release easter egg (beacon.rs). */
            "menu_confirm" => {
                if ui.get_system_info_index() == 0 {
                    beacon::tap(ui);
                }
            }
            _ => {}
        },
        27 => match action {
            "menu_up" => ui.set_diag_index(move_model_selection(ui.get_diag_index(), 3, -1)),
            "menu_down" => ui.set_diag_index(move_model_selection(ui.get_diag_index(), 3, 1)),
            "menu_confirm" if ui.get_diag_index() == 0 && !ui.get_diag_busy() => create_support_bundle(ui),
            /* Diagnostic Mode (docs/dev/system.md): off by default; on logs
             * the next 10 starts, confirm again turns it off. */
            "menu_confirm" | "menu_left" | "menu_right" if ui.get_diag_index() == 1 => {
                let boots = if ui.get_diag_mode_on() { 0 } else { 10 };
                system_set(ui, format!("SET DIAGNOSTICS {boots}"));
            }
            _ => {}
        },
        18 => {
            let count = display_audio_count(ui);
            let row = display_audio_row(ui);
            let step = match action { "menu_left" => -1, "menu_right" => 1, _ => 0 };
            match action {
                "menu_up" | "menu_down" => {
                    ui.set_display_audio_index(
                        move_model_selection(ui.get_display_audio_index(), count, if action == "menu_up" { -1 } else { 1 })
                    );
                    update_display_audio_scroll(ui, count);
                }
                "menu_left" | "menu_right" => match row {
                    DaRow::Brightness => adjust_display_brightness(ui, step),
                    DaRow::ColorTemperature => adjust_display_color_temperature(ui, 250 * step),
                    DaRow::NightLight => cycle_night_light_mode(ui, step),
                    DaRow::NightLightStrength => adjust_night_light_strength(ui, step),
                    DaRow::NightLightStart => adjust_night_light_time(ui, false, step),
                    DaRow::NightLightEnd => adjust_night_light_time(ui, true, step),
                    DaRow::TextSize => set_text_size(ui, (ui.get_text_size() + step).clamp(0, 2)),
                    DaRow::Volume => audio_adjust_volume(ui, step),
                    DaRow::Applications => adjust_applications_volume(ui, step),
                    DaRow::HomeMusicOn => set_home_music_enabled(ui, !ui.get_home_music_enabled()),
                    DaRow::HomeMusic if ui.get_home_music_enabled() => adjust_home_music_volume(ui, step),
                    DaRow::SystemSounds => adjust_system_sounds_volume(ui, step),
                    DaRow::NavigationSounds => set_navigation_sounds_enabled(ui, !ui.get_navigation_sounds_enabled()),
                    DaRow::NotifySounds => set_notify_sounds_enabled(ui, !ui.get_notify_sounds_enabled()),
                    _ => {}
                },
                "menu_confirm" => match row {
                    DaRow::NightLight => open_night_light_choice(ui),
                    DaRow::TextSize => open_text_size_choice(ui),
                    DaRow::Output => open_audio_output_dropdown(ui),
                    DaRow::Volume => audio_toggle_mute(ui),
                    DaRow::VolumeStep => open_volume_step_choice(ui),
                    DaRow::Applications => toggle_stream_mute(ui, false),
                    DaRow::HomeMusicOn => set_home_music_enabled(ui, !ui.get_home_music_enabled()),
                    DaRow::HomeMusic if ui.get_home_music_enabled() => toggle_stream_mute(ui, true),
                    DaRow::TestSound => audio_toggle_test_tone(ui),
                    DaRow::NavigationSounds => set_navigation_sounds_enabled(ui, !ui.get_navigation_sounds_enabled()),
                    DaRow::NotifySounds => set_notify_sounds_enabled(ui, !ui.get_notify_sounds_enabled()),
                    _ => {}
                },
                _ => {}
            }
        },
        6 => {
            keyboard_press(ui, action);
        }
        _ => {}
    }
}

/* One logical action (inputd, or the physical keyboard) routed to the
 * screen that owns input: user picker, setup, Files/Details/
 * Moonlight/Steam Link shells, Settings or Home. */
fn route_input_action(
    action: &str,
    weak: &slint::Weak<HomeWindow>,
    settings_active: &Arc<AtomicBool>,
    user_picker_active: &Arc<AtomicBool>,
) {
    /* Somebody is using Home: the last game does not open by itself (the
     * user picker's own buttons do not count). */
    if action != "power" && !user_picker_active.load(Ordering::SeqCst) {
        library::START_TOUCHED.store(true, Ordering::SeqCst);
    }
    /* Double L1/R1: previous/next track while music plays (screen off too). */
    if mediaui::music_skip_input(action) {
        return;
    }
    /* Music with a clamshell's lid closed (nuubos-systemd): the screen is
     * off until the lid opens; every other key is ignored (a bag). */
    if std::path::Path::new("/run/nuubos/lid-screen-off").exists() {
        return;
    }
    /* Media Screen Off: only Start (or Power, Quick Menu) wakes it. */
    if mediaui::screen_off_input(weak, action) {
        return;
    }
    /* The system keyboard's own buttons, whichever page opened it (setup,
     * Settings, Find, Game Details, Files...): one place, no page's list of
     * actions can lose one (X never got there from Game Details). */
    if own_button(action) && KEYBOARD_OPEN.load(Ordering::SeqCst) {
        let action = action.to_owned();
        let weak = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                /* Find's search keyboard shows with Settings closed. */
                if !(ui.get_settings_open() || ui.get_find_open()) || ui.get_settings_view() != 6 {
                    /* Closed without a view change: the buttons are the page's again. */
                    KEYBOARD_OPEN.store(false, Ordering::SeqCst);
                    return;
                }
                play_ui_sound(if action == "settings" { "menu_confirm" } else { "menu_left" });
                keyboard_press(&ui, &action);
            }
        });
        return;
    }
    /* A video plays (EPIC-028): the player window covers nuubUI and the
     * controller drives it. Music plays behind nuubUI and takes no input. */
    if mediaui::PLAYING_VIDEO.load(Ordering::SeqCst) {
        mediaui::handle_player(action);
        return;
    }
    /* The Power OSD belongs to the Quick Menu (it opens over every
     * context, games included); Home ignores the power key. */
    if action == "power" {
        return;
    }
    /* The restore screen owns the input: buttons only after a failure. */
    if storageui::op_screen_active() {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" | "menu_confirm"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    if ui.get_op_failed() {
                        play_ui_sound(&action);
                    }
                    storageui::handle_op_action(&ui, &action);
                }
            });
        }
        return;
    }
    if SAFE_SCREEN.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" | "menu_confirm"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    handle_safe_action(&ui, &action, &settings_active);
                }
            });
        }
        /* Start (Settings) and Home are not reachable from here. */
        return;
    }
    if user_picker_active.load(Ordering::SeqCst) && matches!(action,"menu_left"|"menu_right"|"menu_up"|"menu_down"|"menu_confirm"|"menu_back"){let a=action.to_owned();let w=weak.clone();let p=user_picker_active.clone();let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){handle_user_picker(&ui,&a,&p);});return;}
    /* Nothing else on the user picker: no Settings (Start), no Home
     * shortcuts; the Quick Menu is held off by the input capture
     * (sync_picker_capture). */
    if user_picker_active.load(Ordering::SeqCst) {
        return;
    }
    /* A game waits for the sync after a wake on its loading screen:
     * Confirm plays now, Back cancels it, nothing else reaches Home under
     * it. */
    if library::SYNC_WAIT.load(Ordering::SeqCst) {
        if action == "menu_confirm" || action == "menu_back" {
            let confirm = action == "menu_confirm";
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    if confirm {
                        play_ui_sound("menu_confirm");
                        library::skip_sync_wait(&ui);
                    } else {
                        play_ui_sound("menu_back");
                        library::cancel_sync_wait(&ui);
                    }
                }
            });
        }
        return;
    }
    /* Over a game Home is hidden underneath. */
    if library::GAME_RUNNING.load(Ordering::SeqCst)
        || moonlight::STREAM_RUNNING.load(Ordering::SeqCst)
        || webui::RUNNING.load(Ordering::SeqCst)
        || terminalui::RUNNING.load(Ordering::SeqCst)
    {
        return;
    }

    if OOB_ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_west" | "select"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    if action == "select" && ui.get_oob_step() != 1 {
                        return;
                    }
                    handle_oob_action(&ui, &action, &settings_active);
                }
            });
        }
        /* Start (Settings) is not available during setup. */
        return;
    }

    if findui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_north" | "face_west" |
            "page_prev" | "page_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| findui::handle_action(&ui, a, &settings_active));
                }
            });
        }
        return;
    }

    if webui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_north" | "face_west" |
            "page_prev" | "page_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| webui::handle_action(&ui, a, &settings_active));
                }
            });
        }
        return;
    }

    if mediaui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_north" | "face_west" | "tab_prev" | "tab_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| mediaui::handle_action(&ui, a, &settings_active));
                }
            });
        }
        return;
    }

    if filesui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_north" | "face_west" | "select" |
            "page_prev" | "page_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| filesui::handle_action(&ui, a, &settings_active));
                }
            });
        }
        return;
    }

    if gameui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_west" |
            "page_prev" | "page_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| gameui::handle_details_action(&ui, a, &settings_active));
                }
            });
        }
        /* Game Details is left with Back. */
        return;
    }

    if moonlight::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_west" |
            "page_prev" | "page_next"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let settings_active = settings_active.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| moonlight::handle_action(&ui, a, &settings_active));
                    apppage::refresh(&ui);
                }
            });
        }
        /* Moonlight is left with Back, not with Start. */
        return;
    }

    if getappui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(action, "menu_up" | "menu_down" | "menu_left" | "menu_right" | "menu_confirm" | "menu_back") {
            let action = action.to_owned();
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| getappui::handle_action(&ui, a));
                }
            });
        }
        return;
    }

    if portmasterui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(action, "menu_up" | "menu_down" | "menu_left" | "menu_right" | "menu_confirm" | "menu_back") {
            let action = action.to_owned();
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| portmasterui::handle_action(&ui, a));
                }
            });
        }
        return;
    }

    if netplayui::ACTIVE.load(Ordering::SeqCst) {
        if matches!(action, "menu_up" | "menu_down" | "menu_left" | "menu_right" | "menu_confirm" | "menu_back"
            | "page_prev" | "page_next") {
            let action = action.to_owned();
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| netplayui::handle_action(&ui, a));
                    netplayui::refresh(&ui);
                }
            });
        }
        return;
    }

    if steamlink::ACTIVE.load(Ordering::SeqCst) {
        if matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_west"
        ) {
            let action = action.to_owned();
            let weak = weak.clone();
            let _ = slint::invoke_from_event_loop(move || {
                if let Some(ui) = weak.upgrade() {
                    routed(&ui, &action, |a| steamlink::handle_action(&ui, a));
                    apppage::refresh(&ui);
                }
            });
        }
        return;
    }

    if action == "settings" {
        if settings_active.swap(true, Ordering::SeqCst) {
            return;
        }
        play_ui_sound("settings");
        set_ui_capture(true);
        let weak = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                ui.set_settings_selected_index(0);
                navigate_settings_view(&ui, 0);
                ui.set_settings_open(true);
                write_ui_context("settings");
                wifi_notice(&ui, "");
            }
        });
        return;
    }

    if settings_active.load(Ordering::SeqCst) && matches!(action, "page_prev" | "page_next") {
        let action = action.to_owned();
        let weak = weak.clone();
        let settings_active = settings_active.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                /* Not over a keyboard, picker or dialog: those own the input. */
                if ui.get_settings_view() != 6 && !ui.get_avatar_picker_open() && !ui.get_settings_dialog_open()
                    && !ui.get_datetime_picker_open() && !ui.get_notes_open() {
                    page_settings_list(&ui, &action, &settings_active);
                }
            }
        });
        return;
    }

    if settings_active.load(Ordering::SeqCst) && matches!(
        action,
        "menu_up" | "menu_down" | "menu_left" | "menu_right" |
        "menu_confirm" | "menu_back" | "face_north" | "face_west"
    ) {
        let action = action.to_owned();
        let weak = weak.clone();
        let settings_active = settings_active.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                /* North is a row action only where the page shows its hint. */
                if action == "face_north" && ui.get_settings_north_hint().is_empty() && ui.get_settings_view() != 6 {
                    return;
                }
                handle_settings_action(&ui, &action, &settings_active);
            }
        });
        return;
    }

    /* Home carousels / library grid (L1/R1 and L2/R2 only in a game list). */
    if !settings_active.load(Ordering::SeqCst) &&
        !user_picker_active.load(Ordering::SeqCst) &&
        matches!(
            action,
            "menu_up" | "menu_down" | "menu_left" | "menu_right" |
            "menu_confirm" | "menu_back" | "face_north" | "face_west" | "select" |
            "page_prev" | "page_next" | "tab_prev" | "tab_next"
        )
    {
        let action = action.to_owned();
        let weak = weak.clone();
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(ui) = weak.upgrade() {
                library::handle_home_action(&ui, &action);
            }
        });
    }
}

fn start_input_listener(
    ui: &HomeWindow,
    settings_active: Arc<AtomicBool>,
    user_picker_active: Arc<AtomicBool>,
) {
    let weak = ui.as_weak();

    thread::spawn(move || loop {
        match UnixStream::connect(INPUT_SOCKET) {
            Ok(mut stream) => {
                if let Err(error) = stream.write_all(b"SUBSCRIBE HOME\n") {
                    eprintln!("home: input subscribe failed={}", error);
                    thread::sleep(Duration::from_millis(250));
                    continue;
                }

                set_ui_capture(true);
                /* inputd came after Home, or came back. */
                if let Some(codes) = read_hint_mapping() {
                    let weak = weak.clone();
                    let _ = slint::invoke_from_event_loop(move || if let Some(ui) = weak.upgrade() { apply_hint_mapping(&ui, codes); });
                }

                let mut reader = BufReader::new(stream);
                let mut line = String::new();

                loop {
                    line.clear();
                    match reader.read_line(&mut line) {
                        Ok(0) => break,
                        Ok(_) => {
                            let fields: Vec<&str> = line.split_whitespace().collect();
                            /* Releasing Confirm on a game card launches it;
                             * holding it opens Start Game (library.rs). */
                            if fields.len() == 4 && fields[0] == "EVENT" && fields[1] == "1"
                                && fields[2] == "menu_confirm" && fields[3] == "released"
                            {
                                let weak = weak.clone();
                                let _ = slint::invoke_from_event_loop(move || {
                                    if let Some(ui) = weak.upgrade() {
                                        library::release_confirm(&ui);
                                    }
                                });
                                continue;
                            }
                            if fields.len() != 4 ||
                                fields[0] != "EVENT" ||
                                fields[1] != "1" ||
                                fields[3] != "pressed"
                            {
                                continue;
                            }

                            route_input_action(
                                fields[2],
                                &weak,
                                &settings_active,
                                &user_picker_active,
                            );
                        }
                        Err(error) => {
                            eprintln!("home: input read failed={}", error);
                            break;
                        }
                    }
                }
            }
            Err(error) => {
                eprintln!("home: input connect failed={}", error);
            }
        }

        thread::sleep(Duration::from_millis(250));
    });
}

/* Date & Time rows shared by General (rows 6-9) and the OOB (rows 0-3):
 * 0 Timezone, 1 Automatic Time, 2 Date, 3 Time. */
fn date_time_row_action(ui:&HomeWindow,row:i32,action:&str){
    let manual=!ui.get_automatic_time();
    match (row,action){
        (0,"menu_confirm")=>open_timezone_region(ui),
        (1,"menu_confirm")=>{
            let v=if ui.get_automatic_time(){"0"}else{"1"};
            thread::spawn(move||{let _=regional_command(&format!("SET_AUTOMATIC_TIME\t{}",v));});
        }
        /* The full-screen picker, on the Day or the Hour wheel. */
        (2,"menu_confirm") if manual=>datetime::open(ui,0),
        (3,"menu_confirm") if manual=>datetime::open(ui,3),
        _=>{}
    }
}

/* OOB Users page rows: users, Add User, [Startup, Boot User], Continue
 * (same order as home.slint). */
fn oob_users_rows(ui:&HomeWindow)->i32{
    let n=ui.get_user_count();
    n+2+if n>1{2}else{0}
}
fn update_oob_users_scroll(ui:&HomeWindow){
    ui.set_oob_scroll(guarded_scroll_offset(
        ui.get_oob_index(),oob_users_rows(ui),ui.get_settings_list_visible_rows(),ui.get_oob_scroll()
    ));
}

fn enter_oob(ui:&HomeWindow){
    OOB_ACTIVE.store(true,Ordering::SeqCst);
    ui.set_oob_active(true);
    ui.set_oob_step(0);
    ui.set_oob_index(0);
    ui.set_oob_scroll(0);
    ui.set_oob_notice("".into());
    ui.set_settings_view(30);
    ui.set_settings_open(true);
    write_ui_context("oob");
    thread::spawn(||set_ui_capture(true));
}

fn leave_oob(ui:&HomeWindow){
    OOB_ACTIVE.store(false,Ordering::SeqCst);
    ui.set_avatar_picker_open(false);
    ui.set_datetime_picker_open(false);
    navigate_settings_view(ui,0);
    ui.set_settings_selected_index(0);
    ui.set_settings_open(false);
    ui.set_oob_active(false);
    write_ui_context("home");
}

/* The Wi-Fi step (3) is only there on a console with Wi-Fi: past it, in the
 * direction one is going. */
fn oob_next(from:i32,to:i32,wifi:bool)->i32{if to!=3||wifi{to}else if from>3{2}else{4}}

fn oob_go(ui:&HomeWindow,step:i32){
    refresh_fitted(ui);
    let step=oob_next(ui.get_oob_step(),step,ui.get_wifi_fitted());
    ui.set_oob_step(step);
    ui.set_oob_index(0);
    ui.set_oob_scroll(0);
    ui.set_oob_notice("".into());
    match step{
        2=>{
            navigate_settings_view(ui,30);
            /* A backup on the games card can bring everything back. */
            if !OOB_RESTORE_OFFERED.swap(true,Ordering::SeqCst)&&!storageui::offer_restore(ui){
                OOB_RESTORE_OFFERED.store(false,Ordering::SeqCst);
            }
        }
        3=>{wifi_notice(ui,"");navigate_settings_view(ui,31);}
        4=>navigate_settings_view(ui,32),
        _=>{}
    }
}

/* Ready → usersd commits setup and starts the session; its snapshot then
 * closes the OOB (and opens the user picker when the login mode asks). */
fn oob_finish(ui:&HomeWindow){
    let w=ui.as_weak();
    thread::spawn(move||{
        let reply=users_command("COMPLETE_SETUP").unwrap_or_else(|e|format!("ERR {e}"));
        if reply.starts_with("OK"){return;}
        eprintln!("home: complete setup failed: {}",reply.trim());
        let no_users=reply.starts_with("ERR no users");
        let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){
            if no_users{
                oob_go(&ui,4);
                ui.set_oob_notice(tr(&ui,298,"At least one user is required").into());
            }
        });
    });
}

/* From "Which button confirms?" back to the language: Select only. The page
 * draws two buttons side by side, and whoever moved to one of them with the
 * D-pad was thrown back to the language, for ever (user, 2026-12-27). */
fn oob_to_language(action:&str)->bool{action=="select"}
/* The Confirm button chosen there is not the one of now. index 0: nothing
 * chosen with the D-pad, the button just pressed becomes Confirm; 1 or 2: the
 * card of the bottom (face position 2) or right (1) button is marked, and
 * either button takes it. */
fn oob_swaps(index:i32,confirm_position:i32,action:&str)->bool{if index==0{action=="menu_back"}else{confirm_position!=3-index}}

fn handle_oob_action(ui:&HomeWindow,action:&str,settings_active:&Arc<AtomicBool>){
    /* Dropdowns and the avatar picker behave exactly as in Settings. */
    if ui.get_avatar_picker_open()||ui.get_settings_choice_open()||ui.get_datetime_picker_open(){
        handle_settings_action(ui,action,settings_active);
        return;
    }
    let step=ui.get_oob_step();
    if step<=1||step==5{
        play_ui_sound(action);
        match action{
            "menu_left"|"menu_up" if step==0=>oob_step_language(ui,-1),
            "menu_right"|"menu_down" if step==0=>oob_step_language(ui,1),
            "menu_confirm" if step==0=>oob_go(ui,1),
            _ if step==1&&oob_to_language(action)=>oob_go(ui,0),
            "menu_left"|"menu_up" if step==1=>ui.set_oob_index(1),
            "menu_right"|"menu_down" if step==1=>ui.set_oob_index(2),
            "menu_confirm"|"menu_back" if step==1=>{
                if oob_swaps(ui.get_oob_index(),ui.get_select_face_position(),action){toggle_action_button_swap(ui);}
                oob_go(ui,2);
            }
            "menu_confirm"=>oob_finish(ui),
            "menu_back" if step==5=>oob_go(ui,4),
            _=>{}
        }
        return;
    }
    let view=ui.get_settings_view();
    let index=ui.get_oob_index();
    match (view,action){
        (30|31|32,_)=>play_ui_sound(action),
        /* Reused Settings pages return to their OOB step. */
        (2,"menu_back")=>{play_ui_sound(action);navigate_settings_view(ui,31);return;}
        (26,"menu_back")=>{play_ui_sound(action);ui.set_user_delete_confirm(false);navigate_settings_view(ui,32);return;}
        _=>{handle_settings_action(ui,action,settings_active);return;}
    }
    match view{
        30=>match action{
            "menu_up"=>ui.set_oob_index(move_model_selection(index,5,-1)),
            "menu_down"=>ui.set_oob_index(move_model_selection(index,5,1)),
            "menu_back"=>oob_go(ui,1),
            "menu_confirm" if index==4=>oob_go(ui,3),
            _=>date_time_row_action(ui,index,action),
        },
        31=>match action{
            "menu_up"=>ui.set_oob_index(move_model_selection(index,3,-1)),
            "menu_down"=>ui.set_oob_index(move_model_selection(index,3,1)),
            "menu_back"=>oob_go(ui,2),
            "menu_confirm"=>match index{
                0=>wifi_set_enabled(ui,!ui.get_wifi_enabled()),
                1 if ui.get_wifi_enabled()=>navigate_settings_view(ui,2),
                2=>oob_go(ui,4),
                _=>{}
            },
            _=>{}
        },
        _=>{
            let n=ui.get_user_count();
            let total=oob_users_rows(ui);
            match action{
                "menu_up"|"menu_down"=>{
                    ui.set_oob_index(move_model_selection(index,total,if action=="menu_up"{-1}else{1}));
                    update_oob_users_scroll(ui);
                }
                "menu_back"=>oob_go(ui,3),
                "menu_confirm" if index<n=>{
                    if let Some(u)=ui.get_users().row_data(index as usize){open_user(ui,u,26);}
                }
                "menu_confirm" if index==n=>{
                    ui.set_oob_notice("".into());
                    open_system_keyboard(ui,&tr(ui,296,"Enter username"),9,32,"text","");
                }
                "menu_confirm" if n>1&&index==n+1=>open_startup(ui),
                "menu_confirm" if n>1&&index==n+2&&ui.get_user_login_mode().as_str()=="default"=>open_default_user(ui),
                "menu_confirm" if index==total-1=>{
                    if n>0{oob_go(ui,5);}
                    else{ui.set_oob_notice(tr(ui,298,"At least one user is required").into());}
                }
                _=>{}
            }
        }
    }
}

fn handle_user_picker(ui:&HomeWindow,a:&str,p:&Arc<AtomicBool>){
    let n=ui.get_users().row_count() as i32;
    match a{
        /* A theme's grid (Look picker-variant 2): up/down by a row. */
        "menu_up"|"menu_down" if n>0 && ui.global::<Look>().get_picker_variant()==2=>{
            let c=ui.get_user_picker_columns().max(1);
            let i=ui.get_user_picker_index()+if a=="menu_up"{-c}else{c};
            if (0..n).contains(&i){ui.set_user_picker_index(i);}
        },
        "menu_left"|"menu_up" if n>0=>{
            ui.set_user_picker_index(move_model_selection(ui.get_user_picker_index(),n,-1));
        },
        "menu_right"|"menu_down" if n>0=>{
            ui.set_user_picker_index(move_model_selection(ui.get_user_picker_index(),n,1));
        },
        "menu_confirm" if n>0=>{
            if let Some(u)=ui.get_users().row_data(ui.get_user_picker_index().max(0) as usize){
                let id=u.id.to_string();
                let w=ui.as_weak();
                let picker=p.clone();
                thread::spawn(move||{
                    /* HomeWindow does not expose Home Music playback state as a
                     * Slint property. Query Product Audio directly so Switch User
                     * follows the service source of truth instead of UI state. */
                    let music_was_playing=audio_socket_command("STATUS")
                        .map(|r|r.lines().any(|line|line.trim()=="home_music.playing=1"))
                        .unwrap_or(false);
                    let ok=users_command(&format!("ACTIVATE\t{}",id))
                        .map(|r|r.starts_with("OK"))
                        .unwrap_or(false);
                    let _=slint::invoke_from_event_loop(move||if let Some(ui)=w.upgrade(){
                        if ok {
                            ui.set_user_picker_open(false);
                            picker.store(false,Ordering::SeqCst);
                            sync_picker_capture(&ui, false);
                            /* Product Audio resolves /run/nuubos/userdata on each
                             * new track. Restart Home Music so the newly active
                             * user's library becomes authoritative immediately. */
                            if music_was_playing {
                                thread::spawn(move||{
                                    let _=audio_socket_command("MUSIC STOP");
                                    let _=audio_socket_command("MUSIC START");
                                });
                            }
                        } else {
                            eprintln!("home: user activation failed for {}",id);
                        }
                    });
                });
            }
        },
        "menu_back" if !ui.get_user_picker_forced()=>{
            ui.set_user_picker_open(false);
            p.store(false,Ordering::SeqCst);
            sync_picker_capture(&ui, false);
            thread::spawn(move||{let _=users_command("CANCEL_SWITCH");});
        },
        _=>{}
    }
}

fn mark_ready() {
    let _ = fs::create_dir_all("/run/nuubos");
    let _ = fs::write(UI_READY, b"ready\n");
}

fn clear_ready() {
    let _ = fs::remove_file(UI_READY);
}

/* The splash palette as it was when nuubUI started: the boot animation
 * must continue the raster the kernel and labwc showed, even if the Mood
 * cache is rewritten meanwhile (themes::apply_active). */
static BOOT_PALETTE: OnceLock<splash::Palette> = OnceLock::new();

thread_local! {
    static SPLASH_TIMER: Timer = Timer::default();
    /* Keeps the boot animation's wait for the covers (main()) alive. */
    static BOOT_GATE: std::cell::RefCell<Option<Rc<Timer>>> = const { std::cell::RefCell::new(None) };
}

/// Rasters and track geometry of the lifecycle splash for `mode` at the
/// window's physical size.
fn prepare_splash(ui: &HomeWindow, mode: &str) {
    /* The splash of a warm start is the splash program's: nothing of ours is
     * shown before Home (kmsui::hold). */
    if warm::on() && mode == "boot" { return; }
    let leaving = mode != "boot";
    let size = ui.window().size();
    let scale = ui.window().scale_factor().max(0.1);
    let palette = if mode == "boot" {
        *BOOT_PALETTE.get_or_init(splash::load_palette)
    } else {
        splash::load_palette()
    };
    if leaving {
        let text = ui.get_i18n_strings().row_data(if mode == "reboot" { 190 } else { 58 }).unwrap_or_default();
        let (image, dots) = splash::leaving(&text, size.width, size.height, &palette);
        ui.set_splash_image(image);
        ui.set_splash_caption(if dots { "".into() } else { text });
        let (y, h, color) = splash::caption(size.width, size.height, &palette);
        ui.set_splash_caption_y(y / scale);
        ui.set_splash_caption_h(h / scale);
        ui.set_splash_caption_color(color);
        return;
    }
    ui.set_splash_image(splash::image("boot", size.width, size.height, &palette));
    let (x, y, w, h) = splash::track(size.width, size.height);
    ui.set_splash_track_x(x / scale);
    ui.set_splash_track_y(y / scale);
    ui.set_splash_track_w(w / scale);
    ui.set_splash_track_h(h / scale);
    ui.set_splash_accent(splash::color(palette.accent));
}

fn apply_splash_frame(ui: &HomeWindow, f: &splash::Frame) {
    ui.set_splash_top_alpha(f.top_alpha);
    ui.set_splash_fill_from(f.fill_from);
    ui.set_splash_fill_to(f.fill_to);
    ui.set_splash_fill_alpha(f.fill_alpha);
}

/// Plays the start's animation, one frame per vsync-ish tick, from
/// splash::frame; it ends by hiding the layer.
fn run_boot_splash(ui: &HomeWindow) {
    prepare_splash(ui, "boot");
    ui.set_transition_mode("boot".into());
    ui.set_lifecycle_on(true);
    apply_splash_frame(ui, &splash::frame(0));
    let start = std::time::Instant::now();
    let weak = ui.as_weak();
    SPLASH_TIMER.with(|timer| {
        timer.start(slint::TimerMode::Repeated, Duration::from_millis(16), move || {
            let Some(ui) = weak.upgrade() else { return };
            let f = splash::frame(start.elapsed().as_millis() as u64);
            apply_splash_frame(&ui, &f);
            if f.done {
                splash_over(&ui);
                SPLASH_TIMER.with(|t| t.stop());
            }
        });
    });
}

/* Home is there; the splash's picture (2 to 8 MB) is made again to leave. */
fn splash_over(ui: &HomeWindow) {
    ui.set_lifecycle_on(false);
    ui.set_splash_image(slint::Image::default());
}

/* Restart, Power Off: one still picture, the name and what is going on. It
 * stays until the console is off: without labwc nuubos-lifecycle-finalize stops
 * this program with it on the screen. nuubos-systemd and the finalizer both
 * announce the mode. */
fn start_shutdown_transition(ui: &HomeWindow, mode: String) {
    let kind = if mode == "reboot" { "reboot" } else { "poweroff" };
    if ui.get_lifecycle_on() && ui.get_transition_mode() == kind {
        return;
    }
    prepare_splash(ui, kind);
    ui.set_transition_mode(kind.into());
    ui.set_splash_top_alpha(1.0);
    ui.set_splash_fill_alpha(0.0);
    kmsui::tell_shown();
    ui.set_lifecycle_on(true);
}

fn start_lifecycle_listener(ui: &HomeWindow) {
    let weak = ui.as_weak();

    thread::spawn(move || loop {
        match File::open(UI_CONTROL) {
            Ok(file) => {
                let reader = BufReader::new(file);

                for line in reader.lines() {
                    let Ok(line) = line else {
                        break;
                    };

                    let mode = line.trim().to_owned();
                    /* A Mood chosen in the Web administration
                     * (nuubos-themectl select announces it). */
                    if mode == "mood" {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                themes::apply_active(&ui);
                            }
                        });
                        continue;
                    }
                    /* The web Theme Studio's live view (studio.rs). */
                    if mode == "studio-map" {
                        let weak = weak.clone();
                        let _ = slint::invoke_from_event_loop(move || {
                            if let Some(ui) = weak.upgrade() {
                                studio::write_map(&ui);
                            }
                        });
                        continue;
                    }
                    if mode != "reboot" && mode != "poweroff" {
                        continue;
                    }
                    /* Nothing of USERDATA stays open read-write for the
                     * final splash (init remounts it read-only). */
                    library::close_cover_pack();

                    let weak = weak.clone();
                    let _ = slint::invoke_from_event_loop(move || {
                        if let Some(ui) = weak.upgrade() {
                            start_shutdown_transition(&ui, mode);
                        }
                    });
                }
            }
            Err(_) => thread::sleep(Duration::from_millis(50)),
        }
    });
}

/* GPU rendering (FemtoVG on OpenGL ES / Panfrost): frames reach labwc as
 * dmabufs, so the compositor neither copies them nor composites a
 * fullscreen Home (direct scanout). NUUBOS_UI_RENDERER=software, or a
 * failure to get an OpenGL ES backend, falls back to the CPU renderer. */
fn select_renderer() {
    if std::env::var("NUUBOS_UI_OUTPUT").as_deref() == Ok("kms") {
        if kmsui::install() {
            return;
        }
        /* nuubos-ui-direct starts labwc then. */
        std::process::exit(78);
    }
    let software = std::env::var("NUUBOS_UI_RENDERER").map(|v| v == "software").unwrap_or(false);
    if !software {
        match slint::BackendSelector::new()
            .backend_name("winit".into())
            .renderer_name("femtovg".into())
            .require_opengl_es()
            .select()
        {
            Ok(()) => return,
            Err(e) => eprintln!("nuubui-home: GPU renderer unavailable ({e}), using software"),
        }
    }
    if let Err(e) = slint::BackendSelector::new()
        .backend_name("winit".into())
        .renderer_name("software".into())
        .select()
    {
        eprintln!("nuubui-home: software renderer selection failed: {e}");
    }
}

/* The last known language, users and clock settings (warm.rs), before any
 * service is up. With the user picker at start nobody is signed in yet. */
fn warm_start(ui: &HomeWindow, picker: &Arc<AtomicBool>) {
    if let Some(b) = warm::load("localization") { apply_language(ui, &parse_localization_snapshot(&b)); }
    if let Some(b) = warm::load("hints") {
        let codes: Vec<i32> = b.split_whitespace().filter_map(|c| c.parse().ok()).collect();
        if let Ok(codes) = codes.try_into() { apply_hint_mapping(ui, codes); }
    }
    if let Some(b) = warm::load("regional") { apply_regional(ui, &parse_regional(&b)); }
    if let Some(b) = warm::load("users") {
        let mut users = parse_users(&b);
        users.switch_requested = false;
        let ids: Vec<&str> = users.users.iter().map(|u| u.id.as_str()).collect();
        (users.active, users.selection) = warm::user(&users.active, &ids);
        let active = users.active.clone();
        for u in users.users.iter_mut() { u.active = u.id == active; }
        apply_users(ui, &users, picker);
    }
}

fn main() -> Result<(), slint::PlatformError> {
    kmsui::mark("main");
    if warm::on() {
        library::read_first_covers();
        warm::read_ahead();
    }
    select_renderer();
    /* For this program alone, its image's (nuubos-first): read by now. */
    for v in ["LD_LIBRARY_PATH", "FONTCONFIG_FILE"] { std::env::remove_var(v); }
    kmsui::mark("fonts");
    let ui = HomeWindow::new()?;
    kmsui::mark("window built");
    ui.window().set_fullscreen(true);
    /* The first frame continues the boot raster (kernel, labwc). */
    let _ = BOOT_PALETTE.get_or_init(splash::load_palette);
    prepare_splash(&ui, "boot");

    apply_language(&ui, "en");
    kmsui::mark("splash, language");
    let user_picker_active=Arc::new(AtomicBool::new(false));
    kmsui::hold(warm::on());
    {
        let weak = ui.as_weak();
        kmsui::on_lend(move |game| if let Some(ui) = weak.upgrade() { library::lend_covers(&ui, game); });
    }
    if warm::on() {
        warm_start(&ui, &user_picker_active);
    }
    refresh_users(&ui,&user_picker_active); refresh_regional(&ui);
    /* Also with nobody signed in yet: the user picker wears the last
     * user's Mood (themes::apply_active). */
    if ui.get_active_user_id().is_empty() { themes::apply_active(&ui); }
    start_users_listener(&ui,user_picker_active.clone()); start_regional_listener(&ui); syncui::start_listener(&ui); tsui::start_listener(&ui); ztui::start_listener(&ui); castui::start_listener(&ui);
    start_localization_listener(&ui); start_status_listener(&ui);
    start_wifi_product_listener(&ui);
    start_bluetooth_product_listener(&ui);
    start_controllers_product_listener(&ui);
    start_rumble_listener(&ui);
    lighting::start_listener(&ui);
    start_audio_product_listener(&ui);
    /* No empty-state cards before libraryd's first snapshot. */
    ui.set_library_known(false);
    kmsui::mark("theme, users, listeners");
    library::start_cover_loader(&ui);
    /* Never the library of a user who still has to be chosen. */
    if warm::on() && !ui.get_active_user_id().is_empty() { library::warm_start(&ui); }
    library::start_library_listener(&ui);
    library::start_game_listener(&ui);
    library::start_ports_listener(&ui);
    moonlight::start_listener(&ui);
    mediaui::start_listener(&ui);
    webui::start_listener(&ui);
    terminalui::start_listener(&ui);
    let system_info_gate = Arc::new((Mutex::new(false), Condvar::new()));
    let _ = SYSTEM_INFO_GATE.set(system_info_gate.clone());
    start_system_info_live(&ui, system_info_gate);
    start_system_listener(&ui);
    start_lifecycle_listener(&ui);
    refresh_hint_mapping(&ui);

    let splash_weak = ui.as_weak();
    ui.on_splash_size_changed(move || {
        if let Some(ui) = splash_weak.upgrade() {
            let mode = ui.get_transition_mode().to_string();
            prepare_splash(&ui, &mode);
        }
    });

    let relayout_weak = ui.as_weak();
    ui.on_theme_relayout(move || {
        if let Some(ui) = relayout_weak.upgrade() {
            themes::relayout(&ui);
        }
    });

    let keyboard_weak = ui.as_weak();
    ui.on_system_keyboard_accepted(move || {
        if let Some(ui) = keyboard_weak.upgrade() {
            finish_system_keyboard(&ui);
        }
    });

    let settings_active = Arc::new(AtomicBool::new(false));
    let _ = SETTINGS_FLAG.set(settings_active.clone());
    {
        let weak = ui.as_weak();
        let settings_active = settings_active.clone();
        let user_picker_active = user_picker_active.clone();
        ui.on_keyboard_action(move |action| {
            route_input_action(action.as_str(), &weak, &settings_active, &user_picker_active);
        });
    }
    start_input_listener(
        &ui,
        settings_active.clone(),
        user_picker_active.clone(),
    );

    if std::env::var("NUUBOS_SAFE_MODE").as_deref() == Ok("1") {
        /* Safe mode (EPIC-050): the supervisor restarted nuubUI after a crash
         * loop. The full-screen safe mode screen comes first. */
        ui.set_safe_mode(true);
        show_safe_screen(&ui);
        thread::spawn(|| set_ui_capture(true));
    } else if !OOB_ACTIVE.load(Ordering::SeqCst) {
        write_ui_context(if user_picker_active.load(Ordering::SeqCst) { "user-picker" } else { "home" });
        library::resume_last_game(&ui, user_picker_active.clone());
    }
    /* The boot animation (and its LED shape) starts once Home really
     * renders smoothly: three frames in a row less than 50 ms apart. At boot
     * nuubUI's own start-up work (models, avatars, Mood) keeps the UI thread
     * busy for seconds, and an animation started earlier ran while no frame
     * could be drawn: nothing was seen (user reports 2026-10-10). Until
     * then the still splash stays, identical to labwc's frame; a probe timer
     * asks for frames; after 4 s it starts anyway. The software renderer has
     * no rendering notifier: a fixed delay there. */
    {
        let weak = ui.as_weak();
        let started = Rc::new(std::cell::Cell::new(false));
        let smooth = Rc::new(std::cell::Cell::new(0u32));
        let last = Rc::new(std::cell::Cell::new(None::<std::time::Instant>));
        let probe = Rc::new(Timer::default());
        let begin = {
            let weak = weak.clone();
            let started = started.clone();
            let probe = probe.clone();
            move || {
                if started.replace(true) {
                    return;
                }
                probe.stop();
                /* The recently played covers belong to the first picture:
                 * the animation also waits for the first library snapshot
                 * and its covers (decoded from the cover pack), at most
                 * 1.5 s. */
                let began = std::time::Instant::now();
                let known_at = std::cell::Cell::new(None);
                let gate = Rc::new(Timer::default());
                let gate_ref = Rc::downgrade(&gate);
                let weak = weak.clone();
                gate.start(slint::TimerMode::Repeated, Duration::from_millis(20), move || {
                    let users = USERS_KNOWN.load(Ordering::SeqCst);
                    let late = home_deadline(users, !users && std::path::Path::new("/run/nuubos/booting").exists(), std::time::Instant::now(), began, &known_at);
                    let ready = users && if OOB_ACTIVE.load(Ordering::SeqCst) {
                        true
                    } else if warm::on() {
                        weak.upgrade().map(|ui| library::first_covers_ready(&ui)).unwrap_or(true)
                    } else {
                        library::home_covers_settled()
                    };
                    if !ready && !late {
                        return;
                    }
                    if let Some(gate) = gate_ref.upgrade() {
                        gate.stop();
                    }
                    if let Some(ui) = weak.upgrade() {
                        library::show_arrived_covers(&ui);
                        if !ready { kmsui::mark("covers missing"); }
                        kmsui::mark("home shown");
                        /* Warm: the still splash, then Home as soon as it is
                         * complete, no animation. The splash program holds its
                         * picture until ui-ready: not before Home's is there. */
                        if warm::on() {
                            splash_over(&ui);
                            kmsui::hold(false);
                            Timer::single_shot(Duration::from_millis(100), mark_ready);
                            return;
                        }
                        run_boot_splash(&ui);
                    }
                });
                BOOT_GATE.with(|g| *g.borrow_mut() = Some(gate));
            }
        };
        let on_frame = begin.clone();
        let hooked = underlay::install(&ui, move || {
            let now = std::time::Instant::now();
            let quick = last.get().map(|t| now.duration_since(t) < Duration::from_millis(50)).unwrap_or(false);
            last.set(Some(now));
            smooth.set(if quick { smooth.get() + 1 } else { 0 });
            if smooth.get() >= 3 {
                on_frame();
            }
        });
        if hooked {
            let weak = weak.clone();
            probe.start(slint::TimerMode::Repeated, Duration::from_millis(16), move || {
                if let Some(ui) = weak.upgrade() {
                    ui.window().request_redraw();
                }
            });
            let fallback = begin.clone();
            Timer::single_shot(Duration::from_millis(4000), move || fallback());
        } else {
            Timer::single_shot(Duration::from_millis(if warm::on() { 0 } else { 400 }), move || begin());
        }
    }
    let weak = ui.as_weak();
    Timer::single_shot(Duration::from_millis(220), move || {
        if let Some(ui) = weak.upgrade() {
            if !warm::on() { mark_ready(); }
            /* nuubUI is up: an installed update is kept (EPIC-048). Never
             * from safe mode, which exists because nuubUI kept failing. */
            let safe = std::env::var("NUUBOS_SAFE_MODE").as_deref() == Ok("1");
            thread::spawn(move || {
                let _ = std::process::Command::new("/usr/sbin/nuubos-update-apply").arg(if safe { "up" } else { "confirm" }).output();
            });
        }
    });

    /* Not ui.run(): that ends the event loop when the window is hidden,
     * and Home hides it during games (home_window_shown). */
    let result = ui.show().and_then(|_| slint::run_event_loop_until_quit());

    set_ui_capture(false);

    stop_home_music_session();
    clear_ready();
    result
}

#[cfg(test)]
mod keyboard_order_tests {
    #[test]
    fn the_keyboard_comes_before_every_page() {
        /* Before any page's own list of actions: the first page is the player. */
        let main = include_str!("main.rs");
        let route = &main[main.find("\nfn route_input_action(").unwrap()..];
        let keyboard = route.find("if own_button(action)").unwrap();
        for page in ["OOB_ACTIVE.load", "findui::ACTIVE", "gameui::ACTIVE", "filesui::ACTIVE", "PLAYING_VIDEO.load"] {
            assert!(keyboard < route.find(page).expect(page), "{page}");
        }
    }
}

#[cfg(test)]
mod start_tests {
    #[test]
    fn the_dpad_does_not_leave_the_button_choice() {
        for a in ["menu_up", "menu_down", "menu_left", "menu_right", "menu_confirm", "menu_back"] {
            assert!(!super::oob_to_language(a), "{a}");
        }
        assert!(super::oob_to_language("select"));
    }
    #[test]
    fn the_confirm_button_is_pressed_or_chosen() {
        /* The marked card counts, whichever button takes it. */
        for now in [2, 1] {
            assert!(!super::oob_swaps(0, now, "menu_confirm"));
            assert!(super::oob_swaps(0, now, "menu_back"));
            for a in ["menu_confirm", "menu_back"] {
                assert_eq!(super::oob_swaps(1, now, a), now != 2, "bottom");
                assert_eq!(super::oob_swaps(2, now, a), now != 1, "right");
            }
        }
    }
    use super::home_deadline;
    use std::time::{Duration, Instant};
    #[test]
    fn home_waits_for_the_users() {
        let (t, known) = (Instant::now(), std::cell::Cell::new(None));
        let at = |ms| t + Duration::from_millis(ms);
        assert!(!home_deadline(false, true, at(40_000), t, &known), "a new card: the splash, not an empty Home");
        assert!(!home_deadline(false, false, at(19_000), t, &known));
        assert!(home_deadline(false, false, at(20_000), t, &known), "never for ever");
        assert!(!home_deadline(true, false, at(30_000), t, &known));
        assert!(!home_deadline(true, false, at(31_400), t, &known), "the covers have their time from here");
        assert!(home_deadline(true, false, at(31_500), t, &known));
    }
}
