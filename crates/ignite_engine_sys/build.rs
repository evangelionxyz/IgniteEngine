use std::path::PathBuf;

fn main() {
    let manifest_dir = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let wks_root = manifest_dir
        .parent()
        .and_then(|p| p.parent())
        .expect("Failed to locate workspace root");

    let profile = std::env::var("PROFILE").unwrap_or_else(|_| "debug".to_string());
    let cfg_dir = if let Some(dir) = std::env::var_os("IGNITE_ENGINE_LIB_DIR") {
        PathBuf::from(dir)
    } else if profile.eq_ignore_ascii_case("release") {
        let release_dir = wks_root.join("bin").join("Release");
        if release_dir.join("Ignite.Engine.lib").exists() {
            release_dir
        } else {
            wks_root.join("bin").join("Debug")
        }
    } else {
        wks_root.join("bin").join("Debug")
    };

    println!("cargo:rustc-link-search=native={}", cfg_dir.display());
    println!("cargo:rustc-link-lib=dylib=Ignite.Engine");
    println!("cargo:rerun-if-env-changed=IGNITE_ENGINE_LIB_DIR");
    println!("cargo:rerun-if-changed={}", cfg_dir.join("Ignite.Engine.lib").display());
    println!("cargo:rerun-if-changed=src/lib.rs");
    println!(
        "cargo:rerun-if-changed={}",
        wks_root
            .join("ignite/engine/src/ignite/api/engine_api.h")
            .display()
    );
}
