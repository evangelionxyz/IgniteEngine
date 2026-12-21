// Copyright (c) 2026 Evangelion Manuhutu

unsafe extern "C" {
    /// Returns the number of registered assets.
    pub fn Ignite_AssetManager_GetAssetCount() -> u32;

    /// Returns the native asset registry revision for cache invalidation.
    pub fn Ignite_AssetManager_GetAssetRegistryRevision() -> u64;

    /// Reconciles the active project asset registry with disk and refreshes native state.
    pub fn Ignite_AssetManager_Refresh();

    /// Returns a JSON array describing all dirty scenes, projects, assets, and hosted editors.
    pub fn Ignite_Assets_GetDirtyListJson() -> *const std::ffi::c_char;

    /// Saves the selected dirty handles (plus optional active scene / project).
    pub fn Ignite_Assets_SaveHandles(
        handles: *const u64,
        count: u32,
        save_scene: bool,
        save_project: bool,
    ) -> bool;

    /// Clears dirty flags for the selected handles (plus optional active scene / project).
    pub fn Ignite_Assets_DiscardHandles(
        handles: *const u64,
        count: u32,
        discard_scene: bool,
        discard_project: bool,
    ) -> bool;
}
