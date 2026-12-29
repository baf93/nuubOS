fn main() {
    let config = slint_build::CompilerConfiguration::new()
        .with_library_paths(std::collections::HashMap::from([("shared".to_string(), "/qm".into())]));
    slint_build::compile_with_config("/shot/shots.slint", config).unwrap();
}
