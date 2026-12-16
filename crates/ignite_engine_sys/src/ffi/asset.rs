// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Returns asset registry entries as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_AssetRegistry_ListJson() -> *const c_char;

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

    /// Reimports an asset from its source.
    pub fn Ignite_Asset_Reimport(handle: u64) -> bool;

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

    /// Imports a mesh using the supplied options JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Importer_ImportMesh(
        source_path: *const c_char,
        dest_dir: *const c_char,
        options_json: *const c_char,
    ) -> bool;
}
