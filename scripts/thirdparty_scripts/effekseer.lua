project "Effekseer"
    location (THIRDPARTY_DIR)
    kind "StaticLib"
    language "C++"
    cppdialect "C++17"
    staticruntime "off"
    architecture "x64"

    targetdir (THIRDPARTY_OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    files {
        -- Core Effekseer runtime
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/Effekseer/**.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/Effekseer/**.cpp",

        -- Common renderer
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererCommon/**.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererCommon/**.cpp",

        -- LLGI renderer wrapper
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererLLGI/**.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererLLGI/**.cpp",

        -- Vulkan renderer
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererVulkan/**.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererVulkan/**.cpp",

        -- GLSL Material shader generator (referenced by EffekseerMaterialCompilerVulkan)
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerMaterialCompiler/GLSLGenerator/ShaderGenerator.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerMaterialCompiler/GLSLGenerator/ShaderGenerator.cpp",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerMaterialCompiler/Common/ShaderGeneratorCommon.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerMaterialCompiler/Common/ShaderGeneratorCommon.cpp",

        -- LLGI core + PC + Vulkan only (no DX12/Metal/WebGPU)
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/*.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/*.cpp",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/PC/*.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/PC/*.cpp",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Vulkan/*.h",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Vulkan/*.cpp",
    }

    includedirs {
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/Effekseer",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererCommon",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererLLGI",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/EffekseerRendererVulkan",
        "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src",
        "%{IncludeDir.VULKAN_HEADERS}",
        "%{IncludeDir.VULKAN_SDK}",
    }

    defines {
        "ENABLE_VULKAN",
        "NOMINMAX",
        "_CRT_SECURE_NO_WARNINGS",
    }

    filter "system:linux"
        pic "on"
        files {
            "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Linux/*.h",
            "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Linux/*.cpp",
        }

    filter "system:windows"
        systemversion "latest"
        files {
            "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Win/*.h",
            "%{THIRDPARTY_DIR}/Effekseer/Dev/Cpp/3rdParty/LLGI/src/Win/*.cpp",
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
