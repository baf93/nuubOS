/* The Web administration API (EPIC-038): topics to read, actions to run.
 *
 * Every topic is a service reply passed on as JSON and every action is
 * one product command with checked arguments; the services keep the
 * rules (what a valid BIOS is, which files Delete Game removes, which
 * settings exist...). Actions that a service does not announce itself are
 * followed by a change event for the other open pages. */

use std::os::unix::fs::OpenOptionsExt;
use crate::events::changed;
use crate::files;
use crate::svc::{self, call, call0, kv, sock, sock_ok, sock_timeout, tool, tool_ok};
use serde_json::{json, Map, Value};
use std::fs;
use std::time::Duration;

type R = Result<Value, String>;

/* ------------------------------------------------------------ checks */

fn plain(s: &str, max: usize) -> Result<String, String> {
    if s.len() > max || s.chars().any(|c| c.is_control()) {
        return Err("value".into());
    }
    Ok(s.to_owned())
}

fn token(s: &str) -> Result<String, String> {
    if s.is_empty() || s.len() > 128 || !s.chars().all(|c| c.is_ascii_alphanumeric() || "._:@+-/".contains(c)) || s.contains("..") {
        return Err("value".into());
    }
    Ok(s.to_owned())
}

fn game_id(s: &str) -> Result<String, String> {
    if s.len() == 16 && s.chars().all(|c| c.is_ascii_hexdigit()) {
        Ok(s.to_owned())
    } else {
        Err("game".into())
    }
}

fn int(s: &str, lo: i64, hi: i64) -> Result<i64, String> {
    s.trim().parse::<i64>().ok().filter(|v| (lo..=hi).contains(v)).ok_or_else(|| "value".into())
}

fn one_of(s: &str, list: &[&str]) -> Result<String, String> {
    if list.contains(&s) {
        Ok(s.to_owned())
    } else {
        Err("value".into())
    }
}

/* Game/System Settings keys: the settings, "remap" (Reset Controls) and
 * remap_<control> (Controls). */
fn settings_key(s: &str) -> Result<String, String> {
    const CONTROLS: [&str; 16] = ["menu_confirm", "menu_back", "face_north", "face_west", "menu_up", "menu_down",
        "menu_left", "menu_right", "l1", "r1", "l2", "r2", "l3", "r3", "settings", "select"];
    if s.strip_prefix("remap_").is_some_and(|c| CONTROLS.contains(&c)) {
        return Ok(s.to_owned());
    }
    one_of(s, &["core", "aspect", "scaling", "filter", "bezel", "accuracy", "pak", "resolution", "frameskip", "video", "autosave", "remap"])
}

fn flag(s: &str) -> Result<&'static str, String> {
    match s {
        "1" | "true" => Ok("1"),
        "0" | "false" => Ok("0"),
        _ => Err("value".into()),
    }
}

fn arg(b: &Value, k: &str) -> String {
    match b.get(k) {
        Some(Value::String(s)) => s.clone(),
        Some(Value::Number(n)) => n.to_string(),
        Some(Value::Bool(v)) => if *v { "1".into() } else { "0".into() },
        _ => String::new(),
    }
}

fn user() -> Result<String, String> {
    let u = svc::active_user();
    if u.is_empty() { Err("no-user".into()) } else { Ok(u) }
}

/* ------------------------------------------------------------ topics */

fn read_kv_file(path: &str) -> Value {
    kv(&fs::read_to_string(path).unwrap_or_default())
}

fn merge(a: &mut Value, b: Value, prefix: &str) {
    if let (Value::Object(a), Value::Object(b)) = (a, b) {
        for (k, v) in b {
            a.insert(format!("{prefix}{k}"), v);
        }
    }
}

/* A catalog name: "it", or a regional code such as "pt-br", "es-419",
 * "zh-cn"; anything else is English. */
fn catalog_lang(lang: &str) -> &str {
    let (base, region) = lang.split_once('-').unwrap_or((lang, "ok"));
    let valid = base.len() == 2 && base.chars().all(|c| c.is_ascii_lowercase())
        && (2..=3).contains(&region.len()) && region.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit());
    if valid { lang } else { "en" }
}

pub fn catalog(lang: &str) -> Vec<String> {
    let lang = catalog_lang(lang);
    let text = fs::read_to_string(format!("{}/usr/share/nuubos/i18n/{lang}.lang", crate::root())).unwrap_or_default();
    let mut out: Vec<String> = Vec::new();
    for line in text.lines() {
        let Some((k, v)) = line.split_once('=') else { continue };
        let Ok(i) = k.parse::<usize>() else { continue };
        if i >= 4096 {
            continue;
        }
        if out.len() <= i {
            out.resize(i + 1, String::new());
        }
        out[i] = v.replace("\\n", "\n");
    }
    out
}

pub fn language() -> String {
    let v = kv(&sock("localizationd", "STATUS").unwrap_or_default());
    v["language"].as_str().unwrap_or("en").to_owned()
}

pub fn mood() -> Value {
    let v = kv(&tool_ok("nuubos-themectl", &["tokens"]).unwrap_or_default());
    let mut m = Map::new();
    if let Value::Object(o) = v {
        for (k, val) in o {
            if let Some(s) = val.as_str() {
                let color = s.len() == 7 && s.starts_with('#') && s[1..].chars().all(|c| c.is_ascii_hexdigit());
                if color || k == "id" {
                    m.insert(k, Value::String(s.to_owned()));
                }
            }
        }
    }
    Value::Object(m)
}

pub fn topic(t: &str, q: &dyn Fn(&str) -> String) -> R {
    Ok(match t {
        "status" => {
            let mut v = read_kv_file(&format!("{}/statusd.state", svc::run_dir()));
            merge(&mut v, read_kv_file(&format!("{}/capabilities", svc::run_dir())), "has.");
            /* A USB adapter: there after all. */
            for (has, dev) in [("has.wifi", "net/wlan0"), ("has.bluetooth", "bluetooth/hci0")] {
                if v[has] == "0" && std::path::Path::new("/sys/class").join(dev).exists() {
                    v[has] = "1".into();
                }
            }
            v
        }
        "system" => kv(&sock("systemd", "STATUS")?),
        "audio" => kv(&sock("audiod", "STATUS")?),
        "users" => kv(&sock("usersd", "STATUS")?),
        "localization" => kv(&sock("localizationd", "STATUS")?),
        "regional" => kv(&sock("regionald", "STATUS")?),
        "library" => kv(&sock("libraryd", "STATUS")?),
        "jobs" => kv(&sock("jobd", "STATUS")?),
        "emu" => kv(&sock("emud", "STATUS")?),
        "emu_settings" => kv(&sock("emud", "SETTINGS")?),
        "timezones" => kv(&sock("regionald", "LIST_TIMEZONES")?),
        "keyboards" => kv(&sock("regionald", "LIST_KEYBOARDS")?),
        "filters" => kv(&sock("libraryd", "FILTERS")?),
        /* The system registry: every supported system with its ROM folder
         * and file types (upload targets, also systems without games). */
        "systems" => {
            let text = fs::read_to_string(format!("{}/usr/share/nuubos/systems.conf", crate::root())).unwrap_or_default();
            /* Those with no emulator on this console (libraryd). */
            let off = fs::read_to_string(format!("{}/run/nuubos/systems-off", crate::root())).unwrap_or_default();
            let list: Vec<Value> = text
                .lines()
                .filter(|l| !l.trim().is_empty() && !l.starts_with('#'))
                .filter_map(|l| {
                    let f: Vec<&str> = l.split('|').collect();
                    /* Regional and hack folders (8th field: the parent) are
                     * no upload target of their own. */
                    (f.len() >= 6 && !off.lines().any(|o| o == f[0]) && f.get(7).map_or(true, |p| p.trim().is_empty())).then(|| json!({ "id": f[0], "name": f[1], "folder": f[2], "extensions": f[3], "color": f[5],
                        "aliases": f.get(6).copied().unwrap_or("") }))
                })
                .collect();
            json!({ "systems": list })
        }
        "remote" => kv(&tool_ok("nuubos-remotectl", &["status"])?),
        "password" => json!({ "password": tool_ok("nuubos-remotectl", &["credential", "show"])?.trim() }),
        /* SSH public keys (EPIC-039): key = fingerprint, type, comment. */
        "ssh_keys" => kv(&tool_ok("nuubos-remotectl", &["keys", "list"])?),
        "sync" => kv(&sock("syncd", "STATUS")?),
        "tailscale" => kv(&sock("tsd", "STATUS")?),
        "zerotier" => kv(&sock("ztd", "STATUS")?),
        "scraper" => kv(&tool_ok("nuubos-scraper", &["account", "status"])?),
        "bios" => kv(&tool_ok("nuubos-biosctl", &["status"])?),
        "storage" => kv(&tool_ok("nuubos-storagectl", &["status"]).unwrap_or_default()),
        "media" => kv(&tool_ok("nuubos-mediactl", &["list"])?),
        "shares" => kv(&tool_ok("nuubos-sharesctl", &["list"])?),
        "recovery" => kv(&tool_ok("nuubos-recoveryctl", &["safe-mode", "status"]).unwrap_or_default()),
        "roots" => kv(&tool_ok("nuubos-filesctl", &["roots"])?),
        "update" => {
            let mut v = kv(&tool_ok("nuubos-updatectl", &["status"])?);
            merge(&mut v, kv(&tool_ok("nuubos-update-apply", &["status"]).unwrap_or_default()), "apply_");
            v
        }
        "ra" => match svc::active_user() {
            u if u.is_empty() => json!({}),
            u => kv(&tool_ok("nuubos-achievementsctl", &["status", &u])?),
        },
        "themes" => {
            let u = svc::active_user();
            let list = kv(&tool_ok("nuubos-themectl", &["list"])?);
            let sel = if u.is_empty() { json!({}) } else { kv(&tool_ok("nuubos-themectl", &["selected", &u]).unwrap_or_default()) };
            json!({ "list": list["theme"], "selected": sel["id"], "tokens": mood() })
        }
        /* The theme editor's start: a theme's theme.json (format 2); open=1
         * also puts its pictures, fonts and sounds into the working copy. */
        "theme_source" => {
            let verb = if q("open") == "1" { "open" } else { "source" };
            json!({ "json": tool_ok("nuubos-themectl", &[verb, &token(&q("id"))?])? })
        }
        "theme_versions" => kv(&tool_ok("nuubos-themectl", &["versions", &token(&q("id"))?])?),
        /* .nuubtheme files dropped into the themes/inbox folder. */
        "theme_inbox" => kv(&tool_ok("nuubos-themectl", &["inbox"])?),
        "display" => {
            let d = svc::bin("nuubos-displayctl");
            let b = tool(&d, &["brightness"], None).unwrap_or_default();
            let hdmi = tool(&d, &["hdmi"], None).unwrap_or_default();
            let temp_ok = tool(&d, &["temperature-supported"], None).is_ok();
            let temp = tool(&d, &["temperature"], None).unwrap_or_default();
            /* Night Light: mode, strength, start, end, active. */
            let night = kv(&tool(&d, &["night-light"], None).unwrap_or_default());
            json!({ "brightness": b.trim(), "hdmi": hdmi.trim() == "connected", "temperature_supported": temp_ok, "temperature": temp.trim(), "night": night })
        }
        "wifi" => {
            let (enabled, state, ssid, ipv4, signal): (bool, String, String, String, i32) = call("Wifi", "GetSnapshot", &())?;
            let nets: Vec<(String, String, i32, bool, bool)> = call("Wifi", "GetNetworks", &()).unwrap_or_default();
            let saved: Vec<(String, String, i32, bool, bool)> = call("Wifi", "GetSavedNetworks", &()).unwrap_or_default();
            let wps: bool = call("Wifi", "GetWpsActive", &()).unwrap_or(false);
            let row = |n: &(String, String, i32, bool, bool)| json!({ "ssid": n.0, "security": n.1, "signal": n.2, "saved": n.3, "current": n.4 });
            json!({ "enabled": enabled, "state": state, "ssid": ssid, "ipv4": ipv4, "signal": signal, "wps": wps,
                    "networks": nets.iter().map(row).collect::<Vec<_>>(), "saved": saved.iter().map(row).collect::<Vec<_>>() })
        }
        "wifi_ip" => {
            let ssid = plain(&q("ssid"), 64)?;
            let r: (String, String, u32, String, String, String, String, u32, String, String, String) =
                call("Wifi", "GetIpConfiguration", &(ssid.as_str(),))?;
            json!({ "mode": r.0, "address": r.1, "prefix": r.2, "netmask": r.3, "gateway": r.4, "dns": r.5,
                    "runtime_address": r.6, "runtime_prefix": r.7, "runtime_netmask": r.8, "runtime_gateway": r.9, "runtime_dns": r.10 })
        }
        "bluetooth" => {
            let (present, powered, address, connected, paired): (bool, bool, String, u32, u32) = call("Bluetooth", "GetSnapshot", &())?;
            let devs: Vec<(String, String, String, bool, bool, bool, i32, i32)> = call("Bluetooth", "GetDevices", &()).unwrap_or_default();
            json!({ "present": present, "powered": powered, "address": address, "connected": connected, "paired": paired,
                    "devices": devs.iter().map(|d| json!({ "address": d.0, "name": d.1, "kind": d.2, "paired": d.3,
                        "connected": d.4, "trusted": d.5, "rssi": d.6, "battery": d.7 })).collect::<Vec<_>>() })
        }
        "controllers" => {
            let devs: Vec<(String, String, String, bool, bool, i32, i32, i32)> = call("Controllers", "GetDevices", &())?;
            let asg: Vec<(i32, String, String, bool)> = call("Controllers", "GetAssignments", &()).unwrap_or_default();
            json!({ "devices": devs.iter().map(|d| json!({ "id": d.0, "name": d.1, "kind": d.2, "connected": d.3,
                        "builtin": d.4, "player": d.6, "battery": d.7 })).collect::<Vec<_>>(),
                    "players": asg.iter().map(|a| json!({ "player": a.0, "id": a.1, "name": a.2, "available": a.3 })).collect::<Vec<_>>() })
        }
        "deadzones" => {
            let id = plain(&q("id"), 128)?;
            let (l, r): (i32, i32) = call("Controllers", "GetDeadzones", &(id.as_str(),))?;
            json!({ "left": l, "right": r })
        }
        "lighting" => {
            let s: (bool, String, String, i32, String, u32, String) = call("Lighting", "GetState", &())?;
            json!({ "supported": s.0, "effect": s.1, "color": s.2, "brightness": s.3, "speed": s.4, "signals": s.5, "active_signal": s.6 })
        }
        "rumble" => {
            let (supported, enabled): (bool, bool) = call("Rumble", "GetState", &())?;
            let mode: String = call("Rumble", "GetMode", &())?;
            json!({ "supported": supported, "enabled": enabled, "mode": mode })
        }
        "avatars" => kv(&sock("usersd", &format!("LIST_AVATARS\t{}", token(&q("user"))?))?),
        "games" => {
            let scope = q("scope");
            let ok = scope == "recent" || scope.strip_prefix("system:").or(scope.strip_prefix("collection:")).map(|v| token(v).is_ok()).unwrap_or(false);
            if !ok {
                return Err("scope".into());
            }
            kv(&sock_timeout("libraryd", &format!("GAMES\t{scope}"), Duration::from_secs(8))?)
        }
        "search" => kv(&sock_timeout("libraryd", &format!("SEARCH\t{}", plain(&q("spec"), 512)?), Duration::from_secs(8))?),
        "details" => kv(&sock("libraryd", &format!("DETAILS\t{}", game_id(&q("id"))?))?),
        "game_settings" => kv(&sock("emud", &format!("GAME_SETTINGS\t{}\t{}", game_id(&q("id"))?, token(&q("system"))?))?),
        /* System Settings (GitHub #12): what every game of a system inherits. */
        "system_settings" => kv(&sock("emud", &format!("SYSTEM_SETTINGS\t{}", token(&q("system"))?))?),
        "files" => {
            let p = files::user_path(&q("path")).ok_or("path")?;
            kv(&tool_ok("nuubos-filesctl", &["list", &p])?)
        }
        _ => return Err("topic".into()),
    })
}

/* ----------------------------------------------------------- actions */

/* Something only this page changed: tell the others. */
fn done(topic: &str) -> R {
    changed(topic);
    Ok(json!({ "ok": true }))
}

fn ok() -> R {
    Ok(json!({ "ok": true }))
}

/* Work that ends this daemon or the system: answer first. */
fn later(bin: &str, args: Vec<String>) -> R {
    let bin = svc::bin(bin);
    std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(600));
        let _ = std::process::Command::new("setsid").arg(bin).args(args).spawn();
    });
    ok()
}

fn job(kind: &str, args: &[&str]) -> R {
    let mut cmd = format!("SUBMIT\t{kind}");
    for a in args {
        cmd.push('\t');
        cmd.push_str(&plain(a, 1024)?);
    }
    let out = sock("jobd", &cmd)?;
    svc::reply_ok(&out)?;
    let id = out.split_whitespace().nth(1).unwrap_or("").to_owned();
    Ok(json!({ "ok": true, "job": id }))
}

fn emu_key(k: &str) -> Result<String, String> {
    let fixed = ["boot_screens", "slots", "slot_rotation", "save_sort", "state_sort", "bezels", "crt", "position", "overlay", "overlay_items", "retroarch_menu", "quiet_notifications", "menu_on_sleep", "resume_at_start"];
    if fixed.contains(&k) || (k.starts_with("hotkey_") && token(k).is_ok()) {
        Ok(k.to_owned())
    } else {
        Err("key".into())
    }
}

pub fn action(b: &Value) -> R {
    let op = arg(b, "op");
    let a = |k: &str| arg(b, k);
    match op.as_str() {
        /* Power and system (nuubos-systemd). */
        "power.sleep" => { sock_ok("systemd", "ACTION SLEEP")?; ok() }
        "power.restart" => { sock_ok("systemd", "ACTION RESTART")?; ok() }
        "power.poweroff" => { sock_ok("systemd", "ACTION POWEROFF")?; ok() }
        "system.profile" => { sock_ok("systemd", &format!("SET PROFILE {}", one_of(&a("v"), &["auto", "battery-saver"])?))?; ok() }
        "system.autobattery" => { sock_ok("systemd", &format!("SET AUTO_BATTERY {}", int(&a("v"), 0, 50)?))?; ok() }
        "system.chargelimit" => { sock_ok("systemd", &format!("SET CHARGE_LIMIT {}", int(&a("v"), 80, 100)?))?; ok() }
        "system.sleep" => { sock_ok("systemd", &format!("SET SLEEP {}", int(&a("v"), 0, 240)?))?; ok() }
        "system.hypersleep" => { sock_ok("systemd", &format!("SET HYPERSLEEP {}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        "system.faststartup" => { sock_ok("systemd", &format!("SET FAST_STARTUP {}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        "system.poweronhold" => { sock_ok("systemd", &format!("SET POWER_ON_HOLD {}", one_of(&a("v"), &["128", "512", "1000", "2000"])?))?; ok() }
        "system.powerkeysleep" => { sock_ok("systemd", &format!("SET POWER_KEY_SLEEP {}", one_of(&a("v"), &["0", "1", "2"])?))?; ok() }
        "system.lidwake" => { sock_ok("systemd", &format!("SET LID_WAKE {}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        "system.textsize" => { sock_ok("systemd", &format!("SET TEXT_SIZE {}", one_of(&a("v"), &["0", "1", "2"])?))?; ok() }
        "system.hdmi5v" => { sock_ok("systemd", &format!("SET HDMI_5V {}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        /* The games card (SD2) and the console backup. */
        "storage.eject" => { sock_ok("systemd", "STORAGE SD2 EJECT")?; ok() }
        "storage.use" => { sock_ok("systemd", "STORAGE SD2 USE")?; ok() }
        "storage.backup.enabled" => { sock_ok("systemd", &format!("SET STORAGE BACKUP {}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        "storage.backup.item" => {
            let item = one_of(&a("item"), &["saves", "states", "library", "screenshots", "bios", "covers"])?;
            sock_ok("systemd", &format!("SET STORAGE BACKUP_ITEM {} {}", item, one_of(&a("v"), &["0", "1"])?))?;
            ok()
        }
        "storage.backup.dest" => { sock_ok("systemd", &format!("SET STORAGE BACKUP_DEST {}", one_of(&a("v"), &["sd2", "sd1", "usb"])?))?; ok() }
        "storage.backup" => job("sd2-backup", &[]),
        "storage.prepare" => job("sd2-prepare", &[]),
        "storage.format" => job("sd2-format", &[&token(&a("cid"))?]),

        /* Display (nuubos-displayd). */
        "display.brightness" => { tool_ok("nuubos-displayctl", &["brightness", &int(&a("v"), 1, 100)?.to_string()])?; done("display") }
        "display.temperature" => { tool_ok("nuubos-displayctl", &["temperature", &int(&a("v"), 3500, 7500)?.to_string()])?; done("display") }
        "display.nightlight" => { tool_ok("nuubos-displayctl", &["night-light", &one_of(&a("v"), &["off", "on", "auto"])?])?; done("display") }
        "display.nightlight.strength" => { tool_ok("nuubos-displayctl", &["night-light-strength", &int(&a("v"), 10, 100)?.to_string()])?; done("display") }
        "display.nightlight.schedule" => {
            let hhmm = |v: String| -> Result<String, String> {
                let m = int(&v, 0, 1439)?;
                Ok(format!("{:02}:{:02}", m / 60, m % 60))
            };
            tool_ok("nuubos-displayctl", &["night-light-schedule", &hhmm(a("start"))?, &hhmm(a("end"))?])?;
            done("display")
        }

        /* Audio (nuubos-audiod). */
        "audio.output" => { call0("Audio", "SetOutput", &(one_of(&a("v"), &["auto", "analog", "bluetooth", "usb", "hdmi"])?.as_str(),))?; ok() }
        "audio.volume" => { call0("Audio", "SetVolume", &(int(&a("v"), 0, 100)? as i32,))?; ok() }
        "audio.system" => { sock_ok("audiod", &format!("SYSTEM VOLUME SET {}", int(&a("v"), 0, 100)?))?; done("audio") }
        "audio.apps" => { sock_ok("audiod", &format!("APPLICATIONS VOLUME SET {}", int(&a("v"), 0, 100)?))?; done("audio") }
        "audio.music" => { sock_ok("audiod", &format!("MUSIC VOLUME SET {}", int(&a("v"), 0, 100)?))?; done("audio") }
        "audio.step" => { sock_ok("audiod", &format!("VOLUME STEP SET {}", one_of(&a("v"), &["1", "2", "5", "10"])?))?; done("audio") }
        "audio.musicon" => { sock_ok("audiod", &format!("MUSIC ENABLED SET {}", flag(&a("v"))?))?; done("audio") }
        "audio.nav" => { sock_ok("audiod", &format!("SYSTEM NAVIGATION SET {}", flag(&a("v"))?))?; done("audio") }
        "audio.notify" => { sock_ok("audiod", &format!("SYSTEM NOTIFY SET {}", flag(&a("v"))?))?; done("audio") }
        "audio.musicplay" => { sock_ok("audiod", &format!("MUSIC {}", one_of(&a("v"), &["START", "STOP", "NEXT"])?))?; done("audio") }
        "audio.test" => { sock_ok("audiod", &format!("TEST {}", one_of(&a("v"), &["START", "STOP"])?))?; done("audio") }

        /* Language, time, keyboard. */
        "lang.set" => { sock_ok("localizationd", &format!("SET LANGUAGE {}", one_of(&a("v"), &["en", "it", "fr", "de", "es", "es-419", "pt", "pt-br", "nl", "pl", "cs", "sv", "da", "nb", "fi", "hu", "ro", "tr", "el", "ru", "uk", "id", "vi", "th", "hi", "ja", "zh-cn", "zh-tw", "ko"])?))?; ok() }
        "tz.set" => { sock_ok("regionald", &format!("SET_TIMEZONE\t{}", token(&a("v"))?))?; ok() }
        "time.auto" => { sock_ok("regionald", &format!("SET_AUTOMATIC_TIME\t{}", flag(&a("v"))?))?; ok() }
        "time.set" => {
            let v = a("v");
            let good = v.len() == 16 && v.chars().enumerate().all(|(i, c)| match i { 4 | 7 => c == '-', 10 => c == ' ', 13 => c == ':', _ => c.is_ascii_digit() });
            if !good { return Err("value".into()); }
            sock_ok("regionald", &format!("SET_LOCAL_TIME\t{v}"))?; ok()
        }
        "time.sync" => { svc::reply_ok(&sock_timeout("regionald", "SYNC_NOW", Duration::from_secs(15))?)?; ok() }
        "kbd.set" => { sock_ok("regionald", &format!("SET_KEYBOARD\t{}", token(&a("v"))?))?; ok() }

        /* Users (nuubos-usersd). */
        "user.create" => { sock_ok("usersd", &format!("CREATE\t{}", plain(a("name").trim(), 32)?))?; ok() }
        "user.rename" => { sock_ok("usersd", &format!("SET_NAME\t{}\t{}", token(&a("id"))?, plain(a("name").trim(), 32)?))?; ok() }
        "user.avatar" => { sock_ok("usersd", &format!("SET_AVATAR\t{}\t{}", token(&a("id"))?, plain(&a("spec"), 200)?))?; ok() }
        "user.delete" => { sock_ok("usersd", &format!("DELETE\t{}\tCONFIRM", token(&a("id"))?))?; ok() }
        "user.default" => { sock_ok("usersd", &format!("SET_DEFAULT\t{}", token(&a("id"))?))?; ok() }
        "user.loginmode" => { sock_ok("usersd", &format!("SET_LOGIN_MODE\t{}", one_of(&a("v"), &["select", "default"])?))?; ok() }
        "user.activate" => { sock_ok("usersd", &format!("ACTIVATE\t{}", token(&a("id"))?))?; ok() }

        /* Moods (nuubos-themectl announces the choice to nuubUI). */
        "mood.select" => { tool_ok("nuubos-themectl", &["select", &user()?, &token(&a("id"))?])?; done("themes") }
        "mood.remove" => { tool_ok("nuubos-themectl", &["remove", &token(&a("id"))?])?; done("themes") }
        /* The theme editor (docs/dev/theming.md "Web editor"): the
         * theme.json is compiled, installed and selected for the active
         * user, so the console shows every saved change at once. The
         * compiler's lines come back either way (errors keep the theme as
         * it was). */
        "theme.edit" => {
            let id = token(&a("id"))?;
            let text = a("json");
            if text.len() > 200 * 1024 || serde_json::from_str::<Value>(&text).is_err() {
                return Err("value".into());
            }
            theme_edit(&id, &text)
        }
        /* Duplicate (also how a built-in theme is edited: those stay as
         * shipped): the whole theme folder, pictures, fonts and sounds
         * included, under a new id and name, then built and selected. */
        "theme.duplicate" => {
            let src = token(&a("id"))?;
            let name = plain(a("name").trim(), 40)?;
            if name.is_empty() { return Err("value".into()); }
            theme_duplicate(&src, &name)
        }
        /* The whole theme as one file to share; back as a file of the inbox
         * (uploaded there first); the editor's versions. The reply carries
         * the tool's lines: an older version asks before it replaces. */
        "theme.export" => {
            let r = themectl(&["export", &token(&a("id"))?], None)?;
            let path = r["lines"][0].as_str().and_then(|l| l.strip_prefix("OK ")).unwrap_or("").to_owned();
            Ok(json!({ "ok": r["ok"], "lines": r["lines"], "path": path }))
        }
        "theme.import" => {
            let file = plain(&a("file"), 160)?;
            if !files::valid_name(&file) { return Err("name".into()); }
            let u = svc::active_user();
            let mut args = vec!["import"];
            if a("force") == "1" { args.push("--force"); }
            args.extend([file.as_str(), u.as_str()]);
            themes_changed(themectl(&args, None)?)
        }
        "theme.version_save" => {
            let name = plain(a("name").trim(), 60)?;
            if name.is_empty() { return Err("value".into()); }
            themectl(&["version-save", &token(&a("id"))?, &name], None)
        }
        "theme.version_restore" => {
            let u = svc::active_user();
            themes_changed(themectl(&["version-restore", &token(&a("id"))?, &token(&a("stamp"))?, &u], None)?)
        }
        "theme.version_remove" => themectl(&["version-remove", &token(&a("id"))?, &token(&a("stamp"))?], None),

        /* Theme Studio's live view (theming.md "Theme Studio, live"): a
         * menu button pressed from the page (inputd TAP, routed like the
         * real one), and the screen as shown with the map of its themeable
         * parts (nuubUI writes it on "studio-map" in its control FIFO). */
        "studio.key" => {
            let k = one_of(&a("key"), &[
                "menu_up", "menu_down", "menu_left", "menu_right", "menu_confirm", "menu_back",
                "face_north", "face_west", "select", "page_prev", "page_next", "tab_prev", "tab_next",
                "quick_menu", "settings",
            ])?;
            sock_ok("inputd", &format!("TAP {k}"))?;
            ok()
        }
        "studio.view" => studio_view(),

        /* Remote services and the device credential. */
        "remote.set" => {
            let s = one_of(&a("svc"), &["ssh", "smb", "web"])?;
            let v = flag(&a("v"))?;
            if s == "web" && v == "0" {
                /* Turning the Web administration off ends this page. */
                return later("nuubos-remotectl", vec!["set".into(), "web".into(), "0".into()]);
            }
            tool_ok("nuubos-remotectl", &["set", &s, v])?;
            done("remote")
        }
        "remote.regenerate" => { tool_ok("nuubos-remotectl", &["credential", "regenerate"])?; done("remote") }
        /* The key line goes on stdin; nuubos-remotectl checks it. */
        "ssh.key.add" => {
            let key = plain(a("key").trim(), 8192)?;
            tool(&svc::bin("nuubos-remotectl"), &["keys", "add"], Some(&format!("{key}\n"))).map_err(|e| format!("sshkey-{e}"))?;
            done("ssh_keys")
        }
        "ssh.key.remove" => {
            tool_ok("nuubos-remotectl", &["keys", "remove", &token(&a("id"))?]).map_err(|e| format!("sshkey-{e}"))?;
            done("ssh_keys")
        }

        /* Syncthing (per user). */
        "sync.enable" => { sock_ok("syncd", if flag(&a("v"))? == "1" { "ENABLE" } else { "DISABLE" })?; done("sync") }
        "sync.folder" => {
            let kind = one_of(&a("kind"), &["saves", "states", "screenshots", "library", "history", "roms", "roms-sd2"])?;
            sock_ok("syncd", &format!("FOLDER\t{kind}\t{}", flag(&a("v"))?))?;
            done("sync")
        }
        "sync.internet" => { sock_ok("syncd", &format!("INTERNET\t{}", flag(&a("v"))?))?; done("sync") }
        "sync.relays" => { sock_ok("syncd", &format!("RELAYS\t{}", flag(&a("v"))?))?; done("sync") }
        "sync.wait_wake" => { sock_ok("syncd", &format!("WAIT_WAKE\t{}", flag(&a("v"))?))?; done("sync") }
        /* Adding a device reconfigures Syncthing: a longer wait. */
        "sync.add" => {
            svc::reply_ok(&sock_timeout("syncd", &format!("ADD\t{}", token(&a("device"))?), Duration::from_secs(30))?)?;
            done("sync")
        }
        "sync.ignore" => {
            svc::reply_ok(&sock_timeout("syncd", &format!("IGNORE\t{}", token(&a("device"))?), Duration::from_secs(30))?)?;
            done("sync")
        }
        "sync.remove" => {
            svc::reply_ok(&sock_timeout("syncd", &format!("REMOVE\t{}", token(&a("device"))?), Duration::from_secs(30))?)?;
            done("sync")
        }
        /* An existing folder of the user's other devices for saves, states
         * screenshots or a ROM folder ("" = nuubOS's own); USE takes an
         * offered one. */
        "sync.folder_id" => {
            let kind = one_of(&a("kind"), &["saves", "states", "screenshots", "roms", "roms-sd2"])?;
            let id = plain(a("id").trim(), 199)?;
            let id = if id.is_empty() { "-".to_owned() } else { id };
            svc::reply_ok(&sock_timeout("syncd", &format!("FOLDER_ID\t{kind}\t{id}"), Duration::from_secs(30))?)?;
            done("sync")
        }
        "sync.use" => {
            let kind = one_of(&a("kind"), &["saves", "states", "screenshots", "roms", "roms-sd2"])?;
            let folder = plain(&a("folder"), 199)?;
            svc::reply_ok(&sock_timeout("syncd", &format!("USE\t{folder}\t{kind}"), Duration::from_secs(30))?)?;
            done("sync")
        }
        /* A folder of the user's choice (syncd checks the place). */
        "sync.extra" => {
            let place = plain(&a("place"), 259)?;
            let id = plain(a("id").trim(), 199)?;
            let line = if flag(&a("v"))? == "0" { format!("EXTRA_REMOVE\t{place}") }
                else if id.is_empty() { format!("EXTRA_ADD\t{place}") }
                else { format!("EXTRA_ADD\t{place}\t{id}") };
            svc::reply_ok(&sock_timeout("syncd", &line, Duration::from_secs(30))?)?;
            done("sync")
        }
        "sync.decline" => {
            let folder = plain(&a("folder"), 199)?;
            svc::reply_ok(&sock_timeout("syncd", &format!("DECLINE\t{folder}"), Duration::from_secs(30))?)?;
            done("sync")
        }

        /* Tailscale (nuubos-tsd): download, on/off, sign in/out. */
        "ts.install" | "ts.check" | "ts.cancel" | "ts.remove" | "ts.enable" | "ts.disable" | "ts.login" | "ts.logout" => {
            let cmd = op[3..].to_ascii_uppercase();
            svc::reply_ok(&sock_timeout("tsd", &cmd, Duration::from_secs(30))?)?;
            done("tailscale")
        }

        /* ZeroTier (nuubos-ztd, GitHub #63): on/off, join/leave a network. */
        "zt.enable" | "zt.disable" => {
            let cmd = op[3..].to_ascii_uppercase();
            svc::reply_ok(&sock_timeout("ztd", &cmd, Duration::from_secs(20))?)?;
            done("zerotier")
        }
        "zt.join" | "zt.leave" => {
            let id = a("network").trim().to_ascii_lowercase();
            if id.len() != 16 || !id.chars().all(|c| c.is_ascii_hexdigit()) {
                return Err("value".into());
            }
            let cmd = if op == "zt.join" { "JOIN" } else { "LEAVE" };
            svc::reply_ok(&sock_timeout("ztd", &format!("{cmd} {id}"), Duration::from_secs(20))?)?;
            done("zerotier")
        }

        /* Wi-Fi (org.nuubOS.Wifi1). */
        "wifi.enable" => { call0("Wifi", "SetEnabled", &(flag(&a("v"))? == "1",))?; ok() }
        "wifi.scan" => { call0("Wifi", if flag(&a("v"))? == "1" { "StartScanSession" } else { "StopScanSession" }, &())?; ok() }
        "wifi.connect" => {
            let ssid = plain(&a("ssid"), 32)?;
            let pw = plain(&a("password"), 64)?;
            call0("Wifi", "Connect", &(ssid.as_str(), pw.as_str(), flag(&a("hidden")).unwrap_or("0") == "1"))?; ok()
        }
        "wifi.disconnect" => { call0("Wifi", "Disconnect", &())?; ok() }
        "wifi.forget" => { call0("Wifi", "Forget", &(plain(&a("ssid"), 32)?.as_str(),))?; ok() }
        "wifi.wps" => { call0("Wifi", "StartWps", &(plain(&a("ssid"), 32)?.as_str(),))?; ok() }
        "wifi.wpscancel" => { call0("Wifi", "CancelWps", &())?; ok() }
        "wifi.ip" => {
            let mode = one_of(&a("mode"), &["dhcp", "manual"])?;
            call0("Wifi", "SetIpConfiguration", &(plain(&a("ssid"), 32)?.as_str(), mode.as_str(), plain(&a("address"), 15)?.as_str(),
                int(&a("prefix"), 0, 32).unwrap_or(24) as u32, plain(&a("gateway"), 15)?.as_str(), plain(&a("dns"), 128)?.as_str()))?;
            ok()
        }

        /* Bluetooth (org.nuubOS.Bluetooth1). */
        "bt.enable" => { call0("Bluetooth", "SetEnabled", &(flag(&a("v"))? == "1",))?; ok() }
        "bt.discover" => { call0("Bluetooth", if flag(&a("v"))? == "1" { "StartDiscoverySession" } else { "StopDiscoverySession" }, &())?; ok() }
        "bt.pair" => { call0("Bluetooth", "PairAndConnect", &(token(&a("address"))?.as_str(),))?; ok() }
        "bt.pin" => { call0("Bluetooth", "PairWithPin", &(token(&a("address"))?.as_str(), plain(&a("pin"), 16)?.as_str()))?; ok() }
        "bt.connect" => { call0("Bluetooth", "Connect", &(token(&a("address"))?.as_str(),))?; ok() }
        "bt.disconnect" => { call0("Bluetooth", "Disconnect", &(token(&a("address"))?.as_str(),))?; ok() }
        "bt.forget" => { call0("Bluetooth", "Forget", &(token(&a("address"))?.as_str(),))?; ok() }

        /* Controllers, rumble, lighting. */
        "ctl.assign" => {
            call0("Controllers", "SetPlayerPreference", &(int(&a("player"), 1, 8)? as i32, plain(&a("id"), 128)?.as_str(), plain(&a("name"), 128)?.as_str()))?; ok()
        }
        "ctl.deadzone" => {
            call0("Controllers", "SetDeadzone", &(plain(&a("id"), 128)?.as_str(), one_of(&a("stick"), &["left", "right"])?.as_str(), int(&a("v"), 0, 50)? as i32))?;
            done("controllers")
        }
        "ctl.resetmapping" => { call0("Controllers", "ResetMapping", &(plain(&a("id"), 128)?.as_str(),))?; done("controllers") }
        "rumble.enable" => { call0("Rumble", "SetEnabled", &(flag(&a("v"))? == "1",))?; ok() }
        "rumble.mode" => { call0("Rumble", "SetMode", &(one_of(&a("v"), &["off", "light", "strong"])?,))?; ok() }
        "rumble.test" => { call0("Rumble", "Test", &())?; ok() }
        "light.effect" => { call0("Lighting", "SetEffect", &(token(&a("v"))?.as_str(),))?; ok() }
        "light.color" => { call0("Lighting", "SetColor", &(token(&a("v"))?.as_str(),))?; ok() }
        "light.brightness" => { call0("Lighting", "SetBrightness", &(int(&a("v"), 0, 100)? as i32,))?; ok() }
        "light.speed" => { call0("Lighting", "SetSpeed", &(one_of(&a("v"), &["slow", "normal", "fast"])?.as_str(),))?; ok() }
        "light.signal" => { call0("Lighting", "SetSignal", &(token(&a("category"))?.as_str(), flag(&a("v"))? == "1"))?; ok() }

        /* Emulation (nuubos-emud). */
        "emu.set" => { sock_ok("emud", &format!("SET\t{}\t{}", emu_key(&a("key"))?, plain(&a("value"), 256)?))?; done("emu_settings") }
        "emu.quit" => { sock_ok("emud", "QUIT")?; ok() }
        "game.set" => {
            sock_ok("emud", &format!("GAME_SET\t{}\t{}\t{}\t{}", game_id(&a("id"))?, token(&a("system"))?,
                settings_key(&a("key"))?, plain(&a("value"), 128)?))?;
            ok()
        }
        "game.reset" => { sock_ok("emud", &format!("GAME_RESET\t{}", game_id(&a("id"))?))?; ok() }
        "system.set" => {
            sock_ok("emud", &format!("SYSTEM_SET\t{}\t{}\t{}", token(&a("system"))?,
                settings_key(&a("key"))?, plain(&a("value"), 128)?))?;
            ok()
        }
        "system.reset" => { sock_ok("emud", &format!("SYSTEM_RESET\t{}", token(&a("system"))?))?; ok() }
        "system.reset_games" => { sock_ok("emud", &format!("SYSTEM_RESET_GAMES\t{}", token(&a("system"))?))?; ok() }

        /* RetroAchievements and metadata. Passwords go on stdin. */
        "ra.login" => {
            tool(&svc::bin("nuubos-achievementsctl"), &["login", &user()?, &plain(a("name").trim(), 64)?], Some(&plain(&a("password"), 256)?))?;
            done("ra")
        }
        "ra.logout" => { tool_ok("nuubos-achievementsctl", &["logout", &user()?])?; done("ra") }
        "ra.set" => { tool_ok("nuubos-achievementsctl", &["set", &user()?, &one_of(&a("key"), &["enabled", "hardcore", "offline"])?, flag(&a("v"))?])?; done("ra") }
        "scraper.provider" => { tool_ok("nuubos-scraper", &["provider", "set", &one_of(&a("v"), &["screenscraper", "thegamesdb", "libretro"])?])?; done("scraper") }
        "scraper.region" => { tool_ok("nuubos-scraper", &["region", "set", &one_of(&a("v"), &["auto", "us", "eu", "jp", "wor"])?])?; done("scraper") }
        "scraper.account" => {
            tool(&svc::bin("nuubos-scraper"), &["account", "set", &plain(a("name").trim(), 64)?], Some(&plain(&a("password"), 256)?))?;
            done("scraper")
        }
        "scraper.signout" => { tool_ok("nuubos-scraper", &["account", "clear"])?; done("scraper") }
        "scraper.apikey" => {
            let key = plain(a("key").trim(), 256)?;
            if key.is_empty() { tool_ok("nuubos-scraper", &["apikey", "clear"])?; } else { tool(&svc::bin("nuubos-scraper"), &["apikey", "set"], Some(&key))?; }
            done("scraper")
        }
        "scraper.bulk" => {
            let scope = a("scope");
            let good = ["all", "lang", "missing", "reset"].contains(&scope.as_str())
                || scope.strip_prefix("missing:").map(|n| int(n, 1, 100_000_000).is_ok()).unwrap_or(false)
                || scope.strip_prefix("system:").map(|s| token(s).is_ok()).unwrap_or(false);
            if !good { return Err("scope".into()); }
            job("scrape-bulk", &[&scope])
        }
        "scraper.game" => {
            let id = game_id(&a("id"))?;
            match a("mode").as_str() {
                "" => job("scrape-game", &[&id]),
                m => job("scrape-game", &[&id, &one_of(m, &["force", "fill"])?]),
            }
        }
        "scraper.search" => { tool(&svc::bin("nuubos-scraper"), &["search", &game_id(&a("id"))?], Some(&plain(a("name").trim(), 128)?))?; ok() }
        "scraper.match" => { tool_ok("nuubos-scraper", &[&one_of(&a("v"), &["accept", "reject", "clear"])?, &game_id(&a("id"))?])?; ok() }

        /* Library (nuubos-libraryd). */
        "lib.scan" => { sock_ok("libraryd", "SCAN")?; ok() }
        "lib.unavailable" => { sock_ok("libraryd", &format!("SHOW_UNAVAILABLE\t{}", flag(&a("v"))?))?; ok() }
        "lib.wrap" => { sock_ok("libraryd", &format!("WRAP_ROWS\t{}", flag(&a("v"))?))?; ok() }
        "lib.variants" => { sock_ok("libraryd", &format!("SEPARATE_VARIANTS\t{}", flag(&a("v"))?))?; ok() }
        "lib.view" => { sock_ok("libraryd", &format!("GAME_VIEW\t{}", one_of(&a("v"), &["0", "1"])?))?; ok() }
        "lib.delete" => { sock_ok("libraryd", &format!("DELETE\t{}\tCONFIRM", game_id(&a("id"))?))?; ok() }
        "lib.statsreset" => { sock_ok("libraryd", &format!("STATS_RESET\t{}", game_id(&a("id"))?))?; ok() }
        "coll.create" => { sock_ok("libraryd", &format!("COLLECTION_CREATE\t{}", plain(a("name").trim(), 64)?))?; ok() }
        "coll.rename" => { sock_ok("libraryd", &format!("COLLECTION_RENAME\t{}\t{}", token(&a("id"))?, plain(a("name").trim(), 64)?))?; ok() }
        "coll.delete" => { sock_ok("libraryd", &format!("COLLECTION_DELETE\t{}", token(&a("id"))?))?; ok() }
        "coll.add" => { sock_ok("libraryd", &format!("COLLECTION_ADD\t{}\t{}", token(&a("id"))?, game_id(&a("game"))?))?; ok() }
        "coll.remove" => { sock_ok("libraryd", &format!("COLLECTION_REMOVE\t{}\t{}", token(&a("id"))?, game_id(&a("game"))?))?; ok() }

        /* Background jobs. */
        "job.cancel" => { sock_ok("jobd", &format!("CANCEL\t{}", int(&a("id"), 1, i64::MAX)?))?; ok() }
        "job.retry" => { sock_ok("jobd", &format!("RETRY\t{}", int(&a("id"), 1, i64::MAX)?))?; ok() }
        "diag.bundle" => job("support-bundle", &[]),

        /* Software update and recovery. */
        "update.check" => { tool_ok("nuubos-updatectl", &["check"])?; done("update") }
        "update.download" => job("update-download", &[]),
        "update.channel" => { tool_ok("nuubos-updatectl", &["channel", &one_of(&a("v"), &["stable", "rc", "nightly"])?])?; done("update") }
        "update.auto" => { tool_ok("nuubos-updatectl", &["auto", if one_of(&a("v"), &["0", "1"])? == "1" { "on" } else { "off" }])?; done("update") }
        "update.install" => job("update-install", &[]),
        "rec.repair" => { tool_ok("nuubos-recoveryctl", &["repair"])?; ok() }
        "rec.resetuser" => later("nuubos-recoveryctl", vec!["reset-user".into(), user()?]),
        "rec.factory" => later("nuubos-recoveryctl", vec!["factory-reset".into(), one_of(&a("v"), &["settings", "userdata"])?]),

        /* Files (nuubos-filesctl; copy and move are jobs). */
        "files.mkdir" => {
            let dir = files::user_path(&a("dir")).ok_or("path")?;
            let name = a("name");
            if !files::valid_name(&name) { return Err("name".into()); }
            tool_ok("nuubos-filesctl", &["mkdir", &format!("{dir}/{name}")])?; ok()
        }
        "files.rename" => {
            let name = a("name");
            if !files::valid_name(&name) { return Err("name".into()); }
            tool_ok("nuubos-filesctl", &["rename", &files::user_path(&a("path")).ok_or("path")?, &name])?; ok()
        }
        "files.delete" => { tool_ok("nuubos-filesctl", &["delete", &files::user_path(&a("path")).ok_or("path")?])?; ok() }
        "files.copy" | "files.move" => {
            let src = files::user_path(&a("path")).ok_or("path")?;
            let dst = files::user_path(&a("dir")).ok_or("path")?;
            job(if op == "files.copy" { "file-copy" } else { "file-move" }, &[&src, &dst])
        }
        "media.eject" => { tool_ok("nuubos-mediactl", &["eject", &plain(&a("name"), 64)?])?; ok() }
        "share.add" => {
            let name = token(&a("name"))?;
            let addr = plain(&a("address"), 256)?;
            if !addr.starts_with("//") { return Err("address".into()); }
            let u = plain(&a("user"), 64)?;
            let mut args = vec!["add", name.as_str(), addr.as_str()];
            if !u.is_empty() { args.push(u.as_str()); }
            tool(&svc::bin("nuubos-sharesctl"), &args, Some(&plain(&a("password"), 128)?))?;
            done("shares")
        }
        "share.mount" | "share.umount" | "share.remove" => {
            tool_ok("nuubos-sharesctl", &[op.trim_start_matches("share."), &token(&a("name"))?])?;
            done("shares")
        }

        _ => Err("op".into()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn checks() {
        assert!(token("Europe/Rome").is_ok());
        assert!(token("../etc").is_err());
        assert!(token("a\tb").is_err());
        assert!(plain("Mario\nWorld", 64).is_err());
        assert!(game_id("0123456789abcdef").is_ok());
        assert!(game_id("0123456789abcdeg").is_err());
        assert_eq!(int("42", 0, 50).unwrap(), 42);
        assert!(int("51", 0, 50).is_err());
        assert!(emu_key("hotkey_quit").is_ok());
        assert!(emu_key("core_path").is_err());
        assert_eq!(catalog_lang("it"), "it");
        assert_eq!(catalog_lang("pt-br"), "pt-br");
        assert_eq!(catalog_lang("es-419"), "es-419");
        assert_eq!(catalog_lang("zh-cn"), "zh-cn");
        assert_eq!(catalog_lang("../x"), "en");
        assert_eq!(catalog_lang("zh-cn/../../x"), "en");
        assert_eq!(catalog_lang("ITA"), "en");
    }

    #[test]
    fn unknown_op() {
        assert_eq!(action(&json!({ "op": "rm -rf" })).unwrap_err(), "op");
        assert_eq!(action(&json!({ "op": "system.sleep", "v": "1000" })).unwrap_err(), "value");
        assert_eq!(action(&json!({ "op": "system.hypersleep", "v": "2" })).unwrap_err(), "value");
    }
}

/* ------------------------------------------------------- theme studio */

pub fn studio_dir() -> String {
    format!("{}/studio", svc::run_dir())
}

/* nuubos-themectl edit: the theme.json is compiled, installed and selected
 * for the active user; the compiler's lines come back either way. */
fn theme_edit(id: &str, text: &str) -> R {
    let u = svc::active_user();
    themes_changed(themectl(&["edit", id, &u], Some(text))?)
}

/* One nuubos-themectl call: whether it did it, and what it said. */
fn themectl(args: &[&str], input: Option<&str>) -> R {
    use std::process::Stdio;
    let mut c = std::process::Command::new(svc::bin("nuubos-themectl"));
    c.args(args).stdin(if input.is_some() { Stdio::piped() } else { Stdio::null() })
        .stdout(Stdio::piped()).stderr(Stdio::null());
    let mut child = c.spawn().map_err(|_| "tool".to_owned())?;
    if let (Some(text), Some(mut w)) = (input, child.stdin.take()) {
        use std::io::Write;
        let _ = w.write_all(text.as_bytes());
    }
    let out = child.wait_with_output().map_err(|_| "tool".to_owned())?;
    let lines: Vec<String> = String::from_utf8_lossy(&out.stdout).lines().map(str::to_owned).collect();
    Ok(json!({ "ok": out.status.success(), "lines": lines }))
}

fn themes_changed(r: Value) -> R {
    if r["ok"] == json!(true) {
        changed("themes");
    }
    Ok(r)
}

/* A free theme id from a name: lowercase letters, digits and dashes. */
fn theme_id_from(name: &str, taken: &dyn Fn(&str) -> bool) -> String {
    let mut base = String::new();
    for c in name.to_lowercase().chars() {
        if c.is_ascii_alphanumeric() { base.push(c) } else if !base.ends_with('-') && !base.is_empty() { base.push('-') }
    }
    let mut base: String = base.trim_end_matches('-').chars().take(28).collect();
    if base.is_empty() { base = "my-theme".into(); }
    if !taken(&base) { return base; }
    (2..1000).map(|n| format!("{base}-{n}")).find(|i| !taken(i)).unwrap_or(base)
}

fn copy_tree(from: &std::path::Path, to: &std::path::Path, top: bool) -> std::io::Result<()> {
    std::fs::create_dir_all(to)?;
    for e in std::fs::read_dir(from)? {
        let e = e?;
        let n = e.file_name();
        /* Build output and the shipped gallery pictures are not sources. */
        if top && (n == "compiled" || n == "previews" || n == "theme.json") { continue; }
        let t = e.file_type()?;
        if t.is_dir() { copy_tree(&e.path(), &to.join(&n), false)?; }
        else if t.is_file() { std::fs::copy(e.path(), to.join(&n))?; }
    }
    Ok(())
}

fn theme_duplicate(src: &str, name: &str) -> R {
    let list = svc::kv(&svc::tool_ok("nuubos-themectl", &["list"])?);
    /* kv: one theme is a row, several are a list of rows. */
    let strs = |r: &Value| -> Vec<String> { r.as_array().map(|f| f.iter().map(|x| x.as_str().unwrap_or("").to_owned()).collect()).unwrap_or_default() };
    let rows: Vec<Vec<String>> = match list["theme"].as_array() {
        Some(a) if a.first().is_some_and(Value::is_string) => vec![strs(&list["theme"])],
        Some(a) => a.iter().map(strs).collect(),
        None => vec![],
    };
    let Some(row) = rows.iter().find(|r| r.first().map(String::as_str) == Some(src)) else { return Err("theme".into()) };
    let r = crate::root();
    let edits = format!("{r}/userdata/themes-edit");
    let taken = |i: &str| rows.iter().any(|r| r[0] == i) || std::path::Path::new(&format!("{edits}/{i}")).exists();
    let id = theme_id_from(name, &taken);
    let text = svc::tool_ok("nuubos-themectl", &["source", src])?;
    let mut j: Value = serde_json::from_str(&text).map_err(|_| "value".to_owned())?;
    j["id"] = json!(id);
    j["name"] = json!(name);
    /* The folder with the theme's files: the editor's copy, else as installed. */
    let from = [format!("{edits}/{src}"), row.get(5).cloned().unwrap_or_default()]
        .into_iter().find(|d| !d.is_empty() && std::path::Path::new(d).is_dir()).ok_or("theme")?;
    let to = std::path::PathBuf::from(format!("{edits}/{id}"));
    if copy_tree(std::path::Path::new(&from), &to, true).is_err() {
        let _ = std::fs::remove_dir_all(&to);
        return Err("storage".into());
    }
    let out = theme_edit(&id, &serde_json::to_string_pretty(&j).unwrap_or_default())?;
    if out["ok"] != json!(true) {
        let _ = std::fs::remove_dir_all(&to);
        return Ok(out);
    }
    Ok(json!({ "ok": true, "id": id }))
}

fn studio_view() -> R {
    use std::io::Write;
    let dir = studio_dir();
    let _ = std::fs::create_dir_all(&dir);
    let map_path = format!("{dir}/map.json");
    let before = std::fs::metadata(&map_path).and_then(|m| m.modified()).ok();
    /* Non-blocking: without nuubUI reading its FIFO there is no map. */
    let fifo = std::fs::OpenOptions::new()
        .write(true)
        .custom_flags(libc_nonblock())
        .open(format!("{}/ui-control", svc::run_dir()));
    let asked = match fifo {
        Ok(mut f) => f.write_all(b"studio-map\n").is_ok(),
        Err(_) => false,
    };
    let mut map = Value::Null;
    if asked {
        for _ in 0..40 {
            std::thread::sleep(Duration::from_millis(25));
            let now = std::fs::metadata(&map_path).and_then(|m| m.modified()).ok();
            if now.is_some() && now != before {
                break;
            }
        }
        if let Ok(text) = std::fs::read_to_string(&map_path) {
            map = serde_json::from_str(&text).unwrap_or(Value::Null);
        }
    }
    let shot = svc::tool(&svc::bin("nuubos-screenshot"), &["--quiet", &dir], None)?;
    let shot = shot.lines().next().unwrap_or("").trim().to_owned();
    if shot.is_empty() {
        return Err("screenshot".into());
    }
    std::fs::rename(&shot, format!("{dir}/shot.png")).map_err(|_| "screenshot".to_owned())?;
    let stamp = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0);
    Ok(json!({ "ok": true, "map": map, "stamp": stamp }))
}

fn libc_nonblock() -> i32 {
    /* O_NONBLOCK on Linux (aarch64 and x86_64 alike). */
    0o4000
}
