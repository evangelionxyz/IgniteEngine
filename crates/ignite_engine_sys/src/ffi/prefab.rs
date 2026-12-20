// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::IgnitePrefabIsolation;
use std::ffi::c_char;

unsafe extern "C" {
    /// Instantiates a prefab asset under the specified parent.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Prefab_Instantiate(asset_path: *const c_char, parent_uuid: u64) -> u64;

    /// Creates a prefab from an entity and returns the resulting path.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Prefab_CreateFromEntity(
        entity_uuid: u64,
        dest_dir: *const c_char,
    ) -> *const c_char;

    /// Applies entity changes to its prefab asset.
    pub fn Ignite_Prefab_Apply(entity_uuid: u64) -> bool;

    /// Reverts an entity to its prefab asset state.
    pub fn Ignite_Prefab_Revert(entity_uuid: u64) -> bool;

    /// Unpacks the entity from its prefab instance.
    pub fn Ignite_Prefab_Unpack(entity_uuid: u64) -> bool;

    /// Enters isolation mode for the specified prefab.
    pub fn Ignite_Prefab_EnterIsolation(prefab_handle: u64) -> bool;

    /// Exits prefab isolation, optionally saving changes.
    pub fn Ignite_Prefab_ExitIsolation(save: bool) -> bool;

    /// Returns prefab-isolation state as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Prefab_GetIsolationJson() -> *const c_char;

    /// Reads flat prefab isolation status without JSON overhead.
    pub fn Ignite_Prefab_GetIsolation(out_info: *mut IgnitePrefabIsolation) -> bool;
}
