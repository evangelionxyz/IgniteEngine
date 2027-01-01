// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int, c_void};

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Initialization options for an embedded Ignite engine instance.
pub struct IgniteAppConfig {
    /// Optional host-native window handle; null selects no external window. Keep a supplied window
    /// valid while the embedded engine uses it.
    pub nativeWindowHandle: *mut c_void,
    /// Initial viewport width in pixels.
    pub width: u32,
    /// Initial viewport height in pixels.
    pub height: u32,
    /// Whether to render offscreen to a shared surface.
    pub offscreen: bool,
    /// Graphics backend selector: 0 for Vulkan, 1 for D3D12.
    pub graphicsApi: c_int,
    /// Debug flag provided in the initialization configuration.
    pub enableDebug: bool,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Metadata for a shared rendered surface and its synchronization fence.
pub struct IgniteSharedSurfaceInfo {
    /// Opaque Win32 NT handle for the shared texture; consumed by APIs such as `OpenSharedResource1`.
    pub sharedTextureHandle: *mut c_void,
    /// Opaque Win32 NT handle for the shared fence; consumed by APIs such as `OpenSharedFence`.
    pub sharedFenceHandle: *mut c_void,
    /// Fence value associated with the reported surface.
    pub fenceValue: u64,
    /// Generation identifier for detecting surface recreation.
    pub surfaceGeneration: u64,
    /// Surface width in pixels.
    pub width: u32,
    /// Surface height in pixels.
    pub height: u32,
    /// DXGI pixel format value.
    pub dxgiFormat: u32,
    /// Index of the reported back buffer.
    pub bufferIndex: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Snapshot of the editor camera's position, orientation, projection, and focus.
pub struct IgniteCameraState {
    /// Camera translation in world space.
    pub translation: [f32; 3],
    /// Camera yaw angle.
    pub yaw: f32,
    /// Camera pitch angle.
    pub pitch: f32,
    /// Perspective field of view.
    pub fov: f32,
    /// Far clipping plane distance.
    pub farPlane: f32,
    /// Near clipping plane distance.
    pub nearPlane: f32,
    /// Orthographic projection size.
    pub orthoSize: f32,
    /// Distance from the camera to its focus target.
    pub distance: f32,
    /// Camera focus target in world space.
    pub focusTarget: [f32; 3],
    /// Native projection-type enum value.
    pub projectionType: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Flat editor camera settings matching C++ `IgniteCameraSettings` (no JSON overhead).
pub struct IgniteCameraSettings {
    pub navigationMode: i32,
    pub viewPreset: i32,
    pub projectionType: i32,
    pub flySpeed: f32,
    pub focusSpeed: f32,
    pub mouseSensitivity: f32,
    pub panSensitivity: f32,
    pub zoomSensitivity: f32,
    pub inertiaDamping: f32,
    pub zoomDamping: f32,
    pub fov: f32,
    pub nearPlane: f32,
    pub farPlane: f32,
    pub orthoSize: f32,
    pub panSnapValue: f32,
    pub enableInertia: u8,
    pub _pad: [u8; 3],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Flat scene renderer & scalability settings matching C++ `IgniteRenderSettings`.
pub struct IgniteRenderSettings {
    pub giModeOverride: i32,
    pub giBackend: i32,
    pub aoModeOverride: i32,
    pub sampleMethod: i32,
    pub upscalingMode: i32,
    pub shadowQuality: i32,
    pub fillMode: i32,
    pub msaaSamples: i32,
    pub bloomMaxIterations: i32,
    pub gtaoSliceCount: u32,
    pub gtaoStepsPerSlice: u32,
    pub gtaoDenoiseRadius: u32,
    pub gtaoUpsampleMode: u32,
    pub ssrMaxSteps: u32,
    pub ssrBinarySearchSteps: u32,
    pub scalabilityOverall: i32,
    pub scalabilityShadows: i32,
    pub scalabilityGI: i32,
    pub scalabilityAO: i32,
    pub scalabilityReflections: i32,
    pub scalabilityResolutionScale: i32,
    pub scalabilityPostProcessing: i32,
    pub ssrIntensity: f32,
    pub ssrMaxRoughness: f32,
    pub ssrResolutionScale: f32,
    pub gtaoResolutionScale: f32,
    pub bloomResolutionScale: f32,
    pub renderScale: f32,
    pub taaBlendFactor: f32,
    pub fxaaEdgeThreshold: f32,
    pub gridCellSize3D: f32,
    pub showBoundingBox: u8,
    pub showPhysicsCollider: u8,
    pub showEntityNames: u8,
    pub showGIProbes: u8,
    pub showNavMesh: u8,
    pub renderEnvironment: u8,
    pub enableDepthPrepass: u8,
    pub enableGPUCulling: u8,
    pub enableSpecularAA: u8,
    pub enableSSR: u8,
    pub enableBloom: u8,
    pub gridEnabled3D: u8,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Flat 5D World-Space Patch SCGI controls matching C++ `IgniteSCGISettings`.
pub struct IgniteSCGISettings {
    pub bounceCount: i32,
    pub traceBackend: i32,
    pub activeCascades: u32,
    pub raysPerPatch: u32,
    pub warmUpMultiplier: u32,
    pub intensity: f32,
    pub temporalStability: f32,
    pub baseCellSize: f32,
    pub baseHalfExtent: f32,
    pub enableRIS: u8,
    pub enableEmissiveMIS: u8,
    pub bouncePatchAlloc: u8,
    pub spatialFilter: u8,
    pub patchWarping: u8,
    pub resolveHalfRes: u8,
    pub rayQueryCapable: u8,
    pub activeBackendIsRT: u8,
    pub _pad: [u8; 4],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Flat Virtualized Geometry controls and stats matching C++ `IgniteVGeomSettings`.
pub struct IgniteVGeomSettings {
    pub errorThresholdPx: f32,
    pub swMaxRectPx: f32,
    pub overdrawScale: f32,
    pub candidateClusters: u32,
    pub poolClusters: u32,
    pub poolVertices: u32,
    pub enabled: u8,
    pub enableConeCull: u8,
    pub enableHiZ: u8,
    pub enableSWRaster: u8,
    pub twoPassHiZ: u8,
    pub swRasterCapable: u8,
    pub _pad: [u8; 2],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
/// Single GPU pass timing entry matching C++ `IgniteGpuPassTiming`.
pub struct IgniteGpuPassTiming {
    pub name: [c_char; 64],
    pub ms: f64,
}

impl Default for IgniteGpuPassTiming {
    fn default() -> Self {
        Self {
            name: [0; 64],
            ms: 0.0,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
/// Flat frame counters and GPU pass timings matching C++ `IgniteRenderStats`.
pub struct IgniteRenderStats {
    pub totalGpuMs: f64,
    pub indicesSubmitted: u64,
    pub gpuVertexBufferBytes: u64,
    pub gpuIndexBufferBytes: u64,
    pub gpuConstantBufferBytes: u64,
    pub drawCalls: u32,
    pub shadowDrawCalls: u32,
    pub staticMeshes: u32,
    pub skeletalMeshes: u32,
    pub quads2D: u32,
    pub lines2D: u32,
    pub circles2D: u32,
    pub textGlyphs2D: u32,
    pub pointLights2D: u32,
    pub timingCount: u32,
    pub timings: [IgniteGpuPassTiming; 16],
    pub totalCpuMs: f64,
    pub vgeomPoolBytes: u64,
    pub visibleStaticMeshes: u32,
    pub totalStaticMeshes: u32,
    pub vgeomCandidateClusters: u32,
    pub cpuTimingCount: u32,
    pub cpuTimings: [IgniteGpuPassTiming; 16],
}

impl Default for IgniteRenderStats {
    fn default() -> Self {
        Self {
            totalGpuMs: 0.0,
            indicesSubmitted: 0,
            gpuVertexBufferBytes: 0,
            gpuIndexBufferBytes: 0,
            gpuConstantBufferBytes: 0,
            drawCalls: 0,
            shadowDrawCalls: 0,
            staticMeshes: 0,
            skeletalMeshes: 0,
            quads2D: 0,
            lines2D: 0,
            circles2D: 0,
            textGlyphs2D: 0,
            pointLights2D: 0,
            timingCount: 0,
            timings: [IgniteGpuPassTiming::default(); 16],
            totalCpuMs: 0.0,
            vgeomPoolBytes: 0,
            visibleStaticMeshes: 0,
            totalStaticMeshes: 0,
            vgeomCandidateClusters: 0,
            cpuTimingCount: 0,
            cpuTimings: [IgniteGpuPassTiming::default(); 16],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
/// Flat engine/asset-worker status snapshot matching C++ `IgniteEngineStatus`.
pub struct IgniteEngineStatus {
    pub completed: u32,
    pub total: u32,
    pub activeJobs: i32,
    pub progress: f32,
    pub isLoading: u8,
    pub workerBusy: u8,
    pub _pad: [u8; 2],
    pub status: [c_char; 128],
}

impl Default for IgniteEngineStatus {
    fn default() -> Self {
        Self {
            completed: 0,
            total: 0,
            activeJobs: 0,
            progress: 0.0,
            isLoading: 0,
            workerBusy: 0,
            _pad: [0; 2],
            status: [0; 128],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Flat GI bake status snapshot matching C++ `IgniteGIStatus`.
pub struct IgniteGIStatus {
    pub reflectionProbeCount: i32,
    pub completedProbes: u32,
    pub totalProbes: u32,
    pub progress: f32,
    pub hasVolume: u8,
    pub outOfDate: u8,
    pub isBaking: u8,
    pub finishedOk: u8,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
/// Flat prefab isolation state matching C++ `IgnitePrefabIsolation`.
pub struct IgnitePrefabIsolation {
    pub active: u8,
    pub _pad: [u8; 3],
    pub name: [c_char; 128],
}

impl Default for IgnitePrefabIsolation {
    fn default() -> Self {
        Self {
            active: 0,
            _pad: [0; 3],
            name: [0; 128],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
/// Flat AI/Anim/Ragdoll debug overlay flags matching C++ `IgniteAIDebugFlags`.
pub struct IgniteAIDebugFlags {
    pub showNavMesh: u8,
    pub showCrowdVelocities: u8,
    pub showBTLabels: u8,
    pub showPerceptionCones: u8,
    pub showIKTargets: u8,
    pub showRagdollColliders: u8,
    pub showSkeletons: u8,
    pub _pad: u8,
}

/// Asset type values shared with the native engine's `ignite::AssetType` enum.
#[repr(u32)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum IgniteAssetType {
    Invalid = 0,
    Metadata = 1,
    Auto = 2,
    Audio = 3,
    ScriptableObject = 4,
    AudioMixer = 5,
    SoundCue = 6,
    Model = 7,
    Project = 8,
    Texture = 9,
    SpriteSheet = 10,
    Shader = 11,
    Material = 12,
    Font = 13,
    TextureCube = 14,
    SkeletalAnimation = 15,
    AnimationMontage = 16,
    BlendSpace = 17,
    LocomotionController = 18,
    Environment = 19,
    Anim2D = 20,
    Skeleton = 21,
    Mesh = 22,
    StaticMesh = 23,
    SkeletalMesh = 24,
    InputMapping = 25,
    Scene = 26,
    Widget = 27,
    AnimatorController = 28,
    Material2D = 29,
    Animation2D = 30,
    AnimatorController2D = 31,
    Prefab = 32,
    Terrain = 33,
    LuaScript = 34,
    World = 35,
    RmlDocument = 36,
    RmlStyleSheet = 37,
    CSharpScript = 38,
    InputAction = 39,
    InputMappingContext = 40,
    VfxEffect = 41,
    SurfaceAudioTable = 42,
}

impl TryFrom<u32> for IgniteAssetType {
    type Error = ();

    fn try_from(value: u32) -> Result<Self, Self::Error> {
        Ok(match value {
            0 => Self::Invalid,
            1 => Self::Metadata,
            2 => Self::Auto,
            3 => Self::Audio,
            4 => Self::ScriptableObject,
            5 => Self::AudioMixer,
            6 => Self::SoundCue,
            7 => Self::Model,
            8 => Self::Project,
            9 => Self::Texture,
            10 => Self::SpriteSheet,
            11 => Self::Shader,
            12 => Self::Material,
            13 => Self::Font,
            14 => Self::TextureCube,
            15 => Self::SkeletalAnimation,
            16 => Self::AnimationMontage,
            17 => Self::BlendSpace,
            18 => Self::LocomotionController,
            19 => Self::Environment,
            20 => Self::Anim2D,
            21 => Self::Skeleton,
            22 => Self::Mesh,
            23 => Self::StaticMesh,
            24 => Self::SkeletalMesh,
            25 => Self::InputMapping,
            26 => Self::Scene,
            27 => Self::Widget,
            28 => Self::AnimatorController,
            29 => Self::Material2D,
            30 => Self::Animation2D,
            31 => Self::AnimatorController2D,
            32 => Self::Prefab,
            33 => Self::Terrain,
            34 => Self::LuaScript,
            35 => Self::World,
            36 => Self::RmlDocument,
            37 => Self::RmlStyleSheet,
            38 => Self::CSharpScript,
            39 => Self::InputAction,
            40 => Self::InputMappingContext,
            41 => Self::VfxEffect,
            42 => Self::SurfaceAudioTable,
            _ => return Err(()),
        })
    }
}

impl IgniteAssetType {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Invalid => "Invalid",
            Self::Metadata => "Metadata",
            Self::Auto => "Auto",
            Self::Audio => "Audio",
            Self::ScriptableObject => "ScriptableObject",
            Self::AudioMixer => "AudioMixer",
            Self::SoundCue => "SoundCue",
            Self::Model => "Model",
            Self::Project => "Project",
            Self::Texture => "Texture",
            Self::SpriteSheet => "SpriteSheet",
            Self::Shader => "Shader",
            Self::Material => "Material",
            Self::Font => "Font",
            Self::TextureCube => "TextureCube",
            Self::SkeletalAnimation => "SkeletalAnimation",
            Self::AnimationMontage => "AnimationMontage",
            Self::BlendSpace => "BlendSpace",
            Self::LocomotionController => "LocomotionController",
            Self::Environment => "Environment",
            Self::Anim2D => "Anim2D",
            Self::Skeleton => "Skeleton",
            Self::Mesh => "Mesh",
            Self::StaticMesh => "StaticMesh",
            Self::SkeletalMesh => "SkeletalMesh",
            Self::InputMapping => "InputMapping",
            Self::Scene => "Scene",
            Self::Widget => "Widget",
            Self::AnimatorController => "AnimatorController",
            Self::Material2D => "Material2D",
            Self::Animation2D => "Animation2D",
            Self::AnimatorController2D => "AnimatorController2D",
            Self::Prefab => "Prefab",
            Self::Terrain => "Terrain",
            Self::LuaScript => "LuaScript",
            Self::World => "World",
            Self::RmlDocument => "RmlDocument",
            Self::RmlStyleSheet => "RmlStyleSheet",
            Self::CSharpScript => "CSharpScript",
            Self::InputAction => "InputAction",
            Self::InputMappingContext => "InputMappingContext",
            Self::VfxEffect => "VfxEffect",
            Self::SurfaceAudioTable => "SurfaceAudioTable",
        }
    }
}

/// Optional engine log callback, invoked with a native severity and a borrowed message C string.
///
/// The `message` pointer is valid only for the duration of the callback.
pub type IgniteLogCallback = Option<unsafe extern "C" fn(level: c_int, message: *const c_char)>;
/// Optional callback invoked when viewport entity selection changes; `uuid` identifies the entity
/// and `is_multi_select` reports whether the change is part of multi-selection.
pub type IgniteEntitySelectedCallback =
    Option<unsafe extern "C" fn(uuid: u64, is_multi_select: bool)>;
/// Optional callback invoked when the viewport gizmo operation changes; `op` is its native enum value.
pub type IgniteGizmoOperationChangedCallback = Option<unsafe extern "C" fn(op: c_int)>;

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
/// Flat live gizmo overlay readout matching C++ `IgniteGizmoOverlayInfo`.
pub struct IgniteGizmoOverlayInfo {
    pub active: u8,
    pub snapping: u8,
    pub symmetric: u8,
    pub aspectLocked: u8,
    pub operation: i32,
    pub mode: i32,
    pub translationDelta: [f32; 3],
    pub worldTranslationDelta: [f32; 3],
    pub translationDistance: f32,
    pub currentPosition: [f32; 3],
    pub rotationAngleDeg: f32,
    pub scaleFactors: [f32; 3],
    pub currentScale: [f32; 3],
    pub dimensions: [f32; 3],
    pub dimensionDelta: [f32; 3],
    pub accentColor: [f32; 4],
    pub anchorScreen: [f32; 2],
    pub titleText: [c_char; 64],
    pub primaryText: [c_char; 128],
    pub secondaryText: [c_char; 128],
    pub badgesText: [c_char; 128],
}

impl Default for IgniteGizmoOverlayInfo {
    fn default() -> Self {
        Self {
            active: 0,
            snapping: 0,
            symmetric: 0,
            aspectLocked: 0,
            operation: -1,
            mode: 0,
            translationDelta: [0.0; 3],
            worldTranslationDelta: [0.0; 3],
            translationDistance: 0.0,
            currentPosition: [0.0; 3],
            rotationAngleDeg: 0.0,
            scaleFactors: [1.0; 3],
            currentScale: [1.0; 3],
            dimensions: [0.0; 3],
            dimensionDelta: [0.0; 3],
            accentColor: [1.0, 0.84, 0.12, 1.0],
            anchorScreen: [0.0; 2],
            titleText: [0; 64],
            primaryText: [0; 128],
            secondaryText: [0; 128],
            badgesText: [0; 128],
        }
    }
}
