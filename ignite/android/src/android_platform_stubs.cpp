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


    IgniteResult Ignite_Rust_Serialize_Metadata_Yaml(uint64_t, const char *, Ignite_AssetType, char *, size_t) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Deserialize_Metadata_Yaml(const char *, char *, size_t, Ignite_AssetType *) { return IgniteResult_ErrOperationFailed; }
    IgniteResult Ignite_Rust_Serialize_Metadata_Binary(uint64_t, const char *, Ignite_AssetType, uint64_t *, const uint8_t **, size_t *) { return IgniteResult_ErrOperationFailed; }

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
