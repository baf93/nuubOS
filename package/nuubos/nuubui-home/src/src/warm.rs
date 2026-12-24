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
 * for it while the system starts. Not on the UI's thread. */
pub fn wait_for(socket: &str) {
    let end = std::time::Instant::now() + std::time::Duration::from_secs(20);
    if !std::path::Path::new("/run/nuubos/booting").exists() { return; }
    while !std::path::Path::new(socket).exists() && std::time::Instant::now() < end {
        std::thread::sleep(std::time::Duration::from_millis(50));
    }
}

/* Home starts while USERDATA is still being checked and mounted: to be
 * called before anything of it is read (themes, covers, avatars). Until S50
 * at most: without the card Home comes up as it can. */
pub fn storage() {
    let there = |f: &str| std::path::Path::new("/run/nuubos").join(f).exists();
    while there("booting") && !there("storage/ready") { std::thread::sleep(std::time::Duration::from_millis(5)); }
}

#[cfg(test)]
mod tests {
    use super::{library_of, user_of};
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

pub fn load_library(user: &str) -> Option<String> { load(&library_of(user)?) }

pub fn save_library(user: &str, block: &str) {
    static LAST: Mutex<String> = Mutex::new(String::new());
    let (Some(folder), Some(name)) = (folder(), library_of(user)) else { return };
    let mut last = LAST.lock().unwrap();
    if *last == block { return; }
    if keep(folder, &name, block) { *last = block.to_owned(); }
}

/* Users who are no longer there. */
pub fn forget_others(users: &[&str]) {
    let Some(folder) = folder() else { return };
    for f in std::fs::read_dir(folder).into_iter().flatten().flatten() {
        let name = f.file_name();
        let name = name.to_string_lossy();
        if name == "library" || name == "home.qoi" || name.strip_prefix("library-").or(name.strip_prefix("covers-")).is_some_and(|u| !users.contains(&u)) { let _ = std::fs::remove_file(f.path()); }
    }
}
