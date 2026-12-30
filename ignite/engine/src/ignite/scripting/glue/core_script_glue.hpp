// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_CORE_SCRIPT_GLUE_HPP
#define IGN_CORE_SCRIPT_GLUE_HPP

#include <cstdint>
#include <glm/glm.hpp>

namespace ignite
{
    struct CoreScriptGlueAPI
    {
        void (*Debug_Log)(const char *message, uint8_t logLevel);

        bool (*Input_IsKeyPressed)(uint32_t keyCode);
        bool (*Input_IsModifierPressed)(uint16_t modCode);
        bool (*Input_IsMouseButtonPressed)(uint8_t button);
        void (*Input_GetMousePosition)(glm::vec2 *result);
        void (*Input_GetMouseDelta)(glm::vec2 *result);
        void (*Input_SetMouseToCenter)();
        void (*Input_SetCursorMode)(int32_t mode);
        int32_t (*Input_GetCursorMode)();
        bool (*Input_IsMouseOverUI)();
        bool (*Input_IsActionPressed)(const char *actionName);

        bool (*AssetManager_IsAssetHandleValid)(uint64_t handle);
        bool (*AssetManager_IsAssetLoaded)(uint64_t handle);

        uint64_t (*AssetManager_LoadAssetAsyncFromFile)(const char *filename);
        uint64_t (*AssetManager_LoadAssetImmediateFromFile)(const char *filename);

        void (*AssetManager_LoadAssetAsync)(uint64_t handle);
        void (*AssetManager_LoadAssetImmediate)(uint64_t handle);

        // ScriptableObject runtime field access
        float       (*ScriptableObject_GetFieldValueFloat)(uint64_t handle, const char *fieldName);
        int32_t     (*ScriptableObject_GetFieldValueInt)(uint64_t handle, const char *fieldName);
        bool        (*ScriptableObject_GetFieldValueBool)(uint64_t handle, const char *fieldName);
        const char *(*ScriptableObject_GetFieldValueString)(uint64_t handle, const char *fieldName);
        const char *(*ScriptableObject_GetClassName)(uint64_t handle);

        void (*Scene_Load)(uint64_t sceneAssetHandle);

        // Networking (NetworkManager)
        bool (*Net_IsConnected)();
        bool (*Net_IsServerRunning)();
        bool (*Net_IsConnecting)();
        uint32_t (*Net_GetClientId)();
        bool (*Net_StartServer)(uint16_t port, uint16_t tickRate, uint16_t snapshotRate);
        bool (*Net_StartServerDefault)();
        void (*Net_StopServer)();
        bool (*Net_Connect)(const char *address, uint16_t port, const char *playerName);
        void (*Net_Disconnect)();
        uint64_t (*Net_SpawnEntity)(const char *templateOrPrefab, const glm::vec3 *position, const glm::quat *rotation, uint32_t ownerClient);
        void (*Net_DespawnEntity)(uint64_t netId);
        void (*Net_SendInput)(const glm::vec2 *move, uint16_t buttons, float yaw);
        void (*Net_SendChat)(const char *text);
        void (*Net_KickClient)(uint32_t clientId, const char *reason);
        void (*Net_GetStats)(int32_t *outRttMs, float *outPacketLoss, float *outInKBps, float *outOutKBps, uint32_t *outClientCount);
        uint32_t (*Net_GetServerTick)();
        uint32_t (*Net_GetClientServerTick)();
        uint32_t (*Net_GetClientCount)();
        bool (*Net_GetConnectedClientAt)(uint32_t index, uint32_t *outClientId, const char **outName);
        uint32_t (*Net_GetChatCount)();
        bool (*Net_GetChatAt)(uint32_t index, uint32_t *outSenderId, const char **outSenderName, const char **outText);
        void (*Net_SetSimulationSettings)(int32_t lagMs, float lossPercent);

        uint64_t (*AssetManager_GetAssetHandleByPath)(const char *filepath);
        void (*Scene_LoadByPath)(const char *scenePath);
        void (*Scene_Stop)();
        void (*Scene_SetGameplayPaused)(bool paused);
        bool (*Scene_IsGameplayPaused)();
        void (*Scene_ToggleGameplayPause)();

        // M0.3 Scene Time & State
        float (*Scene_GetTime)();
        float (*Scene_GetTimeScale)();
        void (*Scene_SetTimeScale)(float scale);
        bool (*Scene_IsPlaying)();
        bool (*Scene_IsSimulating)();
        bool (*Scene_IsPaused)();

        // M0.3 Debug Draw
        void (*Debug_DrawLine)(const glm::vec3 *p0, const glm::vec3 *p1, const glm::vec4 *color);
        void (*Debug_DrawWireSphere)(const glm::vec3 *center, float radius, const glm::vec4 *color, int32_t segments);
        void (*Debug_DrawWireBox)(const glm::vec3 *center, const glm::vec3 *halfExtents, const glm::quat *rotation, const glm::vec4 *color);
        void (*Debug_DrawCapsule)(const glm::vec3 *center, float radius, float halfHeight, const glm::vec4 *color, int32_t segments);
        void (*Debug_DrawTextWorld)(const glm::vec3 *position, const char *text, const glm::vec4 *color, float fontSize);

        // M0.3 ScriptScheduler Timers
        uint64_t (*Timer_ScheduleAfter)(float delaySeconds, uint64_t ownerEntityId);
        uint64_t (*Timer_ScheduleEvery)(float intervalSeconds, uint32_t maxRepeats, uint64_t ownerEntityId);
        uint64_t (*Timer_ScheduleNextFrame)(uint64_t ownerEntityId);
        bool (*Timer_Cancel)(uint64_t taskId);
        bool (*Timer_Pause)(uint64_t taskId);
        bool (*Timer_Resume)(uint64_t taskId);
        void (*Timer_CancelAllForEntity)(uint64_t ownerEntityId);
        uint32_t (*Timer_DrainFired)(uint64_t *outTaskIds, uint8_t *outFinishedFlags, uint32_t maxCount);

        // M0.3 AI Global & NavMesh
        void (*AI_EmitNoiseStimulus)(const glm::vec3 *pos, float radius, uint64_t sourceUUID);
        bool (*NavMesh_Bake)();
        uint32_t (*NavMesh_FindPath)(const glm::vec3 *start, const glm::vec3 *goal, glm::vec3 *outPoints, uint32_t maxPoints);
        bool (*NavMesh_FindRandomPointInRadius)(const glm::vec3 *center, float radius, glm::vec3 *outPoint);
        bool (*NavMesh_FindCoverPoint)(const glm::vec3 *agentPos, const glm::vec3 *threatPos, float searchRadius, glm::vec3 *outCoverPos);
        bool (*NavMesh_Raycast2D)(const glm::vec3 *start, const glm::vec3 *end, glm::vec3 *outHitPos);
        bool (*NavMesh_SampleNearestPoint)(const glm::vec3 *worldPos, float maxRadius, glm::vec3 *outNearest);
        uint32_t (*NavMesh_AddObstacleAABB)(const glm::vec3 *minBounds, const glm::vec3 *maxBounds);
        uint32_t (*NavMesh_AddObstacleCircle)(const glm::vec3 *center, float radius);
        bool (*NavMesh_RemoveObstacle)(uint32_t obstacleId);

        // M1.2 Frame-Edge Input, Gamepad & Enhanced Input
        bool (*Input_WasKeyPressedThisFrame)(uint32_t keyCode);
        bool (*Input_WasKeyReleasedThisFrame)(uint32_t keyCode);
        bool (*Input_WasMouseButtonPressedThisFrame)(uint8_t button);
        bool (*Input_WasMouseButtonReleasedThisFrame)(uint8_t button);
        float (*Input_GetMouseWheelDelta)();
        bool (*Input_IsGamepadButtonPressed)(uint8_t button);
        float (*Input_GetGamepadAxis)(uint8_t axis);
        int32_t (*Input_GetActiveDeviceType)();
        bool (*Input_SetGamepadRumble)(float lowFreq, float highFreq, uint32_t durationMs);

        void (*EnhancedInput_PushContext)(uint64_t contextHandle, int32_t priority);
        void (*EnhancedInput_PushContextByPath)(const char *pathOrName, int32_t priority);
        void (*EnhancedInput_PopContext)(uint64_t contextHandle);
        void (*EnhancedInput_PopContextByName)(const char *contextName);
        void (*EnhancedInput_ClearContexts)();
        bool (*EnhancedInput_GetBool)(const char *actionName);
        float (*EnhancedInput_GetAxis1D)(const char *actionName);
        void (*EnhancedInput_GetAxis2D)(const char *actionName, glm::vec2 *result);
        float (*EnhancedInput_GetHoldProgress)(const char *actionName);
        uint32_t (*EnhancedInput_DrainEvents)(const char **outNames, uint8_t *outEventTypes, glm::vec2 *outValues, float *outElapsed, float *outHoldProgress, uint32_t maxCount);
        void (*EnhancedInput_BeginRebind)(const char *actionName, uint32_t bindingIndex);
        void (*EnhancedInput_CancelRebind)();

        // M2 Camera Manager & Time / Hit-Stop
        void (*Camera_AddTrauma)(float amount, float decay);
        void (*Camera_AddImpulse)(const glm::vec3 *dir, float strength);
        uint64_t (*Camera_GetActiveVirtualCamera)();
        void (*Camera_SetActiveVirtualCamera)(uint64_t entityID, int32_t priority);
        float (*Scene_GetRawDeltaTime)();
        float (*Scene_GetEffectiveDeltaTime)();
        bool (*Scene_IsHitStopActive)();
        void (*Scene_TriggerHitStop)(float durationSec, float scale, uint32_t groupMask, const uint64_t *entityIds, uint32_t entityCount);

        // M3 RmlUI DataModel, Element Helpers, Spatial Nav & WorldToScreenEx
        bool (*UI_CreateDataModel)(const char *modelName);
        void (*UI_RemoveDataModel)(const char *modelName);
        void (*UI_SetDataModelString)(const char *modelName, const char *key, const char *value);
        void (*UI_SetDataModelInt)(const char *modelName, const char *key, int64_t value);
        void (*UI_SetDataModelFloat)(const char *modelName, const char *key, double value);
        void (*UI_SetDataModelBool)(const char *modelName, const char *key, bool value);
        void (*UI_SetDataModelStringList)(const char *modelName, const char *key, const char **items, uint32_t count);
        void (*UI_BindDataModelEvent)(const char *modelName, const char *eventName);
        uint32_t (*UI_DrainDataModelEvents)(const char **outModels, const char **outEvents, const char **outArgsCsv, uint32_t maxCount);
        bool (*UI_SetElementText)(const char *elementId, const char *text);
        bool (*UI_SetElementStyle)(const char *elementId, const char *property, const char *value);
        bool (*UI_SetElementClass)(const char *elementId, const char *className, bool active);
        bool (*UI_SetElementAttribute)(const char *elementId, const char *attr, const char *value);
        bool (*UI_IsTextInputFocused)();
        void (*UI_ToggleDebugger)();
        void (*UI_SetDebuggerVisible)(bool visible);
        bool (*UI_ProcessGamepadNav)(int32_t navAction);
        bool (*Camera_WorldToScreenEx)(const glm::vec3 *worldPos, glm::vec2 *outDp, float *outDepth, bool *outBehind, bool *outOnScreen, glm::vec2 *outClampedDp, float *outEdgeAngleRad, float *outDistance);

        // M4 AudioMixer, DecalPool & Effekseer VFX
        void (*AudioMixer_SetBusVolume)(const char *bus, float vol);
        float (*AudioMixer_GetBusVolume)(const char *bus);
        void (*AudioMixer_SetBusLowPass)(const char *bus, float cutoffHz);
        bool (*AudioMixer_TransitionToSnapshot)(const char *name, float blendSec);
        void (*AudioMixer_GetActiveSnapshot)(const char **outSnapshot);
        uint64_t (*Decal_Spawn)(const glm::vec3 *pos, const glm::vec3 *normal, const glm::vec3 *extents, uint64_t albedoTex, const glm::vec4 *tint, float lifetime, float fadeOut);
        int32_t (*Vfx_PlayAtPosition)(const char *path, const glm::vec3 *pos, const glm::vec3 *rotEuler, float scale, float speed);
        void (*Vfx_StopHandle)(int32_t handle);

        // M5 SaveGame, PersistentGameStore & Async Scene Loading (18 slots)
        bool (*SaveGame_SaveSlot)(const char *slotId, const char *label, const char *customJson, bool compress);
        bool (*SaveGame_LoadSlot)(const char *slotId, const char **outCustomJson);
        bool (*SaveGame_DeleteSlot)(const char *slotId);
        bool (*SaveGame_SlotExists)(const char *slotId);
        void (*SaveGame_ListSlotsJson)(const char **outJson);
        void (*SaveGame_GetSlotMetaJson)(const char *slotId, const char **outJson);

        void (*GameStore_SetString)(const char *key, const char *value);
        void (*GameStore_GetString)(const char *key, const char *defaultValue, const char **outValue);
        void (*GameStore_SetInt)(const char *key, int64_t value);
        int64_t (*GameStore_GetInt)(const char *key, int64_t defaultValue);
        void (*GameStore_SetFloat)(const char *key, double value);
        double (*GameStore_GetFloat)(const char *key, double defaultValue);
        void (*GameStore_SetBool)(const char *key, bool value);
        bool (*GameStore_GetBool)(const char *key, bool defaultValue);
        void (*GameStore_Clear)();

        bool (*Scene_LoadAsync)(uint64_t sceneHandle, const char *loadingDocPath, float fadeOutSec, float fadeInSec, float minDisplaySec);
        float (*Scene_GetTransitionProgress)();
        int32_t (*Scene_GetTransitionStage)();
    };

    class CoreScriptGlue
    {
    public:
        static const CoreScriptGlueAPI *GetAPI();
    };
}

#endif