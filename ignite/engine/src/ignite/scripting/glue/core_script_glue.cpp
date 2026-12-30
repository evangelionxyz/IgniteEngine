// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "core_script_glue.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/audio/audio_mixer.hpp"
#include "ignite/graphics/renderer/decal_pool.hpp"
#include "ignite/graphics/vfx/effekseer_system.hpp"
#include "ignite/core/save_game.hpp"
#include "ignite/core/game_instance.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/project/project.hpp"
#include "ignite/globals/globals.hpp"

#include "ignite/core/application.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/net/network_manager.hpp"
#include "ignite/net/net_replication.hpp"
#include "ignite/ai/nav_mesh.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include <cmath>

namespace ignite
{
    namespace
    {
        static Scene *GetSceneContext()
        {
            if (auto *engine = ScriptEngine::GetInstance())
            {
                return engine->GetSceneContext();
            }
            return nullptr;
        }

        static void Debug_Log(const char *message, uint8_t logLevel)
        {
            const std::string messageStr = std::format("[C# Script] {}", message ? message : "");
            switch (logLevel)
            {
                case spdlog::level::trace: LOG_TRACE("{}", messageStr); break;
                case spdlog::level::debug: LOG_DEBUG("{}", messageStr); break;
                case spdlog::level::info: LOG_INFO("{}", messageStr); break;
                case spdlog::level::warn: LOG_WARN("{}", messageStr); break;
                case spdlog::level::err: LOG_ERROR("{}", messageStr); break;
            }
        }

        static bool Input_IsKeyPressed(uint32_t keyCode)
        {
            if (!InputSystem::IsGameplayInputEnabled())
                return false;
            return InputSystem::IsKeyPressed(static_cast<KeyCode>(keyCode));
        }

        static bool Input_IsModifierPressed(uint16_t modCode)
        {
            if (!InputSystem::IsGameplayInputEnabled())
                return false;
            return InputSystem::IsModifierPressed(static_cast<KeyModCode>(modCode));
        }

        static bool Input_IsMouseButtonPressed(uint8_t button)
        {
            if (!InputSystem::IsGameplayInputEnabled())
                return false;
            return InputSystem::IsMouseButtonPressed(static_cast<MouseCode>(button));
        }

        static void Input_GetMousePosition(glm::vec2 *result)
        {
            if (!result)
            {
                return;
            }

            if (InputSystem::GetActiveSystem()->GetCursorMode() == CursorMode::Disabled)
            {
                const glm::ivec2 mousePos = InputSystem::GetMousePosition();
                *result = glm::vec2(mousePos.x, mousePos.y);
                return;
            }

            if (InputSystem::IsGameplayMousePositionEnabled())
            {
                *result = InputSystem::GetGameplayMousePosition();
                return;
            }

            const glm::ivec2 mousePos = InputSystem::GetMousePosition();
            glm::vec2 absPos = glm::vec2(mousePos.x, mousePos.y);

            Scene *scene = GetSceneContext();
            if (scene)
            {
                if (Entity cameraEntity = scene->GetPrimaryCamera())
                {
                    const auto &cc = cameraEntity.GetComponent<CameraComponent>();
                    glm::vec2 viewportPosition = globals::GEditor::GameViewport.min;
                    if (auto *app = Application::GetInstance())
                    {
                        if (auto *window = app->GetWindow())
                        {
                            glm::ivec2 winPos = window->GetPosition();
                            viewportPosition -= glm::vec2(winPos.x, winPos.y);
                        }
                    }
                    absPos -= viewportPosition;
                }
            }

            *result = absPos;
        }

        static void Input_GetMouseDelta(glm::vec2 *result)
        {
            if (!result)
                return;
            if (!InputSystem::IsGameplayInputEnabled())
            {
                *result = glm::vec2(0.0f);
                return;
            }
            *result = InputSystem::GetMouseDelta();
        }

        static void Input_SetMouseToCenter()
        {
            InputSystem::SetMouseToCenter();
        }

        static void Input_SetCursorMode(int32_t mode)
        {
            InputSystem::SetCursorMode(static_cast<CursorMode>(mode));
        }

        static int32_t Input_GetCursorMode()
        {
            return static_cast<int32_t>(InputSystem::GetActiveSystem()->GetCursorMode());
        }

        static bool Input_IsMouseOverUI()
        {
            glm::vec2 mousePos(0.0f);
            Input_GetMousePosition(&mousePos);
            return GameUISystem::IsMouseOverUI(mousePos.x, mousePos.y);
        }

        static bool Input_IsActionPressed(const char *actionName)
        {
            if (!InputSystem::IsGameplayInputEnabled())
                return false;
            return InputSystem::IsActionPressed(actionName ? actionName : "");
        }

        static bool AssetManager_IsAssetHandleValid(uint64_t handle)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    return assetManager->IsAssetHandleValid(AssetHandle(handle));
                }
            }
            return false;
        }

        static bool AssetManager_IsAssetLoaded(uint64_t handle)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    return assetManager->IsAssetLoaded(AssetHandle(handle));
                }
            }
            return false;
        }

        static uint64_t AssetManager_LoadAssetAsyncFromFile(const char *filename)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    return assetManager->ImportAsset(filename);
                }
            }
            return 0;
        }

        static uint64_t AssetManager_LoadAssetImmediateFromFile(const char *filename)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    return assetManager->ImportAssetImmedate(filename);
                }
            }
            return 0;
        }

        static void AssetManager_LoadAssetAsync(uint64_t handle)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    assetManager->GetAsset<Asset>(AssetHandle(handle));
                }
            }
        }

        static void AssetManager_LoadAssetImmediate(uint64_t handle)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *assetManager = scene->GetAssetManager())
                {
                    assetManager->GetAssetImmediate<Asset>(AssetHandle(handle));
                }
            }
        }

        // ScriptableObject runtime field access
        static Ref<ScriptableObject> GetSO(uint64_t handle)
        {
            if (Scene *scene = GetSceneContext())
            {
                if (AssetManager *am = scene->GetAssetManager())
                    return am->GetAssetImmediate<ScriptableObject>(AssetHandle(handle));
            }
            return nullptr;
        }

        static float ScriptableObject_GetFieldValueFloat(uint64_t handle, const char *fieldName)
        {
            if (auto so = GetSO(handle))
            {
                auto &fields = so->GetFields();
                if (auto it = fields.find(fieldName); it != fields.end())
                    return it->second.GetValue<float>();
            }
            return 0.0f;
        }

        static int32_t ScriptableObject_GetFieldValueInt(uint64_t handle, const char *fieldName)
        {
            if (auto so = GetSO(handle))
            {
                auto &fields = so->GetFields();
                if (auto it = fields.find(fieldName); it != fields.end())
                    return it->second.GetValue<int32_t>();
            }
            return 0;
        }

        static bool ScriptableObject_GetFieldValueBool(uint64_t handle, const char *fieldName)
        {
            if (auto so = GetSO(handle))
            {
                auto &fields = so->GetFields();
                if (auto it = fields.find(fieldName); it != fields.end())
                    return it->second.GetValue<bool>();
            }
            return false;
        }

        // String storage for the return value (per-call static buffer - single-threaded only)
        static std::string s_StringReturnBuffer;

        static const char *ScriptableObject_GetFieldValueString(uint64_t handle, const char *fieldName)
        {
            if (auto so = GetSO(handle))
            {
                auto &fields = so->GetFields();
                if (auto it = fields.find(fieldName); it != fields.end())
                {
                    s_StringReturnBuffer = it->second.GetValue<std::string>();
                    return s_StringReturnBuffer.c_str();
                }
            }
            return "";
        }

        static std::string s_ClassNameBuffer;

        static const char *ScriptableObject_GetClassName(uint64_t handle)
        {
            if (auto so = GetSO(handle))
            {
                s_ClassNameBuffer = so->GetClassName();
                return s_ClassNameBuffer.c_str();
            }
            return "";
        }

        static void Scene_Load(uint64_t sceneAssetHandle)
        {
            SceneManager::Transition(AssetHandle(sceneAssetHandle));
        }

        static uint64_t AssetManager_GetAssetHandleByPath(const char *filepath)
        {
            if (!filepath || !*filepath)
                return 0;

            if (AssetManager *am = AssetManager::GetInstance())
            {
                return static_cast<uint64_t>(am->GetAssetHandle(std::filesystem::path(filepath)));
            }
            return 0;
        }

        static void Scene_LoadByPath(const char *scenePath)
        {
            if (!scenePath || !*scenePath)
                return;

            const uint64_t handle = AssetManager_GetAssetHandleByPath(scenePath);
            if (handle != 0)
            {
                SceneManager::Transition(AssetHandle(handle));
            }
            else
            {
                LOG_ERROR("[ScriptGlue] Scene_LoadByPath failed: '{}' not found in AssetRegistry", scenePath);
            }
        }

        static void Scene_Stop()
        {
            SceneManager::RequestStop();
        }

        static void Scene_SetGameplayPaused(bool paused)
        {
            if (Scene *scene = GetSceneContext())
                scene->SetGameplayPaused(paused);
        }

        static bool Scene_IsGameplayPaused()
        {
            Scene *scene = GetSceneContext();
            return scene && scene->IsGameplayPaused();
        }

        static void Scene_ToggleGameplayPause()
        {
            if (Scene *scene = GetSceneContext())
                scene->ToggleGameplayPause();
        }

        // =========================================================================
        // Networking (NetworkManager)
        // =========================================================================
        static bool Net_IsConnected()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm && nm->IsConnected();
        }

        static bool Net_IsServerRunning()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm && nm->IsServerRunning();
        }

        static bool Net_IsConnecting()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm && nm->IsConnecting();
        }

        static uint32_t Net_GetClientId()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm ? nm->GetClientId() : 0;
        }

        static bool Net_StartServer(uint16_t port, uint16_t tickRate, uint16_t snapshotRate)
        {
            auto *nm = NetworkManager::GetInstance();
            if (!nm)
                return false;
            return nm->StartServer(port, tickRate, snapshotRate);
        }

        static bool Net_StartServerDefault()
        {
            auto *nm = NetworkManager::GetInstance();
            return nm && nm->StartServer();
        }

        static void Net_StopServer()
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->StopServer();
        }

        static bool Net_Connect(const char *address, uint16_t port, const char *playerName)
        {
            auto *nm = NetworkManager::GetInstance();
            if (!nm)
                return false;
            return nm->Connect(address ? address : "127.0.0.1", port, playerName ? playerName : "Player");
        }

        static void Net_Disconnect()
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->Disconnect();
        }

        static uint64_t Net_SpawnEntity(const char *templateOrPrefab, const glm::vec3 *position, const glm::quat *rotation, uint32_t ownerClient)
        {
            auto *nm = NetworkManager::GetInstance();
            if (!nm || !nm->GetServerReplication())
                return 0;

            const glm::vec3 pos = position ? *position : glm::vec3(0.0f);
            const glm::quat rot = rotation ? *rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            Entity spawned = nm->GetServerReplication()->SpawnEntity(templateOrPrefab ? templateOrPrefab : "", pos, rot, ownerClient);
            return spawned.IsValid() ? static_cast<uint64_t>(spawned.GetUUID()) : 0;
        }

        static void Net_DespawnEntity(uint64_t netId)
        {
            auto *nm = NetworkManager::GetInstance();
            if (nm && nm->GetServerReplication())
                nm->GetServerReplication()->DespawnEntity(netId);
        }

        static void Net_SendInput(const glm::vec2 *move, uint16_t buttons, float yaw)
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->SendInput(move ? *move : glm::vec2(0.0f), buttons, yaw);
        }

        static void Net_SendChat(const char *text)
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->SendChat(text ? text : "");
        }

        static void Net_KickClient(uint32_t clientId, const char *reason)
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->KickClient(clientId, reason ? reason : "");
        }

        static void Net_GetStats(int32_t *outRttMs, float *outPacketLoss, float *outInKBps, float *outOutKBps, uint32_t *outClientCount)
        {
            NetStats stats{};
            if (const auto *nm = NetworkManager::GetInstance())
                stats = nm->GetStats();

            if (outRttMs) *outRttMs = stats.rttMs;
            if (outPacketLoss) *outPacketLoss = stats.packetLossPercent;
            if (outInKBps) *outInKBps = stats.inKBytesPerSec;
            if (outOutKBps) *outOutKBps = stats.outKBytesPerSec;
            if (outClientCount) *outClientCount = stats.clientCount;
        }

        static uint32_t Net_GetServerTick()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm ? nm->GetServerTick() : 0;
        }

        static uint32_t Net_GetClientServerTick()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm ? nm->GetClientServerTick() : 0;
        }

        static uint32_t Net_GetClientCount()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm ? static_cast<uint32_t>(nm->GetClientCount()) : 0;
        }

        static std::string s_NetClientNameBuffer;
        static bool Net_GetConnectedClientAt(uint32_t index, uint32_t *outClientId, const char **outName)
        {
            const auto *nm = NetworkManager::GetInstance();
            if (!nm)
                return false;

            const auto ids = nm->GetConnectedClientIds();
            const auto names = nm->GetConnectedClientNames();
            if (index >= ids.size())
                return false;

            if (outClientId) *outClientId = ids[index];
            s_NetClientNameBuffer = index < names.size() ? names[index] : "";
            if (outName) *outName = s_NetClientNameBuffer.c_str();
            return true;
        }

        static uint32_t Net_GetChatCount()
        {
            const auto *nm = NetworkManager::GetInstance();
            return nm ? static_cast<uint32_t>(nm->GetChatHistory().size()) : 0;
        }

        static std::string s_NetChatSenderBuffer;
        static std::string s_NetChatTextBuffer;
        static bool Net_GetChatAt(uint32_t index, uint32_t *outSenderId, const char **outSenderName, const char **outText)
        {
            const auto *nm = NetworkManager::GetInstance();
            if (!nm)
                return false;

            const auto &history = nm->GetChatHistory();
            if (index >= history.size())
                return false;

            const auto &entry = history[index];
            if (outSenderId) *outSenderId = entry.senderId;
            s_NetChatSenderBuffer = entry.senderName;
            s_NetChatTextBuffer = entry.text;
            if (outSenderName) *outSenderName = s_NetChatSenderBuffer.c_str();
            if (outText) *outText = s_NetChatTextBuffer.c_str();
            return true;
        }

        static void Net_SetSimulationSettings(int32_t lagMs, float lossPercent)
        {
            if (auto *nm = NetworkManager::GetInstance())
                nm->SetSimulationSettings(lagMs, lossPercent);
        }

        // M0.3 Scene Time & State
        static float Scene_GetTime()
        {
            Scene *s = GetSceneContext();
            return s ? s->timeInSeconds : 0.0f;
        }

        static float Scene_GetTimeScale()
        {
            Scene *s = GetSceneContext();
            return s ? s->GetTimeScale() : 1.0f;
        }

        static void Scene_SetTimeScale(float scale)
        {
            if (Scene *s = GetSceneContext())
                s->SetTimeScale(scale);
        }

        static bool Scene_IsPlaying()
        {
            Scene *s = GetSceneContext();
            return s && s->IsPlaying();
        }

        static bool Scene_IsSimulating()
        {
            Scene *s = GetSceneContext();
            return s && s->IsSimulating();
        }

        static bool Scene_IsPaused()
        {
            Scene *s = GetSceneContext();
            return s && s->IsPaused();
        }

        // M0.3 Debug Draw
        static void Debug_DrawLine(const glm::vec3 *p0, const glm::vec3 *p1, const glm::vec4 *color)
        {
            Scene *s = GetSceneContext();
            if (!s || !p0 || !p1) return;
            DebugLineItem item;
            item.p0 = *p0;
            item.p1 = *p1;
            item.color = color ? *color : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            s->AddDebugLine(item);
        }

        static void Debug_DrawWireSphere(const glm::vec3 *center, float radius, const glm::vec4 *color, int32_t segments)
        {
            Scene *s = GetSceneContext();
            if (!s || !center) return;
            const int seg = std::max(6, segments);
            const glm::vec4 col = color ? *color : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            constexpr float kTwoPi = 6.28318530718f;
            for (int i = 0; i < seg; ++i)
            {
                const float a0 = (static_cast<float>(i) / seg) * kTwoPi;
                const float a1 = (static_cast<float>(i + 1) / seg) * kTwoPi;
                const float c0 = std::cos(a0) * radius, s0 = std::sin(a0) * radius;
                const float c1 = std::cos(a1) * radius, s1 = std::sin(a1) * radius;
                s->AddDebugLine({ *center + glm::vec3(c0, s0, 0.0f), *center + glm::vec3(c1, s1, 0.0f), col });
                s->AddDebugLine({ *center + glm::vec3(c0, 0.0f, s0), *center + glm::vec3(c1, 0.0f, s1), col });
                s->AddDebugLine({ *center + glm::vec3(0.0f, c0, s0), *center + glm::vec3(0.0f, c1, s1), col });
            }
        }

        static void Debug_DrawWireBox(const glm::vec3 *center, const glm::vec3 *halfExtents, const glm::quat *rotation, const glm::vec4 *color)
        {
            Scene *s = GetSceneContext();
            if (!s || !center || !halfExtents) return;
            const glm::quat q = rotation ? *rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            const glm::vec4 col = color ? *color : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            const glm::vec3 h = *halfExtents;
            const glm::vec3 corners[8] = {
                *center + q * glm::vec3(-h.x, -h.y, -h.z),
                *center + q * glm::vec3( h.x, -h.y, -h.z),
                *center + q * glm::vec3( h.x,  h.y, -h.z),
                *center + q * glm::vec3(-h.x,  h.y, -h.z),
                *center + q * glm::vec3(-h.x, -h.y,  h.z),
                *center + q * glm::vec3( h.x, -h.y,  h.z),
                *center + q * glm::vec3( h.x,  h.y,  h.z),
                *center + q * glm::vec3(-h.x,  h.y,  h.z),
            };
            static constexpr int kEdges[12][2] = {
                {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
            };
            for (const auto &e : kEdges)
                s->AddDebugLine({ corners[e[0]], corners[e[1]], col });
        }

        static void Debug_DrawCapsule(const glm::vec3 *center, float radius, float halfHeight, const glm::vec4 *color, int32_t segments)
        {
            Scene *s = GetSceneContext();
            if (!s || !center) return;
            const int seg = std::max(8, segments);
            const glm::vec4 col = color ? *color : glm::vec4(0.2f, 0.9f, 0.4f, 1.0f);
            const glm::vec3 top = *center + glm::vec3(0.0f, halfHeight, 0.0f);
            const glm::vec3 bot = *center - glm::vec3(0.0f, halfHeight, 0.0f);
            constexpr float kTwoPi = 6.28318530718f;
            for (int i = 0; i < seg; ++i)
            {
                const float a0 = (static_cast<float>(i) / seg) * kTwoPi;
                const float a1 = (static_cast<float>(i + 1) / seg) * kTwoPi;
                const glm::vec3 r0(std::cos(a0) * radius, 0.0f, std::sin(a0) * radius);
                const glm::vec3 r1(std::cos(a1) * radius, 0.0f, std::sin(a1) * radius);
                s->AddDebugLine({ top + r0, top + r1, col });
                s->AddDebugLine({ bot + r0, bot + r1, col });
            }
            s->AddDebugLine({ top + glm::vec3( radius, 0, 0), bot + glm::vec3( radius, 0, 0), col });
            s->AddDebugLine({ top + glm::vec3(-radius, 0, 0), bot + glm::vec3(-radius, 0, 0), col });
            s->AddDebugLine({ top + glm::vec3(0, 0,  radius), bot + glm::vec3(0, 0,  radius), col });
            s->AddDebugLine({ top + glm::vec3(0, 0, -radius), bot + glm::vec3(0, 0, -radius), col });
        }

        static void Debug_DrawTextWorld(const glm::vec3 *position, const char *text, const glm::vec4 *color, float fontSize)
        {
            Scene *s = GetSceneContext();
            if (!s || !position || !text) return;
            DebugTextWorldItem item;
            item.position = *position;
            item.text = text;
            item.color = color ? *color : glm::vec4(1.0f);
            item.scale = (fontSize > 0.0f) ? (fontSize / 20.0f) * 0.35f : 0.35f;
            s->AddDebugTextWorld(item);
        }

        // M0.3 ScriptScheduler Timers
        static uint64_t Timer_ScheduleAfter(float delaySeconds, uint64_t ownerEntityId)
        {
            Scene *s = GetSceneContext();
            if (!s) return 0;
            auto idBox = std::make_shared<ScheduledTaskId>(0);
            ScheduledTaskId id = s->GetScriptScheduler().ScheduleAfter(delaySeconds, [s, idBox]()
            {
                s->QueueFiredScriptTimer(*idBox, true);
            }, ownerEntityId);
            *idBox = id;
            return static_cast<uint64_t>(id);
        }

        static uint64_t Timer_ScheduleEvery(float intervalSeconds, uint32_t maxRepeats, uint64_t ownerEntityId)
        {
            Scene *s = GetSceneContext();
            if (!s) return 0;
            auto idBox = std::make_shared<ScheduledTaskId>(0);
            auto countBox = std::make_shared<uint32_t>(0);
            ScheduledTaskId id = s->GetScriptScheduler().ScheduleEvery(intervalSeconds, [s, idBox, countBox, maxRepeats]()
            {
                ++(*countBox);
                const bool finished = (maxRepeats > 0 && *countBox >= maxRepeats);
                s->QueueFiredScriptTimer(*idBox, finished);
            }, maxRepeats, ownerEntityId);
            *idBox = id;
            return static_cast<uint64_t>(id);
        }

        static uint64_t Timer_ScheduleNextFrame(uint64_t ownerEntityId)
        {
            Scene *s = GetSceneContext();
            if (!s) return 0;
            auto idBox = std::make_shared<ScheduledTaskId>(0);
            ScheduledTaskId id = s->GetScriptScheduler().ScheduleNextFrame([s, idBox]()
            {
                s->QueueFiredScriptTimer(*idBox, true);
            }, ownerEntityId);
            *idBox = id;
            return static_cast<uint64_t>(id);
        }

        static bool Timer_Cancel(uint64_t taskId)
        {
            Scene *s = GetSceneContext();
            return s && s->GetScriptScheduler().Cancel(static_cast<ScheduledTaskId>(taskId));
        }

        static bool Timer_Pause(uint64_t taskId)
        {
            Scene *s = GetSceneContext();
            return s && s->GetScriptScheduler().Pause(static_cast<ScheduledTaskId>(taskId));
        }

        static bool Timer_Resume(uint64_t taskId)
        {
            Scene *s = GetSceneContext();
            return s && s->GetScriptScheduler().Resume(static_cast<ScheduledTaskId>(taskId));
        }

        static void Timer_CancelAllForEntity(uint64_t ownerEntityId)
        {
            if (Scene *s = GetSceneContext())
                s->GetScriptScheduler().CancelAllForEntity(ownerEntityId);
        }

        static uint32_t Timer_DrainFired(uint64_t *outTaskIds, uint8_t *outFinishedFlags, uint32_t maxCount)
        {
            Scene *s = GetSceneContext();
            return s ? s->DrainFiredScriptTimers(outTaskIds, outFinishedFlags, maxCount) : 0;
        }

        // M0.3 AI Global & NavMesh
        static Ref<NavMesh> GetFirstSceneNavMesh(Scene *s)
        {
            if (!s || !s->registry) return nullptr;
            for (entt::entity e : s->registry->view<NavMeshComponent>())
            {
                auto &nmc = s->registry->get<NavMeshComponent>(e);
                if (nmc.navMesh && nmc.navMesh->IsBuilt())
                    return nmc.navMesh;
            }
            return nullptr;
        }

        static void AI_EmitNoiseStimulus(const glm::vec3 *pos, float radius, uint64_t sourceUUID)
        {
            Scene *s = GetSceneContext();
            if (!s || !pos) return;
            s->EmitNoiseStimulus(*pos, radius, sourceUUID);
        }

        static bool NavMesh_Bake()
        {
            Scene *s = GetSceneContext();
            if (!s || !s->registry) return false;
            bool ok = false;
            for (entt::entity e : s->registry->view<NavMeshComponent>())
                ok = s->BakeNavMesh(Entity{ e, s }) || ok;
            return ok;
        }

        static uint32_t NavMesh_FindPath(const glm::vec3 *start, const glm::vec3 *goal, glm::vec3 *outPoints, uint32_t maxPoints)
        {
            Scene *s = GetSceneContext();
            if (!s || !start || !goal || !outPoints || maxPoints == 0) return 0;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            if (!nm) return 0;
            std::vector<glm::vec3> path;
            if (!nm->FindPath(*start, *goal, path)) return 0;
            const uint32_t count = static_cast<uint32_t>(std::min<size_t>(path.size(), maxPoints));
            for (uint32_t i = 0; i < count; ++i) outPoints[i] = path[i];
            return count;
        }

        static bool NavMesh_FindRandomPointInRadius(const glm::vec3 *center, float radius, glm::vec3 *outPoint)
        {
            Scene *s = GetSceneContext();
            if (!s || !center || !outPoint) return false;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm && nm->FindRandomPointInRadius(*center, radius, *outPoint);
        }

        static bool NavMesh_FindCoverPoint(const glm::vec3 *agentPos, const glm::vec3 *threatPos, float searchRadius, glm::vec3 *outCoverPos)
        {
            Scene *s = GetSceneContext();
            if (!s || !agentPos || !threatPos || !outCoverPos) return false;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            if (!nm) return false;
            physics::Physics3D *phys = s->GetPhysics3D();
            auto coverFn = [phys](const glm::vec3 &cand, const glm::vec3 &threat) -> bool
            {
                if (!phys) return true;
                const glm::vec3 from = cand + glm::vec3(0.0f, 1.1f, 0.0f);
                const glm::vec3 to = threat + glm::vec3(0.0f, 1.2f, 0.0f);
                const glm::vec3 diff = to - from;
                const float len = glm::length(diff);
                if (len < 0.6f) return false;
                RaycastHit hit;
                return phys->Raycast(Ray{ from, diff / len }, hit, len - 0.5f);
            };
            return nm->FindCoverPoint(*agentPos, *threatPos, searchRadius, *outCoverPos, coverFn);
        }

        static bool NavMesh_Raycast2D(const glm::vec3 *start, const glm::vec3 *end, glm::vec3 *outHitPos)
        {
            Scene *s = GetSceneContext();
            if (!s || !start || !end || !outHitPos) return false;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm && nm->Raycast2D(*start, *end, *outHitPos);
        }

        static bool NavMesh_SampleNearestPoint(const glm::vec3 *worldPos, float maxRadius, glm::vec3 *outNearest)
        {
            Scene *s = GetSceneContext();
            if (!s || !worldPos || !outNearest) return false;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm && nm->SampleNearestPoint(*worldPos, *outNearest, maxRadius);
        }

        static uint32_t NavMesh_AddObstacleAABB(const glm::vec3 *minBounds, const glm::vec3 *maxBounds)
        {
            Scene *s = GetSceneContext();
            if (!s || !minBounds || !maxBounds) return 0;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm ? nm->AddDynamicObstacleAABB(*minBounds, *maxBounds) : 0;
        }

        static uint32_t NavMesh_AddObstacleCircle(const glm::vec3 *center, float radius)
        {
            Scene *s = GetSceneContext();
            if (!s || !center) return 0;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm ? nm->AddDynamicObstacleCircle(*center, radius) : 0;
        }

        static bool NavMesh_RemoveObstacle(uint32_t obstacleId)
        {
            Scene *s = GetSceneContext();
            if (!s) return false;
            Ref<NavMesh> nm = GetFirstSceneNavMesh(s);
            return nm && nm->RemoveDynamicObstacle(obstacleId);
        }

        // M1.2 Frame-Edge Input, Gamepad & Enhanced Input
        static bool Input_WasKeyPressedThisFrame(uint32_t keyCode) { return InputSystem::WasKeyPressedThisFrame(static_cast<KeyCode>(keyCode)); }
        static bool Input_WasKeyReleasedThisFrame(uint32_t keyCode) { return InputSystem::WasKeyReleasedThisFrame(static_cast<KeyCode>(keyCode)); }
        static bool Input_WasMouseButtonPressedThisFrame(uint8_t button) { return InputSystem::WasMouseButtonPressedThisFrame(static_cast<MouseCode>(button)); }
        static bool Input_WasMouseButtonReleasedThisFrame(uint8_t button) { return InputSystem::WasMouseButtonReleasedThisFrame(static_cast<MouseCode>(button)); }
        static float Input_GetMouseWheelDelta() { return InputSystem::GetMouseWheelDelta(); }
        static bool Input_IsGamepadButtonPressed(uint8_t button) { return InputSystem::IsGamepadButtonPressed(button); }
        static float Input_GetGamepadAxis(uint8_t axis) { return InputSystem::GetGamepadAxis(axis); }
        static int32_t Input_GetActiveDeviceType() { return static_cast<int32_t>(InputSystem::GetActiveDeviceType()); }
        static bool Input_SetGamepadRumble(float lowFreq, float highFreq, uint32_t durationMs) { return InputSystem::SetGamepadRumble(lowFreq, highFreq, durationMs); }

        static void EnhancedInput_PushContext(uint64_t contextHandle, int32_t priority)
        {
            InputSystem::GetEnhancedInput().PushContextHandle(AssetHandle(contextHandle), priority);
        }

        static void EnhancedInput_PushContextByPath(const char *pathOrName, int32_t priority)
        {
            if (!pathOrName || pathOrName[0] == '\0') return;
            auto *am = AssetManager::GetInstance();
            if (!am) return;
            const AssetHandle h = am->GetAssetHandle(std::filesystem::path(pathOrName));
            if (h != AssetHandle(0))
                InputSystem::GetEnhancedInput().PushContextHandle(h, priority);
        }

        static void EnhancedInput_PopContext(uint64_t contextHandle)
        {
            InputSystem::GetEnhancedInput().PopContext(AssetHandle(contextHandle));
        }

        static void EnhancedInput_PopContextByName(const char *contextName)
        {
            if (!contextName) return;
            InputSystem::GetEnhancedInput().PopContextByName(contextName);
        }

        static void EnhancedInput_ClearContexts()
        {
            InputSystem::GetEnhancedInput().ClearContexts();
        }

        static bool EnhancedInput_GetBool(const char *actionName)
        {
            return actionName && InputSystem::GetEnhancedInput().GetBool(actionName);
        }

        static float EnhancedInput_GetAxis1D(const char *actionName)
        {
            return actionName ? InputSystem::GetEnhancedInput().GetAxis1D(actionName) : 0.0f;
        }

        static void EnhancedInput_GetAxis2D(const char *actionName, glm::vec2 *result)
        {
            if (!result) return;
            *result = actionName ? InputSystem::GetEnhancedInput().GetAxis2D(actionName) : glm::vec2(0.0f);
        }

        static float EnhancedInput_GetHoldProgress(const char *actionName)
        {
            return actionName ? InputSystem::GetEnhancedInput().GetHoldProgress(actionName) : 0.0f;
        }

        static std::vector<std::string> s_EIDrainNames;
        static uint32_t EnhancedInput_DrainEvents(const char **outNames, uint8_t *outEventTypes, glm::vec2 *outValues, float *outElapsed, float *outHoldProgress, uint32_t maxCount)
        {
            auto events = InputSystem::GetEnhancedInput().DrainEvents();
            const uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(events.size()), maxCount);
            s_EIDrainNames.resize(count);
            for (uint32_t i = 0; i < count; ++i)
            {
                s_EIDrainNames[i] = events[i].actionName;
                if (outNames) outNames[i] = s_EIDrainNames[i].c_str();
                if (outEventTypes) outEventTypes[i] = static_cast<uint8_t>(events[i].eventType);
                if (outValues) outValues[i] = events[i].value;
                if (outElapsed) outElapsed[i] = events[i].elapsedSec;
                if (outHoldProgress) outHoldProgress[i] = events[i].holdProgress;
            }
            return count;
        }

        static void EnhancedInput_BeginRebind(const char *actionName, uint32_t bindingIndex)
        {
            if (!actionName) return;
            InputSystem::GetEnhancedInput().BeginRebindListen(actionName, static_cast<size_t>(bindingIndex));
        }

        static void EnhancedInput_CancelRebind()
        {
            InputSystem::GetEnhancedInput().CancelRebindListen();
        }

        // M2 Camera Manager & Time / Hit-Stop
        static void Camera_AddTrauma(float amount, float decay)
        {
            if (Scene *s = GetSceneContext())
                s->GetCameraManager().AddTrauma(amount, decay);
        }

        static void Camera_AddImpulse(const glm::vec3 *dir, float strength)
        {
            if (Scene *s = GetSceneContext(); s && dir)
                s->GetCameraManager().AddImpulse(*dir, strength);
        }

        static uint64_t Camera_GetActiveVirtualCamera()
        {
            Scene *s = GetSceneContext();
            return s ? static_cast<uint64_t>(s->GetCameraManager().GetActiveVirtualCamera()) : 0ULL;
        }

        static void Camera_SetActiveVirtualCamera(uint64_t entityID, int32_t priority)
        {
            Scene *s = GetSceneContext();
            if (!s || entityID == 0) return;
            Entity e = SceneManager::GetEntity(s, UUID(entityID));
            if (e.IsValid() && e.HasComponent<VirtualCameraComponent>())
            {
                auto &vc = e.GetComponent<VirtualCameraComponent>();
                vc.active = true;
                vc.priority = priority;
            }
        }

        static float Scene_GetRawDeltaTime()
        {
            Scene *s = GetSceneContext();
            return s ? s->GetRawDeltaTime() : 0.0f;
        }

        static float Scene_GetEffectiveDeltaTime()
        {
            Scene *s = GetSceneContext();
            return s ? s->GetEffectiveDeltaTime() : 0.0f;
        }

        static bool Scene_IsHitStopActive()
        {
            Scene *s = GetSceneContext();
            return s && s->IsHitStopActive();
        }

        static void Scene_TriggerHitStop(float durationSec, float scale, uint32_t groupMask, const uint64_t *entityIds, uint32_t entityCount)
        {
            Scene *s = GetSceneContext();
            if (!s) return;
            std::vector<UUID> filter;
            if (entityIds && entityCount > 0)
            {
                filter.reserve(entityCount);
                for (uint32_t i = 0; i < entityCount; ++i)
                    filter.emplace_back(entityIds[i]);
            }
            s->TriggerHitStop(durationSec, scale, groupMask, std::move(filter));
        }

        // M3 RmlUI DataModel, Element Helpers, Spatial Nav & WorldToScreenEx
        static bool UI_CreateDataModel(const char *modelName) { return modelName && GameUISystem::CreateDataModel(modelName); }
        static void UI_RemoveDataModel(const char *modelName) { if (modelName) GameUISystem::RemoveDataModel(modelName); }
        static void UI_SetDataModelString(const char *modelName, const char *key, const char *value) { if (modelName && key && value) GameUISystem::SetDataModelString(modelName, key, value); }
        static void UI_SetDataModelInt(const char *modelName, const char *key, int64_t value) { if (modelName && key) GameUISystem::SetDataModelInt(modelName, key, value); }
        static void UI_SetDataModelFloat(const char *modelName, const char *key, double value) { if (modelName && key) GameUISystem::SetDataModelFloat(modelName, key, value); }
        static void UI_SetDataModelBool(const char *modelName, const char *key, bool value) { if (modelName && key) GameUISystem::SetDataModelBool(modelName, key, value); }
        static void UI_SetDataModelStringList(const char *modelName, const char *key, const char **items, uint32_t count)
        {
            if (!modelName || !key) return;
            std::vector<std::string> vec;
            if (items && count > 0)
            {
                vec.reserve(count);
                for (uint32_t i = 0; i < count; ++i)
                    vec.emplace_back(items[i] ? items[i] : "");
            }
            GameUISystem::SetDataModelStringList(modelName, key, vec);
        }
        static void UI_BindDataModelEvent(const char *modelName, const char *eventName) { if (modelName && eventName) GameUISystem::BindManagedDataModelEvent(modelName, eventName); }
        static std::vector<GameUISystem::ManagedDataModelEvent> s_UIDrainCache;
        static uint32_t UI_DrainDataModelEvents(const char **outModels, const char **outEvents, const char **outArgsCsv, uint32_t maxCount)
        {
            s_UIDrainCache.resize(maxCount);
            const uint32_t count = GameUISystem::DrainManagedDataModelEvents(s_UIDrainCache.data(), maxCount);
            for (uint32_t i = 0; i < count; ++i)
            {
                if (outModels) outModels[i] = s_UIDrainCache[i].modelName.c_str();
                if (outEvents) outEvents[i] = s_UIDrainCache[i].eventName.c_str();
                if (outArgsCsv) outArgsCsv[i] = s_UIDrainCache[i].argsCsv.c_str();
            }
            return count;
        }
        static bool UI_SetElementText(const char *elementId, const char *text) { return elementId && text && GameUISystem::SetElementText(elementId, text); }
        static bool UI_SetElementStyle(const char *elementId, const char *property, const char *value) { return elementId && property && value && GameUISystem::SetElementStyle(elementId, property, value); }
        static bool UI_SetElementClass(const char *elementId, const char *className, bool active) { return elementId && className && GameUISystem::SetElementClass(elementId, className, active); }
        static bool UI_SetElementAttribute(const char *elementId, const char *attr, const char *value) { return elementId && attr && value && GameUISystem::SetElementAttribute(elementId, attr, value); }
        static bool UI_IsTextInputFocused() { return GameUISystem::IsTextInputFocused(); }
        static void UI_ToggleDebugger() { GameUISystem::ToggleDebugger(); }
        static void UI_SetDebuggerVisible(bool visible) { GameUISystem::SetDebuggerVisible(visible); }
        static bool UI_ProcessGamepadNav(int32_t navAction) { return GameUISystem::ProcessGamepadNav(navAction); }

        static bool Camera_WorldToScreenEx(
            const glm::vec3 *worldPos,
            glm::vec2 *outDp,
            float *outDepth,
            bool *outBehind,
            bool *outOnScreen,
            glm::vec2 *outClampedDp,
            float *outEdgeAngleRad,
            float *outDistance)
        {
            if (!worldPos) return false;
            Scene *s = GetSceneContext();
            if (!s) return false;
            Entity camEnt = s->GetPrimaryCamera();
            if (!camEnt.IsValid() || !camEnt.HasComponent<CameraComponent>()) return false;
            auto &cc = camEnt.GetComponent<CameraComponent>();
            const glm::uvec2 vp = cc.camera.GetViewportSize();
            const float w = static_cast<float>(std::max(1u, vp.x));
            const float h = static_cast<float>(std::max(1u, vp.y));
            const glm::mat4 vpMat = cc.camera.GetProjection() * cc.camera.GetView();
            const glm::vec4 clip = vpMat * glm::vec4(*worldPos, 1.0f);
            const float dist = glm::length(*worldPos - cc.camera.position);
            const bool behind = clip.w <= 1e-4f;
            glm::vec2 ndc(0.0f);
            if (!behind)
            {
                ndc = glm::vec2(clip.x / clip.w, clip.y / clip.w);
            }
            else
            {
                const glm::vec3 rel = *worldPos - cc.camera.position;
                const float invW = 1.0f / std::max(1e-4f, std::abs(clip.w));
                ndc = -glm::vec2(clip.x * invW, clip.y * invW);
                if (glm::length(ndc) < 1e-4f) ndc = glm::vec2(rel.x, -1.0f);
            }
            const glm::vec2 screen((ndc.x * 0.5f + 0.5f) * w, (0.5f - ndc.y * 0.5f) * h);
            const bool onScreen = !behind && ndc.x >= -1.0f && ndc.x <= 1.0f && ndc.y >= -1.0f && ndc.y <= 1.0f && clip.z >= 0.0f && clip.z <= clip.w;
            const float margin = 24.0f;
            const glm::vec2 clamped(
                std::clamp(screen.x, margin, std::max(margin, w - margin)),
                std::clamp(screen.y, margin, std::max(margin, h - margin)));
            const glm::vec2 fromCenter = screen - glm::vec2(w * 0.5f, h * 0.5f);
            const float angle = std::atan2(fromCenter.y, fromCenter.x);
            if (outDp) *outDp = screen;
            if (outDepth) *outDepth = behind ? -dist : (clip.z / std::max(1e-4f, clip.w));
            if (outBehind) *outBehind = behind;
            if (outOnScreen) *outOnScreen = onScreen;
            if (outClampedDp) *outClampedDp = clamped;
            if (outEdgeAngleRad) *outEdgeAngleRad = angle;
            if (outDistance) *outDistance = dist;
            return true;
        }

        static thread_local std::string s_ActiveSnapshotBuffer;
        static void AudioMixer_SetBusVolume(const char *bus, float vol) { if (bus) AudioMixer::Get().SetBusVolume(bus, vol); }
        static float AudioMixer_GetBusVolume(const char *bus) { return bus ? AudioMixer::Get().GetBusVolume(bus) : 1.0f; }
        static void AudioMixer_SetBusLowPass(const char *bus, float cutoffHz) { if (bus) AudioMixer::Get().SetBusLowPass(bus, cutoffHz); }
        static bool AudioMixer_TransitionToSnapshot(const char *name, float blendSec) { return name && AudioMixer::Get().TransitionToSnapshot(name, blendSec); }
        static void AudioMixer_GetActiveSnapshot(const char **outSnapshot)
        {
            if (!outSnapshot) return;
            s_ActiveSnapshotBuffer = AudioMixer::Get().GetActiveSnapshotName();
            *outSnapshot = s_ActiveSnapshotBuffer.c_str();
        }
        static uint64_t Decal_Spawn(const glm::vec3 *pos, const glm::vec3 *normal, const glm::vec3 *extents, uint64_t albedoTex, const glm::vec4 *tint, float lifetime, float fadeOut)
        {
            Scene *s = GetSceneContext();
            if (!s || !pos || !normal || !extents) return 0ULL;
            const glm::vec4 t = tint ? *tint : glm::vec4(1.0f);
            return static_cast<uint64_t>(DecalPool::Get().SpawnDecal(s, *pos, *normal, *extents, AssetHandle(albedoTex), t, lifetime, fadeOut));
        }
        static int32_t Vfx_PlayAtPosition(const char *path, const glm::vec3 *pos, const glm::vec3 *rotEuler, float scale, float speed)
        {
            if (!path || !pos) return -1;
            std::filesystem::path fxPath(path);
            if (fxPath.is_relative())
            {
                if (auto proj = Project::GetActive())
                    fxPath = proj->GetProjectFilepath(fxPath);
            }
            const glm::vec3 rot = rotEuler ? *rotEuler : glm::vec3(0.0f);
            return EffekseerSystem::Get().Play(fxPath, *pos, rot, scale, speed);
        }
        static void Vfx_StopHandle(int32_t handle) { EffekseerSystem::Get().Stop(handle); }

        // M5 SaveGame, PersistentGameStore & Async Scene Loading
        static thread_local std::string s_SaveCustomJsonBuf;
        static thread_local std::string s_SaveListJsonBuf;
        static thread_local std::string s_SaveMetaJsonBuf;
        static thread_local std::string s_GameStoreStrBuf;

        static bool SaveGame_SaveSlot(const char *slotId, const char *label, const char *customJson, bool compress)
        {
            if (!slotId) return false;
            return SaveGameManager::Get().SaveSlot(slotId, label ? label : "", GetSceneContext(), customJson ? customJson : "{}", compress);
        }
        static bool SaveGame_LoadSlot(const char *slotId, const char **outCustomJson)
        {
            if (!slotId) return false;
            SaveSlotHeader hdr;
            s_SaveCustomJsonBuf.clear();
            const bool ok = SaveGameManager::Get().LoadSlot(slotId, hdr, s_SaveCustomJsonBuf, GetSceneContext());
            if (outCustomJson) *outCustomJson = s_SaveCustomJsonBuf.c_str();
            return ok;
        }
        static bool SaveGame_DeleteSlot(const char *slotId) { return slotId && SaveGameManager::Get().DeleteSlot(slotId); }
        static bool SaveGame_SlotExists(const char *slotId) { return slotId && SaveGameManager::Get().SlotExists(slotId); }
        static void SaveGame_ListSlotsJson(const char **outJson)
        {
            if (!outJson) return;
            s_SaveListJsonBuf = SaveGameManager::Get().ListSlotsJson();
            *outJson = s_SaveListJsonBuf.c_str();
        }
        static void SaveGame_GetSlotMetaJson(const char *slotId, const char **outJson)
        {
            if (!outJson) return;
            s_SaveMetaJsonBuf = slotId ? SaveGameManager::Get().GetSlotMetaJson(slotId) : "{}";
            *outJson = s_SaveMetaJsonBuf.c_str();
        }

        static void GameStore_SetString(const char *key, const char *value) { if (key) PersistentGameStore::Get().SetString(key, value ? value : ""); }
        static void GameStore_GetString(const char *key, const char *defaultValue, const char **outValue)
        {
            if (!outValue) return;
            s_GameStoreStrBuf = key ? PersistentGameStore::Get().GetString(key, defaultValue ? defaultValue : "") : (defaultValue ? defaultValue : "");
            *outValue = s_GameStoreStrBuf.c_str();
        }
        static void GameStore_SetInt(const char *key, int64_t value) { if (key) PersistentGameStore::Get().SetInt(key, value); }
        static int64_t GameStore_GetInt(const char *key, int64_t defaultValue) { return key ? PersistentGameStore::Get().GetInt(key, defaultValue) : defaultValue; }
        static void GameStore_SetFloat(const char *key, double value) { if (key) PersistentGameStore::Get().SetFloat(key, value); }
        static double GameStore_GetFloat(const char *key, double defaultValue) { return key ? PersistentGameStore::Get().GetFloat(key, defaultValue) : defaultValue; }
        static void GameStore_SetBool(const char *key, bool value) { if (key) PersistentGameStore::Get().SetBool(key, value); }
        static bool GameStore_GetBool(const char *key, bool defaultValue) { return key ? PersistentGameStore::Get().GetBool(key, defaultValue) : defaultValue; }
        static void GameStore_Clear() { PersistentGameStore::Get().Clear(); }

        static bool Scene_LoadAsync(uint64_t sceneHandle, const char *loadingDocPath, float fadeOutSec, float fadeInSec, float minDisplaySec)
        {
            SceneManager::TransitionOptions opts;
            if (loadingDocPath) opts.loadingDocumentPath = loadingDocPath;
            opts.fadeOutSec = fadeOutSec;
            opts.fadeInSec = fadeInSec;
            opts.minDisplaySec = minDisplaySec;
            return SceneManager::LoadSceneAsync(AssetHandle(sceneHandle), opts);
        }
        static float Scene_GetTransitionProgress() { return SceneManager::GetTransitionStatus().progress; }
        static int32_t Scene_GetTransitionStage() { return static_cast<int32_t>(SceneManager::GetTransitionStatus().stage); }

        static const CoreScriptGlueAPI s_CoreScriptGlueAPI =
        {
            &Debug_Log,

            &Input_IsKeyPressed,
            &Input_IsModifierPressed,
            &Input_IsMouseButtonPressed,
            &Input_GetMousePosition,
            &Input_GetMouseDelta,
            &Input_SetMouseToCenter,
            &Input_SetCursorMode,
            &Input_GetCursorMode,
            &Input_IsMouseOverUI,
            &Input_IsActionPressed,


            &AssetManager_IsAssetHandleValid,
            &AssetManager_IsAssetLoaded,

            &AssetManager_LoadAssetAsyncFromFile,
            &AssetManager_LoadAssetImmediateFromFile,

            &AssetManager_LoadAssetAsync,
            &AssetManager_LoadAssetImmediate,

            // ScriptableObject
            &ScriptableObject_GetFieldValueFloat,
            &ScriptableObject_GetFieldValueInt,
            &ScriptableObject_GetFieldValueBool,
            &ScriptableObject_GetFieldValueString,
            &ScriptableObject_GetClassName,

            &Scene_Load,

            // Networking
            &Net_IsConnected,
            &Net_IsServerRunning,
            &Net_IsConnecting,
            &Net_GetClientId,
            &Net_StartServer,
            &Net_StartServerDefault,
            &Net_StopServer,
            &Net_Connect,
            &Net_Disconnect,
            &Net_SpawnEntity,
            &Net_DespawnEntity,
            &Net_SendInput,
            &Net_SendChat,
            &Net_KickClient,
            &Net_GetStats,
            &Net_GetServerTick,
            &Net_GetClientServerTick,
            &Net_GetClientCount,
            &Net_GetConnectedClientAt,
            &Net_GetChatCount,
            &Net_GetChatAt,
            &Net_SetSimulationSettings,

            &AssetManager_GetAssetHandleByPath,
            &Scene_LoadByPath,
            &Scene_Stop,
            &Scene_SetGameplayPaused,
            &Scene_IsGameplayPaused,
            &Scene_ToggleGameplayPause,

            &Scene_GetTime,
            &Scene_GetTimeScale,
            &Scene_SetTimeScale,
            &Scene_IsPlaying,
            &Scene_IsSimulating,
            &Scene_IsPaused,

            &Debug_DrawLine,
            &Debug_DrawWireSphere,
            &Debug_DrawWireBox,
            &Debug_DrawCapsule,
            &Debug_DrawTextWorld,

            &Timer_ScheduleAfter,
            &Timer_ScheduleEvery,
            &Timer_ScheduleNextFrame,
            &Timer_Cancel,
            &Timer_Pause,
            &Timer_Resume,
            &Timer_CancelAllForEntity,
            &Timer_DrainFired,

            &AI_EmitNoiseStimulus,
            &NavMesh_Bake,
            &NavMesh_FindPath,
            &NavMesh_FindRandomPointInRadius,
            &NavMesh_FindCoverPoint,
            &NavMesh_Raycast2D,
            &NavMesh_SampleNearestPoint,
            &NavMesh_AddObstacleAABB,
            &NavMesh_AddObstacleCircle,
            &NavMesh_RemoveObstacle,

            &Input_WasKeyPressedThisFrame,
            &Input_WasKeyReleasedThisFrame,
            &Input_WasMouseButtonPressedThisFrame,
            &Input_WasMouseButtonReleasedThisFrame,
            &Input_GetMouseWheelDelta,
            &Input_IsGamepadButtonPressed,
            &Input_GetGamepadAxis,
            &Input_GetActiveDeviceType,
            &Input_SetGamepadRumble,

            &EnhancedInput_PushContext,
            &EnhancedInput_PushContextByPath,
            &EnhancedInput_PopContext,
            &EnhancedInput_PopContextByName,
            &EnhancedInput_ClearContexts,
            &EnhancedInput_GetBool,
            &EnhancedInput_GetAxis1D,
            &EnhancedInput_GetAxis2D,
            &EnhancedInput_GetHoldProgress,
            &EnhancedInput_DrainEvents,
            &EnhancedInput_BeginRebind,
            &EnhancedInput_CancelRebind,

            &Camera_AddTrauma,
            &Camera_AddImpulse,
            &Camera_GetActiveVirtualCamera,
            &Camera_SetActiveVirtualCamera,
            &Scene_GetRawDeltaTime,
            &Scene_GetEffectiveDeltaTime,
            &Scene_IsHitStopActive,
            &Scene_TriggerHitStop,

            &UI_CreateDataModel,
            &UI_RemoveDataModel,
            &UI_SetDataModelString,
            &UI_SetDataModelInt,
            &UI_SetDataModelFloat,
            &UI_SetDataModelBool,
            &UI_SetDataModelStringList,
            &UI_BindDataModelEvent,
            &UI_DrainDataModelEvents,
            &UI_SetElementText,
            &UI_SetElementStyle,
            &UI_SetElementClass,
            &UI_SetElementAttribute,
            &UI_IsTextInputFocused,
            &UI_ToggleDebugger,
            &UI_SetDebuggerVisible,
            &UI_ProcessGamepadNav,
            &Camera_WorldToScreenEx,

            &AudioMixer_SetBusVolume,
            &AudioMixer_GetBusVolume,
            &AudioMixer_SetBusLowPass,
            &AudioMixer_TransitionToSnapshot,
            &AudioMixer_GetActiveSnapshot,
            &Decal_Spawn,
            &Vfx_PlayAtPosition,
            &Vfx_StopHandle,

            &SaveGame_SaveSlot,
            &SaveGame_LoadSlot,
            &SaveGame_DeleteSlot,
            &SaveGame_SlotExists,
            &SaveGame_ListSlotsJson,
            &SaveGame_GetSlotMetaJson,
            &GameStore_SetString,
            &GameStore_GetString,
            &GameStore_SetInt,
            &GameStore_GetInt,
            &GameStore_SetFloat,
            &GameStore_GetFloat,
            &GameStore_SetBool,
            &GameStore_GetBool,
            &GameStore_Clear,
            &Scene_LoadAsync,
            &Scene_GetTransitionProgress,
            &Scene_GetTransitionStage,
        };
    }

    const CoreScriptGlueAPI *CoreScriptGlue::GetAPI()
    {
        return &s_CoreScriptGlueAPI;
    }
}
