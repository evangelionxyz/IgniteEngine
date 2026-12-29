// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_RENDERER_HPP
#define IGN_RENDERER_HPP

#include "ignite/core/subsystem.hpp"
#include "ignite/core/types.hpp"
#include "ignite/asset/asset.hpp"
#include "frame_context.hpp"

#include <NRI.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <mutex>

namespace ignite
{
#define RENDER_MODE_COLOR 0
#define RENDER_MODE_DIFFUSE 1
#define RENDER_MODE_NORMALS 2
#define RENDER_MODE_METALLIC 3
#define RENDER_MODE_ROUGHNESS 4
#define RENDER_MODE_SUBSURFACE 5
#define RENDER_MODE_TRANSMISSION 6
#define RENDER_MODE_COAT 7
#define RENDER_MODE_FUZZ 8
#define RENDER_MODE_GI_DIFFUSE 9
#define RENDER_MODE_GI_SPECULAR 10
#define RENDER_MODE_AO 11
#define RENDER_MODE_PROBE_WEIGHTS 12
#define RENDER_MODE_SCGI_ALBEDO 13
#define RENDER_MODE_SCGI_RADIANCE 14
#define RENDER_MODE_SCGI_GLOBAL_SDF 15
#define RENDER_MODE_SCGI_PROBES 16
#define RENDER_MODE_SCGI_DIFFUSE_ONLY 17
#define RENDER_MODE_VGEOM_CLUSTERS 18
#define RENDER_MODE_VGEOM_TRIANGLES 19
#define RENDER_MODE_VGEOM_LOD 20
#define RENDER_MODE_VGEOM_GROUPS 21
#define RENDER_MODE_VGEOM_RASTER_PATH 22
#define RENDER_MODE_VGEOM_OVERDRAW 23

    inline bool IsVGeomDebugRenderMode(int renderMode)
    {
        return renderMode >= RENDER_MODE_VGEOM_CLUSTERS && renderMode <= RENDER_MODE_VGEOM_OVERDRAW;
    }

    class DeviceManager;
    class Texture;
    class StaticMesh;
    class Material;
    class Shader;
    class ConstantBuffer;
    class Font;

    enum class EBindingLayout
    {
        MESH_STATIC = 1,
        MESH_ANIM,
        MATERIAL,
        ENVIRONMENT,
    };

    enum class EMeshType
    {
        UV_SPHERE = 0,
        CUBE = 1,
        SPHERE = 2,
        ICOSPHERE = 3,
        CYLINDER = 4,
        CAPSULE = 5,
        PLANE = 6,
        CONE = 7,
        TORUS = 8,
    };

    struct RendererStats
    {
        // 3D Statistics
        size_t drawCallCount = 0;          // total indexed draw calls (opaque + transparent)
        size_t shadowDrawCallCount = 0;    // draw calls in shadow/CSM passes
        size_t staticMeshCount = 0;        // visible static mesh entities drawn
        size_t skeletalMeshCount = 0;      // visible skeletal mesh entities drawn
        size_t vertexCount3D = 0;          // total vertices submitted (sum of index counts for 3D)
        size_t indexCount3D = 0;           // total indices submitted across all 3D draw calls

        // 2D Statistics
        size_t quadCount = 0;
        size_t lineCount = 0;
        size_t circleCount = 0;
        size_t textCount = 0;
        size_t pointLight2dCount = 0;

        size_t quadVerticesSize = 0;
        size_t quadIndicesSize = 0;
        size_t lineVerticesSize = 0;
        size_t circleVerticesSize = 0;
        size_t circleIndicesSize = 0;
        size_t textVerticesSize = 0;
        size_t textIndicesSize = 0;

        // GPU Buffer Memory (bytes)
        size_t gpuVertexBufferBytes = 0;   // sum of all live VertexBuffer allocations
        size_t gpuIndexBufferBytes = 0;    // sum of all live IndexBuffer allocations
        size_t gpuConstantBufferBytes = 0; // sum of all live ConstantBuffer allocations

        // Live pipeline and binding set tracking
        std::unordered_map<std::string, size_t> pipelineCounts;
        std::unordered_map<std::string, size_t> bindingSetCounts;
    };

    class IGN_API Renderer : public Subsystem
    {
    public:
        Renderer(DeviceManager *deviceManager, nri::GraphicsAPI api);

        virtual void Shutdown() override;
        void BeginFrame(const uint64_t frameIndex);
        void ResetStatistics();

        static FrameContext *GetCurrentFrameContext();

        static Ref<Texture> GetWhiteTexture();
        static Ref<Texture> GetBlackTexture();
        static Ref<Texture> GetMagentaTexture();
        static Ref<Texture> GetBlackUIntTexture();

        static Ref<Material> GetDefaultMaterial();
        static Ref<Font> GetDefaultFont();
        static Ref<Font> GetDefaultFontIfCreated();

        static Ref<StaticMesh> GetDefaultMesh(EMeshType type);
        static AssetHandle GetDefaultMeshHandle(EMeshType type);
        static bool IsDefaultMeshHandle(AssetHandle handle, EMeshType *outType = nullptr);
        static Ref<StaticMesh> GetDefaultMeshByHandle(AssetHandle handle);
        static const char *GetDefaultMeshName(EMeshType type);
        static bool ParseMeshType(std::string_view name, EMeshType &outType);

        static nri::GraphicsAPI GetGraphicsAPI();
        static const BindingLayoutDesc &GetBindingLayout(EBindingLayout type);
        static nri::PipelineLayout *GetPipelineLayout(EBindingLayout type);

        static void IncrementPipelineCount(const std::string &name);
        static void DecrementPipelineCount(const std::string &name);
        static void IncrementBindingSetCount(const std::string &name);
        static void DecrementBindingSetCount(const std::string &name);

        static RendererStats Stats;

    private:
        nri::GraphicsAPI m_GraphicsAPI;

        std::unordered_map<EBindingLayout, BindingLayoutDesc> m_BindingLayouts;
        std::unordered_map<EBindingLayout, nri::PipelineLayout *> m_PipelineLayouts;
        std::unordered_map<EMeshType, Ref<StaticMesh>> m_DefaultMeshes;

        Ref<Texture> m_WhiteTexture;
        Ref<Texture> m_BlackTexture;
        Ref<Texture> m_MagentaTexture;
        Ref<Texture> m_BlackUIntTexture;
        Ref<Material> m_DefaultMaterial;
        Ref<Font> m_DefaultFont;

        std::vector<std::function<void(nri::CommandBuffer *)>> m_SubmitFuncs;
        std::vector<FrameContext> m_Frames; // Triple buffering
        uint64_t m_MaxFramesInFlight = 3;
        uint64_t m_FrameCounter = 0;

        friend class ShaderLibrary;
    };
}

#endif
