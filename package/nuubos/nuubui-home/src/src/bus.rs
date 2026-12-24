//! One system bus connection for the whole process (battery audit
//! 2026-10-14): every `Connection::system()` used to open its own socket,
//! authenticate and start its own executor thread, ~20 of them kept alive
//! by the signal listeners. Clones share the connection; a cheap local
//! GetId checks it before reuse (the bus policy denies Peer.Ping), so a
//! restarted dbus-daemon gets a new one.

use std::sync::Mutex;

static SYSTEM: Mutex<Option<zbus::blocking::Connection>> = Mutex::new(None);

fn alive(connection: &zbus::blocking::Connection) -> bool {
    connection
        .call_method(
            Some("org.freedesktop.DBus"),
            "/org/freedesktop/DBus",
            Some("org.freedesktop.DBus"),
            "GetId",
            &(),
        )
        .is_ok()
}

/// The shared system bus connection, opened on first use.
pub fn system() -> zbus::Result<zbus::blocking::Connection> {
    let mut cached = SYSTEM.lock().unwrap_or_else(|poisoned| poisoned.into_inner());
    if let Some(connection) = cached.as_ref() {
        if alive(connection) {
            return Ok(connection.clone());
        }
    }
    let connection = zbus::blocking::Connection::system()?;
    *cached = Some(connection.clone());
    Ok(connection)
}

/// The same for what a service is asked once (a snapshot, a subscription):
/// Home is up before the services (S05nuubos-ui-first), so while the system
/// starts this waits for `name`. Not on the UI's thread.
pub fn service(name: &str) -> zbus::Result<zbus::blocking::Connection> {
    // The last services may take their name a moment after the last script.
    let mut end = std::time::Instant::now();
    loop {
        if std::path::Path::new("/run/nuubos/booting").exists() {
            end = std::time::Instant::now() + std::time::Duration::from_secs(5);
        } else if std::time::Instant::now() >= end {
            return system();
        }
        if let Ok(connection) = system() {
            let owned = connection.call_method(Some("org.freedesktop.DBus"), "/org/freedesktop/DBus", Some("org.freedesktop.DBus"), "NameHasOwner", &(name,));
            if owned.is_ok_and(|reply| reply.body().deserialize::<bool>().unwrap_or(false)) {
                return Ok(connection);
            }
        }
        std::thread::sleep(std::time::Duration::from_millis(200));
    }
}
