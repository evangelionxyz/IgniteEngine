// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_SERIAL_HPP
#define IGN_CORE_RUST_FFI_SERIAL_HPP

#include "ignite/core/result.hpp"
#include "ignite/asset/asset_types.hpp"
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

IgniteResult Ignite_Rust_Serialize_Metadata_Yaml(uint64_t handle, const char *path, Ignite_AssetType asset_type, char *out_buf, size_t max_len);
IgniteResult Ignite_Rust_Deserialize_Metadata_Yaml(const char *yaml_str, char *out_path_buf, size_t max_len, Ignite_AssetType *out_type);
IgniteResult Ignite_Rust_Serialize_Metadata_Binary(uint64_t handle, const char *path, Ignite_AssetType asset_type, uint64_t *out_handle, const uint8_t **out_ptr, size_t *out_len);
size_t Ignite_Rust_Load_Asset_Registry_File(const char *file_path);
uint64_t Ignite_Rust_Scene_Load_File(const char *file_path);
uint32_t Ignite_Rust_Scene_Get_Version(uint64_t scene_handle);
size_t Ignite_Rust_Scene_Get_Entity_Count(uint64_t scene_handle);
IgniteResult Ignite_Rust_Scene_Save_File(uint64_t scene_handle, const char *file_path);
IgniteResult Ignite_Rust_Scene_Deserialize_Hierarchy_Json(const char *file_path, char *out_buf, size_t max_len);
IgniteResult Ignite_Rust_Scene_Release(uint64_t scene_handle);
uint64_t Ignite_Rust_Project_File_Load(const char *file_path);
IgniteResult Ignite_Rust_Project_File_Save(uint64_t proj_handle, const char *file_path);
IgniteResult Ignite_Rust_Project_File_Get_Name(uint64_t proj_handle, char *out_buf, size_t max_len);
uint16_t Ignite_Rust_Project_File_Get_Server_Port(uint64_t proj_handle);
uint16_t Ignite_Rust_Project_File_Get_Server_Tick_Rate(uint64_t proj_handle);
IgniteResult Ignite_Rust_Project_File_Release(uint64_t proj_handle);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_SERIAL_HPP
