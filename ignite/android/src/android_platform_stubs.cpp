// Copyright (c) 2026 Evangelion Manuhutu
// Pure-C++ Android implementations of Rust FFI (ignite_core) and desktop GameNetworkingSockets stubs.

#include "ignite/core/core.hpp"
#include "ignite/core/core_utils.hpp"
#include "ignite/core/log.hpp"
#include "ignite/core/frame.hpp"
#include "ignite/core/memory.hpp"
#include "ignite/core/project.hpp"
#include "ignite/core/result.hpp"
#include "ignite/core/rust/ffi.hpp"
#include "ignite/asset/asset_types.hpp"
#include "ignite/asset/serial.hpp"
#include "ignite/scene/ecs.hpp"

#include <net/Client.hpp>
#include <net/Server.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    std::atomic<bool> g_EngineInit{ false };
    std::atomic<uint64_t> g_FrameCount{ 0 };
    double g_TotalTime = 0.0;
    float g_DeltaTime = 0.0f;
    std::atomic<bool> g_InFrame{ false };

    std::mutex g_LogMutex;
    LogCallbackFn g_LogCallback = nullptr;

    struct StubAssetEntry
    {
        std::string filepath;
        Ignite_AssetType type = static_cast<Ignite_AssetType>(0);
        Ignite_AssetState state = AssetState_RS_Unloaded;
    };

    std::mutex g_AssetMutex;
    std::unordered_map<uint64_t, StubAssetEntry> g_Registry;
    std::atomic<uint64_t> g_RegistryVersion{ 1 };

    std::mutex g_BufferMutex;
    std::unordered_map<uint64_t, std::vector<uint8_t>> g_Buffers;
    std::atomic<uint64_t> g_NextHandle{ 1 };

    std::mutex g_ScriptMutex;
    MochiSharpTickCallback g_TickCb = nullptr;

    uint64_t NextRandomU64()
    {
        static std::mutex rngMutex;
        static std::mt19937_64 rng([]()
        {
            std::random_device rd;
            return (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
        }());
        std::lock_guard<std::mutex> lock(rngMutex);
        uint64_t v = rng();
        return v == 0 ? 1 : v;
    }

    struct AssetTypeNameEntry
    {
        ignite::AssetType type;
        const char *name;
    };

    constexpr AssetTypeNameEntry kAssetTypeNames[] = {
        { ignite::AssetType::Invalid,              "Invalid" },
        { ignite::AssetType::Metadata,             "Metadata" },
        { ignite::AssetType::Auto,                 "Auto" },
        { ignite::AssetType::Audio,                "Audio" },
        { ignite::AssetType::ScriptableObject,     "ScriptableObject" },
        { ignite::AssetType::AudioMixer,           "AudioMixer" },
        { ignite::AssetType::SoundCue,             "SoundCue" },
        { ignite::AssetType::Model,                "Model" },
        { ignite::AssetType::Project,              "Project" },
        { ignite::AssetType::Texture,              "Texture" },
        { ignite::AssetType::SpriteSheet,          "SpriteSheet" },
        { ignite::AssetType::Shader,               "Shader" },
        { ignite::AssetType::Material,             "Material" },
        { ignite::AssetType::Font,                 "Font" },
        { ignite::AssetType::TextureCube,          "TextureCube" },
        { ignite::AssetType::SkeletalAnimation,    "SkeletalAnimation" },
        { ignite::AssetType::AnimationMontage,     "AnimationMontage" },
        { ignite::AssetType::BlendSpace,           "BlendSpace" },
        { ignite::AssetType::LocomotionController, "LocomotionController" },
        { ignite::AssetType::Environment,          "Environment" },
        { ignite::AssetType::Anim2D,               "Anim2D" },
        { ignite::AssetType::Skeleton,             "Skeleton" },
        { ignite::AssetType::Mesh,                 "Mesh" },
        { ignite::AssetType::StaticMesh,           "StaticMesh" },
        { ignite::AssetType::SkeletalMesh,         "SkeletalMesh" },
        { ignite::AssetType::InputMapping,         "InputMapping" },
        { ignite::AssetType::Scene,                "Scene" },
        { ignite::AssetType::Widget,               "Widget" },
        { ignite::AssetType::AnimatorController,   "AnimatorController" },
        { ignite::AssetType::Material2D,           "Material2D" },
        { ignite::AssetType::Animation2D,          "Animation2D" },
        { ignite::AssetType::AnimatorController2D, "AnimatorController2D" },
        { ignite::AssetType::Prefab,               "Prefab" },
        { ignite::AssetType::Terrain,              "Terrain" },
        { ignite::AssetType::LuaScript,            "LuaScript" },
        { ignite::AssetType::World,                "World" },
        { ignite::AssetType::RmlDocument,          "RmlDocument" },
        { ignite::AssetType::RmlStyleSheet,        "RmlStyleSheet" },
    };
}

extern "C"
{
    const char *Ignite_Rust_Result_To_String(IgniteResult result)
    {
        switch (result)
        {
            case IgniteResult_Ok: return "Ok";
            case IgniteResult_ErrNullPointer: return "ErrNullPointer";
            case IgniteResult_ErrInvalidHandle: return "ErrInvalidHandle";
            case IgniteResult_ErrInvalidParam: return "ErrInvalidParam";
            case IgniteResult_ErrNotFound: return "ErrNotFound";
            case IgniteResult_ErrAlreadyExists: return "ErrAlreadyExists";
            case IgniteResult_ErrOperationFailed: return "ErrOperationFailed";
            case IgniteResult_ErrNotInitialized: return "ErrNotInitialized";
            default: return "ErrUnknown";
        }
    }

    size_t Ignite_Rust_Get_Last_Error(char *out_buf, size_t max_len)
    {
        if (out_buf && max_len > 0)
            out_buf[0] = '\0';
        return 0;
    }

    int32_t Ignite_Rust_Test_Connection(void) { return 1; }
    bool Ignite_Rust_Engine_Init(void) { g_EngineInit = true; return true; }
    bool Ignite_Rust_Engine_Shutdown(void) { g_EngineInit = false; return true; }
    bool Ignite_Rust_Engine_Is_Initialized(void) { return g_EngineInit.load(); }
    uint32_t Ignite_Rust_Engine_Get_Version(void) { return (0u << 22) | (1u << 12) | 0u; }
    uint64_t Ignite_Rust_UUID_New(void) { return NextRandomU64(); }
    uint64_t Ignite_Rust_UUID_From_U64(uint64_t value) { return value; }

    bool Ignite_Rust_String_Ends_With(const char *str, const char *ending)
    {
        if (!str || !ending) return false;
        const size_t sLen = std::strlen(str);
        const size_t eLen = std::strlen(ending);
        return eLen <= sLen && std::memcmp(str + (sLen - eLen), ending, eLen) == 0;
    }

    size_t Ignite_Rust_String_To_Lower(const char *str, char *out_buf, size_t max_len)
    {
        if (!str || !out_buf || max_len == 0) return 0;
        size_t i = 0;
        for (; str[i] != '\0' && i + 1 < max_len; ++i)
            out_buf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(str[i])));
        out_buf[i] = '\0';
        return i;
    }

    size_t Ignite_Rust_String_Trim(const char *str, char *out_buf, size_t max_len)
    {
        if (!str || !out_buf || max_len == 0) return 0;
        const char *begin = str;
        while (*begin && std::isspace(static_cast<unsigned char>(*begin))) ++begin;
        const char *end = begin + std::strlen(begin);
        while (end > begin && std::isspace(static_cast<unsigned char>(end[-1]))) --end;
        const size_t n = std::min(static_cast<size_t>(end - begin), max_len - 1);
        std::memcpy(out_buf, begin, n);
        out_buf[n] = '\0';
        return n;
    }

    uint64_t Ignite_Rust_Hash_Combine(uint64_t seed, uint64_t hash_val)
    {
        return seed ^ (hash_val + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2));
    }

    uint64_t Ignite_Rust_Hash_String(const char *str)
    {
        if (!str) return 0;
        uint64_t h = 14695981039346656037ULL;
        for (const unsigned char *p = reinterpret_cast<const unsigned char *>(str); *p; ++p)
        {
            h ^= *p;
            h *= 1099511628211ULL;
        }
        return h;
    }

    uint64_t Ignite_Rust_Timer_Create(void) { return g_NextHandle.fetch_add(1); }
    bool Ignite_Rust_Timer_Reset(uint64_t) { return true; }
    float Ignite_Rust_Timer_Elapsed_Seconds(uint64_t) { return 0.0f; }
    bool Ignite_Rust_Timer_Destroy(uint64_t) { return true; }
    IgniteResult Ignite_Rust_Signal_Publish(const char *, const uint8_t *, size_t) { return IgniteResult_Ok; }

    IgniteResult Ignite_Rust_Log_Register_Callback(LogCallbackFn callback)
    {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        g_LogCallback = callback;
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Log_Unregister_Callback(void)
    {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        g_LogCallback = nullptr;
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Log(IgniteLogLevel level, const char *message)
    {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        if (g_LogCallback && message)
            g_LogCallback(level, message);
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Engine_Begin_Frame(float delta_time)
    {
        g_DeltaTime = delta_time;
        g_TotalTime += static_cast<double>(delta_time);
        g_FrameCount.fetch_add(1);
        g_InFrame = true;
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Engine_End_Frame(void)
    {
        g_InFrame = false;
        return IgniteResult_Ok;
    }

    uint64_t Ignite_Rust_Get_Frame_Count(void) { return g_FrameCount.load(); }
    double Ignite_Rust_Get_Total_Time(void) { return g_TotalTime; }
    float Ignite_Rust_Get_Delta_Time(void) { return g_DeltaTime; }
    bool Ignite_Rust_Is_In_Frame(void) { return g_InFrame.load(); }
    size_t Ignite_Rust_Get_Pending_Deferred_Count(void) { return 0; }

    IgniteResult Ignite_Rust_Test_Alloc_Buffer(size_t size, uint8_t fill_byte, uint64_t *out_handle, const uint8_t **out_ptr)
    {
        if (!out_handle || !out_ptr)
            return IgniteResult_ErrNullPointer;
        const uint64_t h = g_NextHandle.fetch_add(1);
        std::lock_guard<std::mutex> lock(g_BufferMutex);
        auto &vec = g_Buffers[h];
        vec.assign(size, fill_byte);
        *out_handle = h;
        *out_ptr = vec.data();
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Test_Free_Buffer(uint64_t handle)
    {
        std::lock_guard<std::mutex> lock(g_BufferMutex);
        return g_Buffers.erase(handle) ? IgniteResult_Ok : IgniteResult_ErrInvalidHandle;
    }

    uint64_t Ignite_Rust_Asset_Handle_Create(uint64_t id) { return id == 0 ? NextRandomU64() : id; }
    bool Ignite_Rust_Asset_Handle_Is_Valid(uint64_t handle) { return handle != 0; }

    const char *Ignite_Rust_Asset_Type_To_String(Ignite_AssetType asset_type)
    {
        for (const auto &e : kAssetTypeNames)
        {
            if (e.type == asset_type)
                return e.name;
        }
        return "Invalid";
    }

    Ignite_AssetType Ignite_Rust_Asset_Type_From_String(const char *type_str)
    {
        if (!type_str)
            return ignite::AssetType::Invalid;
        for (const auto &e : kAssetTypeNames)
        {
            if (std::strcmp(e.name, type_str) == 0)
                return e.type;
        }
        return ignite::AssetType::Invalid;
    }

    IgniteResult Ignite_Rust_Asset_Assign_Metadata(uint64_t handle, const char *path, Ignite_AssetType asset_type)
    {
        if (handle == 0 || !path)
            return IgniteResult_ErrNullPointer;
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        auto &entry = g_Registry[handle];
        entry.filepath = path;
        entry.type = asset_type;
        g_RegistryVersion.fetch_add(1);
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Asset_Get_Metadata(uint64_t handle, char *out_path_buf, size_t max_len, Ignite_AssetType *out_type)
    {
        if (handle == 0 || !out_path_buf || !out_type || max_len == 0)
            return IgniteResult_ErrNullPointer;
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        auto it = g_Registry.find(handle);
        if (it == g_Registry.end())
            return IgniteResult_ErrNotFound;
        *out_type = it->second.type;
        const size_t n = std::min(it->second.filepath.size(), max_len - 1);
        std::memcpy(out_path_buf, it->second.filepath.data(), n);
        out_path_buf[n] = '\0';
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Asset_Remove_Metadata(uint64_t handle)
    {
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        if (!g_Registry.erase(handle))
            return IgniteResult_ErrNotFound;
        g_RegistryVersion.fetch_add(1);
        return IgniteResult_Ok;
    }

    uint64_t Ignite_Rust_Asset_Get_Registry_Version(void) { return g_RegistryVersion.load(); }
    size_t Ignite_Rust_Asset_Get_Registry_Count(void) { std::lock_guard<std::mutex> lock(g_AssetMutex); return g_Registry.size(); }

    size_t Ignite_Rust_Asset_Get_Registry_Snapshot(IgniteAssetRegistryEntryFFI *out_entries, size_t max_count)
    {
        if (!out_entries || max_count == 0)
            return 0;
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        size_t i = 0;
        for (const auto &[h, e] : g_Registry)
        {
            if (i >= max_count)
                break;
            out_entries[i].handle = h;
            out_entries[i].asset_type = e.type;
            const size_t n = std::min(e.filepath.size(), sizeof(out_entries[i].filepath) - 1);
            std::memcpy(out_entries[i].filepath, e.filepath.data(), n);
            out_entries[i].filepath[n] = '\0';
            ++i;
        }
        return i;
    }

    IgniteResult Ignite_Rust_Asset_Request_Import(uint64_t) { return IgniteResult_Ok; }
    size_t Ignite_Rust_Asset_Poll_Import_Requests(uint64_t *, size_t) { return 0; }
    IgniteResult Ignite_Rust_Asset_Mark_Ready(uint64_t handle) { return Ignite_Rust_Asset_Set_State(handle, AssetState_RS_Ready); }

    Ignite_AssetState Ignite_Rust_Asset_Get_State(uint64_t handle)
    {
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        auto it = g_Registry.find(handle);
        return it == g_Registry.end() ? AssetState_RS_Unloaded : it->second.state;
    }

    IgniteResult Ignite_Rust_Asset_Set_State(uint64_t handle, Ignite_AssetState state)
    {
        std::lock_guard<std::mutex> lock(g_AssetMutex);
        auto it = g_Registry.find(handle);
        if (it == g_Registry.end())
            return IgniteResult_ErrNotFound;
        it->second.state = state;
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Serialize_Metadata_Yaml(uint64_t, const char *, Ignite_AssetType, char *, size_t) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Deserialize_Metadata_Yaml(const char *, char *, size_t, Ignite_AssetType *) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Serialize_Metadata_Binary(uint64_t, const char *, Ignite_AssetType, uint64_t *, const uint8_t **, size_t *) { return IgniteResult_ErrOperationFailed; }
    size_t Ignite_Rust_Load_Asset_Registry_File(const char *) { return 0; }
    uint64_t Ignite_Rust_Scene_Load_File(const char *) { return 0; }
    uint32_t Ignite_Rust_Scene_Get_Version(uint64_t) { return 0; }
    size_t Ignite_Rust_Scene_Get_Entity_Count(uint64_t) { return 0; }
    IgniteResult Ignite_Rust_Scene_Save_File(uint64_t, const char *) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Scene_Deserialize_Hierarchy_Json(const char *, char *, size_t) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Scene_Release(uint64_t) { return IgniteResult_Ok; }
    uint64_t Ignite_Rust_Project_File_Load(const char *) { return 0; }
    IgniteResult Ignite_Rust_Project_File_Save(uint64_t, const char *) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Project_File_Get_Name(uint64_t, char *, size_t) { return IgniteResult_ErrNotFound; }
    uint16_t Ignite_Rust_Project_File_Get_Server_Port(uint64_t) { return 0; }
    uint16_t Ignite_Rust_Project_File_Get_Server_Tick_Rate(uint64_t) { return 0; }
    IgniteResult Ignite_Rust_Project_File_Release(uint64_t) { return IgniteResult_Ok; }

    uint64_t Ignite_Rust_Project_Create(const char *, const char *) { return g_NextHandle.fetch_add(1); }
    IgniteResult Ignite_Rust_Project_Destroy(uint64_t) { return IgniteResult_Ok; }
    IgniteResult Ignite_Rust_Project_Get_Name(uint64_t, char *out_buf, size_t max_len) { if (out_buf && max_len) out_buf[0] = '\0'; return IgniteResult_Ok; }
    IgniteResult Ignite_Rust_Project_Get_Asset_Directory(uint64_t, char *out_buf, size_t max_len) { if (out_buf && max_len) out_buf[0] = '\0'; return IgniteResult_Ok; }

    IgniteResult Ignite_Rust_Script_Register_Tick_Callback(MochiSharpTickCallback cb)
    {
        std::lock_guard<std::mutex> lock(g_ScriptMutex);
        g_TickCb = cb;
        return IgniteResult_Ok;
    }

    IgniteResult Ignite_Rust_Script_Unregister_Tick_Callback(void)
    {
        std::lock_guard<std::mutex> lock(g_ScriptMutex);
        g_TickCb = nullptr;
        return IgniteResult_Ok;
    }

    bool Ignite_Rust_Script_Trigger_Tick(float delta_time)
    {
        std::lock_guard<std::mutex> lock(g_ScriptMutex);
        if (!g_TickCb)
            return false;
        g_TickCb(delta_time);
        return true;
    }

    uint64_t Ignite_Rust_Scene_Create(const char *) { return g_NextHandle.fetch_add(1); }
    IgniteResult Ignite_Rust_Scene_Destroy(uint64_t) { return IgniteResult_Ok; }
    uint64_t Ignite_Rust_Scene_Create_Entity(uint64_t, const char *) { return g_NextHandle.fetch_add(1); }
    IgniteResult Ignite_Rust_Scene_Destroy_Entity(uint64_t, uint64_t) { return IgniteResult_Ok; }
    IgniteResult Ignite_Rust_Entity_Get_Name(uint64_t, uint64_t, char *out_buf, size_t max_len) { if (out_buf && max_len) out_buf[0] = '\0'; return IgniteResult_Ok; }
    IgniteResult Ignite_Rust_Entity_Set_Transform(uint64_t, uint64_t, const float *, const float *, const float *) { return IgniteResult_Ok; }
    IgniteResult Ignite_Rust_Entity_Get_Transform(uint64_t, uint64_t, float *, float *, float *) { return IgniteResult_Ok; }
}

// Lightweight Android stubs for Ignite-Server ignite::net::Client & Server (when GameNetworkingSockets is not built for Android)
namespace ignite::net
{
    Client::~Client() = default;
    void Client::ConnectToServer(const std::string &) { m_ConnectionStatus = ConnectionStatus::FailedToConnect; m_ConnectionDebugMessage = "Networking transport disabled on Android"; }
    void Client::Disconnect() { m_Running = false; m_ConnectionStatus = ConnectionStatus::Disconnected; }
    size_t Client::PumpEvents() { return 0; }
    void Client::SetDataReceivedCallback(const DataReceivedCallback &func) { m_DataReceivedCallback = func; }
    void Client::SetServerConnectedCallback(const ServerConnectedCallback &func) { m_ServerConnectedCallback = func; }
    void Client::SetServerDisconnectedCallback(const ServerDisconnectedCallback &func) { m_ServerDisconnectedCallback = func; }
    void Client::SendBuffer(Buffer, bool) {}
    void Client::SendString(const std::string &, bool) {}
    bool Client::GetRealTimeStatus(SteamNetConnectionRealTimeStatus_t *) const { return false; }

    Server::Server(int port) : m_Port(port) {}
    Server::~Server() = default;
    void Server::Start() { m_Running = false; }
    void Server::Stop() { m_Running = false; }
    size_t Server::PumpEvents() { return 0; }
    void Server::SetDataReceivedCallback(const DataReceivedCallback &func) { m_DataReceivedCallback = func; }
    void Server::SetClientConnectedCallback(const ClientConnectedCallback &func) { m_ClientConnectedCallback = func; }
    void Server::SetClientDisconnectedCallback(const ClientDisconnectedCallback &func) { m_ClientDisconnectedCallback = func; }
    void Server::SendBufferToClient(ClientID, Buffer, bool) {}
    void Server::SendStringToClient(ClientID, const std::string &, bool) {}
    void Server::SendBufferToAllClients(Buffer, ClientID, bool) {}
    void Server::SendStringToClient(const std::string &, ClientID, bool) {}
    void Server::KickClient(ClientID) {}
    bool Server::GetClientRealTimeStatus(ClientID, SteamNetConnectionRealTimeStatus_t *) const { return false; }
}
