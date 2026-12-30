// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "lua.hpp"
#include "lua_engine.hpp"

#include "ignite/core/application.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/graphics/vfx/effekseer_system.hpp"
#include "ignite/graphics/renderer/decal_pool.hpp"
#include "ignite/core/save_game.hpp"
#include "ignite/core/game_instance.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/net/network_manager.hpp"
#include "ignite/physics/2d/physics_2d.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/ai/nav_mesh.hpp"
#include "ignite/ai/nav_crowd.hpp"
#include "ignite/ai/behavior_tree.hpp"
#include "ignite/ai/ai_perception.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/terrain/terrain_material.hpp"

#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

extern "C"
{
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

namespace ignite::lua
{
    void SyncEntityWorldTransform(Entity entity);

    namespace
    {
        Scene *GetSceneUpvalue(lua_State *state)
        {
            if (Scene *activeScene = LuaVM::GetActiveScene(state))
            {
                return activeScene;
            }
            auto **scenePtr = static_cast<Scene **>(lua_touserdata(state, lua_upvalueindex(1)));
            return scenePtr ? *scenePtr : nullptr;
        }

        template<typename T>
        bool PushNewComponentRef(lua_State *state, Scene *scene, uint64_t id, ComponentType type, Entity entity)
        {
            if (!entity.HasComponent<T>())
            {
                entity.AddComponent<T>();
            }
            auto *component = static_cast<ComponentRef *>(lua_newuserdatauv(state, sizeof(ComponentRef), 0));
            *component = { scene, id, type };
            luaL_getmetatable(state, kComponentMetatable);
            lua_setmetatable(state, -2);
            return true;
        }

        // Vector helpers & metatable
        int DetectVecDim(lua_State *state, int index)
        {
            if (!lua_istable(state, index))
                return 0;
            lua_getfield(state, index, "w");
            const bool hasW = !lua_isnil(state, -1);
            lua_pop(state, 1);
            if (hasW) return 4;

            lua_getfield(state, index, "z");
            const bool hasZ = !lua_isnil(state, -1);
            lua_pop(state, 1);
            if (hasZ) return 3;

            lua_getfield(state, index, "y");
            const bool hasY = !lua_isnil(state, -1);
            lua_pop(state, 1);
            if (hasY) return 2;

            return static_cast<int>(lua_rawlen(state, index));
        }

        int PushVecResult(lua_State *state, const glm::vec4 &v, int dim)
        {
            if (dim <= 2)
                PushVector(state, glm::vec2(v.x, v.y));
            else if (dim == 3)
                PushVector(state, glm::vec3(v.x, v.y, v.z));
            else
                PushVector(state, v);
            return 1;
        }

        int VecAdd(lua_State *state)
        {
            const int dim = std::max(DetectVecDim(state, 1), DetectVecDim(state, 2));
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            return PushVecResult(state, a + b, dim == 0 ? 3 : dim);
        }

        int VecSub(lua_State *state)
        {
            const int dim = std::max(DetectVecDim(state, 1), DetectVecDim(state, 2));
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            return PushVecResult(state, a - b, dim == 0 ? 3 : dim);
        }

        int VecMul(lua_State *state)
        {
            if (lua_isnumber(state, 1))
            {
                const float s = static_cast<float>(lua_tonumber(state, 1));
                const int dim = DetectVecDim(state, 2);
                const glm::vec4 v = ReadVec4(state, 2);
                return PushVecResult(state, v * s, dim == 0 ? 3 : dim);
            }
            if (lua_isnumber(state, 2))
            {
                const int dim = DetectVecDim(state, 1);
                const glm::vec4 v = ReadVec4(state, 1);
                const float s = static_cast<float>(lua_tonumber(state, 2));
                return PushVecResult(state, v * s, dim == 0 ? 3 : dim);
            }
            const int dim = std::max(DetectVecDim(state, 1), DetectVecDim(state, 2));
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            return PushVecResult(state, a * b, dim == 0 ? 3 : dim);
        }

        int VecDiv(lua_State *state)
        {
            const int dim = DetectVecDim(state, 1);
            const glm::vec4 a = ReadVec4(state, 1);
            if (lua_isnumber(state, 2))
            {
                const float s = static_cast<float>(lua_tonumber(state, 2));
                return PushVecResult(state, s != 0.0f ? (a / s) : glm::vec4(0.0f), dim == 0 ? 3 : dim);
            }
            const glm::vec4 b = ReadVec4(state, 2);
            glm::vec4 r(0.0f);
            r.x = b.x != 0.0f ? a.x / b.x : 0.0f;
            r.y = b.y != 0.0f ? a.y / b.y : 0.0f;
            r.z = b.z != 0.0f ? a.z / b.z : 0.0f;
            r.w = b.w != 0.0f ? a.w / b.w : 0.0f;
            return PushVecResult(state, r, dim == 0 ? 3 : dim);
        }

        int VecUnm(lua_State *state)
        {
            const int dim = DetectVecDim(state, 1);
            const glm::vec4 a = ReadVec4(state, 1);
            return PushVecResult(state, -a, dim == 0 ? 3 : dim);
        }

        int VecLength(lua_State *state)
        {
            const int dim = DetectVecDim(state, 1);
            const glm::vec4 v = ReadVec4(state, 1);
            float len = 0.0f;
            if (dim <= 2) len = glm::length(glm::vec2(v));
            else if (dim == 3) len = glm::length(glm::vec3(v));
            else len = glm::length(v);
            lua_pushnumber(state, len);
            return 1;
        }

        int VecNormalized(lua_State *state)
        {
            const int dim = DetectVecDim(state, 1);
            const glm::vec4 v = ReadVec4(state, 1);
            if (dim <= 2)
            {
                const float len = glm::length(glm::vec2(v));
                PushVector(state, len > 1e-6f ? glm::vec2(v) / len : glm::vec2(0.0f));
                return 1;
            }
            if (dim == 3)
            {
                const float len = glm::length(glm::vec3(v));
                PushVector(state, len > 1e-6f ? glm::vec3(v) / len : glm::vec3(0.0f));
                return 1;
            }
            const float len = glm::length(v);
            PushVector(state, len > 1e-6f ? v / len : glm::vec4(0.0f));
            return 1;
        }

        int VecDot(lua_State *state)
        {
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            lua_pushnumber(state, a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
            return 1;
        }

        int VecCross(lua_State *state)
        {
            const glm::vec3 a = ReadVector(state, 1);
            const glm::vec3 b = ReadVector(state, 2);
            PushVector(state, glm::cross(a, b));
            return 1;
        }

        int VecDistance(lua_State *state)
        {
            const int dim = std::max(DetectVecDim(state, 1), DetectVecDim(state, 2));
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            if (dim <= 2)
                lua_pushnumber(state, glm::distance(glm::vec2(a), glm::vec2(b)));
            else
                lua_pushnumber(state, glm::distance(glm::vec3(a), glm::vec3(b)));
            return 1;
        }

        int VecLerp(lua_State *state)
        {
            const int dim = std::max(DetectVecDim(state, 1), DetectVecDim(state, 2));
            const glm::vec4 a = ReadVec4(state, 1);
            const glm::vec4 b = ReadVec4(state, 2);
            const float t = static_cast<float>(luaL_checknumber(state, 3));
            return PushVecResult(state, glm::mix(a, b, t), dim == 0 ? 3 : dim);
        }

        int VecIndex(lua_State *state)
        {
            const char *key = lua_tostring(state, 2);
            if (!key)
            {
                lua_pushnil(state);
                return 1;
            }
            if (strcmp(key, "length") == 0) { lua_pushcfunction(state, VecLength); return 1; }
            if (strcmp(key, "normalized") == 0) { lua_pushcfunction(state, VecNormalized); return 1; }
            if (strcmp(key, "dot") == 0) { lua_pushcfunction(state, VecDot); return 1; }
            if (strcmp(key, "cross") == 0) { lua_pushcfunction(state, VecCross); return 1; }
            if (strcmp(key, "distance") == 0) { lua_pushcfunction(state, VecDistance); return 1; }
            if (strcmp(key, "lerp") == 0) { lua_pushcfunction(state, VecLerp); return 1; }
            lua_pushnil(state);
            return 1;
        }

        int LuaVec2(lua_State *state)
        {
            if (lua_istable(state, 1))
            {
                PushVector(state, ReadVec2(state, 1));
                return 1;
            }
            const float x = static_cast<float>(luaL_optnumber(state, 1, 0.0));
            const float y = static_cast<float>(luaL_optnumber(state, 2, x));
            PushVector(state, glm::vec2(x, y));
            return 1;
        }

        int LuaVec3(lua_State *state)
        {
            if (lua_istable(state, 1))
            {
                PushVector(state, ReadVector(state, 1));
                return 1;
            }
            const float x = static_cast<float>(luaL_optnumber(state, 1, 0.0));
            const float y = static_cast<float>(luaL_optnumber(state, 2, lua_gettop(state) == 1 ? x : 0.0));
            const float z = static_cast<float>(luaL_optnumber(state, 3, lua_gettop(state) == 1 ? x : 0.0));
            PushVector(state, glm::vec3(x, y, z));
            return 1;
        }

        int LuaVec4(lua_State *state)
        {
            if (lua_istable(state, 1))
            {
                PushVector(state, ReadVec4(state, 1));
                return 1;
            }
            const float x = static_cast<float>(luaL_optnumber(state, 1, 0.0));
            const float y = static_cast<float>(luaL_optnumber(state, 2, lua_gettop(state) == 1 ? x : 0.0));
            const float z = static_cast<float>(luaL_optnumber(state, 3, lua_gettop(state) == 1 ? x : 0.0));
            const float w = static_cast<float>(luaL_optnumber(state, 4, 1.0));
            PushVector(state, glm::vec4(x, y, z, w));
            return 1;
        }

        int MathLerp(lua_State *state)
        {
            if (lua_istable(state, 1))
                return VecLerp(state);
            const float a = static_cast<float>(luaL_checknumber(state, 1));
            const float b = static_cast<float>(luaL_checknumber(state, 2));
            const float t = static_cast<float>(luaL_checknumber(state, 3));
            lua_pushnumber(state, glm::mix(a, b, t));
            return 1;
        }

        int MathClamp(lua_State *state)
        {
            const float v = static_cast<float>(luaL_checknumber(state, 1));
            const float lo = static_cast<float>(luaL_checknumber(state, 2));
            const float hi = static_cast<float>(luaL_checknumber(state, 3));
            lua_pushnumber(state, std::clamp(v, lo, hi));
            return 1;
        }

        int MathSmoothstep(lua_State *state)
        {
            const float e0 = static_cast<float>(luaL_checknumber(state, 1));
            const float e1 = static_cast<float>(luaL_checknumber(state, 2));
            const float x = static_cast<float>(luaL_checknumber(state, 3));
            lua_pushnumber(state, glm::smoothstep(e0, e1, x));
            return 1;
        }

        int MathDeg2Rad(lua_State *state)
        {
            lua_pushnumber(state, glm::radians(static_cast<float>(luaL_checknumber(state, 1))));
            return 1;
        }

        int MathRad2Deg(lua_State *state)
        {
            lua_pushnumber(state, glm::degrees(static_cast<float>(luaL_checknumber(state, 1))));
            return 1;
        }

        // Entity methods
        int EntityDestroy(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity)
            {
                SceneManager::DestroyEntity(ref->scene, entity);
            }
            return 0;
        }

        int EntityIsValid(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            lua_pushboolean(state, static_cast<bool>(ResolveEntity(ref->scene, ref->id)));
            return 1;
        }

        int EntityGetName(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity)
                lua_pushstring(state, entity.GetName().c_str());
            else
                lua_pushnil(state);
            return 1;
        }

        int EntityGetParent(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || entity.GetParentUUID() == UUID(0))
            {
                lua_pushnil(state);
                return 1;
            }
            Entity parent = SceneManager::GetEntity(ref->scene, entity.GetParentUUID());
            if (!parent)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, ref->scene, static_cast<uint64_t>(parent.GetUUID()));
            return 1;
        }

        int EntitySetParent(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            Entity child = ResolveEntity(ref->scene, ref->id);
            if (!child)
                return 0;

            if (lua_isnil(state, 2))
            {
                auto &childId = child.GetComponent<IDComponent>();
                if (childId.parent != UUID(0))
                {
                    if (Entity oldParent = SceneManager::GetEntity(ref->scene, childId.parent))
                    {
                        oldParent.GetComponent<IDComponent>().RemoveChild(childId.uuid);
                    }
                    childId.parent = UUID(0);
                }
                return 0;
            }

            auto *parentRef = static_cast<EntityRef *>(luaL_checkudata(state, 2, kEntityMetatable));
            Entity parent = ResolveEntity(parentRef->scene, parentRef->id);
            if (parent && parentRef->scene == ref->scene)
            {
                SceneManager::AddChild(ref->scene, parent, child);
            }
            return 0;
        }

        int EntityGetChildren(lua_State *state)
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            lua_newtable(state);
            if (!entity)
                return 1;

            int idx = 1;
            for (const UUID childUuid : entity.GetComponent<IDComponent>().children)
            {
                Entity child = SceneManager::GetEntity(ref->scene, childUuid);
                if (child)
                {
                    PushEntity(state, ref->scene, static_cast<uint64_t>(childUuid));
                    lua_rawseti(state, -2, idx++);
                }
            }
            return 1;
        }

        // Transform methods
        int TransformTranslate(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<TransformComponent>())
            {
                auto &tc = entity.GetComponent<TransformComponent>();
                if (lua_istable(state, 2))
                {
                    tc.local.translation += ReadVector(state, 2);
                }
                else
                {
                    const float x = static_cast<float>(luaL_checknumber(state, 2));
                    const float y = static_cast<float>(luaL_checknumber(state, 3));
                    const float z = static_cast<float>(luaL_optnumber(state, 4, 0.0));
                    tc.local.translation += glm::vec3(x, y, z);
                }
                tc.dirty = true;
                SyncEntityWorldTransform(entity);
            }
            return 0;
        }

        int TransformRotate(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<TransformComponent>())
            {
                auto &tc = entity.GetComponent<TransformComponent>();
                glm::vec3 eulerDeg(0.0f);
                if (lua_istable(state, 2))
                {
                    eulerDeg = ReadVector(state, 2);
                }
                else
                {
                    eulerDeg.x = static_cast<float>(luaL_checknumber(state, 2));
                    eulerDeg.y = static_cast<float>(luaL_checknumber(state, 3));
                    eulerDeg.z = static_cast<float>(luaL_optnumber(state, 4, 0.0));
                }
                const glm::quat delta = glm::quat(glm::radians(eulerDeg));
                tc.local.rotation = glm::normalize(delta * tc.local.rotation);
                tc.dirty = true;
                SyncEntityWorldTransform(entity);
            }
            return 0;
        }

        int TransformLookAt(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<TransformComponent>())
            {
                auto &tc = entity.GetComponent<TransformComponent>();
                const glm::vec3 target = ReadVector(state, 2);
                const glm::vec3 up = lua_istable(state, 3) ? ReadVector(state, 3) : glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 dir = target - tc.local.translation;
                if (glm::length2(dir) > 1e-8f)
                {
                    tc.local.rotation = glm::quatLookAt(glm::normalize(dir), glm::normalize(up));
                    tc.dirty = true;
                    SyncEntityWorldTransform(entity);
                }
            }
            return 0;
        }

        // Rigidbody3D methods
        int Rigidbody3DApplyForce(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 force = lua_istable(state, 2)
                ? ReadVector(state, 2)
                : glm::vec3(luaL_checknumber(state, 2), luaL_checknumber(state, 3), luaL_optnumber(state, 4, 0.0));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                {
                    actor->ActivateBody();
                    actor->AddForce(force);
                }
            }
            return 0;
        }

        int Rigidbody3DApplyForceAt(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 force = ReadVector(state, 2);
            const glm::vec3 point = ReadVector(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                {
                    actor->ActivateBody();
                    actor->AddForceAtPosition(force, point);
                }
            }
            return 0;
        }

        int Rigidbody3DApplyImpulse(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 impulse = lua_istable(state, 2)
                ? ReadVector(state, 2)
                : glm::vec3(luaL_checknumber(state, 2), luaL_checknumber(state, 3), luaL_optnumber(state, 4, 0.0));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                {
                    actor->ActivateBody();
                    actor->AddImpulse(impulse);
                }
            }
            return 0;
        }

        int Rigidbody3DApplyImpulseAt(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 impulse = ReadVector(state, 2);
            const glm::vec3 point = ReadVector(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                {
                    actor->ActivateBody();
                    actor->AddImpulseAtPosition(impulse, point);
                }
            }
            return 0;
        }

        int Rigidbody3DApplyTorque(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 torque = lua_istable(state, 2)
                ? ReadVector(state, 2)
                : glm::vec3(luaL_checknumber(state, 2), luaL_checknumber(state, 3), luaL_optnumber(state, 4, 0.0));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                {
                    actor->ActivateBody();
                    actor->AddTorque(torque);
                }
            }
            return 0;
        }

        int Rigidbody3DActivate(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                    actor->ActivateBody();
            }
            return 0;
        }

        int Rigidbody3DDeactivate(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RigidbodyComponent>())
            {
                if (auto actor = entity.GetComponent<RigidbodyComponent>().dynamicActor.lock())
                    actor->DeactivateBody();
            }
            return 0;
        }

        // CharacterController methods
        int CharacterMove(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 disp = ReadVector(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<CharacterControllerComponent>())
            {
                auto &cc = entity.GetComponent<CharacterControllerComponent>();
                cc.desiredVelocity = disp;
            }
            return 0;
        }

        int CharacterSetPosition(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 pos = ReadVector(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<CharacterControllerComponent>())
            {
                auto &cc = entity.GetComponent<CharacterControllerComponent>();
                if (auto actor = cc.character.lock())
                {
                    actor->SetPosition(pos);
                }
                if (entity.HasComponent<TransformComponent>())
                {
                    entity.GetComponent<TransformComponent>().local.translation = pos;
                    entity.GetComponent<TransformComponent>().dirty = true;
                    SyncEntityWorldTransform(entity);
                }
            }
            return 0;
        }

        int CharacterSetRotation(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 eulerDeg = lua_istable(state, 2)
                ? ReadVector(state, 2)
                : glm::vec3(luaL_optnumber(state, 2, 0.0), luaL_optnumber(state, 3, 0.0), luaL_optnumber(state, 4, 0.0));
            const glm::quat q(glm::radians(eulerDeg));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<CharacterControllerComponent>())
            {
                auto &cc = entity.GetComponent<CharacterControllerComponent>();
                if (auto actor = cc.character.lock())
                {
                    actor->SetRotation(q);
                }
                if (entity.HasComponent<TransformComponent>())
                {
                    entity.GetComponent<TransformComponent>().local.rotation = q;
                    entity.GetComponent<TransformComponent>().dirty = true;
                    SyncEntityWorldTransform(entity);
                }
            }
            return 0;
        }

        int CharacterRequestJump(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const float jumpSpeed = static_cast<float>(luaL_checknumber(state, 2));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<CharacterControllerComponent>())
                entity.GetComponent<CharacterControllerComponent>().RequestJump(jumpSpeed);
            return 0;
        }

        // SkeletalMesh / Animator methods
        void EnsureSkeletalRuntimeParam(SkeletalMeshComponent &c, const char *name, AnimParam::Type type)
        {
            if (AnimParam *existing = Animator::FindAnimParam(c.runtimeParams, name))
            {
                existing->type = type;
                return;
            }
            AnimParam param;
            param.name = name;
            param.type = type;
            c.runtimeParams[name] = std::move(param);
        }

        int SkeletalSetFloat(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const float val = static_cast<float>(luaL_checknumber(state, 3));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                EnsureSkeletalRuntimeParam(c, name, AnimParam::Type::Float);
                c.runtimeParams[name].floatVal = val;
            }
            return 0;
        }

        int SkeletalSetBool(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const bool val = lua_toboolean(state, 3) != 0;
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                EnsureSkeletalRuntimeParam(c, name, AnimParam::Type::Bool);
                c.runtimeParams[name].boolVal = val;
            }
            return 0;
        }

        int SkeletalSetTrigger(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const float bufferSec = static_cast<float>(luaL_optnumber(state, 3, 0.12));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                EnsureSkeletalRuntimeParam(c, name, AnimParam::Type::Trigger);
                c.runtimeParams[name].triggerPending = true;
                c.runtimeParams[name].triggerRemainingSec = bufferSec;
                if (c.runtimeAnimatorInstance)
                    c.runtimeAnimatorInstance->SetTrigger(name, bufferSec);
            }
            return 0;
        }

        int SkeletalResetTrigger(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                if (auto *p = Animator::FindAnimParam(c.runtimeParams, name); p && p->type == AnimParam::Type::Trigger)
                {
                    p->triggerPending = false;
                    p->triggerRemainingSec = 0.0f;
                }
                if (c.runtimeAnimatorInstance)
                    c.runtimeAnimatorInstance->ResetTrigger(name);
            }
            return 0;
        }

        int SkeletalSetInt(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const int val = static_cast<int>(luaL_checkinteger(state, 3));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                EnsureSkeletalRuntimeParam(c, name, AnimParam::Type::Int);
                c.runtimeParams[name].intVal = val;
            }
            return 0;
        }

        int SkeletalSetString(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const char *val = luaL_checkstring(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                EnsureSkeletalRuntimeParam(c, name, AnimParam::Type::String);
                c.runtimeParams[name].strVal = val;
            }
            return 0;
        }

        int SkeletalGetFloat(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            float out = 0.0f;
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                if (const AnimParam *p = Animator::FindAnimParam(entity.GetComponent<SkeletalMeshComponent>().runtimeParams, name))
                    out = p->floatVal;
            }
            lua_pushnumber(state, out);
            return 1;
        }

        int SkeletalGetBool(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            bool out = false;
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                if (const AnimParam *p = Animator::FindAnimParam(entity.GetComponent<SkeletalMeshComponent>().runtimeParams, name))
                    out = p->boolVal;
            }
            lua_pushboolean(state, out);
            return 1;
        }

        int SkeletalGetInt(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            int out = 0;
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                if (const AnimParam *p = Animator::FindAnimParam(entity.GetComponent<SkeletalMeshComponent>().runtimeParams, name))
                    out = p->intVal;
            }
            lua_pushinteger(state, out);
            return 1;
        }

        int SkeletalPlayState(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *stateName = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
            {
                auto &c = entity.GetComponent<SkeletalMeshComponent>();
                c.currentStateName = stateName;
                c.stateElapsed = 0.0f;
                c.stateNormalized = 0.0f;
                c.isTransitioning = false;
                c.transitionTargetState.clear();
                c.transitionElapsed = 0.0f;
            }
            return 0;
        }

        // AudioSource helpers & methods
        Ref<FmodSound> GetAudioSound(Scene *scene, const AudioSourceComponent &c)
        {
            if (!scene || !scene->GetAssetManager() || c.handle == AssetHandle(0))
                return nullptr;
            return scene->GetAssetManager()->GetAsset<FmodSound>(c.handle);
        }

        int AudioSourcePlay(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<AudioSourceComponent>())
            {
                const auto &c = entity.GetComponent<AudioSourceComponent>();
                if (auto sound = GetAudioSound(ref->scene, c))
                {
                    FMOD_MODE mode = sound->GetMode();
                    mode = c.loop ? ((mode & ~FMOD_LOOP_OFF) | FMOD_LOOP_NORMAL) : ((mode & ~FMOD_LOOP_NORMAL) | FMOD_LOOP_OFF);
                    sound->SetMode(mode);
                    sound->SetSpatial(c.spatial);
                    if (c.spatial && entity.HasComponent<TransformComponent>())
                    {
                        sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                        sound->Set3DAttributes(entity.GetComponent<TransformComponent>().world.translation, glm::vec3(0.0f));
                    }
                    sound->Play();
                    sound->SetVolume(c.volume);
                    sound->SetPitch(c.pitch);
                    sound->SetPan(c.pan);
                    if (c.spatial && entity.HasComponent<TransformComponent>())
                    {
                        sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                        sound->Set3DAttributes(entity.GetComponent<TransformComponent>().world.translation, glm::vec3(0.0f));
                    }
                }
            }
            return 0;
        }

        int AudioSourceStop(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<AudioSourceComponent>())
            {
                if (auto sound = GetAudioSound(ref->scene, entity.GetComponent<AudioSourceComponent>()))
                    sound->Stop();
            }
            return 0;
        }

        int AudioSourcePause(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<AudioSourceComponent>())
            {
                if (auto sound = GetAudioSound(ref->scene, entity.GetComponent<AudioSourceComponent>()))
                    sound->Pause();
            }
            return 0;
        }

        int AudioSourceResume(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<AudioSourceComponent>())
            {
                if (auto sound = GetAudioSound(ref->scene, entity.GetComponent<AudioSourceComponent>()))
                    sound->Resume();
            }
            return 0;
        }

        int MeshSetPrimitive(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *typeStr = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<StaticMeshComponent>())
            {
                EMeshType meshType = EMeshType::CUBE;
                if (Renderer::ParseMeshType(typeStr, meshType))
                {
                    entity.GetComponent<StaticMeshComponent>().handle = Renderer::GetDefaultMeshHandle(meshType);
                }
            }
            return 0;
        }

        int NetMarkDirty(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const uint32_t mask = static_cast<uint32_t>(luaL_optinteger(state, 2, NetComp_All));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<NetworkIdentityComponent>())
            {
                entity.GetComponent<NetworkIdentityComponent>().MarkDirty(mask);
            }
            return 0;
        }

        int ParticlePlay(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<ParticleSystemComponent>())
            {
                entity.GetComponent<ParticleSystemComponent>().isPlaying = true;
            }
            return 0;
        }

        int ParticleStop(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<ParticleSystemComponent>())
            {
                entity.GetComponent<ParticleSystemComponent>().isPlaying = false;
            }
            return 0;
        }

        int ParticleRestart(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<ParticleSystemComponent>())
            {
                auto &pc = entity.GetComponent<ParticleSystemComponent>();
                pc.isPlaying = true;
                pc.system = nullptr; // forces recreation & buffer reset on next frame
            }
            return 0;
        }

        int NavAgentSetTarget(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const glm::vec3 target = ReadVector(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<NavAgentComponent>())
            {
                auto &ag = entity.GetComponent<NavAgentComponent>();
                ag.targetPosition = target;
                ag.hasTarget = true;
            }
            return 0;
        }

        int NavAgentClearTarget(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<NavAgentComponent>())
            {
                auto &ag = entity.GetComponent<NavAgentComponent>();
                ag.hasTarget = false;
            }
            return 0;
        }

        // ---- SkeletalMesh Montage helpers ----
        int SkeletalPlayMontage(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<SkeletalMeshComponent>() || !ref->scene)
                return 0;

            AssetHandle montageHandle(0);
            if (lua_isinteger(state, 2))
            {
                montageHandle = AssetHandle(static_cast<uint64_t>(lua_tointeger(state, 2)));
            }
            else if (lua_isstring(state, 2))
            {
                const std::string path = lua_tostring(state, 2);
                if (auto *am = ref->scene->GetAssetManager())
                    montageHandle = am->GetAssetHandle(path);
            }
            const float blendIn = static_cast<float>(luaL_optnumber(state, 3, 0.1));
            const float blendOut = static_cast<float>(luaL_optnumber(state, 4, 0.15));
            const float weight = static_cast<float>(luaL_optnumber(state, 5, 1.0));
            const bool loop = lua_gettop(state) >= 6 ? (lua_toboolean(state, 6) != 0) : false;

            if (montageHandle != AssetHandle(0))
            {
                entity.GetComponent<SkeletalMeshComponent>().PlayMontage(montageHandle, blendIn, blendOut, weight, loop);
            }
            return 0;
        }

        int SkeletalStopMontage(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<SkeletalMeshComponent>())
                entity.GetComponent<SkeletalMeshComponent>().StopMontage();
            return 0;
        }

        // ---- Ragdoll methods ----
        int RagdollAddImpulse(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<RagdollComponent>())
                return 0;
            const glm::vec3 impulse = ReadVector(state, 2);
            const int32_t jointIdx = static_cast<int32_t>(luaL_optinteger(state, 3, -1));
            auto &rc = entity.GetComponent<RagdollComponent>();
            if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
            {
                rc.runtimeRagdoll->AddImpulse(impulse, jointIdx);
            }
            else
            {
                rc.hasPendingImpulse = true;
                rc.pendingImpulseAtPosition = false;
                rc.pendingImpulse = impulse;
                rc.pendingImpulseJointIndex = jointIdx;
            }
            return 0;
        }

        int RagdollAddImpulseAtPosition(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<RagdollComponent>())
            {
                lua_pushboolean(state, false);
                return 1;
            }
            const glm::vec3 impulse = ReadVector(state, 2);
            const glm::vec3 worldPos = ReadVector(state, 3);
            auto &rc = entity.GetComponent<RagdollComponent>();
            if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
            {
                const bool ok = rc.runtimeRagdoll->AddImpulseAtPosition(impulse, worldPos);
                lua_pushboolean(state, ok);
            }
            else
            {
                rc.hasPendingImpulse = true;
                rc.pendingImpulseAtPosition = true;
                rc.pendingImpulse = impulse;
                rc.pendingImpulseWorldPos = worldPos;
                lua_pushboolean(state, true);
            }
            return 1;
        }

        int RagdollFindNearestJoint(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<RagdollComponent>())
            {
                lua_pushinteger(state, -1);
                return 1;
            }
            const glm::vec3 worldPos = ReadVector(state, 2);
            auto &rc = entity.GetComponent<RagdollComponent>();
            const int32_t j = (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                ? rc.runtimeRagdoll->FindNearestJointIndex(worldPos)
                : -1;
            lua_pushinteger(state, j);
            return 1;
        }

        int RagdollGetHipsPosition(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<RagdollComponent>())
            {
                auto &rc = entity.GetComponent<RagdollComponent>();
                if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                {
                    PushVector(state, rc.runtimeRagdoll->GetHipsWorldPosition());
                    return 1;
                }
            }
            if (entity && entity.HasComponent<TransformComponent>())
                PushVector(state, entity.GetComponent<TransformComponent>().world.translation);
            else
                PushVector(state, glm::vec3(0.0f));
            return 1;
        }

        int RagdollGetAverageSpeed(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            float spd = 0.0f;
            if (entity && entity.HasComponent<RagdollComponent>())
            {
                auto &rc = entity.GetComponent<RagdollComponent>();
                if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                    spd = rc.runtimeRagdoll->GetAverageSpeed();
            }
            lua_pushnumber(state, spd);
            return 1;
        }

        int RagdollIsSettled(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            const float thresh = static_cast<float>(luaL_optnumber(state, 2, 0.2));
            const float timeSec = static_cast<float>(luaL_optnumber(state, 3, 0.45));
            bool settled = false;
            if (entity && entity.HasComponent<RagdollComponent>())
            {
                auto &rc = entity.GetComponent<RagdollComponent>();
                settled = rc.runtimeRagdoll && rc.runtimeRagdoll->IsSettled(thresh, timeSec);
            }
            lua_pushboolean(state, settled);
            return 1;
        }

        int RagdollIsFaceUp(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            bool faceUp = true;
            if (entity && entity.HasComponent<RagdollComponent>())
            {
                auto &rc = entity.GetComponent<RagdollComponent>();
                if (rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                    faceUp = rc.runtimeRagdoll->IsFaceUp();
            }
            lua_pushboolean(state, faceUp);
            return 1;
        }

        // ---- BehaviorTree userdata & methods ----
        constexpr const char *kBTNodeMetatable = "Ignite.BTNode";
        struct BTNodeUserdata
        {
            Ref<BTNode> node;
        };

        int BTNodeGC(lua_State *state)
        {
            auto *ud = static_cast<BTNodeUserdata *>(luaL_checkudata(state, 1, kBTNodeMetatable));
            ud->~BTNodeUserdata();
            return 0;
        }

        void PushBTNode(lua_State *state, Ref<BTNode> node)
        {
            void *mem = lua_newuserdatauv(state, sizeof(BTNodeUserdata), 0);
            new (mem) BTNodeUserdata{ std::move(node) };
            if (luaL_newmetatable(state, kBTNodeMetatable))
            {
                lua_pushcfunction(state, BTNodeGC);
                lua_setfield(state, -2, "__gc");
            }
            lua_setmetatable(state, -2);
        }

        Ref<BTNode> ReadBTNode(lua_State *state, int index)
        {
            auto *ud = static_cast<BTNodeUserdata *>(luaL_checkudata(state, index, kBTNodeMetatable));
            return ud ? ud->node : nullptr;
        }

        void AddBTChildrenFromTable(lua_State *state, int tableIdx, BTCompositeNode &comp)
        {
            if (!lua_istable(state, tableIdx))
                return;
            const lua_Integer n = static_cast<lua_Integer>(lua_rawlen(state, tableIdx));
            for (lua_Integer i = 1; i <= n; ++i)
            {
                lua_rawgeti(state, tableIdx, i);
                if (auto *ud = static_cast<BTNodeUserdata *>(luaL_testudata(state, -1, kBTNodeMetatable)))
                {
                    if (ud->node) comp.AddChild(ud->node);
                }
                lua_pop(state, 1);
            }
        }

        int LuaBTReactiveSelector(lua_State *state)
        {
            const std::string name = luaL_optstring(state, 1, "ReactiveSelector");
            auto node = CreateRef<BTReactiveSelector>(name);
            if (lua_gettop(state) >= 2)
                AddBTChildrenFromTable(state, 2, *node);
            PushBTNode(state, node);
            return 1;
        }

        int LuaBTSelector(lua_State *state)
        {
            const std::string name = luaL_optstring(state, 1, "Selector");
            auto node = CreateRef<BTSelector>(name, false);
            if (lua_gettop(state) >= 2)
                AddBTChildrenFromTable(state, 2, *node);
            PushBTNode(state, node);
            return 1;
        }

        int LuaBTSequence(lua_State *state)
        {
            const std::string name = luaL_optstring(state, 1, "Sequence");
            auto node = CreateRef<BTSequence>(name);
            if (lua_gettop(state) >= 2)
                AddBTChildrenFromTable(state, 2, *node);
            PushBTNode(state, node);
            return 1;
        }

        int LuaBTWait(lua_State *state)
        {
            const std::string name = luaL_optstring(state, 1, "Wait");
            const float dur = static_cast<float>(luaL_optnumber(state, 2, 1.0));
            PushBTNode(state, CreateRef<BTWait>(dur, name));
            return 1;
        }

        struct LuaCallbackRef
        {
            lua_State *L = nullptr;
            int ref = LUA_NOREF;
            ~LuaCallbackRef()
            {
                if (L && ref != LUA_NOREF)
                    luaL_unref(L, LUA_REGISTRYINDEX, ref);
            }
        };

        int LuaBTCondition(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            luaL_checktype(state, 2, LUA_TFUNCTION);
            lua_pushvalue(state, 2);
            auto cb = std::make_shared<LuaCallbackRef>();
            cb->L = state;
            cb->ref = luaL_ref(state, LUA_REGISTRYINDEX);
            PushBTNode(state, CreateRef<BTCondition>([cb](BTContext &ctx) -> bool
            {
                if (!cb->L || cb->ref == LUA_NOREF)
                    return false;
                lua_rawgeti(cb->L, LUA_REGISTRYINDEX, cb->ref);
                lua_pushnumber(cb->L, ctx.deltaTime);
                if (lua_pcall(cb->L, 1, 1, 0) != LUA_OK)
                {
                    LOG_ERROR("[Lua BT Condition] {}", lua_tostring(cb->L, -1));
                    lua_pop(cb->L, 1);
                    return false;
                }
                const bool res = lua_toboolean(cb->L, -1) != 0;
                lua_pop(cb->L, 1);
                return res;
            }, name));
            return 1;
        }

        int LuaBTAction(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            luaL_checktype(state, 2, LUA_TFUNCTION);
            lua_pushvalue(state, 2);
            auto cb = std::make_shared<LuaCallbackRef>();
            cb->L = state;
            cb->ref = luaL_ref(state, LUA_REGISTRYINDEX);
            PushBTNode(state, CreateRef<BTAction>([cb](BTContext &ctx) -> BTStatus
            {
                if (!cb->L || cb->ref == LUA_NOREF)
                    return BTStatus::Failure;
                lua_rawgeti(cb->L, LUA_REGISTRYINDEX, cb->ref);
                lua_pushnumber(cb->L, ctx.deltaTime);
                if (lua_pcall(cb->L, 1, 1, 0) != LUA_OK)
                {
                    LOG_ERROR("[Lua BT Action] {}", lua_tostring(cb->L, -1));
                    lua_pop(cb->L, 1);
                    return BTStatus::Failure;
                }
                BTStatus status = BTStatus::Success;
                if (lua_isstring(cb->L, -1))
                {
                    const char *s = lua_tostring(cb->L, -1);
                    if (strcmp(s, "running") == 0) status = BTStatus::Running;
                    else if (strcmp(s, "failure") == 0) status = BTStatus::Failure;
                }
                else if (lua_isboolean(cb->L, -1))
                {
                    status = lua_toboolean(cb->L, -1) ? BTStatus::Success : BTStatus::Failure;
                }
                lua_pop(cb->L, 1);
                return status;
            }, name));
            return 1;
        }

        int LuaBTParallel(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            auto node = CreateRef<BTParallel>(name, 1);
            if (lua_istable(state, 2))
            {
                const int len = static_cast<int>(lua_rawlen(state, 2));
                for (int i = 1; i <= len; ++i)
                {
                    lua_rawgeti(state, 2, i);
                    if (auto *ud = static_cast<BTNodeUserdata *>(luaL_testudata(state, -1, kBTNodeMetatable)))
                        if (ud->node) node->AddChild(ud->node);
                    lua_pop(state, 1);
                }
            }
            PushBTNode(state, node);
            return 1;
        }

        int LuaBTInverter(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            auto *ud = static_cast<BTNodeUserdata *>(luaL_checkudata(state, 2, kBTNodeMetatable));
            PushBTNode(state, CreateRef<BTInverter>(ud->node, name));
            return 1;
        }

        int LuaBTRepeater(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            auto *ud = static_cast<BTNodeUserdata *>(luaL_checkudata(state, 2, kBTNodeMetatable));
            const uint32_t maxCount = static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_optinteger(state, 3, 0)));
            PushBTNode(state, CreateRef<BTRepeater>(ud->node, maxCount, name));
            return 1;
        }

        int LuaBTCooldown(lua_State *state)
        {
            const std::string name = luaL_checkstring(state, 1);
            auto *ud = static_cast<BTNodeUserdata *>(luaL_checkudata(state, 2, kBTNodeMetatable));
            const float secs = static_cast<float>(luaL_optnumber(state, 3, 1.0));
            PushBTNode(state, CreateRef<BTCooldown>(ud->node, secs, name));
            return 1;
        }

        int LuaNavMeshSampleNearestPoint(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene || !scene->registry) { lua_pushnil(state); return 1; }
            const glm::vec3 worldPos = ReadVector(state, 1);
            const float maxRadius = static_cast<float>(luaL_optnumber(state, 2, 10.0));
            for (entt::entity e : scene->registry->view<NavMeshComponent>())
            {
                auto &nmc = scene->registry->get<NavMeshComponent>(e);
                glm::vec3 nearest(0.0f);
                if (nmc.navMesh && nmc.navMesh->SampleNearestPoint(worldPos, nearest, maxRadius))
                {
                    PushVector(state, nearest);
                    return 1;
                }
            }
            lua_pushnil(state);
            return 1;
        }

        int LuaAIEmitNoiseStimulus(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const glm::vec3 pos = ReadVector(state, 1);
            const float radius = static_cast<float>(luaL_optnumber(state, 2, 15.0));
            uint64_t sourceId = 0;
            if (auto *eref = static_cast<EntityRef *>(luaL_testudata(state, 3, kEntityMetatable)))
                sourceId = static_cast<uint64_t>(eref->id);
            else if (lua_isinteger(state, 3))
                sourceId = static_cast<uint64_t>(lua_tointeger(state, 3));
            scene->EmitNoiseStimulus(pos, radius, sourceId);
            return 0;
        }

        int LuaTimerAfter(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) { lua_pushinteger(state, 0); return 1; }
            const float delay = static_cast<float>(luaL_checknumber(state, 1));
            luaL_checktype(state, 2, LUA_TFUNCTION);
            uint64_t ownerId = 0;
            if (auto *eref = static_cast<EntityRef *>(luaL_testudata(state, 3, kEntityMetatable)))
                ownerId = static_cast<uint64_t>(eref->id);
            lua_pushvalue(state, 2);
            auto cb = std::make_shared<LuaCallbackRef>();
            cb->L = state;
            cb->ref = luaL_ref(state, LUA_REGISTRYINDEX);
            const ScheduledTaskId id = scene->GetScriptScheduler().ScheduleAfter(delay, [cb]()
            {
                if (!cb->L || cb->ref == LUA_NOREF) return;
                lua_rawgeti(cb->L, LUA_REGISTRYINDEX, cb->ref);
                if (lua_pcall(cb->L, 0, 0, 0) != LUA_OK)
                {
                    LOG_ERROR("[Lua Timer.After] {}", lua_tostring(cb->L, -1));
                    lua_pop(cb->L, 1);
                }
            }, ownerId);
            lua_pushinteger(state, static_cast<lua_Integer>(id));
            return 1;
        }

        int LuaTimerEvery(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) { lua_pushinteger(state, 0); return 1; }
            const float interval = static_cast<float>(luaL_checknumber(state, 1));
            luaL_checktype(state, 2, LUA_TFUNCTION);
            const uint32_t maxRepeats = static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_optinteger(state, 3, 0)));
            uint64_t ownerId = 0;
            if (auto *eref = static_cast<EntityRef *>(luaL_testudata(state, 4, kEntityMetatable)))
                ownerId = static_cast<uint64_t>(eref->id);
            lua_pushvalue(state, 2);
            auto cb = std::make_shared<LuaCallbackRef>();
            cb->L = state;
            cb->ref = luaL_ref(state, LUA_REGISTRYINDEX);
            const ScheduledTaskId id = scene->GetScriptScheduler().ScheduleEvery(interval, [cb]()
            {
                if (!cb->L || cb->ref == LUA_NOREF) return;
                lua_rawgeti(cb->L, LUA_REGISTRYINDEX, cb->ref);
                if (lua_pcall(cb->L, 0, 0, 0) != LUA_OK)
                {
                    LOG_ERROR("[Lua Timer.Every] {}", lua_tostring(cb->L, -1));
                    lua_pop(cb->L, 1);
                }
            }, maxRepeats, ownerId);
            lua_pushinteger(state, static_cast<lua_Integer>(id));
            return 1;
        }

        int LuaTimerNextFrame(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) { lua_pushinteger(state, 0); return 1; }
            luaL_checktype(state, 1, LUA_TFUNCTION);
            uint64_t ownerId = 0;
            if (auto *eref = static_cast<EntityRef *>(luaL_testudata(state, 2, kEntityMetatable)))
                ownerId = static_cast<uint64_t>(eref->id);
            lua_pushvalue(state, 1);
            auto cb = std::make_shared<LuaCallbackRef>();
            cb->L = state;
            cb->ref = luaL_ref(state, LUA_REGISTRYINDEX);
            const ScheduledTaskId id = scene->GetScriptScheduler().ScheduleNextFrame([cb]()
            {
                if (!cb->L || cb->ref == LUA_NOREF) return;
                lua_rawgeti(cb->L, LUA_REGISTRYINDEX, cb->ref);
                if (lua_pcall(cb->L, 0, 0, 0) != LUA_OK)
                {
                    LOG_ERROR("[Lua Timer.NextFrame] {}", lua_tostring(cb->L, -1));
                    lua_pop(cb->L, 1);
                }
            }, ownerId);
            lua_pushinteger(state, static_cast<lua_Integer>(id));
            return 1;
        }

        int LuaTimerCancel(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            const ScheduledTaskId id = static_cast<ScheduledTaskId>(luaL_checkinteger(state, 1));
            lua_pushboolean(state, scene && scene->GetScriptScheduler().Cancel(id));
            return 1;
        }

        int LuaTimerPause(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            const ScheduledTaskId id = static_cast<ScheduledTaskId>(luaL_checkinteger(state, 1));
            lua_pushboolean(state, scene && scene->GetScriptScheduler().Pause(id));
            return 1;
        }

        int LuaTimerResume(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            const ScheduledTaskId id = static_cast<ScheduledTaskId>(luaL_checkinteger(state, 1));
            lua_pushboolean(state, scene && scene->GetScriptScheduler().Resume(id));
            return 1;
        }

        int LuaTimerCancelAllForEntity(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            uint64_t ownerId = 0;
            if (auto *eref = static_cast<EntityRef *>(luaL_testudata(state, 1, kEntityMetatable)))
                ownerId = static_cast<uint64_t>(eref->id);
            else
                ownerId = static_cast<uint64_t>(luaL_checkinteger(state, 1));
            scene->GetScriptScheduler().CancelAllForEntity(ownerId);
            return 0;
        }

        // Ignite.EnhancedInput
        int LuaEIPushContext(lua_State *state)
        {
            const int32_t priority = static_cast<int32_t>(luaL_optinteger(state, 2, 0));
            if (lua_isinteger(state, 1))
                InputSystem::GetEnhancedInput().PushContextHandle(AssetHandle(static_cast<uint64_t>(lua_tointeger(state, 1))), priority);
            else if (lua_isstring(state, 1))
            {
                const char *path = lua_tostring(state, 1);
                if (auto *am = AssetManager::GetInstance())
                {
                    const AssetHandle h = am->GetAssetHandle(std::filesystem::path(path));
                    if (h != AssetHandle(0)) InputSystem::GetEnhancedInput().PushContextHandle(h, priority);
                }
            }
            return 0;
        }
        int LuaEIPopContext(lua_State *state)
        {
            if (lua_isinteger(state, 1))
                InputSystem::GetEnhancedInput().PopContext(AssetHandle(static_cast<uint64_t>(lua_tointeger(state, 1))));
            else if (lua_isstring(state, 1))
                InputSystem::GetEnhancedInput().PopContextByName(lua_tostring(state, 1));
            return 0;
        }
        int LuaEIClearContexts(lua_State *) { InputSystem::GetEnhancedInput().ClearContexts(); return 0; }
        int LuaEIGetBool(lua_State *state) { lua_pushboolean(state, InputSystem::GetEnhancedInput().GetBool(luaL_checkstring(state, 1))); return 1; }
        int LuaEIGetAxis1D(lua_State *state) { lua_pushnumber(state, InputSystem::GetEnhancedInput().GetAxis1D(luaL_checkstring(state, 1))); return 1; }
        int LuaEIGetAxis2D(lua_State *state) { PushVector(state, InputSystem::GetEnhancedInput().GetAxis2D(luaL_checkstring(state, 1))); return 1; }
        int LuaEIGetHoldProgress(lua_State *state) { lua_pushnumber(state, InputSystem::GetEnhancedInput().GetHoldProgress(luaL_checkstring(state, 1))); return 1; }
        int LuaEIGetActiveDevice(lua_State *state) { lua_pushstring(state, EnhancedInputSubsystem::DeviceTypeToString(InputSystem::GetActiveDeviceType())); return 1; }
        int LuaEIRumble(lua_State *state)
        {
            const float lo = static_cast<float>(luaL_checknumber(state, 1));
            const float hi = static_cast<float>(luaL_checknumber(state, 2));
            const uint32_t ms = static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_checkinteger(state, 3)));
            lua_pushboolean(state, InputSystem::SetGamepadRumble(lo, hi, ms));
            return 1;
        }

        int BTCompSetRoot(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<BehaviorTreeComponent>())
                return 0;
            auto &btc = entity.GetComponent<BehaviorTreeComponent>();
            if (!btc.runner)
                btc.runner = CreateRef<BehaviorTreeRunner>();
            if (lua_isnil(state, 2))
                btc.runner->SetRoot(nullptr);
            else
                btc.runner->SetRoot(ReadBTNode(state, 2));
            return 0;
        }

        int BTCompReset(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<BehaviorTreeComponent>())
            {
                auto &btc = entity.GetComponent<BehaviorTreeComponent>();
                if (btc.runner) btc.runner->Reset();
                btc.perception.Reset();
            }
            return 0;
        }

        int BTCompUpdatePerception(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<BehaviorTreeComponent>() || !entity.HasComponent<TransformComponent>() || !ref->scene)
                return 0;
            auto &btc = entity.GetComponent<BehaviorTreeComponent>();
            const auto &tr = entity.GetComponent<TransformComponent>();
            const glm::vec3 targetPos = ReadVector(state, 2);
            const uint64_t targetUuid = static_cast<uint64_t>(luaL_optinteger(state, 3, 0));
            const float dt = static_cast<float>(luaL_optnumber(state, 4, 0.016));
            const glm::vec3 fwd = tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
            Blackboard *bb = btc.runner ? &btc.runner->GetBlackboard() : nullptr;
            btc.perception.UpdateSight(tr.world.translation, fwd, targetPos, targetUuid, dt, ref->scene->GetPhysics3D(), ref->id, bb);
            return 0;
        }

        int BTCompNotifySound(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (!entity || !entity.HasComponent<BehaviorTreeComponent>() || !entity.HasComponent<TransformComponent>())
                return 0;
            auto &btc = entity.GetComponent<BehaviorTreeComponent>();
            const auto &tr = entity.GetComponent<TransformComponent>();
            const glm::vec3 soundPos = ReadVector(state, 2);
            const float soundRadius = static_cast<float>(luaL_optnumber(state, 3, 18.0));
            Blackboard *bb = btc.runner ? &btc.runner->GetBlackboard() : nullptr;
            btc.perception.NotifySound(tr.world.translation, soundPos, soundRadius, bb);
            return 0;
        }

        int BTCompSetBBBool(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Set<bool>(luaL_checkstring(state, 2), lua_toboolean(state, 3) != 0);
            return 0;
        }

        int BTCompGetBBBool(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            bool v = lua_gettop(state) >= 3 ? (lua_toboolean(state, 3) != 0) : false;
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                v = entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Get<bool>(luaL_checkstring(state, 2), v);
            lua_pushboolean(state, v);
            return 1;
        }

        int BTCompSetBBFloat(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Set<float>(luaL_checkstring(state, 2), static_cast<float>(luaL_checknumber(state, 3)));
            return 0;
        }

        int BTCompGetBBFloat(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            float v = static_cast<float>(luaL_optnumber(state, 3, 0.0));
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                v = entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Get<float>(luaL_checkstring(state, 2), v);
            lua_pushnumber(state, v);
            return 1;
        }

        int BTCompSetBBVec3(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Set<glm::vec3>(luaL_checkstring(state, 2), ReadVector(state, 3));
            return 0;
        }

        int BTCompGetBBVec3(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            glm::vec3 v(0.0f);
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && entity.GetComponent<BehaviorTreeComponent>().runner)
                v = entity.GetComponent<BehaviorTreeComponent>().runner->GetBlackboard().Get<glm::vec3>(luaL_checkstring(state, 2), v);
            PushVector(state, v);
            return 1;
        }

        // ---- Ignite.NavMesh helpers ----
        NavMesh *FindActiveSceneNavMesh(Scene *scene, Entity *outEntity = nullptr)
        {
            if (!scene || !scene->registry)
                return nullptr;
            for (entt::entity e : scene->registry->view<NavMeshComponent>())
            {
                auto &nmc = scene->registry->get<NavMeshComponent>(e);
                if (outEntity) *outEntity = Entity{ e, scene };
                if (!nmc.navMesh) nmc.navMesh = CreateRef<NavMesh>();
                return nmc.navMesh.get();
            }
            return nullptr;
        }

        int LuaNavMeshBake(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            Entity nmEnt;
            if (FindActiveSceneNavMesh(scene, &nmEnt) && nmEnt.IsValid())
                lua_pushboolean(state, scene->BakeNavMesh(nmEnt));
            else
                lua_pushboolean(state, false);
            return 1;
        }

        int LuaNavMeshFindPath(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            if (!nm || !nm->IsBuilt())
            {
                lua_pushnil(state);
                return 1;
            }
            std::vector<glm::vec3> path;
            if (!nm->FindPath(ReadVector(state, 1), ReadVector(state, 2), path, true))
            {
                lua_pushnil(state);
                return 1;
            }
            lua_createtable(state, static_cast<int>(path.size()), 0);
            for (size_t i = 0; i < path.size(); ++i)
            {
                PushVector(state, path[i]);
                lua_rawseti(state, -2, static_cast<lua_Integer>(i + 1));
            }
            return 1;
        }

        int LuaNavMeshFindRandomPoint(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            glm::vec3 pt(0.0f);
            if (nm && nm->IsBuilt() && nm->FindRandomPointInRadius(ReadVector(state, 1), static_cast<float>(luaL_optnumber(state, 2, 8.0)), pt))
                PushVector(state, pt);
            else
                lua_pushnil(state);
            return 1;
        }

        int LuaNavMeshFindCoverPoint(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            if (!nm || !nm->IsBuilt())
            {
                lua_pushnil(state);
                return 1;
            }
            const glm::vec3 agentPos = ReadVector(state, 1);
            const glm::vec3 threatPos = ReadVector(state, 2);
            const float radius = static_cast<float>(luaL_optnumber(state, 3, 12.0));
            glm::vec3 cover(0.0f);
            physics::Physics3D *phys = scene->GetPhysics3D();
            auto coverChecker = [phys](const glm::vec3 &cand, const glm::vec3 &threat) -> bool
            {
                if (!phys)
                    return false;
                const glm::vec3 from = cand + glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 to = threat + glm::vec3(0.0f, 1.2f, 0.0f);
                const glm::vec3 d = to - from;
                const float len = glm::length(d);
                if (len < 1.0f)
                    return false;
                Ray ray(from, d / len);
                RaycastHit hit;
                return phys->Raycast(ray, hit, len - 0.6f);
            };
            std::function<bool(const glm::vec3 &, const glm::vec3 &)> checkerFn;
            if (phys)
                checkerFn = coverChecker;
            if (nm->FindCoverPoint(agentPos, threatPos, radius, cover, checkerFn))
                PushVector(state, cover);
            else
                lua_pushnil(state);
            return 1;
        }

        int LuaNavMeshRaycast2D(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            glm::vec3 hitPos(0.0f);
            if (nm && nm->IsBuilt() && nm->Raycast2D(ReadVector(state, 1), ReadVector(state, 2), hitPos))
                PushVector(state, hitPos);
            else
                lua_pushnil(state);
            return 1;
        }

        int LuaNavMeshAddObstacleAABB(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            const uint32_t id = (nm && nm->IsBuilt()) ? nm->AddDynamicObstacleAABB(ReadVector(state, 1), ReadVector(state, 2)) : 0u;
            lua_pushinteger(state, static_cast<lua_Integer>(id));
            return 1;
        }

        int LuaNavMeshUpdateObstacleAABB(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            const bool ok = nm && nm->UpdateDynamicObstacleAABB(static_cast<uint32_t>(luaL_checkinteger(state, 1)), ReadVector(state, 2), ReadVector(state, 3));
            lua_pushboolean(state, ok);
            return 1;
        }

        int LuaNavMeshAddObstacleCircle(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            const uint32_t id = (nm && nm->IsBuilt()) ? nm->AddDynamicObstacleCircle(ReadVector(state, 1), static_cast<float>(luaL_checknumber(state, 2))) : 0u;
            lua_pushinteger(state, static_cast<lua_Integer>(id));
            return 1;
        }

        int LuaNavMeshRemoveObstacle(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            NavMesh *nm = FindActiveSceneNavMesh(scene);
            lua_pushboolean(state, nm && nm->RemoveDynamicObstacle(static_cast<uint32_t>(luaL_checkinteger(state, 1))));
            return 1;
        }

        // ---- Ignite.Scene extensions ----
        int LuaSceneSetTimeScale(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (scene) scene->SetTimeScale(static_cast<float>(luaL_checknumber(state, 1)));
            return 0;
        }

        int LuaSceneGetTimeScale(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushnumber(state, scene ? scene->GetTimeScale() : 1.0);
            return 1;
        }

        int LuaSceneTriggerHitStop(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const float duration = static_cast<float>(luaL_checknumber(state, 1));
            const float scale = static_cast<float>(luaL_optnumber(state, 2, 0.0));
            const uint32_t mask = static_cast<uint32_t>(luaL_optinteger(state, 3, kAllCombatTimeMask));
            scene->TriggerHitStop(duration, scale, mask);
            return 0;
        }

        int LuaSceneGetUnscaledDeltaTime(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushnumber(state, scene ? scene->GetRawDeltaTime() : 0.0);
            return 1;
        }

        int LuaSceneIsHitStopActive(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->IsHitStopActive());
            return 1;
        }

        int LuaCameraAddTrauma(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const float amount = static_cast<float>(luaL_checknumber(state, 1));
            const float decay = static_cast<float>(luaL_optnumber(state, 2, 1.6));
            scene->GetCameraManager().AddTrauma(amount, decay);
            return 0;
        }

        int LuaCameraAddImpulse(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const glm::vec3 dir = ReadVector(state, 1);
            const float strength = static_cast<float>(luaL_optnumber(state, 2, 1.0));
            scene->GetCameraManager().AddImpulse(dir, strength);
            return 0;
        }

        int LuaCameraGetActiveVirtualCamera(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushinteger(state, scene ? static_cast<lua_Integer>(scene->GetCameraManager().GetActiveVirtualCamera()) : 0);
            return 1;
        }

        int LuaCameraSetActiveVirtualCamera(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const uint64_t id = static_cast<uint64_t>(luaL_checkinteger(state, 1));
            const int32_t priority = static_cast<int32_t>(luaL_optinteger(state, 2, 10));
            Entity e = SceneManager::GetEntity(scene, UUID(id));
            if (e.IsValid() && e.HasComponent<VirtualCameraComponent>())
            {
                auto &vc = e.GetComponent<VirtualCameraComponent>();
                vc.active = true;
                vc.priority = priority;
            }
            return 0;
        }

        int ParticleSetPreset(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *preset = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (entity && entity.HasComponent<ParticleSystemComponent>())
            {
                auto &pc = entity.GetComponent<ParticleSystemComponent>();
                if (strcmp(preset, "Fire") == 0) pc.settings = ParticleEmitterSettings::CreateFire();
                else if (strcmp(preset, "Smoke") == 0) pc.settings = ParticleEmitterSettings::CreateSmoke();
                else if (strcmp(preset, "Spark") == 0) pc.settings = ParticleEmitterSettings::CreateSpark();
                pc.system = nullptr;
            }
            return 0;
        }

        // Top-level Scene / Entity / Physics / Network bindings
        int IgniteCreateEntity(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene)
            {
                lua_pushnil(state);
                return 1;
            }
            const char *name = luaL_optstring(state, 1, "Entity");
            Entity entity = SceneManager::CreateEmptyEntity(scene, name);
            if (!entity)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, scene, static_cast<uint64_t>(entity.GetUUID()));
            return 1;
        }

        int IgniteCreatePrimitive(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene)
            {
                lua_pushnil(state);
                return 1;
            }
            EMeshType meshType = EMeshType::CUBE;
            if (lua_isinteger(state, 1))
                meshType = static_cast<EMeshType>(lua_tointeger(state, 1));
            else
                Renderer::ParseMeshType(luaL_optstring(state, 1, "cube"), meshType);

            const char *name = luaL_optstring(state, 2, "");
            Entity entity = SceneManager::CreatePrimitive(scene, meshType, name);
            if (!entity)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, scene, static_cast<uint64_t>(entity.GetUUID()));
            return 1;
        }

        int IgniteDestroyEntity(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene)
                return 0;
            if (lua_isuserdata(state, 1))
            {
                auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
                if (Entity entity = ResolveEntity(scene, ref->id))
                    SceneManager::DestroyEntity(scene, entity);
            }
            else if (lua_isinteger(state, 1))
            {
                const UUID uuid(static_cast<uint64_t>(lua_tointeger(state, 1)));
                SceneManager::DestroyEntity(scene, uuid);
            }
            return 0;
        }

        int IgniteDuplicateEntity(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene)
            {
                lua_pushnil(state);
                return 1;
            }
            Entity src;
            if (lua_isuserdata(state, 1))
            {
                auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
                src = ResolveEntity(scene, ref->id);
            }
            else if (lua_isinteger(state, 1))
            {
                src = ResolveEntity(scene, static_cast<uint64_t>(lua_tointeger(state, 1)));
            }
            if (!src)
            {
                lua_pushnil(state);
                return 1;
            }
            Entity dup = SceneManager::DuplicateEntity(scene, src);
            if (!dup)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, scene, static_cast<uint64_t>(dup.GetUUID()));
            return 1;
        }

        int IgniteGetEntitiesWith(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            const char *compName = luaL_checkstring(state, 1);
            lua_newtable(state);
            if (!scene || !scene->registry)
                return 1;

            int idx = 1;
            ComponentType unused{};
            for (const auto &[uuid, enttId] : scene->entities)
            {
                if (!scene->registry->valid(enttId))
                    continue;
                Entity e(enttId, scene);
                if (HasComponent(e, compName, unused))
                {
                    PushEntity(state, scene, static_cast<uint64_t>(uuid));
                    lua_rawseti(state, -2, idx++);
                }
            }
            return 1;
        }

        int IgniteInstantiatePrefab(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene || !scene->GetAssetManager())
            {
                lua_pushnil(state);
                return 1;
            }
            const AssetHandle handle(static_cast<uint64_t>(luaL_checkinteger(state, 1)));
            Ref<Prefab> prefab = scene->GetAssetManager()->GetAsset<Prefab>(handle);
            if (!prefab)
            {
                lua_pushnil(state);
                return 1;
            }
            Entity instance = SceneManager::InstantiatePrefab(scene, prefab);
            if (!instance)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, scene, static_cast<uint64_t>(instance.GetUUID()));
            return 1;
        }

        int LuaSceneLoad(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (lua_isinteger(state, 1))
            {
                SceneManager::Transition(AssetHandle(static_cast<uint64_t>(lua_tointeger(state, 1))));
                return 0;
            }
            if (lua_isstring(state, 1) && scene && scene->GetAssetManager())
            {
                const std::string path = lua_tostring(state, 1);
                const AssetHandle handle = scene->GetAssetManager()->GetAssetHandle(path);
                if (handle != AssetHandle(0))
                {
                    SceneManager::Transition(handle);
                }
            }
            return 0;
        }

        int LuaSceneStop(lua_State *)
        {
            SceneManager::RequestStop();
            return 0;
        }

        int LuaSceneGetTime(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushnumber(state, scene ? scene->timeInSeconds : 0.0f);
            return 1;
        }

        int LuaSceneIsPlaying(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->IsPlaying());
            return 1;
        }

        int LuaSceneIsSimulating(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->IsSimulating());
            return 1;
        }

        int LuaSceneIsPaused(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->IsPaused());
            return 1;
        }

        int LuaSceneSetGameplayPaused(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            const bool paused = lua_toboolean(state, 1) != 0;
            if (scene)
                scene->SetGameplayPaused(paused);
            return 0;
        }

        int LuaSceneIsGameplayPaused(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->IsGameplayPaused());
            return 1;
        }

        int LuaSceneToggleGameplayPause(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (scene)
                scene->ToggleGameplayPause();
            lua_pushboolean(state, scene && scene->IsGameplayPaused());
            return 1;
        }

        int LuaSceneGetPrimaryCamera(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene)
            {
                lua_pushnil(state);
                return 1;
            }
            Entity cam = scene->GetPrimaryCamera();
            if (!cam)
            {
                lua_pushnil(state);
                return 1;
            }
            PushEntity(state, scene, static_cast<uint64_t>(cam.GetUUID()));
            return 1;
        }

        int LuaDebugDrawTextWorld(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;

            DebugTextWorldItem item;
            item.position = ReadVector(state, 1);
            item.text = luaL_checkstring(state, 2);
            if (lua_gettop(state) >= 3 && lua_istable(state, 3))
                item.color = ReadVec4(state, 3);
            if (lua_gettop(state) >= 4 && lua_isnumber(state, 4))
                item.scale = static_cast<float>(lua_tonumber(state, 4));
            if (lua_gettop(state) >= 5 && !lua_isnil(state, 5))
                item.billboard = lua_toboolean(state, 5) != 0;
            if (lua_gettop(state) >= 6 && !lua_isnil(state, 6))
                item.center = lua_toboolean(state, 6) != 0;

            scene->AddDebugTextWorld(item);
            return 0;
        }

        int LuaDebugDrawTextScreen(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;

            DebugTextScreenItem item;
            int argOffset = 0;
            if (lua_istable(state, 1))
            {
                item.position = ReadVec2(state, 1);
                argOffset = 0;
            }
            else
            {
                item.position.x = static_cast<float>(luaL_checknumber(state, 1));
                item.position.y = static_cast<float>(luaL_checknumber(state, 2));
                argOffset = 1;
            }

            item.text = luaL_checkstring(state, 2 + argOffset);
            if (lua_gettop(state) >= 3 + argOffset && lua_istable(state, 3 + argOffset))
                item.color = ReadVec4(state, 3 + argOffset);
            if (lua_gettop(state) >= 4 + argOffset && lua_isnumber(state, 4 + argOffset))
                item.fontSize = static_cast<float>(lua_tonumber(state, 4 + argOffset));
            if (lua_gettop(state) >= 5 + argOffset && !lua_isnil(state, 5 + argOffset))
                item.center = lua_toboolean(state, 5 + argOffset) != 0;

            scene->AddDebugTextScreen(item);
            return 0;
        }

        int LuaDebugDrawLine(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;

            DebugLineItem item;
            item.p0 = ReadVector(state, 1);
            item.p1 = ReadVector(state, 2);
            if (lua_gettop(state) >= 3 && lua_istable(state, 3))
                item.color = ReadVec4(state, 3);

            scene->AddDebugLine(item);
            return 0;
        }

        int LuaDebugDrawWireSphere(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const glm::vec3 center = ReadVector(state, 1);
            const float radius = static_cast<float>(luaL_checknumber(state, 2));
            const glm::vec4 col = (lua_gettop(state) >= 3 && lua_istable(state, 3)) ? ReadVec4(state, 3) : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            const int seg = std::max(6, static_cast<int>(luaL_optinteger(state, 4, 16)));
            constexpr float kTwoPi = 6.28318530718f;
            for (int i = 0; i < seg; ++i)
            {
                const float a0 = (static_cast<float>(i) / seg) * kTwoPi;
                const float a1 = (static_cast<float>(i + 1) / seg) * kTwoPi;
                const float c0 = std::cos(a0) * radius, s0 = std::sin(a0) * radius;
                const float c1 = std::cos(a1) * radius, s1 = std::sin(a1) * radius;
                scene->AddDebugLine({ center + glm::vec3(c0, s0, 0.0f), center + glm::vec3(c1, s1, 0.0f), col });
                scene->AddDebugLine({ center + glm::vec3(c0, 0.0f, s0), center + glm::vec3(c1, 0.0f, s1), col });
                scene->AddDebugLine({ center + glm::vec3(0.0f, c0, s0), center + glm::vec3(0.0f, c1, s1), col });
            }
            return 0;
        }

        int LuaDebugDrawWireBox(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const glm::vec3 center = ReadVector(state, 1);
            const glm::vec3 h = ReadVector(state, 2);
            const glm::vec4 col = (lua_gettop(state) >= 3 && lua_istable(state, 3)) ? ReadVec4(state, 3) : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            const glm::vec3 corners[8] = {
                center + glm::vec3(-h.x, -h.y, -h.z), center + glm::vec3( h.x, -h.y, -h.z),
                center + glm::vec3( h.x,  h.y, -h.z), center + glm::vec3(-h.x,  h.y, -h.z),
                center + glm::vec3(-h.x, -h.y,  h.z), center + glm::vec3( h.x, -h.y,  h.z),
                center + glm::vec3( h.x,  h.y,  h.z), center + glm::vec3(-h.x,  h.y,  h.z),
            };
            static constexpr int kEdges[12][2] = {
                {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
            };
            for (const auto &e : kEdges)
                scene->AddDebugLine({ corners[e[0]], corners[e[1]], col });
            return 0;
        }

        int LuaDebugDrawCapsule(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene) return 0;
            const glm::vec3 center = ReadVector(state, 1);
            const float radius = static_cast<float>(luaL_checknumber(state, 2));
            const float halfH = static_cast<float>(luaL_checknumber(state, 3));
            const glm::vec4 col = (lua_gettop(state) >= 4 && lua_istable(state, 4)) ? ReadVec4(state, 4) : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            const int seg = std::max(8, static_cast<int>(luaL_optinteger(state, 5, 16)));
            const glm::vec3 top = center + glm::vec3(0.0f, halfH, 0.0f);
            const glm::vec3 bot = center - glm::vec3(0.0f, halfH, 0.0f);
            constexpr float kTwoPi = 6.28318530718f;
            for (int i = 0; i < seg; ++i)
            {
                const float a0 = (static_cast<float>(i) / seg) * kTwoPi;
                const float a1 = (static_cast<float>(i + 1) / seg) * kTwoPi;
                const glm::vec3 r0(std::cos(a0) * radius, 0.0f, std::sin(a0) * radius);
                const glm::vec3 r1(std::cos(a1) * radius, 0.0f, std::sin(a1) * radius);
                scene->AddDebugLine({ top + r0, top + r1, col });
                scene->AddDebugLine({ bot + r0, bot + r1, col });
            }
            scene->AddDebugLine({ top + glm::vec3( radius, 0, 0), bot + glm::vec3( radius, 0, 0), col });
            scene->AddDebugLine({ top + glm::vec3(-radius, 0, 0), bot + glm::vec3(-radius, 0, 0), col });
            scene->AddDebugLine({ top + glm::vec3(0, 0,  radius), bot + glm::vec3(0, 0,  radius), col });
            scene->AddDebugLine({ top + glm::vec3(0, 0, -radius), bot + glm::vec3(0, 0, -radius), col });
            return 0;
        }

        int LuaPhysicsRaycastAll(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_newtable(state);
            if (!scene || !scene->GetPhysics3D()) return 1;
            const glm::vec3 origin = ReadVector(state, 1);
            const glm::vec3 dir = ReadVector(state, 2);
            const float len = glm::length(dir);
            if (len < 1e-6f) return 1;
            const float maxDistance = static_cast<float>(luaL_optnumber(state, 3, 1000.0));
            const uint32_t layerMask = static_cast<uint32_t>(luaL_optinteger(state, 4, 0xFFFFFFFF));
            std::vector<RaycastHit> hits;
            if (!scene->GetPhysics3D()->RaycastAll(Ray{ origin, dir / len }, hits, maxDistance, layerMask)) return 1;
            for (size_t i = 0; i < hits.size(); ++i)
            {
                lua_newtable(state);
                lua_pushboolean(state, true); lua_setfield(state, -2, "hit");
                PushVector(state, hits[i].hitPoint); lua_setfield(state, -2, "point");
                PushVector(state, hits[i].hitNormal); lua_setfield(state, -2, "normal");
                lua_pushnumber(state, hits[i].fraction); lua_setfield(state, -2, "fraction");
                if (hits[i].userData != 0 && ResolveEntity(scene, hits[i].userData))
                    PushEntity(state, scene, hits[i].userData);
                else
                    lua_pushnil(state);
                lua_setfield(state, -2, "entity");
                lua_rawseti(state, -2, static_cast<lua_Integer>(i + 1));
            }
            return 1;
        }

        int LuaPhysicsSphereCast(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene || !scene->GetPhysics3D()) { lua_pushnil(state); return 1; }
            const glm::vec3 origin = ReadVector(state, 1);
            const float radius = static_cast<float>(luaL_checknumber(state, 2));
            const glm::vec3 dir = ReadVector(state, 3);
            const float len = glm::length(dir);
            if (len < 1e-6f) { lua_pushnil(state); return 1; }
            const float maxDistance = static_cast<float>(luaL_optnumber(state, 4, 1000.0));
            const uint32_t layerMask = static_cast<uint32_t>(luaL_optinteger(state, 5, 0xFFFFFFFF));
            RaycastHit hit;
            if (!scene->GetPhysics3D()->SphereCast(origin, radius, dir / len, hit, maxDistance, layerMask)) { lua_pushnil(state); return 1; }
            lua_newtable(state);
            lua_pushboolean(state, true); lua_setfield(state, -2, "hit");
            PushVector(state, hit.hitPoint); lua_setfield(state, -2, "point");
            PushVector(state, hit.hitNormal); lua_setfield(state, -2, "normal");
            lua_pushnumber(state, hit.fraction); lua_setfield(state, -2, "fraction");
            if (hit.userData != 0 && ResolveEntity(scene, hit.userData))
                PushEntity(state, scene, hit.userData);
            else
                lua_pushnil(state);
            lua_setfield(state, -2, "entity");
            return 1;
        }

        int LuaPhysicsOverlapSphere(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_newtable(state);
            if (!scene || !scene->GetPhysics3D()) return 1;
            const glm::vec3 center = ReadVector(state, 1);
            const float radius = static_cast<float>(luaL_checknumber(state, 2));
            const uint32_t layerMask = static_cast<uint32_t>(luaL_optinteger(state, 3, 0xFFFFFFFF));
            std::vector<uint64_t> ids;
            if (!scene->GetPhysics3D()->OverlapSphere(center, radius, ids, layerMask)) return 1;
            int idx = 1;
            for (uint64_t id : ids)
            {
                if (id != 0 && ResolveEntity(scene, id))
                {
                    PushEntity(state, scene, id);
                    lua_rawseti(state, -2, idx++);
                }
            }
            return 1;
        }

        int LuaPhysicsOverlapBox(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_newtable(state);
            if (!scene || !scene->GetPhysics3D()) return 1;
            const glm::vec3 center = ReadVector(state, 1);
            const glm::vec3 halfExtents = ReadVector(state, 2);
            const uint32_t layerMask = static_cast<uint32_t>(luaL_optinteger(state, 3, 0xFFFFFFFF));
            std::vector<uint64_t> ids;
            if (!scene->GetPhysics3D()->OverlapBox(center, halfExtents, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), ids, layerMask)) return 1;
            int idx = 1;
            for (uint64_t id : ids)
            {
                if (id != 0 && ResolveEntity(scene, id))
                {
                    PushEntity(state, scene, id);
                    lua_rawseti(state, -2, idx++);
                }
            }
            return 1;
        }

        int LuaDebugSetShowEntityNames(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (scene)
                scene->showDebugEntityNames = lua_toboolean(state, 1) != 0;
            return 0;
        }

        int LuaDebugGetShowEntityNames(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            lua_pushboolean(state, scene && scene->showDebugEntityNames);
            return 1;
        }

        int LuaPhysicsRaycast(lua_State *state)
        {
            Scene *scene = GetSceneUpvalue(state);
            if (!scene || !scene->GetPhysics3D())
            {
                lua_pushnil(state);
                return 1;
            }

            Ray ray;
            ray.origin = ReadVector(state, 1);
            glm::vec3 dir = ReadVector(state, 2);
            const float len = glm::length(dir);
            if (len < 1e-6f)
            {
                lua_pushnil(state);
                return 1;
            }
            ray.direction = dir / len;

            const float maxDistance = static_cast<float>(luaL_optnumber(state, 3, 1000.0));
            const uint32_t layerMask = static_cast<uint32_t>(luaL_optinteger(state, 4, 0xFFFFFFFF));

            RaycastHit hit;
            if (!scene->GetPhysics3D()->Raycast(ray, hit, maxDistance, layerMask))
            {
                lua_pushnil(state);
                return 1;
            }

            lua_newtable(state);
            lua_pushboolean(state, true);
            lua_setfield(state, -2, "hit");
            PushVector(state, hit.hitPoint);
            lua_setfield(state, -2, "point");
            PushVector(state, hit.hitNormal);
            lua_setfield(state, -2, "normal");
            lua_pushnumber(state, hit.fraction);
            lua_setfield(state, -2, "fraction");
            lua_pushnumber(state, hit.fraction * maxDistance);
            lua_setfield(state, -2, "distance");

            if (hit.userData != 0 && ResolveEntity(scene, hit.userData))
            {
                PushEntity(state, scene, hit.userData);
            }
            else
            {
                lua_pushnil(state);
            }
            lua_setfield(state, -2, "entity");
            return 1;
        }

        int LuaNetIsConnected(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushboolean(state, nm && nm->IsConnected());
            return 1;
        }

        int LuaNetIsServerRunning(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushboolean(state, nm && nm->IsServerRunning());
            return 1;
        }

        int LuaNetIsConnecting(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushboolean(state, nm && nm->IsConnecting());
            return 1;
        }

        int LuaNetGetClientId(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushinteger(state, nm ? static_cast<lua_Integer>(nm->GetClientId()) : 0);
            return 1;
        }

        int LuaNetStartServer(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            if (!nm)
            {
                lua_pushboolean(state, false);
                return 1;
            }
            const bool ok = lua_gettop(state) >= 1
                ? nm->StartServer(static_cast<uint16_t>(luaL_checkinteger(state, 1)),
                    static_cast<uint16_t>(luaL_optinteger(state, 2, 60)),
                    static_cast<uint16_t>(luaL_optinteger(state, 3, 20)))
                : nm->StartServer();
            lua_pushboolean(state, ok);
            return 1;
        }

        int LuaNetStopServer(lua_State *state)
        {
            if (NetworkManager *nm = NetworkManager::GetInstance())
                nm->StopServer();
            return 0;
        }

        int LuaNetConnect(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            if (!nm)
            {
                lua_pushboolean(state, false);
                return 1;
            }
            const char *addr = luaL_checkstring(state, 1);
            const uint16_t port = static_cast<uint16_t>(luaL_optinteger(state, 2, nm->GetPort()));
            const char *name = luaL_optstring(state, 3, "Player");
            lua_pushboolean(state, nm->Connect(addr, port, name));
            return 1;
        }

        int LuaNetDisconnect(lua_State *state)
        {
            if (NetworkManager *nm = NetworkManager::GetInstance())
                nm->Disconnect();
            return 0;
        }

        int LuaNetSpawnEntity(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            if (!nm || !nm->IsServerRunning() || !nm->GetServerReplication())
            {
                lua_pushnil(state);
                return 1;
            }

            // Retrieve Lua Ignite.SpawnEntity parameters
            const char *templateOrPrefab = luaL_checkstring(state, 1);
            const glm::vec3 position   = ReadVector(state, 2);
            const auto yawDegrees     = static_cast<float>(luaL_optnumber(state, 3, 0.0));
            const auto ownerClient = static_cast<uint32_t>(luaL_checkinteger(state, 5));

            const glm::quat rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));

            Entity entity = nm->GetServerReplication()->SpawnEntity(templateOrPrefab, position, rotation, ownerClient);
            if (!entity.IsValid())
            {
                lua_pushnil(state);
                return 1;
            }

            PushEntity(state, nm->GetActiveScene(), static_cast<uint64_t>(entity.GetUUID()));
            return 1;
        }

        int LuaNetSendInput(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            if (!nm)
                return 0;
            if (lua_istable(state, 1))
            {
                const glm::vec2 move = ReadVec2(state, 1);
                const uint16_t buttons = static_cast<uint16_t>(luaL_optinteger(state, 2, 0));
                const float yaw = static_cast<float>(luaL_optnumber(state, 3, 0.0));
                nm->SendInput(move, buttons, yaw);
            }
            else
            {
                const float mx = static_cast<float>(luaL_optnumber(state, 1, 0.0));
                const float my = static_cast<float>(luaL_optnumber(state, 2, 0.0));
                const uint16_t buttons = static_cast<uint16_t>(luaL_optinteger(state, 3, 0));
                const float yaw = static_cast<float>(luaL_optnumber(state, 4, 0.0));
                nm->SendInput(glm::vec2(mx, my), buttons, yaw);
            }
            return 0;
        }

        int LuaNetSendChat(lua_State *state)
        {
            if (NetworkManager *nm = NetworkManager::GetInstance())
                nm->SendChat(luaL_checkstring(state, 1));
            return 0;
        }

        int LuaNetGetStats(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_newtable(state);
            if (!nm) return 1;
            NetStats s = nm->GetStats();
            lua_pushinteger(state, s.rttMs); lua_setfield(state, -2, "rtt");
            lua_pushnumber(state, s.packetLossPercent); lua_setfield(state, -2, "packet_loss");
            lua_pushnumber(state, s.inKBytesPerSec); lua_setfield(state, -2, "in_kbps");
            lua_pushnumber(state, s.outKBytesPerSec); lua_setfield(state, -2, "out_kbps");
            lua_pushinteger(state, s.clientCount); lua_setfield(state, -2, "client_count");
            return 1;
        }

        int LuaNetGetServerTick(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushinteger(state, nm ? static_cast<lua_Integer>(nm->GetServerTick()) : 0);
            return 1;
        }

        int LuaNetGetClientServerTick(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushinteger(state, nm ? static_cast<lua_Integer>(nm->GetClientServerTick()) : 0);
            return 1;
        }

        int LuaNetGetClientCount(lua_State *state)
        {
            NetworkManager *nm = NetworkManager::GetInstance();
            lua_pushinteger(state, nm ? static_cast<lua_Integer>(nm->GetClientCount()) : 0);
            return 1;
        }

        int LuaInputGetMouseDelta(lua_State *state)
        {
            if (!InputSystem::IsGameplayInputEnabled())
            {
                PushVector(state, glm::vec2(0.0f));
                return 1;
            }
            PushVector(state, InputSystem::GetMouseDelta());
            return 1;
        }

        int LuaInputSetMousePosition(lua_State *state)
        {
            const int x = static_cast<int>(luaL_checkinteger(state, 1));
            const int y = static_cast<int>(luaL_checkinteger(state, 2));
            if (auto *sys = InputSystem::GetActiveSystem())
                sys->SetMousePosition(x, y);
            return 0;
        }

        int LuaInputSetCursorMode(lua_State *state)
        {
            CursorMode mode = CursorMode::Normal;
            if (lua_type(state, 1) == LUA_TSTRING)
            {
                const char *s = lua_tostring(state, 1);
                if (strcmp(s, "Hidden") == 0) mode = CursorMode::Hidden;
                else if (strcmp(s, "Disabled") == 0) mode = CursorMode::Disabled;
                else if (strcmp(s, "Captured") == 0) mode = CursorMode::Captured;
            }
            else
            {
                const int m = static_cast<int>(luaL_checkinteger(state, 1));
                if (m >= 0 && m <= 3) mode = static_cast<CursorMode>(m);
            }
            InputSystem::SetCursorMode(mode);
            return 0;
        }

        int LuaInputGetCursorMode(lua_State *state)
        {
            lua_pushinteger(state, static_cast<lua_Integer>(InputSystem::GetCursorMode()));
            return 1;
        }

        int LuaInputIsMouseOverUI(lua_State *state)
        {
            glm::vec2 pos = InputSystem::IsGameplayMousePositionEnabled()
                ? InputSystem::GetGameplayMousePosition()
                : glm::vec2(InputSystem::GetMousePosition());
            lua_pushboolean(state, GameUISystem::IsMouseOverUI(pos.x, pos.y));
            return 1;
        }

        int LuaInputSetMouseToCenter(lua_State *state)
        {
            (void)state;
            InputSystem::SetMouseToCenter();
            return 0;
        }

        // WidgetComponent helpers & methods
        Ref<WidgetCanvas> GetLuaWidgetCanvas(Scene *scene, Entity entity)
        {
            if (!scene || !scene->GetAssetManager() || !entity || !entity.HasComponent<WidgetComponent>())
                return nullptr;
            const auto &wc = entity.GetComponent<WidgetComponent>();
            if (wc.widgetHandle == AssetHandle(0))
                return nullptr;
            return scene->GetAssetManager()->GetAsset<WidgetCanvas>(wc.widgetHandle);
        }

        Ref<WidgetCanvas> FindLuaRmlCanvasForElement(const Ref<WidgetCanvas> &canvas, const char *id)
        {
            if (!canvas || !id || !*id)
                return nullptr;
            if (canvas->HasRmlDocument() && canvas->HasRmlElementId(id))
                return canvas;
            if (AssetManager *am = AssetManager::GetInstance())
            {
                for (const WidgetChildEntry &child : canvas->GetChildWidgets())
                {
                    if (child.handle == AssetHandle(0))
                        continue;
                    if (Ref<WidgetCanvas> cc = am->GetAsset<WidgetCanvas>(child.handle))
                    {
                        if (Ref<WidgetCanvas> found = FindLuaRmlCanvasForElement(cc, id))
                            return found;
                    }
                }
            }
            return canvas->HasRmlDocument() ? canvas : nullptr;
        }

        int WidgetSetVisible(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const bool visible = lua_toboolean(state, 3) != 0;
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                canvas->SetRmlElementVisible(name, visible);
            }
            return 0;
        }

        int WidgetIsVisible(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name);
            lua_pushboolean(state, (canvas && canvas->HasRmlElementId(name)) ? canvas->GetRmlElementVisible(name) : 0);
            return 1;
        }

        int WidgetSetText(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const char *text = luaL_checkstring(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                canvas->SetRmlElementText(name, text);
            }
            return 0;
        }

        int WidgetGetText(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                const std::string text = canvas->GetRmlElementText(name);
                lua_pushlstring(state, text.data(), text.size());
                return 1;
            }
            lua_pushstring(state, "");
            return 1;
        }

        int WidgetSetColor(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const glm::vec4 color = ReadVec4(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                canvas->SetRmlElementColor(name, color);
            }
            return 0;
        }

        int WidgetSetSize(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const glm::vec2 sz = ReadVec2(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                canvas->SetRmlElementSize(name, sz);
            }
            return 0;
        }

        int WidgetSetPosition(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *name = luaL_checkstring(state, 2);
            const glm::vec2 pos = ReadVec2(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), name))
            {
                canvas->SetRmlElementPosition(name, pos);
            }
            return 0;
        }

        int WidgetSetStyle(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *id = luaL_checkstring(state, 2);
            const char *prop = luaL_checkstring(state, 3);
            const char *val = luaL_checkstring(state, 4);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), id))
            {
                canvas->SetRmlElementStyle(id, prop, val);
            }
            return 0;
        }

        int WidgetSetClass(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *id = luaL_checkstring(state, 2);
            const char *cls = luaL_checkstring(state, 3);
            const bool active = lua_toboolean(state, 4) != 0;
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), id))
            {
                canvas->SetRmlElementClass(id, cls, active);
            }
            return 0;
        }

        int WidgetSetInnerRml(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *id = luaL_checkstring(state, 2);
            const char *rml = luaL_checkstring(state, 3);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), id))
            {
                canvas->SetRmlElementInnerRml(id, rml);
            }
            return 0;
        }

        int WidgetSetAttribute(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *id = luaL_checkstring(state, 2);
            const char *attr = luaL_checkstring(state, 3);
            const char *val = luaL_checkstring(state, 4);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), id))
            {
                canvas->SetRmlElementAttribute(id, attr, val);
            }
            return 0;
        }

        int WidgetReloadRml(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = GetLuaWidgetCanvas(ref->scene, entity))
            {
                canvas->MarkRmlDirty();
                GameUISystem::TriggerHotReload();
            }
            return 0;
        }

        int WidgetOnClick(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const char *id = luaL_checkstring(state, 2);
            luaL_checktype(state, 3, LUA_TFUNCTION);
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = FindLuaRmlCanvasForElement(GetLuaWidgetCanvas(ref->scene, entity), id))
            {
                lua_pushvalue(state, 3);
                const int fnRef = luaL_ref(state, LUA_REGISTRYINDEX);
                canvas->SetRmlEventCallback(id, WidgetDomEventType::Click, [state, fnRef]()
                {
                    if (!state)
                        return;
                    lua_rawgeti(state, LUA_REGISTRYINDEX, fnRef);
                    if (lua_isfunction(state, -1))
                    {
                        if (lua_pcall(state, 0, 0, 0) != LUA_OK)
                        {
                            LOG_ERROR("[Lua] Widget on_click error: {}", LuaErrorMessage(state));
                            lua_pop(state, 1);
                        }
                    }
                    else
                    {
                        lua_pop(state, 1);
                    }
                });
            }
            return 0;
        }

        int WidgetSetCanvasEnabled(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            const bool enabled = lua_toboolean(state, 2) != 0;
            Entity entity = ResolveEntity(ref->scene, ref->id);
            if (Ref<WidgetCanvas> canvas = GetLuaWidgetCanvas(ref->scene, entity))
            {
                canvas->SetEnabled(enabled);
            }
            return 0;
        }

        int WidgetIsCanvasEnabled(lua_State *state)
        {
            auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            Ref<WidgetCanvas> canvas = GetLuaWidgetCanvas(ref->scene, entity);
            lua_pushboolean(state, canvas ? canvas->IsEnabled() : 0);
            return 1;
        }
    }

    const char *LuaErrorMessage(lua_State *state)
    {
        const char *message = lua_tostring(state, -1);
        return message ? message : "(non-string Lua error)";
    }

    Entity ResolveEntity(Scene *scene, uint64_t id)
    {
        if (!scene || !scene->registry)
            return {};
        const auto it = scene->entities.find(UUID(id));
        if (it == scene->entities.end() || !scene->registry->valid(it->second))
            return {};
        return Entity(it->second, scene);
    }

    // Recompute the world transform of every descendant so children follow a
    // parent that was moved from script during this same frame.
    void SyncDescendantWorldTransforms(Scene *scene, Entity entity, const glm::mat4 &parentWorld)
    {
        if (!scene || !entity.IsValid() || !entity.HasComponent<TransformComponent>())
            return;

        auto &transform = entity.GetComponent<TransformComponent>();
        const glm::mat4 worldMatrix = parentWorld * transform.local.GetMatrix();
        if (entity.HasComponent<IDComponent>() && entity.GetParentUUID() != UUID(0))
            Transform::Decompose(worldMatrix, transform.world);
        else
        {
            transform.world.translation = transform.local.translation;
            transform.world.rotation = transform.local.rotation;
            transform.world.scale = transform.local.scale;
        }
        transform.dirty = true;

        if (!entity.HasComponent<IDComponent>())
            return;

        const auto &idc = entity.GetComponent<IDComponent>();
        const std::vector<UUID> children = idc.children;
        for (UUID childUUID : children)
        {
            Entity child = SceneManager::GetEntity(scene, childUUID);
            if (child.IsValid() && child.HasComponent<TransformComponent>())
                SyncDescendantWorldTransforms(scene, child, worldMatrix);
        }
    }

    // Recompute an entity's world transform from its parent chain and push the
    // result down to every descendant.
    void SyncEntityWorldTransform(Entity entity)
    {
        if (!entity.IsValid() || !entity.HasComponent<TransformComponent>())
            return;

        Scene *scene = entity.GetScene();
        auto &transform = entity.GetComponent<TransformComponent>();

        Entity parent;
        if (entity.HasComponent<IDComponent>() && entity.GetParentUUID() != UUID(0) && scene)
            parent = SceneManager::GetEntity(scene, entity.GetParentUUID());

        if (parent.IsValid() && parent.HasComponent<TransformComponent>())
        {
            const auto &parentTr = parent.GetComponent<TransformComponent>();
            Transform::Decompose(parentTr.world.GetMatrix() * transform.local.GetMatrix(), transform.world);
        }
        else
        {
            transform.world.translation = transform.local.translation;
            transform.world.rotation = transform.local.rotation;
            transform.world.scale = transform.local.scale;
        }
        transform.dirty = true;

        if (!scene || !entity.HasComponent<IDComponent>())
            return;

        const auto &idc = entity.GetComponent<IDComponent>();
        const glm::mat4 parentWorld = transform.world.GetMatrix();
        const std::vector<UUID> children = idc.children;
        for (UUID childUUID : children)
        {
            Entity child = SceneManager::GetEntity(scene, childUUID);
            if (child.IsValid() && child.HasComponent<TransformComponent>())
                SyncDescendantWorldTransforms(scene, child, parentWorld);
        }
    }

    void PushVector(lua_State *state, const glm::vec2 &v)
    {
        lua_createtable(state, 2, 2);
        lua_pushnumber(state, v.x); lua_setfield(state, -2, "x");
        lua_pushnumber(state, v.y); lua_setfield(state, -2, "y");
        lua_pushnumber(state, v.x); lua_rawseti(state, -2, 1);
        lua_pushnumber(state, v.y); lua_rawseti(state, -2, 2);
        luaL_getmetatable(state, kVecMetatable);
        lua_setmetatable(state, -2);
    }

    void PushVector(lua_State *state, const glm::vec3 &v)
    {
        lua_createtable(state, 3, 3);
        lua_pushnumber(state, v.x); lua_setfield(state, -2, "x");
        lua_pushnumber(state, v.y); lua_setfield(state, -2, "y");
        lua_pushnumber(state, v.z); lua_setfield(state, -2, "z");
        lua_pushnumber(state, v.x); lua_rawseti(state, -2, 1);
        lua_pushnumber(state, v.y); lua_rawseti(state, -2, 2);
        lua_pushnumber(state, v.z); lua_rawseti(state, -2, 3);
        luaL_getmetatable(state, kVecMetatable);
        lua_setmetatable(state, -2);
    }

    void PushVector(lua_State *state, const glm::vec4 &v)
    {
        lua_createtable(state, 4, 4);
        lua_pushnumber(state, v.x); lua_setfield(state, -2, "x");
        lua_pushnumber(state, v.y); lua_setfield(state, -2, "y");
        lua_pushnumber(state, v.z); lua_setfield(state, -2, "z");
        lua_pushnumber(state, v.w); lua_setfield(state, -2, "w");
        lua_pushnumber(state, v.x); lua_rawseti(state, -2, 1);
        lua_pushnumber(state, v.y); lua_rawseti(state, -2, 2);
        lua_pushnumber(state, v.z); lua_rawseti(state, -2, 3);
        lua_pushnumber(state, v.w); lua_rawseti(state, -2, 4);
        luaL_getmetatable(state, kVecMetatable);
        lua_setmetatable(state, -2);
    }

    glm::vec4 ReadVec4(lua_State *state, int index)
    {
        glm::vec4 v(0.0f);
        if (lua_istable(state, index))
        {
            lua_getfield(state, index, "x");
            const bool named = !lua_isnil(state, -1);
            if (lua_isnumber(state, -1))
                v.x = static_cast<float>(lua_tonumber(state, -1));
            lua_pop(state, 1);

            if (named)
            {
                lua_getfield(state, index, "y");
                if (lua_isnumber(state, -1)) v.y = static_cast<float>(lua_tonumber(state, -1));
                lua_pop(state, 1);

                lua_getfield(state, index, "z");
                if (lua_isnumber(state, -1)) v.z = static_cast<float>(lua_tonumber(state, -1));
                lua_pop(state, 1);

                lua_getfield(state, index, "w");
                if (lua_isnumber(state, -1)) v.w = static_cast<float>(lua_tonumber(state, -1));
                lua_pop(state, 1);
            }
            else
            {
                lua_rawgeti(state, index, 1);
                v.x = static_cast<float>(luaL_optnumber(state, -1, 0));
                lua_pop(state, 1);

                lua_rawgeti(state, index, 2);
                v.y = static_cast<float>(luaL_optnumber(state, -1, 0));
                lua_pop(state, 1);

                lua_rawgeti(state, index, 3);
                v.z = static_cast<float>(luaL_optnumber(state, -1, 0));
                lua_pop(state, 1);

                lua_rawgeti(state, index, 4);
                v.w = static_cast<float>(luaL_optnumber(state, -1, 0));
                lua_pop(state, 1);
            }
        }
        return v;
    }

    glm::vec2 ReadVec2(lua_State *state, int index)
    {
        const glm::vec4 v = ReadVec4(state, index);
        return { v.x, v.y };
    }

    glm::vec3 ReadVector(lua_State *state, int index)
    {
        const glm::vec4 v = ReadVec4(state, index);
        return { v.x, v.y, v.z };
    }

    bool ParseComponentType(const std::string &name, ComponentType &type)
    {
        if (name == "Rendering") { type = ComponentType::Rendering; return true; }
        if (name == "Transform") { type = ComponentType::Transform; return true; }
        if (name == "Rigidbody2D") { type = ComponentType::Rigidbody2D; return true; }
        if (name == "Rigidbody" || name == "Rigidbody3D") { type = ComponentType::Rigidbody3D; return true; }
        if (name == "Sprite2D") { type = ComponentType::Sprite2D; return true; }
        if (name == "Circle2D") { type = ComponentType::Circle2D; return true; }
        if (name == "StaticMesh") { type = ComponentType::StaticMesh; return true; }
        if (name == "SkeletalMesh") { type = ComponentType::SkeletalMesh; return true; }
        if (name == "AudioSource") { type = ComponentType::AudioSource; return true; }
        if (name == "AudioListener" || name == "AudioListenerComponent") { type = ComponentType::AudioListener; return true; }
        if (name == "Camera") { type = ComponentType::Camera; return true; }
        if (name == "DirectionalLight") { type = ComponentType::DirectionalLight; return true; }
        if (name == "PointLight") { type = ComponentType::PointLight; return true; }
        if (name == "SpotLight") { type = ComponentType::SpotLight; return true; }
        if (name == "CharacterController") { type = ComponentType::CharacterController; return true; }
        if (name == "BoxCollider") { type = ComponentType::BoxCollider; return true; }
        if (name == "SphereCollider") { type = ComponentType::SphereCollider; return true; }
        if (name == "CapsuleCollider") { type = ComponentType::CapsuleCollider; return true; }
        if (name == "BoxCollider2D") { type = ComponentType::BoxCollider2D; return true; }
        if (name == "CircleCollider2D") { type = ComponentType::CircleCollider2D; return true; }
        if (name == "Text") { type = ComponentType::Text; return true; }
        if (name == "Widget") { type = ComponentType::Widget; return true; }
        if (name == "NetworkIdentity") { type = ComponentType::NetworkIdentity; return true; }
        if (name == "PhysicsJoint" || name == "Joint") { type = ComponentType::PhysicsJoint; return true; }
        if (name == "ParticleSystem" || name == "Particle") { type = ComponentType::ParticleSystem; return true; }
        if (name == "NavAgent") { type = ComponentType::NavAgent; return true; }
        if (name == "Ragdoll") { type = ComponentType::Ragdoll; return true; }
        if (name == "BehaviorTree") { type = ComponentType::BehaviorTree; return true; }
        return false;
    }

    bool HasComponent(Entity entity, const std::string &name, ComponentType &type)
    {
        if (!entity || !ParseComponentType(name, type))
            return false;

        switch (type)
        {
        case ComponentType::Rendering:           return entity.HasComponent<RenderingComponent>();
        case ComponentType::Transform:           return entity.HasComponent<TransformComponent>();
        case ComponentType::Rigidbody2D:         return entity.HasComponent<Rigidbody2DComponent>();
        case ComponentType::Rigidbody3D:         return entity.HasComponent<RigidbodyComponent>();
        case ComponentType::Sprite2D:            return entity.HasComponent<Sprite2DComponent>();
        case ComponentType::Circle2D:            return entity.HasComponent<Circle2DComponent>();
        case ComponentType::StaticMesh:          return entity.HasComponent<StaticMeshComponent>();
        case ComponentType::SkeletalMesh:        return entity.HasComponent<SkeletalMeshComponent>();
        case ComponentType::AudioSource:         return entity.HasComponent<AudioSourceComponent>();
        case ComponentType::AudioListener:       return entity.HasComponent<AudioListenerComponent>();
        case ComponentType::Camera:              return entity.HasComponent<CameraComponent>();
        case ComponentType::DirectionalLight:    return entity.HasComponent<DirectionalLightComponent>();
        case ComponentType::PointLight:          return entity.HasComponent<PointLightComponent>();
        case ComponentType::SpotLight:           return entity.HasComponent<SpotLightComponent>();
        case ComponentType::CharacterController: return entity.HasComponent<CharacterControllerComponent>();
        case ComponentType::BoxCollider:         return entity.HasComponent<BoxColliderComponent>();
        case ComponentType::SphereCollider:      return entity.HasComponent<SphereColliderComponent>();
        case ComponentType::CapsuleCollider:     return entity.HasComponent<CapsuleColliderComponent>();
        case ComponentType::BoxCollider2D:       return entity.HasComponent<BoxCollider2DComponent>();
        case ComponentType::CircleCollider2D:    return entity.HasComponent<CircleCollider2DComponent>();
        case ComponentType::Text:                return entity.HasComponent<TextComponent>();
        case ComponentType::Widget:              return entity.HasComponent<WidgetComponent>();
        case ComponentType::NetworkIdentity:     return entity.HasComponent<NetworkIdentityComponent>();
        case ComponentType::PhysicsJoint:        return entity.HasComponent<PhysicsJointComponent>();
        case ComponentType::ParticleSystem:      return entity.HasComponent<ParticleSystemComponent>();
        case ComponentType::NavAgent:            return entity.HasComponent<NavAgentComponent>();
        case ComponentType::Ragdoll:             return entity.HasComponent<RagdollComponent>();
        case ComponentType::BehaviorTree:        return entity.HasComponent<BehaviorTreeComponent>();
        }
        return false;
    }

    int EntityHasComponent(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        ComponentType type{};
        const bool found = HasComponent(ResolveEntity(ref->scene, ref->id), luaL_checkstring(state, 2), type);
        lua_pushboolean(state, found);
        return 1;
    }

    int EntityGetComponent(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        ComponentType type{};
        const bool found = HasComponent(ResolveEntity(ref->scene, ref->id), luaL_checkstring(state, 2), type);
        if (!found)
        {
            lua_pushnil(state);
            return 1;
        }

        auto *component = static_cast<ComponentRef *>(lua_newuserdatauv(state, sizeof(ComponentRef), 0));
        *component = { ref->scene, ref->id, type };
        luaL_getmetatable(state, kComponentMetatable);
        lua_setmetatable(state, -2);
        return 1;
    }

    int EntityAddComponent(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        const char *name = luaL_checkstring(state, 2);
        Entity entity = ResolveEntity(ref->scene, ref->id);
        ComponentType type{};
        if (!entity || !ParseComponentType(name, type))
        {
            lua_pushnil(state);
            return 1;
        }

        switch (type)
        {
        case ComponentType::Rendering:           PushNewComponentRef<RenderingComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Transform:           PushNewComponentRef<TransformComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Rigidbody2D:
            PushNewComponentRef<Rigidbody2DComponent>(state, ref->scene, ref->id, type, entity);
            if (ref->scene && ref->scene->IsRunning()) ref->scene->CreatePhysics2DBody(entity);
            return 1;
        case ComponentType::Rigidbody3D:         PushNewComponentRef<RigidbodyComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Sprite2D:            PushNewComponentRef<Sprite2DComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Circle2D:            PushNewComponentRef<Circle2DComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::StaticMesh:          PushNewComponentRef<StaticMeshComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::SkeletalMesh:        PushNewComponentRef<SkeletalMeshComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::AudioSource:         PushNewComponentRef<AudioSourceComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::AudioListener:       PushNewComponentRef<AudioListenerComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Camera:              PushNewComponentRef<CameraComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::DirectionalLight:    PushNewComponentRef<DirectionalLightComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::PointLight:          PushNewComponentRef<PointLightComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::SpotLight:           PushNewComponentRef<SpotLightComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::CharacterController: PushNewComponentRef<CharacterControllerComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::BoxCollider:         PushNewComponentRef<BoxColliderComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::SphereCollider:      PushNewComponentRef<SphereColliderComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::CapsuleCollider:     PushNewComponentRef<CapsuleColliderComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::BoxCollider2D:       PushNewComponentRef<BoxCollider2DComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::CircleCollider2D:    PushNewComponentRef<CircleCollider2DComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Text:                PushNewComponentRef<TextComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Widget:              PushNewComponentRef<WidgetComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::NetworkIdentity:     PushNewComponentRef<NetworkIdentityComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::PhysicsJoint:
        {
            PushNewComponentRef<PhysicsJointComponent>(state, ref->scene, ref->id, type, entity);
            if (entity.HasComponent<PhysicsJointComponent>()) entity.GetComponent<PhysicsJointComponent>().dirty = true;
            return 1;
        }
        case ComponentType::ParticleSystem:
        {
            if (!entity.HasComponent<RenderingComponent>()) entity.AddComponent<RenderingComponent>();
            PushNewComponentRef<ParticleSystemComponent>(state, ref->scene, ref->id, type, entity);
            return 1;
        }
        case ComponentType::NavAgent:            PushNewComponentRef<NavAgentComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::Ragdoll:             PushNewComponentRef<RagdollComponent>(state, ref->scene, ref->id, type, entity); return 1;
        case ComponentType::BehaviorTree:        PushNewComponentRef<BehaviorTreeComponent>(state, ref->scene, ref->id, type, entity); return 1;
        }
        lua_pushnil(state);
        return 1;
    }

    int EntityRemoveComponent(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        const char *name = luaL_checkstring(state, 2);
        Entity entity = ResolveEntity(ref->scene, ref->id);
        ComponentType type{};
        if (!entity || !ParseComponentType(name, type))
            return 0;

        switch (type)
        {
        case ComponentType::Rendering:           if (entity.HasComponent<RenderingComponent>()) entity.RemoveComponent<RenderingComponent>(); break;
        case ComponentType::Transform:           break; // Never strip required TransformComponent
        case ComponentType::Rigidbody2D:
            if (entity.HasComponent<Rigidbody2DComponent>())
            {
                if (ref->scene) ref->scene->DestroyPhysics2DBody(entity);
                entity.RemoveComponent<Rigidbody2DComponent>();
            }
            break;
        case ComponentType::Rigidbody3D:         if (entity.HasComponent<RigidbodyComponent>()) entity.RemoveComponent<RigidbodyComponent>(); break;
        case ComponentType::Sprite2D:            if (entity.HasComponent<Sprite2DComponent>()) entity.RemoveComponent<Sprite2DComponent>(); break;
        case ComponentType::Circle2D:            if (entity.HasComponent<Circle2DComponent>()) entity.RemoveComponent<Circle2DComponent>(); break;
        case ComponentType::StaticMesh:          if (entity.HasComponent<StaticMeshComponent>()) entity.RemoveComponent<StaticMeshComponent>(); break;
        case ComponentType::SkeletalMesh:        if (entity.HasComponent<SkeletalMeshComponent>()) entity.RemoveComponent<SkeletalMeshComponent>(); break;
        case ComponentType::AudioSource:         if (entity.HasComponent<AudioSourceComponent>()) entity.RemoveComponent<AudioSourceComponent>(); break;
        case ComponentType::AudioListener:       if (entity.HasComponent<AudioListenerComponent>()) entity.RemoveComponent<AudioListenerComponent>(); break;
        case ComponentType::Camera:              if (entity.HasComponent<CameraComponent>()) entity.RemoveComponent<CameraComponent>(); break;
        case ComponentType::DirectionalLight:    if (entity.HasComponent<DirectionalLightComponent>()) entity.RemoveComponent<DirectionalLightComponent>(); break;
        case ComponentType::PointLight:          if (entity.HasComponent<PointLightComponent>()) entity.RemoveComponent<PointLightComponent>(); break;
        case ComponentType::SpotLight:           if (entity.HasComponent<SpotLightComponent>()) entity.RemoveComponent<SpotLightComponent>(); break;
        case ComponentType::CharacterController: if (entity.HasComponent<CharacterControllerComponent>()) entity.RemoveComponent<CharacterControllerComponent>(); break;
        case ComponentType::BoxCollider:         if (entity.HasComponent<BoxColliderComponent>()) entity.RemoveComponent<BoxColliderComponent>(); break;
        case ComponentType::SphereCollider:      if (entity.HasComponent<SphereColliderComponent>()) entity.RemoveComponent<SphereColliderComponent>(); break;
        case ComponentType::CapsuleCollider:     if (entity.HasComponent<CapsuleColliderComponent>()) entity.RemoveComponent<CapsuleColliderComponent>(); break;
        case ComponentType::BoxCollider2D:       if (entity.HasComponent<BoxCollider2DComponent>()) entity.RemoveComponent<BoxCollider2DComponent>(); break;
        case ComponentType::CircleCollider2D:    if (entity.HasComponent<CircleCollider2DComponent>()) entity.RemoveComponent<CircleCollider2DComponent>(); break;
        case ComponentType::Text:                if (entity.HasComponent<TextComponent>()) entity.RemoveComponent<TextComponent>(); break;
        case ComponentType::Widget:              if (entity.HasComponent<WidgetComponent>()) entity.RemoveComponent<WidgetComponent>(); break;
        case ComponentType::NetworkIdentity:     if (entity.HasComponent<NetworkIdentityComponent>()) entity.RemoveComponent<NetworkIdentityComponent>(); break;
        case ComponentType::PhysicsJoint:        if (entity.HasComponent<PhysicsJointComponent>()) entity.RemoveComponent<PhysicsJointComponent>(); break;
        case ComponentType::ParticleSystem:      if (entity.HasComponent<ParticleSystemComponent>()) entity.RemoveComponent<ParticleSystemComponent>(); break;
        case ComponentType::NavAgent:            if (entity.HasComponent<NavAgentComponent>()) entity.RemoveComponent<NavAgentComponent>(); break;
        case ComponentType::Ragdoll:             if (entity.HasComponent<RagdollComponent>()) entity.RemoveComponent<RagdollComponent>(); break;
        case ComponentType::BehaviorTree:        if (entity.HasComponent<BehaviorTreeComponent>()) entity.RemoveComponent<BehaviorTreeComponent>(); break;
        }
        return 0;
    }

    int EntityGetTransform(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        Entity entity = ResolveEntity(ref->scene, ref->id);

        if (!entity || !entity.HasComponent<TransformComponent>())
        {
            lua_pushnil(state);
            return 1;
        }

        auto *component = static_cast<ComponentRef *>(lua_newuserdatauv(state, sizeof(ComponentRef), 0));
        *component = { ref->scene, ref->id, ComponentType::Transform };
        luaL_getmetatable(state, kComponentMetatable);
        lua_setmetatable(state, -2);
        return 1;
    }

    int EntityIndex(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        const char *key = luaL_checkstring(state, 2);
        Entity entity = ResolveEntity(ref->scene, ref->id);

        if (strcmp(key, "id") == 0)
        {
            lua_pushinteger(state, static_cast<lua_Integer>(ref->id));
            return 1;
        }
        if (strcmp(key, "valid") == 0)
        {
            lua_pushboolean(state, static_cast<bool>(entity));
            return 1;
        }
        if (strcmp(key, "name") == 0)
        {
            if (entity)
                lua_pushstring(state, entity.GetName().c_str());
            else
                lua_pushnil(state);
            return 1;
        }
        if (strcmp(key, "has_component") == 0) { lua_pushcfunction(state, EntityHasComponent); return 1; }
        if (strcmp(key, "get_component") == 0) { lua_pushcfunction(state, EntityGetComponent); return 1; }
        if (strcmp(key, "add_component") == 0) { lua_pushcfunction(state, EntityAddComponent); return 1; }
        if (strcmp(key, "remove_component") == 0) { lua_pushcfunction(state, EntityRemoveComponent); return 1; }
        if (strcmp(key, "get_transform") == 0) { lua_pushcfunction(state, EntityGetTransform); return 1; }
        if (strcmp(key, "destroy") == 0) { lua_pushcfunction(state, EntityDestroy); return 1; }
        if (strcmp(key, "is_valid") == 0) { lua_pushcfunction(state, EntityIsValid); return 1; }
        if (strcmp(key, "get_name") == 0) { lua_pushcfunction(state, EntityGetName); return 1; }
        if (strcmp(key, "get_parent") == 0) { lua_pushcfunction(state, EntityGetParent); return 1; }
        if (strcmp(key, "set_parent") == 0) { lua_pushcfunction(state, EntitySetParent); return 1; }
        if (strcmp(key, "get_children") == 0) { lua_pushcfunction(state, EntityGetChildren); return 1; }

        lua_pushnil(state);
        return 1;
    }

    int EntityNewIndex(lua_State *state)
    {
        auto *ref = static_cast<EntityRef *>(luaL_checkudata(state, 1, kEntityMetatable));
        const char *key = luaL_checkstring(state, 2);
        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (!entity)
            return 0;

        if (strcmp(key, "name") == 0)
        {
            const char *newName = luaL_checkstring(state, 3);
            entity.GetComponent<IDComponent>().name = newName;
            return 0;
        }
        return luaL_error(state, "unsupported Entity property '%s'", key);
    }

    int RenderingSetVisible(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const bool visible = lua_isboolean(state, 2)
            ? (lua_toboolean(state, 2) != 0)
            : (luaL_checkinteger(state, 2) != 0);
        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (entity && entity.HasComponent<RenderingComponent>())
        {
            entity.GetComponent<RenderingComponent>().visible = visible;
        }
        return 0;
    }

    int Rigidbody2DApplyForce(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const glm::vec2 force = lua_istable(state, 2)
            ? ReadVec2(state, 2)
            : glm::vec2(static_cast<float>(luaL_checknumber(state, 2)), static_cast<float>(luaL_checknumber(state, 3)));

        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (entity && entity.HasComponent<Rigidbody2DComponent>())
        {
            auto &c = entity.GetComponent<Rigidbody2DComponent>();
            if (b2Body_IsValid(c.bodyId))
                b2Body_ApplyForceToCenter(c.bodyId, b2Vec2{ force.x, force.y }, true);
            else
                c.linearVelocity += force;
        }
        return 0;
    }

    int Rigidbody2DApplyLinearImpulse(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const glm::vec2 impulse = lua_istable(state, 2)
            ? ReadVec2(state, 2)
            : glm::vec2(static_cast<float>(luaL_checknumber(state, 2)), static_cast<float>(luaL_checknumber(state, 3)));
        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (entity && entity.HasComponent<Rigidbody2DComponent>())
        {
            auto &c = entity.GetComponent<Rigidbody2DComponent>();
            if (b2Body_IsValid(c.bodyId))
                b2Body_ApplyLinearImpulseToCenter(c.bodyId, b2Vec2{ impulse.x, impulse.y }, true);
            else
                c.linearVelocity += impulse;
        }
        return 0;
    }

    int Rigidbody2DApplyTorque(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const auto torque = static_cast<float>(luaL_checknumber(state, 2));
        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (entity && entity.HasComponent<Rigidbody2DComponent>())
        {
            auto &c = entity.GetComponent<Rigidbody2DComponent>();
            if (b2Body_IsValid(c.bodyId))
                b2Body_ApplyTorque(c.bodyId, torque, true);
            else
                c.angularVelocity += torque;
        }
        return 0;
    }

    int ComponentIndex(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const char *key = luaL_checkstring(state, 2);
        Entity entity = ResolveEntity(ref->scene, ref->id);

        if (!entity)
        {
            lua_pushnil(state);
            return 1;
        }

        switch (ref->type)
        {
        case ComponentType::Rendering:
        {
            auto &c = entity.GetComponent<RenderingComponent>();
            if (strcmp(key, "visible") == 0) { lua_pushboolean(state, c.visible); return 1; }
            if (strcmp(key, "set_visible") == 0) { lua_pushcfunction(state, RenderingSetVisible); return 1; }
            break;
        }
        case ComponentType::Transform:
        {
            auto &tc = entity.GetComponent<TransformComponent>();
            if (strcmp(key, "position") == 0) { PushVector(state, tc.local.translation); return 1; }
            if (strcmp(key, "rotation") == 0) { PushVector(state, glm::degrees(glm::eulerAngles(tc.local.rotation))); return 1; }
            if (strcmp(key, "scale") == 0) { PushVector(state, tc.local.scale); return 1; }
            if (strcmp(key, "world_position") == 0) { PushVector(state, tc.world.translation); return 1; }
            if (strcmp(key, "world_scale") == 0) { PushVector(state, tc.world.scale); return 1; }
            if (strcmp(key, "forward") == 0) { PushVector(state, glm::normalize(tc.local.rotation * glm::vec3(0.0f, 0.0f, -1.0f))); return 1; }
            if (strcmp(key, "right") == 0) { PushVector(state, glm::normalize(tc.local.rotation * glm::vec3(1.0f, 0.0f, 0.0f))); return 1; }
            if (strcmp(key, "up") == 0) { PushVector(state, glm::normalize(tc.local.rotation * glm::vec3(0.0f, 1.0f, 0.0f))); return 1; }
            if (strcmp(key, "translate") == 0) { lua_pushcfunction(state, TransformTranslate); return 1; }
            if (strcmp(key, "rotate") == 0) { lua_pushcfunction(state, TransformRotate); return 1; }
            if (strcmp(key, "look_at") == 0) { lua_pushcfunction(state, TransformLookAt); return 1; }
            break;
        }
        case ComponentType::Rigidbody2D:
        {
            auto &c = entity.GetComponent<Rigidbody2DComponent>();
            if (strcmp(key, "linear_velocity") == 0) { PushVector(state, c.linearVelocity); return 1; }
            if (strcmp(key, "angular_velocity") == 0) { lua_pushnumber(state, c.angularVelocity); return 1; }
            if (strcmp(key, "gravity_scale") == 0) { lua_pushnumber(state, c.gravityScale); return 1; }
            if (strcmp(key, "linear_damping") == 0) { lua_pushnumber(state, c.linearDamping); return 1; }
            if (strcmp(key, "angular_damping") == 0) { lua_pushnumber(state, c.angularDamping); return 1; }
            if (strcmp(key, "fixed_rotation") == 0) { lua_pushboolean(state, c.fixedRotation); return 1; }
            if (strcmp(key, "is_awake") == 0) { lua_pushboolean(state, c.isAwake); return 1; }
            if (strcmp(key, "apply_force") == 0) { lua_pushcfunction(state, Rigidbody2DApplyForce); return 1; }
            if (strcmp(key, "apply_linear_impulse") == 0) { lua_pushcfunction(state, Rigidbody2DApplyLinearImpulse); return 1; }
            if (strcmp(key, "apply_torque") == 0) { lua_pushcfunction(state, Rigidbody2DApplyTorque); return 1; }
            break;
        }
        case ComponentType::Rigidbody3D:
        {
            auto &c = entity.GetComponent<RigidbodyComponent>();
            if (strcmp(key, "linear_velocity") == 0) { PushVector(state, c.linearVelocity); return 1; }
            if (strcmp(key, "angular_velocity") == 0) { PushVector(state, c.angularVelocity); return 1; }
            if (strcmp(key, "use_gravity") == 0) { lua_pushboolean(state, c.useGravity); return 1; }
            if (strcmp(key, "gravity_factor") == 0) { lua_pushnumber(state, c.gravityFactor); return 1; }
            if (strcmp(key, "friction") == 0) { lua_pushnumber(state, c.friction); return 1; }
            if (strcmp(key, "restitution") == 0) { lua_pushnumber(state, c.restitution); return 1; }
            if (strcmp(key, "mass") == 0) { lua_pushnumber(state, c.mass); return 1; }
            if (strcmp(key, "linear_damping") == 0) { lua_pushnumber(state, c.linearDamping); return 1; }
            if (strcmp(key, "angular_damping") == 0) { lua_pushnumber(state, c.angularDamping); return 1; }
            if (strcmp(key, "is_sensor") == 0) { lua_pushboolean(state, c.isSensor); return 1; }
            if (strcmp(key, "layer") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.layer)); return 1; }
            if (strcmp(key, "apply_force") == 0) { lua_pushcfunction(state, Rigidbody3DApplyForce); return 1; }
            if (strcmp(key, "apply_force_at") == 0) { lua_pushcfunction(state, Rigidbody3DApplyForceAt); return 1; }
            if (strcmp(key, "apply_impulse") == 0) { lua_pushcfunction(state, Rigidbody3DApplyImpulse); return 1; }
            if (strcmp(key, "apply_impulse_at") == 0) { lua_pushcfunction(state, Rigidbody3DApplyImpulseAt); return 1; }
            if (strcmp(key, "apply_torque") == 0) { lua_pushcfunction(state, Rigidbody3DApplyTorque); return 1; }
            if (strcmp(key, "activate") == 0) { lua_pushcfunction(state, Rigidbody3DActivate); return 1; }
            if (strcmp(key, "deactivate") == 0) { lua_pushcfunction(state, Rigidbody3DDeactivate); return 1; }
            break;
        }
        case ComponentType::CharacterController:
        {
            auto &c = entity.GetComponent<CharacterControllerComponent>();
            if (strcmp(key, "linear_velocity") == 0) { PushVector(state, c.linearVelocity); return 1; }
            if (strcmp(key, "radius") == 0) { lua_pushnumber(state, c.radius); return 1; }
            if (strcmp(key, "height") == 0) { lua_pushnumber(state, c.height); return 1; }
            if (strcmp(key, "max_step_height") == 0) { lua_pushnumber(state, c.maxStepHeight); return 1; }
            if (strcmp(key, "max_slope_angle") == 0) { lua_pushnumber(state, c.maxSlopeAngle); return 1; }
            if (strcmp(key, "gravity_factor") == 0) { lua_pushnumber(state, c.gravityFactor); return 1; }
            if (strcmp(key, "is_grounded") == 0)
            {
                auto actor = c.character.lock();
                lua_pushboolean(state, actor && actor->IsOnGround());
                return 1;
            }
            if (strcmp(key, "is_supported") == 0)
            {
                auto actor = c.character.lock();
                lua_pushboolean(state, actor && actor->IsSupported());
                return 1;
            }
            if (strcmp(key, "ground_velocity") == 0)
            {
                auto actor = c.character.lock();
                PushVector(state, actor ? actor->GetGroundVelocity() : glm::vec3(0.0f));
                return 1;
            }
            if (strcmp(key, "ground_normal") == 0)
            {
                auto actor = c.character.lock();
                PushVector(state, actor ? actor->GetGroundNormal() : glm::vec3(0.0f, 1.0f, 0.0f));
                return 1;
            }
            if (strcmp(key, "ground_state") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.groundState)); return 1; }
            if (strcmp(key, "can_jump") == 0) { lua_pushboolean(state, c.CanJump()); return 1; }
            if (strcmp(key, "request_jump") == 0) { lua_pushcfunction(state, CharacterRequestJump); return 1; }
            if (strcmp(key, "coyote_time") == 0) { lua_pushnumber(state, c.coyoteTime); return 1; }
            if (strcmp(key, "jump_buffer_time") == 0) { lua_pushnumber(state, c.jumpBufferTime); return 1; }
            if (strcmp(key, "air_control_factor") == 0) { lua_pushnumber(state, c.airControlFactor); return 1; }
            if (strcmp(key, "slope_slide_speed") == 0) { lua_pushnumber(state, c.slopeSlideSpeed); return 1; }
            if (strcmp(key, "root_motion_mode") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.rootMotionMode)); return 1; }
            if (strcmp(key, "move") == 0) { lua_pushcfunction(state, CharacterMove); return 1; }
            if (strcmp(key, "set_position") == 0) { lua_pushcfunction(state, CharacterSetPosition); return 1; }
            if (strcmp(key, "set_rotation") == 0) { lua_pushcfunction(state, CharacterSetRotation); return 1; }
            break;
        }
        case ComponentType::Sprite2D:
        {
            auto &c = entity.GetComponent<Sprite2DComponent>();
            if (strcmp(key, "flip_x") == 0) { lua_pushboolean(state, c.flipX); return 1; }
            if (strcmp(key, "flip_y") == 0) { lua_pushboolean(state, c.flipY); return 1; }
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "tiling_factor") == 0) { PushVector(state, c.tilingFactor); return 1; }
            break;
        }
        case ComponentType::Circle2D:
        {
            auto &c = entity.GetComponent<Circle2DComponent>();
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "thickness") == 0) { lua_pushnumber(state, c.thickness); return 1; }
            if (strcmp(key, "fade") == 0) { lua_pushnumber(state, c.fade); return 1; }
            break;
        }
        case ComponentType::StaticMesh:
        {
            auto &c = entity.GetComponent<StaticMeshComponent>();
            if (strcmp(key, "asset_handle") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(static_cast<uint64_t>(c.handle))); return 1; }
            if (strcmp(key, "set_primitive") == 0) { lua_pushcfunction(state, MeshSetPrimitive); return 1; }
            break;
        }
        case ComponentType::SkeletalMesh:
        {
            auto &c = entity.GetComponent<SkeletalMeshComponent>();
            if (strcmp(key, "asset_handle") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(static_cast<uint64_t>(c.handle))); return 1; }
            if (strcmp(key, "animator_handle") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(static_cast<uint64_t>(c.runtimeAnimatorHandle))); return 1; }
            if (strcmp(key, "current_state") == 0) { lua_pushstring(state, c.currentStateName.c_str()); return 1; }
            if (strcmp(key, "state_elapsed") == 0) { lua_pushnumber(state, c.stateElapsed); return 1; }
            if (strcmp(key, "state_normalized") == 0) { lua_pushnumber(state, c.stateNormalized); return 1; }
            if (strcmp(key, "unique_animator") == 0) { lua_pushboolean(state, c.uniqueAnimator); return 1; }
            if (strcmp(key, "has_root_motion") == 0) { lua_pushboolean(state, c.hasLastRootMotion); return 1; }
            if (strcmp(key, "root_motion_delta") == 0) { PushVector(state, c.lastRootMotionDelta); return 1; }
            if (strcmp(key, "set_float") == 0) { lua_pushcfunction(state, SkeletalSetFloat); return 1; }
            if (strcmp(key, "set_bool") == 0) { lua_pushcfunction(state, SkeletalSetBool); return 1; }
            if (strcmp(key, "set_int") == 0) { lua_pushcfunction(state, SkeletalSetInt); return 1; }
            if (strcmp(key, "set_string") == 0) { lua_pushcfunction(state, SkeletalSetString); return 1; }
            if (strcmp(key, "set_trigger") == 0) { lua_pushcfunction(state, SkeletalSetTrigger); return 1; }
            if (strcmp(key, "reset_trigger") == 0) { lua_pushcfunction(state, SkeletalResetTrigger); return 1; }
            if (strcmp(key, "get_float") == 0) { lua_pushcfunction(state, SkeletalGetFloat); return 1; }
            if (strcmp(key, "get_bool") == 0) { lua_pushcfunction(state, SkeletalGetBool); return 1; }
            if (strcmp(key, "get_int") == 0) { lua_pushcfunction(state, SkeletalGetInt); return 1; }
            if (strcmp(key, "play_state") == 0) { lua_pushcfunction(state, SkeletalPlayState); return 1; }
            if (strcmp(key, "play_montage") == 0) { lua_pushcfunction(state, SkeletalPlayMontage); return 1; }
            if (strcmp(key, "stop_montage") == 0) { lua_pushcfunction(state, SkeletalStopMontage); return 1; }
            if (strcmp(key, "foot_ik_enabled") == 0) { lua_pushboolean(state, c.footIK.enabled); return 1; }
            if (strcmp(key, "foot_ik_weight") == 0) { lua_pushnumber(state, c.footIK.weight); return 1; }
            if (strcmp(key, "look_at_enabled") == 0) { lua_pushboolean(state, c.lookAtIK.enabled); return 1; }
            if (strcmp(key, "look_at_weight") == 0) { lua_pushnumber(state, c.lookAtIK.weight); return 1; }
            if (strcmp(key, "look_at_target") == 0) { PushVector(state, c.lookAtIK.targetWorldPos); return 1; }
            break;
        }
        case ComponentType::AudioSource:
        {
            auto &c = entity.GetComponent<AudioSourceComponent>();
            if (strcmp(key, "volume") == 0) { lua_pushnumber(state, c.volume); return 1; }
            if (strcmp(key, "pitch") == 0) { lua_pushnumber(state, c.pitch); return 1; }
            if (strcmp(key, "pan") == 0) { lua_pushnumber(state, c.pan); return 1; }
            if (strcmp(key, "loop") == 0) { lua_pushboolean(state, c.loop); return 1; }
            if (strcmp(key, "play_on_start") == 0) { lua_pushboolean(state, c.playOnStart); return 1; }
            if (strcmp(key, "spatial") == 0) { lua_pushboolean(state, c.spatial); return 1; }
            if (strcmp(key, "min_distance") == 0) { lua_pushnumber(state, c.minDistance); return 1; }
            if (strcmp(key, "max_distance") == 0) { lua_pushnumber(state, c.maxDistance); return 1; }
            if (strcmp(key, "is_playing") == 0)
            {
                auto sound = GetAudioSound(ref->scene, c);
                lua_pushboolean(state, sound && sound->IsPlaying());
                return 1;
            }
            if (strcmp(key, "is_paused") == 0)
            {
                auto sound = GetAudioSound(ref->scene, c);
                lua_pushboolean(state, sound && sound->IsPaused());
                return 1;
            }
            if (strcmp(key, "play") == 0) { lua_pushcfunction(state, AudioSourcePlay); return 1; }
            if (strcmp(key, "stop") == 0) { lua_pushcfunction(state, AudioSourceStop); return 1; }
            if (strcmp(key, "pause") == 0) { lua_pushcfunction(state, AudioSourcePause); return 1; }
            if (strcmp(key, "resume") == 0) { lua_pushcfunction(state, AudioSourceResume); return 1; }
            break;
        }
        case ComponentType::AudioListener:
        {
            auto &c = entity.GetComponent<AudioListenerComponent>();
            if (strcmp(key, "enabled") == 0) { lua_pushboolean(state, c.enabled); return 1; }
            if (strcmp(key, "primary") == 0) { lua_pushboolean(state, c.primary); return 1; }
            if (strcmp(key, "doppler_scale") == 0) { lua_pushnumber(state, c.dopplerScale); return 1; }
            if (strcmp(key, "distance_factor") == 0) { lua_pushnumber(state, c.distanceFactor); return 1; }
            if (strcmp(key, "rolloff_scale") == 0) { lua_pushnumber(state, c.rolloffScale); return 1; }
            break;
        }
        case ComponentType::Camera:
        {
            auto &c = entity.GetComponent<CameraComponent>();
            if (strcmp(key, "primary") == 0) { lua_pushboolean(state, c.primary); return 1; }
            if (strcmp(key, "fov") == 0) { lua_pushnumber(state, c.camera.fov); return 1; }
            if (strcmp(key, "near_plane") == 0 || strcmp(key, "near_clip") == 0) { lua_pushnumber(state, c.camera.nearPlane); return 1; }
            if (strcmp(key, "far_plane") == 0 || strcmp(key, "far_clip") == 0) { lua_pushnumber(state, c.camera.farPlane); return 1; }
            if (strcmp(key, "ortho_size") == 0) { lua_pushnumber(state, c.camera.orthoSize); return 1; }
            if (strcmp(key, "projection_type") == 0)
            {
                lua_pushstring(state, c.camera.projectionType == ProjectionType::Perspective ? "perspective" : "orthographic");
                return 1;
            }
            break;
        }
        case ComponentType::DirectionalLight:
        {
            auto &c = entity.GetComponent<DirectionalLightComponent>();
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "intensity") == 0) { lua_pushnumber(state, c.intensity); return 1; }
            if (strcmp(key, "shadow_distance") == 0) { lua_pushnumber(state, c.shadowDistance); return 1; }
            if (strcmp(key, "cascade_shadow") == 0) { lua_pushboolean(state, c.cascadeShadow); return 1; }
            break;
        }
        case ComponentType::PointLight:
        {
            auto &c = entity.GetComponent<PointLightComponent>();
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "intensity") == 0) { lua_pushnumber(state, c.intensity); return 1; }
            if (strcmp(key, "range") == 0) { lua_pushnumber(state, c.range); return 1; }
            if (strcmp(key, "enabled") == 0) { lua_pushboolean(state, c.enabled); return 1; }
            break;
        }
        case ComponentType::SpotLight:
        {
            auto &c = entity.GetComponent<SpotLightComponent>();
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "intensity") == 0) { lua_pushnumber(state, c.intensity); return 1; }
            if (strcmp(key, "range") == 0) { lua_pushnumber(state, c.range); return 1; }
            if (strcmp(key, "enabled") == 0) { lua_pushboolean(state, c.enabled); return 1; }
            if (strcmp(key, "inner_cone_angle") == 0) { lua_pushnumber(state, c.innerConeAngle); return 1; }
            if (strcmp(key, "outer_cone_angle") == 0) { lua_pushnumber(state, c.outerConeAngle); return 1; }
            break;
        }
        case ComponentType::BoxCollider:
        {
            auto &c = entity.GetComponent<BoxColliderComponent>();
            if (strcmp(key, "center") == 0) { PushVector(state, c.center); return 1; }
            if (strcmp(key, "scale") == 0 || strcmp(key, "size") == 0) { PushVector(state, c.scale); return 1; }
            break;
        }
        case ComponentType::SphereCollider:
        {
            auto &c = entity.GetComponent<SphereColliderComponent>();
            if (strcmp(key, "center") == 0) { PushVector(state, c.center); return 1; }
            if (strcmp(key, "radius") == 0) { lua_pushnumber(state, c.radius); return 1; }
            break;
        }
        case ComponentType::CapsuleCollider:
        {
            auto &c = entity.GetComponent<CapsuleColliderComponent>();
            if (strcmp(key, "center") == 0) { PushVector(state, c.center); return 1; }
            if (strcmp(key, "radius") == 0) { lua_pushnumber(state, c.radius); return 1; }
            if (strcmp(key, "height") == 0) { lua_pushnumber(state, c.height); return 1; }
            break;
        }
        case ComponentType::BoxCollider2D:
        {
            auto &c = entity.GetComponent<BoxCollider2DComponent>();
            if (strcmp(key, "size") == 0) { PushVector(state, c.size); return 1; }
            if (strcmp(key, "offset") == 0) { PushVector(state, c.offset); return 1; }
            if (strcmp(key, "friction") == 0) { lua_pushnumber(state, c.friction); return 1; }
            if (strcmp(key, "restitution") == 0) { lua_pushnumber(state, c.restitution); return 1; }
            if (strcmp(key, "density") == 0) { lua_pushnumber(state, c.density); return 1; }
            if (strcmp(key, "is_sensor") == 0) { lua_pushboolean(state, c.isSensor); return 1; }
            break;
        }
        case ComponentType::CircleCollider2D:
        {
            auto &c = entity.GetComponent<CircleCollider2DComponent>();
            if (strcmp(key, "center") == 0) { PushVector(state, c.center); return 1; }
            if (strcmp(key, "radius") == 0) { lua_pushnumber(state, c.radius); return 1; }
            if (strcmp(key, "friction") == 0) { lua_pushnumber(state, c.friction); return 1; }
            if (strcmp(key, "restitution") == 0) { lua_pushnumber(state, c.restitution); return 1; }
            if (strcmp(key, "density") == 0) { lua_pushnumber(state, c.density); return 1; }
            if (strcmp(key, "is_sensor") == 0) { lua_pushboolean(state, c.isSensor); return 1; }
            break;
        }
        case ComponentType::Text:
        {
            auto &c = entity.GetComponent<TextComponent>();
            if (strcmp(key, "text") == 0) { lua_pushstring(state, c.text.c_str()); return 1; }
            if (strcmp(key, "color") == 0) { PushVector(state, c.color); return 1; }
            if (strcmp(key, "kerning") == 0) { lua_pushnumber(state, c.kerning); return 1; }
            if (strcmp(key, "line_spacing") == 0) { lua_pushnumber(state, c.lineSpacing); return 1; }
            if (strcmp(key, "font_size") == 0) { lua_pushnumber(state, c.fontSize); return 1; }
            if (strcmp(key, "screen_space") == 0) { lua_pushboolean(state, c.screenSpace); return 1; }
            if (strcmp(key, "billboard") == 0) { lua_pushboolean(state, c.billboard); return 1; }
            if (strcmp(key, "center_align") == 0) { lua_pushboolean(state, c.centerAlign); return 1; }
            break;
        }
        case ComponentType::Widget:
        {
            auto &c = entity.GetComponent<WidgetComponent>();
            if (strcmp(key, "widget_handle") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(static_cast<uint64_t>(c.widgetHandle))); return 1; }
            if (strcmp(key, "set_visible") == 0) { lua_pushcfunction(state, WidgetSetVisible); return 1; }
            if (strcmp(key, "is_visible") == 0) { lua_pushcfunction(state, WidgetIsVisible); return 1; }
            if (strcmp(key, "set_text") == 0) { lua_pushcfunction(state, WidgetSetText); return 1; }
            if (strcmp(key, "get_text") == 0) { lua_pushcfunction(state, WidgetGetText); return 1; }
            if (strcmp(key, "set_color") == 0) { lua_pushcfunction(state, WidgetSetColor); return 1; }
            if (strcmp(key, "set_size") == 0) { lua_pushcfunction(state, WidgetSetSize); return 1; }
            if (strcmp(key, "set_position") == 0) { lua_pushcfunction(state, WidgetSetPosition); return 1; }
            if (strcmp(key, "set_canvas_enabled") == 0) { lua_pushcfunction(state, WidgetSetCanvasEnabled); return 1; }
            if (strcmp(key, "is_canvas_enabled") == 0) { lua_pushcfunction(state, WidgetIsCanvasEnabled); return 1; }
            if (strcmp(key, "set_style") == 0) { lua_pushcfunction(state, WidgetSetStyle); return 1; }
            if (strcmp(key, "set_class") == 0) { lua_pushcfunction(state, WidgetSetClass); return 1; }
            if (strcmp(key, "set_inner_rml") == 0) { lua_pushcfunction(state, WidgetSetInnerRml); return 1; }
            if (strcmp(key, "set_attribute") == 0) { lua_pushcfunction(state, WidgetSetAttribute); return 1; }
            if (strcmp(key, "reload_rml") == 0) { lua_pushcfunction(state, WidgetReloadRml); return 1; }
            if (strcmp(key, "on_click") == 0) { lua_pushcfunction(state, WidgetOnClick); return 1; }
            break;
        }
        case ComponentType::NetworkIdentity:
        {
            auto &c = entity.GetComponent<NetworkIdentityComponent>();
            if (strcmp(key, "net_id") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.netId)); return 1; }
            if (strcmp(key, "owner_client") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.ownerClient)); return 1; }
            if (strcmp(key, "is_local_player") == 0) { lua_pushboolean(state, c.isLocalPlayer); return 1; }
            if (strcmp(key, "replicate") == 0) { lua_pushboolean(state, c.replicate); return 1; }
            if (strcmp(key, "sync_mask") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.syncComponentsMask)); return 1; }
            if (strcmp(key, "replicated_movement_speed") == 0) { lua_pushnumber(state, c.replicatedMovementSpeed); return 1; }
            if (strcmp(key, "replicated_is_grounded") == 0) { lua_pushboolean(state, c.replicatedIsGrounded); return 1; }
            if (strcmp(key, "mark_dirty") == 0) { lua_pushcfunction(state, NetMarkDirty); return 1; }
            break;
        }
        case ComponentType::PhysicsJoint:
        {
            auto &c = entity.GetComponent<PhysicsJointComponent>();
            if (strcmp(key, "connected_entity") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(static_cast<uint64_t>(c.connectedEntity))); return 1; }
            if (strcmp(key, "type") == 0 || strcmp(key, "joint_type") == 0) { lua_pushstring(state, physics::JointTypeToString(c.desc.type)); return 1; }
            if (strcmp(key, "space") == 0) { lua_pushstring(state, c.desc.space == physics::JointSpace::World ? "World" : "Local"); return 1; }
            if (strcmp(key, "anchor_a") == 0) { PushVector(state, c.desc.localAnchorA); return 1; }
            if (strcmp(key, "anchor_b") == 0) { PushVector(state, c.desc.localAnchorB); return 1; }
            if (strcmp(key, "axis_a") == 0) { PushVector(state, c.desc.localAxisA); return 1; }
            if (strcmp(key, "axis_b") == 0) { PushVector(state, c.desc.localAxisB); return 1; }
            if (strcmp(key, "min_distance") == 0) { lua_pushnumber(state, c.desc.minDistance); return 1; }
            if (strcmp(key, "max_distance") == 0) { lua_pushnumber(state, c.desc.maxDistance); return 1; }
            if (strcmp(key, "enable_limits") == 0) { lua_pushboolean(state, c.desc.enableLimits); return 1; }
            if (strcmp(key, "limits_min") == 0) { lua_pushnumber(state, c.desc.limitsMin); return 1; }
            if (strcmp(key, "limits_max") == 0) { lua_pushnumber(state, c.desc.limitsMax); return 1; }
            if (strcmp(key, "enable_spring") == 0) { lua_pushboolean(state, c.desc.enableSpring); return 1; }
            if (strcmp(key, "spring_frequency") == 0) { lua_pushnumber(state, c.desc.springFrequency); return 1; }
            if (strcmp(key, "spring_damping") == 0) { lua_pushnumber(state, c.desc.springDamping); return 1; }
            if (strcmp(key, "motor_state") == 0) { lua_pushstring(state, physics::JointMotorStateToString(c.desc.motorState)); return 1; }
            if (strcmp(key, "motor_velocity") == 0) { lua_pushnumber(state, c.desc.motorTargetVelocity); return 1; }
            if (strcmp(key, "max_motor_force") == 0) { lua_pushnumber(state, c.desc.maxMotorForce); return 1; }
            if (strcmp(key, "break_force") == 0) { lua_pushnumber(state, c.desc.breakForce); return 1; }
            break;
        }
        case ComponentType::ParticleSystem:
        {
            auto &c = entity.GetComponent<ParticleSystemComponent>();
            if (strcmp(key, "is_playing") == 0) { lua_pushboolean(state, c.isPlaying); return 1; }
            if (strcmp(key, "type") == 0 || strcmp(key, "emitter_type") == 0)
            {
                switch (c.settings.type)
                {
                case ParticleEmitterType::Smoke: lua_pushstring(state, "Smoke"); return 1;
                case ParticleEmitterType::Fire: lua_pushstring(state, "Fire"); return 1;
                case ParticleEmitterType::Spark: lua_pushstring(state, "Spark"); return 1;
                default: lua_pushstring(state, "Custom"); return 1;
                }
            }
            if (strcmp(key, "blend_mode") == 0) { lua_pushstring(state, c.settings.blendMode == ParticleBlendMode::Additive ? "Additive" : "Alpha"); return 1; }
            if (strcmp(key, "max_particles") == 0) { lua_pushinteger(state, c.settings.maxParticles); return 1; }
            if (strcmp(key, "emission_rate") == 0) { lua_pushnumber(state, c.settings.emissionRate); return 1; }
            if (strcmp(key, "lifetime_min") == 0) { lua_pushnumber(state, c.settings.lifetimeMin); return 1; }
            if (strcmp(key, "lifetime_max") == 0) { lua_pushnumber(state, c.settings.lifetimeMax); return 1; }
            if (strcmp(key, "velocity_min") == 0) { PushVector(state, c.settings.velocityMin); return 1; }
            if (strcmp(key, "velocity_max") == 0) { PushVector(state, c.settings.velocityMax); return 1; }
            if (strcmp(key, "acceleration") == 0) { PushVector(state, c.settings.acceleration); return 1; }
            if (strcmp(key, "drag") == 0) { lua_pushnumber(state, c.settings.drag); return 1; }
            if (strcmp(key, "start_color") == 0) { PushVector(state, c.settings.startColor); return 1; }
            if (strcmp(key, "end_color") == 0) { PushVector(state, c.settings.endColor); return 1; }
            if (strcmp(key, "start_size") == 0) { PushVector(state, c.settings.startSize); return 1; }
            if (strcmp(key, "end_size") == 0) { PushVector(state, c.settings.endSize); return 1; }
            if (strcmp(key, "spawn_radius") == 0) { lua_pushnumber(state, c.settings.spawnRadius); return 1; }
            if (strcmp(key, "velocity_alignment") == 0) { lua_pushnumber(state, c.settings.velocityAlignment); return 1; }
            if (strcmp(key, "play") == 0) { lua_pushcfunction(state, ParticlePlay); return 1; }
            if (strcmp(key, "stop") == 0) { lua_pushcfunction(state, ParticleStop); return 1; }
            if (strcmp(key, "restart") == 0) { lua_pushcfunction(state, ParticleRestart); return 1; }
            if (strcmp(key, "set_preset") == 0) { lua_pushcfunction(state, ParticleSetPreset); return 1; }
            break;
        }
        case ComponentType::NavAgent:
        {
            auto &c = entity.GetComponent<NavAgentComponent>();
            if (strcmp(key, "radius") == 0) { lua_pushnumber(state, c.radius); return 1; }
            if (strcmp(key, "height") == 0) { lua_pushnumber(state, c.height); return 1; }
            if (strcmp(key, "max_speed") == 0) { lua_pushnumber(state, c.maxSpeed); return 1; }
            if (strcmp(key, "acceleration") == 0) { lua_pushnumber(state, c.acceleration); return 1; }
            if (strcmp(key, "stopping_distance") == 0) { lua_pushnumber(state, c.stoppingDistance); return 1; }
            if (strcmp(key, "auto_rotate") == 0) { lua_pushboolean(state, c.autoRotate); return 1; }
            if (strcmp(key, "use_root_motion") == 0) { lua_pushboolean(state, c.useRootMotion); return 1; }
            if (strcmp(key, "angular_speed") == 0) { lua_pushnumber(state, c.angularSpeed); return 1; }
            if (strcmp(key, "draw_debug") == 0) { lua_pushboolean(state, c.drawDebug); return 1; }
            if (strcmp(key, "has_target") == 0) { lua_pushboolean(state, c.hasTarget); return 1; }
            if (strcmp(key, "target_position") == 0) { PushVector(state, c.targetPosition); return 1; }
            if (strcmp(key, "velocity") == 0) { PushVector(state, c.runtimeVelocity); return 1; }
            if (strcmp(key, "desired_velocity") == 0) { PushVector(state, c.desiredVelocity); return 1; }
            if (strcmp(key, "remaining_distance") == 0) { lua_pushnumber(state, c.remainingDistance); return 1; }
            if (strcmp(key, "facing_mode") == 0) { lua_pushstring(state, c.facingMode == NavFacingMode::FaceTarget ? "target" : "velocity"); return 1; }
            if (strcmp(key, "face_target") == 0) { PushVector(state, c.faceTargetPosition); return 1; }
            if (strcmp(key, "was_stuck") == 0) { lua_pushboolean(state, c.wasStuck); return 1; }
            if (strcmp(key, "repath_count") == 0) { lua_pushinteger(state, static_cast<lua_Integer>(c.repathCount)); return 1; }
            if (strcmp(key, "set_target") == 0) { lua_pushcfunction(state, NavAgentSetTarget); return 1; }
            if (strcmp(key, "clear_target") == 0) { lua_pushcfunction(state, NavAgentClearTarget); return 1; }
            break;
        }
        case ComponentType::Ragdoll:
        {
            auto &c = entity.GetComponent<RagdollComponent>();
            if (strcmp(key, "active") == 0) { lua_pushboolean(state, c.active); return 1; }
            if (strcmp(key, "blend_weight") == 0) { lua_pushnumber(state, c.blendWeight); return 1; }
            if (strcmp(key, "total_mass") == 0) { lua_pushnumber(state, c.totalMass); return 1; }
            if (strcmp(key, "add_impulse") == 0) { lua_pushcfunction(state, RagdollAddImpulse); return 1; }
            if (strcmp(key, "add_impulse_at_position") == 0) { lua_pushcfunction(state, RagdollAddImpulseAtPosition); return 1; }
            if (strcmp(key, "find_nearest_joint") == 0) { lua_pushcfunction(state, RagdollFindNearestJoint); return 1; }
            if (strcmp(key, "get_hips_position") == 0) { lua_pushcfunction(state, RagdollGetHipsPosition); return 1; }
            if (strcmp(key, "get_average_speed") == 0) { lua_pushcfunction(state, RagdollGetAverageSpeed); return 1; }
            if (strcmp(key, "is_settled") == 0) { lua_pushcfunction(state, RagdollIsSettled); return 1; }
            if (strcmp(key, "is_face_up") == 0) { lua_pushcfunction(state, RagdollIsFaceUp); return 1; }
            break;
        }
        case ComponentType::BehaviorTree:
        {
            auto &c = entity.GetComponent<BehaviorTreeComponent>();
            if (strcmp(key, "enabled") == 0) { lua_pushboolean(state, c.enabled); return 1; }
            if (strcmp(key, "tick_interval") == 0) { lua_pushnumber(state, c.tickInterval); return 1; }
            if (strcmp(key, "tree_name") == 0) { lua_pushstring(state, c.treeName.c_str()); return 1; }
            if (strcmp(key, "active_node") == 0) { lua_pushstring(state, c.runner ? c.runner->GetActiveNodeName().c_str() : ""); return 1; }
            if (strcmp(key, "last_leaf") == 0) { lua_pushstring(state, c.runner ? c.runner->GetLastLeafName().c_str() : ""); return 1; }
            if (strcmp(key, "can_see_target") == 0) { lua_pushboolean(state, c.perception.state.canSeeTarget); return 1; }
            if (strcmp(key, "has_alert") == 0) { lua_pushboolean(state, c.perception.state.hasAlert); return 1; }
            if (strcmp(key, "has_heard_sound") == 0) { lua_pushboolean(state, c.perception.state.hasHeardSound); return 1; }
            if (strcmp(key, "alert_level") == 0) { lua_pushnumber(state, c.perception.state.alertLevel); return 1; }
            if (strcmp(key, "time_since_seen") == 0) { lua_pushnumber(state, c.perception.state.timeSinceLastSeen); return 1; }
            if (strcmp(key, "last_known_pos") == 0) { PushVector(state, c.perception.state.lastKnownTargetPos); return 1; }
            if (strcmp(key, "last_heard_pos") == 0) { PushVector(state, c.perception.state.lastHeardPos); return 1; }
            if (strcmp(key, "sight_range") == 0) { lua_pushnumber(state, c.perception.config.sightRange); return 1; }
            if (strcmp(key, "sight_half_angle") == 0) { lua_pushnumber(state, c.perception.config.sightHalfAngleDeg); return 1; }
            if (strcmp(key, "hearing_range") == 0) { lua_pushnumber(state, c.perception.config.hearingRange); return 1; }
            if (strcmp(key, "alert_decay_seconds") == 0) { lua_pushnumber(state, c.perception.config.alertDecaySeconds); return 1; }
            if (strcmp(key, "set_root") == 0) { lua_pushcfunction(state, BTCompSetRoot); return 1; }
            if (strcmp(key, "reset") == 0) { lua_pushcfunction(state, BTCompReset); return 1; }
            if (strcmp(key, "update_perception") == 0) { lua_pushcfunction(state, BTCompUpdatePerception); return 1; }
            if (strcmp(key, "notify_sound") == 0) { lua_pushcfunction(state, BTCompNotifySound); return 1; }
            if (strcmp(key, "set_bb_bool") == 0) { lua_pushcfunction(state, BTCompSetBBBool); return 1; }
            if (strcmp(key, "get_bb_bool") == 0) { lua_pushcfunction(state, BTCompGetBBBool); return 1; }
            if (strcmp(key, "set_bb_float") == 0) { lua_pushcfunction(state, BTCompSetBBFloat); return 1; }
            if (strcmp(key, "get_bb_float") == 0) { lua_pushcfunction(state, BTCompGetBBFloat); return 1; }
            if (strcmp(key, "set_bb_vec3") == 0) { lua_pushcfunction(state, BTCompSetBBVec3); return 1; }
            if (strcmp(key, "get_bb_vec3") == 0) { lua_pushcfunction(state, BTCompGetBBVec3); return 1; }
            break;
        }
        }
        lua_pushnil(state);
        return 1;
    }

    int ComponentNewIndex(lua_State *state)
    {
        auto *ref = static_cast<ComponentRef *>(luaL_checkudata(state, 1, kComponentMetatable));
        const char *key = luaL_checkstring(state, 2);

        Entity entity = ResolveEntity(ref->scene, ref->id);
        if (!entity)
            return 0;

        switch (ref->type)
        {
        case ComponentType::Rendering:
        {
            auto &c = entity.GetComponent<RenderingComponent>();
            if (strcmp(key, "visible") == 0) { c.visible = lua_toboolean(state, 3) != 0; return 0; }
            break;
        }
        case ComponentType::Transform:
        {
            auto &tc = entity.GetComponent<TransformComponent>();
            if (strcmp(key, "position") == 0) { tc.local.translation = ReadVector(state, 3); tc.dirty = true; SyncEntityWorldTransform(entity); return 0; }
            if (strcmp(key, "rotation") == 0) { tc.local.rotation = glm::quat(glm::radians(ReadVector(state, 3))); tc.dirty = true; SyncEntityWorldTransform(entity); return 0; }
            if (strcmp(key, "scale") == 0) { tc.local.scale = ReadVector(state, 3); tc.dirty = true; SyncEntityWorldTransform(entity); return 0; }
            break;
        }
        case ComponentType::Rigidbody2D:
        {
            auto &c = entity.GetComponent<Rigidbody2DComponent>();
            physics::Physics2D *p2d = ref->scene ? ref->scene->GetPhysics2D() : nullptr;
            const bool validBody = p2d && p2d->IsValidBody(c.bodyId);
            if (strcmp(key, "linear_velocity") == 0)
            {
                c.linearVelocity = ReadVec2(state, 3);
                if (validBody) p2d->SetLinearVelocity(c.bodyId, c.linearVelocity);
                return 0;
            }
            if (strcmp(key, "angular_velocity") == 0)
            {
                c.angularVelocity = static_cast<float>(luaL_checknumber(state, 3));
                if (validBody) p2d->SetAngularVelocity(c.bodyId, c.angularVelocity);
                return 0;
            }
            if (strcmp(key, "gravity_scale") == 0)
            {
                c.gravityScale = static_cast<float>(luaL_checknumber(state, 3));
                if (validBody) p2d->SetGravityScale(c.bodyId, c.gravityScale);
                return 0;
            }
            if (strcmp(key, "linear_damping") == 0)
            {
                c.linearDamping = static_cast<float>(luaL_checknumber(state, 3));
                if (validBody) p2d->SetLinearDamping(c.bodyId, c.linearDamping);
                return 0;
            }
            if (strcmp(key, "angular_damping") == 0)
            {
                c.angularDamping = static_cast<float>(luaL_checknumber(state, 3));
                if (validBody) p2d->SetAngularDamping(c.bodyId, c.angularDamping);
                return 0;
            }
            if (strcmp(key, "fixed_rotation") == 0)
            {
                c.fixedRotation = lua_toboolean(state, 3) != 0;
                if (validBody) p2d->SetMotionLock(c.bodyId, false, false, c.fixedRotation);
                return 0;
            }
            break;
        }
        case ComponentType::Rigidbody3D:
        {
            auto &c = entity.GetComponent<RigidbodyComponent>();
            auto dynActor = c.dynamicActor.lock();
            if (strcmp(key, "linear_velocity") == 0)
            {
                c.linearVelocity = ReadVector(state, 3);
                if (dynActor) dynActor->SetLinearVelocity(c.linearVelocity);
                return 0;
            }
            if (strcmp(key, "angular_velocity") == 0)
            {
                c.angularVelocity = ReadVector(state, 3);
                if (dynActor) dynActor->SetAngularVelocity(c.angularVelocity);
                return 0;
            }
            if (strcmp(key, "use_gravity") == 0)
            {
                c.useGravity = lua_toboolean(state, 3) != 0;
                if (dynActor) dynActor->SetGravityFactor(c.useGravity ? c.gravityFactor : 0.0f);
                return 0;
            }
            if (strcmp(key, "gravity_factor") == 0)
            {
                c.gravityFactor = static_cast<float>(luaL_checknumber(state, 3));
                if (dynActor) dynActor->SetGravityFactor(c.useGravity ? c.gravityFactor : 0.0f);
                return 0;
            }
            if (strcmp(key, "friction") == 0)
            {
                c.friction = static_cast<float>(luaL_checknumber(state, 3));
                if (dynActor) dynActor->SetFriction(c.friction);
                if (auto stActor = c.staticActor.lock()) stActor->SetFriction(c.friction);
                return 0;
            }
            if (strcmp(key, "restitution") == 0)
            {
                c.restitution = static_cast<float>(luaL_checknumber(state, 3));
                if (dynActor) dynActor->SetRestitution(c.restitution);
                if (auto stActor = c.staticActor.lock()) stActor->SetRestitution(c.restitution);
                return 0;
            }
            if (strcmp(key, "linear_damping") == 0)
            {
                c.linearDamping = static_cast<float>(luaL_checknumber(state, 3));
                if (dynActor) dynActor->SetLinearDamping(c.linearDamping);
                return 0;
            }
            if (strcmp(key, "angular_damping") == 0)
            {
                c.angularDamping = static_cast<float>(luaL_checknumber(state, 3));
                if (dynActor) dynActor->SetAngularDamping(c.angularDamping);
                return 0;
            }
            if (strcmp(key, "is_sensor") == 0)
            {
                c.isSensor = lua_toboolean(state, 3) != 0;
                c.dirty = true;
                return 0;
            }
            if (strcmp(key, "layer") == 0)
            {
                c.layer = std::min<uint32_t>(static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_checkinteger(state, 3))), physics::MAX_PHYSICS_LAYERS - 1);
                c.dirty = true;
                return 0;
            }
            if (strcmp(key, "mass") == 0)
            {
                c.mass = static_cast<float>(luaL_checknumber(state, 3));
                c.dirty = true;
                return 0;
            }
            break;
        }
        case ComponentType::CharacterController:
        {
            auto &c = entity.GetComponent<CharacterControllerComponent>();
            if (strcmp(key, "linear_velocity") == 0)
            {
                c.desiredVelocity = ReadVector(state, 3);
                c.linearVelocity = c.desiredVelocity;
                if (auto actor = c.character.lock())
                    actor->SetLinearVelocity(c.desiredVelocity);
                return 0;
            }
            if (strcmp(key, "radius") == 0) { c.radius = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "height") == 0) { c.height = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "max_step_height") == 0) { c.maxStepHeight = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "max_slope_angle") == 0) { c.maxSlopeAngle = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "gravity_factor") == 0) { c.gravityFactor = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "coyote_time") == 0) { c.coyoteTime = std::max(0.0f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            if (strcmp(key, "jump_buffer_time") == 0) { c.jumpBufferTime = std::max(0.0f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            if (strcmp(key, "air_control_factor") == 0) { c.airControlFactor = glm::clamp(static_cast<float>(luaL_checknumber(state, 3)), 0.0f, 1.0f); return 0; }
            if (strcmp(key, "slope_slide_speed") == 0) { c.slopeSlideSpeed = std::max(0.0f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            if (strcmp(key, "root_motion_mode") == 0) { c.rootMotionMode = static_cast<CharacterRootMotionMode>(std::clamp<int>(static_cast<int>(luaL_checkinteger(state, 3)), 0, 2)); return 0; }
            break;
        }
        case ComponentType::Sprite2D:
        {
            auto &c = entity.GetComponent<Sprite2DComponent>();
            if (strcmp(key, "flip_x") == 0) { c.flipX = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "flip_y") == 0) { c.flipY = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "color") == 0 && lua_istable(state, 3)) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "tiling_factor") == 0 && lua_istable(state, 3)) { c.tilingFactor = ReadVec2(state, 3); return 0; }
            break;
        }
        case ComponentType::Circle2D:
        {
            auto &c = entity.GetComponent<Circle2DComponent>();
            if (strcmp(key, "color") == 0) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "thickness") == 0) { c.thickness = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "fade") == 0) { c.fade = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            break;
        }
        case ComponentType::AudioSource:
        {
            auto &c = entity.GetComponent<AudioSourceComponent>();
            auto sound = GetAudioSound(ref->scene, c);
            if (strcmp(key, "volume") == 0)
            {
                c.volume = static_cast<float>(luaL_checknumber(state, 3));
                if (sound) sound->SetVolume(c.volume);
                return 0;
            }
            if (strcmp(key, "pitch") == 0)
            {
                c.pitch = static_cast<float>(luaL_checknumber(state, 3));
                if (sound) sound->SetPitch(c.pitch);
                return 0;
            }
            if (strcmp(key, "pan") == 0)
            {
                c.pan = static_cast<float>(luaL_checknumber(state, 3));
                if (sound) sound->SetPan(c.pan);
                return 0;
            }
            if (strcmp(key, "loop") == 0)
            {
                c.loop = lua_toboolean(state, 3) != 0;
                if (sound)
                {
                    FMOD_MODE mode = sound->GetMode();
                    mode = c.loop ? ((mode & ~FMOD_LOOP_OFF) | FMOD_LOOP_NORMAL) : ((mode & ~FMOD_LOOP_NORMAL) | FMOD_LOOP_OFF);
                    sound->SetMode(mode);
                }
                return 0;
            }
            if (strcmp(key, "play_on_start") == 0) { c.playOnStart = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "spatial") == 0)
            {
                c.spatial = lua_toboolean(state, 3) != 0;
                if (sound) sound->SetSpatial(c.spatial);
                return 0;
            }
            if (strcmp(key, "min_distance") == 0)
            {
                c.minDistance = std::max(0.01f, static_cast<float>(luaL_checknumber(state, 3)));
                if (c.maxDistance < c.minDistance) c.maxDistance = c.minDistance;
                if (sound) sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                return 0;
            }
            if (strcmp(key, "max_distance") == 0)
            {
                c.maxDistance = std::max(c.minDistance, static_cast<float>(luaL_checknumber(state, 3)));
                if (sound) sound->Set3DMinMaxDistance(c.minDistance, c.maxDistance);
                return 0;
            }
            break;
        }
        case ComponentType::AudioListener:
        {
            auto &c = entity.GetComponent<AudioListenerComponent>();
            if (strcmp(key, "enabled") == 0) { c.enabled = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "primary") == 0) { c.primary = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "doppler_scale") == 0) { c.dopplerScale = std::max(0.0f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            if (strcmp(key, "distance_factor") == 0) { c.distanceFactor = std::max(0.001f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            if (strcmp(key, "rolloff_scale") == 0) { c.rolloffScale = std::max(0.0f, static_cast<float>(luaL_checknumber(state, 3))); return 0; }
            break;
        }
        case ComponentType::StaticMesh:
        {
            auto &c = entity.GetComponent<StaticMeshComponent>();
            if (strcmp(key, "asset_handle") == 0) { c.handle = AssetHandle(static_cast<uint64_t>(luaL_checkinteger(state, 3))); return 0; }
            break;
        }
        case ComponentType::SkeletalMesh:
        {
            auto &c = entity.GetComponent<SkeletalMeshComponent>();
            if (strcmp(key, "asset_handle") == 0) { c.handle = AssetHandle(static_cast<uint64_t>(luaL_checkinteger(state, 3))); return 0; }
            if (strcmp(key, "animator_handle") == 0) { c.runtimeAnimatorHandle = AssetHandle(static_cast<uint64_t>(luaL_checkinteger(state, 3))); return 0; }
            if (strcmp(key, "current_state") == 0) { c.currentStateName = luaL_checkstring(state, 3); return 0; }
            if (strcmp(key, "unique_animator") == 0) { c.uniqueAnimator = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "foot_ik_enabled") == 0) { c.footIK.enabled = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "foot_ik_weight") == 0) { c.footIK.weight = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "look_at_enabled") == 0) { c.lookAtIK.enabled = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "look_at_weight") == 0) { c.lookAtIK.weight = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "look_at_target") == 0) { c.lookAtIK.targetWorldPos = ReadVector(state, 3); return 0; }
            break;
        }
        case ComponentType::Camera:
        {
            auto &c = entity.GetComponent<CameraComponent>();
            if (strcmp(key, "primary") == 0) { c.primary = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "fov") == 0) { c.camera.fov = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "near_plane") == 0 || strcmp(key, "near_clip") == 0) { c.camera.nearPlane = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "far_plane") == 0 || strcmp(key, "far_clip") == 0) { c.camera.farPlane = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "ortho_size") == 0) { c.camera.orthoSize = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "projection_type") == 0)
            {
                const std::string proj = luaL_checkstring(state, 3);
                c.camera.projectionType = (proj == "orthographic" || proj == "ortho") ? ProjectionType::Orthographic : ProjectionType::Perspective;
                return 0;
            }
            break;
        }
        case ComponentType::DirectionalLight:
        {
            auto &c = entity.GetComponent<DirectionalLightComponent>();
            if (strcmp(key, "color") == 0) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "intensity") == 0) { c.intensity = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "shadow_distance") == 0) { c.shadowDistance = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "cascade_shadow") == 0) { c.cascadeShadow = lua_toboolean(state, 3) != 0; return 0; }
            break;
        }
        case ComponentType::PointLight:
        {
            auto &c = entity.GetComponent<PointLightComponent>();
            if (strcmp(key, "color") == 0) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "intensity") == 0) { c.intensity = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "range") == 0) { c.range = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "enabled") == 0) { c.enabled = lua_toboolean(state, 3) != 0; return 0; }
            break;
        }
        case ComponentType::SpotLight:
        {
            auto &c = entity.GetComponent<SpotLightComponent>();
            if (strcmp(key, "color") == 0) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "intensity") == 0) { c.intensity = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "range") == 0) { c.range = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "enabled") == 0) { c.enabled = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "inner_cone_angle") == 0) { c.innerConeAngle = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "outer_cone_angle") == 0) { c.outerConeAngle = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            break;
        }
        case ComponentType::BoxCollider:
        {
            auto &c = entity.GetComponent<BoxColliderComponent>();
            if (strcmp(key, "center") == 0) { c.center = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "scale") == 0 || strcmp(key, "size") == 0) { c.scale = ReadVector(state, 3); c.dirty = true; return 0; }
            break;
        }
        case ComponentType::SphereCollider:
        {
            auto &c = entity.GetComponent<SphereColliderComponent>();
            if (strcmp(key, "center") == 0) { c.center = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "radius") == 0) { c.radius = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            break;
        }
        case ComponentType::CapsuleCollider:
        {
            auto &c = entity.GetComponent<CapsuleColliderComponent>();
            if (strcmp(key, "center") == 0) { c.center = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "radius") == 0) { c.radius = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "height") == 0) { c.height = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            break;
        }
        case ComponentType::BoxCollider2D:
        {
            auto &c = entity.GetComponent<BoxCollider2DComponent>();
            if (strcmp(key, "size") == 0) { c.size = ReadVec2(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "offset") == 0) { c.offset = ReadVec2(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "friction") == 0) { c.friction = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "restitution") == 0) { c.restitution = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "density") == 0) { c.density = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "is_sensor") == 0) { c.isSensor = lua_toboolean(state, 3) != 0; c.dirty = true; return 0; }
            break;
        }
        case ComponentType::CircleCollider2D:
        {
            auto &c = entity.GetComponent<CircleCollider2DComponent>();
            if (strcmp(key, "center") == 0) { c.center = ReadVec2(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "radius") == 0) { c.radius = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "friction") == 0) { c.friction = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "restitution") == 0) { c.restitution = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "density") == 0) { c.density = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "is_sensor") == 0) { c.isSensor = lua_toboolean(state, 3) != 0; c.dirty = true; return 0; }
            break;
        }
        case ComponentType::Text:
        {
            auto &c = entity.GetComponent<TextComponent>();
            if (strcmp(key, "text") == 0) { c.text = luaL_checkstring(state, 3); return 0; }
            if (strcmp(key, "color") == 0) { c.color = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "kerning") == 0) { c.kerning = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "line_spacing") == 0) { c.lineSpacing = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "font_size") == 0) { c.fontSize = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "screen_space") == 0) { c.screenSpace = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "billboard") == 0) { c.billboard = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "center_align") == 0) { c.centerAlign = lua_toboolean(state, 3) != 0; return 0; }
            break;
        }
        case ComponentType::Widget:
        {
            auto &c = entity.GetComponent<WidgetComponent>();
            if (strcmp(key, "widget_handle") == 0) { c.widgetHandle = AssetHandle(static_cast<uint64_t>(luaL_checkinteger(state, 3))); return 0; }
            break;
        }
        case ComponentType::NetworkIdentity:
        {
            auto &c = entity.GetComponent<NetworkIdentityComponent>();
            if (strcmp(key, "replicate") == 0) { c.replicate = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "is_local_player") == 0) { c.isLocalPlayer = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "sync_mask") == 0) { c.syncComponentsMask = static_cast<uint32_t>(luaL_checkinteger(state, 3)); return 0; }
            break;
        }
        case ComponentType::PhysicsJoint:
        {
            auto &c = entity.GetComponent<PhysicsJointComponent>();
            if (strcmp(key, "connected_entity") == 0)
            {
                if (lua_isinteger(state, 3)) c.connectedEntity = UUID(static_cast<uint64_t>(lua_tointeger(state, 3)));
                else if (auto *other = static_cast<EntityRef *>(luaL_testudata(state, 3, kEntityMetatable)))
                {
                    Entity otherEnt = ResolveEntity(other->scene, other->id);
                    if (otherEnt) c.connectedEntity = otherEnt.GetUUID();
                }
                c.dirty = true;
                return 0;
            }
            if (strcmp(key, "type") == 0 || strcmp(key, "joint_type") == 0)
            {
                c.desc.type = physics::JointTypeFromString(luaL_checkstring(state, 3));
                c.dirty = true;
                return 0;
            }
            if (strcmp(key, "space") == 0)
            {
                c.desc.space = (strcmp(luaL_checkstring(state, 3), "World") == 0) ? physics::JointSpace::World : physics::JointSpace::Local;
                c.dirty = true;
                return 0;
            }
            if (strcmp(key, "anchor_a") == 0) { c.desc.localAnchorA = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "anchor_b") == 0) { c.desc.localAnchorB = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "axis_a") == 0) { c.desc.localAxisA = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "axis_b") == 0) { c.desc.localAxisB = ReadVector(state, 3); c.dirty = true; return 0; }
            if (strcmp(key, "min_distance") == 0) { c.desc.minDistance = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "max_distance") == 0) { c.desc.maxDistance = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "enable_limits") == 0) { c.desc.enableLimits = lua_toboolean(state, 3) != 0; c.dirty = true; return 0; }
            if (strcmp(key, "limits_min") == 0) { c.desc.limitsMin = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "limits_max") == 0) { c.desc.limitsMax = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "enable_spring") == 0) { c.desc.enableSpring = lua_toboolean(state, 3) != 0; c.dirty = true; return 0; }
            if (strcmp(key, "spring_frequency") == 0) { c.desc.springFrequency = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "spring_damping") == 0) { c.desc.springDamping = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "motor_state") == 0) { c.desc.motorState = physics::JointMotorStateFromString(luaL_checkstring(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "motor_velocity") == 0) { c.desc.motorTargetVelocity = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "max_motor_force") == 0) { c.desc.maxMotorForce = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            if (strcmp(key, "break_force") == 0) { c.desc.breakForce = static_cast<float>(luaL_checknumber(state, 3)); c.dirty = true; return 0; }
            break;
        }
        case ComponentType::ParticleSystem:
        {
            auto &c = entity.GetComponent<ParticleSystemComponent>();
            if (strcmp(key, "is_playing") == 0) { c.isPlaying = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "type") == 0 || strcmp(key, "emitter_type") == 0)
            {
                const char *s = luaL_checkstring(state, 3);
                if (strcmp(s, "Fire") == 0) c.settings.type = ParticleEmitterType::Fire;
                else if (strcmp(s, "Smoke") == 0) c.settings.type = ParticleEmitterType::Smoke;
                else if (strcmp(s, "Spark") == 0) c.settings.type = ParticleEmitterType::Spark;
                else c.settings.type = ParticleEmitterType::Custom;
                return 0;
            }
            if (strcmp(key, "blend_mode") == 0)
            {
                c.settings.blendMode = (strcmp(luaL_checkstring(state, 3), "Additive") == 0) ? ParticleBlendMode::Additive : ParticleBlendMode::Alpha;
                return 0;
            }
            if (strcmp(key, "max_particles") == 0) { c.settings.maxParticles = static_cast<uint32_t>(luaL_checkinteger(state, 3)); return 0; }
            if (strcmp(key, "emission_rate") == 0) { c.settings.emissionRate = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "lifetime_min") == 0) { c.settings.lifetimeMin = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "lifetime_max") == 0) { c.settings.lifetimeMax = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "velocity_min") == 0) { c.settings.velocityMin = ReadVector(state, 3); return 0; }
            if (strcmp(key, "velocity_max") == 0) { c.settings.velocityMax = ReadVector(state, 3); return 0; }
            if (strcmp(key, "acceleration") == 0) { c.settings.acceleration = ReadVector(state, 3); return 0; }
            if (strcmp(key, "drag") == 0) { c.settings.drag = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "start_color") == 0) { c.settings.startColor = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "end_color") == 0) { c.settings.endColor = ReadVec4(state, 3); return 0; }
            if (strcmp(key, "start_size") == 0) { c.settings.startSize = ReadVec2(state, 3); return 0; }
            if (strcmp(key, "end_size") == 0) { c.settings.endSize = ReadVec2(state, 3); return 0; }
            if (strcmp(key, "spawn_radius") == 0) { c.settings.spawnRadius = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "velocity_alignment") == 0) { c.settings.velocityAlignment = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            break;
        }
        case ComponentType::NavAgent:
        {
            auto &c = entity.GetComponent<NavAgentComponent>();
            if (strcmp(key, "radius") == 0) { c.radius = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "height") == 0) { c.height = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "max_speed") == 0) { c.maxSpeed = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "acceleration") == 0) { c.acceleration = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "stopping_distance") == 0) { c.stoppingDistance = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "auto_rotate") == 0) { c.autoRotate = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "use_root_motion") == 0) { c.useRootMotion = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "angular_speed") == 0) { c.angularSpeed = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "draw_debug") == 0) { c.drawDebug = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "has_target") == 0) { c.hasTarget = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "target_position") == 0) { c.targetPosition = ReadVector(state, 3); return 0; }
            if (strcmp(key, "facing_mode") == 0)
            {
                const std::string mode = luaL_checkstring(state, 3);
                c.facingMode = (mode == "target" || mode == "strafe") ? NavFacingMode::FaceTarget : NavFacingMode::FaceVelocity;
                return 0;
            }
            if (strcmp(key, "face_target") == 0) { c.faceTargetPosition = ReadVector(state, 3); return 0; }
            break;
        }
        case ComponentType::Ragdoll:
        {
            auto &c = entity.GetComponent<RagdollComponent>();
            if (strcmp(key, "active") == 0) { c.active = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "blend_weight") == 0) { c.blendWeight = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "total_mass") == 0) { c.totalMass = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            break;
        }
        case ComponentType::BehaviorTree:
        {
            auto &c = entity.GetComponent<BehaviorTreeComponent>();
            if (strcmp(key, "enabled") == 0) { c.enabled = lua_toboolean(state, 3) != 0; return 0; }
            if (strcmp(key, "tick_interval") == 0) { c.tickInterval = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "tree_name") == 0) { c.treeName = luaL_checkstring(state, 3); return 0; }
            if (strcmp(key, "sight_range") == 0) { c.perception.config.sightRange = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "sight_half_angle") == 0) { c.perception.config.sightHalfAngleDeg = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "hearing_range") == 0) { c.perception.config.hearingRange = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            if (strcmp(key, "alert_decay_seconds") == 0) { c.perception.config.alertDecaySeconds = static_cast<float>(luaL_checknumber(state, 3)); return 0; }
            break;
        }
        }
        return luaL_error(state, "unsupported property '%s' for component", key);
    }

    int IgniteLog(lua_State *state)
    {
        LOG_INFO("[Lua] {}", luaL_checkstring(state, 1));
        return 0;
    }

    int IgniteLogWarn(lua_State *state)
    {
        LOG_WARN("[Lua] {}", luaL_checkstring(state, 1));
        return 0;
    }

    int IgniteLogError(lua_State *state)
    {
        LOG_ERROR("[Lua] {}", luaL_checkstring(state, 1));
        return 0;
    }

    void PushEntity(lua_State *state, Scene *scene, uint64_t id)
    {
        auto *ref = static_cast<EntityRef *>(lua_newuserdatauv(state, sizeof(EntityRef), 0));
        *ref = { scene, id };
        luaL_getmetatable(state, kEntityMetatable);
        lua_setmetatable(state, -2);
    }

    int IgniteFindEntity(lua_State *state)
    {
        Scene *scene = GetSceneUpvalue(state);
        const uint64_t id = static_cast<uint64_t>(luaL_checkinteger(state, 1));
        if (!ResolveEntity(scene, id))
        {
            lua_pushnil(state);
            return 1;
        }

        PushEntity(state, scene, id);
        return 1;
    }

    int IgniteFindEntityByName(lua_State *state)
    {
        Scene *scene = GetSceneUpvalue(state);
        const char *name = luaL_checkstring(state, 1);
        if (!scene || !scene->registry) { lua_pushnil(state); return 1; }
        for (const auto &[uuid, enttId] : scene->entities)
        {
            if (!scene->registry->valid(enttId)) continue;
            Entity e(enttId, scene);
            if (e.GetName() == name)
            {
                PushEntity(state, scene, static_cast<uint64_t>(uuid));
                return 1;
            }
        }
        lua_pushnil(state);
        return 1;
    }

    int LuaInputIsKeyPressed(lua_State *state)
    {
        const int key = static_cast<int>(luaL_checkinteger(state, 1));
        if (!InputSystem::IsGameplayInputEnabled())
        {
            lua_pushboolean(state, false);
            return 1;
        }
        lua_pushboolean(state, InputSystem::IsKeyPressed(static_cast<KeyCode>(key)));
        return 1;
    }

    int LuaInputIsMouseButtonPressed(lua_State *state)
    {
        const int button = static_cast<int>(luaL_checkinteger(state, 1));
        if (!InputSystem::IsGameplayInputEnabled())
        {
            lua_pushboolean(state, false);
            return 1;
        }
        lua_pushboolean(state, InputSystem::IsMouseButtonPressed(static_cast<MouseCode>(button)));
        return 1;
    }

    int LuaInputIsActionPressed(lua_State *state)
    {
        const char *action = luaL_checkstring(state, 1);
        if (!InputSystem::IsGameplayInputEnabled())
        {
            lua_pushboolean(state, false);
            return 1;
        }
        lua_pushboolean(state, InputSystem::IsActionPressed(action));
        return 1;
    }

    int LuaInputGetMousePosition(lua_State *state)
    {
        if (InputSystem::IsGameplayMousePositionEnabled())
        {
            PushVector(state, InputSystem::GetGameplayMousePosition());
            return 1;
        }
        const glm::ivec2 pos = InputSystem::GetMousePosition();
        PushVector(state, glm::vec2(static_cast<float>(pos.x), static_cast<float>(pos.y)));
        return 1;
    }

    static void RegisterSceneClosure(lua_State *state, Scene *scene, const char *name, lua_CFunction fn)
    {
        auto **sceneRef = static_cast<Scene **>(lua_newuserdatauv(state, sizeof(Scene *), 0));
        *sceneRef = scene;
        lua_pushcclosure(state, fn, 1);
        lua_setfield(state, -2, name);
    }

    // =========================================================================
    // Lua Field Descriptors & Decorators
    // =========================================================================
    namespace
    {
        enum class FieldDecoratorKind : int
        {
            Min = 0,
            Max,
            Range,
            Slider,
            Speed,
            Color,
            Entity,
            Asset,
            Enum,
            Int,
            Float,
            Tooltip
        };

        uint32_t NextFieldOrder(lua_State *state)
        {
            lua_getfield(state, LUA_REGISTRYINDEX, "Ignite.FieldOrderCounter");
            const lua_Integer next = lua_isinteger(state, -1) ? (lua_tointeger(state, -1) + 1) : 1;
            lua_pop(state, 1);
            lua_pushinteger(state, next);
            lua_setfield(state, LUA_REGISTRYINDEX, "Ignite.FieldOrderCounter");
            return static_cast<uint32_t>(next);
        }

        bool IsFieldDesc(lua_State *state, int index)
        {
            if (!lua_istable(state, index))
                return false;
            lua_getfield(state, index, "__ignite_field");
            const bool isField = lua_toboolean(state, -1) != 0;
            lua_pop(state, 1);
            return isField;
        }

        void MaybePromoteIntToFloat(lua_State *state, int descIdx, bool argIsNonIntFloat)
        {
            if (!argIsNonIntFloat)
                return;

            lua_getfield(state, descIdx, "_explicit_type");
            const bool explicitType = lua_toboolean(state, -1) != 0;
            lua_pop(state, 1);
            if (explicitType)
                return;

            lua_getfield(state, descIdx, "_type");
            const char *t = lua_tostring(state, -1);
            const bool isInt = (t && strcmp(t, "Int") == 0);
            lua_pop(state, 1);

            if (isInt)
            {
                lua_pushstring(state, "Float");
                lua_setfield(state, descIdx, "_type");
                lua_getfield(state, descIdx, "_default");
                if (lua_isnumber(state, -1))
                {
                    const lua_Number v = lua_tonumber(state, -1);
                    lua_pop(state, 1);
                    lua_pushnumber(state, v);
                    lua_setfield(state, descIdx, "_default");
                }
                else
                {
                    lua_pop(state, 1);
                }
            }
        }

        void CreateFieldDescFromValue(lua_State *state, int valIdx)
        {
            const int absVal = (valIdx != 0) ? lua_absindex(state, valIdx) : 0;

            lua_newtable(state);
            const int descIdx = lua_gettop(state);

            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "__ignite_field");
            lua_pushinteger(state, static_cast<lua_Integer>(NextFieldOrder(state)));
            lua_setfield(state, descIdx, "_order");
            lua_pushstring(state, "Default");
            lua_setfield(state, descIdx, "_ui");
            lua_pushnumber(state, 0.05);
            lua_setfield(state, descIdx, "_speed");
            lua_pushboolean(state, 0);
            lua_setfield(state, descIdx, "_explicit_type");

            const char *typeName = "Invalid";
            if (absVal != 0 && !lua_isnoneornil(state, absVal))
            {
                const int ltype = lua_type(state, absVal);
                if (ltype == LUA_TBOOLEAN)
                {
                    typeName = "Bool";
                    lua_pushboolean(state, lua_toboolean(state, absVal));
                    lua_setfield(state, descIdx, "_default");
                }
                else if (ltype == LUA_TNUMBER)
                {
                    if (lua_isinteger(state, absVal))
                    {
                        typeName = "Int";
                        lua_pushinteger(state, lua_tointeger(state, absVal));
                    }
                    else
                    {
                        typeName = "Float";
                        lua_pushnumber(state, lua_tonumber(state, absVal));
                    }
                    lua_setfield(state, descIdx, "_default");
                }
                else if (ltype == LUA_TSTRING)
                {
                    typeName = "String";
                    lua_pushvalue(state, absVal);
                    lua_setfield(state, descIdx, "_default");
                }
                else if (ltype == LUA_TTABLE)
                {
                    const int dim = DetectVecDim(state, absVal);
                    if (dim == 2)
                    {
                        typeName = "Vector2";
                        PushVector(state, ReadVec2(state, absVal));
                        lua_setfield(state, descIdx, "_default");
                    }
                    else if (dim == 3)
                    {
                        typeName = "Vector3";
                        PushVector(state, ReadVector(state, absVal));
                        lua_setfield(state, descIdx, "_default");
                    }
                    else if (dim >= 4)
                    {
                        typeName = "Vector4";
                        PushVector(state, ReadVec4(state, absVal));
                        lua_setfield(state, descIdx, "_default");
                    }
                }
            }

            lua_pushstring(state, typeName);
            lua_setfield(state, descIdx, "_type");

            luaL_getmetatable(state, kFieldDescMetatable);
            lua_setmetatable(state, descIdx);
        }

        void CloneFieldDesc(lua_State *state, int srcIdx)
        {
            const int absSrc = lua_absindex(state, srcIdx);
            lua_newtable(state);
            const int dstIdx = lua_gettop(state);

            lua_pushnil(state);
            while (lua_next(state, absSrc) != 0)
            {
                lua_pushvalue(state, -2); // key
                if (lua_type(state, -1) == LUA_TSTRING && strcmp(lua_tostring(state, -1), "_enum_names") == 0 && lua_istable(state, -2))
                {
                    // Deep copy _enum_names array
                    const int srcArr = lua_absindex(state, -2);
                    lua_newtable(state);
                    const int len = static_cast<int>(lua_rawlen(state, srcArr));
                    for (int i = 1; i <= len; ++i)
                    {
                        lua_rawgeti(state, srcArr, i);
                        lua_rawseti(state, -2, i);
                    }
                    lua_settable(state, dstIdx);
                    lua_pop(state, 1); // pop original table value
                }
                else
                {
                    lua_pushvalue(state, -2); // value
                    lua_settable(state, dstIdx);
                    lua_pop(state, 1); // pop value, keep key
                }
            }

            luaL_getmetatable(state, kFieldDescMetatable);
            lua_setmetatable(state, dstIdx);
        }

        void CloneOrCreateFieldDesc(lua_State *state, int argIdx)
        {
            if (IsFieldDesc(state, argIdx))
                CloneFieldDesc(state, argIdx);
            else
                CreateFieldDescFromValue(state, argIdx);
        }

        void ApplyMin(lua_State *state, int descIdx, lua_Number minVal, bool nonIntFloat)
        {
            MaybePromoteIntToFloat(state, descIdx, nonIntFloat);
            lua_pushnumber(state, minVal);
            lua_setfield(state, descIdx, "_min");
        }

        void ApplyMax(lua_State *state, int descIdx, lua_Number maxVal, bool nonIntFloat)
        {
            MaybePromoteIntToFloat(state, descIdx, nonIntFloat);
            lua_pushnumber(state, maxVal);
            lua_setfield(state, descIdx, "_max");
        }

        void ApplySlider(lua_State *state, int descIdx, bool hasMin, lua_Number minVal, bool hasMax, lua_Number maxVal, bool nonIntFloat)
        {
            MaybePromoteIntToFloat(state, descIdx, nonIntFloat);
            lua_pushstring(state, "Slider");
            lua_setfield(state, descIdx, "_ui");

            if (hasMin)
            {
                lua_pushnumber(state, minVal);
                lua_setfield(state, descIdx, "_min");
            }
            else
            {
                lua_getfield(state, descIdx, "_min");
                const bool alreadyHasMin = lua_isnumber(state, -1);
                lua_pop(state, 1);
                if (!alreadyHasMin)
                {
                    lua_pushnumber(state, 0.0);
                    lua_setfield(state, descIdx, "_min");
                }
            }

            if (hasMax)
            {
                lua_pushnumber(state, maxVal);
                lua_setfield(state, descIdx, "_max");
            }
            else
            {
                lua_getfield(state, descIdx, "_max");
                const bool alreadyHasMax = lua_isnumber(state, -1);
                lua_pop(state, 1);
                if (!alreadyHasMax)
                {
                    lua_pushnumber(state, 1.0);
                    lua_setfield(state, descIdx, "_max");
                }
            }
        }

        void ApplySpeed(lua_State *state, int descIdx, lua_Number speedVal, bool nonIntFloat)
        {
            MaybePromoteIntToFloat(state, descIdx, nonIntFloat);
            lua_pushnumber(state, speedVal);
            lua_setfield(state, descIdx, "_speed");
        }

        void ApplyColor(lua_State *state, int descIdx)
        {
            lua_pushstring(state, "Color");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");

            lua_getfield(state, descIdx, "_default");
            const bool isTbl = lua_istable(state, -1);
            const glm::vec4 col = isTbl ? ReadVec4(state, -1) : glm::vec4(1.0f);
            lua_pop(state, 1);
            PushVector(state, col);
            lua_setfield(state, descIdx, "_default");
        }

        void ApplyEntity(lua_State *state, int descIdx)
        {
            lua_pushstring(state, "Entity");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");

            lua_getfield(state, descIdx, "_default");
            if (!lua_isinteger(state, -1))
            {
                lua_pop(state, 1);
                lua_pushinteger(state, 0);
                lua_setfield(state, descIdx, "_default");
            }
            else
            {
                lua_pop(state, 1);
            }
        }

        void ApplyAsset(lua_State *state, int descIdx, const char *assetType)
        {
            lua_pushstring(state, "Asset");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");
            if (assetType && assetType[0] != '\0')
            {
                lua_pushstring(state, assetType);
                lua_setfield(state, descIdx, "_asset_type");
            }

            lua_getfield(state, descIdx, "_default");
            if (!lua_isinteger(state, -1))
            {
                lua_pop(state, 1);
                lua_pushinteger(state, 0);
                lua_setfield(state, descIdx, "_default");
            }
            else
            {
                lua_pop(state, 1);
            }
        }

        void ApplyEnum(lua_State *state, int descIdx, int optionsIdx)
        {
            const int absOpts = lua_absindex(state, optionsIdx);
            luaL_checktype(state, absOpts, LUA_TTABLE);

            lua_pushstring(state, "Enum");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");

            lua_newtable(state);
            const int len = static_cast<int>(lua_rawlen(state, absOpts));
            for (int i = 1; i <= len; ++i)
            {
                lua_rawgeti(state, absOpts, i);
                const char *opt = luaL_checkstring(state, -1);
                lua_pop(state, 1);
                lua_pushstring(state, opt);
                lua_rawseti(state, -2, i);
            }
            lua_setfield(state, descIdx, "_enum_names");

            lua_getfield(state, descIdx, "_default");
            if (lua_isnoneornil(state, -1))
            {
                lua_pop(state, 1);
                if (len > 0)
                    lua_rawgeti(state, absOpts, 1);
                else
                    lua_pushstring(state, "");
                lua_setfield(state, descIdx, "_default");
            }
            else if (lua_isinteger(state, -1) && len > 0)
            {
                const lua_Integer idx = lua_tointeger(state, -1);
                lua_pop(state, 1);
                if (idx >= 1 && idx <= len)
                    lua_rawgeti(state, absOpts, idx);
                else
                    lua_pushinteger(state, idx);
                lua_setfield(state, descIdx, "_default");
            }
            else
            {
                lua_pop(state, 1);
            }
        }

        void ApplyInt(lua_State *state, int descIdx)
        {
            lua_pushstring(state, "Int");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");

            lua_getfield(state, descIdx, "_default");
            const lua_Integer v = lua_isnumber(state, -1) ? static_cast<lua_Integer>(lua_tonumber(state, -1)) : 0;
            lua_pop(state, 1);
            lua_pushinteger(state, v);
            lua_setfield(state, descIdx, "_default");
        }

        void ApplyFloat(lua_State *state, int descIdx)
        {
            lua_pushstring(state, "Float");
            lua_setfield(state, descIdx, "_type");
            lua_pushboolean(state, 1);
            lua_setfield(state, descIdx, "_explicit_type");

            lua_getfield(state, descIdx, "_default");
            const lua_Number v = lua_isnumber(state, -1) ? lua_tonumber(state, -1) : 0.0;
            lua_pop(state, 1);
            lua_pushnumber(state, v);
            lua_setfield(state, descIdx, "_default");
        }

        void ApplyTooltip(lua_State *state, int descIdx, const char *tooltip)
        {
            lua_pushstring(state, tooltip ? tooltip : "");
            lua_setfield(state, descIdx, "_tooltip");
        }

        int FieldDecoratorClosure(lua_State *state)
        {
            const auto kind = static_cast<FieldDecoratorKind>(lua_tointeger(state, lua_upvalueindex(1)));
            CloneOrCreateFieldDesc(state, 1);
            const int descIdx = lua_gettop(state);

            switch (kind)
            {
                case FieldDecoratorKind::Min:
                    ApplyMin(state, descIdx, lua_tonumber(state, lua_upvalueindex(2)), lua_toboolean(state, lua_upvalueindex(3)) != 0);
                    break;
                case FieldDecoratorKind::Max:
                    ApplyMax(state, descIdx, lua_tonumber(state, lua_upvalueindex(2)), lua_toboolean(state, lua_upvalueindex(3)) != 0);
                    break;
                case FieldDecoratorKind::Range:
                {
                    const lua_Number lo = lua_tonumber(state, lua_upvalueindex(2));
                    const lua_Number hi = lua_tonumber(state, lua_upvalueindex(3));
                    const bool nonInt = lua_toboolean(state, lua_upvalueindex(4)) != 0;
                    ApplyMin(state, descIdx, lo, nonInt);
                    ApplyMax(state, descIdx, hi, nonInt);
                    break;
                }
                case FieldDecoratorKind::Slider:
                {
                    const bool hasBounds = lua_toboolean(state, lua_upvalueindex(2)) != 0;
                    const lua_Number lo = lua_tonumber(state, lua_upvalueindex(3));
                    const lua_Number hi = lua_tonumber(state, lua_upvalueindex(4));
                    const bool nonInt = lua_toboolean(state, lua_upvalueindex(5)) != 0;
                    ApplySlider(state, descIdx, hasBounds, lo, hasBounds, hi, nonInt);
                    break;
                }
                case FieldDecoratorKind::Speed:
                    ApplySpeed(state, descIdx, lua_tonumber(state, lua_upvalueindex(2)), lua_toboolean(state, lua_upvalueindex(3)) != 0);
                    break;
                case FieldDecoratorKind::Color:
                    ApplyColor(state, descIdx);
                    break;
                case FieldDecoratorKind::Entity:
                    ApplyEntity(state, descIdx);
                    break;
                case FieldDecoratorKind::Asset:
                    ApplyAsset(state, descIdx, lua_tostring(state, lua_upvalueindex(2)));
                    break;
                case FieldDecoratorKind::Enum:
                    ApplyEnum(state, descIdx, lua_upvalueindex(2));
                    break;
                case FieldDecoratorKind::Int:
                    ApplyInt(state, descIdx);
                    break;
                case FieldDecoratorKind::Float:
                    ApplyFloat(state, descIdx);
                    break;
                case FieldDecoratorKind::Tooltip:
                    ApplyTooltip(state, descIdx, lua_tostring(state, lua_upvalueindex(2)));
                    break;
            }
            return 1;
        }

        // Fluent methods on FieldDesc metatable (__index)
        int CheckFieldDescArg(lua_State *state)
        {
            if (!IsFieldDesc(state, 1))
                luaL_argerror(state, 1, "expected Ignite.FieldDesc");
            return 1;
        }

        int FieldMethodMin(lua_State *state)
        {
            CheckFieldDescArg(state);
            const lua_Number v = luaL_checknumber(state, 2);
            ApplyMin(state, 1, v, !lua_isinteger(state, 2));
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodMax(lua_State *state)
        {
            CheckFieldDescArg(state);
            const lua_Number v = luaL_checknumber(state, 2);
            ApplyMax(state, 1, v, !lua_isinteger(state, 2));
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodRange(lua_State *state)
        {
            CheckFieldDescArg(state);
            const lua_Number lo = luaL_checknumber(state, 2);
            const lua_Number hi = luaL_checknumber(state, 3);
            const bool nonInt = !lua_isinteger(state, 2) || !lua_isinteger(state, 3);
            ApplyMin(state, 1, lo, nonInt);
            ApplyMax(state, 1, hi, nonInt);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodSlider(lua_State *state)
        {
            CheckFieldDescArg(state);
            const int top = lua_gettop(state);
            if (top >= 3)
            {
                const lua_Number lo = luaL_checknumber(state, 2);
                const lua_Number hi = luaL_checknumber(state, 3);
                const bool nonInt = !lua_isinteger(state, 2) || !lua_isinteger(state, 3);
                ApplySlider(state, 1, true, lo, true, hi, nonInt);
            }
            else
            {
                ApplySlider(state, 1, false, 0.0, false, 1.0, false);
            }
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodSpeed(lua_State *state)
        {
            CheckFieldDescArg(state);
            const lua_Number s = luaL_checknumber(state, 2);
            ApplySpeed(state, 1, s, !lua_isinteger(state, 2));
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodColor(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyColor(state, 1);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodEntity(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyEntity(state, 1);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodAsset(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyAsset(state, 1, luaL_optstring(state, 2, ""));
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodEnum(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyEnum(state, 1, 2);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodInt(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyInt(state, 1);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodFloat(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyFloat(state, 1);
            lua_pushvalue(state, 1);
            return 1;
        }

        int FieldMethodTooltip(lua_State *state)
        {
            CheckFieldDescArg(state);
            ApplyTooltip(state, 1, luaL_checkstring(state, 2));
            lua_pushvalue(state, 1);
            return 1;
        }

        // Top-level Ignite.* field constructors & decorators
        int LuaSerializeField(lua_State *state)
        {
            if (lua_gettop(state) >= 1 && IsFieldDesc(state, 1))
                CloneFieldDesc(state, 1);
            else
                CreateFieldDescFromValue(state, lua_gettop(state) >= 1 ? 1 : 0);
            return 1;
        }

        int LuaEntityField(lua_State *state)
        {
            CreateFieldDescFromValue(state, 0);
            ApplyEntity(state, lua_gettop(state));
            return 1;
        }

        int LuaAssetField(lua_State *state)
        {
            CreateFieldDescFromValue(state, 0);
            ApplyAsset(state, lua_gettop(state), luaL_optstring(state, 1, ""));
            return 1;
        }

        int LuaDecoratorMin(lua_State *state)
        {
            const lua_Number v = luaL_checknumber(state, 1);
            const bool nonInt = !lua_isinteger(state, 1);
            if (lua_gettop(state) >= 2)
            {
                CloneOrCreateFieldDesc(state, 2);
                ApplyMin(state, lua_gettop(state), v, nonInt);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Min));
            lua_pushnumber(state, v);
            lua_pushboolean(state, nonInt ? 1 : 0);
            lua_pushcclosure(state, FieldDecoratorClosure, 3);
            return 1;
        }

        int LuaDecoratorMax(lua_State *state)
        {
            const lua_Number v = luaL_checknumber(state, 1);
            const bool nonInt = !lua_isinteger(state, 1);
            if (lua_gettop(state) >= 2)
            {
                CloneOrCreateFieldDesc(state, 2);
                ApplyMax(state, lua_gettop(state), v, nonInt);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Max));
            lua_pushnumber(state, v);
            lua_pushboolean(state, nonInt ? 1 : 0);
            lua_pushcclosure(state, FieldDecoratorClosure, 3);
            return 1;
        }

        int LuaDecoratorRange(lua_State *state)
        {
            const lua_Number lo = luaL_checknumber(state, 1);
            const lua_Number hi = luaL_checknumber(state, 2);
            const bool nonInt = !lua_isinteger(state, 1) || !lua_isinteger(state, 2);
            if (lua_gettop(state) >= 3)
            {
                CloneOrCreateFieldDesc(state, 3);
                const int descIdx = lua_gettop(state);
                ApplyMin(state, descIdx, lo, nonInt);
                ApplyMax(state, descIdx, hi, nonInt);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Range));
            lua_pushnumber(state, lo);
            lua_pushnumber(state, hi);
            lua_pushboolean(state, nonInt ? 1 : 0);
            lua_pushcclosure(state, FieldDecoratorClosure, 4);
            return 1;
        }

        int LuaDecoratorSlider(lua_State *state)
        {
            const int top = lua_gettop(state);
            if (top == 0)
            {
                lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Slider));
                lua_pushboolean(state, 0);
                lua_pushnumber(state, 0.0);
                lua_pushnumber(state, 1.0);
                lua_pushboolean(state, 0);
                lua_pushcclosure(state, FieldDecoratorClosure, 5);
                return 1;
            }
            if (top == 1 && IsFieldDesc(state, 1))
            {
                CloneFieldDesc(state, 1);
                ApplySlider(state, lua_gettop(state), false, 0.0, false, 1.0, false);
                return 1;
            }

            const lua_Number lo = luaL_checknumber(state, 1);
            const lua_Number hi = luaL_checknumber(state, 2);
            const bool nonInt = !lua_isinteger(state, 1) || !lua_isinteger(state, 2);
            if (top >= 3)
            {
                CloneOrCreateFieldDesc(state, 3);
                ApplySlider(state, lua_gettop(state), true, lo, true, hi, nonInt);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Slider));
            lua_pushboolean(state, 1);
            lua_pushnumber(state, lo);
            lua_pushnumber(state, hi);
            lua_pushboolean(state, nonInt ? 1 : 0);
            lua_pushcclosure(state, FieldDecoratorClosure, 5);
            return 1;
        }

        int LuaDecoratorSpeed(lua_State *state)
        {
            const lua_Number s = luaL_checknumber(state, 1);
            const bool nonInt = !lua_isinteger(state, 1);
            if (lua_gettop(state) >= 2)
            {
                CloneOrCreateFieldDesc(state, 2);
                ApplySpeed(state, lua_gettop(state), s, nonInt);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Speed));
            lua_pushnumber(state, s);
            lua_pushboolean(state, nonInt ? 1 : 0);
            lua_pushcclosure(state, FieldDecoratorClosure, 3);
            return 1;
        }

        int LuaDecoratorColor(lua_State *state)
        {
            if (lua_gettop(state) >= 1 && !lua_isnil(state, 1))
            {
                CloneOrCreateFieldDesc(state, 1);
                ApplyColor(state, lua_gettop(state));
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Color));
            lua_pushcclosure(state, FieldDecoratorClosure, 1);
            return 1;
        }

        int LuaDecoratorEntity(lua_State *state)
        {
            if (lua_gettop(state) >= 1 && !lua_isnil(state, 1))
            {
                CloneOrCreateFieldDesc(state, 1);
                ApplyEntity(state, lua_gettop(state));
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Entity));
            lua_pushcclosure(state, FieldDecoratorClosure, 1);
            return 1;
        }

        int LuaDecoratorAsset(lua_State *state)
        {
            const int top = lua_gettop(state);
            if (top >= 2)
            {
                const char *assetType = luaL_optstring(state, 1, "");
                CloneOrCreateFieldDesc(state, 2);
                ApplyAsset(state, lua_gettop(state), assetType);
                return 1;
            }
            if (top == 1 && IsFieldDesc(state, 1))
            {
                CloneFieldDesc(state, 1);
                ApplyAsset(state, lua_gettop(state), "");
                return 1;
            }
            const char *assetType = luaL_optstring(state, 1, "");
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Asset));
            lua_pushstring(state, assetType);
            lua_pushcclosure(state, FieldDecoratorClosure, 2);
            return 1;
        }

        int LuaDecoratorEnum(lua_State *state)
        {
            luaL_checktype(state, 1, LUA_TTABLE);
            if (lua_gettop(state) >= 2)
            {
                CloneOrCreateFieldDesc(state, 2);
                ApplyEnum(state, lua_gettop(state), 1);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Enum));
            lua_pushvalue(state, 1);
            lua_pushcclosure(state, FieldDecoratorClosure, 2);
            return 1;
        }

        int LuaDecoratorInt(lua_State *state)
        {
            if (lua_gettop(state) >= 1 && !lua_isnil(state, 1))
            {
                CloneOrCreateFieldDesc(state, 1);
                ApplyInt(state, lua_gettop(state));
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Int));
            lua_pushcclosure(state, FieldDecoratorClosure, 1);
            return 1;
        }

        int LuaDecoratorFloat(lua_State *state)
        {
            if (lua_gettop(state) >= 1 && !lua_isnil(state, 1))
            {
                CloneOrCreateFieldDesc(state, 1);
                ApplyFloat(state, lua_gettop(state));
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Float));
            lua_pushcclosure(state, FieldDecoratorClosure, 1);
            return 1;
        }

        int LuaDecoratorTooltip(lua_State *state)
        {
            const char *tip = luaL_checkstring(state, 1);
            if (lua_gettop(state) >= 2)
            {
                CloneOrCreateFieldDesc(state, 2);
                ApplyTooltip(state, lua_gettop(state), tip);
                return 1;
            }
            lua_pushinteger(state, static_cast<lua_Integer>(FieldDecoratorKind::Tooltip));
            lua_pushstring(state, tip);
            lua_pushcclosure(state, FieldDecoratorClosure, 2);
            return 1;
        }
        void RegisterFieldDescMetatable(lua_State *state)
        {
            luaL_newmetatable(state, kFieldDescMetatable);
            lua_newtable(state); // __index methods table
            lua_pushcfunction(state, FieldMethodMin);     lua_setfield(state, -2, "min");
            lua_pushcfunction(state, FieldMethodMax);     lua_setfield(state, -2, "max");
            lua_pushcfunction(state, FieldMethodRange);   lua_setfield(state, -2, "range");
            lua_pushcfunction(state, FieldMethodSlider);  lua_setfield(state, -2, "slider");
            lua_pushcfunction(state, FieldMethodSpeed);   lua_setfield(state, -2, "speed");
            lua_pushcfunction(state, FieldMethodColor);   lua_setfield(state, -2, "color");
            lua_pushcfunction(state, FieldMethodEntity);  lua_setfield(state, -2, "entity");
            lua_pushcfunction(state, FieldMethodAsset);   lua_setfield(state, -2, "asset");
            lua_pushcfunction(state, FieldMethodEnum);    lua_setfield(state, -2, "enum");
            lua_pushcfunction(state, FieldMethodInt);     lua_setfield(state, -2, "int");
            lua_pushcfunction(state, FieldMethodFloat);   lua_setfield(state, -2, "float");
            lua_pushcfunction(state, FieldMethodTooltip); lua_setfield(state, -2, "tooltip");
            lua_setfield(state, -2, "__index");
            lua_pop(state, 1);
        }
    }

    void PushLuaFieldValue(lua_State *state, Scene *scene, ScriptFieldType type, const LuaFieldValue &value)
    {
        switch (type)
        {
            case ScriptFieldType::Bool:
                lua_pushboolean(state, std::holds_alternative<bool>(value) && std::get<bool>(value) ? 1 : 0);
                break;
            case ScriptFieldType::Int:
                lua_pushinteger(state, std::holds_alternative<int32_t>(value) ? std::get<int32_t>(value) : 0);
                break;
            case ScriptFieldType::Float:
                lua_pushnumber(state, std::holds_alternative<float>(value) ? std::get<float>(value) : 0.0f);
                break;
            case ScriptFieldType::String:
                if (std::holds_alternative<std::string>(value))
                {
                    const auto &s = std::get<std::string>(value);
                    lua_pushlstring(state, s.data(), s.size());
                }
                else
                {
                    lua_pushstring(state, "");
                }
                break;
            case ScriptFieldType::Vector2:
                PushVector(state, std::holds_alternative<glm::vec2>(value) ? std::get<glm::vec2>(value) : glm::vec2(0.0f));
                break;
            case ScriptFieldType::Vector3:
                PushVector(state, std::holds_alternative<glm::vec3>(value) ? std::get<glm::vec3>(value) : glm::vec3(0.0f));
                break;
            case ScriptFieldType::Vector4:
            case ScriptFieldType::Color:
                PushVector(state, std::holds_alternative<glm::vec4>(value) ? std::get<glm::vec4>(value)
                    : (type == ScriptFieldType::Color ? glm::vec4(1.0f) : glm::vec4(0.0f)));
                break;
            case ScriptFieldType::Entity:
            {
                const uint64_t id = std::holds_alternative<uint64_t>(value) ? std::get<uint64_t>(value) : 0ULL;
                if (id != 0 && scene && ResolveEntity(scene, id))
                    PushEntity(state, scene, id);
                else
                    lua_pushnil(state);
                break;
            }
            case ScriptFieldType::Asset:
            {
                const uint64_t handle = std::holds_alternative<uint64_t>(value) ? std::get<uint64_t>(value) : 0ULL;
                lua_pushinteger(state, static_cast<lua_Integer>(handle));
                break;
            }
            case ScriptFieldType::Enum:
                if (std::holds_alternative<std::string>(value))
                {
                    const auto &s = std::get<std::string>(value);
                    lua_pushlstring(state, s.data(), s.size());
                }
                else if (std::holds_alternative<int32_t>(value))
                {
                    lua_pushinteger(state, std::get<int32_t>(value));
                }
                else
                {
                    lua_pushstring(state, "");
                }
                break;
            default:
                lua_pushnil(state);
                break;
        }
    }

    bool ReadLuaFieldValue(lua_State *state, int idx, ScriptFieldType type, LuaFieldValue &outValue)
    {
        const int absIdx = lua_absindex(state, idx);
        switch (type)
        {
            case ScriptFieldType::Bool:
                outValue = (lua_toboolean(state, absIdx) != 0);
                return true;
            case ScriptFieldType::Int:
                if (lua_isinteger(state, absIdx))
                    outValue = static_cast<int32_t>(lua_tointeger(state, absIdx));
                else if (lua_isnumber(state, absIdx))
                    outValue = static_cast<int32_t>(lua_tonumber(state, absIdx));
                else
                    outValue = int32_t(0);
                return true;
            case ScriptFieldType::Float:
                outValue = lua_isnumber(state, absIdx) ? static_cast<float>(lua_tonumber(state, absIdx)) : 0.0f;
                return true;
            case ScriptFieldType::String:
            {
                size_t len = 0;
                const char *str = lua_tolstring(state, absIdx, &len);
                outValue = str ? std::string(str, len) : std::string();
                return true;
            }
            case ScriptFieldType::Vector2:
                outValue = lua_istable(state, absIdx) ? ReadVec2(state, absIdx) : glm::vec2(0.0f);
                return true;
            case ScriptFieldType::Vector3:
                outValue = lua_istable(state, absIdx) ? ReadVector(state, absIdx) : glm::vec3(0.0f);
                return true;
            case ScriptFieldType::Vector4:
            case ScriptFieldType::Color:
                outValue = lua_istable(state, absIdx) ? ReadVec4(state, absIdx)
                    : (type == ScriptFieldType::Color ? glm::vec4(1.0f) : glm::vec4(0.0f));
                return true;
            case ScriptFieldType::Entity:
                if (lua_isnoneornil(state, absIdx))
                {
                    outValue = uint64_t(0);
                }
                else if (auto *ref = static_cast<EntityRef *>(luaL_testudata(state, absIdx, kEntityMetatable)))
                {
                    outValue = ref->id;
                }
                else if (lua_isinteger(state, absIdx))
                {
                    outValue = static_cast<uint64_t>(lua_tointeger(state, absIdx));
                }
                else
                {
                    outValue = uint64_t(0);
                }
                return true;
            case ScriptFieldType::Asset:
                if (lua_isinteger(state, absIdx))
                    outValue = static_cast<uint64_t>(lua_tointeger(state, absIdx));
                else if (lua_isnumber(state, absIdx))
                    outValue = static_cast<uint64_t>(lua_tonumber(state, absIdx));
                else
                    outValue = uint64_t(0);
                return true;
            case ScriptFieldType::Enum:
                if (lua_type(state, absIdx) == LUA_TSTRING)
                {
                    size_t len = 0;
                    const char *str = lua_tolstring(state, absIdx, &len);
                    outValue = str ? std::string(str, len) : std::string();
                }
                else if (lua_isnumber(state, absIdx))
                {
                    outValue = static_cast<int32_t>(lua_tointeger(state, absIdx));
                }
                else
                {
                    outValue = std::string();
                }
                return true;
            default:
                return false;
        }
    }

    bool ExtractFieldDescriptorsFromTable(lua_State *state, int tableIdx, std::vector<LuaFieldDesc> &outFields)
    {
        outFields.clear();
        const int absTbl = lua_absindex(state, tableIdx);
        if (!lua_istable(state, absTbl))
            return false;

        lua_pushnil(state);
        while (lua_next(state, absTbl) != 0)
        {
            if (lua_type(state, -2) == LUA_TSTRING && IsFieldDesc(state, -1))
            {
                const int descIdx = lua_gettop(state);
                LuaFieldDesc desc;
                desc.name = lua_tostring(state, -2);

                lua_getfield(state, descIdx, "_type");
                if (const char *typeStr = lua_tostring(state, -1))
                    desc.type = ScriptFieldTypeFromString(typeStr);
                lua_pop(state, 1);

                if (desc.type == ScriptFieldType::Invalid)
                {
                    LOG_WARN("[Lua] Skipping SerializeField '{}' with unknown or nil type", desc.name);
                    lua_pop(state, 1);
                    continue;
                }

                lua_getfield(state, descIdx, "_order");
                if (lua_isinteger(state, -1))
                    desc.order = static_cast<uint32_t>(lua_tointeger(state, -1));
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_ui");
                if (const char *uiStr = lua_tostring(state, -1))
                {
                    if (strcmp(uiStr, "Slider") == 0)
                        desc.uiType = FieldUIType::Slider;
                }
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_min");
                if (lua_isnumber(state, -1))
                {
                    desc.hasMin = true;
                    desc.minValue = static_cast<float>(lua_tonumber(state, -1));
                }
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_max");
                if (lua_isnumber(state, -1))
                {
                    desc.hasMax = true;
                    desc.maxValue = static_cast<float>(lua_tonumber(state, -1));
                }
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_speed");
                if (lua_isnumber(state, -1))
                    desc.speed = static_cast<float>(lua_tonumber(state, -1));
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_asset_type");
                if (const char *at = lua_tostring(state, -1))
                    desc.assetTypeFilter = at;
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_tooltip");
                if (const char *tip = lua_tostring(state, -1))
                    desc.tooltip = tip;
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_enum_names");
                if (lua_istable(state, -1))
                {
                    const int len = static_cast<int>(lua_rawlen(state, -1));
                    for (int i = 1; i <= len; ++i)
                    {
                        lua_rawgeti(state, -1, i);
                        if (const char *opt = lua_tostring(state, -1))
                            desc.enumNames.emplace_back(opt);
                        lua_pop(state, 1);
                    }
                }
                lua_pop(state, 1);

                lua_getfield(state, descIdx, "_default");
                ReadLuaFieldValue(state, -1, desc.type, desc.defaultValue);
                lua_pop(state, 1);
                desc.defaultValue = ClampLuaFieldValue(desc, desc.defaultValue);

                outFields.push_back(std::move(desc));
            }
            lua_pop(state, 1);
        }

        std::sort(outFields.begin(), outFields.end(), [](const LuaFieldDesc &a, const LuaFieldDesc &b)
        {
            if (a.order != b.order)
                return a.order < b.order;
            return a.name < b.name;
        });
        return true;
    }

    void RegisterBindings(lua_State *state, Scene *scene)
    {
        // Vec metatable
        luaL_newmetatable(state, kVecMetatable);
        lua_pushcfunction(state, VecAdd); lua_setfield(state, -2, "__add");
        lua_pushcfunction(state, VecSub); lua_setfield(state, -2, "__sub");
        lua_pushcfunction(state, VecMul); lua_setfield(state, -2, "__mul");
        lua_pushcfunction(state, VecDiv); lua_setfield(state, -2, "__div");
        lua_pushcfunction(state, VecUnm); lua_setfield(state, -2, "__unm");
        lua_pushcfunction(state, VecIndex); lua_setfield(state, -2, "__index");
        lua_pop(state, 1);

        // Entity metatable
        luaL_newmetatable(state, kEntityMetatable);
        lua_pushcfunction(state, EntityIndex);
        lua_setfield(state, -2, "__index");
        lua_pushcfunction(state, EntityNewIndex);
        lua_setfield(state, -2, "__newindex");
        lua_pop(state, 1);

        // Component metatable
        luaL_newmetatable(state, kComponentMetatable);
        lua_pushcfunction(state, ComponentIndex);
        lua_setfield(state, -2, "__index");
        lua_pushcfunction(state, ComponentNewIndex);
        lua_setfield(state, -2, "__newindex");
        lua_pop(state, 1);

        // Field descriptor metatable
        RegisterFieldDescMetatable(state);

        // Root Ignite table
        lua_newtable(state);

        lua_pushcfunction(state, IgniteLog); lua_setfield(state, -2, "Log");
        lua_pushcfunction(state, IgniteLogWarn); lua_setfield(state, -2, "LogWarn");
        lua_pushcfunction(state, IgniteLogError); lua_setfield(state, -2, "LogError");

        lua_pushcfunction(state, LuaVec2); lua_setfield(state, -2, "Vec2");
        lua_pushcfunction(state, LuaVec3); lua_setfield(state, -2, "Vec3");
        lua_pushcfunction(state, LuaVec4); lua_setfield(state, -2, "Vec4");

        lua_pushcfunction(state, LuaSerializeField);   lua_setfield(state, -2, "SerializeField");
        lua_pushcfunction(state, LuaEntityField);      lua_setfield(state, -2, "EntityField");
        lua_pushcfunction(state, LuaAssetField);       lua_setfield(state, -2, "AssetField");
        lua_pushcfunction(state, LuaDecoratorMin);     lua_setfield(state, -2, "Min");
        lua_pushcfunction(state, LuaDecoratorMax);     lua_setfield(state, -2, "Max");
        lua_pushcfunction(state, LuaDecoratorRange);   lua_setfield(state, -2, "Range");
        lua_pushcfunction(state, LuaDecoratorSlider);  lua_setfield(state, -2, "Slider");
        lua_pushcfunction(state, LuaDecoratorSpeed);   lua_setfield(state, -2, "Speed");
        lua_pushcfunction(state, LuaDecoratorColor);   lua_setfield(state, -2, "Color");
        lua_pushcfunction(state, LuaDecoratorEntity);  lua_setfield(state, -2, "Entity");
        lua_pushcfunction(state, LuaDecoratorAsset);   lua_setfield(state, -2, "Asset");
        lua_pushcfunction(state, LuaDecoratorEnum);    lua_setfield(state, -2, "Enum");
        lua_pushcfunction(state, LuaDecoratorInt);     lua_setfield(state, -2, "Int");
        lua_pushcfunction(state, LuaDecoratorFloat);   lua_setfield(state, -2, "Float");
        lua_pushcfunction(state, LuaDecoratorTooltip); lua_setfield(state, -2, "Tooltip");

        RegisterSceneClosure(state, scene, "FindEntity", IgniteFindEntity);
        RegisterSceneClosure(state, scene, "FindEntityByName", IgniteFindEntityByName);
        RegisterSceneClosure(state, scene, "CreateEntity", IgniteCreateEntity);
        RegisterSceneClosure(state, scene, "CreatePrimitive", IgniteCreatePrimitive);
        RegisterSceneClosure(state, scene, "DestroyEntity", IgniteDestroyEntity);
        RegisterSceneClosure(state, scene, "DuplicateEntity", IgniteDuplicateEntity);
        RegisterSceneClosure(state, scene, "GetEntitiesWith", IgniteGetEntitiesWith);
        RegisterSceneClosure(state, scene, "InstantiatePrefab", IgniteInstantiatePrefab);

        // Ignite.Math
        lua_newtable(state);
        lua_pushcfunction(state, MathLerp); lua_setfield(state, -2, "Lerp");
        lua_pushcfunction(state, MathClamp); lua_setfield(state, -2, "Clamp");
        lua_pushcfunction(state, MathSmoothstep); lua_setfield(state, -2, "Smoothstep");
        lua_pushcfunction(state, MathDeg2Rad); lua_setfield(state, -2, "Deg2Rad");
        lua_pushcfunction(state, MathRad2Deg); lua_setfield(state, -2, "Rad2Deg");
        lua_pushcfunction(state, VecDot); lua_setfield(state, -2, "Dot");
        lua_pushcfunction(state, VecCross); lua_setfield(state, -2, "Cross");
        lua_pushcfunction(state, VecDistance); lua_setfield(state, -2, "Distance");
        lua_pushcfunction(state, LuaVec2); lua_setfield(state, -2, "Vec2");
        lua_pushcfunction(state, LuaVec3); lua_setfield(state, -2, "Vec3");
        lua_pushcfunction(state, LuaVec4); lua_setfield(state, -2, "Vec4");
        lua_setfield(state, -2, "Math");

        // Ignite.Scene
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "Load", LuaSceneLoad);
        RegisterSceneClosure(state, scene, "Stop", LuaSceneStop);
        RegisterSceneClosure(state, scene, "GetTime", LuaSceneGetTime);
        RegisterSceneClosure(state, scene, "SetTimeScale", LuaSceneSetTimeScale);
        RegisterSceneClosure(state, scene, "GetTimeScale", LuaSceneGetTimeScale);
        RegisterSceneClosure(state, scene, "TriggerHitStop", LuaSceneTriggerHitStop);
        RegisterSceneClosure(state, scene, "GetUnscaledDeltaTime", LuaSceneGetUnscaledDeltaTime);
        RegisterSceneClosure(state, scene, "IsHitStopActive", LuaSceneIsHitStopActive);
        RegisterSceneClosure(state, scene, "IsPlaying", LuaSceneIsPlaying);
        RegisterSceneClosure(state, scene, "IsSimulating", LuaSceneIsSimulating);
        RegisterSceneClosure(state, scene, "IsPaused", LuaSceneIsPaused);
        RegisterSceneClosure(state, scene, "SetGameplayPaused", LuaSceneSetGameplayPaused);
        RegisterSceneClosure(state, scene, "IsGameplayPaused", LuaSceneIsGameplayPaused);
        RegisterSceneClosure(state, scene, "ToggleGameplayPause", LuaSceneToggleGameplayPause);
        RegisterSceneClosure(state, scene, "GetPrimaryCamera", LuaSceneGetPrimaryCamera);
        lua_setfield(state, -2, "Scene");

        // Ignite.NavMesh
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "Bake", LuaNavMeshBake);
        RegisterSceneClosure(state, scene, "FindPath", LuaNavMeshFindPath);
        RegisterSceneClosure(state, scene, "FindRandomPointInRadius", LuaNavMeshFindRandomPoint);
        RegisterSceneClosure(state, scene, "FindCoverPoint", LuaNavMeshFindCoverPoint);
        RegisterSceneClosure(state, scene, "Raycast2D", LuaNavMeshRaycast2D);
        RegisterSceneClosure(state, scene, "SampleNearestPoint", LuaNavMeshSampleNearestPoint);
        RegisterSceneClosure(state, scene, "AddObstacleAABB", LuaNavMeshAddObstacleAABB);
        RegisterSceneClosure(state, scene, "UpdateObstacleAABB", LuaNavMeshUpdateObstacleAABB);
        RegisterSceneClosure(state, scene, "AddObstacleCircle", LuaNavMeshAddObstacleCircle);
        RegisterSceneClosure(state, scene, "RemoveObstacle", LuaNavMeshRemoveObstacle);
        lua_setfield(state, -2, "NavMesh");

        // Ignite.AI
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "EmitNoiseStimulus", LuaAIEmitNoiseStimulus);
        lua_setfield(state, -2, "AI");

        // Ignite.Timer
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "After", LuaTimerAfter);
        RegisterSceneClosure(state, scene, "Every", LuaTimerEvery);
        RegisterSceneClosure(state, scene, "NextFrame", LuaTimerNextFrame);
        RegisterSceneClosure(state, scene, "Cancel", LuaTimerCancel);
        RegisterSceneClosure(state, scene, "Pause", LuaTimerPause);
        RegisterSceneClosure(state, scene, "Resume", LuaTimerResume);
        RegisterSceneClosure(state, scene, "CancelAllForEntity", LuaTimerCancelAllForEntity);
        lua_setfield(state, -2, "Timer");

        // Ignite.EnhancedInput
        lua_newtable(state);
        lua_pushcfunction(state, LuaEIPushContext); lua_setfield(state, -2, "PushContext");
        lua_pushcfunction(state, LuaEIPopContext); lua_setfield(state, -2, "PopContext");
        lua_pushcfunction(state, LuaEIClearContexts); lua_setfield(state, -2, "ClearContexts");
        lua_pushcfunction(state, LuaEIGetBool); lua_setfield(state, -2, "GetBool");
        lua_pushcfunction(state, LuaEIGetAxis1D); lua_setfield(state, -2, "GetAxis1D");
        lua_pushcfunction(state, LuaEIGetAxis2D); lua_setfield(state, -2, "GetAxis2D");
        lua_pushcfunction(state, LuaEIGetHoldProgress); lua_setfield(state, -2, "GetHoldProgress");
        lua_pushcfunction(state, LuaEIGetActiveDevice); lua_setfield(state, -2, "GetActiveDevice");
        lua_pushcfunction(state, LuaEIRumble); lua_setfield(state, -2, "Rumble");
        lua_setfield(state, -2, "EnhancedInput");

        // Ignite.Camera
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "AddTrauma", LuaCameraAddTrauma);
        RegisterSceneClosure(state, scene, "AddImpulse", LuaCameraAddImpulse);
        RegisterSceneClosure(state, scene, "GetActiveVirtualCamera", LuaCameraGetActiveVirtualCamera);
        RegisterSceneClosure(state, scene, "SetActiveVirtualCamera", LuaCameraSetActiveVirtualCamera);
        lua_setfield(state, -2, "Camera");

        // Ignite.BT
        lua_newtable(state);
        lua_pushcfunction(state, LuaBTReactiveSelector); lua_setfield(state, -2, "ReactiveSelector");
        lua_pushcfunction(state, LuaBTSelector); lua_setfield(state, -2, "Selector");
        lua_pushcfunction(state, LuaBTSequence); lua_setfield(state, -2, "Sequence");
        lua_pushcfunction(state, LuaBTParallel); lua_setfield(state, -2, "Parallel");
        lua_pushcfunction(state, LuaBTInverter); lua_setfield(state, -2, "Inverter");
        lua_pushcfunction(state, LuaBTRepeater); lua_setfield(state, -2, "Repeater");
        lua_pushcfunction(state, LuaBTCooldown); lua_setfield(state, -2, "Cooldown");
        lua_pushcfunction(state, LuaBTWait); lua_setfield(state, -2, "Wait");
        lua_pushcfunction(state, LuaBTCondition); lua_setfield(state, -2, "Condition");
        lua_pushcfunction(state, LuaBTAction); lua_setfield(state, -2, "Action");
        lua_setfield(state, -2, "BT");

        // Ignite.Physics
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "Raycast", LuaPhysicsRaycast);
        RegisterSceneClosure(state, scene, "RaycastAll", LuaPhysicsRaycastAll);
        RegisterSceneClosure(state, scene, "SphereCast", LuaPhysicsSphereCast);
        RegisterSceneClosure(state, scene, "OverlapSphere", LuaPhysicsOverlapSphere);
        RegisterSceneClosure(state, scene, "OverlapBox", LuaPhysicsOverlapBox);
        lua_setfield(state, -2, "Physics");

        // Ignite.Terrain
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State *L) -> int
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(L, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            const float x = static_cast<float>(luaL_checknumber(L, 2));
            const float z = static_cast<float>(luaL_checknumber(L, 3));
            if (entity && entity.HasComponent<TerrainComponent>())
            {
                const auto &tc = entity.GetComponent<TerrainComponent>();
                if (tc.data)
                {
                    lua_pushnumber(L, tc.data->SampleHeight(x, z));
                    return 1;
                }
            }
            lua_pushnumber(L, 0.0);
            return 1;
        });
        lua_setfield(state, -2, "SampleHeight");

        lua_pushcfunction(state, [](lua_State *L) -> int
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(L, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            const float x = static_cast<float>(luaL_checknumber(L, 2));
            const float z = static_cast<float>(luaL_checknumber(L, 3));
            if (entity && entity.HasComponent<TerrainComponent>())
            {
                const auto &tc = entity.GetComponent<TerrainComponent>();
                if (tc.data)
                {
                    PushVector(L, tc.data->SampleNormal(x, z));
                    return 1;
                }
            }
            PushVector(L, glm::vec3(0.0f, 1.0f, 0.0f));
            return 1;
        });
        lua_setfield(state, -2, "SampleNormal");

        lua_pushcfunction(state, [](lua_State *L) -> int
        {
            auto *ref = static_cast<EntityRef *>(luaL_checkudata(L, 1, kEntityMetatable));
            Entity entity = ResolveEntity(ref->scene, ref->id);
            const float x = static_cast<float>(luaL_checknumber(L, 2));
            const float z = static_cast<float>(luaL_checknumber(L, 3));
            if (entity && entity.HasComponent<TerrainComponent>())
            {
                const auto &tc = entity.GetComponent<TerrainComponent>();
                if (tc.data)
                {
                    lua_pushinteger(L, static_cast<lua_Integer>(TerrainMaterialUtils::GetDominantLayerCPU(*tc.data, x, z, tc.autoRuleBlend)));
                    return 1;
                }
            }
            lua_pushinteger(L, 0);
            return 1;
        });
        lua_setfield(state, -2, "GetDominantLayer");
        lua_setfield(state, -2, "Terrain");

        // Ignite.Debug
        lua_newtable(state);
        RegisterSceneClosure(state, scene, "DrawTextWorld", LuaDebugDrawTextWorld);
        RegisterSceneClosure(state, scene, "DrawTextScreen", LuaDebugDrawTextScreen);
        RegisterSceneClosure(state, scene, "DrawLine", LuaDebugDrawLine);
        RegisterSceneClosure(state, scene, "DrawWireSphere", LuaDebugDrawWireSphere);
        RegisterSceneClosure(state, scene, "DrawWireBox", LuaDebugDrawWireBox);
        RegisterSceneClosure(state, scene, "DrawCapsule", LuaDebugDrawCapsule);
        RegisterSceneClosure(state, scene, "SetShowEntityNames", LuaDebugSetShowEntityNames);
        RegisterSceneClosure(state, scene, "GetShowEntityNames", LuaDebugGetShowEntityNames);
        lua_setfield(state, -2, "Debug");

        // Ignite.Net
        lua_newtable(state);
        lua_pushcfunction(state, LuaNetIsConnected); lua_setfield(state, -2, "IsConnected");
        lua_pushcfunction(state, LuaNetIsServerRunning); lua_setfield(state, -2, "IsServerRunning");
        lua_pushcfunction(state, LuaNetIsConnecting); lua_setfield(state, -2, "IsConnecting");
        lua_pushcfunction(state, LuaNetGetClientId); lua_setfield(state, -2, "GetClientId");
        lua_pushcfunction(state, LuaNetStartServer); lua_setfield(state, -2, "StartServer");
        lua_pushcfunction(state, LuaNetStopServer); lua_setfield(state, -2, "StopServer");
        lua_pushcfunction(state, LuaNetConnect); lua_setfield(state, -2, "Connect");
        lua_pushcfunction(state, LuaNetDisconnect); lua_setfield(state, -2, "Disconnect");
        lua_pushcfunction(state, LuaNetSpawnEntity); lua_setfield(state, -2, "SpawnEntity");
        lua_pushcfunction(state, LuaNetSendInput); lua_setfield(state, -2, "SendInput");
        lua_pushcfunction(state, LuaNetSendChat); lua_setfield(state, -2, "SendChat");
        lua_pushcfunction(state, LuaNetGetStats); lua_setfield(state, -2, "GetStats");
        lua_pushcfunction(state, LuaNetGetServerTick); lua_setfield(state, -2, "GetServerTick");
        lua_pushcfunction(state, LuaNetGetClientServerTick); lua_setfield(state, -2, "GetClientServerTick");
        lua_pushcfunction(state, LuaNetGetClientCount); lua_setfield(state, -2, "GetClientCount");
        lua_setfield(state, -2, "Net");

        // Ignite.Input
        lua_newtable(state);
        lua_pushcfunction(state, LuaInputIsKeyPressed); lua_setfield(state, -2, "IsKeyPressed");
        lua_pushcfunction(state, LuaInputIsMouseButtonPressed); lua_setfield(state, -2, "IsMouseButtonPressed");
        lua_pushcfunction(state, LuaInputIsActionPressed); lua_setfield(state, -2, "IsActionPressed");
        lua_pushcfunction(state, LuaInputGetMousePosition); lua_setfield(state, -2, "GetMousePosition");
        lua_pushcfunction(state, LuaInputGetMouseDelta); lua_setfield(state, -2, "GetMouseDelta");
        lua_pushcfunction(state, LuaInputSetMousePosition); lua_setfield(state, -2, "SetMousePosition");
        lua_pushcfunction(state, LuaInputSetCursorMode); lua_setfield(state, -2, "SetCursorMode");
        lua_pushcfunction(state, LuaInputGetCursorMode); lua_setfield(state, -2, "GetCursorMode");
        lua_pushcfunction(state, LuaInputIsMouseOverUI); lua_setfield(state, -2, "IsMouseOverUI");
        lua_pushcfunction(state, LuaInputSetMouseToCenter); lua_setfield(state, -2, "SetMouseToCenter");
        lua_setfield(state, -2, "Input");

        // Ignite.Key
        lua_newtable(state);
        auto setKey = [&](const char *k, KeyCode v) { lua_pushinteger(state, static_cast<lua_Integer>(v)); lua_setfield(state, -2, k); };
        setKey("Space", Key::Space); setKey("Enter", Key::Enter); setKey("Escape", Key::Escape);
        setKey("Tab", Key::Tab); setKey("Backspace", Key::Backspace);
        setKey("Left", Key::Left); setKey("Right", Key::Right); setKey("Up", Key::Up); setKey("Down", Key::Down);
        setKey("LeftShift", IGNITE_KEY_LSHIFT); setKey("RightShift", IGNITE_KEY_RSHIFT);
        setKey("LeftControl", IGNITE_KEY_LCTRL); setKey("RightControl", IGNITE_KEY_RCTRL);
        setKey("LeftAlt", IGNITE_KEY_LALT); setKey("RightAlt", IGNITE_KEY_RALT);
        setKey("A", Key::A); setKey("B", Key::B); setKey("C", Key::C); setKey("D", Key::D);
        setKey("E", Key::E); setKey("F", Key::F); setKey("G", Key::G); setKey("H", Key::H);
        setKey("I", Key::I); setKey("J", Key::J); setKey("K", Key::K); setKey("L", Key::L);
        setKey("M", Key::M); setKey("N", Key::N); setKey("O", Key::O); setKey("P", Key::P);
        setKey("Q", Key::Q); setKey("R", Key::R); setKey("S", Key::S); setKey("T", Key::T);
        setKey("U", Key::U); setKey("V", Key::V); setKey("W", Key::W); setKey("X", Key::X);
        setKey("Y", Key::Y); setKey("Z", Key::Z);
        setKey("D0", Key::D0); setKey("D1", Key::D1); setKey("D2", Key::D2); setKey("D3", Key::D3);
        setKey("D4", Key::D4); setKey("D5", Key::D5); setKey("D6", Key::D6); setKey("D7", Key::D7);
        setKey("D8", Key::D8); setKey("D9", Key::D9);
        setKey("F1", Key::F1); setKey("F2", Key::F2); setKey("F3", Key::F3); setKey("F4", Key::F4);
        setKey("F5", Key::F5); setKey("F6", Key::F6); setKey("F7", Key::F7); setKey("F8", Key::F8);
        setKey("F9", Key::F9); setKey("F10", Key::F10); setKey("F11", Key::F11); setKey("F12", Key::F12);
        lua_setfield(state, -2, "Key");

        // Ignite.Mouse
        lua_newtable(state);
        lua_pushinteger(state, static_cast<lua_Integer>(Mouse::ButtonLeft)); lua_setfield(state, -2, "Left");
        lua_pushinteger(state, static_cast<lua_Integer>(Mouse::ButtonRight)); lua_setfield(state, -2, "Right");
        lua_pushinteger(state, static_cast<lua_Integer>(Mouse::ButtonMiddle)); lua_setfield(state, -2, "Middle");
        lua_setfield(state, -2, "Mouse");

        RegisterUIBindings(state, scene);

        // Ignite.Vfx
        lua_newtable(state);
        lua_pushlightuserdata(state, scene);
        lua_pushcclosure(state, [](lua_State *L) -> int {
            const char *path = luaL_checkstring(L, 1);
            glm::vec3 pos = ReadVector(L, 2);
            const float scale = static_cast<float>(luaL_optnumber(L, 3, 1.0));
            const float speed = static_cast<float>(luaL_optnumber(L, 4, 1.0));
            std::filesystem::path p(path);
            if (p.is_relative()) { if (auto proj = Project::GetActive()) p = proj->GetProjectFilepath(p); }
            lua_pushinteger(L, EffekseerSystem::Get().Play(p, pos, glm::vec3(0.0f), scale, speed));
            return 1;
        }, 1);
        lua_setfield(state, -2, "Play");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            EffekseerSystem::Get().Stop(static_cast<int32_t>(luaL_checkinteger(L, 1)));
            return 0;
        });
        lua_setfield(state, -2, "Stop");
        lua_setfield(state, -2, "Vfx");

        // Ignite.Decal
        lua_newtable(state);
        lua_pushlightuserdata(state, scene);
        lua_pushcclosure(state, [](lua_State *L) -> int {
            Scene *s = static_cast<Scene *>(lua_touserdata(L, lua_upvalueindex(1)));
            if (!s) { lua_pushinteger(L, 0); return 1; }
            glm::vec3 pos = ReadVector(L, 1);
            glm::vec3 norm = ReadVector(L, 2);
            glm::vec3 ext = ReadVector(L, 3);
            const float life = static_cast<float>(luaL_optnumber(L, 4, 15.0));
            lua_pushinteger(L, static_cast<lua_Integer>(DecalPool::Get().SpawnDecal(s, pos, norm, ext, AssetHandle(0), glm::vec4(1.0f), life, 1.0f)));
            return 1;
        }, 1);
        lua_setfield(state, -2, "Spawn");
        lua_setfield(state, -2, "Decal");

        // Ignite.AudioMixer
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State *L) -> int {
            lua_pushboolean(L, AudioMixer::Get().TransitionToSnapshot(luaL_checkstring(L, 1), static_cast<float>(luaL_optnumber(L, 2, 0.5))));
            return 1;
        });
        lua_setfield(state, -2, "TransitionSnapshot");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            AudioMixer::Get().SetBusVolume(luaL_checkstring(L, 1), static_cast<float>(luaL_checknumber(L, 2)));
            return 0;
        });
        lua_setfield(state, -2, "SetBusVolume");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            AudioMixer::Get().SetBusLowPass(luaL_checkstring(L, 1), static_cast<float>(luaL_checknumber(L, 2)));
            return 0;
        });
        lua_setfield(state, -2, "SetBusLowPass");
        lua_setfield(state, -2, "AudioMixer");

        // Ignite.SaveGame
        lua_newtable(state);
        lua_pushlightuserdata(state, scene);
        lua_pushcclosure(state, [](lua_State *L) -> int {
            Scene *s = static_cast<Scene *>(lua_touserdata(L, lua_upvalueindex(1)));
            const char *slot = luaL_checkstring(L, 1);
            const char *lbl = luaL_optstring(L, 2, "");
            const char *custom = luaL_optstring(L, 3, "{}");
            lua_pushboolean(L, SaveGameManager::Get().SaveSlot(slot, lbl, s, custom, true));
            return 1;
        }, 1);
        lua_setfield(state, -2, "Save");
        lua_pushlightuserdata(state, scene);
        lua_pushcclosure(state, [](lua_State *L) -> int {
            Scene *s = static_cast<Scene *>(lua_touserdata(L, lua_upvalueindex(1)));
            SaveSlotHeader hdr;
            std::string custom;
            const bool ok = SaveGameManager::Get().LoadSlot(luaL_checkstring(L, 1), hdr, custom, s);
            lua_pushboolean(L, ok);
            lua_pushstring(L, custom.c_str());
            return 2;
        }, 1);
        lua_setfield(state, -2, "Load");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            lua_pushboolean(L, SaveGameManager::Get().DeleteSlot(luaL_checkstring(L, 1)));
            return 1;
        });
        lua_setfield(state, -2, "Delete");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            lua_pushboolean(L, SaveGameManager::Get().SlotExists(luaL_checkstring(L, 1)));
            return 1;
        });
        lua_setfield(state, -2, "Exists");
        lua_setfield(state, -2, "SaveGame");

        // Ignite.GameInstance (PersistentGameStore)
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State *L) -> int {
            PersistentGameStore::Get().SetString(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
            return 0;
        });
        lua_setfield(state, -2, "SetString");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            const std::string v = PersistentGameStore::Get().GetString(luaL_checkstring(L, 1), luaL_optstring(L, 2, ""));
            lua_pushstring(L, v.c_str());
            return 1;
        });
        lua_setfield(state, -2, "GetString");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            PersistentGameStore::Get().SetFloat(luaL_checkstring(L, 1), luaL_checknumber(L, 2));
            return 0;
        });
        lua_setfield(state, -2, "SetNumber");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            lua_pushnumber(L, PersistentGameStore::Get().GetFloat(luaL_checkstring(L, 1), luaL_optnumber(L, 2, 0.0)));
            return 1;
        });
        lua_setfield(state, -2, "GetNumber");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            PersistentGameStore::Get().SetBool(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0);
            return 0;
        });
        lua_setfield(state, -2, "SetBool");
        lua_pushcfunction(state, [](lua_State *L) -> int {
            lua_pushboolean(L, PersistentGameStore::Get().GetBool(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0));
            return 1;
        });
        lua_setfield(state, -2, "GetBool");
        lua_pushcfunction(state, [](lua_State *) -> int {
            PersistentGameStore::Get().Clear();
            return 0;
        });
        lua_setfield(state, -2, "Clear");
        lua_setfield(state, -2, "GameInstance");

        lua_setglobal(state, "Ignite");
    }
}
