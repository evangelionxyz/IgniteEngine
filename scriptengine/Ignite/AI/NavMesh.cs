// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;
using static Ignite.Mathf;

namespace Ignite;

public static class NavMesh
{
    public static bool Bake() => CoreInternalCalls.NavMesh_Bake();

    public static Vector3[] FindPath(Vector3 start, Vector3 goal, int maxPoints = 128)
        => CoreInternalCalls.NavMesh_FindPath(start, goal, maxPoints);

    public static bool FindRandomPointInRadius(Vector3 center, float radius, out Vector3 point)
        => CoreInternalCalls.NavMesh_FindRandomPointInRadius(center, radius, out point);

    public static bool FindCoverPoint(Vector3 agentPos, Vector3 threatPos, float searchRadius, out Vector3 coverPos)
        => CoreInternalCalls.NavMesh_FindCoverPoint(agentPos, threatPos, searchRadius, out coverPos);

    public static bool Raycast2D(Vector3 start, Vector3 end, out Vector3 hitPos)
        => CoreInternalCalls.NavMesh_Raycast2D(start, end, out hitPos);

    public static bool SampleNearestPoint(Vector3 worldPos, float maxRadius, out Vector3 nearest)
        => CoreInternalCalls.NavMesh_SampleNearestPoint(worldPos, maxRadius, out nearest);

    public static uint AddObstacleAABB(Vector3 minBounds, Vector3 maxBounds)
        => CoreInternalCalls.NavMesh_AddObstacleAABB(minBounds, maxBounds);

    public static uint AddObstacleCircle(Vector3 center, float radius)
        => CoreInternalCalls.NavMesh_AddObstacleCircle(center, radius);

    public static bool RemoveObstacle(uint obstacleId)
        => CoreInternalCalls.NavMesh_RemoveObstacle(obstacleId);

    public static void EmitNoiseStimulus(Vector3 pos, float radius, ulong sourceEntityId = 0)
        => CoreInternalCalls.AI_EmitNoiseStimulus(pos, radius, sourceEntityId);
}
