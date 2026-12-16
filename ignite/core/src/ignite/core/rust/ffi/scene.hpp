// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_FFI_SCENE_HPP
#define IGN_CORE_RUST_FFI_SCENE_HPP

#include "ignite/core/result.hpp"
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t Ignite_Rust_Scene_Create(const char *name);
IgniteResult Ignite_Rust_Scene_Destroy(uint64_t scene_handle);
uint64_t Ignite_Rust_Scene_Create_Entity(uint64_t scene_handle, const char *name);
IgniteResult Ignite_Rust_Scene_Destroy_Entity(uint64_t scene_handle, uint64_t entity_id);
IgniteResult Ignite_Rust_Entity_Get_Name(uint64_t scene_handle, uint64_t entity_id, char *out_buf, size_t max_len);
IgniteResult Ignite_Rust_Entity_Set_Transform(uint64_t scene_handle, uint64_t entity_id, const float *pos, const float *rot, const float *scale);
IgniteResult Ignite_Rust_Entity_Get_Transform(uint64_t scene_handle, uint64_t entity_id, float *out_pos, float *out_rot, float *out_scale);

#ifdef __cplusplus
}
#endif

#endif // IGN_CORE_RUST_FFI_SCENE_HPP
