project "Ignite.EditorRs"
    location "%{wks.location}/crates"
    kind "Makefile"

    targetdir (OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    dependson {
        "Ignite.Engine",
        "Ignite.Rust"
    }

    files {
        "%{wks.location}/crates/ignite_editor/**.rs",
        "%{wks.location}/crates/ignite_editor/Cargo.toml",
        "%{wks.location}/crates/ignite_engine_sys/**.rs",
        "%{wks.location}/crates/ignite_engine_sys/Cargo.toml",
    }

    debugdir "%{cfg.targetdir}"

    filter "configurations:Debug*"
        buildcommands {
            "cargo build --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor",
            copy_file("%{wks.location}/crates/target/debug/ignite_editor.exe", "%{cfg.targetdir}/Ignite.EditorRs.exe")
        }
        cleancommands {
            "cargo clean --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor"
        }
        rebuildcommands {
            "cargo build --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor",
            copy_file("%{wks.location}/crates/target/debug/ignite_editor.exe", "%{cfg.targetdir}/Ignite.EditorRs.exe")
        }

    filter { "configurations:Release* or configurations:Shipping*" }
        buildcommands {
            "cargo build --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor --release",
            copy_file("%{wks.location}/crates/target/release/ignite_editor.exe", "%{cfg.targetdir}/Ignite.EditorRs.exe")
        }
        cleancommands {
            "cargo clean --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor"
        }
        rebuildcommands {
            "cargo build --manifest-path \"%{wks.location}/crates/Cargo.toml\" -p ignite_editor --release",
            copy_file("%{wks.location}/crates/target/release/ignite_editor.exe", "%{cfg.targetdir}/Ignite.EditorRs.exe")
        }
