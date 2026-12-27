// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::{IgniteAppConfig, IgniteLogCallback};
use std::ffi::c_void;

unsafe extern "C" {
    /// Configures whether the embedding host owns the operating-system message loop; call before initialization.
    pub fn Ignite_SetHostOwnsMessageLoop(host_owns: bool);

    /// Initializes the embedded engine from an optional host/window and rendering configuration.
    /// `config` may be null; otherwise it must point to a readable `IgniteAppConfig` for the duration of the call.
    pub fn Ignite_Init(config: *const IgniteAppConfig) -> bool;

    /// Advances one engine frame by the supplied delta time.
    pub fn Ignite_Tick(delta_time: f32);

    /// Resizes the embedded engine viewport (GPU textures + camera projection).
    pub fn Ignite_Resize(width: u32, height: u32);

    /// Updates only the editor camera projection aspect ratio without reallocating GPU textures.
    pub fn Ignite_ResizeCamera(width: u32, height: u32);

    /// Destroys the embedded engine instance.
    pub fn Ignite_Shutdown();

    /// Returns the embedded engine window handle, or null when no window is available.
    pub fn Ignite_GetNativeWindow() -> *mut c_void;

    /// Returns the current shared back-buffer texture handle, or null when unavailable.
    pub fn Ignite_GetSharedTextureHandle() -> *mut c_void;

    /// Reads viewport pixels into the caller-provided byte buffer.
    /// `out_buffer` must be writable for at least `buffer_size` bytes.
    pub fn Ignite_ReadbackViewportPixels(out_buffer: *mut c_void, buffer_size: u32) -> bool;

    /// Registers or clears the engine log callback.
    /// The callback may be invoked after this call; keep its code available until replaced or engine shutdown. Pass `None` to clear it.
    pub fn Ignite_SetLogCallback(callback: IgniteLogCallback);

    /// Returns the most recent thread-local backend validation or error message.
    pub fn Ignite_GetLastError() -> *const std::ffi::c_char;

    /// Configures AgentController startup options before/after initialization.
    pub fn Ignite_Agent_Configure(
        preferred_port: u16,
        disable_server: bool,
        watch_cmd_path: *const std::ffi::c_char,
        watch_res_path: *const std::ffi::c_char,
        script_path: *const std::ffi::c_char,
    );
}
