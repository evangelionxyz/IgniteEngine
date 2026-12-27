// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_ASSET_SCENE_RENDERER_HPP
#define IGN_ASSET_SCENE_RENDERER_HPP

#include "iscene_renderer.hpp"
#include "ignite/graphics/objects/mesh.hpp"

#include <memory>
#include <type_traits>

namespace ignite
{
    class Project;
    class WidgetCanvas;
    class WidgetRenderer;
    class Environment;
    class Texture;

    struct PreviewMeshItem
    {
        Ref<StaticMesh> staticMesh;
        Ref<SkeletalMesh> skeletalMesh;
        glm::mat4 worldTransform = glm::mat4(1.0f);
    };

    class IGN_API AssetSceneRenderer : public ISceneRenderer
    {
    public:
        AssetSceneRenderer();
        ~AssetSceneRenderer() override;
        AssetSceneRenderer(const AssetSceneRenderer &) = delete;
        AssetSceneRenderer &operator=(const AssetSceneRenderer &) = delete;

        void BeginFrame();

        void SetPreviewMaterial(const Ref<Material> &material);
        void SetPreviewSkeletalMesh(const Ref<SkeletalMesh> &mesh);
        void SetPreviewStaticMesh(const Ref<StaticMesh> &mesh);
        void SetPreviewPrefabMeshes(std::vector<PreviewMeshItem> items);
        const Ref<SkeletalMesh> &GetPreviewSkeletalMesh() const { return m_PreviewSkeletalMesh; }
        const Ref<StaticMesh> &GetPreviewStaticMesh() const { return m_PreviewStaticMesh; }

        struct PreviewBoundsInfo
        {
            bool valid = false;
            AABB aabb = AABB(glm::vec3(0.0f), glm::vec3(1.0f));
            glm::vec3 center = glm::vec3(0.0f);
            glm::vec3 size = glm::vec3(1.0f);
            float radius = 0.5f;
            float minDistance = 0.04f;
            float maxDistance = 12.5f;
            float defaultDistance = 2.5f;
            float nearPlane = 0.006f;
            float farPlane = 500.0f;
        };

        /// Calculates the exact world-space AABB across all preview meshes (falling back to vertex positions
        /// if a submesh's localAABB is uninitialized/degenerate).
        bool ComputePreviewAABB(AABB &outAABB) const;

        /// Derives dynamic zoom distances and near/far clip planes from the actual preview AABB
        /// so even millimeter/centimeter meshes can be inspected up close without clipping.
        PreviewBoundsInfo ComputePreviewBounds(float fovDeg = 45.0f) const;

        void SetEnvironmentTexture(AssetHandle textureHandle);

        void SetBoneTransforms(const std::vector<glm::mat4> &boneTransforms);
        void SetPreviewForcedLOD(int32_t lod) { m_PreviewForcedLOD = lod; }
        int32_t GetPreviewForcedLOD() const { return m_PreviewForcedLOD; }
        void SetPreviewWireframe(bool enabled) { m_PreviewWireframe = enabled; }
        bool IsPreviewWireframe() const { return m_PreviewWireframe; }
        uint32_t GetLastPreviewLOD() const { return m_LastPreviewLOD; }
        float GetLastPreviewScreenSize() const { return m_LastPreviewScreenSize; }
        uint32_t GetLastPreviewTriangleCount() const { return m_LastPreviewTriangleCount; }
        uint32_t GetLastPreviewVertexCount() const { return m_LastPreviewVertexCount; }
        void SetPreviewWidget(const Ref<WidgetCanvas> &widget);
        void SetPreviewMouseState(uint32_t mouseX, uint32_t mouseY, bool hovered);
        void SetPreviewCanvasTransform(uint32_t canvasWidth, uint32_t canvasHeight, const glm::vec2 &pan, float zoom);
        void SetPreviewInteractionEnabled(bool enabled);
        void ProcessPreviewMouseWheel(float wheelX, float wheelY);
        const Ref<WidgetRenderer> &GetWidgetRenderer() const { return m_WidgetRenderer; }

        void Render(ICamera *camera, FrameContext *frameContext, const Ref<RenderTarget> &sceneRT, const Ref<RenderTarget> &uiRT, const Ref<RenderTarget> &compositeRT);

        virtual Ref<Texture> GetEnvironmentMapColorTexture() override;

    private:
        struct PreviewFrameUniforms
        {
            ConstantBuffer cameraBuffer{ sizeof(CameraBufferData), true, 16, "[AssetPreview] Camera Buffer" };
            ConstantBuffer sceneBuffer{ sizeof(Scene_GPUData), true, 16, "[AssetPreview] Scene Buffer" };
            ConstantBuffer csmBuffer{ sizeof(CSM_GPUData), true, 16, "[AssetPreview] CSM Buffer" };
            ConstantBuffer pointLightBuffer{ sizeof(PointLightBufferData), true, 16, "[AssetPreview] PointLight Buffer" };
            ConstantBuffer spotLightBuffer{ sizeof(SpotLightBufferData), true, 16, "[AssetPreview] SpotLight Buffer" };
            ConstantBuffer giBuffer{ sizeof(GI_GPUData), true, 16, "[AssetPreview] GI Buffer" };
            ReflectionProbeBuffer reflectionProbeBuffer;
            ConstantBuffer compositePostProcessBuffer{ sizeof(CompositePostProcess_GPUData), true, 16, "[AssetPreview] Composite PostProcess Buffer" };
            Ref<BindingSet> staticMeshBindingSet;
            Ref<BindingSet> animatedBindingSet;

            ~PreviewFrameUniforms()
            {
                reflectionProbeBuffer.Shutdown();
            }
        };

        void SyncRuntimeMaterialFromSource();
        PreviewFrameUniforms *EnsureFrameUniforms(FrameContext *frameContext);

        void DrawEnvironment(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, PreviewFrameUniforms &uniforms);
        void DrawPreviewStaticMesh(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, FrameContext *frameContext, PreviewFrameUniforms &uniforms);
        void DrawPreviewSkeletalMesh(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, FrameContext *frameContext, PreviewFrameUniforms &uniforms);

        template<typename MeshT>
        void PreparePreviewMeshBuffers(const Ref<MeshT> &mesh, nri::CommandBuffer *cmd);

        template<typename MeshT>
        void DrawPreviewMeshImpl(const Ref<MeshT> &mesh, nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt,
            FrameContext *frameContext, PreviewFrameUniforms &uniforms,
            const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshBindingLayout,
            std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &opaqueCache,
            std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &transparentCache,
            std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &wireframeCache,
            const glm::mat4 &rootTransform = glm::mat4(1.0f));

        void CompositePass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, Ref<Texture> sceneTexture, Ref<Texture> uiTexture, Ref<Texture> gizmoTexture, ConstantBuffer &postProcessBuffer);

    private:
        Ref<SkeletalMesh> m_PreviewSkeletalMesh;
        Ref<StaticMesh>   m_PreviewStaticMesh;
        std::vector<PreviewMeshItem> m_PreviewPrefabMeshes;

        Ref<WidgetCanvas>   m_PreviewWidget;
        Ref<WidgetRenderer> m_WidgetRenderer;
        Ref<Material>       m_SourceMaterial;
        Ref<Material>       m_RuntimeMaterial;

        Ref<Environment>    m_Environment;
        Ref<RenderTarget>   m_GizmoRT;
        static Ref<Texture> m_DefaultEnvTexture;
        AssetHandle         m_EnvTexHandle = AssetHandle(0);

        BindingLayoutDesc m_CompositeBindingLayout;

        // Keyed by FramebufferKey (attachment formats/samples) instead of raw RenderTarget* pointers
        // so resizes and rotating shared surfaces never leak PSOs, rebuild unnecessarily, or alias freed addresses.
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticGeometryPipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticTransparentPipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticWireframePipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_SkeletalGeometryPipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_SkeletalTransparentPipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_SkeletalWireframePipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_EnvironmentPipelineCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_CompositePipelineCache;

        // Per-renderer composite binding set keyed by strong texture ownership so resized/destroyed
        // SRV descriptors can never alias stale entries in the global BindingCache.
        Ref<Texture> m_CachedCompSceneTex;
        Ref<Texture> m_CachedCompUITex;
        Ref<Texture> m_CachedCompGizmoTex;
        nri::Descriptor *m_CachedCompPostProcessDesc = nullptr;
        Ref<BindingSet> m_CachedCompositeBindingSet;
        std::array<Ref<BindingSet>, 6> m_RetiredCompositeBindingSets;
        uint32_t m_RetiredCompositeSlot = 0;

        std::vector<glm::mat4> m_BoneTransforms;
        int32_t  m_PreviewForcedLOD         = -1;
        bool     m_PreviewWireframe         = false;
        uint32_t m_LastPreviewLOD           = 0;
        float    m_LastPreviewScreenSize    = 1.0f;
        uint32_t m_LastPreviewTriangleCount = 0;
        uint32_t m_LastPreviewVertexCount   = 0;
        uint32_t m_PreviewMouseX       = 0;
        uint32_t m_PreviewMouseY       = 0;
        bool     m_PreviewMouseHovered = false;
        uint32_t m_PreviewCanvasWidth  = 0;
        uint32_t m_PreviewCanvasHeight = 0;
        glm::vec2 m_PreviewPan         = { 0.0f, 0.0f };
        float    m_PreviewZoom         = 1.0f;
        bool     m_UseEnvironment                  = false;
        bool     m_EnvTextureInvalidating          = false;
        bool     m_EnvironmentTextureLoadAttempted = false;
        Scene_GPUData m_SceneGPUData;

        std::unordered_map<FrameContext *, Ref<PreviewFrameUniforms>> m_FrameUniforms;
    };
}
#endif
