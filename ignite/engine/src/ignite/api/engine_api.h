// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ENGINE_API_H
#define IGN_ENGINE_API_H

#include "ignite/core/base.hpp"
#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

struct IgniteAppConfig
{
    void *nativeWindowHandle;   // HWND on Windows (optional; nullptr when using offscreen shared surface)
    uint32_t width;
    uint32_t height;
    bool offscreen;
    int graphicsApi;            // 0 = VULKAN, 1 = D3D12
    bool enableDebug;
};

struct IgniteSharedSurfaceInfo
{
    void *sharedTextureHandle;  // Win32 NT HANDLE for ID3D11Device1::OpenSharedResource1
    void *sharedFenceHandle;    // Win32 NT HANDLE for ID3D11Device5::OpenSharedFence
    uint64_t fenceValue;
    uint64_t surfaceGeneration;
    uint32_t width;
    uint32_t height;
    uint32_t dxgiFormat;
    uint32_t bufferIndex;
};

// Call BEFORE Ignite_Init when the host (GPUI) owns the OS message loop.
IGN_API void Ignite_SetHostOwnsMessageLoop(bool hostOwns);
IGN_API bool Ignite_Init(const IgniteAppConfig *config);
IGN_API void Ignite_Tick(float deltaTime);
IGN_API void Ignite_Resize(uint32_t width, uint32_t height);
IGN_API void Ignite_ResizeCamera(uint32_t width, uint32_t height);
IGN_API void Ignite_Shutdown();
IGN_API void *Ignite_GetNativeWindow();
IGN_API void *Ignite_GetSharedTextureHandle();
IGN_API bool Ignite_Viewport_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo);
IGN_API bool Ignite_ReadbackViewportPixels(void *outBuffer, uint32_t bufferSize);

typedef void (*IgniteLogCallback)(int level, const char *message);
IGN_API void Ignite_SetLogCallback(IgniteLogCallback callback);
/// Returns the most recent thread-local validation or backend error message.
IGN_API const char *Ignite_GetLastError();

struct IgniteScriptBuildStatus
{
    int32_t state;      // 0 = idle, 1 = building, 2 = succeeded, 3 = failed
    uint32_t _pad;
    uint64_t revision;
    char summary[256];
};

struct IgniteAsyncProjectOpStatus
{
    int32_t state;      // 0 = idle, 1 = running, 2 = succeeded, 3 = failed
    int32_t opKind;     // 0 = none, 1 = open, 2 = create
    uint64_t revision;
    char projectPath[512];
    char status[256];
    char error[256];
};

struct IgniteExportConfig
{
    int32_t targetPlatform;       // 0 = Windows, 1 = Android
    int32_t configuration;        // 0 = Debug, 1 = Release, 2 = Shipping
    uint8_t packAssets;           // 1 = bundle game.ignpak
    uint8_t includeDedicatedServer;
    uint8_t includePdbs;
    uint8_t buildScriptAssembly;
    uint8_t overwriteExisting;
    uint8_t _pad[3];
    char outputDir[512];
    char executableName[128];
};
static_assert(sizeof(IgniteExportConfig) == 656, "Unexpected IgniteExportConfig ABI layout");

struct IgniteExportProgress
{
    int32_t state;                // 0 = idle, 1 = running, 2 = succeeded, 3 = failed, 4 = cancelled
    float progress;               // 0.0 .. 1.0
    uint64_t revision;
    uint64_t filesCopied;
    uint64_t totalBytesCopied;
    uint32_t brokenReferenceCount;
    uint32_t _pad;
    char status[256];
    char error[256];
    char outputExecutable[512];
    char outputPackPath[512];
};
static_assert(sizeof(IgniteExportProgress) == 1576, "Unexpected IgniteExportProgress ABI layout");

// ======================================
// Project API
// ======================================
IGN_API bool Ignite_Project_New(const char *name, const char *parentDirectory);
IGN_API bool Ignite_Project_NewAsync(const char *name, const char *parentDirectory);
IGN_API bool Ignite_Project_Open(const char *filepath);
IGN_API bool Ignite_Project_OpenAsync(const char *filepath);
IGN_API bool Ignite_Project_GetAsyncOpStatus(IgniteAsyncProjectOpStatus *outStatus);
IGN_API bool Ignite_Project_Save();
IGN_API void Ignite_Project_Close();
IGN_API bool Ignite_Project_IsOpen();
IGN_API const char *Ignite_Project_GetName();
IGN_API const char *Ignite_Project_GetDirectory();
IGN_API const char *Ignite_Project_GetFilePath();
IGN_API const char *Ignite_Project_GetAssetDirectory();

// ======================================
// Export & Packaging API
// ======================================
IGN_API bool Ignite_Export_Start(const IgniteExportConfig *config);
IGN_API bool Ignite_Export_PollProgress(IgniteExportProgress *outProgress);
IGN_API const char *Ignite_Export_GetLog();
IGN_API void Ignite_Export_Cancel();

// ======================================
// Asset Manager API
// ======================================
struct IgniteAssetRegistrySnapshot;

struct IgniteAssetRegistryEntry
{
    uint64_t handle;
    uint32_t assetType;
    uint32_t loaded;
    uint32_t pathLength;
};

static_assert(sizeof(IgniteAssetRegistryEntry) == 24, "Unexpected asset registry entry ABI layout");

IGN_API uint32_t Ignite_AssetManager_GetAssetCount();
IGN_API uint64_t Ignite_AssetManager_GetAssetRegistryRevision();
// Reconciles the active project registry with disk and refreshes native state.
IGN_API void Ignite_AssetManager_Refresh();
IGN_API IgniteAssetRegistrySnapshot *Ignite_AssetRegistry_CreateSnapshot();
IGN_API void Ignite_AssetRegistry_DestroySnapshot(IgniteAssetRegistrySnapshot *snapshot);
IGN_API uint64_t Ignite_AssetRegistry_GetSnapshotRevision(const IgniteAssetRegistrySnapshot *snapshot);
IGN_API uint32_t Ignite_AssetRegistry_GetSnapshotCount(const IgniteAssetRegistrySnapshot *snapshot);
IGN_API bool Ignite_AssetRegistry_GetSnapshotEntry(
    const IgniteAssetRegistrySnapshot *snapshot, uint32_t index, IgniteAssetRegistryEntry *outEntry);
IGN_API bool Ignite_AssetRegistry_CopySnapshotPath(
    const IgniteAssetRegistrySnapshot *snapshot, uint32_t index, char *outPath, uint32_t outCapacity);

// ======================================
// Editor Camera API
// ======================================
struct IgniteCameraState
{
    float translation[3];
    float yaw;
    float pitch;
    float fov;
    float farPlane;
    float nearPlane;
    float orthoSize;
    float distance;
    float focusTarget[3];
    int32_t projectionType;
};

struct IgniteCameraSettings
{
    int32_t navigationMode;
    int32_t viewPreset;
    int32_t projectionType;
    float flySpeed;
    float focusSpeed;
    float mouseSensitivity;
    float panSensitivity;
    float zoomSensitivity;
    float inertiaDamping;
    float zoomDamping;
    float fov;
    float nearPlane;
    float farPlane;
    float orthoSize;
    float panSnapValue;
    uint8_t enableInertia;
    uint8_t _pad[3];
};
static_assert(sizeof(IgniteCameraSettings) == 64, "Unexpected IgniteCameraSettings ABI layout");

struct IgniteRenderSettings
{
    int32_t giModeOverride;
    int32_t giBackend;
    int32_t aoModeOverride;
    int32_t sampleMethod;
    int32_t upscalingMode;
    int32_t shadowQuality;
    int32_t fillMode;
    int32_t msaaSamples;
    int32_t bloomMaxIterations;
    uint32_t gtaoSliceCount;
    uint32_t gtaoStepsPerSlice;
    uint32_t gtaoDenoiseRadius;
    uint32_t gtaoUpsampleMode;
    uint32_t ssrMaxSteps;
    uint32_t ssrBinarySearchSteps;
    int32_t scalabilityOverall;
    int32_t scalabilityShadows;
    int32_t scalabilityGI;
    int32_t scalabilityAO;
    int32_t scalabilityReflections;
    int32_t scalabilityResolutionScale;
    int32_t scalabilityPostProcessing;
    float ssrIntensity;
    float ssrMaxRoughness;
    float ssrResolutionScale;
    float gtaoResolutionScale;
    float bloomResolutionScale;
    float renderScale;
    float taaBlendFactor;
    float fxaaEdgeThreshold;
    float gridCellSize3D;
    uint8_t showBoundingBox;
    uint8_t showPhysicsCollider;
    uint8_t showEntityNames;
    uint8_t showGIProbes;
    uint8_t showNavMesh;
    uint8_t renderEnvironment;
    uint8_t enableDepthPrepass;
    uint8_t enableGPUCulling;
    uint8_t enableSpecularAA;
    uint8_t enableSSR;
    uint8_t enableBloom;
    uint8_t gridEnabled3D;
};
static_assert(sizeof(IgniteRenderSettings) == 136, "Unexpected IgniteRenderSettings ABI layout");

struct IgniteSCGISettings
{
    int32_t bounceCount;          // 0..4
    int32_t traceBackend;         // 0 = Auto, 1 = RayQuery, 2 = Compute HLBVH
    uint32_t activeCascades;      // 2..4
    uint32_t raysPerPatch;        // 1..16
    uint32_t warmUpMultiplier;    // 1..4
    float intensity;              // 0.0..4.0
    float temporalStability;      // 0.50..0.98
    float baseCellSize;           // 0.08..2.0
    float baseHalfExtent;         // 2.0..64.0
    uint8_t enableRIS;
    uint8_t enableEmissiveMIS;
    uint8_t bouncePatchAlloc;
    uint8_t spatialFilter;
    uint8_t patchWarping;
    uint8_t resolveHalfRes;
    uint8_t rayQueryCapable;      // Read-only hardware capability
    uint8_t activeBackendIsRT;    // Read-only last-frame active backend
    uint8_t _pad[4];
};
static_assert(sizeof(IgniteSCGISettings) == 48, "Unexpected IgniteSCGISettings ABI layout");

struct IgniteVGeomSettings
{
    float errorThresholdPx;       // 0.1..16.0
    float swMaxRectPx;            // 0.0..128.0 (0 = HW only)
    float overdrawScale;          // 1.0..128.0
    uint32_t candidateClusters;   // Read-only last-frame candidate count
    uint32_t poolClusters;        // Read-only total clusters resident in pool
    uint32_t poolVertices;        // Read-only total vertices resident in pool
    uint8_t enabled;
    uint8_t enableConeCull;
    uint8_t enableHiZ;
    uint8_t enableSWRaster;
    uint8_t twoPassHiZ;
    uint8_t swRasterCapable;      // Read-only hardware capability (shaderBufferInt64Atomics)
    uint8_t _pad[2];
};
static_assert(sizeof(IgniteVGeomSettings) == 32, "Unexpected IgniteVGeomSettings ABI layout");

struct IgniteGpuPassTiming
{
    char name[64];
    double ms;
};
static_assert(sizeof(IgniteGpuPassTiming) == 72, "Unexpected IgniteGpuPassTiming ABI layout");

struct IgniteRenderStats
{
    double totalGpuMs;
    uint64_t indicesSubmitted;
    uint64_t gpuVertexBufferBytes;
    uint64_t gpuIndexBufferBytes;
    uint64_t gpuConstantBufferBytes;
    uint32_t drawCalls;
    uint32_t shadowDrawCalls;
    uint32_t staticMeshes;
    uint32_t skeletalMeshes;
    uint32_t quads2D;
    uint32_t lines2D;
    uint32_t circles2D;
    uint32_t textGlyphs2D;
    uint32_t pointLights2D;
    uint32_t timingCount;
    IgniteGpuPassTiming timings[16];
    double totalCpuMs;
    uint64_t vgeomPoolBytes;
    uint32_t visibleStaticMeshes;
    uint32_t totalStaticMeshes;
    uint32_t vgeomCandidateClusters;
    uint32_t cpuTimingCount;
    IgniteGpuPassTiming cpuTimings[16];
};
static_assert(sizeof(IgniteRenderStats) == 2416, "Unexpected IgniteRenderStats ABI layout");

struct IgniteEngineStatus
{
    uint32_t completed;
    uint32_t total;
    int32_t activeJobs;
    float progress;
    uint8_t isLoading;
    uint8_t workerBusy;
    uint8_t _pad[2];
    char status[128];
};
static_assert(sizeof(IgniteEngineStatus) == 148, "Unexpected IgniteEngineStatus ABI layout");

struct IgniteGIStatus
{
    int32_t reflectionProbeCount;
    uint32_t completedProbes;
    uint32_t totalProbes;
    float progress;
    uint8_t hasVolume;
    uint8_t outOfDate;
    uint8_t isBaking;
    uint8_t finishedOk;
};
static_assert(sizeof(IgniteGIStatus) == 20, "Unexpected IgniteGIStatus ABI layout");

struct IgnitePrefabIsolation
{
    uint8_t active;
    uint8_t _pad[3];
    char name[128];
};
static_assert(sizeof(IgnitePrefabIsolation) == 132, "Unexpected IgnitePrefabIsolation ABI layout");

struct IgniteAIDebugFlags
{
    uint8_t showNavMesh;
    uint8_t showCrowdVelocities;
    uint8_t showBTLabels;
    uint8_t showPerceptionCones;
    uint8_t showIKTargets;
    uint8_t showRagdollColliders;
    uint8_t showSkeletons;
    uint8_t _pad;
};
static_assert(sizeof(IgniteAIDebugFlags) == 8, "Unexpected IgniteAIDebugFlags ABI layout");

// Push the editor camera matrices from C# into the native engine each tick.
// The matrices are column-major float[16] (glm/HLSL convention).
IGN_API void Ignite_Camera_SetNavigationMode(int mode); // 0 = Orbit, 1 = Fly, 2 = Mode2D
IGN_API int  Ignite_Camera_GetNavigationMode();
IGN_API bool Ignite_Camera_GetState(IgniteCameraState *outState);
IGN_API bool Ignite_Camera_SetState(const IgniteCameraState *state);

// ======================================
// Scene Renderer Debug & GameSettings API
// ======================================
IGN_API bool Ignite_SceneRenderer_GetDebugFlags(bool *showBoundingBox, bool *showPhysicsCollider, bool *showEntityNames);
IGN_API bool Ignite_SceneRenderer_SetDebugFlags(bool showBoundingBox, bool showPhysicsCollider, bool showEntityNames);
IGN_API bool Ignite_AIDebug_GetFlags(IgniteAIDebugFlags *outFlags);
IGN_API bool Ignite_AIDebug_SetFlags(const IgniteAIDebugFlags *flags);
IGN_API float Ignite_Scene_GetTimeScale();
IGN_API bool Ignite_Scene_SetTimeScale(float scale);
IGN_API bool Ignite_GameSettings_Load();
IGN_API bool Ignite_GameSettings_Save();

// ======================================
// Viewport & Picking API
// ======================================
IGN_API uint64_t Ignite_Viewport_PickEntity(float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight, bool isDoubleClick, bool isShiftDown);
IGN_API void     Ignite_Viewport_SelectSingleEntityFromViewport(uint64_t uuid);
IGN_API void     Ignite_Viewport_SyncSingleSelection(uint64_t uuid);
IGN_API void     Ignite_Viewport_AddEntityToSelectionFromViewport(uint64_t uuid);
IGN_API void     Ignite_Viewport_DeselectEntityFromViewport(uint64_t uuid);
IGN_API bool     Ignite_Viewport_IsEntitySelected(uint64_t uuid);
IGN_API void     Ignite_Viewport_SyncSelectedEntities(const uint64_t *uuids, uint32_t count);
IGN_API uint32_t Ignite_Viewport_GetSelectedEntities(uint64_t *outUuids, uint32_t maxCount);
IGN_API uint32_t Ignite_Viewport_GetSelectedEntityCount();
IGN_API void     Ignite_Viewport_ClearSelectionFromViewport();
IGN_API void     Ignite_Viewport_SyncClearSelection();
IGN_API uint64_t Ignite_Viewport_GetSelectedEntity();
/// Lets the Rust editor own selection updates while native input still drives camera and gizmo events.
IGN_API void     Ignite_Viewport_SetExternalSelectionManaged(bool enabled);

typedef void (*IgniteEntitySelectedCallback)(uint64_t uuid, bool isMultiSelect);
IGN_API void     Ignite_Viewport_SetEntitySelectedCallback(IgniteEntitySelectedCallback callback);

// ======================================
// Gizmo & Snapping API
// ======================================
IGN_API void     Ignite_Viewport_SetGizmoOperation(int op);
IGN_API int      Ignite_Viewport_GetGizmoOperation();
IGN_API void     Ignite_Viewport_CycleGizmoOperation();
IGN_API void     Ignite_Viewport_SetGizmoMode(int mode);
IGN_API int      Ignite_Viewport_GetGizmoMode();
IGN_API void     Ignite_Viewport_SetSnapEnabled(bool enabled);
IGN_API bool     Ignite_Viewport_GetSnapEnabled();
IGN_API void     Ignite_Viewport_SetSnapValue(int op, float value);
IGN_API float    Ignite_Viewport_GetSnapValue(int op);

typedef void (*IgniteGizmoOperationChangedCallback)(int op);
IGN_API void     Ignite_Viewport_SetGizmoOperationChangedCallback(IgniteGizmoOperationChangedCallback callback);
IGN_API bool     Ignite_Viewport_IsGizmoBeingUsed();

// ======================================
// Scene API
// ======================================
IGN_API uint64_t    Ignite_Scene_GetRevision();
IGN_API const char *Ignite_Scene_DeserializeHierarchyJson(const char *filepath);
IGN_API const char *Ignite_Scene_GetActiveHierarchyJson();
IGN_API bool        Ignite_Scene_Open(const char *filepath);
IGN_API bool        Ignite_Scene_Save();
IGN_API bool        Ignite_Scene_SaveAs(const char *filepath);
IGN_API bool        Ignite_Scene_New();
IGN_API uint64_t    Ignite_Scene_GetCurrentHandle();
IGN_API uint64_t    Ignite_Scene_GetActiveHandle();
IGN_API const char *Ignite_Scene_GetFilePath();
IGN_API bool        Ignite_Scene_IsSaved();
IGN_API void        Ignite_Scene_Play();
IGN_API void        Ignite_Scene_Stop();
IGN_API void        Ignite_Scene_Simulate();
IGN_API void        Ignite_Scene_Pause();
IGN_API void        Ignite_Scene_StepFrame(int frames);
IGN_API int         Ignite_Scene_GetState();
IGN_API void        Ignite_Scene_SetPieEjected(bool ejected);
IGN_API bool        Ignite_Scene_IsPieEjected();
IGN_API void        Ignite_Scene_SetGameplayPaused(bool paused);
IGN_API bool        Ignite_Scene_IsGameplayPaused();

// ======================================
// Entity & Component API
// ======================================
IGN_API uint64_t Ignite_Entity_Create(const char *name, uint64_t parentUuid);
/// Deletes one entity and records the operation for scene undo/redo.
IGN_API bool     Ignite_Entity_Delete(uint64_t uuid);
/// Deletes the selected hierarchy roots as one undoable operation.
IGN_API bool     Ignite_Entity_DeleteBatch(const uint64_t *uuids, uint32_t count);
IGN_API bool     Ignite_Entity_Rename(uint64_t uuid, const char *newName);
IGN_API bool     Ignite_Entity_Reparent(uint64_t entityUuid, uint64_t newParentUuid);
/// Duplicates one entity subtree using an engine-generated UUID.
IGN_API uint64_t Ignite_Entity_Duplicate(uint64_t uuid);
/// Duplicates the selected hierarchy roots as one undoable operation.
/// The caller provides an output buffer at least `count` UUIDs long.
IGN_API uint32_t Ignite_Entity_DuplicateBatch(const uint64_t *uuids, uint32_t count, uint64_t *outUuids, uint32_t outCapacity);
IGN_API bool     Ignite_Entity_SetActive(uint64_t uuid, bool active);
IGN_API bool     Ignite_Entity_SetTransform(uint64_t uuid, float px, float py, float pz, float rx, float ry, float rz, float sx, float sy, float sz);
IGN_API bool     Ignite_Entity_SetSpriteColor(uint64_t uuid, float r, float g, float b, float a);
IGN_API bool     Ignite_Entity_AddComponent(uint64_t uuid, int componentType);
IGN_API bool     Ignite_Entity_RemoveComponent(uint64_t uuid, int componentType);

IGN_API bool     Ignite_Entity_SetCamera(uint64_t uuid, bool isPerspective, float fov, float nearPlane, float farPlane, float orthoSize);
IGN_API bool     Ignite_Entity_SetDirectionalLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float shadowDistance, bool castShadows);
IGN_API bool     Ignite_Entity_SetPointLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float range, bool enabled);
IGN_API bool     Ignite_Entity_SetSpotLight(uint64_t uuid, float r, float g, float b, float a, float intensity, float range, float innerCone, float outerCone, bool enabled);
IGN_API bool     Ignite_Entity_SetPointLight2D(uint64_t uuid, float r, float g, float b, float a, float radius, float intensity, bool enabled);
IGN_API bool     Ignite_Entity_SetSprite2D(uint64_t uuid, float r, float g, float b, float a, float tilingX, float tilingY, bool flipX, bool flipY);
IGN_API bool     Ignite_Entity_SetCircle2D(uint64_t uuid, float r, float g, float b, float a, float thickness, float fade);
IGN_API bool     Ignite_Entity_SetRigidbody(uint64_t uuid, int bodyType, float mass, float linearDamping, float angularDamping, float friction, float restitution, bool useGravity);
IGN_API bool     Ignite_Entity_SetRigidbody2D(uint64_t uuid, int bodyType, float gravityScale, float linearDamping, float angularDamping, bool fixedRotation, bool isAwake, bool isEnabled);
IGN_API bool     Ignite_Entity_SetBoxCollider(uint64_t uuid, float cx, float cy, float cz, float sx, float sy, float sz);
IGN_API bool     Ignite_Entity_SetSphereCollider(uint64_t uuid, float cx, float cy, float cz, float radius);
IGN_API bool     Ignite_Entity_SetCapsuleCollider(uint64_t uuid, float cx, float cy, float cz, float radius, float height);
IGN_API bool     Ignite_Entity_SetBoxCollider2D(uint64_t uuid, float ox, float oy, float sx, float sy, float density, float friction, float restitution, bool isSensor);
IGN_API bool     Ignite_Entity_SetCircleCollider2D(uint64_t uuid, float cx, float cy, float radius, float density, float friction, float restitution, bool isSensor);
IGN_API bool     Ignite_Entity_SetCharacterController(uint64_t uuid, float radius, float height, float stepHeight, float slopeAngle, float mass, float friction);
IGN_API bool     Ignite_Entity_SetAudioSource(uint64_t uuid, float volume, float pitch, float pan, bool playOnStart, bool loop);
IGN_API bool     Ignite_Entity_SetText(uint64_t uuid, const char *text, float r, float g, float b, float a, float kerning, float lineSpacing, bool screenSpace);
IGN_API bool     Ignite_Entity_SetWorldEnvironment(uint64_t uuid, float exposure, float gamma, float ambient, float fogDensity, float fr, float fg, float fb, float fa, float fogStart, float fogEnd);

// ======================================
// Window & Event System API
// ======================================
IGN_API void     Ignite_Window_RegisterExternalWindowID(uint32_t sdlWindowId);
IGN_API void     Ignite_Window_UnregisterExternalWindowID(uint32_t sdlWindowId);

IGN_API void     Ignite_Input_InjectKeyEvent(int sdlKeycode, bool isDown, uint16_t mod, bool repeat);
IGN_API void     Ignite_Input_InjectMouseButton(int button, bool isDown, float x, float y);
IGN_API void     Ignite_Input_InjectMouseMove(float x, float y);
/// Injects pure sub-pixel relative mouse delta without integer position truncation.
IGN_API void     Ignite_Input_InjectMouseDelta(float dx, float dy);
/// Enables or disables strict relative-delta mouse drag mode (prevents stale position fallback).
IGN_API void     Ignite_Input_SetRelativeDragActive(bool active);
IGN_API void     Ignite_Input_InjectMouseScroll(float xOffset, float yOffset);
IGN_API void     Ignite_Input_ResetMouseTracking();
/// Controls whether gameplay scripts (Lua/C#) and in-game UI accept live input.
/// Default is true for standalone runtime; the Editor sets this true only when Game Viewport is focused in Play/Simulate.
IGN_API void     Ignite_Input_SetGameplayInputEnabled(bool enabled);
IGN_API bool     Ignite_Input_IsGameplayInputEnabled();
/// Triggers an immediate RmlUI hot-reload pass across active documents.
IGN_API void     Ignite_UI_TriggerHotReload();

// ======================================
// Editor Undo/Redo & Window Settings API
// ======================================
IGN_API bool     Ignite_Editor_Undo();
IGN_API bool     Ignite_Editor_Redo();
IGN_API bool     Ignite_Editor_CanUndo();
IGN_API bool     Ignite_Editor_CanRedo();
IGN_API const char *Ignite_Editor_GetUndoName();
IGN_API const char *Ignite_Editor_GetRedoName();
IGN_API bool     Ignite_Window_IsVsyncEnabled();
IGN_API void     Ignite_Window_SetVsyncEnabled(bool enabled);

// ======================================
// M3 Hierarchy, Prefab, Camera & Game Viewport Extensions
// ======================================
IGN_API uint64_t    Ignite_Scene_CreateFolder(uint64_t parentUuid, const char *name);
IGN_API uint64_t    Ignite_Scene_CreateEntityPreset(const char *presetType, uint64_t parentUuid);
IGN_API bool        Ignite_Scene_ReorderRelativeTo(uint64_t entityUuid, uint64_t targetUuid, int dropPos);
/// Reorders selected hierarchy roots relative to a target as one undoable operation.
/// Selected descendants are ignored and moves that would create parent cycles are rejected.
/// @param uuids Entity UUIDs; when `count` is nonzero, this points to at least `count` values.
/// @param count Number of UUIDs in `uuids`.
/// @param targetUuid Target entity UUID.
/// @param dropPos 0 for above, 1 for inside, or 2 for below the target.
IGN_API bool        Ignite_Scene_ReorderBatchRelativeTo(const uint64_t *uuids, uint32_t count, uint64_t targetUuid, int dropPos);
/// Moves selected hierarchy roots to the scene root as one undoable operation.
/// When `count` is nonzero, `uuids` points to at least `count` values.
IGN_API bool        Ignite_Scene_MoveToRoot(const uint64_t *uuids, uint32_t count);
IGN_API uint64_t    Ignite_Scene_GroupInFolder(const uint64_t *uuids, uint32_t count);
IGN_API bool        Ignite_Scene_UngroupFolder(uint64_t folderUuid);
IGN_API bool        Ignite_Scene_ExtractMeshParts(uint64_t entityUuid);

IGN_API uint64_t    Ignite_Prefab_Instantiate(const char *assetPath, uint64_t parentUuid);
IGN_API const char *Ignite_Prefab_CreateFromEntity(uint64_t entityUuid, const char *destDir);
IGN_API bool        Ignite_Prefab_Apply(uint64_t entityUuid);
IGN_API bool        Ignite_Prefab_Revert(uint64_t entityUuid);
IGN_API bool        Ignite_Prefab_Unpack(uint64_t entityUuid);

IGN_API bool        Ignite_Camera_FocusSelected();
IGN_API void        Ignite_Camera_SetViewPreset(int preset);
IGN_API const char *Ignite_Camera_GetSettingsJson();
IGN_API bool        Ignite_Camera_SetSettingsJson(const char *json);
IGN_API bool        Ignite_Camera_GetSettings(IgniteCameraSettings *outSettings);
IGN_API bool        Ignite_Camera_SetSettings(const IgniteCameraSettings *settings);
IGN_API bool        Ignite_Camera_ResetSettings();
IGN_API uint64_t    Ignite_Viewport_DropAsset(const char *assetPath, float screenX, float screenY);

IGN_API bool        Ignite_GameViewport_HasPrimaryCamera();
IGN_API void        Ignite_GameViewport_SetUsePrimaryCamera(bool enabled);
IGN_API bool        Ignite_GameViewport_GetUsePrimaryCamera();
IGN_API const char *Ignite_GameViewport_GetPrimaryCameraInfoJson();
IGN_API void        Ignite_GameViewport_SetActive(bool active);
IGN_API void        Ignite_GameViewport_Resize(uint32_t width, uint32_t height);
IGN_API void        Ignite_GameViewport_ResizeCamera(uint32_t width, uint32_t height);
IGN_API bool        Ignite_GameViewport_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo);
IGN_API void        Ignite_GameViewport_InjectMouseMove(float x, float y, bool hovered);
IGN_API bool        Ignite_GameViewport_InjectMouseButton(int button, bool isDown, float x, float y);
IGN_API bool        Ignite_GameViewport_InjectMouseWheel(float dx, float dy);

// ======================================
// M4 Render Settings, Scalability, Shaders & GI Extensions
// ======================================
IGN_API const char *Ignite_SceneRenderer_GetSettingsJson();
IGN_API bool        Ignite_SceneRenderer_SetSettingsJson(const char *json);
IGN_API bool        Ignite_SceneRenderer_GetSettings(IgniteRenderSettings *outSettings);
IGN_API bool        Ignite_SceneRenderer_SetSettings(const IgniteRenderSettings *settings);
IGN_API bool        Ignite_SceneRenderer_GetSCGISettings(IgniteSCGISettings *outSettings);
IGN_API bool        Ignite_SceneRenderer_SetSCGISettings(const IgniteSCGISettings *settings);
IGN_API bool        Ignite_SceneRenderer_GetVGeomSettings(IgniteVGeomSettings *outSettings);
IGN_API bool        Ignite_SceneRenderer_SetVGeomSettings(const IgniteVGeomSettings *settings);
IGN_API int         Ignite_SceneRenderer_GetRenderMode();
IGN_API bool        Ignite_SceneRenderer_SetRenderMode(int renderMode);
IGN_API int         Ignite_SceneRenderer_GetDebugShadowMode();
IGN_API bool        Ignite_SceneRenderer_SetDebugShadowMode(int debugShadow);
IGN_API bool        Ignite_SceneRenderer_ApplyScalabilityPreset(int level);
IGN_API const char *Ignite_SceneRenderer_GetStatsJson();
IGN_API bool        Ignite_SceneRenderer_GetStats(IgniteRenderStats *outStats);
IGN_API const char *Ignite_Shader_ListJson();
IGN_API bool        Ignite_Shader_Recompile(const char *nameOrPath);
IGN_API int         Ignite_Shader_RecompileAll();
IGN_API bool        Ignite_GI_StartBake();
IGN_API bool        Ignite_GI_BakeReflectionProbes();
IGN_API bool        Ignite_GI_ClearBakedData();
IGN_API void        Ignite_GI_CancelBake();
IGN_API const char *Ignite_GI_GetStatusJson();
IGN_API bool        Ignite_GI_GetStatus(IgniteGIStatus *outStatus);
IGN_API float       Ignite_Engine_GetLastFPS();

// ======================================
// M5 Project Settings, Asset Registry, Network & Undo History Extensions
// ======================================
IGN_API const char *Ignite_Project_GetSettingsJson();
IGN_API bool        Ignite_Project_SetSettingsJson(const char *json);
IGN_API bool        Ignite_Project_SetDefaultScene(uint64_t handle);
IGN_API const char *Ignite_Network_GetStatsJson();
IGN_API const char *Ignite_Network_GetChatJson();
IGN_API bool        Ignite_Network_Connect(const char *host, uint16_t port);
IGN_API void        Ignite_Network_Disconnect();
IGN_API bool        Ignite_Network_StartServer(uint16_t port);
IGN_API void        Ignite_Network_StopServer();
IGN_API bool        Ignite_Network_SendChat(const char *message);
IGN_API bool        Ignite_Network_SetSimulation(float latencyMs, float packetLossPct, float jitterMs);
IGN_API const char *Ignite_Editor_GetUndoHistoryJson();

// ======================================
// M6 Thumbnails, Asset CRUD & Importer Extensions
// ======================================
IGN_API int         Ignite_Asset_GetThumbnailRGBA(uint64_t handle, uint8_t *outPixels, int maxBytes, int *outWidth, int *outHeight);
IGN_API uint64_t    Ignite_Asset_Create(const char *assetType, const char *destDir, const char *name);
IGN_API uint64_t    Ignite_Asset_Duplicate(uint64_t handle);
IGN_API bool        Ignite_Asset_Delete(uint64_t handle);
IGN_API bool        Ignite_Asset_Rename(uint64_t handle, const char *newName);
IGN_API bool        Ignite_Asset_Move(uint64_t handle, const char *destDir);
IGN_API bool        Ignite_Asset_RenamePath(const char *oldPath, const char *newPath);
IGN_API bool        Ignite_Asset_Reimport(uint64_t handle);
IGN_API bool        Ignite_Asset_ExportToJsonFile(const char *assetPath, const char *outJsonPath);
IGN_API const char *Ignite_Asset_ExportToJsonString(const char *assetPath);
IGN_API const char *Ignite_Asset_GetBatchPropertiesJson(const uint64_t *handles, int count);
IGN_API int         Ignite_Asset_BatchPatchAndSave(const uint64_t *handles, int count, const char *patchJson, bool saveToDisk);
IGN_API const char *Ignite_Asset_FindReferencesJson(const uint64_t *handles, int count);
IGN_API bool        Ignite_Asset_CreateFolder(const char *parentDir, const char *name);
IGN_API bool        Ignite_Asset_DeleteFolder(const char *folderPath);
IGN_API const char *Ignite_Importer_InspectFile(const char *filepath);
IGN_API char       *Ignite_Importer_InspectFileOwned(const char *filepath);
IGN_API void        Ignite_FreeString(char *ptr);
IGN_API bool        Ignite_Importer_ImportMesh(const char *sourcePath, const char *destDir, const char *optionsJson);
IGN_API bool        Ignite_Importer_ImportMeshAsync(const char *sourcePath, const char *destDir, const char *optionsJson);
IGN_API bool        Ignite_Importer_ImportTextureAsync(const char *sourcePath, const char *destDir);
IGN_API bool        Ignite_Importer_ImportAssetAsync(const char *sourcePath, const char *destDir);

// ======================================
// M7 Generic Component JSON Inspector Extensions
// ======================================
IGN_API bool        Ignite_Entity_HasComponent(uint64_t uuid, int componentType);
IGN_API const char *Ignite_Component_GetJson(uint64_t uuid, int componentType);
IGN_API bool        Ignite_Component_SetJson(uint64_t uuid, int componentType, const char *json);
IGN_API bool        Ignite_Component_Action(uint64_t uuid, int componentType, const char *action, const char *argJson);
/// Returns the list of discovered C# entity script class names as a JSON string array.
IGN_API const char *Ignite_Script_GetClassListJson();
IGN_API const char *Ignite_Project_GetScriptsDirectory();
IGN_API const char *Ignite_Project_GetSolutionPath();
IGN_API bool        Ignite_Script_BuildSolution(bool forceRebuild, char *outLogBuf, uint32_t outLogBufSize);
IGN_API bool        Ignite_Script_BuildSolutionAsync(bool forceRebuild);
IGN_API bool        Ignite_Script_GetBuildStatus(IgniteScriptBuildStatus *outStatus);
IGN_API const char *Ignite_Script_GetLastBuildLog();
IGN_API bool        Ignite_Script_OpenInVisualStudio(const char *filePath, int line);
IGN_API const char *Ignite_Script_GetExposedFieldsJson(const char *filePath);
IGN_API bool        Ignite_Script_ReloadLuaFile(const char *filePath);

// ======================================
// M8/M9 Hosted Asset Editors API
// ======================================
IGN_API bool        Ignite_AssetEditor_Open(uint64_t handle);
IGN_API bool        Ignite_AssetEditor_Close(uint64_t handle, bool save);
IGN_API bool        Ignite_AssetEditor_Save(uint64_t handle);
IGN_API const char *Ignite_AssetEditor_GetStateJson(uint64_t handle);
IGN_API const char *Ignite_AssetEditor_GetAnimationTracksJson(uint64_t handle);
IGN_API bool        Ignite_AssetEditor_SetStateJson(uint64_t handle, const char *json);
IGN_API bool        Ignite_AssetEditor_Action(uint64_t handle, const char *action, const char *payloadJson);
IGN_API bool        Ignite_AssetEditor_Undo(uint64_t handle);
IGN_API bool        Ignite_AssetEditor_Redo(uint64_t handle);
IGN_API const char *Ignite_AssetEditor_GetUndoInfoJson(uint64_t handle);
IGN_API void        Ignite_AssetEditor_ResizePreview(uint64_t handle, uint32_t width, uint32_t height);
IGN_API bool        Ignite_AssetEditor_GetPreviewSurfaceInfo(uint64_t handle, IgniteSharedSurfaceInfo *outInfo);
IGN_API void        Ignite_AssetEditor_PreviewInput(uint64_t handle, int eventType, float x, float y, float dx, float dy, int buttons);
IGN_API int         Ignite_AssetEditor_GetTextureRGBA(uint64_t handle, uint8_t *outPixels, int maxBytes, int *outWidth, int *outHeight);

typedef struct IgniteGizmoOverlayInfo
{
    uint8_t active;
    uint8_t snapping;
    uint8_t symmetric;
    uint8_t aspectLocked;
    int32_t operation;
    int32_t mode;
    float translationDelta[3];
    float worldTranslationDelta[3];
    float translationDistance;
    float currentPosition[3];
    float rotationAngleDeg;
    float scaleFactors[3];
    float currentScale[3];
    float dimensions[3];
    float dimensionDelta[3];
    float accentColor[4];
    float anchorScreen[2];
    char titleText[64];
    char primaryText[128];
    char secondaryText[128];
    char badgesText[128];
} IgniteGizmoOverlayInfo;

// ======================================
// Engine Status, Dirty Assets & Prefab Isolation API
// ======================================
IGN_API const char *Ignite_Editor_GetEngineStatusJson();
IGN_API bool        Ignite_Editor_GetEngineStatus(IgniteEngineStatus *outStatus);
IGN_API bool        Ignite_Scene_IsDirty();
IGN_API const char *Ignite_Assets_GetDirtyListJson();
IGN_API bool        Ignite_Assets_SaveHandles(const uint64_t *handles, uint32_t count, bool saveScene, bool saveProject);
IGN_API bool        Ignite_Assets_DiscardHandles(const uint64_t *handles, uint32_t count, bool discardScene, bool discardProject);
IGN_API bool        Ignite_Prefab_EnterIsolation(uint64_t prefabHandle);
IGN_API bool        Ignite_Prefab_ExitIsolation(bool save);
IGN_API const char *Ignite_Prefab_GetIsolationJson();
IGN_API bool        Ignite_Prefab_GetIsolation(IgnitePrefabIsolation *outInfo);

// ======================================
// Agent Controller & Extended Viewport Gizmo/Snap/Physics API
// ======================================
IGN_API void        Ignite_Agent_Configure(uint16_t preferredPort, bool disableServer, const char *watchCmdPath, const char *watchResPath, const char *scriptPath);
IGN_API bool        Ignite_Viewport_GetGizmoOverlayInfo(IgniteGizmoOverlayInfo *outInfo);
IGN_API void        Ignite_Viewport_SetVertexSnapEnabled(bool enabled);
IGN_API bool        Ignite_Viewport_GetVertexSnapEnabled();
IGN_API bool        Ignite_Viewport_IsPhysicsGrabActive();
IGN_API void        Ignite_Viewport_SetShowWorldIcons(bool enabled);
IGN_API bool        Ignite_Viewport_GetShowWorldIcons();
IGN_API void        Ignite_Viewport_SetDpiScale(float dpiScale);
IGN_API void        Ignite_EditorViewport_SetActive(bool active);
IGN_API void        Ignite_GameViewport_SetDpiScale(float dpiScale);
IGN_API void        Ignite_GameViewport_InjectMouseDelta(float dx, float dy);
IGN_API bool        Ignite_GameViewport_IsMouseOverUI(float x, float y);
IGN_API int         Ignite_Input_GetCursorMode();
IGN_API int         Ignite_Input_GetRequestedCursorMode();
IGN_API void        Ignite_Input_SetCursorForceUnlocked(bool unlocked);
IGN_API void        Ignite_AssetEditor_SetActive(uint64_t handle, bool active);

// ======================================
// RmlUi Live Studio API
// ======================================
IGN_API bool        Ignite_UIStudio_Open();
IGN_API void        Ignite_UIStudio_Close();
IGN_API void        Ignite_UIStudio_SetActive(bool active);
IGN_API void        Ignite_UIStudio_SetSources(const char *rml, const char *rcss, const char *baseDir, const char *docPath);
IGN_API void        Ignite_UIStudio_SetSettingsJson(const char *jsonStr);
IGN_API bool        Ignite_UIStudio_GetSharedSurfaceInfo(IgniteSharedSurfaceInfo *outInfo);
IGN_API void        Ignite_UIStudio_InjectMouseMove(float x, float y, bool hovered);
IGN_API bool        Ignite_UIStudio_InjectMouseButton(int rmlBtn, bool isDown, float x, float y);
IGN_API bool        Ignite_UIStudio_InjectMouseWheel(float dx, float dy);
IGN_API const char *Ignite_UIStudio_PickElementJson(float x, float y);
IGN_API const char *Ignite_UIStudio_GetDomTreeJson();
IGN_API const char *Ignite_UIStudio_GetDiagnosticsJson();
IGN_API void        Ignite_UIStudio_ClearDiagnostics();
IGN_API const char *Ignite_UIStudio_GetMockBindingsJson();
IGN_API void        Ignite_UIStudio_SetMockValueJson(const char *jsonStr);

#ifdef __cplusplus
}
#endif

#endif // IGN_ENGINE_API_H
