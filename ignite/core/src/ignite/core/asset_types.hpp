// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_ASSET_TYPES_HPP
#define IGN_CORE_ASSET_TYPES_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/result.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/core/types.hpp"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include <string>
#include <string_view>
#include <array>
#include <map>
#include <filesystem>

#ifdef __cplusplus
namespace ignite
{
    using AssetHandle = UUID;

    enum class AssetType : uint32_t
    {
        Invalid = 0,
        Metadata,
        Auto,
        Audio,
        ScriptableObject,
        AudioMixer,
        SoundCue,
        Model,
        Project,
        Texture,
        SpriteSheet,
        Shader,
        Material,
        Font,
        TextureCube,
        SkeletalAnimation,
        AnimationMontage,
        BlendSpace,
        LocomotionController,
        Environment,
        Anim2D,
        Skeleton,
        Mesh,
        StaticMesh,
        SkeletalMesh,
        InputMapping,
        Scene,
        Widget,
        AnimatorController,
        Material2D,
        Animation2D,
        AnimatorController2D,
        Prefab,
        Terrain,
        LuaScript,
        World,
        RmlDocument,
        RmlStyleSheet,
        CSharpScript,
        InputAction,
        InputMappingContext,
        VfxEffect,
        SurfaceAudioTable,
    };
}

typedef ignite::AssetType Ignite_AssetType;
typedef Ignite_AssetType AssetType_RS;

#else

typedef enum Ignite_AssetType
{
    Ignite_AssetType_Invalid = 0,
    Ignite_AssetType_Metadata,
    Ignite_AssetType_Auto,
    Ignite_AssetType_Audio,
    Ignite_AssetType_ScriptableObject,
    Ignite_AssetType_AudioMixer,
    Ignite_AssetType_SoundCue,
    Ignite_AssetType_Model,
    Ignite_AssetType_Project,
    Ignite_AssetType_Texture,
    Ignite_AssetType_SpriteSheet,
    Ignite_AssetType_Shader,
    Ignite_AssetType_Material,
    Ignite_AssetType_Font,
    Ignite_AssetType_TextureCube,
    Ignite_AssetType_SkeletalAnimation,
    Ignite_AssetType_AnimationMontage,
    Ignite_AssetType_BlendSpace,
    Ignite_AssetType_LocomotionController,
    Ignite_AssetType_Environment,
    Ignite_AssetType_Anim2D,
    Ignite_AssetType_Skeleton,
    Ignite_AssetType_Mesh,
    Ignite_AssetType_StaticMesh,
    Ignite_AssetType_SkeletalMesh,
    Ignite_AssetType_InputMapping,
    Ignite_AssetType_Scene,
    Ignite_AssetType_Widget,
    Ignite_AssetType_AnimatorController,
    Ignite_AssetType_Material2D,
    Ignite_AssetType_Animation2D,
    Ignite_AssetType_AnimatorController2D,
    Ignite_AssetType_Prefab,
    Ignite_AssetType_Terrain,
    Ignite_AssetType_LuaScript,
    Ignite_AssetType_World,
    Ignite_AssetType_RmlDocument,
    Ignite_AssetType_RmlStyleSheet,
    Ignite_AssetType_CSharpScript,
    Ignite_AssetType_InputAction,
    Ignite_AssetType_InputMappingContext,
    Ignite_AssetType_VfxEffect,
    Ignite_AssetType_SurfaceAudioTable,
} Ignite_AssetType;

typedef Ignite_AssetType AssetType_RS;

#endif


#ifdef __cplusplus
namespace ignite
{
    inline constexpr std::array<std::string_view, 43> kAssetTypeNames = {
        "Invalid", "Metadata", "Auto", "Audio", "ScriptableObject", "AudioMixer",
        "SoundCue", "Model", "Project", "Texture", "SpriteSheet", "Shader",
        "Material", "Font", "TextureCube", "SkeletalAnimation", "AnimationMontage",
        "BlendSpace", "LocomotionController", "Environment", "Anim2D", "Skeleton",
        "Mesh", "StaticMesh", "SkeletalMesh", "InputMapping", "Scene", "Widget",
        "AnimatorController", "Material2D", "Animation2D", "AnimatorController2D",
        "Prefab", "Terrain", "LuaScript", "World", "RmlDocument", "RmlStyleSheet",
        "CSharpScript", "InputAction", "InputMappingContext", "VfxEffect", "SurfaceAudioTable",
    };

    static inline std::string AssetTypeToString(AssetType type)
    {
        const auto index = static_cast<uint32_t>(type);
        return index < kAssetTypeNames.size() ? std::string(kAssetTypeNames[index]) : "Invalid";
    }

    static inline AssetType AssetTypeFromString(const std::string &typeStr)
    {
        for (uint32_t index = 0; index < kAssetTypeNames.size(); ++index)
        {
            if (kAssetTypeNames[index] == typeStr)
                return static_cast<AssetType>(index);
        }
        return AssetType::Invalid;
    }

    static inline std::map<std::string, AssetType> s_AssetExtensionMap =
    {
        { ".meta", AssetType::Metadata },
        { ".hlsl", AssetType::Shader },
        { ".mtg", AssetType::AnimationMontage },
        { ".wdgt", AssetType::Widget },
        { ".ixproj", AssetType::Project },
        { ".ixscene", AssetType::Scene },
        { ".ixworld", AssetType::World },
        { ".ixprefab", AssetType::Prefab },
        { ".ixso", AssetType::ScriptableObject },

        // Textures
        { ".ixtex", AssetType::Texture },
        { ".jpg", AssetType::Texture },
        { ".png", AssetType::Texture },
        { ".jpeg", AssetType::Texture },
        { ".exr", AssetType::Texture },
        { ".hdr", AssetType::Texture },
        { ".tga", AssetType::Texture },
        { ".dds", AssetType::Texture },

        { ".ixsp", AssetType::SpriteSheet },

        // Fonts
        { ".otf", AssetType::Font },
        { ".ttf", AssetType::Font },

        // Audio
        { ".mp3", AssetType::Audio },
        { ".flac", AssetType::Audio },
        { ".wav", AssetType::Audio },
        { ".ixcue", AssetType::SoundCue },

        // Meshes
        { ".fbx", AssetType::Mesh },
        { ".gltf", AssetType::Mesh },
        { ".glb", AssetType::Mesh },
        { ".obj", AssetType::Mesh },
        { ".mesh", AssetType::StaticMesh },
        { ".skmesh", AssetType::SkeletalMesh },

        // Animations
        { ".ixanim", AssetType::SkeletalAnimation },
        { ".ixloco", AssetType::LocomotionController },
        { ".ixskel", AssetType::Skeleton },
        { ".bsp", AssetType::BlendSpace },

        { ".ixmat", AssetType::Material },
        { ".ixenv", AssetType::Environment },

        { ".ixinput", AssetType::InputMapping },
        { ".ixinputaction", AssetType::InputAction },
        { ".ixinputctx", AssetType::InputMappingContext },

        { ".ixmat2d", AssetType::Material2D },
        { ".anim2d", AssetType::Animation2D },
        { ".ac", AssetType::AnimatorController },
        { ".ac2d", AssetType::AnimatorController2D },
        { ".ter", AssetType::Terrain },
        { ".lua", AssetType::LuaScript },
        { ".cs", AssetType::CSharpScript },
        { ".rml", AssetType::RmlDocument },
        { ".html", AssetType::RmlDocument },
        { ".htm", AssetType::RmlDocument },
        { ".rcss", AssetType::RmlStyleSheet },
        { ".css", AssetType::RmlStyleSheet },

        // VFX & Audio Mix/Surface tables
        { ".efkefc", AssetType::VfxEffect },
        { ".efk", AssetType::VfxEffect },
        { ".ixvfx", AssetType::VfxEffect },
        { ".ixsurface", AssetType::SurfaceAudioTable },
        { ".ixmixer", AssetType::AudioMixer },
    };

    // Binary Extensions
    static inline std::string GetAssetExtensionFromType(const AssetType type)
    {
        switch (type)
        {
            case AssetType::Metadata: return ".meta";
            case AssetType::Shader: return ".hlsl";
            case AssetType::AnimationMontage: return ".mtg";
            case AssetType::Widget: return ".wdgt";
            case AssetType::StaticMesh: return ".mesh";
            case AssetType::SkeletalMesh: return ".skmesh";
            case AssetType::ScriptableObject: return ".ixso";
            case AssetType::Texture: return ".ixtex";
            case AssetType::TextureCube: return ".ixtex";
            case AssetType::Skeleton: return ".ixskel";
            case AssetType::SkeletalAnimation: return ".ixanim";
            case AssetType::BlendSpace: return ".bsp";
            case AssetType::LocomotionController: return ".ixloco";
            case AssetType::SoundCue: return ".ixcue";
            case AssetType::InputMapping: return ".ixinput";
            case AssetType::InputAction: return ".ixinputaction";
            case AssetType::InputMappingContext: return ".ixinputctx";
            case AssetType::Scene: return ".ixscene";
            case AssetType::Prefab: return ".ixprefab";
            case AssetType::Project: return ".ixproj";
            case AssetType::SpriteSheet: return ".ixsp";
            case AssetType::Material: return ".ixmat";
            case AssetType::Material2D: return ".ixmat2d";
            case AssetType::Environment: return ".ixenv";
            case AssetType::Animation2D: return ".anim2d";
            case AssetType::AnimatorController: return ".ac";
            case AssetType::AnimatorController2D: return ".ac2d";
            case AssetType::Terrain: return ".ter";
            case AssetType::LuaScript: return ".lua";
            case AssetType::CSharpScript: return ".cs";
            case AssetType::World: return ".ixworld";
            case AssetType::RmlDocument: return ".rml";
            case AssetType::RmlStyleSheet: return ".rcss";
            case AssetType::VfxEffect: return ".ixvfx";
            case AssetType::SurfaceAudioTable: return ".ixsurface";
            case AssetType::AudioMixer: return ".ixmixer";
            default: return ".invalid";
        }
    }

    static inline AssetType GetAssetTypeFromExtension(const std::string &ext)
    {
        // Case-insensitive lookup so uppercase extensions (.PNG, .FBX, .IXSCENE) resolve cleanly.
        std::string lower;
        lower.reserve(ext.size());
        for (unsigned char ch : ext)
        {
            if (ch >= 'A' && ch <= 'Z')
                lower.push_back(static_cast<char>(ch - 'A' + 'a'));
            else
                lower.push_back(static_cast<char>(ch));
        }
        if (s_AssetExtensionMap.contains(lower))
            return s_AssetExtensionMap.at(lower);
        return AssetType::Invalid;
    }

    static inline bool IsRawMeshSourceExtension(std::string_view ext)
    {
        std::string lower;
        lower.reserve(ext.size());
        for (unsigned char ch : ext)
        {
            if (ch >= 'A' && ch <= 'Z')
                lower.push_back(static_cast<char>(ch - 'A' + 'a'));
            else
                lower.push_back(static_cast<char>(ch));
        }
        return lower == ".fbx" || lower == ".gltf" || lower == ".glb" || lower == ".obj";
    }

    static inline bool IsRawMeshSourceType(AssetType type)
    {
        return type == AssetType::Mesh;
    }

    class Project;

    struct AssetResolveKey
    {
        Project *project = nullptr;
        AssetHandle handle = AssetHandle(0);
        bool operator==(const AssetResolveKey &other) const noexcept
        {
            return project == other.project && handle == other.handle;
        }
    };

    struct AssetResolveKeyHash
    {
        size_t operator()(const AssetResolveKey &key) const noexcept
        {
            size_t h = std::hash<const void *>{}(key.project);
            h ^= (std::hash<AssetHandle>{}(key.handle) + 0x9e3779b9 + (h << 6) + (h >> 2));
            return h;
        }
    };

    struct AssetMetaData
    {
        AssetMetaData() = default;
        AssetMetaData(const std::filesystem::path &filepath, const AssetType type)
            : filepath(filepath), type(type)
        {}

        std::filesystem::path filepath;
        AssetType type = AssetType::Invalid;
    };
}
#endif

#endif // IGN_CORE_ASSET_TYPES_HPP
