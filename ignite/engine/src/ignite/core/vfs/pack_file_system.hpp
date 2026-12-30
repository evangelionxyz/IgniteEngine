// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_VFS_PACK_FILE_SYSTEM_HPP
#define IGN_VFS_PACK_FILE_SYSTEM_HPP

#include "ignite/core/vfs/vfs.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ignite::vfs
{
    // ---- .ignpak on-disk format (little-endian) ----
    //   PackHeader
    //   [entry payloads ...]
    //   TOC (at header.tocOffset, header.tocSize bytes):
    //     per entry: u16 pathLen | path bytes | u64 assetHandle | u16 assetType |
    //                u8 compression | u64 uncompressedSize | u64 compressedSize |
    //                u64 dataOffset | u32 crc32
    constexpr char kPackMagic[8] = { 'I', 'G', 'N', 'P', 'A', 'K', 0, 0 };
    constexpr uint32_t kPackVersion = 1;

    enum class PackCompression : uint8_t
    {
        None = 0,
        Zlib = 1
    };

#pragma pack(push, 1)
    struct PackHeader
    {
        char magic[8];
        uint32_t version;
        uint32_t flags;
        uint64_t entryCount;
        uint64_t tocOffset;
        uint64_t tocSize;
    };
#pragma pack(pop)

    struct PackEntry
    {
        std::string path;           // normalized, forward slashes, no leading '/'
        uint64_t assetHandle = 0;   // 0 for non-registry files
        uint16_t assetType = 0;
        PackCompression compression = PackCompression::None;
        uint64_t uncompressedSize = 0;
        uint64_t compressedSize = 0;
        uint64_t dataOffset = 0;
        uint32_t crc32 = 0;
    };

    // Normalizes a virtual path: forward slashes, strips leading "./" and "/", trailing "/".
    IGN_API std::string NormalizePackPath(const std::filesystem::path &path);

    // Discovers game.ignpak (from APK assets on Android, or cwd/searchDir on desktop),
    // extracts it if needed into a stamp-cached directory, switches cwd to it, and returns
    // the extracted root directory (or empty if no pack was found).
    IGN_API std::filesystem::path BootstrapGamePack(const std::filesystem::path &searchDir = {});

    class PackFileSystem;

    // Global thread-safe VFS mount registry for direct in-memory / file-stream .ignpak reads
    // without extracting a .ignpak_cache directory to disk.
    IGN_API bool MountPack(const std::filesystem::path &packPath, const std::filesystem::path &virtualRoot = {});
    IGN_API bool MountPackInstance(Ref<PackFileSystem> pack, const std::filesystem::path &virtualRoot = {});
    IGN_API void UnmountAllPacks();
    IGN_API bool HasMountedPacks();
    IGN_API bool VfsFileExists(const std::filesystem::path &path);
    IGN_API Buffer VfsReadFile(const std::filesystem::path &path);
    IGN_API bool VfsReadFileBytes(const std::filesystem::path &path, std::vector<uint8_t> &outBytes);
    IGN_API bool VfsReadTextFile(const std::filesystem::path &path, std::string &outText);
    IGN_API std::vector<std::string> VfsListFiles(const std::filesystem::path &dir, const std::vector<std::string> &extensions = {});
    IGN_API bool MountGamePack(const std::filesystem::path &searchDir = {});

    // Read-only file system backed by a .ignpak archive (file on disk, in-memory blob,
    // or a stream callback such as an SDL_IOStream asset on Android).
    class IGN_API PackFileSystem : public IFileSystem
    {
    public:
        using RawReadFn = std::function<bool(uint64_t offset, void *dst, uint64_t size)>;

        static Ref<PackFileSystem> OpenFromFile(const std::filesystem::path &packPath);
        static Ref<PackFileSystem> OpenFromMemory(std::vector<uint8_t> blob);
        static Ref<PackFileSystem> OpenFromStream(uint64_t packSize, RawReadFn reader);

        virtual bool DirectoryExists(const std::filesystem::path &path) override;
        virtual bool FileExists(const std::filesystem::path &path) override;

        virtual Buffer ReadFile(const std::filesystem::path &path) override;
        virtual bool WriteFile(const std::filesystem::path &path, const void *data, const size_t size) override;

        virtual int EnumerateFiles(const std::filesystem::path &path, const std::vector<std::string> &extensions, enumerate_callback_t callback, bool allowDuplicates = false) override;
        virtual int EnumerateDirectories(const std::filesystem::path &path, enumerate_callback_t callback, bool allowDuplicates) override;

        const PackEntry *FindEntry(const std::filesystem::path &path) const;
        const std::unordered_map<std::string, PackEntry> &GetEntries() const { return m_Entries; }
        size_t GetEntryCount() const { return m_Entries.size(); }

        // Unpacks every entry under dstDir (loose files). A ".ignpak.stamp" file records
        // the pack identity so repeated launches skip re-extraction.
        // Returns the number of extracted files, or -1 on failure.
        int ExtractAll(const std::filesystem::path &dstDir, bool force = false);
        uint64_t GetIdentity() const { return m_Identity; }

    private:
        PackFileSystem() = default;
        bool Parse();
        bool ReadRaw(uint64_t offset, void *dst, uint64_t size);

        std::filesystem::path m_PackPath;
        std::vector<uint8_t> m_Blob; // used when opened from memory
        RawReadFn m_StreamReader;    // used when opened from a stream
        bool m_InMemory = false;
        std::mutex m_IoMutex;
        uint64_t m_PackSize = 0;
        uint64_t m_Identity = 0;

        std::unordered_map<std::string, PackEntry> m_Entries;
        std::map<std::string, std::vector<std::string>> m_DirFiles; // dir -> file names
        std::map<std::string, std::vector<std::string>> m_DirDirs;  // dir -> child dir names
    };
}

#endif
