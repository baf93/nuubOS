use std::process::Command;

fn main() {
    slint_build::compile("ui/quick_menu.slint").unwrap();

    /* Development: csrc/ as a shared library next to the program, rebuilt in
     * seconds (proto/minimal/build-screen.sh). */
    println!("cargo:rerun-if-env-changed=NUUBOS_SCREEN_LIB");
    if let Ok(dir) = std::env::var("NUUBOS_SCREEN_LIB") {
        println!("cargo:rustc-link-search=native={dir}");
        println!("cargo:rustc-link-lib=dylib=nuubos_screen");
        return;
    }

    /* The small compositor (csrc/), used only inside nuubUI's process. */
    let out = std::env::var("OUT_DIR").unwrap();
    let mut c = cc::Build::new();
    for name in ["xdg-shell", "linux-dmabuf-v1", "viewporter", "relative-pointer-unstable-v1",
        "pointer-constraints-unstable-v1", "text-input-unstable-v3", "input-method-unstable-v2", "wlr-gamma-control-unstable-v1",
        "wlr-screencopy-unstable-v1"] {
        let xml = format!("protocols/{name}.xml");
        for (kind, ext) in [("server-header", "h"), ("private-code", "c")] {
            let done = Command::new("wayland-scanner").args([kind, &xml, &format!("{out}/{name}.{ext}")]).status();
            assert!(done.is_ok_and(|s| s.success()), "wayland-scanner {xml}");
        }
        c.file(format!("{out}/{name}.c"));
        println!("cargo:rerun-if-changed={xml}");
    }
    let pkg = std::env::var("PKG_CONFIG").unwrap_or("pkg-config".into());
    let flags = Command::new(pkg).args(["--cflags", "libdrm", "wayland-server", "xkbcommon"]).output().expect("pkg-config");
    for f in String::from_utf8_lossy(&flags.stdout).split_whitespace() { c.flag(f); }
    c.include(&out).include("csrc").file("csrc/screen.c").file("csrc/screenflat.c").file("csrc/engine2d.c").file("csrc/gamewl.c")
        .file("csrc/gameinput.c").file("csrc/gametext.c").file("csrc/gamecurve.c").file("csrc/gameclip.c")
        .file("csrc/gamecopy.c").file("csrc/gameturn.c").compile("nuubos_screen");
    println!("cargo:rustc-link-lib=wayland-server");
    println!("cargo:rustc-link-lib=xkbcommon");
    println!("cargo:rustc-link-lib=drm");
    println!("cargo:rerun-if-changed=csrc");
}
