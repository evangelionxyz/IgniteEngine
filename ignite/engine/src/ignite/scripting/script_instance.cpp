// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "script_instance.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scripting/script_class.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/asset/asset_manager.hpp"

namespace ignite
{
    ScriptInstance::ScriptInstance(Ref<ScriptClass> scriptClass, ScriptInstanceID instanceId)
        : m_ScriptClass(scriptClass), m_InstanceId(instanceId)
    {
        IGN_PROFILE_FUNCTION();
        m_ScriptHost = ScriptEngine::GetInstance()->GetScriptHost();
        LOG_ASSERT(m_ScriptHost, "[Script Instance] ScriptHost is null");

        // Create managed instance
        if (!m_ScriptHost->CreateInstance(m_InstanceId, scriptClass->GetFullName()))
        {
            LOG_ERROR("[Script Instance] Failed to create managed instance {}", m_InstanceId);
            return;
        }

        // Bind lifecycle methods
        m_OnCreateMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "OnCreate");
        m_OnDestroyMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "OnDestroy");
        m_OnUpdateMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "OnUpdate");
        m_OnFixedUpdateMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "OnFixedUpdate");
        m_OnHotReloadMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "OnHotReload");

        // Bind internal collision & trigger callbacks
        m_OnCollisionEnterMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnCollisionEnterNative");
        m_OnCollisionStayMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnCollisionStayNative");
        m_OnCollisionExitMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnCollisionExitNative");

        m_OnTriggerEnterMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnTriggerEnterNative");
        m_OnTriggerStayMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnTriggerStayNative");
        m_OnTriggerExitMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnTriggerExitNative");

        // Bind internal AI perception callbacks
        m_OnTargetSpottedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnTargetSpottedNative");
        m_OnTargetLostMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnTargetLostNative");
        m_OnSoundHeardMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnSoundHeardNative");

        // Bind internal animation notify callbacks (M1.1)
        m_OnAnimNotifyMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnAnimNotifyNative");
        m_OnAnimNotifyBeginMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnAnimNotifyBeginNative");
        m_OnAnimNotifyTickMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnAnimNotifyTickNative");
        m_OnAnimNotifyEndMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnAnimNotifyEndNative");

        // Bind internal body activation callback
        m_OnBodyActivatedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnBodyActivatedNative");
        m_OnBodyDeactivatedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnBodyDeactivatedNative");

        // Bind internal network lifecycle callbacks
        m_OnNetworkClientJoinedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnNetworkClientJoinedNative");
        m_OnNetworkClientLeftMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnNetworkClientLeftNative");
        m_OnNetworkConnectedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnNetworkConnectedNative");
        m_OnNetworkDisconnectedMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnNetworkDisconnectedNative");
        m_OnNetworkInputMethodId = scriptClass->BindInstanceMethod(m_InstanceId, "Internal_OnNetworkInputNative");

        // Set Entity ID on managed instance if available
        if (const int setIdMethod = scriptClass->BindInstanceMethod(m_InstanceId, "SetID"))
        {
            const auto entityId = m_InstanceId;
            void *args[] = { const_cast<uint64_t *>(&entityId) };
            m_ScriptHost->Invoke(setIdMethod, args, 1, nullptr);
        }

        // Load script fields, based on class field name
        auto &classRegisteredInstanceField = scriptClass->GetInstancesFields();
        auto &instanceFields = classRegisteredInstanceField[m_InstanceId];

        for (auto &[name, field] : scriptClass->GetFields())
        {
            const bool fieldHadValue = instanceFields.contains(name);
            if (!fieldHadValue)
            {
                if (scriptClass->GetDefaultFields().contains(name))
                {
                    instanceFields[name] = scriptClass->GetDefaultFields().at(name);
                }
                else
                {
                    ScriptInstanceField defaultField;
                    defaultField.field = field;
                    instanceFields[name] = defaultField;
                }
            }
            else
            {
                instanceFields[name].field = field;
            }

            ScriptInstanceField &instanceField = instanceFields[name];
            switch (field.Type)
            {
            case ScriptFieldType::Bool:
            {
                if (fieldHadValue) SetFieldValue<bool>(name, instanceField.GetValue<bool>());
                else instanceField.SetValue(GetFieldValue<bool>(name));
                break;
            }
            case ScriptFieldType::Char:
            {
                if (fieldHadValue) SetFieldValue<char16_t>(name, instanceField.GetValue<char16_t>());
                else instanceField.SetValue(GetFieldValue<char16_t>(name));
                break;
            }
            case ScriptFieldType::String:
            {
                if (fieldHadValue) SetFieldValue<std::string>(name, instanceField.GetValue<std::string>());
                else instanceField.SetValue(GetFieldValue<std::string>(name));
                break;
            }
            case ScriptFieldType::Byte:
            {
                if (fieldHadValue) SetFieldValue<uint8_t>(name, instanceField.GetValue<uint8_t>());
                else instanceField.SetValue(GetFieldValue<uint8_t>(name));
                break;
            }
            case ScriptFieldType::SByte:
            {
                if (fieldHadValue) SetFieldValue<int8_t>(name, instanceField.GetValue<int8_t>());
                else instanceField.SetValue(GetFieldValue<int8_t>(name));
                break;
            }
            case ScriptFieldType::Short:
            {
                if (fieldHadValue) SetFieldValue<int16_t>(name, instanceField.GetValue<int16_t>());
                else instanceField.SetValue(GetFieldValue<int16_t>(name));
                break;
            }
            case ScriptFieldType::UShort:
            {
                if (fieldHadValue) SetFieldValue<uint16_t>(name, instanceField.GetValue<uint16_t>());
                else instanceField.SetValue(GetFieldValue<uint16_t>(name));
                break;
            }
            case ScriptFieldType::Int:
            {
                if (fieldHadValue) SetFieldValue<int32_t>(name, instanceField.GetValue<int32_t>());
                else instanceField.SetValue(GetFieldValue<int32_t>(name));
                break;
            }
            case ScriptFieldType::UInt:
            {
                if (fieldHadValue) SetFieldValue<uint32_t>(name, instanceField.GetValue<uint32_t>());
                else instanceField.SetValue(GetFieldValue<uint32_t>(name));
                break;
            }
            case ScriptFieldType::Long:
            {
                if (fieldHadValue) SetFieldValue<int64_t>(name, instanceField.GetValue<int64_t>());
                else instanceField.SetValue(GetFieldValue<int64_t>(name));
                break;
            }
            case ScriptFieldType::ULong:
            {
                if (fieldHadValue) SetFieldValue<uint64_t>(name, instanceField.GetValue<uint64_t>());
                else instanceField.SetValue(GetFieldValue<uint64_t>(name));
                break;
            }
            case ScriptFieldType::Float:
            {
                if (fieldHadValue) SetFieldValue<float>(name, instanceField.GetValue<float>());
                else instanceField.SetValue(GetFieldValue<float>(name));
                break;
            }
            case ScriptFieldType::Double:
            {
                if (fieldHadValue) SetFieldValue<double>(name, instanceField.GetValue<double>());
                else instanceField.SetValue(GetFieldValue<double>(name));
                break;
            }
            case ScriptFieldType::Vector2:
            {
                if (fieldHadValue) SetFieldValue<glm::vec2>(name, instanceField.GetValue<glm::vec2>());
                else instanceField.SetValue(GetFieldValue<glm::vec2>(name));
                break;
            }
            case ScriptFieldType::Vector3:
            {
                if (fieldHadValue) SetFieldValue<glm::vec3>(name, instanceField.GetValue<glm::vec3>());
                else instanceField.SetValue(GetFieldValue<glm::vec3>(name));
                break;
            }
            case ScriptFieldType::Vector4:
            {
                if (fieldHadValue) SetFieldValue<glm::vec4>(name, instanceField.GetValue<glm::vec4>());
                else instanceField.SetValue(GetFieldValue<glm::vec4>(name));
                break;
            }
            case ScriptFieldType::Quat:
            {
                if (fieldHadValue) SetFieldValue<glm::quat>(name, instanceField.GetValue<glm::quat>());
                else instanceField.SetValue(GetFieldValue<glm::quat>(name));
                break;
            }
            case ScriptFieldType::Color:
            {
                if (fieldHadValue) SetFieldValue<glm::vec4>(name, instanceField.GetValue<glm::vec4>());
                else instanceField.SetValue(GetFieldValue<glm::vec4>(name));
                break;
            }
            case ScriptFieldType::Enum:
            {
                if (fieldHadValue) SetFieldValue<int>(name, instanceField.GetValue<int>());
                else instanceField.SetValue(GetFieldValue<int>(name));
                break;
            }
            case ScriptFieldType::Asset:
            case ScriptFieldType::Entity:
            {
                if (fieldHadValue)
                {
                    if (uint64_t id = instanceField.GetValue<uint64_t>(); id != 0)
                    {
                        // For Asset (ScriptableObject) fields: pre-create the managed instance and
                        // populate its fields from the C++ asset so C# can access them directly.
                        if (field.Type == ScriptFieldType::Asset)
                        {
                            Scene *scene = ScriptEngine::GetInstance()->GetSceneContext();
                            AssetManager *am = scene ? scene->GetAssetManager() : nullptr;
                            if (!scene)
                            {
                                LOG_WARN("[Script Instance] ScriptableObject field '{}' could not resolve: Scene context is null (instanceId={})", name, m_InstanceId);
                            }
                            else if (!am)
                            {
                                LOG_WARN("[Script Instance] ScriptableObject field '{}' could not resolve: AssetManager is null (instanceId={})", name, m_InstanceId);
                            }
                            else if (!am->IsAssetHandleValid(AssetHandle(id)))
                            {
                                LOG_WARN("[Script Instance] ScriptableObject field '{}' handle {} is invalid (instanceId={})", name, id, m_InstanceId);
                            }
                            else
                            {
                                auto so = am->GetAssetImmediate<ScriptableObject>(AssetHandle(id));
                                if (so)
                                {
                                    // Create the managed C# instance keyed by asset handle
                                    if (!m_ScriptHost->CreateInstance(id, so->GetClassName()))
                                    {
                                        LOG_ERROR("[Script Instance] Failed to create ScriptableObject managed instance '{}' (handle={}, instanceId={})", so->GetClassName(), id, m_InstanceId);
                                    }
                                    // Populate its serialized fields from the .ixso data
                                    PopulateSOFields(m_ScriptHost, id, *so);
                                }
                                else
                                {
                                    const AssetMetaData &metadata = am->GetMetaData(AssetHandle(id));
                                    LOG_ERROR("[Script Instance] Failed to load ScriptableObject handle {} (file='{}', instanceId={})", id, metadata.filepath.generic_string(), m_InstanceId);
                                }
                            }
                        }
                        SetFieldValue<uint64_t>(name, id);
                    }
                    // If id == 0, leave the field null (default) in the managed instance
                }
                else
                {
                    instanceField.SetValue(GetFieldValue<uint64_t>(name));
                }
                break;
            }
            default: break;
            }
        }
    }

    // Helper: push every field from a C++ ScriptableObject into a managed instance already registered under (assetHandle) in MochiSharp.
    void ScriptInstance::PopulateSOFields(ScriptHost *host, const uint64_t instanceId, const ScriptableObject &so)
    {
        for (const auto &[fieldName, instanceField] : so.GetFields())
        {
            const ScriptField &field = instanceField.field;
            switch (field.Type)
            {
            case ScriptFieldType::Bool:    { auto v = instanceField.GetValue<bool>();      host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Byte:    { auto v = instanceField.GetValue<uint8_t>();   host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::SByte:   { auto v = instanceField.GetValue<int8_t>();    host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Short:   { auto v = instanceField.GetValue<int16_t>();   host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::UShort:  { auto v = instanceField.GetValue<uint16_t>();  host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Int:     { auto v = instanceField.GetValue<int32_t>();   host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::UInt:    { auto v = instanceField.GetValue<uint32_t>();  host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Long:    { auto v = instanceField.GetValue<int64_t>();   host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::ULong:   { auto v = instanceField.GetValue<uint64_t>();  host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Float:   { auto v = instanceField.GetValue<float>();     host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Double:  { auto v = instanceField.GetValue<double>();    host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Vector2: { auto v = instanceField.GetValue<glm::vec2>(); host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Vector3: { auto v = instanceField.GetValue<glm::vec3>(); host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Vector4:
            case ScriptFieldType::Color:   { auto v = instanceField.GetValue<glm::vec4>(); host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Quat:    { auto v = instanceField.GetValue<glm::quat>(); host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Enum:    { auto v = instanceField.GetValue<int32_t>();   host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v)); break; }
            case ScriptFieldType::Entity:
            case ScriptFieldType::Asset:
            {
                // Both Entity and Asset reference types are stored as uint64_t IDs.
                // MochiSharp's TryReadFieldValueFromBuffer will reconstruct the managed
                // reference via ctor(ulong) / _instances lookup.
                auto v = instanceField.GetValue<uint64_t>();
                if (v != 0)
                    host->SetInstanceFieldValue(instanceId, fieldName, &v, sizeof(v));
                break;
            }
            case ScriptFieldType::String:
            {
                auto str = instanceField.GetValue<std::string>();
                host->SetInstanceFieldValue(instanceId, fieldName, str.data(), static_cast<int>(str.size()));
                break;
            }
            default: break;
            }
        }
    }

    void ScriptInstance::InvokeOnCreate()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnCreateMethodId)
        {
            if (!m_ScriptHost->Invoke(m_OnCreateMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnCreate invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnCreateMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnDestroy()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnDestroyMethodId)
        {
            if (!m_ScriptHost->Invoke(m_OnDestroyMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnDestroy invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnDestroyMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnUpdate(float time)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnUpdateMethodId)
        {
            void *args[] = { &time };
            if (!m_ScriptHost->Invoke(m_OnUpdateMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnUpdate invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnUpdateMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnFixedUpdate()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnFixedUpdateMethodId)
        {
            if(!m_ScriptHost->Invoke(m_OnFixedUpdateMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnFixedUpdate invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnFixedUpdateMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnHotReload()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnHotReloadMethodId)
        {
            if (!m_ScriptHost->Invoke(m_OnHotReloadMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnHotReload invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnHotReloadMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnCollisionEnter(uint64_t otherEntityId, const glm::vec3 &contactPoint, const glm::vec3 &contactNormal)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnCollisionEnterMethodId)
        {
            float px = contactPoint.x, py = contactPoint.y, pz = contactPoint.z;
            float nx = contactNormal.x, ny = contactNormal.y, nz = contactNormal.z;
            void *args[] = { &otherEntityId, &px, &py, &pz, &nx, &ny, &nz };
            if (!m_ScriptHost->Invoke(m_OnCollisionEnterMethodId, args, 7, nullptr))
            {
                LOG_ERROR("[Script Instance] OnCollisionEnter invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnCollisionEnterMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnCollisionStay(uint64_t otherEntityId, const glm::vec3 &contactPoint, const glm::vec3 &contactNormal)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnCollisionStayMethodId)
        {
            float px = contactPoint.x, py = contactPoint.y, pz = contactPoint.z;
            float nx = contactNormal.x, ny = contactNormal.y, nz = contactNormal.z;
            void *args[] = { &otherEntityId, &px, &py, &pz, &nx, &ny, &nz };
            if (!m_ScriptHost->Invoke(m_OnCollisionStayMethodId, args, 7, nullptr))
            {
                LOG_ERROR("[Script Instance] OnCollisionStay invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnCollisionStayMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnCollisionExit(uint64_t otherEntityId, const glm::vec3 &contactPoint, const glm::vec3 &contactNormal)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnCollisionExitMethodId)
        {
            float px = contactPoint.x, py = contactPoint.y, pz = contactPoint.z;
            float nx = contactNormal.x, ny = contactNormal.y, nz = contactNormal.z;
            void *args[] = { &otherEntityId, &px, &py, &pz, &nx, &ny, &nz };
            if (!m_ScriptHost->Invoke(m_OnCollisionExitMethodId, args, 7, nullptr))
            {
                LOG_ERROR("[Script Instance] OnCollisionExit invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnCollisionExitMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnTriggerEnter(uint64_t otherEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnTriggerEnterMethodId)
        {
            void *args[] = { &otherEntityId };
            if (!m_ScriptHost->Invoke(m_OnTriggerEnterMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnTriggerEnter invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnTriggerEnterMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnTriggerStay(uint64_t otherEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnTriggerStayMethodId)
        {
            void *args[] = { &otherEntityId };
            if (!m_ScriptHost->Invoke(m_OnTriggerStayMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnTriggerStay invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnTriggerStayMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnTriggerExit(uint64_t otherEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnTriggerExitMethodId)
        {
            void *args[] = { &otherEntityId };
            if (!m_ScriptHost->Invoke(m_OnTriggerExitMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnTriggerExit invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnTriggerExitMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnTargetSpotted(uint64_t targetEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnTargetSpottedMethodId && m_ScriptHost)
        {
            void *args[] = { &targetEntityId };
            if (!m_ScriptHost->Invoke(m_OnTargetSpottedMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnTargetSpotted invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnTargetSpottedMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnTargetLost(uint64_t targetEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnTargetLostMethodId && m_ScriptHost)
        {
            void *args[] = { &targetEntityId };
            if (!m_ScriptHost->Invoke(m_OnTargetLostMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnTargetLost invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnTargetLostMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnSoundHeard(const glm::vec3 &soundPos, float radius, uint64_t sourceEntityId)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnSoundHeardMethodId && m_ScriptHost)
        {
            float sx = soundPos.x, sy = soundPos.y, sz = soundPos.z;
            void *args[] = { &sx, &sy, &sz, &radius, &sourceEntityId };
            if (!m_ScriptHost->Invoke(m_OnSoundHeardMethodId, args, 5, nullptr))
            {
                LOG_ERROR("[Script Instance] OnSoundHeard invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnSoundHeardMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnAnimNotify(const std::string &notifyName)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnAnimNotifyMethodId && m_ScriptHost)
        {
            uint64_t namePtr = reinterpret_cast<uint64_t>(notifyName.c_str());
            void *args[] = { &namePtr };
            if (!m_ScriptHost->Invoke(m_OnAnimNotifyMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnAnimNotify invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnAnimNotifyMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnAnimNotifyBegin(const std::string &notifyName)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnAnimNotifyBeginMethodId && m_ScriptHost)
        {
            uint64_t namePtr = reinterpret_cast<uint64_t>(notifyName.c_str());
            void *args[] = { &namePtr };
            if (!m_ScriptHost->Invoke(m_OnAnimNotifyBeginMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnAnimNotifyBegin invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnAnimNotifyBeginMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnAnimNotifyTick(const std::string &notifyName, float deltaTime, float normalizedProgress)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnAnimNotifyTickMethodId && m_ScriptHost)
        {
            uint64_t namePtr = reinterpret_cast<uint64_t>(notifyName.c_str());
            void *args[] = { &namePtr, &deltaTime, &normalizedProgress };
            if (!m_ScriptHost->Invoke(m_OnAnimNotifyTickMethodId, args, 3, nullptr))
            {
                LOG_ERROR("[Script Instance] OnAnimNotifyTick invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnAnimNotifyTickMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnAnimNotifyEnd(const std::string &notifyName)
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnAnimNotifyEndMethodId && m_ScriptHost)
        {
            uint64_t namePtr = reinterpret_cast<uint64_t>(notifyName.c_str());
            void *args[] = { &namePtr };
            if (!m_ScriptHost->Invoke(m_OnAnimNotifyEndMethodId, args, 1, nullptr))
            {
                LOG_ERROR("[Script Instance] OnAnimNotifyEnd invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnAnimNotifyEndMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnBodyActivated()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnBodyActivatedMethodId)
        {
            if (!m_ScriptHost->Invoke(m_OnBodyActivatedMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnBodyActivated invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnBodyActivatedMethodId = 0;
            }
        }
    }

	void ScriptInstance::InvokeOnBodyDeactivated()
    {
        IGN_PROFILE_FUNCTION();
        if (m_OnBodyDeactivatedMethodId)
        {
            if (!m_ScriptHost->Invoke(m_OnBodyDeactivatedMethodId, nullptr, 0, nullptr))
            {
                LOG_ERROR("[Script Instance] OnBodyDeactivated invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
                m_OnBodyDeactivatedMethodId = 0;
            }
        }
    }

    void ScriptInstance::InvokeOnNetworkClientJoined(uint32_t clientId, const std::string &clientName)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_OnNetworkClientJoinedMethodId || !m_ScriptHost)
            return;

        uint64_t namePtr = reinterpret_cast<uint64_t>(clientName.c_str());
        void *args[] = { &clientId, &namePtr };
        if (!m_ScriptHost->Invoke(m_OnNetworkClientJoinedMethodId, args, 2, nullptr))
        {
            LOG_ERROR("[Script Instance] OnNetworkClientJoined invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
            m_OnNetworkClientJoinedMethodId = 0;
        }
    }

    void ScriptInstance::InvokeOnNetworkClientLeft(uint32_t clientId, const std::string &clientName)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_OnNetworkClientLeftMethodId || !m_ScriptHost)
            return;

        uint64_t namePtr = reinterpret_cast<uint64_t>(clientName.c_str());
        void *args[] = { &clientId, &namePtr };
        if (!m_ScriptHost->Invoke(m_OnNetworkClientLeftMethodId, args, 2, nullptr))
        {
            LOG_ERROR("[Script Instance] OnNetworkClientLeft invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
            m_OnNetworkClientLeftMethodId = 0;
        }
    }

    void ScriptInstance::InvokeOnNetworkConnected(uint32_t clientId)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_OnNetworkConnectedMethodId || !m_ScriptHost)
            return;

        void *args[] = { &clientId };
        if (!m_ScriptHost->Invoke(m_OnNetworkConnectedMethodId, args, 1, nullptr))
        {
            LOG_ERROR("[Script Instance] OnNetworkConnected invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
            m_OnNetworkConnectedMethodId = 0;
        }
    }

    void ScriptInstance::InvokeOnNetworkDisconnected(uint32_t clientId)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_OnNetworkDisconnectedMethodId || !m_ScriptHost)
            return;

        void *args[] = { &clientId };
        if (!m_ScriptHost->Invoke(m_OnNetworkDisconnectedMethodId, args, 1, nullptr))
        {
            LOG_ERROR("[Script Instance] OnNetworkDisconnected invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
            m_OnNetworkDisconnectedMethodId = 0;
        }
    }

    void ScriptInstance::InvokeOnNetworkInput(uint32_t clientId, float moveX, float moveY, uint16_t buttons, float yaw, float deltaTime)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_OnNetworkInputMethodId || !m_ScriptHost)
            return;

        void *args[] = { &clientId, &moveX, &moveY, &buttons, &yaw, &deltaTime };
        if (!m_ScriptHost->Invoke(m_OnNetworkInputMethodId, args, 6, nullptr))
        {
            LOG_ERROR("[Script Instance] OnNetworkInput invocation failed (instanceId={}, type={})", m_InstanceId, m_ScriptClass->GetFullName());
            m_OnNetworkInputMethodId = 0;
        }
    }

}
