// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "skeleton.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include <glm/gtx/quaternion.hpp>

namespace ignite
{
    std::vector<glm::mat4> Skeleton::GetFinalJointTransforms()
    {
        std::vector<glm::mat4> result;
        result.resize(joints.size());

        for (size_t i = 0; i < joints.size(); ++i)
        {
            const Joint &joint = joints[i];
            result[i] = joint.globalTransform * joint.inverseBindPose;
        }
        return result;
    }

    void Skeleton::UpdateGlobalTransforms()
    {
        const size_t jointCount = joints.size();
        if (jointCount == 0)
            return;

        // Memoized parent-first recursion handles arbitrary (non-topological) joint orders safely.
        std::vector<uint8_t> state(jointCount, 0); // 0 = unvisited, 1 = visiting, 2 = done
        std::function<void(size_t)> computeGlobal = [&](size_t i)
        {
            if (state[i] != 0)
                return;
            state[i] = 1;
            Joint &joint = joints[i];
            const int32_t parentId = joint.parentJointId;
            if (parentId >= 0 && static_cast<size_t>(parentId) < jointCount && parentId != static_cast<int32_t>(i))
            {
                computeGlobal(static_cast<size_t>(parentId));
                joint.globalTransform = joints[static_cast<size_t>(parentId)].globalTransform * joint.localTransform;
            }
            else
            {
                joint.globalTransform = joint.localTransform;
            }
            state[i] = 2;
        };

        for (size_t i = 0; i < jointCount; ++i)
        {
            computeGlobal(i);
        }
    }

    void Skeleton::RebuildSocketMap()
    {
        socketNameToIndex.clear();
        for (size_t i = 0; i < sockets.size(); ++i)
        {
            socketNameToIndex[sockets[i].name] = static_cast<int32_t>(i);
        }
    }

    glm::mat4 Skeleton::GetSocketWorldTransform(const std::string &socketName) const
    {
        const auto it = socketNameToIndex.find(socketName);
        if (it == socketNameToIndex.end())
        {
            return glm::mat4(1.0f);
        }

        const int32_t socketIndex = it->second;
        if (socketIndex < 0 || socketIndex >= static_cast<int32_t>(sockets.size()))
        {
            return glm::mat4(1.0f);
        }

        const JointSocket &socket = sockets[static_cast<size_t>(socketIndex)];
        const glm::mat4 socketLocal = socket.local.GetMatrix();
        if (socket.parentJointId < 0 || socket.parentJointId >= static_cast<int32_t>(joints.size()))
        {
            return socketLocal;
        }

        return joints[static_cast<size_t>(socket.parentJointId)].globalTransform * socketLocal;
    }

    bool Skeleton::Serialize(const std::filesystem::path &filepath)
    {
        BinarySerializer::SerializeSkeleton(this, filepath);
        SetDirtyFlag(false);
        return true;
    }

    Ref<Skeleton> Skeleton::Deserialize(const std::filesystem::path &filepath)
    {
        auto skeleton = BinarySerializer::DeserializeSkeleton(filepath);
        if (skeleton)
        {
            skeleton->RebuildSocketMap();
        }
        return skeleton;
    }
}
