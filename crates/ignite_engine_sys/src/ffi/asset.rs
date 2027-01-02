// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int};

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Engine-owned asset registry entry metadata. The path bytes are copied separately.
pub struct IgniteAssetRegistryEntry {
    pub handle: u64,
    pub assetType: u32,
    pub loaded: u32,
    pub pathLength: u32,
}

unsafe extern "C" {
    /// Creates an immutable snapshot of the native asset registry.
    pub fn Ignite_AssetRegistry_CreateSnapshot() -> *mut std::ffi::c_void;
    /// Releases a snapshot created by `Ignite_AssetRegistry_CreateSnapshot`.
    pub fn Ignite_AssetRegistry_DestroySnapshot(snapshot: *mut std::ffi::c_void);
    pub fn Ignite_AssetRegistry_GetSnapshotRevision(snapshot: *const std::ffi::c_void) -> u64;
    pub fn Ignite_AssetRegistry_GetSnapshotCount(snapshot: *const std::ffi::c_void) -> u32;
    pub fn Ignite_AssetRegistry_GetSnapshotEntry(
        snapshot: *const std::ffi::c_void,
        index: u32,
        out_entry: *mut IgniteAssetRegistryEntry,
    ) -> bool;
    /// Copies a NUL-terminated UTF-8 path. `out_capacity` includes space for the terminator.
    pub fn Ignite_AssetRegistry_CopySnapshotPath(
        snapshot: *const std::ffi::c_void,
        index: u32,
        out_path: *mut c_char,
        out_capacity: u32,
    ) -> bool;

    /// Retrieves an asset thumbnail in RGBA format. Returns -1 on failure, 0 while pending, or 1 when ready.
    /// When supplied, `out_pixels` must be writable for up to `max_bytes` bytes; dimensions are written through the output pointers when supplied.
    pub fn Ignite_Asset_GetThumbnailRGBA(
        handle: u64,
        out_pixels: *mut u8,
        max_bytes: c_int,
        out_width: *mut c_int,
        out_height: *mut c_int,
    ) -> c_int;

    /// Creates an asset of the supplied type in the destination directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Create(
        asset_type: *const c_char,
        dest_dir: *const c_char,
        name: *const c_char,
    ) -> u64;

    /// Duplicates the specified asset.
    pub fn Ignite_Asset_Duplicate(handle: u64) -> u64;

    /// Deletes the specified asset.
    pub fn Ignite_Asset_Delete(handle: u64) -> bool;

    /// Renames the specified asset.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Rename(handle: u64, new_name: *const c_char) -> bool;

    /// Moves the specified asset to a destination directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Move(handle: u64, dest_dir: *const c_char) -> bool;

    /// Renames a project asset file or directory while preserving all registry handles.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_RenamePath(old_path: *const c_char, new_path: *const c_char) -> bool;

    /// Reimports an asset from its source.
    pub fn Ignite_Asset_Reimport(handle: u64) -> bool;

    /// Returns common/mixed properties JSON for a batch of asset handles.
    /// Returned string is borrowed engine-owned storage; copy it before another call replaces it.
    pub fn Ignite_Asset_GetBatchPropertiesJson(handles: *const u64, count: c_int) -> *const c_char;

    /// Applies a JSON property patch to a batch of asset handles and optionally saves them to disk.
    /// Returns the number of updated assets.
    pub fn Ignite_Asset_BatchPatchAndSave(
        handles: *const u64,
        count: c_int,
        patch_json: *const c_char,
        save_to_disk: bool,
    ) -> c_int;

    /// Returns JSON listing assets (and active scene entities) referencing any of the given handles.
    /// Returned string is borrowed engine-owned storage; copy it before another call replaces it.
    pub fn Ignite_Asset_FindReferencesJson(handles: *const u64, count: c_int) -> *const c_char;

    /// Creates a folder under the specified asset directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_CreateFolder(parent_dir: *const c_char, name: *const c_char) -> bool;

    /// Deletes the specified asset folder.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_DeleteFolder(folder_path: *const c_char) -> bool;

    /// Inspects a file and returns importer metadata as JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Importer_InspectFile(filepath: *const c_char) -> *const c_char;

    /// Thread-safe inspection returning a heap-allocated JSON string that MUST be freed with `Ignite_FreeString`.
    pub fn Ignite_Importer_InspectFileOwned(filepath: *const c_char) -> *mut c_char;

    /// Frees a heap-allocated C string returned by an `*_Owned` engine API.
    pub fn Ignite_FreeString(ptr: *mut c_char);

    /// Imports a mesh using the supplied options JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Importer_ImportMesh(
        source_path: *const c_char,
        dest_dir: *const c_char,
        options_json: *const c_char,
    ) -> bool;

    /// Asynchronously imports a mesh on `AssetWorker`.
    pub fn Ignite_Importer_ImportMeshAsync(
        source_path: *const c_char,
        dest_dir: *const c_char,
        options_json: *const c_char,
    ) -> bool;

    /// Asynchronously imports a texture by copying it safely into `dest_dir` on `AssetWorker`.
    pub fn Ignite_Importer_ImportTextureAsync(
        source_path: *const c_char,
        dest_dir: *const c_char,
    ) -> bool;

    /// Asynchronously imports any supported asset extension defined in `asset_types.hpp` on `AssetWorker`.
    pub fn Ignite_Importer_ImportAssetAsync(
        source_path: *const c_char,
        dest_dir: *const c_char,
    ) -> bool;
}
