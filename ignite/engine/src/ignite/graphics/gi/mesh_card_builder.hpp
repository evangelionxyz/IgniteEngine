// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_MESH_CARD_BUILDER_HPP
#define IGN_MESH_CARD_BUILDER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/math/aabb.hpp"

#include <vector>

namespace ignite
{
    class StaticMesh;

    // Generates local-space Surface Cache cards for static meshes.
    // v1 builds tight 6-face AABB cards skipping near-zero-area faces; container supports
    // variable-length N cards so v2 interior normal/depth clustering needs no layout change.
    class IGN_API MeshCardBuilder
    {
    public:
        static std::vector<MeshCardLocalDesc> BuildCardsAABB(const AABB &localAABB, float minFaceArea = 1e-4f);
        static std::vector<MeshCardLocalDesc> BuildCardsForMesh(const StaticMesh &mesh, float minFaceArea = 1e-4f);
    };
}

#endif
