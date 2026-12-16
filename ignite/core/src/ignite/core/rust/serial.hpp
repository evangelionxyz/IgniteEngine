// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_SERIAL_HPP
#define IGN_CORE_RUST_SERIAL_HPP

#include "ignite/core/rust/ffi/serial.hpp"

namespace ignite::rust
{
    class Serial
    {
    public:
        static IgniteResult SerializeMetadataYaml(uint64_t handle, const char *path, Ignite_AssetType type, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Serialize_Metadata_Yaml(handle, path, type, out_buf, max_len);
        }
        static IgniteResult DeserializeMetadataYaml(const char *yaml, char *out_path, size_t max_len, Ignite_AssetType *type)
        {
            return ::Ignite_Rust_Deserialize_Metadata_Yaml(yaml, out_path, max_len, type);
        }
        static IgniteResult SerializeMetadataBinary(uint64_t handle, const char *path, Ignite_AssetType type, uint64_t *out_handle, const uint8_t **out_ptr, size_t *out_len)
        {
            return ::Ignite_Rust_Serialize_Metadata_Binary(handle, path, type, out_handle, out_ptr, out_len);
        }
        static size_t LoadAssetRegistryFile(const char *path) { return ::Ignite_Rust_Load_Asset_Registry_File(path); }
        static uint64_t LoadSceneFile(const char *path) { return ::Ignite_Rust_Scene_Load_File(path); }
        static uint32_t GetSceneVersion(uint64_t handle) { return ::Ignite_Rust_Scene_Get_Version(handle); }
        static size_t GetSceneEntityCount(uint64_t handle) { return ::Ignite_Rust_Scene_Get_Entity_Count(handle); }
        static IgniteResult SaveSceneFile(uint64_t handle, const char *path) { return ::Ignite_Rust_Scene_Save_File(handle, path); }
        static IgniteResult DeserializeSceneHierarchyJson(const char *path, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Scene_Deserialize_Hierarchy_Json(path, out_buf, max_len);
        }
        static IgniteResult ReleaseScene(uint64_t handle) { return ::Ignite_Rust_Scene_Release(handle); }
        static uint64_t LoadProjectFile(const char *path) { return ::Ignite_Rust_Project_File_Load(path); }
        static IgniteResult SaveProjectFile(uint64_t handle, const char *path) { return ::Ignite_Rust_Project_File_Save(handle, path); }
        static IgniteResult GetProjectFileName(uint64_t handle, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Project_File_Get_Name(handle, out_buf, max_len);
        }
        static uint16_t GetProjectFileServerPort(uint64_t handle) { return ::Ignite_Rust_Project_File_Get_Server_Port(handle); }
        static uint16_t GetProjectFileServerTickRate(uint64_t handle) { return ::Ignite_Rust_Project_File_Get_Server_Tick_Rate(handle); }
        static IgniteResult ReleaseProjectFile(uint64_t handle) { return ::Ignite_Rust_Project_File_Release(handle); }
    };
}

#endif // IGN_CORE_RUST_SERIAL_HPP
