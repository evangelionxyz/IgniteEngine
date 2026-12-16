// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int, c_void};

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Initialization options for an embedded Ignite engine instance.
pub struct IgniteAppConfig {
    /// Optional host-native window handle; null selects no external window. Keep a supplied window
    /// valid while the embedded engine uses it.
    pub nativeWindowHandle: *mut c_void,
    /// Initial viewport width in pixels.
    pub width: u32,
    /// Initial viewport height in pixels.
    pub height: u32,
    /// Whether to render offscreen to a shared surface.
    pub offscreen: bool,
    /// Graphics backend selector: 0 for Vulkan, 1 for D3D12.
    pub graphicsApi: c_int,
    /// Debug flag provided in the initialization configuration.
    pub enableDebug: bool,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Metadata for a shared rendered surface and its synchronization fence.
pub struct IgniteSharedSurfaceInfo {
    /// Opaque Win32 NT handle for the shared texture; consumed by APIs such as `OpenSharedResource1`.
    pub sharedTextureHandle: *mut c_void,
    /// Opaque Win32 NT handle for the shared fence; consumed by APIs such as `OpenSharedFence`.
    pub sharedFenceHandle: *mut c_void,
    /// Fence value associated with the reported surface.
    pub fenceValue: u64,
    /// Generation identifier for detecting surface recreation.
    pub surfaceGeneration: u64,
    /// Surface width in pixels.
    pub width: u32,
    /// Surface height in pixels.
    pub height: u32,
    /// DXGI pixel format value.
    pub dxgiFormat: u32,
    /// Index of the reported back buffer.
    pub bufferIndex: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Snapshot of the editor camera's position, orientation, projection, and focus.
pub struct IgniteCameraState {
    /// Camera translation in world space.
    pub translation: [f32; 3],
    /// Camera yaw angle.
    pub yaw: f32,
    /// Camera pitch angle.
    pub pitch: f32,
    /// Perspective field of view.
    pub fov: f32,
    /// Far clipping plane distance.
    pub farPlane: f32,
    /// Near clipping plane distance.
    pub nearPlane: f32,
    /// Orthographic projection size.
    pub orthoSize: f32,
    /// Distance from the camera to its focus target.
    pub distance: f32,
    /// Camera focus target in world space.
    pub focusTarget: [f32; 3],
    /// Native projection-type enum value.
    pub projectionType: i32,
}

/// Optional engine log callback, invoked with a native severity and a borrowed message C string.
///
/// The `message` pointer is valid only for the duration of the callback.
pub type IgniteLogCallback = Option<unsafe extern "C" fn(level: c_int, message: *const c_char)>;
/// Optional callback invoked when viewport entity selection changes; `uuid` identifies the entity
/// and `is_multi_select` reports whether the change is part of multi-selection.
pub type IgniteEntitySelectedCallback =
    Option<unsafe extern "C" fn(uuid: u64, is_multi_select: bool)>;
/// Optional callback invoked when the viewport gizmo operation changes; `op` is its native enum value.
pub type IgniteGizmoOperationChangedCallback = Option<unsafe extern "C" fn(op: c_int)>;
