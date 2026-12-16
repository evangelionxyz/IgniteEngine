// Copyright (c) 2026 Evangelion Manuhutu

use crate::asset::UUID;
use crate::engine::{ENGINE_VERSION, init_engine, is_engine_initialized, shutdown_engine};

#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_Test_Connection() -> i32 {
    0x52555354 // RUST in hexadecimal
}

// Ignite Engine Lifecycle
#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_Engine_Init() -> bool {
    init_engine()
}

#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_Engine_Shutdown() -> bool {
    shutdown_engine()
}

#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_Engine_Is_Initialized() -> bool {
    is_engine_initialized()
}

/// Returns the Rust engine version as a packed u32 (major << 22 | minor << 12 | patch).
/// Compatible with the C++ IGN_MAKE_VERSION macro.
#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_Engine_Get_Version() -> u32 {
    ENGINE_VERSION
}

// UUID
#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_UUID_New() -> u64 {
    UUID::new().0
}

#[unsafe(no_mangle)]
pub extern "C" fn Ignite_Rust_UUID_From_U64(value: u64) -> u64 {
    UUID::from_u64(value).0
}
