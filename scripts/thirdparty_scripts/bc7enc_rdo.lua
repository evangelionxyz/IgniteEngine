project "bc7enc_rdo"
    location (THIRDPARTY_DIR)
    kind "StaticLib"
    language "C++"
    cppdialect "C++17"
    staticruntime "off"
    architecture "x64"

    targetdir (THIRDPARTY_OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    -- Always optimize texture block compression for speed, including Debug builds.
    optimize "speed"

    files {
        "%{THIRDPARTY_DIR}/bc7enc_rdo/bc7enc.cpp",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/rgbcx.cpp",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/bc7decomp.cpp",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/bc7enc.h",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/rgbcx.h",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/rgbcx_table4.h",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/rgbcx_table4_small.h",
        "%{THIRDPARTY_DIR}/bc7enc_rdo/bc7decomp.h",
    }

    includedirs {
        "%{THIRDPARTY_DIR}/bc7enc_rdo"
    }

    filter "system:linux"
        pic "On"

    filter "system:windows"
        systemversion "latest"
        defines { "_CRT_SECURE_NO_WARNINGS" }

    filter { "system:windows", "toolset:msc*" }
        buildoptions { "/utf-8" }

    filter { "configurations:Debug or Debug-Profiling" }
        runtime "Debug"
        optimize "speed"
        symbols "on"
        runtimechecks "Off"

    filter { "configurations:Release or Release-Profiling" }
        runtime "Release"
        optimize "speed"
        symbols "on"

    filter { "configurations:Shipping or Shipping-Profiling" }
        runtime "Release"
        optimize "speed"
        symbols "off"
