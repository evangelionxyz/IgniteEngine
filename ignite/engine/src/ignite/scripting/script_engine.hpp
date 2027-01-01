// Copyright (c) 2026 Evangelion Manuhutu

#ifndef IGN_SCRIPT_ENGINE_HPP
#define IGN_SCRIPT_ENGINE_HPP

#include "ignite/scene/scene.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/asset/asset_importer.hpp"

#include "script_instance.hpp"
#include "scriptable_object.hpp"
#include "script_host.hpp"
#include "FileWatch.hpp"

#include "ignite/core/base.hpp"
#include <string>
#include <unordered_map>

namespace ignite
{
    using ScriptClassMap = std::unordered_map<std::string, Ref<ScriptClass>>;

    class IGN_API ScriptEngine
    {
    public:
        explicit ScriptEngine(Project *project);
        ~ScriptEngine();

        static bool LoadCoreAssembly(const std::filesystem::path &filepath);
        static bool LoadAppAssembly(const std::filesystem::path &filepath);

        static bool ReloadAssembly();
        static bool IsHotReloadPending();
        static void HotReloadAssembly();

        static void SetSceneContext(Scene *scene);
        static void ClearSceneContext();
        static void PumpTimers();
        static void PumpEnhancedInput();
        static void PumpUIDataModelEvents();

        // Entity script
        static bool IsEntityClassExists(const std::string &fullClassName);
        static std::string ResolveClassNameFromScriptAsset(AssetHandle scriptHandle);
        static AssetHandle FindScriptAssetHandleForClass(const std::string &className);
        static Ref<ScriptInstance> OnCreateEntityInstance(ScriptInstanceID instanceId, const std::string &className, bool invokeOnCreate = true);
        static void OnDestroyEntityInstance(ScriptInstanceID instanceId);

        static Ref<ScriptClass> GetEntityClassByName(const std::string &name);
        static const ScriptClassMap &GetEntityClasses();
        static Ref<ScriptInstance> GetEntityScriptInstance(ScriptInstanceID instanceId);
        static const std::vector<std::string> &GetEntityScriptClassStorage();

        // Network callbacks dispatched to active managed entity script instances
        static void InvokeNetworkEvent(const char *callbackName, uint32_t clientId, const std::string &clientName = {});
        static void InvokeNetworkInput(UUID entityId, uint32_t clientId, float moveX, float moveY, uint16_t buttons, float yaw, float deltaTime);

        // Scriptable Object script
        static bool IsScriptableObjectClassExists(const std::string &fullClassName);
        static Ref<ScriptClass> GetScriptableObjectClassByName(const std::string &name);
        static const ScriptClassMap &GetScriptableObjectClasses();
        static const std::vector<std::string> &GetScriptableObjectClassStorage();

        // Returns all menu entries gathered from [CreateAssetMenu] attributes
        static const std::vector<ScriptableObjectMenuEntry> &GetScriptableObjectMenuEntries();
        static void RefreshScriptableObjectMenuEntries();

        static bool IsReady();

        static Scene *GetSceneContext();
        static ScriptHost *GetScriptHost();

        static ScriptEngine *GetInstance();

    private:
        static FileStatus EnsureAppAssembly(bool waitForBuild = false);

        static void InitHostFxr();
        static void ShutdownHostFxr();
        static void OnAppAssemblyFileSystemEvent(const std::string &path, const filewatch::Event eventType);

        static void LoadAppAssemblyClasses();
        static void LoadAppClasses(const std::string &classFullName, ScriptClassMap &outClasses);
        static void RefreshScriptableObjectInstances();
        static void CaptureAllInstanceFieldValues();

        friend class ScriptClass;
    };

    namespace Utils
    {
        inline const char *ScriptFieldTypeToString(ScriptFieldType type)
        {
            switch (type)
            {
                case ScriptFieldType::Invalid:      return "Invalid";
                case ScriptFieldType::String:       return "String";
                case ScriptFieldType::Float:        return "Float";
                case ScriptFieldType::Double:       return "Double";
                case ScriptFieldType::Bool:         return "Boolean";
                case ScriptFieldType::Char:         return "Char";
                case ScriptFieldType::Byte:         return "Byte";
                case ScriptFieldType::SByte:        return "SByte";
                case ScriptFieldType::Short:        return "Short";
                case ScriptFieldType::UShort:       return "UShort";
                case ScriptFieldType::Int:          return "Int";
                case ScriptFieldType::UInt:         return "UInt";
                case ScriptFieldType::Long:         return "Long";
                case ScriptFieldType::ULong:        return "ULong";
                case ScriptFieldType::Vector2:      return "Vec2";
                case ScriptFieldType::Vector3:      return "Vec3";
                case ScriptFieldType::Vector4:      return "Vec4";
                case ScriptFieldType::Quat:         return "Quat";
                case ScriptFieldType::Color:        return "Color";
                case ScriptFieldType::Enum:         return "Enum";
                case ScriptFieldType::Asset:        return "Asset";
                case ScriptFieldType::Entity:       return "Entity";
                case ScriptFieldType::List_Bool:    return "List<Boolean>";
                case ScriptFieldType::List_Char:    return "List<Char>";
                case ScriptFieldType::List_String:  return "List<String>";
                case ScriptFieldType::List_Byte:    return "List<Byte>";
                case ScriptFieldType::List_SByte:   return "List<SByte>";
                case ScriptFieldType::List_Short:   return "List<Short>";
                case ScriptFieldType::List_UShort:  return "List<UShort>";
                case ScriptFieldType::List_Int:     return "List<Int>";
                case ScriptFieldType::List_UInt:    return "List<UInt>";
                case ScriptFieldType::List_Long:    return "List<Long>";
                case ScriptFieldType::List_ULong:   return "List<ULong>";
                case ScriptFieldType::List_Float:   return "List<Float>";
                case ScriptFieldType::List_Double:  return "List<Double>";
                case ScriptFieldType::List_Vector2: return "List<Vec2>";
                case ScriptFieldType::List_Vector3: return "List<Vec3>";
                case ScriptFieldType::List_Vector4: return "List<Vec4>";
                case ScriptFieldType::List_Quat:    return "List<Quat>";
                case ScriptFieldType::List_Color:   return "List<Color>";
                case ScriptFieldType::List_Entity:  return "List<Entity>";
                case ScriptFieldType::List_Asset:   return "List<Asset>";
            }

            LOG_ASSERT(false, "Invalid Script Field Type!");
            return "Invalid";
        }

        inline ScriptFieldType ScriptFieldTypeFromString(std::string_view type)
        {
            if (type == "Invalid")       return ScriptFieldType::Invalid;
            if (type == "String")         return ScriptFieldType::String;
            if (type == "Float")          return ScriptFieldType::Float;
            if (type == "Double")         return ScriptFieldType::Double;
            if (type == "Boolean")        return ScriptFieldType::Bool;
            if (type == "Char")           return ScriptFieldType::Char;
            if (type == "Byte")           return ScriptFieldType::Byte;
            if (type == "SByte")          return ScriptFieldType::SByte;
            if (type == "Short")          return ScriptFieldType::Short;
            if (type == "UShort")         return ScriptFieldType::UShort;
            if (type == "Int")            return ScriptFieldType::Int;
            if (type == "UInt")           return ScriptFieldType::UInt;
            if (type == "Long")           return ScriptFieldType::Long;
            if (type == "ULong")          return ScriptFieldType::ULong;
            if (type == "Vec2")           return ScriptFieldType::Vector2;
            if (type == "Vec3")           return ScriptFieldType::Vector3;
            if (type == "Vec4")           return ScriptFieldType::Vector4;
            if (type == "Quat")           return ScriptFieldType::Quat;
            if (type == "Color")          return ScriptFieldType::Color;
            if (type == "Enum")           return ScriptFieldType::Enum;
            if (type == "Asset")          return ScriptFieldType::Asset;
            if (type == "Entity")         return ScriptFieldType::Entity;
            if (type == "List<Boolean>")  return ScriptFieldType::List_Bool;
            if (type == "List<Char>")     return ScriptFieldType::List_Char;
            if (type == "List<String>")   return ScriptFieldType::List_String;
            if (type == "List<Byte>")     return ScriptFieldType::List_Byte;
            if (type == "List<SByte>")    return ScriptFieldType::List_SByte;
            if (type == "List<Short>")    return ScriptFieldType::List_Short;
            if (type == "List<UShort>")   return ScriptFieldType::List_UShort;
            if (type == "List<Int>")      return ScriptFieldType::List_Int;
            if (type == "List<UInt>")     return ScriptFieldType::List_UInt;
            if (type == "List<Long>")     return ScriptFieldType::List_Long;
            if (type == "List<ULong>")    return ScriptFieldType::List_ULong;
            if (type == "List<Float>")    return ScriptFieldType::List_Float;
            if (type == "List<Double>")   return ScriptFieldType::List_Double;
            if (type == "List<Vec2>")     return ScriptFieldType::List_Vector2;
            if (type == "List<Vec3>")     return ScriptFieldType::List_Vector3;
            if (type == "List<Vec4>")     return ScriptFieldType::List_Vector4;
            if (type == "List<Quat>")     return ScriptFieldType::List_Quat;
            if (type == "List<Color>")    return ScriptFieldType::List_Color;
            if (type == "List<Entity>")   return ScriptFieldType::List_Entity;
            if (type == "List<Asset>")    return ScriptFieldType::List_Asset;

            return ScriptFieldType::Invalid;
        }
    }
}

#endif
