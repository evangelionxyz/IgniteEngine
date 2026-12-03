project "Ignite.Test"
    location "%{wks.location}/ignite/test"
    kind "ConsoleApp"
    staticruntime "off"
    architecture "x64"
    language "c++"
    cppdialect "c++23"

    vectorextensions "AVX2"

    targetdir (OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    files {
        "src/**.cpp",
        "src/**.hpp",
        "src/**.h",
    }

    links {
        "gtest",
        "Ignite.Engine",
        "Ignite.Server",
        "Ignite.Core",
        "Ignite.Physics",
        "Ignite.Server",
        "JOLT",
        "ZLIB",
        "yaml-cpp",
        "Lua",
        "UmbraShaderCompiler",
        "IMGUI",
        "BOX2D",
        "STB",
        "SPDLOG",
        "TINYGLTF",
        "NRI",
        "msdf-atlas-gen",
        "msdfgen",
        "freetype",
        "tracy",
        "MochiSharp.Native",
        "RmlUi",
    }

    includedirs {
        "src",
        "%{wks.location}/ignite/core/src",
        "%{wks.location}/ignite/engine/src",
        "%{wks.location}/ignite/physics/src",
        "%{wks.location}/ignite/physics/src/ignite",

        "%{IncludeDir.IGNITE_SERVER}",
        "%{IncludeDir.GAME_NETWORKING_SOCKETS}",
        "%{IncludeDir.SDL3}",
        "%{IncludeDir.UmbraShaderCompiler}",
        "%{IncludeDir.BOX2D}",
        "%{IncludeDir.ENTT}",
        "%{IncludeDir.gtest}",
        "%{IncludeDir.JOLT}",
        "%{IncludeDir.GLM}",
        "%{IncludeDir.FMOD}",
        "%{IncludeDir.IMGUI}",
        "%{IncludeDir.IMGUI_NODE}",
        "%{IncludeDir.MONO}",
        "%{IncludeDir.SPDLOG}",
        "%{IncludeDir.NRI}/Include",
        "%{IncludeDir.NRI}/Source",
        "%{IncludeDir.STB}",
        "%{IncludeDir.VULKAN_HEADERS}",
        "%{IncludeDir.DIRECTX_HEADERS}",
        "%{IncludeDir.VULKAN_SDK}",
        "%{IncludeDir.FILEWATCHER}",
        "%{IncludeDir.ZLIB}",
        "%{IncludeDir.YAMLCPP}",
        "%{IncludeDir.TINYGLTF}",
        "%{IncludeDir.MSDFATLASGEN}",
        "%{IncludeDir.OPENEXR}",
        "%{IncludeDir.IMATH}",
        "%{IncludeDir.MSDFGEN}",
        "%{IncludeDir.FREETYPE}",
        "%{IncludeDir.TRACY}",
        "%{IncludeDir.JSON}",
        "%{IncludeDir.NUKLEAR}",
        "%{IncludeDir.MochiSharpNative}",
        "%{IncludeDir.Hostfxr}",
        "%{IncludeDir.FASTNOISE2}",
        "%{IncludeDir.FASTSIMD}",
        "%{IncludeDir.LUA}",
        "%{IncludeDir.FASTSIMD_CONFIG}",
        "%{IncludeDir.RMLUI}",
        "%{IncludeDir.RMLUI_BACKENDS}"
    }

    defines {
        "VULKAN_HPP_NO_SPACESHIP_OPERATOR",
        "JPH_SHARED_LIBRARY",
        "JPH_OBJECT_STREAM",
        "_WIN32_WINNT=0x0A00",
        "RMLUI_STATIC_LIB",
        "RMLUI_SDL_VERSION_MAJOR=3",
    }

    -- build rust
    filter { "configurations:Debug or Debug-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"'
        }
        postbuildcommands {
            copy_file("%{wks.location}/crates/target/debug/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/debug/ignite_core.pdb", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Debug/GameNetworkingSockets.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Debug/libcrypto-3-x64.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Debug/libprotobufd.dll", "%{cfg.targetdir}")
        }

    filter { "configurations:Debug or Debug-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"'
        }
        postbuildcommands {
            copy_file("%{wks.location}/crates/target/debug/libignite_core.so", "%{cfg.targetdir}")
        }

    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"'
        }
        postbuildcommands {
            copy_file("%{wks.location}/crates/target/release/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/release/ignite_core.pdb", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Release/GameNetworkingSockets.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Release/libcrypto-3-x64.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Release/libprotobuf.dll", "%{cfg.targetdir}")
        }

    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"'
        }
        postbuildcommands {
            copy_file("%{wks.location}/crates/target/release/libignite_core.so", "%{cfg.targetdir}")
        }

    filter {}

    --linux
    filter "system:linux"
        pic "on"
        defines {
            "PLATFORM_LINUX",
            "IGNITE_WITH_VULKAN"
        }
        libdirs {
            "/usr/lib",
            "/usr/local/lib",
            "%{LibraryDir.FMOD_LINUX}",
            "%{LibraryDir.VULKAN_SDK}",
            "%{LibraryDir.SDL3_LINUX}"
        }
        includedirs {
            "/usr/include",
            "%{IncludeDir.OPENEXR_LINUX}",
            "%{IncludeDir.IMATH_LINUX}"
        }
        links {
            "ignite_core",
            "vulkan",
            "dxcompiler",
            "shaderc_shared",
            "spirv-cross-c",
            "spirv-cross-core",
            "spirv-cross-glsl",
            "nethost",
            "SDL3",
            "OpenEXRUtil",
            "OpenEXR",
            "OpenEXRCore",
            "IlmThread",
            "Iex",
            "Imath",
            "xml2",
            "pthread",
            "dl",
            "m",
            "rt",
            "glib-2.0"
        }
        linkoptions {
            "-Wl,-rpath,'$$ORIGIN'",
            "-Wl,-rpath-link,'%{LibraryDir.VULKAN_SDK}'",
            "-Wl,-rpath-link,'%{cfg.targetdir}'",
            "-Wl,--no-as-needed",
            "%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libGameNetworkingSockets.so",
            "%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libprotobuf.so.23",
            "-Wl,--as-needed"
        }
        postbuildcommands {
            'cp -u "%{THIRDPARTY_DIR}/SDL3/build-linux/libSDL3.so"* "%{cfg.targetdir}"',
            'cp -u "%{LibraryDir.VULKAN_SDK}/libdxcompiler.so"* "%{cfg.targetdir}" 2>/dev/null || true',
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libGameNetworkingSockets.so", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libprotobuf.so.23", "%{cfg.targetdir}"),
        }

    filter { "system:linux", "configurations:Debug or Debug-Profiling" }
        libdirs { "%{LibraryDir.FBX_SDK_LINUX_DEBUG}" }
        links { "fmodL" }
        linkoptions { "%{LibraryDir.FBX_SDK_LINUX_DEBUG}/libfbxsdk.a" }

    filter { "system:linux", "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling" }
        libdirs { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}" }
        links { "fmod" }
        linkoptions { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}/libfbxsdk.a" }

    --windows
    filter { "system:windows", "toolset:msc*"}
        disablewarnings { "4099" }
        buildoptions {
            "/utf-8",
            "/bigobj"
        }

    filter "system:windows"
    filter "system:windows"
        systemversion "latest"
        links {
            "ignite_core.dll.lib",
            "d3d12.lib",
            "dxgi.lib",
            "d3dcompiler",
            "dxguid",
            "%{Library.winmm}",
            "%{Library.winsock}",
            "%{Library.winversion}",
            "%{Library.bcrypt}",
            "%{Library.vulkan}",
            "%{Library.mono}",
            "%{Library.FMOD}",
            "%{Library.Iex}",
            "%{Library.OpenEXR}",
            "%{Library.OpenEXRCore}",
            "%{Library.OpenEXRUtil}",
            "%{Library.IlmThread}",
            "%{Library.Imath}",
            "%{Library.SDL3}"
        }
        defines {
            "PLATFORM_WINDOWS",
            "IGNITE_WITH_DX12",
            "IGNITE_WITH_VULKAN",
            "NOMINMAX",
            "_SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING",
            "_SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS",
            "_CRT_SECURE_NO_WARNINGS"
        }

    links { "d3dcompiler", "dxcompiler", "delayimp" }

    filter "configurations:Debug"
        runtime "Debug"
        optimize "off"
        symbols "on"
        defines {
            "IGN_DEBUG_BUILD",
            "DEBUG",
            "_DEBUG",
            "JPH_FLOATING_POINT_EXCEPTIONS_ENABLED",
            "JPH_DEBUG_RENDERER",
            "JPH_PROFILE_ENABLED",
        }

    filter "configurations:Debug-Profiling"
        runtime "Debug"
        optimize "off"
        symbols "on"
        defines {
            "IGN_DEBUG_BUILD",
            "DEBUG",
            "_DEBUG",
            "JPH_FLOATING_POINT_EXCEPTIONS_ENABLED",
            "JPH_DEBUG_RENDERER",
            "JPH_PROFILE_ENABLED",
        }

    filter "configurations:Release"
        runtime "Release"
        optimize "speed"
        symbols "on"
        defines {
            "IGN_RELEASE_BUILD",
            "NDEBUG"
        }

    filter "configurations:Release-Profiling"
        runtime "Release"
        optimize "speed"
        symbols "on"
        defines {
            "IGN_RELEASE_BUILD",
            "NDEBUG",
            "JPH_PROFILE_ENABLED",
        }

    filter "configurations:Shipping"
        runtime "Release"
        optimize "speed"
        symbols "off"
        defines {
            "IGN_SHIPPING_BUILD",
            "NDEBUG"
        }

    filter "configurations:Shipping-Profiling"
        runtime "Release"
        optimize "speed"
        symbols "off"
        defines {
            "IGN_SHIPPING_BUILD",
            "NDEBUG",
            "JPH_PROFILE_ENABLED",
        }
