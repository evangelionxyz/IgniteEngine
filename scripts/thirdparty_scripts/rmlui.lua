project "RmlUi"
    location (THIRDPARTY_DIR)
    kind "StaticLib"
    language "C++"
    cppdialect "C++17"
    staticruntime "off"
    architecture "x64"

    targetdir (THIRDPARTY_OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    files {
        -- Public Headers
        "%{THIRDPARTY_DIR}/RmlUi/Include/**.h",
        "%{THIRDPARTY_DIR}/RmlUi/Include/**.inl",

        -- Core (includes Elements, Layout, FontEngineDefault)
        "%{THIRDPARTY_DIR}/RmlUi/Source/Core/**.cpp",
        "%{THIRDPARTY_DIR}/RmlUi/Source/Core/**.h",
        "%{THIRDPARTY_DIR}/RmlUi/Source/Core/**.inl",

        -- Debugger
        "%{THIRDPARTY_DIR}/RmlUi/Source/Debugger/**.cpp",
        "%{THIRDPARTY_DIR}/RmlUi/Source/Debugger/**.h",

        -- Lua Bindings
        "%{THIRDPARTY_DIR}/RmlUi/Source/Lua/**.cpp",
        "%{THIRDPARTY_DIR}/RmlUi/Source/Lua/**.h",

        -- Backends (SDL3 + Vulkan)
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Backend.h",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Platform_SDL.cpp",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Platform_SDL.h",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Renderer_VK.cpp",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Renderer_VK.h",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Include_Vulkan.h",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Vulkan/ShadersCompiledSPV.h",
        "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Vulkan/ShadersList.h",
    }

    includedirs {
        "%{THIRDPARTY_DIR}/RmlUi/Include",
        "%{THIRDPARTY_DIR}/RmlUi/Backends",
        "%{IncludeDir.FREETYPE}",
        "%{IncludeDir.LUA}",
        "%{IncludeDir.SDL3}",
        "%{IncludeDir.VULKAN_HEADERS}",
        "%{IncludeDir.VULKAN_SDK}",
    }

    defines {
        "RMLUI_STATIC_LIB",
        "RMLUI_FONT_ENGINE_FREETYPE",
        'RMLUI_VERSION="6.4"',
        "RMLUI_SDL_VERSION_MAJOR=3",
    }

    filter "system:linux"
        pic "on"

    filter "system:windows"
        systemversion "latest"
        files {
            "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Renderer_DX12.cpp",
            "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Renderer_DX12.h",
            "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Include_DirectX_12.h",
            "%{THIRDPARTY_DIR}/RmlUi/Backends/RmlUi_Include_Windows.h",
        }
        defines {
            "_CRT_SECURE_NO_WARNINGS",
            "NOMINMAX",
        }

    filter { "system:windows", "toolset:msc*" }
        buildoptions {
            "/utf-8",
            "/bigobj",
        }

    filter { "configurations:Debug or Debug-Profiling" }
        runtime "Debug"
        optimize "off"
        symbols "on"
        defines {
            "RMLUI_DEBUG",
        }

    filter { "configurations:Release or Release-Profiling" }
        runtime "Release"
        optimize "speed"
        symbols "on"
        defines {
            "NDEBUG",
        }

    filter { "configurations:Shipping or Shipping-Profiling" }
        runtime "Release"
        optimize "speed"
        symbols "off"
        defines {
            "NDEBUG",
        }
