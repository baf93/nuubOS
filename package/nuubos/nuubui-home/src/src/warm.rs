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
    let tmp = folder.join(format!("{name}.tmp"));
    if std::fs::read_to_string(folder.join(name)).map(|b| b == block).unwrap_or(false)
        || (std::fs::create_dir_all(folder).is_ok() && std::fs::write(&tmp, block).is_ok()
            && std::fs::rename(&tmp, folder.join(name)).is_ok())
    {
        last.insert(name, block.to_owned());
    }
}

pub fn load(name: &str) -> Option<String> { std::fs::read_to_string(folder()?.join(name)).ok() }

/* Where the picture of Home for the next start is kept. */
pub fn picture() -> Option<PathBuf> { Some(folder()?.join("home.qoi")) }
