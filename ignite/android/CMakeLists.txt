# Copyright (c) 2026 Evangelion Manuhutu
# Android NDK CMake build for Ignite Runtime (arm64-v8a & x86_64) with .NET C# & FMOD support

cmake_minimum_required(VERSION 3.22.1)
project(IgniteAndroidRuntime LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

get_filename_component(IGNITE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(THIRDPARTY_DIR "${IGNITE_ROOT}/thirdparty")

if(NOT ANDROID)
    message(FATAL_ERROR "ignite/android/CMakeLists.txt must be configured with the Android NDK toolchain.")
endif()

# ---- Third-party libraries ----

# SDL3 (shared library loaded by SDLActivity)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${THIRDPARTY_DIR}/SDL3" "${CMAKE_BINARY_DIR}/thirdparty/SDL3" EXCLUDE_FROM_ALL)

# NRI (Vulkan + NONE static library, compiled directly from vendored sources — no FetchContent/network)
file(GLOB_RECURSE NRI_SOURCES
    "${THIRDPARTY_DIR}/NRI/Source/Shared/*.cpp"
    "${THIRDPARTY_DIR}/NRI/Source/Creation/Creation.cpp"
    "${THIRDPARTY_DIR}/NRI/Source/NONE/ImplNONE.cpp"
    "${THIRDPARTY_DIR}/NRI/Source/Validation/*.cpp"
    "${THIRDPARTY_DIR}/NRI/Source/VK/*.cpp"
)
add_library(NRI STATIC ${NRI_SOURCES})
target_include_directories(NRI PUBLIC
    "${THIRDPARTY_DIR}/NRI/Include"
    "${THIRDPARTY_DIR}/NRI/Source"
    "${THIRDPARTY_DIR}/NRI/Source/Shared"
    "${THIRDPARTY_DIR}/Vulkan-Headers/include"
    "${THIRDPARTY_DIR}/VulkanMemoryAllocator/include"
    "${THIRDPARTY_DIR}/VulkanMemoryAllocator/src"
)
target_compile_definitions(NRI PUBLIC
    NRI_STATIC_LIBRARY=1
    NRI_ENABLE_NONE_SUPPORT=1
    NRI_ENABLE_VK_SUPPORT=1
    NRI_STREAMER_THREAD_SAFE=1
    VK_USE_PLATFORM_ANDROID_KHR=1
)

# Jolt Physics
set(DOUBLE_PRECISION OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(CROSS_PLATFORM_DETERMINISTIC OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(JPH_OBJECT_STREAM ON CACHE BOOL "" FORCE)
add_subdirectory("${THIRDPARTY_DIR}/JOLT/Build" "${CMAKE_BINARY_DIR}/thirdparty/JOLT" EXCLUDE_FROM_ALL)

# ZLIB
file(GLOB ZLIB_SOURCES "${THIRDPARTY_DIR}/ZLIB/*.c")
list(FILTER ZLIB_SOURCES EXCLUDE REGEX "(example|minigzip|test).*\\.c$")
add_library(ignite_zlib STATIC ${ZLIB_SOURCES})
target_include_directories(ignite_zlib PUBLIC "${THIRDPARTY_DIR}/ZLIB")

# Lua 5.4
file(GLOB LUA_SOURCES "${THIRDPARTY_DIR}/lua/*.c")
list(FILTER LUA_SOURCES EXCLUDE REGEX "(lua|luac|onelua)\\.c$")
add_library(ignite_lua STATIC ${LUA_SOURCES})
target_include_directories(ignite_lua PUBLIC "${THIRDPARTY_DIR}/lua")

# yaml-cpp
file(GLOB_RECURSE YAMLCPP_SOURCES "${THIRDPARTY_DIR}/YAML/src/*.cpp")
add_library(ignite_yamlcpp STATIC ${YAMLCPP_SOURCES})
target_include_directories(ignite_yamlcpp PUBLIC "${THIRDPARTY_DIR}/YAML/include")
target_compile_definitions(ignite_yamlcpp PUBLIC YAML_CPP_STATIC_DEFINE)

# Box2D
file(GLOB_RECURSE BOX2D_SOURCES "${THIRDPARTY_DIR}/BOX2D/src/*.c" "${THIRDPARTY_DIR}/BOX2D/src/*.cpp")
add_library(ignite_box2d STATIC ${BOX2D_SOURCES})
target_include_directories(ignite_box2d PUBLIC "${THIRDPARTY_DIR}/BOX2D/include" "${THIRDPARTY_DIR}/BOX2D/src")

# ImGui (+ SDL3 and Vulkan backends)
file(GLOB IMGUI_SOURCES
    "${THIRDPARTY_DIR}/ImGui/*.cpp"
    "${THIRDPARTY_DIR}/ImGui/backends/imgui_impl_sdl3.cpp"
    "${THIRDPARTY_DIR}/ImGui/backends/imgui_impl_vulkan.cpp"
)
add_library(ignite_imgui STATIC ${IMGUI_SOURCES})
target_include_directories(ignite_imgui PUBLIC
    "${THIRDPARTY_DIR}/ImGui"
    "${THIRDPARTY_DIR}/ImGui/backends"
    "${THIRDPARTY_DIR}/Vulkan-Headers/include"
)
target_link_libraries(ignite_imgui PUBLIC SDL3::SDL3)
target_compile_definitions(ignite_imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)

# STB & TinyGLTF
file(GLOB STB_SOURCES "${THIRDPARTY_DIR}/STB/*.cpp" "${THIRDPARTY_DIR}/STB/*.c")
add_library(ignite_stb STATIC ${STB_SOURCES})
target_include_directories(ignite_stb PUBLIC
    "${THIRDPARTY_DIR}/STB"
    "${THIRDPARTY_DIR}/STB/include"
)

file(GLOB TINYGLTF_SOURCES "${THIRDPARTY_DIR}/TINYGLTF/*.cc" "${THIRDPARTY_DIR}/TINYGLTF/*.cpp")
if(TINYGLTF_SOURCES)
    add_library(ignite_tinygltf STATIC ${TINYGLTF_SOURCES})
    target_include_directories(ignite_tinygltf PUBLIC
        "${THIRDPARTY_DIR}/TINYGLTF"
        "${THIRDPARTY_DIR}/TINYGLTF/include"
        "${THIRDPARTY_DIR}/STB/include"
        "${THIRDPARTY_DIR}/JSON"
        "${THIRDPARTY_DIR}/JSON/include"
    )
else()
    add_library(ignite_tinygltf INTERFACE)
    target_include_directories(ignite_tinygltf INTERFACE
        "${THIRDPARTY_DIR}/TINYGLTF"
        "${THIRDPARTY_DIR}/TINYGLTF/include"
    )
endif()

# FreeType + MSDFGen + MSDF-Atlas-Gen
set(FT_DIR "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/freetype")
add_library(ignite_freetype STATIC
    "${FT_DIR}/src/autofit/autofit.c"
    "${FT_DIR}/src/base/ftbase.c"
    "${FT_DIR}/src/base/ftbbox.c"
    "${FT_DIR}/src/base/ftbdf.c"
    "${FT_DIR}/src/base/ftbitmap.c"
    "${FT_DIR}/src/base/ftcid.c"
    "${FT_DIR}/src/base/ftdebug.c"
    "${FT_DIR}/src/base/ftfstype.c"
    "${FT_DIR}/src/base/ftgasp.c"
    "${FT_DIR}/src/base/ftglyph.c"
    "${FT_DIR}/src/base/ftgxval.c"
    "${FT_DIR}/src/base/ftinit.c"
    "${FT_DIR}/src/base/ftmm.c"
    "${FT_DIR}/src/base/ftotval.c"
    "${FT_DIR}/src/base/ftpatent.c"
    "${FT_DIR}/src/base/ftpfr.c"
    "${FT_DIR}/src/base/ftstroke.c"
    "${FT_DIR}/src/base/ftsynth.c"
    "${FT_DIR}/src/base/ftsystem.c"
    "${FT_DIR}/src/base/fttype1.c"
    "${FT_DIR}/src/base/ftwinfnt.c"
    "${FT_DIR}/src/bdf/bdf.c"
    "${FT_DIR}/src/bzip2/ftbzip2.c"
    "${FT_DIR}/src/cache/ftcache.c"
    "${FT_DIR}/src/cff/cff.c"
    "${FT_DIR}/src/cid/type1cid.c"
    "${FT_DIR}/src/gzip/ftgzip.c"
    "${FT_DIR}/src/lzw/ftlzw.c"
    "${FT_DIR}/src/pcf/pcf.c"
    "${FT_DIR}/src/pfr/pfr.c"
    "${FT_DIR}/src/psaux/psaux.c"
    "${FT_DIR}/src/pshinter/pshinter.c"
    "${FT_DIR}/src/psnames/psnames.c"
    "${FT_DIR}/src/raster/raster.c"
    "${FT_DIR}/src/sdf/sdf.c"
    "${FT_DIR}/src/svg/svg.c"
    "${FT_DIR}/src/sfnt/sfnt.c"
    "${FT_DIR}/src/smooth/smooth.c"
    "${FT_DIR}/src/truetype/truetype.c"
    "${FT_DIR}/src/type1/type1.c"
    "${FT_DIR}/src/type42/type42.c"
    "${FT_DIR}/src/winfonts/winfnt.c"
)
target_include_directories(ignite_freetype PUBLIC "${FT_DIR}/include")
target_compile_definitions(ignite_freetype PRIVATE FT2_BUILD_LIBRARY)

file(GLOB_RECURSE MSDFGEN_SOURCES
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/core/*.cpp"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/ext/*.cpp"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/lib/*.cpp"
)
add_library(ignite_msdfgen STATIC ${MSDFGEN_SOURCES})
target_include_directories(ignite_msdfgen PUBLIC
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/include"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen"
    "${FT_DIR}/include"
)
target_compile_definitions(ignite_msdfgen PUBLIC MSDF_USE_CPP11 MSDFGEN_USE_CPP11)
target_link_libraries(ignite_msdfgen PUBLIC ignite_freetype)

file(GLOB MSDF_ATLAS_SOURCES "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdf-atlas-gen/*.cpp")
list(FILTER MSDF_ATLAS_SOURCES EXCLUDE REGEX "/main\\.cpp$")
add_library(ignite_msdf_atlas_gen STATIC ${MSDF_ATLAS_SOURCES})
target_include_directories(ignite_msdf_atlas_gen PUBLIC
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdf-atlas-gen"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/include"
)
target_link_libraries(ignite_msdf_atlas_gen PUBLIC ignite_msdfgen)

# Ignite-Server stream helpers (pure C++ without GameNetworkingSockets)
set(IGNITE_NET_SRC "${THIRDPARTY_DIR}/Ignite-Server/Networking/source/net")
add_library(ignite_server_streams STATIC
    "${IGNITE_NET_SRC}/BufferStream.cpp"
    "${IGNITE_NET_SRC}/FileStream.cpp"
    "${IGNITE_NET_SRC}/StreamReader.cpp"
    "${IGNITE_NET_SRC}/StreamWriter.cpp"
)
target_include_directories(ignite_server_streams PUBLIC
    "${THIRDPARTY_DIR}/Ignite-Server/Networking/source"
    "${THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/include"
)
target_compile_definitions(ignite_server_streams PUBLIC STEAMNETWORKINGSOCKETS_OPENSOURCE=1)

# MochiSharp.Native (.NET C# hosting on Android via CoreCLR linux-bionic)
file(GLOB MOCHISHARP_SOURCES
    "${THIRDPARTY_DIR}/MochiSharp/MochiSharp.Native/Source/PCH.cpp"
    "${THIRDPARTY_DIR}/MochiSharp/MochiSharp.Native/Source/MochiSharp/*.cpp"
)
add_library(MochiSharpNative STATIC ${MOCHISHARP_SOURCES})
target_include_directories(MochiSharpNative PUBLIC
    "${THIRDPARTY_DIR}/MochiSharp/MochiSharp.Native/Source"
    "${THIRDPARTY_DIR}/MochiSharp/NetCore/include"
)
target_precompile_headers(MochiSharpNative PRIVATE "${THIRDPARTY_DIR}/MochiSharp/MochiSharp.Native/Source/PCH.hpp")
target_link_libraries(MochiSharpNative PUBLIC dl)

# FMOD Android prebuilt shared library
set(FMOD_ANDROID_LIB "${THIRDPARTY_DIR}/FMOD/lib/android/${ANDROID_ABI}/libfmod.so")
if(EXISTS "${FMOD_ANDROID_LIB}")
    add_library(fmod SHARED IMPORTED)
    set_target_properties(fmod PROPERTIES
        IMPORTED_LOCATION "${FMOD_ANDROID_LIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${THIRDPARTY_DIR}/FMOD/include"
    )
    set(IGNITE_HAS_FMOD_ANDROID ON)
else()
    message(WARNING "FMOD Android library not found at ${FMOD_ANDROID_LIB}; building without FMOD.")
    set(IGNITE_HAS_FMOD_ANDROID OFF)
endif()

# ---- Ignite Core / Physics / Engine / Runtime ----

file(GLOB_RECURSE IGNITE_CORE_SOURCES "${IGNITE_ROOT}/ignite/core/src/*.cpp")
file(GLOB_RECURSE IGNITE_PHYSICS_SOURCES "${IGNITE_ROOT}/ignite/physics/src/*.cpp")
file(GLOB_RECURSE IGNITE_ENGINE_SOURCES "${IGNITE_ROOT}/ignite/engine/src/*.cpp")
file(GLOB_RECURSE IGNITE_RUNTIME_SOURCES "${IGNITE_ROOT}/ignite/runtime/src/*.cpp")

# Exclude desktop-only DX12 device manager (keep script_engine.cpp & script_host.cpp enabled for C#!)
list(FILTER IGNITE_ENGINE_SOURCES EXCLUDE REGEX "device_manager_dx12\\.cpp$")

add_library(ignite_runtime SHARED
    ${IGNITE_CORE_SOURCES}
    ${IGNITE_PHYSICS_SOURCES}
    ${IGNITE_ENGINE_SOURCES}
    ${IGNITE_RUNTIME_SOURCES}
    "${CMAKE_CURRENT_LIST_DIR}/src/android_platform_stubs.cpp"
)

target_include_directories(ignite_runtime PRIVATE
    "${IGNITE_ROOT}/ignite/core/src"
    "${IGNITE_ROOT}/ignite/physics/src"
    "${IGNITE_ROOT}/ignite/engine/src"
    "${IGNITE_ROOT}/ignite/engine/src/ignite"
    "${IGNITE_ROOT}/ignite/runtime/src"
    "${THIRDPARTY_DIR}/entt"
    "${THIRDPARTY_DIR}/entt/single_include"
    "${THIRDPARTY_DIR}/GLM"
    "${THIRDPARTY_DIR}/SPDLOG/include"
    "${THIRDPARTY_DIR}/JSON"
    "${THIRDPARTY_DIR}/JSON/include"
    "${THIRDPARTY_DIR}/Vulkan-Headers/include"
    "${THIRDPARTY_DIR}/VulkanMemoryAllocator/include"
    "${THIRDPARTY_DIR}/Filewatcher"
    "${THIRDPARTY_DIR}/Filewatcher/include"
    "${THIRDPARTY_DIR}/Ignite-Server/Networking/source"
    "${THIRDPARTY_DIR}/Ignite-Server/ThirdParty/GameNetworkingSockets/include"
    "${THIRDPARTY_DIR}/NRI/Include"
    "${THIRDPARTY_DIR}/NRI/Source"
    "${THIRDPARTY_DIR}/FMOD/include"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdf-atlas-gen"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen"
    "${THIRDPARTY_DIR}/MSDF-ATLAS-GEN/msdfgen/include"
    "${FT_DIR}/include"
    "${THIRDPARTY_DIR}/tracy/public"
    "${THIRDPARTY_DIR}/Nuklear"
    "${THIRDPARTY_DIR}/MochiSharp/MochiSharp.Native/Source"
    "${THIRDPARTY_DIR}/MochiSharp/NetCore/include"
    "${THIRDPARTY_DIR}/UmbraShaderCompiler/Include"
)

target_compile_definitions(ignite_runtime PRIVATE
    IGN_PLATFORM_ANDROID=1
    PLATFORM_LINUX=1
    IGNITE_WITH_VULKAN=1
    IGN_DLL_EXPORTS=1
    IGN_CORE_DLL_EXPORTS=1
    IGN_PHYSICS_DLL_EXPORTS=1
    IGN_DISABLE_FBX=1
    STEAMNETWORKINGSOCKETS_OPENSOURCE=1
    VULKAN_HPP_NO_SPACESHIP_OPERATOR=1
    JPH_OBJECT_STREAM=1
    IMGUI_DEFINE_MATH_OPERATORS=1
    $<$<CONFIG:Debug>:IGN_DEBUG_BUILD=1>
    $<$<NOT:$<CONFIG:Debug>>:IGN_RELEASE_BUILD=1>
)

target_link_libraries(ignite_runtime PRIVATE
    SDL3::SDL3
    NRI
    Jolt
    ignite_zlib
    ignite_lua
    ignite_yamlcpp
    ignite_box2d
    ignite_imgui
    ignite_stb
    ignite_tinygltf
    ignite_msdf_atlas_gen
    ignite_server_streams
    MochiSharpNative
    android
    log
    vulkan
    dl
    m
)

if(IGNITE_HAS_FMOD_ANDROID)
    target_link_libraries(ignite_runtime PRIVATE fmod)
    target_compile_definitions(ignite_runtime PRIVATE IGN_HAS_FMOD=1)
endif()
