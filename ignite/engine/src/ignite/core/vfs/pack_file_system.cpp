// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "pack_file_system.hpp"

#include "ignite/core/logger.hpp"

#include <zlib.h>
#ifdef IGN_PLATFORM_ANDROID
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_system.h>
#endif

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <unordered_set>

namespace ignite::vfs
{
    std::string NormalizePackPath(const std::filesystem::path &path)
    {
        std::string s = path.lexically_normal().generic_string();
        std::replace(s.begin(), s.end(), '\\', '/');
        while (s.starts_with("./"))
            s.erase(0, 2);
        while (!s.empty() && s.front() == '/')
            s.erase(0, 1);
        while (!s.empty() && s.back() == '/')
            s.pop_back();
        if (s == ".")
            s.clear();
        return s;
    }

    namespace
    {
        template <typename T>
        bool ReadValue(const uint8_t *&cur, const uint8_t *end, T &out)
        {
            if (static_cast<size_t>(end - cur) < sizeof(T))
                return false;
            std::memcpy(&out, cur, sizeof(T));
            cur += sizeof(T);
            return true;
        }

        std::string ParentOf(const std::string &path)
        {
            const size_t slash = path.find_last_of('/');
            return slash == std::string::npos ? std::string() : path.substr(0, slash);
        }

        std::string LeafOf(const std::string &path)
        {
            const size_t slash = path.find_last_of('/');
            return slash == std::string::npos ? path : path.substr(slash + 1);
        }
    }

    Ref<PackFileSystem> PackFileSystem::OpenFromFile(const std::filesystem::path &packPath)
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(packPath, ec))
            return nullptr;

        Ref<PackFileSystem> fs(new PackFileSystem());
        fs->m_PackPath = packPath;
        fs->m_InMemory = false;
        fs->m_PackSize = static_cast<uint64_t>(std::filesystem::file_size(packPath, ec));
        if (ec || !fs->Parse())
            return nullptr;
        return fs;
    }

    Ref<PackFileSystem> PackFileSystem::OpenFromMemory(std::vector<uint8_t> blob)
    {
        Ref<PackFileSystem> fs(new PackFileSystem());
        fs->m_Blob = std::move(blob);
        fs->m_InMemory = true;
        fs->m_PackSize = fs->m_Blob.size();
        if (!fs->Parse())
            return nullptr;
        return fs;
    }

    Ref<PackFileSystem> PackFileSystem::OpenFromStream(uint64_t packSize, RawReadFn reader)
    {
        if (!reader || packSize < sizeof(PackHeader))
            return nullptr;

        Ref<PackFileSystem> fs(new PackFileSystem());
        fs->m_StreamReader = std::move(reader);
        fs->m_InMemory = false;
        fs->m_PackSize = packSize;
        if (!fs->Parse())
            return nullptr;
        return fs;
    }

    bool PackFileSystem::ReadRaw(uint64_t offset, void *dst, uint64_t size)
    {
        if (offset > m_PackSize || size > m_PackSize - offset)
            return false;
        if (size == 0)
            return true;

        if (m_InMemory)
        {
            std::memcpy(dst, m_Blob.data() + offset, static_cast<size_t>(size));
            return true;
        }

        if (m_StreamReader)
        {
            std::lock_guard<std::mutex> lock(m_IoMutex);
            return m_StreamReader(offset, dst, size);
        }

        std::lock_guard<std::mutex> lock(m_IoMutex);
        std::ifstream file(m_PackPath, std::ios::binary);
        if (!file.is_open())
            return false;
        file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        file.read(static_cast<char *>(dst), static_cast<std::streamsize>(size));
        return file.good() || file.gcount() == static_cast<std::streamsize>(size);
    }

    bool PackFileSystem::Parse()
    {
        PackHeader header{};
        if (!ReadRaw(0, &header, sizeof(header)))
            return false;
        if (std::memcmp(header.magic, kPackMagic, sizeof(kPackMagic)) != 0 || header.version != kPackVersion)
        {
            LOG_ERROR("[PackFileSystem] Invalid or unsupported .ignpak header");
            return false;
        }

        if (header.tocOffset > m_PackSize || header.tocSize > m_PackSize - header.tocOffset)
            return false;

        std::vector<uint8_t> toc(static_cast<size_t>(header.tocSize));
        if (!ReadRaw(header.tocOffset, toc.data(), header.tocSize))
            return false;

        const uint8_t *cur = toc.data();
        const uint8_t *end = toc.data() + toc.size();
        for (uint64_t i = 0; i < header.entryCount; ++i)
        {
            PackEntry e;
            uint16_t pathLen = 0;
            uint8_t comp = 0;
            if (!ReadValue(cur, end, pathLen) || static_cast<size_t>(end - cur) < pathLen)
                return false;
            e.path.assign(reinterpret_cast<const char *>(cur), pathLen);
            cur += pathLen;
            if (!ReadValue(cur, end, e.assetHandle) || !ReadValue(cur, end, e.assetType) ||
                !ReadValue(cur, end, comp) || !ReadValue(cur, end, e.uncompressedSize) ||
                !ReadValue(cur, end, e.compressedSize) || !ReadValue(cur, end, e.dataOffset) ||
                !ReadValue(cur, end, e.crc32))
                return false;
            e.compression = static_cast<PackCompression>(comp);
            m_Entries[e.path] = std::move(e);
        }

        // Build directory index
        std::map<std::string, std::set<std::string>> dirFiles, dirDirs;
        for (const auto &[path, _] : m_Entries)
        {
            dirFiles[ParentOf(path)].insert(LeafOf(path));
            std::string dir = ParentOf(path);
            while (true)
            {
                dirDirs[ParentOf(dir)]; // ensure parent exists
                if (dir.empty())
                    break;
                dirDirs[ParentOf(dir)].insert(LeafOf(dir));
                dir = ParentOf(dir);
            }
        }
        for (auto &[d, s] : dirFiles)
            m_DirFiles[d].assign(s.begin(), s.end());
        for (auto &[d, s] : dirDirs)
            m_DirDirs[d].assign(s.begin(), s.end());

        // Identity = crc of the raw TOC + size, changes whenever pack content changes.
        m_Identity = (static_cast<uint64_t>(crc32(0L, toc.data(), static_cast<uInt>(toc.size()))) << 32) ^ m_PackSize;
        return true;
    }

    int PackFileSystem::ExtractAll(const std::filesystem::path &dstDir, bool force)
    {
        std::error_code ec;
        const std::filesystem::path stampPath = dstDir / ".ignpak.stamp";
        const std::string stamp = std::to_string(m_Identity);

        if (!force)
        {
            std::ifstream in(stampPath);
            std::string existing;
            if (in.is_open() && std::getline(in, existing) && existing == stamp)
                return 0; // already up to date
        }

        std::filesystem::create_directories(dstDir, ec);
        if (ec)
            return -1;

        int count = 0;
        std::unordered_set<std::string> createdDirs;
        for (const auto &[path, entry] : m_Entries)
        {
            Buffer data = ReadFile(path);
            if (data.Size() != entry.uncompressedSize)
            {
                LOG_ERROR("[PackFileSystem] Extraction failed for '{}'", path);
                return -1;
            }
            const std::filesystem::path target = dstDir / std::filesystem::path(path);
            const std::filesystem::path parentDir = target.parent_path();
            const std::string parentKey = parentDir.generic_string();
            if (createdDirs.insert(parentKey).second)
            {
                std::filesystem::create_directories(parentDir, ec);
            }
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
                return -1;
            if (data.Size() > 0)
                out.write(reinterpret_cast<const char *>(data.Data()), static_cast<std::streamsize>(data.Size()));
            ++count;
        }

        std::ofstream(stampPath, std::ios::trunc) << stamp;
        return count;
    }

    const PackEntry *PackFileSystem::FindEntry(const std::filesystem::path &path) const
    {
        const auto it = m_Entries.find(NormalizePackPath(path));
        return it == m_Entries.end() ? nullptr : &it->second;
    }

    bool PackFileSystem::FileExists(const std::filesystem::path &path)
    {
        return FindEntry(path) != nullptr;
    }

    bool PackFileSystem::DirectoryExists(const std::filesystem::path &path)
    {
        const std::string dir = NormalizePackPath(path);
        return dir.empty() || m_DirFiles.contains(dir) || m_DirDirs.contains(dir);
    }

    Buffer PackFileSystem::ReadFile(const std::filesystem::path &path)
    {
        const PackEntry *e = FindEntry(path);
        if (!e)
            return {};

        std::vector<uint8_t> raw(static_cast<size_t>(e->compressedSize));
        if (!ReadRaw(e->dataOffset, raw.data(), e->compressedSize))
            return {};

        std::vector<uint8_t> out;
        if (e->compression == PackCompression::Zlib)
        {
            out.resize(static_cast<size_t>(e->uncompressedSize));
            uLongf destLen = static_cast<uLongf>(out.size());
            if (uncompress(out.data(), &destLen, raw.data(), static_cast<uLong>(raw.size())) != Z_OK ||
                destLen != out.size())
            {
                LOG_ERROR("[PackFileSystem] Failed to decompress '{}'", e->path);
                return {};
            }
        }
        else
        {
            out = std::move(raw);
        }

        if (e->crc32 != 0)
        {
            const uint32_t crc = static_cast<uint32_t>(crc32(0L, out.data(), static_cast<uInt>(out.size())));
            if (crc != e->crc32)
            {
                LOG_ERROR("[PackFileSystem] CRC mismatch for '{}'", e->path);
                return {};
            }
        }
        return Buffer(out);
    }

    bool PackFileSystem::WriteFile(const std::filesystem::path &, const void *, const size_t)
    {
        return false; // read-only
    }

    int PackFileSystem::EnumerateFiles(const std::filesystem::path &path, const std::vector<std::string> &extensions, enumerate_callback_t callback, bool)
    {
        const auto it = m_DirFiles.find(NormalizePackPath(path));
        if (it == m_DirFiles.end())
            return 0;

        int count = 0;
        for (const std::string &name : it->second)
        {
            bool match = extensions.empty();
            for (std::string ext : extensions)
            {
                if (ext.starts_with("*"))
                    ext.erase(0, 1);
                if (name.size() >= ext.size() && name.compare(name.size() - ext.size(), ext.size(), ext) == 0)
                {
                    match = true;
                    break;
                }
            }
            if (match)
            {
                callback(name);
                ++count;
            }
        }
        return count;
    }

    int PackFileSystem::EnumerateDirectories(const std::filesystem::path &path, enumerate_callback_t callback, bool)
    {
        const auto it = m_DirDirs.find(NormalizePackPath(path));
        if (it == m_DirDirs.end())
            return 0;
        for (const std::string &name : it->second)
            callback(name);
        return static_cast<int>(it->second.size());
    }

    namespace
    {
        struct MountedPackEntry
        {
            std::string virtualRoot;
            Ref<PackFileSystem> pack;
        };

        std::mutex s_MountedPacksMutex;
        std::vector<MountedPackEntry> s_MountedPacks;

        std::string StripPrefixIfPresent(const std::string &pathNorm, const std::filesystem::path &prefix)
        {
            if (prefix.empty())
                return {};
            std::string prefixNorm = NormalizePackPath(prefix);
            if (prefixNorm.empty())
                return {};
            if (pathNorm.size() > prefixNorm.size() &&
                pathNorm.compare(0, prefixNorm.size(), prefixNorm) == 0 &&
                pathNorm[prefixNorm.size()] == '/')
            {
                return pathNorm.substr(prefixNorm.size() + 1);
            }
            return {};
        }

        std::vector<std::string> BuildCandidatePaths(const std::filesystem::path &path)
        {
            std::vector<std::string> candidates;
            const std::string direct = NormalizePackPath(path);
            if (!direct.empty())
                candidates.push_back(direct);

            if (path.is_absolute())
            {
                std::error_code ec;
                const std::filesystem::path cwd = std::filesystem::current_path(ec);
                if (!ec)
                {
                    if (std::string rel = StripPrefixIfPresent(direct, cwd); !rel.empty())
                        candidates.push_back(std::move(rel));
                }
                const std::filesystem::path exeDir = vfs::GetExecutableDirectory();
                if (!exeDir.empty())
                {
                    if (std::string rel = StripPrefixIfPresent(direct, exeDir); !rel.empty())
                        candidates.push_back(std::move(rel));
                }
            }
            return candidates;
        }

        bool ResolveMountedEntry(const std::filesystem::path &path, Ref<PackFileSystem> &outPack, std::string &outRelativePath)
        {
            const std::vector<std::string> candidates = BuildCandidatePaths(path);
            if (candidates.empty())
                return false;

            std::lock_guard<std::mutex> lock(s_MountedPacksMutex);
            // Search in reverse mount order so later mounts override earlier ones.
            for (auto it = s_MountedPacks.rbegin(); it != s_MountedPacks.rend(); ++it)
            {
                if (!it->pack)
                    continue;
                for (const std::string &cand : candidates)
                {
                    std::string rel = cand;
                    if (!it->virtualRoot.empty())
                    {
                        if (cand.size() > it->virtualRoot.size() &&
                            cand.compare(0, it->virtualRoot.size(), it->virtualRoot) == 0 &&
                            cand[it->virtualRoot.size()] == '/')
                        {
                            rel = cand.substr(it->virtualRoot.size() + 1);
                        }
                        else
                        {
                            continue;
                        }
                    }
                    if (it->pack->FindEntry(rel) != nullptr)
                    {
                        outPack = it->pack;
                        outRelativePath = std::move(rel);
                        return true;
                    }
                }
            }
            return false;
        }
    }

    bool MountPack(const std::filesystem::path &packPath, const std::filesystem::path &virtualRoot)
    {
        Ref<PackFileSystem> pack = PackFileSystem::OpenFromFile(packPath);
        if (!pack)
            return false;
        return MountPackInstance(std::move(pack), virtualRoot);
    }

    bool MountPackInstance(Ref<PackFileSystem> pack, const std::filesystem::path &virtualRoot)
    {
        if (!pack)
            return false;
        std::lock_guard<std::mutex> lock(s_MountedPacksMutex);
        s_MountedPacks.push_back({ NormalizePackPath(virtualRoot), std::move(pack) });
        return true;
    }

    void UnmountAllPacks()
    {
        std::lock_guard<std::mutex> lock(s_MountedPacksMutex);
        s_MountedPacks.clear();
    }

    bool HasMountedPacks()
    {
        std::lock_guard<std::mutex> lock(s_MountedPacksMutex);
        return !s_MountedPacks.empty();
    }

    bool VfsFileExists(const std::filesystem::path &path)
    {
        Ref<PackFileSystem> pack;
        std::string rel;
        return ResolveMountedEntry(path, pack, rel);
    }

    Buffer VfsReadFile(const std::filesystem::path &path)
    {
        Ref<PackFileSystem> pack;
        std::string rel;
        if (!ResolveMountedEntry(path, pack, rel) || !pack)
            return {};
        return pack->ReadFile(rel);
    }

    bool VfsReadFileBytes(const std::filesystem::path &path, std::vector<uint8_t> &outBytes)
    {
        outBytes.clear();
        Buffer buf = VfsReadFile(path);
        if (!buf.Data() || buf.Size() == 0)
            return false;
        outBytes.resize(buf.Size());
        std::memcpy(outBytes.data(), buf.Data(), buf.Size());
        return true;
    }

    bool VfsReadTextFile(const std::filesystem::path &path, std::string &outText)
    {
        outText.clear();
        Buffer buf = VfsReadFile(path);
        if (!buf.Data())
            return false;
        if (buf.Size() == 0)
            return true;
        outText.assign(reinterpret_cast<const char *>(buf.Data()), buf.Size());
        return true;
    }

    std::vector<std::string> VfsListFiles(const std::filesystem::path &dir, const std::vector<std::string> &extensions)
    {
        std::vector<std::string> results;
        std::unordered_set<std::string> seen;
        const std::string dirNorm = NormalizePackPath(dir);

        std::lock_guard<std::mutex> lock(s_MountedPacksMutex);
        for (const auto &mount : s_MountedPacks)
        {
            if (!mount.pack)
                continue;
            std::string relDir = dirNorm;
            if (!mount.virtualRoot.empty())
            {
                if (dirNorm == mount.virtualRoot)
                    relDir.clear();
                else if (dirNorm.size() > mount.virtualRoot.size() &&
                         dirNorm.compare(0, mount.virtualRoot.size(), mount.virtualRoot) == 0 &&
                         dirNorm[mount.virtualRoot.size()] == '/')
                    relDir = dirNorm.substr(mount.virtualRoot.size() + 1);
                else
                    continue;
            }
            mount.pack->EnumerateFiles(relDir, extensions, [&](std::string_view name)
            {
                std::string s(name);
                if (seen.insert(s).second)
                    results.push_back(std::move(s));
            });
        }
        return results;
    }

    bool MountGamePack(const std::filesystem::path &searchDir)
    {
        std::error_code ec;
        std::filesystem::path packPath;
        if (std::filesystem::is_regular_file("game.ignpak", ec))
            packPath = std::filesystem::absolute("game.ignpak", ec);
        else if (!searchDir.empty() && std::filesystem::is_regular_file(searchDir / "game.ignpak", ec))
            packPath = searchDir / "game.ignpak";

        if (packPath.empty())
            return false;

        if (!MountPack(packPath))
            return false;

        LOG_INFO("[PackFileSystem] Mounted '{}' directly into VFS (no disk extraction).", packPath.string());
        return true;
    }

    std::filesystem::path BootstrapGamePack(const std::filesystem::path &searchDir)
    {
        std::error_code ec;
#ifdef IGN_PLATFORM_ANDROID
        const char *internalPath = SDL_GetAndroidInternalStoragePath();
        if (!internalPath || internalPath[0] == '\0')
            return {};

        SDL_IOStream *rawIo = SDL_IOFromFile("game.ignpak", "rb");
        if (!rawIo)
            return {};

        std::shared_ptr<SDL_IOStream> io(rawIo, [](SDL_IOStream *s)
        {
            if (s)
                SDL_CloseIO(s);
        });

        const Sint64 size = SDL_GetIOSize(io.get());
        if (size <= 0)
        {
            LOG_ERROR("[PackFileSystem] Invalid Android game.ignpak size: {}", size);
            return {};
        }

        LOG_INFO("[PackFileSystem] Opening Android game.ignpak ({:.2f} MB)...", static_cast<double>(size) / (1024.0 * 1024.0));

        auto pack = PackFileSystem::OpenFromStream(static_cast<uint64_t>(size),
            [io](uint64_t offset, void *dst, uint64_t byteCount) -> bool
            {
                if (SDL_SeekIO(io.get(), static_cast<Sint64>(offset), SDL_IO_SEEK_SET) < 0)
                    return false;

                uint8_t *outPtr = static_cast<uint8_t *>(dst);
                uint64_t totalRead = 0;
                while (totalRead < byteCount)
                {
                    const size_t chunk = SDL_ReadIO(io.get(), outPtr + totalRead, static_cast<size_t>(byteCount - totalRead));
                    if (chunk == 0)
                        return false;
                    totalRead += chunk;
                }
                return true;
            });
        if (!pack)
            return {};

        const std::filesystem::path extractDir = std::filesystem::path(internalPath) / "ignpak_cache";
        const int extracted = pack->ExtractAll(extractDir);
        if (extracted < 0)
            return {};

        std::filesystem::current_path(extractDir, ec);
        if (extracted == 0)
        {
            LOG_INFO("[PackFileSystem] Android game.ignpak cache up to date at '{}'", extractDir.string());
        }
        else
        {
            LOG_INFO("[PackFileSystem] Bootstrapped Android game.ignpak -> '{}' ({} files extracted)", extractDir.string(), extracted);
        }
        return extractDir;
#else
        std::filesystem::path packPath;
        if (std::filesystem::is_regular_file("game.ignpak", ec))
            packPath = std::filesystem::absolute("game.ignpak", ec);
        else if (!searchDir.empty() && std::filesystem::is_regular_file(searchDir / "game.ignpak", ec))
            packPath = searchDir / "game.ignpak";

        if (packPath.empty())
            return {};

        auto pack = PackFileSystem::OpenFromFile(packPath);
        if (!pack)
            return {};

        const std::filesystem::path extractDir = packPath.parent_path() / ".ignpak_cache";
        const int extracted = pack->ExtractAll(extractDir);
        if (extracted < 0)
            return {};

        std::filesystem::current_path(extractDir, ec);
        LOG_INFO("[PackFileSystem] Bootstrapped '{}' -> '{}' ({} files extracted)", packPath.string(), extractDir.string(), extracted);
        return extractDir;
#endif
    }
}
