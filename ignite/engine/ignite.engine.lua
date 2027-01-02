project "Ignite.Engine"
    location "%{wks.location}/ignite/engine"
    kind "SharedLib"
    architecture "x64"
    language "C++"
    cppdialect "C++23"

    vectorextensions "AVX2"

    targetdir (OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    pchheader "ignite_pch.hpp"
    pchsource "src/ignite_pch.cpp"
    forceincludes { "ignite_pch.hpp" }

    files {
        "src/ignite_pch.cpp",
        "src/ignite_pch.hpp",
        "src/**.cpp",
        "src/**.hpp",
        "src/**.h",
    }

    includedirs {
        "src",
        "src/ignite",
        "%{wks.location}/ignite/core/src",
        "%{wks.location}/ignite/physics/src",

        "%{IncludeDir.SDL3}",
        "%{IncludeDir.UmbraShaderCompiler}",
        "%{IncludeDir.BOX2D}",
        "%{IncludeDir.ENTT}",
        "%{IncludeDir.FMOD}",
        "%{IncludeDir.GLM}",
        "%{IncludeDir.JOLT}",
        "%{IncludeDir.IMGUI}",
        "%{IncludeDir.IMGUI_NODE}",
        "%{IncludeDir.SPDLOG}",
        "%{IncludeDir.IGNITE_SERVER}",
        "%{IncludeDir.GAME_NETWORKING_SOCKETS}",
        "%{IncludeDir.MONO}",
        "%{IncludeDir.NRI}/Include",
        "%{IncludeDir.NRI}/Source",
        "%{IncludeDir.STB}",
        "%{IncludeDir.VULKAN_HEADERS}",
        "%{IncludeDir.DIRECTX_HEADERS}",
        "%{IncludeDir.VULKAN_SDK}",
        "%{IncludeDir.FILEWATCHER}",
        "%{IncludeDir.ZLIB}",
        "%{IncludeDir.TINYGLTF}",
        "%{IncludeDir.JSON}",
        "%{IncludeDir.NUKLEAR}",
        "%{IncludeDir.MochiSharpNative}",
        "%{IncludeDir.Hostfxr}",
        "%{IncludeDir.MSDFATLASGEN}",
        "%{IncludeDir.OPENEXR}",
        "%{IncludeDir.IMATH}",
        "%{IncludeDir.MSDFGEN}",
        "%{IncludeDir.FREETYPE}",
        "%{IncludeDir.TRACY}",
        "%{IncludeDir.FBX_SDK}",
        "%{IncludeDir.FASTNOISE2}",
        "%{IncludeDir.FASTSIMD}",
        "%{IncludeDir.LUA}",
        "%{IncludeDir.FASTSIMD_CONFIG}",
        "%{IncludeDir.RMLUI}",
        "%{IncludeDir.RMLUI_BACKENDS}",
        "%{IncludeDir.EFFEKSEER}",
        "%{IncludeDir.EFFEKSEER_RENDERER_COMMON}",
        "%{IncludeDir.EFFEKSEER_RENDERER_LLGI}",
        "%{IncludeDir.EFFEKSEER_RENDERER_VULKAN}",
        "%{IncludeDir.LLGI}",
        "%{IncludeDir.MESHOPTIMIZER}",
        "%{IncludeDir.BC7ENC_RDO}"
    }

    libdirs { "%{cfg.targetdir}" }

    links {
        "Ignite.Server",
        "Ignite.Physics",
        "Ignite.Core",
        "IMGUI",
        "BOX2D",
        "STB",
        "JOLT",
        "SPDLOG",
        "TINYGLTF",
        "NRI",
        "ZLIB",
        "Lua",
        "msdf-atlas-gen",
        "msdfgen",
        "freetype",
        "tracy",
        "MochiSharp.Native",
        "UmbraShaderCompiler",
        "RmlUi",
        "Effekseer",
        "meshoptimizer",
        "bc7enc_rdo",
    }

    defines {
        "IGN_DLL_EXPORTS",
        "VULKAN_HPP_NO_SPACESHIP_OPERATOR",
        "JPH_SHARED_LIBRARY",
        "JPH_OBJECT_STREAM",
        "_WIN32_WINNT=0x0A00",
        "RMLUI_STATIC_LIB",
        "RMLUI_SDL_VERSION_MAJOR=3",
    }

    -- Copy resource directory
    filter {}
    postbuildcommands {
        copy_dir("%{wks.location}/ignite/editor/resources", "%{cfg.targetdir}/resources"),
    }

    -- build rust, SDL, and FastNoise2
    filter { "configurations:Debug or Debug-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            -- Configure and Build FastNoise2
            'cmake -S "%{wks.location}/thirdparty/FastNoise2" -B "%{wks.location}/thirdparty/FastNoise2/build" -DBUILD_SHARED_LIBS=ON -DFASTNOISE2_STANDALONE_PROJECT=ON -DFASTNOISE2_TOOLS=OFF -DFASTNOISE2_TESTS=OFF -DCMAKE_BUILD_TYPE=Debug',
            'cmake --build "%{wks.location}/thirdparty/FastNoise2/build" --config "Debug"',

            -- Build Rust
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/debug/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/debug/ignite_core.pdb", "%{cfg.targetdir}")
        }

    filter { "configurations:Debug or Debug-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            -- Configure and Build FastNoise2
            'cmake -S "%{wks.location}/thirdparty/FastNoise2" -B "%{wks.location}/thirdparty/FastNoise2/build" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_SHARED_LIBS=ON -DFASTNOISE2_STANDALONE_PROJECT=ON -DFASTNOISE2_TOOLS=OFF -DFASTNOISE2_TESTS=OFF -DCMAKE_BUILD_TYPE=Debug -DCMAKE_POSITION_INDEPENDENT_CODE=ON',
            '+cmake --build "%{wks.location}/thirdparty/FastNoise2/build" --config "Debug"',

            -- Build Rust
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/debug/libignite_core.so", "%{cfg.targetdir}")
        }

    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            -- Configure and Build FastNoise2
            'cmake -S "%{wks.location}/thirdparty/FastNoise2" -B "%{wks.location}/thirdparty/FastNoise2/build" -DBUILD_SHARED_LIBS=ON -DFASTNOISE2_STANDALONE_PROJECT=ON -DFASTNOISE2_TOOLS=OFF -DFASTNOISE2_TESTS=OFF -DCMAKE_BUILD_TYPE=Release',
            'cmake --build "%{wks.location}/thirdparty/FastNoise2/build" --config "Release"',

            -- Build Rust
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/release/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/release/ignite_core.pdb", "%{cfg.targetdir}")
        }

    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            -- Configure and Build FastNoise2
            'cmake -S "%{wks.location}/thirdparty/FastNoise2" -B "%{wks.location}/thirdparty/FastNoise2/build" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_SHARED_LIBS=ON -DFASTNOISE2_STANDALONE_PROJECT=ON -DFASTNOISE2_TOOLS=OFF -DFASTNOISE2_TESTS=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON',
            '+cmake --build "%{wks.location}/thirdparty/FastNoise2/build" --config "Release"',

            -- Build Rust
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"',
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
            "%{LibraryDir.FBX_SDK}/release",
            "%{LibraryDir.FMOD_LINUX}",
            "%{LibraryDir.VULKAN_SDK}",
            "%{LibraryDir.SDL3_LINUX}",
            "%{LibraryDir.GAME_NETWORKING_SOCKETS_LINUX}"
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
            "glib-2.0",
            "GameNetworkingSockets"
        }
        -- Set rpath to $ORIGIN so the binary finds .so files next to itself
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
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so.14", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so.14.13", "%{cfg.targetdir}"),
            'cp -u "%{THIRDPARTY_DIR}/SDL3/build-linux/libSDL3.so"* "%{cfg.targetdir}"',
            'cp -u "%{LibraryDir.VULKAN_SDK}/libdxcompiler.so"* "%{cfg.targetdir}" 2>/dev/null || true',
            'cp -u "%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libGameNetworkingSockets.so" "%{cfg.targetdir}"',
            'cp -u "%{THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libprotobuf.so.23" "%{cfg.targetdir}"'
        }

    --windows
    filter { "system:windows", "toolset:msc*"}
        disablewarnings { "4099" }
        buildoptions {
            "/utf-8",
            "/bigobj"
        }

    filter "system:windows"
        systemversion "latest"
        links {
            "ignite_core.dll.lib",
            "d3d11.lib",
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
            "VK_USE_PLATFORM_WIN32_KHR",
            "NOMINMAX",
            "IGNITE_WITH_DX12",
            "IGNITE_WITH_VULKAN",
            "_CRT_SECURE_NO_WARNINGS",
            "WIN32",
            "_WINDOWS"
        }

        postbuildcommands {
            copy_file("%{LibraryDir.VULKAN_SDK_BIN}/dxcompiler.dll", "%{cfg.targetdir}"),

            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/deflate.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/OpenJPH/lib/win32/openjph.0.26.dll", "%{cfg.targetdir}"),

            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/windows/x64/fmod.dll", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/SDL3/build/Release/SDL3.dll", "%{cfg.targetdir}"),

            -- Copying dotnet libraries
            copy_file("%{THIRDPARTY_DIR}/MochiSharp/ThirdParty/dotnet/host/fxr/9.0.11/x64/nethost.dll", "%{cfg.targetdir}")
        }

        filter "configurations:Debug"
            runtime "Debug"
            symbols "on" -- with debug info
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
            symbols "on" -- with debug info
            defines {
                "IGN_ENABLE_TRACY",
                "IGN_DEBUG_BUILD",
                "DEBUG",
                "_DEBUG",
                "JPH_FLOATING_POINT_EXCEPTIONS_ENABLED",
                "JPH_DEBUG_RENDERER",
                "JPH_PROFILE_ENABLED",
            }

        filter { "system:windows", "configurations:Debug or Debug-Profiling" }
            links {
                "%{Library.ShaderC_Debug}",
                "%{Library.SPIRV_Cross_Core_Debug}",
                "%{Library.SPIRV_Cross_CPP_Debug}",
                "%{Library.SPIRV_Cross_MSL_Debug}",
                "%{Library.SPIRV_Cross_C_Debug}",
                "%{Library.SPIRV_Cross_GLSL_Debug}",
                "%{Library.SPIRV_Cross_HLSL_Debug}",
                "%{Library.SPIRV_Cross_Reflect_Debug}",
                "%{Library.SPIRV_Cross_Util_Debug}",
                "%{Library.SPIRV_Tools_Debug}",
                "%{Library.OpenEXR}",
                "%{Library.OpenEXRCore}",
                "%{Library.OpenEXRUtil}",
                "%{Library.Iex}",
                "%{Library.IlmThread}",
                "%{Library.Imath}",
                "%{Library.FBX_SDK_DEBUG}",
                "%{Library.FBX_XML_DEBUG}",
                "%{Library.FBX_ALEMBIC_DEBUG}",
                "%{Library.FastNoiseD}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/debug/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Debug/bin/FastNoiseD.dll", "%{cfg.targetdir}")
            }


        filter { "system:linux", "configurations:Debug or Debug-Profiling" }
            libdirs {
                "%{LibraryDir.FBX_SDK_LINUX_DEBUG}",
                "%{THIRDPARTY_DIR}/FastNoise2/build/Debug/lib"
            }
            links {
                "fmodL",
                "FastNoiseD"
            }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_DEBUG}/libfbxsdk.a" }
            postbuildcommands {
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so.14", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so.14.13", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Debug/lib/libFastNoiseD.so", "%{cfg.targetdir}")
            }


        filter "configurations:Release"
            runtime "release"
            optimize "speed"
            symbols "on" -- with debug info
            defines {
                "IGN_RELEASE_BUILD",
                "NDEBUG"
            }

        filter "configurations:Release-Profiling"
            runtime "release"
            optimize "speed"
            symbols "on" -- with debug info
            defines {
                "IGN_ENABLE_TRACY",
                "IGN_RELEASE_BUILD",
                "NDEBUG",
                "JPH_PROFILE_ENABLED",
            }

        filter { "system:windows", "configurations:Release or Release-Profiling" }
            links {
                "%{Library.ShaderC}",
                "%{Library.SPIRV_Cross_Core}",
                "%{Library.SPIRV_Cross_CPP}",
                "%{Library.SPIRV_Cross_MSL}",
                "%{Library.SPIRV_Cross_C}",
                "%{Library.SPIRV_Cross_GLSL}",
                "%{Library.SPIRV_Cross_HLSL}",
                "%{Library.SPIRV_Cross_Reflect}",
                "%{Library.SPIRV_Cross_Util}",
                "%{Library.SPIRV_Tools}",
                "%{Library.OpenEXR}",
                "%{Library.OpenEXRCore}",
                "%{Library.OpenEXRUtil}",
                "%{Library.Iex}",
                "%{Library.IlmThread}",
                "%{Library.Imath}",
                "%{Library.FBX_SDK}",
                "%{Library.FBX_XML}",
                "%{Library.FBX_ALEMBIC}",
                "%{Library.FastNoise}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/release/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Release/bin/FastNoise.dll", "%{cfg.targetdir}")
            }


        filter { "system:linux", "configurations:Release or Release-Profiling" }
            libdirs {
                "%{LibraryDir.FBX_SDK_LINUX_RELEASE}",
                "%{THIRDPARTY_DIR}/FastNoise2/build/Release/lib"
            }
            links {
                "fmod",
                "FastNoise"
            }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}/libfbxsdk.a" }
            postbuildcommands {
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Release/lib/libFastNoise.so", "%{cfg.targetdir}")
            }

        filter "configurations:Shipping"
            runtime "release"
            optimize "speed"
            symbols "off" -- without debug info
            defines {
                "IGN_SHIPPING_BUILD",
                "NDEBUG"
            }
        filter "configurations:Shipping-Profiling"
            runtime "release"
            optimize "speed"
            symbols "off" -- without debug info
            defines {
                "IGN_ENABLE_TRACY",
                "IGN_SHIPPING_BUILD",
                "NDEBUG",
                "JPH_PROFILE_ENABLED",
            }

        filter { "system:windows", "configurations:Shipping or Shipping-Profiling" }
            links {
                "%{Library.ShaderC}",
                "%{Library.SPIRV_Cross_Core}",
                "%{Library.SPIRV_Cross_C}",
                "%{Library.SPIRV_Cross_GLSL}",
                "%{Library.SPIRV_Cross_HLSL}",
                "%{Library.SPIRV_Cross_Reflect}",
                "%{Library.SPIRV_Cross_Util}",
                "%{Library.SPIRV_Tools}",
                "%{Library.OpenEXR}",
                "%{Library.OpenEXRCore}",
                "%{Library.OpenEXRUtil}",
                "%{Library.Iex}",
                "%{Library.IlmThread}",
                "%{Library.Imath}",
                "%{Library.FBX_SDK}",
                "%{Library.FBX_XML}",
                "%{Library.FBX_ALEMBIC}",
                "%{Library.FastNoise}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/release/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Release/bin/FastNoise.dll", "%{cfg.targetdir}")
            }

        filter { "system:linux", "configurations:Shipping or Shipping-Profiling" }
            libdirs {
                "%{LibraryDir.FBX_SDK_LINUX_RELEASE}",
                "%{THIRDPARTY_DIR}/FastNoise2/build/Release/lib"
            }
            links {
                "fmod",
                "FastNoise"
            }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}/libfbxsdk.a" }
            postbuildcommands {
                copy_file("%{THIRDPARTY_DIR}/FastNoise2/build/Release/lib/libFastNoise.so", "%{cfg.targetdir}")
            }
