// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using System;
using System.Reflection.Metadata;
using System.Runtime.InteropServices;

namespace Ignite.Core;

public static class CoreInternalCalls
{
    private static bool s_Initialized;
    private static CoreNativeAPI.Funcs.DebugLogFn? s_DebugLog;
    
    private static CoreNativeAPI.Funcs.InputIsKeyPressedFn? s_InputIsKeyPressed;
    private static CoreNativeAPI.Funcs.InputIsModifierPressedFn? s_InputIsModifierPressed;
    private static CoreNativeAPI.Funcs.InputIsMouseButtonPressedFn? s_InputIsMouseButtonPressed;
    private static CoreNativeAPI.Funcs.InputGetMousePositionFn? s_InputGetMousePosition;
    private static CoreNativeAPI.Funcs.InputGetMouseDeltaFn? s_InputGetMouseDelta;
    private static CoreNativeAPI.Funcs.InputSetMouseToCenterFn? s_InputSetMouseToCenter;
    private static CoreNativeAPI.Funcs.InputSetCursorModeFn? s_InputSetCursorMode;
    private static CoreNativeAPI.Funcs.InputGetCursorModeFn? s_InputGetCursorMode;
    private static CoreNativeAPI.Funcs.InputIsMouseOverUIFn? s_InputIsMouseOverUI;
    private static CoreNativeAPI.Funcs.InputIsActionPressedFn? s_InputIsActionPressed;

    private static CoreNativeAPI.Funcs.AssetManagerQueryFn? s_AssetManagerIsAssetHandleValid;

    private static CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn? s_AssetManagerLoadAssetAsyncFromFile;
    private static CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn? s_AssetManagerLoadAssetImmediateFromFile;
    
    private static CoreNativeAPI.Funcs.AssetManagerQueryFn? s_AssetManagerIsAssetLoaded;
    private static CoreNativeAPI.Funcs.AssetManagerLoadFn? s_AssetManagerLoadAssetAsync;
    private static CoreNativeAPI.Funcs.AssetManagerLoadFn? s_AssetManagerLoadAssetImmediate;
    private static CoreNativeAPI.Funcs.SceneLoadFn? s_SceneLoad;

    private static CoreNativeAPI.Funcs.NetBoolQueryFn? s_NetIsConnected;
    private static CoreNativeAPI.Funcs.NetBoolQueryFn? s_NetIsServerRunning;
    private static CoreNativeAPI.Funcs.NetBoolQueryFn? s_NetIsConnecting;
    private static CoreNativeAPI.Funcs.NetUIntQueryFn? s_NetGetClientId;
    private static CoreNativeAPI.Funcs.NetStartServerFn? s_NetStartServer;
    private static CoreNativeAPI.Funcs.NetStartServerDefaultFn? s_NetStartServerDefault;
    private static CoreNativeAPI.Funcs.NetActionFn? s_NetStopServer;
    private static CoreNativeAPI.Funcs.NetConnectFn? s_NetConnect;
    private static CoreNativeAPI.Funcs.NetActionFn? s_NetDisconnect;
    private static CoreNativeAPI.Funcs.NetSpawnEntityFn? s_NetSpawnEntity;
    private static CoreNativeAPI.Funcs.NetDespawnEntityFn? s_NetDespawnEntity;
    private static CoreNativeAPI.Funcs.NetSendInputFn? s_NetSendInput;
    private static CoreNativeAPI.Funcs.NetSendChatFn? s_NetSendChat;
    private static CoreNativeAPI.Funcs.NetKickClientFn? s_NetKickClient;
    private static CoreNativeAPI.Funcs.NetGetStatsFn? s_NetGetStats;
    private static CoreNativeAPI.Funcs.NetUIntQueryFn? s_NetGetServerTick;
    private static CoreNativeAPI.Funcs.NetUIntQueryFn? s_NetGetClientServerTick;
    private static CoreNativeAPI.Funcs.NetUIntQueryFn? s_NetGetClientCount;
    private static CoreNativeAPI.Funcs.NetGetConnectedClientAtFn? s_NetGetConnectedClientAt;
    private static CoreNativeAPI.Funcs.NetUIntQueryFn? s_NetGetChatCount;
    private static CoreNativeAPI.Funcs.NetGetChatAtFn? s_NetGetChatAt;
    private static CoreNativeAPI.Funcs.NetSetSimulationSettingsFn? s_NetSetSimulationSettings;
    private static CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn? s_AssetManagerGetAssetHandleByPath;
    private static CoreNativeAPI.Funcs.SceneLoadByPathFn? s_SceneLoadByPath;
    private static CoreNativeAPI.Funcs.SceneStopFn? s_SceneStop;
    private static CoreNativeAPI.Funcs.SceneSetBoolFn? s_SceneSetGameplayPaused;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_SceneIsGameplayPaused;
    private static CoreNativeAPI.Funcs.SceneActionFn? s_SceneToggleGameplayPause;

    private static CoreNativeAPI.Funcs.SceneGetFloatFn? s_SceneGetTime;
    private static CoreNativeAPI.Funcs.SceneGetFloatFn? s_SceneGetTimeScale;
    private static CoreNativeAPI.Funcs.SceneSetFloatFn? s_SceneSetTimeScale;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_SceneIsPlaying;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_SceneIsSimulating;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_SceneIsPaused;

    private static CoreNativeAPI.Funcs.DebugDrawLineFn? s_DebugDrawLine;
    private static CoreNativeAPI.Funcs.DebugDrawWireSphereFn? s_DebugDrawWireSphere;
    private static CoreNativeAPI.Funcs.DebugDrawWireBoxFn? s_DebugDrawWireBox;
    private static CoreNativeAPI.Funcs.DebugDrawCapsuleFn? s_DebugDrawCapsule;
    private static CoreNativeAPI.Funcs.DebugDrawTextWorldFn? s_DebugDrawTextWorld;

    private static CoreNativeAPI.Funcs.TimerScheduleAfterFn? s_TimerScheduleAfter;
    private static CoreNativeAPI.Funcs.TimerScheduleEveryFn? s_TimerScheduleEvery;
    private static CoreNativeAPI.Funcs.TimerScheduleNextFrameFn? s_TimerScheduleNextFrame;
    private static CoreNativeAPI.Funcs.TimerIdBoolFn? s_TimerCancel;
    private static CoreNativeAPI.Funcs.TimerIdBoolFn? s_TimerPause;
    private static CoreNativeAPI.Funcs.TimerIdBoolFn? s_TimerResume;
    private static CoreNativeAPI.Funcs.TimerCancelEntityFn? s_TimerCancelAllForEntity;
    private static CoreNativeAPI.Funcs.TimerDrainFiredFn? s_TimerDrainFired;

    private static CoreNativeAPI.Funcs.AIEmitNoiseFn? s_AIEmitNoiseStimulus;
    private static CoreNativeAPI.Funcs.NavMeshBakeFn? s_NavMeshBake;
    private static CoreNativeAPI.Funcs.NavMeshFindPathFn? s_NavMeshFindPath;
    private static CoreNativeAPI.Funcs.NavMeshRandomPointFn? s_NavMeshFindRandomPointInRadius;
    private static CoreNativeAPI.Funcs.NavMeshFindCoverFn? s_NavMeshFindCoverPoint;
    private static CoreNativeAPI.Funcs.NavMeshRaycast2DFn? s_NavMeshRaycast2D;
    private static CoreNativeAPI.Funcs.NavMeshSampleNearestFn? s_NavMeshSampleNearestPoint;
    private static CoreNativeAPI.Funcs.NavMeshAddObstacleAABBFn? s_NavMeshAddObstacleAABB;
    private static CoreNativeAPI.Funcs.NavMeshAddObstacleCircleFn? s_NavMeshAddObstacleCircle;
    private static CoreNativeAPI.Funcs.NavMeshRemoveObstacleFn? s_NavMeshRemoveObstacle;

    // M1.2 Frame-Edge Input, Gamepad & Enhanced Input
    private static CoreNativeAPI.Funcs.InputIsKeyPressedFn? s_InputWasKeyPressedThisFrame;
    private static CoreNativeAPI.Funcs.InputIsKeyPressedFn? s_InputWasKeyReleasedThisFrame;
    private static CoreNativeAPI.Funcs.InputGamepadButtonFn? s_InputWasMouseButtonPressedThisFrame;
    private static CoreNativeAPI.Funcs.InputGamepadButtonFn? s_InputWasMouseButtonReleasedThisFrame;
    private static CoreNativeAPI.Funcs.ReturnFloatNoArgsFn? s_InputGetMouseWheelDelta;
    private static CoreNativeAPI.Funcs.InputGamepadButtonFn? s_InputIsGamepadButtonPressed;
    private static CoreNativeAPI.Funcs.InputGamepadAxisFn? s_InputGetGamepadAxis;
    private static CoreNativeAPI.Funcs.InputGetCursorModeFn? s_InputGetActiveDeviceType;
    private static CoreNativeAPI.Funcs.InputGamepadRumbleFn? s_InputSetGamepadRumble;

    private static CoreNativeAPI.Funcs.EIPushContextFn? s_EnhancedInputPushContext;
    private static CoreNativeAPI.Funcs.EIPushContextByPathFn? s_EnhancedInputPushContextByPath;
    private static CoreNativeAPI.Funcs.EIPopContextFn? s_EnhancedInputPopContext;
    private static CoreNativeAPI.Funcs.EIPopContextByNameFn? s_EnhancedInputPopContextByName;
    private static Action? s_EnhancedInputClearContexts;
    private static CoreNativeAPI.Funcs.EINameBoolFn? s_EnhancedInputGetBool;
    private static CoreNativeAPI.Funcs.EINameFloatFn? s_EnhancedInputGetAxis1D;
    private static CoreNativeAPI.Funcs.EINameVec2Fn? s_EnhancedInputGetAxis2D;
    private static CoreNativeAPI.Funcs.EINameFloatFn? s_EnhancedInputGetHoldProgress;
    private static CoreNativeAPI.Funcs.EIDrainEventsFn? s_EnhancedInputDrainEvents;
    private static CoreNativeAPI.Funcs.EIBeginRebindFn? s_EnhancedInputBeginRebind;
    private static Action? s_EnhancedInputCancelRebind;

    // M2 Camera Manager & Time / Hit-Stop
    private static CoreNativeAPI.Funcs.CameraAddTraumaFn? s_CameraAddTrauma;
    private static CoreNativeAPI.Funcs.CameraAddImpulseFn? s_CameraAddImpulse;
    private static CoreNativeAPI.Funcs.ReturnUInt64NoArgsFn? s_CameraGetActiveVCam;
    private static CoreNativeAPI.Funcs.CameraSetActiveVCamFn? s_CameraSetActiveVCam;
    private static CoreNativeAPI.Funcs.ReturnFloatNoArgsFn? s_SceneGetRawDeltaTime;
    private static CoreNativeAPI.Funcs.ReturnFloatNoArgsFn? s_SceneGetEffectiveDeltaTime;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_SceneIsHitStopActive;
    private static CoreNativeAPI.Funcs.SceneTriggerHitStopFn? s_SceneTriggerHitStop;

    // M3 RmlUI DataModel, Element Helpers, Spatial Nav & WorldToScreenEx
    private static CoreNativeAPI.Funcs.InputIsActionPressedFn? s_UICreateDataModel;
    private static CoreNativeAPI.Funcs.UICreateOrBindFn? s_UIRemoveDataModel;
    private static CoreNativeAPI.Funcs.UIModelKeyStrFn? s_UISetDataModelString;
    private static CoreNativeAPI.Funcs.UIModelKeyIntFn? s_UISetDataModelInt;
    private static CoreNativeAPI.Funcs.UIModelKeyDoubleFn? s_UISetDataModelFloat;
    private static CoreNativeAPI.Funcs.UIModelKeyBoolFn? s_UISetDataModelBool;
    private static CoreNativeAPI.Funcs.UIModelKeyStrListFn? s_UISetDataModelStringList;
    private static CoreNativeAPI.Funcs.UITwoStrFn? s_UIBindDataModelEvent;
    private static CoreNativeAPI.Funcs.UIDrainEventsFn? s_UIDrainDataModelEvents;
    private static CoreNativeAPI.Funcs.UITwoStrBoolRetFn? s_UISetElementText;
    private static CoreNativeAPI.Funcs.UIThreeStrBoolRetFn? s_UISetElementStyle;
    private static CoreNativeAPI.Funcs.UITwoStrBoolArgBoolRetFn? s_UISetElementClass;
    private static CoreNativeAPI.Funcs.UIThreeStrBoolRetFn? s_UISetElementAttribute;
    private static CoreNativeAPI.Funcs.SceneGetBoolFn? s_UIIsTextInputFocused;
    private static Action? s_UIToggleDebugger;
    private static CoreNativeAPI.Funcs.SceneSetBoolFn? s_UISetDebuggerVisible;
    private static CoreNativeAPI.Funcs.UIIntBoolRetFn? s_UIProcessGamepadNav;
    private static CoreNativeAPI.Funcs.CameraWorldToScreenExFn? s_CameraWorldToScreenEx;
    private static CoreNativeAPI.Funcs.AudioStrFloatFn? s_AudioMixerSetBusVolume;
    private static CoreNativeAPI.Funcs.AudioStrRetFloatFn? s_AudioMixerGetBusVolume;
    private static CoreNativeAPI.Funcs.AudioStrFloatFn? s_AudioMixerSetBusLowPass;
    private static CoreNativeAPI.Funcs.AudioStrFloatRetBoolFn? s_AudioMixerTransitionSnapshot;
    private static CoreNativeAPI.Funcs.AudioOutStrFn? s_AudioMixerGetActiveSnapshot;
    private static CoreNativeAPI.Funcs.DecalSpawnFn? s_DecalSpawn;
    private static CoreNativeAPI.Funcs.VfxPlayAtPosFn? s_VfxPlayAtPosition;
    private static CoreNativeAPI.Funcs.VfxStopHandleFn? s_VfxStopHandle;
    private static CoreNativeAPI.Funcs.SaveGameSaveSlotFn? s_SaveGameSaveSlot;
    private static CoreNativeAPI.Funcs.SaveGameLoadSlotFn? s_SaveGameLoadSlot;
    private static CoreNativeAPI.Funcs.StrRetBoolFn? s_SaveGameDeleteSlot;
    private static CoreNativeAPI.Funcs.StrRetBoolFn? s_SaveGameSlotExists;
    private static CoreNativeAPI.Funcs.AudioOutStrFn? s_SaveGameListSlotsJson;
    private static CoreNativeAPI.Funcs.StrOutStrFn? s_SaveGameGetSlotMetaJson;
    private static CoreNativeAPI.Funcs.TwoStrVoidFn? s_GameStoreSetString;
    private static CoreNativeAPI.Funcs.TwoStrOutStrFn? s_GameStoreGetString;
    private static CoreNativeAPI.Funcs.StrI64Fn? s_GameStoreSetInt;
    private static CoreNativeAPI.Funcs.StrI64RetI64Fn? s_GameStoreGetInt;
    private static CoreNativeAPI.Funcs.StrDoubleFn? s_GameStoreSetFloat;
    private static CoreNativeAPI.Funcs.StrDoubleRetDoubleFn? s_GameStoreGetFloat;
    private static CoreNativeAPI.Funcs.StrBoolFn? s_GameStoreSetBool;
    private static CoreNativeAPI.Funcs.StrBoolRetBoolFn? s_GameStoreGetBool;
    private static Action? s_GameStoreClear;
    private static CoreNativeAPI.Funcs.SceneLoadAsyncFn? s_SceneLoadAsync;
    private static CoreNativeAPI.Funcs.RetFloatFn? s_SceneGetTransitionProgress;
    private static CoreNativeAPI.Funcs.RetIntFn? s_SceneGetTransitionStage;

    public static void Initialize(ulong apiPtr)
    {
        if (apiPtr == 0)
            throw new ArgumentException("Invalid internal calls API pointer", nameof(apiPtr));

        CoreNativeAPI.API api = Marshal.PtrToStructure<CoreNativeAPI.API>((IntPtr)apiPtr);
        s_DebugLog = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugLogFn>(api.Debug_Log);
        s_InputIsKeyPressed = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsKeyPressedFn>(api.Input_IsKeyPressed);
        s_InputIsModifierPressed = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsModifierPressedFn>(api.Input_IsModifierPressed);
        s_InputIsMouseButtonPressed = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsMouseButtonPressedFn>(api.Input_IsMouseButtonPressed);
        s_InputGetMousePosition = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGetMousePositionFn>(api.Input_GetMousePosition);
        s_InputGetMouseDelta = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGetMouseDeltaFn>(api.Input_GetMouseDelta);
        s_InputSetMouseToCenter = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputSetMouseToCenterFn>(api.Input_SetMouseToCenter);
        s_InputSetCursorMode = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputSetCursorModeFn>(api.Input_SetCursorMode);
        s_InputGetCursorMode = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGetCursorModeFn>(api.Input_GetCursorMode);
        s_InputIsMouseOverUI = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsMouseOverUIFn>(api.Input_IsMouseOverUI);
        s_InputIsActionPressed = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsActionPressedFn>(api.Input_IsActionPressed);
        
        s_AssetManagerIsAssetHandleValid = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerQueryFn>(api.AssetManager_IsAssetHandleValid);

        s_AssetManagerLoadAssetAsyncFromFile = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn>(api.AssetManager_LoadAssetAsyncFromFile);
        s_AssetManagerLoadAssetImmediateFromFile = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn>(api.AssetManager_LoadAssetImmedateFromFile);

        s_AssetManagerIsAssetLoaded = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerQueryFn>(api.AssetManager_IsAssetLoaded);
        s_AssetManagerLoadAssetAsync = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerLoadFn>(api.AssetManager_LoadAssetAsync);
        s_AssetManagerLoadAssetImmediate = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerLoadFn>(api.AssetManager_LoadAssetImmediate);

        // Optional: ScriptableObject runtime field access
        TryBindScriptableObjectFunctions(api);

        try
        {
            if (api.Scene_TransitionTo != IntPtr.Zero)
                s_SceneLoad = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneLoadFn>(api.Scene_TransitionTo);

            if (api.Net_IsConnected != IntPtr.Zero)
                s_NetIsConnected = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetBoolQueryFn>(api.Net_IsConnected);
            if (api.Net_IsServerRunning != IntPtr.Zero)
                s_NetIsServerRunning = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetBoolQueryFn>(api.Net_IsServerRunning);
            if (api.Net_IsConnecting != IntPtr.Zero)
                s_NetIsConnecting = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetBoolQueryFn>(api.Net_IsConnecting);
            if (api.Net_GetClientId != IntPtr.Zero)
                s_NetGetClientId = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetUIntQueryFn>(api.Net_GetClientId);
            if (api.Net_StartServer != IntPtr.Zero)
                s_NetStartServer = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetStartServerFn>(api.Net_StartServer);
            if (api.Net_StartServerDefault != IntPtr.Zero)
                s_NetStartServerDefault = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetStartServerDefaultFn>(api.Net_StartServerDefault);
            if (api.Net_StopServer != IntPtr.Zero)
                s_NetStopServer = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetActionFn>(api.Net_StopServer);
            if (api.Net_Connect != IntPtr.Zero)
                s_NetConnect = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetConnectFn>(api.Net_Connect);
            if (api.Net_Disconnect != IntPtr.Zero)
                s_NetDisconnect = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetActionFn>(api.Net_Disconnect);
            if (api.Net_SpawnEntity != IntPtr.Zero)
                s_NetSpawnEntity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetSpawnEntityFn>(api.Net_SpawnEntity);
            if (api.Net_DespawnEntity != IntPtr.Zero)
                s_NetDespawnEntity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetDespawnEntityFn>(api.Net_DespawnEntity);
            if (api.Net_SendInput != IntPtr.Zero)
                s_NetSendInput = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetSendInputFn>(api.Net_SendInput);
            if (api.Net_SendChat != IntPtr.Zero)
                s_NetSendChat = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetSendChatFn>(api.Net_SendChat);
            if (api.Net_KickClient != IntPtr.Zero)
                s_NetKickClient = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetKickClientFn>(api.Net_KickClient);
            if (api.Net_GetStats != IntPtr.Zero)
                s_NetGetStats = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetGetStatsFn>(api.Net_GetStats);
            if (api.Net_GetServerTick != IntPtr.Zero)
                s_NetGetServerTick = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetUIntQueryFn>(api.Net_GetServerTick);
            if (api.Net_GetClientServerTick != IntPtr.Zero)
                s_NetGetClientServerTick = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetUIntQueryFn>(api.Net_GetClientServerTick);
            if (api.Net_GetClientCount != IntPtr.Zero)
                s_NetGetClientCount = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetUIntQueryFn>(api.Net_GetClientCount);
            if (api.Net_GetConnectedClientAt != IntPtr.Zero)
                s_NetGetConnectedClientAt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetGetConnectedClientAtFn>(api.Net_GetConnectedClientAt);
            if (api.Net_GetChatCount != IntPtr.Zero)
                s_NetGetChatCount = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetUIntQueryFn>(api.Net_GetChatCount);
            if (api.Net_GetChatAt != IntPtr.Zero)
                s_NetGetChatAt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetGetChatAtFn>(api.Net_GetChatAt);
            if (api.Net_SetSimulationSettings != IntPtr.Zero)
                s_NetSetSimulationSettings = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NetSetSimulationSettingsFn>(api.Net_SetSimulationSettings);
            if (api.AssetManager_GetAssetHandleByPath != IntPtr.Zero)
                s_AssetManagerGetAssetHandleByPath = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AssetManagerLoadFromPathFn>(api.AssetManager_GetAssetHandleByPath);
            if (api.Scene_LoadByPath != IntPtr.Zero)
                s_SceneLoadByPath = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneLoadByPathFn>(api.Scene_LoadByPath);
            if (api.Scene_Stop != IntPtr.Zero)
                s_SceneStop = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneStopFn>(api.Scene_Stop);
            if (api.Scene_SetGameplayPaused != IntPtr.Zero)
                s_SceneSetGameplayPaused = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneSetBoolFn>(api.Scene_SetGameplayPaused);
            if (api.Scene_IsGameplayPaused != IntPtr.Zero)
                s_SceneIsGameplayPaused = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.Scene_IsGameplayPaused);
            if (api.Scene_ToggleGameplayPause != IntPtr.Zero)
                s_SceneToggleGameplayPause = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneActionFn>(api.Scene_ToggleGameplayPause);

            if (api.Scene_GetTime != IntPtr.Zero) s_SceneGetTime = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetFloatFn>(api.Scene_GetTime);
            if (api.Scene_GetTimeScale != IntPtr.Zero) s_SceneGetTimeScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetFloatFn>(api.Scene_GetTimeScale);
            if (api.Scene_SetTimeScale != IntPtr.Zero) s_SceneSetTimeScale = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneSetFloatFn>(api.Scene_SetTimeScale);
            if (api.Scene_IsPlaying != IntPtr.Zero) s_SceneIsPlaying = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.Scene_IsPlaying);
            if (api.Scene_IsSimulating != IntPtr.Zero) s_SceneIsSimulating = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.Scene_IsSimulating);
            if (api.Scene_IsPaused != IntPtr.Zero) s_SceneIsPaused = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.Scene_IsPaused);

            if (api.Debug_DrawLine != IntPtr.Zero) s_DebugDrawLine = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugDrawLineFn>(api.Debug_DrawLine);
            if (api.Debug_DrawWireSphere != IntPtr.Zero) s_DebugDrawWireSphere = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugDrawWireSphereFn>(api.Debug_DrawWireSphere);
            if (api.Debug_DrawWireBox != IntPtr.Zero) s_DebugDrawWireBox = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugDrawWireBoxFn>(api.Debug_DrawWireBox);
            if (api.Debug_DrawCapsule != IntPtr.Zero) s_DebugDrawCapsule = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugDrawCapsuleFn>(api.Debug_DrawCapsule);
            if (api.Debug_DrawTextWorld != IntPtr.Zero) s_DebugDrawTextWorld = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DebugDrawTextWorldFn>(api.Debug_DrawTextWorld);

            if (api.Timer_ScheduleAfter != IntPtr.Zero) s_TimerScheduleAfter = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerScheduleAfterFn>(api.Timer_ScheduleAfter);
            if (api.Timer_ScheduleEvery != IntPtr.Zero) s_TimerScheduleEvery = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerScheduleEveryFn>(api.Timer_ScheduleEvery);
            if (api.Timer_ScheduleNextFrame != IntPtr.Zero) s_TimerScheduleNextFrame = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerScheduleNextFrameFn>(api.Timer_ScheduleNextFrame);
            if (api.Timer_Cancel != IntPtr.Zero) s_TimerCancel = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerIdBoolFn>(api.Timer_Cancel);
            if (api.Timer_Pause != IntPtr.Zero) s_TimerPause = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerIdBoolFn>(api.Timer_Pause);
            if (api.Timer_Resume != IntPtr.Zero) s_TimerResume = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerIdBoolFn>(api.Timer_Resume);
            if (api.Timer_CancelAllForEntity != IntPtr.Zero) s_TimerCancelAllForEntity = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerCancelEntityFn>(api.Timer_CancelAllForEntity);
            if (api.Timer_DrainFired != IntPtr.Zero) s_TimerDrainFired = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TimerDrainFiredFn>(api.Timer_DrainFired);

            if (api.AI_EmitNoiseStimulus != IntPtr.Zero) s_AIEmitNoiseStimulus = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AIEmitNoiseFn>(api.AI_EmitNoiseStimulus);
            if (api.NavMesh_Bake != IntPtr.Zero) s_NavMeshBake = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshBakeFn>(api.NavMesh_Bake);
            if (api.NavMesh_FindPath != IntPtr.Zero) s_NavMeshFindPath = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshFindPathFn>(api.NavMesh_FindPath);
            if (api.NavMesh_FindRandomPointInRadius != IntPtr.Zero) s_NavMeshFindRandomPointInRadius = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshRandomPointFn>(api.NavMesh_FindRandomPointInRadius);
            if (api.NavMesh_FindCoverPoint != IntPtr.Zero) s_NavMeshFindCoverPoint = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshFindCoverFn>(api.NavMesh_FindCoverPoint);
            if (api.NavMesh_Raycast2D != IntPtr.Zero) s_NavMeshRaycast2D = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshRaycast2DFn>(api.NavMesh_Raycast2D);
            if (api.NavMesh_SampleNearestPoint != IntPtr.Zero) s_NavMeshSampleNearestPoint = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshSampleNearestFn>(api.NavMesh_SampleNearestPoint);
            if (api.NavMesh_AddObstacleAABB != IntPtr.Zero) s_NavMeshAddObstacleAABB = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshAddObstacleAABBFn>(api.NavMesh_AddObstacleAABB);
            if (api.NavMesh_AddObstacleCircle != IntPtr.Zero) s_NavMeshAddObstacleCircle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshAddObstacleCircleFn>(api.NavMesh_AddObstacleCircle);
            if (api.NavMesh_RemoveObstacle != IntPtr.Zero) s_NavMeshRemoveObstacle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.NavMeshRemoveObstacleFn>(api.NavMesh_RemoveObstacle);

            if (api.Input_WasKeyPressedThisFrame != IntPtr.Zero) s_InputWasKeyPressedThisFrame = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsKeyPressedFn>(api.Input_WasKeyPressedThisFrame);
            if (api.Input_WasKeyReleasedThisFrame != IntPtr.Zero) s_InputWasKeyReleasedThisFrame = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsKeyPressedFn>(api.Input_WasKeyReleasedThisFrame);
            if (api.Input_WasMouseButtonPressedThisFrame != IntPtr.Zero) s_InputWasMouseButtonPressedThisFrame = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGamepadButtonFn>(api.Input_WasMouseButtonPressedThisFrame);
            if (api.Input_WasMouseButtonReleasedThisFrame != IntPtr.Zero) s_InputWasMouseButtonReleasedThisFrame = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGamepadButtonFn>(api.Input_WasMouseButtonReleasedThisFrame);
            if (api.Input_GetMouseWheelDelta != IntPtr.Zero) s_InputGetMouseWheelDelta = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ReturnFloatNoArgsFn>(api.Input_GetMouseWheelDelta);
            if (api.Input_IsGamepadButtonPressed != IntPtr.Zero) s_InputIsGamepadButtonPressed = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGamepadButtonFn>(api.Input_IsGamepadButtonPressed);
            if (api.Input_GetGamepadAxis != IntPtr.Zero) s_InputGetGamepadAxis = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGamepadAxisFn>(api.Input_GetGamepadAxis);
            if (api.Input_GetActiveDeviceType != IntPtr.Zero) s_InputGetActiveDeviceType = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGetCursorModeFn>(api.Input_GetActiveDeviceType);
            if (api.Input_SetGamepadRumble != IntPtr.Zero) s_InputSetGamepadRumble = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputGamepadRumbleFn>(api.Input_SetGamepadRumble);

            if (api.EnhancedInput_PushContext != IntPtr.Zero) s_EnhancedInputPushContext = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIPushContextFn>(api.EnhancedInput_PushContext);
            if (api.EnhancedInput_PushContextByPath != IntPtr.Zero) s_EnhancedInputPushContextByPath = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIPushContextByPathFn>(api.EnhancedInput_PushContextByPath);
            if (api.EnhancedInput_PopContext != IntPtr.Zero) s_EnhancedInputPopContext = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIPopContextFn>(api.EnhancedInput_PopContext);
            if (api.EnhancedInput_PopContextByName != IntPtr.Zero) s_EnhancedInputPopContextByName = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIPopContextByNameFn>(api.EnhancedInput_PopContextByName);
            if (api.EnhancedInput_ClearContexts != IntPtr.Zero) s_EnhancedInputClearContexts = Marshal.GetDelegateForFunctionPointer<Action>(api.EnhancedInput_ClearContexts);
            if (api.EnhancedInput_GetBool != IntPtr.Zero) s_EnhancedInputGetBool = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EINameBoolFn>(api.EnhancedInput_GetBool);
            if (api.EnhancedInput_GetAxis1D != IntPtr.Zero) s_EnhancedInputGetAxis1D = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EINameFloatFn>(api.EnhancedInput_GetAxis1D);
            if (api.EnhancedInput_GetAxis2D != IntPtr.Zero) s_EnhancedInputGetAxis2D = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EINameVec2Fn>(api.EnhancedInput_GetAxis2D);
            if (api.EnhancedInput_GetHoldProgress != IntPtr.Zero) s_EnhancedInputGetHoldProgress = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EINameFloatFn>(api.EnhancedInput_GetHoldProgress);
            if (api.EnhancedInput_DrainEvents != IntPtr.Zero) s_EnhancedInputDrainEvents = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIDrainEventsFn>(api.EnhancedInput_DrainEvents);
            if (api.EnhancedInput_BeginRebind != IntPtr.Zero) s_EnhancedInputBeginRebind = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.EIBeginRebindFn>(api.EnhancedInput_BeginRebind);
            if (api.EnhancedInput_CancelRebind != IntPtr.Zero) s_EnhancedInputCancelRebind = Marshal.GetDelegateForFunctionPointer<Action>(api.EnhancedInput_CancelRebind);

            if (api.Camera_AddTrauma != IntPtr.Zero) s_CameraAddTrauma = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.CameraAddTraumaFn>(api.Camera_AddTrauma);
            if (api.Camera_AddImpulse != IntPtr.Zero) s_CameraAddImpulse = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.CameraAddImpulseFn>(api.Camera_AddImpulse);
            if (api.Camera_GetActiveVirtualCamera != IntPtr.Zero) s_CameraGetActiveVCam = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ReturnUInt64NoArgsFn>(api.Camera_GetActiveVirtualCamera);
            if (api.Camera_SetActiveVirtualCamera != IntPtr.Zero) s_CameraSetActiveVCam = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.CameraSetActiveVCamFn>(api.Camera_SetActiveVirtualCamera);
            if (api.Scene_GetRawDeltaTime != IntPtr.Zero) s_SceneGetRawDeltaTime = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ReturnFloatNoArgsFn>(api.Scene_GetRawDeltaTime);
            if (api.Scene_GetEffectiveDeltaTime != IntPtr.Zero) s_SceneGetEffectiveDeltaTime = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ReturnFloatNoArgsFn>(api.Scene_GetEffectiveDeltaTime);
            if (api.Scene_IsHitStopActive != IntPtr.Zero) s_SceneIsHitStopActive = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.Scene_IsHitStopActive);
            if (api.Scene_TriggerHitStop != IntPtr.Zero) s_SceneTriggerHitStop = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneTriggerHitStopFn>(api.Scene_TriggerHitStop);

            if (api.UI_CreateDataModel != IntPtr.Zero) s_UICreateDataModel = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.InputIsActionPressedFn>(api.UI_CreateDataModel);
            if (api.UI_RemoveDataModel != IntPtr.Zero) s_UIRemoveDataModel = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UICreateOrBindFn>(api.UI_RemoveDataModel);
            if (api.UI_SetDataModelString != IntPtr.Zero) s_UISetDataModelString = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIModelKeyStrFn>(api.UI_SetDataModelString);
            if (api.UI_SetDataModelInt != IntPtr.Zero) s_UISetDataModelInt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIModelKeyIntFn>(api.UI_SetDataModelInt);
            if (api.UI_SetDataModelFloat != IntPtr.Zero) s_UISetDataModelFloat = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIModelKeyDoubleFn>(api.UI_SetDataModelFloat);
            if (api.UI_SetDataModelBool != IntPtr.Zero) s_UISetDataModelBool = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIModelKeyBoolFn>(api.UI_SetDataModelBool);
            if (api.UI_SetDataModelStringList != IntPtr.Zero) s_UISetDataModelStringList = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIModelKeyStrListFn>(api.UI_SetDataModelStringList);
            if (api.UI_BindDataModelEvent != IntPtr.Zero) s_UIBindDataModelEvent = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UITwoStrFn>(api.UI_BindDataModelEvent);
            if (api.UI_DrainDataModelEvents != IntPtr.Zero) s_UIDrainDataModelEvents = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIDrainEventsFn>(api.UI_DrainDataModelEvents);
            if (api.UI_SetElementText != IntPtr.Zero) s_UISetElementText = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UITwoStrBoolRetFn>(api.UI_SetElementText);
            if (api.UI_SetElementStyle != IntPtr.Zero) s_UISetElementStyle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIThreeStrBoolRetFn>(api.UI_SetElementStyle);
            if (api.UI_SetElementClass != IntPtr.Zero) s_UISetElementClass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UITwoStrBoolArgBoolRetFn>(api.UI_SetElementClass);
            if (api.UI_SetElementAttribute != IntPtr.Zero) s_UISetElementAttribute = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIThreeStrBoolRetFn>(api.UI_SetElementAttribute);
            if (api.UI_IsTextInputFocused != IntPtr.Zero) s_UIIsTextInputFocused = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneGetBoolFn>(api.UI_IsTextInputFocused);
            if (api.UI_ToggleDebugger != IntPtr.Zero) s_UIToggleDebugger = Marshal.GetDelegateForFunctionPointer<Action>(api.UI_ToggleDebugger);
            if (api.UI_SetDebuggerVisible != IntPtr.Zero) s_UISetDebuggerVisible = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneSetBoolFn>(api.UI_SetDebuggerVisible);
            if (api.UI_ProcessGamepadNav != IntPtr.Zero) s_UIProcessGamepadNav = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.UIIntBoolRetFn>(api.UI_ProcessGamepadNav);
            if (api.Camera_WorldToScreenEx != IntPtr.Zero) s_CameraWorldToScreenEx = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.CameraWorldToScreenExFn>(api.Camera_WorldToScreenEx);
            if (api.AudioMixer_SetBusVolume != IntPtr.Zero) s_AudioMixerSetBusVolume = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioStrFloatFn>(api.AudioMixer_SetBusVolume);
            if (api.AudioMixer_GetBusVolume != IntPtr.Zero) s_AudioMixerGetBusVolume = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioStrRetFloatFn>(api.AudioMixer_GetBusVolume);
            if (api.AudioMixer_SetBusLowPass != IntPtr.Zero) s_AudioMixerSetBusLowPass = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioStrFloatFn>(api.AudioMixer_SetBusLowPass);
            if (api.AudioMixer_TransitionToSnapshot != IntPtr.Zero) s_AudioMixerTransitionSnapshot = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioStrFloatRetBoolFn>(api.AudioMixer_TransitionToSnapshot);
            if (api.AudioMixer_GetActiveSnapshot != IntPtr.Zero) s_AudioMixerGetActiveSnapshot = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioOutStrFn>(api.AudioMixer_GetActiveSnapshot);
            if (api.Decal_Spawn != IntPtr.Zero) s_DecalSpawn = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.DecalSpawnFn>(api.Decal_Spawn);
            if (api.Vfx_PlayAtPosition != IntPtr.Zero) s_VfxPlayAtPosition = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.VfxPlayAtPosFn>(api.Vfx_PlayAtPosition);
            if (api.Vfx_StopHandle != IntPtr.Zero) s_VfxStopHandle = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.VfxStopHandleFn>(api.Vfx_StopHandle);
            if (api.SaveGame_SaveSlot != IntPtr.Zero) s_SaveGameSaveSlot = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SaveGameSaveSlotFn>(api.SaveGame_SaveSlot);
            if (api.SaveGame_LoadSlot != IntPtr.Zero) s_SaveGameLoadSlot = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SaveGameLoadSlotFn>(api.SaveGame_LoadSlot);
            if (api.SaveGame_DeleteSlot != IntPtr.Zero) s_SaveGameDeleteSlot = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrRetBoolFn>(api.SaveGame_DeleteSlot);
            if (api.SaveGame_SlotExists != IntPtr.Zero) s_SaveGameSlotExists = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrRetBoolFn>(api.SaveGame_SlotExists);
            if (api.SaveGame_ListSlotsJson != IntPtr.Zero) s_SaveGameListSlotsJson = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.AudioOutStrFn>(api.SaveGame_ListSlotsJson);
            if (api.SaveGame_GetSlotMetaJson != IntPtr.Zero) s_SaveGameGetSlotMetaJson = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrOutStrFn>(api.SaveGame_GetSlotMetaJson);
            if (api.GameStore_SetString != IntPtr.Zero) s_GameStoreSetString = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TwoStrVoidFn>(api.GameStore_SetString);
            if (api.GameStore_GetString != IntPtr.Zero) s_GameStoreGetString = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.TwoStrOutStrFn>(api.GameStore_GetString);
            if (api.GameStore_SetInt != IntPtr.Zero) s_GameStoreSetInt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrI64Fn>(api.GameStore_SetInt);
            if (api.GameStore_GetInt != IntPtr.Zero) s_GameStoreGetInt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrI64RetI64Fn>(api.GameStore_GetInt);
            if (api.GameStore_SetFloat != IntPtr.Zero) s_GameStoreSetFloat = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrDoubleFn>(api.GameStore_SetFloat);
            if (api.GameStore_GetFloat != IntPtr.Zero) s_GameStoreGetFloat = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrDoubleRetDoubleFn>(api.GameStore_GetFloat);
            if (api.GameStore_SetBool != IntPtr.Zero) s_GameStoreSetBool = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrBoolFn>(api.GameStore_SetBool);
            if (api.GameStore_GetBool != IntPtr.Zero) s_GameStoreGetBool = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.StrBoolRetBoolFn>(api.GameStore_GetBool);
            if (api.GameStore_Clear != IntPtr.Zero) s_GameStoreClear = Marshal.GetDelegateForFunctionPointer<Action>(api.GameStore_Clear);
            if (api.Scene_LoadAsync != IntPtr.Zero) s_SceneLoadAsync = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.SceneLoadAsyncFn>(api.Scene_LoadAsync);
            if (api.Scene_GetTransitionProgress != IntPtr.Zero) s_SceneGetTransitionProgress = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.RetFloatFn>(api.Scene_GetTransitionProgress);
            if (api.Scene_GetTransitionStage != IntPtr.Zero) s_SceneGetTransitionStage = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.RetIntFn>(api.Scene_GetTransitionStage);
        }
        catch { /* optional binding */ }

        s_Initialized = true;
    }

    private static void EnsureInitialized()
    {
        if (!s_Initialized)
            throw new InvalidOperationException("InternalCalls bridge is not initialized.");
    }

    internal static void Debug_Log(string message, Debug.LogLevel level)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(message);
        try { s_DebugLog!(ptr, level); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static bool Input_IsKeyPressed(uint keyCode)
    {
        EnsureInitialized();
        return s_InputIsKeyPressed!(keyCode);
    }

    internal static bool Input_IsModifierPressed(ushort modCode)
    {
        EnsureInitialized();
        return s_InputIsModifierPressed!(modCode);
    }

    internal static bool Input_IsMouseButtonPressed(byte button)
    {
        EnsureInitialized();
        return s_InputIsMouseButtonPressed!(button);
    }

    internal static void Input_GetMousePosition(out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_InputGetMousePosition!(out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Input_GetMouseDelta(out Mathf.Vector2 result)
    {
        EnsureInitialized();
        s_InputGetMouseDelta!(out NativeObject.Vector2 native);
        result = NativeObject.ToManaged(native);
    }

    internal static void Input_SetMouseToCenter()
    {
        EnsureInitialized();
        s_InputSetMouseToCenter!();
    }

    internal static void Input_SetCursorMode(int mode)
    {
        EnsureInitialized();
        s_InputSetCursorMode!(mode);
    }

    internal static int Input_GetCursorMode()
    {
        EnsureInitialized();
        return s_InputGetCursorMode!();
    }

    internal static bool Input_IsMouseOverUI()
    {
        EnsureInitialized();
        return s_InputIsMouseOverUI!();
    }

    internal static bool Input_IsActionPressed(string actionName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(actionName);
        try { return s_InputIsActionPressed!(ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    // Asset manager
    internal static bool AssetManager_IsAssetHandleValid(ulong handle)
    {
        EnsureInitialized();
        return s_AssetManagerIsAssetHandleValid!(handle);
    }

    internal static bool AssetManager_IsAssetLoaded(ulong handle)
    {
        EnsureInitialized();
        return s_AssetManagerIsAssetLoaded!(handle);
    }

    internal static AssetHandle AssetManager_LoadAssetAsyncFromFile(string filename)
    {
        EnsureInitialized();

        IntPtr ptr = NativeObject.StringToUtf8(filename);
        try
        {
            return new AssetHandle(s_AssetManagerLoadAssetAsyncFromFile!(ptr));

        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }

    }

    internal static AssetHandle AssetManager_LoadAssetImmedateFromFile(string filename)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(filename);
        try
        {
            return new AssetHandle(s_AssetManagerLoadAssetImmediateFromFile!(ptr));
        }
        finally
        {
            Marshal.FreeCoTaskMem(ptr);
        }
    }

    internal static void AssetManager_LoadAssetAsync(ulong handle)
    {
        EnsureInitialized();
        s_AssetManagerLoadAssetAsync!(handle);
    }

    internal static void AssetManager_LoadAssetImmediate(ulong handle)
    {
        EnsureInitialized();
        s_AssetManagerLoadAssetImmediate!(handle);
    }

    // ---- ScriptableObject field accessors ----
    private static CoreNativeAPI.Funcs.ScriptableObjectGetFieldFloatFn? s_SOGetFieldFloat;
    private static CoreNativeAPI.Funcs.ScriptableObjectGetFieldIntFn? s_SOGetFieldInt;
    private static CoreNativeAPI.Funcs.ScriptableObjectGetFieldBoolFn? s_SOGetFieldBool;
    private static CoreNativeAPI.Funcs.ScriptableObjectGetFieldStringFn? s_SOGetFieldString;
    private static CoreNativeAPI.Funcs.ScriptableObjectGetClassNameFn? s_SOGetClassName;

    internal static bool HasScriptableObjectBridge => s_SOGetFieldFloat != null;

    internal static float ScriptableObject_GetFieldFloat(ulong handle, string fieldName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(fieldName);
        try { return s_SOGetFieldFloat!(handle, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static int ScriptableObject_GetFieldInt(ulong handle, string fieldName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(fieldName);
        try { return s_SOGetFieldInt!(handle, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static bool ScriptableObject_GetFieldBool(ulong handle, string fieldName)
    {
        EnsureInitialized();
        IntPtr ptr = NativeObject.StringToUtf8(fieldName);
        try { return s_SOGetFieldBool!(handle, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static string ScriptableObject_GetFieldString(ulong handle, string fieldName)
    {
        EnsureInitialized();
        IntPtr namePtr = NativeObject.StringToUtf8(fieldName);
        try
        {
            IntPtr result = s_SOGetFieldString!(handle, namePtr);
            return NativeObject.Utf8ToString(result)!;
        }
        finally { Marshal.FreeCoTaskMem(namePtr); }
    }

    internal static string ScriptableObject_GetClassName(ulong handle)
    {
        EnsureInitialized();
        IntPtr result = s_SOGetClassName!(handle);
        return NativeObject.Utf8ToString(result)!;
    }

    /// <summary>
    /// Called during Initialize() to bind the ScriptableObject function pointers if present.
    /// Separate method so the struct size doesn't break older native hosts that don't provide SO funcs.
    /// </summary>
    internal static void TryBindScriptableObjectFunctions(CoreNativeAPI.API api)
    {
        try
        {
            if (api.ScriptableObject_GetFieldValueFloat != IntPtr.Zero)
                s_SOGetFieldFloat = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ScriptableObjectGetFieldFloatFn>(api.ScriptableObject_GetFieldValueFloat);
            if (api.ScriptableObject_GetFieldValueInt != IntPtr.Zero)
                s_SOGetFieldInt = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ScriptableObjectGetFieldIntFn>(api.ScriptableObject_GetFieldValueInt);
            if (api.ScriptableObject_GetFieldValueBool != IntPtr.Zero)
                s_SOGetFieldBool = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ScriptableObjectGetFieldBoolFn>(api.ScriptableObject_GetFieldValueBool);
            if (api.ScriptableObject_GetFieldValueString != IntPtr.Zero)
                s_SOGetFieldString = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ScriptableObjectGetFieldStringFn>(api.ScriptableObject_GetFieldValueString);
            if (api.ScriptableObject_GetClassName != IntPtr.Zero)
                s_SOGetClassName = Marshal.GetDelegateForFunctionPointer<CoreNativeAPI.Funcs.ScriptableObjectGetClassNameFn>(api.ScriptableObject_GetClassName);
        }
        catch { /* optional binding - older native hosts may not have SO support */ }
     }

    internal static void Scene_Load(ulong handle)
    {
        EnsureInitialized();
        if (s_SceneLoad == null)
            throw new InvalidOperationException("Scene transition native call is not bound.");
        s_SceneLoad(handle);
    }

    internal static bool Net_IsConnected()
    {
        EnsureInitialized();
        return s_NetIsConnected != null && s_NetIsConnected();
    }

    internal static bool Net_IsServerRunning()
    {
        EnsureInitialized();
        return s_NetIsServerRunning != null && s_NetIsServerRunning();
    }

    internal static bool Net_IsConnecting()
    {
        EnsureInitialized();
        return s_NetIsConnecting != null && s_NetIsConnecting();
    }

    internal static uint Net_GetClientId()
    {
        EnsureInitialized();
        return s_NetGetClientId != null ? s_NetGetClientId() : 0u;
    }

    internal static bool Net_StartServer()
    {
        EnsureInitialized();
        return s_NetStartServerDefault != null && s_NetStartServerDefault();
    }

    internal static bool Net_StartServer(ushort port, ushort tickRate, ushort snapshotRate)
    {
        EnsureInitialized();
        return s_NetStartServer != null && s_NetStartServer(port, tickRate, snapshotRate);
    }

    internal static void Net_StopServer()
    {
        EnsureInitialized();
        s_NetStopServer?.Invoke();
    }

    internal static bool Net_Connect(string address, ushort port, string playerName)
    {
        EnsureInitialized();
        if (s_NetConnect == null) return false;
        IntPtr addrPtr = NativeObject.StringToUtf8(address);
        IntPtr namePtr = NativeObject.StringToUtf8(playerName);
        try { return s_NetConnect(addrPtr, port, namePtr); }
        finally
        {
            Marshal.FreeCoTaskMem(addrPtr);
            Marshal.FreeCoTaskMem(namePtr);
        }
    }

    internal static void Net_Disconnect()
    {
        EnsureInitialized();
        s_NetDisconnect?.Invoke();
    }

    internal static ulong Net_SpawnEntity(string templateOrPrefab, Mathf.Vector3 position, Mathf.Quaternion rotation, uint ownerClient)
    {
        EnsureInitialized();
        if (s_NetSpawnEntity == null) return 0;
        NativeObject.Vector3 pos = NativeObject.ToNative(position);
        NativeObject.Quaternion rot = NativeObject.ToNative(rotation);
        IntPtr prefabPtr = NativeObject.StringToUtf8(templateOrPrefab);
        try { return s_NetSpawnEntity(prefabPtr, ref pos, ref rot, ownerClient); }
        finally { Marshal.FreeCoTaskMem(prefabPtr); }
    }

    internal static void Net_DespawnEntity(ulong netId)
    {
        EnsureInitialized();
        s_NetDespawnEntity?.Invoke(netId);
    }

    internal static void Net_SendInput(Mathf.Vector2 move, ushort buttons, float yaw)
    {
        EnsureInitialized();
        if (s_NetSendInput == null) return;
        NativeObject.Vector2 m = NativeObject.ToNative(move);
        s_NetSendInput(ref m, buttons, yaw);
    }

    internal static void Net_SendChat(string text)
    {
        EnsureInitialized();
        if (s_NetSendChat == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(text);
        try { s_NetSendChat(ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void Net_KickClient(uint clientId, string reason)
    {
        EnsureInitialized();
        if (s_NetKickClient == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(reason);
        try { s_NetKickClient(clientId, ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static NetStats Net_GetStats()
    {
        EnsureInitialized();
        if (s_NetGetStats == null) return default;
        s_NetGetStats(out int rtt, out float loss, out float inKBps, out float outKBps, out uint count);
        return new NetStats
        {
            RttMs = rtt,
            PacketLossPercent = loss,
            InKBytesPerSec = inKBps,
            OutKBytesPerSec = outKBps,
            ClientCount = count
        };
    }

    internal static uint Net_GetServerTick()
    {
        EnsureInitialized();
        return s_NetGetServerTick != null ? s_NetGetServerTick() : 0u;
    }

    internal static uint Net_GetClientServerTick()
    {
        EnsureInitialized();
        return s_NetGetClientServerTick != null ? s_NetGetClientServerTick() : 0u;
    }

    internal static uint Net_GetClientCount()
    {
        EnsureInitialized();
        return s_NetGetClientCount != null ? s_NetGetClientCount() : 0u;
    }

    internal static NetConnectedClient[] Net_GetConnectedClients()
    {
        EnsureInitialized();
        if (s_NetGetClientCount == null || s_NetGetConnectedClientAt == null)
            return Array.Empty<NetConnectedClient>();

        uint count = s_NetGetClientCount();
        if (count == 0)
            return Array.Empty<NetConnectedClient>();

        var result = new NetConnectedClient[count];
        for (uint i = 0; i < count; ++i)
        {
            if (s_NetGetConnectedClientAt(i, out uint clientId, out IntPtr namePtr))
            {
                result[i] = new NetConnectedClient
                {
                    ClientId = clientId,
                    Name = NativeObject.Utf8ToString(namePtr) ?? string.Empty
                };
            }
        }
        return result;
    }

    internal static NetChatMessage[] Net_GetChatHistory()
    {
        EnsureInitialized();
        if (s_NetGetChatCount == null || s_NetGetChatAt == null)
            return Array.Empty<NetChatMessage>();

        uint count = s_NetGetChatCount();
        if (count == 0)
            return Array.Empty<NetChatMessage>();

        var result = new NetChatMessage[count];
        for (uint i = 0; i < count; ++i)
        {
            if (s_NetGetChatAt(i, out uint senderId, out IntPtr senderNamePtr, out IntPtr textPtr))
            {
                result[i] = new NetChatMessage
                {
                    SenderId = senderId,
                    SenderName = NativeObject.Utf8ToString(senderNamePtr) ?? string.Empty,
                    Text = NativeObject.Utf8ToString(textPtr) ?? string.Empty
                };
            }
        }
        return result;
    }

    internal static void Net_SetSimulationSettings(int lagMs, float lossPercent)
    {
        EnsureInitialized();
        s_NetSetSimulationSettings?.Invoke(lagMs, lossPercent);
    }

    internal static AssetHandle AssetManager_GetAssetHandleByPath(string filepath)
    {
        EnsureInitialized();
        if (s_AssetManagerGetAssetHandleByPath == null) return new AssetHandle(0);
        IntPtr ptr = NativeObject.StringToUtf8(filepath);
        try { return new AssetHandle(s_AssetManagerGetAssetHandleByPath(ptr)); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void Scene_LoadByPath(string scenePath)
    {
        EnsureInitialized();
        if (s_SceneLoadByPath == null) return;
        IntPtr ptr = NativeObject.StringToUtf8(scenePath);
        try { s_SceneLoadByPath(ptr); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static void Scene_Stop()
    {
        EnsureInitialized();
        s_SceneStop?.Invoke();
    }

    internal static void Scene_SetGameplayPaused(bool paused)
    {
        EnsureInitialized();
        s_SceneSetGameplayPaused?.Invoke(paused);
    }

    internal static bool Scene_IsGameplayPaused()
    {
        EnsureInitialized();
        return s_SceneIsGameplayPaused != null && s_SceneIsGameplayPaused();
    }

    internal static void Scene_ToggleGameplayPause()
    {
        EnsureInitialized();
        s_SceneToggleGameplayPause?.Invoke();
    }

    internal static float Scene_GetTime() { EnsureInitialized(); return s_SceneGetTime?.Invoke() ?? 0f; }
    internal static float Scene_GetTimeScale() { EnsureInitialized(); return s_SceneGetTimeScale?.Invoke() ?? 1f; }
    internal static void Scene_SetTimeScale(float scale) { EnsureInitialized(); s_SceneSetTimeScale?.Invoke(scale); }
    internal static bool Scene_IsPlaying() { EnsureInitialized(); return s_SceneIsPlaying != null && s_SceneIsPlaying(); }
    internal static bool Scene_IsSimulating() { EnsureInitialized(); return s_SceneIsSimulating != null && s_SceneIsSimulating(); }
    internal static bool Scene_IsPaused() { EnsureInitialized(); return s_SceneIsPaused != null && s_SceneIsPaused(); }

    internal static void Debug_DrawLine(Mathf.Vector3 p0, Mathf.Vector3 p1, Mathf.Vector4 color)
    {
        EnsureInitialized();
        if (s_DebugDrawLine == null) return;
        var a = NativeObject.ToNative(p0); var b = NativeObject.ToNative(p1); var c = NativeObject.ToNative(color);
        s_DebugDrawLine(ref a, ref b, ref c);
    }

    internal static void Debug_DrawWireSphere(Mathf.Vector3 center, float radius, Mathf.Vector4 color, int segments)
    {
        EnsureInitialized();
        if (s_DebugDrawWireSphere == null) return;
        var ctr = NativeObject.ToNative(center); var c = NativeObject.ToNative(color);
        s_DebugDrawWireSphere(ref ctr, radius, ref c, segments);
    }

    internal static void Debug_DrawWireBox(Mathf.Vector3 center, Mathf.Vector3 halfExtents, Mathf.Quaternion rotation, Mathf.Vector4 color)
    {
        EnsureInitialized();
        if (s_DebugDrawWireBox == null) return;
        var ctr = NativeObject.ToNative(center); var he = NativeObject.ToNative(halfExtents);
        var q = NativeObject.ToNative(rotation); var c = NativeObject.ToNative(color);
        s_DebugDrawWireBox(ref ctr, ref he, ref q, ref c);
    }

    internal static void Debug_DrawCapsule(Mathf.Vector3 center, float radius, float halfHeight, Mathf.Vector4 color, int segments)
    {
        EnsureInitialized();
        if (s_DebugDrawCapsule == null) return;
        var ctr = NativeObject.ToNative(center); var c = NativeObject.ToNative(color);
        s_DebugDrawCapsule(ref ctr, radius, halfHeight, ref c, segments);
    }

    internal static void Debug_DrawTextWorld(Mathf.Vector3 position, string text, Mathf.Vector4 color, float fontSize)
    {
        EnsureInitialized();
        if (s_DebugDrawTextWorld == null) return;
        var pos = NativeObject.ToNative(position); var c = NativeObject.ToNative(color);
        IntPtr ptr = NativeObject.StringToUtf8(text);
        try { s_DebugDrawTextWorld(ref pos, ptr, ref c, fontSize); }
        finally { Marshal.FreeCoTaskMem(ptr); }
    }

    internal static ulong Timer_ScheduleAfter(float delay, ulong ownerEntityId) { EnsureInitialized(); return s_TimerScheduleAfter?.Invoke(delay, ownerEntityId) ?? 0; }
    internal static ulong Timer_ScheduleEvery(float interval, uint maxRepeats, ulong ownerEntityId) { EnsureInitialized(); return s_TimerScheduleEvery?.Invoke(interval, maxRepeats, ownerEntityId) ?? 0; }
    internal static ulong Timer_ScheduleNextFrame(ulong ownerEntityId) { EnsureInitialized(); return s_TimerScheduleNextFrame?.Invoke(ownerEntityId) ?? 0; }
    internal static bool Timer_Cancel(ulong id) { EnsureInitialized(); return s_TimerCancel != null && s_TimerCancel(id); }
    internal static bool Timer_Pause(ulong id) { EnsureInitialized(); return s_TimerPause != null && s_TimerPause(id); }
    internal static bool Timer_Resume(ulong id) { EnsureInitialized(); return s_TimerResume != null && s_TimerResume(id); }
    internal static void Timer_CancelAllForEntity(ulong ownerEntityId) { EnsureInitialized(); s_TimerCancelAllForEntity?.Invoke(ownerEntityId); }

    internal static unsafe uint Timer_DrainFired(ulong[] outIds, byte[] outFinishedFlags)
    {
        EnsureInitialized();
        if (s_TimerDrainFired == null || outIds.Length == 0) return 0;
        uint cap = (uint)Math.Min(outIds.Length, outFinishedFlags.Length);
        fixed (ulong* pIds = outIds)
        fixed (byte* pFlags = outFinishedFlags)
        {
            return s_TimerDrainFired((IntPtr)pIds, (IntPtr)pFlags, cap);
        }
    }

    internal static void AI_EmitNoiseStimulus(Mathf.Vector3 pos, float radius, ulong sourceUUID)
    {
        EnsureInitialized();
        if (s_AIEmitNoiseStimulus == null) return;
        var p = NativeObject.ToNative(pos);
        s_AIEmitNoiseStimulus(ref p, radius, sourceUUID);
    }

    internal static bool NavMesh_Bake() { EnsureInitialized(); return s_NavMeshBake != null && s_NavMeshBake(); }

    internal static unsafe Mathf.Vector3[] NavMesh_FindPath(Mathf.Vector3 start, Mathf.Vector3 goal, int maxPoints = 128)
    {
        EnsureInitialized();
        if (s_NavMeshFindPath == null || maxPoints <= 0) return Array.Empty<Mathf.Vector3>();
        var buf = new NativeObject.Vector3[maxPoints];
        var s = NativeObject.ToNative(start); var g = NativeObject.ToNative(goal);
        uint count;
        fixed (NativeObject.Vector3* p = buf)
            count = s_NavMeshFindPath(ref s, ref g, (IntPtr)p, (uint)maxPoints);
        var res = new Mathf.Vector3[count];
        for (int i = 0; i < count; i++) res[i] = NativeObject.ToManaged(buf[i]);
        return res;
    }

    internal static bool NavMesh_FindRandomPointInRadius(Mathf.Vector3 center, float radius, out Mathf.Vector3 point)
    {
        EnsureInitialized();
        point = Mathf.Vector3.Zero;
        if (s_NavMeshFindRandomPointInRadius == null) return false;
        var c = NativeObject.ToNative(center);
        bool ok = s_NavMeshFindRandomPointInRadius(ref c, radius, out var outP);
        if (ok) point = NativeObject.ToManaged(outP);
        return ok;
    }

    internal static bool NavMesh_FindCoverPoint(Mathf.Vector3 agentPos, Mathf.Vector3 threatPos, float searchRadius, out Mathf.Vector3 coverPos)
    {
        EnsureInitialized();
        coverPos = Mathf.Vector3.Zero;
        if (s_NavMeshFindCoverPoint == null) return false;
        var a = NativeObject.ToNative(agentPos); var t = NativeObject.ToNative(threatPos);
        bool ok = s_NavMeshFindCoverPoint(ref a, ref t, searchRadius, out var outP);
        if (ok) coverPos = NativeObject.ToManaged(outP);
        return ok;
    }

    internal static bool NavMesh_Raycast2D(Mathf.Vector3 start, Mathf.Vector3 end, out Mathf.Vector3 hitPos)
    {
        EnsureInitialized();
        hitPos = Mathf.Vector3.Zero;
        if (s_NavMeshRaycast2D == null) return false;
        var s = NativeObject.ToNative(start); var e = NativeObject.ToNative(end);
        bool ok = s_NavMeshRaycast2D(ref s, ref e, out var outP);
        if (ok) hitPos = NativeObject.ToManaged(outP);
        return ok;
    }

    internal static bool NavMesh_SampleNearestPoint(Mathf.Vector3 worldPos, float maxRadius, out Mathf.Vector3 nearest)
    {
        EnsureInitialized();
        nearest = Mathf.Vector3.Zero;
        if (s_NavMeshSampleNearestPoint == null) return false;
        var w = NativeObject.ToNative(worldPos);
        bool ok = s_NavMeshSampleNearestPoint(ref w, maxRadius, out var outP);
        if (ok) nearest = NativeObject.ToManaged(outP);
        return ok;
    }

    internal static uint NavMesh_AddObstacleAABB(Mathf.Vector3 minBounds, Mathf.Vector3 maxBounds)
    {
        EnsureInitialized();
        if (s_NavMeshAddObstacleAABB == null) return 0;
        var mn = NativeObject.ToNative(minBounds); var mx = NativeObject.ToNative(maxBounds);
        return s_NavMeshAddObstacleAABB(ref mn, ref mx);
    }

    internal static uint NavMesh_AddObstacleCircle(Mathf.Vector3 center, float radius)
    {
        EnsureInitialized();
        if (s_NavMeshAddObstacleCircle == null) return 0;
        var c = NativeObject.ToNative(center);
        return s_NavMeshAddObstacleCircle(ref c, radius);
    }

    internal static bool NavMesh_RemoveObstacle(uint obstacleId) { EnsureInitialized(); return s_NavMeshRemoveObstacle != null && s_NavMeshRemoveObstacle(obstacleId); }

    // M1.2 Frame-Edge Input, Gamepad & Enhanced Input
    internal static bool Input_WasKeyPressedThisFrame(uint keyCode) { EnsureInitialized(); return s_InputWasKeyPressedThisFrame != null && s_InputWasKeyPressedThisFrame(keyCode); }
    internal static bool Input_WasKeyReleasedThisFrame(uint keyCode) { EnsureInitialized(); return s_InputWasKeyReleasedThisFrame != null && s_InputWasKeyReleasedThisFrame(keyCode); }
    internal static bool Input_WasMouseButtonPressedThisFrame(byte button) { EnsureInitialized(); return s_InputWasMouseButtonPressedThisFrame != null && s_InputWasMouseButtonPressedThisFrame(button); }
    internal static bool Input_WasMouseButtonReleasedThisFrame(byte button) { EnsureInitialized(); return s_InputWasMouseButtonReleasedThisFrame != null && s_InputWasMouseButtonReleasedThisFrame(button); }
    internal static float Input_GetMouseWheelDelta() { EnsureInitialized(); return s_InputGetMouseWheelDelta != null ? s_InputGetMouseWheelDelta() : 0f; }
    internal static bool Input_IsGamepadButtonPressed(byte button) { EnsureInitialized(); return s_InputIsGamepadButtonPressed != null && s_InputIsGamepadButtonPressed(button); }
    internal static float Input_GetGamepadAxis(byte axis) { EnsureInitialized(); return s_InputGetGamepadAxis != null ? s_InputGetGamepadAxis(axis) : 0f; }
    internal static int Input_GetActiveDeviceType() { EnsureInitialized(); return s_InputGetActiveDeviceType != null ? s_InputGetActiveDeviceType() : 0; }
    internal static bool Input_SetGamepadRumble(float lowFreq, float highFreq, uint durationMs) { EnsureInitialized(); return s_InputSetGamepadRumble != null && s_InputSetGamepadRumble(lowFreq, highFreq, durationMs); }

    internal static void EnhancedInput_PushContext(ulong contextHandle, int priority) { EnsureInitialized(); s_EnhancedInputPushContext?.Invoke(contextHandle, priority); }
    internal static void EnhancedInput_PushContextByPath(string path, int priority)
    {
        EnsureInitialized();
        if (s_EnhancedInputPushContextByPath == null || string.IsNullOrEmpty(path)) return;
        IntPtr p = NativeObject.StringToUtf8(path);
        try { s_EnhancedInputPushContextByPath(p, priority); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void EnhancedInput_PopContext(ulong contextHandle) { EnsureInitialized(); s_EnhancedInputPopContext?.Invoke(contextHandle); }
    internal static void EnhancedInput_PopContextByName(string name)
    {
        EnsureInitialized();
        if (s_EnhancedInputPopContextByName == null || string.IsNullOrEmpty(name)) return;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { s_EnhancedInputPopContextByName(p); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void EnhancedInput_ClearContexts() { EnsureInitialized(); s_EnhancedInputClearContexts?.Invoke(); }
    internal static bool EnhancedInput_GetBool(string name)
    {
        EnsureInitialized();
        if (s_EnhancedInputGetBool == null || string.IsNullOrEmpty(name)) return false;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { return s_EnhancedInputGetBool(p); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static float EnhancedInput_GetAxis1D(string name)
    {
        EnsureInitialized();
        if (s_EnhancedInputGetAxis1D == null || string.IsNullOrEmpty(name)) return 0f;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { return s_EnhancedInputGetAxis1D(p); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static Mathf.Vector2 EnhancedInput_GetAxis2D(string name)
    {
        EnsureInitialized();
        if (s_EnhancedInputGetAxis2D == null || string.IsNullOrEmpty(name)) return Mathf.Vector2.Zero;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { s_EnhancedInputGetAxis2D(p, out var v); return NativeObject.ToManaged(v); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static float EnhancedInput_GetHoldProgress(string name)
    {
        EnsureInitialized();
        if (s_EnhancedInputGetHoldProgress == null || string.IsNullOrEmpty(name)) return 0f;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { return s_EnhancedInputGetHoldProgress(p); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void EnhancedInput_BeginRebind(string name, uint bindingIndex)
    {
        EnsureInitialized();
        if (s_EnhancedInputBeginRebind == null || string.IsNullOrEmpty(name)) return;
        IntPtr p = NativeObject.StringToUtf8(name);
        try { s_EnhancedInputBeginRebind(p, bindingIndex); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void EnhancedInput_CancelRebind() { EnsureInitialized(); s_EnhancedInputCancelRebind?.Invoke(); }

    internal readonly struct EIDrainedEvent
    {
        public readonly string Name;
        public readonly InputTriggerEvent EventType;
        public readonly Mathf.Vector2 Value;
        public readonly float ElapsedSec;
        public readonly float HoldProgress;
        public EIDrainedEvent(string name, InputTriggerEvent ev, Mathf.Vector2 value, float elapsedSec, float holdProgress)
        {
            Name = name; EventType = ev; Value = value; ElapsedSec = elapsedSec; HoldProgress = holdProgress;
        }
    }

    internal static unsafe EIDrainedEvent[] EnhancedInput_DrainEvents(int maxCount)
    {
        EnsureInitialized();
        if (s_EnhancedInputDrainEvents == null || maxCount <= 0) return Array.Empty<EIDrainedEvent>();
        var namePtrs = new IntPtr[maxCount];
        var evTypes = new byte[maxCount];
        var vals = new NativeObject.Vector2[maxCount];
        var elapsed = new float[maxCount];
        var holds = new float[maxCount];
        uint count;
        fixed (IntPtr* pNames = namePtrs)
        fixed (byte* pTypes = evTypes)
        fixed (NativeObject.Vector2* pVals = vals)
        fixed (float* pEl = elapsed)
        fixed (float* pH = holds)
            count = s_EnhancedInputDrainEvents((IntPtr)pNames, (IntPtr)pTypes, (IntPtr)pVals, (IntPtr)pEl, (IntPtr)pH, (uint)maxCount);
        if (count == 0) return Array.Empty<EIDrainedEvent>();
        var result = new EIDrainedEvent[count];
        for (int i = 0; i < count; i++)
            result[i] = new EIDrainedEvent(NativeObject.Utf8ToString(namePtrs[i]) ?? string.Empty, (InputTriggerEvent)evTypes[i], NativeObject.ToManaged(vals[i]), elapsed[i], holds[i]);
        return result;
    }

    // M2 Camera Manager & Time / Hit-Stop
    internal static void Camera_AddTrauma(float amount, float decay = 1.6f) { EnsureInitialized(); s_CameraAddTrauma?.Invoke(amount, decay); }
    internal static void Camera_AddImpulse(Mathf.Vector3 dir, float strength) { EnsureInitialized(); if (s_CameraAddImpulse == null) return; var v = NativeObject.ToNative(dir); s_CameraAddImpulse(ref v, strength); }
    internal static ulong Camera_GetActiveVirtualCamera() { EnsureInitialized(); return s_CameraGetActiveVCam != null ? s_CameraGetActiveVCam() : 0UL; }
    internal static void Camera_SetActiveVirtualCamera(ulong entityID, int priority = 10) { EnsureInitialized(); s_CameraSetActiveVCam?.Invoke(entityID, priority); }
    internal static float Scene_GetRawDeltaTime() { EnsureInitialized(); return s_SceneGetRawDeltaTime != null ? s_SceneGetRawDeltaTime() : 0f; }
    internal static float Scene_GetEffectiveDeltaTime() { EnsureInitialized(); return s_SceneGetEffectiveDeltaTime != null ? s_SceneGetEffectiveDeltaTime() : 0f; }
    internal static bool Scene_IsHitStopActive() { EnsureInitialized(); return s_SceneIsHitStopActive != null && s_SceneIsHitStopActive(); }
    internal static unsafe void Scene_TriggerHitStop(float durationSec, float scale = 0f, uint groupMask = 0x7u, ulong[]? entityIds = null)
    {
        EnsureInitialized();
        if (s_SceneTriggerHitStop == null) return;
        if (entityIds == null || entityIds.Length == 0)
        {
            s_SceneTriggerHitStop(durationSec, scale, groupMask, IntPtr.Zero, 0);
            return;
        }
        fixed (ulong* p = entityIds)
            s_SceneTriggerHitStop(durationSec, scale, groupMask, (IntPtr)p, (uint)entityIds.Length);
    }

    // M3 RmlUI DataModel, Element Helpers, Spatial Nav & WorldToScreenEx
    internal static bool UI_CreateDataModel(string model) { EnsureInitialized(); if (s_UICreateDataModel == null || string.IsNullOrEmpty(model)) return false; IntPtr m = NativeObject.StringToUtf8(model); try { return s_UICreateDataModel(m); } finally { Marshal.FreeCoTaskMem(m); } }
    internal static void UI_RemoveDataModel(string model) { EnsureInitialized(); if (s_UIRemoveDataModel == null || string.IsNullOrEmpty(model)) return; IntPtr m = NativeObject.StringToUtf8(model); try { s_UIRemoveDataModel(m); } finally { Marshal.FreeCoTaskMem(m); } }
    internal static void UI_SetDataModelString(string model, string key, string value) { EnsureInitialized(); if (s_UISetDataModelString == null) return; IntPtr m = NativeObject.StringToUtf8(model), k = NativeObject.StringToUtf8(key), v = NativeObject.StringToUtf8(value); try { s_UISetDataModelString(m, k, v); } finally { Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(k); Marshal.FreeCoTaskMem(v); } }
    internal static void UI_SetDataModelInt(string model, string key, long value) { EnsureInitialized(); if (s_UISetDataModelInt == null) return; IntPtr m = NativeObject.StringToUtf8(model), k = NativeObject.StringToUtf8(key); try { s_UISetDataModelInt(m, k, value); } finally { Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(k); } }
    internal static void UI_SetDataModelFloat(string model, string key, double value) { EnsureInitialized(); if (s_UISetDataModelFloat == null) return; IntPtr m = NativeObject.StringToUtf8(model), k = NativeObject.StringToUtf8(key); try { s_UISetDataModelFloat(m, k, value); } finally { Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(k); } }
    internal static void UI_SetDataModelBool(string model, string key, bool value) { EnsureInitialized(); if (s_UISetDataModelBool == null) return; IntPtr m = NativeObject.StringToUtf8(model), k = NativeObject.StringToUtf8(key); try { s_UISetDataModelBool(m, k, value); } finally { Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(k); } }
    internal static unsafe void UI_SetDataModelStringList(string model, string key, string[] items)
    {
        EnsureInitialized();
        if (s_UISetDataModelStringList == null) return;
        IntPtr m = NativeObject.StringToUtf8(model), k = NativeObject.StringToUtf8(key);
        IntPtr[] ptrs = new IntPtr[items.Length];
        try
        {
            for (int i = 0; i < items.Length; i++) ptrs[i] = NativeObject.StringToUtf8(items[i]);
            if (ptrs.Length == 0) { s_UISetDataModelStringList(m, k, IntPtr.Zero, 0); return; }
            fixed (IntPtr* p = ptrs) s_UISetDataModelStringList(m, k, (IntPtr)p, (uint)ptrs.Length);
        }
        finally
        {
            for (int i = 0; i < ptrs.Length; i++) if (ptrs[i] != IntPtr.Zero) Marshal.FreeCoTaskMem(ptrs[i]);
            Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(k);
        }
    }
    internal static void UI_BindDataModelEvent(string model, string ev) { EnsureInitialized(); if (s_UIBindDataModelEvent == null) return; IntPtr m = NativeObject.StringToUtf8(model), e = NativeObject.StringToUtf8(ev); try { s_UIBindDataModelEvent(m, e); } finally { Marshal.FreeCoTaskMem(m); Marshal.FreeCoTaskMem(e); } }
    internal readonly struct UIDrainedEvent
    {
        public readonly string Model;
        public readonly string Event;
        public readonly string[] Args;
        public UIDrainedEvent(string model, string ev, string[] args) { Model = model; Event = ev; Args = args; }
    }
    internal static unsafe UIDrainedEvent[] UI_DrainDataModelEvents(int maxCount)
    {
        EnsureInitialized();
        if (s_UIDrainDataModelEvents == null || maxCount <= 0) return Array.Empty<UIDrainedEvent>();
        var mPtrs = new IntPtr[maxCount]; var ePtrs = new IntPtr[maxCount]; var aPtrs = new IntPtr[maxCount];
        uint count;
        fixed (IntPtr* pm = mPtrs) fixed (IntPtr* pe = ePtrs) fixed (IntPtr* pa = aPtrs)
            count = s_UIDrainDataModelEvents((IntPtr)pm, (IntPtr)pe, (IntPtr)pa, (uint)maxCount);
        if (count == 0) return Array.Empty<UIDrainedEvent>();
        var res = new UIDrainedEvent[count];
        for (int i = 0; i < count; i++)
        {
            string csv = NativeObject.Utf8ToString(aPtrs[i]) ?? string.Empty;
            string[] args = string.IsNullOrEmpty(csv) ? Array.Empty<string>() : csv.Split('\x1F');
            res[i] = new UIDrainedEvent(NativeObject.Utf8ToString(mPtrs[i]) ?? string.Empty, NativeObject.Utf8ToString(ePtrs[i]) ?? string.Empty, args);
        }
        return res;
    }
    internal static bool UI_SetElementText(string id, string text) { EnsureInitialized(); if (s_UISetElementText == null) return false; IntPtr a = NativeObject.StringToUtf8(id), b = NativeObject.StringToUtf8(text); try { return s_UISetElementText(a, b); } finally { Marshal.FreeCoTaskMem(a); Marshal.FreeCoTaskMem(b); } }
    internal static bool UI_SetElementStyle(string id, string prop, string val) { EnsureInitialized(); if (s_UISetElementStyle == null) return false; IntPtr a = NativeObject.StringToUtf8(id), b = NativeObject.StringToUtf8(prop), c = NativeObject.StringToUtf8(val); try { return s_UISetElementStyle(a, b, c); } finally { Marshal.FreeCoTaskMem(a); Marshal.FreeCoTaskMem(b); Marshal.FreeCoTaskMem(c); } }
    internal static bool UI_SetElementClass(string id, string cls, bool active) { EnsureInitialized(); if (s_UISetElementClass == null) return false; IntPtr a = NativeObject.StringToUtf8(id), b = NativeObject.StringToUtf8(cls); try { return s_UISetElementClass(a, b, active); } finally { Marshal.FreeCoTaskMem(a); Marshal.FreeCoTaskMem(b); } }
    internal static bool UI_SetElementAttribute(string id, string attr, string val) { EnsureInitialized(); if (s_UISetElementAttribute == null) return false; IntPtr a = NativeObject.StringToUtf8(id), b = NativeObject.StringToUtf8(attr), c = NativeObject.StringToUtf8(val); try { return s_UISetElementAttribute(a, b, c); } finally { Marshal.FreeCoTaskMem(a); Marshal.FreeCoTaskMem(b); Marshal.FreeCoTaskMem(c); } }
    internal static bool UI_IsTextInputFocused() { EnsureInitialized(); return s_UIIsTextInputFocused != null && s_UIIsTextInputFocused(); }
    internal static void UI_ToggleDebugger() { EnsureInitialized(); s_UIToggleDebugger?.Invoke(); }
    internal static void UI_SetDebuggerVisible(bool visible) { EnsureInitialized(); s_UISetDebuggerVisible?.Invoke(visible); }
    internal static bool UI_ProcessGamepadNav(int navAction) { EnsureInitialized(); return s_UIProcessGamepadNav != null && s_UIProcessGamepadNav(navAction); }
    internal static bool Camera_WorldToScreenEx(
        Mathf.Vector3 worldPos, out Mathf.Vector2 screenDp, out float depth,
        out bool isBehind, out bool isOnScreen, out Mathf.Vector2 clampedDp, out float edgeAngleRad, out float distance)
    {
        EnsureInitialized();
        if (s_CameraWorldToScreenEx == null)
        {
            screenDp = Mathf.Vector2.Zero; clampedDp = Mathf.Vector2.Zero;
            depth = 0f; isBehind = true; isOnScreen = false; edgeAngleRad = 0f; distance = 0f;
            return false;
        }
        var wp = NativeObject.ToNative(worldPos);
        bool ok = s_CameraWorldToScreenEx(ref wp, out var nDp, out depth, out isBehind, out isOnScreen, out var nClamped, out edgeAngleRad, out distance);
        screenDp = NativeObject.ToManaged(nDp);
        clampedDp = NativeObject.ToManaged(nClamped);
        return ok;
    }

    internal static void AudioMixer_SetBusVolume(string bus, float vol) { EnsureInitialized(); if (s_AudioMixerSetBusVolume == null) return; IntPtr p = NativeObject.StringToUtf8(bus); try { s_AudioMixerSetBusVolume(p, vol); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static float AudioMixer_GetBusVolume(string bus) { EnsureInitialized(); if (s_AudioMixerGetBusVolume == null) return 1f; IntPtr p = NativeObject.StringToUtf8(bus); try { return s_AudioMixerGetBusVolume(p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static void AudioMixer_SetBusLowPass(string bus, float hz) { EnsureInitialized(); if (s_AudioMixerSetBusLowPass == null) return; IntPtr p = NativeObject.StringToUtf8(bus); try { s_AudioMixerSetBusLowPass(p, hz); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static bool AudioMixer_TransitionToSnapshot(string name, float blendSec) { EnsureInitialized(); if (s_AudioMixerTransitionSnapshot == null) return false; IntPtr p = NativeObject.StringToUtf8(name); try { return s_AudioMixerTransitionSnapshot(p, blendSec); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static string AudioMixer_GetActiveSnapshot() { EnsureInitialized(); if (s_AudioMixerGetActiveSnapshot == null) return ""; s_AudioMixerGetActiveSnapshot(out IntPtr p); return NativeObject.Utf8ToString(p) ?? ""; }
    internal static ulong Decal_Spawn(Mathf.Vector3 pos, Mathf.Vector3 normal, Mathf.Vector3 extents, ulong albedoTex, Mathf.Vector4 tint, float lifetime, float fadeOut)
    {
        EnsureInitialized();
        if (s_DecalSpawn == null) return 0UL;
        var np = NativeObject.ToNative(pos); var nn = NativeObject.ToNative(normal); var ne = NativeObject.ToNative(extents); var nt = NativeObject.ToNative(tint);
        return s_DecalSpawn(ref np, ref nn, ref ne, albedoTex, ref nt, lifetime, fadeOut);
    }
    internal static int Vfx_PlayAtPosition(string path, Mathf.Vector3 pos, Mathf.Vector3 rotEuler, float scale, float speed)
    {
        EnsureInitialized();
        if (s_VfxPlayAtPosition == null || string.IsNullOrEmpty(path)) return -1;
        IntPtr p = NativeObject.StringToUtf8(path);
        try { var np = NativeObject.ToNative(pos); var nr = NativeObject.ToNative(rotEuler); return s_VfxPlayAtPosition(p, ref np, ref nr, scale, speed); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static void Vfx_StopHandle(int handle) { EnsureInitialized(); s_VfxStopHandle?.Invoke(handle); }

    internal static bool SaveGame_SaveSlot(string slotId, string label, string customJson, bool compress)
    {
        EnsureInitialized();
        if (s_SaveGameSaveSlot == null || string.IsNullOrEmpty(slotId)) return false;
        IntPtr pId = NativeObject.StringToUtf8(slotId), pLbl = NativeObject.StringToUtf8(label ?? ""), pJ = NativeObject.StringToUtf8(customJson ?? "{}");
        try { return s_SaveGameSaveSlot(pId, pLbl, pJ, compress); }
        finally { Marshal.FreeCoTaskMem(pId); Marshal.FreeCoTaskMem(pLbl); Marshal.FreeCoTaskMem(pJ); }
    }
    internal static bool SaveGame_LoadSlot(string slotId, out string customJson)
    {
        EnsureInitialized();
        customJson = "{}";
        if (s_SaveGameLoadSlot == null || string.IsNullOrEmpty(slotId)) return false;
        IntPtr pId = NativeObject.StringToUtf8(slotId);
        try { bool ok = s_SaveGameLoadSlot(pId, out IntPtr pOut); customJson = NativeObject.Utf8ToString(pOut) ?? "{}"; return ok; }
        finally { Marshal.FreeCoTaskMem(pId); }
    }
    internal static bool SaveGame_DeleteSlot(string slotId) { EnsureInitialized(); if (s_SaveGameDeleteSlot == null || string.IsNullOrEmpty(slotId)) return false; IntPtr p = NativeObject.StringToUtf8(slotId); try { return s_SaveGameDeleteSlot(p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static bool SaveGame_SlotExists(string slotId) { EnsureInitialized(); if (s_SaveGameSlotExists == null || string.IsNullOrEmpty(slotId)) return false; IntPtr p = NativeObject.StringToUtf8(slotId); try { return s_SaveGameSlotExists(p); } finally { Marshal.FreeCoTaskMem(p); } }
    internal static string SaveGame_ListSlotsJson() { EnsureInitialized(); if (s_SaveGameListSlotsJson == null) return "[]"; s_SaveGameListSlotsJson(out IntPtr p); return NativeObject.Utf8ToString(p) ?? "[]"; }
    internal static string SaveGame_GetSlotMetaJson(string slotId) { EnsureInitialized(); if (s_SaveGameGetSlotMetaJson == null || string.IsNullOrEmpty(slotId)) return "{}"; IntPtr p = NativeObject.StringToUtf8(slotId); try { s_SaveGameGetSlotMetaJson(p, out IntPtr pOut); return NativeObject.Utf8ToString(pOut) ?? "{}"; } finally { Marshal.FreeCoTaskMem(p); } }

    internal static void GameStore_SetString(string k, string v) { EnsureInitialized(); if (s_GameStoreSetString == null) return; IntPtr pk = NativeObject.StringToUtf8(k), pv = NativeObject.StringToUtf8(v ?? ""); try { s_GameStoreSetString(pk, pv); } finally { Marshal.FreeCoTaskMem(pk); Marshal.FreeCoTaskMem(pv); } }
    internal static string GameStore_GetString(string k, string def) { EnsureInitialized(); if (s_GameStoreGetString == null) return def ?? ""; IntPtr pk = NativeObject.StringToUtf8(k), pd = NativeObject.StringToUtf8(def ?? ""); try { s_GameStoreGetString(pk, pd, out IntPtr po); return NativeObject.Utf8ToString(po) ?? def ?? ""; } finally { Marshal.FreeCoTaskMem(pk); Marshal.FreeCoTaskMem(pd); } }
    internal static void GameStore_SetInt(string k, long v) { EnsureInitialized(); if (s_GameStoreSetInt == null) return; IntPtr pk = NativeObject.StringToUtf8(k); try { s_GameStoreSetInt(pk, v); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static long GameStore_GetInt(string k, long def) { EnsureInitialized(); if (s_GameStoreGetInt == null) return def; IntPtr pk = NativeObject.StringToUtf8(k); try { return s_GameStoreGetInt(pk, def); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static void GameStore_SetFloat(string k, double v) { EnsureInitialized(); if (s_GameStoreSetFloat == null) return; IntPtr pk = NativeObject.StringToUtf8(k); try { s_GameStoreSetFloat(pk, v); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static double GameStore_GetFloat(string k, double def) { EnsureInitialized(); if (s_GameStoreGetFloat == null) return def; IntPtr pk = NativeObject.StringToUtf8(k); try { return s_GameStoreGetFloat(pk, def); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static void GameStore_SetBool(string k, bool v) { EnsureInitialized(); if (s_GameStoreSetBool == null) return; IntPtr pk = NativeObject.StringToUtf8(k); try { s_GameStoreSetBool(pk, v); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static bool GameStore_GetBool(string k, bool def) { EnsureInitialized(); if (s_GameStoreGetBool == null) return def; IntPtr pk = NativeObject.StringToUtf8(k); try { return s_GameStoreGetBool(pk, def); } finally { Marshal.FreeCoTaskMem(pk); } }
    internal static void GameStore_Clear() { EnsureInitialized(); s_GameStoreClear?.Invoke(); }

    internal static bool Scene_LoadAsync(ulong sceneHandle, string loadingDocPath, float fadeOut, float fadeIn, float minDisplay)
    {
        EnsureInitialized();
        if (s_SceneLoadAsync == null) return false;
        IntPtr p = NativeObject.StringToUtf8(loadingDocPath ?? "");
        try { return s_SceneLoadAsync(sceneHandle, p, fadeOut, fadeIn, minDisplay); }
        finally { Marshal.FreeCoTaskMem(p); }
    }
    internal static float Scene_GetTransitionProgress() { EnsureInitialized(); return s_SceneGetTransitionProgress != null ? s_SceneGetTransitionProgress() : 0f; }
    internal static int Scene_GetTransitionStage() { EnsureInitialized(); return s_SceneGetTransitionStage != null ? s_SceneGetTransitionStage() : 0; }
}
