// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "game_packager.hpp"

#include "asset_packager.hpp"
#include "project.hpp"
#include "ignite/core/logger.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace ignite
{
    namespace
    {
        std::filesystem::path GetCurrentExecutableDirectory()
        {
#ifdef _WIN32
            wchar_t buffer[MAX_PATH]{};
            const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
            if (len > 0 && len < MAX_PATH)
            {
                return std::filesystem::path(buffer).parent_path();
            }
#endif
            return std::filesystem::current_path();
        }

        std::string ToLowerCopy(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        bool CaseInsensitiveEqual(std::string_view a, std::string_view b)
        {
            if (a.size() != b.size())
                return false;
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        std::filesystem::path NormalizePathForComparison(const std::filesystem::path &p)
        {
            std::error_code ec;
            std::filesystem::path norm = std::filesystem::weakly_canonical(p, ec);
            if (ec || norm.empty())
                norm = std::filesystem::absolute(p, ec);
            return norm.lexically_normal();
        }

        bool PathsEqualCrossPlatform(const std::filesystem::path &a, const std::filesystem::path &b)
        {
            const std::filesystem::path na = NormalizePathForComparison(a);
            const std::filesystem::path nb = NormalizePathForComparison(b);
            std::error_code ec;
            if (std::filesystem::exists(na, ec) && std::filesystem::exists(nb, ec))
            {
                const bool eq = std::filesystem::equivalent(na, nb, ec);
                if (!ec)
                    return eq;
            }
#ifdef _WIN32
            return CaseInsensitiveEqual(na.generic_string(), nb.generic_string());
#else
            return na == nb;
#endif
        }

        std::filesystem::path FindRepoSolutionUpwards(const std::filesystem::path &startDir)
        {
            std::error_code ec;
            std::filesystem::path cur = startDir;
            for (int i = 0; i < 6 && !cur.empty(); ++i)
            {
                const std::filesystem::path slnx = cur / "IGN.slnx";
                if (std::filesystem::exists(slnx, ec))
                    return slnx;
                cur = cur.parent_path();
            }
            return {};
        }

        std::filesystem::path FindMSBuildExecutable()
        {
#ifdef _WIN32
            std::error_code ec;
            static constexpr std::array<const char *, 4> kCandidatePaths = {
                "C:/Program Files/Microsoft Visual Studio/18/Community/MSBuild/Current/Bin/amd64/MSBuild.exe",
                "C:/Program Files/Microsoft Visual Studio/18/Professional/MSBuild/Current/Bin/amd64/MSBuild.exe",
                "C:/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/amd64/MSBuild.exe",
                "C:/Program Files/Microsoft Visual Studio/2022/Professional/MSBuild/Current/Bin/amd64/MSBuild.exe"
            };
            for (const char *p : kCandidatePaths)
            {
                if (std::filesystem::exists(p, ec))
                    return std::filesystem::path(p);
            }

            const std::filesystem::path vswhere = "C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe";
            if (std::filesystem::exists(vswhere, ec))
            {
                FILE *pipe = _popen("\"C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer\\vswhere.exe\" -latest -prerelease -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe", "r");
                if (pipe)
                {
                    char line[1024]{};
                    std::string found;
                    if (fgets(line, sizeof(line), pipe) != nullptr)
                    {
                        found = line;
                        while (!found.empty() && (found.back() == '\n' || found.back() == '\r'))
                            found.pop_back();
                    }
                    _pclose(pipe);
                    if (!found.empty() && std::filesystem::exists(found, ec))
                        return std::filesystem::path(found);
                }
            }
#endif
            return {};
        }

        bool IsExcludedEditorFile(const std::filesystem::path &filePath, bool includePdbs)
        {
            const std::string filename = ToLowerCopy(filePath.filename().string());
            const std::string ext = ToLowerCopy(filePath.extension().string());

            if (!includePdbs && (ext == ".pdb" || ext == ".lib" || ext == ".exp" || ext == ".idb"))
                return true;

            if (ext == ".exe")
                return true; // Runtime/Server exes are copied explicitly under target names

            static constexpr std::array<const char *, 13> kExcludedPrefixes = {
                "ignite.editor",
                "ignite.test",
                "ignite.managed.test",
                "skiasharp",
                "svg.",
                "excss",
                "shimskiasharp",
                "tmds.dbus",
                "nunit.",
                "harfbuzzsharp",
                "microcom",
                "microsoft.",
                "communitytoolkit"
            };

            for (const char *prefix : kExcludedPrefixes)
            {
                if (filename.starts_with(prefix))
                    return true;
            }

            if (filename == "imgui.ini" || filename == "xmlgoogletestresults.xml")
                return true;

            return false;
        }

        bool IsRuntimeDependencyExtension(const std::filesystem::path &filePath, bool includePdbs)
        {
            const std::string filename = ToLowerCopy(filePath.filename().string());
            const std::string ext = ToLowerCopy(filePath.extension().string());
            if (ext == ".dll")
                return true;
            if (includePdbs && ext == ".pdb")
                return true;
            if (filename.ends_with(".deps.json") || filename.ends_with(".runtimeconfig.json"))
                return true;
            return false;
        }

        bool CopySingleFile(const std::filesystem::path &src, const std::filesystem::path &dst, PackageBuildResult &result, std::error_code &ec)
        {
            if (!std::filesystem::exists(src, ec) || ec)
                return false;

            std::filesystem::create_directories(dst.parent_path(), ec);
            if (ec)
                return false;

            const bool copied = std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
            if (!ec)
            {
                ++result.filesCopied;
                std::error_code sizeEc;
                const auto sz = std::filesystem::file_size(dst, sizeEc);
                if (!sizeEc)
                    result.totalBytesCopied += static_cast<uint64_t>(sz);
            }
            return copied && !ec;
        }

        void CopyDirectoryFiltered(const std::filesystem::path &srcDir,
            const std::filesystem::path &dstDir,
            const std::filesystem::path &forbiddenOutputRoot,
            PackageBuildResult &result,
            std::error_code &ec)
        {
            if (!std::filesystem::exists(srcDir, ec) || !std::filesystem::is_directory(srcDir, ec))
                return;

            std::error_code canonEc;
            const std::filesystem::path canonDstRoot = std::filesystem::weakly_canonical(forbiddenOutputRoot, canonEc);

            std::filesystem::create_directories(dstDir, ec);
            if (ec)
                return;

            for (const auto &entry : std::filesystem::recursive_directory_iterator(srcDir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (ec)
                    break;

                const std::filesystem::path canonEntry = std::filesystem::weakly_canonical(entry.path(), canonEc);
                if (!canonDstRoot.empty() && GamePackager::IsPathEqualOrSubdir(canonEntry, canonDstRoot))
                    continue;

                const std::filesystem::path rel = std::filesystem::relative(entry.path(), srcDir, ec);
                if (ec)
                    continue;

                const std::filesystem::path target = dstDir / rel;
                if (entry.is_directory())
                {
                    std::filesystem::create_directories(target, ec);
                }
                else if (entry.is_regular_file())
                {
                    CopySingleFile(entry.path(), target, result, ec);
                }
            }
        }
        std::filesystem::path FindNewestSubdirectory(const std::filesystem::path &parent)
        {
            std::error_code ec;
            if (parent.empty() || !std::filesystem::is_directory(parent, ec))
                return {};
            std::vector<std::filesystem::path> dirs;
            for (const auto &entry : std::filesystem::directory_iterator(parent, ec))
            {
                if (!ec && entry.is_directory(ec))
                    dirs.push_back(entry.path());
            }
            if (dirs.empty())
                return {};
            std::sort(dirs.begin(), dirs.end());
            return dirs.back();
        }

        std::filesystem::path FindNewestValidNdk(const std::filesystem::path &ndkParent)
        {
            std::error_code ec;
            if (ndkParent.empty() || !std::filesystem::is_directory(ndkParent, ec))
                return {};
            std::vector<std::filesystem::path> dirs;
            for (const auto &entry : std::filesystem::directory_iterator(ndkParent, ec))
            {
                if (ec || !entry.is_directory(ec))
                    continue;
                const std::filesystem::path &p = entry.path();
                if (std::filesystem::is_regular_file(p / "source.properties", ec) &&
                    std::filesystem::is_regular_file(p / "build" / "cmake" / "android.toolchain.cmake", ec))
                {
                    dirs.push_back(p);
                }
            }
            if (dirs.empty())
                return FindNewestSubdirectory(ndkParent);
            std::sort(dirs.begin(), dirs.end());
            return dirs.back();
        }

        int ParseJdkMajorVersion(const std::filesystem::path &jdkDir)
        {
            std::error_code ec;
            if (jdkDir.empty() || !std::filesystem::is_directory(jdkDir, ec))
                return 0;

#ifdef _WIN32
            const std::filesystem::path javaExe = jdkDir / "bin" / "java.exe";
#else
            const std::filesystem::path javaExe = jdkDir / "bin" / "java";
#endif
            if (!std::filesystem::is_regular_file(javaExe, ec) || ec)
                return 0;

            const std::filesystem::path releaseFile = jdkDir / "release";
            std::ifstream in(releaseFile);
            if (!in.is_open())
                return -1;

            std::string line;
            while (std::getline(in, line))
            {
                constexpr std::string_view kPrefix = "JAVA_VERSION=";
                if (!line.starts_with(kPrefix))
                    continue;
                std::string val = line.substr(kPrefix.size());
                while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == '"' || val.back() == '\'' || val.back() == ' '))
                    val.pop_back();
                size_t start = 0;
                while (start < val.size() && (val[start] == '"' || val[start] == '\'' || val[start] == ' '))
                    ++start;
                val = val.substr(start);
                if (val.empty() || !std::isdigit(static_cast<unsigned char>(val[0])))
                    return -1;

                size_t idx = 0;
                int major = 0;
                while (idx < val.size() && std::isdigit(static_cast<unsigned char>(val[idx])))
                {
                    major = major * 10 + (val[idx] - '0');
                    ++idx;
                }
                if (major == 1 && idx < val.size() && val[idx] == '.')
                {
                    ++idx;
                    int minor = 0;
                    while (idx < val.size() && std::isdigit(static_cast<unsigned char>(val[idx])))
                    {
                        minor = minor * 10 + (val[idx] - '0');
                        ++idx;
                    }
                    if (minor > 0)
                        return minor;
                }
                return major > 0 ? major : -1;
            }
            return -1;
        }

        bool ParseGradleVersion(const std::filesystem::path &gradleExe, int &outMajor, int &outMinor, int &outPatch)
        {
            outMajor = 0;
            outMinor = 0;
            outPatch = 0;
            std::filesystem::path cur = gradleExe.parent_path();
            for (int depth = 0; depth < 4 && !cur.empty(); ++depth, cur = cur.parent_path())
            {
                const std::string name = ToLowerCopy(cur.filename().string());
                if (!name.starts_with("gradle-"))
                    continue;

                std::string ver = name.substr(7);
                const size_t dashPos = ver.find('-');
                if (dashPos != std::string::npos)
                    ver = ver.substr(0, dashPos);

                std::array<int, 3> parts{ 0, 0, 0 };
                size_t partIdx = 0;
                size_t pos = 0;
                bool anyDigit = false;
                while (pos < ver.size() && partIdx < 3)
                {
                    if (!std::isdigit(static_cast<unsigned char>(ver[pos])))
                        break;
                    int val = 0;
                    while (pos < ver.size() && std::isdigit(static_cast<unsigned char>(ver[pos])))
                    {
                        val = val * 10 + (ver[pos] - '0');
                        ++pos;
                        anyDigit = true;
                    }
                    parts[partIdx++] = val;
                    if (pos < ver.size() && ver[pos] == '.')
                        ++pos;
                    else
                        break;
                }
                if (anyDigit && parts[0] > 0)
                {
                    outMajor = parts[0];
                    outMinor = parts[1];
                    outPatch = parts[2];
                    return true;
                }
            }
            return false;
        }

        std::string ReplaceAll(std::string text, const std::string &from, const std::string &to)
        {
            if (from.empty())
                return text;
            size_t pos = 0;
            while ((pos = text.find(from, pos)) != std::string::npos)
            {
                text.replace(pos, from.size(), to);
                pos += to.size();
            }
            return text;
        }

        bool CopyTemplateFileWithReplacements(const std::filesystem::path &src,
            const std::filesystem::path &dst,
            const std::vector<std::pair<std::string, std::string>> &replacements,
            PackageBuildResult &result,
            std::error_code &ec)
        {
            std::ifstream in(src, std::ios::binary);
            if (!in.is_open())
                return false;
            std::ostringstream ss;
            ss << in.rdbuf();
            std::string content = ss.str();
            for (const auto &[k, v] : replacements)
                content = ReplaceAll(std::move(content), k, v);

            std::filesystem::create_directories(dst.parent_path(), ec);
            if (ec)
                return false;
            std::ofstream out(dst, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
                return false;
            out.write(content.data(), static_cast<std::streamsize>(content.size()));
            if (!out.good())
                return false;

            ++result.filesCopied;
            result.totalBytesCopied += content.size();
            return true;
        }

        std::string EscapeForPropertiesFile(const std::filesystem::path &p)
        {
            std::string s = p.generic_string();
            return ReplaceAll(std::move(s), ":", "\\:");
        }

        void EmitLog(const PackageBuildConfig &config, PackageLogLevel level, const std::string &msg)
        {
            if (config.logCallback)
            {
                config.logCallback(level, msg);
                return;
            }
            switch (level)
            {
                case PackageLogLevel::Warning: LOG_WARN("{}", msg); break;
                case PackageLogLevel::Error:   LOG_ERROR("{}", msg); break;
                case PackageLogLevel::Info:
                default:                       LOG_INFO("{}", msg); break;
            }
        }

        void EmitProgress(const PackageBuildConfig &config, std::string_view status, float progress)
        {
            if (config.progressCallback)
            {
                config.progressCallback(status, std::clamp(progress, 0.0f, 1.0f));
            }
        }

        PackageLogLevel ClassifyToolLogLevel(const std::string &line)
        {
            const std::string lower = ToLowerCopy(line);
            if (lower.find("error:") != std::string::npos ||
                lower.find("fatal error:") != std::string::npos ||
                lower.find("failure:") != std::string::npos ||
                lower.find("build failed") != std::string::npos ||
                lower.find("failed:") != std::string::npos ||
                lower.find("ninja: build stopped") != std::string::npos ||
                lower.find("cmake error") != std::string::npos ||
                lower.find("unresolved external symbol") != std::string::npos ||
                lower.find("exception:") != std::string::npos)
            {
                return PackageLogLevel::Error;
            }
            if (lower.find("warning:") != std::string::npos ||
                lower.find("cmake warning") != std::string::npos ||
                lower.find("[cxx1101]") != std::string::npos)
            {
                return PackageLogLevel::Warning;
            }
            return PackageLogLevel::Info;
        }

        bool ParseNinjaProgress(const std::string &line, int &outCur, int &outTotal, std::string &outShortDesc)
        {
            if (line.size() < 5 || line[0] != '[')
                return false;

            const size_t slashPos = line.find('/', 1);
            const size_t closePos = (slashPos != std::string::npos) ? line.find(']', slashPos + 1) : std::string::npos;
            if (slashPos == std::string::npos || closePos == std::string::npos || closePos - 1 > 20)
                return false;

            auto parseIntRange = [&](size_t begin, size_t end, int &val) -> bool
            {
                if (begin >= end) return false;
                int v = 0;
                for (size_t i = begin; i < end; ++i)
                {
                    if (!std::isdigit(static_cast<unsigned char>(line[i])))
                        return false;
                    v = v * 10 + (line[i] - '0');
                }
                val = v;
                return true;
            };

            if (!parseIntRange(1, slashPos, outCur) || !parseIntRange(slashPos + 1, closePos, outTotal) || outTotal <= 0)
                return false;

            std::string rest = (closePos + 1 < line.size()) ? line.substr(closePos + 1) : std::string{};
            size_t first = rest.find_first_not_of(" \t");
            rest = (first != std::string::npos) ? rest.substr(first) : std::string{};

            if (rest.starts_with("Building ") || rest.starts_with("Linking "))
            {
                const size_t lastSlash = rest.find_last_of("/\\");
                std::string target = (lastSlash != std::string::npos) ? rest.substr(lastSlash + 1) : rest;
                if (target.size() > 2 && target.ends_with(".o"))
                    target.resize(target.size() - 2);
                const char *verb = rest.starts_with("Linking ") ? "Linking " : "Compiling ";
                outShortDesc = std::string(verb) + target;
            }
            else
            {
                outShortDesc = rest.size() > 48 ? rest.substr(0, 48) + "..." : rest;
            }
            return true;
        }

        int RunShellCommand(const std::string &cmd, const std::function<void(const std::string &)> &onLine = nullptr)
        {
            if (!onLine)
            {
#ifdef _WIN32
                const std::string wrapped = "\"" + cmd + "\"";
                return std::system(wrapped.c_str());
#else
                return std::system(cmd.c_str());
#endif
            }

            auto dispatchLine = [&](std::string &buf)
            {
                while (!buf.empty() && (buf.back() == '\r' || buf.back() == '\n'))
                    buf.pop_back();
                if (!buf.empty())
                    onLine(buf);
                buf.clear();
            };

#ifdef _WIN32
            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;
            sa.lpSecurityDescriptor = nullptr;

            HANDLE hRead = nullptr;
            HANDLE hWrite = nullptr;
            if (!CreatePipe(&hRead, &hWrite, &sa, 0))
            {
                const std::string wrapped = "\"" + cmd + "\"";
                return std::system(wrapped.c_str());
            }

            SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
            HANDLE hNullIn = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

            STARTUPINFOA si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = (hNullIn != INVALID_HANDLE_VALUE) ? hNullIn : nullptr;
            si.hStdOutput = hWrite;
            si.hStdError = hWrite;

            PROCESS_INFORMATION pi{};
            std::string cmdLine = "cmd.exe /c \"" + cmd + "\"";
            const BOOL created = CreateProcessA(
                nullptr,
                cmdLine.data(),
                nullptr,
                nullptr,
                TRUE,
                CREATE_NO_WINDOW,
                nullptr,
                nullptr,
                &si,
                &pi);

            // Close parent copies of write/stdin handles immediately so ReadFile terminates when child exits.
            CloseHandle(hWrite);
            if (hNullIn != INVALID_HANDLE_VALUE)
                CloseHandle(hNullIn);

            if (!created)
            {
                CloseHandle(hRead);
                return -1;
            }

            std::string lineBuf;
            std::array<char, 4096> chunk{};
            DWORD bytesRead = 0;
            while (ReadFile(hRead, chunk.data(), static_cast<DWORD>(chunk.size()), &bytesRead, nullptr) && bytesRead > 0)
            {
                for (DWORD i = 0; i < bytesRead; ++i)
                {
                    const char c = chunk[i];
                    if (c == '\n' || c == '\r')
                        dispatchLine(lineBuf);
                    else
                        lineBuf.push_back(c);
                }
            }
            dispatchLine(lineBuf);

            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);

            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            CloseHandle(hRead);
            return static_cast<int>(exitCode);
#else
            const std::string redirCmd = cmd + " 2>&1";
            FILE *pipe = popen(redirCmd.c_str(), "r");
            if (!pipe)
                return std::system(cmd.c_str());

            std::string lineBuf;
            std::array<char, 4096> chunk{};
            while (fgets(chunk.data(), static_cast<int>(chunk.size()), pipe) != nullptr)
            {
                lineBuf += chunk.data();
                if (!lineBuf.empty() && (lineBuf.back() == '\n' || lineBuf.back() == '\r'))
                    dispatchLine(lineBuf);
            }
            dispatchLine(lineBuf);
            return pclose(pipe);
#endif
        }

        std::string MapAndroidAbiToDotNetRid(const std::string &abi)
        {
            if (abi == "arm64-v8a") return "linux-bionic-arm64";
            if (abi == "x86_64")    return "linux-bionic-x64";
            if (abi == "armeabi-v7a") return "linux-bionic-arm";
            if (abi == "x86")       return "linux-bionic-x86";
            return {};
        }
    }

    std::string GamePackager::SanitizeExecutableName(const std::string &name)
    {
        std::string out;
        out.reserve(name.size());
        for (unsigned char c : name)
        {
            if (std::isalnum(c) || c == '_' || c == '-' || c == '.')
                out.push_back(static_cast<char>(c));
            else if (std::isspace(c))
                out.push_back('_');
        }
        return out.empty() ? std::string("IgniteGame") : out;
    }

    std::string GamePackager::SanitizeApplicationId(const std::string &name)
    {
        std::string seg;
        for (unsigned char c : name)
        {
            if (std::isalnum(c))
                seg.push_back(static_cast<char>(std::tolower(c)));
        }
        if (seg.empty() || !std::isalpha(static_cast<unsigned char>(seg.front())))
            seg = "game" + seg;
        return "com.ignite." + seg;
    }

    std::string GamePackager::PlatformToString(PackageTargetPlatform platform)
    {
        switch (platform)
        {
            case PackageTargetPlatform::Android: return "android";
            case PackageTargetPlatform::Windows:
            default:                             return "windows";
        }
    }

    std::filesystem::path GamePackager::GetDefaultOutputDirectory(const Project *project, PackageTargetPlatform platform)
    {
        if (!project)
            return {};
        const std::filesystem::path &projDir = project->GetDirectory();
        if (projDir.empty())
            return {};
        return projDir / "build" / PlatformToString(platform);
    }

    AndroidToolchainPaths GamePackager::DiscoverAndroidToolchain(const AndroidPackageConfig &config)
    {
        AndroidToolchainPaths paths;
        std::error_code ec;

        auto firstExistingDir = [&](std::initializer_list<std::filesystem::path> candidates) -> std::filesystem::path
        {
            for (const auto &c : candidates)
            {
                if (!c.empty() && std::filesystem::is_directory(c, ec))
                    return std::filesystem::weakly_canonical(c, ec);
            }
            return {};
        };

        auto envPath = [](const char *name) -> std::filesystem::path
        {
            const char *val = std::getenv(name);
            return (val && val[0] != '\0') ? std::filesystem::path(val) : std::filesystem::path{};
        };

        paths.sdkRoot = firstExistingDir({
            config.sdkRoot,
            envPath("ANDROID_HOME"),
            envPath("ANDROID_SDK_ROOT"),
            "D:/Devkit/Android/SDK"
        });

        if (!paths.sdkRoot.empty())
        {
            paths.ndkRoot = firstExistingDir({
                config.ndkRoot,
                envPath("ANDROID_NDK_HOME"),
                envPath("ANDROID_NDK_ROOT"),
                FindNewestValidNdk(paths.sdkRoot / "ndk")
            });

            const std::filesystem::path cmakeDir = FindNewestSubdirectory(paths.sdkRoot / "cmake");
            if (!cmakeDir.empty())
            {
#ifdef _WIN32
                const std::filesystem::path cm = cmakeDir / "bin" / "cmake.exe";
                const std::filesystem::path nj = cmakeDir / "bin" / "ninja.exe";
#else
                const std::filesystem::path cm = cmakeDir / "bin" / "cmake";
                const std::filesystem::path nj = cmakeDir / "bin" / "ninja";
#endif
                if (std::filesystem::is_regular_file(cm, ec)) paths.cmakeExe = cm;
                if (std::filesystem::is_regular_file(nj, ec)) paths.ninjaExe = nj;
            }

#ifdef _WIN32
            const std::filesystem::path adb = paths.sdkRoot / "platform-tools" / "adb.exe";
#else
            const std::filesystem::path adb = paths.sdkRoot / "platform-tools" / "adb";
#endif
            if (std::filesystem::is_regular_file(adb, ec))
                paths.adbExe = adb;
        }

        // Gradle discovery (prefer 8.11+ for AGP 8.9.1 compatibility before falling back to other 8.x or 9.x)
        const std::filesystem::path gradleRoot = firstExistingDir({
            config.gradleHome,
            envPath("GRADLE_HOME"),
            "D:/Devkit/Gradle"
        });
        if (!gradleRoot.empty())
        {
#ifdef _WIN32
            const char *gradleBin = "gradle.bat";
#else
            const char *gradleBin = "gradle";
#endif
            if (std::filesystem::is_regular_file(gradleRoot / "bin" / gradleBin, ec))
            {
                paths.gradleExe = gradleRoot / "bin" / gradleBin;
            }
            else if (std::filesystem::is_directory(gradleRoot / "wrapper" / "dists", ec))
            {
                struct GradleCandidate
                {
                    int tier = 0;
                    int major = 0;
                    int minor = 0;
                    int patch = 0;
                    std::filesystem::path exe;
                };
                std::vector<GradleCandidate> candidates;
                for (const auto &entry : std::filesystem::recursive_directory_iterator(gradleRoot / "wrapper" / "dists", std::filesystem::directory_options::skip_permission_denied, ec))
                {
                    if (ec || !entry.is_regular_file(ec) || !CaseInsensitiveEqual(entry.path().filename().string(), gradleBin))
                        continue;

                    GradleCandidate cand;
                    cand.exe = entry.path();
                    if (ParseGradleVersion(cand.exe, cand.major, cand.minor, cand.patch))
                    {
                        if (cand.major == 8 && cand.minor >= 11)
                            cand.tier = 3;
                        else if (cand.major == 8)
                            cand.tier = 2;
                        else
                            cand.tier = 1;
                    }
                    candidates.push_back(std::move(cand));
                }

                if (!candidates.empty())
                {
                    auto best = std::max_element(candidates.begin(), candidates.end(), [](const GradleCandidate &a, const GradleCandidate &b)
                    {
                        if (a.tier != b.tier) return a.tier < b.tier;
                        if (a.major != b.major) return a.major < b.major;
                        if (a.minor != b.minor) return a.minor < b.minor;
                        if (a.patch != b.patch) return a.patch < b.patch;
                        return a.exe.generic_string() < b.exe.generic_string();
                    });
                    paths.gradleExe = best->exe;
                }
            }
        }

        // JDK discovery: explicit config overrides; otherwise prefer JDK 17-21 (best for Gradle 8.12 + AGP 8.9.1),
        // then JDK 22-23 (supported by Gradle 8.12), before falling back to newer/unversioned JDKs (e.g. JDK 25/27).
        if (!config.jdkRoot.empty() && ParseJdkMajorVersion(config.jdkRoot) != 0)
        {
            paths.jdkRoot = std::filesystem::weakly_canonical(config.jdkRoot, ec);
        }
        else
        {
            const std::filesystem::path javaHome = envPath("JAVA_HOME");
            std::vector<std::filesystem::path> rawCandidates;
            if (!javaHome.empty())
                rawCandidates.push_back(javaHome);

            auto addSubdirs = [&](const std::filesystem::path &parent, bool onlyJdkPrefix)
            {
                std::error_code dirEc;
                if (parent.empty() || !std::filesystem::is_directory(parent, dirEc))
                    return;
                for (const auto &entry : std::filesystem::directory_iterator(parent, dirEc))
                {
                    if (dirEc || !entry.is_directory(dirEc))
                        continue;
                    if (onlyJdkPrefix && !ToLowerCopy(entry.path().filename().string()).starts_with("jdk"))
                        continue;
                    rawCandidates.push_back(entry.path());
                }
            };

            if (!gradleRoot.empty())
                addSubdirs(gradleRoot / "jdks", false);
            addSubdirs("D:/Devkit/Gradle/jdks", false);
            rawCandidates.emplace_back("D:/Devkit/Android/Android Studio/jbr");
            addSubdirs("D:/Devkit", true);
#ifdef _WIN32
            addSubdirs("C:/Program Files/Eclipse Adoptium", false);
            addSubdirs("C:/Program Files/Java", false);
            addSubdirs("C:/Program Files/Microsoft", false);
#endif

            struct JdkCandidate
            {
                int tier = 0;
                int major = 0;
                bool isJavaHome = false;
                std::filesystem::path root;
            };
            std::vector<JdkCandidate> validJdks;
            for (const auto &raw : rawCandidates)
            {
                std::error_code candEc;
                if (raw.empty() || !std::filesystem::is_directory(raw, candEc))
                    continue;
                const std::filesystem::path canon = std::filesystem::weakly_canonical(raw, candEc);
                if (candEc || canon.empty())
                    continue;

                const bool dup = std::any_of(validJdks.begin(), validJdks.end(), [&](const JdkCandidate &existing)
                {
                    return PathsEqualCrossPlatform(existing.root, canon);
                });
                if (dup)
                    continue;

                const int major = ParseJdkMajorVersion(canon);
                if (major == 0)
                    continue;

                JdkCandidate cand;
                cand.root = canon;
                cand.major = major;
                cand.isJavaHome = !javaHome.empty() && PathsEqualCrossPlatform(canon, javaHome);
                if (major >= 17 && major <= 21)
                    cand.tier = 3;
                else if (major >= 22 && major <= 23)
                    cand.tier = 2;
                else if (major == -1)
                    cand.tier = 1;
                else
                    cand.tier = 0;

                validJdks.push_back(std::move(cand));
            }

            if (!validJdks.empty())
            {
                auto best = std::max_element(validJdks.begin(), validJdks.end(), [](const JdkCandidate &a, const JdkCandidate &b)
                {
                    if (a.tier != b.tier) return a.tier < b.tier;
                    if (a.tier == 0 && a.isJavaHome != b.isJavaHome) return !a.isJavaHome && b.isJavaHome;
                    if (a.major != b.major) return a.major < b.major;
                    return a.root.generic_string() < b.root.generic_string();
                });
                paths.jdkRoot = best->root;
            }
        }

        // .NET CLI discovery
#ifdef _WIN32
        for (const auto &cand : { std::filesystem::path("C:/Program Files/dotnet/dotnet.exe") })
        {
            if (std::filesystem::is_regular_file(cand, ec))
            {
                paths.dotnetExe = cand;
                break;
            }
        }
        if (paths.dotnetExe.empty())
            paths.dotnetExe = "dotnet";
#else
        paths.dotnetExe = "dotnet";
#endif

        return paths;
    }

    bool GamePackager::IsPathEqualOrSubdir(const std::filesystem::path &candidate, const std::filesystem::path &base)
    {
        if (candidate.empty() || base.empty())
            return false;

        const std::filesystem::path normCand = NormalizePathForComparison(candidate);
        const std::filesystem::path normBase = NormalizePathForComparison(base);

#ifdef _WIN32
        const std::string candRoot = normCand.root_name().string();
        const std::string baseRoot = normBase.root_name().string();
        if (!CaseInsensitiveEqual(candRoot, baseRoot))
            return false;
#else
        if (normCand.root_name() != normBase.root_name())
            return false;
#endif

        if (PathsEqualCrossPlatform(normCand, normBase))
            return true;

        std::error_code ec;
        const std::filesystem::path rel = std::filesystem::relative(normCand, normBase, ec);
        if (ec || rel.empty())
            return false;

        if (rel == ".")
            return true;

        const std::string firstSeg = rel.begin()->string();
        return firstSeg != ".." && !rel.is_absolute();
    }

    std::filesystem::path GamePackager::FindRuntimeBinaryDirectory(const std::filesystem::path &hintDir)
    {
        return FindRuntimeBinaryDirectory(hintDir, ProjectConfiguration::Debug);
    }

    std::filesystem::path GamePackager::FindRuntimeBinaryDirectory(const std::filesystem::path &hintDir, ProjectConfiguration configuration)
    {
        std::error_code ec;
        const std::string configStr = Project::ConfigurationToString(configuration);
        std::vector<std::filesystem::path> candidates;

        if (!hintDir.empty())
            candidates.push_back(hintDir);

        const std::filesystem::path exeDir = GetCurrentExecutableDirectory();
        const std::filesystem::path cwd = std::filesystem::current_path(ec);

        auto addConfigCandidatesFrom = [&](const std::filesystem::path &start)
        {
            std::filesystem::path cur = start;
            for (int i = 0; i < 6 && !cur.empty(); ++i)
            {
                candidates.push_back(cur / "bin" / configStr);
                cur = cur.parent_path();
            }
        };
        addConfigCandidatesFrom(exeDir);
        addConfigCandidatesFrom(cwd);

        const std::string exeDirName = exeDir.filename().string();
        const bool isStandaloneLayout = !std::filesystem::exists(exeDir.parent_path() / "Debug", ec)
            && !std::filesystem::exists(exeDir.parent_path() / "Release", ec)
            && !std::filesystem::exists(exeDir.parent_path() / "Shipping", ec);
        if (CaseInsensitiveEqual(exeDirName, configStr) || isStandaloneLayout)
        {
            candidates.push_back(exeDir);
        }

        for (const auto &dir : candidates)
        {
            if (!dir.empty() && std::filesystem::exists(dir / "Ignite.Runtime.exe", ec))
            {
                return std::filesystem::weakly_canonical(dir, ec);
            }
        }
        return {};
    }

    namespace
    {
        bool StageMobileCSharpRuntime(Project *project,
            const PackageBuildConfig &config,
            const AndroidToolchainPaths &toolchain,
            const std::filesystem::path &repoRoot,
            const std::filesystem::path &outDir,
            const std::vector<std::string> &abis,
            const std::filesystem::path &jniLibsRoot,
            const std::filesystem::path &csharpBinDir,
            float progressStart,
            float progressEnd,
            PackageBuildResult &result)
        {
            std::error_code ec;
            const std::filesystem::path mochiCsproj = repoRoot / "thirdparty" / "MochiSharp" / "MochiSharp.Managed" / "MochiSharp.Managed.csproj";
            const std::filesystem::path scriptEngineCsproj = repoRoot / "scriptengine" / "Ignite.ScriptEngine.csproj";
            if (!std::filesystem::is_regular_file(mochiCsproj, ec) || !std::filesystem::is_regular_file(scriptEngineCsproj, ec))
            {
                result.errorMessage = "MochiSharp.Managed.csproj or Ignite.ScriptEngine.csproj not found for mobile C# runtime staging.";
                return false;
            }

            const std::filesystem::path hostWorkDir = outDir / "android_dotnet_host";
            std::filesystem::create_directories(hostWorkDir, ec);
            const std::filesystem::path collectorCsproj = hostWorkDir / "IgniteMobileHost.csproj";
            const std::filesystem::path collectorProgram = hostWorkDir / "Program.cs";

            {
                std::ofstream csprojOut(collectorCsproj, std::ios::trunc);
                csprojOut << "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
                          << "  <PropertyGroup>\n"
                          << "    <OutputType>Exe</OutputType>\n"
                          << "    <TargetFramework>net10.0</TargetFramework>\n"
                          << "    <SelfContained>true</SelfContained>\n"
                          << "    <PublishTrimmed>false</PublishTrimmed>\n"
                          << "    <EnableDynamicLoading>true</EnableDynamicLoading>\n"
                          << "    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>\n"
                          << "    <ImplicitUsings>enable</ImplicitUsings>\n"
                          << "    <Nullable>enable</Nullable>\n"
                          << "  </PropertyGroup>\n"
                          << "  <ItemGroup>\n"
                          << "    <ProjectReference Include=\"" << mochiCsproj.string() << "\" />\n"
                          << "    <ProjectReference Include=\"" << scriptEngineCsproj.string() << "\" />\n"
                          << "  </ItemGroup>\n"
                          << "</Project>\n";
            }
            {
                std::ofstream progOut(collectorProgram, std::ios::trunc);
                progOut << "internal static class Program { private static void Main() {} }\n";
            }

            const std::string dotnetCfg = config.android.releaseBuild ? "Release" : "Debug";
            std::filesystem::create_directories(csharpBinDir, ec);
            bool sharedScriptEngineCopied = false;
            const bool multiAbi = abis.size() > 1;

            const size_t abiCount = std::max<size_t>(1, abis.size());
            for (size_t abiIdx = 0; abiIdx < abis.size(); ++abiIdx)
            {
                const std::string &abi = abis[abiIdx];
                const std::string rid = MapAndroidAbiToDotNetRid(abi);
                if (rid.empty())
                {
                    result.errorMessage = "Unsupported Android ABI for .NET CoreCLR runtime: " + abi;
                    return false;
                }

                const float abiProgress = progressStart + (progressEnd - progressStart) * (static_cast<float>(abiIdx) / static_cast<float>(abiCount));
                EmitProgress(config, std::format("Publishing .NET CoreCLR runtime ({})...", abi), abiProgress);
                EmitLog(config, PackageLogLevel::Info, std::format("[GamePackager] Publishing self-contained .NET runtime for {} ({})...", abi, rid));

                const std::filesystem::path pubDir = hostWorkDir / "publish" / abi;
                const std::string pubCmd = std::format(
                    "\"{}\" publish \"{}\" -c {} -r {} --self-contained true -o \"{}\" --nologo -v:minimal",
                    toolchain.dotnetExe.string(),
                    collectorCsproj.string(),
                    dotnetCfg,
                    rid,
                    pubDir.string());

                const int pubRc = RunShellCommand(pubCmd, [&](const std::string &line)
                {
                    EmitLog(config, ClassifyToolLogLevel(line), "[dotnet/" + abi + "] " + line);
                });
                if (pubRc != 0)
                {
                    result.errorMessage = "dotnet publish failed for RID: " + rid;
                    return false;
                }

                const std::filesystem::path abiManagedDir = multiAbi ? (csharpBinDir / abi) : csharpBinDir;
                std::filesystem::create_directories(abiManagedDir, ec);

                // Copy CoreCLR native shared libraries (.so) into jniLibs/<abi>/
                // and ABI-specific managed BCL + host configs into Bin/<abi>/ (or Bin/ for single-ABI).
                for (const auto &entry : std::filesystem::directory_iterator(pubDir, ec))
                {
                    if (ec || !entry.is_regular_file(ec))
                        continue;
                    const std::string filename = entry.path().filename().string();
                    const std::string ext = entry.path().extension().string();
                    if (ext == ".so")
                    {
                        CopySingleFile(entry.path(), jniLibsRoot / abi / filename, result, ec);
                    }
                    else if (ext == ".dll" || filename.ends_with(".json"))
                    {
                        // Rename IgniteMobileHost.runtimeconfig.json -> MochiSharp.Managed.runtimeconfig.json
                        // so hostfxr loads self-contained BCL directly from the managed directory without shared/ lookup.
                        if (filename == "IgniteMobileHost.runtimeconfig.json")
                            CopySingleFile(entry.path(), abiManagedDir / "MochiSharp.Managed.runtimeconfig.json", result, ec);
                        else if (filename == "IgniteMobileHost.deps.json")
                            CopySingleFile(entry.path(), abiManagedDir / "MochiSharp.Managed.deps.json", result, ec);
                        else if (!filename.starts_with("IgniteMobileHost"))
                            CopySingleFile(entry.path(), abiManagedDir / filename, result, ec);

                        if (multiAbi && !sharedScriptEngineCopied && filename == "Ignite.ScriptEngine.dll")
                        {
                            CopySingleFile(entry.path(), csharpBinDir / filename, result, ec);
                            sharedScriptEngineCopied = true;
                        }
                    }
                }
            }

            // Include the project's compiled C# script assembly under Bin/<Config>/
            const ProjectConfiguration targetConfig = project->GetConfiguration();
            const std::string configStr = Project::ConfigurationToString(targetConfig);
            const std::filesystem::path scriptBinDir = project->GetScriptBinDirectory();
            const std::filesystem::path configScriptBin = scriptBinDir / configStr;
            if (std::filesystem::is_directory(configScriptBin, ec))
            {
                CopyDirectoryFiltered(configScriptBin, csharpBinDir / configStr, outDir, result, ec);
            }
            const std::filesystem::path projDll = project->GetScriptModulePath();
            if (std::filesystem::is_regular_file(projDll, ec))
            {
                CopySingleFile(projDll, csharpBinDir / projDll.filename(), result, ec);
            }

            return true;
        }

        PackageBuildResult PackageForAndroid(Project *project, const PackageBuildConfig &config)
        {
            PackageBuildResult result;
            std::error_code ec;

            const std::filesystem::path outDir = NormalizePathForComparison(config.outputDirectory);
            if (outDir.empty())
            {
                result.errorMessage = "Failed to resolve Android package output directory.";
                return result;
            }

            const std::filesystem::path canonProjDir = NormalizePathForComparison(project->GetDirectory());
            if (PathsEqualCrossPlatform(outDir, canonProjDir) ||
                GamePackager::IsPathEqualOrSubdir(outDir, project->GetAssetDirectory()) ||
                GamePackager::IsPathEqualOrSubdir(outDir, project->GetScriptsDirectory()) ||
                GamePackager::IsPathEqualOrSubdir(outDir, project->GetScriptBinDirectory()))
            {
                result.errorMessage = "Output directory cannot be the project root or inside Assets, Scripts, or Bin.";
                return result;
            }

            EmitProgress(config, "Discovering Android toolchain...", 0.02f);
            const AndroidToolchainPaths toolchain = GamePackager::DiscoverAndroidToolchain(config.android);
            if (toolchain.sdkRoot.empty())
            {
                result.errorMessage = "Could not locate Android SDK (checked config.android.sdkRoot, ANDROID_HOME, and D:/Devkit/Android/SDK).";
                return result;
            }

            std::filesystem::path slnxPath = FindRepoSolutionUpwards(GetCurrentExecutableDirectory());
            if (slnxPath.empty())
                slnxPath = FindRepoSolutionUpwards(std::filesystem::current_path(ec));
            if (slnxPath.empty())
            {
                result.errorMessage = "Could not locate Ignite repository root (IGN.slnx) for Android template and CMakeLists.";
                return result;
            }
            const std::filesystem::path repoRoot = slnxPath.parent_path();
            const std::filesystem::path templateDir = repoRoot / "ignite" / "android" / "template";
            const std::filesystem::path androidCmakeDir = repoRoot / "ignite" / "android";
            if (!std::filesystem::is_directory(templateDir, ec))
            {
                result.errorMessage = "Android Gradle template directory missing: " + templateDir.string();
                return result;
            }

            std::filesystem::create_directories(outDir, ec);
            if (ec)
            {
                result.errorMessage = "Failed to create output directory: " + ec.message();
                return result;
            }
            result.outputDirectory = outDir;

            if (config.buildScriptAssembly && std::filesystem::exists(project->GetSolutionFilepath(), ec))
            {
                EmitProgress(config, "Building C# script assembly...", 0.05f);
                EmitLog(config, PackageLogLevel::Info, "[GamePackager] Building project C# script assembly...");
                project->IsCoreDependenciesUpToDate();
                if (!project->BuildSolution(false))
                {
                    result.errorMessage = "Failed to build project C# script assembly before Android export.";
                    return result;
                }
            }

            const ProjectInfo &info = project->GetInfo();
            const std::string gameStem = GamePackager::SanitizeExecutableName(config.executableName.empty() ? info.name : config.executableName);
            const std::string appId = config.android.applicationId.empty()
                ? GamePackager::SanitizeApplicationId(info.name)
                : config.android.applicationId;

            std::vector<std::string> abis = config.android.abis;
            if (abis.empty())
                abis = { "arm64-v8a", "x86_64" };

            std::string abiFiltersLiteral;
            for (size_t i = 0; i < abis.size(); ++i)
            {
                if (i > 0) abiFiltersLiteral += ", ";
                abiFiltersLiteral += "\"" + abis[i] + "\"";
            }

            const std::filesystem::path androidProjDir = outDir / "android_project";
            result.androidProjectDir = androidProjDir;
            std::filesystem::create_directories(androidProjDir, ec);

            const std::filesystem::path sdlJavaDir = repoRoot / "thirdparty" / "SDL3" / "android-project" / "app" / "src" / "main" / "java";
            const std::filesystem::path fmodJarPath = repoRoot / "thirdparty" / "FMOD" / "lib" / "android" / "fmod.jar";

            const std::string ndkVersionLine = !toolchain.ndkRoot.empty()
                ? ("    ndkVersion = \"" + toolchain.ndkRoot.filename().string() + "\"\n")
                : std::string{};

            const std::vector<std::pair<std::string, std::string>> replacements = {
                { "@PROJECT_NAME@", gameStem },
                { "@APP_NAME@", info.name.empty() ? gameStem : info.name },
                { "@APPLICATION_ID@", appId },
                { "@MIN_SDK@", std::to_string(config.android.minSdk) },
                { "@TARGET_SDK@", std::to_string(config.android.targetSdk) },
                { "@COMPILE_SDK@", std::to_string(config.android.compileSdk) },
                { "@NDK_VERSION_LINE@", ndkVersionLine },
                { "@VERSION_CODE@", std::to_string(config.android.versionCode) },
                { "@VERSION_NAME@", config.android.versionName.empty() ? "1.0.0" : config.android.versionName },
                { "@ABI_FILTERS@", abiFiltersLiteral },
                { "@SDL3_JAVA_DIR@", sdlJavaDir.generic_string() },
                { "@FMOD_JAR_PATH@", fmodJarPath.generic_string() }
            };

            // 1. Stage Gradle template project
            EmitProgress(config, "Staging Android Gradle template...", 0.10f);
            for (const auto &entry : std::filesystem::recursive_directory_iterator(templateDir, ec))
            {
                if (ec) break;
                const std::filesystem::path rel = std::filesystem::relative(entry.path(), templateDir, ec);
                if (ec) continue;
                const std::filesystem::path dst = androidProjDir / rel;
                if (entry.is_directory(ec))
                    std::filesystem::create_directories(dst, ec);
                else if (entry.is_regular_file(ec))
                    CopyTemplateFileWithReplacements(entry.path(), dst, replacements, result, ec);
            }

            {
                std::ofstream lp(androidProjDir / "local.properties", std::ios::trunc);
                lp << "sdk.dir=" << EscapeForPropertiesFile(toolchain.sdkRoot) << "\n";
            }

            // 2. Stage mobile .NET C# runtime (CoreCLR linux-bionic .so + BCL + MochiSharp.Managed + Ignite.ScriptEngine + project DLL)
            const std::filesystem::path jniLibsRoot = androidProjDir / "app" / "src" / "main" / "jniLibs";
            const std::filesystem::path csharpBinDir = outDir / "android_csharp_bin";
            if (config.android.includeCSharpRuntime)
            {
                if (!StageMobileCSharpRuntime(project, config, toolchain, repoRoot, outDir, abis, jniLibsRoot, csharpBinDir, 0.12f, 0.25f, result))
                    return result;
            }

            // 3. Pack project + engine resources (+ pre-compiled SPIR-V shaders + staged Bin/) into assets/game.ignpak
            EmitProgress(config, "Packing assets into game.ignpak...", 0.26f);
            EmitLog(config, PackageLogLevel::Info, "[GamePackager] Building assets/game.ignpak...");
            const std::filesystem::path projFilepath = project->GetFilepath();
            if (!projFilepath.empty())
                project->Serialize(projFilepath);

            std::filesystem::path resourcesSrc = repoRoot / "bin" / Project::ConfigurationToString(project->GetConfiguration()) / "resources";
            if (!std::filesystem::is_directory(resourcesSrc, ec))
                resourcesSrc = repoRoot / "ignite" / "editor" / "resources";

            AssetPackBuildConfig packCfg;
            packCfg.outputPackPath = androidProjDir / "app" / "src" / "main" / "assets" / "game.ignpak";
            packCfg.engineResourcesDir = resourcesSrc;
            packCfg.includeEngineResources = true;
            packCfg.includeShaderSources = false;
            packCfg.compress = true;
            if (config.android.includeCSharpRuntime && std::filesystem::is_directory(csharpBinDir, ec))
            {
                packCfg.extraDirectories.emplace_back("Bin", csharpBinDir);
            }

            const AssetPackBuildResult packRes = AssetPackager::BuildPack(project, packCfg);
            if (!packRes.success)
            {
                result.errorMessage = "Asset pack build failed: " + packRes.errorMessage;
                return result;
            }
            EmitProgress(config, "Packed assets into game.ignpak.", 0.35f);
            result.assetPackPath = packRes.outputPackPath;
            ++result.filesCopied;
            result.totalBytesCopied += packRes.packedBytes;

            // 4. Stage FMOD Android shared libraries per ABI
            EmitProgress(config, "Staging FMOD Android libraries...", 0.36f);
            for (const std::string &abi : abis)
            {
                const std::filesystem::path fmodSo = repoRoot / "thirdparty" / "FMOD" / "lib" / "android" / abi / "libfmod.so";
                if (std::filesystem::is_regular_file(fmodSo, ec))
                    CopySingleFile(fmodSo, jniLibsRoot / abi / "libfmod.so", result, ec);
            }

            // 5. Native runtime libraries (prebuilt or cross-compiled via NDK CMake + Ninja)
            if (!config.android.prebuiltJniLibsDir.empty() && std::filesystem::is_directory(config.android.prebuiltJniLibsDir, ec))
            {
                CopyDirectoryFiltered(config.android.prebuiltJniLibsDir, jniLibsRoot, outDir, result, ec);
            }
            else if (config.android.buildNativeLibraries)
            {
                if (toolchain.ndkRoot.empty() || toolchain.cmakeExe.empty() || toolchain.ninjaExe.empty())
                {
                    result.errorMessage = "Android NDK, CMake, or Ninja not found under SDK: " + toolchain.sdkRoot.string();
                    return result;
                }

                const std::filesystem::path toolchainFile = toolchain.ndkRoot / "build" / "cmake" / "android.toolchain.cmake";
                const std::string cmakeBuildType = config.android.releaseBuild ? "Release" : "Debug";
                const float nativeStart = 0.38f;
                const float nativeEnd = config.android.buildApk ? 0.80f : 0.98f;
                const float abiSpan = (nativeEnd - nativeStart) / static_cast<float>(std::max<size_t>(1, abis.size()));

                for (size_t abiIdx = 0; abiIdx < abis.size(); ++abiIdx)
                {
                    const std::string &abi = abis[abiIdx];
                    const float abiBase = nativeStart + abiSpan * static_cast<float>(abiIdx);
                    const float cfgEnd = abiBase + abiSpan * 0.10f;
                    const float buildEnd = abiBase + abiSpan;

                    const std::filesystem::path buildDir = outDir / "android_native_build" / abi;
                    std::filesystem::create_directories(buildDir, ec);

                    const std::string cfgCmd = std::format(
                        "\"{}\" -G Ninja -S \"{}\" -B \"{}\" "
                        "-DCMAKE_TOOLCHAIN_FILE=\"{}\" "
                        "-DCMAKE_MAKE_PROGRAM=\"{}\" "
                        "-DANDROID_ABI={} "
                        "-DANDROID_PLATFORM=android-{} "
                        "-DCMAKE_BUILD_TYPE={}",
                        toolchain.cmakeExe.string(),
                        androidCmakeDir.string(),
                        buildDir.string(),
                        toolchainFile.string(),
                        toolchain.ninjaExe.string(),
                        abi,
                        config.android.minSdk,
                        cmakeBuildType);

                    EmitProgress(config, std::format("Configuring CMake ({})...", abi), abiBase);
                    EmitLog(config, PackageLogLevel::Info, std::format("[GamePackager] Configuring Android native build ({})...", abi));
                    const int cfgRc = RunShellCommand(cfgCmd, [&](const std::string &line)
                    {
                        EmitLog(config, ClassifyToolLogLevel(line), "[CMake/" + abi + "] " + line);
                        if (line.starts_with("-- "))
                        {
                            std::string trimmed = line.substr(3);
                            if (trimmed.size() > 56)
                                trimmed = trimmed.substr(0, 56) + "...";
                            EmitProgress(config, std::format("CMake ({}): {}", abi, trimmed), abiBase + (cfgEnd - abiBase) * 0.5f);
                        }
                    });
                    if (cfgRc != 0)
                    {
                        result.errorMessage = "CMake configure failed for Android ABI: " + abi;
                        return result;
                    }

                    const std::string buildCmd = std::format("\"{}\" --build \"{}\" --target ignite_runtime --parallel 6",
                        toolchain.cmakeExe.string(), buildDir.string());
                    EmitProgress(config, std::format("Building libignite_runtime.so ({})...", abi), cfgEnd);
                    EmitLog(config, PackageLogLevel::Info, std::format("[GamePackager] Building libignite_runtime.so ({})...", abi));
                    const int buildRc = RunShellCommand(buildCmd, [&](const std::string &line)
                    {
                        EmitLog(config, ClassifyToolLogLevel(line), "[Ninja/" + abi + "] " + line);
                        int cur = 0;
                        int total = 0;
                        std::string shortDesc;
                        if (ParseNinjaProgress(line, cur, total, shortDesc))
                        {
                            const float frac = std::clamp(static_cast<float>(cur) / static_cast<float>(total), 0.0f, 1.0f);
                            const float prog = cfgEnd + (buildEnd - cfgEnd) * frac;
                            EmitProgress(config, std::format("Building ({}) [{}/{}] {}", abi, cur, total, shortDesc), prog);
                        }
                    });
                    if (buildRc != 0)
                    {
                        result.errorMessage = "NDK build failed for Android ABI: " + abi;
                        return result;
                    }

                    for (const auto &entry : std::filesystem::recursive_directory_iterator(buildDir, ec))
                    {
                        if (!ec && entry.is_regular_file(ec) && entry.path().extension() == ".so")
                            CopySingleFile(entry.path(), jniLibsRoot / abi / entry.path().filename(), result, ec);
                    }
                }
            }

            // 6. Build APK via Gradle (if requested)
            if (config.android.buildApk)
            {
                if (toolchain.gradleExe.empty())
                {
                    result.errorMessage = "Gradle executable not found (checked GRADLE_HOME and D:/Devkit/Gradle). Set buildApk=false to export the Android Studio project only.";
                    return result;
                }

                const std::string task = config.android.releaseBuild ? "assembleRelease" : "assembleDebug";
                std::string envPrefix;
#ifdef _WIN32
                if (!toolchain.jdkRoot.empty())
                    envPrefix += std::format("set \"JAVA_HOME={}\" && ", toolchain.jdkRoot.string());
                envPrefix += std::format("set \"ANDROID_HOME={}\" && ", toolchain.sdkRoot.string());
                const std::string gradleCmd = std::format("{}cd /d \"{}\" && \"{}\" {} --no-daemon --console=plain",
                    envPrefix, androidProjDir.string(), toolchain.gradleExe.string(), task);
#else
                if (!toolchain.jdkRoot.empty())
                    envPrefix += std::format("JAVA_HOME=\"{}\" ", toolchain.jdkRoot.string());
                envPrefix += std::format("ANDROID_HOME=\"{}\" ", toolchain.sdkRoot.string());
                const std::string gradleCmd = std::format("cd \"{}\" && {}\"{}\" {} --no-daemon --console=plain",
                    androidProjDir.string(), envPrefix, toolchain.gradleExe.string(), task);
#endif

                EmitProgress(config, std::format("Running Gradle {}...", task), 0.80f);
                EmitLog(config, PackageLogLevel::Info, std::format("[GamePackager] Running Gradle {} (JDK: {}, Gradle: {})...",
                    task, toolchain.jdkRoot.string(), toolchain.gradleExe.string()));

                int gradleTaskIdx = 0;
                constexpr int kEstimatedGradleTasks = 34;
                const int gradleRc = RunShellCommand(gradleCmd, [&](const std::string &line)
                {
                    EmitLog(config, ClassifyToolLogLevel(line), "[Gradle] " + line);
                    constexpr std::string_view kTaskPrefix = "> Task ";
                    if (line.starts_with(kTaskPrefix))
                    {
                        ++gradleTaskIdx;
                        std::string taskName = line.substr(kTaskPrefix.size());
                        const size_t spacePos = taskName.find(' ');
                        if (spacePos != std::string::npos)
                            taskName = taskName.substr(0, spacePos);
                        const float frac = std::clamp(static_cast<float>(gradleTaskIdx) / static_cast<float>(kEstimatedGradleTasks), 0.0f, 1.0f);
                        const float prog = std::min(0.97f, 0.80f + 0.17f * frac);
                        EmitProgress(config, std::format("Gradle: {}", taskName), prog);
                    }
                });
                if (gradleRc != 0)
                {
                    result.errorMessage = "Gradle " + task + " failed. Check build output in " + androidProjDir.string();
                    return result;
                }

                EmitProgress(config, "Finalizing APK output...", 0.99f);
                const std::filesystem::path apkDir = androidProjDir / "app" / "build" / "outputs" / "apk" / (config.android.releaseBuild ? "release" : "debug");
                for (const auto &entry : std::filesystem::directory_iterator(apkDir, ec))
                {
                    if (!ec && entry.is_regular_file(ec) && entry.path().extension() == ".apk")
                    {
                        const std::filesystem::path dstApk = outDir / (gameStem + ".apk");
                        if (CopySingleFile(entry.path(), dstApk, result, ec))
                        {
                            result.apkPath = dstApk;
                            result.executablePath = dstApk;
                            break;
                        }
                    }
                }

                if (result.apkPath.empty())
                {
                    result.errorMessage = "Gradle completed but no .apk was found under " + apkDir.string();
                    return result;
                }
            }

            result.success = true;
            EmitProgress(config, "Android package complete.", 1.0f);
            EmitLog(config, PackageLogLevel::Info, std::format("[GamePackager] Android export complete for '{}' -> '{}' (pack: {}, apk: {})",
                info.name, outDir.string(), result.assetPackPath.string(),
                result.apkPath.empty() ? "<project-only>" : result.apkPath.string()));
            return result;
        }
    }

    PackageBuildResult GamePackager::PackageProject(Project *project, const PackageBuildConfig &config)
    {
        PackageBuildResult result;

        if (!project)
        {
            result.errorMessage = "No active project provided to package.";
            return result;
        }

        PackageBuildConfig effectiveConfig = config;
        if (effectiveConfig.outputDirectory.empty())
        {
            effectiveConfig.outputDirectory = GetDefaultOutputDirectory(project, effectiveConfig.targetPlatform);
        }

        if (effectiveConfig.outputDirectory.empty())
        {
            result.errorMessage = "Output directory must not be empty.";
            return result;
        }

        if (effectiveConfig.targetPlatform == PackageTargetPlatform::Android)
        {
            return PackageForAndroid(project, effectiveConfig);
        }

        const ProjectConfiguration targetConfig = project->GetConfiguration();
        const std::string configStr = Project::ConfigurationToString(targetConfig);

        EmitProgress(effectiveConfig, "Locating Windows runtime binaries...", 0.05f);
        std::filesystem::path binDir = FindRuntimeBinaryDirectory(effectiveConfig.runtimeBinaryDirectory, targetConfig);
        if (binDir.empty() && effectiveConfig.autoBuildMissingRuntime && effectiveConfig.runtimeBinaryDirectory.empty())
        {
            std::filesystem::path slnxPath = FindRepoSolutionUpwards(GetCurrentExecutableDirectory());
            if (slnxPath.empty())
                slnxPath = FindRepoSolutionUpwards(std::filesystem::current_path());

            const std::filesystem::path msbuildExe = FindMSBuildExecutable();
            if (!slnxPath.empty() && !msbuildExe.empty())
            {
                const std::string buildCmd = std::format("\"{}\" \"{}\" /p:Configuration={} /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal",
                    msbuildExe.string(), slnxPath.string(), configStr);
                EmitProgress(effectiveConfig, std::format("Building '{}' native runtime via MSBuild...", configStr), 0.08f);
                EmitLog(effectiveConfig, PackageLogLevel::Info, std::format("[GamePackager] Building '{}' native runtime binaries via MSBuild...", configStr));
                RunShellCommand(buildCmd, [&](const std::string &line)
                {
                    EmitLog(effectiveConfig, ClassifyToolLogLevel(line), "[MSBuild] " + line);
                });
                binDir = FindRuntimeBinaryDirectory(effectiveConfig.runtimeBinaryDirectory, targetConfig);
            }
        }

        if (binDir.empty())
        {
            result.errorMessage = std::format("Could not locate Ignite.Runtime.exe for '{}' configuration.", configStr);
            return result;
        }

        std::error_code ec;
        const std::filesystem::path outDir = NormalizePathForComparison(effectiveConfig.outputDirectory);
        if (outDir.empty())
        {
            result.errorMessage = "Failed to resolve package output directory.";
            return result;
        }

        // Prevent packaging onto the project root or inside project Assets / Scripts / Bin folders
        // Uses root-name-aware check so cross-drive destinations (e.g. D:\Proj -> C:\Out) succeed cleanly.
        const std::filesystem::path canonProjDir = NormalizePathForComparison(project->GetDirectory());
        if (PathsEqualCrossPlatform(outDir, canonProjDir))
        {
            result.errorMessage = "Output directory cannot be the project root directory itself.";
            return result;
        }

        if (IsPathEqualOrSubdir(outDir, project->GetAssetDirectory()) ||
            IsPathEqualOrSubdir(outDir, project->GetScriptsDirectory()) ||
            IsPathEqualOrSubdir(outDir, project->GetScriptBinDirectory()))
        {
            result.errorMessage = "Output directory cannot be inside the project's Assets, Scripts, or Bin directory.";
            return result;
        }

        if (effectiveConfig.buildScriptAssembly && std::filesystem::exists(project->GetSolutionFilepath(), ec))
        {
            EmitProgress(effectiveConfig, "Building C# script assembly...", 0.15f);
            EmitLog(effectiveConfig, PackageLogLevel::Info, "[GamePackager] Building C# script assembly...");
            project->IsCoreDependenciesUpToDate();
            if (!project->BuildSolution(false) || !std::filesystem::exists(project->GetScriptModulePath(), ec))
            {
                result.errorMessage = std::format("Failed to build C# script assembly for '{}' configuration.", configStr);
                return result;
            }
        }

        result.outputDirectory = outDir;
        if (effectiveConfig.overwriteExisting && std::filesystem::exists(outDir, ec))
        {
            // Keep top folder, overwrite files cleanly
        }
        std::filesystem::create_directories(outDir, ec);
        if (ec)
        {
            result.errorMessage = "Failed to create output directory: " + ec.message();
            return result;
        }

        // 1. Copy runtime executable under project game name
        EmitProgress(effectiveConfig, "Copying Windows runtime executables...", 0.30f);
        const ProjectInfo &info = project->GetInfo();
        const std::string exeStem = SanitizeExecutableName(effectiveConfig.executableName.empty() ? info.name : effectiveConfig.executableName);
        const std::filesystem::path dstExe = outDir / (exeStem + ".exe");
        if (!CopySingleFile(binDir / "Ignite.Runtime.exe", dstExe, result, ec))
        {
            result.errorMessage = "Failed to copy Ignite.Runtime.exe: " + ec.message();
            return result;
        }
        result.executablePath = dstExe;

        // Optional dedicated server binary
        if (effectiveConfig.includeDedicatedServer && std::filesystem::exists(binDir / "Ignite.Network.exe", ec))
        {
            const std::filesystem::path dstServerExe = outDir / (exeStem + "_Server.exe");
            if (CopySingleFile(binDir / "Ignite.Network.exe", dstServerExe, result, ec))
            {
                result.serverExecutablePath = dstServerExe;
            }
        }

        // 2. Copy native & managed runtime DLL dependencies
        EmitProgress(effectiveConfig, "Copying runtime dependencies...", 0.45f);
        for (const auto &entry : std::filesystem::directory_iterator(binDir, ec))
        {
            if (ec) break;
            if (!entry.is_regular_file())
                continue;

            const auto &p = entry.path();
            if (!IsRuntimeDependencyExtension(p, effectiveConfig.includePdbs) || IsExcludedEditorFile(p, effectiveConfig.includePdbs))
                continue;

            CopySingleFile(p, outDir / p.filename(), result, ec);
        }

        // Copy hostfxr / runtime native subtree if present
        if (std::filesystem::exists(binDir / "runtimes", ec))
        {
            CopyDirectoryFiltered(binDir / "runtimes", outDir / "runtimes", outDir, result, ec);
        }

        // 3 & 4. Copy or pack engine resources, project manifest, asset registry, assets, Lua scripts, and Baked GI
        const std::filesystem::path projFilepath = project->GetFilepath();
        project->Serialize(projFilepath);

        std::filesystem::path resourcesSrc = binDir / "resources";
        if (!std::filesystem::exists(resourcesSrc, ec))
        {
            const std::filesystem::path editorRes = binDir.parent_path().parent_path() / "ignite" / "editor" / "resources";
            if (std::filesystem::exists(editorRes, ec))
                resourcesSrc = editorRes;
        }

        if (effectiveConfig.packAssets)
        {
            EmitProgress(effectiveConfig, "Packing assets into game.ignpak...", 0.60f);
            EmitLog(effectiveConfig, PackageLogLevel::Info, "[GamePackager] Packing project & engine assets into game.ignpak...");
            AssetPackBuildConfig packCfg;
            packCfg.outputPackPath = outDir / "game.ignpak";
            packCfg.engineResourcesDir = resourcesSrc;
            packCfg.includeEngineResources = std::filesystem::exists(resourcesSrc, ec);
            packCfg.stripDevFiles = true;
            // Omit HLSL sources when precompiled SPIR-V shaders are already present.
            const std::filesystem::path spvDir = resourcesSrc / "shaders" / "bin";
            bool hasSpirv = false;
            if (std::filesystem::is_directory(spvDir, ec))
            {
                for (const auto &spvEntry : std::filesystem::directory_iterator(spvDir, ec))
                {
                    if (!ec && spvEntry.is_regular_file(ec) && CaseInsensitiveEqual(spvEntry.path().extension().string(), ".spirv"))
                    {
                        hasSpirv = true;
                        break;
                    }
                }
            }
            packCfg.includeShaderSources = !hasSpirv;
            packCfg.compress = true;

            const AssetPackBuildResult packRes = AssetPackager::BuildPack(project, packCfg);
            if (!packRes.success)
            {
                result.errorMessage = "Failed to build game.ignpak: " + packRes.errorMessage;
                return result;
            }
            result.assetPackPath = packRes.outputPackPath;
            ++result.filesCopied;
            result.totalBytesCopied += packRes.packedBytes;
        }
        else
        {
            EmitProgress(effectiveConfig, "Copying project assets and resources...", 0.60f);
            if (std::filesystem::exists(resourcesSrc, ec))
            {
                CopyDirectoryFiltered(resourcesSrc, outDir / "resources", outDir, result, ec);
            }

            // Also ensure latest authoritative HLSL/HLSLI shaders are synced if running from repo layout
            const std::filesystem::path slnxPath = FindRepoSolutionUpwards(binDir);
            if (!slnxPath.empty())
            {
                const std::filesystem::path repoShaders = slnxPath.parent_path() / "ignite" / "editor" / "resources" / "shaders";
                if (std::filesystem::exists(repoShaders, ec))
                {
                    CopyDirectoryFiltered(repoShaders, outDir / "resources" / "shaders", outDir, result, ec);
                }
            }

            CopySingleFile(projFilepath, outDir / projFilepath.filename(), result, ec);

            const std::filesystem::path regSrc = project->GetDirectory() / info.assetRegistryFilepath;
            if (std::filesystem::exists(regSrc, ec))
            {
                CopySingleFile(regSrc, outDir / info.assetRegistryFilepath, result, ec);
            }

            const std::filesystem::path gameSettingsSrc = project->GetDirectory() / "GameSettings.ign";
            if (std::filesystem::exists(gameSettingsSrc, ec))
            {
                CopySingleFile(gameSettingsSrc, outDir / "GameSettings.ign", result, ec);
            }

            CopyDirectoryFiltered(project->GetAssetDirectory(), outDir / info.assetDirectory, outDir, result, ec);

            if (std::filesystem::exists(project->GetScriptsDirectory(), ec))
            {
                CopyDirectoryFiltered(project->GetScriptsDirectory(), outDir / info.scriptsDirectory, outDir, result, ec);
            }

            const std::filesystem::path bakedDir = project->GetDirectory() / "Baked";
            if (std::filesystem::exists(bakedDir, ec))
            {
                CopyDirectoryFiltered(bakedDir, outDir / "Baked", outDir, result, ec);
            }
        }

        EmitProgress(effectiveConfig, "Copying script assemblies...", 0.90f);
        const std::filesystem::path scriptBinDir = project->GetScriptBinDirectory();
        if (std::filesystem::exists(scriptBinDir, ec))
        {
            // Copy top-level core script engine dependencies
            for (const auto &entry : std::filesystem::directory_iterator(scriptBinDir, ec))
            {
                if (ec) break;
                if (!entry.is_regular_file())
                    continue;
                if (!effectiveConfig.includePdbs && CaseInsensitiveEqual(entry.path().extension().string(), ".pdb"))
                    continue;
                CopySingleFile(entry.path(), outDir / "Bin" / entry.path().filename(), result, ec);
            }

            // Copy compiled script assembly for the active configuration (plus Bin/ root fallback if present)
            const std::filesystem::path configScriptBin = scriptBinDir / configStr;
            if (std::filesystem::exists(configScriptBin, ec))
            {
                for (const auto &entry : std::filesystem::recursive_directory_iterator(configScriptBin, std::filesystem::directory_options::skip_permission_denied, ec))
                {
                    if (ec) break;
                    if (!entry.is_regular_file())
                        continue;
                    if (!effectiveConfig.includePdbs && CaseInsensitiveEqual(entry.path().extension().string(), ".pdb"))
                        continue;
                    const std::filesystem::path rel = std::filesystem::relative(entry.path(), configScriptBin, ec);
                    if (ec) continue;
                    CopySingleFile(entry.path(), outDir / "Bin" / configStr / rel, result, ec);
                }
            }
        }

        // Ensure core managed host dependencies exist in outDir/Bin/ (fallback to runtime binDir if missing in project Bin/).
        static constexpr std::array<const char *, 5> kCoreManagedDeps = {
            "Ignite.ScriptEngine.dll",
            "Ignite.ScriptEngine.deps.json",
            "MochiSharp.Managed.dll",
            "MochiSharp.Managed.deps.json",
            "MochiSharp.Managed.runtimeconfig.json"
        };
        for (const char *dep : kCoreManagedDeps)
        {
            const std::filesystem::path dstDep = outDir / "Bin" / dep;
            if (std::filesystem::exists(dstDep, ec))
                continue;
            const std::filesystem::path srcDep = binDir / dep;
            if (std::filesystem::exists(srcDep, ec))
            {
                CopySingleFile(srcDep, dstDep, result, ec);
            }
        }

        result.success = std::filesystem::exists(dstExe, ec);
        if (result.success)
        {
            EmitProgress(effectiveConfig, "Windows package complete.", 1.0f);
            EmitLog(effectiveConfig, PackageLogLevel::Info, std::format("[GamePackager] Packaged '{}' -> '{}' ({} files, {:.2f} MB)",
                info.name, outDir.string(), result.filesCopied,
                static_cast<double>(result.totalBytesCopied) / (1024.0 * 1024.0)));
        }
        else if (result.errorMessage.empty())
        {
            result.errorMessage = "Package build finished without generating output executable.";
        }

        return result;
    }
}
