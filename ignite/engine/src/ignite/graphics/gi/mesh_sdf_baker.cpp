// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "mesh_sdf_baker.hpp"
#include "mesh_card_builder.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/math/aabb.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace ignite
{
    namespace
    {
        struct Tri
        {
            glm::vec3 a;
            glm::vec3 b;
            glm::vec3 c;
            glm::vec3 centroid;
            glm::vec3 bmin;
            glm::vec3 bmax;
        };

        struct BVHNode
        {
            glm::vec3 bmin{ 0.0f };
            glm::vec3 bmax{ 0.0f };
            uint32_t leftOrFirst = 0u;
            uint32_t rightOrCount = 0u;
            bool isLeaf = false;
        };

        float DistSqPointAABB(const glm::vec3 &p, const glm::vec3 &bmin, const glm::vec3 &bmax)
        {
            const glm::vec3 q = glm::clamp(p, bmin, bmax);
            const glm::vec3 d = p - q;
            return glm::dot(d, d);
        }

        // Exact closest point on triangle (Ericson, Real-Time Collision Detection §5.1.5)
        float DistSqPointTriangle(const glm::vec3 &p, const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c)
        {
            const glm::vec3 ab = b - a;
            const glm::vec3 ac = c - a;
            const glm::vec3 ap = p - a;
            const float d1 = glm::dot(ab, ap);
            const float d2 = glm::dot(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f) return glm::dot(ap, ap);

            const glm::vec3 bp = p - b;
            const float d3 = glm::dot(ab, bp);
            const float d4 = glm::dot(ac, bp);
            if (d3 >= 0.0f && d4 <= d3) return glm::dot(bp, bp);

            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
            {
                const float v = d1 / (d1 - d3);
                const glm::vec3 q = a + v * ab;
                return glm::dot(p - q, p - q);
            }

            const glm::vec3 cp = p - c;
            const float d5 = glm::dot(ab, cp);
            const float d6 = glm::dot(ac, cp);
            if (d6 >= 0.0f && d5 <= d6) return glm::dot(cp, cp);

            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
            {
                const float w = d2 / (d2 - d6);
                const glm::vec3 q = a + w * ac;
                return glm::dot(p - q, p - q);
            }

            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
            {
                const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
                const glm::vec3 q = b + w * (c - b);
                return glm::dot(p - q, p - q);
            }

            const float denom = 1.0f / (va + vb + vc);
            const float v = vb * denom;
            const float w = vc * denom;
            const glm::vec3 q = a + ab * v + ac * w;
            return glm::dot(p - q, p - q);
        }

        // Exact solid angle subtended by triangle (a, b, c) as seen from p (Van Oosterom & Strackee 1983).
        float TriangleSolidAngle(const glm::vec3 &p, const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c)
        {
            const glm::vec3 ra = a - p;
            const glm::vec3 rb = b - p;
            const glm::vec3 rc = c - p;
            const float la = glm::length(ra);
            const float lb = glm::length(rb);
            const float lc = glm::length(rc);
            if (la < 1e-6f || lb < 1e-6f || lc < 1e-6f)
                return 0.0f;
            const float num = glm::dot(ra, glm::cross(rb, rc));
            const float den = la * lb * lc + glm::dot(ra, rb) * lc + glm::dot(rb, rc) * la + glm::dot(rc, ra) * lb;
            return 2.0f * std::atan2(num, den);
        }

        uint32_t BuildBVHRecursive(std::vector<Tri> &tris, std::vector<uint32_t> &triIndices,
            std::vector<BVHNode> &nodes, uint32_t start, uint32_t count)
        {
            const uint32_t nodeIdx = static_cast<uint32_t>(nodes.size());
            nodes.emplace_back();

            glm::vec3 bmin(std::numeric_limits<float>::max());
            glm::vec3 bmax(std::numeric_limits<float>::lowest());
            glm::vec3 cmin(std::numeric_limits<float>::max());
            glm::vec3 cmax(std::numeric_limits<float>::lowest());
            for (uint32_t i = 0; i < count; ++i)
            {
                const Tri &t = tris[triIndices[start + i]];
                bmin = glm::min(bmin, t.bmin);
                bmax = glm::max(bmax, t.bmax);
                cmin = glm::min(cmin, t.centroid);
                cmax = glm::max(cmax, t.centroid);
            }

            nodes[nodeIdx].bmin = bmin;
            nodes[nodeIdx].bmax = bmax;

            constexpr uint32_t kLeafSize = 4u;
            const glm::vec3 cExt = cmax - cmin;
            if (count <= kLeafSize || std::max({ cExt.x, cExt.y, cExt.z }) < 1e-6f)
            {
                nodes[nodeIdx].isLeaf = true;
                nodes[nodeIdx].leftOrFirst = start;
                nodes[nodeIdx].rightOrCount = count;
                return nodeIdx;
            }

            int axis = 0;
            if (cExt.y > cExt.x && cExt.y >= cExt.z) axis = 1;
            else if (cExt.z > cExt.x && cExt.z >= cExt.y) axis = 2;

            const float splitPos = 0.5f * (cmin[axis] + cmax[axis]);
            auto midIt = std::partition(triIndices.begin() + start, triIndices.begin() + start + count,
                [&](uint32_t idx) { return tris[idx].centroid[axis] < splitPos; });
            uint32_t leftCount = static_cast<uint32_t>(midIt - (triIndices.begin() + start));
            if (leftCount == 0u || leftCount == count)
            {
                leftCount = count / 2u;
                std::nth_element(triIndices.begin() + start, triIndices.begin() + start + leftCount, triIndices.begin() + start + count,
                    [&](uint32_t ia, uint32_t ib) { return tris[ia].centroid[axis] < tris[ib].centroid[axis]; });
            }

            const uint32_t leftIdx = BuildBVHRecursive(tris, triIndices, nodes, start, leftCount);
            const uint32_t rightIdx = BuildBVHRecursive(tris, triIndices, nodes, start + leftCount, count - leftCount);
            nodes[nodeIdx].isLeaf = false;
            nodes[nodeIdx].leftOrFirst = leftIdx;
            nodes[nodeIdx].rightOrCount = rightIdx;
            return nodeIdx;
        }

        float QueryClosestDistSq(const glm::vec3 &p, const std::vector<Tri> &tris,
            const std::vector<uint32_t> &triIndices, const std::vector<BVHNode> &nodes)
        {
            float bestDistSq = std::numeric_limits<float>::max();
            uint32_t stack[64];
            int sp = 0;
            stack[sp++] = 0u;

            while (sp > 0)
            {
                const BVHNode &node = nodes[stack[--sp]];
                if (DistSqPointAABB(p, node.bmin, node.bmax) >= bestDistSq)
                    continue;

                if (node.isLeaf)
                {
                    for (uint32_t i = 0; i < node.rightOrCount; ++i)
                    {
                        const Tri &t = tris[triIndices[node.leftOrFirst + i]];
                        const float dSq = DistSqPointTriangle(p, t.a, t.b, t.c);
                        if (dSq < bestDistSq)
                            bestDistSq = dSq;
                    }
                }
                else if (sp + 2 <= 64)
                {
                    const uint32_t l = node.leftOrFirst;
                    const uint32_t r = node.rightOrCount;
                    const float dl = DistSqPointAABB(p, nodes[l].bmin, nodes[l].bmax);
                    const float dr = DistSqPointAABB(p, nodes[r].bmin, nodes[r].bmax);
                    if (dl < dr)
                    {
                        if (dr < bestDistSq) stack[sp++] = r;
                        if (dl < bestDistSq) stack[sp++] = l;
                    }
                    else
                    {
                        if (dl < bestDistSq) stack[sp++] = l;
                        if (dr < bestDistSq) stack[sp++] = r;
                    }
                }
            }
            return bestDistSq;
        }
    }

    MeshSDFData MeshSDFBaker::BakeMeshSDF(
        const std::vector<glm::vec3> &vertices,
        const std::vector<uint32_t> &indices,
        uint32_t resolution)
    {
        MeshSDFData result{};
        if (vertices.empty() || indices.size() < 3u)
            return result;

        const uint32_t res = std::clamp(resolution, 8u, 64u);
        std::vector<Tri> tris;
        tris.reserve(indices.size() / 3u);

        glm::vec3 meshMin(std::numeric_limits<float>::max());
        glm::vec3 meshMax(std::numeric_limits<float>::lowest());

        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const uint32_t i0 = indices[i];
            const uint32_t i1 = indices[i + 1];
            const uint32_t i2 = indices[i + 2];
            if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
                continue;

            const glm::vec3 &a = vertices[i0];
            const glm::vec3 &b = vertices[i1];
            const glm::vec3 &c = vertices[i2];
            if (glm::length(glm::cross(b - a, c - a)) <= 1e-10f)
                continue;

            Tri t{};
            t.a = a;
            t.b = b;
            t.c = c;
            t.centroid = (a + b + c) * (1.0f / 3.0f);
            t.bmin = glm::min(glm::min(a, b), c);
            t.bmax = glm::max(glm::max(a, b), c);
            tris.push_back(t);

            meshMin = glm::min(meshMin, t.bmin);
            meshMax = glm::max(meshMax, t.bmax);
        }

        if (tris.empty())
            return result;

        const glm::vec3 rawSize = meshMax - meshMin;
        const float maxDim = std::max({ rawSize.x, rawSize.y, rawSize.z, 0.05f });
        const float pad = std::max(maxDim * (2.0f / static_cast<float>(std::max(res, 8u) - 4u)), 0.05f);

        const glm::vec3 boundsMin = meshMin - glm::vec3(pad);
        const glm::vec3 boundsMax = meshMax + glm::vec3(pad);
        const glm::vec3 boundsSize = boundsMax - boundsMin;
        const float maxDistance = std::max(glm::length(boundsSize) * 0.5f, 0.25f);

        std::vector<uint32_t> triIndices(tris.size());
        std::iota(triIndices.begin(), triIndices.end(), 0u);

        std::vector<BVHNode> nodes;
        nodes.reserve(tris.size() * 2u);
        BuildBVHRecursive(tris, triIndices, nodes, 0u, static_cast<uint32_t>(triIndices.size()));

        result.header.localBoundsMin = boundsMin;
        result.header.localBoundsMax = boundsMax;
        result.header.maxDistance = maxDistance;
        result.header.resolution = res;
        result.voxels.resize(static_cast<size_t>(res) * res * res, 127);

        constexpr float kInvFourPi = 1.0f / (4.0f * 3.14159265358979323846f);
        const glm::vec3 voxelStep = boundsSize / static_cast<float>(res);

        for (uint32_t z = 0; z < res; ++z)
        {
            for (uint32_t y = 0; y < res; ++y)
            {
                for (uint32_t x = 0; x < res; ++x)
                {
                    const glm::vec3 p = boundsMin + (glm::vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)) + 0.5f) * voxelStep;
                    const float dist = std::sqrt(QueryClosestDistSq(p, tris, triIndices, nodes));

                    // Compute generalized winding number (sign robust for both closed & slightly open meshes)
                    float windingSum = 0.0f;
                    for (const Tri &t : tris)
                    {
                        windingSum += TriangleSolidAngle(p, t.a, t.b, t.c);
                    }
                    const float winding = std::abs(windingSum) * kInvFourPi;
                    const float signedDist = (winding > 0.5f) ? -dist : dist;

                    const float norm = std::clamp(signedDist / maxDistance, -1.0f, 1.0f);
                    const int32_t q = std::clamp(static_cast<int32_t>(std::lround(norm * 127.0f)), -127, 127);
                    const size_t flatIdx = (static_cast<size_t>(z) * res + y) * res + x;
                    result.voxels[flatIdx] = static_cast<int8_t>(q);
                }
            }
        }

        return result;
    }

    bool MeshSDFBaker::BakeForStaticMesh(StaticMesh &mesh, uint32_t resolution)
    {
        std::vector<glm::vec3> positions;
        std::vector<uint32_t> indices;

        for (const auto &inst : mesh.GetMeshInstances())
        {
            if (!inst || !inst->GetPrimitive())
                continue;
            const auto &prim = inst->GetPrimitive();
            if (prim->vertices.empty())
                continue;

            // Use coarsest available LOD to speed up offline baking; falls back to LOD 0
            const uint32_t lastLod = prim->GetLODCount() > 0u ? (prim->GetLODCount() - 1u) : 0u;
            const auto &srcIndices = prim->GetLODIndices(lastLod);
            if (srcIndices.size() < 3u)
                continue;

            const uint32_t baseVertex = static_cast<uint32_t>(positions.size());
            positions.reserve(positions.size() + prim->vertices.size());
            for (const auto &v : prim->vertices)
            {
                positions.push_back(glm::vec3(inst->global * glm::vec4(v.position, 1.0f)));
            }

            indices.reserve(indices.size() + srcIndices.size());
            for (uint32_t idx : srcIndices)
            {
                indices.push_back(baseVertex + idx);
            }
        }

        if (!IsAABBValid(mesh.localAABB))
        {
            mesh.CalculateLocalAABB();
        }

        mesh.SetSurfaceCacheCards(MeshCardBuilder::BuildCardsForMesh(mesh));
        if (positions.empty() || indices.size() < 3u)
        {
            return false;
        }

        MeshSDFData sdf = BakeMeshSDF(positions, indices, resolution);
        if (!sdf.IsValid())
        {
            return false;
        }

        mesh.SetMeshSDF(std::move(sdf));
        return true;
    }
}
