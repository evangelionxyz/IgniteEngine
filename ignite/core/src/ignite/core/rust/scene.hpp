// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_RUST_SCENE_HPP
#define IGN_CORE_RUST_SCENE_HPP

#include "ignite/core/rust/ffi/scene.hpp"

namespace ignite::rust
{
    class Scene
    {
    public:
        static uint64_t Create(const char *name) { return ::Ignite_Rust_Scene_Create(name); }
        static IgniteResult Destroy(uint64_t handle) { return ::Ignite_Rust_Scene_Destroy(handle); }
        static uint64_t CreateEntity(uint64_t scene_handle, const char *name)
        {
            return ::Ignite_Rust_Scene_Create_Entity(scene_handle, name);
        }
        static IgniteResult DestroyEntity(uint64_t scene_handle, uint64_t entity_id)
        {
            return ::Ignite_Rust_Scene_Destroy_Entity(scene_handle, entity_id);
        }
    };

    class Entity
    {
    public:
        static IgniteResult GetName(uint64_t scene_handle, uint64_t entity_id, char *out_buf, size_t max_len)
        {
            return ::Ignite_Rust_Entity_Get_Name(scene_handle, entity_id, out_buf, max_len);
        }
        static IgniteResult SetTransform(uint64_t scene_handle, uint64_t entity_id, const float *pos, const float *rot, const float *scale)
        {
            return ::Ignite_Rust_Entity_Set_Transform(scene_handle, entity_id, pos, rot, scale);
        }
        static IgniteResult GetTransform(uint64_t scene_handle, uint64_t entity_id, float *out_pos, float *out_rot, float *out_scale)
        {
            return ::Ignite_Rust_Entity_Get_Transform(scene_handle, entity_id, out_pos, out_rot, out_scale);
        }
    };
}

#endif // IGN_CORE_RUST_SCENE_HPP
