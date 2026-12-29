using System;
using System.Runtime.InteropServices;

namespace Ignite.Core;

public static class CoreNativeAPI
{
    [StructLayout(LayoutKind.Sequential)]
    public struct API
    {
        public IntPtr Debug_Log;

        public IntPtr Input_IsKeyPressed;
        public IntPtr Input_IsModifierPressed;
        public IntPtr Input_IsMouseButtonPressed;
        public IntPtr Input_GetMousePosition;
        public IntPtr Input_GetMouseDelta;
        public IntPtr Input_SetMouseToCenter;
        public IntPtr Input_SetCursorMode;
        public IntPtr Input_GetCursorMode;
        public IntPtr Input_IsMouseOverUI;
        public IntPtr Input_IsActionPressed;

        public IntPtr AssetManager_IsAssetHandleValid;
        public IntPtr AssetManager_IsAssetLoaded;

        public IntPtr AssetManager_LoadAssetAsyncFromFile;
        public IntPtr AssetManager_LoadAssetImmedateFromFile;

        public IntPtr AssetManager_LoadAssetAsync;
        public IntPtr AssetManager_LoadAssetImmediate;

        // ScriptableObject
        public IntPtr ScriptableObject_GetFieldValueFloat;
        public IntPtr ScriptableObject_GetFieldValueInt;
        public IntPtr ScriptableObject_GetFieldValueBool;
        public IntPtr ScriptableObject_GetFieldValueString;
        public IntPtr ScriptableObject_GetClassName;
        public IntPtr Scene_TransitionTo;

        // Networking (NetworkManager)
        public IntPtr Net_IsConnected;
        public IntPtr Net_IsServerRunning;
        public IntPtr Net_IsConnecting;
        public IntPtr Net_GetClientId;
        public IntPtr Net_StartServer;
        public IntPtr Net_StartServerDefault;
        public IntPtr Net_StopServer;
        public IntPtr Net_Connect;
        public IntPtr Net_Disconnect;
        public IntPtr Net_SpawnEntity;
        public IntPtr Net_DespawnEntity;
        public IntPtr Net_SendInput;
        public IntPtr Net_SendChat;
        public IntPtr Net_KickClient;
        public IntPtr Net_GetStats;
        public IntPtr Net_GetServerTick;
        public IntPtr Net_GetClientServerTick;
        public IntPtr Net_GetClientCount;
        public IntPtr Net_GetConnectedClientAt;
        public IntPtr Net_GetChatCount;
        public IntPtr Net_GetChatAt;
        public IntPtr Net_SetSimulationSettings;

        public IntPtr AssetManager_GetAssetHandleByPath;
        public IntPtr Scene_LoadByPath;
        public IntPtr Scene_Stop;
        public IntPtr Scene_SetGameplayPaused;
        public IntPtr Scene_IsGameplayPaused;
        public IntPtr Scene_ToggleGameplayPause;

        // M0.3 Scene Time & State
        public IntPtr Scene_GetTime;
        public IntPtr Scene_GetTimeScale;
        public IntPtr Scene_SetTimeScale;
        public IntPtr Scene_IsPlaying;
        public IntPtr Scene_IsSimulating;
        public IntPtr Scene_IsPaused;

        // M0.3 Debug Draw
        public IntPtr Debug_DrawLine;
        public IntPtr Debug_DrawWireSphere;
        public IntPtr Debug_DrawWireBox;
        public IntPtr Debug_DrawCapsule;
        public IntPtr Debug_DrawTextWorld;

        // M0.3 ScriptScheduler Timers
        public IntPtr Timer_ScheduleAfter;
        public IntPtr Timer_ScheduleEvery;
        public IntPtr Timer_ScheduleNextFrame;
        public IntPtr Timer_Cancel;
        public IntPtr Timer_Pause;
        public IntPtr Timer_Resume;
        public IntPtr Timer_CancelAllForEntity;
        public IntPtr Timer_DrainFired;

        // M0.3 AI Global & NavMesh
        public IntPtr AI_EmitNoiseStimulus;
        public IntPtr NavMesh_Bake;
        public IntPtr NavMesh_FindPath;
        public IntPtr NavMesh_FindRandomPointInRadius;
        public IntPtr NavMesh_FindCoverPoint;
        public IntPtr NavMesh_Raycast2D;
        public IntPtr NavMesh_SampleNearestPoint;
        public IntPtr NavMesh_AddObstacleAABB;
        public IntPtr NavMesh_AddObstacleCircle;
        public IntPtr NavMesh_RemoveObstacle;

        // M1.2 Frame-Edge Input, Gamepad & Enhanced Input
        public IntPtr Input_WasKeyPressedThisFrame;
        public IntPtr Input_WasKeyReleasedThisFrame;
        public IntPtr Input_WasMouseButtonPressedThisFrame;
        public IntPtr Input_WasMouseButtonReleasedThisFrame;
        public IntPtr Input_GetMouseWheelDelta;
        public IntPtr Input_IsGamepadButtonPressed;
        public IntPtr Input_GetGamepadAxis;
        public IntPtr Input_GetActiveDeviceType;
        public IntPtr Input_SetGamepadRumble;

        public IntPtr EnhancedInput_PushContext;
        public IntPtr EnhancedInput_PushContextByPath;
        public IntPtr EnhancedInput_PopContext;
        public IntPtr EnhancedInput_PopContextByName;
        public IntPtr EnhancedInput_ClearContexts;
        public IntPtr EnhancedInput_GetBool;
        public IntPtr EnhancedInput_GetAxis1D;
        public IntPtr EnhancedInput_GetAxis2D;
        public IntPtr EnhancedInput_GetHoldProgress;
        public IntPtr EnhancedInput_DrainEvents;
        public IntPtr EnhancedInput_BeginRebind;
        public IntPtr EnhancedInput_CancelRebind;

        // M2 Camera Manager & Time / Hit-Stop
        public IntPtr Camera_AddTrauma;
        public IntPtr Camera_AddImpulse;
        public IntPtr Camera_GetActiveVirtualCamera;
        public IntPtr Camera_SetActiveVirtualCamera;
        public IntPtr Scene_GetRawDeltaTime;
        public IntPtr Scene_GetEffectiveDeltaTime;
        public IntPtr Scene_IsHitStopActive;
        public IntPtr Scene_TriggerHitStop;
    }

    public struct Funcs
    {
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugLogFn(IntPtr message, Debug.LogLevel level);

        // =============================
        // Basic type
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetStringFn(ulong entityID, out IntPtr result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetStringFn(ulong entityID, IntPtr value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetIntFn(ulong entityID, out int result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetIntFn(ulong entityID, int value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetFloatFn(ulong entityID, out float result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetFloatFn(ulong entityID, float value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetBoolFn(ulong entityID, [MarshalAs(UnmanagedType.I1)] out bool result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetBoolFn(ulong entityID, [MarshalAs(UnmanagedType.I1)] bool value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetUInt32Fn(ulong entityID, out uint result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetUInt32Fn(ulong entityID, uint value);


        // ================================
        // Vectors & Quaternion
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetVector2Fn(ulong entityID, out NativeObject.Vector2 result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetVector2Fn(ulong entityID, ref NativeObject.Vector2 value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetVector3Fn(ulong entityID, out NativeObject.Vector3 value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetVector3Fn(ulong entityID, ref NativeObject.Vector3 value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetVector4Fn(ulong entityID, out NativeObject.Vector4 value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetVector4Fn(ulong entityID, ref NativeObject.Vector4 value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void GetQuaternionFn(ulong entityID, out NativeObject.Quaternion result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SetQuaternionFn(ulong entityID, ref NativeObject.Quaternion value);

        // Input system
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputIsKeyPressedFn(uint keyCode);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputIsModifierPressedFn(ushort modCode);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputIsMouseButtonPressedFn(byte button);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void InputGetMousePositionFn(out NativeObject.Vector2 result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void InputGetMouseDeltaFn(out NativeObject.Vector2 result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void InputSetMouseToCenterFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void InputSetCursorModeFn(int mode);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate int InputGetCursorModeFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputIsMouseOverUIFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputIsActionPressedFn(IntPtr actionName);

        // Asset Manager
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool AssetManagerQueryFn(ulong handle);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void AssetManagerLoadFn(ulong handle);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong AssetManagerLoadFromPathFn(IntPtr filename);

        // ScriptableObject field access (keyed by AssetHandle + field name)
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate float  ScriptableObjectGetFieldFloatFn(ulong handle, IntPtr fieldName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate int    ScriptableObjectGetFieldIntFn(ulong handle, IntPtr fieldName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool   ScriptableObjectGetFieldBoolFn(ulong handle, IntPtr fieldName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate IntPtr ScriptableObjectGetFieldStringFn(ulong handle, IntPtr fieldName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate IntPtr ScriptableObjectGetClassNameFn(ulong handle);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneLoadFn(ulong sceneAssetHandle);

        // Networking delegates
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetBoolQueryFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint NetUIntQueryFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetStartServerFn(ushort port, ushort tickRate, ushort snapshotRate);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetStartServerDefaultFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetActionFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetConnectFn(IntPtr address, ushort port, IntPtr playerName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong NetSpawnEntityFn(IntPtr templateOrPrefab, ref NativeObject.Vector3 position, ref NativeObject.Quaternion rotation, uint ownerClient);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetDespawnEntityFn(ulong netId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetSendInputFn(ref NativeObject.Vector2 move, ushort buttons, float yaw);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetSendChatFn(IntPtr text);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetKickClientFn(uint clientId, IntPtr reason);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetGetStatsFn(out int outRttMs, out float outPacketLoss, out float outInKBps, out float outOutKBps, out uint outClientCount);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetGetConnectedClientAtFn(uint index, out uint outClientId, out IntPtr outName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NetGetChatAtFn(uint index, out uint outSenderId, out IntPtr outSenderName, out IntPtr outText);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void NetSetSimulationSettingsFn(int lagMs, float lossPercent);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneLoadByPathFn(IntPtr scenePath);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneStopFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneSetBoolFn([MarshalAs(UnmanagedType.I1)] bool value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool SceneGetBoolFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneActionFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate float SceneGetFloatFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneSetFloatFn(float value);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugDrawLineFn(ref NativeObject.Vector3 p0, ref NativeObject.Vector3 p1, ref NativeObject.Vector4 color);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugDrawWireSphereFn(ref NativeObject.Vector3 center, float radius, ref NativeObject.Vector4 color, int segments);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugDrawWireBoxFn(ref NativeObject.Vector3 center, ref NativeObject.Vector3 halfExtents, ref NativeObject.Quaternion rotation, ref NativeObject.Vector4 color);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugDrawCapsuleFn(ref NativeObject.Vector3 center, float radius, float halfHeight, ref NativeObject.Vector4 color, int segments);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void DebugDrawTextWorldFn(ref NativeObject.Vector3 position, IntPtr text, ref NativeObject.Vector4 color, float fontSize);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong TimerScheduleAfterFn(float delaySeconds, ulong ownerEntityId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong TimerScheduleEveryFn(float intervalSeconds, uint maxRepeats, ulong ownerEntityId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong TimerScheduleNextFrameFn(ulong ownerEntityId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool TimerIdBoolFn(ulong taskId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void TimerCancelEntityFn(ulong ownerEntityId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint TimerDrainFiredFn(IntPtr outTaskIds, IntPtr outFinishedFlags, uint maxCount);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void AIEmitNoiseFn(ref NativeObject.Vector3 pos, float radius, ulong sourceUUID);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshBakeFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint NavMeshFindPathFn(ref NativeObject.Vector3 start, ref NativeObject.Vector3 goal, IntPtr outPoints, uint maxPoints);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshRandomPointFn(ref NativeObject.Vector3 center, float radius, out NativeObject.Vector3 outPoint);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshFindCoverFn(ref NativeObject.Vector3 agentPos, ref NativeObject.Vector3 threatPos, float searchRadius, out NativeObject.Vector3 outCoverPos);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshRaycast2DFn(ref NativeObject.Vector3 start, ref NativeObject.Vector3 end, out NativeObject.Vector3 outHitPos);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshSampleNearestFn(ref NativeObject.Vector3 worldPos, float maxRadius, out NativeObject.Vector3 outNearest);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint NavMeshAddObstacleAABBFn(ref NativeObject.Vector3 minBounds, ref NativeObject.Vector3 maxBounds);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint NavMeshAddObstacleCircleFn(ref NativeObject.Vector3 center, float radius);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool NavMeshRemoveObstacleFn(uint obstacleId);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputGamepadButtonFn(byte button);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate float InputGamepadAxisFn(byte axis);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate float ReturnFloatNoArgsFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool InputGamepadRumbleFn(float lowFreq, float highFreq, uint durationMs);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EIPushContextFn(ulong contextHandle, int priority);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EIPushContextByPathFn(IntPtr pathOrName, int priority);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EIPopContextFn(ulong contextHandle);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EIPopContextByNameFn(IntPtr contextName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.I1)]
        public delegate bool EINameBoolFn(IntPtr actionName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate float EINameFloatFn(IntPtr actionName);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EINameVec2Fn(IntPtr actionName, out NativeObject.Vector2 result);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate uint EIDrainEventsFn(IntPtr outNames, IntPtr outEventTypes, IntPtr outValues, IntPtr outElapsed, IntPtr outHoldProgress, uint maxCount);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void EIBeginRebindFn(IntPtr actionName, uint bindingIndex);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void CameraAddTraumaFn(float amount, float decay);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void CameraAddImpulseFn(ref NativeObject.Vector3 dir, float strength);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate ulong ReturnUInt64NoArgsFn();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void CameraSetActiveVCamFn(ulong entityID, int priority);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void SceneTriggerHitStopFn(float durationSec, float scale, uint groupMask, IntPtr entityIds, uint entityCount);
    }
}
