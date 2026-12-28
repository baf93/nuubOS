fn main() {
    /* The one on-screen keyboard is the Quick Menu's (keyboard.slint). In a
     * build the package puts it into quick-menu/ (nuubui-home.mk). */
    let dir = std::path::PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let shared = ["quick-menu/ui", "../../nuubos-quick-menu/src/ui"].iter().map(|p| dir.join(p))
        .find(|p| p.join("keyboard.slint").is_file()).expect("the Quick Menu's ui/ folder");
    let config = slint_build::CompilerConfiguration::new()
        .with_library_paths(std::collections::HashMap::from([("shared".to_string(), shared)]));
    slint_build::compile_with_config("ui/home.slint", config).expect("failed to compile Slint UI");
}
