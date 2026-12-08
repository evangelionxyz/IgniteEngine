project "meshoptimizer"
    location (THIRDPARTY_DIR)
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"
    architecture "x64"

    targetdir (THIRDPARTY_OUTPUT_DIR)
    objdir (INTOUTPUT_DIR)

    files {
        "%{THIRDPARTY_DIR}/meshoptimizer/src/**.cpp",
        "%{THIRDPARTY_DIR}/meshoptimizer/src/meshoptimizer.h"
    }

    includedirs {
        "%{THIRDPARTY_DIR}/meshoptimizer/src"
    }

    filter "system:linux"
        pic "On"

    filter "system:windows"
        systemversion "latest"

    filter { "configurations:Debug or Debug-Profiling" }
        runtime "Debug"
        symbols "on"

    filter { "configurations:Release or Release-Profiling" }
        runtime "Release"
        optimize "on"
        symbols "on"

    filter { "configurations:Shipping or Shipping-Profiling" }
        runtime "release"
        optimize "on"
        symbols "off"
