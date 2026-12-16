// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_PROJECT_HPP
#define IGN_CORE_RUST_PROJECT_HPP

#include "ignite/core/rust/ffi/project.hpp"

namespace ignite::rust
{
    class Project
    {
    public:
        static uint64_t Create(const char *name, const char *dir_path) { return ::Ignite_Rust_Project_Create(name, dir_path); }
        static IgniteResult Destroy(uint64_t handle) { return ::Ignite_Rust_Project_Destroy(handle); }
        static IgniteResult GetName(uint64_t handle, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Project_Get_Name(handle, out_buf, max_len);
        }
        static IgniteResult GetAssetDirectory(uint64_t handle, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Project_Get_Asset_Directory(handle, out_buf, max_len);
        }
    };

    class Script
    {
    public:
        static IgniteResult RegisterTickCallback(MochiSharpTickCallback callback)
        {
            return ::Ignite_Rust_Script_Register_Tick_Callback(callback);
        }
        static IgniteResult UnregisterTickCallback() { return ::Ignite_Rust_Script_Unregister_Tick_Callback(); }
        static bool TriggerTick(float delta_time) { return ::Ignite_Rust_Script_Trigger_Tick(delta_time); }
    };
}

#endif // IGN_CORE_RUST_PROJECT_HPP
