// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "entity_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scripting/script_class.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/project/project.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/core/application.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene_manager.hpp"

namespace ignite
{
    static void SerializeScriptFieldValue(Serializer &sr, const std::string &name, const ScriptField &fieldDef, const ScriptInstanceField &field)
    {
        sr.AddKeyValue("Name", name);
        switch (fieldDef.Type)
        {
        case ScriptFieldType::Bool:
            sr.AddKeyValue("Value", field.GetValue<bool>());
            break;
        case ScriptFieldType::Char:
            sr.AddKeyValue("Value", static_cast<uint16_t>(field.GetValue<char16_t>()));
            break;
        case ScriptFieldType::Byte:
            sr.AddKeyValue("Value", static_cast<int>(field.GetValue<uint8_t>()));
            break;
        case ScriptFieldType::SByte:
            sr.AddKeyValue("Value", static_cast<int>(field.GetValue<int8_t>()));
            break;
        case ScriptFieldType::Short:
            sr.AddKeyValue("Value", static_cast<int>(field.GetValue<int16_t>()));
            break;
        case ScriptFieldType::UShort:
            sr.AddKeyValue("Value", static_cast<int>(field.GetValue<uint16_t>()));
            break;
        case ScriptFieldType::Int:
            sr.AddKeyValue("Value", field.GetValue<int32_t>());
            break;
        case ScriptFieldType::UInt:
            sr.AddKeyValue("Value", field.GetValue<uint32_t>());
            break;
        case ScriptFieldType::Long:
            sr.AddKeyValue("Value", field.GetValue<int64_t>());
            break;
        case ScriptFieldType::ULong:
            sr.AddKeyValue("Value", field.GetValue<uint64_t>());
            break;
        case ScriptFieldType::Float:
            sr.AddKeyValue("Value", field.GetValue<float>());
            break;
        case ScriptFieldType::Double:
            sr.AddKeyValue("Value", field.GetValue<double>());
            break;
        case ScriptFieldType::String:
            sr.AddKeyValue("Value", field.GetValue<std::string>());
            break;
        case ScriptFieldType::Vector2:
            sr.AddKeyValue("Value", field.GetValue<glm::vec2>());
            break;
        case ScriptFieldType::Vector3:
            sr.AddKeyValue("Value", field.GetValue<glm::vec3>());
            break;
        case ScriptFieldType::Vector4:
        case ScriptFieldType::Color:
            sr.AddKeyValue("Value", field.GetValue<glm::vec4>());
            break;
        case ScriptFieldType::Quat:
            sr.AddKeyValue("Value", field.GetValue<glm::quat>());
            break;
        case ScriptFieldType::Entity:
        case ScriptFieldType::Asset:
            sr.AddKeyValue("Value", field.GetValue<uint64_t>());
            break;
        case ScriptFieldType::Enum:
            sr.AddKeyValue("Value", field.GetValue<int32_t>());
            break;
        default:
            break;
        }

        sr.AddKeyValue("Type", ScriptFieldTypeToString(field.field.Type));
    }

    static void DeserializeScriptFieldValue(JsonNode fieldNode, const std::string &name, const ScriptField &fieldDef, ScriptInstanceField &outField)
    {
        auto valueNode = fieldNode["Value"];

        outField.field = fieldDef;
        try
        {
            switch (fieldDef.Type)
            {
            case ScriptFieldType::Bool:
                outField.SetValue<bool>(valueNode.as<bool>());
                break;
            case ScriptFieldType::Char:
                outField.SetValue<char16_t>(static_cast<char16_t>(valueNode.as<uint16_t>()));
                break;
            case ScriptFieldType::Byte:
                outField.SetValue<uint8_t>(static_cast<uint8_t>(valueNode.as<int>()));
                break;
            case ScriptFieldType::SByte:
                outField.SetValue<int8_t>(static_cast<int8_t>(valueNode.as<int>()));
                break;
            case ScriptFieldType::Short:
                outField.SetValue<int16_t>(static_cast<int16_t>(valueNode.as<int>()));
                break;
            case ScriptFieldType::UShort:
                outField.SetValue<uint16_t>(static_cast<uint16_t>(valueNode.as<int>()));
                break;
            case ScriptFieldType::Int:
                outField.SetValue<int32_t>(valueNode.as<int32_t>());
                break;
            case ScriptFieldType::UInt:
                outField.SetValue<uint32_t>(valueNode.as<uint32_t>());
                break;
            case ScriptFieldType::Long:
                outField.SetValue<int64_t>(valueNode.as<int64_t>());
                break;
            case ScriptFieldType::ULong:
                outField.SetValue<uint64_t>(valueNode.as<uint64_t>());
                break;
            case ScriptFieldType::Float:
                outField.SetValue<float>(valueNode.as<float>());
                break;
            case ScriptFieldType::Double:
                outField.SetValue<double>(valueNode.as<double>());
                break;
            case ScriptFieldType::String:
                outField.SetValue<std::string>(valueNode.as<std::string>());
                break;
            case ScriptFieldType::Vector2:
                outField.SetValue<glm::vec2>(valueNode.as<glm::vec2>());
                break;
            case ScriptFieldType::Vector3:
                outField.SetValue<glm::vec3>(valueNode.as<glm::vec3>());
                break;
            case ScriptFieldType::Vector4:
            case ScriptFieldType::Color:
                outField.SetValue<glm::vec4>(valueNode.as<glm::vec4>());
                break;
            case ScriptFieldType::Quat:
                outField.SetValue<glm::quat>(valueNode.as<glm::quat>());
                break;
            case ScriptFieldType::Entity:
            case ScriptFieldType::Asset:
                outField.SetValue<uint64_t>(valueNode.as<uint64_t>());
                break;
            case ScriptFieldType::Enum:
                outField.SetValue<int32_t>(valueNode.as<int32_t>());
                break;
            default:
                break;
            }
        }
        catch (...)
        {
            LOG_WARN("[EntitySerializer] Failed to deserialize field '{}'", name);
        }

        auto typeNode = fieldNode["Type"].as<std::string>();
        outField.field.Type = ScriptFieldTypeFromString(typeNode);
    }

    static void SerializeLuaFieldEntry(Serializer &sr, const std::string &name, const LuaSerializedField &field)
    {
        sr.AddKeyValue("Name", name);
        sr.AddKeyValue("Type", ScriptFieldTypeToString(field.type));
        switch (field.type)
        {
            case ScriptFieldType::Bool:
                sr.AddKeyValue("Value", std::holds_alternative<bool>(field.value) ? std::get<bool>(field.value) : false);
                break;
            case ScriptFieldType::Int:
                sr.AddKeyValue("Value", std::holds_alternative<int32_t>(field.value) ? std::get<int32_t>(field.value) : int32_t(0));
                break;
            case ScriptFieldType::Float:
                sr.AddKeyValue("Value", std::holds_alternative<float>(field.value) ? std::get<float>(field.value) : 0.0f);
                break;
            case ScriptFieldType::String:
                sr.AddKeyValue("Value", std::holds_alternative<std::string>(field.value) ? std::get<std::string>(field.value) : std::string());
                break;
            case ScriptFieldType::Vector2:
                sr.AddKeyValue("Value", std::holds_alternative<glm::vec2>(field.value) ? std::get<glm::vec2>(field.value) : glm::vec2(0.0f));
                break;
            case ScriptFieldType::Vector3:
                sr.AddKeyValue("Value", std::holds_alternative<glm::vec3>(field.value) ? std::get<glm::vec3>(field.value) : glm::vec3(0.0f));
                break;
            case ScriptFieldType::Vector4:
            case ScriptFieldType::Color:
                sr.AddKeyValue("Value", std::holds_alternative<glm::vec4>(field.value) ? std::get<glm::vec4>(field.value) : glm::vec4(0.0f));
                break;
            case ScriptFieldType::Entity:
            case ScriptFieldType::Asset:
                sr.AddKeyValue("Value", std::holds_alternative<uint64_t>(field.value) ? std::get<uint64_t>(field.value) : uint64_t(0));
                break;
            case ScriptFieldType::Enum:
                if (std::holds_alternative<std::string>(field.value))
                    sr.AddKeyValue("Value", std::get<std::string>(field.value));
                else if (std::holds_alternative<int32_t>(field.value))
                    sr.AddKeyValue("Value", std::get<int32_t>(field.value));
                else
                    sr.AddKeyValue("Value", std::string());
                break;
            default:
                break;
        }
    }

    static bool DeserializeLuaFieldEntry(JsonNode fieldNode, std::string &outName, LuaSerializedField &outField)
    {
        JsonNode nameNode = fieldNode["Name"];
        JsonNode typeNode = fieldNode["Type"];
        JsonNode valueNode = fieldNode["Value"];
        if (!nameNode || !typeNode)
            return false;

        outName = nameNode.as<std::string>();
        outField.type = ScriptFieldTypeFromString(typeNode.as<std::string>());
        if (outField.type == ScriptFieldType::Invalid)
            return false;

        try
        {
            switch (outField.type)
            {
                case ScriptFieldType::Bool:
                    outField.value = valueNode.as<bool>();
                    break;
                case ScriptFieldType::Int:
                    outField.value = valueNode.as<int32_t>();
                    break;
                case ScriptFieldType::Float:
                    outField.value = valueNode.as<float>();
                    break;
                case ScriptFieldType::String:
                    outField.value = valueNode.as<std::string>();
                    break;
                case ScriptFieldType::Vector2:
                    outField.value = valueNode.as<glm::vec2>();
                    break;
                case ScriptFieldType::Vector3:
                    outField.value = valueNode.as<glm::vec3>();
                    break;
                case ScriptFieldType::Vector4:
                case ScriptFieldType::Color:
                    outField.value = valueNode.as<glm::vec4>();
                    break;
                case ScriptFieldType::Entity:
                case ScriptFieldType::Asset:
                    outField.value = valueNode.as<uint64_t>();
                    break;
                case ScriptFieldType::Enum:
                    if (valueNode.GetJson().is_string())
                        outField.value = valueNode.as<std::string>();
                    else
                        outField.value = valueNode.as<int32_t>();
                    break;
                default:
                    return false;
            }
        }
        catch (...)
        {
            LOG_WARN("[EntitySerializer] Failed to deserialize Lua field '{}'", outName);
            return false;
        }
        return true;
    }

    void EntitySerializer::SerializeEntity(Serializer &sr, Entity entity)
    {
        if (!entity.IsValid())
            return;

        const IDComponent &idComp = entity.GetComponent<IDComponent>();

        sr.BeginMap(); // START Entity
        {
            // ID Component
            sr.AddKeyValue("ID", idComp.uuid);
            sr.AddKeyValue("Name", idComp.name);
            sr.AddKeyValue("Type", EntityTypeFlagsToString(idComp.type));
            sr.AddKeyValue("Parent", idComp.parent);
            sr.AddKeyValue("Order", static_cast<uint32_t>(SceneManager::GetSiblingIndex(entity.GetScene(), idComp.uuid)));

            // Transform Component
            if (entity.HasComponent<TransformComponent>())
            {
                const auto &comp = entity.GetComponent<TransformComponent>();
                sr.BeginMap("Transform");
                {
                    sr.AddKeyValue("WorldTranslation", comp.world.translation);
                    sr.AddKeyValue("WorldRotation", comp.world.rotation);
                    sr.AddKeyValue("WorldScale", comp.world.scale);

                    sr.AddKeyValue("LocalTranslation", comp.local.translation);
                    sr.AddKeyValue("LocalRotation", comp.local.rotation);
                    sr.AddKeyValue("LocalScale", comp.local.scale);
                }
                sr.EndMap();
            }

            // Rendering Component
            if (entity.HasComponent<RenderingComponent>())
            {
                const auto &comp = entity.GetComponent<RenderingComponent>();
                sr.BeginMap("Rendering");
                {
                    sr.AddKeyValue("Visible", comp.visible);
                    sr.AddKeyValue("Mobility", static_cast<int>(comp.mobility));
                    sr.AddKeyValue("CastShadow", comp.castShadow);
                    sr.AddKeyValue("ReceiveShadow", comp.receiveShadow);
                    sr.AddKeyValue("ContributeGI", comp.contributeGI);
                    sr.AddKeyValue("ReceiveGI", comp.receiveGI);
                }
                sr.EndMap();
            }

            // Arrow Component
            if (entity.HasComponent<ArrowComponent>())
            {
                const auto &comp = entity.GetComponent<ArrowComponent>();
                sr.BeginMap("Arrow");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Length", comp.length);
                    sr.AddKeyValue("HeadSize", comp.headSize);
                    sr.AddKeyValue("EditorOnly", comp.editorOnly);
                }
                sr.EndMap();
            }

            // Directional Light
            if (entity.HasComponent<DirectionalLightComponent>())
            {
                const DirectionalLightComponent &comp = entity.GetComponent<DirectionalLightComponent>();
                sr.BeginMap("DirectionalLight");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("AngularRadius", comp.angularRadius);
                    sr.AddKeyValue("ShadowStrength", comp.shadowStrength);
                    sr.AddKeyValue("ShadowMinBias", comp.shadowMinBias);
                    sr.AddKeyValue("ShadowMaxBias", comp.shadowMaxBias);
                    sr.AddKeyValue("PCFRadius", comp.pcfRadius);
                    sr.AddKeyValue("ShadowDistance", comp.shadowDistance);
                    sr.AddKeyValue("ShadowResolution", comp.shadowResolution);
                    sr.AddKeyValue("CascadeShadow", comp.cascadeShadow);
                    sr.AddKeyValue("SoftShadows", comp.softShadows);
                    sr.AddKeyValue("BakeIndirect", comp.bakeIndirect);
                }
                sr.EndMap();
            }

            // Point Light
            if (entity.HasComponent<PointLightComponent>())
            {
                const PointLightComponent &comp = entity.GetComponent<PointLightComponent>();
                sr.BeginMap("PointLight");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("Range", comp.range);
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("BakeIndirect", comp.bakeIndirect);
                    sr.AddKeyValue("ConstantAttenuation", comp.constantAttenuation);
                    sr.AddKeyValue("LinearAttenuation", comp.linearAttenuation);
                    sr.AddKeyValue("QuadraticAttenuation", comp.quadraticAttenuation);
                    sr.AddKeyValue("CastShadow", comp.castShadow);
                    sr.AddKeyValue("BakeStaticShadow", comp.bakeStaticShadow);
                    sr.AddKeyValue("SoftShadows", comp.softShadows);
                    sr.AddKeyValue("ShadowStrength", comp.shadowStrength);
                    sr.AddKeyValue("ShadowBias", comp.shadowBias);
                    sr.AddKeyValue("PCFRadius", comp.pcfRadius);
                }
                sr.EndMap();
            }

            // Spot Light
            if (entity.HasComponent<SpotLightComponent>())
            {
                const SpotLightComponent &comp = entity.GetComponent<SpotLightComponent>();
                sr.BeginMap("SpotLight");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("Range", comp.range);
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("BakeIndirect", comp.bakeIndirect);
                    sr.AddKeyValue("ConstantAttenuation", comp.constantAttenuation);
                    sr.AddKeyValue("LinearAttenuation", comp.linearAttenuation);
                    sr.AddKeyValue("QuadraticAttenuation", comp.quadraticAttenuation);
                    sr.AddKeyValue("InnerConeAngle", comp.innerConeAngle);
                    sr.AddKeyValue("OuterConeAngle", comp.outerConeAngle);
                    sr.AddKeyValue("CastShadow", comp.castShadow);
                    sr.AddKeyValue("BakeStaticShadow", comp.bakeStaticShadow);
                    sr.AddKeyValue("SoftShadows", comp.softShadows);
                    sr.AddKeyValue("ShadowStrength", comp.shadowStrength);
                    sr.AddKeyValue("ShadowBias", comp.shadowBias);
                    sr.AddKeyValue("PCFRadius", comp.pcfRadius);
                }
                sr.EndMap();
            }

            // Irradiance Volume
            if (entity.HasComponent<IrradianceVolumeComponent>())
            {
                const IrradianceVolumeComponent &comp = entity.GetComponent<IrradianceVolumeComponent>();
                sr.BeginMap("IrradianceVolume");
                {
                    sr.AddKeyValue("Extents", comp.extents);
                    sr.AddKeyValue("Spacing", comp.spacing);
                    sr.AddKeyValue("Bounces", comp.bounces);
                    sr.AddKeyValue("CaptureResolution", comp.captureResolution);
                    sr.AddKeyValue("SHOrder", comp.shOrder);
                    sr.AddKeyValue("RuntimeMode", comp.runtimeMode);
                    sr.AddKeyValue("SkyVisibilitySplit", comp.skyVisibilitySplit);
                    sr.AddKeyValue("NormalBias", comp.normalBias);
                    sr.AddKeyValue("ViewBias", comp.viewBias);
                    sr.AddKeyValue("EdgeFade", comp.edgeFade);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("Priority", comp.priority);
                    sr.AddKeyValue("DynamicRelight", comp.dynamicRelight);
                    sr.AddKeyValue("RelightProbesPerFrame", comp.relightProbesPerFrame);
                    sr.AddKeyValue("RelightHysteresis", comp.relightHysteresis);
                    sr.AddKeyValue("BakedAsset", static_cast<uint64_t>(comp.bakedAsset));
                    sr.AddKeyValue("BakedAssetPath", comp.bakedAssetPath);
                    sr.AddKeyValue("BakeHash", comp.bakeHash);
                }
                sr.EndMap();
            }

            // Reflection Probe
            if (entity.HasComponent<ReflectionProbeComponent>())
            {
                const ReflectionProbeComponent &comp = entity.GetComponent<ReflectionProbeComponent>();
                sr.BeginMap("ReflectionProbe");
                {
                    sr.AddKeyValue("InfluenceExtents", comp.influenceExtents);
                    sr.AddKeyValue("ProjectionExtents", comp.projectionExtents);
                    sr.AddKeyValue("CaptureOffset", comp.captureOffset);
                    sr.AddKeyValue("BlendDistance", comp.blendDistance);
                    sr.AddKeyValue("Resolution", comp.resolution);
                    sr.AddKeyValue("Priority", comp.priority);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("Normalize", comp.normalize);
                    sr.AddKeyValue("NormalizationStrength", comp.normalizationStrength);
                    sr.AddKeyValue("BoxProjection", comp.boxProjection);
                    sr.AddKeyValue("ExcludeRadius", comp.excludeRadius);
                    sr.AddKeyValue("BakedAsset", static_cast<uint64_t>(comp.bakedAsset));
                    sr.AddKeyValue("BakedAssetPath", comp.bakedAssetPath);
                    sr.AddKeyValue("BakeHash", comp.bakeHash);
                }
                sr.EndMap();
            }

            // Camera
            if (entity.HasComponent<CameraComponent>())
            {
                const auto &comp = entity.GetComponent<CameraComponent>();
                sr.BeginMap("Camera");
                {
                    int projectionType = static_cast<int>(comp.camera.projectionType);
                    int aspectRatioPreset = static_cast<int>(comp.camera.GetAspectRatioPreset());
                    sr.AddKeyValue("ProjectionType", projectionType);
                    sr.AddKeyValue("AspectRatioPreset", aspectRatioPreset);
                    sr.AddKeyValue("OrthoSize", comp.camera.orthoSize);
                    sr.AddKeyValue("NearClip", comp.camera.nearPlane);
                    sr.AddKeyValue("FarClip", comp.camera.farPlane);
                    sr.AddKeyValue("Fov", comp.camera.fov);
                    sr.AddKeyValue("Primary", comp.primary);

                    sr.BeginMap("Lens");
                    {
                        sr.AddKeyValue("EnabledDOF", comp.camera.lens.enabledDOF);
                        sr.AddKeyValue("FocalLength", comp.camera.lens.focalLength);
                        sr.AddKeyValue("FocalDistance", comp.camera.lens.focalDistance);
                        sr.AddKeyValue("FStop", comp.camera.lens.fStop);
                        sr.AddKeyValue("FocusRange", comp.camera.lens.focusRange);
                        sr.AddKeyValue("BlurAmount", comp.camera.lens.blurAmount);
                    }
                    sr.EndMap();

                    sr.BeginMap("PostProcessing");
                    {
                        const PostProcessing &pp = comp.camera.postProcessing;
                        sr.AddKeyValue("EnableVignette", pp.enableVignette);
                        sr.AddKeyValue("EnableChromAb", pp.enableChromAb);
                        sr.AddKeyValue("EnableBloom", pp.enableBloom);
                        sr.AddKeyValue("EnableSSAO", pp.enableSSAO);
                        sr.AddKeyValue("DebugSSAO", pp.debugSSAO);

                        sr.AddKeyValue("BloomIntensity", pp.bloomIntensity);
                        sr.AddKeyValue("BloomThreshold", pp.bloomThreshold);
                        sr.AddKeyValue("BloomKnee", pp.bloomKnee);
                        sr.AddKeyValue("BloomRadius", pp.bloomRadius);
                        sr.AddKeyValue("BloomIterations", pp.bloomIterations);

                        sr.AddKeyValue("VignetteRadius", pp.vignetteRadius);
                        sr.AddKeyValue("VignetteSoftness", pp.vignetteSoftness);
                        sr.AddKeyValue("VignetteIntensity", pp.vignetteIntensity);
                        sr.AddKeyValue("VignetteColor", pp.vignetteColor);

                        sr.AddKeyValue("ChromAbAmount", pp.chromAbAmount);
                        sr.AddKeyValue("ChromAbRadial", pp.chromAbRadial);

                        sr.AddKeyValue("AoMode", static_cast<int>(pp.aoMode));
                        sr.AddKeyValue("AoRadius", pp.aoRadius);
                        sr.AddKeyValue("AoBias", pp.aoBias);
                        sr.AddKeyValue("AoIntensity", pp.aoIntensity);
                        sr.AddKeyValue("AoPower", pp.aoPower);

                        sr.AddKeyValue("SampleMethod", static_cast<int>(pp.sampleMethod));
                        sr.AddKeyValue("TAABlendFactor", pp.taaProperties.blendFactor);
                        sr.AddKeyValue("MSAASampleCount", pp.msaaProperties.sampleCount);
                        sr.AddKeyValue("FXAASubPixelQuality", pp.fxaaProperties.subpixQuality);
                        sr.AddKeyValue("FXAAEdgeThreshold", pp.fxaaProperties.edgeThreshold);
                        sr.AddKeyValue("FXAAEdgeThresholdMin", pp.fxaaProperties.edgeThresholdMin);

                        sr.AddKeyValue("TonemapMode", static_cast<int>(pp.tonemapMode));

                        sr.AddKeyValue("UpscalingMode", static_cast<int>(pp.upscalingMode));
                        sr.AddKeyValue("UpscaleSharpness", pp.upscaleSharpness);
                        sr.AddKeyValue("RenderScale", pp.renderScale);

                        sr.BeginMap("ColorGrading");
                        {
                            sr.AddKeyValue("Enabled", pp.colorGrading.enabled);
                            sr.AddKeyValue("Exposure", pp.colorGrading.exposure);
                            sr.AddKeyValue("Gamma", pp.colorGrading.gamma);
                            sr.AddKeyValue("Temperature", pp.colorGrading.temperature);
                            sr.AddKeyValue("Tint", pp.colorGrading.tint);
                            sr.AddKeyValue("Contrast", pp.colorGrading.contrast);
                            sr.AddKeyValue("Saturation", pp.colorGrading.saturation);
                            sr.AddKeyValue("Vibrance", pp.colorGrading.vibrance);
                            sr.AddKeyValue("Lift", pp.colorGrading.lift);
                            sr.AddKeyValue("GammaColor", pp.colorGrading.gammaColor);
                            sr.AddKeyValue("Gain", pp.colorGrading.gain);
                            sr.AddKeyValue("LUTTextureHandle", pp.colorGrading.lutTextureHandle);
                            sr.AddKeyValue("LUTIntensity", pp.colorGrading.lutIntensity);
                        }
                        sr.EndMap();

                        sr.BeginMap("AutoExposure");
                        {
                            sr.AddKeyValue("Enabled", pp.autoExposure.enabled);
                            sr.AddKeyValue("MinEV", pp.autoExposure.minEV);
                            sr.AddKeyValue("MaxEV", pp.autoExposure.maxEV);
                            sr.AddKeyValue("AdaptSpeedUp", pp.autoExposure.adaptSpeedUp);
                            sr.AddKeyValue("AdaptSpeedDown", pp.autoExposure.adaptSpeedDown);
                            sr.AddKeyValue("ExposureCompensation", pp.autoExposure.exposureCompensation);
                        }
                        sr.EndMap();
                    }
                    sr.EndMap();
                }
                sr.EndMap();
            }

            // Terrain Component
            if (entity.HasComponent<TerrainComponent>())
            {
                const auto &comp = entity.GetComponent<TerrainComponent>();
                sr.BeginMap("Terrain");
                {
                    sr.AddKeyValue("Resolution", comp.resolution);
                    sr.AddKeyValue("WorldSize", comp.worldSize);
                    sr.AddKeyValue("MaxHeight", comp.maxHeight);
                    sr.AddKeyValue("NoiseFreq", comp.noiseFrequency);
                    sr.AddKeyValue("NoiseSeed", comp.noiseSeed);
                    sr.AddKeyValue("ChunkCount", comp.chunkCount);
                    sr.AddKeyValue("LodLevels", comp.lodLevels);
                    sr.AddKeyValue("LodMaxPixelError", comp.lodMaxPixelError);
                    sr.AddKeyValue("LodBias", comp.lodBias);
                    sr.AddKeyValue("SkirtDepth", comp.skirtDepth);
                    sr.AddKeyValue("MaxVisibleDistance", comp.maxVisibleDistance);
                    sr.AddKeyValue("AutoRuleBlend", comp.autoRuleBlend);
                    sr.AddKeyValue("EnableFrustumCulling", comp.enableFrustumCulling);
                    sr.AddKeyValue("EnableHorizonCulling", comp.enableHorizonCulling);
                    sr.AddKeyValue("EnableHiZCulling", comp.enableHiZCulling);
                    sr.AddKeyValue("EnableRVT", comp.enableRVT);
                    sr.AddKeyValue("EnableTileStreaming", comp.enableTileStreaming);
                    sr.AddKeyValue("FoliageEnabled", comp.foliageEnabled);
                    sr.AddKeyValue("HeightmapHandle", static_cast<uint64_t>(comp.heightmapHandle));
                    sr.AddKeyValue("MaterialHandle", static_cast<uint64_t>(comp.materialHandle));

                    if (comp.heightmapHandle == AssetHandle(0) && comp.data && !comp.data->heightmap.empty())
                    {
                        sr.AddKeyValue("Heightmap", comp.data->heightmap);
                    }
                }
                sr.EndMap();
            }

            // Sprite 2D component
            if (entity.HasComponent<Sprite2DComponent>())
            {
                const auto &comp = entity.GetComponent<Sprite2DComponent>();
                sr.BeginMap("Sprite2D");
                {
                    sr.AddKeyValue("MaterialHandle", comp.materialHandle);
                    sr.AddKeyValue("Handle", comp.handle);
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("TilingFactor", comp.tilingFactor);
                    sr.AddKeyValue("UV0", comp.uv0);
                    sr.AddKeyValue("UV1", comp.uv1);
                    sr.AddKeyValue("FlipX", comp.flipX);
                    sr.AddKeyValue("FlipY", comp.flipY);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<Animator2DComponent>())
            {
                const auto &comp = entity.GetComponent<Animator2DComponent>();
                sr.BeginMap("Animator2D");
                {
                    sr.AddKeyValue("ControllerHandle", static_cast<uint64_t>(comp.controllerHandle));
                    sr.AddKeyValue("CurrentState", comp.currentStateName);
                }
                sr.EndMap();
            }

            // Circle 2D component
            if (entity.HasComponent<Circle2DComponent>())
            {
                const auto &comp = entity.GetComponent<Circle2DComponent>();
                sr.BeginMap("Circle2D");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Thickness", comp.thickness);
                    sr.AddKeyValue("Fade", comp.fade);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<PointLight2DComponent>())
            {
                const auto &comp = entity.GetComponent<PointLight2DComponent>();
                sr.BeginMap("PointLight2D");
                {
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Intensity", comp.intensity);
                    sr.AddKeyValue("Enabled", comp.enabled);
                }
                sr.EndMap();
            }

            // Rigidbody 2D
            if (entity.HasComponent<Rigidbody2DComponent>())
            {
                const auto &comp = entity.GetComponent<Rigidbody2DComponent>();
                sr.BeginMap("Rigidbody2D");
                {
                    sr.AddKeyValue("BodyType", static_cast<int>(comp.bodyType));
                    sr.AddKeyValue("LinearVelocity", comp.linearVelocity);
                    sr.AddKeyValue("AngularVelocity", comp.angularVelocity);
                    sr.AddKeyValue("GravityScale", comp.gravityScale);
                    sr.AddKeyValue("LinearDamping", comp.linearDamping);
                    sr.AddKeyValue("AngularDamping", comp.angularDamping);
                    sr.AddKeyValue("IsAwake", comp.isAwake);
                    sr.AddKeyValue("FixedRotation", comp.fixedRotation);
                    sr.AddKeyValue("AllowFastRotation", comp.allowFastRotation);
                    sr.AddKeyValue("IsEnabled", comp.isEnabled);
                    sr.AddKeyValue("Sleeping", comp.enableSleeping);
                }
                sr.EndMap();
            }

            // Box collider 2D
            if (entity.HasComponent<BoxCollider2DComponent>())
            {
                const auto &comp = entity.GetComponent<BoxCollider2DComponent>();
                sr.BeginMap("BoxCollider2D");
                {
                    sr.AddKeyValue("Size", comp.size);
                    sr.AddKeyValue("Offset", comp.offset);
                    sr.AddKeyValue("Restitution", comp.restitution);
                    sr.AddKeyValue("Friction", comp.friction);
                    sr.AddKeyValue("Density", comp.density);
                    sr.AddKeyValue("IsSensor", comp.isSensor);
                }
                sr.EndMap();
            }

            // Circle collider 2D
            if (entity.HasComponent<CircleCollider2DComponent>())
            {
                const auto &comp = entity.GetComponent<CircleCollider2DComponent>();
                sr.BeginMap("CircleCollider2D");
                {
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Restitution", comp.restitution);
                    sr.AddKeyValue("Friction", comp.friction);
                    sr.AddKeyValue("Density", comp.density);
                    sr.AddKeyValue("IsSensor", comp.isSensor);
                }
                sr.EndMap();
            }

            // Static Mesh
            if (entity.HasComponent<StaticMeshComponent>())
            {
                const auto &comp = entity.GetComponent<StaticMeshComponent>();
                sr.BeginMap("StaticMesh");
                {
                    sr.AddKeyValue("Handle", static_cast<uint64_t>(comp.handle));
                    if (comp.forcedLOD != -1)
                        sr.AddKeyValue("ForcedLOD", comp.forcedLOD);
                    if (comp.lodBias != 0.0f)
                        sr.AddKeyValue("LODBias", comp.lodBias);
                    if (!comp.materialOverrides.empty())
                    {
                        sr.BeginSequence("MaterialOverrides");
                        for (AssetHandle matHandle : comp.materialOverrides)
                        {
                            sr.AddValue(static_cast<uint64_t>(matHandle));
                        }
                        sr.EndSequence();
                    }
                }
                sr.EndMap();
            }

            // Skeletal Mesh
            if (entity.HasComponent<SkeletalMeshComponent>())
            {
                const auto &comp = entity.GetComponent<SkeletalMeshComponent>();
                sr.BeginMap("SkeletalMesh");
                {
                    sr.AddKeyValue("Handle", static_cast<uint64_t>(comp.handle));
                    sr.AddKeyValue("AnimatorHandle", static_cast<uint64_t>(comp.runtimeAnimatorHandle));
                    sr.AddKeyValue("UniqueAnimator", comp.uniqueAnimator);
                    sr.AddKeyValue("UsePhysicsRootMotion", comp.usePhysicsRootMotion);
                    if (!comp.materialOverrides.empty())
                    {
                        sr.BeginSequence("MaterialOverrides");
                        for (AssetHandle matHandle : comp.materialOverrides)
                        {
                            sr.AddValue(static_cast<uint64_t>(matHandle));
                        }
                        sr.EndSequence();
                    }

                    sr.BeginSequence("SocketAttachments");
                    for (const auto &[socketName, attachedMeshHandle] : comp.socketAttachments)
                    {
                        sr.BeginMap();
                        sr.AddKeyValue("SocketName", socketName);
                        sr.AddKeyValue("MeshHandle", static_cast<uint64_t>(attachedMeshHandle));
                        sr.EndMap();
                    }
                    sr.EndSequence();

                    if (comp.footIK.enabled)
                    {
                        sr.BeginMap("FootIK");
                        sr.AddKeyValue("Enabled", comp.footIK.enabled);
                        sr.AddKeyValue("Weight", comp.footIK.weight);
                        sr.AddKeyValue("RaycastUpOffset", comp.footIK.raycastUpOffset);
                        sr.AddKeyValue("RaycastDistance", comp.footIK.raycastDistance);
                        sr.AddKeyValue("FootHeightOffset", comp.footIK.footHeightOffset);
                        sr.AddKeyValue("PelvisJoint", comp.footIK.pelvisJoint);
                        sr.AddKeyValue("LeftHipJoint", comp.footIK.leftHipJoint);
                        sr.AddKeyValue("LeftKneeJoint", comp.footIK.leftKneeJoint);
                        sr.AddKeyValue("LeftFootJoint", comp.footIK.leftFootJoint);
                        sr.AddKeyValue("RightHipJoint", comp.footIK.rightHipJoint);
                        sr.AddKeyValue("RightKneeJoint", comp.footIK.rightKneeJoint);
                        sr.AddKeyValue("RightFootJoint", comp.footIK.rightFootJoint);
                        sr.EndMap();
                    }
                }
                sr.EndMap();
            }

            // Rigidbody
            if (entity.HasComponent<RigidbodyComponent>())
            {
                const auto &comp = entity.GetComponent<RigidbodyComponent>();
                sr.BeginMap("Rigidbody");
                {
                    sr.AddKeyValue("MotionQuality", static_cast<int>(comp.motionQuality));
                    sr.AddKeyValue("BodyType", static_cast<int>(comp.bodyType));
                    sr.AddKeyValue("Layer", comp.layer);
                    sr.AddKeyValue("UseGravity", comp.useGravity);
                    sr.AddKeyValue("RotateX", comp.rotateX);
                    sr.AddKeyValue("RotateY", comp.rotateY);
                    sr.AddKeyValue("RotateZ", comp.rotateZ);
                    sr.AddKeyValue("MoveX", comp.moveX);
                    sr.AddKeyValue("MoveY", comp.moveY);
                    sr.AddKeyValue("MoveZ", comp.moveZ);
                    sr.AddKeyValue("Mass", comp.mass);
                    sr.AddKeyValue("LinearVelocity", comp.linearVelocity);
                    sr.AddKeyValue("LinearDamping", comp.linearDamping);
                    sr.AddKeyValue("MaxLinearVelocity", comp.maxLinearVelocity);
                    sr.AddKeyValue("AngularVelocity", comp.angularVelocity);
                    sr.AddKeyValue("AngularDamping", comp.angularDamping);
                    sr.AddKeyValue("MaxAngularVelocity", comp.maxAngularVelocity);
                    sr.AddKeyValue("Restitution", comp.restitution);
                    sr.AddKeyValue("Friction", comp.friction);
                    sr.AddKeyValue("ApplyGyroscopicForce", comp.applyGyroscopicForce);
                    sr.AddKeyValue("AllowSleeping", comp.allowSleeping);
                    sr.AddKeyValue("IsSensor", comp.isSensor);
                    sr.AddKeyValue("RetainAcceleration", comp.retainAcceleration);
                    sr.AddKeyValue("GravityFactor", comp.gravityFactor);
                    sr.AddKeyValue("CenterMass", comp.centerMass);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<BoxColliderComponent>())
            {
                const auto &comp = entity.GetComponent<BoxColliderComponent>();
                sr.BeginMap("BoxCollider");
                {
                    sr.AddKeyValue("Scale", comp.scale);
                    sr.AddKeyValue("Center", comp.center);
                }
                sr.EndMap();
            }

            // SphereCollider
            if (entity.HasComponent<SphereColliderComponent>())
            {
                const auto &comp = entity.GetComponent<SphereColliderComponent>();
                sr.BeginMap("SphereCollider");
                {
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Center", comp.center);
                }
                sr.EndMap();
            }

            // CapsuleCollider
            if (entity.HasComponent<CapsuleColliderComponent>())
            {
                const auto &comp = entity.GetComponent<CapsuleColliderComponent>();
                sr.BeginMap("CapsuleCollider");
                {
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Height", comp.height);
                }
                sr.EndMap();
            }

            // CharacterController
            if (entity.HasComponent<CharacterControllerComponent>())
            {
                const auto &comp = entity.GetComponent<CharacterControllerComponent>();
                sr.BeginMap("CharacterController");
                {
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Height", comp.height);
                    sr.AddKeyValue("MaxStepHeight", comp.maxStepHeight);
                    sr.AddKeyValue("StickToFloorStepDown", comp.stickToFloorStepDown);
                    sr.AddKeyValue("MaxSlopeAngle", comp.maxSlopeAngle);
                    sr.AddKeyValue("Mass", comp.mass);
                    sr.AddKeyValue("Friction", comp.friction);
                    sr.AddKeyValue("GravityFactor", comp.gravityFactor);
                    sr.AddKeyValue("Layer", comp.layer);
                    sr.AddKeyValue("CoyoteTime", comp.coyoteTime);
                    sr.AddKeyValue("JumpBufferTime", comp.jumpBufferTime);
                    sr.AddKeyValue("AirControlFactor", comp.airControlFactor);
                    sr.AddKeyValue("SlopeSlideSpeed", comp.slopeSlideSpeed);
                    sr.AddKeyValue("InheritMovingPlatformRotation", comp.inheritMovingPlatformRotation);
                    sr.AddKeyValue("RootMotionMode", static_cast<int>(comp.rootMotionMode));
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Up", comp.up);
                    sr.AddKeyValue("LinearVelocity", comp.linearVelocity);
                }
                sr.EndMap();
            }

            // MeshCollider
            if (entity.HasComponent<MeshColliderComponent>())
            {
                const auto &comp = entity.GetComponent<MeshColliderComponent>();
                sr.BeginMap("MeshCollider");
                {
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Convex", comp.convex);
                    sr.BeginSequence("Vertices");
                    for (const auto &vertex : comp.vertices)
                    {
                        sr.AddValue(vertex);
                    }
                    sr.EndSequence();

                    sr.BeginSequence("Indices");
                    for (const auto &index : comp.indices)
                    {
                        sr.AddValue(index);
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }

            // PlaneCollider
            if (entity.HasComponent<PlaneColliderComponent>())
            {
                const auto &comp = entity.GetComponent<PlaneColliderComponent>();
                sr.BeginMap("PlaneCollider");
                {
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Scale", comp.scale);
                }
                sr.EndMap();
            }

            // HeightFieldCollider
            if (entity.HasComponent<HeightFieldColliderComponent>())
            {
                const auto &comp = entity.GetComponent<HeightFieldColliderComponent>();
                sr.BeginMap("HeightFieldCollider");
                {
                    sr.AddKeyValue("Center", comp.center);
                    sr.AddKeyValue("Scale", comp.scale);
                    sr.AddKeyValue("SampleCount", comp.sampleCount);
                    sr.BeginSequence("Heights");
                    for (const float h : comp.heights)
                    {
                        sr.AddValue(h);
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }

            // Physics Joint
            if (entity.HasComponent<PhysicsJointComponent>())
            {
                const auto &comp = entity.GetComponent<PhysicsJointComponent>();
                const auto &d = comp.desc;
                sr.BeginMap("PhysicsJoint");
                {
                    sr.AddKeyValue("ConnectedEntity", static_cast<uint64_t>(comp.connectedEntity));
                    sr.AddKeyValue("Type", physics::JointTypeToString(d.type));
                    sr.AddKeyValue("Space", d.space == physics::JointSpace::World ? "World" : "Local");
                    sr.AddKeyValue("Enabled", d.enabled);
                    sr.AddKeyValue("AutoConfigureConnected", d.autoConfigureConnected);
                    sr.AddKeyValue("LocalAnchorA", d.localAnchorA);
                    sr.AddKeyValue("LocalAxisA", d.localAxisA);
                    sr.AddKeyValue("LocalNormalA", d.localNormalA);
                    sr.AddKeyValue("LocalAnchorB", d.localAnchorB);
                    sr.AddKeyValue("LocalAxisB", d.localAxisB);
                    sr.AddKeyValue("LocalNormalB", d.localNormalB);
                    sr.AddKeyValue("BreakForce", d.breakForce);
                    sr.AddKeyValue("BreakTorque", d.breakTorque);
                    sr.AddKeyValue("MinDistance", d.minDistance);
                    sr.AddKeyValue("MaxDistance", d.maxDistance);
                    sr.AddKeyValue("EnableLimits", d.enableLimits);
                    sr.AddKeyValue("LimitsMin", d.limitsMin);
                    sr.AddKeyValue("LimitsMax", d.limitsMax);
                    sr.AddKeyValue("EnableSpring", d.enableSpring);
                    sr.AddKeyValue("SpringFrequency", d.springFrequency);
                    sr.AddKeyValue("SpringDamping", d.springDamping);
                    sr.AddKeyValue("MaxFriction", d.maxFriction);
                    sr.AddKeyValue("MotorState", physics::JointMotorStateToString(d.motorState));
                    sr.AddKeyValue("MotorTargetVelocity", d.motorTargetVelocity);
                    sr.AddKeyValue("MotorTargetPosition", d.motorTargetPosition);
                    sr.AddKeyValue("MaxMotorForce", d.maxMotorForce);
                    sr.AddKeyValue("MotorFrequency", d.motorFrequency);
                    sr.AddKeyValue("MotorDamping", d.motorDamping);
                    sr.AddKeyValue("HalfConeAngle", d.halfConeAngle);
                }
                sr.EndMap();
            }

            // Audio Source
            if (entity.HasComponent<AudioSourceComponent>())
            {
                const auto &comp = entity.GetComponent<AudioSourceComponent>();
                sr.BeginMap("AudioSource");
                {
                    sr.AddKeyValue("Handle", static_cast<uint64_t>(comp.handle));
                    sr.AddKeyValue("Volume", comp.volume);
                    sr.AddKeyValue("Pitch", comp.pitch);
                    sr.AddKeyValue("Pan", comp.pan);
                    sr.AddKeyValue("PlayOnStart", comp.playOnStart);
                    sr.AddKeyValue("Loop", comp.loop);
                    sr.AddKeyValue("Spatial", comp.spatial);
                    sr.AddKeyValue("MinDistance", comp.minDistance);
                    sr.AddKeyValue("MaxDistance", comp.maxDistance);
                    sr.AddKeyValue("RolloffMode", static_cast<int>(comp.rolloffMode));
                    sr.AddKeyValue("MixerBus", comp.mixerBus);
                    sr.AddKeyValue("EnableOcclusion", comp.enableOcclusion);
                    sr.AddKeyValue("OcclusionStrength", comp.occlusionStrength);
                    sr.AddKeyValue("OcclusionSmoothSpeed", comp.occlusionSmoothSpeed);

                    sr.BeginSequence("DSPs");
                    for (const auto &dsp : comp.dsps)
                    {
                        sr.BeginMap();
                        sr.AddKeyValue("Type", static_cast<int>(dsp.type));
                        sr.AddKeyValue("Enabled", dsp.enabled);

                        switch (dsp.type)
                        {
                            case AudioSourceComponent::DspType::Reverb:
                                sr.AddKeyValue("DecayTime", dsp.reverbDecayTime);
                                sr.AddKeyValue("EarlyDelay", dsp.reverbEarlyDelay);
                                sr.AddKeyValue("LateDelay", dsp.reverbLateDelay);
                                sr.AddKeyValue("HighFrequencyReference", dsp.reverbHighFrequencyReference);
                                sr.AddKeyValue("Diffusion", dsp.reverbDiffusion);
                                sr.AddKeyValue("Density", dsp.reverbDensity);
                                sr.AddKeyValue("LowShelfFrequency", dsp.reverbLowShelfGain);
                                sr.AddKeyValue("HighCut", dsp.reverbHighCut);
                                sr.AddKeyValue("DryLevel", dsp.reverbDryLevel);
                                sr.AddKeyValue("WetLevel", dsp.reverbWetLevel);
                                break;
                            case AudioSourceComponent::DspType::Distortion:
                                sr.AddKeyValue("Level", dsp.distortionLevel);
                                break;
                            case AudioSourceComponent::DspType::Chorus:
                                sr.AddKeyValue("Mix", dsp.chorusMix);
                                sr.AddKeyValue("Rate", dsp.chorusRate);
                                sr.AddKeyValue("Depth", dsp.chorusDepth);
                                break;
                            case AudioSourceComponent::DspType::Compressor:
                                sr.AddKeyValue("Threshold", dsp.compressorThreshold);
                                sr.AddKeyValue("Ratio", dsp.compressorRatio);
                                sr.AddKeyValue("Release", dsp.compressorRelease);
                                sr.AddKeyValue("GainMakeup", dsp.compressorGainMakeup);
                                sr.AddKeyValue("UseSidechain", dsp.compressorUseSidechain);
                                break;
                            case AudioSourceComponent::DspType::Delay:
                                sr.AddKeyValue("DelayMs", dsp.delayMs);
                                sr.AddKeyValue("Feedback", dsp.delayFeedback);
                                break;
                        }
                        sr.EndMap();
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }

            // Audio Listener
            if (entity.HasComponent<AudioListenerComponent>())
            {
                const auto &comp = entity.GetComponent<AudioListenerComponent>();
                sr.BeginMap("AudioListener");
                {
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("Primary", comp.primary);
                    sr.AddKeyValue("DopplerScale", comp.dopplerScale);
                    sr.AddKeyValue("DistanceFactor", comp.distanceFactor);
                    sr.AddKeyValue("RolloffScale", comp.rolloffScale);
                }
                sr.EndMap();
            }

            // World Environment
            if (entity.HasComponent<WorldEnvironment>())
            {
                const auto &comp = entity.GetComponent<WorldEnvironment>();
                sr.BeginMap("WorldEnvironment");
                {
                    sr.AddKeyValue("SkyType", static_cast<uint32_t>(comp.skyType));
                    sr.AddKeyValue("HDRHandle", static_cast<uint64_t>(comp.hdrHandle));
                    sr.AddKeyValue("EnableIBL", comp.enableIBL);
                    sr.AddKeyValue("Exposure", comp.exposure);
                    sr.AddKeyValue("Gamma", comp.gamma);
                    sr.AddKeyValue("Ambient", comp.ambient);
                    sr.AddKeyValue("FogDensity", comp.fogDensity);
                    sr.AddKeyValue("FogColor", comp.fogColor);
                    sr.AddKeyValue("FogStart", comp.fogStart);
                    sr.AddKeyValue("FogEnd", comp.fogEnd);

                    sr.AddKeyValue("RayleighScattering", comp.atmosphereParams.rayleighScattering);
                    sr.AddKeyValue("RayleighDensityH", comp.atmosphereParams.rayleighDensityH);
                    sr.AddKeyValue("MieScattering", comp.atmosphereParams.mieScattering);
                    sr.AddKeyValue("MieDensityH", comp.atmosphereParams.mieDensityH);
                    sr.AddKeyValue("MieG", comp.atmosphereParams.mieG);
                    sr.AddKeyValue("OzoneAbsorption", comp.atmosphereParams.ozoneAbsorption);
                    sr.AddKeyValue("PlanetRadius", comp.atmosphereParams.planetRadius);
                    sr.AddKeyValue("AtmosphereRadius", comp.atmosphereParams.atmosphereRadius);
                    sr.AddKeyValue("GroundAlbedo", comp.atmosphereParams.groundAlbedo);

                    sr.BeginMap("VolumetricFog");
                    {
                        const auto &vf = comp.volumetricFog;
                        sr.AddKeyValue("Enabled", vf.enabled);
                        sr.AddKeyValue("Density", vf.density);
                        sr.AddKeyValue("Scattering", vf.scattering);
                        sr.AddKeyValue("Absorption", vf.absorption);
                        sr.AddKeyValue("Anisotropy", vf.anisotropy);
                        sr.AddKeyValue("HeightFalloff", vf.heightFalloff);
                        sr.AddKeyValue("HeightOffset", vf.heightOffset);
                        sr.AddKeyValue("MaxDistance", vf.maxDistance);
                        sr.AddKeyValue("LightShaftIntensity", vf.lightShaftIntensity);
                        sr.AddKeyValue("TemporalBlend", vf.temporalBlend);
                        sr.AddKeyValue("Albedo", vf.albedo);
                    }
                    sr.EndMap();

                    sr.BeginMap("VolumetricClouds");
                    {
                        const auto &vc = comp.volumetricClouds;
                        sr.AddKeyValue("Enabled", vc.enabled);
                        sr.AddKeyValue("Coverage", vc.coverage);
                        sr.AddKeyValue("Density", vc.density);
                        sr.AddKeyValue("BottomAltitude", vc.cloudBottomAltitude);
                        sr.AddKeyValue("TopAltitude", vc.cloudTopAltitude);
                        sr.AddKeyValue("Scale", vc.scale);
                        sr.AddKeyValue("DetailScale", vc.detailScale);
                        sr.AddKeyValue("WindSpeed", vc.windSpeed);
                        sr.AddKeyValue("WindDirection", vc.windDirection);
                        sr.AddKeyValue("SilverLiningIntensity", vc.silverLiningIntensity);
                        sr.AddKeyValue("AmbientIntensity", vc.ambientIntensity);
                        sr.AddKeyValue("CloudColor", vc.cloudColor);
                        sr.AddKeyValue("MaxDistance", vc.maxDistance);
                        sr.AddKeyValue("TemporalBlend", vc.temporalBlend);
                    }
                    sr.EndMap();
                }
                sr.EndMap();
            }

            // Text Component
            if (entity.HasComponent<TextComponent>())
            {
                const auto &comp = entity.GetComponent<TextComponent>();
                sr.BeginMap("TextComponent");
                {
                    sr.AddKeyValue("FontHandle", comp.fontHandle);
                    sr.AddKeyValue("Material2DHandle", comp.material2dHandle);
                    sr.AddKeyValue("Text", comp.text);
                    sr.AddKeyValue("Color", comp.color);
                    sr.AddKeyValue("Kerning", comp.kerning);
                    sr.AddKeyValue("LineSpacing", comp.lineSpacing);
                    sr.AddKeyValue("FontSize", comp.fontSize);
                    sr.AddKeyValue("ScreenSpace", comp.screenSpace);
                    sr.AddKeyValue("Billboard", comp.billboard);
                    sr.AddKeyValue("CenterAlign", comp.centerAlign);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<WidgetComponent>())
            {
                const auto &comp = entity.GetComponent<WidgetComponent>();
                sr.BeginMap("WidgetComponent");
                {
                    sr.AddKeyValue("WidgetHandle", static_cast<uint64_t>(comp.widgetHandle));
                }
                sr.EndMap();
            }

            // Script component
            if (entity.HasComponent<ScriptComponent>())
            {
                const auto &comp = entity.GetComponent<ScriptComponent>();
                sr.BeginMap("Script");
                {
                    sr.AddKeyValue("ScriptHandle", static_cast<uint64_t>(comp.scriptHandle));
                    sr.AddKeyValue("ClassName", comp.className);
                    ScriptEngine *scriptEngine = ScriptEngine::GetInstance();
                    if (scriptEngine && scriptEngine->IsEntityClassExists(comp.className))
                    {
                        if (Ref<ScriptClass> scriptClass = scriptEngine->GetEntityClassByName(comp.className))
                        {
                            if (auto *instanceFields = scriptClass->GetInstanceFieldsById(entity.GetUUID()))
                            {
                                sr.BeginSequence("Fields");
                                for (const auto &[fieldName, instanceField] : *instanceFields)
                                {
                                    if (scriptClass->GetFields().contains(fieldName))
                                    {
                                        sr.BeginMap();
                                        const ScriptField &fieldDef = scriptClass->GetFields().at(fieldName);
                                        SerializeScriptFieldValue(sr, fieldName, fieldDef, instanceField);
                                        sr.EndMap();
                                    }
                                }
                                sr.EndSequence();
                            }
                        }
                    }
                }
                sr.EndMap();
            }

            if (entity.HasComponent<LuaScriptComponent>())
            {
                const auto &comp = entity.GetComponent<LuaScriptComponent>();
                sr.BeginMap("LuaScript");
                sr.AddKeyValue("ScriptHandle", static_cast<uint64_t>(comp.scriptHandle));
                sr.AddKeyValue("ScriptPath", comp.scriptPath.generic_string());
                if (!comp.fields.empty())
                {
                    std::vector<std::string> sortedNames;
                    sortedNames.reserve(comp.fields.size());
                    for (const auto &[fieldName, _] : comp.fields)
                        sortedNames.push_back(fieldName);
                    std::sort(sortedNames.begin(), sortedNames.end());

                    sr.BeginSequence("Fields");
                    for (const std::string &fieldName : sortedNames)
                    {
                        sr.BeginMap();
                        SerializeLuaFieldEntry(sr, fieldName, comp.fields.at(fieldName));
                        sr.EndMap();
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }

            if (entity.HasComponent<PrefabComponent>())
            {
                const auto &comp = entity.GetComponent<PrefabComponent>();
                sr.BeginMap("PrefabComponent");
                {
                    sr.AddKeyValue("PrefabHandle", static_cast<uint64_t>(comp.prefabHandle));
                    sr.AddKeyValue("PrefabEntityUUID", static_cast<uint64_t>(comp.prefabEntityUUID));
                    sr.AddKeyValue("IsRoot", comp.isRoot);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<NetworkIdentityComponent>())
            {
                const auto &comp = entity.GetComponent<NetworkIdentityComponent>();
                sr.BeginMap("NetworkIdentityComponent");
                {
                    sr.AddKeyValue("IsLocalPlayer", comp.isLocalPlayer);
                    sr.AddKeyValue("Replicate", comp.replicate);
                    sr.AddKeyValue("SyncComponentsMask", comp.syncComponentsMask);
                    sr.AddKeyValue("Prefab", comp.prefab);
                }
                sr.EndMap();
            }

            // Particle System Component
            if (entity.HasComponent<ParticleSystemComponent>())
            {
                const auto &comp = entity.GetComponent<ParticleSystemComponent>();
                sr.BeginMap("ParticleSystem");
                {
                    sr.AddKeyValue("IsPlaying", comp.isPlaying);
                    sr.AddKeyValue("EmitterType", static_cast<uint32_t>(comp.settings.type));
                    sr.AddKeyValue("BlendMode", static_cast<uint32_t>(comp.settings.blendMode));
                    sr.AddKeyValue("MaxParticles", comp.settings.maxParticles);
                    sr.AddKeyValue("EmissionRate", comp.settings.emissionRate);
                    sr.AddKeyValue("LifetimeMin", comp.settings.lifetimeMin);
                    sr.AddKeyValue("LifetimeMax", comp.settings.lifetimeMax);
                    sr.AddKeyValue("VelocityMin", comp.settings.velocityMin);
                    sr.AddKeyValue("VelocityMax", comp.settings.velocityMax);
                    sr.AddKeyValue("Acceleration", comp.settings.acceleration);
                    sr.AddKeyValue("Drag", comp.settings.drag);
                    sr.AddKeyValue("StartColor", comp.settings.startColor);
                    sr.AddKeyValue("EndColor", comp.settings.endColor);
                    sr.AddKeyValue("StartSize", comp.settings.startSize);
                    sr.AddKeyValue("EndSize", comp.settings.endSize);
                    sr.AddKeyValue("RotationSpeedMin", comp.settings.rotationSpeedMin);
                    sr.AddKeyValue("RotationSpeedMax", comp.settings.rotationSpeedMax);
                    sr.AddKeyValue("SpawnRadius", comp.settings.spawnRadius);
                    sr.AddKeyValue("VelocityAlignment", comp.settings.velocityAlignment);
                    sr.AddKeyValue("TextureHandle", static_cast<uint64_t>(comp.settings.textureHandle));
                }
                sr.EndMap();
            }

            // NavMesh Component
            if (entity.HasComponent<NavMeshComponent>())
            {
                const auto &comp = entity.GetComponent<NavMeshComponent>();
                sr.BeginMap("NavMesh");
                {
                    sr.AddKeyValue("AutoBakeOnStart", comp.autoBakeOnStart);
                    sr.AddKeyValue("DrawDebug", comp.drawDebug);
                    sr.AddKeyValue("CellSize", comp.settings.cellSize);
                    sr.AddKeyValue("AgentRadius", comp.settings.agentRadius);
                    sr.AddKeyValue("AgentHeight", comp.settings.agentHeight);
                    sr.AddKeyValue("MaxSlopeDegrees", comp.settings.maxSlopeDegrees);
                    sr.AddKeyValue("MaxStepHeight", comp.settings.maxStepHeight);
                    sr.AddKeyValue("LayerMask", comp.settings.layerMask);
                    sr.AddKeyValue("StaticOnly", comp.settings.staticOnly);
                    sr.AddKeyValue("SkipSensors", comp.settings.skipSensors);
                    sr.AddKeyValue("IncludeWithoutRigidbody", comp.settings.includeWithoutRigidbody);
                    sr.AddKeyValue("BoundsMin", comp.settings.boundsMin);
                    sr.AddKeyValue("BoundsMax", comp.settings.boundsMax);
                }
                sr.EndMap();
            }

            // NavAgent Component
            if (entity.HasComponent<NavAgentComponent>())
            {
                const auto &comp = entity.GetComponent<NavAgentComponent>();
                sr.BeginMap("NavAgent");
                {
                    sr.AddKeyValue("Radius", comp.radius);
                    sr.AddKeyValue("Height", comp.height);
                    sr.AddKeyValue("MaxSpeed", comp.maxSpeed);
                    sr.AddKeyValue("Acceleration", comp.acceleration);
                    sr.AddKeyValue("StoppingDistance", comp.stoppingDistance);
                    sr.AddKeyValue("AvoidanceWeight", comp.avoidanceWeight);
                    sr.AddKeyValue("AutoRotate", comp.autoRotate);
                    sr.AddKeyValue("UseRootMotion", comp.useRootMotion);
                    sr.AddKeyValue("AngularSpeed", comp.angularSpeed);
                    sr.AddKeyValue("DrawDebug", comp.drawDebug);
                    sr.AddKeyValue("TargetPosition", comp.targetPosition);
                    sr.AddKeyValue("HasTarget", comp.hasTarget);
                    sr.AddKeyValue("FacingMode", static_cast<int>(comp.facingMode));
                    sr.AddKeyValue("FaceTargetPosition", comp.faceTargetPosition);
                }
                sr.EndMap();
            }

            // BehaviorTree Component
            if (entity.HasComponent<BehaviorTreeComponent>())
            {
                const auto &comp = entity.GetComponent<BehaviorTreeComponent>();
                sr.BeginMap("BehaviorTree");
                {
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("AutoUpdatePerception", comp.autoUpdatePerception);
                    sr.AddKeyValue("TickInterval", comp.tickInterval);
                    sr.AddKeyValue("TreeName", comp.treeName);
                    sr.AddKeyValue("PerceptionTargetUUID", static_cast<uint64_t>(comp.perceptionTargetUUID));
                    sr.BeginMap("Perception");
                    {
                        sr.AddKeyValue("SightRange", comp.perception.config.sightRange);
                        sr.AddKeyValue("SightHalfAngleDeg", comp.perception.config.sightHalfAngleDeg);
                        sr.AddKeyValue("EyeHeight", comp.perception.config.eyeHeight);
                        sr.AddKeyValue("TargetHeightOffset", comp.perception.config.targetHeightOffset);
                        sr.AddKeyValue("HearingRange", comp.perception.config.hearingRange);
                        sr.AddKeyValue("AlertDecaySeconds", comp.perception.config.alertDecaySeconds);
                        sr.AddKeyValue("SoundDecaySeconds", comp.perception.config.soundDecaySeconds);
                    }
                    sr.EndMap();
                }
                sr.EndMap();
            }

            // Ragdoll Component
            if (entity.HasComponent<RagdollComponent>())
            {
                const auto &comp = entity.GetComponent<RagdollComponent>();
                sr.BeginMap("Ragdoll");
                {
                    sr.AddKeyValue("Active", comp.active);
                    sr.AddKeyValue("TotalMass", comp.totalMass);
                    sr.AddKeyValue("BlendWeight", comp.blendWeight);
                    sr.AddKeyValue("PhysicsLayer", comp.physicsLayer);
                    if (!comp.boneConfigs.empty())
                    {
                        sr.BeginSequence("BoneConfigs");
                        for (const auto &bc : comp.boneConfigs)
                        {
                            sr.BeginMap();
                            sr.AddKeyValue("JointIndex", bc.jointIndex);
                            sr.AddKeyValue("JointName", bc.jointName);
                            sr.AddKeyValue("HalfExtents", bc.halfExtents);
                            sr.AddKeyValue("ColliderOffset", bc.colliderOffset);
                            sr.AddKeyValue("UseCapsule", bc.useCapsule);
                            sr.AddKeyValue("CapsuleRadius", bc.capsuleRadius);
                            sr.AddKeyValue("CapsuleHalfHeight", bc.capsuleHalfHeight);
                            sr.AddKeyValue("Mass", bc.mass);
                            sr.AddKeyValue("SwingConeDeg", bc.swingConeDeg);
                            sr.AddKeyValue("TwistMinDeg", bc.twistMinDeg);
                            sr.AddKeyValue("TwistMaxDeg", bc.twistMaxDeg);
                            sr.AddKeyValue("JointFriction", bc.jointFriction);
                            sr.EndMap();
                        }
                        sr.EndSequence();
                    }
                }
                sr.EndMap();
            }

            // Decal Component
            if (entity.HasComponent<DecalComponent>())
            {
                const auto &comp = entity.GetComponent<DecalComponent>();
                sr.BeginMap("Decal");
                {
                    sr.AddKeyValue("AlbedoTexture", static_cast<uint64_t>(comp.albedoTexture));
                    sr.AddKeyValue("NormalTexture", static_cast<uint64_t>(comp.normalTexture));
                    sr.AddKeyValue("RoughnessTexture", static_cast<uint64_t>(comp.roughnessTexture));
                    sr.AddKeyValue("Tint", comp.tint);
                    sr.AddKeyValue("BoxExtents", comp.boxExtents);
                    sr.AddKeyValue("Opacity", comp.opacity);
                    sr.AddKeyValue("RoughnessOverride", comp.roughnessOverride);
                    sr.AddKeyValue("MetallicOverride", comp.metallicOverride);
                    sr.AddKeyValue("AngleFadeThreshold", comp.angleFadeThreshold);
                    sr.AddKeyValue("SortPriority", comp.sortPriority);
                    sr.AddKeyValue("Visible", comp.visible);
                    sr.AddKeyValue("Lifetime", comp.lifetime);
                    sr.AddKeyValue("FadeOutDuration", comp.fadeOutDuration);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<VirtualCameraComponent>())
            {
                const auto &comp = entity.GetComponent<VirtualCameraComponent>();
                sr.BeginMap("VirtualCamera");
                {
                    sr.AddKeyValue("Priority", comp.priority);
                    sr.AddKeyValue("Active", comp.active);
                    sr.AddKeyValue("Mode", static_cast<int>(comp.mode));
                    sr.AddKeyValue("Fov", comp.fov);
                    sr.AddKeyValue("NearClip", comp.nearClip);
                    sr.AddKeyValue("FarClip", comp.farClip);
                    sr.AddKeyValue("BlendDuration", comp.blendDuration);
                    sr.AddKeyValue("BlendCurve", static_cast<int>(comp.blendCurve));
                    sr.AddKeyValue("FollowTargetUUID", static_cast<uint64_t>(comp.followTargetUUID));
                    sr.AddKeyValue("LookAtTargetUUID", static_cast<uint64_t>(comp.lookAtTargetUUID));
                    sr.AddKeyValue("FollowOffset", comp.followOffset);
                    sr.AddKeyValue("SoftZoneDeadband", comp.softZoneDeadband);
                    sr.AddKeyValue("LeadAheadFactor", comp.leadAheadFactor);
                    sr.AddKeyValue("Damping", comp.damping);
                    sr.AddKeyValue("DynamicFovOffset", comp.dynamicFovOffset);
                    sr.AddKeyValue("Yaw", comp.yaw);
                    sr.AddKeyValue("Pitch", comp.pitch);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<SpringArmComponent>())
            {
                const auto &comp = entity.GetComponent<SpringArmComponent>();
                sr.BeginMap("SpringArm");
                {
                    sr.AddKeyValue("TargetArmLength", comp.targetArmLength);
                    sr.AddKeyValue("ProbeRadius", comp.probeRadius);
                    sr.AddKeyValue("CollisionLayerMask", comp.collisionLayerMask);
                    sr.AddKeyValue("PullInSpeed", comp.pullInSpeed);
                    sr.AddKeyValue("EaseOutSpeed", comp.easeOutSpeed);
                    sr.AddKeyValue("MinDitherDistance", comp.minDitherDistance);
                    sr.AddKeyValue("SocketOffset", comp.socketOffset);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<TimeDilationComponent>())
            {
                const auto &comp = entity.GetComponent<TimeDilationComponent>();
                sr.BeginMap("TimeDilation");
                {
                    sr.AddKeyValue("LocalTimeScale", comp.localTimeScale);
                    sr.AddKeyValue("Group", static_cast<int>(comp.group));
                }
                sr.EndMap();
            }

            if (entity.HasComponent<GameplayTagComponent>())
            {
                const auto &comp = entity.GetComponent<GameplayTagComponent>();
                sr.BeginMap("GameplayTag");
                {
                    std::string csv;
                    for (size_t i = 0; i < comp.tags.size(); ++i)
                    {
                        if (i > 0) csv.push_back(',');
                        csv += comp.tags[i];
                    }
                    sr.AddKeyValue("TagsCsv", csv);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<VfxEffectComponent>())
            {
                const auto &comp = entity.GetComponent<VfxEffectComponent>();
                sr.BeginMap("VfxEffect");
                {
                    sr.AddKeyValue("EffectHandle", static_cast<uint64_t>(comp.effectHandle));
                    sr.AddKeyValue("PlayOnStart", comp.playOnStart);
                    sr.AddKeyValue("Loop", comp.loop);
                    sr.AddKeyValue("Speed", comp.speed);
                    sr.AddKeyValue("Scale", comp.scale);
                    sr.AddKeyValue("Tint", comp.tint);
                    sr.AddKeyValue("DynamicInput", comp.dynamicInput);
                    sr.AddKeyValue("AutoDestroy", comp.autoDestroy);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<TrailRendererComponent>())
            {
                const auto &comp = entity.GetComponent<TrailRendererComponent>();
                sr.BeginMap("TrailRenderer");
                {
                    sr.AddKeyValue("Emitting", comp.emitting);
                    sr.AddKeyValue("Lifetime", comp.lifetime);
                    sr.AddKeyValue("MinVertexDistance", comp.minVertexDistance);
                    sr.AddKeyValue("StartWidth", comp.startWidth);
                    sr.AddKeyValue("EndWidth", comp.endWidth);
                    sr.AddKeyValue("StartColor", comp.startColor);
                    sr.AddKeyValue("EndColor", comp.endColor);
                    sr.AddKeyValue("TextureHandle", static_cast<uint64_t>(comp.textureHandle));
                    sr.AddKeyValue("SocketName", comp.socketName);
                    sr.AddKeyValue("Offset", comp.offset);
                    sr.AddKeyValue("MaxPoints", comp.maxPoints);
                    sr.AddKeyValue("Additive", comp.additive);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<AudioReverbZoneComponent>())
            {
                const auto &comp = entity.GetComponent<AudioReverbZoneComponent>();
                sr.BeginMap("AudioReverbZone");
                {
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("MinDistance", comp.minDistance);
                    sr.AddKeyValue("MaxDistance", comp.maxDistance);
                    sr.AddKeyValue("DecayTime", comp.decayTime);
                    sr.AddKeyValue("EarlyDelay", comp.earlyDelay);
                    sr.AddKeyValue("LateDelay", comp.lateDelay);
                    sr.AddKeyValue("HighCut", comp.highCut);
                    sr.AddKeyValue("Diffusion", comp.diffusion);
                    sr.AddKeyValue("Density", comp.density);
                    sr.AddKeyValue("WetLevel", comp.wetLevel);
                    sr.AddKeyValue("DryLevel", comp.dryLevel);
                    sr.AddKeyValue("Priority", comp.priority);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<SaveableEntityComponent>())
            {
                const auto &comp = entity.GetComponent<SaveableEntityComponent>();
                sr.BeginMap("SaveableEntity");
                {
                    sr.AddKeyValue("SaveKey", comp.saveKey);
                    sr.AddKeyValue("SaveTransform", comp.saveTransform);
                    sr.AddKeyValue("SaveVisibility", comp.saveVisibility);
                    sr.AddKeyValue("SaveTags", comp.saveTags);
                    sr.AddKeyValue("CustomStateJson", comp.customStateJson);
                }
                sr.EndMap();
            }

            if (entity.HasComponent<StreamingVolumeComponent>())
            {
                const auto &comp = entity.GetComponent<StreamingVolumeComponent>();
                sr.BeginMap("StreamingVolume");
                {
                    sr.AddKeyValue("TargetCellId", static_cast<uint64_t>(comp.targetCellId));
                    sr.AddKeyValue("LoadOnEnter", comp.loadOnEnter);
                    sr.AddKeyValue("UnloadOnExit", comp.unloadOnExit);
                    sr.AddKeyValue("TriggerRadius", comp.triggerRadius);
                }
                sr.EndMap();
            }

            // Vehicle Component
            if (entity.HasComponent<VehicleComponent>())
            {
                const auto &comp = entity.GetComponent<VehicleComponent>();
                const auto &d = comp.desc;
                sr.BeginMap("Vehicle");
                {
                    sr.AddKeyValue("Enabled", comp.enabled);
                    sr.AddKeyValue("Up", d.up);
                    sr.AddKeyValue("Forward", d.forward);
                    sr.AddKeyValue("MaxPitchRollAngle", d.maxPitchRollAngle);
                    sr.AddKeyValue("MaxEngineTorque", d.maxEngineTorque);
                    sr.AddKeyValue("MinRPM", d.minRPM);
                    sr.AddKeyValue("MaxRPM", d.maxRPM);
                    sr.AddKeyValue("DifferentialRatio", d.differentialRatio);
                    sr.BeginSequence("Wheels");
                    for (const auto &w : d.wheels)
                    {
                        sr.BeginMap();
                        sr.AddKeyValue("AttachmentPoint", w.attachmentPoint);
                        sr.AddKeyValue("SuspensionDirection", w.suspensionDirection);
                        sr.AddKeyValue("SteeringAxis", w.steeringAxis);
                        sr.AddKeyValue("WheelUp", w.wheelUp);
                        sr.AddKeyValue("WheelForward", w.wheelForward);
                        sr.AddKeyValue("SuspensionMinLength", w.suspensionMinLength);
                        sr.AddKeyValue("SuspensionMaxLength", w.suspensionMaxLength);
                        sr.AddKeyValue("SuspensionFrequency", w.suspensionFrequency);
                        sr.AddKeyValue("SuspensionDamping", w.suspensionDamping);
                        sr.AddKeyValue("Radius", w.radius);
                        sr.AddKeyValue("Width", w.width);
                        sr.AddKeyValue("MaxSteerAngle", w.maxSteerAngle);
                        sr.AddKeyValue("MaxBrakeTorque", w.maxBrakeTorque);
                        sr.AddKeyValue("MaxHandBrakeTorque", w.maxHandBrakeTorque);
                        sr.AddKeyValue("Driven", w.driven);
                        sr.EndMap();
                    }
                    sr.EndSequence();
                }
                sr.EndMap();
            }
        }
        sr.EndMap(); // END Entity
    }

    Entity EntitySerializer::DeserializeEntity(const JsonNode &entityNode, Scene *scene, Project *project)
    {
        UUID uuid = UUID(entityNode["ID"].as<uint64_t>());
        std::string name = entityNode["Name"].as<std::string>();
        EntityType type = EntityTypeFromStringFlags(entityNode["Type"].as<std::string>());

        Entity desEntity = SceneManager::CreateEntity(scene, name, type, uuid);
        UUID parent = UUID(entityNode["Parent"].as<uint64_t>());
        desEntity.GetComponent<IDComponent>().parent = parent;

        // Transform component
        if (JsonNode node = entityNode["Transform"])
        {
            auto &comp = desEntity.AddComponent<TransformComponent>();
            comp.world.translation = node["WorldTranslation"].as<glm::vec3>();
            comp.world.rotation = node["WorldRotation"].as<glm::quat>();
            comp.world.scale = node["WorldScale"].as<glm::vec3>();

            comp.local.translation = node["LocalTranslation"].as<glm::vec3>();
            comp.local.rotation = node["LocalRotation"].as<glm::quat>();
            comp.local.scale = node["LocalScale"].as<glm::vec3>();
        }

        // Rendering component
        if (JsonNode node = entityNode["Rendering"])
        {
            auto &comp = desEntity.AddComponent<RenderingComponent>();
            if (auto n = node["Visible"]) comp.visible = n.as<bool>();
            if (auto n = node["Mobility"]) comp.mobility = static_cast<EntityMobility>(std::clamp(n.as<int>(), 0, 1));
            if (auto n = node["CastShadow"]) comp.castShadow = n.as<bool>();
            if (auto n = node["ReceiveShadow"]) comp.receiveShadow = n.as<bool>();
            if (auto n = node["ContributeGI"]) comp.contributeGI = n.as<bool>();
            if (auto n = node["ReceiveGI"]) comp.receiveGI = n.as<bool>();
        }

        // Arrow component
        if (JsonNode node = entityNode["Arrow"])
        {
            auto &comp = desEntity.AddComponent<ArrowComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Length"]) comp.length = n.as<float>();
            if (auto n = node["HeadSize"]) comp.headSize = n.as<float>();
            if (auto n = node["EditorOnly"]) comp.editorOnly = n.as<bool>();
        }

        // Camera component
        if (JsonNode node = entityNode["Camera"])
        {
            auto &comp = desEntity.AddComponent<CameraComponent>();
            comp.camera.projectionType = static_cast<ProjectionType>(node["ProjectionType"].as<int>());
            if (node["AspectRatioPreset"])
            {
                comp.camera.SetAspectRatioPreset(static_cast<SceneCamera::AspectRatioPreset>(node["AspectRatioPreset"].as<int>()));
            }

            if (auto n = node["OrthoSize"]) comp.camera.orthoSize = n.as<float>();
            if (auto n = node["NearClip"]) comp.camera.nearPlane = n.as<float>();
            if (auto n = node["FarClip"]) comp.camera.farPlane = n.as<float>();
            if (auto n = node["Fov"]) comp.camera.fov = n.as<float>();
            if (auto n = node["Primary"]) comp.primary = n.as<bool>();

            if (JsonNode lensNode = node["Lens"])
            {
                if (auto n = lensNode["EnabledDOF"]) comp.camera.lens.enabledDOF = n.as<bool>();
                if (auto n = lensNode["FocalLength"]) comp.camera.lens.focalLength = n.as<float>();
                if (auto n = lensNode["FocalDistance"]) comp.camera.lens.focalDistance = n.as<float>();
                if (auto n = lensNode["FStop"]) comp.camera.lens.fStop = n.as<float>();
                if (auto n = lensNode["FocusRange"]) comp.camera.lens.focusRange = n.as<float>();
                if (auto n = lensNode["BlurAmount"]) comp.camera.lens.blurAmount = n.as<float>();
            }

            if (JsonNode ppNode = node["PostProcessing"])
            {
                auto &pp = comp.camera.postProcessing;
                if (auto n = ppNode["EnableVignette"]) pp.enableVignette = n.as<bool>();
                if (auto n = ppNode["EnableChromAb"]) pp.enableChromAb = n.as<bool>();
                if (auto n = ppNode["EnableBloom"]) pp.enableBloom = n.as<bool>();
                if (auto n = ppNode["EnableSSAO"]) pp.enableSSAO = n.as<bool>();
                if (auto n = ppNode["DebugSSAO"]) pp.debugSSAO = n.as<bool>();

                if (auto n = ppNode["BloomIntensity"]) pp.bloomIntensity = n.as<float>();
                if (auto n = ppNode["BloomThreshold"]) pp.bloomThreshold = n.as<float>();
                if (auto n = ppNode["BloomKnee"]) pp.bloomKnee = n.as<float>();
                if (auto n = ppNode["BloomRadius"]) pp.bloomRadius = n.as<float>();
                if (auto n = ppNode["BloomIterations"]) pp.bloomIterations = n.as<int>();

                if (auto n = ppNode["VignetteRadius"]) pp.vignetteRadius = n.as<float>();
                if (auto n = ppNode["VignetteSoftness"]) pp.vignetteSoftness = n.as<float>();
                if (auto n = ppNode["VignetteIntensity"]) pp.vignetteIntensity = n.as<float>();
                if (auto n = ppNode["VignetteColor"]) pp.vignetteColor = n.as<glm::vec3>();

                if (auto n = ppNode["ChromAbAmount"]) pp.chromAbAmount = n.as<float>();
                if (auto n = ppNode["ChromAbRadial"]) pp.chromAbRadial = n.as<float>();

                if (auto n = ppNode["AoMode"]) pp.aoMode = static_cast<AOMode>(std::clamp(n.as<int>(), 0, 2));
                if (auto n = ppNode["AoRadius"]) pp.aoRadius = n.as<float>();
                if (auto n = ppNode["AoBias"]) pp.aoBias = n.as<float>();
                if (auto n = ppNode["AoIntensity"]) pp.aoIntensity = n.as<float>();
                if (auto n = ppNode["AoPower"]) pp.aoPower = n.as<float>();

                if (auto n = ppNode["SampleMethod"]) pp.sampleMethod = static_cast<SampleMethod>(n.as<int>());
                if (auto n = ppNode["TAABlendFactor"]) pp.taaProperties.blendFactor = n.as<float>();
                if (auto n = ppNode["MSAASampleCount"]) pp.msaaProperties.sampleCount = n.as<int>();
                if (auto n = ppNode["FXAASubPixelQuality"]) pp.fxaaProperties.subpixQuality = n.as<float>();
                if (auto n = ppNode["FXAAEdgeThreshold"]) pp.fxaaProperties.edgeThreshold = n.as<float>();
                if (auto n = ppNode["FXAAEdgeThresholdMin"]) pp.fxaaProperties.edgeThresholdMin = n.as<float>();

                if (auto n = ppNode["TonemapMode"]) pp.tonemapMode = static_cast<TonemapMode>(n.as<int>());

                if (auto n = ppNode["UpscalingMode"]) pp.upscalingMode = static_cast<UpscalingMode>(std::clamp(n.as<int>(), 0, 3));
                if (auto n = ppNode["UpscaleSharpness"]) pp.upscaleSharpness = n.as<float>();
                if (auto n = ppNode["RenderScale"]) pp.renderScale = n.as<float>();

                if (JsonNode cgNode = ppNode["ColorGrading"])
                {
                    if (auto n = cgNode["Enabled"]) pp.colorGrading.enabled = n.as<bool>();
                    if (auto n = cgNode["Exposure"]) pp.colorGrading.exposure = n.as<float>();
                    if (auto n = cgNode["Gamma"]) pp.colorGrading.gamma = n.as<float>();
                    if (auto n = cgNode["Temperature"]) pp.colorGrading.temperature = n.as<float>();
                    if (auto n = cgNode["Tint"]) pp.colorGrading.tint = n.as<float>();
                    if (auto n = cgNode["Contrast"]) pp.colorGrading.contrast = n.as<float>();
                    if (auto n = cgNode["Saturation"]) pp.colorGrading.saturation = n.as<float>();
                    if (auto n = cgNode["Vibrance"]) pp.colorGrading.vibrance = n.as<float>();
                    if (auto n = cgNode["Lift"]) pp.colorGrading.lift = n.as<glm::vec3>();
                    if (auto n = cgNode["GammaColor"]) pp.colorGrading.gammaColor = n.as<glm::vec3>();
                    if (auto n = cgNode["Gain"]) pp.colorGrading.gain = n.as<glm::vec3>();
                    if (auto n = cgNode["LUTTextureHandle"]) pp.colorGrading.lutTextureHandle = n.as<uint64_t>();
                    if (auto n = cgNode["LUTIntensity"]) pp.colorGrading.lutIntensity = n.as<float>();
                }

                if (JsonNode aeNode = ppNode["AutoExposure"])
                {
                    if (auto n = aeNode["Enabled"]) pp.autoExposure.enabled = n.as<bool>();
                    if (auto n = aeNode["MinEV"]) pp.autoExposure.minEV = n.as<float>();
                    if (auto n = aeNode["MaxEV"]) pp.autoExposure.maxEV = n.as<float>();
                    if (auto n = aeNode["AdaptSpeedUp"]) pp.autoExposure.adaptSpeedUp = n.as<float>();
                    if (auto n = aeNode["AdaptSpeedDown"]) pp.autoExposure.adaptSpeedDown = n.as<float>();
                    if (auto n = aeNode["ExposureCompensation"]) pp.autoExposure.exposureCompensation = n.as<float>();
                }
            }
        }

        // Directional Light
        if (JsonNode node = entityNode["DirectionalLight"])
        {
            auto &comp = desEntity.AddComponent<DirectionalLightComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["AngularRadius"]) comp.angularRadius = n.as<float>();
            if (auto n = node["ShadowStrength"]) comp.shadowStrength = n.as<float>();
            if (auto n = node["ShadowMinBias"]) comp.shadowMinBias = n.as<float>();
            if (auto n = node["ShadowMaxBias"]) comp.shadowMaxBias = n.as<float>();
            if (auto n = node["PCFRadius"]) comp.pcfRadius = n.as<float>();
            if (auto n = node["ShadowDistance"]) comp.shadowDistance = n.as<float>();
            if (auto n = node["ShadowResolution"]) comp.shadowResolution = n.as<uint32_t>();
            if (auto n = node["CascadeShadow"]) comp.cascadeShadow = n.as<bool>();
            if (auto n = node["SoftShadows"]) comp.softShadows = n.as<bool>();
            if (auto n = node["BakeIndirect"]) comp.bakeIndirect = n.as<bool>();
        }

        // Point Light
        if (JsonNode node = entityNode["PointLight"])
        {
            auto &comp = desEntity.AddComponent<PointLightComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["Range"]) comp.range = n.as<float>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            if (auto n = node["BakeIndirect"]) comp.bakeIndirect = n.as<bool>();
            if (auto n = node["ConstantAttenuation"]) comp.constantAttenuation = n.as<float>();
            if (auto n = node["LinearAttenuation"]) comp.linearAttenuation = n.as<float>();
            if (auto n = node["QuadraticAttenuation"]) comp.quadraticAttenuation = n.as<float>();
            if (auto n = node["CastShadow"]) comp.castShadow = n.as<bool>();
            if (auto n = node["BakeStaticShadow"]) comp.bakeStaticShadow = n.as<bool>();
            if (auto n = node["SoftShadows"]) comp.softShadows = n.as<bool>();
            if (auto n = node["ShadowStrength"]) comp.shadowStrength = n.as<float>();
            if (auto n = node["ShadowBias"]) comp.shadowBias = n.as<float>();
            if (auto n = node["PCFRadius"]) comp.pcfRadius = n.as<float>();
        }

        // Spot Light
        if (JsonNode node = entityNode["SpotLight"])
        {
            auto &comp = desEntity.AddComponent<SpotLightComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["Range"]) comp.range = n.as<float>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            if (auto n = node["BakeIndirect"]) comp.bakeIndirect = n.as<bool>();
            if (auto n = node["ConstantAttenuation"]) comp.constantAttenuation = n.as<float>();
            if (auto n = node["LinearAttenuation"]) comp.linearAttenuation = n.as<float>();
            if (auto n = node["QuadraticAttenuation"]) comp.quadraticAttenuation = n.as<float>();
            if (auto n = node["InnerConeAngle"]) comp.innerConeAngle = n.as<float>();
            if (auto n = node["OuterConeAngle"]) comp.outerConeAngle = n.as<float>();
            if (auto n = node["CastShadow"]) comp.castShadow = n.as<bool>();
            if (auto n = node["BakeStaticShadow"]) comp.bakeStaticShadow = n.as<bool>();
            if (auto n = node["SoftShadows"]) comp.softShadows = n.as<bool>();
            if (auto n = node["ShadowStrength"]) comp.shadowStrength = n.as<float>();
            if (auto n = node["ShadowBias"]) comp.shadowBias = n.as<float>();
            if (auto n = node["PCFRadius"]) comp.pcfRadius = n.as<float>();
        }

        // Irradiance Volume
        if (JsonNode node = entityNode["IrradianceVolume"])
        {
            auto &comp = desEntity.AddComponent<IrradianceVolumeComponent>();
            if (auto n = node["Extents"]) comp.extents = n.as<glm::vec3>();
            if (auto n = node["Spacing"]) comp.spacing = n.as<float>();
            if (auto n = node["Bounces"]) comp.bounces = n.as<int>();
            if (auto n = node["CaptureResolution"]) comp.captureResolution = n.as<int>();
            if (auto n = node["SHOrder"]) comp.shOrder = n.as<int>();
            if (auto n = node["RuntimeMode"]) comp.runtimeMode = n.as<int>();
            if (auto n = node["SkyVisibilitySplit"]) comp.skyVisibilitySplit = n.as<bool>();
            if (auto n = node["NormalBias"]) comp.normalBias = n.as<float>();
            if (auto n = node["ViewBias"]) comp.viewBias = n.as<float>();
            if (auto n = node["EdgeFade"]) comp.edgeFade = n.as<float>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["Priority"]) comp.priority = n.as<int>();
            if (auto n = node["DynamicRelight"]) comp.dynamicRelight = n.as<bool>();
            if (auto n = node["RelightProbesPerFrame"]) comp.relightProbesPerFrame = n.as<uint32_t>();
            if (auto n = node["RelightHysteresis"]) comp.relightHysteresis = n.as<float>();
            if (auto n = node["BakedAsset"]) comp.bakedAsset = AssetHandle(n.as<uint64_t>());
            if (auto n = node["BakedAssetPath"]) comp.bakedAssetPath = n.as<std::string>();
            if (auto n = node["BakeHash"]) comp.bakeHash = n.as<uint64_t>();
        }

        // Reflection Probe
        if (JsonNode node = entityNode["ReflectionProbe"])
        {
            auto &comp = desEntity.AddComponent<ReflectionProbeComponent>();
            if (auto n = node["InfluenceExtents"]) comp.influenceExtents = n.as<glm::vec3>();
            if (auto n = node["ProjectionExtents"]) comp.projectionExtents = n.as<glm::vec3>();
            if (auto n = node["CaptureOffset"]) comp.captureOffset = n.as<glm::vec3>();
            if (auto n = node["BlendDistance"]) comp.blendDistance = n.as<float>();
            if (auto n = node["Resolution"]) comp.resolution = n.as<int>();
            if (auto n = node["Priority"]) comp.priority = n.as<int>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["Normalize"]) comp.normalize = n.as<bool>();
            if (auto n = node["NormalizationStrength"]) comp.normalizationStrength = n.as<float>();
            if (auto n = node["BoxProjection"]) comp.boxProjection = n.as<bool>();
            if (auto n = node["ExcludeRadius"]) comp.excludeRadius = n.as<float>();
            if (auto n = node["BakedAsset"]) comp.bakedAsset = AssetHandle(n.as<uint64_t>());
            if (auto n = node["BakedAssetPath"]) comp.bakedAssetPath = n.as<std::string>();
            if (auto n = node["BakeHash"]) comp.bakeHash = n.as<uint64_t>();
        }

        // Terrain
        if (JsonNode node = entityNode["Terrain"])
        {
            auto &comp = desEntity.AddComponent<TerrainComponent>();
            if (auto n = node["Resolution"]) comp.resolution = n.as<uint32_t>();
            if (auto n = node["WorldSize"]) comp.worldSize = n.as<float>();
            if (auto n = node["MaxHeight"]) comp.maxHeight = n.as<float>();
            if (auto n = node["NoiseFreq"]) comp.noiseFrequency = n.as<float>();
            if (auto n = node["NoiseSeed"]) comp.noiseSeed = n.as<int>();
            if (auto n = node["ChunkCount"]) comp.chunkCount = n.as<uint32_t>();
            if (auto n = node["LodLevels"]) comp.lodLevels = n.as<uint32_t>();
            if (auto n = node["LodMaxPixelError"]) comp.lodMaxPixelError = n.as<float>();
            if (auto n = node["LodBias"]) comp.lodBias = n.as<float>();
            if (auto n = node["SkirtDepth"]) comp.skirtDepth = n.as<float>();
            if (auto n = node["MaxVisibleDistance"]) comp.maxVisibleDistance = n.as<float>();
            if (auto n = node["AutoRuleBlend"]) comp.autoRuleBlend = n.as<float>();
            if (auto n = node["EnableFrustumCulling"]) comp.enableFrustumCulling = n.as<bool>();
            if (auto n = node["EnableHorizonCulling"]) comp.enableHorizonCulling = n.as<bool>();
            if (auto n = node["EnableHiZCulling"]) comp.enableHiZCulling = n.as<bool>();
            if (auto n = node["EnableRVT"]) comp.enableRVT = n.as<bool>();
            if (auto n = node["EnableTileStreaming"]) comp.enableTileStreaming = n.as<bool>();
            if (auto n = node["FoliageEnabled"]) comp.foliageEnabled = n.as<bool>();
            if (auto n = node["HeightmapHandle"]) comp.heightmapHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["MaterialHandle"]) comp.materialHandle = AssetHandle(n.as<uint64_t>());

            if (!comp.data)
            {
                comp.data = CreateRef<TerrainData>();
            }

            if (comp.heightmapHandle != AssetHandle(0))
            {
                auto asset = AssetManager::GetInstance()->GetAssetImmediate<Asset>(comp.heightmapHandle);
                if (asset && asset->GetAssetType() == AssetType::Terrain)
                {
                    comp.data = asset->As<TerrainData>();
                    if (comp.data)
                    {
                        comp.resolution = comp.data->resolution;
                        comp.worldSize = comp.data->worldSize;
                        comp.maxHeight = comp.data->maxHeight;
                    }
                }
                else if (asset && asset->GetAssetType() == AssetType::Texture)
                {
                    comp.data->LoadFromTexture(comp.heightmapHandle);
                }
            }
            else if (auto hNode = node["Heightmap"])
            {
                comp.data->resolution = comp.resolution;
                comp.data->worldSize = comp.worldSize;
                comp.data->maxHeight = comp.maxHeight;
                comp.data->heightmap = hNode.as<std::vector<float>>();
                comp.data->InitSplatAndMasks(comp.resolution);
                if (comp.data->layers.empty())
                    comp.data->InitDefaultLayers();
                comp.data->MarkHeightDirty(0, 0, comp.resolution - 1, comp.resolution - 1);
                comp.data->dirty = true;
            }
            else
            {
                comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);
            }
            comp.gpuInitialized = false;
        }

        // Sprite 2D component
        if (JsonNode node = entityNode["Sprite2D"])
        {
            auto &comp = desEntity.AddComponent<Sprite2DComponent>();
            if (auto n = node["MaterialHandle"]) comp.materialHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Handle"]) comp.handle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["TilingFactor"]) comp.tilingFactor = n.as<glm::vec2>();
            if (auto n = node["UV0"]) comp.uv0 = n.as<glm::vec2>();
            if (auto n = node["UV1"]) comp.uv1 = n.as<glm::vec2>();
            if (auto n = node["FlipX"]) comp.flipX = n.as<bool>();
            if (auto n = node["FlipY"]) comp.flipY = n.as<bool>();
        }

        if (JsonNode node = entityNode["Animator2D"])
        {
            auto &comp = desEntity.AddComponent<Animator2DComponent>();
            if (auto n = node["ControllerHandle"]) comp.controllerHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["CurrentState"]) comp.currentStateName = n.as<std::string>();
        }

        // Circle 2D component
        if (JsonNode node = entityNode["Circle2D"])
        {
            auto &comp = desEntity.AddComponent<Circle2DComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Thickness"]) comp.thickness = n.as<float>();
            if (auto n = node["Fade"]) comp.fade = n.as<float>();
        }

        if (JsonNode node = entityNode["PointLight2D"])
        {
            auto &comp = desEntity.AddComponent<PointLight2DComponent>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Intensity"]) comp.intensity = n.as<float>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
        }

        // Rigidbody 2D
        if (JsonNode node = entityNode["Rigidbody2D"])
        {
            auto &comp = desEntity.AddComponent<Rigidbody2DComponent>();
            if (auto n = node["BodyType"]) comp.bodyType = static_cast<physics::BodyType>(n.as<int>());
            if (auto n = node["LinearVelocity"]) comp.linearVelocity = n.as<glm::vec2>();
            if (auto n = node["AngularVelocity"]) comp.angularVelocity = n.as<float>();
            if (auto n = node["GravityScale"]) comp.gravityScale = n.as<float>();
            if (auto n = node["LinearDamping"]) comp.linearDamping = n.as<float>();
            if (auto n = node["AngularDamping"]) comp.angularDamping = n.as<float>();
            if (auto n = node["IsAwake"]) comp.isAwake = n.as<bool>();
            if (auto n = node["FixedRotation"]) comp.fixedRotation = n.as<bool>();
            if (auto n = node["AllowFastRotation"]) comp.allowFastRotation = n.as<bool>();
            if (auto n = node["IsEnabled"]) comp.isEnabled = n.as<bool>();
            if (auto n = node["Sleeping"]) comp.enableSleeping = n.as<bool>();
        }

        // Box collider 2D
        if (JsonNode node = entityNode["BoxCollider2D"])
        {
            auto &comp = desEntity.AddComponent<BoxCollider2DComponent>();
            if (auto n = node["Size"]) comp.size = n.as<glm::vec2>();
            if (auto n = node["Offset"]) comp.offset = n.as<glm::vec2>();
            if (auto n = node["Restitution"]) comp.restitution = n.as<float>();
            if (auto n = node["Friction"]) comp.friction = n.as<float>();
            if (auto n = node["Density"]) comp.density = n.as<float>();
            if (auto n = node["IsSensor"]) comp.isSensor = n.as<bool>();
        }

        // Circle collider 2D
        if (JsonNode node = entityNode["CircleCollider2D"])
        {
            auto &comp = desEntity.AddComponent<CircleCollider2DComponent>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec2>();
            if (auto n = node["Restitution"]) comp.restitution = n.as<float>();
            if (auto n = node["Friction"]) comp.friction = n.as<float>();
            if (auto n = node["Density"]) comp.density = n.as<float>();
            if (auto n = node["IsSensor"]) comp.isSensor = n.as<bool>();
        }

        // Static Mesh Component
        if (JsonNode node = entityNode["StaticMesh"])
        {
            auto &comp = desEntity.AddComponent<StaticMeshComponent>();
            if (auto n = node["Handle"]) comp.handle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["ForcedLOD"]) comp.forcedLOD = n.as<int32_t>();
            if (auto n = node["LODBias"]) comp.lodBias = n.as<float>();
            if (JsonNode overridesNode = node["MaterialOverrides"])
            {
                for (JsonNode ovNode : overridesNode)
                {
                    comp.materialOverrides.push_back(AssetHandle(ovNode.as<uint64_t>()));
                }
            }
        }

        // Skeletal Mesh Component
        if (JsonNode node = entityNode["SkeletalMesh"])
        {
            auto &comp = desEntity.AddComponent<SkeletalMeshComponent>();
            if (auto n = node["Handle"]) comp.handle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["AnimatorHandle"]) comp.runtimeAnimatorHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["UniqueAnimator"]) comp.uniqueAnimator = n.as<bool>();
            if (auto n = node["UsePhysicsRootMotion"]) comp.usePhysicsRootMotion = n.as<bool>();
            if (JsonNode overridesNode = node["MaterialOverrides"])
            {
                for (JsonNode ovNode : overridesNode)
                {
                    comp.materialOverrides.push_back(AssetHandle(ovNode.as<uint64_t>()));
                }
            }

            if (JsonNode socketsNode = node["SocketAttachments"])
            {
                for (JsonNode socketNode : socketsNode)
                {
                    std::string socketName = socketNode["SocketName"].as<std::string>();
                    AssetHandle meshHandle = AssetHandle(socketNode["MeshHandle"].as<uint64_t>());
                    comp.socketAttachments[socketName] = meshHandle;
                }
            }

            if (JsonNode ikNode = node["FootIK"])
            {
                if (auto n = ikNode["Enabled"]) comp.footIK.enabled = n.as<bool>();
                if (auto n = ikNode["Weight"]) comp.footIK.weight = n.as<float>();
                if (auto n = ikNode["RaycastUpOffset"]) comp.footIK.raycastUpOffset = n.as<float>();
                if (auto n = ikNode["RaycastDistance"]) comp.footIK.raycastDistance = n.as<float>();
                if (auto n = ikNode["FootHeightOffset"]) comp.footIK.footHeightOffset = n.as<float>();
                if (auto n = ikNode["PelvisJoint"]) comp.footIK.pelvisJoint = n.as<int32_t>();
                if (auto n = ikNode["LeftHipJoint"]) comp.footIK.leftHipJoint = n.as<int32_t>();
                if (auto n = ikNode["LeftKneeJoint"]) comp.footIK.leftKneeJoint = n.as<int32_t>();
                if (auto n = ikNode["LeftFootJoint"]) comp.footIK.leftFootJoint = n.as<int32_t>();
                if (auto n = ikNode["RightHipJoint"]) comp.footIK.rightHipJoint = n.as<int32_t>();
                if (auto n = ikNode["RightKneeJoint"]) comp.footIK.rightKneeJoint = n.as<int32_t>();
                if (auto n = ikNode["RightFootJoint"]) comp.footIK.rightFootJoint = n.as<int32_t>();
            }
        }

        // Rigidbody Component
        if (JsonNode node = entityNode["Rigidbody"])
        {
            auto &comp = desEntity.AddComponent<RigidbodyComponent>();
            if (auto n = node["MotionQuality"]) comp.motionQuality = static_cast<physics::MotionQuality>(n.as<int>());
            if (auto n = node["BodyType"]) comp.bodyType = static_cast<physics::BodyType>(n.as<int>());
            if (auto n = node["Layer"]) comp.layer = n.as<uint32_t>();
            if (auto n = node["UseGravity"]) comp.useGravity = n.as<bool>();
            if (auto n = node["RotateX"]) comp.rotateX = n.as<bool>();
            if (auto n = node["RotateY"]) comp.rotateY = n.as<bool>();
            if (auto n = node["RotateZ"]) comp.rotateZ = n.as<bool>();
            if (auto n = node["MoveX"]) comp.moveX = n.as<bool>();
            if (auto n = node["MoveY"]) comp.moveY = n.as<bool>();
            if (auto n = node["MoveZ"]) comp.moveZ = n.as<bool>();
            if (auto n = node["Mass"]) comp.mass = n.as<float>();
            if (auto n = node["LinearVelocity"]) comp.linearVelocity = n.as<glm::vec3>();
            if (auto n = node["LinearDamping"]) comp.linearDamping = n.as<float>();
            if (auto n = node["MaxLinearVelocity"]) comp.maxLinearVelocity = n.as<float>();
            if (auto n = node["AngularVelocity"]) comp.angularVelocity = n.as<glm::vec3>();
            if (auto n = node["AngularDamping"]) comp.angularDamping = n.as<float>();
            if (auto n = node["MaxAngularVelocity"]) comp.maxAngularVelocity = n.as<float>();
            if (auto n = node["Restitution"]) comp.restitution = n.as<float>();
            if (auto n = node["Friction"]) comp.friction = n.as<float>();
            if (auto n = node["ApplyGyroscopicForce"]) comp.applyGyroscopicForce = n.as<bool>();
            if (auto n = node["AllowSleeping"]) comp.allowSleeping = n.as<bool>();
            if (auto n = node["IsSensor"]) comp.isSensor = n.as<bool>();
            if (auto n = node["RetainAcceleration"]) comp.retainAcceleration = n.as<bool>();
            if (auto n = node["GravityFactor"]) comp.gravityFactor = n.as<float>();
            if (auto n = node["CenterMass"]) comp.centerMass = n.as<glm::vec3>();
        }

        // BoxCollider Component
        if (JsonNode node = entityNode["BoxCollider"])
        {
            auto &comp = desEntity.AddComponent<BoxColliderComponent>();
            if (auto n = node["Scale"]) comp.scale = n.as<glm::vec3>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
        }

        // SphereCollider Component
        if (JsonNode node = entityNode["SphereCollider"])
        {
            auto &comp = desEntity.AddComponent<SphereColliderComponent>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
        }

        // CapsuleCollider Component
        if (JsonNode node = entityNode["CapsuleCollider"])
        {
            auto &comp = desEntity.AddComponent<CapsuleColliderComponent>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
            if (auto n = node["Height"]) comp.height = n.as<float>();
        }

        // CharacterController Component
        if (JsonNode node = entityNode["CharacterController"])
        {
            auto &comp = desEntity.AddComponent<CharacterControllerComponent>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Height"]) comp.height = n.as<float>();
            if (auto n = node["MaxStepHeight"]) comp.maxStepHeight = n.as<float>();
            if (auto n = node["StickToFloorStepDown"]) comp.stickToFloorStepDown = n.as<float>();
            if (auto n = node["MaxSlopeAngle"]) comp.maxSlopeAngle = n.as<float>();
            if (auto n = node["Mass"]) comp.mass = n.as<float>();
            if (auto n = node["Friction"]) comp.friction = n.as<float>();
            if (auto n = node["GravityFactor"]) comp.gravityFactor = n.as<float>();
            if (auto n = node["Layer"]) comp.layer = n.as<uint32_t>();
            if (auto n = node["CoyoteTime"]) comp.coyoteTime = n.as<float>();
            if (auto n = node["JumpBufferTime"]) comp.jumpBufferTime = n.as<float>();
            if (auto n = node["AirControlFactor"]) comp.airControlFactor = n.as<float>();
            if (auto n = node["SlopeSlideSpeed"]) comp.slopeSlideSpeed = n.as<float>();
            if (auto n = node["InheritMovingPlatformRotation"]) comp.inheritMovingPlatformRotation = n.as<bool>();
            if (auto n = node["RootMotionMode"]) comp.rootMotionMode = static_cast<CharacterRootMotionMode>(n.as<int>());
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
            if (auto n = node["Up"]) comp.up = n.as<glm::vec3>();
            if (auto n = node["LinearVelocity"]) comp.linearVelocity = n.as<glm::vec3>();
        }

        // MeshCollider Component
        if (JsonNode node = entityNode["MeshCollider"])
        {
            auto &comp = desEntity.AddComponent<MeshColliderComponent>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
            if (auto n = node["Convex"]) comp.convex = n.as<bool>();
            if (JsonNode verticesNode = node["Vertices"])
            {
                for (JsonNode vNode : verticesNode)
                {
                    comp.vertices.push_back(vNode.as<glm::vec3>());
                }
            }
            if (JsonNode indicesNode = node["Indices"])
            {
                for (JsonNode iNode : indicesNode)
                {
                    comp.indices.push_back(iNode.as<uint32_t>());
                }
            }
        }

        // PlaneCollider Component
        if (JsonNode node = entityNode["PlaneCollider"])
        {
            auto &comp = desEntity.AddComponent<PlaneColliderComponent>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
            if (auto n = node["Scale"]) comp.scale = n.as<glm::vec3>();
        }

        // HeightFieldCollider Component
        if (JsonNode node = entityNode["HeightFieldCollider"])
        {
            auto &comp = desEntity.AddComponent<HeightFieldColliderComponent>();
            if (auto n = node["Center"]) comp.center = n.as<glm::vec3>();
            if (auto n = node["Scale"]) comp.scale = n.as<glm::vec3>();
            if (auto n = node["SampleCount"]) comp.sampleCount = n.as<uint32_t>();
            if (JsonNode heightsNode = node["Heights"])
            {
                for (JsonNode hNode : heightsNode)
                {
                    comp.heights.push_back(hNode.as<float>());
                }
            }
        }

        // PhysicsJoint Component
        if (JsonNode node = entityNode["PhysicsJoint"])
        {
            auto &comp = desEntity.AddComponent<PhysicsJointComponent>();
            auto &d = comp.desc;
            if (auto n = node["ConnectedEntity"]) comp.connectedEntity = UUID(n.as<uint64_t>());
            if (auto n = node["Type"]) d.type = physics::JointTypeFromString(n.as<std::string>());
            if (auto n = node["Space"]) d.space = (n.as<std::string>() == "World") ? physics::JointSpace::World : physics::JointSpace::Local;
            if (auto n = node["Enabled"]) d.enabled = n.as<bool>();
            if (auto n = node["AutoConfigureConnected"]) d.autoConfigureConnected = n.as<bool>();
            if (auto n = node["LocalAnchorA"]) d.localAnchorA = n.as<glm::vec3>();
            if (auto n = node["LocalAxisA"]) d.localAxisA = n.as<glm::vec3>();
            if (auto n = node["LocalNormalA"]) d.localNormalA = n.as<glm::vec3>();
            if (auto n = node["LocalAnchorB"]) d.localAnchorB = n.as<glm::vec3>();
            if (auto n = node["LocalAxisB"]) d.localAxisB = n.as<glm::vec3>();
            if (auto n = node["LocalNormalB"]) d.localNormalB = n.as<glm::vec3>();
            if (auto n = node["BreakForce"]) d.breakForce = n.as<float>();
            if (auto n = node["BreakTorque"]) d.breakTorque = n.as<float>();
            if (auto n = node["MinDistance"]) d.minDistance = n.as<float>();
            if (auto n = node["MaxDistance"]) d.maxDistance = n.as<float>();
            if (auto n = node["EnableLimits"]) d.enableLimits = n.as<bool>();
            if (auto n = node["LimitsMin"]) d.limitsMin = n.as<float>();
            if (auto n = node["LimitsMax"]) d.limitsMax = n.as<float>();
            if (auto n = node["EnableSpring"]) d.enableSpring = n.as<bool>();
            if (auto n = node["SpringFrequency"]) d.springFrequency = n.as<float>();
            if (auto n = node["SpringDamping"]) d.springDamping = n.as<float>();
            if (auto n = node["MaxFriction"]) d.maxFriction = n.as<float>();
            if (auto n = node["MotorState"]) d.motorState = physics::JointMotorStateFromString(n.as<std::string>());
            if (auto n = node["MotorTargetVelocity"]) d.motorTargetVelocity = n.as<float>();
            if (auto n = node["MotorTargetPosition"]) d.motorTargetPosition = n.as<float>();
            if (auto n = node["MaxMotorForce"]) d.maxMotorForce = n.as<float>();
            if (auto n = node["MotorFrequency"]) d.motorFrequency = n.as<float>();
            if (auto n = node["MotorDamping"]) d.motorDamping = n.as<float>();
            if (auto n = node["HalfConeAngle"]) d.halfConeAngle = n.as<float>();
        }

        // AudioSource Component
        if (JsonNode node = entityNode["AudioSource"])
        {
            auto &comp = desEntity.AddComponent<AudioSourceComponent>();
            if (auto n = node["Handle"]) comp.handle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Volume"]) comp.volume = n.as<float>();
            if (auto n = node["Pitch"]) comp.pitch = n.as<float>();
            if (auto n = node["Pan"]) comp.pan = n.as<float>();
            if (auto n = node["PlayOnStart"]) comp.playOnStart = n.as<bool>();
            if (auto n = node["Loop"]) comp.loop = n.as<bool>();
            if (auto n = node["Spatial"]) comp.spatial = n.as<bool>();
            if (auto n = node["MinDistance"]) comp.minDistance = n.as<float>();
            if (auto n = node["MaxDistance"]) comp.maxDistance = n.as<float>();
            if (auto n = node["RolloffMode"]) comp.rolloffMode = static_cast<AudioSourceComponent::AudioRolloffMode>(std::clamp(n.as<int>(), 0, 3));
            if (auto n = node["MixerBus"]) comp.mixerBus = n.as<std::string>();
            if (auto n = node["EnableOcclusion"]) comp.enableOcclusion = n.as<bool>();
            if (auto n = node["OcclusionStrength"]) comp.occlusionStrength = n.as<float>();
            if (auto n = node["OcclusionSmoothSpeed"]) comp.occlusionSmoothSpeed = n.as<float>();

            if (JsonNode dspsNode = node["DSPs"])
            {
                for (JsonNode dspNode : dspsNode)
                {
                    AudioSourceComponent::DspSettings settings;
                    if (auto n = dspNode["Type"]) settings.type = static_cast<AudioSourceComponent::DspType>(n.as<int>());
                    if (auto n = dspNode["Enabled"]) settings.enabled = n.as<bool>();

                    switch (settings.type)
                    {
                        case AudioSourceComponent::DspType::Reverb:
                            if (auto n = dspNode["DecayTime"]) settings.reverbDecayTime = n.as<float>();
                            if (auto n = dspNode["EarlyDelay"]) settings.reverbEarlyDelay = n.as<float>();
                            if (auto n = dspNode["LateDelay"]) settings.reverbLateDelay = n.as<float>();
                            if (auto n = dspNode["HighFrequencyReference"]) settings.reverbHighFrequencyReference = n.as<float>();
                            if (auto n = dspNode["Diffusion"]) settings.reverbDiffusion = n.as<float>();
                            if (auto n = dspNode["Density"]) settings.reverbDensity = n.as<float>();
                            if (auto n = dspNode["LowShelfFrequency"]) settings.reverbLowShelfGain = n.as<float>();
                            if (auto n = dspNode["HighCut"]) settings.reverbHighCut = n.as<float>();
                            if (auto n = dspNode["DryLevel"]) settings.reverbDryLevel = n.as<float>();
                            if (auto n = dspNode["WetLevel"]) settings.reverbWetLevel = n.as<float>();
                            break;
                        case AudioSourceComponent::DspType::Distortion:
                            if (auto n = dspNode["Level"]) settings.distortionLevel = n.as<float>();
                            break;
                        case AudioSourceComponent::DspType::Chorus:
                            if (auto n = dspNode["Mix"]) settings.chorusMix = n.as<float>();
                            if (auto n = dspNode["Rate"]) settings.chorusRate = n.as<float>();
                            if (auto n = dspNode["Depth"]) settings.chorusDepth = n.as<float>();
                            break;
                        case AudioSourceComponent::DspType::Compressor:
                            if (auto n = dspNode["Threshold"]) settings.compressorThreshold = n.as<float>();
                            if (auto n = dspNode["Ratio"]) settings.compressorRatio = n.as<float>();
                            if (auto n = dspNode["Release"]) settings.compressorRelease = n.as<float>();
                            if (auto n = dspNode["GainMakeup"]) settings.compressorGainMakeup = n.as<float>();
                            if (auto n = dspNode["UseSidechain"]) settings.compressorUseSidechain = n.as<bool>();
                            break;
                        case AudioSourceComponent::DspType::Delay:
                            if (auto n = dspNode["DelayMs"]) settings.delayMs = n.as<float>();
                            if (auto n = dspNode["Feedback"]) settings.delayFeedback = n.as<float>();
                            break;
                    }
                    comp.dsps.push_back(settings);
                }
            }
        }

        // AudioListener Component
        if (JsonNode node = entityNode["AudioListener"])
        {
            auto &comp = desEntity.AddComponent<AudioListenerComponent>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            if (auto n = node["Primary"]) comp.primary = n.as<bool>();
            if (auto n = node["DopplerScale"]) comp.dopplerScale = n.as<float>();
            if (auto n = node["DistanceFactor"]) comp.distanceFactor = n.as<float>();
            if (auto n = node["RolloffScale"]) comp.rolloffScale = n.as<float>();
        }

        // WorldEnvironment
        if (JsonNode node = entityNode["WorldEnvironment"])
        {
            auto &comp = desEntity.AddComponent<WorldEnvironment>();
            if (auto n = node["SkyType"]) comp.skyType = static_cast<SkyType>(n.as<uint32_t>());
            if (auto n = node["HDRHandle"]) comp.hdrHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["EnableIBL"]) comp.enableIBL = n.as<bool>();
            if (auto n = node["Exposure"]) comp.exposure = n.as<float>();
            if (auto n = node["Gamma"]) comp.gamma = n.as<float>();
            if (auto n = node["Ambient"]) comp.ambient = n.as<float>();
            if (auto n = node["FogDensity"]) comp.fogDensity = n.as<float>();
            if (auto n = node["FogColor"]) comp.fogColor = n.as<glm::vec4>();
            if (auto n = node["FogStart"]) comp.fogStart = n.as<float>();
            if (auto n = node["FogEnd"]) comp.fogEnd = n.as<float>();

            if (auto n = node["RayleighScattering"]) comp.atmosphereParams.rayleighScattering = n.as<glm::vec3>();
            if (auto n = node["RayleighDensityH"]) comp.atmosphereParams.rayleighDensityH = n.as<float>();
            if (auto n = node["MieScattering"]) comp.atmosphereParams.mieScattering = n.as<glm::vec3>();
            if (auto n = node["MieDensityH"]) comp.atmosphereParams.mieDensityH = n.as<float>();
            if (auto n = node["MieG"]) comp.atmosphereParams.mieG = n.as<float>();
            if (auto n = node["OzoneAbsorption"]) comp.atmosphereParams.ozoneAbsorption = n.as<glm::vec3>();
            if (auto n = node["PlanetRadius"]) comp.atmosphereParams.planetRadius = n.as<float>();
            if (auto n = node["AtmosphereRadius"]) comp.atmosphereParams.atmosphereRadius = n.as<float>();
            if (auto n = node["GroundAlbedo"]) comp.atmosphereParams.groundAlbedo = n.as<glm::vec3>();

            if (JsonNode vfNode = node["VolumetricFog"])
            {
                auto &vf = comp.volumetricFog;
                if (auto n = vfNode["Enabled"]) vf.enabled = n.as<bool>();
                if (auto n = vfNode["Density"]) vf.density = n.as<float>();
                if (auto n = vfNode["Scattering"]) vf.scattering = n.as<float>();
                if (auto n = vfNode["Absorption"]) vf.absorption = n.as<float>();
                if (auto n = vfNode["Anisotropy"]) vf.anisotropy = n.as<float>();
                if (auto n = vfNode["HeightFalloff"]) vf.heightFalloff = n.as<float>();
                if (auto n = vfNode["HeightOffset"]) vf.heightOffset = n.as<float>();
                if (auto n = vfNode["MaxDistance"]) vf.maxDistance = n.as<float>();
                if (auto n = vfNode["LightShaftIntensity"]) vf.lightShaftIntensity = n.as<float>();
                if (auto n = vfNode["TemporalBlend"]) vf.temporalBlend = n.as<float>();
                if (auto n = vfNode["Albedo"]) vf.albedo = n.as<glm::vec3>();
            }

            if (JsonNode vcNode = node["VolumetricClouds"])
            {
                auto &vc = comp.volumetricClouds;
                if (auto n = vcNode["Enabled"]) vc.enabled = n.as<bool>();
                if (auto n = vcNode["Coverage"]) vc.coverage = n.as<float>();
                if (auto n = vcNode["Density"]) vc.density = n.as<float>();
                if (auto n = vcNode["BottomAltitude"]) vc.cloudBottomAltitude = n.as<float>();
                if (auto n = vcNode["TopAltitude"]) vc.cloudTopAltitude = n.as<float>();
                if (auto n = vcNode["Scale"]) vc.scale = n.as<float>();
                if (auto n = vcNode["DetailScale"]) vc.detailScale = n.as<float>();
                if (auto n = vcNode["WindSpeed"]) vc.windSpeed = n.as<float>();
                if (auto n = vcNode["WindDirection"]) vc.windDirection = n.as<glm::vec2>();
                if (auto n = vcNode["SilverLiningIntensity"]) vc.silverLiningIntensity = n.as<float>();
                if (auto n = vcNode["AmbientIntensity"]) vc.ambientIntensity = n.as<float>();
                if (auto n = vcNode["CloudColor"]) vc.cloudColor = n.as<glm::vec3>();
                if (auto n = vcNode["MaxDistance"]) vc.maxDistance = n.as<float>();
                if (auto n = vcNode["TemporalBlend"]) vc.temporalBlend = n.as<float>();
            }
        }

        // Text Component
        if (JsonNode node = entityNode["TextComponent"])
        {
            auto &comp = desEntity.AddComponent<TextComponent>();
            if (auto n = node["FontHandle"]) comp.fontHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Material2DHandle"]) comp.material2dHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Text"]) comp.text = n.as<std::string>();
            if (auto n = node["Color"]) comp.color = n.as<glm::vec4>();
            if (auto n = node["Kerning"]) comp.kerning = n.as<float>();
            if (auto n = node["LineSpacing"]) comp.lineSpacing = n.as<float>();
            if (auto n = node["FontSize"]) comp.fontSize = n.as<float>();
            if (auto n = node["ScreenSpace"]) comp.screenSpace = n.as<bool>();
            if (auto n = node["Billboard"]) comp.billboard = n.as<bool>();
            if (auto n = node["CenterAlign"]) comp.centerAlign = n.as<bool>();
        }

        // Widget Component
        if (JsonNode node = entityNode["WidgetComponent"])
        {
            auto &comp = desEntity.AddComponent<WidgetComponent>();
            if (auto n = node["WidgetHandle"]) comp.widgetHandle = AssetHandle(n.as<uint64_t>());
        }

        // Script component
        if (JsonNode node = entityNode["Script"])
        {
            auto &comp = desEntity.AddComponent<ScriptComponent>();
            if (auto h = node["ScriptHandle"]) comp.scriptHandle = AssetHandle(h.as<uint64_t>());
            if (auto n = node["ClassName"]) comp.className = n.as<std::string>();
            else if (auto n = node["Class"]) comp.className = n.as<std::string>();

            if (comp.scriptHandle != AssetHandle(0) && (comp.className.empty() || comp.className == "EMPTY"))
            {
                const std::string resolved = ScriptEngine::ResolveClassNameFromScriptAsset(comp.scriptHandle);
                if (!resolved.empty())
                    comp.className = resolved;
            }
            else if (comp.scriptHandle == AssetHandle(0) && !comp.className.empty() && comp.className != "EMPTY")
            {
                comp.scriptHandle = ScriptEngine::FindScriptAssetHandleForClass(comp.className);
            }

            ScriptEngine *scriptEngine = ScriptEngine::GetInstance();
            if (scriptEngine && scriptEngine->IsEntityClassExists(comp.className))
            {
                if (Ref<ScriptClass> scriptClass = scriptEngine->GetEntityClassByName(comp.className))
                {
                    if (JsonNode fieldsNode = node["Fields"])
                    {
                        std::unordered_map<std::string, ScriptInstanceField> instanceFields;
                        const auto &classFields = scriptClass->GetFields();

                        for (JsonNode fieldNode : fieldsNode)
                        {
                            if (auto name = fieldNode["Name"])
                            {
                                std::string fieldName = name.as<std::string>();
                                if (classFields.contains(fieldName))
                                {
                                    const ScriptField &fieldDef = classFields.at(fieldName);
                                    ScriptInstanceField instanceField;
                                    DeserializeScriptFieldValue(fieldNode, fieldName, fieldDef, instanceField);
                                    instanceFields[fieldName] = instanceField;
                                }
                            }
                        }
                        scriptClass->InsertInstanceFields(desEntity.GetUUID(), instanceFields);
                    }
                }
            }
        }

        if (JsonNode node = entityNode["LuaScript"])
        {
            auto &comp = desEntity.AddComponent<LuaScriptComponent>();
            if (auto h = node["ScriptHandle"]) comp.scriptHandle = AssetHandle(h.as<uint64_t>());
            if (auto path = node["ScriptPath"]) comp.scriptPath = path.as<std::string>();
            if (JsonNode fieldsNode = node["Fields"])
            {
                for (JsonNode fieldNode : fieldsNode)
                {
                    std::string fieldName;
                    LuaSerializedField field;
                    if (DeserializeLuaFieldEntry(fieldNode, fieldName, field))
                    {
                        comp.fields[fieldName] = std::move(field);
                    }
                }
            }
        }

        if (JsonNode node = entityNode["PrefabComponent"])
        {
            auto &comp = desEntity.AddComponent<PrefabComponent>();
            if (auto n = node["PrefabHandle"]) comp.prefabHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["PrefabEntityUUID"]) comp.prefabEntityUUID = UUID(n.as<uint64_t>());
            if (auto n = node["IsRoot"]) comp.isRoot = n.as<bool>();
        }

        JsonNode netNode = entityNode["NetworkIdentityComponent"];
        if (!netNode) netNode = entityNode["NetworkIdentity"];
        if (netNode)
        {
            auto &comp = desEntity.AddComponent<NetworkIdentityComponent>();
            if (auto n = netNode["IsLocalPlayer"]) comp.isLocalPlayer = n.as<bool>();
            if (auto n = netNode["Replicate"]) comp.replicate = n.as<bool>();
            if (auto n = netNode["SyncComponentsMask"]) comp.syncComponentsMask = n.as<uint32_t>();
            if (auto n = netNode["Prefab"]) comp.prefab = n.as<std::string>();
        }

        // Particle System Component
        if (JsonNode node = entityNode["ParticleSystem"])
        {
            auto &comp = desEntity.AddComponent<ParticleSystemComponent>();
            if (auto n = node["IsPlaying"]) comp.isPlaying = n.as<bool>();
            if (auto n = node["EmitterType"]) comp.settings.type = static_cast<ParticleEmitterType>(n.as<uint32_t>());
            if (auto n = node["BlendMode"]) comp.settings.blendMode = static_cast<ParticleBlendMode>(n.as<uint32_t>());
            if (auto n = node["MaxParticles"]) comp.settings.maxParticles = n.as<uint32_t>();
            if (auto n = node["EmissionRate"]) comp.settings.emissionRate = n.as<float>();
            if (auto n = node["LifetimeMin"]) comp.settings.lifetimeMin = n.as<float>();
            if (auto n = node["LifetimeMax"]) comp.settings.lifetimeMax = n.as<float>();
            if (auto n = node["VelocityMin"]) comp.settings.velocityMin = n.as<glm::vec3>();
            if (auto n = node["VelocityMax"]) comp.settings.velocityMax = n.as<glm::vec3>();
            if (auto n = node["Acceleration"]) comp.settings.acceleration = n.as<glm::vec3>();
            if (auto n = node["Drag"]) comp.settings.drag = n.as<float>();
            if (auto n = node["StartColor"]) comp.settings.startColor = n.as<glm::vec4>();
            if (auto n = node["EndColor"]) comp.settings.endColor = n.as<glm::vec4>();
            if (auto n = node["StartSize"]) comp.settings.startSize = n.as<glm::vec2>();
            if (auto n = node["EndSize"]) comp.settings.endSize = n.as<glm::vec2>();
            if (auto n = node["RotationSpeedMin"]) comp.settings.rotationSpeedMin = n.as<float>();
            if (auto n = node["RotationSpeedMax"]) comp.settings.rotationSpeedMax = n.as<float>();
            if (auto n = node["SpawnRadius"]) comp.settings.spawnRadius = n.as<float>();
            if (auto n = node["VelocityAlignment"]) comp.settings.velocityAlignment = n.as<float>();
            if (auto n = node["TextureHandle"]) comp.settings.textureHandle = AssetHandle(n.as<uint64_t>());
        }

        // NavMesh Component
        if (JsonNode node = entityNode["NavMesh"])
        {
            auto &comp = desEntity.AddComponent<NavMeshComponent>();
            if (auto n = node["AutoBakeOnStart"]) comp.autoBakeOnStart = n.as<bool>();
            if (auto n = node["DrawDebug"]) comp.drawDebug = n.as<bool>();
            if (auto n = node["CellSize"]) comp.settings.cellSize = n.as<float>();
            if (auto n = node["AgentRadius"]) comp.settings.agentRadius = n.as<float>();
            if (auto n = node["AgentHeight"]) comp.settings.agentHeight = n.as<float>();
            if (auto n = node["MaxSlopeDegrees"]) comp.settings.maxSlopeDegrees = n.as<float>();
            if (auto n = node["MaxStepHeight"]) comp.settings.maxStepHeight = n.as<float>();
            if (auto n = node["LayerMask"]) comp.settings.layerMask = n.as<uint32_t>();
            if (auto n = node["StaticOnly"]) comp.settings.staticOnly = n.as<bool>();
            if (auto n = node["SkipSensors"]) comp.settings.skipSensors = n.as<bool>();
            if (auto n = node["IncludeWithoutRigidbody"]) comp.settings.includeWithoutRigidbody = n.as<bool>();
            if (auto n = node["BoundsMin"]) comp.settings.boundsMin = n.as<glm::vec3>();
            if (auto n = node["BoundsMax"]) comp.settings.boundsMax = n.as<glm::vec3>();
        }

        // NavAgent Component
        if (JsonNode node = entityNode["NavAgent"])
        {
            auto &comp = desEntity.AddComponent<NavAgentComponent>();
            if (auto n = node["Radius"]) comp.radius = n.as<float>();
            if (auto n = node["Height"]) comp.height = n.as<float>();
            if (auto n = node["MaxSpeed"]) comp.maxSpeed = n.as<float>();
            if (auto n = node["Acceleration"]) comp.acceleration = n.as<float>();
            if (auto n = node["StoppingDistance"]) comp.stoppingDistance = n.as<float>();
            if (auto n = node["AvoidanceWeight"]) comp.avoidanceWeight = n.as<float>();
            if (auto n = node["AutoRotate"]) comp.autoRotate = n.as<bool>();
            if (auto n = node["UseRootMotion"]) comp.useRootMotion = n.as<bool>();
            if (auto n = node["AngularSpeed"]) comp.angularSpeed = n.as<float>();
            if (auto n = node["DrawDebug"]) comp.drawDebug = n.as<bool>();
            if (auto n = node["TargetPosition"]) comp.targetPosition = n.as<glm::vec3>();
            if (auto n = node["HasTarget"]) comp.hasTarget = n.as<bool>();
            if (auto n = node["FacingMode"]) comp.facingMode = static_cast<NavFacingMode>(n.as<int>());
            if (auto n = node["FaceTargetPosition"]) comp.faceTargetPosition = n.as<glm::vec3>();
        }

        // BehaviorTree Component
        if (JsonNode node = entityNode["BehaviorTree"])
        {
            auto &comp = desEntity.AddComponent<BehaviorTreeComponent>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            if (auto n = node["AutoUpdatePerception"]) comp.autoUpdatePerception = n.as<bool>();
            if (auto n = node["TickInterval"]) comp.tickInterval = n.as<float>();
            if (auto n = node["TreeName"]) comp.treeName = n.as<std::string>();
            if (auto n = node["PerceptionTargetUUID"]) comp.perceptionTargetUUID = UUID(n.as<uint64_t>());
            if (JsonNode pNode = node["Perception"])
            {
                if (auto n = pNode["SightRange"]) comp.perception.config.sightRange = n.as<float>();
                if (auto n = pNode["SightHalfAngleDeg"]) comp.perception.config.sightHalfAngleDeg = n.as<float>();
                if (auto n = pNode["EyeHeight"]) comp.perception.config.eyeHeight = n.as<float>();
                if (auto n = pNode["TargetHeightOffset"]) comp.perception.config.targetHeightOffset = n.as<float>();
                if (auto n = pNode["HearingRange"]) comp.perception.config.hearingRange = n.as<float>();
                if (auto n = pNode["AlertDecaySeconds"]) comp.perception.config.alertDecaySeconds = n.as<float>();
                if (auto n = pNode["SoundDecaySeconds"]) comp.perception.config.soundDecaySeconds = n.as<float>();
            }
        }

        // Ragdoll Component
        if (JsonNode node = entityNode["Ragdoll"])
        {
            auto &comp = desEntity.AddComponent<RagdollComponent>();
            if (auto n = node["Active"]) comp.active = n.as<bool>();
            if (auto n = node["TotalMass"]) comp.totalMass = n.as<float>();
            if (auto n = node["BlendWeight"]) comp.blendWeight = n.as<float>();
            if (auto n = node["PhysicsLayer"]) comp.physicsLayer = n.as<uint32_t>();
            if (JsonNode bonesNode = node["BoneConfigs"])
            {
                comp.boneConfigs.clear();
                for (JsonNode bNode : bonesNode)
                {
                    RagdollBoneConfig bc;
                    if (auto n = bNode["JointIndex"]) bc.jointIndex = n.as<int32_t>();
                    if (auto n = bNode["JointName"]) bc.jointName = n.as<std::string>();
                    if (auto n = bNode["HalfExtents"]) bc.halfExtents = n.as<glm::vec3>();
                    if (auto n = bNode["ColliderOffset"]) bc.colliderOffset = n.as<glm::vec3>();
                    if (auto n = bNode["UseCapsule"]) bc.useCapsule = n.as<bool>();
                    if (auto n = bNode["CapsuleRadius"]) bc.capsuleRadius = n.as<float>();
                    if (auto n = bNode["CapsuleHalfHeight"]) bc.capsuleHalfHeight = n.as<float>();
                    if (auto n = bNode["Mass"]) bc.mass = n.as<float>();
                    if (auto n = bNode["SwingConeDeg"]) bc.swingConeDeg = n.as<float>();
                    if (auto n = bNode["TwistMinDeg"]) bc.twistMinDeg = n.as<float>();
                    if (auto n = bNode["TwistMaxDeg"]) bc.twistMaxDeg = n.as<float>();
                    if (auto n = bNode["JointFriction"]) bc.jointFriction = n.as<float>();
                    comp.boneConfigs.push_back(std::move(bc));
                }
            }
        }

        // Decal Component
        if (JsonNode node = entityNode["Decal"])
        {
            auto &comp = desEntity.AddComponent<DecalComponent>();
            if (auto n = node["AlbedoTexture"]) comp.albedoTexture = AssetHandle(n.as<uint64_t>());
            if (auto n = node["NormalTexture"]) comp.normalTexture = AssetHandle(n.as<uint64_t>());
            if (auto n = node["RoughnessTexture"]) comp.roughnessTexture = AssetHandle(n.as<uint64_t>());
            if (auto n = node["Tint"]) comp.tint = n.as<glm::vec4>();
            if (auto n = node["BoxExtents"]) comp.boxExtents = n.as<glm::vec3>();
            if (auto n = node["Opacity"]) comp.opacity = n.as<float>();
            if (auto n = node["RoughnessOverride"]) comp.roughnessOverride = n.as<float>();
            if (auto n = node["MetallicOverride"]) comp.metallicOverride = n.as<float>();
            if (auto n = node["AngleFadeThreshold"]) comp.angleFadeThreshold = n.as<float>();
            if (auto n = node["SortPriority"]) comp.sortPriority = n.as<int32_t>();
            if (auto n = node["Visible"]) comp.visible = n.as<bool>();
            if (auto n = node["Lifetime"]) comp.lifetime = n.as<float>();
            if (auto n = node["FadeOutDuration"]) comp.fadeOutDuration = n.as<float>();
        }

        if (JsonNode node = entityNode["VirtualCamera"])
        {
            auto &comp = desEntity.AddComponent<VirtualCameraComponent>();
            if (auto n = node["Priority"]) comp.priority = n.as<int32_t>();
            if (auto n = node["Active"]) comp.active = n.as<bool>();
            if (auto n = node["Mode"]) comp.mode = static_cast<VirtualCameraMode>(n.as<int>());
            if (auto n = node["Fov"]) comp.fov = n.as<float>();
            if (auto n = node["NearClip"]) comp.nearClip = n.as<float>();
            if (auto n = node["FarClip"]) comp.farClip = n.as<float>();
            if (auto n = node["BlendDuration"]) comp.blendDuration = n.as<float>();
            if (auto n = node["BlendCurve"]) comp.blendCurve = static_cast<CameraBlendCurve>(n.as<int>());
            if (auto n = node["FollowTargetUUID"]) comp.followTargetUUID = UUID(n.as<uint64_t>());
            if (auto n = node["LookAtTargetUUID"]) comp.lookAtTargetUUID = UUID(n.as<uint64_t>());
            if (auto n = node["FollowOffset"]) comp.followOffset = n.as<glm::vec3>();
            if (auto n = node["SoftZoneDeadband"]) comp.softZoneDeadband = n.as<float>();
            if (auto n = node["LeadAheadFactor"]) comp.leadAheadFactor = n.as<float>();
            if (auto n = node["Damping"]) comp.damping = n.as<float>();
            if (auto n = node["DynamicFovOffset"]) comp.dynamicFovOffset = n.as<float>();
            if (auto n = node["Yaw"]) comp.yaw = n.as<float>();
            if (auto n = node["Pitch"]) comp.pitch = n.as<float>();
        }

        if (JsonNode node = entityNode["SpringArm"])
        {
            auto &comp = desEntity.AddComponent<SpringArmComponent>();
            if (auto n = node["TargetArmLength"]) { comp.targetArmLength = n.as<float>(); comp.currentArmLength = comp.targetArmLength; }
            if (auto n = node["ProbeRadius"]) comp.probeRadius = n.as<float>();
            if (auto n = node["CollisionLayerMask"]) comp.collisionLayerMask = n.as<uint32_t>();
            if (auto n = node["PullInSpeed"]) comp.pullInSpeed = n.as<float>();
            if (auto n = node["EaseOutSpeed"]) comp.easeOutSpeed = n.as<float>();
            if (auto n = node["MinDitherDistance"]) comp.minDitherDistance = n.as<float>();
            if (auto n = node["SocketOffset"]) comp.socketOffset = n.as<glm::vec3>();
        }

        if (JsonNode node = entityNode["TimeDilation"])
        {
            auto &comp = desEntity.AddComponent<TimeDilationComponent>();
            if (auto n = node["LocalTimeScale"]) comp.localTimeScale = n.as<float>();
            if (auto n = node["Group"]) comp.group = static_cast<TimeGroup>(n.as<int>());
        }

        if (JsonNode node = entityNode["GameplayTag"])
        {
            auto &comp = desEntity.AddComponent<GameplayTagComponent>();
            if (auto n = node["TagsCsv"])
            {
                const std::string csv = n.as<std::string>();
                size_t start = 0;
                while (start < csv.size())
                {
                    const size_t comma = csv.find(',', start);
                    const std::string tok = (comma == std::string::npos) ? csv.substr(start) : csv.substr(start, comma - start);
                    if (!tok.empty()) comp.AddTag(tok);
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
        }

        if (JsonNode node = entityNode["VfxEffect"])
        {
            auto &comp = desEntity.AddComponent<VfxEffectComponent>();
            if (auto n = node["EffectHandle"]) comp.effectHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["PlayOnStart"]) comp.playOnStart = n.as<bool>();
            if (auto n = node["Loop"]) comp.loop = n.as<bool>();
            if (auto n = node["Speed"]) comp.speed = n.as<float>();
            if (auto n = node["Scale"]) comp.scale = n.as<float>();
            if (auto n = node["Tint"]) comp.tint = n.as<glm::vec4>();
            if (auto n = node["DynamicInput"]) comp.dynamicInput = n.as<glm::vec4>();
            if (auto n = node["AutoDestroy"]) comp.autoDestroy = n.as<bool>();
        }

        if (JsonNode node = entityNode["TrailRenderer"])
        {
            auto &comp = desEntity.AddComponent<TrailRendererComponent>();
            if (auto n = node["Emitting"]) comp.emitting = n.as<bool>();
            if (auto n = node["Lifetime"]) comp.lifetime = n.as<float>();
            if (auto n = node["MinVertexDistance"]) comp.minVertexDistance = n.as<float>();
            if (auto n = node["StartWidth"]) comp.startWidth = n.as<float>();
            if (auto n = node["EndWidth"]) comp.endWidth = n.as<float>();
            if (auto n = node["StartColor"]) comp.startColor = n.as<glm::vec4>();
            if (auto n = node["EndColor"]) comp.endColor = n.as<glm::vec4>();
            if (auto n = node["TextureHandle"]) comp.textureHandle = AssetHandle(n.as<uint64_t>());
            if (auto n = node["SocketName"]) comp.socketName = n.as<std::string>();
            if (auto n = node["Offset"]) comp.offset = n.as<glm::vec3>();
            if (auto n = node["MaxPoints"]) comp.maxPoints = n.as<uint32_t>();
            if (auto n = node["Additive"]) comp.additive = n.as<bool>();
        }

        if (JsonNode node = entityNode["AudioReverbZone"])
        {
            auto &comp = desEntity.AddComponent<AudioReverbZoneComponent>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            if (auto n = node["MinDistance"]) comp.minDistance = n.as<float>();
            if (auto n = node["MaxDistance"]) comp.maxDistance = n.as<float>();
            if (auto n = node["DecayTime"]) comp.decayTime = n.as<float>();
            if (auto n = node["EarlyDelay"]) comp.earlyDelay = n.as<float>();
            if (auto n = node["LateDelay"]) comp.lateDelay = n.as<float>();
            if (auto n = node["HighCut"]) comp.highCut = n.as<float>();
            if (auto n = node["Diffusion"]) comp.diffusion = n.as<float>();
            if (auto n = node["Density"]) comp.density = n.as<float>();
            if (auto n = node["WetLevel"]) comp.wetLevel = n.as<float>();
            if (auto n = node["DryLevel"]) comp.dryLevel = n.as<float>();
            if (auto n = node["Priority"]) comp.priority = n.as<int32_t>();
        }

        if (JsonNode node = entityNode["SaveableEntity"])
        {
            auto &comp = desEntity.AddComponent<SaveableEntityComponent>();
            if (auto n = node["SaveKey"]) comp.saveKey = n.as<std::string>();
            if (auto n = node["SaveTransform"]) comp.saveTransform = n.as<bool>();
            if (auto n = node["SaveVisibility"]) comp.saveVisibility = n.as<bool>();
            if (auto n = node["SaveTags"]) comp.saveTags = n.as<bool>();
            if (auto n = node["CustomStateJson"]) comp.customStateJson = n.as<std::string>();
        }

        if (JsonNode node = entityNode["StreamingVolume"])
        {
            auto &comp = desEntity.AddComponent<StreamingVolumeComponent>();
            if (auto n = node["TargetCellId"]) comp.targetCellId = UUID(n.as<uint64_t>());
            if (auto n = node["LoadOnEnter"]) comp.loadOnEnter = n.as<bool>();
            if (auto n = node["UnloadOnExit"]) comp.unloadOnExit = n.as<bool>();
            if (auto n = node["TriggerRadius"]) comp.triggerRadius = n.as<float>();
        }

        // Vehicle Component
        if (JsonNode node = entityNode["Vehicle"])
        {
            auto &comp = desEntity.AddComponent<VehicleComponent>();
            if (auto n = node["Enabled"]) comp.enabled = n.as<bool>();
            auto &d = comp.desc;
            if (auto n = node["Up"]) d.up = n.as<glm::vec3>();
            if (auto n = node["Forward"]) d.forward = n.as<glm::vec3>();
            if (auto n = node["MaxPitchRollAngle"]) d.maxPitchRollAngle = n.as<float>();
            if (auto n = node["MaxEngineTorque"]) d.maxEngineTorque = n.as<float>();
            if (auto n = node["MinRPM"]) d.minRPM = n.as<float>();
            if (auto n = node["MaxRPM"]) d.maxRPM = n.as<float>();
            if (auto n = node["DifferentialRatio"]) d.differentialRatio = n.as<float>();
            if (JsonNode wheelsNode = node["Wheels"])
            {
                d.wheels.clear();
                for (JsonNode wNode : wheelsNode)
                {
                    physics::WheelDesc w;
                    if (auto n = wNode["AttachmentPoint"]) w.attachmentPoint = n.as<glm::vec3>();
                    if (auto n = wNode["SuspensionDirection"]) w.suspensionDirection = n.as<glm::vec3>();
                    if (auto n = wNode["SteeringAxis"]) w.steeringAxis = n.as<glm::vec3>();
                    if (auto n = wNode["WheelUp"]) w.wheelUp = n.as<glm::vec3>();
                    if (auto n = wNode["WheelForward"]) w.wheelForward = n.as<glm::vec3>();
                    if (auto n = wNode["SuspensionMinLength"]) w.suspensionMinLength = n.as<float>();
                    if (auto n = wNode["SuspensionMaxLength"]) w.suspensionMaxLength = n.as<float>();
                    if (auto n = wNode["SuspensionFrequency"]) w.suspensionFrequency = n.as<float>();
                    if (auto n = wNode["SuspensionDamping"]) w.suspensionDamping = n.as<float>();
                    if (auto n = wNode["Radius"]) w.radius = n.as<float>();
                    if (auto n = wNode["Width"]) w.width = n.as<float>();
                    if (auto n = wNode["MaxSteerAngle"]) w.maxSteerAngle = n.as<float>();
                    if (auto n = wNode["MaxBrakeTorque"]) w.maxBrakeTorque = n.as<float>();
                    if (auto n = wNode["MaxHandBrakeTorque"]) w.maxHandBrakeTorque = n.as<float>();
                    if (auto n = wNode["Driven"]) w.driven = n.as<bool>();
                    d.wheels.push_back(w);
                }
            }
        }

        return desEntity;
    }
}
