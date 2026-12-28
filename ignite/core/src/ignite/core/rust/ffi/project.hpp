// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_PROJECT_HPP
#define IGN_CORE_RUST_FFI_PROJECT_HPP

#include "ignite/core/result.hpp"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef void (*MochiSharpTickCallback)(float delta_time);

#ifdef __cplusplus
extern "C" {
#endif

uint64_t Ignite_Rust_Project_Create(const char *name, const char *dir_path);
IgniteResult Ignite_Rust_Project_Destroy(uint64_t proj_handle);
IgniteResult Ignite_Rust_Project_Get_Name(uint64_t proj_handle, char *out_buf, size_t max_len);
IgniteResult Ignite_Rust_Project_Get_Asset_Directory(uint64_t proj_handle, char *out_buf, size_t max_len);
IgniteResult Ignite_Rust_Script_Register_Tick_Callback(MochiSharpTickCallback cb);
IgniteResult Ignite_Rust_Script_Unregister_Tick_Callback(void);
bool Ignite_Rust_Script_Trigger_Tick(float delta_time);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_PROJECT_HPP
