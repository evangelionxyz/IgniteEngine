// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "shader.hpp"
#include "renderer.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/file_watcher.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"

#include <cctype>
#include <mutex>
#ifdef PLATFORM_WINDOWS
#include <objbase.h>
#endif

namespace ignite
{
    Ref<umbra::DXCInstance> Shader::s_DXCInstance = nullptr;
    ShaderMap Shader::s_ShaderCache;
    static std::mutex s_ShaderCompileMutex;

    namespace
    {
        static std::string GetShaderCacheDirectory()
        {
            return "resources/shaders/bin/";
        }

        static void CreateShaderCachedDirectoryIfNeeded()
        {
            static std::string cachedDirectory = GetShaderCacheDirectory();
            if (!std::filesystem::exists(cachedDirectory))
                std::filesystem::create_directories(cachedDirectory);
        }

        static void ShaderDebugLog(UMBRA_LogType type, const char *message, void *userData)
        {
            (void)userData;
            switch (type)
            {
                default:
                case UMBRA_LOG_TYPE_INFO: LOG_TRACE("[Shader]\t{}", message); break;
                case UMBRA_LOG_TYPE_WARNING: LOG_WARN("[Shader]\t{}", message); break;
                case UMBRA_LOG_TYPE_ERROR: LOG_ERROR("[Shader]\t{}", message); break;
                case UMBRA_LOG_TYPE_CRITICAL: LOG_ASSERT(false, "[Shader]\t{}", message); break;
            }
        }

        static const char *GetShaderExtension(nri::GraphicsAPI api)
        {
            switch (api)
            {
                case nri::GraphicsAPI::D3D12: return ".dxil";
                case nri::GraphicsAPI::VK: return ".spirv";
                default: break;
            }

            LOG_ASSERT(false, "[Shader] Unreachable, Invalid Graphics API");
            return "[Shader] Unreachable, Invalid Graphics API";
        }
    }

    void Shader::InitShaderData()
    {
#ifndef IGN_PLATFORM_ANDROID
        umbra::ShaderCompiler::SetLogCallback(ShaderDebugLog, nullptr);
#endif
        Shader::s_ShaderCache.clear();
    }

    void Shader::ShutdownShaderData()
    {
        Shader::s_ShaderCache.clear();
#ifndef IGN_PLATFORM_ANDROID
        umbra::ShaderCompiler::ClearLogCallback();
#endif
    }

    Shader::Shader(const std::filesystem::path &filepath, UMBRA_ShaderType shaderType, bool recompile, const char *entryName)
        : m_Type(shaderType), m_EntryName(entryName ? entryName : "main"), m_Filepath(filepath)
    {
        CreateShaderCachedDirectoryIfNeeded();

        m_Name = filepath.stem().string();
        m_Stage = GetNRIStageBits(m_Type);

        // Compile shader source
        m_Bytecode = CompileOrGetShader(m_Filepath, m_Type, recompile, m_EntryName.c_str());
        LOG_ASSERT(m_Bytecode.data() && !m_Bytecode.empty(), "[Shader] Blob data is not valid {}", m_Filepath);

        if (!m_Bytecode.empty())
        {
            LOG_WARN("[Shader] Reflection for '{}': ", m_Filepath.generic_string());
            m_ReflectionInfo = Reflect(m_Type, m_Bytecode, m_SemanticNames, m_VertexAttributes, m_VertexStreams, m_VertexStride);
        }

        // Hot reload: recompile when the source file changes on disk.
        // FileWatcher invokes this on the main thread from FileWatcher::Update().
        m_FileWatchToken = FileWatcher::WatchFile(m_Filepath, [this](const FileChangeEvent &event)
        {
            if (event.type == FileChangeType::Removed)
                return;

            LOG_INFO("[Shader] Source changed, recompiling '{}'", event.path.generic_string());
            Recompile();
        });
    }

    Shader::~Shader()
    {
        FileWatcher::Unwatch(m_FileWatchToken);
    }

    bool Shader::Recompile()
    {
        // Compile shader source. A failed compile (e.g. a syntax error while editing) must not
        // crash or drop the working shader, so only log and keep the previous bytecode.
        std::vector<uint8_t> shaderCode = CompileOrGetShader(m_Filepath, m_Type, true, m_EntryName.c_str());
        if (shaderCode.empty())
        {
            LOG_ERROR("[Shader] Recompile failed, keeping previous shader: {}", m_Filepath.generic_string());
            return false;
        }

        m_Bytecode = std::move(shaderCode);
        LOG_WARN("[Shader] Reflection for '{}': ", m_Filepath.generic_string());
        m_ReflectionInfo = Reflect(m_Type, m_Bytecode, m_SemanticNames, m_VertexAttributes, m_VertexStreams, m_VertexStride);

        NotifyChange();

        // Notify only the objects that depend on this specific shader (e.g. its PSOs).
        // Copy so listeners can add/remove listeners while being notified.
        const auto listeners = m_ReloadListeners;
        for (const auto &[token, callback] : listeners)
        {
            if (callback)
                callback(*this);
        }

        return true;
    }

    ShaderReloadToken Shader::AddReloadListener(ShaderReloadCallback callback)
    {
        if (!callback)
            return 0;

        const ShaderReloadToken token = ++m_LastReloadToken;
        m_ReloadListeners.emplace_back(token, std::move(callback));
        return token;
    }

    void Shader::RemoveReloadListener(ShaderReloadToken token)
    {
        std::erase_if(m_ReloadListeners, [token](const auto &entry) { return entry.first == token; });
    }

    std::vector<uint8_t> Shader::CompileOrGetShader(const std::filesystem::path &filepath, UMBRA_ShaderType shaderType, bool recompile, const char *entryName)
    {
        std::error_code fsEc;
        const nri::GraphicsAPI api = DeviceManager::GetInstance()->GetGraphicsAPI();
        const std::filesystem::path cacheDir = filepath.parent_path() / "bin";
        const std::filesystem::path cacheFilepath = cacheDir / filepath.filename().replace_extension(GetShaderExtension(api));

        const bool sourceExists = std::filesystem::exists(filepath, fsEc);
        const bool cacheExists = std::filesystem::exists(cacheFilepath, fsEc);

        auto readCachedBytecode = [&]() -> std::vector<uint8_t>
        {
            if (cacheExists)
            {
                std::ifstream file(cacheFilepath, std::ios::binary);
                if (file.is_open())
                {
                    file.seekg(0, std::ios::end);
                    const std::streampos endPos = file.tellg();
                    if (endPos > 0)
                    {
                        const size_t fileSize = static_cast<size_t>(endPos);
                        file.seekg(0, std::ios::beg);
                        std::vector<uint8_t> code(fileSize);
                        file.read(reinterpret_cast<char *>(code.data()), static_cast<std::streamsize>(fileSize));
                        return code;
                    }
                }
            }
            std::vector<uint8_t> vfsCode;
            if (vfs::VfsReadFileBytes(cacheFilepath, vfsCode))
                return vfsCode;
            return {};
        };

#ifdef IGN_PLATFORM_ANDROID
        (void)shaderType;
        (void)recompile;
        (void)entryName;
        if (cacheExists || vfs::VfsFileExists(cacheFilepath))
            return readCachedBytecode();
        LOG_ERROR("[Shader] Pre-compiled shader missing on Android: '{}'", cacheFilepath.generic_string());
        return {};
#else
        // In packed builds (.ignpak), HLSL source files may be omitted while pre-compiled .spirv is bundled.
        if (!sourceExists)
        {
            if (cacheExists || vfs::VfsFileExists(cacheFilepath))
                return readCachedBytecode();
            LOG_ASSERT(false, "[Shader] Neither source '{}' nor cached bytecode '{}' exists!",
                filepath.generic_string().c_str(), cacheFilepath.generic_string().c_str());
            return {};
        }

        umbra::CompilerOptions options = {};
        options.compilerType = UMBRA_SHADER_COMPILER_TYPE_DXC;
#ifdef PLATFORM_WINDOWS
        options.platformType = api == nri::GraphicsAPI::D3D12 ? UMBRA_SHADER_PLATFORM_TYPE_DXIL : UMBRA_SHADER_PLATFORM_TYPE_SPIRV;
#elif PLATFORM_LINUX
        options.platformType = UMBRA_SHADER_PLATFORM_TYPE_SPIRV;
#endif
        options.filepath = filepath.generic_string();
        options.outputFilepath = cacheDir.generic_string();
        options.shaderDesc.entryPoint = entryName;
        options.shaderDesc.shaderModel = "6_6";
        options.shaderDesc.vulkanVersion = "1.3";
        options.shaderDesc.shaderType = shaderType;
        options.shaderDesc.optLevel = UMBRA_OPT_LEVEL_3;
        options.tRegShift = 0;   // Matches DeviceCreationVKDesc::vkBindingOffsets.tRegister
        options.sRegShift = 128; // Matches DeviceCreationVKDesc::vkBindingOffsets.sRegister
        options.bRegShift = 256; // Matches DeviceCreationVKDesc::vkBindingOffsets.bRegister
        options.uRegShift = 384; // Matches DeviceCreationVKDesc::vkBindingOffsets.uRegister

        options.AddCompilerOptions("-Zpc"); // Force column-major matrix packing matching GLM

        if (api == nri::GraphicsAPI::VK)
        {
            options.defines = { "SPIRV", "TARGET_VULKAN" };
            options.AddCompilerOptions("-fvk-bind-resource-heap");
            options.AddCompilerOptions("0"); // binding index
            options.AddCompilerOptions("2"); // set index (space2)
        }

        if (DeviceManager *dm = DeviceManager::GetInstance(); dm && dm->IsShaderFloat16Supported())
        {
            options.AddCompilerOptions("-enable-16bit-types");
            options.defines.emplace_back("IGN_HAS_FP16=1");
        }

        if (DeviceManager *dm = DeviceManager::GetInstance(); dm && dm->IsStorageImageExtendedFormatsSupported())
        {
            options.defines.emplace_back("IGN_HAS_EXT_STORAGE_FORMATS=1");
        }

        if (DeviceManager *dm = DeviceManager::GetInstance(); dm && dm->IsRayQuerySupported() && dm->HasRayTracingInterface())
        {
            options.defines.emplace_back("IGN_HAS_RAY_QUERY=1");
        }

        bool cacheValid = !recompile && cacheExists;
        if (cacheValid)
        {
            std::error_code ec;
            const auto cacheTime = std::filesystem::last_write_time(cacheFilepath, ec);
            const auto srcTime = std::filesystem::last_write_time(filepath, ec);
            if (ec || srcTime > cacheTime)
            {
                cacheValid = false;
            }
            else
            {
                const std::filesystem::path includeDir = filepath.parent_path() / "include";
                if (std::filesystem::exists(includeDir, ec))
                {
                    for (const auto &entry : std::filesystem::recursive_directory_iterator(includeDir, ec))
                    {
                        if (entry.is_regular_file(ec) && entry.last_write_time(ec) > cacheTime)
                        {
                            cacheValid = false;
                            break;
                        }
                    }
                }
            }
        }

        if (cacheValid)
        {
            return readCachedBytecode();
        }

        std::lock_guard<std::mutex> lock(s_ShaderCompileMutex);
        return umbra::ShaderCompiler::CompileDXC(GetDXCInstance(), options);
#endif
    }

    void Shader::PrecompileAllShaders(
        const std::function<void(size_t completed, size_t total, const std::string &shaderName)> &progressCb)
    {
#ifdef IGN_PLATFORM_ANDROID
        (void)progressCb;
        return;
#else
        std::error_code ec;
        const std::filesystem::path shaderDir = "resources/shaders";
        if (!std::filesystem::exists(shaderDir, ec) || !std::filesystem::is_directory(shaderDir, ec))
            return;

        DeviceManager *dm = DeviceManager::GetInstance();
        if (!dm)
            return;

        const nri::GraphicsAPI api = dm->GetGraphicsAPI();
        const bool rayQueryOk = dm->IsRayQuerySupported() && dm->HasRayTracingInterface();
        const char *ext = GetShaderExtension(api);
        const std::filesystem::path cacheDir = shaderDir / "bin";

        // Compute newest timestamp inside resources/shaders/include once.
        std::filesystem::file_time_type newestInclude{};
        bool hasIncludeTime = false;
        const std::filesystem::path includeDir = shaderDir / "include";
        if (std::filesystem::exists(includeDir, ec))
        {
            for (const auto &entry : std::filesystem::recursive_directory_iterator(includeDir, ec))
            {
                if (ec) { ec.clear(); continue; }
                if (!entry.is_regular_file(ec)) continue;
                const auto t = entry.last_write_time(ec);
                if (!ec && (!hasIncludeTime || t > newestInclude))
                {
                    newestInclude = t;
                    hasIncludeTime = true;
                }
                ec.clear();
            }
        }

        struct PendingShader
        {
            std::filesystem::path path;
            UMBRA_ShaderType type;
            std::string name;
        };
        std::vector<PendingShader> stale;

        for (const auto &entry : std::filesystem::directory_iterator(shaderDir, ec))
        {
            if (ec) { ec.clear(); continue; }
            if (!entry.is_regular_file(ec)) continue;
            if (entry.file_size(ec) == 0 || ec) { ec.clear(); continue; } // skip empty placeholder shader files (e.g. ssao.vertex.hlsl)

            const std::filesystem::path path = entry.path();
            const std::string fname = path.filename().string();
            if (fname.rfind("nuklear.", 0) == 0 || fname.rfind("imgui.", 0) == 0)
                continue;

            UMBRA_ShaderType type = UMBRA_SHADER_TYPE_VERTEX;
            if (fname.size() > 12 && fname.compare(fname.size() - 12, 12, ".vertex.hlsl") == 0)
                type = UMBRA_SHADER_TYPE_VERTEX;
            else if (fname.size() > 11 && fname.compare(fname.size() - 11, 11, ".pixel.hlsl") == 0)
                type = UMBRA_SHADER_TYPE_PIXEL;
            else if (fname.size() > 13 && fname.compare(fname.size() - 13, 13, ".compute.hlsl") == 0)
            {
                type = UMBRA_SHADER_TYPE_COMPUTE;
                if (!rayQueryOk && fname.find("_rt.compute.hlsl") != std::string::npos)
                    continue;
            }
            else if (fname.size() > 14 && fname.compare(fname.size() - 14, 14, ".geometry.hlsl") == 0)
                type = UMBRA_SHADER_TYPE_GEOMETRY;
            else
                continue;

            const std::filesystem::path cachePath = cacheDir / path.filename().replace_extension(ext);
            bool cacheValid = std::filesystem::exists(cachePath, ec) && !ec;
            ec.clear();
            if (cacheValid)
            {
                const auto cacheTime = std::filesystem::last_write_time(cachePath, ec);
                const auto srcTime = std::filesystem::last_write_time(path, ec);
                if (ec || srcTime > cacheTime || (hasIncludeTime && newestInclude > cacheTime))
                    cacheValid = false;
                ec.clear();
            }
            if (!cacheValid)
            {
                stale.push_back({ path, type, path.stem().string() });
            }
        }

        if (stale.empty())
            return;

        CreateShaderCachedDirectoryIfNeeded();

#ifdef PLATFORM_WINDOWS
        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool didInitCom = (comHr == S_OK || comHr == S_FALSE);
#endif
        const size_t total = stale.size();
        for (size_t i = 0; i < total; ++i)
        {
            if (progressCb)
                progressCb(i, total, stale[i].name);

            try
            {
                const auto code = CompileOrGetShader(stale[i].path, stale[i].type, false, "main");
                if (code.empty())
                {
                    LOG_WARN("[Shader] Precompile skipped/failed for '{}'", stale[i].path.generic_string());
                }
            }
            catch (const std::exception &e)
            {
                LOG_WARN("[Shader] Precompile exception for '{}': {}", stale[i].path.generic_string(), e.what());
            }
            catch (...)
            {
                LOG_WARN("[Shader] Precompile unknown exception for '{}'", stale[i].path.generic_string());
            }
        }

        if (progressCb)
            progressCb(total, total, "Done");

#ifdef PLATFORM_WINDOWS
        if (didInitCom)
            CoUninitialize();
#endif
#endif
    }

    umbra::ShaderReflectionInfo Shader::Reflect(
        UMBRA_ShaderType shaderType,
        const std::vector<uint8_t> &shaderCode,
        std::vector<std::string> &outSemanticNames,
        std::vector<nri::VertexAttributeDesc> &outVertexAttributes,
        std::vector<nri::VertexStreamDesc> &outVertexStreams,
        uint32_t &outVertexStride)
    {
        if (shaderCode.size() % sizeof(uint32_t) != 0)
        {
            throw std::runtime_error("Shader blob size is not aligned to 4 bytes");
        }

        umbra::ShaderReflectionInfo reflectInfo;

#ifdef IGN_PLATFORM_ANDROID
        if (shaderType == UMBRA_SHADER_TYPE_VERTEX && shaderCode.size() >= 20)
        {
            reflectInfo.shaderType = shaderType;
            const uint32_t *words = reinterpret_cast<const uint32_t *>(shaderCode.data());
            const size_t wordCount = shaderCode.size() / sizeof(uint32_t);
            if (words[0] == 0x07230203u)
            {
                struct SpirvType { uint32_t op = 0; uint32_t width = 0; uint32_t signedness = 0; uint32_t elemType = 0; uint32_t count = 1; };
                struct SpirvVar { uint32_t ptrType = 0; uint32_t storageClass = 0; };
                std::unordered_map<uint32_t, std::string> names;
                std::unordered_map<uint32_t, uint32_t> locations;
                std::unordered_set<uint32_t> builtIns;
                std::unordered_map<uint32_t, SpirvType> types;
                std::unordered_map<uint32_t, SpirvVar> vars;

                for (size_t i = 5; i < wordCount; )
                {
                    const uint32_t wc = words[i] >> 16;
                    const uint32_t op = words[i] & 0xFFFFu;
                    if (wc == 0 || i + wc > wordCount) break;
                    if (op == 5 && wc >= 3) // OpName
                    {
                        std::string n(reinterpret_cast<const char *>(&words[i + 2]));
                        if (n.starts_with("in.var.")) n.erase(0, 7);
                        names[words[i + 1]] = std::move(n);
                    }
                    else if (op == 71 && wc >= 3) // OpDecorate
                    {
                        if (words[i + 2] == 30 && wc >= 4) locations[words[i + 1]] = words[i + 3]; // Location
                        else if (words[i + 2] == 11) builtIns.insert(words[i + 1]); // BuiltIn
                    }
                    else if (op == 21 && wc >= 4) // OpTypeInt
                        types[words[i + 1]] = { op, words[i + 2], words[i + 3], 0, 1 };
                    else if (op == 22 && wc >= 3) // OpTypeFloat
                        types[words[i + 1]] = { op, words[i + 2], 0, 0, 1 };
                    else if (op == 23 && wc >= 4) // OpTypeVector
                        types[words[i + 1]] = { op, 0, 0, words[i + 2], words[i + 3] };
                    else if (op == 32 && wc >= 4) // OpTypePointer
                        types[words[i + 1]] = { op, 0, words[i + 2], words[i + 3], 1 };
                    else if (op == 59 && wc >= 4) // OpVariable
                        vars[words[i + 2]] = { words[i + 1], words[i + 3] };
                    i += wc;
                }

                for (const auto &[varId, var] : vars)
                {
                    if (var.storageClass != 1 || builtIns.contains(varId)) continue; // 1 == Input
                    auto locIt = locations.find(varId);
                    if (locIt == locations.end()) continue;
                    uint32_t valTypeId = types.contains(var.ptrType) ? types[var.ptrType].elemType : 0;
                    if (!types.contains(valTypeId)) continue;
                    SpirvType t = types[valTypeId];
                    uint32_t count = 1;
                    if (t.op == 23) { count = t.count; t = types.contains(t.elemType) ? types[t.elemType] : SpirvType{}; }
                    UMBRA_VertexElementFormat fmt = UMBRA_VERTEX_ELEMENT_FORMAT_INVALID;
                    if (t.op == 22 && t.width == 32)
                        fmt = count == 1 ? UMBRA_VERTEX_ELEMENT_FORMAT_FLOAT : count == 2 ? UMBRA_VERTEX_ELEMENT_FORMAT_FLOAT2 : count == 3 ? UMBRA_VERTEX_ELEMENT_FORMAT_FLOAT3 : UMBRA_VERTEX_ELEMENT_FORMAT_FLOAT4;
                    else if (t.op == 21 && t.width == 32 && t.signedness == 1)
                        fmt = count == 1 ? UMBRA_VERTEX_ELEMENT_FORMAT_INT : count == 2 ? UMBRA_VERTEX_ELEMENT_FORMAT_INT2 : count == 3 ? UMBRA_VERTEX_ELEMENT_FORMAT_INT3 : UMBRA_VERTEX_ELEMENT_FORMAT_INT4;
                    else if (t.op == 21 && t.width == 32 && t.signedness == 0)
                        fmt = count == 1 ? UMBRA_VERTEX_ELEMENT_FORMAT_UINT : count == 2 ? UMBRA_VERTEX_ELEMENT_FORMAT_UINT2 : count == 3 ? UMBRA_VERTEX_ELEMENT_FORMAT_UINT3 : UMBRA_VERTEX_ELEMENT_FORMAT_UINT4;
                    if (fmt == UMBRA_VERTEX_ELEMENT_FORMAT_INVALID) continue;

                    umbra::VertexAttribute va;
                    va.name = names.contains(varId) ? names[varId] : ("TEXCOORD" + std::to_string(locIt->second));
                    va.location = locIt->second;
                    va.format = fmt;
                    va.bufferIndex = 0;
                    reflectInfo.vertexAttributes.push_back(std::move(va));
                }
                std::sort(reflectInfo.vertexAttributes.begin(), reflectInfo.vertexAttributes.end(),
                    [](const auto &a, const auto &b) { return a.location < b.location; });
            }
        }
#else
#ifdef PLATFORM_WINDOWS
        const nri::GraphicsAPI api = DeviceManager::GetInstance()->GetGraphicsAPI();
        if (api == nri::GraphicsAPI::D3D12)
        {
            reflectInfo = umbra::ShaderReflection::DXILReflect(shaderType, shaderCode);
        }
        else if (api == nri::GraphicsAPI::VK)
#endif
        {
            reflectInfo = umbra::ShaderReflection::SPIRVReflect(shaderType, shaderCode);
        }
#endif

        // Vertex inputs (only for vertex shaders)
        if (shaderType == UMBRA_SHADER_TYPE_VERTEX)
        {
            outSemanticNames.clear();
            outVertexAttributes.clear();
            outVertexStreams.clear();
            outVertexStride = 0;

            outSemanticNames.reserve(reflectInfo.vertexAttributes.size());
            outVertexAttributes.reserve(reflectInfo.vertexAttributes.size());

            for (const auto &vertexAttr : reflectInfo.vertexAttributes)
            {
                // Skip system-value semantics (SV_VertexID, SV_InstanceID, etc.).
                const bool isSysValue = vertexAttr.name.size() >= 3 &&
                    (vertexAttr.name[0] == 'S' || vertexAttr.name[0] == 's') &&
                    (vertexAttr.name[1] == 'V' || vertexAttr.name[1] == 'v') &&
                    vertexAttr.name[2] == '_';
                if (isSysValue)
                {
                    continue;
                }

                // Split trailing semantic index if present (e.g. "TEXCOORD1" -> "TEXCOORD", 1)
                std::string semanticBase = vertexAttr.name;
                uint32_t semanticIndex = 0;
                size_t digitPos = semanticBase.size();
                while (digitPos > 0 && std::isdigit(static_cast<unsigned char>(semanticBase[digitPos - 1])))
                {
                    --digitPos;
                }
                if (digitPos < semanticBase.size() && digitPos > 0)
                {
                    semanticIndex = static_cast<uint32_t>(std::stoul(semanticBase.substr(digitPos)));
                    semanticBase.resize(digitPos);
                }

                outSemanticNames.push_back(std::move(semanticBase));

                nri::VertexAttributeDesc attr = {};
                attr.d3d.semanticName = outSemanticNames.back().c_str();
                attr.d3d.semanticIndex = semanticIndex;
                attr.vk.location = vertexAttr.location;
                attr.offset = vertexAttr.offset;
                attr.format = MapUmbraTypeToNRIFormat(vertexAttr.format);
                attr.streamIndex = static_cast<uint16_t>(vertexAttr.bufferIndex);

                outVertexAttributes.push_back(attr);
            }

            // Recalculate offsets and strides per vertex buffer stream
            std::unordered_map<uint16_t, uint32_t> bufferStrides;
            for (auto &attr : outVertexAttributes)
            {
                uint32_t &currentOffset = bufferStrides[attr.streamIndex];
                attr.offset = currentOffset;
                currentOffset += ignite::GetVertexStride(attr.format);
            }

            for (const auto &[streamIndex, stride] : bufferStrides)
            {
                nri::VertexStreamDesc stream = {};
                stream.bindingSlot = streamIndex;
                stream.stepRate = nri::VertexStreamStepRate::PER_VERTEX;
                stream.stride = static_cast<uint16_t>(stride);
                outVertexStreams.push_back(stream);

                if (streamIndex == 0)
                {
                    outVertexStride = stride;
                }
            }
        }

        return reflectInfo;
    }

    Ref<umbra::DXCInstance> Shader::GetDXCInstance()
    {
#ifndef IGN_PLATFORM_ANDROID
        if (!s_DXCInstance)
        {
            s_DXCInstance = umbra::ShaderCompiler::CreateDXCCompiler();
        }
#endif

        return s_DXCInstance;
    }

    ShaderMap &Shader::GetShaderCache()
    {
        return s_ShaderCache;
    }

    Ref<Shader> Shader::Create(const std::filesystem::path &filepath, UMBRA_ShaderType shaderType, bool recompile, const char *entryName)
    {
        // Try to get cached Shader Object
        ShaderKey key = { filepath.filename().string(), entryName, shaderType };
        auto shaderIt = s_ShaderCache.find(key);
        if (shaderIt != s_ShaderCache.end())
            return shaderIt->second;

        Ref<Shader> returnShader = CreateRef<Shader>(filepath, shaderType, recompile, entryName);
        if (!returnShader->IsValid())
            return nullptr;

        // Cache the shader object
        s_ShaderCache[key] = returnShader;
        return returnShader;
    }
}
