// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "mesh.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/time.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/gi/mesh_card_builder.hpp"
#include "ignite/graphics/gi/mesh_sdf_baker.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#ifndef IGN_PLATFORM_ANDROID
#include <fbxsdk.h>
#endif
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

namespace ignite
{
#ifndef IGN_PLATFORM_ANDROID
    using namespace fbxsdk;
#endif

    namespace
    {
        static bool Mat4NearEqual(const glm::mat4 &a, const glm::mat4 &b, const float epsilon = 0.0001f)
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int r = 0; r < 4; ++r)
                {
                    if (fabs(a[c][r] - b[c][r]) > epsilon)
                    {
                        return false;
                    }
                }

            }
            return true;
        }

        static glm::vec3 ExtractTranslation(const glm::mat4 &m)
        {
            return { m[3][0], m[3][1], m[3][2] };
        }

        // Scales only the translation column of a matrix by the given factor.
        // Used to convert FBX-native units (e.g. cm) to engine units (m) without
        // touching the rotation or scale components.
        static glm::mat4 ScaleTranslation(const glm::mat4 &m, float s)
        {
            glm::mat4 result = m;
            result[3][0] *= s;
            result[3][1] *= s;
            result[3][2] *= s;
            return result;
        }

        static glm::mat4 BuildImportTransformMatrix(const MeshImportOptions &options)
        {
            const float uniformScale = options.importScale > 0.0f ? options.importScale : 1.0f;
            const glm::quat rotQuat(glm::radians(options.importRotationDegrees));
            return glm::translate(glm::mat4(1.0f), options.importTranslation)
                * glm::toMat4(rotQuat)
                * glm::scale(glm::mat4(1.0f), glm::vec3(uniformScale));
        }

        static glm::vec3 SafeNormalize(const glm::vec3 &v, const glm::vec3 &fallback = glm::vec3(0.0f, 1.0f, 0.0f))
        {
            const float lenSq = glm::dot(v, v);
            if (lenSq <= 1e-12f || !std::isfinite(lenSq))
            {
                return fallback;
            }
            return v * glm::inversesqrt(lenSq);
        }

        template<MeshVertex VertexType_T>
        static void ComputeNormalsIfMissingForGeometry(std::vector<VertexType_T> &vertices, const std::vector<uint32_t> &indices)
        {
            if (vertices.empty())
                return;

            std::vector<glm::vec3> accumNormals(vertices.size(), glm::vec3(0.0f));
            const size_t idxCount = indices.empty() ? vertices.size() : indices.size();
            for (size_t i = 0; i + 2 < idxCount; i += 3)
            {
                const uint32_t i0 = indices.empty() ? static_cast<uint32_t>(i) : indices[i];
                const uint32_t i1 = indices.empty() ? static_cast<uint32_t>(i + 1) : indices[i + 1];
                const uint32_t i2 = indices.empty() ? static_cast<uint32_t>(i + 2) : indices[i + 2];
                if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
                    continue;

                const glm::vec3 e1 = vertices[i1].position - vertices[i0].position;
                const glm::vec3 e2 = vertices[i2].position - vertices[i0].position;
                const glm::vec3 faceN = glm::cross(e1, e2);
                accumNormals[i0] += faceN;
                accumNormals[i1] += faceN;
                accumNormals[i2] += faceN;
            }

            for (size_t i = 0; i < vertices.size(); ++i)
            {
                vertices[i].normal = SafeNormalize(accumNormals[i], glm::vec3(0.0f, 1.0f, 0.0f));
            }
        }

        template<MeshVertex VertexType_T>
        static void ComputeTangentsForGeometry(std::vector<VertexType_T> &vertices, const std::vector<uint32_t> &indices)
        {
            if (vertices.empty())
                return;

            std::vector<glm::vec3> tan1(vertices.size(), glm::vec3(0.0f));
            std::vector<glm::vec3> tan2(vertices.size(), glm::vec3(0.0f));
            const size_t idxCount = indices.empty() ? vertices.size() : indices.size();

            for (size_t i = 0; i + 2 < idxCount; i += 3)
            {
                const uint32_t i0 = indices.empty() ? static_cast<uint32_t>(i) : indices[i];
                const uint32_t i1 = indices.empty() ? static_cast<uint32_t>(i + 1) : indices[i + 1];
                const uint32_t i2 = indices.empty() ? static_cast<uint32_t>(i + 2) : indices[i + 2];
                if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
                    continue;

                const glm::vec3 &p0 = vertices[i0].position;
                const glm::vec3 &p1 = vertices[i1].position;
                const glm::vec3 &p2 = vertices[i2].position;

                const glm::vec2 &uv0 = vertices[i0].uv;
                const glm::vec2 &uv1 = vertices[i1].uv;
                const glm::vec2 &uv2 = vertices[i2].uv;

                const glm::vec3 dp1 = p1 - p0;
                const glm::vec3 dp2 = p2 - p0;
                const glm::vec2 duv1 = uv1 - uv0;
                const glm::vec2 duv2 = uv2 - uv0;

                const float det = duv1.x * duv2.y - duv2.x * duv1.y;
                if (std::abs(det) > 1e-8f)
                {
                    const float invDet = 1.0f / det;
                    const glm::vec3 sdir = (dp1 * duv2.y - dp2 * duv1.y) * invDet;
                    const glm::vec3 tdir = (dp2 * duv1.x - dp1 * duv2.x) * invDet;

                    tan1[i0] += sdir;
                    tan1[i1] += sdir;
                    tan1[i2] += sdir;

                    tan2[i0] += tdir;
                    tan2[i1] += tdir;
                    tan2[i2] += tdir;
                }
            }

            for (size_t i = 0; i < vertices.size(); ++i)
            {
                const glm::vec3 n = SafeNormalize(vertices[i].normal, glm::vec3(0.0f, 1.0f, 0.0f));
                glm::vec3 t = tan1[i] - n * glm::dot(n, tan1[i]);
                if (glm::dot(t, t) <= 1e-10f)
                {
                    const glm::vec3 helper = (std::abs(n.x) < 0.9f) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                    t = SafeNormalize(helper - n * glm::dot(n, helper), glm::vec3(1.0f, 0.0f, 0.0f));
                    vertices[i].tangent = t;
                    vertices[i].bitangent = SafeNormalize(glm::cross(n, t), glm::vec3(0.0f, 0.0f, 1.0f));
                }
                else
                {
                    t = SafeNormalize(t, glm::vec3(1.0f, 0.0f, 0.0f));
                    const float handedness = (glm::dot(glm::cross(n, t), tan2[i]) < 0.0f) ? -1.0f : 1.0f;
                    vertices[i].tangent = t;
                    vertices[i].bitangent = SafeNormalize(glm::cross(n, t) * handedness, glm::vec3(0.0f, 0.0f, 1.0f));
                }
            }
        }

        static bool IsAnimationIndexSelected(const MeshImportOptions &options, int animIndex)
        {
            if (options.importAllAnimations)
                return true;

            return std::find(options.selectedAnimationIndices.begin(), options.selectedAnimationIndices.end(), animIndex)
                != options.selectedAnimationIndices.end();
        }

        static std::string ResolveGLTFSubmeshName(const tinygltf::Model &model, const tinygltf::Node &node,
            const tinygltf::Mesh &gltfMesh, const tinygltf::Primitive &gltfPrim,
            size_t primIndex, size_t primCount, int submeshOrdinal)
        {
            std::string primExtraName;
            if (gltfPrim.extras.IsObject() && gltfPrim.extras.Has("name"))
            {
                const tinygltf::Value &val = gltfPrim.extras.Get("name");
                if (val.IsString())
                    primExtraName = val.Get<std::string>();
            }

            std::string materialName;
            if (gltfPrim.material >= 0 && gltfPrim.material < static_cast<int>(model.materials.size()))
            {
                materialName = model.materials[gltfPrim.material].name;
            }

            std::string baseName = !node.name.empty() ? node.name : gltfMesh.name;
            if (!primExtraName.empty())
            {
                return primExtraName;
            }

            if (primCount <= 1)
            {
                if (!baseName.empty())
                    return baseName;
                if (!materialName.empty())
                    return materialName;
                return std::format("Mesh_{}", submeshOrdinal);
            }

            if (!baseName.empty() && !materialName.empty())
                return std::format("{}_{}", baseName, materialName);
            if (!baseName.empty())
                return std::format("{}_Part{}", baseName, primIndex);
            if (!materialName.empty())
                return std::format("{}_{}", materialName, primIndex);
            return std::format("Mesh_{}_Part{}", submeshOrdinal, primIndex);
        }

        static std::string ToLowerCopy(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        }

        static std::string SanitizeFilenameComponent(std::string value, const std::string &fallback)
        {
            for (char &ch : value)
            {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 32 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|')
                {
                    ch = '_';
                }
            }

            const size_t first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
            {
                return fallback;
            }
            const size_t last = value.find_last_not_of(" \t\r\n");
            value = value.substr(first, last - first + 1);
            return value.empty() ? fallback : value;
        }

        static std::filesystem::path PreferSiblingDDS(const std::filesystem::path &path)
        {
            if (path.empty())
                return {};
            if (ToLowerCopy(path.extension().string()) == ".dds")
                return path;
            std::filesystem::path ddsPath = path;
            ddsPath.replace_extension(".dds");
            std::error_code ec;
            if (std::filesystem::exists(ddsPath, ec) && std::filesystem::is_regular_file(ddsPath, ec))
                return ddsPath.lexically_normal();
            return path;
        }

        static std::filesystem::path ResolveFbxTexturePath(
            const std::filesystem::path &sourceDir,
            const char *rawFileName,
            const char *rawRelativeFileName)
        {
            std::error_code ec;
            auto tryCandidate = [&ec](const std::filesystem::path &candidate) -> std::filesystem::path
            {
                if (candidate.empty())
                {
                    return {};
                }
                const std::filesystem::path normalized = candidate.lexically_normal();
                if (std::filesystem::exists(normalized, ec) && std::filesystem::is_regular_file(normalized, ec))
                {
                    return PreferSiblingDDS(normalized);
                }
                std::filesystem::path ddsCandidate = normalized;
                ddsCandidate.replace_extension(".dds");
                if (ddsCandidate != normalized && std::filesystem::exists(ddsCandidate, ec) && std::filesystem::is_regular_file(ddsCandidate, ec))
                {
                    return ddsCandidate;
                }
                return {};
            };

            auto checkRaw = [&](const char *raw) -> std::filesystem::path
            {
                if (!raw || raw[0] == '\0')
                {
                    return {};
                }
                std::filesystem::path p(raw);
                if (p.is_relative())
                {
                    p = sourceDir / p;
                }
                return tryCandidate(p);
            };

            if (auto resolved = checkRaw(rawFileName); !resolved.empty())
            {
                return resolved;
            }
            if (auto resolved = checkRaw(rawRelativeFileName); !resolved.empty())
            {
                return resolved;
            }

            auto extractLeaf = [](const char *raw) -> std::string
            {
                if (!raw || raw[0] == '\0')
                {
                    return {};
                }
                const std::string s(raw);
                const size_t pos = s.find_last_of("/\\");
                return (pos == std::string::npos) ? s : s.substr(pos + 1);
            };

            std::string leaf = extractLeaf(rawFileName);
            if (leaf.empty())
            {
                leaf = extractLeaf(rawRelativeFileName);
            }
            if (leaf.empty())
            {
                return {};
            }

            const std::filesystem::path parentDir = sourceDir.parent_path();
            const std::array<std::filesystem::path, 8> searchCandidates =
            {
                sourceDir / leaf,
                sourceDir / "textures" / leaf,
                sourceDir / "texture" / leaf,
                sourceDir / "Textures" / leaf,
                parentDir / leaf,
                parentDir / "textures" / leaf,
                parentDir / "texture" / leaf,
                parentDir / "Textures" / leaf
            };

            for (const auto &candidate : searchCandidates)
            {
                if (auto resolved = tryCandidate(candidate); !resolved.empty())
                {
                    return resolved;
                }
            }

            return {};
        }

        static std::string BuildScopedAnimationName(
            const std::string &fileStem,
            const std::string &rawAnimName,
            const std::string &fallbackAnimName)
        {
            const std::string cleanStem = SanitizeFilenameComponent(fileStem, "");
            const std::string cleanAnim = SanitizeFilenameComponent(rawAnimName, fallbackAnimName);
            if (cleanStem.empty())
            {
                return cleanAnim;
            }

            const std::string lowerStem = ToLowerCopy(cleanStem);
            const std::string lowerAnim = ToLowerCopy(cleanAnim);
            if (lowerAnim == lowerStem || lowerAnim.rfind(lowerStem + "_", 0) == 0)
            {
                return cleanAnim;
            }

            return std::format("{}_{}", cleanStem, cleanAnim);
        }

        static Ref<Material> CreateDefaultMaterial(const std::string &name)
        {
            Ref<Material> material = CreateRef<Material>();
            material->name = name.empty() ? "DefaultMaterial" : name;
            return material;
        }

#ifndef IGN_PLATFORM_ANDROID
        static glm::mat4 ToGlmMatrix(const FbxAMatrix &matrix)
        {
            glm::mat4 result(1.0f);
            for (int row = 0; row < 4; ++row)
            {
                for (int col = 0; col < 4; ++col)
                {
                    result[row][col] = static_cast<float>(matrix.Get(row, col));
                }
            }
            return result;
        }

        static FbxAMatrix BuildNodeGeometricMatrix(FbxNode *node)
        {
            FbxAMatrix geometric;
            geometric.SetIdentity();

            if (!node)
            {
                return geometric;
            }

            geometric.SetT(node->GetGeometricTranslation(FbxNode::eSourcePivot));
            geometric.SetR(node->GetGeometricRotation(FbxNode::eSourcePivot));
            geometric.SetS(node->GetGeometricScaling(FbxNode::eSourcePivot));

            return geometric;
        }

        static bool TryGetMaterialPropertyVec3(FbxSurfaceMaterial *material, const std::initializer_list<const char *> &propertyNames, glm::vec3 &outValue)
        {
            if (!material)
            {
                return false;
            }

            for (const char *name : propertyNames)
            {
                FbxProperty property = material->FindProperty(name);
                if (!property.IsValid())
                {
                    property = material->RootProperty.Find(name);
                }

                if (!property.IsValid())
                {
                    continue;
                }

                if (property.GetPropertyDataType().GetType() == eFbxDouble3)
                {
                    const FbxDouble3 value = property.Get<FbxDouble3>();
                    outValue = glm::vec3((float)value[0], (float)value[1], (float)value[2]);
                    return true;
                }

                if (property.GetPropertyDataType().GetType() == eFbxDouble4)
                {
                    const FbxDouble4 value = property.Get<FbxDouble4>();
                    outValue = glm::vec3((float)value[0], (float)value[1], (float)value[2]);
                    return true;
                }
            }

            return false;
        }

        static bool TryGetMaterialPropertyFloat(FbxSurfaceMaterial *material, const std::initializer_list<const char *> &propertyNames, float &outValue)
        {
            if (!material)
            {
                return false;
            }

            for (const char *name : propertyNames)
            {
                FbxProperty property = material->FindProperty(name);
                if (!property.IsValid())
                {
                    property = material->RootProperty.Find(name);
                }

                if (!property.IsValid())
                {
                    continue;
                }

                const auto type = property.GetPropertyDataType().GetType();
                if (type == eFbxDouble)
                {
                    outValue = (float)property.Get<FbxDouble>();
                    return true;
                }

                if (type == eFbxFloat)
                {
                    outValue = property.Get<FbxFloat>();
                    return true;
                }
            }

            return false;
        }

        static bool TryLoadFBXTextureFromProperty(FbxSurfaceMaterial *material, const std::initializer_list<const char *> &propertyNames,
            const std::filesystem::path &sourceDir, const std::string &meshStem, const char *slotTypeName,
            FBXMeshLoader::MaterialLoader &materialLoader, MeshMaterialTextureMap &textureMap)
        {
            if (!material)
            {
                return false;
            }

            for (const char *name : propertyNames)
            {
                FbxProperty property = material->FindProperty(name);
                if (!property.IsValid())
                {
                    property = material->RootProperty.Find(name);
                }

                if (!property.IsValid())
                {
                    continue;
                }

                const int textureCount = property.GetSrcObjectCount<FbxFileTexture>();
                for (int i = 0; i < textureCount; ++i)
                {
                    FbxFileTexture *fbxTexture = property.GetSrcObject<FbxFileTexture>(i);
                    if (!fbxTexture)
                    {
                        continue;
                    }

                    const std::filesystem::path texturePath = ResolveFbxTexturePath(
                        sourceDir,
                        fbxTexture->GetFileName(),
                        fbxTexture->GetRelativeFileName());
                    if (texturePath.empty())
                    {
                        continue;
                    }

                    const std::string key = ToLowerCopy(texturePath.generic_string());
                    const std::string fallbackName = SanitizeFilenameComponent(std::format("{}_{}_texture", meshStem, slotTypeName), "Texture");
                    std::string textureName = SanitizeFilenameComponent(texturePath.stem().string(), fallbackName);
                    if (materialLoader.textureLookup.contains(key))
                    {
                        const int index = materialLoader.textureLookup.at(key);
                        textureMap = { index, textureName, materialLoader.loadedTextures[index] };
                        return true;
                    }

                    const std::string extLower = ToLowerCopy(texturePath.extension().string());
                    const bool isIxTex = (extLower == ".ixtex");
                    const bool isDDS = (extLower == ".dds");
                    const std::string slotLower = ToLowerCopy(slotTypeName ? slotTypeName : "");
                    const bool isColorSlot = (slotLower.find("base") != std::string::npos
                        || slotLower.find("albedo") != std::string::npos
                        || slotLower.find("diffuse") != std::string::npos
                        || slotLower.find("emissive") != std::string::npos);

                    TextureCreateInfo createInfo;
                    createInfo.flip = isIxTex ? false : true;
                    if (isIxTex)
                    {
                        createInfo.format = nri::Format::UNKNOWN;
                        createInfo.mipLevels = 0;
                        createInfo.keepCpuData = false;
                    }
                    else if (isDDS)
                    {
                        createInfo.format = isColorSlot ? nri::Format::RGBA8_SRGB : nri::Format::UNKNOWN;
                        createInfo.mipLevels = 0;
                        createInfo.keepCpuData = false;
                    }
                    else
                    {
                        createInfo.format = extLower == ".exr" ? nri::Format::RGBA32_SFLOAT : nri::Format::RGBA8_UNORM;
                        createInfo.mipLevels = 4;
                        createInfo.keepCpuData = true;
                    }
                    createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
                    createInfo.keepInitialState = true;
                    createInfo.deferGpuCreate = true;

                    Ref<Texture> texture = Texture::Create(texturePath, createInfo, nullptr);
                    if (!texture || texture->GetWidth() == 0 || texture->GetHeight() == 0)
                    {
                        continue;
                    }

                    if (!isIxTex)
                    {
                        texture->PrepareUploadData(4);
                    }
                    Texture::SubmitAsyncUpload(texture);

                    const int index = (int)materialLoader.loadedTextures.size();
                    materialLoader.loadedTextures.push_back(texture);
                    materialLoader.textureLookup[key] = index;
                    textureMap = { index, textureName, texture };
                    return true;
                }
            }

            return false;
        }

        static Ref<Material> CreateMaterialFromFBX(FbxSurfaceMaterial *fbxMaterial)
        {
            if (!fbxMaterial)
            {
                return CreateDefaultMaterial("DefaultMaterial");
            }

            Ref<Material> material = CreateRef<Material>();
            material->name = fbxMaterial->GetName();
			LOG_ASSERT(!material->name.empty(), "FBX material has no name, using default name instead");

            glm::vec3 diffuse(1.0f);
            if (TryGetMaterialPropertyVec3(fbxMaterial, { "DiffuseColor", "Diffuse", "BaseColor" }, diffuse))
            {
                material->gpuData.baseColorFactor = glm::vec4(diffuse, 1.0f);
            }

            // Load transparency/opacity if available
            float opacity = 1.0f;
            if (TryGetMaterialPropertyFloat(fbxMaterial, { "Opacity" }, opacity))
            {
                material->gpuData.baseColorFactor.a = opacity;
            }
            else
            {
                float transparencyFactor = 0.0f;
                if (TryGetMaterialPropertyFloat(fbxMaterial, { "TransparencyFactor" }, transparencyFactor))
                {
                    material->gpuData.baseColorFactor.a = 1.0f - transparencyFactor;
                }
            }

            glm::vec3 emissive(0.0f);
            if (TryGetMaterialPropertyVec3(fbxMaterial, { "EmissiveColor", "Emissive" }, emissive))
            {
                material->gpuData.emissiveFactor = glm::vec4(emissive, 1.0f);
            }

            float shininess = 0.0f;
            if (TryGetMaterialPropertyFloat(fbxMaterial, { "Shininess", "SpecularExponent" }, shininess))
            {
                material->gpuData.roughnessFactor = glm::clamp(1.0f - shininess / 100.0f, 0.0f, 1.0f);
            }
            else
            {
                material->gpuData.roughnessFactor = 1.0f;
            }

            if (material->gpuData.baseColorFactor.a < 1.0f)
            {
                material->SetType(MaterialType::Transparent);
            }
            else
            {
                material->SetType(MaterialType::Opaque);
            }

            return material;
        }
#endif

        // Helper to build mat4 from glTF node TRS
        static glm::mat4 BuildNodeLocalMatrix(const tinygltf::Node &node)
        {
            if (!node.matrix.empty())
            {
                // glTF supplies 16 values column-major. Construct manually.
                return glm::mat4((float)node.matrix[0], (float)node.matrix[1], (float)node.matrix[2], (float)node.matrix[3],
                    (float)node.matrix[4], (float)node.matrix[5], (float)node.matrix[6], (float)node.matrix[7],
                    (float)node.matrix[8], (float)node.matrix[9], (float)node.matrix[10], (float)node.matrix[11],
                    (float)node.matrix[12], (float)node.matrix[13], (float)node.matrix[14], (float)node.matrix[15]);
            }

            glm::vec3 translation(0.0f);
            glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            glm::vec3 scale(1.0f);

            if (!node.translation.empty())
            {
                translation = glm::vec3(node.translation[0], node.translation[1], node.translation[2]);
            }

            if (!node.rotation.empty())
            {
                rotation = glm::quat((float)node.rotation[3], (float)node.rotation[0], (float)node.rotation[1], (float)node.rotation[2]);
            }

            if (!node.scale.empty())
            {
                scale = glm::vec3(node.scale[0], node.scale[1], node.scale[2]);
            }

            return glm::translate(glm::mat4(1.0f), translation) * glm::toMat4(rotation) * glm::scale(glm::mat4(1.0f), scale);
        }
    }

    // ===================================
    // Mesh Instance
    // ===================================
    MeshInstance::~MeshInstance()
    {
    }

    void MeshInstance::SetMaterial(const AssetHandle &assetHandle)
    {
        m_MaterialHandle = assetHandle;
    }

    // ===================================
    // Static Mesh Instance
    // ===================================
    StaticMeshInstance::StaticMeshInstance(const MeshNode<VertexMeshStatic> &node, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive)
        : StaticMeshInstance(node.name, primitive)
    {
    }

    StaticMeshInstance::StaticMeshInstance(const std::string &name, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive)
    {
        m_Name = name;
        m_Primitive = primitive;

        if (primitive && !primitive->vertices.empty())
        {
            localAABB.min = primitive->vertices[0].position;
            localAABB.max = primitive->vertices[0].position;
            for (const auto &v : primitive->vertices)
            {
                localAABB.min = glm::min(localAABB.min, v.position);
                localAABB.max = glm::max(localAABB.max, v.position);
            }
        }
    }

    StaticMeshInstance::StaticMeshInstance()
    {
        m_Primitive = CreateRef<MeshPrimitive<VertexMeshStatic>>();
    }

    StaticMeshInstance::~StaticMeshInstance()
    {
        m_Primitive.reset();
    }

    Ref<StaticMeshInstance> StaticMeshInstance::Create(const MeshNode<VertexMeshStatic> &node, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive)
    {
        return CreateRef<StaticMeshInstance>(node, primitive);
    }

    Ref<StaticMeshInstance> StaticMeshInstance::Create(const std::string &name, const Ref<MeshPrimitive<VertexMeshStatic>> &primitive)
    {
        return CreateRef<StaticMeshInstance>(name, primitive);
    }

    // ===================================
    // Skeletal Mesh Instance
    // ===================================
	SkeletalMeshInstance::SkeletalMeshInstance(const MeshNode<VertexMeshAnim> &node, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive)
		: SkeletalMeshInstance(node.name, primitive)
	{
	}

    SkeletalMeshInstance::SkeletalMeshInstance(const std::string &name, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive)
    {
        m_Name = name;
		m_Primitive = primitive;

        if (primitive && !primitive->vertices.empty())
        {
            localAABB.min = primitive->vertices[0].position;
            localAABB.max = primitive->vertices[0].position;
            for (const auto &v : primitive->vertices)
            {
                localAABB.min = glm::min(localAABB.min, v.position);
                localAABB.max = glm::max(localAABB.max, v.position);
            }
        }
    }

    SkeletalMeshInstance::SkeletalMeshInstance()
    {
        m_Primitive = CreateRef<MeshPrimitive<VertexMeshAnim>>();
    }

    SkeletalMeshInstance::~SkeletalMeshInstance()
    {
        m_Primitive.reset();
    }

    Ref<SkeletalMeshInstance> SkeletalMeshInstance::Create(const std::string &name, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive)
    {
        return CreateRef<SkeletalMeshInstance>(name, primitive);
    }

    Ref<SkeletalMeshInstance> SkeletalMeshInstance::Create(const MeshNode<VertexMeshAnim> &node, const Ref<MeshPrimitive<VertexMeshAnim>> &primitive)
    {
        return CreateRef<SkeletalMeshInstance>(node, primitive);
    }


    // ===================================
    // Static Mesh
    // ===================================
    Ref<StaticMesh> StaticMesh::Create()
    {
        return CreateRef<StaticMesh>();
    }

    StaticMesh::~StaticMesh()
    {
        m_MeshSDF.gpuTexture.reset();
        m_MeshInstances.clear();
    }

    void StaticMesh::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        for (const auto &instance : m_MeshInstances)
        {
            if (instance)
            {
                const AssetHandle matHandle = instance->GetMaterialAssetHandle();
                if (matHandle != AssetHandle(0))
                    outDeps.push_back(matHandle);
            }
        }
    }

    uint64_t StaticMesh::GetEstimatedCpuBytes() const
    {
        uint64_t total = static_cast<uint64_t>(m_SurfaceCacheCards.size() * sizeof(MeshCardLocalDesc));
        total += static_cast<uint64_t>(m_MeshSDF.voxels.size() * sizeof(int8_t));
        for (const auto &instance : m_MeshInstances)
        {
            if (!instance)
                continue;
            const auto &prim = instance->GetPrimitive();
            if (!prim)
                continue;
            total += static_cast<uint64_t>(prim->vertices.size() * sizeof(VertexMeshStatic));
            total += static_cast<uint64_t>(prim->indices.size() * sizeof(uint32_t));
            for (const auto &lod : prim->lods)
            {
                total += static_cast<uint64_t>(lod.indices.size() * sizeof(uint32_t));
            }
        }
        return total;
    }

    uint64_t StaticMesh::GetEstimatedGpuBytes() const
    {
        uint64_t total = 0;
        if (m_MeshSDF.gpuTexture)
            total += m_MeshSDF.gpuTexture->GetEstimatedGpuBytes();
        for (const auto &instance : m_MeshInstances)
        {
            if (!instance)
                continue;
            const auto &prim = instance->GetPrimitive();
            if (!prim)
                continue;
            if (prim->vertexBuffer)
                total += static_cast<uint64_t>(prim->vertexBuffer->GetByteSize());
            if (prim->indexBuffer)
                total += static_cast<uint64_t>(prim->indexBuffer->GetByteSize());
            for (const auto &lod : prim->lods)
            {
                if (lod.indexBuffer)
                    total += static_cast<uint64_t>(lod.indexBuffer->GetByteSize());
            }
        }
        return total;
    }

    bool StaticMesh::Serialize(const std::filesystem::path &filepath)
    {
        BinarySerializer::SerializeMesh<StaticMesh, VertexMeshStatic>(this, filepath);
        SetDirtyFlag(false);
        return true;
    }

    Ref<StaticMesh> StaticMesh::Deserialize(const std::filesystem::path &filepath)
    {
        return BinarySerializer::DeserializeMesh<StaticMesh, VertexMeshStatic>(filepath);
    }

    const AABB &StaticMesh::CalculateLocalAABB()
    {
        bool initialized = false;
        localAABB = AABB{};

        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
            {
                continue;
            }

            const bool isIdentity = Mat4NearEqual(mesh->global, glm::mat4(1.0f));
            for (const auto &vertex : prim->vertices)
            {
                const glm::vec3 pos = isIdentity ? vertex.position : glm::vec3(mesh->global * glm::vec4(vertex.position, 1.0f));
                if (!initialized)
                {
                    localAABB.min = pos;
                    localAABB.max = pos;
                    initialized = true;
                }
                else
                {
                    localAABB.min = glm::min(localAABB.min, pos);
                    localAABB.max = glm::max(localAABB.max, pos);
                }
            }
        }

        return this->localAABB;
    }

    bool StaticMesh::ExtractMeshData(std::vector<glm::vec3> &outVertices, std::vector<uint32_t> &outIndices) const
    {
        outVertices.clear();
        outIndices.clear();

        size_t totalVertices = 0;
        size_t totalIndices = 0;
        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            const auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
                continue;

            totalVertices += prim->vertices.size();
            totalIndices += prim->indices.empty() ? prim->vertices.size() : prim->indices.size();
        }

        if (totalVertices == 0 || totalIndices == 0)
            return false;

        outVertices.reserve(totalVertices);
        outIndices.reserve(totalIndices);

        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            const auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
                continue;

            const uint32_t baseVertex = static_cast<uint32_t>(outVertices.size());
            const bool isIdentity = Mat4NearEqual(mesh->global, glm::mat4(1.0f));

            for (const auto &vertex : prim->vertices)
            {
                if (isIdentity)
                {
                    outVertices.push_back(vertex.position);
                }
                else
                {
                    outVertices.push_back(glm::vec3(mesh->global * glm::vec4(vertex.position, 1.0f)));
                }
            }

            if (!prim->indices.empty())
            {
                const uint32_t vertexCount = static_cast<uint32_t>(prim->vertices.size());
                for (uint32_t idx : prim->indices)
                {
                    if (idx < vertexCount)
                    {
                        outIndices.push_back(baseVertex + idx);
                    }
                }
            }
            else
            {
                for (uint32_t i = 0; i < static_cast<uint32_t>(prim->vertices.size()); ++i)
                {
                    outIndices.push_back(baseVertex + i);
                }
            }
        }

        return !outVertices.empty() && !outIndices.empty();
    }

    template<typename MeshInstanceT>
    static MeshOptimizerStats OptimizeMeshInstances(std::vector<Ref<MeshInstanceT>> &instances)
    {
        MeshOptimizerStats totalStats;
        uint32_t optimizedCount = 0;
        for (const auto &inst : instances)
        {
            if (!inst)
                continue;
            auto &prim = inst->GetPrimitive();
            if (!prim || prim->vertices.empty() || prim->indices.empty())
                continue;

            MeshOptimizerStats s;
            if (MeshOptimizer::OptimizePrimitive(*prim, &s))
            {
                totalStats.verticesBefore += s.verticesBefore;
                totalStats.verticesAfter += s.verticesAfter;
                totalStats.trianglesBefore += s.trianglesBefore;
                totalStats.trianglesAfter += s.trianglesAfter;
                totalStats.acmrBefore += s.acmrBefore;
                totalStats.acmrAfter += s.acmrAfter;
                totalStats.atvrBefore += s.atvrBefore;
                totalStats.atvrAfter += s.atvrAfter;
                ++optimizedCount;
            }
        }
        if (optimizedCount > 0)
        {
            totalStats.acmrBefore /= static_cast<float>(optimizedCount);
            totalStats.acmrAfter /= static_cast<float>(optimizedCount);
            totalStats.atvrBefore /= static_cast<float>(optimizedCount);
            totalStats.atvrAfter /= static_cast<float>(optimizedCount);
        }
        return totalStats;
    }

    MeshOptimizerStats StaticMesh::OptimizeMesh()
    {
        const bool hadVGeom = HasVirtualGeometry();
        MeshOptimizerStats stats = OptimizeMeshInstances(m_MeshInstances);
        if (m_LODSettings.autoGenerateLODs && m_LODSettings.lodCount > 1)
        {
            GenerateLODs(&m_LODSettings);
        }
        if (hadVGeom)
        {
            BuildVirtualGeometry();
        }
        InvalidateGPUBuffers();
        return stats;
    }

    void StaticMesh::GenerateLODs(const MeshLODSettings *overrideSettings)
    {
        if (overrideSettings)
        {
            m_LODSettings = *overrideSettings;
        }
        for (const auto &inst : m_MeshInstances)
        {
            if (!inst || !inst->GetPrimitive())
                continue;
            MeshOptimizer::GenerateLODs(*inst->GetPrimitive(), m_LODSettings);
        }
        InvalidateGPUBuffers();
    }

    void StaticMesh::ClearLODs()
    {
        auto *am = AssetManager::GetInstance();
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                auto &prim = inst->GetPrimitive();
                prim->vgeomRange = {};
                if (am)
                {
                    for (auto &lod : prim->lods)
                    {
                        if (lod.indexBuffer)
                            am->DeferReleaseResource(std::move(lod.indexBuffer));
                    }
                }
                prim->lods.clear();
            }
        }
    }

    bool StaticMesh::BuildVirtualGeometry(const VirtualGeometryBuildConfig *overrideConfig)
    {
        const VirtualGeometryBuildConfig config = overrideConfig ? *overrideConfig : VirtualGeometryBuildConfig{};
        bool anyBuilt = false;
        for (const auto &inst : m_MeshInstances)
        {
            if (!inst || !inst->GetPrimitive())
                continue;
            auto &prim = inst->GetPrimitive();
            if (MeshOptimizer::BuildVirtualGeometry(*prim, prim->virtualGeometry, config))
            {
                prim->vgeomRange = {};
                anyBuilt = true;
            }
        }
        return anyBuilt;
    }

    void StaticMesh::ClearVirtualGeometry()
    {
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                auto &prim = inst->GetPrimitive();
                prim->virtualGeometry = {};
                prim->vgeomRange = {};
            }
        }
    }

    bool StaticMesh::HasVirtualGeometry() const
    {
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive() && inst->GetPrimitive()->virtualGeometry.IsValid())
                return true;
        }
        return false;
    }

    uint32_t StaticMesh::GetLODCount() const
    {
        uint32_t maxLod = 1u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                maxLod = std::max(maxLod, inst->GetPrimitive()->GetLODCount());
            }
        }
        return maxLod;
    }

    uint32_t StaticMesh::GetTotalVertexCount() const
    {
        uint32_t total = 0u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                total += static_cast<uint32_t>(inst->GetPrimitive()->vertices.size());
            }
        }
        return total;
    }

    uint32_t StaticMesh::GetTotalTriangleCount(uint32_t lod) const
    {
        uint32_t total = 0u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                total += inst->GetPrimitive()->GetLODTriangleCount(lod);
            }
        }
        return total;
    }

    void StaticMesh::InvalidateGPUBuffers()
    {
        auto *am = AssetManager::GetInstance();
        if (m_MeshSDF.gpuTexture)
        {
            if (am)
                am->DeferReleaseResource(std::move(m_MeshSDF.gpuTexture));
            m_MeshSDF.gpuTexture.reset();
        }
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                auto &prim = inst->GetPrimitive();
                prim->vgeomRange = {};
                if (am)
                {
                    if (prim->vertexBuffer) am->DeferReleaseResource(std::move(prim->vertexBuffer));
                    if (prim->indexBuffer) am->DeferReleaseResource(std::move(prim->indexBuffer));
                    for (auto &lod : prim->lods)
                    {
                        if (lod.indexBuffer) am->DeferReleaseResource(std::move(lod.indexBuffer));
                    }
                }
                else
                {
                    prim->vertexBuffer.reset();
                    prim->indexBuffer.reset();
                    for (auto &lod : prim->lods)
                    {
                        lod.indexBuffer.reset();
                    }
                }
            }
        }
    }

    bool StaticMesh::BakeSurfaceCacheData(uint32_t sdfResolution)
    {
        return MeshSDFBaker::BakeForStaticMesh(*this, sdfResolution);
    }

    Ref<Texture> StaticMesh::EnsureMeshSDFTexture()
    {
        if (m_MeshSDF.gpuTexture)
            return m_MeshSDF.gpuTexture;

        if (!m_MeshSDF.IsValid())
            return nullptr;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return nullptr;

        const uint32_t res = m_MeshSDF.header.resolution;
        TextureCreateInfo info{};
        info.width = res;
        info.height = res;
        info.depth = res;
        info.mipLevels = 1;
        info.arraySize = 1;
        info.sampleCount = 1;
        info.dimension = nri::TextureType::TEXTURE_3D;
        info.format = nri::Format::R8_SNORM;
        info.isRenderTarget = false;
        info.isUAV = false;
        info.bindless = true;
        info.forceBindless = true;
        info.samplerLinearFiltering = true;
        info.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
        info.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
        info.samplerAddressW = nri::AddressMode::CLAMP_TO_EDGE;

        Ref<Texture> tex = Texture::Create(info, "[SCGI Mesh SDF 3D]");
        if (!tex)
            return nullptr;

        const uint32_t rowPitch = res; // R8_SNORM = 1 byte per voxel
        const uint32_t slicePitch = rowPitch * res;
        if (!tex->UploadRawData(m_MeshSDF.voxels.data(), rowPitch, slicePitch, 0, 0))
            return nullptr;

        m_MeshSDF.gpuTexture = tex;
        return m_MeshSDF.gpuTexture;
    }

    // ===================================
    // Skeletal Mesh
    // ===================================
    Ref<SkeletalMesh> SkeletalMesh::Create()
    {
        return CreateRef<SkeletalMesh>();
    }

    void SkeletalMesh::SetSkeleton(AssetHandle skeletonHandle)
    {
        m_SkeletonHandle = skeletonHandle;
    }

    void SkeletalMesh::SetAnimator(AssetHandle animatorHandle)
    {
        m_AnimatorHandle = animatorHandle;
    }

    bool SkeletalMesh::Serialize(const std::filesystem::path &filepath)
    {
        BinarySerializer::SerializeMesh<SkeletalMesh, VertexMeshAnim>(this, filepath);
        SetDirtyFlag(false);
        return true;
    }

    Ref<SkeletalMesh> SkeletalMesh::Deserialize(const std::filesystem::path &filepath)
    {
        return BinarySerializer::DeserializeMesh<SkeletalMesh, VertexMeshAnim>(filepath);
    }

    const AABB &SkeletalMesh::CalculateLocalAABB()
    {
        bool initialized = false;
        localAABB = AABB{};

        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
            {
                continue;
            }

            const bool isIdentity = Mat4NearEqual(mesh->global, glm::mat4(1.0f));
            for (const auto &vertex : prim->vertices)
            {
                const glm::vec3 pos = isIdentity ? vertex.position : glm::vec3(mesh->global * glm::vec4(vertex.position, 1.0f));
                if (!initialized)
                {
                    localAABB.min = pos;
                    localAABB.max = pos;
                    initialized = true;
                }
                else
                {
                    localAABB.min = glm::min(localAABB.min, pos);
                    localAABB.max = glm::max(localAABB.max, pos);
                }
            }
        }

        return this->localAABB;
    }

    bool SkeletalMesh::ExtractMeshData(std::vector<glm::vec3> &outVertices, std::vector<uint32_t> &outIndices) const
    {
        outVertices.clear();
        outIndices.clear();

        size_t totalVertices = 0;
        size_t totalIndices = 0;
        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            const auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
                continue;

            totalVertices += prim->vertices.size();
            totalIndices += prim->indices.empty() ? prim->vertices.size() : prim->indices.size();
        }

        if (totalVertices == 0 || totalIndices == 0)
            return false;

        outVertices.reserve(totalVertices);
        outIndices.reserve(totalIndices);

        for (const auto &mesh : m_MeshInstances)
        {
            if (!mesh)
                continue;

            const auto &prim = mesh->GetPrimitive();
            if (!prim || prim->vertices.empty())
                continue;

            const uint32_t baseVertex = static_cast<uint32_t>(outVertices.size());
            const bool isIdentity = Mat4NearEqual(mesh->global, glm::mat4(1.0f));

            for (const auto &vertex : prim->vertices)
            {
                if (isIdentity)
                {
                    outVertices.push_back(vertex.position);
                }
                else
                {
                    outVertices.push_back(glm::vec3(mesh->global * glm::vec4(vertex.position, 1.0f)));
                }
            }

            if (!prim->indices.empty())
            {
                const uint32_t vertexCount = static_cast<uint32_t>(prim->vertices.size());
                for (uint32_t idx : prim->indices)
                {
                    if (idx < vertexCount)
                    {
                        outIndices.push_back(baseVertex + idx);
                    }
                }
            }
            else
            {
                for (uint32_t i = 0; i < static_cast<uint32_t>(prim->vertices.size()); ++i)
                {
                    outIndices.push_back(baseVertex + i);
                }
            }
        }

        return !outVertices.empty() && !outIndices.empty();
    }

    MeshOptimizerStats SkeletalMesh::OptimizeMesh()
    {
        MeshOptimizerStats stats = OptimizeMeshInstances(m_MeshInstances);
        if (m_LODSettings.autoGenerateLODs && m_LODSettings.lodCount > 1)
        {
            GenerateLODs(&m_LODSettings);
        }
        InvalidateGPUBuffers();
        return stats;
    }

    void SkeletalMesh::GenerateLODs(const MeshLODSettings *overrideSettings)
    {
        if (overrideSettings)
        {
            m_LODSettings = *overrideSettings;
        }
        for (const auto &inst : m_MeshInstances)
        {
            if (!inst || !inst->GetPrimitive())
                continue;
            MeshOptimizer::GenerateLODs(*inst->GetPrimitive(), m_LODSettings);
        }
        InvalidateGPUBuffers();
    }

    void SkeletalMesh::ClearLODs()
    {
        auto *am = AssetManager::GetInstance();
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                auto &prim = inst->GetPrimitive();
                prim->vgeomRange = {};
                if (am)
                {
                    for (auto &lod : prim->lods)
                    {
                        if (lod.indexBuffer)
                            am->DeferReleaseResource(std::move(lod.indexBuffer));
                    }
                }
                prim->lods.clear();
            }
        }
    }

    uint32_t SkeletalMesh::GetLODCount() const
    {
        uint32_t maxLod = 1u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                maxLod = std::max(maxLod, inst->GetPrimitive()->GetLODCount());
            }
        }
        return maxLod;
    }

    uint32_t SkeletalMesh::GetTotalVertexCount() const
    {
        uint32_t total = 0u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                total += static_cast<uint32_t>(inst->GetPrimitive()->vertices.size());
            }
        }
        return total;
    }

    uint32_t SkeletalMesh::GetTotalTriangleCount(uint32_t lod) const
    {
        uint32_t total = 0u;
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                total += inst->GetPrimitive()->GetLODTriangleCount(lod);
            }
        }
        return total;
    }

    void SkeletalMesh::InvalidateGPUBuffers()
    {
        auto *am = AssetManager::GetInstance();
        for (const auto &inst : m_MeshInstances)
        {
            if (inst && inst->GetPrimitive())
            {
                auto &prim = inst->GetPrimitive();
                prim->vgeomRange = {};
                if (am)
                {
                    if (prim->vertexBuffer) am->DeferReleaseResource(std::move(prim->vertexBuffer));
                    if (prim->indexBuffer) am->DeferReleaseResource(std::move(prim->indexBuffer));
                    for (auto &lod : prim->lods)
                    {
                        if (lod.indexBuffer) am->DeferReleaseResource(std::move(lod.indexBuffer));
                    }
                }
                else
                {
                    prim->vertexBuffer.reset();
                    prim->indexBuffer.reset();
                    for (auto &lod : prim->lods)
                    {
                        lod.indexBuffer.reset();
                    }
                }
            }
        }
    }

    SkeletalMesh::~SkeletalMesh()
    {
        m_MeshInstances.clear();
    }

    void SkeletalMesh::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        if (m_SkeletonHandle != AssetHandle(0))
            outDeps.push_back(m_SkeletonHandle);
        if (m_AnimatorHandle != AssetHandle(0))
            outDeps.push_back(m_AnimatorHandle);
        for (const auto &instance : m_MeshInstances)
        {
            if (instance)
            {
                const AssetHandle matHandle = instance->GetMaterialAssetHandle();
                if (matHandle != AssetHandle(0))
                    outDeps.push_back(matHandle);
            }
        }
    }

    uint64_t SkeletalMesh::GetEstimatedCpuBytes() const
    {
        uint64_t total = 0;
        for (const auto &instance : m_MeshInstances)
        {
            if (!instance)
                continue;
            const auto &prim = instance->GetPrimitive();
            if (!prim)
                continue;
            total += static_cast<uint64_t>(prim->vertices.size() * sizeof(VertexMeshAnim));
            total += static_cast<uint64_t>(prim->indices.size() * sizeof(uint32_t));
            for (const auto &lod : prim->lods)
            {
                total += static_cast<uint64_t>(lod.indices.size() * sizeof(uint32_t));
            }
        }
        return total;
    }

    uint64_t SkeletalMesh::GetEstimatedGpuBytes() const
    {
        uint64_t total = 0;
        for (const auto &instance : m_MeshInstances)
        {
            if (!instance)
                continue;
            const auto &prim = instance->GetPrimitive();
            if (!prim)
                continue;
            if (prim->vertexBuffer)
                total += static_cast<uint64_t>(prim->vertexBuffer->GetByteSize());
            if (prim->indexBuffer)
                total += static_cast<uint64_t>(prim->indexBuffer->GetByteSize());
            for (const auto &lod : prim->lods)
            {
                if (lod.indexBuffer)
                    total += static_cast<uint64_t>(lod.indexBuffer->GetByteSize());
            }
        }
        return total;
    }

    // ===================================
    // Mesh Loader
    // ===================================
    Ref<Material> GLTFMeshLoader::LoadMaterial(const tinygltf::Primitive &primitive, const std::vector<tinygltf::Material> &gltfMaterials,
        const std::vector<LoadedGltfTexture> &loadedTextures, std::array<MeshMaterialTextureMap, 5> &textureMap,
        const std::vector<nri::SamplerDesc> &loadedSamplers, int *materialIndex, const std::string &meshStem)
    {
        Ref<Material> material;
        *materialIndex = -1;

        if (primitive.material >= 0 && primitive.material < gltfMaterials.size())
        {
            *materialIndex = primitive.material;

            const tinygltf::Material &gltfMaterial = gltfMaterials[primitive.material];

			std::string materialName = gltfMaterial.name.empty() ? std::format("Material_{}", primitive.material) : gltfMaterial.name;
            LOG_TRACE("Loading material: {}", materialName);

            material = CreateRef<Material>();
            material->name = materialName;

            material->gpuData.baseColorFactor =
            {
                gltfMaterial.pbrMetallicRoughness.baseColorFactor[0],
                gltfMaterial.pbrMetallicRoughness.baseColorFactor[1],
                gltfMaterial.pbrMetallicRoughness.baseColorFactor[2],
                gltfMaterial.pbrMetallicRoughness.baseColorFactor.size() > 3 ? static_cast<float>(gltfMaterial.pbrMetallicRoughness.baseColorFactor[3]) : 1.0f
            };

            if (gltfMaterial.alphaMode == "BLEND")
            {
                material->SetType(MaterialType::Transparent);
            }
            else if (gltfMaterial.alphaMode == "MASK")
            {
                material->SetType(MaterialType::Masked);
            }
            else if (gltfMaterial.pbrMetallicRoughness.baseColorFactor.size() > 3 && gltfMaterial.pbrMetallicRoughness.baseColorFactor[3] < 1.0f)
            {
                material->SetType(MaterialType::Transparent);
            }
            else
            {
                material->SetType(MaterialType::Opaque);
            }

            if (gltfMaterial.doubleSided)
            {
                material->SetCullMode(nri::CullMode::NONE);
            }

            material->gpuData.emissiveFactor =
            {
                gltfMaterial.emissiveFactor[0],
                gltfMaterial.emissiveFactor[1],
                gltfMaterial.emissiveFactor[2],
                1.0f
            };

            material->gpuData.metallicFactor = static_cast<float>(gltfMaterial.pbrMetallicRoughness.metallicFactor);
            material->gpuData.roughnessFactor = static_cast<float>(gltfMaterial.pbrMetallicRoughness.roughnessFactor);
            material->gpuData.metallicChannel = 2; // glTF 2.0 metallicRoughnessTexture: B = metallic
            material->gpuData.roughnessChannel = 1; // glTF 2.0 metallicRoughnessTexture: G = roughness
            material->gpuData.occlusionStrength = static_cast<float>(gltfMaterial.occlusionTexture.strength);
            material->gpuData.alphaCutoff = static_cast<float>(gltfMaterial.alphaCutoff);
            material->gpuData.normalScale = static_cast<float>(gltfMaterial.normalTexture.scale);

            auto getExtFloat = [](const tinygltf::Value &ext, const char *key, float fallback) -> float
            {
                if (ext.IsObject() && ext.Has(key))
                {
                    const tinygltf::Value &v = ext.Get(key);
                    if (v.IsNumber())
                        return static_cast<float>(v.GetNumberAsDouble());
                }
                return fallback;
            };
            auto getExtColor3 = [](const tinygltf::Value &ext, const char *key, const glm::vec3 &fallback) -> glm::vec3
            {
                if (ext.IsObject() && ext.Has(key))
                {
                    const tinygltf::Value &arr = ext.Get(key);
                    if (arr.IsArray() && arr.ArrayLen() >= 3)
                    {
                        return {
                            static_cast<float>(arr.Get(0).GetNumberAsDouble()),
                            static_cast<float>(arr.Get(1).GetNumberAsDouble()),
                            static_cast<float>(arr.Get(2).GetNumberAsDouble())
                        };
                    }
                }
                return fallback;
            };

            const auto &exts = gltfMaterial.extensions;
            if (auto it = exts.find("KHR_materials_ior"); it != exts.end())
            {
                material->gpuData.specularIOR = std::max(1.0f, getExtFloat(it->second, "ior", material->gpuData.specularIOR));
            }
            if (auto it = exts.find("KHR_materials_specular"); it != exts.end())
            {
                material->gpuData.specularWeight = std::clamp(getExtFloat(it->second, "specularFactor", material->gpuData.specularWeight), 0.0f, 1.0f);
                const glm::vec3 specCol = getExtColor3(it->second, "specularColorFactor", glm::vec3(material->gpuData.specularColor));
                material->gpuData.specularColor = glm::vec4(specCol, 1.0f);
            }
            if (auto it = exts.find("KHR_materials_clearcoat"); it != exts.end())
            {
                material->gpuData.coatWeight = std::clamp(getExtFloat(it->second, "clearcoatFactor", 0.0f), 0.0f, 1.0f);
                material->gpuData.coatRoughness = std::clamp(getExtFloat(it->second, "clearcoatRoughnessFactor", 0.0f), 0.0f, 1.0f);
            }
            if (auto it = exts.find("KHR_materials_sheen"); it != exts.end())
            {
                const glm::vec3 sheenCol = getExtColor3(it->second, "sheenColorFactor", glm::vec3(0.0f));
                material->gpuData.fuzzColor = glm::vec4(sheenCol, 1.0f);
                material->gpuData.fuzzRoughness = std::clamp(getExtFloat(it->second, "sheenRoughnessFactor", 0.5f), 0.0f, 1.0f);
                if (sheenCol.r > 0.0f || sheenCol.g > 0.0f || sheenCol.b > 0.0f)
                {
                    material->gpuData.fuzzWeight = 1.0f;
                }
            }
            if (auto it = exts.find("KHR_materials_transmission"); it != exts.end())
            {
                material->gpuData.transmissionWeight = std::clamp(getExtFloat(it->second, "transmissionFactor", 0.0f), 0.0f, 1.0f);
            }
            if (auto it = exts.find("KHR_materials_volume"); it != exts.end())
            {
                const float attDist = getExtFloat(it->second, "attenuationDistance", 0.0f);
                material->gpuData.transmissionDepth = (attDist > 0.0f && std::isfinite(attDist)) ? attDist : 0.0f;
                const glm::vec3 attCol = getExtColor3(it->second, "attenuationColor", glm::vec3(1.0f));
                material->gpuData.transmissionColor = glm::vec4(attCol, 1.0f);
                const float thickness = getExtFloat(it->second, "thicknessFactor", 0.0f);
                if (thickness > 0.0f)
                {
                    material->gpuData.transmissionScatter = std::clamp(thickness * 0.25f, 0.0f, 1.0f);
                }
            }
            if (auto it = exts.find("KHR_materials_emissive_strength"); it != exts.end())
            {
                material->gpuData.emissionLuminance = std::max(0.0f, getExtFloat(it->second, "emissiveStrength", material->gpuData.emissionLuminance));
            }
            if (auto it = exts.find("KHR_materials_anisotropy"); it != exts.end())
            {
                material->gpuData.specularAnisotropy = std::clamp(getExtFloat(it->second, "anisotropyStrength", 0.0f), 0.0f, 1.0f);
                const float rotRad = getExtFloat(it->second, "anisotropyRotation", 0.0f);
                material->gpuData.specularRotation = rotRad / (2.0f * glm::pi<float>());
            }

            const std::string cleanStem = SanitizeFilenameComponent(meshStem, "Mesh");
            auto resolveTextureName = [&cleanStem](const LoadedGltfTexture &tex, const char *slotTypeName) -> std::string
            {
                const std::string embeddedName = SanitizeFilenameComponent(std::format("{}_{}_texture", cleanStem, slotTypeName), "Texture");
                if (tex.isEmbedded || tex.name.empty())
                {
                    return embeddedName;
                }
                return SanitizeFilenameComponent(tex.name, embeddedName);
            };

            static constexpr std::array<const char *, 5> kSlotTypeNames =
            {
                "BaseColor",
                "Emissive",
                "MetallicRoughness",
                "Normal",
                "Occlusion"
            };

            const std::array<int, 5> textureIndices =
            {
                gltfMaterial.pbrMetallicRoughness.baseColorTexture.index,
                gltfMaterial.emissiveTexture.index,
                gltfMaterial.pbrMetallicRoughness.metallicRoughnessTexture.index,
                gltfMaterial.normalTexture.index,
                gltfMaterial.occlusionTexture.index
            };

            for (size_t slot = 0; slot < textureIndices.size(); ++slot)
            {
                const int texIdx = textureIndices[slot];
                if (texIdx >= 0 && texIdx < static_cast<int>(loadedTextures.size()))
                {
                    const LoadedGltfTexture &loadedTex = loadedTextures[texIdx];
                    textureMap[slot] = { texIdx, resolveTextureName(loadedTex, kSlotTypeNames[slot]), loadedTex.texture };
                }
                else
                {
                    textureMap[slot] = { -1, "", nullptr };
                }
            }

            if (!loadedSamplers.empty())
            {
                material->SetSamplerDesc(loadedSamplers[0]);
            }
        }

        return material;
    }

    template<MeshVertex VertexType_T>
    void GLTFMeshLoader::LoadVertexData(std::vector<VertexType_T> &vertices, const tinygltf::Primitive &primitive, const tinygltf::Model &model, const MeshImportOptions &options, bool *outHasNormals, bool *outHasTangents)
    {
        if (outHasNormals) *outHasNormals = false;
        if (outHasTangents) *outHasTangents = false;

        // Get vertex positions
        glm::vec3 *positions = nullptr;
        size_t positionCount = 0;

        if (primitive.attributes.contains("POSITION"))
        {
            const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("POSITION")];
            positions = (glm::vec3 *)GetBufferData(model, accessor);
            positionCount = accessor.count;
        }

        // Get vertex normals (optional)
        glm::vec3 *normals = nullptr;
        if (primitive.attributes.contains("NORMAL"))
        {
            const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("NORMAL")];
            normals = (glm::vec3 *)GetBufferData(model, accessor);
            if (outHasNormals && normals) *outHasNormals = true;
        }

        // Get vertex tangents (optional)
        glm::vec4 *tangents = nullptr;
        if (primitive.attributes.contains("TANGENT"))
        {
            const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("TANGENT")];
            tangents = (glm::vec4 *)GetBufferData(model, accessor);
            if (outHasTangents && tangents) *outHasTangents = true;
        }

        // Get texture coordinates (optional)
        glm::vec2 *texCoords = nullptr;
        if (primitive.attributes.contains("TEXCOORD_0"))
        {
            const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("TEXCOORD_0")];
            texCoords = (glm::vec2 *)GetBufferData(model, accessor);
        }

        // Get vertex colors (optional)
        const unsigned char* colorData = nullptr;
        int colorComponentType = 0;
        int colorType = 0;
        size_t colorStride = 0;
        size_t colorCount = 0;
        if (primitive.attributes.contains("COLOR_0"))
        {
            const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("COLOR_0")];
            colorData = GetBufferData(model, accessor);
            colorComponentType = accessor.componentType;
            colorType = accessor.type;
            colorStride = accessor.ByteStride(model.bufferViews[accessor.bufferView]);
            colorCount = accessor.count;
        }

        // Get joint indices and weights for animated vertices (optional)
        const unsigned char *jointData = nullptr;
        int jointComponentType = 0;
        size_t jointStride = 0;
        size_t jointCount = 0;
        const unsigned char *weightData = nullptr;
        int weightComponentType = 0;
        size_t weightStride = 0;
        size_t weightCount = 0;
        if constexpr (AnimatedVertex<VertexType_T>)
        {
            // Get joint indices (optional)
            if (primitive.attributes.contains("JOINTS_0"))
            {
                const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("JOINTS_0")];
                jointData = GetBufferData(model, accessor);
                jointComponentType = accessor.componentType;
                jointStride = accessor.ByteStride(model.bufferViews[accessor.bufferView]);
                jointCount = accessor.count;
            }

            // Get joint weights (optional)
            if (primitive.attributes.contains("WEIGHTS_0"))
            {
                const tinygltf::Accessor &accessor = model.accessors[primitive.attributes.at("WEIGHTS_0")];
                weightData = GetBufferData(model, accessor);
                weightComponentType = accessor.componentType;
                weightStride = accessor.ByteStride(model.bufferViews[accessor.bufferView]);
                weightCount = accessor.count;
            }
        }

        // Build vertices
        vertices.reserve(positionCount);
        for (size_t i = 0; i < positionCount; ++i)
        {
            VertexType_T vertex{};
            vertex.position = positions[i];

            if (normals)
            {
                vertex.normal = normals[i];
            }

            if (tangents)
            {
                vertex.tangent = glm::vec3(tangents[i]);
                vertex.bitangent = glm::cross(vertex.normal, vertex.tangent) * tangents[i].w;
            }
            else if (normals && options.computeTangents)
            {
                // Generate safe orthonormal tangent basis when glTF omits tangents
                const glm::vec3 n = SafeNormalize(vertex.normal);
                const glm::vec3 helper = (std::abs(n.x) < 0.9f) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                vertex.tangent = SafeNormalize(helper - n * glm::dot(n, helper), glm::vec3(1.0f, 0.0f, 0.0f));
                vertex.bitangent = SafeNormalize(glm::cross(n, vertex.tangent), glm::vec3(0.0f, 0.0f, 1.0f));
            }

            if (texCoords)
            {
                vertex.uv = texCoords[i];
                if (options.flipUVs)
                {
                    vertex.uv.y = 1.0f - vertex.uv.y;
                }
            }

            // Load vertex color
            vertex.color = glm::vec4(1.0f);
            if (options.importVertexColors && colorData && i < colorCount)
            {
                const unsigned char* ptr = colorData + i * colorStride;
                if (colorType == TINYGLTF_TYPE_VEC4)
                {
                    if (colorComponentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                    {
                        vertex.color = *reinterpret_cast<const glm::vec4*>(ptr);
                    }
                    else if (colorComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        const auto b = reinterpret_cast<const uint8_t*>(ptr);
                        vertex.color = glm::vec4(b[0], b[1], b[2], b[3]) / 255.0f;
                    }
                    else if (colorComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        const auto s = reinterpret_cast<const uint16_t*>(ptr);
                        vertex.color = glm::vec4(s[0], s[1], s[2], s[3]) / 65535.0f;
                    }
                }
                else if (colorType == TINYGLTF_TYPE_VEC3)
                {
                    if (colorComponentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                    {
                        const auto v3 = reinterpret_cast<const glm::vec3*>(ptr);
                        vertex.color = glm::vec4(*v3, 1.0f);
                    }
                    else if (colorComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        const auto b = reinterpret_cast<const uint8_t*>(ptr);
                        vertex.color = glm::vec4(b[0], b[1], b[2], 255.0f) / 255.0f;
                    }
                    else if (colorComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        const auto s = reinterpret_cast<const uint16_t*>(ptr);
                        vertex.color = glm::vec4(s[0], s[1], s[2], 65535.0f) / 65535.0f;
                    }
                }
            }

            // Load joint indices and weights for animated vertices
            if constexpr (AnimatedVertex<VertexType_T>)
            {
                // Load bone IDs and weights
                if (jointData && i < jointCount)
                {
                    const unsigned char *ptr = jointData + i * jointStride;
                    if (jointComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        const auto b = reinterpret_cast<const uint8_t *>(ptr);
                        vertex.boneIDs[0] = b[0];
                        vertex.boneIDs[1] = b[1];
                        vertex.boneIDs[2] = b[2];
                        vertex.boneIDs[3] = b[3];
                    }
                    else if (jointComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        const auto s = reinterpret_cast<const uint16_t *>(ptr);
                        vertex.boneIDs[0] = s[0];
                        vertex.boneIDs[1] = s[1];
                        vertex.boneIDs[2] = s[2];
                        vertex.boneIDs[3] = s[3];
                    }
                }

                if (weightData && i < weightCount)
                {
                    const unsigned char *ptr = weightData + i * weightStride;
                    if (weightComponentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                    {
                        const auto f = reinterpret_cast<const float *>(ptr);
                        vertex.weights[0] = f[0];
                        vertex.weights[1] = f[1];
                        vertex.weights[2] = f[2];
                        vertex.weights[3] = f[3];
                    }
                    else if (weightComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        const auto b = reinterpret_cast<const uint8_t *>(ptr);
                        vertex.weights[0] = b[0] / 255.0f;
                        vertex.weights[1] = b[1] / 255.0f;
                        vertex.weights[2] = b[2] / 255.0f;
                        vertex.weights[3] = b[3] / 255.0f;
                    }
                    else if (weightComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        const auto s = reinterpret_cast<const uint16_t *>(ptr);
                        vertex.weights[0] = s[0] / 65535.0f;
                        vertex.weights[1] = s[1] / 65535.0f;
                        vertex.weights[2] = s[2] / 65535.0f;
                        vertex.weights[3] = s[3] / 65535.0f;
                    }

                    float sum = vertex.weights[0] + vertex.weights[1] + vertex.weights[2] + vertex.weights[3];
                    if (sum > 0.0f)
                    {
                        vertex.weights[0] /= sum;
                        vertex.weights[1] /= sum;
                        vertex.weights[2] /= sum;
                        vertex.weights[3] /= sum;
                    }
                }
            }

            vertices.push_back(vertex);
        }
    }

    void GLTFMeshLoader::LoadIndicesData(std::vector<uint32_t> &indices, const tinygltf::Primitive &primitive, const tinygltf::Model &model)
    {
        if (primitive.indices >= 0)
        {
            const tinygltf::Accessor &indexAccessor = model.accessors[primitive.indices];
            const unsigned char *indexData = GetBufferData(model, indexAccessor);

            LOG_INFO("Found {} indices", indexAccessor.count);

            // Handle different index types
            if (indexAccessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
            {
                const auto indexPtr = (uint16_t *)indexData;
                for (size_t i = 0; i < indexAccessor.count; ++i)
                {
                    indices.push_back(indexPtr[i]);
                }
            }
            else if (indexAccessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT)
            {
                const auto indexPtr = (uint32_t *)indexData;
                for (size_t i = 0; i < indexAccessor.count; ++i)
                {
                    indices.push_back(indexPtr[i]);
                }
            }
            else if (indexAccessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
            {
                const auto indexPtr = indexData;
                for (size_t i = 0; i < indexAccessor.count; ++i)
                {
                    indices.push_back(indexPtr[i]);
                }
            }
        }
    }

    template<MeshVertex VertexType_T>
    void GLTFMeshLoader::LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, const MeshImportOptions &options)
    {
        (void)assetManager;
        tinygltf::Model gltfModel;
        tinygltf::TinyGLTF loader;
        std::string err, warn;

        bool ok = false;
        if (ToLowerCopy(filename).ends_with(".glb")) ok = loader.LoadBinaryFromFile(&gltfModel, &err, &warn, filename);
        else ok = loader.LoadASCIIFromFile(&gltfModel, &err, &warn, filename);

        if (!ok)
        {
            LOG_ASSERT(false, "[GLTF Loader] error: {}", err);
            return;
        }

        // pre-load textures and samplers
        const std::filesystem::path filenamePath(filename);
        const std::filesystem::path baseDir = filenamePath.parent_path();
        const std::string meshStem = SanitizeFilenameComponent(filenamePath.stem().string(), "Mesh");
        const auto textures = options.importTextures ? LoadTextures(gltfModel, baseDir) : std::vector<LoadedGltfTexture>{};
        const auto samplers = options.importMaterials ? GetSamplers(gltfModel) : std::vector<nri::SamplerDesc>{};
        const glm::mat4 importTransform = BuildImportTransformMatrix(options);
        const bool hasCustomImportTransform = !Mat4NearEqual(importTransform, glm::mat4(1.0f));
        const float animSampleRate = options.animationSampleRate > 0.0f ? options.animationSampleRate : 30.0f;

        // preserve nodes
        outScene.nodes.resize(gltfModel.nodes.size());

        // build raw node relationships and local transforms
        for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
        {
            const tinygltf::Node &node = gltfModel.nodes[i];

            MeshNode<VertexType_T> &meshNode = outScene.nodes[i];
            meshNode.name = node.name.empty() ? std::format("Node_{}", i) : node.name;
            meshNode.local = BuildNodeLocalMatrix(node);
            for (int c : node.children)
            {
                if (c >= 0 && c < static_cast<int>(outScene.nodes.size()))
                {
                    meshNode.children.push_back(c);
                    outScene.nodes[c].parent = static_cast<int>(i);
                }
            }
        }

        // identify roots from default scene when available
        if (!gltfModel.scenes.empty())
        {
            int sceneIndex = gltfModel.defaultScene;
            if (sceneIndex < 0 || sceneIndex >= (int)gltfModel.scenes.size())
            {
                sceneIndex = 0;
            }

            const tinygltf::Scene &scene = gltfModel.scenes[sceneIndex];
            outScene.roots.reserve(scene.nodes.size());
            for (int nodeIndex : scene.nodes)
            {
                if (nodeIndex >= 0 && nodeIndex < (int)outScene.nodes.size())
                {
                    outScene.roots.push_back(nodeIndex);
                }
            }
        }

        // fallback for glTF assets without scene information
        if (outScene.roots.empty())
        {
            for (size_t i = 0; i < outScene.nodes.size(); ++i)
            {
                if (outScene.nodes[i].parent < 0)
                {
                    outScene.roots.push_back(static_cast<int>(i));
                }
            }
        }

        if (hasCustomImportTransform)
        {
            for (const int root : outScene.roots)
            {
                outScene.nodes[root].local = importTransform * outScene.nodes[root].local;
            }
        }

        // Compute initial global transforms for all nodes via DFS so they are available when processing meshes
        std::function<void(int, const glm::mat4 &)> computeGlobals = [&](const int nodeIndex, const glm::mat4 &parentGlobal)
        {
            MeshNode<VertexType_T> &node = outScene.nodes[nodeIndex];
            node.global = parentGlobal * node.local;
            for (const int c : node.children)
            {
                computeGlobals(c, node.global);
            }
        };

        for (const int root : outScene.roots)
        {
            computeGlobals(root, glm::mat4(1.0f));
        }

        // Load GLTF Skeleton & Animations
        int skeletonAncestorCount = 0;
        std::vector<int32_t> skinIndexToJointId;
        std::unordered_map<int, int32_t> skeletonNodeToJoint;
        std::vector<glm::mat4> rawInvBindPose;
        if constexpr (SkeletalMeshVertex<VertexType_T>)
        {
            if (!gltfModel.skins.empty())
            {
                const tinygltf::Skin &skin = gltfModel.skins[0];
                Ref<Skeleton> skeleton = CreateRef<Skeleton>();

                std::vector<glm::mat4> invBindPose;
                if (skin.inverseBindMatrices >= 0)
                {
                    const tinygltf::Accessor &accessor = gltfModel.accessors[skin.inverseBindMatrices];
                    const unsigned char *bufferData = GetBufferData(gltfModel, accessor);
                    if (bufferData)
                    {
                        invBindPose.resize(accessor.count);
                        std::memcpy(invBindPose.data(), bufferData, accessor.count * sizeof(glm::mat4));
                    }
                }

                // Collect non-joint ancestor nodes above root skin joints so armature transforms (e.g. -90X / scale 100)
                // are preserved in the skeleton hierarchy.
                std::unordered_set<int> skinJointSet(skin.joints.begin(), skin.joints.end());
                std::unordered_set<int> visitedAncestors;
                std::vector<int> ancestorNodes;
                std::function<void(int)> collectNonJointAncestors = [&](int nodeIdx)
                {
                    if (nodeIdx < 0 || visitedAncestors.contains(nodeIdx) || skinJointSet.contains(nodeIdx))
                        return;
                    visitedAncestors.insert(nodeIdx);
                    collectNonJointAncestors(outScene.nodes[nodeIdx].parent);
                    ancestorNodes.push_back(nodeIdx);
                };
                for (int jointNodeIdx : skin.joints)
                {
                    collectNonJointAncestors(outScene.nodes[jointNodeIdx].parent);
                }

                skeletonAncestorCount = static_cast<int>(ancestorNodes.size());
                std::vector<int> orderedJointNodes;
                orderedJointNodes.reserve(ancestorNodes.size() + skin.joints.size());
                orderedJointNodes.insert(orderedJointNodes.end(), ancestorNodes.begin(), ancestorNodes.end());

                // Topologically sort skin.joints so parent joints always precede children (glTF does not guarantee order).
                std::unordered_set<int> emittedSkinJoints;
                std::unordered_set<int> visitingSkinJoints;
                std::function<void(int)> emitSkinJointTopo = [&](int nodeIdx)
                {
                    if (nodeIdx < 0 || !skinJointSet.contains(nodeIdx) || emittedSkinJoints.contains(nodeIdx) || visitingSkinJoints.contains(nodeIdx))
                        return;
                    visitingSkinJoints.insert(nodeIdx);
                    const int parentIdx = outScene.nodes[nodeIdx].parent;
                    if (parentIdx >= 0 && skinJointSet.contains(parentIdx))
                    {
                        emitSkinJointTopo(parentIdx);
                    }
                    visitingSkinJoints.erase(nodeIdx);
                    emittedSkinJoints.insert(nodeIdx);
                    orderedJointNodes.push_back(nodeIdx);
                };
                for (int jointNodeIdx : skin.joints)
                {
                    emitSkinJointTopo(jointNodeIdx);
                }

                // Map each glTF skin.joints index to its position inside orderedJointNodes for rawInvBindPose & vertex boneIDs lookup.
                std::unordered_map<int, int> nodeToSkinIndex;
                nodeToSkinIndex.reserve(skin.joints.size());
                skinIndexToJointId.assign(skin.joints.size(), 0);
                for (int sIdx = 0; sIdx < static_cast<int>(skin.joints.size()); ++sIdx)
                {
                    nodeToSkinIndex[skin.joints[sIdx]] = sIdx;
                }

                skeleton->joints.resize(orderedJointNodes.size());
                for (int i = 0; i < static_cast<int>(orderedJointNodes.size()); ++i)
                {
                    skeletonNodeToJoint[orderedJointNodes[i]] = i;
                    if (auto sit = nodeToSkinIndex.find(orderedJointNodes[i]); sit != nodeToSkinIndex.end())
                    {
                        skinIndexToJointId[static_cast<size_t>(sit->second)] = i;
                    }
                }

                rawInvBindPose.assign(orderedJointNodes.size(), glm::mat4(1.0f));
                for (int i = 0; i < static_cast<int>(orderedJointNodes.size()); ++i)
                {
                    int nodeIdx = orderedJointNodes[i];
                    const tinygltf::Node &gltfNode = gltfModel.nodes[nodeIdx];
                    Joint &joint = skeleton->joints[i];
                    joint.id = i;
                    joint.name = gltfNode.name.empty() ? ("Joint_" + std::to_string(i)) : gltfNode.name;

                    joint.parentJointId = -1;
                    int parentNodeIdx = outScene.nodes[nodeIdx].parent;
                    if (parentNodeIdx >= 0 && skeletonNodeToJoint.contains(parentNodeIdx))
                    {
                        joint.parentJointId = skeletonNodeToJoint[parentNodeIdx];
                    }

                    joint.localTransform = outScene.nodes[nodeIdx].local;
                    Transform::Decompose(joint.localTransform, joint.defaultTransform);

                    joint.globalTransform = glm::mat4(1.0f);
                    // Default inverseBindPose to inverse(nodeGlobal) so unskinned meshes baked to model space
                    // transform cleanly around this joint in bind pose.
                    joint.inverseBindPose = glm::inverse(outScene.nodes[nodeIdx].global);

                    if (auto sit = nodeToSkinIndex.find(nodeIdx); sit != nodeToSkinIndex.end() && sit->second >= 0 && sit->second < static_cast<int>(invBindPose.size()))
                    {
                        rawInvBindPose[i] = invBindPose[sit->second];
                    }
                    else
                    {
                        rawInvBindPose[i] = joint.inverseBindPose;
                    }

                    if (!skeleton->nameToJointMap.contains(joint.name))
                    {
                        skeleton->nameToJointMap[joint.name] = joint.id;
                    }
                }
                outScene.skeleton = skeleton;

                // Load GLTF Animations
                for (size_t animIdx = 0; animIdx < gltfModel.animations.size(); ++animIdx)
                {
                    if (!IsAnimationIndexSelected(options, static_cast<int>(animIdx)))
                    {
                        continue;
                    }

                    const auto &gltfAnim = gltfModel.animations[animIdx];
                    Ref<SkeletalAnimation> animation = CreateRef<SkeletalAnimation>();
                    animation->name = gltfAnim.name.empty() ? ("GLTFAnimation_" + std::to_string(animIdx)) : gltfAnim.name;
                    animation->ticksPerSeconds = animSampleRate;

                    float maxTimeSec = 0.0f;
                    for (const auto &sampler : gltfAnim.samplers)
                    {
                        const tinygltf::Accessor &inputAccessor = gltfModel.accessors[sampler.input];
                        const unsigned char *inputData = GetBufferData(gltfModel, inputAccessor);
                        if (inputData && inputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                        {
                            const auto times = reinterpret_cast<const float*>(inputData);
                            for (size_t k = 0; k < inputAccessor.count; ++k)
                            {
                                maxTimeSec = std::max(maxTimeSec, times[k]);
                            }
                        }
                    }
                    animation->duration = maxTimeSec * animation->ticksPerSeconds;

                    bool hasChannelData = false;
                    for (int i = 0; i < static_cast<int>(orderedJointNodes.size()); ++i)
                    {
                        int nodeIdx = orderedJointNodes[i];
                        AnimationChannel channel{};
                        bool jointHasKeys = false;

                        for (const auto &gltfChannel : gltfAnim.channels)
                        {
                            if (gltfChannel.target_node != nodeIdx)
                                continue;

                            const auto &gltfSampler = gltfAnim.samplers[gltfChannel.sampler];

                            const tinygltf::Accessor &inputAccessor = gltfModel.accessors[gltfSampler.input];
                            const unsigned char *inputData = GetBufferData(gltfModel, inputAccessor);
                            if (!inputData || inputAccessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT)
                                continue;

                            const auto times = reinterpret_cast<const float*>(inputData);
                            size_t keyCount = inputAccessor.count;

                            const tinygltf::Accessor &outputAccessor = gltfModel.accessors[gltfSampler.output];
                            const unsigned char *outputData = GetBufferData(gltfModel, outputAccessor);
                            if (!outputData)
                                continue;

                            jointHasKeys = true;
                            hasChannelData = true;

                            if (gltfChannel.target_path == "translation")
                            {
                                if (outputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT && outputAccessor.type == TINYGLTF_TYPE_VEC3)
                                {
                                    const auto vals = reinterpret_cast<const glm::vec3*>(outputData);
                                    channel.translationKeys.frames.reserve(keyCount);
                                    for (size_t k = 0; k < keyCount; ++k)
                                    {
                                        const float timestamp = times[k] * animation->ticksPerSeconds;
                                        channel.translationKeys.AddFrame({ vals[k], timestamp });
                                    }
                                }
                            }
                            else if (gltfChannel.target_path == "rotation")
                            {
                                if (outputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT && outputAccessor.type == TINYGLTF_TYPE_VEC4)
                                {
                                    const auto vals = reinterpret_cast<const glm::vec4*>(outputData);
                                    channel.rotationKeys.frames.reserve(keyCount);
                                    for (size_t k = 0; k < keyCount; ++k)
                                    {
                                        const float timestamp = times[k] * animation->ticksPerSeconds;
                                        glm::quat q(vals[k].w, vals[k].x, vals[k].y, vals[k].z);
                                        channel.rotationKeys.AddFrame({ q, timestamp });
                                    }
                                }
                            }
                            else if (gltfChannel.target_path == "scale")
                            {
                                if (outputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT && outputAccessor.type == TINYGLTF_TYPE_VEC3)
                                {
                                    const auto vals = reinterpret_cast<const glm::vec3*>(outputData);
                                    channel.scaleKeys.frames.reserve(keyCount);
                                    for (size_t k = 0; k < keyCount; ++k)
                                    {
                                        const float timestamp = times[k] * animation->ticksPerSeconds;
                                        channel.scaleKeys.AddFrame({ vals[k], timestamp });
                                    }
                                }
                            }
                        }

                        if (jointHasKeys)
                        {
                            channel.jointName = skeleton->joints[i].name;
                            animation->channels[i] = std::move(channel);
                        }
                    }

                    if (hasChannelData)
                    {
                        outScene.animations.push_back(animation);
                    }
                }
            }
        }

        std::vector<bool> jointUsedBySkin(outScene.skeleton ? outScene.skeleton->joints.size() : 0, false);
        std::vector<glm::mat4> jointSkinnedMeshGlobal(outScene.skeleton ? outScene.skeleton->joints.size() : 0, glm::mat4(1.0f));

        bool keepBakedForSkeleton = false;
        if constexpr (SkeletalMeshVertex<VertexType_T>)
        {
            keepBakedForSkeleton = (outScene.skeleton != nullptr);
        }
        const bool bakeNodeTransforms = options.bakeNodeTransforms || keepBakedForSkeleton;

        // load meshes referenced by nodes
        int submeshOrdinal = 0;
        for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
        {
            const tinygltf::Node &node = gltfModel.nodes[i];
            if (node.mesh < 0 || node.mesh >= (int)gltfModel.meshes.size())
                continue;

            const MeshNode<VertexType_T> &meshNode = outScene.nodes[i];

            const tinygltf::Mesh &gltfMesh = gltfModel.meshes[node.mesh];
            for (size_t primIdx = 0; primIdx < gltfMesh.primitives.size(); ++primIdx)
            {
                const auto &gltfPrim = gltfMesh.primitives[primIdx];
                std::vector<VertexType_T> vertices;
                std::vector<uint32_t> indices;
                bool hasNormals = false;
                bool hasTangents = false;

                // get vertices and indices
                LoadVertexData(vertices, gltfPrim, gltfModel, options, &hasNormals, &hasTangents);
                LoadIndicesData(indices, gltfPrim, gltfModel);

                if (!hasNormals && options.computeNormalsIfMissing && !vertices.empty())
                {
                    ComputeNormalsIfMissingForGeometry(vertices, indices);
                    hasNormals = true;
                }

                if (!hasTangents && options.computeTangents && hasNormals && !vertices.empty())
                {
                    ComputeTangentsForGeometry(vertices, indices);
                }

                const bool isSkinned = gltfPrim.attributes.contains("JOINTS_0");
                if constexpr (SkeletalMeshVertex<VertexType_T>)
                {
                    if (isSkinned && outScene.skeleton)
                    {
                        for (auto &vertex : vertices)
                        {
                            for (size_t b = 0; b < VERTEX_MAX_BONES; ++b)
                            {
                                if (vertex.weights[b] > 0.0f)
                                {
                                    const uint32_t rawSkinIdx = vertex.boneIDs[b];
                                    if (rawSkinIdx < skinIndexToJointId.size())
                                    {
                                        vertex.boneIDs[b] = static_cast<uint32_t>(skinIndexToJointId[rawSkinIdx]);
                                    }
                                    else
                                    {
                                        vertex.boneIDs[b] += static_cast<uint32_t>(skeletonAncestorCount);
                                    }
                                    if (vertex.boneIDs[b] < jointUsedBySkin.size())
                                    {
                                        jointUsedBySkin[vertex.boneIDs[b]] = true;
                                        jointSkinnedMeshGlobal[vertex.boneIDs[b]] = meshNode.global;
                                    }
                                }
                            }
                        }
                    }
                }

                if (bakeNodeTransforms && !vertices.empty() && !indices.empty())
                {
                    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(meshNode.global)));
                    for (auto &vertex : vertices)
                    {
                        vertex.position  = glm::vec3(meshNode.global * glm::vec4(vertex.position, 1.0f));
                        vertex.normal    = SafeNormalize(normalMatrix * vertex.normal, vertex.normal);
                        vertex.tangent   = SafeNormalize(normalMatrix * vertex.tangent, vertex.tangent);
                        vertex.bitangent = SafeNormalize(normalMatrix * vertex.bitangent, vertex.bitangent);
                    }
                }

                Ref<MeshPrimitive<VertexType_T>> primitive = MeshPrimitive<VertexType_T>::Create(vertices, indices);

                // material
                std::array<MeshMaterialTextureMap, 5> materialTextureMap{};

                int materialIndex = -1;
                Ref<Material> material;
                if (options.importMaterials)
                {
                    material = LoadMaterial(gltfPrim, gltfModel.materials, textures, materialTextureMap, samplers, &materialIndex, meshStem);
                }
                if (!material)
                {
                    material = CreateDefaultMaterial("DefaultMaterial");
                }

                const std::string submeshName = ResolveGLTFSubmeshName(gltfModel, node, gltfMesh, gltfPrim, primIdx, gltfMesh.primitives.size(), submeshOrdinal++);

                Ref<MeshInstanceFor<VertexType_T>> meshInstance = MeshInstanceFor<VertexType_T>::Create(submeshName, primitive);
                meshInstance->local = bakeNodeTransforms ? glm::mat4(1.0f) : meshNode.local;
                meshInstance->global = bakeNodeTransforms ? glm::mat4(1.0f) : meshNode.global;

                if constexpr (SkeletalMeshVertex<VertexType_T>)
                {
                    meshInstance->isSkinned = isSkinned;

                    // Link unskinned meshes to matching joint in the glTF node tree
                    if (!isSkinned && outScene.skeleton && !outScene.skeleton->joints.empty())
                    {
                        int32_t linkedJointIdx = -1;
                        int walkIdx = static_cast<int>(i);
                        while (walkIdx >= 0)
                        {
                            if (skeletonNodeToJoint.contains(walkIdx))
                            {
                                linkedJointIdx = skeletonNodeToJoint.at(walkIdx);
                                break;
                            }
                            walkIdx = outScene.nodes[walkIdx].parent;
                        }
                        if (linkedJointIdx < 0)
                        {
                            auto &nameMap = outScene.skeleton->nameToJointMap;
                            if (nameMap.contains(meshNode.name))
                                linkedJointIdx = nameMap.at(meshNode.name);
                            else
                                linkedJointIdx = 0;
                        }
                        meshInstance->linkedJointIndex = linkedJointIdx;
                    }
                }

                outScene.nodes[i].meshes.push_back(meshInstance);
                outScene.flatMeshes.push_back(meshInstance);
                const int sceneMaterialIndex = static_cast<int>(outScene.materials.size());
                outScene.materials.push_back(material);
                outScene.materialTextureMap.push_back(materialTextureMap);

                // Assign Mesh and Material Index
                outScene.materialMap[static_cast<int>(outScene.flatMeshes.size()) - 1] = sceneMaterialIndex;
            }
        }

        if constexpr (SkeletalMeshVertex<VertexType_T>)
        {
            if (outScene.skeleton)
            {
                for (size_t ji = 0; ji < outScene.skeleton->joints.size(); ++ji)
                {
                    if (jointUsedBySkin[ji] && ji < rawInvBindPose.size())
                    {
                        outScene.skeleton->joints[ji].inverseBindPose = rawInvBindPose[ji] * glm::inverse(jointSkinnedMeshGlobal[ji]);
                    }
                }
            }
        }

        // compute global transform via DFS
        std::function<void(int, const glm::mat4 &)> recurse = [&](const int nodeIndex, const glm::mat4 &parentGlobal)
        {
            MeshNode<VertexType_T> &node = outScene.nodes[nodeIndex];
            node.global = parentGlobal * node.local;
            for (const auto &m : node.meshes)
            {
                m->local = bakeNodeTransforms ? glm::mat4(1.0f) : node.local;
                m->global = bakeNodeTransforms ? glm::mat4(1.0f) : node.global;
            }

            for (const int c : node.children)
            {
                recurse(c, node.global);
            }
        };

        for (const int root : outScene.roots)
        {
            recurse(root, glm::mat4(1.0f));
        }
    }

    MeshAssetInspection GLTFMeshLoader::InspectFile(const std::string &filename)
    {
        MeshAssetInspection inspection;
        const std::string lower = ToLowerCopy(filename);
        inspection.sourceFormat = lower.ends_with(".glb") ? "GLB" : "glTF";

        tinygltf::Model gltfModel;
        tinygltf::TinyGLTF loader;
        std::string err, warn;

        const bool ok = lower.ends_with(".glb")
            ? loader.LoadBinaryFromFile(&gltfModel, &err, &warn, filename)
            : loader.LoadASCIIFromFile(&gltfModel, &err, &warn, filename);
        if (!ok)
        {
            inspection.valid = false;
            inspection.errorMessage = err.empty() ? "Failed to parse glTF file" : err;
            return inspection;
        }

        inspection.valid = true;
        inspection.nodeCount = static_cast<int>(gltfModel.nodes.size());
        inspection.meshCount = static_cast<int>(gltfModel.meshes.size());
        inspection.materialCount = static_cast<int>(gltfModel.materials.size());
        inspection.textureCount = static_cast<int>(gltfModel.textures.size());
        inspection.hasSkeleton = !gltfModel.skins.empty();
        if (!gltfModel.skins.empty())
        {
            inspection.boneCount = static_cast<int>(gltfModel.skins[0].joints.size());
        }

        std::vector<int> parents(gltfModel.nodes.size(), -1);
        for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
        {
            for (int c : gltfModel.nodes[i].children)
            {
                if (c >= 0 && c < static_cast<int>(parents.size()))
                    parents[c] = static_cast<int>(i);
            }
        }

        int submeshOrdinal = 0;
        inspection.nodes.reserve(gltfModel.nodes.size());
        for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
        {
            const tinygltf::Node &node = gltfModel.nodes[i];
            MeshNodeSummary summary;
            summary.name = node.name.empty() ? std::format("Node_{}", i) : node.name;
            summary.parentIndex = parents[i];

            if (node.mesh >= 0 && node.mesh < static_cast<int>(gltfModel.meshes.size()))
            {
                const tinygltf::Mesh &gltfMesh = gltfModel.meshes[node.mesh];
                summary.primitiveCount = static_cast<int>(gltfMesh.primitives.size());
                for (size_t primIdx = 0; primIdx < gltfMesh.primitives.size(); ++primIdx)
                {
                    const auto &prim = gltfMesh.primitives[primIdx];
                    if (prim.attributes.contains("JOINTS_0"))
                    {
                        summary.hasSkinnedPrimitives = true;
                        inspection.isSkinned = true;
                    }
                    inspection.submeshNames.push_back(ResolveGLTFSubmeshName(gltfModel, node, gltfMesh, prim, primIdx, gltfMesh.primitives.size(), submeshOrdinal++));
                }
            }
            inspection.nodes.push_back(std::move(summary));
        }

        inspection.submeshCount = static_cast<int>(inspection.submeshNames.size());

        inspection.materialNames.reserve(gltfModel.materials.size());
        for (size_t i = 0; i < gltfModel.materials.size(); ++i)
        {
            const auto &mat = gltfModel.materials[i];
            inspection.materialNames.push_back(mat.name.empty() ? std::format("Material_{}", i) : mat.name);
        }

        inspection.animations.reserve(gltfModel.animations.size());
        for (size_t i = 0; i < gltfModel.animations.size(); ++i)
        {
            const auto &gltfAnim = gltfModel.animations[i];
            MeshAnimationClipInfo info;
            info.name = gltfAnim.name.empty() ? std::format("GLTFAnimation_{}", i) : gltfAnim.name;
            info.sampleRate = 30.0f;
            info.channelCount = static_cast<int>(gltfAnim.channels.size());

            float maxTimeSec = 0.0f;
            for (const auto &sampler : gltfAnim.samplers)
            {
                if (sampler.input < 0 || sampler.input >= static_cast<int>(gltfModel.accessors.size()))
                    continue;
                const tinygltf::Accessor &acc = gltfModel.accessors[sampler.input];
                const unsigned char *data = GetBufferData(gltfModel, acc);
                if (data && acc.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                {
                    const auto *times = reinterpret_cast<const float *>(data);
                    for (size_t k = 0; k < acc.count; ++k)
                        maxTimeSec = std::max(maxTimeSec, times[k]);
                }
            }
            info.durationSeconds = maxTimeSec;
            inspection.animations.push_back(std::move(info));
        }

        return inspection;
    }

    std::vector<GLTFMeshLoader::LoadedGltfTexture> GLTFMeshLoader::LoadTextures(const tinygltf::Model &model, const std::filesystem::path &baseDir)
    {
        std::vector<LoadedGltfTexture> gltfTextures;
        gltfTextures.resize(model.textures.size(), {});

        LOG_TRACE("Loading {} textures from glTF", model.textures.size());

        std::unordered_map<int, Ref<Texture>> loadedImages;

        for (size_t i = 0; i < model.textures.size(); ++i)
        {
            const tinygltf::Texture &gltfTexture = model.textures[i];

            if (gltfTexture.source >= 0 && gltfTexture.source < model.images.size())
            {
                const tinygltf::Image &image = model.images[gltfTexture.source];
                const bool isEmbedded = (image.bufferView >= 0) || image.uri.empty() || image.uri.starts_with("data:");
                std::string imageName;
                if (!isEmbedded)
                {
                    imageName = !image.name.empty()
                        ? image.name
                        : std::filesystem::path(image.uri).stem().string();
                }
                else
                {
                    imageName = image.name;
                }

                Ref<Texture> texture = nullptr;
                if (loadedImages.contains(gltfTexture.source))
                {
                    texture = loadedImages[gltfTexture.source];
                }
                else
                {
                    LOG_TRACE(" Texture {}: {} ({}x{})", i, imageName.empty() ? "<embedded>" : imageName, image.width, image.height);

                    TextureCreateInfo createInfo;
                    createInfo.width = image.width;
                    createInfo.height = image.height;
                    createInfo.flip = false;
                    createInfo.format = nri::Format::RGBA8_UNORM;
                    createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
                    createInfo.keepInitialState = true;
                    createInfo.keepCpuData = true;
                    createInfo.deferGpuCreate = true;

                    if (!image.image.empty())
                    {
                        std::vector<uint8_t> data;
                        const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
                        data.resize(pixelCount * 4);

                        if (image.component == 4)
                        {
                            std::memcpy(data.data(), image.image.data(), pixelCount * 4);
                        }
                        else if (image.component == 3)
                        {
                            const uint8_t *src = image.image.data();
                            uint8_t *dst = data.data();
                            for (size_t p = 0; p < pixelCount; ++p)
                            {
                                dst[p * 4 + 0] = src[p * 3 + 0];
                                dst[p * 4 + 1] = src[p * 3 + 1];
                                dst[p * 4 + 2] = src[p * 3 + 2];
                                dst[p * 4 + 3] = 255;
                            }
                        }
                        else if (image.component == 1)
                        {
                            const uint8_t *src = image.image.data();
                            uint8_t *dst = data.data();
                            for (size_t p = 0; p < pixelCount; ++p)
                            {
                                dst[p * 4 + 0] = src[p];
                                dst[p * 4 + 1] = src[p];
                                dst[p * 4 + 2] = src[p];
                                dst[p * 4 + 3] = 255;
                            }
                        }
                        else
                        {
                            std::memcpy(data.data(), image.image.data(), std::min(data.size(), image.image.size()));
                        }

                        texture = Texture::Create(data, createInfo, nullptr);
                        LOG_TRACE(" Loaded embedded texture");

                        texture->PrepareUploadData(4);
                        Texture::SubmitAsyncUpload(texture);
                    }
                    else if (!image.uri.empty())
                    {
                        std::filesystem::path uriPath = baseDir.empty() ? std::filesystem::path(image.uri) : (baseDir / image.uri);
                        uriPath = PreferSiblingDDS(uriPath);
                        if (!std::filesystem::exists(uriPath))
                        {
                            std::filesystem::path ddsUri = uriPath;
                            ddsUri.replace_extension(".dds");
                            if (std::filesystem::exists(ddsUri))
                                uriPath = ddsUri;
                        }
                        if (std::filesystem::exists(uriPath))
                        {
                            const std::string extLower = ToLowerCopy(uriPath.extension().string());
                            const bool isIxTex = (extLower == ".ixtex");
                            const bool isDDS = (extLower == ".dds");
                            if (isIxTex || isDDS)
                            {
                                createInfo.flip = false;
                                createInfo.mipLevels = 0;
                                createInfo.keepCpuData = false;
                                createInfo.format = nri::Format::UNKNOWN;
                            }
                            texture = Texture::Create(uriPath, createInfo, nullptr);
                            if (texture)
                            {
                                if (!isIxTex)
                                {
                                    texture->PrepareUploadData(4);
                                }
                                Texture::SubmitAsyncUpload(texture);
                            }
                        }
                        else
                        {
                            LOG_WARN("[GLTF Loader] External texture URI not found: {}", uriPath.string());
                        }
                    }

                    loadedImages[gltfTexture.source] = texture;
                }

                gltfTextures[i] = { imageName, texture, isEmbedded };
            }
        }

        return gltfTextures;
    }

    std::vector<nri::SamplerDesc> GLTFMeshLoader::GetSamplers(const tinygltf::Model &model)
    {
        std::vector<nri::SamplerDesc> samplers;
        for (size_t i = 0; i < model.textures.size(); ++i)
        {
            const tinygltf::Texture &gltfTexture = model.textures[i];
            if (gltfTexture.source >= 0 && gltfTexture.source < model.textures.size())
            {
                tinygltf::Sampler gltfSampler = gltfTexture.sampler < model.samplers.size()
                    ? model.samplers[gltfTexture.sampler]
                    : tinygltf::Sampler{};

                gltfSampler.minFilter = TINYGLTF_TEXTURE_FILTER_LINEAR;
                nri::SamplerDesc desc = {};
                desc.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR }; desc.mipMax = 16.0f;

                switch (gltfSampler.wrapS)
                {
                case TINYGLTF_TEXTURE_WRAP_REPEAT:
                    desc.addressModes.u = nri::AddressMode::REPEAT;
                    desc.addressModes.v = nri::AddressMode::REPEAT;
                    desc.addressModes.w = nri::AddressMode::REPEAT;
                    break;
                case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE:
                    desc.addressModes.u = nri::AddressMode::CLAMP_TO_EDGE;
                    desc.addressModes.v = nri::AddressMode::CLAMP_TO_EDGE;
                    desc.addressModes.w = nri::AddressMode::CLAMP_TO_EDGE;
                    break;
                case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT:
                    desc.addressModes.u = nri::AddressMode::MIRRORED_REPEAT;
                    desc.addressModes.v = nri::AddressMode::MIRRORED_REPEAT;
                    desc.addressModes.w = nri::AddressMode::MIRRORED_REPEAT;
                    break;
                }

                samplers.push_back(desc);
            }
        }

        return samplers;
    }

    const unsigned char *GLTFMeshLoader::GetBufferData(const tinygltf::Model &model, const tinygltf::Accessor &accessor)
    {
        const tinygltf::BufferView &bufferView = model.bufferViews[accessor.bufferView];
        const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
        return &buffer.data[accessor.byteOffset + bufferView.byteOffset];
    }

#ifndef IGN_PLATFORM_ANDROID
    template<MeshVertex VertexType_T>
    void FBXMeshLoader::LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, bool importSkeletonAndAnimations, const MeshImportOptions &options)
    {
        FbxManager *sdkManager = assetManager->GetOrCreateFbxSdkManager();
        if (!sdkManager)
        {
            LOG_ASSERT(false, "[FBX Loader] Failed to create FBX SDK Manager");
            return;
        }

        FbxImporter *importer = nullptr;
        FbxScene *fbxScene = nullptr;

        {
            std::unique_lock lock(assetManager->GetFbxSdkMutex());

            // Create FBX Importer
            importer = FbxImporter::Create(sdkManager, "");
            if (!importer->Initialize(filename.c_str(), -1, sdkManager->GetIOSettings()))
            {
                LOG_ERROR("[FBX Loader] Failed to create FBX Importer");

                importer->Destroy();
                return;
            }

            // Create FBX Scene
            fbxScene = FbxScene::Create(sdkManager, "FBXScene");
            if (!importer->Import(fbxScene))
            {
                LOG_ERROR("[FBX Loader] Failed to import {}", filename);

                importer->Destroy();
                fbxScene->Destroy();
                return;
            }
            importer->Destroy();

            const FbxAxisSystem targetAxisSystem = FbxAxisSystem::MayaYUp;
            const FbxAxisSystem sceneAxisSystem = fbxScene->GetGlobalSettings().GetAxisSystem();
            if (sceneAxisSystem != targetAxisSystem)
            {
                targetAxisSystem.ConvertScene(fbxScene);
            }

            const FbxSystemUnit targetUnit = FbxSystemUnit::m;
            const FbxSystemUnit sceneUnit = fbxScene->GetGlobalSettings().GetSystemUnit();

            const float scaleFactor = options.convertSceneUnits
                ? static_cast<float>(sceneUnit.GetConversionFactorTo(targetUnit))
                : 1.0f;
            LOG_INFO("[FBX Loader] Unit scale factor: {} (source unit scale: {})", scaleFactor, sceneUnit.GetScaleFactor());

            {
                Timer timer;
                LOG_WARN("[FBX Loader] Triangulate geometry...");
                FbxGeometryConverter geometryConverter(sdkManager);
                geometryConverter.Triangulate(fbxScene, true);

                LOG_WARN("[FBX Loader] Triangulate geometry completed for {}s", timer.Elapsed());
            }

            const glm::mat4 importTransform = BuildImportTransformMatrix(options);

            JointLoader jointLoader;
            if (importSkeletonAndAnimations)
            {
                outScene.skeleton = LoadSkeleton(fbxScene, jointLoader, scaleFactor);
                if (outScene.skeleton && !Mat4NearEqual(importTransform, glm::mat4(1.0f)))
                {
                    for (Joint &joint : outScene.skeleton->joints)
                    {
                        if (joint.parentJointId == -1)
                        {
                            joint.localTransform = importTransform * joint.localTransform;
                            Transform::Decompose(joint.localTransform, joint.defaultTransform);
                        }
                    }
                }
                LoadAnimations(fbxScene, outScene.skeleton, jointLoader.jointNodes, outScene.animations, scaleFactor, options, std::filesystem::path(filename).stem().string());
            }
            else
            {
                outScene.skeleton = nullptr;
                outScene.animations.clear();
            }

            const std::filesystem::path filenamePath(filename);
            const std::filesystem::path sourceDir = filenamePath.parent_path();
            const std::string meshStem = SanitizeFilenameComponent(filenamePath.stem().string(), "Mesh");

            MaterialLoader materialLoader;
            FbxNode *rootNode = fbxScene->GetRootNode();
            if (rootNode)
            {
                for (int i = 0; i < rootNode->GetChildCount(); ++i)
                {
                    BuildNode(rootNode->GetChild(i), fbxScene, outScene, materialLoader, jointLoader, sourceDir, meshStem, -1, importTransform, scaleFactor, importSkeletonAndAnimations, options);
                }
            }

            fbxScene->Destroy();
        }
    }

    MeshAssetInspection FBXMeshLoader::InspectFile(const std::string &filename, AssetManager *assetManager)
    {
        MeshAssetInspection inspection;
        inspection.sourceFormat = "FBX";

        FbxManager *sdkManager = assetManager ? assetManager->GetOrCreateFbxSdkManager() : nullptr;
        if (!sdkManager)
        {
            inspection.valid = false;
            inspection.errorMessage = "FBX SDK Manager unavailable";
            return inspection;
        }

        std::unique_lock lock(assetManager->GetFbxSdkMutex());
        FbxImporter *importer = FbxImporter::Create(sdkManager, "");
        if (!importer->Initialize(filename.c_str(), -1, sdkManager->GetIOSettings()))
        {
            inspection.valid = false;
            inspection.errorMessage = "Failed to initialize FBX importer";
            importer->Destroy();
            return inspection;
        }

        FbxScene *fbxScene = FbxScene::Create(sdkManager, "FBXInspectScene");
        if (!importer->Import(fbxScene))
        {
            inspection.valid = false;
            inspection.errorMessage = "Failed to import FBX file";
            importer->Destroy();
            fbxScene->Destroy();
            return inspection;
        }
        importer->Destroy();

        inspection.valid = true;

        std::unordered_set<FbxSurfaceMaterial *> seenMaterials;
        std::unordered_set<std::string> seenTextures;
        int boneCount = 0;

        std::function<void(FbxNode *, int)> traverseNode = [&](FbxNode *node, int parentIdx)
        {
            if (!node)
                return;

            const int currentIdx = static_cast<int>(inspection.nodes.size());
            MeshNodeSummary summary;
            const char *rawName = node->GetName();
            summary.name = (rawName && rawName[0] != '\0') ? rawName : std::format("Node_{}", currentIdx);
            summary.parentIndex = parentIdx;

            if (FbxNodeAttribute *attr = node->GetNodeAttribute())
            {
                if (attr->GetAttributeType() == FbxNodeAttribute::eSkeleton)
                {
                    inspection.hasSkeleton = true;
                    ++boneCount;
                }
            }

            for (int m = 0; m < node->GetMaterialCount(); ++m)
            {
                if (FbxSurfaceMaterial *mat = node->GetMaterial(m))
                {
                    if (seenMaterials.insert(mat).second)
                    {
                        const char *matName = mat->GetName();
                        inspection.materialNames.push_back((matName && matName[0] != '\0') ? matName : std::format("Material_{}", inspection.materialNames.size()));
                    }
                }
            }

            if (FbxMesh *fbxMesh = node->GetMesh())
            {
                ++inspection.meshCount;
                summary.primitiveCount = 1;
                const bool skinned = fbxMesh->GetDeformerCount(FbxDeformer::eSkin) > 0;
                if (skinned)
                {
                    summary.hasSkinnedPrimitives = true;
                    inspection.isSkinned = true;
                    inspection.hasSkeleton = true;
                }

                std::string subName = summary.name;
                if (subName.empty() && fbxMesh->GetName() && fbxMesh->GetName()[0] != '\0')
                {
                    subName = fbxMesh->GetName();
                }
                if (subName.empty())
                {
                    subName = std::format("Mesh_{}", inspection.submeshNames.size());
                }
                inspection.submeshNames.push_back(subName);
            }

            inspection.nodes.push_back(std::move(summary));
            for (int i = 0; i < node->GetChildCount(); ++i)
            {
                traverseNode(node->GetChild(i), currentIdx);
            }
        };

        if (FbxNode *root = fbxScene->GetRootNode())
        {
            for (int i = 0; i < root->GetChildCount(); ++i)
            {
                traverseNode(root->GetChild(i), -1);
            }
        }

        const int texCount = fbxScene->GetSrcObjectCount<FbxFileTexture>();
        for (int i = 0; i < texCount; ++i)
        {
            if (FbxFileTexture *tex = fbxScene->GetSrcObject<FbxFileTexture>(i))
            {
                const char *fname = tex->GetFileName();
                seenTextures.insert(fname ? fname : std::format("Tex_{}", i));
            }
        }

        inspection.nodeCount = static_cast<int>(inspection.nodes.size());
        inspection.submeshCount = static_cast<int>(inspection.submeshNames.size());
        inspection.materialCount = static_cast<int>(inspection.materialNames.size());
        inspection.textureCount = static_cast<int>(seenTextures.size());
        inspection.boneCount = boneCount;

        const std::string fileStem = std::filesystem::path(filename).stem().string();
        const double frameRate = FbxTime::GetFrameRate(fbxScene->GetGlobalSettings().GetTimeMode());
        const float sampleRate = frameRate > 0.0 ? static_cast<float>(frameRate) : 30.0f;
        const int animStackCount = fbxScene->GetSrcObjectCount<FbxAnimStack>();
        for (int s = 0; s < animStackCount; ++s)
        {
            FbxAnimStack *stack = fbxScene->GetSrcObject<FbxAnimStack>(s);
            if (!stack || stack->GetMemberCount<FbxAnimLayer>() == 0)
                continue;

            const FbxTimeSpan span = stack->GetLocalTimeSpan();
            const double startSec = span.GetStart().GetSecondDouble();
            const double stopSec = span.GetStop().GetSecondDouble();

            MeshAnimationClipInfo clip;
            const std::string rawAnimName = (stack->GetName() && stack->GetName()[0] != '\0') ? stack->GetName() : std::format("FBXAnimation_{}", s);
            clip.name = BuildScopedAnimationName(fileStem, rawAnimName, std::format("FBXAnimation_{}", s));
            clip.durationSeconds = std::max(0.0f, static_cast<float>(stopSec - startSec));
            clip.sampleRate = sampleRate;
            clip.channelCount = boneCount;
            inspection.animations.push_back(std::move(clip));
        }

        fbxScene->Destroy();
        return inspection;
    }

    void FBXMeshLoader::LoadSkeletonOnly(const std::string &filename, Ref<Skeleton> &skeleton, AssetManager *assetManager, const MeshImportOptions &options)
    {
        (void)options;
        if (!skeleton)
        {
            LOG_ERROR("[FBX Loader] Failed to load animation only: Skeleton is required");
            return;
        }

        FbxManager *sdkManager = assetManager->GetOrCreateFbxSdkManager();
        if (!sdkManager)
        {
            LOG_ASSERT(false, "[FBX Loader] Failed to create FBX SDK Manager");
            return;
        }

        {
            std::unique_lock lock(assetManager->GetFbxSdkMutex());

            // Create FBX Importer
            FbxImporter *importer = FbxImporter::Create(sdkManager, "");
            if (!importer->Initialize(filename.c_str(), -1, sdkManager->GetIOSettings()))
            {
                LOG_ERROR("[FBX Loader] Failed to create FBX Importer");

                importer->Destroy();
                return;
            }

            // Create FBX Scene
            FbxScene *fbxScene = FbxScene::Create(sdkManager, "FBXScene");
            if (!importer->Import(fbxScene))
            {
                LOG_ERROR("[FBX Loader] Failed to import {}", filename);

                importer->Destroy();
                fbxScene->Destroy();
                return;
            }
            importer->Destroy();

            FbxAxisSystem::MayaYUp.ConvertScene(fbxScene);

            const FbxSystemUnit targetUnit = FbxSystemUnit::m;
            const FbxSystemUnit sceneUnit = fbxScene->GetGlobalSettings().GetSystemUnit();
            const float scaleFactor = (float)sceneUnit.GetConversionFactorTo(targetUnit);

            JointLoader jointLoader;

            FbxNode *rootNode = fbxScene->GetRootNode();
            if (rootNode)
            {
                for (int i = 0; i < rootNode->GetChildCount(); ++i)
                {
                    SkeletonBuildHierarchy(rootNode->GetChild(i), skeleton, jointLoader, scaleFactor);
                }
            }

            if (skeleton->joints.empty())
            {
                skeleton.reset();
            }

            fbxScene->Destroy();
        }
    }

    void FBXMeshLoader::LoadAnimationsOnly(const std::string &filename, Ref<Skeleton> skeleton, std::vector<Ref<SkeletalAnimation>> &outAnimations, AssetManager *assetManager, const MeshImportOptions &options)
    {
        if (!skeleton)
        {
            LOG_ERROR("[FBX Loader] Failed to load animation only: Skeleton is required");
            return;
        }

        FbxManager *sdkManager = assetManager->GetOrCreateFbxSdkManager();
        if (!sdkManager)
        {
            LOG_ASSERT(false, "[FBX Loader] Failed to create FBX SDK Manager");
            return;
        }

        {
            std::unique_lock lock(assetManager->GetFbxSdkMutex());

            // Create FBX Importer
            FbxImporter *importer = FbxImporter::Create(sdkManager, "");
            if (!importer->Initialize(filename.c_str(), -1, sdkManager->GetIOSettings()))
            {
                LOG_ERROR("[FBX Loader] Failed to create FBX Importer");

                importer->Destroy();
                return;
            }

            // Create FBX Scene
            FbxScene *fbxScene = FbxScene::Create(sdkManager, "FBXScene");
            if (!importer->Import(fbxScene))
            {
                LOG_ERROR("[FBX Loader] Failed to import {}", filename);

                importer->Destroy();
                fbxScene->Destroy();
                return;
            }
            importer->Destroy();

            FbxAxisSystem::MayaYUp.ConvertScene(fbxScene);

            const FbxSystemUnit targetUnit = FbxSystemUnit::m;
            const FbxSystemUnit sceneUnit = fbxScene->GetGlobalSettings().GetSystemUnit();
            const float scaleFactor = options.convertSceneUnits ? static_cast<float>(sceneUnit.GetConversionFactorTo(targetUnit)) : 1.0f;

            JointLoader jointLoader;

            FbxNode *rootNode = fbxScene->GetRootNode();
            if (rootNode)
            {
                for (int i = 0; i < rootNode->GetChildCount(); ++i)
                {
                    SkeletonBuildHierarchy(rootNode->GetChild(i), skeleton, jointLoader, scaleFactor);
                }
            }

            if (skeleton->joints.empty())
            {
                skeleton.reset();
            }

            LoadAnimations(fbxScene, skeleton, jointLoader.jointNodes, outAnimations, scaleFactor, options, std::filesystem::path(filename).stem().string());

            fbxScene->Destroy();
        }
    }

    void FBXMeshLoader::ExtractBonesAndWeights(fbxsdk::FbxMesh *fbxMesh, const MeshNode<VertexMeshAnim> &meshNode, std::vector<FBXBoneInfluence> &controlPointInfluence, MeshScene<VertexMeshAnim> &outScene, JointLoader &jointLoader, float scaleFactor, bool importSkinningData)
    {
        if (!importSkinningData)
        {
            return;
        }

        for (int deformerIndex = 0; deformerIndex < fbxMesh->GetDeformerCount(FbxDeformer::eSkin); ++deformerIndex)
        {
            auto skin = static_cast<FbxSkin *>(fbxMesh->GetDeformer(deformerIndex, FbxDeformer::eSkin));
            if (!skin)
            {
                continue;
            }

            if (!outScene.skeleton)
            {
                outScene.skeleton = CreateRef<Skeleton>();
            }

            for (int clusterIndex = 0; clusterIndex < skin->GetClusterCount(); ++clusterIndex)
            {
                FbxCluster *cluster = skin->GetCluster(clusterIndex);
                if (!cluster)
                {
                    continue;
                }

                FbxNode *jointNode = cluster->GetLink();
                if (!jointNode)
                {
                    continue;
                }

                const int32_t jointId = SkeletonFindOrAddJoint(jointNode, outScene.skeleton, jointLoader, scaleFactor);
                if (jointId < 0)
                {
                    continue;
                }

                if (jointId >= MAX_BONES)
                {
                    static bool s_MaxBonesWarningPrinted = false;
                    if (!s_MaxBonesWarningPrinted)
                    {
                        LOG_WARN("[FBX Loader] Joint count exceeds MAX_BONES ({}) - extra joints will be ignored for skinning", MAX_BONES);
                        s_MaxBonesWarningPrinted = true;
                    }
                    continue;
                }

                FbxAMatrix meshBind;
                FbxAMatrix jointBind;

                cluster->GetTransformMatrix(meshBind);
                cluster->GetTransformLinkMatrix(jointBind);

                const glm::mat4 jointBindGlm = ScaleTranslation(ToGlmMatrix(jointBind), scaleFactor);
                const glm::mat4 invBindGlm = glm::inverse(jointBindGlm);
                glm::mat4 &existingInvBind = outScene.skeleton->joints[jointId].inverseBindPose;
                const bool hasExistingInvBind = !Mat4NearEqual(existingInvBind, glm::mat4(1.0f));
                if (hasExistingInvBind && !Mat4NearEqual(existingInvBind, invBindGlm, 0.001f))
                {
                    const glm::vec3 oldT = ExtractTranslation(existingInvBind);
                    const glm::vec3 newT = ExtractTranslation(invBindGlm);
                    LOG_WARN("[FBX SKIN DEBUG] InverseBind mismatch joint='{}' id={} meshNode='{}' oldT=({:.4f},{:.4f},{:.4f}) newT=({:.4f},{:.4f},{:.4f}) (keeping first bind pose)",
                        outScene.skeleton->joints[jointId].name, jointId,
                        meshNode.name, oldT.x, oldT.y, oldT.z, newT.x, newT.y, newT.z);
                }
                else
                {
                    existingInvBind = invBindGlm;
                }

                if (clusterIndex < 6)
                {
                    const glm::vec3 meshBindT = ExtractTranslation(ToGlmMatrix(meshBind));
                    const glm::vec3 jointBindT = ExtractTranslation(ToGlmMatrix(jointBind));
                    const glm::vec3 invBindT = ExtractTranslation(invBindGlm);
                    LOG_INFO("[FBX SKIN DEBUG] joint='{}' id={} cpInfluences={} meshBindT=({:.3f},{:.3f},{:.3f}) jointBindT=({:.3f},{:.3f},{:.3f}) invBindT=({:.3f},{:.3f},{:.3f})",
                        outScene.skeleton->joints[jointId].name, jointId,
                        cluster->GetControlPointIndicesCount(), meshBindT.x, meshBindT.y, meshBindT.z,
                        jointBindT.x, jointBindT.y, jointBindT.z, invBindT.x, invBindT.y, invBindT.z);
                }

                const int *controlPointIndices = cluster->GetControlPointIndices();
                const double *controlPointWeights = cluster->GetControlPointWeights();
                const int controlPointIndexCount = cluster->GetControlPointIndicesCount();

                for (int i = 0; i < controlPointIndexCount; ++i)
                {
                    const int controlPointIndex = controlPointIndices[i];
                    if (controlPointIndex < 0 || controlPointIndex >= static_cast<int>(controlPointInfluence.size()))
                    {
                        continue;
                    }

                    // Adding bone influence
                    auto &influence = controlPointInfluence[controlPointIndex];
                    const auto &weight = static_cast<float>(controlPointWeights[i]);
                    const auto boneId = static_cast<uint32_t>(jointId);

                    if (weight > 0.0f)
                    {
                        size_t minIndex = 0;
                        for (size_t i = 1; i < VERTEX_MAX_BONES; ++i)
                        {
                            if (influence.weights[i] < influence.weights[minIndex])
                            {
                                minIndex = i;
                            }
                        }

                        if (weight > influence.weights[minIndex])
                        {
                            influence.weights[minIndex] = weight;
                            influence.ids[minIndex] = boneId;
                        }
                    }
                }
            }
        }

        const bool hasSkinDeformer = fbxMesh->GetDeformerCount(FbxDeformer::eSkin) > 0;
        if (importSkinningData && hasSkinDeformer)
        {
            // Normalize bone influence
            for (FBXMeshLoader::FBXBoneInfluence &influence : controlPointInfluence)
            {
                float total = 0.0f;
                for (float w : influence.weights)
                {
                    total += w;
                }

                if (total <= 0.000001f)
                {
                    continue;
                }

                const float inv = 1.0f / total;
                for (float &w : influence.weights)
                {
                    w *= inv;
                }
            }
        }
    }

    template<MeshVertex VertexType_T>
    void FBXMeshLoader::ProcessMeshGeometry(fbxsdk::FbxMesh *fbxMesh, const fbxsdk::FbxAMatrix &meshGeom, float scaleFactor, const std::vector<FBXBoneInfluence> &controlPointInfluence, bool importSkinningData, const MeshImportOptions &options, std::vector<VertexType_T> &vertices, std::vector<uint32_t> &indices)
    {
        const FbxVector4 *controlPoints = fbxMesh->GetControlPoints();
        FbxStringList uvSetNames;
        fbxMesh->GetUVSetNames(uvSetNames);

        FbxGeometryElementVertexColor *elementVertexColor = fbxMesh->GetElementVertexColor();
        const bool hasNormalElement = fbxMesh->GetElementNormalCount() > 0;

        const int polygonCount = fbxMesh->GetPolygonCount();
        vertices.reserve(static_cast<size_t>(polygonCount) * 3);
        indices.reserve(static_cast<size_t>(polygonCount) * 3);

        auto emitVertex = [&](const int polygonIndex, const int polygonVertexIndex)
        {
            const int controlPointIndex = fbxMesh->GetPolygonVertex(polygonIndex, polygonVertexIndex);
            if (controlPointIndex < 0)
            {
                return;
            }

            const FbxVector4 cp = controlPoints[controlPointIndex];
            const FbxVector4 transformedPosition = meshGeom.MultT(cp);

            VertexType_T vertex{};
            vertex.position =
            {
                static_cast<float>(transformedPosition[0]) * scaleFactor,
                static_cast<float>(transformedPosition[1]) * scaleFactor,
                static_cast<float>(transformedPosition[2]) * scaleFactor
            };

            FbxVector4 normal(0.0, 1.0, 0.0, 0.0);
            if (hasNormalElement && fbxMesh->GetPolygonVertexNormal(polygonIndex, polygonVertexIndex, normal))
            {
                normal = meshGeom.MultR(normal);
                normal.Normalize();
                vertex.normal = SafeNormalize(glm::vec3(static_cast<float>(normal[0]), static_cast<float>(normal[1]), static_cast<float>(normal[2])));
            }
            else
            {
                vertex.normal = glm::vec3(0.0f, 1.0f, 0.0f);
            }

            if (uvSetNames.GetCount() > 0)
            {
                FbxVector2 uv(0.0, 0.0);
                bool unmapped = false;
                fbxMesh->GetPolygonVertexUV(polygonIndex, polygonVertexIndex, uvSetNames[0], uv, unmapped);
                if (!unmapped)
                {
                    vertex.uv = glm::vec2(static_cast<float>(uv[0]), static_cast<float>(uv[1]));
                    if (options.flipUVs)
                    {
                        vertex.uv.y = 1.0f - vertex.uv.y;
                    }
                }
            }

            // Load vertex color
            vertex.color = glm::vec4(1.0f);
            if (options.importVertexColors && elementVertexColor)
            {
                FbxColor fbxCol(1.0, 1.0, 1.0, 1.0);
                const int vertexId = fbxMesh->GetPolygonVertexIndex(polygonIndex) + polygonVertexIndex;
                if (elementVertexColor->GetMappingMode() == FbxGeometryElement::eByControlPoint)
                {
                    if (elementVertexColor->GetReferenceMode() == FbxGeometryElement::eDirect)
                    {
                        fbxCol = elementVertexColor->GetDirectArray().GetAt(controlPointIndex);
                    }
                    else if (elementVertexColor->GetReferenceMode() == FbxGeometryElement::eIndexToDirect)
                    {
                        const int colorIndex = elementVertexColor->GetIndexArray().GetAt(controlPointIndex);
                        fbxCol = elementVertexColor->GetDirectArray().GetAt(colorIndex);
                    }
                }
                else if (elementVertexColor->GetMappingMode() == FbxGeometryElement::eByPolygonVertex)
                {
                    if (elementVertexColor->GetReferenceMode() == FbxGeometryElement::eDirect)
                    {
                        fbxCol = elementVertexColor->GetDirectArray().GetAt(vertexId);
                    }
                    else if (elementVertexColor->GetReferenceMode() == FbxGeometryElement::eIndexToDirect)
                    {
                        const int colorIndex = elementVertexColor->GetIndexArray().GetAt(vertexId);
                        fbxCol = elementVertexColor->GetDirectArray().GetAt(colorIndex);
                    }
                }
                vertex.color = glm::vec4(static_cast<float>(fbxCol.mRed), static_cast<float>(fbxCol.mGreen), static_cast<float>(fbxCol.mBlue), static_cast<float>(fbxCol.mAlpha));
            }

            vertex.tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vertex.bitangent = glm::cross(vertex.normal, vertex.tangent);

            if constexpr (std::is_same_v<VertexType_T, VertexMeshAnim>)
            {
                if (importSkinningData && controlPointIndex >= 0 && controlPointIndex < static_cast<int>(controlPointInfluence.size()))
                {
                    const FBXBoneInfluence &influence = controlPointInfluence[controlPointIndex];
                    for (size_t i = 0; i < VERTEX_MAX_BONES; ++i)
                    {
                        vertex.boneIDs[i] = influence.ids[i];
                        vertex.weights[i] = influence.weights[i];
                    }
                }
            }

            vertices.push_back(vertex);
            indices.push_back(static_cast<uint32_t>(vertices.size() - 1));
        };

        for (int polygonIndex = 0; polygonIndex < polygonCount; ++polygonIndex)
        {
            const int polygonSize = fbxMesh->GetPolygonSize(polygonIndex);
            if (polygonSize < 3)
            {
                continue;
            }

            emitVertex(polygonIndex, 0);
            for (int v = 1; v < polygonSize - 1; ++v)
            {
                emitVertex(polygonIndex, v);
                emitVertex(polygonIndex, v + 1);
            }
        }

        if (!hasNormalElement && options.computeNormalsIfMissing && !vertices.empty())
        {
            ComputeNormalsIfMissingForGeometry(vertices, indices);
        }

        if (options.computeTangents && !vertices.empty())
        {
            ComputeTangentsForGeometry(vertices, indices);
        }
    }

    void FBXMeshLoader::LinkUnskinnedMeshToSkeleton(fbxsdk::FbxNode *node, const MeshNode<VertexMeshAnim> &meshNode, Ref<SkeletalMeshInstance> &meshInstance, MeshScene<VertexMeshAnim> &outScene, fbxsdk::FbxScene *fbxScene)
    {
        if (outScene.skeleton && !outScene.skeleton->joints.empty())
        {
            int32_t linkedJointIdx = -1;
            auto &nameMap = outScene.skeleton->nameToJointMap;

            // 1. Direct name match: node name == joint name
            if (nameMap.contains(meshNode.name))
            {
                linkedJointIdx = nameMap.at(meshNode.name);
                LOG_INFO("[FBX SKIN DEBUG] Non-skinned '{}' linked to same-name joint index {}", meshNode.name, linkedJointIdx);
            }
            else
            {
                // 2. Walk up the FBX node hierarchy looking for a joint-named ancestor
                FbxNode *parentWalk = node->GetParent();
                FbxNode *fbxRootN = fbxScene->GetRootNode();
                while (parentWalk && parentWalk != fbxRootN)
                {
                    const char *pNameC = parentWalk->GetName();
                    if (pNameC)
                    {
                        const std::string pName = pNameC;
                        if (nameMap.contains(pName))
                        {
                            linkedJointIdx = nameMap.at(pName);
                            LOG_INFO("[FBX SKIN DEBUG] Non-skinned '{}' linked to ancestor joint '{}' index {}",
                                meshNode.name, pName, linkedJointIdx);
                            break;
                        }
                    }
                    parentWalk = parentWalk->GetParent();
                }

                // 3. Root fallback: attach to skeleton root (joint 0)
                if (linkedJointIdx < 0)
                {
                    linkedJointIdx = 0;
                    LOG_WARN("[FBX SKIN DEBUG] Non-skinned '{}' has no matching joint ancestor — falling back to skeleton root (joint 0)", meshNode.name);
                }
            }

            meshInstance->linkedJointIndex = linkedJointIdx;
        }
    }

    template<MeshVertex VertexType_T>
    int FBXMeshLoader::ProcessMaterialAndTextures(fbxsdk::FbxNode *node, MeshScene<VertexType_T> &outScene, MaterialLoader &materialLoader, const std::filesystem::path &sourceDir, const std::string &meshStem, const MeshImportOptions &options)
    {
        if (!options.importMaterials)
        {
            if (materialLoader.materialIndices.contains(nullptr))
            {
                return materialLoader.materialIndices[nullptr];
            }
            Ref<Material> material = CreateDefaultMaterial("DefaultMaterial");
            const int idx = static_cast<int>(outScene.materials.size());
            outScene.materials.push_back(material);
            outScene.materialTextureMap.push_back({});
            materialLoader.materialIndices[nullptr] = idx;
            return idx;
        }

        FbxSurfaceMaterial *fbxMaterial = node->GetMaterialCount() > 0 ? node->GetMaterial(0) : nullptr;
        int sceneMaterialIndex = -1;

        if (materialLoader.materialIndices.contains(fbxMaterial))
        {
            sceneMaterialIndex = materialLoader.materialIndices[fbxMaterial];
        }
        else
        {
            Ref<Material> material = CreateMaterialFromFBX(fbxMaterial);
            sceneMaterialIndex = static_cast<int>(outScene.materials.size());

            std::array<MeshMaterialTextureMap, 5> textureMap{};
            if (fbxMaterial && options.importTextures)
            {
                TryLoadFBXTextureFromProperty(fbxMaterial, { "DiffuseColor", "Diffuse", "BaseColor" }, sourceDir, meshStem, "BaseColor", materialLoader, textureMap[0]);
                TryLoadFBXTextureFromProperty(fbxMaterial, { "EmissiveColor", "Emissive" }, sourceDir, meshStem, "Emissive", materialLoader, textureMap[1]);
                TryLoadFBXTextureFromProperty(fbxMaterial, { "SpecularColor", "Specular", "Metalness" }, sourceDir, meshStem, "MetallicRoughness", materialLoader, textureMap[2]);
                TryLoadFBXTextureFromProperty(fbxMaterial, { "NormalMap", "Bump", "Maya|TEX_normal_map" }, sourceDir, meshStem, "Normal", materialLoader, textureMap[3]);
                TryLoadFBXTextureFromProperty(fbxMaterial, { "AmbientOcclusion", "AO", "Occlusion" }, sourceDir, meshStem, "Occlusion", materialLoader, textureMap[4]);
            }

            outScene.materials.push_back(material);
            outScene.materialTextureMap.push_back(textureMap);
            materialLoader.materialIndices[fbxMaterial] = sceneMaterialIndex;
        }

        return sceneMaterialIndex;
    }

    template<MeshVertex VertexType_T>
    void FBXMeshLoader::BuildNode(FbxNode *node, FbxScene *fbxScene, MeshScene<VertexType_T> &outScene, MaterialLoader &materialLoader, JointLoader &jointLoader, const std::filesystem::path &sourceDir, const std::string &meshStem, int parentIdx, const glm::mat4 &parentGlobal, float scaleFactor, bool importSkinningData, const MeshImportOptions &options)
    {
        if (!node)
        {
            return;
        }

        const auto nodeIndex = static_cast<int>(outScene.nodes.size());
        outScene.nodes.emplace_back();

        MeshNode<VertexType_T> &meshNode = outScene.nodes[nodeIndex];
        meshNode.parent = parentIdx;
        const char *rawNodeName = node->GetName();
        meshNode.name = (rawNodeName && rawNodeName[0] != '\0') ? rawNodeName : std::format("Node_{}", nodeIndex);
        meshNode.local = ScaleTranslation(ToGlmMatrix(node->EvaluateLocalTransform()), scaleFactor);
        if (parentIdx < 0 && !Mat4NearEqual(parentGlobal, glm::mat4(1.0f)))
        {
            meshNode.local = parentGlobal * meshNode.local;
            meshNode.global = meshNode.local;
        }
        else
        {
            meshNode.global = parentGlobal * meshNode.local;
        }

        if (parentIdx >= 0)
        {
            outScene.nodes[parentIdx].children.push_back(nodeIndex);
        }
        else
        {
            outScene.roots.push_back(nodeIndex);
        }

        if (FbxMesh *fbxMesh = node->GetMesh())
        {
            std::vector<VertexType_T> vertices;
            std::vector<uint32_t> indices;

            FbxAMatrix meshGeom = BuildNodeGeometricMatrix(node);

            // Extract bone influences for skinning
            size_t influencedControlPoints = 0;
            std::vector<FBXBoneInfluence> controlPointInfluence;
            bool isSkinned = false;

            if constexpr (std::is_same_v<VertexType_T, VertexMeshAnim>)
            {
                controlPointInfluence.resize(static_cast<size_t>(fbxMesh->GetControlPointsCount()));

                const bool hasSkinDeformer = fbxMesh->GetDeformerCount(FbxDeformer::eSkin) > 0;
                isSkinned = importSkinningData && hasSkinDeformer;
                LOG_INFO("[FBX SKIN DEBUG] Node='{}' parent='{}' mesh='{}' skinned={} deformers={} cpCount={}",
                    meshNode.name,
                    (parentIdx >= 0 ? outScene.nodes[parentIdx].name : std::string("<root>")),
                    (fbxMesh->GetName() ? std::string(fbxMesh->GetName()) : std::string("<unnamed>")),
                    isSkinned, fbxMesh->GetDeformerCount(FbxDeformer::eSkin),
                    fbxMesh->GetControlPointsCount());

                if (isSkinned)
                {
                    auto skin = static_cast<FbxSkin *>(fbxMesh->GetDeformer(0, FbxDeformer::eSkin));
                    if (skin && skin->GetClusterCount() > 0)
                    {
                        LOG_INFO("[FBX SKIN DEBUG] Node='{}' firstSkinClusters={}", meshNode.name, skin->GetClusterCount());
                    }
                }

                ExtractBonesAndWeights(fbxMesh, meshNode, controlPointInfluence, outScene, jointLoader, scaleFactor, importSkinningData);

                for (const FBXMeshLoader::FBXBoneInfluence &influence : controlPointInfluence)
                {
                    float wsum = 0.0f;
                    for (float w : influence.weights)
                    {
                        wsum += w;
                    }

                    if (wsum > 0.00001f)
                    {
                        influencedControlPoints++;
                    }
                }

                if (isSkinned)
                {
                    LOG_INFO("[FBX SKIN DEBUG] Node='{}' influencedCP={}/{}", meshNode.name, influencedControlPoints, controlPointInfluence.size());
                }

                ProcessMeshGeometry(fbxMesh, meshGeom, scaleFactor, controlPointInfluence, importSkinningData, options, vertices, indices);
            }
            else
            {
                ProcessMeshGeometry(fbxMesh, meshGeom, scaleFactor, {}, false, options, vertices, indices);
            }

            if (!vertices.empty() && !indices.empty())
            {
                bool keepBakedForSkeleton = false;
                if constexpr (SkeletalMeshVertex<VertexType_T>)
                {
                    keepBakedForSkeleton = (outScene.skeleton != nullptr);
                }
                const bool bakeNodeTransforms = options.bakeNodeTransforms || keepBakedForSkeleton;

                if (bakeNodeTransforms)
                {
                    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(meshNode.global)));
                    for (auto &vertex : vertices)
                    {
                        vertex.position  = glm::vec3(meshNode.global * glm::vec4(vertex.position, 1.0f));
                        vertex.normal    = SafeNormalize(normalMatrix * vertex.normal, vertex.normal);
                        vertex.tangent   = SafeNormalize(normalMatrix * vertex.tangent, vertex.tangent);
                        vertex.bitangent = SafeNormalize(normalMatrix * vertex.bitangent, vertex.bitangent);
                    }
                    LOG_INFO("[FBX SKIN DEBUG] Node='{}' vertices pre-baked to model space", meshNode.name);
                }

                int sceneMaterialIndex = ProcessMaterialAndTextures(node, outScene, materialLoader, sourceDir, meshStem, options);

                std::string instanceName = meshNode.name;
                if (instanceName.empty() && fbxMesh->GetName() && fbxMesh->GetName()[0] != '\0')
                    instanceName = fbxMesh->GetName();
                if (instanceName.empty() && sceneMaterialIndex >= 0 && sceneMaterialIndex < static_cast<int>(outScene.materials.size()) && outScene.materials[sceneMaterialIndex])
                    instanceName = outScene.materials[sceneMaterialIndex]->name;
                if (instanceName.empty())
                    instanceName = std::format("Mesh_{}", outScene.flatMeshes.size());

                Ref<MeshPrimitive<VertexType_T>> primitive = MeshPrimitive<VertexType_T>::Create(vertices, indices);
                Ref<MeshInstanceFor<VertexType_T>> meshInstance = MeshInstanceFor<VertexType_T>::Create(instanceName, primitive);
                meshInstance->local = bakeNodeTransforms ? glm::mat4(1.0f) : meshNode.local;
                meshInstance->global = bakeNodeTransforms ? glm::mat4(1.0f) : meshNode.global;

                if constexpr (SkeletalMeshVertex<VertexType_T>)
                {
                    meshInstance->isSkinned = isSkinned;
                    if (influencedControlPoints == 0)
                    {
                        LinkUnskinnedMeshToSkeleton(node, meshNode, meshInstance, outScene, fbxScene);
                    }
                }

                outScene.nodes[nodeIndex].meshes.push_back(meshInstance);
                outScene.flatMeshes.push_back(meshInstance);

                outScene.materialMap[static_cast<int>(outScene.flatMeshes.size()) - 1] = sceneMaterialIndex;
            }
        }

        const glm::mat4 nodeGlobal = outScene.nodes[nodeIndex].global;
        for (int i = 0; i < node->GetChildCount(); ++i)
        {
            BuildNode(node->GetChild(i), fbxScene, outScene, materialLoader, jointLoader, sourceDir, meshStem, nodeIndex, nodeGlobal, scaleFactor, importSkinningData, options);
        }
    }

    Ref<Skeleton> FBXMeshLoader::LoadSkeleton(fbxsdk::FbxScene *fbxScene, JointLoader &outJointResult, float scaleFactor)
    {
        if (!fbxScene)
        {
            return nullptr;
        }

        Ref<Skeleton> skeleton = CreateRef<Skeleton>();

        FbxNode *rootNode = fbxScene->GetRootNode();
        if (rootNode)
        {
            for (int i = 0; i < rootNode->GetChildCount(); ++i)
            {
                SkeletonBuildHierarchy(rootNode->GetChild(i), skeleton, outJointResult, scaleFactor);
            }
        }

        if (skeleton->joints.empty())
        {
            skeleton.reset();
        }

        return skeleton;
    }

    void FBXMeshLoader::LoadAnimations(fbxsdk::FbxScene *fbxScene, const Ref<Skeleton> &skeleton, JointMap &jointNodes, std::vector<Ref<SkeletalAnimation>> &outAnimations, float scaleFactor, const MeshImportOptions &options, const std::string &sourceStem)
    {
        if (!fbxScene || !skeleton)
        {
            return;
        }

        const double frameRate = FbxTime::GetFrameRate(fbxScene->GetGlobalSettings().GetTimeMode());
        const float ticksPerSecond = options.animationSampleRate > 0.0f
            ? options.animationSampleRate
            : (frameRate > 0.0 ? static_cast<float>(frameRate) : 30.0f);

        int validStackOrdinal = 0;
        for (int stackIndex = 0; stackIndex < fbxScene->GetSrcObjectCount<FbxAnimStack>(); ++stackIndex)
        {
            auto animStack = fbxScene->GetSrcObject<FbxAnimStack>(stackIndex);
            if (!animStack || animStack->GetMemberCount<FbxAnimLayer>() == 0)
            {
                continue;
            }

            if (!IsAnimationIndexSelected(options, validStackOrdinal++))
            {
                continue;
            }

            auto layer = animStack->GetMember<FbxAnimLayer>(0);
            if (!layer)
            {
                continue;
            }

            // Ensure evaluator reads transforms from the current animation stack.
            fbxScene->SetCurrentAnimationStack(animStack);

            FbxTimeSpan timeSpan = animStack->GetLocalTimeSpan();
            const double startSeconds = timeSpan.GetStart().GetSecondDouble();
            const double endSeconds = timeSpan.GetStop().GetSecondDouble();

            Ref<SkeletalAnimation> animation = CreateRef<SkeletalAnimation>();
            const std::string rawAnimName = (animStack->GetName() && animStack->GetName()[0] != '\0') ? animStack->GetName() : "FBXAnimation";
            animation->name = BuildScopedAnimationName(sourceStem, rawAnimName, "FBXAnimation");
            animation->ticksPerSeconds = ticksPerSecond;
            animation->duration = std::max(0.0f, static_cast<float>((endSeconds - startSeconds) * ticksPerSecond));

            for (size_t jointIndex = 0; jointIndex < skeleton->joints.size(); ++jointIndex)
            {
                const Joint &joint = skeleton->joints[jointIndex];
                if (!jointNodes.contains(joint.name))
                {
                    continue;
                }

                FbxNode *node = jointNodes[joint.name];
                std::set<FbxLongLong> keyTicks;

                auto collectTicks = [&keyTicks](FbxAnimCurve *curve)
                {
                    if (!curve)
                    {
                        return;
                    }

                    for (int keyIndex = 0; keyIndex < curve->KeyGetCount(); ++keyIndex)
                    {
                        keyTicks.insert(curve->KeyGetTime(keyIndex).Get());
                    }
                };

                collectTicks(node->LclTranslation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_X));
                collectTicks(node->LclTranslation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Y));
                collectTicks(node->LclTranslation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Z));

                collectTicks(node->LclRotation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_X));
                collectTicks(node->LclRotation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Y));
                collectTicks(node->LclRotation.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Z));

                collectTicks(node->LclScaling.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_X));
                collectTicks(node->LclScaling.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Y));
                collectTicks(node->LclScaling.GetCurve(layer, FBXSDK_CURVENODE_COMPONENT_Z));

                // Some FBX files store animation in evaluator-driven transforms with sparse/no explicit curve keys.
                // In that case, sample uniformly across the clip range so channels are still populated.
                if (keyTicks.size() <= 1 && endSeconds > startSeconds)
                {
                    const int sampleCount = std::max(2, static_cast<int>(std::ceil((endSeconds - startSeconds) * ticksPerSecond)) + 1);
                    for (int sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex)
                    {
                        const double alpha = sampleCount > 1 ? static_cast<double>(sampleIndex) / static_cast<double>(sampleCount - 1) : 0.0;
                        const double sampleSeconds = startSeconds + (endSeconds - startSeconds) * alpha;

                        FbxTime sampleTime;
                        sampleTime.SetSecondDouble(sampleSeconds);
                        keyTicks.insert(sampleTime.Get());
                    }

                    LOG_INFO("[FBX Loader] Fallback-sampled clip '{}' joint '{}' with {} samples (sparse keys)",
                        animation->name, joint.name, sampleCount);
                }

                if (keyTicks.empty())
                {
                    continue;
                }

                AnimationChannel channel{};
                channel.jointName = joint.name;
                channel.translationKeys.frames.reserve(keyTicks.size());
                channel.rotationKeys.frames.reserve(keyTicks.size());
                channel.scaleKeys.frames.reserve(keyTicks.size());

                for (const FbxLongLong tick : keyTicks)
                {
                    FbxTime sampleTime;
                    sampleTime.Set(tick);

                    const float timestamp = static_cast<float>((sampleTime.GetSecondDouble() - startSeconds) * ticksPerSecond);
                    const glm::mat4 localMatrix = ToGlmMatrix(node->EvaluateLocalTransform(sampleTime));

                    Transform decomposed;
                    Transform::Decompose(localMatrix, decomposed);

                    channel.translationKeys.AddFrame({ decomposed.translation * scaleFactor, timestamp });
                    channel.rotationKeys.AddFrame({ decomposed.rotation, timestamp });
                    channel.scaleKeys.AddFrame({ decomposed.scale, timestamp });
                }

                animation->channels[(int)jointIndex] = std::move(channel);
            }

            if (!animation->channels.empty())
            {
                outAnimations.push_back(animation);
            }
        }
    }

    int32_t FBXMeshLoader::SkeletonFindOrAddJoint(fbxsdk::FbxNode *jointNode, const Ref<Skeleton> &skeleton, JointLoader &outJointResult, float scaleFactor)
    {
        if (!jointNode || !skeleton)
        {
            return -1;
        }

        const std::string jointName = jointNode->GetName() ? jointNode->GetName() : "";
        if (jointName.empty())
        {
            return -1;
        }

        if (outJointResult.jointNameToIndex.contains(jointName))
        {
            return outJointResult.jointNameToIndex[jointName];
        }

        // Reuse existing skeleton joints when loading animations onto an already-populated skeleton.
        if (auto existingIt = skeleton->nameToJointMap.find(jointName); existingIt != skeleton->nameToJointMap.end())
        {
            outJointResult.jointNameToIndex[jointName] = existingIt->second;
            outJointResult.jointNodes[jointName] = jointNode;
            return existingIt->second;
        }

        int32_t parentJointId = -1;
        FbxNode *parentNode = jointNode->GetParent();
        if (parentNode && jointNode->GetScene() && parentNode != jointNode->GetScene()->GetRootNode())
        {
            parentJointId = SkeletonFindOrAddJoint(parentNode, skeleton, outJointResult, scaleFactor);
        }

        Joint joint{};
        joint.id = static_cast<int32_t>(skeleton->joints.size());
        joint.parentJointId = parentJointId;
        joint.name = jointName;
        joint.localTransform = ScaleTranslation(ToGlmMatrix(jointNode->EvaluateLocalTransform()), scaleFactor);

        Transform::Decompose(joint.localTransform, joint.defaultTransform);

        joint.globalTransform = glm::mat4(1.0f);
        joint.inverseBindPose = glm::mat4(1.0f);

        skeleton->nameToJointMap[joint.name] = joint.id;
        skeleton->joints.push_back(joint);
        outJointResult.jointNameToIndex[joint.name] = joint.id;

        outJointResult.jointNodes[joint.name] = jointNode;

        return joint.id;
    }

    void FBXMeshLoader::SkeletonBuildHierarchy(fbxsdk::FbxNode *node, const Ref<Skeleton> &skeleton, JointLoader &outJointResult, float scaleFactor)
    {
        if (!node)
        {
            return;
        }

        FbxNodeAttribute *attribute = node->GetNodeAttribute();
        if (attribute && attribute->GetAttributeType() == FbxNodeAttribute::eSkeleton)
        {
            SkeletonFindOrAddJoint(node, skeleton, outJointResult, scaleFactor);
        }

        for (int i = 0; i < node->GetChildCount(); ++i)
        {
            SkeletonBuildHierarchy(node->GetChild(i), skeleton, outJointResult, scaleFactor);
        }
    }
#else
    template<MeshVertex VertexType_T>
    void FBXMeshLoader::LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &, AssetManager *, bool, const MeshImportOptions &)
    {
        LOG_ERROR("[FBX Loader] Raw .fbx loading is not supported on Android: '{}'", filename);
    }

    MeshAssetInspection FBXMeshLoader::InspectFile(const std::string &filename, AssetManager *)
    {
        MeshAssetInspection inspection;
        inspection.valid = false;
        inspection.errorMessage = "Raw .fbx inspection is not supported on Android: " + filename;
        return inspection;
    }

    void FBXMeshLoader::LoadSkeletonOnly(const std::string &filename, Ref<Skeleton> &, AssetManager *, const MeshImportOptions &)
    {
        LOG_ERROR("[FBX Loader] Raw .fbx skeleton loading is not supported on Android: '{}'", filename);
    }

    void FBXMeshLoader::LoadAnimationsOnly(const std::string &filename, Ref<Skeleton>, std::vector<Ref<SkeletalAnimation>> &, AssetManager *, const MeshImportOptions &)
    {
        LOG_ERROR("[FBX Loader] Raw .fbx animation loading is not supported on Android: '{}'", filename);
    }
#endif

    template<MeshVertex VertexType_T>
    void MeshLoader::LoadSceneGraph(const std::string &filename, MeshScene<VertexType_T> &outScene, AssetManager *assetManager, const MeshImportOptions &options)
    {
        const std::string extension = ToLowerCopy(std::filesystem::path(filename).extension().string());
        if (extension == ".fbx")
        {
            FBXMeshLoader::LoadSceneGraph<VertexType_T>(filename, outScene, assetManager, true, options);
        }
        else if (extension == ".gltf" || extension == ".glb")
        {
            GLTFMeshLoader::LoadSceneGraph<VertexType_T>(filename, outScene, assetManager, options);
        }
        else
        {
            LOG_ASSERT(false, "[Mesh Loader] Unknown mesh type!");
        }
    }

    MeshAssetInspection MeshLoader::InspectFile(const std::string &filename, AssetManager *assetManager)
    {
        const std::string extension = ToLowerCopy(std::filesystem::path(filename).extension().string());
        if (extension == ".fbx")
        {
            return FBXMeshLoader::InspectFile(filename, assetManager);
        }
        if (extension == ".gltf" || extension == ".glb")
        {
            return GLTFMeshLoader::InspectFile(filename);
        }

        MeshAssetInspection inspection;
        inspection.valid = false;
        inspection.errorMessage = "Unsupported 3D asset format";
        return inspection;
    }

    template void MeshLoader::LoadSceneGraph<VertexMeshStatic>(const std::string &filename, MeshScene<VertexMeshStatic> &outScene, AssetManager *assetManager, const MeshImportOptions &options);
    template void MeshLoader::LoadSceneGraph<VertexMeshAnim>(const std::string &filename, MeshScene<VertexMeshAnim> &outScene, AssetManager *assetManager, const MeshImportOptions &options);
}
