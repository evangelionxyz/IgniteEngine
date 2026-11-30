project "Ignite.Core"
    location "%{wks.location}/ignite/core"
    kind "SharedLib"
    architecture "x64"
    language "C++"
    cppdialect "C++23"

    vectorextensions "AVX2"

    targetdir (OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    files {
        "src/**.cpp",
        "src/**.hpp",
        "src/**.h",
    }

    includedirs {
        "src",
        "src/ignite",
        "%{IncludeDir.GLM}",
        "%{IncludeDir.JOLT}",
        "%{IncludeDir.BOX2D}",
        "%{IncludeDir.SPDLOG}",
        "%{IncludeDir.ENTT}",
        "%{IncludeDir.NRI}/Include",
        "%{IncludeDir.NRI}/Source",
        "%{IncludeDir.FILEWATCHER}",
        "%{IncludeDir.OPENEXR}",
        "%{IncludeDir.IMATH}",
        "%{IncludeDir.YAMLCPP}",
        "%{IncludeDir.TINYGLTF}",
        "%{IncludeDir.FMOD}",
        "%{IncludeDir.SDL3}",
        "%{IncludeDir.IMGUI}",
        "%{IncludeDir.STB}",
        "%{IncludeDir.ZLIB}",
        "%{IncludeDir.JSON}",
        "%{IncludeDir.MSDFGEN}",
        "%{IncludeDir.FREETYPE}",
        "%{IncludeDir.TRACY}",
        "%{IncludeDir.FBX_SDK}",
        "%{IncludeDir.UmbraShaderCompiler}",
        "%{IncludeDir.VULKAN_HEADERS}",
        "%{IncludeDir.DIRECTX_HEADERS}",
        "%{IncludeDir.VULKAN_SDK}",
        "%{IncludeDir.MochiSharpNative}",
        "%{IncludeDir.Hostfxr}",
        "%{IncludeDir.MSDFATLASGEN}",
        "%{IncludeDir.FASTNOISE2}",
        "%{IncludeDir.FASTSIMD}",
        "%{IncludeDir.LUA}",
        "%{IncludeDir.FASTSIMD_CONFIG}",
    }

    libdirs { "%{cfg.targetdir}" }

    links {
        "Lua",
    }

    defines {
        "IGN_CORE_DLL_EXPORTS",
        "VULKAN_HPP_NO_SPACESHIP_OPERATOR",
        "JPH_SHARED_LIBRARY",
        "JPH_OBJECT_STREAM",
        "_WIN32_WINNT=0x0A00",
    }

    -- =========================================
    -- WINDOWS CONFIGURATION
    -- =========================================
    -- DEBUG: WINDOWS build rust and SDL3
    filter { "configurations:Debug or Debug-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            -- Configure and Build SDL
            'cmake -G "Visual Studio 18" -S "%{wks.location}/thirdparty/SDL3" -B "%{wks.location}/thirdparty/SDL3/build" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DCMAKE_BUILD_TYPE=Debug',
            'cmake --build "%{wks.location}/thirdparty/SDL3/build" --config "Debug"',

            -- Build Rust
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/debug/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/debug/ignite_core.pdb", "%{cfg.targetdir}")
        }

    -- =========================================
    -- WINDOWS CONFIGURATION
    -- =========================================
    -- RELEASE: WINDOWS build rust and SDL3
    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:windows" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            -- Configure and Build SDL
            'cmake -G "Visual Studio 18" -S "%{wks.location}/thirdparty/SDL3" -B "%{wks.location}/thirdparty/SDL3/build" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DCMAKE_BUILD_TYPE=Release',
            'cmake --build "%{wks.location}/thirdparty/SDL3/build" --config "Release"',

            -- Build Rust
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/release/ignite_core.dll", "%{cfg.targetdir}"),
            copy_file("%{wks.location}/crates/target/release/ignite_core.pdb", "%{cfg.targetdir}")
        }

    -- =========================================
    -- LINUX CONFIGURATION
    -- =========================================
    -- DEBUG: LINUX build rust and SDL3
    filter { "configurations:Debug or Debug-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/debug" }
        prebuildcommands {
            -- Configure and Build SDL
            'cmake -S "%{wks.location}/thirdparty/SDL3" -B "%{wks.location}/thirdparty/SDL3/build-linux" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DCMAKE_BUILD_TYPE=Debug',
            '+cmake --build "%{wks.location}/thirdparty/SDL3/build-linux" --config "Debug"',

            -- Build Rust
            'cargo build --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/debug/libignite_core.so", "%{cfg.targetdir}")
        }

    -- =========================================
    -- LINUX CONFIGURATION
    -- =========================================
    -- RELEASE: LINUX build rust and SDL3
    filter { "configurations:Release or Release-Profiling or Shipping or Shipping-Profiling", "system:linux" }
        libdirs { "%{wks.location}/crates/target/release" }
        prebuildcommands {
            -- Configure and Build SDL
            'cmake -S "%{wks.location}/thirdparty/SDL3" -B "%{wks.location}/thirdparty/SDL3/build-linux" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DCMAKE_BUILD_TYPE=Release',
            '+cmake --build "%{wks.location}/thirdparty/SDL3/build-linux" --config "Release"',

            -- Build Rust
            'cargo build --release --manifest-path "%{wks.location}/crates/Cargo.toml"',
            copy_file("%{wks.location}/crates/target/release/libignite_core.so", "%{cfg.targetdir}")
        }

    filter {}

    -- GLOBAL CONFIG: LINUX
    filter "system:linux"
        pic "on"
        defines {
            "PLATFORM_LINUX",
        }
        libdirs {
            "/usr/lib",
            "/usr/local/lib",
            "%{LibraryDir.FBX_SDK}/release",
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
            "glib-2.0"
        }
        -- Set rpath to $ORIGIN so the binary finds .so files next to itself
        linkoptions { "-Wl,-rpath,'$$ORIGIN'" }
        postbuildcommands {
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so.14", "%{cfg.targetdir}"),
            copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmod.so.14.13", "%{cfg.targetdir}")
        }

    --GLOBAL CONFIG: Windows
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
            "NOMINMAX",
            "IGN_CORE_DLL_EXPORTS",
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
                "%{Library.FBX_ALEMBIC_DEBUG}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/debug/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),

                copy_file("%{THIRDPARTY_DIR}/SDL3/build/Debug/SDL3.dll", "%{cfg.targetdir}"),
            }


        filter { "system:linux", "configurations:Debug or Debug-Profiling" }
            libdirs { "%{LibraryDir.FBX_SDK_LINUX_DEBUG}" }
            links { "fmodL" }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_DEBUG}/libfbxsdk.a" }
            postbuildcommands {
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so.14", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/FMOD/lib/linux/x64/libfmodL.so.14.13", "%{cfg.targetdir}")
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
                "%{Library.FBX_ALEMBIC}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/release/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}")
            }


        filter { "system:linux", "configurations:Release or Release-Profiling" }
            libdirs { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}" }
            links { "fmod" }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}/libfbxsdk.a" }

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
                "%{Library.FBX_ALEMBIC}"
            }
            postbuildcommands {
                copy_file("%{LibraryDir.FBX_SDK}/x64/release/libfbxsdk.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXR-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/Iex-3_4.dll", "%{cfg.targetdir}"),
                copy_file("%{THIRDPARTY_DIR}/OpenEXR/lib/win32/IlmThread-3_4.dll", "%{cfg.targetdir}"),

                copy_file("%{THIRDPARTY_DIR}/SDL3/build/Release/SDL3.dll", "%{cfg.targetdir}")
            }

        filter { "system:linux", "configurations:Shipping or Shipping-Profiling" }
            libdirs { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}" }
            links { "fmod" }
            linkoptions { "%{LibraryDir.FBX_SDK_LINUX_RELEASE}/libfbxsdk.a" }
