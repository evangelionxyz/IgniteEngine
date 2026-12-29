// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_MESH_HPP
#define IGN_MESH_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/buffers/vertex_buffer.hpp"
#include "ignite/graphics/buffers/index_buffer.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/math/aabb.hpp"
#include "ignite/graphics/vertex_data.hpp"
#include "material.hpp"
#include "mesh_optimizer.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <tinygltf.h>
#include <unordered_map>

namespace fbxsdk
{
    class FbxNode;
    class FbxScene;
    class FbxMesh;
    class FbxAMatrix;
    class FbxSurfaceMaterial;
}

namespace ignite
{
    class StaticMeshInstance;
    class SkeletalMeshInstance;

    // Create a mapping between MeshVertex types and their corresponding MeshInstance types
    template<MeshVertex VertexType_T>
    struct MeshInstanceTraits;

    // Specializations for each MeshVertex type
    template<>
    struct MeshInstanceTraits<VertexMeshStatic>
    {
        using Type = StaticMeshInstance;
    };

    template<>
    struct MeshInstanceTraits<VertexMeshAnim>
    {
        using Type = SkeletalMeshInstance;
    };

    // Helper alias template to get the corresponding MeshInstance type for a given MeshVertex type
    template<MeshVertex VertexType_T>
    using MeshInstanceFor = typename MeshInstanceTraits<VertexType_T>::Type;

    class Scene;
    class Shader;
    class Skeleton;
    class Environment;
    class SkeletalMeshInstance;
    class GraphicsPipeline;
    class SkeletalAnimation;
    class AssetManager;

    // scene graph structures
    struct MeshMaterialTextureMap
    {
        int textureIndex = -1;
        std::string name;
        Ref<Texture> texture;
    };

    struct IGN_API MeshImportOptions
    {
        float importScale = 1.0f;
        glm::vec3 importTranslation = glm::vec3(0.0f);
        glm::vec3 importRotationDegrees = glm::vec3(0.0f);
        bool convertSceneUnits = true;
        bool flipUVs = false;
        bool importVertexColors = true;
        bool computeNormalsIfMissing = true;
        bool computeTangents = true;
        bool combineMeshes = false;
        bool generatePrefab = true;
        bool importMaterials = true;
        bool importTextures = true;
        bool bakeNodeTransforms = true;
        float animationSampleRate = 30.0f;
        bool importAllAnimations = true;
        std::vector<int> selectedAnimationIndices;
        bool optimizeMesh = true;
        bool generateLODs = true;
        uint32_t lodCount = 4;
        bool buildVirtualGeometry = true;
        bool generateSurfaceCacheCards = false;
        bool generateMeshSDF = false;
        uint32_t meshSDFResolution = 32;
    };

    struct IGN_API MeshAnimationClipInfo
    {
        std::string name;
        float durationSeconds = 0.0f;
        float sampleRate = 30.0f;
        int channelCount = 0;
    };

    struct IGN_API MeshNodeSummary
    {
        std::string name;
        int parentIndex = -1;
        int primitiveCount = 0;
        bool hasSkinnedPrimitives = false;
    };

    struct IGN_API MeshAssetInspection
    {
        bool valid = false;
        std::string errorMessage;
        std::string sourceFormat;
        bool isSkinned = false;
        bool hasSkeleton = false;
        int nodeCount = 0;
        int meshCount = 0;
        int submeshCount = 0;
        int materialCount = 0;
        int textureCount = 0;
        int boneCount = 0;
        std::vector<MeshNodeSummary> nodes;
        std::vector<std::string> submeshNames;
        std::vector<std::string> materialNames;
        std::vector<MeshAnimationClipInfo> animations;
    };

    struct IGN_API MeshHierarchyNode
    {
        std::string name;
        int parentIndex = -1;
        glm::mat4 localTransform = glm::mat4(1.0f);
        int meshInstanceIndex = -1;
    };

    template<MeshVertex VertexType_T>
    struct IGN_API MeshNode
    {
        int parent = -1;
        std::string name;
        std::vector<int> children;
        glm::mat4 local = glm::mat4(1.0f);
        glm::mat4 global = glm::mat4(1.0f);
        std::vector<Ref<MeshInstanceFor<VertexType_T>>> meshes;
    };

    template<MeshVertex VertexType_T>
        struct IGN_API MeshScene
    {
        MeshScene() = default;

        std::vector<MeshNode<VertexType_T>> nodes;
        std::vector<int> roots;
        std::vector<Ref<MeshInstanceFor<VertexType_T>>> flatMeshes;
        std::vector<Ref<Material>> materials;

        std::vector<std::array<MeshMaterialTextureMap, 5>> materialTextureMap;

        // Mesh to Material
        std::unordered_map<int, int> materialMap;

        Ref<Skeleton> skeleton;
        std::vector<Ref<SkeletalAnimation>> animations;
    };

    // Primitive Mesh
    template<MeshVertex VertexType_T>
    struct IGN_API MeshPrimitive
    {
        MeshPrimitive() = default;
        ~MeshPrimitive()
        {
            // Clear GPU buffers
            vertexBuffer.reset();
            indexBuffer.reset();
            lods.clear();
            vgeomRange = {};
            virtualGeometry = {};

            // Clear CPU data
            vertices.clear();
            indices.clear();
        }

        MeshPrimitive(const std::vector<VertexType_T> &vertices, const std::vector<uint32_t> &indices)
            : vertices(vertices), indices(indices)
        {
        }

        Ref<VertexBuffer> vertexBuffer;
        Ref<IndexBuffer> indexBuffer;

        std::vector<VertexType_T> vertices;
        std::vector<uint32_t> indices;
        std::vector<MeshLODLevel> lods;

        VirtualGeometryData virtualGeometry;
        VirtualGeometryRange vgeomRange;

        static Ref<MeshPrimitive> Create(const std::vector<VertexType_T> &vertices, const std::vector<uint32_t> &indices)
        {
            return CreateRef<MeshPrimitive>(vertices, indices);
        }

        uint32_t GetLODCount() const
        {
            return 1u + static_cast<uint32_t>(lods.size());
        }

        Ref<IndexBuffer> GetLODIndexBuffer(uint32_t lod) const
        {
            if (lod == 0u || lods.empty())
                return indexBuffer;
            const uint32_t extraIdx = std::min(lod - 1u, static_cast<uint32_t>(lods.size() - 1u));
            return lods[extraIdx].indexBuffer ? lods[extraIdx].indexBuffer : indexBuffer;
        }

        const std::vector<uint32_t> &GetLODIndices(uint32_t lod) const
        {
            if (lod == 0u || lods.empty())
                return indices;
            const uint32_t extraIdx = std::min(lod - 1u, static_cast<uint32_t>(lods.size() - 1u));
            return !lods[extraIdx].indices.empty() ? lods[extraIdx].indices : indices;
        }

        uint32_t GetLODTriangleCount(uint32_t lod) const
        {
            const auto &idx = GetLODIndices(lod);
            return static_cast<uint32_t>(idx.size() / 3u);
        }

        void WriteBuffer(nri::CommandBuffer *cmd = nullptr)
        {
            if (vertices.empty() || indices.empty())
            {
                LOG_ASSERT(false, "[MeshPrimitive] Please validate buffers data");
                return;
            }

            const bool useDeviceLocal = (cmd != nullptr);
            const size_t vertexBytes = sizeof(VertexType_T) * vertices.size();
            const size_t indexBytes = sizeof(uint32_t) * indices.size();

            if (!vertexBuffer)
            {
                vertexBuffer = VertexBuffer::Create(vertexBytes, "Mesh Vertex Buffer", useDeviceLocal);
                vertexBuffer->SetData(cmd, vertices.data(), vertexBytes);
            }

            if (!indexBuffer)
            {
                indexBuffer = IndexBuffer::Create(indexBytes, "Mesh Index Buffer", useDeviceLocal);
                indexBuffer->SetData(cmd, indices.data(), indexBytes);
            }

            for (auto &lod : lods)
            {
                if (!lod.indices.empty() && !lod.indexBuffer)
                {
                    lod.WriteBuffer(cmd);
                }
            }
        }

        void RebuildGPUBuffers(nri::CommandBuffer *cmd = nullptr)
        {
            vertexBuffer.reset();
            indexBuffer.reset();
            for (auto &lod : lods)
            {
                lod.indexBuffer.reset();
            }

            if (!vertices.empty() && !indices.empty())
            {
                WriteBuffer(cmd);
                for (auto &lod : lods)
                {
                    lod.WriteBuffer(cmd);
                }
            }
        }

        void ClearPrimitivesData()
        {
            vertices.clear();
            indices.clear();
            for (auto &lod : lods)
            {
                lod.indices.clear();
            }
        }
    };

    class IGN_API MeshInstance
    {
    public:
        MeshInstance() = default;
        virtual ~MeshInstance();

        glm::mat4 local = glm::mat4(1.0f);
        glm::mat4 global = glm::mat4(1.0f);
        int32_t linkedJointIndex = -1;
        bool isSkinned = false;
        AABB localAABB;

        void SetName(const std::string &name) { m_Name = name; }
        void SetMaterial(const AssetHandle &assetHandle);

        const std::string &GetName() const { return m_Name; }
        const AssetHandle &GetMaterialAssetHandle() const { return m_MaterialHandle; }

    protected:
        UUID m_UUID;
        std::string m_Name;
        AssetHandle m_MaterialHandle = AssetHandle(0);
    };

    class IGN_API StaticMeshInstance : public MeshInstance
    {
    public:
        StaticMeshInstance();
        virtual ~StaticMeshInstance() override;

        StaticMeshInstance(const MeshNode<VertexMeshStatic> &node, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive);
        StaticMeshInstance(const std::string &name, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive);

        static Ref<StaticMeshInstance> Create(const MeshNode<VertexMeshStatic> &node, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive);
        static Ref<StaticMeshInstance> Create(const std::string &name, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive);

        Ref<MeshPrimitive<VertexMeshStatic>> &GetPrimitive() { return m_Primitive; }

    private:
        Ref<MeshPrimitive<VertexMeshStatic>> m_Primitive;
    };

    class IGN_API SkeletalMeshInstance : public MeshInstance
    {
    public:
        SkeletalMeshInstance();
        virtual ~SkeletalMeshInstance() override;

        SkeletalMeshInstance(const MeshNode<VertexMeshAnim> &node, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive);
        SkeletalMeshInstance(const std::string &name, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive);

        static Ref<SkeletalMeshInstance> Create(const MeshNode<VertexMeshAnim> &node, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive);
        static Ref<SkeletalMeshInstance> Create(const std::string &name, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive);

        Ref<MeshPrimitive<VertexMeshAnim>> &GetPrimitive() { return m_Primitive; }
    private:
        Ref<MeshPrimitive<VertexMeshAnim>> m_Primitive;
    };

    class IGN_API Mesh : public Asset
    {
    public:
        virtual ~Mesh() = default;

        virtual const AABB &CalculateLocalAABB() = 0;
        virtual bool ExtractMeshData(std::vector<glm::vec3> &outVertices, std::vector<uint32_t> &outIndices) const = 0;

        static AssetType GetStaticType() { return AssetType::Mesh; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }

        void SetHierarchyNodes(const std::vector<MeshHierarchyNode> &nodes) { m_HierarchyNodes = nodes; }
        const std::vector<MeshHierarchyNode> &GetHierarchyNodes() const { return m_HierarchyNodes; }

        void SetPrefabHandle(AssetHandle prefabHandle) { m_PrefabHandle = prefabHandle; }
        AssetHandle GetPrefabHandle() const { return m_PrefabHandle; }

        MeshLODSettings &GetLODSettings() { return m_LODSettings; }
        const MeshLODSettings &GetLODSettings() const { return m_LODSettings; }
        void SetLODSettings(const MeshLODSettings &settings) { m_LODSettings = settings; }

        AABB localAABB;

    protected:
        std::vector<MeshHierarchyNode> m_HierarchyNodes;
        AssetHandle m_PrefabHandle = AssetHandle(0);
        MeshLODSettings m_LODSettings = MeshLODSettings::Default();
    };

    class IGN_API StaticMesh : public Mesh
    {
    public:
        StaticMesh() = default;
        virtual ~StaticMesh() override;

        static Ref<StaticMesh> Create();
        static AssetType GetStaticType() { return AssetType::StaticMesh; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
        virtual void CollectDependencies(std::vector<AssetHandle> &outDeps) const override;
        virtual uint64_t GetEstimatedCpuBytes() const override;
        virtual uint64_t GetEstimatedGpuBytes() const override;

        const std::vector<Ref<StaticMeshInstance>> &GetMeshInstances() const { return m_MeshInstances; }
        void SetMeshInstances(const std::vector<Ref<StaticMeshInstance>> &meshInstances) { m_MeshInstances = meshInstances; }
        void AddMeshInstance(const Ref<StaticMeshInstance> &meshInstance) { m_MeshInstances.push_back(meshInstance); }

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<StaticMesh> Deserialize(const std::filesystem::path &filepath);

        virtual const AABB &CalculateLocalAABB() override;
        virtual bool ExtractMeshData(std::vector<glm::vec3> &outVertices, std::vector<uint32_t> &outIndices) const override;

        MeshOptimizerStats OptimizeMesh();
        void GenerateLODs(const MeshLODSettings *overrideSettings = nullptr);
        void ClearLODs();
        bool BuildVirtualGeometry(const VirtualGeometryBuildConfig *overrideConfig = nullptr);
        void ClearVirtualGeometry();
        bool HasVirtualGeometry() const;
        uint32_t GetLODCount() const;
        uint32_t GetTotalVertexCount() const;
        uint32_t GetTotalTriangleCount(uint32_t lod = 0) const;
        void InvalidateGPUBuffers();

        // Surface Cache GI metadata & lazy bindless 3D SDF texture
        const std::vector<MeshCardLocalDesc> &GetSurfaceCacheCards() const { return m_SurfaceCacheCards; }
        void SetSurfaceCacheCards(std::vector<MeshCardLocalDesc> cards) { m_SurfaceCacheCards = std::move(cards); }
        const MeshSDFData &GetMeshSDF() const { return m_MeshSDF; }
        MeshSDFData &GetMeshSDFMutable() { return m_MeshSDF; }
        void SetMeshSDF(MeshSDFData sdf) { m_MeshSDF = std::move(sdf); }
        bool HasSurfaceCacheData() const { return !m_SurfaceCacheCards.empty() || m_MeshSDF.IsValid(); }
        bool BakeSurfaceCacheData(uint32_t sdfResolution = 32);
        Ref<Texture> EnsureMeshSDFTexture();
    private:
        std::vector<Ref<StaticMeshInstance>> m_MeshInstances;
        std::vector<MeshCardLocalDesc> m_SurfaceCacheCards;
        MeshSDFData m_MeshSDF;
    };

    class IGN_API SkeletalMesh : public Mesh
    {
    public:
        SkeletalMesh() = default;
        virtual ~SkeletalMesh() override;

        static Ref<SkeletalMesh> Create();
        static AssetType GetStaticType() { return AssetType::SkeletalMesh; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
        virtual void CollectDependencies(std::vector<AssetHandle> &outDeps) const override;
        virtual uint64_t GetEstimatedCpuBytes() const override;
        virtual uint64_t GetEstimatedGpuBytes() const override;

        const std::vector<Ref<SkeletalMeshInstance>> &GetMeshInstances() const { return m_MeshInstances; }
        void SetMeshInstances(const std::vector<Ref<SkeletalMeshInstance>> &meshInstances) { m_MeshInstances = meshInstances; }
        void AddMeshInstance(const Ref<SkeletalMeshInstance> &meshInstance) { m_MeshInstances.push_back(meshInstance); }

        void SetSkeleton(AssetHandle skeletonHandle);
        AssetHandle GetSkeletonHandle() const { return m_SkeletonHandle; }

        void SetAnimator(AssetHandle animatorHandle);
        AssetHandle GetAnimatorHandle() const { return m_AnimatorHandle; }

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<SkeletalMesh> Deserialize(const std::filesystem::path &filepath);

        virtual const AABB &CalculateLocalAABB() override;
        virtual bool ExtractMeshData(std::vector<glm::vec3> &outVertices, std::vector<uint32_t> &outIndices) const override;

        MeshOptimizerStats OptimizeMesh();
        void GenerateLODs(const MeshLODSettings *overrideSettings = nullptr);
        void ClearLODs();
        bool BuildVirtualGeometry(const VirtualGeometryBuildConfig *overrideConfig = nullptr);
        void ClearVirtualGeometry();
        bool HasVirtualGeometry() const;
        uint32_t GetLODCount() const;
        uint32_t GetTotalVertexCount() const;
        uint32_t GetTotalTriangleCount(uint32_t lod = 0) const;
        void InvalidateGPUBuffers();
    private:
        AssetHandle m_AnimatorHandle = AssetHandle(0);
        AssetHandle m_SkeletonHandle = AssetHandle(0);
        std::vector<Ref<SkeletalMeshInstance>> m_MeshInstances;
    };

    // ==== LOADERS ====

    class IGN_API GLTFMeshLoader
    {
    public:
        struct LoadedGltfTexture
        {
            std::string name;
            Ref<Texture> texture;
            bool isEmbedded = false;
        };

        static Ref<Material> LoadMaterial(const tinygltf::Primitive& primitive, const std::vector<tinygltf::Material>& materials,
            const std::vector<LoadedGltfTexture> &loadedTextures, std::array<MeshMaterialTextureMap, 5> &textureMap,
            const std::vector<nri::SamplerDesc> &loadedSamplers, int *materialIndex, const std::string &meshStem = "Mesh");

        template<MeshVertex VertexType_T>
        static void LoadVertexData(std::vector<VertexType_T>& vertices, const tinygltf::Primitive& primitive, const tinygltf::Model& model, const MeshImportOptions &options = {}, bool *outHasNormals = nullptr, bool *outHasTangents = nullptr);

        static void LoadIndicesData(std::vector<uint32_t>& indices, const tinygltf::Primitive& primitive, const tinygltf::Model& model);

        // Generic loader
        template<MeshVertex VertexType_T>
        static void LoadSceneGraph(const std::string& filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, const MeshImportOptions &options = {});

        static MeshAssetInspection InspectFile(const std::string &filename);

    private:
        static std::vector<LoadedGltfTexture> LoadTextures(const tinygltf::Model& model, const std::filesystem::path &baseDir = {});
        static std::vector<nri::SamplerDesc> GetSamplers(const tinygltf::Model& model);
        static const unsigned char* GetBufferData(const tinygltf::Model& model, const tinygltf::Accessor& accessor);
    };

    class IGN_API FBXMeshLoader
    {
    public:
        using JointMap = std::unordered_map<std::string, fbxsdk::FbxNode *>;
        using JointIdxMap = std::unordered_map<std::string, int32_t>;

        struct JointLoader
        {
            JointMap jointNodes;
            JointIdxMap jointNameToIndex;
        };

        struct MaterialLoader
        {
            std::vector<Ref<Texture>> loadedTextures;
            std::unordered_map<fbxsdk::FbxSurfaceMaterial *, int> materialIndices;
            std::unordered_map<std::string, int> textureLookup;
        };

        struct FBXBoneInfluence
        {
            std::array<uint32_t, VERTEX_MAX_BONES> ids = { 0, 0, 0, 0 };
            std::array<float, VERTEX_MAX_BONES> weights = { 0.0f, 0.0f, 0.0f, 0.0f };
        };

        // Generic loader
        template<MeshVertex VertexType_T>
        static void LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, bool importSkeletonAndAnimations = true, const MeshImportOptions &options = {});

        static MeshAssetInspection InspectFile(const std::string &filename, AssetManager *assetManager);

        static void LoadSkeletonOnly(const std::string &filename, Ref<Skeleton> &skeleton, AssetManager *assetManager, const MeshImportOptions &options = {});
        static void LoadAnimationsOnly(const std::string &filename, Ref<Skeleton> skeleton, std::vector<Ref<SkeletalAnimation>> &outAnimations, AssetManager *assetManager, const MeshImportOptions &options = {});

        template<MeshVertex VertexType_T>
        static void BuildNode(fbxsdk::FbxNode *node, fbxsdk::FbxScene *fbxScene, MeshScene<VertexType_T> &outscene, MaterialLoader &materialLoader, JointLoader &jointLoader, const std::filesystem::path &sourceDir, const std::string &meshStem, int parentIdx, const glm::mat4 &parentGlobal, float scaleFactor, bool importSkinningData = true, const MeshImportOptions &options = {});

        static Ref<Skeleton> LoadSkeleton(fbxsdk::FbxScene *fbxScene, JointLoader &outJointResult, float scaleFactor);
        static void LoadAnimations(fbxsdk::FbxScene *fbxScene, const Ref<Skeleton> &skeleton, JointMap &jointNodes, std::vector<Ref<SkeletalAnimation>> &outAnimations, float scaleFactor, const MeshImportOptions &options = {}, const std::string &sourceStem = "");

    private:
        static void SkeletonBuildHierarchy(fbxsdk::FbxNode *node, const Ref<Skeleton> &skeleton, JointLoader &outJointResult, float scaleFactor);
        static int32_t SkeletonFindOrAddJoint(fbxsdk::FbxNode *jointNode, const Ref<Skeleton> &skeleton, JointLoader &outJointResult, float scaleFactor);

        static void ExtractBonesAndWeights(fbxsdk::FbxMesh *fbxMesh, const MeshNode<VertexMeshAnim> &meshNode, std::vector<FBXBoneInfluence> &controlPointInfluence, MeshScene<VertexMeshAnim> &outScene, JointLoader &jointLoader, float scaleFactor, bool importSkinningData);
        template<MeshVertex VertexType_T>
        static void ProcessMeshGeometry(fbxsdk::FbxMesh *fbxMesh, const fbxsdk::FbxAMatrix &meshGeom, float scaleFactor, const std::vector<FBXBoneInfluence> &controlPointInfluence, bool importSkinningData, const MeshImportOptions &options, std::vector<VertexType_T> &vertices, std::vector<uint32_t> &indices);
        static void LinkUnskinnedMeshToSkeleton(fbxsdk::FbxNode *node, const MeshNode<VertexMeshAnim> &meshNode, Ref<SkeletalMeshInstance> &meshInstance, MeshScene<VertexMeshAnim> &outScene, fbxsdk::FbxScene *fbxScene);

        template<MeshVertex VertexType_T>
        static int ProcessMaterialAndTextures(fbxsdk::FbxNode *node, MeshScene<VertexType_T> &outScene, MaterialLoader &materialLoader, const std::filesystem::path &sourceDir, const std::string &meshStem, const MeshImportOptions &options);
    };

    class IGN_API MeshLoader
    {
    public:
        template<MeshVertex VertexType_T>
        static void LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, const MeshImportOptions &options = {});

        static MeshAssetInspection InspectFile(const std::string &filename, AssetManager *assetManager = nullptr);
    };
}

#endif
