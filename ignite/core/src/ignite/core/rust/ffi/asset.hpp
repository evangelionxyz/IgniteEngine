// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_ASSET_HPP
#define IGN_CORE_RUST_FFI_ASSET_HPP


#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t Ignite_Rust_Asset_Handle_Create(uint64_t id);
bool Ignite_Rust_Asset_Handle_Is_Valid(uint64_t handle);
const char *Ignite_Rust_Asset_Type_To_String(Ignite_AssetType asset_type);
Ignite_AssetType Ignite_Rust_Asset_Type_From_String(const char *type_str);
IgniteResult Ignite_Rust_Asset_Assign_Metadata(uint64_t handle, const char *path, Ignite_AssetType asset_type);
IgniteResult Ignite_Rust_Asset_Get_Metadata(uint64_t handle, char *out_path_buf, size_t max_len, Ignite_AssetType *out_type);
IgniteResult Ignite_Rust_Asset_Remove_Metadata(uint64_t handle);
uint64_t Ignite_Rust_Asset_Get_Registry_Version(void);
size_t Ignite_Rust_Asset_Get_Registry_Count(void);
size_t Ignite_Rust_Asset_Get_Registry_Snapshot(IgniteAssetRegistryEntryFFI *out_entries, size_t max_count);
IgniteResult Ignite_Rust_Asset_Request_Import(uint64_t handle);
size_t Ignite_Rust_Asset_Poll_Import_Requests(uint64_t *out_handles, size_t max_count);
IgniteResult Ignite_Rust_Asset_Mark_Ready(uint64_t handle);
Ignite_AssetState Ignite_Rust_Asset_Get_State(uint64_t handle);
IgniteResult Ignite_Rust_Asset_Set_State(uint64_t handle, Ignite_AssetState state);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_ASSET_HPP
