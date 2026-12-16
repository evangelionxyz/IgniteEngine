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
