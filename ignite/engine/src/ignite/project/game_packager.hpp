// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GAME_PACKAGER_HPP
#define IGN_GAME_PACKAGER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ignite
{
    class Project;
    enum class ProjectConfiguration;

    enum class PackageTargetPlatform
    {
        Windows = 0,
        Android = 1
    };

    enum class PackageLogLevel
    {
        Info = 0,
        Warning = 1,
        Error = 2
    };

    using PackageProgressCallback = std::function<void(std::string_view status, float progress)>;
    using PackageLogCallback = std::function<void(PackageLogLevel level, std::string_view message)>;

    struct IGN_API AndroidToolchainPaths
    {
        std::filesystem::path sdkRoot;
        std::filesystem::path ndkRoot;
        std::filesystem::path cmakeExe;
        std::filesystem::path ninjaExe;
        std::filesystem::path jdkRoot;
        std::filesystem::path gradleExe;
        std::filesystem::path adbExe;
        std::filesystem::path dotnetExe;
    };

    struct IGN_API AndroidPackageConfig
    {
        std::string applicationId; // Defaults to com.ignite.<sanitized_project_name>
        int versionCode = 1;
        std::string versionName = "1.0.0";
        int minSdk = 26;
        int targetSdk = 35;
        int compileSdk = 36;
        std::vector<std::string> abis = { "arm64-v8a", "x86_64" };

        std::filesystem::path sdkRoot;            // Auto-discovered from ANDROID_HOME / D:\Devkit\Android\SDK
        std::filesystem::path ndkRoot;            // Auto-discovered from <sdkRoot>/ndk/<latest>
        std::filesystem::path jdkRoot;            // Auto-discovered from JAVA_HOME / D:\Devkit\jdk-*
        std::filesystem::path gradleHome;         // Auto-discovered from GRADLE_HOME / D:\Devkit\Gradle
        std::filesystem::path prebuiltJniLibsDir; // Optional prebuilt jniLibs/<abi>/*.so directory

        bool includeCSharpRuntime = true; // Bundle self-contained CoreCLR (linux-bionic) + MochiSharp.Managed + Ignite.ScriptEngine + project DLL
        bool buildNativeLibraries = true; // Cross-compile libignite_runtime.so via NDK CMake + Ninja
        bool buildApk = true;             // Invoke Gradle assembleDebug/assembleRelease to produce .apk
        bool releaseBuild = false;
    };

    struct IGN_API PackageBuildConfig
    {
        PackageTargetPlatform targetPlatform = PackageTargetPlatform::Windows;
        std::filesystem::path outputDirectory;
        std::filesystem::path runtimeBinaryDirectory; // Optional explicit source folder containing Ignite.Runtime.exe
        bool overwriteExisting = true;
        bool includeDedicatedServer = false;
        bool includePdbs = false;
        bool buildScriptAssembly = true;
        bool autoBuildMissingRuntime = true;
        bool packAssets = false; // Bundle Assets/, Scripts/, Baked/, resources/ into game.ignpak (always true for Android)
        std::string executableName; // Defaults to sanitized project name
        AndroidPackageConfig android;
        PackageProgressCallback progressCallback;
        PackageLogCallback logCallback;
    };

    struct IGN_API PackageBuildResult
    {
        bool success = false;
        std::string errorMessage;
        std::filesystem::path outputDirectory;
        std::filesystem::path executablePath;
        std::filesystem::path serverExecutablePath;
        std::filesystem::path assetPackPath;
        std::filesystem::path androidProjectDir;
        std::filesystem::path apkPath;
        size_t filesCopied = 0;
        uint64_t totalBytesCopied = 0;
    };

    class IGN_API GamePackager
    {
    public:
        static std::filesystem::path FindRuntimeBinaryDirectory(const std::filesystem::path &hintDir = {});
        static std::filesystem::path FindRuntimeBinaryDirectory(const std::filesystem::path &hintDir, ProjectConfiguration configuration);
        static AndroidToolchainPaths DiscoverAndroidToolchain(const AndroidPackageConfig &config = {});
        static bool IsPathEqualOrSubdir(const std::filesystem::path &candidate, const std::filesystem::path &base);
        static std::string SanitizeExecutableName(const std::string &name);
        static std::string SanitizeApplicationId(const std::string &name);
        static std::string PlatformToString(PackageTargetPlatform platform);
        static std::filesystem::path GetDefaultOutputDirectory(const Project *project, PackageTargetPlatform platform);
        static PackageBuildResult PackageProject(Project *project, const PackageBuildConfig &config);
    };
}

#endif
