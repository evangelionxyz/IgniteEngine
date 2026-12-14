// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCENE_RENDERER_INTERNAL_HPP
#define IGN_SCENE_RENDERER_INTERNAL_HPP

#include "ignite/graphics/renderer/renderer_2d.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/terrain/terrain_material.hpp"
#include "ignite/terrain/terrain_culling.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/math/frustum.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/agent_controller.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/project/project.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/shadow_map.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/graphics/gi/scene_capture_renderer.hpp"
#include "ignite/graphics/objects/procedural_sky.hpp"
#include "ignite/imgui/imgui_nri.hpp"

#include <array>

namespace ignite
{
    inline const std::array<glm::mat4, MAX_BONES> &GetIdentitySkeleton()
    {
        static const std::array<glm::mat4, MAX_BONES> s_IdentitySkeleton = []()
        {
            std::array<glm::mat4, MAX_BONES> buf;
            for (int i = 0; i < MAX_BONES; ++i)
                buf[i] = glm::mat4(1.0f);
            return buf;
        }();
        return s_IdentitySkeleton;
    }
}

#endif
