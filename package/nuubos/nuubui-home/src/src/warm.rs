//! Warm start (minimal stack prototype, NUUBOS_UI_WARM=<folder>): the last
//! block each service sent is kept on the card, and Home starts from those
//! blocks instead of waiting for the services. The live ones replace them as
//! the services come up.

use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::{Mutex, OnceLock};

fn folder() -> Option<&'static PathBuf> {
    static FOLDER: OnceLock<Option<PathBuf>> = OnceLock::new();
    FOLDER.get_or_init(|| std::env::var_os("NUUBOS_UI_WARM").map(PathBuf::from)).as_ref()
}

pub fn on() -> bool { folder().is_some() }

/* Written only when it changed; called from the listener threads. */
pub fn save(name: &'static str, block: &str) {
    static LAST: OnceLock<Mutex<HashMap<&'static str, String>>> = OnceLock::new();
    let Some(folder) = folder() else { return };
    let mut last = LAST.get_or_init(Default::default).lock().unwrap();
    if last.get(name).map(|b| b == block).unwrap_or(false) { return; }
    if keep(folder, name, block) { last.insert(name, block.to_owned()); }
}

fn keep(folder: &std::path::Path, name: &str, block: &str) -> bool {
    let tmp = folder.join(format!("{name}.tmp"));
    std::fs::read_to_string(folder.join(name)).map(|b| b == block).unwrap_or(false)
        || (std::fs::create_dir_all(folder).is_ok() && std::fs::write(&tmp, block).is_ok()
            && std::fs::rename(&tmp, folder.join(name)).is_ok())
}

/* Who is signed in now (S03nuubos-state writes it before Home starts): the
 * kept blocks are of the last session, which may have been someone else's. */
pub fn signed_in() -> String {
    std::fs::read_to_string("/run/nuubos/user/active").unwrap_or_default().trim().to_owned()
}

/* The user of the kept block `last`, corrected; true: to be chosen. */
pub fn user(last: &str, users: &[&str]) -> (String, bool) { user_of(&signed_in(), last, users) }

fn user_of(now: &str, last: &str, users: &[&str]) -> (String, bool) {
    if users.contains(&now) { return (now.to_owned(), false); }
    /* Nobody yet, or a user the kept list does not know. */
    if now.is_empty() && users.len() == 1 { return (last.to_owned(), false); }
    (String::new(), now.is_empty() && users.len() > 1)
}

/* Home is up before the services (S05nuubos-ui-first): what needs one waits
 * until it answers. "booting" goes away while the last services are still
 * coming up (S47/S49 start in the background), so a few seconds more after it.
 * Not on the UI's thread. */
pub fn wait_for(socket: &str) {
    use std::time::Duration;
    let booting = || std::path::Path::new("/run/nuubos/booting").exists();
    wait_answer(socket, booting, Duration::from_secs(20), Duration::from_secs(5));
}

fn wait_answer(socket: &str, booting: impl Fn() -> bool, most: std::time::Duration, after: std::time::Duration) -> bool {
    use std::time::Instant;
    let start = Instant::now();
    let mut end = start + after;
    loop {
        if std::os::unix::net::UnixStream::connect(socket).is_ok() { return true; }
        let now = Instant::now();
        if booting() { end = now + after; }
        if now >= end || now >= start + most { return false; }
        std::thread::sleep(std::time::Duration::from_millis(50));
    }
}

/* The SD2 card is still being checked (a FAT32 card pulled out in use takes
 * seconds) or was not looked at yet: a game on it, or any game with saves on
 * it, waits under its loading screen instead of being refused. Not on the
 * UI's thread. */
pub fn wait_for_card(on_card: bool) {
    let read = |f: &str| std::fs::read_to_string(format!("/run/nuubos/storage/{f}")).unwrap_or_default();
    let booting = || std::path::Path::new("/run/nuubos/booting").exists();
    let end = std::time::Instant::now() + std::time::Duration::from_secs(60);
    while card_awaited(on_card, &read("sd2.status"), &read("data.status"), booting()) && std::time::Instant::now() < end {
        std::thread::sleep(std::time::Duration::from_millis(100));
    }
}

fn card_awaited(on_card: bool, sd2: &str, data: &str, booting: bool) -> bool {
    let line = |l: &str| sd2.lines().chain(data.lines()).any(|x| x == l);
    let saves = data.lines().any(|l| l.strip_prefix("DATA_ON=").is_some_and(|v| !v.is_empty()));
    if !on_card && !saves { return false; }
    if sd2.is_empty() { return booting; }
    /* Ready: the folders of the saves follow a moment later. */
    line("SD2_STATE=checking") || (saves && booting && line("SD2_STATE=ready") && line("DATA_STATE=offline"))
}

/* Home starts while USERDATA is still being checked and mounted: to be
 * called before anything of it is read (covers, a theme the user installed),
 * and only then: what Home keeps on STATE and what comes with the system do
 * not wait. Until S50 at most: without the card Home comes up as it can. */
pub fn reach(path: &str) {
    if on_userdata(path) { storage(); }
}

fn on_userdata(path: &str) -> bool {
    ["/userdata/", "/run/nuubos/userdata/", "/run/nuubos/storage/", "/media/"].iter().any(|r| path.starts_with(r))
}

pub fn storage() {
    let there = |f: &str| std::path::Path::new("/run/nuubos").join(f).exists();
    while there("booting") && !there("storage/ready") { std::thread::sleep(std::time::Duration::from_millis(5)); }
}

#[cfg(test)]
mod tests {
    use super::{avatar_of, card_awaited, keep_avatar_in, library_of, on_userdata, start_files, theme_of, user_of, wait_answer};
    #[test]
    fn a_launch_waits_for_the_games_card() {
        let (checking, ready) = ("SD2_SLOT=1\nSD2_STATE=checking\n", "SD2_SLOT=1\nSD2_STATE=ready\n");
        let (none, away, here) = ("DATA_ON=\nDATA_STATE=none\n", "DATA_ON=saves\nDATA_STATE=offline\n", "DATA_ON=saves\nDATA_STATE=online\n");
        assert!(card_awaited(true, checking, none, false) && !card_awaited(false, checking, none, true));
        assert!(card_awaited(false, checking, away, false), "its saves are on the card");
        assert!(card_awaited(true, "", "", true) && !card_awaited(true, "", "", false));
        assert!(card_awaited(false, ready, away, true) && !card_awaited(false, ready, here, true));
        /* Another card, or none: told at once. */
        assert!(!card_awaited(true, ready, away, false) && !card_awaited(true, "SD2_STATE=empty\n", away, true));
    }
    /* A game opened right after the start was refused: its service came up a
     * moment after "booting" was gone. */
    #[test]
    fn a_launch_waits_for_its_service() {
        use std::{os::unix::net::UnixListener, thread, time::{Duration, Instant}};
        let ms = Duration::from_millis;
        let path = std::env::temp_dir().join(format!("nuubos-wait-{}", std::process::id()));
        let socket = path.to_str().unwrap().to_owned();
        let _ = std::fs::remove_file(&path);
        assert!(!wait_answer(&socket, || false, ms(2000), ms(100)), "never there: told after a moment");
        let start = Instant::now();
        assert!(!wait_answer(&socket, || true, ms(300), ms(100)) && start.elapsed() >= ms(300), "the longest wait");
        /* Left behind by a service that is gone: the file alone is not enough. */
        drop(UnixListener::bind(&path).unwrap());
        assert!(path.exists() && !wait_answer(&socket, || false, ms(2000), ms(100)));
        std::fs::remove_file(&path).unwrap();
        let late = { let path = path.clone(); thread::spawn(move || { thread::sleep(ms(300)); UnixListener::bind(path).unwrap() }) };
        assert!(wait_answer(&socket, || false, ms(5000), ms(3000)), "after the start, still coming up");
        drop(late.join().unwrap());
        let _ = std::fs::remove_file(&path);
    }
    #[test]
    fn what_waits_for_the_card() {
        assert!(on_userdata("/userdata/themes/a/compiled/tokens.conf") && on_userdata("/media/sd2/x.png"));
        assert!(!on_userdata("/usr/share/nuubos/themes/a/theme.conf") && !on_userdata("/state/users/a.png") && !on_userdata(""));
    }
    #[test]
    fn what_a_start_reads() {
        let kept = |n: &str| match n {
            "localization" => "language=it\n",
            "users" => "count=2\nuser=a\tA\tb\t/usr/share/nuubos/avatars/1.png\t1\t0\nuser=b\tB\tc\t/userdata/x.png\t0\t0\nuser=c\tC\tc\t\t0\t0\n",
            "theme-a" => "tokens=/usr/share/nuubos/themes/j/compiled/tokens-snow.conf\nname=J\n",
            _ => "",
        }.to_owned();
        assert_eq!(start_files("a", &kept), ["/usr/share/nuubos/i18n/en.lang", "/usr/share/nuubos/i18n/it.lang",
            "/usr/share/nuubos/avatars/1.png", "/usr/share/nuubos/themes/j/compiled", "/usr/share/nuubos/themes/j/img"]);
        assert_eq!(start_files("", &|_| String::new()), ["/usr/share/nuubos/i18n/en.lang"]);
    }
    #[test]
    fn the_kept_theme() {
        assert_eq!(theme_of("tokens=/t/x.conf\nname=A = B\n"), Some(("/t/x.conf".into(), "A = B".into())));
        assert_eq!(theme_of("name=A\n"), None);
        assert_eq!(theme_of("tokens=\nname=A\n"), None);
    }
    #[test]
    fn an_own_avatar_has_a_copy() {
        let dir = std::env::temp_dir().join(format!("nuubos-avatar-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let names = || { let mut n: Vec<_> = std::fs::read_dir(&dir).unwrap().map(|f| f.unwrap().file_name().into_string().unwrap()).collect(); n.sort(); n };
        assert_eq!(avatar_of("a-1", "/userdata/users/a-1/profile/avatars/me.png").as_deref(), Some("avatar-a-1.png"));
        assert_eq!(avatar_of("a-1", "/usr/share/nuubos/avatars/1.png"), None); // the system's: there at once
        assert_eq!(avatar_of("../x", "/userdata/me.png"), None);
        /* Back to one of the system's, or another format: the old copy goes, other users' stay. */
        for n in ["avatar-a.png", "avatar-b.jpg", "theme-a"] { std::fs::write(dir.join(n), n).unwrap(); }
        keep_avatar_in(&dir, "a", "/usr/share/nuubos/avatars/1.png");
        assert_eq!(names(), ["avatar-b.jpg", "theme-a"]);
        let _ = std::fs::remove_dir_all(&dir);
    }
    #[test]
    fn a_library_for_each_user() {
        assert_eq!(library_of("0b-1f").as_deref(), Some("library-0b-1f"));
        assert_eq!(library_of(""), None);
        assert_eq!(library_of("../x"), None);
    }
    #[test]
    fn who_is_signed_in() {
        let two = ["a", "b"];
        assert_eq!(user_of("b", "a", &two), ("b".into(), false)); // the default user, not the last one
        assert_eq!(user_of("", "a", &two), ("".into(), true)); // still to be chosen
        assert_eq!(user_of("", "a", &["a"]), ("a".into(), false));
        assert_eq!(user_of("new", "a", &two), ("".into(), false)); // not in the kept list: the live one knows
    }
}

pub fn load(name: &str) -> Option<String> { std::fs::read_to_string(folder()?.join(name)).ok() }

/* The library is kept once for each user: who starts the console is often not
 * the last who used it, and Home without it waits for the live one. */
fn library_of(user: &str) -> Option<String> { of_user("library", user) }

fn of_user(what: &str, user: &str) -> Option<String> {
    (!user.is_empty() && user.chars().all(|c| c.is_ascii_alphanumeric() || c == '-')).then(|| format!("{what}-{user}"))
}

/* The user's first covers (library.rs). */
pub fn covers_file(user: &str) -> Option<PathBuf> { Some(folder()?.join(of_user("covers", user)?)) }

/* The theme and Mood the user wore last: their tokens file and name.
 * nuubos-themectl, which says it, is three scripts long at start. */
pub fn load_theme(user: &str) -> Option<(String, String)> { theme_of(&load(&of_user("theme", user)?)?) }

fn theme_of(block: &str) -> Option<(String, String)> {
    let get = |k: &str| block.lines().find_map(|l| l.strip_prefix(k)).filter(|v| !v.is_empty()).map(str::to_owned);
    Some((get("tokens=")?, get("name=")?))
}

pub fn save_theme(user: &str, tokens: &str, name: &str) {
    if let (Some(folder), Some(file)) = (folder(), of_user("theme", user)) {
        keep(folder, &file, &format!("tokens={tokens}\nname={name}\n"));
    }
}

/* What Home is about to read, one small file after the other: into memory
 * while the display and the window are made (0.15 s of a start). */
pub fn read_ahead() {
    let user = signed_in();
    std::thread::spawn(move || {
        for f in start_files(&user, &|n| load(n).unwrap_or_default()) {
            let folder = std::path::Path::new(&f);
            if !folder.is_dir() { let _ = std::fs::read(folder); continue; }
            /* Not the large pictures: a theme has one for each shape of display. */
            for e in std::fs::read_dir(folder).into_iter().flatten().flatten() {
                if e.metadata().is_ok_and(|m| m.is_file() && m.len() < 256 << 10) { let _ = std::fs::read(e.path()); }
            }
        }
        if let Some(name) = library_of(&user) { load(&name); }
    });
}

/* The language, the avatars, the theme (its tokens' folder and its pictures). */
fn start_files(user: &str, kept: &dyn Fn(&str) -> String) -> Vec<String> {
    let mut out = vec!["/usr/share/nuubos/i18n/en.lang".to_owned()];
    if let Some(l) = kept("localization").lines().find_map(|l| l.strip_prefix("language=")) {
        out.push(format!("/usr/share/nuubos/i18n/{l}.lang"));
    }
    kept("hints"); kept("regional");
    out.extend(kept("users").lines().filter_map(|l| l.strip_prefix("user=")?.split('\t').nth(3).map(str::to_owned)).filter(|p| !p.is_empty()));
    if let Some((tokens, _)) = of_user("theme", user).and_then(|n| theme_of(&kept(&n))) {
        if let Some(compiled) = tokens.rsplit_once('/').map(|t| t.0) {
            out.push(compiled.to_owned());
            if let Some(dir) = compiled.strip_suffix("/compiled") { out.push(format!("{dir}/img")); }
        }
    }
    out.retain(|p| !on_userdata(p));
    out
}

/* Work that can wait until Home is on the screen of a starting console. Not
 * on the UI's thread. */
pub fn after_home() {
    let there = |f: &str| std::path::Path::new("/run/nuubos").join(f).exists();
    while there("booting") && !there("ui-ready") { std::thread::sleep(std::time::Duration::from_millis(50)); }
}

pub fn load_library(user: &str) -> Option<String> { load(&library_of(user)?) }

pub fn save_library(user: &str, block: &str) {
    static LAST: Mutex<String> = Mutex::new(String::new());
    let (Some(folder), Some(name)) = (folder(), library_of(user)) else { return };
    let mut last = LAST.lock().unwrap();
    if *last == block { return; }
    if keep(folder, &name, block) { *last = block.to_owned(); }
}

/* A user's own picture (on USERDATA) has a copy here: waiting for the card with
 * it held the first screen 0.6 s, whoever signed in (2027-01-02). */
const AVATAR_MAX: u64 = 1 << 20;

fn avatar_of(user: &str, path: &str) -> Option<String> {
    /* The ending says the format. */
    let ext = std::path::Path::new(path).extension()?.to_str()?;
    (on_userdata(path) && ext.chars().all(|c| c.is_ascii_alphanumeric())).then(|| of_user("avatar", user))?.map(|n| format!("{n}.{ext}"))
}

/* The picture to read now: the copy only while the card is not there yet. */
pub fn avatar(user: &str, path: &str) -> String {
    let there = |f: &str| std::path::Path::new("/run/nuubos").join(f).exists();
    if there("booting") && !there("storage/ready") {
        if let Some(copy) = folder().zip(avatar_of(user, path)).map(|(f, n)| f.join(n)).filter(|c| c.exists()) {
            return copy.to_string_lossy().into_owned();
        }
    }
    path.to_owned()
}

/* Not on the UI's thread. Written only when it changed. */
pub fn keep_avatar(user: &str, path: &str) {
    let Some(folder) = folder() else { return };
    if on_userdata(path) { storage(); }
    keep_avatar_in(folder, user, path);
}

fn keep_avatar_in(folder: &std::path::Path, user: &str, path: &str) {
    let now = avatar_of(user, path);
    for f in std::fs::read_dir(folder).into_iter().flatten().flatten() {
        let name = f.file_name().to_string_lossy().into_owned();
        if avatar_user(&name) == Some(user) && Some(&name) != now.as_ref() { let _ = std::fs::remove_file(f.path()); }
    }
    let Some(name) = now else { return };
    if std::fs::metadata(path).map_or(true, |m| m.len() > AVATAR_MAX) { return; }
    let Ok(picture) = std::fs::read(path) else { return };
    let (file, tmp) = (folder.join(&name), folder.join("avatar.tmp"));
    if std::fs::read(&file).is_ok_and(|b| b == picture) { return; }
    if std::fs::write(&tmp, picture).and_then(|_| std::fs::rename(&tmp, &file)).is_err() { let _ = std::fs::remove_file(&tmp); }
}

fn avatar_user(name: &str) -> Option<&str> { name.strip_prefix("avatar-")?.split('.').next() }

/* Users who are no longer there. */
pub fn forget_others(users: &[&str]) {
    let Some(folder) = folder() else { return };
    for f in std::fs::read_dir(folder).into_iter().flatten().flatten() {
        let name = f.file_name();
        let name = name.to_string_lossy();
        if name == "library" || name == "home.qoi" || name.strip_prefix("library-").or(name.strip_prefix("covers-")).or(name.strip_prefix("theme-")).or(avatar_user(&name)).is_some_and(|u| !users.contains(&u)) { let _ = std::fs::remove_file(f.path()); }
    }
}
