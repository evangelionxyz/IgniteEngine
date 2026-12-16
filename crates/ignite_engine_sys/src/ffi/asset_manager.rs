// Copyright (c) 2026 Evangelion Manuhutu

unsafe extern "C" {
    /// Returns the number of registered assets.
    pub fn Ignite_AssetManager_GetAssetCount() -> u32;

    /// Reconciles the active project asset registry with disk and refreshes native state.
    pub fn Ignite_AssetManager_Refresh();

    /// Synchronizes native asset data from Rust.
    pub fn Ignite_AssetManager_SyncFromRust();
}
