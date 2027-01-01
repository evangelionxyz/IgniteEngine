// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "entity.hpp"

#include "ignite/audio/fmod_sound.hpp"
#include "ignite/audio/fmod_audio.hpp"
#include "ignite/audio/sound_cue.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/audio/surface_audio_table.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/graphics/vfx/effekseer_system.hpp"
#include "ignite/graphics/vfx/trail_renderer.hpp"
#include "ignite/graphics/renderer/decal_pool.hpp"
#include "ignite/world/world_partition.hpp"
#include "ignite/animation/ik_solver.hpp"
#include "ignite/animation/ragdoll_system.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/renderer/renderer_2d.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/physics/2d/physics_2d.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/math/transform.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/lua/lua_engine.hpp"
#include "ignite/scripting/lua/lua_script_runtime.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"
#include "ignite/project/project.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "scene_manager.hpp"
#include "ignite/net/net_protocol.hpp"
#include "ignite/net/network_manager.hpp"

namespace ignite
{
    namespace
    {
        void SyncMeshAnimatorParams(SkeletalMeshComponent &meshComp, const AnimatorController &controller)
        {
            IGN_PROFILE_FUNCTION();

            std::erase_if(meshComp.runtimeParams, [&controller](const auto &kv)
            {
                return controller.GetParam(kv.first) == nullptr;
            });

            for (const auto &[name, param] : controller.params)
            {
                AnimParam *runtimeParam = Animator::FindAnimParam(meshComp.runtimeParams, param.name);
                if (!runtimeParam)
                {
                    meshComp.runtimeParams[name] = param;
                    continue;
                }

                if (runtimeParam->type != param.type)
                {
                    *runtimeParam = param;
                }
            }
        }

        void ApplyMeshRuntimeParamsToController(const SkeletalMeshComponent &meshComp, AnimatorController &controller)
        {
            IGN_PROFILE_FUNCTION();

            for (auto &[name, param] : controller.params)
            {
                if (const AnimParam *runtimeParam = Animator::FindAnimParam(meshComp.runtimeParams, param.name))
                {
                    param.type = runtimeParam->type;
                    param.floatVal = runtimeParam->floatVal;
                    param.intVal = runtimeParam->intVal;
                    param.boolVal = runtimeParam->boolVal;
                    param.strVal = runtimeParam->strVal;
                    param.triggerPending = runtimeParam->triggerPending;
                    param.triggerRemainingSec = runtimeParam->triggerRemainingSec;
                }
            }
        }

        void SyncControllerTriggersBackToMesh(SkeletalMeshComponent &meshComp, const AnimatorController &controller)
        {
            for (const auto &[name, param] : controller.params)
            {
                if (param.type != AnimParam::Type::Trigger)
                    continue;
                if (AnimParam *runtimeParam = Animator::FindAnimParam(meshComp.runtimeParams, name))
                {
                    runtimeParam->triggerPending = param.triggerPending;
                    runtimeParam->triggerRemainingSec = param.triggerRemainingSec;
                }
            }
        }

        FMOD::DSP *CreateAudioSourceDsp(const AudioSourceComponent::DspSettings &settings)
        {
            FMOD::DSP *dsp = nullptr;
            FMOD_DSP_TYPE dspType = FMOD_DSP_TYPE_UNKNOWN;

            switch (settings.type)
            {
                case AudioSourceComponent::DspType::Reverb: dspType = FMOD_DSP_TYPE_SFXREVERB; break;
                case AudioSourceComponent::DspType::Distortion: dspType = FMOD_DSP_TYPE_DISTORTION; break;
                case AudioSourceComponent::DspType::Chorus: dspType = FMOD_DSP_TYPE_CHORUS; break;
                case AudioSourceComponent::DspType::Compressor: dspType = FMOD_DSP_TYPE_COMPRESSOR; break;
                case AudioSourceComponent::DspType::Delay: dspType = FMOD_DSP_TYPE_ECHO; break;
            }

            if (dspType == FMOD_DSP_TYPE_UNKNOWN)
            {
                return nullptr;
            }

            FMOD::System *fmodSystem = FmodAudio::GetFmodSystem();
            if (!fmodSystem || fmodSystem->createDSPByType(dspType, &dsp) != FMOD_OK || !dsp)
            {
                return nullptr;
            }

            switch (settings.type)
            {
                case AudioSourceComponent::DspType::Reverb:
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DECAYTIME, settings.reverbDecayTime);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_EARLYDELAY, settings.reverbEarlyDelay);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_LATEDELAY, settings.reverbLateDelay);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_HFREFERENCE, settings.reverbHighFrequencyReference);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DIFFUSION, settings.reverbDiffusion);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DENSITY, settings.reverbDensity);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_LOWSHELFFREQUENCY, settings.reverbLowShelfGain);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_HIGHCUT, settings.reverbHighCut);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_DRYLEVEL, settings.reverbDryLevel);
                    dsp->setParameterFloat(FMOD_DSP_SFXREVERB_WETLEVEL, settings.reverbWetLevel);
                    break;
                case AudioSourceComponent::DspType::Distortion:
                    dsp->setParameterFloat(FMOD_DSP_DISTORTION_LEVEL, settings.distortionLevel);
                    break;
                case AudioSourceComponent::DspType::Chorus:
                    dsp->setParameterFloat(FMOD_DSP_CHORUS_MIX, settings.chorusMix);
                    dsp->setParameterFloat(FMOD_DSP_CHORUS_RATE, settings.chorusRate);
                    dsp->setParameterFloat(FMOD_DSP_CHORUS_DEPTH, settings.chorusDepth);
                    break;
                case AudioSourceComponent::DspType::Compressor:
                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_THRESHOLD, settings.compressorThreshold);
                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_RATIO, settings.compressorRatio);
                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_RELEASE, settings.compressorRelease);
                    dsp->setParameterFloat(FMOD_DSP_COMPRESSOR_GAINMAKEUP, settings.compressorGainMakeup);
                    dsp->setParameterBool(FMOD_DSP_COMPRESSOR_USESIDECHAIN, settings.compressorUseSidechain);
                    break;
                case AudioSourceComponent::DspType::Delay:
                    dsp->setParameterFloat(FMOD_DSP_ECHO_DELAY, settings.delayMs);
                    dsp->setParameterFloat(FMOD_DSP_ECHO_FEEDBACK, settings.delayFeedback);
                    break;
            }

            dsp->setActive(settings.enabled);
            return dsp;
        }

        void RebuildAudioSourceDspChain(const AudioSourceComponent &audioSource, const Ref<FmodSound> &sound)
        {
            if (!sound)
            {
                return;
            }

            sound->ClearDsps(true);
            for (const auto &dspSettings : audioSource.dsps)
            {
                if (FMOD::DSP *dsp = CreateAudioSourceDsp(dspSettings))
                {
                    sound->AddDsp(dsp);
                }
            }
        }
    }

    // ===============================================
    // Scene Class
    // ===============================================
    Scene::Scene()
        : registry(nullptr)
        , m_SceneRenderer(nullptr)
        , m_Project(nullptr)
        , m_AssetManager(nullptr)
        , m_Physics2D(nullptr)
        , m_Physics3D(nullptr)
        , m_ViewportWidth(0)
        , m_ViewportHeight(0)
    {
        registry = new entt::registry();
    }

    Scene::Scene(Project *project)
        : m_Project(project)
        , m_SceneRenderer(nullptr)
        , m_AssetManager(nullptr)
        , m_Physics2D(nullptr)
        , m_Physics3D(nullptr)
        , m_ViewportWidth(1280)
        , m_ViewportHeight(720)
    {
        registry = new entt::registry();

        if (m_Project)
        {
            m_Physics2D = m_Project->GetPhysics2D();
            m_Physics3D = m_Project->GetPhysics3D();
        }
        else if (auto activeProj = Project::GetActive())
        {
            m_Project = activeProj.get();
            m_Physics2D = m_Project->GetPhysics2D();
            m_Physics3D = m_Project->GetPhysics3D();
        }

        m_AssetManager = AssetManager::GetInstance();
        m_AssetChangeToken = SignalBus::Subscribe<AssetChangeSignal>(
        [this](const AssetChangeSignal &signal)
        {
            OnAssetChangeSignal(signal);
        });
    }

    Scene::~Scene()
    {
        if (NetworkManager *nm = NetworkManager::GetInstance())
        {
            if (nm->GetActiveScene() == this)
            {
                nm->SetActiveScene(nullptr);
            }
        }

        m_LuaScriptRuntime.reset();

        // Remove signal
        SignalBus::Unsubscribe<AssetChangeSignal>(m_AssetChangeToken);
        m_AssetChangeToken = kInvalidSignalToken;

        m_Physics3D = nullptr;
        m_Physics2D = nullptr;

        // Clear all entities from registry before deletion
        if (registry)
        {
            auto terrainView = registry->view<TerrainComponent>();
            for (auto e : terrainView)
            {
                auto &comp = terrainView.get<TerrainComponent>(e);
                comp.ReleaseGPU();
            }

            registry->clear();
            delete registry;
        }
        registry = nullptr;

        // Clear entity map
        entities.clear();
        m_LoadedAssets.clear();
        m_SharedAnimatorCache.clear();
        m_SharedAnimatorRuntime.clear();
        m_AssetManager = nullptr;
        m_Project = nullptr;
    }

    void Scene::OnStart(ESceneState playOrSimulateState)
    {
        LOG_ASSERT(playOrSimulateState == ESceneState::Play || playOrSimulateState == ESceneState::Simulate, "Invalid scene state for OnStart");

        m_State = playOrSimulateState;
        m_PreviousState = playOrSimulateState;
        m_GameplayPaused = false;

        PreloadReferencedAssets();

        if (auto *scriptEngine = ScriptEngine::GetInstance())
        {
            scriptEngine->SetSceneContext(this);
        }
        lua::LuaEngine::SetActiveScene(this);

        m_LuaScriptRuntime = CreateScope<lua::ScriptRuntime>(this);

        // reset time
        timeInSeconds = 0.0f;

        // Ensure world transforms are computed from local transforms before creating physics bodies
        UpdateTransforms(0.0f);

        for (entt::entity e : registry->view<AudioListenerComponent>())
        {
            registry->get<AudioListenerComponent>(e).runtimeHasPrevPos = false;
        }
        for (entt::entity e : registry->view<AudioSourceComponent>())
        {
            registry->get<AudioSourceComponent>(e).runtimeHasPrevPos = false;
        }
        UpdateAudio(0.0f);

        // play on start audio
        auto audioView = registry->view<AudioSourceComponent>();
        for (entt::entity e : audioView)
        {
            AudioSourceComponent &as = audioView.get<AudioSourceComponent>(e);
            if (as.handle == AssetHandle(0))
                continue;

            Ref<FmodSound> sound = m_AssetManager ? m_AssetManager->GetAsset<FmodSound>(as.handle) : nullptr;
            if (sound)
            {
                RebuildAudioSourceDspChain(as, sound);

                sound->Stop();
                sound->SetSpatial(as.spatial);
                if (as.spatial && registry->all_of<TransformComponent>(e))
                {
                    sound->Set3DMinMaxDistance(as.minDistance, as.maxDistance);
                    sound->Set3DAttributes(registry->get<TransformComponent>(e).world.translation, glm::vec3(0.0f));
                }

                if (as.playOnStart)
                    sound->Play();

                sound->SetVolume(as.volume);
                sound->SetPitch(as.pitch);
                sound->SetPan(as.pan);
                sound->SetMode(as.loop ? FMOD_LOOP_NORMAL : FMOD_LOOP_OFF);
                if (as.spatial && registry->all_of<TransformComponent>(e))
                {
                    sound->Set3DMinMaxDistance(as.minDistance, as.maxDistance);
                    sound->Set3DAttributes(registry->get<TransformComponent>(e).world.translation, glm::vec3(0.0f));
                }
            }

        }

        if (m_Physics2D)
        {
            m_Physics2D->SimulationStart();
            for (entt::entity e : registry->view<Rigidbody2DComponent>())
            {
                CreatePhysics2DBody(Entity{ e, this });
            }
        }

        if (m_Physics3D)
        {
            physics::Physics3DSettings pSettings;
            if (auto assetManager = AssetManager::GetInstance())
            {
                if (auto project = assetManager->LockActiveProject())
                {
                    pSettings = project->GetInfo().physicsSettings;
                }
            }
            m_Physics3D->SimulationStart(pSettings);

            auto createCollider = [&](Entity entity, const TransformComponent &tr) -> Ref<physics::PhysicsCollider>
            {
                if (entity.HasComponent<BoxColliderComponent>())
                {
                    auto &box = entity.GetComponent<BoxColliderComponent>();
                    physics::BoxColliderDesc desc;
                    desc.center = box.center * tr.world.scale;
                    desc.halfExtents = glm::abs(box.scale * tr.world.scale);
                    auto col = m_Physics3D->CreateBoxCollider(desc);
                    box.collider = col;
                    return col;
                }
                else if (entity.HasComponent<SphereColliderComponent>())
                {
                    auto &sphere = entity.GetComponent<SphereColliderComponent>();
                    physics::SphereColliderDesc desc;
                    desc.center = sphere.center * tr.world.scale;
                    const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                    desc.radius = sphere.radius * maxScale;
                    auto col = m_Physics3D->CreateSphereCollider(desc);
                    sphere.collider = col;
                    return col;
                }
                else if (entity.HasComponent<CapsuleColliderComponent>())
                {
                    auto &capsule = entity.GetComponent<CapsuleColliderComponent>();

                    const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                    const float radius = capsule.radius * maxScale;

                    physics::CapsuleColliderDesc desc;
                    desc.center = capsule.center * tr.world.scale;
                    desc.radius = radius;
                    desc.halfHeight = glm::max(capsule.height * 0.5f - capsule.radius, 0.0f) * maxScale;
                    auto col = m_Physics3D->CreateCapsuleCollider(desc);
                    capsule.collider = col;
                    return col;
                }
                else if (entity.HasComponent<PlaneColliderComponent>())
                {
                    auto &plane = entity.GetComponent<PlaneColliderComponent>();
                    physics::PlaneColliderDesc desc;
                    desc.center = plane.center * tr.world.scale;
                    desc.scale = glm::abs(plane.scale * tr.world.scale);
                    auto col = m_Physics3D->CreatePlaneCollider(desc);
                    plane.collider = col;
                    return col;
                }
                else if (entity.HasComponent<MeshColliderComponent>())
                {
                    auto &meshComp = entity.GetComponent<MeshColliderComponent>();
                    physics::MeshColliderDesc desc;

                    if (meshComp.vertices.empty() || meshComp.indices.empty())
                    {
                        AssetManager *assetMgr = m_AssetManager ? m_AssetManager : AssetManager::GetInstance();
                        if (assetMgr)
                        {
                            if (entity.HasComponent<StaticMeshComponent>())
                            {
                                const auto &smc = entity.GetComponent<StaticMeshComponent>();
                                if (smc.handle != AssetHandle(0))
                                {
                                    auto sm = assetMgr->GetAsset<StaticMesh>(smc.handle);
                                    if (!sm)
                                    {
                                        sm = assetMgr->GetAssetImmediate<StaticMesh>(smc.handle);
                                    }
                                    if (sm)
                                    {
                                        sm->ExtractMeshData(meshComp.vertices, meshComp.indices);
                                    }
                                }
                            }
                            else if (entity.HasComponent<SkeletalMeshComponent>())
                            {
                                const auto &skc = entity.GetComponent<SkeletalMeshComponent>();
                                if (skc.handle != AssetHandle(0))
                                {
                                    auto skm = assetMgr->GetAsset<SkeletalMesh>(skc.handle);
                                    if (!skm)
                                    {
                                        skm = assetMgr->GetAssetImmediate<SkeletalMesh>(skc.handle);
                                    }
                                    if (skm)
                                    {
                                        skm->ExtractMeshData(meshComp.vertices, meshComp.indices);
                                    }
                                }
                            }
                        }
                    }

                    desc.vertices.reserve(meshComp.vertices.size());
                    for (const auto &v : meshComp.vertices)
                    {
                        desc.vertices.push_back(v * tr.world.scale);
                    }
                    desc.indices = meshComp.indices;

                    desc.center = meshComp.center * tr.world.scale;
                    desc.isConvex = meshComp.convex || (entity.HasComponent<RigidbodyComponent>() && entity.GetComponent<RigidbodyComponent>().bodyType == physics::BodyType::Dynamic);
                    auto col = m_Physics3D->CreateMeshCollider(desc);
                    meshComp.collider = col;
                    return col;
                }
                else if (entity.HasComponent<HeightFieldColliderComponent>())
                {
                    auto &hfComp = entity.GetComponent<HeightFieldColliderComponent>();
                    physics::HeightFieldColliderDesc desc;

                    if (entity.HasComponent<TerrainComponent>())
                    {
                        auto &tc = entity.GetComponent<TerrainComponent>();
                        tc.data->worldSize = tc.worldSize;
                        tc.data->maxHeight = tc.maxHeight;

                        physics::HeightFieldColliderDesc desc;
                        uint32_t res = tc.data->resolution;
                        float step = tc.worldSize / static_cast<float>(res - 1);
                        float halfSize = tc.worldSize * 0.5f;

                        desc.center = glm::vec3(-halfSize, 0.0f, -halfSize) * tr.world.scale;
                        desc.scale = glm::vec3(step, tc.maxHeight, step) * tr.world.scale;
                        desc.sampleCount = res;
                        desc.heights = tc.data->heightmap;
                        desc.holeMask = tc.data->holeMask;

                        auto col = m_Physics3D->CreateHeightFieldCollider(desc);
                        return col;
                    }

                    desc.center = hfComp.center * tr.world.scale;
                    desc.scale = hfComp.scale * tr.world.scale;
                    desc.sampleCount = hfComp.sampleCount;
                    desc.heights = hfComp.heights;
                    auto col = m_Physics3D->CreateHeightFieldCollider(desc);
                    hfComp.collider = col;
                    return col;
                }

                if (entity.HasComponent<TerrainComponent>())
                {
                    auto &tc = entity.GetComponent<TerrainComponent>();
                    if (tc.data && !tc.data->heightmap.empty() && tc.data->resolution >= 2)
                    {
                        tc.data->worldSize = tc.worldSize;
                        tc.data->maxHeight = tc.maxHeight;

                        physics::HeightFieldColliderDesc desc;
                        uint32_t res = tc.data->resolution;
                        float step = tc.worldSize / static_cast<float>(res - 1);
                        float halfSize = tc.worldSize * 0.5f;

                        desc.center = glm::vec3(-halfSize, 0.0f, -halfSize) * tr.world.scale;
                        desc.scale = glm::vec3(step, tc.maxHeight, step) * tr.world.scale;
                        desc.sampleCount = res;
                        desc.heights = tc.data->heightmap;
                        desc.holeMask = tc.data->holeMask;

                        auto col = m_Physics3D->CreateHeightFieldCollider(desc);
                        tc.collider = col;
                        return col;
                    }
                }
                return nullptr;
            };

            std::unordered_set<entt::entity> processedEntities;

            for (entt::entity e : registry->view<RigidbodyComponent>())
            {
                Entity entity{ e, this };
                auto &rb = entity.GetComponent<RigidbodyComponent>();
                auto &tr = entity.GetTransform();
                uint64_t userData = static_cast<uint64_t>(entity.GetUUID());

                const bool isDynamicAgent = entity.HasComponent<NavAgentComponent>() || entity.HasComponent<CharacterControllerComponent>();
                if (isDynamicAgent)
                {
                    rb.bodyType = physics::BodyType::Kinematic;
                }

                physics::RigidBodyDesc rbDesc;
                rbDesc.bodyType = rb.bodyType;
                rbDesc.motionQuality = rb.motionQuality;
                rbDesc.layer = rb.layer;
                rbDesc.useGravity = rb.useGravity;
                rbDesc.mass = rb.mass;
                rbDesc.friction = rb.friction;
                rbDesc.restitution = rb.restitution;
                rbDesc.rotateX = rb.rotateX;
                rbDesc.rotateY = rb.rotateY;
                rbDesc.rotateZ = rb.rotateZ;
                rbDesc.moveX = rb.moveX;
                rbDesc.moveY = rb.moveY;
                rbDesc.moveZ = rb.moveZ;

                physics::PhysicsTransformData transformData;
                transformData.position = tr.world.translation;
                transformData.rotation = tr.world.rotation;

                Ref<physics::PhysicsCollider> collider = createCollider(entity, tr);

                if (rb.bodyType == physics::BodyType::Dynamic || rb.bodyType == physics::BodyType::Kinematic)
                {
                    rb.dynamicActor = m_Physics3D->CreateDynamicBody(rbDesc, transformData, userData, collider);
                }
                else
                {
                    rb.staticActor = m_Physics3D->CreateStaticBody(rbDesc, transformData, userData, collider);
                }
                processedEntities.insert(e);
            }

            auto createStaticBodyForStandaloneCollider = [&](entt::entity e)
            {
                if (processedEntities.contains(e))
                    return;

                Entity entity{ e, this };
                auto &tr = entity.GetTransform();
                uint64_t userData = static_cast<uint64_t>(entity.GetUUID());

                const bool isDynamicAgent = entity.HasComponent<NavAgentComponent>() || entity.HasComponent<CharacterControllerComponent>();
                physics::RigidBodyDesc rbDesc;
                rbDesc.bodyType = isDynamicAgent ? physics::BodyType::Kinematic : physics::BodyType::Static;

                physics::PhysicsTransformData transformData;
                transformData.position = tr.world.translation;
                transformData.rotation = tr.world.rotation;

                Ref<physics::PhysicsCollider> collider = createCollider(entity, tr);
                if (collider)
                {
                    if (isDynamicAgent)
                    {
                        auto dynActor = m_Physics3D->CreateDynamicBody(rbDesc, transformData, userData, collider);
                        if (entity.HasComponent<RigidbodyComponent>())
                        {
                            auto &rb = entity.GetComponent<RigidbodyComponent>();
                            rb.bodyType = physics::BodyType::Kinematic;
                            rb.dynamicActor = dynActor;
                        }
                        else
                        {
                            auto &rb = entity.AddComponent<RigidbodyComponent>();
                            rb.bodyType = physics::BodyType::Kinematic;
                            rb.dynamicActor = dynActor;
                        }
                    }
                    else
                    {
                        auto staticActor = m_Physics3D->CreateStaticBody(rbDesc, transformData, userData, collider);
                        if (entity.HasComponent<RigidbodyComponent>())
                        {
                            entity.GetComponent<RigidbodyComponent>().staticActor = staticActor;
                        }
                        else
                        {
                            auto &rb = entity.AddComponent<RigidbodyComponent>();
                            rb.bodyType = physics::BodyType::Static;
                            rb.staticActor = staticActor;
                        }
                    }
                }
                processedEntities.insert(e);
            };

            for (entt::entity e : registry->view<BoxColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<SphereColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<CapsuleColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<PlaneColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<MeshColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<HeightFieldColliderComponent>()) createStaticBodyForStandaloneCollider(e);
            for (entt::entity e : registry->view<TerrainComponent>()) createStaticBodyForStandaloneCollider(e);

            for (entt::entity e : registry->view<CharacterControllerComponent>())
            {
                Entity entity{ e, this };
                auto &cc = entity.GetComponent<CharacterControllerComponent>();
                auto &tr = entity.GetTransform();
                uint64_t userData = static_cast<uint64_t>(entity.GetUUID());

                const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                const float radius = cc.radius * maxScale;
                const float halfHeight = glm::max(cc.height * 0.5f - cc.radius, 0.0f) * maxScale;

                physics::CharacterControllerDesc ccDesc;
                ccDesc.center = cc.center * tr.world.scale;
                ccDesc.radius = radius;
                ccDesc.halfHeight = halfHeight;
                ccDesc.mass = cc.mass;
                ccDesc.friction = cc.friction;
                ccDesc.gravityFactor = cc.gravityFactor;
                ccDesc.maxStepHeight = cc.maxStepHeight;
                ccDesc.stickToFloorStepDown = cc.stickToFloorStepDown;
                ccDesc.maxSlopeAngle = cc.maxSlopeAngle;
                ccDesc.layer = cc.layer;
                ccDesc.up = cc.up;

                auto charActor = m_Physics3D->CreateCharacterController(ccDesc, userData);
                if (charActor)
                {
                    charActor->SetPosition(tr.world.translation);
                    charActor->SetRotation(tr.world.rotation);
                    charActor->SetLinearVelocity(cc.linearVelocity);
                }
                cc.desiredVelocity = cc.linearVelocity;
                cc.character = charActor;
            }

            // Create physics joints after all dynamic and static bodies have been created
            for (entt::entity e : registry->view<PhysicsJointComponent>())
            {
                Entity entity{ e, this };
                if (!entity.HasComponent<RigidbodyComponent>())
                {
                    continue;
                }

                auto &jointComp = entity.GetComponent<PhysicsJointComponent>();
                auto &rbA = entity.GetComponent<RigidbodyComponent>();
                auto &trA = entity.GetTransform();

                auto dynamicBodyA = rbA.dynamicActor.lock();
                auto staticBodyA = rbA.staticActor.lock();
                if (!dynamicBodyA && !staticBodyA)
                {
                    continue;
                }

                physics::TransformDesc transformA;
                transformA.position = trA.world.translation;
                transformA.rotation = trA.world.rotation;
                transformA.scale = trA.world.scale;

                Ref<physics::PhysicsDynamicActor> dynamicBodyB = nullptr;
                Ref<physics::PhysicsStaticActor> staticBodyB = nullptr;
                physics::TransformDesc transformB;

                if (jointComp.connectedEntity != UUID(0) && jointComp.connectedEntity != entity.GetUUID())
                {
                    Entity connected = SceneManager::GetEntity(this, jointComp.connectedEntity);
                    if (connected.IsValid())
                    {
                        auto &trB = connected.GetTransform();
                        transformB.position = trB.world.translation;
                        transformB.rotation = trB.world.rotation;
                        transformB.scale = trB.world.scale;

                        if (connected.HasComponent<RigidbodyComponent>())
                        {
                            auto &rbB = connected.GetComponent<RigidbodyComponent>();
                            dynamicBodyB = rbB.dynamicActor.lock();
                            staticBodyB = rbB.staticActor.lock();
                        }
                    }
                }

                uint64_t userData = static_cast<uint64_t>(entity.GetUUID());
                jointComp.runtimeJoint = m_Physics3D->CreateJoint(
                    jointComp.desc,
                    userData,
                    dynamicBodyA,
                    staticBodyA,
                    transformA,
                    dynamicBodyB,
                    staticBodyB,
                    transformB
                );
                jointComp.dirty = false;
            }
        }

        registry->view<ScriptComponent>().each([this](entt::entity e, ScriptComponent &script)
        {
            Entity entity{ e, this };
            ScriptInstanceID instanceID = entity.GetUUID();
            script.runtimeScriptInstance = ScriptEngine::GetInstance()->OnCreateEntityInstance(instanceID, script.className);
        });

        if (m_LuaScriptRuntime)
        {
            registry->view<LuaScriptComponent>().each([this](entt::entity e, LuaScriptComponent &script)
            {
                const Entity entity{ e, this };
                std::filesystem::path path = script.scriptPath;
                if (script.scriptHandle != AssetHandle(0) && m_AssetManager)
                {
                    const auto &meta = m_AssetManager->GetMetaData(script.scriptHandle);
                    if (!meta.filepath.empty())
                    {
                        path = meta.filepath;
                    }
                }
                m_LuaScriptRuntime->CreateInstance(entity.GetUUID(), path, script.scriptHandle);
            });
        }

        registry->view<SkeletalMeshComponent>().each([](entt::entity, SkeletalMeshComponent &smc)
        {
            smc.ResetAnimatorRuntime();
        });

        m_SharedAnimatorRuntime.clear();
    }

    void Scene::OnStop()
    {
        if (!IsRunning())
            return;

        m_State = ESceneState::Stop;
        m_PreviousState = ESceneState::Stop;
        m_GameplayPaused = false;
        m_HitStopRemaining = 0.0f;
        m_HitStopEntityFilter.clear();
        m_RawDeltaTime = 0.0f;
        m_EffectiveDeltaTime = 0.0f;
        m_CameraManager.Reset();
        ClearDebugDraw();

        m_StepFrame = 0;
        timeInSeconds = 0.0f;

        m_ScriptScheduler.Clear();
        m_FiredScriptTimers.clear();
        m_NavCrowd.Clear();
        registry->view<VehicleComponent>().each([](entt::entity, VehicleComponent &vc)
        {
            if (vc.runtimeVehicle)
            {
                vc.runtimeVehicle->DestroyVehicle();
                vc.runtimeVehicle.reset();
            }
        });
        registry->view<RagdollComponent>().each([](entt::entity, RagdollComponent &rc)
        {
            if (rc.runtimeRagdoll)
            {
                rc.runtimeRagdoll->Destroy();
                rc.runtimeRagdoll.reset();
            }
            rc.runtimeWasActive = false;
        });

        registry->view<AudioReverbZoneComponent>().each([](entt::entity, AudioReverbZoneComponent &rz)
        {
            if (rz.runtimeReverb3D)
            {
                static_cast<FMOD::Reverb3D *>(rz.runtimeReverb3D)->release();
                rz.runtimeReverb3D = nullptr;
            }
        });

        registry->view<VfxEffectComponent>().each([](entt::entity, VfxEffectComponent &vc)
        {
            if (vc.runtimeHandle >= 0)
            {
                EffekseerSystem::Get().Stop(vc.runtimeHandle);
                vc.runtimeHandle = -1;
            }
            vc.runtimePlaying = false;
            vc.runtimeStartedOnce = false;
            vc.runtimePlayRequested = false;
            vc.runtimeStopRequested = false;
        });
        TrailRenderer::Get().ClearAll();
        DecalPool::Get().Clear(this);

        m_LuaScriptRuntime.reset();

        registry->view<AudioSourceComponent>().each([this](entt::entity e, AudioSourceComponent &as)
        {
            if (as.handle == AssetHandle(0))
                return;

            if (m_AssetManager->IsAssetLoaded(as.handle))
            {
                Ref<FmodSound> sound = m_AssetManager->GetAsset<FmodSound>(as.handle);
                if (sound)
                    sound->Stop();
            }
        });

        registry->view<ScriptComponent>().each([this](entt::entity e, ScriptComponent &script)
        {
            Entity entity { e, this };
            script.runtimeScriptInstance = nullptr;
            const ScriptInstanceID instanceID = entity.GetUUID();
            if (auto *scriptEngine = ScriptEngine::GetInstance())
            {
                scriptEngine->OnDestroyEntityInstance(instanceID);
            }
        });

        if (auto *scriptEngine = ScriptEngine::GetInstance())
        {
            scriptEngine->ClearSceneContext();
        }
        if (lua::LuaEngine::GetActiveScene() == this)
        {
            lua::LuaEngine::SetActiveScene(nullptr);
        }

        m_SharedAnimatorRuntime.clear();

        if (m_Physics2D)
        {
            for (entt::entity e : registry->view<Rigidbody2DComponent>())
            {
                DestroyPhysics2DBody(Entity{ e, this });
            }
            m_Physics2D->SimulationStop();
        }
        if (m_Physics3D)
        {
            m_Physics3D->SimulationStop();
            for (entt::entity e : registry->view<PhysicsJointComponent>())
            {
                auto &jointComp = registry->get<PhysicsJointComponent>(e);
                jointComp.runtimeJoint.reset();
            }

            for (entt::entity e : registry->view<RigidbodyComponent>())
            {
                auto &rb = registry->get<RigidbodyComponent>(e);
                rb.dynamicActor.reset();
                rb.staticActor.reset();
            }

            for (entt::entity e : registry->view<CharacterControllerComponent>())
            {
                auto &cc = registry->get<CharacterControllerComponent>(e);
                cc.character.reset();
            }
        }
    }

    void Scene::Pause()
    {
        if (m_State == ESceneState::Paused)
        {
            m_State = (m_PreviousState != ESceneState::Stop && m_PreviousState != ESceneState::None) ? m_PreviousState : ESceneState::Play;
        }
        else if (m_State == ESceneState::Play || m_State == ESceneState::Simulate)
        {
            m_PreviousState = m_State;
            m_State = ESceneState::Paused;
        }
    }

    void Scene::Resume()
    {
        if (m_State == ESceneState::Paused)
        {
            m_State = (m_PreviousState != ESceneState::Stop && m_PreviousState != ESceneState::None) ? m_PreviousState : ESceneState::Play;
        }
    }

    void Scene::StepFrame(int frame)
    {
        m_StepFrame = frame;
    }

    void Scene::SetGameplayPaused(bool paused)
    {
        m_GameplayPaused = paused;
    }

    void Scene::ToggleGameplayPause()
    {
        SetGameplayPaused(!m_GameplayPaused);
    }

    void Scene::UpdateTransforms(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();
        ScopedCPUTimer cpuUpdateTransforms(CPUTimingSlot::SceneUpdateTransforms);
        UpdateAnimations(deltaTime);

        registry->view<IDComponent, TransformComponent>().each([this](entt::entity e, const auto &id, const auto &tr)
        {
            if (id.parent == 0)
            {
                UpdateTransformRecursive(Entity{ e, this }, glm::mat4(1.0f), false);
            }
        });

        auto staticMeshView = registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            auto [tr, rc, smc] = staticMeshView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            const bool hasCollider = registry->any_of<MeshColliderComponent>(e);
            if (smc.hasCachedBounds && smc.cachedWorldVersion == tr.worldVersion && smc.cachedMeshHandle == smc.handle && !hasCollider)
                continue;

            if (auto mesh = m_AssetManager->GetAsset<StaticMesh>(smc.handle))
            {
                const glm::mat4 worldMatrix = tr.hasCachedWorld ? tr.cachedWorldMatrix : tr.world.GetMatrix();
                smc.normalMatrix = glm::transpose(glm::inverse(glm::mat3(worldMatrix)));
                smc.worldAABB = mesh->localAABB.Transform(worldMatrix);
                smc.cachedWorldVersion = tr.worldVersion;
                smc.cachedMeshHandle = smc.handle;
                smc.hasCachedBounds = true;

                if (hasCollider)
                {
                    auto &mc = registry->get<MeshColliderComponent>(e);
                    if (mc.vertices.empty() || mc.indices.empty())
                    {
                        if (mesh->ExtractMeshData(mc.vertices, mc.indices))
                        {
                            mc.dirty = true;
                        }
                    }
                }
            }
        }

        auto meshColliderSkelView = registry->view<SkeletalMeshComponent, MeshColliderComponent>();
        for (entt::entity e : meshColliderSkelView)
        {
            auto [skc, mc] = meshColliderSkelView.get<SkeletalMeshComponent, MeshColliderComponent>(e);
            if (skc.handle == AssetHandle(0) || (!mc.vertices.empty() && !mc.indices.empty()))
                continue;

            if (auto skm = m_AssetManager->GetAsset<SkeletalMesh>(skc.handle))
            {
                if (skm->ExtractMeshData(mc.vertices, mc.indices))
                {
                    mc.dirty = true;
                }
            }
        }

        auto cameraView = registry->view<TransformComponent, CameraComponent>();
        for (auto entity : cameraView)
        {
            const auto &[tr, cc] = cameraView.get<TransformComponent, CameraComponent>(entity);
            cc.camera.SetTransform(tr.world.GetMatrix());
        }
    }

    void Scene::UpdateTransformRecursive(Entity entity, const glm::mat4 &parentWorldTransform, bool parentChanged)
    {
        TransformComponent &transform = entity.GetTransform();
        auto &id = entity.GetComponent<IDComponent>();

        const bool localChanged = !transform.hasCachedWorld || transform.dirty
            || transform.local.translation != transform.lastLocalTranslation
            || transform.local.rotation != transform.lastLocalRotation
            || transform.local.scale != transform.lastLocalScale;
        const bool changed = parentChanged || localChanged;

        if (changed)
        {
            transform.cachedWorldMatrix = parentWorldTransform * transform.local.GetMatrix();
            Transform::Decompose(transform.cachedWorldMatrix, transform.world);
            transform.lastLocalTranslation = transform.local.translation;
            transform.lastLocalRotation = transform.local.rotation;
            transform.lastLocalScale = transform.local.scale;
            transform.hasCachedWorld = true;
            transform.dirty = false;
            ++transform.worldVersion;
        }

        for (const UUID &childUUID : id.children)
        {
            Entity child = SceneManager::GetEntity(this, childUUID);
            UpdateTransformRecursive(child, transform.cachedWorldMatrix, changed);
        }
    }

    void Scene::SyncPostPhysicsTransforms()
    {
        IGN_PROFILE_FUNCTION();

        registry->view<IDComponent, TransformComponent>().each([this](entt::entity e, const auto &id, const auto &)
        {
            if (id.parent == 0)
            {
                UpdateTransformRecursive(Entity{ e, this }, glm::mat4(1.0f), false);
            }
        });

        auto staticMeshView = registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            const auto &[tr, rc, smc] = staticMeshView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            if (auto mesh = m_AssetManager->GetAsset<StaticMesh>(smc.handle))
            {
                const auto worldMatrix = tr.world.GetMatrix();
                smc.normalMatrix = glm::transpose(glm::inverse(glm::mat3(worldMatrix)));
                smc.worldAABB = mesh->localAABB.Transform(worldMatrix);
            }
        }

        auto skeletalMeshView = registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
        for (entt::entity e : skeletalMeshView)
        {
            const auto &[tr, rc, smc] = skeletalMeshView.get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            if (auto mesh = m_AssetManager->GetAsset<SkeletalMesh>(smc.handle))
            {
                const auto worldMatrix = tr.world.GetMatrix();
                smc.normalMatrix = glm::transpose(glm::inverse(glm::mat3(worldMatrix)));
                smc.worldAABB = mesh->localAABB.Transform(worldMatrix);
            }
        }

        auto cameraView = registry->view<TransformComponent, CameraComponent>();
        for (auto entity : cameraView)
        {
            const auto &[tr, cc] = cameraView.get<TransformComponent, CameraComponent>(entity);
            cc.camera.SetTransform(tr.world.GetMatrix());
        }
    }

    void Scene::OnUpdateEdit(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();
        timeInSeconds += deltaTime;
        m_StepFrame++;

        UpdateTransforms(deltaTime);
    }

    void Scene::OnFixedUpdateEdit()
    {
        // {
        // 	IGN_PROFILE_SCOPE("Scene::Physics2D");
        // 	m_Physics2D->Simulate(1.0f / 60.0f);
        // }
        //
        // {
        // 	IGN_PROFILE_SCOPE("Scene::Physics3D");
        // 	m_JoltScene->Simulate(1.0f / 60.0f);
        // }
    }

    Entity Scene::GetPrimaryCamera()
    {
        auto camView = registry->view<CameraComponent>();
        for (entt::entity entity : camView)
        {
            CameraComponent &cam = camView.get<CameraComponent>(entity);
            if (cam.primary)
                return Entity { entity, this };
        }

        return Entity{};
    }

    Entity Scene::GetPrimaryAudioListener()
    {
        if (!registry)
            return Entity{};

        Entity fallback;
        auto listenerView = registry->view<TransformComponent, AudioListenerComponent>();
        for (entt::entity entity : listenerView)
        {
            const auto &al = listenerView.get<AudioListenerComponent>(entity);
            if (!al.enabled)
                continue;

            if (al.primary)
                return Entity{ entity, this };

            if (!fallback.IsValid())
                fallback = Entity{ entity, this };
        }

        return fallback;
    }

    void Scene::UpdateAudio(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();

        if (!registry)
            return;

        AudioMixer::Get().Update(deltaTime);

        glm::vec3 listenerPos(0.0f);
        uint64_t listenerUUID = 0ULL;
        bool hasListener = false;
        if (Entity listener = GetPrimaryAudioListener())
        {
            const auto &tr = listener.GetComponent<TransformComponent>();
            auto &al = listener.GetComponent<AudioListenerComponent>();

            listenerPos = tr.world.translation;
            listenerUUID = static_cast<uint64_t>(listener.GetUUID());
            hasListener = true;
            const glm::vec3 fwd = tr.world.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            const glm::vec3 up = tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 vel(0.0f);
            if (al.runtimeHasPrevPos && deltaTime > 1e-5f)
            {
                vel = (listenerPos - al.runtimePrevPos) / deltaTime;
            }
            al.runtimePrevPos = listenerPos;
            al.runtimeHasPrevPos = true;

            FmodAudio::Set3DSettings(al.dopplerScale, al.distanceFactor, al.rolloffScale);
            FmodAudio::SetListenerAttributes(listenerPos, vel, fwd, up);
        }

        auto srcView = registry->view<TransformComponent, AudioSourceComponent>();
        for (entt::entity e : srcView)
        {
            const auto &tr = srcView.get<TransformComponent>(e);
            auto &as = srcView.get<AudioSourceComponent>(e);

            glm::vec3 srcVel(0.0f);
            if (as.runtimeHasPrevPos && deltaTime > 1e-5f)
            {
                srcVel = (tr.world.translation - as.runtimePrevPos) / deltaTime;
            }
            else if (const auto *rb = registry->try_get<RigidbodyComponent>(e))
            {
                srcVel = rb->linearVelocity;
            }
            as.runtimePrevPos = tr.world.translation;
            as.runtimeHasPrevPos = true;

            if (as.handle == AssetHandle(0) || !m_AssetManager)
                continue;

            Ref<FmodSound> sound = m_AssetManager->GetAsset<FmodSound>(as.handle);
            if (!sound)
                continue;

            if (!as.mixerBus.empty())
            {
                if (FMOD::ChannelGroup *busGroup = AudioMixer::Get().GetBusChannelGroup(as.mixerBus))
                {
                    sound->AddToChannelGroup(busGroup);
                }
            }

            sound->SetSpatial(as.spatial);
            if (as.spatial)
            {
                sound->Set3DMinMaxDistance(as.minDistance, as.maxDistance);
                sound->Set3DAttributes(tr.world.translation, srcVel);

                if (FMOD::Channel *ch = sound->GetFmodChannel())
                {
                    FMOD_MODE mode = 0;
                    if (ch->getMode(&mode) == FMOD_OK)
                    {
                        mode &= ~(FMOD_3D_INVERSEROLLOFF | FMOD_3D_LINEARROLLOFF | FMOD_3D_LINEARSQUAREROLLOFF | FMOD_3D_INVERSETAPEREDROLLOFF);
                        switch (as.rolloffMode)
                        {
                            case AudioSourceComponent::AudioRolloffMode::Linear:         mode |= FMOD_3D_LINEARROLLOFF; break;
                            case AudioSourceComponent::AudioRolloffMode::LinearSquare:   mode |= FMOD_3D_LINEARSQUAREROLLOFF; break;
                            case AudioSourceComponent::AudioRolloffMode::InverseTapered: mode |= FMOD_3D_INVERSETAPEREDROLLOFF; break;
                            case AudioSourceComponent::AudioRolloffMode::Inverse:
                            default:                                                     mode |= FMOD_3D_INVERSEROLLOFF; break;
                        }
                        ch->setMode(mode);
                    }

                    // Jolt occlusion raycast between listener and spatial audio source
                    float targetOcclusion = 0.0f;
                    if (as.enableOcclusion && hasListener && m_Physics3D)
                    {
                        const glm::vec3 toSrc = tr.world.translation - listenerPos;
                        const float dist = glm::length(toSrc);
                        if (dist > 0.1f)
                        {
                            Ray ray(listenerPos, toSrc / dist);
                            RaycastHit hit;
                            if (m_Physics3D->Raycast(ray, hit, dist - 0.05f))
                            {
                                const uint64_t selfUUID = registry->any_of<IDComponent>(e)
                                    ? static_cast<uint64_t>(registry->get<IDComponent>(e).uuid) : 0ULL;
                                if (hit.userData != selfUUID && hit.userData != listenerUUID)
                                {
                                    targetOcclusion = glm::clamp(as.occlusionStrength, 0.0f, 1.0f);
                                }
                            }
                        }
                    }

                    const float smooth = glm::clamp(deltaTime * std::max(0.5f, as.occlusionSmoothSpeed), 0.0f, 1.0f);
                    as.runtimeOcclusion = as.runtimeOcclusion + (targetOcclusion - as.runtimeOcclusion) * smooth;
                    ch->set3DOcclusion(as.runtimeOcclusion, as.runtimeOcclusion * 0.5f);
                }
            }

            if (deltaTime > 0.0f)
            {
                sound->Update(deltaTime);
            }
        }

        // Update 3D Reverb Zones
        if (FMOD::System *fmodSys = FmodAudio::GetFmodSystem())
        {
            auto rzView = registry->view<TransformComponent, AudioReverbZoneComponent>();
            for (entt::entity e : rzView)
            {
                const auto &tr = rzView.get<TransformComponent>(e);
                auto &rz = rzView.get<AudioReverbZoneComponent>(e);
                FMOD::Reverb3D *rev = static_cast<FMOD::Reverb3D *>(rz.runtimeReverb3D);
                if (!rev)
                {
                    if (fmodSys->createReverb3D(&rev) == FMOD_OK && rev)
                        rz.runtimeReverb3D = rev;
                }
                if (rev)
                {
                    FMOD_VECTOR pos{ tr.world.translation.x, tr.world.translation.y, tr.world.translation.z };
                    rev->set3DAttributes(&pos, std::max(0.0f, rz.minDistance), std::max(rz.minDistance + 0.1f, rz.maxDistance));
                    FMOD_REVERB_PROPERTIES props = FMOD_PRESET_GENERIC;
                    props.DecayTime = rz.decayTime;
                    props.EarlyDelay = rz.earlyDelay;
                    props.LateDelay = rz.lateDelay;
                    props.HighCut = rz.highCut;
                    props.Diffusion = rz.diffusion;
                    props.Density = rz.density;
                    props.WetLevel = rz.wetLevel;
                    rev->setProperties(&props);
                    rev->setActive(rz.enabled);
                }
            }
        }
    }

    void Scene::UpdateVfx(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();
        if (!registry)
            return;

        // Advance pooled decals
        DecalPool::Get().Update(this, deltaTime);

        // Sync Effekseer VFX effect components
        auto vfxView = registry->view<TransformComponent, VfxEffectComponent>();
        bool anyActive = false;
        for (entt::entity e : vfxView)
        {
            const auto &tr = vfxView.get<TransformComponent>(e);
            auto &vc = vfxView.get<VfxEffectComponent>(e);

            if (vc.runtimeStopRequested)
            {
                vc.runtimeStopRequested = false;
                if (vc.runtimeHandle >= 0)
                {
                    EffekseerSystem::Get().Stop(vc.runtimeHandle);
                    vc.runtimeHandle = -1;
                }
                vc.runtimePlaying = false;
            }

            const bool shouldStart = vc.runtimePlayRequested || (vc.playOnStart && !vc.runtimeStartedOnce && IsRunning());
            if (shouldStart && vc.effectHandle != AssetHandle(0) && m_AssetManager)
            {
                vc.runtimePlayRequested = false;
                vc.runtimeStartedOnce = true;
                if (Ref<VfxEffect> asset = m_AssetManager->GetAsset<VfxEffect>(vc.effectHandle))
                {
                    const std::filesystem::path &fxPath = asset->GetEffectPath();
                    if (!fxPath.empty())
                    {
                        if (vc.runtimeHandle >= 0)
                            EffekseerSystem::Get().Stop(vc.runtimeHandle);
                        const float effSpeed = vc.speed * asset->GetDefaultSpeed();
                        vc.runtimeHandle = EffekseerSystem::Get().Play(fxPath, tr.world.translation, glm::eulerAngles(tr.world.rotation), vc.scale, effSpeed);
                        vc.runtimePlaying = (vc.runtimeHandle >= 0);
                    }
                }
            }

            if (vc.runtimeHandle >= 0)
            {
                if (!EffekseerSystem::Get().Exists(vc.runtimeHandle))
                {
                    if (vc.loop && IsRunning() && vc.effectHandle != AssetHandle(0) && m_AssetManager)
                    {
                        if (Ref<VfxEffect> asset = m_AssetManager->GetAsset<VfxEffect>(vc.effectHandle))
                        {
                            vc.runtimeHandle = EffekseerSystem::Get().Play(asset->GetEffectPath(), tr.world.translation, glm::eulerAngles(tr.world.rotation), vc.scale, vc.speed * asset->GetDefaultSpeed());
                            vc.runtimePlaying = (vc.runtimeHandle >= 0);
                        }
                    }
                    else
                    {
                        vc.runtimeHandle = -1;
                        vc.runtimePlaying = false;
                    }
                }
                else
                {
                    anyActive = true;
                    glm::mat4 worldM = tr.world.GetMatrix() * glm::scale(glm::mat4(1.0f), glm::vec3(vc.scale));
                    EffekseerSystem::Get().SetTransform(vc.runtimeHandle, worldM);
                    EffekseerSystem::Get().SetSpeed(vc.runtimeHandle, vc.speed);
                    EffekseerSystem::Get().SetAllColor(vc.runtimeHandle, vc.tint);
                    for (int i = 0; i < 4; ++i)
                        EffekseerSystem::Get().SetDynamicInput(vc.runtimeHandle, i, vc.dynamicInput[i]);
                }
            }
        }

        if (anyActive || EffekseerSystem::Get().GetActiveInstanceCount() > 0)
            EffekseerSystem::Get().Update(deltaTime);

        // Update TrailRenderer components (resolving optional socket on self or parent SkeletalMeshComponent)
        auto trailView = registry->view<IDComponent, TransformComponent, TrailRendererComponent>();
        for (entt::entity e : trailView)
        {
            const auto &idComp = trailView.get<IDComponent>(e);
            const auto &tr = trailView.get<TransformComponent>(e);
            const auto &tc = trailView.get<TrailRendererComponent>(e);

            glm::mat4 attachMat = tr.world.GetMatrix();
            if (!tc.socketName.empty() && m_AssetManager)
            {
                auto resolveSocket = [&](entt::entity candidate) -> bool
                {
                    if (!registry->all_of<SkeletalMeshComponent, TransformComponent>(candidate))
                        return false;
                    const auto &smc = registry->get<SkeletalMeshComponent>(candidate);
                    const auto &str = registry->get<TransformComponent>(candidate);
                    if (Ref<SkeletalMesh> mesh = m_AssetManager->GetAsset<SkeletalMesh>(smc.handle))
                    {
                        if (Ref<Skeleton> skel = m_AssetManager->GetAsset<Skeleton>(mesh->GetSkeletonHandle()))
                        {
                            attachMat = smc.GetSocketWorldTransform(str.world.GetMatrix(), *skel, tc.socketName);
                            return true;
                        }
                    }
                    return false;
                };
                if (!resolveSocket(e) && idComp.parent != UUID(0))
                {
                    if (auto it = entities.find(idComp.parent); it != entities.end())
                        resolveSocket(it->second);
                }
            }

            const glm::vec3 worldPos = glm::vec3(attachMat * glm::vec4(tc.offset, 1.0f));
            const glm::vec3 worldUp = glm::mat3(attachMat) * glm::vec3(0.0f, 1.0f, 0.0f);
            TrailRenderer::Get().UpdateEntityTrail(idComp.uuid, worldPos, worldUp, tc, deltaTime);
        }
    }

    Ref<WidgetCanvas> Scene::GetRootWidget() const
    {
        const auto &widgetView = registry->view<WidgetComponent>();
        for (const auto e : widgetView)
        {
            const WidgetComponent &widgetComp = widgetView.get<WidgetComponent>(e);
            if (widgetComp.widgetHandle == AssetHandle(0))
                continue;

            return m_AssetManager->GetAsset<WidgetCanvas>(widgetComp.widgetHandle);
        }

        return nullptr;
    }

    void Scene::OnUpdateRuntimeSimulate(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();

        // Cap maximum delta time to prevent physics explosions/instability during large frame hitches
        if (deltaTime > 0.1f)
            deltaTime = 0.1f;

        m_RawDeltaTime = deltaTime;
        if (m_HitStopRemaining > 0.0f)
        {
            m_HitStopRemaining = std::max(0.0f, m_HitStopRemaining - m_RawDeltaTime);
            if (m_HitStopRemaining <= 0.0f)
                m_HitStopEntityFilter.clear();
        }
        const float globalScale = (m_HitStopRemaining > 0.0f && m_HitStopEntityFilter.empty() && (m_HitStopGroupMask & (1u << static_cast<uint32_t>(TimeGroup::Default))) != 0)
            ? std::min(m_TimeScale, m_HitStopScale)
            : m_TimeScale;
        deltaTime *= globalScale;
        m_EffectiveDeltaTime = deltaTime;

        bool runSimTick = !IsPaused();
        if (!runSimTick && m_StepFrame > 0)
        {
            --m_StepFrame;
            runSimTick = true;
        }

        if (runSimTick)
        {
            if (m_GameplayPaused)
            {
                IGN_PROFILE_SCOPE("Scene::GameplayPausedTick");
                registry->view<ScriptComponent>().each([](entt::entity, ScriptComponent &script)
                {
                    if (script.runtimeScriptInstance)
                        script.runtimeScriptInstance->InvokeOnUpdate(0.0f);
                });
                if (m_LuaScriptRuntime)
                    m_LuaScriptRuntime->Update(0.0f);
                return;
            }

            IGN_PROFILE_SCOPE("Scene::RuntimeTick");
            timeInSeconds += deltaTime;
            ClearDebugDraw();

            {
                IGN_PROFILE_SCOPE("Scene::Script OnUpdate");
                registry->view<ScriptComponent>().each([this, deltaTime](entt::entity e, ScriptComponent &script)
                {
                    if (script.runtimeScriptInstance)
                        script.runtimeScriptInstance->InvokeOnUpdate(deltaTime);
                });
                if (m_LuaScriptRuntime)
                    m_LuaScriptRuntime->Update(deltaTime);
            }

            UpdateTransforms(deltaTime);

            // Update physics
            {
                IGN_PROFILE_SCOPE("Scene::Physics2D");
                if (m_Physics2D)
                {
                    m_Physics2D->Simulate(deltaTime);

                    for (const auto e : registry->view<Rigidbody2DComponent>())
                    {
                        TransformComponent &tr = registry->get<TransformComponent>(e);
                        Rigidbody2DComponent &rb = registry->get<Rigidbody2DComponent>(e);

                        if (rb.isGizmoDragging)
                            continue;

                        const bool isRemote2D = IsClient() && registry->any_of<NetworkIdentityComponent>(e) && !registry->get<NetworkIdentityComponent>(e).isLocalPlayer;
                        if (isRemote2D)
                        {
                            if (m_Physics2D->IsValidBody(rb.bodyId))
                            {
                                m_Physics2D->SetPosition(rb.bodyId, { tr.world.translation.x, tr.world.translation.y });
                            }
                            continue;
                        }

                        if (rb.dirty && m_Physics2D->IsValidBody(rb.bodyId))
                        {
                            m_Physics2D->SetLinearVelocity(rb.bodyId, rb.linearVelocity);
                            m_Physics2D->SetAngularVelocity(rb.bodyId, rb.angularVelocity);
                            m_Physics2D->SetGravityScale(rb.bodyId, rb.gravityScale);
                            m_Physics2D->SetLinearDamping(rb.bodyId, rb.linearDamping);
                            m_Physics2D->SetAngularDamping(rb.bodyId, rb.angularDamping);
                            m_Physics2D->SetAwake(rb.bodyId, rb.isAwake);
                            rb.isEnabled ? m_Physics2D->ActivateBody(rb.bodyId) : m_Physics2D->DeactivateBody(rb.bodyId);
                            m_Physics2D->SetEnableSleeping(rb.bodyId, rb.enableSleeping);
                            m_Physics2D->SetMotionLock(rb.bodyId, false, false, rb.fixedRotation);
                            rb.dirty = false;
                        }

                        if (registry->any_of<BoxCollider2DComponent>(e))
                        {
                            BoxCollider2DComponent &bc = registry->get<BoxCollider2DComponent>(e);
                            if (bc.dirty && b2Shape_IsValid(bc.shapeId))
                            {
                                b2Shape_SetFriction(bc.shapeId, bc.friction);
                                b2Shape_SetDensity(bc.shapeId, bc.density, true);
                                b2Shape_SetRestitution(bc.shapeId, bc.restitution);

                                float width = glm::abs(bc.size.x * tr.world.scale.x);
                                float height = glm::abs(bc.size.y * tr.world.scale.y);

                                width = glm::max(width, glm::epsilon<float>());
                                height = glm::max(height, glm::epsilon<float>());
                                const b2Vec2 offset = { bc.offset.x * tr.world.scale.x, bc.offset.y * tr.world.scale.y };
                                const b2Polygon boxShape = b2MakeOffsetBox(width, height, offset, b2MakeRot(0.0f));
                                b2Shape_SetPolygon(bc.shapeId, &boxShape);
                                bc.dirty = false;
                            }
                        }

                        if (registry->any_of<CircleCollider2DComponent>(e))
                        {
                            CircleCollider2DComponent &cc = registry->get<CircleCollider2DComponent>(e);
                            if (cc.dirty && b2Shape_IsValid(cc.shapeId))
                            {
                                b2Shape_SetFriction(cc.shapeId, cc.friction);
                                b2Shape_SetDensity(cc.shapeId, cc.density, true);
                                b2Shape_SetRestitution(cc.shapeId, cc.restitution);

                                const b2Circle circleShape = {
                                    .center = { cc.center.x, cc.center.y },
                                    .radius = cc.radius
                                };
                                b2Shape_SetCircle(cc.shapeId, &circleShape);
                                cc.dirty = false;
                            }
                        }

                        if (m_Physics2D->IsValidBody(rb.bodyId))
                        {
                            glm::vec2 pos = m_Physics2D->GetPosition(rb.bodyId);
                            float rotAngle = m_Physics2D->GetRotation(rb.bodyId);

                            glm::vec3 worldTranslation = { pos.x, pos.y, tr.world.translation.z };
                            glm::quat worldRotation = glm::quat({ 0.0f, 0.0f, rotAngle });

                            IDComponent &idc = registry->get<IDComponent>(e);
                            if (idc.parent != 0)
                            {
                                Entity parentEntity = SceneManager::GetEntity(this, idc.parent);
                                if (parentEntity && parentEntity.HasComponent<TransformComponent>())
                                {
                                    const auto &parentTr = parentEntity.GetComponent<TransformComponent>();
                                    glm::mat4 parentWorldMatrix = parentTr.world.GetMatrix();
                                    glm::mat4 invParentWorldMatrix = glm::inverse(parentWorldMatrix);

                                    glm::mat4 childWorldMatrix = glm::translate(glm::mat4(1.0f), worldTranslation) * glm::toMat4(worldRotation) * glm::scale(glm::mat4(1.0f), tr.world.scale);
                                    glm::mat4 childLocalMatrix = invParentWorldMatrix * childWorldMatrix;

                                    glm::vec3 savedLocalScale = tr.local.scale;
                                    Transform::Decompose(childLocalMatrix, tr.local);
                                    tr.local.scale = savedLocalScale;

                                    tr.world.translation = worldTranslation;
                                    tr.world.rotation = worldRotation;
                                }
                                else
                                {
                                    tr.local.translation = worldTranslation;
                                    tr.local.rotation = worldRotation;
                                    tr.world.translation = worldTranslation;
                                    tr.world.rotation = worldRotation;
                                }
                            }
                            else
                            {
                                tr.local.translation = worldTranslation;
                                tr.local.rotation = worldRotation;
                                tr.world.translation = worldTranslation;
                                tr.world.rotation = worldRotation;
                            }

                            rb.linearVelocity = m_Physics2D->GetLinearVelocity(rb.bodyId);
                            rb.angularVelocity = m_Physics2D->GetAngularVelocity(rb.bodyId);
                        }
                    }
                }
            }

            {
                IGN_PROFILE_SCOPE("Scene::Physics3D");
                if (m_Physics3D)
                {
                    m_Physics3D->Simulate(deltaTime);

                    // Calculate Parent transform
                    auto CalculateParentTransform = [this](const IDComponent &idc, TransformComponent &trc, const glm::vec3 &worldTranslation, const glm::quat &worldRotation)
                    {
                        if (idc.parent != 0)
                        {
                            Entity parentEntity = SceneManager::GetEntity(this, idc.parent);
                            if (parentEntity && parentEntity.HasComponent<TransformComponent>())
                            {
                                const auto &parentTr = parentEntity.GetComponent<TransformComponent>();

                                const glm::mat4 childWorldMatrix = glm::translate(glm::mat4(1.0f), worldTranslation)
                                    * glm::toMat4(worldRotation) * glm::scale(glm::mat4(1.0f), trc.world.scale);
                                const glm::mat4 childLocalMatrix = glm::inverse(parentTr.world.GetMatrix()) * childWorldMatrix;
                                const glm::vec3 savedLocalScale = trc.local.scale;
                                Transform::Decompose(childLocalMatrix, trc.local);
                                trc.local.scale = savedLocalScale;
                                trc.world.translation = worldTranslation;
                                trc.world.rotation = worldRotation;
                            }
                            else
                            {
                                trc.local.translation = worldTranslation;
                                trc.local.rotation = worldRotation;
                                trc.world.translation = worldTranslation;
                                trc.world.rotation = worldRotation;
                            }
                        }
                        else
                        {
                            trc.local.translation = worldTranslation;
                            trc.local.rotation = worldRotation;
                            trc.world.translation = worldTranslation;
                            trc.world.rotation = worldRotation;
                        }
                    };

                    // Dynamic, Static, Kinematic Actors
                    for (entt::entity e : registry->view<RigidbodyComponent>())
                    {
                        auto &rb = registry->get<RigidbodyComponent>(e);
                        auto &idc = registry->get<IDComponent>(e);
                        auto &tr = registry->get<TransformComponent>(e);

                        if (rb.isGizmoDragging)
                            continue;

                        auto dynActor = rb.dynamicActor.lock();
                        auto stActor = rb.staticActor.lock();

                        auto updateBodyCollider = [&](const Ref<physics::PhysicsCollider> &col)
                        {
                            if (!col) return;
                            if (dynActor) dynActor->SetCollider(col, true);
                            else if (stActor) stActor->SetCollider(col, true);
                        };

                        if (rb.dirty)
                        {
                            if (dynActor)
                            {
                                dynActor->SetGravityFactor(rb.useGravity ? rb.gravityFactor : 0.0f);
                                dynActor->SetFriction(rb.friction);
                                dynActor->SetRestitution(rb.restitution);
                                dynActor->SetMaxLinearVelocity(rb.maxLinearVelocity);
                                dynActor->SetMaxAngularVelocity(rb.maxAngularVelocity);
                                dynActor->SetLinearDamping(rb.linearDamping);
                                dynActor->SetAngularDamping(rb.angularDamping);
                            }
                            else if (stActor)
                            {
                                stActor->SetFriction(rb.friction);
                                stActor->SetRestitution(rb.restitution);
                            }
                            rb.dirty = false;
                        }

                        if (registry->any_of<BoxColliderComponent>(e))
                        {
                            auto &box = registry->get<BoxColliderComponent>(e);
                            if (box.dirty)
                            {
                                physics::BoxColliderDesc desc;
                                desc.center = box.center * tr.world.scale;
                                desc.halfExtents = glm::abs(box.scale * tr.world.scale);
                                auto col = m_Physics3D->CreateBoxCollider(desc);
                                box.collider = col;
                                updateBodyCollider(col);
                                box.dirty = false;
                            }
                        }
                        else if (registry->any_of<SphereColliderComponent>(e))
                        {
                            auto &sphere = registry->get<SphereColliderComponent>(e);
                            if (sphere.dirty)
                            {
                                physics::SphereColliderDesc desc;
                                desc.center = sphere.center * tr.world.scale;
                                const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                                desc.radius = sphere.radius * maxScale;
                                auto col = m_Physics3D->CreateSphereCollider(desc);
                                sphere.collider = col;
                                updateBodyCollider(col);
                                sphere.dirty = false;
                            }
                        }
                        else if (registry->any_of<CapsuleColliderComponent>(e))
                        {
                            auto &capsule = registry->get<CapsuleColliderComponent>(e);
                            if (capsule.dirty)
                            {
                                const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                                physics::CapsuleColliderDesc desc;
                                desc.center = capsule.center * tr.world.scale;
                                desc.radius = capsule.radius * maxScale;
                                desc.halfHeight = glm::max(capsule.height * 0.5f - capsule.radius, 0.0f) * maxScale;
                                auto col = m_Physics3D->CreateCapsuleCollider(desc);
                                capsule.collider = col;
                                updateBodyCollider(col);
                                capsule.dirty = false;
                            }
                        }
                        else if (registry->any_of<PlaneColliderComponent>(e))
                        {
                            auto &plane = registry->get<PlaneColliderComponent>(e);
                            if (plane.dirty)
                            {
                                physics::PlaneColliderDesc desc;
                                desc.center = plane.center * tr.world.scale;
                                desc.scale = glm::abs(plane.scale * tr.world.scale);
                                auto col = m_Physics3D->CreatePlaneCollider(desc);
                                plane.collider = col;
                                updateBodyCollider(col);
                                plane.dirty = false;
                            }
                        }
                        else if (registry->any_of<MeshColliderComponent>(e))
                        {
                            auto &meshComp = registry->get<MeshColliderComponent>(e);
                            if (meshComp.dirty)
                            {
                                if (meshComp.vertices.empty() || meshComp.indices.empty())
                                {
                                    AssetManager *assetMgr = m_AssetManager ? m_AssetManager : AssetManager::GetInstance();
                                    if (assetMgr)
                                    {
                                        if (registry->any_of<StaticMeshComponent>(e))
                                        {
                                            const auto &smc = registry->get<StaticMeshComponent>(e);
                                            if (smc.handle != AssetHandle(0))
                                            {
                                                if (auto sm = assetMgr->GetAsset<StaticMesh>(smc.handle))
                                                {
                                                    sm->ExtractMeshData(meshComp.vertices, meshComp.indices);
                                                }
                                            }
                                        }
                                        else if (registry->any_of<SkeletalMeshComponent>(e))
                                        {
                                            const auto &skc = registry->get<SkeletalMeshComponent>(e);
                                            if (skc.handle != AssetHandle(0))
                                            {
                                                if (auto skm = assetMgr->GetAsset<SkeletalMesh>(skc.handle))
                                                {
                                                    skm->ExtractMeshData(meshComp.vertices, meshComp.indices);
                                                }
                                            }
                                        }
                                    }
                                }

                                physics::MeshColliderDesc desc;
                                desc.center = meshComp.center * tr.world.scale;
                                desc.vertices.reserve(meshComp.vertices.size());
                                for (const auto &v : meshComp.vertices)
                                {
                                    desc.vertices.push_back(v * tr.world.scale);
                                }
                                desc.indices = meshComp.indices;
                                desc.isConvex = meshComp.convex || (rb.bodyType == physics::BodyType::Dynamic);
                                auto col = m_Physics3D->CreateMeshCollider(desc);
                                meshComp.collider = col;
                                updateBodyCollider(col);
                                meshComp.dirty = false;
                            }
                        }
                        else if (registry->any_of<HeightFieldColliderComponent>(e))
                        {
                            auto &hfComp = registry->get<HeightFieldColliderComponent>(e);
                            if (hfComp.dirty)
                            {
                                physics::HeightFieldColliderDesc desc;
                                desc.center = hfComp.center * tr.world.scale;
                                desc.scale = hfComp.scale * tr.world.scale;
                                desc.sampleCount = hfComp.sampleCount;
                                desc.heights = hfComp.heights;
                                auto col = m_Physics3D->CreateHeightFieldCollider(desc);
                                hfComp.collider = col;
                                updateBodyCollider(col);
                                hfComp.dirty = false;
                            }
                        }

                        const bool isNavAgent = registry->any_of<NavAgentComponent>(e);
                        const bool isRemoteNetEntity = IsClient() && registry->any_of<NetworkIdentityComponent>(e) && !registry->get<NetworkIdentityComponent>(e).isLocalPlayer;
                        if (isNavAgent)
                        {
                            if (dynActor && rb.bodyType == physics::BodyType::Kinematic)
                            {
                                dynActor->SetPosition(tr.world.translation, false);
                                dynActor->SetRotation(tr.world.rotation, false);
                            }
                            else if (stActor)
                            {
                                stActor->SetPosition(tr.world.translation, false);
                                stActor->SetRotation(tr.world.rotation, false);
                            }
                        }
                        else if (!isRemoteNetEntity)
                        {
                            if (dynActor)
                            {
                                if (dynActor->IsActive())
                                {
                                    CalculateParentTransform(idc, tr, dynActor->GetPosition(), dynActor->GetRotation());
                                }
                                rb.linearVelocity = dynActor->GetLinearVelocity();
                                rb.angularVelocity = dynActor->GetAngularVelocity();
                            }
                            else if (stActor)
                            {
                                CalculateParentTransform(idc, tr, stActor->GetPosition(), stActor->GetRotation());
                            }
                        }
                        else
                        {
                            if (dynActor)
                            {
                                dynActor->SetPosition(tr.world.translation, false);
                                dynActor->SetRotation(tr.world.rotation, false);
                            }
                        }
                    }

                    // Character controllers
                    for (entt::entity e : registry->view<CharacterControllerComponent>())
                    {
                        auto &cc = registry->get<CharacterControllerComponent>(e);
                        auto &idc = registry->get<IDComponent>(e);
                        auto &tr = registry->get<TransformComponent>(e);
                        if (cc.dirty)
                        {
                            uint64_t userData = static_cast<uint64_t>(Entity{ e, this }.GetUUID());
                            const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                            const float radius = cc.radius * maxScale;
                            const float halfHeight = glm::max(cc.height * 0.5f - cc.radius, 0.0f) * maxScale;

                            physics::CharacterControllerDesc ccDesc;
                            ccDesc.center = cc.center * tr.world.scale;
                            ccDesc.radius = radius;
                            ccDesc.halfHeight = halfHeight;
                            ccDesc.mass = cc.mass;
                            ccDesc.friction = cc.friction;
                            ccDesc.gravityFactor = cc.gravityFactor;
                            ccDesc.maxStepHeight = cc.maxStepHeight;
                            ccDesc.stickToFloorStepDown = cc.stickToFloorStepDown;
                            ccDesc.maxSlopeAngle = cc.maxSlopeAngle;
                            ccDesc.layer = cc.layer;
                            ccDesc.up = cc.up;

                            glm::vec3 currentPos = tr.world.translation;
                            glm::quat currentRot = tr.world.rotation;
                            if (auto ccActor = cc.character.lock())
                            {
                                currentPos = ccActor->GetPosition();
                                currentRot = ccActor->GetRotation();
                            }

                            auto charActor = m_Physics3D->CreateCharacterController(ccDesc, userData);
                            if (charActor)
                            {
                                charActor->SetPosition(currentPos);
                                charActor->SetRotation(currentRot);
                                charActor->SetLinearVelocity(cc.linearVelocity);
                            }
                            cc.character = charActor;
                            cc.dirty = false;
                        }

                        const bool isRemoteChar = IsClient() && registry->any_of<NetworkIdentityComponent>(e) && !registry->get<NetworkIdentityComponent>(e).isLocalPlayer;
                        if (auto ccActor = cc.character.lock())
                        {
                            if (!isRemoteChar)
                            {
                                cc.groundState = ccActor->GetGroundState();
                                if (cc.groundState == physics::GroundState::OnGround)
                                    cc.timeSinceGrounded = 0.0f;
                                else
                                    cc.timeSinceGrounded += deltaTime;

                                if (cc.jumpBufferRemaining > 0.0f)
                                {
                                    cc.jumpBufferRemaining = std::max(0.0f, cc.jumpBufferRemaining - deltaTime);
                                    if (cc.timeSinceGrounded <= cc.coyoteTime)
                                    {
                                        cc.desiredVelocity.y = cc.pendingJumpSpeed;
                                        cc.jumpBufferRemaining = 0.0f;
                                        cc.timeSinceGrounded = cc.coyoteTime + 1.0f;
                                    }
                                }

                                glm::vec3 stepVel = cc.desiredVelocity;
                                if (cc.groundState == physics::GroundState::InAir || cc.groundState == physics::GroundState::NotSupported)
                                {
                                    const glm::vec3 curVel = ccActor->GetLinearVelocity();
                                    const float airBlend = glm::clamp(cc.airControlFactor * deltaTime * 10.0f, 0.0f, 1.0f);
                                    stepVel.x = glm::mix(curVel.x, cc.desiredVelocity.x, airBlend);
                                    stepVel.z = glm::mix(curVel.z, cc.desiredVelocity.z, airBlend);
                                }
                                else if (cc.groundState == physics::GroundState::OnSteepGround && cc.slopeSlideSpeed > 0.0f)
                                {
                                    const glm::vec3 gn = ccActor->GetGroundNormal();
                                    const glm::vec3 slideDir = glm::vec3(gn.x, 0.0f, gn.z);
                                    const float len = glm::length(slideDir);
                                    if (len > 1e-4f)
                                    {
                                        const glm::vec3 nSlide = slideDir / len;
                                        stepVel.x += nSlide.x * cc.slopeSlideSpeed;
                                        stepVel.z += nSlide.z * cc.slopeSlideSpeed;
                                    }
                                }

                                if (cc.groundState == physics::GroundState::OnGround && cc.inheritMovingPlatformRotation)
                                {
                                    const float yawRate = ccActor->GetGroundAngularVelocity().y;
                                    if (std::abs(yawRate) > 1e-4f)
                                    {
                                        const glm::quat deltaYaw = glm::angleAxis(yawRate * deltaTime, glm::vec3(0.0f, 1.0f, 0.0f));
                                        ccActor->SetRotation(glm::normalize(deltaYaw * ccActor->GetRotation()));
                                    }
                                }

                                ccActor->Move(stepVel, deltaTime);
                                CalculateParentTransform(idc, tr, ccActor->GetPosition(), ccActor->GetRotation());
                                cc.linearVelocity = ccActor->GetLinearVelocity();
                                cc.desiredVelocity.y = cc.linearVelocity.y;
                                if (ccActor->IsOnGround())
                                    cc.desiredVelocity.y -= ccActor->GetGroundVelocity().y;
                            }
                            else
                            {
                                ccActor->SetPosition(tr.world.translation);
                                ccActor->SetRotation(tr.world.rotation);
                            }
                        }
                    }

                    // Sync dirty PhysicsJointComponent changes at runtime
                    for (auto e : registry->view<PhysicsJointComponent>())
                    {
                        auto &jointComp = registry->get<PhysicsJointComponent>(e);
                        if (jointComp.dirty)
                        {
                            if (auto jointActor = jointComp.runtimeJoint.lock())
                            {
                                if (jointActor->GetJointType() == jointComp.desc.type)
                                {
                                    jointActor->UpdateFromDesc(jointComp.desc);
                                }
                                else
                                {
                                    m_Physics3D->DestroyJoint(jointActor);
                                    jointComp.runtimeJoint.reset();

                                    Entity entity{ e, this };
                                    if (entity.HasComponent<RigidbodyComponent>())
                                    {
                                        auto &rbA = entity.GetComponent<RigidbodyComponent>();
                                        auto &trA = entity.GetTransform();
                                        auto dynamicBodyA = rbA.dynamicActor.lock();
                                        auto staticBodyA = rbA.staticActor.lock();

                                        physics::TransformDesc transformA;
                                        transformA.position = trA.world.translation;
                                        transformA.rotation = trA.world.rotation;
                                        transformA.scale = trA.world.scale;

                                        Ref<physics::PhysicsDynamicActor> dynamicBodyB = nullptr;
                                        Ref<physics::PhysicsStaticActor> staticBodyB = nullptr;
                                        physics::TransformDesc transformB;

                                        if (jointComp.connectedEntity != UUID(0) && jointComp.connectedEntity != entity.GetUUID())
                                        {
                                            Entity connected = SceneManager::GetEntity(this, jointComp.connectedEntity);
                                            if (connected.IsValid())
                                            {
                                                auto &trB = connected.GetTransform();
                                                transformB.position = trB.world.translation;
                                                transformB.rotation = trB.world.rotation;
                                                transformB.scale = trB.world.scale;

                                                if (connected.HasComponent<RigidbodyComponent>())
                                                {
                                                    auto &rbB = connected.GetComponent<RigidbodyComponent>();
                                                    dynamicBodyB = rbB.dynamicActor.lock();
                                                    staticBodyB = rbB.staticActor.lock();
                                                }
                                            }
                                        }

                                        jointComp.runtimeJoint = m_Physics3D->CreateJoint(
                                            jointComp.desc,
                                            static_cast<uint64_t>(entity.GetUUID()),
                                            dynamicBodyA,
                                            staticBodyA,
                                            transformA,
                                            dynamicBodyB,
                                            staticBodyB,
                                            transformB
                                        );
                                    }
                                }
                            }
                            jointComp.dirty = false;
                        }
                    }
                }
            }

            // Propagate physics-updated transforms (CharacterController, Rigidbody, Rigidbody2D)
            // down the parent-child hierarchy so attached cameras, weapon rigs, and child meshes
            // stay in lockstep on the exact same frame instead of lagging one frame behind.
            SyncPostPhysicsTransforms();

            UpdateAudio(deltaTime);
            UpdateVfx(deltaTime);
            UpdateWorldPartition();

            // Dispatch Jolt collision events to C# scripts
            {
                IGN_PROFILE_SCOPE("Scene::CollisionEvents");

                // Helper: try to find a script instance for an entity
                // Uses the ScriptComponent view to avoid error-logging for entities without scripts
                auto getScriptInstance = [&](uint64_t entityId) -> Ref<ScriptInstance>
                {
                    auto it = entities.find(UUID(entityId));
                    if (it == entities.end())
                        return nullptr;

                    Entity ent{ it->second, this };
                    if (!ent.HasComponent<ScriptComponent>())
                        return nullptr;

                    return ent.GetComponent<ScriptComponent>().runtimeScriptInstance;
                };

                if (m_Physics3D)
                {
                    auto colEvents = m_Physics3D->DrainCollisionEvents();

                    for (const auto &ev : colEvents)
                    {
                        if (ev.userDataA == 0 || ev.userDataB == 0)
                            continue;

                        auto dispatch = [&ev](Ref<ScriptInstance> scriptInstance, uint64_t otherId, const glm::vec3 &normal)
                        {
                            if (!scriptInstance)
                                return;

                            if (ev.isTrigger)
                            {
                                switch (ev.type)
                                {
                                    case physics::CollisionEventType::Enter: scriptInstance->InvokeOnTriggerEnter(otherId); break;
                                    case physics::CollisionEventType::Stay:  scriptInstance->InvokeOnTriggerStay(otherId);  break;
                                    case physics::CollisionEventType::Exit:  scriptInstance->InvokeOnTriggerExit(otherId);  break;
                                }
                            }
                            else
                            {
                                switch (ev.type)
                                {
                                    case physics::CollisionEventType::Enter: scriptInstance->InvokeOnCollisionEnter(otherId, ev.contactPoint, normal); break;
                                    case physics::CollisionEventType::Stay:  scriptInstance->InvokeOnCollisionStay(otherId, ev.contactPoint, normal);  break;
                                    case physics::CollisionEventType::Exit:  scriptInstance->InvokeOnCollisionExit(otherId, ev.contactPoint, normal);  break;
                                }
                            }
                        };

                        dispatch(getScriptInstance(ev.userDataA), ev.userDataB, ev.contactNormal);
                        dispatch(getScriptInstance(ev.userDataB), ev.userDataA, -ev.contactNormal);

                        if (m_LuaScriptRuntime)
                        {
                            const char *luaCallback = nullptr;
                            if (ev.isTrigger)
                            {
                                switch (ev.type)
                                {
                                    case physics::CollisionEventType::Enter: luaCallback = "on_trigger_enter"; break;
                                    case physics::CollisionEventType::Stay:  luaCallback = "on_trigger_stay";  break;
                                    case physics::CollisionEventType::Exit:  luaCallback = "on_trigger_exit";  break;
                                }
                            }
                            else
                            {
                                switch (ev.type)
                                {
                                    case physics::CollisionEventType::Enter: luaCallback = "on_collision_enter"; break;
                                    case physics::CollisionEventType::Stay:  luaCallback = "on_collision_stay";  break;
                                    case physics::CollisionEventType::Exit:  luaCallback = "on_collision_exit";  break;
                                }
                            }
                            if (luaCallback)
                            {
                                m_LuaScriptRuntime->InvokeCollision(UUID(ev.userDataA), UUID(ev.userDataB), luaCallback, ev.contactPoint, ev.contactNormal);
                                m_LuaScriptRuntime->InvokeCollision(UUID(ev.userDataB), UUID(ev.userDataA), luaCallback, ev.contactPoint, -ev.contactNormal);
                            }
                        }
                    }

                    auto activationEvents = m_Physics3D->DrainActivationEvents();
                    for (const auto &ev : activationEvents)
                    {
                        if (ev.userData == 0)
                            continue;

                        auto scriptInstance = getScriptInstance(ev.userData);
                        if (!scriptInstance)
                            continue;

                        switch (ev.type)
                        {
                            case physics::ActivationEventType::Activated:   scriptInstance->InvokeOnBodyActivated();   break;
                            case physics::ActivationEventType::Deactivated: scriptInstance->InvokeOnBodyDeactivated(); break;
                        }
                    }
                }
            }

            // Frame synchronization point: apply pending live C# hot reload
            if (ScriptEngine *se = ScriptEngine::GetInstance())
            {
                if (se->IsHotReloadPending())
                {
                    se->HotReloadAssembly();
                }
            }

            if (InputSystem *activeInput = InputSystem::GetActiveSystem())
            {
                auto &ei = activeInput->GetEnhancedInputImpl();
                const InputDeviceType prevDev = ei.GetActiveDeviceType();
                ei.Update(deltaTime, *activeInput);
                const InputDeviceType curDev = ei.GetActiveDeviceType();
                if (curDev != prevDev || ei.GetActiveContextCount() > 0)
                {
                    GameUISystem::SetDataModelString("input", "device", EnhancedInputSubsystem::DeviceTypeToString(curDev));
                    for (const std::string &actName : ei.GetBoundActionNames())
                    {
                        GameUISystem::SetDataModelString("input", "glyph_" + actName, ei.GetGlyphForAction(actName, curDev));
                    }
                }
                ScriptEngine::PumpEnhancedInput();
            }

            ScriptEngine::PumpUIDataModelEvents();

            m_ScriptScheduler.Update(deltaTime);
            if (!m_FiredScriptTimers.empty())
            {
                ScriptEngine::PumpTimers();
            }
            UpdateGameplaySystems(deltaTime);
            m_CameraManager.Update(*this, m_RawDeltaTime);
        }
    }

    void Scene::TriggerHitStop(float durationSec, float scale, uint32_t groupMask, std::vector<UUID> entityFilter)
    {
        if (durationSec <= 0.0f)
        {
            m_HitStopRemaining = 0.0f;
            m_HitStopEntityFilter.clear();
            return;
        }
        m_HitStopRemaining = std::max(m_HitStopRemaining, durationSec);
        m_HitStopScale = std::clamp(scale, 0.0f, 1.0f);
        m_HitStopGroupMask = groupMask;
        m_HitStopEntityFilter = std::move(entityFilter);
    }

    float Scene::GetTimeGroupScale(TimeGroup group) const
    {
        float s = m_TimeScale;
        if (m_HitStopRemaining > 0.0f && m_HitStopEntityFilter.empty())
        {
            const uint32_t bit = 1u << static_cast<uint32_t>(group);
            if ((m_HitStopGroupMask & bit) != 0)
                s = std::min(s, m_HitStopScale);
        }
        return s;
    }

    float Scene::GetEffectiveEntityDeltaTime(Entity entity, float rawDt) const
    {
        float scale = m_TimeScale;
        TimeGroup grp = TimeGroup::Default;
        if (entity.IsValid() && entity.HasComponent<TimeDilationComponent>())
        {
            const auto &td = entity.GetComponent<TimeDilationComponent>();
            scale *= std::clamp(td.localTimeScale, 0.0f, 4.0f);
            grp = td.group;
        }
        if (m_HitStopRemaining > 0.0f)
        {
            bool affected = false;
            if (!m_HitStopEntityFilter.empty())
            {
                if (entity.IsValid())
                {
                    const UUID id = entity.GetUUID();
                    affected = std::find(m_HitStopEntityFilter.begin(), m_HitStopEntityFilter.end(), id) != m_HitStopEntityFilter.end();
                }
            }
            else
            {
                affected = (m_HitStopGroupMask & (1u << static_cast<uint32_t>(grp))) != 0;
            }
            if (affected)
                scale *= m_HitStopScale;
        }
        return std::max(0.0f, rawDt * scale);
    }

    bool Scene::BakeNavMesh(Entity navMeshEntity)
    {
        if (!registry || !navMeshEntity.IsValid() || !navMeshEntity.HasComponent<NavMeshComponent>())
            return false;

        auto &nmc = navMeshEntity.GetComponent<NavMeshComponent>();
        if (!nmc.navMesh)
            nmc.navMesh = CreateRef<NavMesh>();

        std::vector<glm::vec3> worldVerts;
        std::vector<uint32_t> worldIndices;

        // Collect Terrain heightfields if present
        auto terrainView = registry->view<TransformComponent, TerrainComponent>();
        for (entt::entity te : terrainView)
        {
            if (const auto *rc = registry->try_get<RenderingComponent>(te); rc && !rc->visible)
                continue;

            const auto &ttr = terrainView.get<TransformComponent>(te);
            const auto &tc = terrainView.get<TerrainComponent>(te);
            if (tc.data && !tc.data->heightmap.empty())
            {
                const uint32_t res = tc.data->resolution;
                const glm::mat4 worldMat = ttr.world.GetMatrix();
                const uint32_t base = static_cast<uint32_t>(worldVerts.size());
                const uint32_t step = std::max(1u, res / 128u);
                const uint32_t gw = (res - 1u) / step + 1u;
                const float halfSize = tc.data->worldSize * 0.5f;
                for (uint32_t z = 0; z < gw; ++z)
                {
                    const uint32_t sz = std::min(z * step, res - 1u);
                    const float lz = -halfSize + (static_cast<float>(sz) / static_cast<float>(res - 1u)) * tc.data->worldSize;
                    for (uint32_t x = 0; x < gw; ++x)
                    {
                        const uint32_t sx = std::min(x * step, res - 1u);
                        const float lx = -halfSize + (static_cast<float>(sx) / static_cast<float>(res - 1u)) * tc.data->worldSize;
                        const float ly = tc.data->heightmap[static_cast<size_t>(sz) * res + sx] * tc.data->maxHeight;
                        worldVerts.push_back(glm::vec3(worldMat * glm::vec4(lx, ly, lz, 1.0f)));
                    }
                }
                for (uint32_t z = 0; z + 1 < gw; ++z)
                {
                    for (uint32_t x = 0; x + 1 < gw; ++x)
                    {
                        const uint32_t i0 = base + z * gw + x;
                        const uint32_t i1 = i0 + 1;
                        const uint32_t i2 = i0 + gw;
                        const uint32_t i3 = i2 + 1;
                        worldIndices.push_back(i0); worldIndices.push_back(i2); worldIndices.push_back(i1);
                        worldIndices.push_back(i1); worldIndices.push_back(i2); worldIndices.push_back(i3);
                    }
                }
            }
        }

        AssetManager *am = m_AssetManager ? m_AssetManager : AssetManager::GetInstance();
        if (am)
        {
            auto meshView = registry->view<TransformComponent, StaticMeshComponent>();
            for (entt::entity me : meshView)
            {
                // Ignore if not visible OR Static Meshes Only
                if (const auto *rc = registry->try_get<RenderingComponent>(me))
                {
                    if (!rc->visible || (nmc.settings.staticOnly && rc->mobility != EntityMobility::Static))
                        continue;
                }

                // Skip when it is sensor OR layer mask included
                if (const auto *rb = registry->try_get<RigidbodyComponent>(me))
                {
                    if (nmc.settings.skipSensors && rb->isSensor)
                        continue;
                    if ((nmc.settings.layerMask & (1u << rb->layer)) == 0)
                        continue;
                }
                else if (!nmc.settings.includeWithoutRigidbody)
                {
                    continue;
                }

                const auto &mtr = meshView.get<TransformComponent>(me);
                const auto &smc = meshView.get<StaticMeshComponent>(me);
                if (smc.handle == AssetHandle(0))
                    continue;

                Ref<StaticMesh> sm = am->GetAsset<StaticMesh>(smc.handle);
                if (!sm)
                    continue;

                std::vector<glm::vec3> localV;
                std::vector<uint32_t> localI;
                sm->ExtractMeshData(localV, localI);
                const uint32_t base = static_cast<uint32_t>(worldVerts.size());
                const glm::mat4 worldMat = mtr.world.GetMatrix();
                worldVerts.reserve(worldVerts.size() + localV.size());
                for (const glm::vec3 &v : localV)
                {
                    worldVerts.push_back(glm::vec3(worldMat * glm::vec4(v, 1.0f)));
                }
                worldIndices.reserve(worldIndices.size() + localI.size());
                for (uint32_t idx : localI)
                {
                    worldIndices.push_back(base + idx);
                }
            }
        }

        return nmc.navMesh->BuildFromGeometry(worldVerts, worldIndices, nmc.settings);
    }

    void Scene::UpdateGameplaySystems(float deltaTime)
    {
        if (!registry)
            return;

        // 1. Vehicles
        if (m_Physics3D)
        {
            auto vehView = registry->view<RigidbodyComponent, VehicleComponent>();
            for (entt::entity e : vehView)
            {
                auto &rb = vehView.get<RigidbodyComponent>(e);
                auto &vc = vehView.get<VehicleComponent>(e);
                if (!vc.enabled)
                    continue;
                if (!vc.runtimeVehicle)
                {
                    if (auto dynBody = rb.dynamicActor.lock())
                    {
                        vc.runtimeVehicle = m_Physics3D->CreateVehicle(vc.desc, dynBody);
                    }
                }
                if (vc.runtimeVehicle)
                {
                    vc.runtimeVehicle->SetInput(vc.input);
                    vc.runtimeSpeedKmh = vc.runtimeVehicle->GetSpeedKmh();
                    vc.runtimeEngineRPM = vc.runtimeVehicle->GetEngineRPM();
                    vc.runtimeGear = vc.runtimeVehicle->GetCurrentGear();
                }
            }
        }

        // 2. Ragdolls
        if (m_Physics3D)
        {
            auto resolveSkeletonForRagdoll = [&](SkeletalMeshComponent &smc) -> Ref<Skeleton>
            {
                if (!m_AssetManager || smc.handle == AssetHandle(0))
                    return nullptr;
                AssetHandle skelHandle = AssetHandle(0);
                if (Ref<SkeletalMesh> skm = m_AssetManager->GetAsset<SkeletalMesh>(smc.handle))
                    skelHandle = skm->GetSkeletonHandle();
                if (skelHandle == AssetHandle(0) && smc.runtimeAnimatorInstance)
                    skelHandle = smc.runtimeAnimatorInstance->GetSkeletonHandle();
                if (skelHandle == AssetHandle(0) && smc.runtimeAnimatorHandle != AssetHandle(0))
                {
                    if (Ref<AnimatorController> ac = m_AssetManager->GetAsset<AnimatorController>(smc.runtimeAnimatorHandle))
                        skelHandle = ac->GetSkeletonHandle();
                }
                return skelHandle != AssetHandle(0) ? m_AssetManager->GetAsset<Skeleton>(skelHandle) : nullptr;
            };

            auto ragView = registry->view<TransformComponent, SkeletalMeshComponent, RagdollComponent>();
            for (entt::entity e : ragView)
            {
                const auto &tr = ragView.get<TransformComponent>(e);
                auto &smc = ragView.get<SkeletalMeshComponent>(e);
                auto &rc = ragView.get<RagdollComponent>(e);

                if (rc.active && !rc.runtimeWasActive)
                {
                    if (Ref<Skeleton> skel = resolveSkeletonForRagdoll(smc))
                    {
                        // Disable conflicting character controller / rigidbody (both dynamic and static) on the same entity
                        if (registry->any_of<CharacterControllerComponent>(e))
                        {
                            auto &cc = registry->get<CharacterControllerComponent>(e);
                            if (auto charCtrl = cc.character.lock())
                            {
                                m_Physics3D->DestroyCharacterController(charCtrl);
                                cc.character.reset();
                            }
                        }
                        if (registry->any_of<RigidbodyComponent>(e))
                        {
                            auto &rb = registry->get<RigidbodyComponent>(e);
                            if (auto dyn = rb.dynamicActor.lock())
                            {
                                m_Physics3D->DestroyDynamicBody(dyn);
                                rb.dynamicActor.reset();
                            }
                            if (auto st = rb.staticActor.lock())
                            {
                                m_Physics3D->DestroyStaticBody(st);
                                rb.staticActor.reset();
                            }
                        }

                        if (!rc.runtimeRagdoll)
                            rc.runtimeRagdoll = CreateRef<RagdollInstance>();
                        const uint64_t uuid = registry->any_of<IDComponent>(e)
                            ? static_cast<uint64_t>(registry->get<IDComponent>(e).uuid) : 0ULL;
                        const bool built = rc.runtimeRagdoll->Build(m_Physics3D, *skel, rc.boneConfigs, tr.world.GetMatrix(), smc.globalJointTransforms, uuid, rc.physicsLayer, rc.totalMass);
                        if (!built)
                        {
                            LOG_WARN("[Ragdoll] Failed to build ragdoll instance for entity {}", uuid);
                        }
                        else
                        {
                            LOG_INFO("[Ragdoll] Built ragdoll for entity {} (pendingImpulse={})", uuid, rc.hasPendingImpulse);
                            if (rc.hasPendingImpulse)
                            {
                                if (rc.pendingImpulseAtPosition)
                                {
                                    if (!rc.runtimeRagdoll->AddImpulseAtPosition(rc.pendingImpulse, rc.pendingImpulseWorldPos))
                                        rc.runtimeRagdoll->AddImpulse(rc.pendingImpulse, -1);
                                }
                                else
                                {
                                    rc.runtimeRagdoll->AddImpulse(rc.pendingImpulse, rc.pendingImpulseJointIndex);
                                }
                                rc.hasPendingImpulse = false;
                            }
                        }
                    }
                    else
                    {
                        LOG_WARN("[Ragdoll] Unable to resolve skeleton for ragdoll activation on entity {}",
                            registry->any_of<IDComponent>(e) ? static_cast<uint64_t>(registry->get<IDComponent>(e).uuid) : 0ULL);
                    }
                    rc.runtimeWasActive = true;
                }
                else if (!rc.active && rc.runtimeWasActive)
                {
                    if (rc.runtimeRagdoll)
                        rc.runtimeRagdoll->Destroy();
                    rc.hasPendingImpulse = false;
                    rc.runtimeWasActive = false;

                    // Restore kinematic hit-collider capsule on nav agents after ragdoll recovery
                    if (registry->all_of<NavAgentComponent, CapsuleColliderComponent, RigidbodyComponent>(e))
                    {
                        auto &rb = registry->get<RigidbodyComponent>(e);
                        if (rb.dynamicActor.expired() && rb.staticActor.expired())
                        {
                            const auto &capsule = registry->get<CapsuleColliderComponent>(e);
                            const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                            physics::CapsuleColliderDesc capDesc;
                            capDesc.center = capsule.center * tr.world.scale;
                            capDesc.radius = capsule.radius * maxScale;
                            capDesc.halfHeight = glm::max(capsule.height * 0.5f - capsule.radius, 0.0f) * maxScale;
                            if (Ref<physics::PhysicsCollider> col = m_Physics3D->CreateCapsuleCollider(capDesc))
                            {
                                physics::RigidBodyDesc rbDesc;
                                rbDesc.bodyType = physics::BodyType::Kinematic;
                                physics::PhysicsTransformData xform;
                                xform.position = tr.world.translation;
                                xform.rotation = tr.world.rotation;
                                const uint64_t uuid = registry->any_of<IDComponent>(e)
                                    ? static_cast<uint64_t>(registry->get<IDComponent>(e).uuid) : 0ULL;
                                rb.bodyType = physics::BodyType::Kinematic;
                                rb.dynamicActor = m_Physics3D->CreateDynamicBody(rbDesc, xform, uuid, col);
                            }
                        }
                    }
                }

                if (rc.active && rc.runtimeRagdoll && rc.runtimeRagdoll->IsActive())
                {
                    rc.runtimeRagdoll->UpdateSettlement(deltaTime);
                    if (Ref<Skeleton> skel = resolveSkeletonForRagdoll(smc))
                    {
                        rc.runtimeRagdoll->SyncToSkeleton(*skel, tr.world.GetMatrix(), smc.globalJointTransforms, smc.finalBoneTransforms, rc.blendWeight);
                        const AABB ragAABB = rc.runtimeRagdoll->ComputeWorldAABB();
                        if (glm::all(glm::isfinite(ragAABB.min)) && glm::all(glm::isfinite(ragAABB.max)))
                        {
                            smc.worldAABB = ragAABB;
                        }
                    }
                }
            }
        }

        // 3. NavMesh & NavAgents
        const NavMesh *activeNavMesh = nullptr;
        auto nmView = registry->view<NavMeshComponent>();
        for (entt::entity e : nmView)
        {
            auto &nmc = nmView.get<NavMeshComponent>(e);
            if (nmc.autoBakeOnStart && (!nmc.navMesh || !nmc.navMesh->IsBuilt()))
            {
                BakeNavMesh(Entity{ e, this });
            }
            if (nmc.navMesh && nmc.navMesh->IsBuilt())
            {
                if (!activeNavMesh)
                    activeNavMesh = nmc.navMesh.get();
            }
        }

        std::unordered_set<uint64_t> activeAgentIds;
        auto agentView = registry->view<IDComponent, TransformComponent, NavAgentComponent>();
        for (entt::entity e : agentView)
        {
            const auto &idComp = agentView.get<IDComponent>(e);
            auto &tr = agentView.get<TransformComponent>(e);
            auto &ag = agentView.get<NavAgentComponent>(e);
            const uint64_t agentId = static_cast<uint64_t>(idComp.uuid);
            activeAgentIds.insert(agentId);

            const auto *ragComp = registry->try_get<RagdollComponent>(e);
            const bool ragActive = ragComp && ragComp->active;

            NavCrowdAgent desc;
            desc.id = agentId;
            desc.position = tr.local.translation;
            desc.radius = ag.radius;
            desc.maxSpeed = ag.maxSpeed;
            desc.acceleration = ag.acceleration;
            desc.stoppingDistance = ag.stoppingDistance;
            desc.avoidanceWeight = ag.avoidanceWeight;
            desc.facingMode = ag.facingMode;
            desc.faceTargetPos = ag.faceTargetPosition;
            desc.angularSpeedDeg = ag.angularSpeed;
            desc.active = !ragActive;
            desc.updatePosition = !ag.useRootMotion && !ragActive;

            NavCrowdAgent *crowdAgent = m_NavCrowd.AddOrUpdateAgent(desc);
            if (crowdAgent)
            {
                if (ragActive)
                {
                    m_NavCrowd.SyncAgentPosition(agentId, tr.local.translation, activeNavMesh);
                    m_NavCrowd.ClearAgentTarget(agentId);
                }
                else
                {
                    if (ag.useRootMotion)
                    {
                        m_NavCrowd.SyncAgentPosition(agentId, tr.local.translation, activeNavMesh);
                    }

                    if (!ag.hasTarget)
                    {
                        m_NavCrowd.ClearAgentTarget(agentId);
                    }
                    else if (!crowdAgent->hasTarget || glm::distance(crowdAgent->target, ag.targetPosition) > 0.05f)
                    {
                        m_NavCrowd.SetAgentTarget(agentId, ag.targetPosition, activeNavMesh);
                    }
                }
            }
        }

        m_NavCrowd.PruneInactiveAgents(activeAgentIds);
        m_NavCrowd.Update(deltaTime, activeNavMesh);

        for (entt::entity e : agentView)
        {
            const auto &idComp = agentView.get<IDComponent>(e);
            auto &tr = agentView.get<TransformComponent>(e);
            auto &ag = agentView.get<NavAgentComponent>(e);
            const auto *ragComp = registry->try_get<RagdollComponent>(e);
            if (ragComp && ragComp->active)
            {
                ag.runtimeVelocity = glm::vec3(0.0f);
                ag.desiredVelocity = glm::vec3(0.0f);
                continue;
            }
            if (NavCrowdAgent *crowdAgent = m_NavCrowd.FindAgent(static_cast<uint64_t>(idComp.uuid)))
            {
                ag.desiredVelocity = crowdAgent->desiredVelocity;
                ag.currentPath = crowdAgent->path;
                ag.pathCursor = crowdAgent->pathCursor;
                ag.hasTarget = crowdAgent->hasTarget;
                ag.wasStuck = crowdAgent->wasStuck;
                ag.repathCount = crowdAgent->repathCount;

                // Compute remaining distance along path
                float remDist = 0.0f;
                if (crowdAgent->hasTarget && crowdAgent->pathCursor < crowdAgent->path.size())
                {
                    glm::vec3 prevPt = tr.local.translation;
                    for (size_t pi = crowdAgent->pathCursor; pi < crowdAgent->path.size(); ++pi)
                    {
                        glm::vec3 seg = crowdAgent->path[pi] - prevPt;
                        seg.y = 0.0f;
                        remDist += glm::length(seg);
                        prevPt = crowdAgent->path[pi];
                    }
                }
                ag.remainingDistance = remDist;

                // Smoothly rotate toward desired facing direction (FaceVelocity vs FaceTarget)
                if (ag.autoRotate)
                {
                    glm::vec3 steerDir(0.0f);
                    if (ag.facingMode == NavFacingMode::FaceTarget)
                    {
                        steerDir = glm::vec3(
                            ag.faceTargetPosition.x - tr.local.translation.x,
                            0.0f,
                            ag.faceTargetPosition.z - tr.local.translation.z);
                    }
                    else
                    {
                        steerDir = glm::vec3(crowdAgent->desiredVelocity.x, 0.0f, crowdAgent->desiredVelocity.z);
                        if (glm::length2(steerDir) <= 1e-4f)
                            steerDir = glm::vec3(crowdAgent->velocity.x, 0.0f, crowdAgent->velocity.z);
                    }
                    if (glm::length(steerDir) > 0.05f)
                    {
                        const float targetYaw = std::atan2(steerDir.x, steerDir.z);
                        const glm::quat targetRot = glm::angleAxis(targetYaw, glm::vec3(0.0f, 1.0f, 0.0f));
                        const float maxStepRad = glm::radians(std::max(10.0f, ag.angularSpeed)) * std::max(0.0f, deltaTime);
                        const float dotVal = glm::clamp(std::abs(glm::dot(tr.local.rotation, targetRot)), 0.0f, 1.0f);
                        const float angle = 2.0f * std::acos(dotVal);
                        if (angle <= maxStepRad || angle < 1e-4f)
                            tr.local.rotation = targetRot;
                        else
                            tr.local.rotation = glm::normalize(glm::slerp(tr.local.rotation, targetRot, maxStepRad / angle));
                    }
                }

                if (ag.useRootMotion)
                {
                    const auto *smc = registry->try_get<SkeletalMeshComponent>(e);
                    if (smc && smc->hasLastRootMotion)
                    {
                        const glm::vec3 prevPos = tr.local.translation;
                        const glm::vec3 worldDelta = tr.local.rotation * (tr.local.scale * smc->lastRootMotionDelta);
                        tr.local.rotation = glm::normalize(tr.local.rotation * smc->lastRootMotionRotationDelta);

                        glm::vec3 nextPos = prevPos + glm::vec3(worldDelta.x, 0.0f, worldDelta.z);
                        if (activeNavMesh && activeNavMesh->IsBuilt())
                        {
                            float walkableY = nextPos.y;
                            if (activeNavMesh->IsPointWalkable(nextPos, walkableY))
                            {
                                nextPos.y = walkableY;
                            }
                            else
                            {
                                glm::vec3 clamped;
                                if (activeNavMesh->SampleNearestPoint(nextPos, clamped, std::max(1.0f, ag.radius * 2.5f)))
                                    nextPos = clamped;
                            }
                        }

                        tr.local.translation = nextPos;
                        m_NavCrowd.SyncAgentPosition(static_cast<uint64_t>(idComp.uuid), nextPos, activeNavMesh);
                        ag.runtimeVelocity = (deltaTime > 1e-5f) ? ((nextPos - prevPos) / deltaTime) : glm::vec3(0.0f);
                    }
                    else
                    {
                        ag.runtimeVelocity = glm::vec3(0.0f);
                    }
                }
                else
                {
                    tr.local.translation = crowdAgent->position;
                    ag.runtimeVelocity = crowdAgent->velocity;
                }

                tr.dirty = true;
                glm::mat4 parentWorld(1.0f);
                if (idComp.parent != 0)
                {
                    Entity parentEnt = SceneManager::GetEntity(this, idComp.parent);
                    if (parentEnt.IsValid())
                        parentWorld = parentEnt.GetTransform().world.GetMatrix();
                }
                UpdateTransformRecursive(Entity{ e, this }, parentWorld);

                if (auto *rb = registry->try_get<RigidbodyComponent>(e); rb && rb->bodyType == physics::BodyType::Kinematic)
                {
                    if (auto dynActor = rb->dynamicActor.lock())
                    {
                        dynActor->SetPosition(tr.world.translation, false);
                        dynActor->SetRotation(tr.world.rotation, false);
                    }
                }
            }
        }

        // 4. Behavior Trees & Automatic AI Perception
        Entity defaultTarget{};
        glm::vec3 defaultTargetPos(0.0f);
        uint64_t defaultTargetUUID = 0;
        {
            auto nameView = registry->view<IDComponent, TransformComponent>();
            for (entt::entity te : nameView)
            {
                const auto &idc = nameView.get<IDComponent>(te);
                if (idc.name == "Player")
                {
                    defaultTarget = Entity{ te, this };
                    defaultTargetPos = nameView.get<TransformComponent>(te).world.translation;
                    defaultTargetUUID = static_cast<uint64_t>(idc.uuid);
                    break;
                }
            }
            if (!defaultTarget.IsValid())
            {
                auto ccView = registry->view<IDComponent, TransformComponent, CharacterControllerComponent>();
                for (entt::entity te : ccView)
                {
                    const auto &idc = ccView.get<IDComponent>(te);
                    defaultTarget = Entity{ te, this };
                    defaultTargetPos = ccView.get<TransformComponent>(te).world.translation;
                    defaultTargetUUID = static_cast<uint64_t>(idc.uuid);
                    break;
                }
            }
        }

        auto btView = registry->view<IDComponent, TransformComponent, BehaviorTreeComponent>();
        for (entt::entity e : btView)
        {
            const auto &idComp = btView.get<IDComponent>(e);
            const auto &trComp = btView.get<TransformComponent>(e);
            auto &btc = btView.get<BehaviorTreeComponent>(e);
            if (!btc.enabled)
                continue;

            if (btc.autoUpdatePerception)
            {
                uint64_t targetUUID = defaultTargetUUID;
                glm::vec3 targetPos = defaultTargetPos;
                if (btc.perceptionTargetUUID != UUID(0))
                {
                    auto it = entities.find(btc.perceptionTargetUUID);
                    if (it != entities.end() && registry->valid(it->second) && registry->any_of<TransformComponent>(it->second))
                    {
                        targetUUID = static_cast<uint64_t>(btc.perceptionTargetUUID);
                        targetPos = registry->get<TransformComponent>(it->second).world.translation;
                    }
                    else
                    {
                        targetUUID = 0;
                    }
                }

                if (targetUUID != 0 && targetUUID != static_cast<uint64_t>(idComp.uuid))
                {
                    const glm::vec3 fwd = trComp.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
                    Blackboard *bb = btc.runner ? &btc.runner->GetBlackboard() : nullptr;
                    btc.perception.UpdateSight(
                        trComp.world.translation,
                        fwd,
                        targetPos,
                        targetUUID,
                        deltaTime,
                        m_Physics3D,
                        static_cast<uint64_t>(idComp.uuid),
                        bb);

                    if (btc.perception.state.canSeeTarget != btc.prevCanSeeTarget)
                    {
                        btc.prevCanSeeTarget = btc.perception.state.canSeeTarget;
                        if (registry->any_of<ScriptComponent>(e))
                        {
                            if (auto si = registry->get<ScriptComponent>(e).runtimeScriptInstance)
                            {
                                if (btc.prevCanSeeTarget) si->InvokeOnTargetSpotted(targetUUID);
                                else si->InvokeOnTargetLost(targetUUID);
                            }
                        }
                    }
                }
            }

            if (!btc.runner)
                continue;
            if (btc.tickInterval > 0.0f)
            {
                btc.runtimeTimer += deltaTime;
                if (btc.runtimeTimer < btc.tickInterval)
                    continue;
                btc.runner->Tick(btc.runtimeTimer, static_cast<uint64_t>(idComp.uuid));
                btc.runtimeTimer = 0.0f;
            }
            else
            {
                btc.runner->Tick(deltaTime, static_cast<uint64_t>(idComp.uuid));
            }
        }
    }

    void Scene::EmitNoiseStimulus(const glm::vec3 &pos, float radius, uint64_t sourceUUID)
    {
        if (!registry)
            return;

        auto btView = registry->view<IDComponent, TransformComponent, BehaviorTreeComponent>();
        for (entt::entity e : btView)
        {
            const auto &idComp = btView.get<IDComponent>(e);
            if (sourceUUID != 0 && static_cast<uint64_t>(idComp.uuid) == sourceUUID)
                continue;

            const auto &tr = btView.get<TransformComponent>(e);
            auto &btc = btView.get<BehaviorTreeComponent>(e);
            if (!btc.enabled)
                continue;

            Blackboard *bb = btc.runner ? &btc.runner->GetBlackboard() : nullptr;
            const bool wasHeard = btc.perception.state.hasHeardSound;
            const float prevTime = btc.perception.state.timeSinceLastHeard;
            btc.perception.NotifySound(tr.world.translation, pos, radius, bb);
            const bool newlyHeard = btc.perception.state.hasHeardSound && (!wasHeard || btc.perception.state.timeSinceLastHeard < prevTime);
            if (newlyHeard && registry->any_of<ScriptComponent>(e))
            {
                if (auto si = registry->get<ScriptComponent>(e).runtimeScriptInstance)
                    si->InvokeOnSoundHeard(pos, radius, sourceUUID);
            }
        }
    }

    void Scene::QueueFiredScriptTimer(ScheduledTaskId id, bool finished)
    {
        m_FiredScriptTimers.push_back(FiredScriptTimer{ id, finished });
    }

    uint32_t Scene::DrainFiredScriptTimers(uint64_t *outIds, uint8_t *outFinishedFlags, uint32_t maxCount)
    {
        if (m_FiredScriptTimers.empty() || maxCount == 0)
            return 0;

        const uint32_t count = static_cast<uint32_t>(std::min<size_t>(m_FiredScriptTimers.size(), maxCount));
        for (uint32_t i = 0; i < count; ++i)
        {
            if (outIds) outIds[i] = static_cast<uint64_t>(m_FiredScriptTimers[i].id);
            if (outFinishedFlags) outFinishedFlags[i] = m_FiredScriptTimers[i].finished ? 1u : 0u;
        }
        m_FiredScriptTimers.erase(m_FiredScriptTimers.begin(), m_FiredScriptTimers.begin() + count);
        return count;
    }

    void Scene::OnFixedUpdateRuntimeSimulate(bool forceStep) const
    {
        if (m_GameplayPaused)
            return;

        if (IsPaused() && !forceStep)
            return;

        {
            IGN_PROFILE_SCOPE("Scene::Script OnFixedUpdate");
            registry->view<ScriptComponent>().each([](entt::entity e, ScriptComponent &script)
            {
                if (script.runtimeScriptInstance)
                    script.runtimeScriptInstance->InvokeOnFixedUpdate();
            });
        }
        if (m_LuaScriptRuntime)
            m_LuaScriptRuntime->FixedUpdate();
    }

    Entity Scene::FindEntityByNetId(uint64_t netId)
    {
        if (netId == 0)
            return {};

        auto it = m_NetEntities.find(netId);
        if (it != m_NetEntities.end() && registry->valid(it->second))
        {
            if (registry->any_of<NetworkIdentityComponent>(it->second))
            {
                if (registry->get<NetworkIdentityComponent>(it->second).netId == netId)
                    return Entity{ it->second, this };
            }
        }

        // Fallback: search registry for an entity with matching NetworkIdentityComponent::netId
        auto view = registry->view<NetworkIdentityComponent>();
        for (entt::entity e : view)
        {
            if (view.get<NetworkIdentityComponent>(e).netId == netId)
            {
                m_NetEntities[netId] = e;
                return Entity{ e, this };
            }
        }

        return {};
    }

    void Scene::RegisterNetEntity(uint64_t netId, Entity entity)
    {
        if (netId != 0 && entity.IsValid())
            m_NetEntities[netId] = entity;
    }

    void Scene::UnregisterNetEntity(uint64_t netId)
    {
        m_NetEntities.erase(netId);
    }

    uint32_t Scene::GetAvailableComponentMask(Entity entity) const
    {
        if (!entity.IsValid())
            return NetComp_None;

        uint32_t mask = NetComp_None;
        if (entity.HasComponent<TransformComponent>())           mask |= NetComp_Transform;
        if (entity.HasComponent<PointLightComponent>())          mask |= NetComp_PointLight;
        if (entity.HasComponent<DirectionalLightComponent>())    mask |= NetComp_DirectionalLight;
        if (entity.HasComponent<SpotLightComponent>())           mask |= NetComp_SpotLight;
        if (entity.HasComponent<Sprite2DComponent>())            mask |= NetComp_Sprite2D;
        if (entity.HasComponent<Circle2DComponent>())            mask |= NetComp_Circle2D;
        if (entity.HasComponent<TextComponent>())                mask |= NetComp_Text;
        if (entity.HasComponent<StaticMeshComponent>())          mask |= NetComp_StaticMesh;
        if (entity.HasComponent<AudioSourceComponent>())         mask |= NetComp_AudioSource;
        if (entity.HasComponent<RigidbodyComponent>())           mask |= NetComp_Rigidbody;
        if (entity.HasComponent<CameraComponent>())              mask |= NetComp_Camera;
        if (entity.HasComponent<CharacterControllerComponent>()) mask |= NetComp_CharacterController;
        return mask;
    }

    void Scene::SerializeEntityComponents(Entity entity, uint32_t compMask, netproto::ComponentSyncMsg &outMsg) const
    {
        if (!entity.IsValid())
            return;

        if (entity.HasComponent<NetworkIdentityComponent>())
            outMsg.netId = entity.GetComponent<NetworkIdentityComponent>().netId;

        const uint32_t available = GetAvailableComponentMask(entity);
        outMsg.compMask = compMask & available;

        if (outMsg.compMask & NetComp_PointLight)
        {
            const auto &c = entity.GetComponent<PointLightComponent>();
            outMsg.pointLight.color = c.color;
            outMsg.pointLight.intensity = c.intensity;
            outMsg.pointLight.range = c.range;
            outMsg.pointLight.linearAttenuation = c.linearAttenuation;
            outMsg.pointLight.quadraticAttenuation = c.quadraticAttenuation;
            outMsg.pointLight.enabled = c.enabled;
        }

        if (outMsg.compMask & NetComp_DirectionalLight)
        {
            const auto &c = entity.GetComponent<DirectionalLightComponent>();
            outMsg.dirLight.color = c.color;
            outMsg.dirLight.intensity = c.intensity;
            outMsg.dirLight.cascadeShadow = c.cascadeShadow;
        }

        if (outMsg.compMask & NetComp_SpotLight)
        {
            const auto &c = entity.GetComponent<SpotLightComponent>();
            outMsg.spotLight.color = c.color;
            outMsg.spotLight.intensity = c.intensity;
            outMsg.spotLight.range = c.range;
            outMsg.spotLight.innerConeAngle = c.innerConeAngle;
            outMsg.spotLight.outerConeAngle = c.outerConeAngle;
            outMsg.spotLight.enabled = c.enabled;
        }

        if (outMsg.compMask & NetComp_Sprite2D)
        {
            const auto &c = entity.GetComponent<Sprite2DComponent>();
            outMsg.sprite2D.color = c.color;
            outMsg.sprite2D.tilingFactor = c.tilingFactor;
            outMsg.sprite2D.uv0 = c.uv0;
            outMsg.sprite2D.uv1 = c.uv1;
            outMsg.sprite2D.flipX = c.flipX;
            outMsg.sprite2D.flipY = c.flipY;
            outMsg.sprite2D.materialHandle = static_cast<uint64_t>(c.materialHandle);
            outMsg.sprite2D.textureHandle = static_cast<uint64_t>(c.handle);
        }

        if (outMsg.compMask & NetComp_Circle2D)
        {
            const auto &c = entity.GetComponent<Circle2DComponent>();
            outMsg.circle2D.color = c.color;
            outMsg.circle2D.thickness = c.thickness;
            outMsg.circle2D.fade = c.fade;
        }

        if (outMsg.compMask & NetComp_Text)
        {
            const auto &c = entity.GetComponent<TextComponent>();
            outMsg.textComp.text = c.text;
            outMsg.textComp.color = c.color;
            outMsg.textComp.lineSpacing = c.lineSpacing;
            outMsg.textComp.kerning = c.kerning;
        }

        if (outMsg.compMask & NetComp_StaticMesh)
        {
            const auto &c = entity.GetComponent<StaticMeshComponent>();
            outMsg.staticMesh.meshHandle = static_cast<uint64_t>(c.handle);
        }

        if (outMsg.compMask & NetComp_AudioSource)
        {
            const auto &c = entity.GetComponent<AudioSourceComponent>();
            outMsg.audioSource.handle = static_cast<uint64_t>(c.handle);
            outMsg.audioSource.volume = c.volume;
            outMsg.audioSource.pitch = c.pitch;
            outMsg.audioSource.pan = c.pan;
            outMsg.audioSource.loop = c.loop;
            outMsg.audioSource.playOnStart = c.playOnStart;
        }

        if (outMsg.compMask & NetComp_Rigidbody)
        {
            const auto &c = entity.GetComponent<RigidbodyComponent>();
            outMsg.rigidbody.linearVelocity = c.linearVelocity;
            outMsg.rigidbody.angularVelocity = c.angularVelocity;
        }

        if (outMsg.compMask & NetComp_Camera)
        {
            const auto &c = entity.GetComponent<CameraComponent>();
            outMsg.camera.primary = c.primary;
            outMsg.camera.isOrthographic = (c.camera.projectionType == ProjectionType::Orthographic);
            outMsg.camera.fov = c.camera.fov;
            outMsg.camera.orthographicSize = c.camera.orthoSize;
            outMsg.camera.nearClip = c.camera.nearPlane;
            outMsg.camera.farClip = c.camera.farPlane;
        }

        if (outMsg.compMask & NetComp_CharacterController)
        {
            const auto &c = entity.GetComponent<CharacterControllerComponent>();
            outMsg.charController.linearVelocity = c.linearVelocity;
        }
    }

    void Scene::ApplyEntityComponentSync(Entity entity, const netproto::ComponentSyncMsg &msg)
    {
        if (!entity.IsValid())
            return;

        // Point Light
        if (msg.compMask & NetComp_PointLight)
        {
            if (!entity.HasComponent<PointLightComponent>())
                entity.AddComponent<PointLightComponent>();
            auto &c = entity.GetComponent<PointLightComponent>();
            c.color = msg.pointLight.color;
            c.intensity = msg.pointLight.intensity;
            c.range = msg.pointLight.range;
            c.linearAttenuation = msg.pointLight.linearAttenuation;
            c.quadraticAttenuation = msg.pointLight.quadraticAttenuation;
            c.enabled = msg.pointLight.enabled;
        }

        // Directional Light
        if (msg.compMask & NetComp_DirectionalLight)
        {
            if (!entity.HasComponent<DirectionalLightComponent>())
                entity.AddComponent<DirectionalLightComponent>();
            auto &c = entity.GetComponent<DirectionalLightComponent>();
            c.color = msg.dirLight.color;
            c.intensity = msg.dirLight.intensity;
            c.cascadeShadow = msg.dirLight.cascadeShadow;
        }

        // Spot Light
        if (msg.compMask & NetComp_SpotLight)
        {
            if (!entity.HasComponent<SpotLightComponent>())
                entity.AddComponent<SpotLightComponent>();
            auto &c = entity.GetComponent<SpotLightComponent>();
            c.color = msg.spotLight.color;
            c.intensity = msg.spotLight.intensity;
            c.range = msg.spotLight.range;
            c.innerConeAngle = msg.spotLight.innerConeAngle;
            c.outerConeAngle = msg.spotLight.outerConeAngle;
            c.enabled = msg.spotLight.enabled;
        }

        // Sprite 2D
        if (msg.compMask & NetComp_Sprite2D)
        {
            if (!entity.HasComponent<Sprite2DComponent>())
                entity.AddComponent<Sprite2DComponent>();
            auto &c = entity.GetComponent<Sprite2DComponent>();
            c.color = msg.sprite2D.color;
            c.tilingFactor = msg.sprite2D.tilingFactor;
            c.uv0 = msg.sprite2D.uv0;
            c.uv1 = msg.sprite2D.uv1;
            c.flipX = msg.sprite2D.flipX;
            c.flipY = msg.sprite2D.flipY;
            if (msg.sprite2D.materialHandle != 0)
                c.materialHandle = AssetHandle(msg.sprite2D.materialHandle);
            if (msg.sprite2D.textureHandle != 0)
                c.handle = AssetHandle(msg.sprite2D.textureHandle);
        }

        // Circle 2D
        if (msg.compMask & NetComp_Circle2D)
        {
            if (!entity.HasComponent<Circle2DComponent>())
                entity.AddComponent<Circle2DComponent>();
            auto &c = entity.GetComponent<Circle2DComponent>();
            c.color = msg.circle2D.color;
            c.thickness = msg.circle2D.thickness;
            c.fade = msg.circle2D.fade;
        }

        // Text
        if (msg.compMask & NetComp_Text)
        {
            if (!entity.HasComponent<TextComponent>())
                entity.AddComponent<TextComponent>();
            auto &c = entity.GetComponent<TextComponent>();
            c.text = msg.textComp.text;
            c.color = msg.textComp.color;
            c.lineSpacing = msg.textComp.lineSpacing;
            c.kerning = msg.textComp.kerning;
        }

        // Static Mesh
        if (msg.compMask & NetComp_StaticMesh)
        {
            if (!entity.HasComponent<StaticMeshComponent>())
                entity.AddComponent<StaticMeshComponent>();
            auto &c = entity.GetComponent<StaticMeshComponent>();
            if (msg.staticMesh.meshHandle != 0)
                c.handle = AssetHandle(msg.staticMesh.meshHandle);
        }

        // Audio Source
        if (msg.compMask & NetComp_AudioSource)
        {
            if (!entity.HasComponent<AudioSourceComponent>())
                entity.AddComponent<AudioSourceComponent>();
            auto &c = entity.GetComponent<AudioSourceComponent>();
            if (msg.audioSource.handle != 0)
                c.handle = AssetHandle(msg.audioSource.handle);
            c.volume = msg.audioSource.volume;
            c.pitch = msg.audioSource.pitch;
            c.pan = msg.audioSource.pan;
            c.loop = msg.audioSource.loop;
            c.playOnStart = msg.audioSource.playOnStart;
        }

        // Rigidbody
        if (msg.compMask & NetComp_Rigidbody)
        {
            if (!entity.HasComponent<RigidbodyComponent>())
                entity.AddComponent<RigidbodyComponent>();
            auto &c = entity.GetComponent<RigidbodyComponent>();
            c.linearVelocity = msg.rigidbody.linearVelocity;
            c.angularVelocity = msg.rigidbody.angularVelocity;
            if (auto dyn = c.dynamicActor.lock())
            {
                dyn->SetLinearVelocity(msg.rigidbody.linearVelocity);
                dyn->SetAngularVelocity(msg.rigidbody.angularVelocity);
            }
        }

        // Camera
        if (msg.compMask & NetComp_Camera)
        {
            if (!entity.HasComponent<CameraComponent>())
                entity.AddComponent<CameraComponent>();
            auto &c = entity.GetComponent<CameraComponent>();
            c.primary = msg.camera.primary;
            c.camera.projectionType = msg.camera.isOrthographic ? ProjectionType::Orthographic : ProjectionType::Perspective;
            c.camera.fov = msg.camera.fov;
            c.camera.orthoSize = msg.camera.orthographicSize;
            c.camera.nearPlane = msg.camera.nearClip;
            c.camera.farPlane = msg.camera.farClip;
        }

        // Character Controller
        if (msg.compMask & NetComp_CharacterController)
        {
            if (!entity.HasComponent<CharacterControllerComponent>())
                entity.AddComponent<CharacterControllerComponent>();
            auto &c = entity.GetComponent<CharacterControllerComponent>();
            c.linearVelocity = msg.charController.linearVelocity;
        }

        SetDirtyFlag(true);
    }

    Ref<Scene> Scene::Create(Project *project)
    {
        return CreateRef<Scene>(project);
    }

    Environment *Scene::GetEnvironment() const
    {
        auto view = registry->view<WorldEnvironment>();
        WorldEnvironment *fallback = nullptr;
        for (entt::entity e : view)
        {
            WorldEnvironment &we = registry->get<WorldEnvironment>(e);
            if (!fallback)
            {
                fallback = &we;
            }
        }

        return fallback ? fallback->environment.get() : nullptr;
    }

    WorldEnvironment *Scene::GetActiveWorldEnvironment() const
    {
        auto view = registry->view<WorldEnvironment>();
        WorldEnvironment *fallback = nullptr;
        for (entt::entity e : view)
        {
            WorldEnvironment &world = view.get<WorldEnvironment>(e);
            if (!fallback)
            {
                fallback = &world;
            }
        }

        return fallback;
    }

    std::unordered_set<AssetHandle> Scene::CollectReferencedAssetHandles() const
    {
        std::unordered_set<AssetHandle> handles;
        if (!registry)
        {
            return handles;
        }

        auto addHandle = [&handles](AssetHandle handle)
        {
            if (handle != AssetHandle(0))
            {
                handles.insert(handle);
            }
        };

        registry->view<WorldEnvironment>().each([&](entt::entity, const WorldEnvironment &env)
        {
            addHandle(env.hdrHandle);
        });

        registry->view<Sprite2DComponent>().each([&](entt::entity, const Sprite2DComponent &sprite)
        {
            addHandle(sprite.handle);
            addHandle(sprite.materialHandle);
        });

        registry->view<TextComponent>().each([&](entt::entity, const TextComponent &text)
        {
            addHandle(text.fontHandle);
            addHandle(text.material2dHandle);
        });

        registry->view<WidgetComponent>().each([&](entt::entity, const WidgetComponent &widget)
        {
            addHandle(widget.widgetHandle);
        });

        registry->view<SkeletalMeshComponent>().each([&](entt::entity, const SkeletalMeshComponent &mesh)
        {
            addHandle(mesh.handle);
            addHandle(mesh.runtimeAnimatorHandle);
            addHandle(mesh.activeMontageHandle);
            for (AssetHandle matOverride : mesh.materialOverrides)
            {
                addHandle(matOverride);
            }
            for (auto &attachmentHandle : mesh.socketAttachments | std::views::values)
            {
                addHandle(attachmentHandle);
            }
        });

        registry->view<StaticMeshComponent>().each([&](entt::entity, const StaticMeshComponent &mesh)
        {
            addHandle(mesh.handle);
            for (AssetHandle matOverride : mesh.materialOverrides)
            {
                addHandle(matOverride);
            }
        });

        registry->view<AudioSourceComponent>().each([&](entt::entity, const AudioSourceComponent &audio)
        {
            addHandle(audio.handle);
        });

        registry->view<LuaScriptComponent>().each([&](entt::entity, const LuaScriptComponent &script)
        {
            addHandle(script.scriptHandle);
        });

        registry->view<TerrainComponent>().each([&](entt::entity, const TerrainComponent &terrain)
        {
            addHandle(terrain.heightmapHandle);
            addHandle(terrain.materialHandle);
            if (terrain.data)
            {
                for (const auto &layer : terrain.data->layers)
                {
                    addHandle(layer.albedoHandle);
                    addHandle(layer.normalHandle);
                    addHandle(layer.ormHandle);
                }
                for (const auto &ft : terrain.data->foliageTypes)
                {
                    for (const auto &mh : ft.meshHandles)
                        addHandle(mh);
                    addHandle(ft.materialHandle);
                }
            }
        });

        registry->view<Animator2DComponent>().each([&](entt::entity, const Animator2DComponent &animator)
        {
            addHandle(animator.controllerHandle);
        });

        registry->view<DecalComponent>().each([&](entt::entity, const DecalComponent &decal)
        {
            addHandle(decal.albedoTexture);
            addHandle(decal.normalTexture);
            addHandle(decal.roughnessTexture);
        });

        return handles;
    }

    void Scene::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        const auto handles = CollectReferencedAssetHandles();
        outDeps.reserve(outDeps.size() + handles.size());
        for (AssetHandle handle : handles)
        {
            if (handle != AssetHandle(0))
                outDeps.push_back(handle);
        }
    }

    void Scene::PreloadReferencedAssets()
    {
        if (!m_AssetManager)
        {
            m_AssetManager = AssetManager::GetInstance();
        }

        if (!m_AssetManager)
        {
            return;
        }

        if (registry && (!registry->view<TextComponent>().empty() || !registry->view<WidgetComponent>().empty()))
        {
            (void)Renderer::GetDefaultFont();
        }

        const auto initialHandles = CollectReferencedAssetHandles();
        std::unordered_set<AssetHandle> visited;
        std::vector<AssetHandle> queue;
        queue.reserve(initialHandles.size());

        auto enqueue = [&](AssetHandle handle)
        {
            if (handle != AssetHandle(0) && visited.insert(handle).second)
            {
                queue.push_back(handle);
            }
        };

        for (AssetHandle handle : initialHandles)
        {
            enqueue(handle);
        }

        std::vector<AssetHandle> deps;
        for (size_t i = 0; i < queue.size(); ++i)
        {
            const AssetHandle handle = queue[i];
            Ref<Asset> asset = m_AssetManager->GetAsset<Asset>(handle);
            if (asset)
            {
                deps.clear();
                asset->CollectDependencies(deps);
                for (AssetHandle dep : deps)
                {
                    enqueue(dep);
                }
            }
        }
    }

    SceneAssetLoadProgress Scene::GetAssetLoadProgress() const
    {
        SceneAssetLoadProgress result;
        AssetManager *assetManager = m_AssetManager ? m_AssetManager : AssetManager::GetInstance();
        if (!assetManager || !registry)
        {
            return result;
        }

        const auto initialHandles = CollectReferencedAssetHandles();
        std::unordered_set<AssetHandle> visited;
        std::vector<AssetHandle> queue;
        queue.reserve(initialHandles.size());

        auto enqueue = [&](AssetHandle handle)
        {
            if (handle != AssetHandle(0) && visited.insert(handle).second)
            {
                queue.push_back(handle);
            }
        };

        for (AssetHandle handle : initialHandles)
        {
            enqueue(handle);
        }

        for (size_t i = 0; i < queue.size(); ++i)
        {
            const AssetHandle handle = queue[i];
            if (Renderer::IsDefaultMeshHandle(handle))
            {
                ++result.totalAssets;
                ++result.readyAssets;
                continue;
            }

            if (!assetManager->IsAssetHandleValid(handle))
            {
                continue;
            }

            ++result.totalAssets;

            const AssetState state = assetManager->GetAssetState(handle);
            if (state == AssetState::Failed)
            {
                // Failed assets will never become Ready; treat them as settled so Play isn't deadlocked.
                ++result.readyAssets;
                continue;
            }

            if (state == AssetState::Unloaded)
            {
                (void)assetManager->RequestAssetAsync(handle);
                ++result.pendingAssets;
                continue;
            }

            if (state == AssetState::Ready)
            {
                Ref<Asset> asset = assetManager->TryGetAsset(handle);
                if (asset)
                {
                    std::vector<AssetHandle> deps;
                    asset->CollectDependencies(deps);
                    for (AssetHandle dep : deps)
                    {
                        enqueue(dep);
                    }
                    if (asset->IsReady())
                    {
                        ++result.readyAssets;
                    }
                    else
                    {
                        ++result.pendingAssets;
                    }
                }
                else
                {
                    ++result.pendingAssets;
                }
            }
            else
            {
                ++result.pendingAssets;
            }
        }

        Ref<Font> defaultFont = Renderer::GetDefaultFontIfCreated();
        if (!defaultFont && (!registry->view<TextComponent>().empty() || !registry->view<WidgetComponent>().empty()))
        {
            defaultFont = Renderer::GetDefaultFont();
        }

        if (defaultFont)
        {
            ++result.totalAssets;
            if (defaultFont->IsReady() || !defaultFont->IsLoading())
            {
                ++result.readyAssets;
            }
            else
            {
                ++result.pendingAssets;
            }
        }

        result.allReady = (result.pendingAssets == 0);
        if (result.totalAssets > 0)
        {
            result.progress = static_cast<float>(result.readyAssets) / static_cast<float>(result.totalAssets);
        }
        else
        {
            result.progress = 1.0f;
        }

        return result;
    }

    bool Scene::IsReadyToPlay() const
    {
        return GetAssetLoadProgress().allReady;
    }

    void Scene::OnAssetChangeSignal(const AssetChangeSignal &signal)
    {
        switch (signal.type)
        {
        case AssetType::AnimatorController:
        {
            auto skeletalMeshView = registry->view<SkeletalMeshComponent>();
            for (auto ent : skeletalMeshView)
            {
                auto &smc = skeletalMeshView.get<SkeletalMeshComponent>(ent);

                // Reset
                if (smc.runtimeAnimatorHandle == signal.handle)
                {
                    smc.runtimeAnimatorInstance.reset();
                }
            }
            break;
        }
        }
    }

    void Scene::UpdateAnimations(float deltaTime)
    {
        IGN_PROFILE_FUNCTION();

        auto skeletalMeshView = registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
        std::unordered_set<AssetHandle> updatedSharedHandles;
        for (auto ent : skeletalMeshView)
        {
            const auto &[tr, rc, smc] = skeletalMeshView.get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(ent);

            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto mesh = m_AssetManager->GetAsset<SkeletalMesh>(smc.handle);

            if (!mesh)
                continue;

            const auto worldMatrix = tr.world.GetMatrix();
            smc.normalMatrix = glm::transpose(glm::inverse(glm::mat3(worldMatrix)));
            smc.worldAABB = mesh->localAABB.Transform(worldMatrix);

            AssetHandle sourceAnimatorHandle = mesh->GetAnimatorHandle();
            if (smc.runtimeAnimatorHandle != AssetHandle(0))
                sourceAnimatorHandle = smc.runtimeAnimatorHandle;

            // If source animator 0, reset (unless driven by an active Ragdoll)
            if (sourceAnimatorHandle == AssetHandle(0))
            {
                const bool hasActiveRagdoll = registry->any_of<RagdollComponent>(ent)
                    && registry->get<RagdollComponent>(ent).active
                    && registry->get<RagdollComponent>(ent).runtimeRagdoll
                    && registry->get<RagdollComponent>(ent).runtimeRagdoll->IsActive();
                if (!hasActiveRagdoll)
                {
                    smc.runtimeAnimatorInstance.reset();
                    smc.runtimeParams.clear();
                    smc.finalBoneTransforms.clear();
                    smc.ResetAnimatorRuntime();
                }
                continue;
            }

            // Set the runtime animator handle
            smc.runtimeAnimatorHandle = sourceAnimatorHandle;

            Ref<AnimatorController> animController = nullptr;
            AnimatorControllerRuntime *sharedRuntime = nullptr;

            if (smc.uniqueAnimator)
            {
                if (!smc.runtimeAnimatorInstance)
                {
                    Ref<AnimatorController> sourceController = m_AssetManager->GetAsset<AnimatorController>(sourceAnimatorHandle);
                    if (sourceController)
                    {
                        smc.runtimeAnimatorInstance = AnimatorController::Clone(sourceController);
                        if (smc.runtimeAnimatorInstance)
                        {
                            smc.runtimeParams.clear();
                            smc.ResetAnimatorRuntime();
                        }
                    }
                }

                animController = smc.runtimeAnimatorInstance;
            }
            else
            {
                smc.runtimeAnimatorInstance.reset();

                auto sharedIt = m_SharedAnimatorCache.find(sourceAnimatorHandle);
                if (sharedIt == m_SharedAnimatorCache.end())
                {
                    Ref<AnimatorController> controller = m_AssetManager->GetAsset<AnimatorController>(sourceAnimatorHandle);
                    if (controller)
                    {
                        sharedIt = m_SharedAnimatorCache.emplace(sourceAnimatorHandle, controller).first;
                    }

                }

                animController = sharedIt->second;
                sharedRuntime = &m_SharedAnimatorRuntime[sourceAnimatorHandle];

                if (sharedRuntime->currentStateName.empty() && !smc.currentStateName.empty())
                {
                    sharedRuntime->currentStateName = smc.currentStateName;
                    sharedRuntime->stateElapsed = smc.stateElapsed;
                    sharedRuntime->stateNormalized = smc.stateNormalized;
                }
            }

            if (!animController)
                continue;

            SyncMeshAnimatorParams(smc, *animController);
            ApplyMeshRuntimeParamsToController(smc, *animController);

            const float entityDeltaTime = GetEffectiveEntityDeltaTime(Entity{ ent, this }, (m_RawDeltaTime > 0.0f ? m_RawDeltaTime : deltaTime));
            if (sharedRuntime)
            {
                IGN_PROFILE_SCOPE("Scene::Shared Animation Runtime");

                // Only advance time once per shared controller per frame
                if (updatedSharedHandles.find(sourceAnimatorHandle) == updatedSharedHandles.end())
                {
                    AnimatorControllerRuntime tmpRuntime = *sharedRuntime;
                    if (animController->UpdateSkeleton(entityDeltaTime, tmpRuntime, m_AssetManager))
                    {
                        *sharedRuntime = std::move(tmpRuntime);
                        updatedSharedHandles.insert(sourceAnimatorHandle);
                    }
                }

                if (!sharedRuntime->finalTransforms.empty())
                {
                    smc.finalBoneTransforms = sharedRuntime->finalTransforms;

                    // ==== Socket system: Cache global joint transforms ====
                    smc.globalJointTransforms.resize(sharedRuntime->globalPoses.size());
                    for (size_t i = 0; i < sharedRuntime->globalPoses.size(); ++i)
                    {
                        smc.globalJointTransforms[i] = sharedRuntime->globalPoses[i].GetMatrix();
                    }

                    smc.currentStateName = sharedRuntime->currentStateName;
                    smc.stateElapsed = sharedRuntime->stateElapsed;
                    smc.stateNormalized = sharedRuntime->stateNormalized;

                    smc.hasLastRootMotion = sharedRuntime->hasRootMotion;
                    smc.lastRootMotionDelta = sharedRuntime->rootMotionDelta;
                    smc.lastRootMotionRotationDelta = sharedRuntime->rootMotionRotationDelta;

                    if (sharedRuntime->hasRootMotion && IsRunning() && !registry->any_of<NavAgentComponent>(ent))
                    {
                        const glm::vec3 worldDelta = tr.local.rotation * (tr.local.scale * sharedRuntime->rootMotionDelta);
                        if (registry->any_of<CharacterControllerComponent>(ent) && entityDeltaTime > 1e-5f)
                        {
                            auto &cc = registry->get<CharacterControllerComponent>(ent);
                            if (cc.rootMotionMode != CharacterRootMotionMode::VelocityOnly && smc.usePhysicsRootMotion)
                            {
                                cc.desiredVelocity.x = worldDelta.x / entityDeltaTime;
                                cc.desiredVelocity.z = worldDelta.z / entityDeltaTime;
                                if (auto ccActor = cc.character.lock())
                                    ccActor->SetRotation(glm::normalize(ccActor->GetRotation() * sharedRuntime->rootMotionRotationDelta));
                            }
                            else if (cc.rootMotionMode == CharacterRootMotionMode::VelocityOnly)
                            {
                                tr.local.rotation = glm::normalize(tr.local.rotation * sharedRuntime->rootMotionRotationDelta);
                            }
                        }
                        else
                        {
                            tr.local.translation += worldDelta;
                            tr.local.rotation = glm::normalize(tr.local.rotation * sharedRuntime->rootMotionRotationDelta);
                        }
                        tr.dirty = true;
                    }
                }
            }
            else
            {
                IGN_PROFILE_SCOPE("Scene::Unique Animation Runtime");

                AnimatorControllerRuntime runtime;
                runtime.currentStateName = smc.currentStateName;
                runtime.stateElapsed = smc.stateElapsed;
                runtime.stateNormalized = smc.stateNormalized;
                runtime.isTransitioning = smc.isTransitioning;
                runtime.transitionTargetState = smc.transitionTargetState;
                runtime.transitionDuration = smc.transitionDuration;
                runtime.transitionElapsed = smc.transitionElapsed;
                runtime.blendSpaceSmoothedInput = smc.blendSpaceSmoothedInput;
                runtime.blendSpaceVelocity = smc.blendSpaceVelocity;
                runtime.layerElapsedTimes = smc.layerElapsedTimes;
                runtime.activeMontageHandle = smc.activeMontageHandle;
                runtime.montageElapsed = smc.montageElapsed;
                runtime.montageBlendIn = smc.montageBlendIn;
                runtime.montageBlendOut = smc.montageBlendOut;
                runtime.montageWeight = smc.montageWeight;
                runtime.montageLoop = smc.montageLoop;
                runtime.activeNotifyStates = smc.activeNotifyStates;

                if (animController->UpdateSkeleton(entityDeltaTime, runtime, m_AssetManager))
                {
                    SyncControllerTriggersBackToMesh(smc, *animController);
                    smc.finalBoneTransforms = std::move(runtime.finalTransforms);

                    // ==== Socket system: Cache global joint transforms ====
                    smc.globalJointTransforms.resize(runtime.globalPoses.size());
                    for (size_t i = 0; i < runtime.globalPoses.size(); ++i)
                    {
                        smc.globalJointTransforms[i] = runtime.globalPoses[i].GetMatrix();
                    }

                    smc.currentStateName = runtime.currentStateName;
                    smc.stateElapsed = runtime.stateElapsed;
                    smc.stateNormalized = runtime.stateNormalized;
                    smc.isTransitioning = runtime.isTransitioning;
                    smc.transitionTargetState = runtime.transitionTargetState;
                    smc.transitionDuration = runtime.transitionDuration;
                    smc.transitionElapsed = runtime.transitionElapsed;
                    smc.blendSpaceSmoothedInput = runtime.blendSpaceSmoothedInput;
                    smc.blendSpaceVelocity = runtime.blendSpaceVelocity;
                    smc.layerElapsedTimes = std::move(runtime.layerElapsedTimes);
                    smc.activeMontageHandle = runtime.activeMontageHandle;
                    smc.montageElapsed = runtime.montageElapsed;
                    smc.montageBlendIn = runtime.montageBlendIn;
                    smc.montageBlendOut = runtime.montageBlendOut;
                    smc.montageWeight = runtime.montageWeight;
                    smc.montageLoop = runtime.montageLoop;
                    smc.triggeredMontageNotifies = std::move(runtime.triggeredMontageNotifies);
                    smc.activeNotifyStates = std::move(runtime.activeNotifyStates);

                    smc.hasLastRootMotion = runtime.hasRootMotion;
                    smc.lastRootMotionDelta = runtime.rootMotionDelta;
                    smc.lastRootMotionRotationDelta = runtime.rootMotionRotationDelta;

                    if (IsRunning() && (!runtime.firedPointNotifies.empty() || !runtime.firedNotifyStateEvents.empty()))
                    {
                        const UUID entUUID = registry->any_of<IDComponent>(ent) ? registry->get<IDComponent>(ent).uuid : UUID(0);
                        Ref<ScriptInstance> si = registry->any_of<ScriptComponent>(ent) ? registry->get<ScriptComponent>(ent).runtimeScriptInstance : nullptr;
                        Ref<Skeleton> skelForAudio;
                        if (mesh) skelForAudio = m_AssetManager->GetAsset<Skeleton>(mesh->GetSkeletonHandle());

                        for (const auto &pn : runtime.firedPointNotifies)
                        {
                            if (pn.action == AnimationTimelineEvent::Action::Audio && pn.audioHandle != AssetHandle(0))
                            {
                                glm::vec3 worldPos = tr.world.translation;
                                if (skelForAudio && !pn.socketOrBoneName.empty())
                                {
                                    const glm::mat4 sm = smc.GetSocketWorldTransform(worldMatrix, *skelForAudio, pn.socketOrBoneName);
                                    worldPos = glm::vec3(sm[3]);
                                }
                                float pitch = 1.0f;
                                if (pn.pitchVariance > 1e-4f)
                                {
                                    const float r = static_cast<float>(rand()) / static_cast<float>(RAND_MAX);
                                    pitch = 1.0f + (r * 2.0f - 1.0f) * pn.pitchVariance;
                                }
                                if (pn.surfaceLookup && m_Physics3D)
                                {
                                    if (Ref<SurfaceAudioTable> table = SurfaceAudioTable::GetActive())
                                    {
                                        std::string surfaceName = "Default";
                                        Ray footRay(tr.world.translation + glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f));
                                        RaycastHit hit;
                                        if (m_Physics3D->Raycast(footRay, hit, 1.5f) && hit.userData != 0ULL)
                                        {
                                            if (auto it = entities.find(UUID(hit.userData)); it != entities.end())
                                            {
                                                Entity ground{ it->second, this };
                                                if (ground.HasComponent<GameplayTagComponent>())
                                                {
                                                    for (const auto &tag : ground.GetComponent<GameplayTagComponent>().tags)
                                                    {
                                                        if (tag.rfind("Surface.", 0) == 0 && tag.size() > 8)
                                                        {
                                                            surfaceName = tag.substr(8);
                                                            break;
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                        if (const SurfaceAudioEntry *entry = table->Resolve(surfaceName))
                                        {
                                            if (!entry->cuePath.empty())
                                            {
                                                std::filesystem::path cueFile = entry->cuePath;
                                                if (cueFile.is_relative() && m_Project)
                                                    cueFile = m_Project->GetProjectFilepath(cueFile);
                                                if (auto surfCue = SoundCue::Deserialize(cueFile))
                                                {
                                                    const float span = std::max(0.0f, entry->pitchMax - entry->pitchMin);
                                                    const float r = static_cast<float>(rand()) / static_cast<float>(RAND_MAX);
                                                    const float surfPitch = entry->pitchMin + r * span;
                                                    FmodAudio::PlayOneShot3DCue(surfCue, worldPos, timeInSeconds, entry->volume * pn.volumeMultiplier, surfPitch);
                                                }
                                            }
                                        }
                                    }
                                }
                                if (auto cue = m_AssetManager->GetAsset<SoundCue>(pn.audioHandle))
                                    FmodAudio::PlayOneShot3DCue(cue, worldPos, timeInSeconds, pn.volumeMultiplier, pitch);
                                else if (auto snd = m_AssetManager->GetAsset<FmodSound>(pn.audioHandle))
                                    FmodAudio::PlayOneShot3D(snd, worldPos, "SFX", pn.volumeMultiplier, pitch);
                            }
                            else if (pn.action == AnimationTimelineEvent::Action::ScriptCallback && !pn.name.empty())
                            {
                                if (si) si->InvokeOnAnimNotify(pn.name);
                                if (m_LuaScriptRuntime && entUUID != UUID(0))
                                    m_LuaScriptRuntime->InvokeAnimNotify(entUUID, "on_anim_notify", pn.name);
                            }
                        }

                        for (const auto &ev : runtime.firedNotifyStateEvents)
                        {
                            switch (ev.phase)
                            {
                            case FiredAnimNotifyStateEvent::Phase::Begin:
                                if (si) si->InvokeOnAnimNotifyBegin(ev.name);
                                if (m_LuaScriptRuntime && entUUID != UUID(0))
                                    m_LuaScriptRuntime->InvokeAnimNotify(entUUID, "on_anim_notify_begin", ev.name);
                                break;
                            case FiredAnimNotifyStateEvent::Phase::Tick:
                                if (si) si->InvokeOnAnimNotifyTick(ev.name, ev.deltaTime, ev.normalizedProgress);
                                if (m_LuaScriptRuntime && entUUID != UUID(0))
                                    m_LuaScriptRuntime->InvokeAnimNotify(entUUID, "on_anim_notify_tick", ev.name, ev.deltaTime, ev.normalizedProgress, true);
                                break;
                            case FiredAnimNotifyStateEvent::Phase::End:
                                if (si) si->InvokeOnAnimNotifyEnd(ev.name);
                                if (m_LuaScriptRuntime && entUUID != UUID(0))
                                    m_LuaScriptRuntime->InvokeAnimNotify(entUUID, "on_anim_notify_end", ev.name);
                                break;
                            }
                        }
                    }

                    if (runtime.hasRootMotion && IsRunning() && !registry->any_of<NavAgentComponent>(ent))
                    {
                        const glm::vec3 worldDelta = tr.local.rotation * (tr.local.scale * runtime.rootMotionDelta);
                        if (smc.usePhysicsRootMotion && registry->any_of<CharacterControllerComponent>(ent) && entityDeltaTime > 1e-5f)
                        {
                            auto &cc = registry->get<CharacterControllerComponent>(ent);
                            if (cc.rootMotionMode != CharacterRootMotionMode::VelocityOnly)
                            {
                                cc.desiredVelocity.x = worldDelta.x / entityDeltaTime;
                                cc.desiredVelocity.z = worldDelta.z / entityDeltaTime;
                                if (cc.rootMotionMode == CharacterRootMotionMode::RootMotionFull && std::abs(worldDelta.y) > 1e-6f)
                                    cc.desiredVelocity.y = worldDelta.y / entityDeltaTime;
                            }
                            if (auto ccActor = cc.character.lock())
                                ccActor->SetRotation(glm::normalize(ccActor->GetRotation() * runtime.rootMotionRotationDelta));
                        }
                        else
                        {
                            tr.local.translation += worldDelta;
                        }
                        tr.local.rotation = glm::normalize(tr.local.rotation * runtime.rootMotionRotationDelta);
                        tr.dirty = true;
                    }

                    // Reusable Runtime Foot IK (with damped pelvis adjustment) & Look-At IK pass
                    const auto *ragComp = registry->try_get<RagdollComponent>(ent);
                    const bool skipIKForFullRagdoll = ragComp && ragComp->active && ragComp->blendWeight > 0.95f;
                    if (!skipIKForFullRagdoll && (smc.footIK.enabled || smc.lookAtIK.enabled) && !smc.globalJointTransforms.empty())
                    {
                        if (Ref<SkeletalMesh> skm = m_AssetManager->GetAsset<SkeletalMesh>(smc.handle))
                        {
                            if (Ref<Skeleton> skel = m_AssetManager->GetAsset<Skeleton>(skm->GetSkeletonHandle()))
                            {
                                const glm::mat4 worldMat = tr.world.GetMatrix();
                                if (smc.footIK.enabled && m_Physics3D && smc.footIK.weight > 0.001f)
                                {
                                    const uint64_t selfUuid = registry->any_of<IDComponent>(ent)
                                        ? static_cast<uint64_t>(registry->get<IDComponent>(ent).uuid) : 0ULL;
                                    IKRaycastFn rayFn = [this, selfUuid](const glm::vec3 &origin, const glm::vec3 &dir, float maxDist, glm::vec3 &outHitPt, glm::vec3 &outHitN) -> bool
                                    {
                                        Ray ray(origin, dir);
                                        RaycastHit hit;
                                        if (!m_Physics3D->Raycast(ray, hit, maxDist))
                                            return false;
                                        if (selfUuid != 0 && hit.userData == selfUuid)
                                            return false;
                                        outHitPt = hit.hitPoint;
                                        outHitN = hit.hitNormal;
                                        return true;
                                    };
                                    IKSolver::ApplyFootAndPelvisIK(*skel, smc.footIK, smc.runtimeIKState, worldMat, smc.globalJointTransforms, deltaTime, rayFn);
                                }
                                else
                                {
                                    smc.runtimeIKState.leftFootHit = false;
                                    smc.runtimeIKState.rightFootHit = false;
                                }

                                if (smc.lookAtIK.enabled && smc.lookAtIK.weight > 0.001f)
                                {
                                    IKSolver::ApplyLookAtIK(*skel, smc.lookAtIK, smc.runtimeIKState, worldMat, smc.globalJointTransforms);
                                }
                                else
                                {
                                    smc.runtimeIKState.lookAtActive = false;
                                }

                                smc.finalBoneTransforms.resize(skel->joints.size());
                                for (size_t i = 0; i < skel->joints.size() && i < smc.globalJointTransforms.size(); ++i)
                                {
                                    smc.finalBoneTransforms[i] = smc.globalJointTransforms[i] * skel->joints[i].inverseBindPose;
                                }
                            }
                        }
                    }
                }
            }
        }

        auto animator2dView = registry->view<Sprite2DComponent, Animator2DComponent>();
        for (entt::entity e : animator2dView)
        {
            auto &sprite = animator2dView.get<Sprite2DComponent>(e);
            auto &animComp = animator2dView.get<Animator2DComponent>(e);

            if (animComp.controllerHandle == AssetHandle(0))
                continue;

            Ref<AnimatorController2D> ctrl = m_AssetManager->GetAsset<AnimatorController2D>(animComp.controllerHandle);
            if (!ctrl)
            {
                continue;
            }

            // Initialize state if empty
            if (animComp.currentStateName.empty())
            {
                animComp.currentStateName = ctrl->defaultState;
                animComp.currentFrame = 0;
                animComp.elapsed = 0.0f;
                animComp.stateElapsed = 0.0f;
                animComp.stateNormalized = 0.0f;
            }

            const AnimState2D *state = ctrl->FindState(animComp.currentStateName);
            if (!state || state->GetAnimationAssetHandle() == AssetHandle(0))
                continue;

            Ref<Animation2D> anim = m_AssetManager->GetAsset<Animation2D>(state->GetAnimationAssetHandle());
            if (!anim || anim->frames.empty())
            {
                continue;
            }

            // Advance per-entity frame counter
            const float frameDuration = (anim->fps > 0.0f) ? (1.0f / anim->fps) : 1.0f;
            animComp.elapsed += deltaTime;
            animComp.stateElapsed += deltaTime;

            while (animComp.elapsed >= frameDuration)
            {
                animComp.elapsed -= frameDuration;
                animComp.currentFrame++;
                if (animComp.currentFrame >= static_cast<int>(anim->frames.size()))
                {
                    if (anim->loop)
                    {
                        animComp.currentFrame = 0;
                    }
                    else
                    {
                        animComp.currentFrame = static_cast<int>(anim->frames.size()) - 1;
                        animComp.elapsed = 0.0f;
                        break;
                    }
                }
            }

            // Update normalized time
            const float totalDur = static_cast<float>(anim->frames.size()) * frameDuration;
            animComp.stateNormalized = (totalDur > 0.0f) ? std::min(animComp.stateElapsed / totalDur, 1.0f) : 0.0f;

            // Push UV to sprite
            const int clamped = std::max(0, std::min(animComp.currentFrame, static_cast<int>(anim->frames.size()) - 1));
            sprite.uv0 = anim->frames[static_cast<size_t>(clamped)].uv0;
            sprite.uv1 = anim->frames[static_cast<size_t>(clamped)].uv1;
            if (anim->textureHandle != AssetHandle(0))
            {
                sprite.handle = anim->textureHandle;
            }

            // Evaluate transitions
            std::string nextState = ctrl->EvaluateTransitions(animComp.currentStateName, animComp.stateNormalized);
            if (!nextState.empty() && nextState != animComp.currentStateName)
            {
                animComp.currentStateName = nextState;
                animComp.currentFrame = 0;
                animComp.elapsed = 0.0f;
                animComp.stateElapsed = 0.0f;
                animComp.stateNormalized = 0.0f;
            }
        }
    }

    void Scene::CreatePhysics2DBody(Entity entity) const
    {
        if (!m_Physics2D || !entity.HasComponent<Rigidbody2DComponent>())
            return;

        auto &tr = entity.GetComponent<TransformComponent>();
        auto &rb = entity.GetComponent<Rigidbody2DComponent>();

        b2BodyDef bodyDef = b2DefaultBodyDef();
        bodyDef.type = static_cast<b2BodyType>(rb.bodyType);
        bodyDef.position = { tr.world.translation.x, tr.world.translation.y };
        bodyDef.rotation = b2MakeRot(glm::eulerAngles(tr.world.rotation).z);
        bodyDef.angularVelocity = rb.angularVelocity;
        bodyDef.linearVelocity.x = rb.linearVelocity.x;
        bodyDef.linearVelocity.y = rb.linearVelocity.y;
        bodyDef.gravityScale = rb.gravityScale;
        bodyDef.angularDamping = rb.angularDamping;
        bodyDef.linearDamping = rb.linearDamping;
        bodyDef.isEnabled = rb.isEnabled;
        bodyDef.isAwake = rb.isAwake;
        bodyDef.motionLocks.angularZ = rb.fixedRotation;
        bodyDef.allowFastRotation = rb.allowFastRotation;

        rb.bodyId = m_Physics2D->CreateBody(bodyDef);
        if (m_Physics2D->IsValidBody(rb.bodyId))
        {
            // create box collider
            if (entity.HasComponent<BoxCollider2DComponent>())
            {
                auto &bc = entity.GetComponent<BoxCollider2DComponent>();
                b2ShapeDef shapeDef = b2DefaultShapeDef();
                shapeDef.density = bc.density;
                shapeDef.material.friction = bc.friction;
                shapeDef.material.restitution = bc.restitution;
                shapeDef.isSensor = bc.isSensor;

                float width = glm::max(glm::abs(bc.size.x * tr.world.scale.x), glm::epsilon<float>());
                float height = glm::max(glm::abs(bc.size.y * tr.world.scale.y), glm::epsilon<float>());
                const b2Vec2 offset = { bc.offset.x, bc.offset.y };
                b2Polygon boxShape = b2MakeOffsetBox(width, height, offset, b2MakeRot(0.0f));

                bc.shapeId = m_Physics2D->CreateBoxCollider(rb.bodyId, shapeDef, boxShape);
            }

            // create circle collider
            if (entity.HasComponent<CircleCollider2DComponent>())
            {
                auto &cc = entity.GetComponent<CircleCollider2DComponent>();
                b2ShapeDef shapeDef = b2DefaultShapeDef();
                shapeDef.density = cc.density;
                shapeDef.material.friction = cc.friction;
                shapeDef.material.restitution = cc.restitution;
                shapeDef.isSensor = cc.isSensor;

                b2Circle circleShape = {
                    .center = { cc.center.x, cc.center.y },
                    .radius = cc.radius * glm::max(tr.world.scale.x, tr.world.scale.y)
                };

                cc.shapeId = m_Physics2D->CreateCircleCollider(rb.bodyId, shapeDef, circleShape);
            }
        }
    }

    void Scene::DestroyPhysics2DBody(Entity entity) const
    {
        if (!m_Physics2D)
            return;

        if (entity.HasComponent<BoxCollider2DComponent>())
        {
            if (auto &c = entity.GetComponent<BoxCollider2DComponent>(); b2Shape_IsValid(c.shapeId))
            {
                m_Physics2D->DestroyShape(c.shapeId, false);
                c.shapeId = b2_nullShapeId;
            }
        }

        if (entity.HasComponent<CircleCollider2DComponent>())
        {
            if (auto &c = entity.GetComponent<CircleCollider2DComponent>(); b2Shape_IsValid(c.shapeId))
            {
                m_Physics2D->DestroyShape(c.shapeId, false);
                c.shapeId = b2_nullShapeId;
            }
        }

        if (entity.HasComponent<Rigidbody2DComponent>())
        {
            if (auto &rb = entity.GetComponent<Rigidbody2DComponent>(); m_Physics2D->IsValidBody(rb.bodyId))
            {
                m_Physics2D->DestroyBody(rb.bodyId);
                rb.bodyId = b2_nullBodyId;
            }
        }
    }

    template<typename T>
    void Scene::OnComponentAdded(Entity entity, T &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<IDComponent>(Entity entity, IDComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<TransformComponent>(Entity entity, TransformComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<RenderingComponent>(Entity entity, RenderingComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<Sprite2DComponent>(Entity entity, Sprite2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<NetworkIdentityComponent>(Entity entity, NetworkIdentityComponent &comp)
    {
        if (comp.netId != 0 && entity.IsValid())
        {
            RegisterNetEntity(comp.netId, entity);
        }
    }

    template<>
    IGN_API void Scene::OnComponentAdded<Circle2DComponent>(Entity entity, Circle2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<PointLight2DComponent>(Entity entity, PointLight2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<DirectionalLightComponent>(Entity entity, DirectionalLightComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<PointLightComponent>(Entity entity, PointLightComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<SpotLightComponent>(Entity entity, SpotLightComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<IrradianceVolumeComponent>(Entity entity, IrradianceVolumeComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<ReflectionProbeComponent>(Entity entity, ReflectionProbeComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<Rigidbody2DComponent>(Entity entity, Rigidbody2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<BoxCollider2DComponent>(Entity entity, BoxCollider2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<CircleCollider2DComponent>(Entity entity, CircleCollider2DComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<RigidbodyComponent>(Entity entity, RigidbodyComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<BoxColliderComponent>(Entity entity, BoxColliderComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<SphereColliderComponent>(Entity entity, SphereColliderComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<CapsuleColliderComponent>(Entity entity, CapsuleColliderComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<CharacterControllerComponent>(Entity entity, CharacterControllerComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<MeshColliderComponent>(Entity entity, MeshColliderComponent &comp)
    {
        if (!comp.vertices.empty() && !comp.indices.empty())
            return;

        AssetManager *assetMgr = m_AssetManager ? m_AssetManager : AssetManager::GetInstance();
        if (!assetMgr)
            return;

        if (entity.HasComponent<StaticMeshComponent>())
        {
            const auto &smc = entity.GetComponent<StaticMeshComponent>();
            if (smc.handle != AssetHandle(0))
            {
                if (auto sm = assetMgr->GetAsset<StaticMesh>(smc.handle))
                {
                    sm->ExtractMeshData(comp.vertices, comp.indices);
                }
            }
        }
        else if (entity.HasComponent<SkeletalMeshComponent>())
        {
            const auto &skc = entity.GetComponent<SkeletalMeshComponent>();
            if (skc.handle != AssetHandle(0))
            {
                if (auto skm = assetMgr->GetAsset<SkeletalMesh>(skc.handle))
                {
                    skm->ExtractMeshData(comp.vertices, comp.indices);
                }
            }
        }
    }

    template<>
    IGN_API void Scene::OnComponentAdded<PlaneColliderComponent>(Entity entity, PlaneColliderComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<HeightFieldColliderComponent>(Entity entity, HeightFieldColliderComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<AudioSourceComponent>(Entity entity, AudioSourceComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<TextComponent>(Entity entity, TextComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<WidgetComponent>(Entity entity, WidgetComponent&comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<StaticMeshComponent>(Entity entity, StaticMeshComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<SkeletalMeshComponent>(Entity entity, SkeletalMeshComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<ScriptComponent>(Entity entity, ScriptComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<AudioListenerComponent>(Entity entity, AudioListenerComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<LuaScriptComponent>(Entity entity, LuaScriptComponent &comp)
    {
        if (m_LuaScriptRuntime && IsRunning())
        {
            std::filesystem::path path = comp.scriptPath;
            if (comp.scriptHandle != AssetHandle(0) && m_AssetManager)
            {
                const auto &meta = m_AssetManager->GetMetaData(comp.scriptHandle);
                if (!meta.filepath.empty())
                    path = meta.filepath;
            }
            if (!path.empty())
            {
                m_LuaScriptRuntime->CreateInstance(entity.GetUUID(), path, comp.scriptHandle);
            }
        }
    }

    template<>
    IGN_API void Scene::OnComponentAdded<ParticleSystemComponent>(Entity entity, ParticleSystemComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<TerrainComponent>(Entity entity, TerrainComponent &comp)
    {
        if (!comp.data)
        {
            comp.data = CreateRef<TerrainData>();
            if (comp.heightmapHandle != AssetHandle(0))
            {
                auto asset = AssetManager::GetInstance()->GetAssetImmediate<Asset>(comp.heightmapHandle);
                if (asset && asset->GetAssetType() == AssetType::Terrain)
                {
                    comp.data = asset->As<TerrainData>();
                }
                else if (asset && asset->GetAssetType() == AssetType::Texture)
                {
                    comp.data->LoadFromTexture(comp.heightmapHandle);
                }
                else
                {
                    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);
                }
            }
            else
            {
                comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);
            }
        }
        comp.gpuInitialized = false;
    }

    template<>
    IGN_API void Scene::OnComponentAdded<Animator2DComponent>(Entity entity, Animator2DComponent &comp)
    {
        // Will initialize from controller's default state on first update tick
        comp.currentStateName = "";
        comp.currentFrame     = 0;
        comp.elapsed          = 0.0f;
        comp.stateElapsed     = 0.0f;
        comp.stateNormalized  = 0.0f;
    }

    template<>
    IGN_API void Scene::OnComponentAdded<WorldEnvironment>(Entity entity, WorldEnvironment &comp)
    {
        if (!comp.environment)
        {
            comp.environment = Environment::Create();
        }

        comp.dirtyEnvironment = true;
        comp.gpuInitialized = false;
    }

    template<>
    IGN_API void Scene::OnComponentAdded<CameraComponent>(Entity entity, CameraComponent &comp)
    {
        comp.camera.UpdateProjection(m_ViewportWidth, m_ViewportHeight);
    }

    template<>
    IGN_API void Scene::OnComponentAdded<PrefabComponent>(Entity entity, PrefabComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<PhysicsJointComponent>(Entity entity, PhysicsJointComponent &comp)
    {
        auto &id = entity.GetComponent<IDComponent>();
        id.type = id.type | EntityType_Joint;
    }

    template<>
    IGN_API void Scene::OnComponentAdded<VehicleComponent>(Entity entity, VehicleComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<RagdollComponent>(Entity entity, RagdollComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<NavMeshComponent>(Entity entity, NavMeshComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<NavAgentComponent>(Entity entity, NavAgentComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<BehaviorTreeComponent>(Entity entity, BehaviorTreeComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<DecalComponent>(Entity entity, DecalComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<VirtualCameraComponent>(Entity entity, VirtualCameraComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<SpringArmComponent>(Entity entity, SpringArmComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<TimeDilationComponent>(Entity entity, TimeDilationComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<GameplayTagComponent>(Entity entity, GameplayTagComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<VfxEffectComponent>(Entity entity, VfxEffectComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<TrailRendererComponent>(Entity entity, TrailRendererComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<AudioReverbZoneComponent>(Entity entity, AudioReverbZoneComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<SaveableEntityComponent>(Entity entity, SaveableEntityComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<StreamingVolumeComponent>(Entity entity, StreamingVolumeComponent &comp)
    {
    }

    template<>
    IGN_API void Scene::OnComponentAdded<ArrowComponent>(Entity entity, ArrowComponent &comp)
    {
    }

    std::vector<UUID> Scene::MergeSubScene(const Ref<Scene> &subScene, UUID cellId)
    {
        std::vector<UUID> mounted;
        if (!subScene || !subScene->registry || !registry)
            return mounted;

        if (m_StreamedCellEntities.find(cellId) != m_StreamedCellEntities.end())
            return m_StreamedCellEntities[cellId];

        // Collect root entities from subScene
        std::vector<Entity> roots;
        for (entt::entity e : subScene->registry->view<IDComponent>())
        {
            const auto &id = subScene->registry->get<IDComponent>(e);
            if (id.parent == UUID(0))
            {
                roots.emplace_back(e, subScene.get());
            }
        }

        for (Entity srcRoot : roots)
        {
            std::unordered_map<UUID, UUID> srcToDest;
            Entity clonedRoot = SceneManager::CloneEntityTreeWithMap(this, subScene.get(), srcRoot, &srcToDest);
            if (clonedRoot.IsValid())
            {
                for (const auto &[srcId, dstId] : srcToDest)
                {
                    (void)srcId;
                    mounted.push_back(dstId);
                    if (IsRunning())
                    {
                        Entity dstEnt = SceneManager::GetEntity(this, dstId);
                        if (dstEnt.IsValid())
                        {
                            if (dstEnt.HasComponent<BoxCollider2DComponent>())
                                CreatePhysics2DBody(dstEnt);

                            if (m_Physics3D && dstEnt.HasComponent<TransformComponent>())
                            {
                                auto &tr = dstEnt.GetComponent<TransformComponent>();
                                tr.world = tr.local;
                                Ref<physics::PhysicsCollider> col;
                                if (dstEnt.HasComponent<BoxColliderComponent>())
                                {
                                    auto &bc = dstEnt.GetComponent<BoxColliderComponent>();
                                    physics::BoxColliderDesc d;
                                    d.center = bc.center * tr.world.scale;
                                    d.halfExtents = glm::abs(bc.scale * tr.world.scale);
                                    col = m_Physics3D->CreateBoxCollider(d);
                                    bc.collider = col;
                                }
                                else if (dstEnt.HasComponent<SphereColliderComponent>())
                                {
                                    auto &sc = dstEnt.GetComponent<SphereColliderComponent>();
                                    physics::SphereColliderDesc d;
                                    d.center = sc.center * tr.world.scale;
                                    d.radius = sc.radius * glm::compMax(glm::abs(tr.world.scale));
                                    col = m_Physics3D->CreateSphereCollider(d);
                                    sc.collider = col;
                                }
                                else if (dstEnt.HasComponent<CapsuleColliderComponent>())
                                {
                                    auto &cc = dstEnt.GetComponent<CapsuleColliderComponent>();
                                    const float ms = glm::compMax(glm::abs(tr.world.scale));
                                    physics::CapsuleColliderDesc d;
                                    d.center = cc.center * tr.world.scale;
                                    d.radius = cc.radius * ms;
                                    d.halfHeight = glm::max(cc.height * 0.5f - cc.radius, 0.0f) * ms;
                                    col = m_Physics3D->CreateCapsuleCollider(d);
                                    cc.collider = col;
                                }
                                else if (dstEnt.HasComponent<PlaneColliderComponent>())
                                {
                                    auto &pc = dstEnt.GetComponent<PlaneColliderComponent>();
                                    physics::PlaneColliderDesc d;
                                    d.center = pc.center * tr.world.scale;
                                    d.scale = glm::abs(pc.scale * tr.world.scale);
                                    col = m_Physics3D->CreatePlaneCollider(d);
                                    pc.collider = col;
                                }

                                if (col)
                                {
                                    physics::PhysicsTransformData td{ tr.world.translation, tr.world.rotation };
                                    const uint64_t ud = static_cast<uint64_t>(dstId);
                                    if (dstEnt.HasComponent<RigidbodyComponent>())
                                    {
                                        auto &rb = dstEnt.GetComponent<RigidbodyComponent>();
                                        physics::RigidBodyDesc rbd;
                                        rbd.bodyType = rb.bodyType;
                                        rbd.motionQuality = rb.motionQuality;
                                        rbd.layer = rb.layer;
                                        rbd.useGravity = rb.useGravity;
                                        rbd.mass = rb.mass;
                                        rbd.friction = rb.friction;
                                        rbd.restitution = rb.restitution;
                                        if (rb.bodyType == physics::BodyType::Dynamic || rb.bodyType == physics::BodyType::Kinematic)
                                            rb.dynamicActor = m_Physics3D->CreateDynamicBody(rbd, td, ud, col);
                                        else
                                            rb.staticActor = m_Physics3D->CreateStaticBody(rbd, td, ud, col);
                                    }
                                    else
                                    {
                                        physics::RigidBodyDesc rbd;
                                        rbd.bodyType = physics::BodyType::Static;
                                        auto sa = m_Physics3D->CreateStaticBody(rbd, td, ud, col);
                                        (void)sa;
                                    }
                                }
                            }

                            if (m_LuaScriptRuntime && dstEnt.HasComponent<LuaScriptComponent>())
                            {
                                auto &lc = dstEnt.GetComponent<LuaScriptComponent>();
                                std::filesystem::path path = lc.scriptPath;
                                if (lc.scriptHandle != AssetHandle(0) && m_AssetManager)
                                {
                                    const auto &meta = m_AssetManager->GetMetaData(lc.scriptHandle);
                                    if (!meta.filepath.empty()) path = meta.filepath;
                                }
                                if (!path.empty())
                                    m_LuaScriptRuntime->CreateInstance(dstId, path, lc.scriptHandle);
                            }
                        }
                    }
                }
            }
        }

        m_StreamedCellEntities[cellId] = mounted;
        return mounted;
    }

    uint32_t Scene::UnloadSubScene(UUID cellId)
    {
        auto it = m_StreamedCellEntities.find(cellId);
        if (it == m_StreamedCellEntities.end())
            return 0u;

        std::vector<UUID> uuids = std::move(it->second);
        m_StreamedCellEntities.erase(it);

        uint32_t destroyedCount = 0;
        for (const UUID &id : uuids)
        {
            Entity ent = SceneManager::GetEntity(this, id);
            if (ent.IsValid())
            {
                if (IsRunning())
                {
                    DestroyPhysics2DBody(ent);
                    if (m_Physics3D && ent.HasComponent<RigidbodyComponent>())
                    {
                        auto &rb = ent.GetComponent<RigidbodyComponent>();
                        if (auto da = rb.dynamicActor.lock()) { m_Physics3D->DestroyDynamicBody(da); rb.dynamicActor.reset(); }
                        if (auto sa = rb.staticActor.lock()) { m_Physics3D->DestroyStaticBody(sa); rb.staticActor.reset(); }
                    }
                    if (ent.HasComponent<AudioReverbZoneComponent>())
                    {
                        auto &rz = ent.GetComponent<AudioReverbZoneComponent>();
                        if (rz.runtimeReverb3D) { static_cast<FMOD::Reverb3D *>(rz.runtimeReverb3D)->release(); rz.runtimeReverb3D = nullptr; }
                    }
                    if (ent.HasComponent<VfxEffectComponent>())
                    {
                        auto &vc = ent.GetComponent<VfxEffectComponent>();
                        if (vc.runtimeHandle >= 0) { EffekseerSystem::Get().Stop(vc.runtimeHandle); vc.runtimeHandle = -1; }
                    }
                    TrailRenderer::Get().ClearTrail(id);
                }
                SceneManager::DestroyEntity(this, ent);
                ++destroyedCount;
            }
        }
        return destroyedCount;
    }

    bool Scene::IsCellMounted(UUID cellId) const
    {
        return m_StreamedCellEntities.find(cellId) != m_StreamedCellEntities.end();
    }

    void Scene::SetWorldPartition(const Ref<WorldPartition> &partition)
    {
        m_WorldPartition = partition;
    }

    void Scene::UpdateWorldPartition()
    {
        if (!m_WorldPartition)
            return;

        glm::vec3 origin(0.0f);
        if (Entity cam = GetPrimaryCamera(); cam.IsValid() && cam.HasComponent<TransformComponent>())
            origin = cam.GetComponent<TransformComponent>().world.translation;
        else if (Entity listener = GetPrimaryAudioListener(); listener.IsValid() && listener.HasComponent<TransformComponent>())
            origin = listener.GetComponent<TransformComponent>().world.translation;

        m_WorldPartition->Update(origin);
    }
}
