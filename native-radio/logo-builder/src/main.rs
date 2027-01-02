// Adapted from ViceRadio v2.3.0 by EmberReD. See ../SOURCES.md and ../LICENSE.
#[allow(dead_code)]
mod logo;
mod vicehook {
    pub fn log(line: &str) {
        eprintln!("{line}");
    }
}

fn main() {
    // Run from the repository root. Keep generated files out of the source tree.
    let folder = std::path::Path::new("build/radio-logo");
    std::fs::create_dir_all(folder).unwrap();
    let image = std::path::Path::new("art/kero-radio-icon.png");
    let key = logo::prepare(Some(image), folder).expect("KERO station image");
    assert_eq!(
        logo::texture(key),
        0x9b95de898155f659,
        "update the texture ID in src/lib.rs to match the new art"
    );
    logo::make_pool(folder, key).expect("KERO texture pool");
    std::fs::copy(logo::pool_name(folder, key), "build/kero_radio_r3.ttpf").unwrap();
}
