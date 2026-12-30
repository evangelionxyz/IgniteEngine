//! Low-level Rust bindings to Ignite Engine's C ABI.
//!
//! These declarations preserve the native ABI and do not provide safe wrappers. Callers must
//! uphold the C++ API's pointer validity, buffer-size, and callback requirements. Input C strings
//! must be NUL-terminated and readable for the call; output pointers must be writable as documented.
//! Returned C strings and native handles are engine-owned/borrowed, not Rust-owned: do not free
//! them, and copy strings promptly because later calls may replace their backing storage.
//! Callbacks can outlive the registration call, so their code must remain callable until cleared
//! or engine shutdown.
#![allow(non_camel_case_types, non_snake_case, dead_code)]

mod types;
pub use types::*;

pub mod ffi;
pub use ffi::application::*;
pub use ffi::asset::*;
pub use ffi::asset_editor::*;
pub use ffi::asset_manager::*;
pub use ffi::camera::*;
pub use ffi::editor::*;
pub use ffi::entity::*;
pub use ffi::network::*;
pub use ffi::prefab::*;
pub use ffi::project::*;
pub use ffi::rendering::*;
pub use ffi::scene::*;
pub use ffi::viewport::*;
pub use ffi::window_input::*;

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::{align_of, offset_of, size_of};

    #[test]
    fn camera_state_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteCameraState>(), 56);
        assert_eq!(align_of::<IgniteCameraState>(), 4);
        assert_eq!(offset_of!(IgniteCameraState, translation), 0);
        assert_eq!(offset_of!(IgniteCameraState, yaw), 12);
        assert_eq!(offset_of!(IgniteCameraState, pitch), 16);
        assert_eq!(offset_of!(IgniteCameraState, fov), 20);
        assert_eq!(offset_of!(IgniteCameraState, farPlane), 24);
        assert_eq!(offset_of!(IgniteCameraState, nearPlane), 28);
        assert_eq!(offset_of!(IgniteCameraState, orthoSize), 32);
        assert_eq!(offset_of!(IgniteCameraState, distance), 36);
        assert_eq!(offset_of!(IgniteCameraState, focusTarget), 40);
        assert_eq!(offset_of!(IgniteCameraState, projectionType), 52);
    }

    #[test]
    fn app_config_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteAppConfig>(), 32);
        assert_eq!(align_of::<IgniteAppConfig>(), 8);
        assert_eq!(offset_of!(IgniteAppConfig, nativeWindowHandle), 0);
        assert_eq!(offset_of!(IgniteAppConfig, width), 8);
        assert_eq!(offset_of!(IgniteAppConfig, height), 12);
        assert_eq!(offset_of!(IgniteAppConfig, offscreen), 16);
        assert_eq!(offset_of!(IgniteAppConfig, graphicsApi), 20);
        assert_eq!(offset_of!(IgniteAppConfig, enableDebug), 24);
    }

    #[test]
    fn asset_registry_entry_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteAssetRegistryEntry>(), 24);
        assert_eq!(align_of::<IgniteAssetRegistryEntry>(), 8);
        assert_eq!(offset_of!(IgniteAssetRegistryEntry, handle), 0);
        assert_eq!(offset_of!(IgniteAssetRegistryEntry, assetType), 8);
        assert_eq!(offset_of!(IgniteAssetRegistryEntry, loaded), 12);
        assert_eq!(offset_of!(IgniteAssetRegistryEntry, pathLength), 16);
        assert_eq!(IgniteAssetType::SoundCue as u32, 6);
        assert_eq!(IgniteAssetType::Texture as u32, 9);
        assert_eq!(IgniteAssetType::RmlStyleSheet as u32, 37);
        assert_eq!(IgniteAssetType::CSharpScript as u32, 38);
        assert_eq!(IgniteAssetType::InputAction as u32, 39);
        assert_eq!(IgniteAssetType::InputMappingContext as u32, 40);
        assert_eq!(IgniteAssetType::VfxEffect as u32, 41);
        assert_eq!(IgniteAssetType::SurfaceAudioTable as u32, 42);
        assert_eq!(IgniteAssetType::try_from(26), Ok(IgniteAssetType::Scene));
    }

    #[test]
    fn shared_surface_info_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteSharedSurfaceInfo>(), 48);
        assert_eq!(align_of::<IgniteSharedSurfaceInfo>(), 8);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, sharedTextureHandle), 0);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, sharedFenceHandle), 8);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, fenceValue), 16);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, surfaceGeneration), 24);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, width), 32);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, height), 36);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, dxgiFormat), 40);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, bufferIndex), 44);
    }

    #[test]
    fn flat_hot_path_structs_match_cpp_layout() {
        assert_eq!(size_of::<IgniteCameraSettings>(), 64);
        assert_eq!(size_of::<IgniteRenderSettings>(), 136);
        assert_eq!(size_of::<IgniteSCGISettings>(), 48);
        assert_eq!(size_of::<IgniteVGeomSettings>(), 32);
        assert_eq!(size_of::<IgniteGpuPassTiming>(), 72);
        assert_eq!(size_of::<IgniteRenderStats>(), 1232);
        assert_eq!(size_of::<IgniteEngineStatus>(), 148);
        assert_eq!(size_of::<IgniteGIStatus>(), 20);
        assert_eq!(size_of::<IgnitePrefabIsolation>(), 132);
        assert_eq!(size_of::<IgniteAIDebugFlags>(), 8);
        assert_eq!(size_of::<IgniteGizmoOverlayInfo>(), 576);
        assert_eq!(align_of::<IgniteGizmoOverlayInfo>(), 4);
    }

    #[test]
    fn export_structs_match_cpp_layout() {
        assert_eq!(size_of::<IgniteExportConfig>(), 656);
        assert_eq!(align_of::<IgniteExportConfig>(), 4);
        assert_eq!(offset_of!(IgniteExportConfig, target_platform), 0);
        assert_eq!(offset_of!(IgniteExportConfig, configuration), 4);
        assert_eq!(offset_of!(IgniteExportConfig, pack_assets), 8);
        assert_eq!(offset_of!(IgniteExportConfig, output_dir), 16);
        assert_eq!(offset_of!(IgniteExportConfig, executable_name), 528);

        assert_eq!(size_of::<IgniteExportProgress>(), 1576);
        assert_eq!(align_of::<IgniteExportProgress>(), 8);
        assert_eq!(offset_of!(IgniteExportProgress, state), 0);
        assert_eq!(offset_of!(IgniteExportProgress, progress), 4);
        assert_eq!(offset_of!(IgniteExportProgress, revision), 8);
        assert_eq!(offset_of!(IgniteExportProgress, files_copied), 16);
        assert_eq!(offset_of!(IgniteExportProgress, total_bytes_copied), 24);
        assert_eq!(offset_of!(IgniteExportProgress, broken_reference_count), 32);
        assert_eq!(offset_of!(IgniteExportProgress, status), 40);
        assert_eq!(offset_of!(IgniteExportProgress, error), 296);
        assert_eq!(offset_of!(IgniteExportProgress, output_executable), 552);
        assert_eq!(offset_of!(IgniteExportProgress, output_pack_path), 1064);
    }
}
