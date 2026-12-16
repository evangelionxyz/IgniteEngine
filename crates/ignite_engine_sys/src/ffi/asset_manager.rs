// Copyright (c) 2026 Evangelion Manuhutu

unsafe extern "C" {
    /// Returns the number of registered assets.
    pub fn Ignite_AssetManager_GetAssetCount() -> u32;

    /// Returns the native asset registry revision for cache invalidation.
    pub fn Ignite_AssetManager_GetAssetRegistryRevision() -> u64;

    /// Reconciles the active project asset registry with disk and refreshes native state.
    pub fn Ignite_AssetManager_Refresh();
}
