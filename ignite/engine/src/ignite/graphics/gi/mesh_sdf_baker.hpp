// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_MESH_SDF_BAKER_HPP
#define IGN_MESH_SDF_BAKER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace ignite
{
    class StaticMesh;

    // Offline CPU BVH + solid-angle generalized winding number Mesh SDF baker.
    // Quantizes signed distances to int8_t (R8_SNORM) over a padded local bounding box.
    class IGN_API MeshSDFBaker
    {
    public:
        static MeshSDFData BakeMeshSDF(
            const std::vector<glm::vec3> &vertices,
            const std::vector<uint32_t> &indices,
            uint32_t resolution = 32);

        static bool BakeForStaticMesh(StaticMesh &mesh, uint32_t resolution = 32);
    };
}

#endif
