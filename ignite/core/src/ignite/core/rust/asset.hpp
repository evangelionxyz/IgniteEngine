// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_ASSET_HPP
#define IGN_CORE_RUST_ASSET_HPP

#include "ignite/asset/asset_types.hpp"
#include "ignite/core/rust/ffi/asset.hpp"

namespace ignite::rust
{
    inline uint64_t Asset::CreateHandle(uint64_t id) { return ::Ignite_Rust_Asset_Handle_Create(id); }
    inline bool Asset::IsHandleValid(uint64_t handle) { return ::Ignite_Rust_Asset_Handle_Is_Valid(handle); }
    inline const char *Asset::TypeToString(Ignite_AssetType type) { return ::Ignite_Rust_Asset_Type_To_String(type); }
    inline Ignite_AssetType Asset::TypeFromString(const char *type_str) { return ::Ignite_Rust_Asset_Type_From_String(type_str); }
    inline IgniteResult Asset::AssignMetadata(uint64_t handle, const char *path, Ignite_AssetType type)
    {
        return ::Ignite_Rust_Asset_Assign_Metadata(handle, path, type);
    }
    inline IgniteResult Asset::GetMetadata(uint64_t handle, char *path, size_t max_len, Ignite_AssetType *type)
    {
        return ::Ignite_Rust_Asset_Get_Metadata(handle, path, max_len, type);
    }
    inline IgniteResult Asset::RemoveMetadata(uint64_t handle) { return ::Ignite_Rust_Asset_Remove_Metadata(handle); }
    inline uint64_t Asset::GetRegistryVersion() { return ::Ignite_Rust_Asset_Get_Registry_Version(); }
    inline size_t Asset::GetRegistryCount() { return ::Ignite_Rust_Asset_Get_Registry_Count(); }
    inline size_t Asset::GetRegistrySnapshot(IgniteAssetRegistryEntryFFI *entries, size_t max_count)
    {
        return ::Ignite_Rust_Asset_Get_Registry_Snapshot(entries, max_count);
    }
    inline IgniteResult Asset::RequestImport(uint64_t handle) { return ::Ignite_Rust_Asset_Request_Import(handle); }
    inline size_t Asset::PollImportRequests(uint64_t *handles, size_t max_count)
    {
        return ::Ignite_Rust_Asset_Poll_Import_Requests(handles, max_count);
    }
    inline IgniteResult Asset::MarkReady(uint64_t handle) { return ::Ignite_Rust_Asset_Mark_Ready(handle); }
    inline Ignite_AssetState Asset::GetState(uint64_t handle) { return ::Ignite_Rust_Asset_Get_State(handle); }
    inline IgniteResult Asset::SetState(uint64_t handle, Ignite_AssetState state) { return ::Ignite_Rust_Asset_Set_State(handle, state); }
}

#endif // IGN_CORE_RUST_ASSET_HPP
