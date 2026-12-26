// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "mesh_card_builder.hpp"
#include "ignite/graphics/objects/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ignite
{
    std::vector<MeshCardLocalDesc> MeshCardBuilder::BuildCardsAABB(const AABB &localAABB, float minFaceArea)
    {
        std::vector<MeshCardLocalDesc> cards;
        if (!IsAABBValid(localAABB))
            return cards;

        const glm::vec3 center = (localAABB.min + localAABB.max) * 0.5f;
        const glm::vec3 halfExt = glm::max((localAABB.max - localAABB.min) * 0.5f, glm::vec3(0.0f));
        constexpr float kMinDepth = 0.025f;

        struct FaceDef
        {
            glm::vec3 axisX;
            glm::vec3 axisY;
            glm::vec3 axisZ; // outward normal
            int idxX;
            int idxY;
            int idxZ;
            uint32_t bit;
        };

        // Orthonormal right-handed frames matching SceneCaptureRenderer lookAt conventions:
        // axisZ points outward from the box; card camera sits at center + axisZ * extentZ looking along -axisZ.
        static constexpr std::array<FaceDef, 6> kFaces = { {
            { {  0.0f, 0.0f, -1.0f }, { 0.0f, 1.0f,  0.0f }, {  1.0f,  0.0f,  0.0f }, 2, 1, 0, 1u << 0 }, // +X
            { {  0.0f, 0.0f,  1.0f }, { 0.0f, 1.0f,  0.0f }, { -1.0f,  0.0f,  0.0f }, 2, 1, 0, 1u << 1 }, // -X
            { {  1.0f, 0.0f,  0.0f }, { 0.0f, 0.0f, -1.0f }, {  0.0f,  1.0f,  0.0f }, 0, 2, 1, 1u << 2 }, // +Y
            { {  1.0f, 0.0f,  0.0f }, { 0.0f, 0.0f,  1.0f }, {  0.0f, -1.0f,  0.0f }, 0, 2, 1, 1u << 3 }, // -Y
            { {  1.0f, 0.0f,  0.0f }, { 0.0f, 1.0f,  0.0f }, {  0.0f,  0.0f,  1.0f }, 0, 1, 2, 1u << 4 }, // +Z
            { { -1.0f, 0.0f,  0.0f }, { 0.0f, 1.0f,  0.0f }, {  0.0f,  0.0f, -1.0f }, 0, 1, 2, 1u << 5 }, // -Z
        } };

        cards.reserve(6);
        for (const FaceDef &f : kFaces)
        {
            const float ex = halfExt[f.idxX];
            const float ey = halfExt[f.idxY];
            const float ez = std::max(halfExt[f.idxZ], kMinDepth);
            const float area = (2.0f * ex) * (2.0f * ey);
            if (area < minFaceArea)
                continue;

            MeshCardLocalDesc card{};
            card.localCenter = center;
            card.extentZ = ez;
            card.localAxisX = f.axisX;
            card.extentX = ex;
            card.localAxisY = f.axisY;
            card.extentY = ey;
            card.localAxisZ = f.axisZ;
            card.directionMask = f.bit;
            cards.push_back(card);
        }

        return cards;
    }

    std::vector<MeshCardLocalDesc> MeshCardBuilder::BuildCardsForMesh(const StaticMesh &mesh, float minFaceArea)
    {
        AABB box = mesh.localAABB;
        if (!IsAABBValid(box))
        {
            bool init = false;
            for (const auto &inst : mesh.GetMeshInstances())
            {
                if (!inst || !inst->GetPrimitive())
                    continue;
                for (const auto &v : inst->GetPrimitive()->vertices)
                {
                    const glm::vec3 p = glm::vec3(inst->global * glm::vec4(v.position, 1.0f));
                    if (!init)
                    {
                        box.min = box.max = p;
                        init = true;
                    }
                    else
                    {
                        box.min = glm::min(box.min, p);
                        box.max = glm::max(box.max, p);
                    }
                }
            }
        }
        return BuildCardsAABB(box, minFaceArea);
    }
}
