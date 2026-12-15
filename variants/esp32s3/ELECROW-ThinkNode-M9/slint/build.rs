fn main() {
    let dir = std::path::PathBuf::from(std::env::var_os("CARGO_MANIFEST_DIR").unwrap());
    std::env::set_var("SLINT_FONT_SIZES", "16");
    let config = slint_build::CompilerConfiguration::new()
        .embed_resources(slint_build::EmbedResourcesKind::EmbedForSoftwareRenderer)
        .with_library_paths([("theme".to_owned(), dir.join("theme.slint"))].into());
    slint_build::compile_with_config("m9.slint", config).expect("M9 Slint UI");
}
