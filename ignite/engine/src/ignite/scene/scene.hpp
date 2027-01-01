// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCENE_HPP
#define IGN_SCENE_HPP

#define GLM_ENABLE_EXPERIMENTAL
#include <entt/entt.hpp>

#include "ignite/core/types.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/scripting/script_scheduler.hpp"
#include "ignite/ai/nav_crowd.hpp"
#include "ignite/asset/asset.hpp"
#include "camera_manager.hpp"
#include "component.hpp"

#include <unordered_map>
#include <unordered_set>
#include <mutex>
#include <queue>

namespace ignite::physics
{
    class Physics2D;
    class Physics3D;
}

namespace ignite::netproto
{
    struct ComponentSyncMsg;
}

namespace ignite
{
    class CameraComponent;
    class Entity;
    class Environment;
    class WorldEnvironment;
    class SceneRenderer;
    class Project;
    class WidgetCanvas;

    namespace lua
    {
        class ScriptRuntime;
    }

    enum class ESceneState : uint8_t
    {
        None = 0,
        Stop = 1,
        Play = 2,
        Simulate = 3,
        Paused = 4,
    };

    enum class ENetMode : uint8_t
    {
        Standalone = 0,
        DedicatedServer,
        Client,
    };

    struct DebugTextWorldItem
    {
        glm::vec3 position = glm::vec3(0.0f);
        std::string text;
        glm::vec4 color = glm::vec4(1.0f);
        float scale = 0.35f;
        bool billboard = true;
        bool center = true;
        bool depthTest = true;
    };

    struct DebugTextScreenItem
    {
        glm::vec2 position = glm::vec2(0.0f);
        std::string text;
        glm::vec4 color = glm::vec4(1.0f);
        float fontSize = 20.0f;
        bool center = false;
    };

    struct DebugLineItem
    {
        glm::vec3 p0 = glm::vec3(0.0f);
        glm::vec3 p1 = glm::vec3(0.0f);
        glm::vec4 color = glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
    };

    struct SceneAssetLoadProgress
    {
        size_t totalAssets = 0;
        size_t readyAssets = 0;
        size_t pendingAssets = 0;
        bool allReady = true;
        float progress = 1.0f;
    };

    class WorldPartition;

    class IGN_API Scene final : public Asset
    {
    public:
        Scene();
        explicit Scene(Project *project);

        ~Scene();

        void OnStart(ESceneState playOrSimulateState);
        void OnStop();

        void Pause();
        void Resume();
        void StepFrame(int frame);

        void SetGameplayPaused(bool paused);
        bool IsGameplayPaused() const { return m_GameplayPaused; }
        void ToggleGameplayPause();

        void UpdateTransforms(float deltaTime);
        void UpdateTransformRecursive(Entity entity, const glm::mat4 &parentWorldTransform, bool parentChanged = true);
        void SyncPostPhysicsTransforms();

        void OnUpdateRuntimeSimulate(float deltaTime);
        void OnFixedUpdateRuntimeSimulate(bool forceStep = false) const;

        void OnUpdateEdit(float deltaTime);
        void OnFixedUpdateEdit();

        void SetSceneRenderer(SceneRenderer *sceneRenderer) { m_SceneRenderer = sceneRenderer; }

        const ESceneState &GetState() const { return m_State; }

        void SetNetMode(ENetMode mode) { m_NetMode = mode; }
        ENetMode GetNetMode() const { return m_NetMode; }
        bool IsClient() const { return m_NetMode == ENetMode::Client; }
        bool IsServer() const { return m_NetMode == ENetMode::DedicatedServer; }

        Entity FindEntityByNetId(uint64_t netId);
        void RegisterNetEntity(uint64_t netId, Entity entity);
        void UnregisterNetEntity(uint64_t netId);

        // Network Component Synchronization
        void SerializeEntityComponents(Entity entity, uint32_t compMask, netproto::ComponentSyncMsg &outMsg) const;
        void ApplyEntityComponentSync(Entity entity, const netproto::ComponentSyncMsg &msg);
        uint32_t GetAvailableComponentMask(Entity entity) const;

        template<typename T>
        void OnComponentAdded(Entity entity, T &comp);

        Entity GetPrimaryCamera();
        Entity GetPrimaryAudioListener();
        void UpdateAudio(float deltaTime);
        void UpdateVfx(float deltaTime);
        inline Project *GetProject() { return m_Project; }
        lua::ScriptRuntime * GetLuaScriptRuntime() const { return m_LuaScriptRuntime.get(); }
        inline AssetManager *GetAssetManager() { return m_AssetManager; }

        Ref<WidgetCanvas> GetRootWidget() const;

        entt::registry *registry;
        std::unordered_map<UUID, entt::entity> entities; // uuid to entity
        std::vector<UUID> rootEntityOrder;

        inline bool IsPaused() const { return m_State == ESceneState::Paused; }
		inline bool IsStopped() const { return m_State == ESceneState::Stop; }
        inline bool IsSimulating() const { return m_State == ESceneState::Simulate; }
		inline bool IsPlaying() const { return m_State == ESceneState::Play; }
        inline bool IsRunning() const { return m_State == ESceneState::Play || m_State == ESceneState::Simulate || m_State == ESceneState::Paused; }
        inline bool HasPendingStepFrame() const { return m_StepFrame > 0; }

        static Ref<Scene> Create(Project *project);

        SceneRenderer *GetSceneRenderer() { return m_SceneRenderer; }
        Environment *GetEnvironment() const;
        WorldEnvironment *GetActiveWorldEnvironment() const;
        physics::Physics2D *GetPhysics2D() { return m_Physics2D; }
        physics::Physics3D *GetPhysics3D() { return m_Physics3D; }

        ScriptScheduler &GetScriptScheduler() { return m_ScriptScheduler; }
        NavCrowd &GetNavCrowd() { return m_NavCrowd; }
        bool BakeNavMesh(Entity navMeshEntity);
        void UpdateGameplaySystems(float deltaTime);
        void EmitNoiseStimulus(const glm::vec3 &pos, float radius, uint64_t sourceUUID = 0);

        struct FiredScriptTimer
        {
            ScheduledTaskId id = 0;
            bool finished = true;
        };
        void QueueFiredScriptTimer(ScheduledTaskId id, bool finished);
        uint32_t DrainFiredScriptTimers(uint64_t *outIds, uint8_t *outFinishedFlags, uint32_t maxCount);

        void CreatePhysics2DBody(Entity entity) const;
        void DestroyPhysics2DBody(Entity entity) const;

        std::unordered_set<AssetHandle> CollectReferencedAssetHandles() const;
        void CollectDependencies(std::vector<AssetHandle> &outDeps) const override;
        void PreloadReferencedAssets();
        SceneAssetLoadProgress GetAssetLoadProgress() const;
        bool IsReadyToPlay() const;

        // World Partition sub-scene streaming mount/unmount
        std::vector<UUID> MergeSubScene(const Ref<Scene> &subScene, UUID cellId);
        uint32_t UnloadSubScene(UUID cellId);
        bool IsCellMounted(UUID cellId) const;
        void SetWorldPartition(const Ref<WorldPartition> &partition);
        Ref<WorldPartition> GetWorldPartition() const { return m_WorldPartition; }
        void UpdateWorldPartition();

        float timeInSeconds = 0.0f;
        bool showDebugEntityNames = false;

        void SetTimeScale(float scale) { m_TimeScale = std::clamp(scale, 0.0f, 4.0f); }
        float GetTimeScale() const { return m_TimeScale; }

        CameraManager &GetCameraManager() { return m_CameraManager; }
        const CameraManager &GetCameraManager() const { return m_CameraManager; }

        void TriggerHitStop(float durationSec, float scale = 0.0f, uint32_t groupMask = kAllCombatTimeMask, std::vector<UUID> entityFilter = {});
        bool IsHitStopActive() const { return m_HitStopRemaining > 0.0f; }
        float GetRawDeltaTime() const { return m_RawDeltaTime; }
        float GetEffectiveDeltaTime() const { return m_EffectiveDeltaTime; }
        float GetTimeGroupScale(TimeGroup group) const;
        float GetEffectiveEntityDeltaTime(Entity entity, float rawDt) const;

        void AddDebugTextWorld(const DebugTextWorldItem &item) { m_DebugWorldTexts.push_back(item); }
        void AddDebugTextScreen(const DebugTextScreenItem &item) { m_DebugScreenTexts.push_back(item); }
        void AddDebugLine(const DebugLineItem &item) { m_DebugLines.push_back(item); }
        void ClearDebugDraw()
        {
            m_DebugWorldTexts.clear();
            m_DebugScreenTexts.clear();
            m_DebugLines.clear();
        }
        const std::vector<DebugTextWorldItem> &GetDebugWorldTexts() const { return m_DebugWorldTexts; }
        const std::vector<DebugTextScreenItem> &GetDebugScreenTexts() const { return m_DebugScreenTexts; }
        const std::vector<DebugLineItem> &GetDebugLines() const { return m_DebugLines; }

        static AssetType GetStaticType() { return AssetType::Scene; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }

    private:
        void OnAssetChangeSignal(const AssetChangeSignal &signal);
        void UpdateAnimations(float deltaTime);

    private:
        SceneRenderer *m_SceneRenderer;

        Project *m_Project;
        AssetManager *m_AssetManager;
        physics::Physics2D *m_Physics2D;
        physics::Physics3D *m_Physics3D;
        Scope<lua::ScriptRuntime> m_LuaScriptRuntime;

        uint32_t m_ViewportWidth;
        uint32_t m_ViewportHeight;
        uint64_t m_StepFrame = 0;
        SignalToken m_AssetChangeToken = kInvalidSignalToken;
        ESceneState m_State = ESceneState::Stop;
        std::unordered_map<UUID, std::vector<UUID>> m_StreamedCellEntities;
        Ref<WorldPartition> m_WorldPartition;
        ESceneState m_PreviousState = ESceneState::Stop;

        std::unordered_map<AssetHandle, Ref<Asset>> m_LoadedAssets;
        std::unordered_map<AssetHandle, Ref<AnimatorController>> m_SharedAnimatorCache;
        std::unordered_map<AssetHandle, AnimatorControllerRuntime> m_SharedAnimatorRuntime;
        ENetMode m_NetMode = ENetMode::Standalone;
        std::unordered_map<uint64_t, entt::entity> m_NetEntities;

        std::vector<DebugTextWorldItem> m_DebugWorldTexts;
        std::vector<DebugTextScreenItem> m_DebugScreenTexts;
        std::vector<DebugLineItem> m_DebugLines;

        ScriptScheduler m_ScriptScheduler;
        std::vector<FiredScriptTimer> m_FiredScriptTimers;
        NavCrowd m_NavCrowd;
        bool m_GameplayPaused = false;
        float m_TimeScale = 1.0f;
        CameraManager m_CameraManager;
        float m_RawDeltaTime = 0.0f;
        float m_EffectiveDeltaTime = 0.0f;
        float m_HitStopRemaining = 0.0f;
        float m_HitStopScale = 0.0f;
        uint32_t m_HitStopGroupMask = kAllCombatTimeMask;
        std::vector<UUID> m_HitStopEntityFilter;

        friend class SceneManager;
    };
}

#endif
