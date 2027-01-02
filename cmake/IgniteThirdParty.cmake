include_guard(GLOBAL)

find_package(Threads REQUIRED)
find_package(Vulkan QUIET)
if(NOT Vulkan_FOUND)
    if(NOT TARGET Vulkan::Vulkan)
        add_library(Vulkan::Vulkan INTERFACE IMPORTED)
        if(WIN32)
            set_property(TARGET Vulkan::Vulkan PROPERTY INTERFACE_LINK_LIBRARIES vulkan-1)
        else()
            set_property(TARGET Vulkan::Vulkan PROPERTY INTERFACE_LINK_LIBRARIES vulkan)
        endif()
        if(EXISTS "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include")
            set_property(TARGET Vulkan::Vulkan PROPERTY INTERFACE_INCLUDE_DIRECTORIES
                "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include")
        endif()
    endif()
    message(WARNING "Vulkan SDK was not found by CMake; configure with VULKAN_SDK or IGNITE_VULKAN_SDK_ROOT before building graphics targets.")
endif()

list(PREPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

function(ignite_configure_vendor_output target)
    if(TARGET "${target}")
        ignite_set_output_directories("${target}")
    endif()
endfunction()

# Use upstream CMake projects where they already exist in the vendored tree.
set(BUILD_SHARED_LIBS OFF)
set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/BOX2D" "${PROJECT_BINARY_DIR}/thirdparty/box2d" EXCLUDE_FROM_ALL)
add_library(BOX2D ALIAS box2d)
target_compile_definitions(box2d PUBLIC BOX2D_ENABLE_SIMD)
ignite_configure_vendor_output(box2d)

set(JPH_BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(USE_ASSERTS OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE ON CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE ON CACHE BOOL "" FORCE)
set(BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_VIEWER OFF CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/JOLT/Build" "${PROJECT_BINARY_DIR}/thirdparty/jolt" EXCLUDE_FROM_ALL)
if(TARGET Jolt)
    add_library(JOLT ALIAS Jolt)
    set_target_properties(Jolt PROPERTIES OUTPUT_NAME JOLT)
    target_compile_definitions(Jolt PUBLIC JPH_SHARED_LIBRARY JPH_OBJECT_STREAM)
    ignite_configure_vendor_output(Jolt)
endif()

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/SDL3" "${PROJECT_BINARY_DIR}/thirdparty/sdl3" EXCLUDE_FROM_ALL)
if(TARGET SDL3-shared)
    ignite_configure_vendor_output(SDL3-shared)
endif()

set(gtest_build_tests OFF CACHE BOOL "" FORCE)
set(gtest_build_samples OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/gtest" "${PROJECT_BINARY_DIR}/thirdparty/gtest" EXCLUDE_FROM_ALL)
ignite_configure_vendor_output(gtest)
ignite_configure_vendor_output(gtest_main)

set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/meshoptimizer" "${PROJECT_BINARY_DIR}/thirdparty/meshoptimizer" EXCLUDE_FROM_ALL)
ignite_configure_vendor_output(meshoptimizer)

set(_ignite_previous_build_shared_libs "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS ON)
set(FASTNOISE2_STANDALONE_PROJECT OFF)
set(FASTNOISE2_TOOLS OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_TESTS OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_UTILITY OFF CACHE BOOL "" FORCE)
add_subdirectory(
    "${IGNITE_THIRDPARTY_ROOT}/FastNoise2"
    "${PROJECT_BINARY_DIR}/thirdparty/fastnoise2"
    EXCLUDE_FROM_ALL
)
set(BUILD_SHARED_LIBS "${_ignite_previous_build_shared_libs}")
ignite_configure_vendor_output(FastNoise)

# NRI's CMake project supports the same Vulkan and D3D12 backends as Premake.
# Point its FetchContent dependencies at the copies already vendored here.
set(FETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers")
set(FETCHCONTENT_SOURCE_DIR_VMA "${IGNITE_THIRDPARTY_ROOT}/VulkanMemoryAllocator")
set(FETCHCONTENT_SOURCE_DIR_D3D12MA "${IGNITE_THIRDPARTY_ROOT}/D3D12MemoryAllocator")
set(NRI_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_NONE_SUPPORT ON CACHE BOOL "" FORCE)
set(NRI_ENABLE_VALIDATION_SUPPORT ON CACHE BOOL "" FORCE)
set(NRI_ENABLE_VK_SUPPORT ON CACHE BOOL "" FORCE)
set(NRI_ENABLE_D3D12_SUPPORT "${WIN32}" CACHE BOOL "" FORCE)
set(NRI_ENABLE_D3D11_SUPPORT OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_NVTX_SUPPORT OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_AMDAGS OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_NVAPI OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_AGILITY_SDK_SUPPORT OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_WGPU_SUPPORT OFF CACHE BOOL "" FORCE)
set(NRI_ENABLE_NIS_SDK OFF CACHE BOOL "" FORCE)
set(NRI_STREAMER_THREAD_SAFE ON CACHE BOOL "" FORCE)
add_subdirectory("${IGNITE_THIRDPARTY_ROOT}/NRI" "${PROJECT_BINARY_DIR}/thirdparty/nri" EXCLUDE_FROM_ALL)
if(TARGET NRI_Shared AND _ignite_is_clang_cl)
    # Upstream NRI puts -Wno-missing-field-initializers before /W4 /WX; on clang-cl, /W4 re-enables
    # -Wextra warnings after the suppression. Append suppressions and disable /WX on NRI targets.
    target_compile_options(NRI_Shared PUBLIC
        /WX-
        -Wno-missing-field-initializers
        -Wno-unused-private-field
    )
endif()
if(TARGET NRI_D3D12)
    # Match Premake's NRI include order so its D3D12 backend uses the vendored headers.
    target_include_directories(NRI_D3D12 BEFORE PRIVATE
        "${IGNITE_THIRDPARTY_ROOT}/DirectX-Headers/include/directx"
        "${IGNITE_THIRDPARTY_ROOT}/DirectX-Headers/include"
    )
endif()
ignite_configure_vendor_output(NRI)

# C and C++ libraries that are listed as Premake projects but do not ship a
# CMakeLists.txt in the vendored source tree.
set(_lua_root "${IGNITE_THIRDPARTY_ROOT}/lua")
ignite_collect_sources(_lua_sources "${_lua_root}")
list(FILTER _lua_sources EXCLUDE REGEX "/(lua|onelua|ltests)\\.c$")
add_library(Lua STATIC ${_lua_sources})
target_include_directories(Lua PUBLIC "${_lua_root}")
if(UNIX AND NOT APPLE)
    target_compile_definitions(Lua PRIVATE LUA_USE_LINUX)
endif()
set_target_properties(Lua PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON)
ignite_set_output_directories(Lua)
add_library(Lua::Lua INTERFACE IMPORTED GLOBAL)
set_target_properties(Lua::Lua PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${_lua_root}"
    INTERFACE_LINK_LIBRARIES Lua
)

set(_spdlog_root "${IGNITE_THIRDPARTY_ROOT}/SPDLOG")
add_library(SPDLOG SHARED
    "${_spdlog_root}/src/async.cpp"
    "${_spdlog_root}/src/bundled_fmtlib_format.cpp"
    "${_spdlog_root}/src/cfg.cpp"
    "${_spdlog_root}/src/color_sinks.cpp"
    "${_spdlog_root}/src/file_sinks.cpp"
    "${_spdlog_root}/src/spdlog.cpp"
    "${_spdlog_root}/src/stdout_sinks.cpp"
)
target_include_directories(SPDLOG PUBLIC "${_spdlog_root}/include")
target_compile_definitions(SPDLOG PRIVATE SPDLOG_SHARED_LIB SPDLOG_COMPILED_LIB spdlog_EXPORTS)
if(MSVC)
    target_compile_options(SPDLOG PRIVATE /utf-8)
endif()
set_target_properties(SPDLOG PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(SPDLOG)

set(_imgui_root "${IGNITE_THIRDPARTY_ROOT}/ImGui")
set(_imgui_sources
    "${_imgui_root}/imgui.cpp"
    "${_imgui_root}/imgui_demo.cpp"
    "${_imgui_root}/imgui_draw.cpp"
    "${_imgui_root}/imgui_tables.cpp"
    "${_imgui_root}/imgui_widgets.cpp"
    "${_imgui_root}/backends/imgui_impl_sdl3.cpp"
)
if(WIN32)
    list(APPEND _imgui_sources "${_imgui_root}/backends/imgui_impl_dx12.cpp")
else()
    list(APPEND _imgui_sources "${_imgui_root}/backends/imgui_impl_vulkan.cpp")
endif()
add_library(IMGUI STATIC ${_imgui_sources})
target_include_directories(IMGUI PUBLIC
    "${_imgui_root}"
    "${_imgui_root}/backends"
    "${IGNITE_THIRDPARTY_ROOT}/SDL3/include"
    "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include"
)
target_link_libraries(IMGUI PUBLIC SDL3::SDL3 Vulkan::Vulkan)
set_target_properties(IMGUI PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(IMGUI)

set(_stb_root "${IGNITE_THIRDPARTY_ROOT}/STB")
add_library(STB STATIC "${_stb_root}/stb_image.cpp")
target_include_directories(STB PUBLIC "${_stb_root}/include")
set_target_properties(STB PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(STB)

set(_tinygltf_root "${IGNITE_THIRDPARTY_ROOT}/TINYGLTF")
add_library(TINYGLTF STATIC "${_tinygltf_root}/tinygltf.cpp")
target_include_directories(TINYGLTF PUBLIC
    "${_tinygltf_root}/include"
    "${IGNITE_THIRDPARTY_ROOT}/STB/include"
    "${IGNITE_THIRDPARTY_ROOT}/JSON"
)
set_target_properties(TINYGLTF PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(TINYGLTF)

set(_zlib_root "${IGNITE_THIRDPARTY_ROOT}/ZLIB")
add_library(ZLIB SHARED
    "${_zlib_root}/adler32.c"
    "${_zlib_root}/compress.c"
    "${_zlib_root}/crc32.c"
    "${_zlib_root}/deflate.c"
    "${_zlib_root}/infback.c"
    "${_zlib_root}/inffast.c"
    "${_zlib_root}/inflate.c"
    "${_zlib_root}/inftrees.c"
    "${_zlib_root}/trees.c"
    "${_zlib_root}/uncompr.c"
    "${_zlib_root}/zutil.c"
)
target_include_directories(ZLIB PUBLIC "${_zlib_root}")
target_compile_definitions(ZLIB PRIVATE ZLIB_INTERNAL "$<$<PLATFORM_ID:Windows>:ZLIB_DLL>")
set_target_properties(ZLIB PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON OUTPUT_NAME ZLIB)
ignite_set_output_directories(ZLIB)

set(_freetype_root "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdfgen/freetype")
set(_freetype_sources
    "${_freetype_root}/src/autofit/autofit.c"
    "${_freetype_root}/src/base/ftbase.c"
    "${_freetype_root}/src/base/ftbbox.c"
    "${_freetype_root}/src/base/ftbdf.c"
    "${_freetype_root}/src/base/ftbitmap.c"
    "${_freetype_root}/src/base/ftcid.c"
    "${_freetype_root}/src/base/ftdebug.c"
    "${_freetype_root}/src/base/ftfstype.c"
    "${_freetype_root}/src/base/ftgasp.c"
    "${_freetype_root}/src/base/ftglyph.c"
    "${_freetype_root}/src/base/ftgxval.c"
    "${_freetype_root}/src/base/ftinit.c"
    "${_freetype_root}/src/base/ftmm.c"
    "${_freetype_root}/src/base/ftotval.c"
    "${_freetype_root}/src/base/ftpatent.c"
    "${_freetype_root}/src/base/ftpfr.c"
    "${_freetype_root}/src/base/ftstroke.c"
    "${_freetype_root}/src/base/ftsynth.c"
    "${_freetype_root}/src/base/ftsystem.c"
    "${_freetype_root}/src/base/fttype1.c"
    "${_freetype_root}/src/base/ftwinfnt.c"
    "${_freetype_root}/src/bdf/bdf.c"
    "${_freetype_root}/src/bzip2/ftbzip2.c"
    "${_freetype_root}/src/cache/ftcache.c"
    "${_freetype_root}/src/cff/cff.c"
    "${_freetype_root}/src/cid/type1cid.c"
    "${_freetype_root}/src/gzip/ftgzip.c"
    "${_freetype_root}/src/lzw/ftlzw.c"
    "${_freetype_root}/src/pcf/pcf.c"
    "${_freetype_root}/src/pfr/pfr.c"
    "${_freetype_root}/src/psaux/psaux.c"
    "${_freetype_root}/src/pshinter/pshinter.c"
    "${_freetype_root}/src/psnames/psnames.c"
    "${_freetype_root}/src/raster/raster.c"
    "${_freetype_root}/src/sdf/sdf.c"
    "${_freetype_root}/src/sfnt/sfnt.c"
    "${_freetype_root}/src/smooth/smooth.c"
    "${_freetype_root}/src/svg/svg.c"
    "${_freetype_root}/src/truetype/truetype.c"
    "${_freetype_root}/src/type1/type1.c"
    "${_freetype_root}/src/type42/type42.c"
    "${_freetype_root}/src/winfonts/winfnt.c"
)
add_library(freetype SHARED ${_freetype_sources})
target_include_directories(freetype PUBLIC "${_freetype_root}/include")
target_compile_definitions(freetype PRIVATE DLL_EXPORT FT2_BUILD_LIBRARY)
set_target_properties(freetype PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
ignite_set_output_directories(freetype)
add_library(Freetype::Freetype ALIAS freetype)

set(_msdf_root "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdfgen")
ignite_collect_sources(_msdfgen_sources "${_msdf_root}/core")
ignite_collect_sources(_msdfgen_ext_sources "${_msdf_root}/ext")
ignite_collect_sources(_msdfgen_lib_sources "${_msdf_root}/lib")
add_library(msdfgen STATIC ${_msdfgen_sources} ${_msdfgen_ext_sources} ${_msdfgen_lib_sources})
target_include_directories(msdfgen PUBLIC
    "${_msdf_root}/include"
    "${_msdf_root}/freetype/include"
)
target_compile_definitions(msdfgen PUBLIC MSDF_USE_CPP11)
target_link_libraries(msdfgen PUBLIC freetype)
set_target_properties(msdfgen PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(msdfgen)

set(_atlas_root "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdf-atlas-gen")
ignite_collect_sources(_atlas_sources "${_atlas_root}")
add_library(msdf-atlas-gen STATIC ${_atlas_sources})
target_include_directories(msdf-atlas-gen PUBLIC
    "${_atlas_root}"
    "${_msdf_root}"
    "${_msdf_root}/include"
)
target_link_libraries(msdf-atlas-gen PUBLIC msdfgen)
set_target_properties(msdf-atlas-gen PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(msdf-atlas-gen)

set(_tracy_root "${IGNITE_THIRDPARTY_ROOT}/tracy/public")
add_library(tracy STATIC "${_tracy_root}/TracyClient.cpp")
target_include_directories(tracy PUBLIC
    "${_tracy_root}"
    "${_tracy_root}/common"
    "${_tracy_root}/libbacktrace"
    "${_tracy_root}/tracy"
)
target_compile_definitions(tracy PUBLIC TRACY_ENABLE TRACY_NO_SYSTEM_TRACING)
set_target_properties(tracy PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(tracy)

set(_rmlui_root "${IGNITE_THIRDPARTY_ROOT}/RmlUi")
set(BUILD_SHARED_LIBS OFF)
set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
set(RMLUI_LUA_BINDINGS ON CACHE BOOL "" FORCE)
set(RMLUI_LUA_BINDINGS_LIBRARY "lua" CACHE STRING "" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
set(RMLUI_COMPILER_OPTIONS OFF CACHE BOOL "" FORCE)
set(RMLUI_TRACY_PROFILING OFF CACHE BOOL "" FORCE)
set(RMLUI_INSTALL_LICENSES_AND_BUILD_INFO OFF CACHE BOOL "" FORCE)
add_subdirectory("${_rmlui_root}" "${PROJECT_BINARY_DIR}/thirdparty/rmlui" EXCLUDE_FROM_ALL)
foreach(_rml_target rmlui_core rmlui_debugger rmlui_lua)
    ignite_configure_vendor_output(${_rml_target})
endforeach()

set(_rmlui_backend_sources
    "${_rmlui_root}/Backends/RmlUi_Platform_SDL.cpp"
    "${_rmlui_root}/Backends/RmlUi_Platform_SDL.h"
    "${_rmlui_root}/Backends/RmlUi_Backend.h"
)
if(WIN32)
    list(APPEND _rmlui_backend_sources
        "${_rmlui_root}/Backends/RmlUi_Renderer_DX12.cpp"
        "${_rmlui_root}/Backends/RmlUi_Renderer_DX12.h"
        "${_rmlui_root}/Backends/RmlUi_Include_DirectX_12.h"
        "${_rmlui_root}/Backends/RmlUi_Include_Windows.h"
    )
else()
    list(APPEND _rmlui_backend_sources
        "${_rmlui_root}/Backends/RmlUi_Renderer_VK.cpp"
        "${_rmlui_root}/Backends/RmlUi_Renderer_VK.h"
        "${_rmlui_root}/Backends/RmlUi_Include_Vulkan.h"
        "${_rmlui_root}/Backends/RmlUi_Vulkan/ShadersCompiledSPV.h"
        "${_rmlui_root}/Backends/RmlUi_Vulkan/ShadersList.h"
    )
endif()
add_library(IgniteRmlUiBackend STATIC ${_rmlui_backend_sources})
target_include_directories(IgniteRmlUiBackend PUBLIC
    "${_rmlui_root}/Include"
    "${_rmlui_root}/Backends"
    "${_freetype_root}/include"
    "${IGNITE_THIRDPARTY_ROOT}/SDL3/include"
    "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include"
)
target_compile_definitions(IgniteRmlUiBackend PUBLIC RMLUI_STATIC_LIB RMLUI_FONT_ENGINE_FREETYPE RMLUI_SDL_VERSION_MAJOR=3)
target_link_libraries(IgniteRmlUiBackend PUBLIC RmlUi::RmlUi SDL3::SDL3 Vulkan::Vulkan Freetype::Freetype)
set_target_properties(IgniteRmlUiBackend PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(IgniteRmlUiBackend)
add_library(IgniteRmlUi INTERFACE)
target_link_libraries(IgniteRmlUi INTERFACE RmlUi::RmlUi IgniteRmlUiBackend)

set(_umbra_root "${IGNITE_THIRDPARTY_ROOT}/UmbraShaderCompiler")
ignite_collect_sources(_umbra_sources "${_umbra_root}/Source/Umbra")
add_library(UmbraShaderCompiler SHARED ${_umbra_sources})
target_include_directories(UmbraShaderCompiler PUBLIC
    "${_umbra_root}/Include"
    "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include"
)
target_compile_definitions(UmbraShaderCompiler PRIVATE UMBRACOMPILER_BUILD_SHARED NOMINMAX WIN32 _WINDOWS _CRT_SECURE_NO_WARNINGS)
target_link_libraries(UmbraShaderCompiler PRIVATE Vulkan::Vulkan)
if(WIN32)
    target_link_libraries(UmbraShaderCompiler PRIVATE d3d12 dxgi dxcompiler d3dcompiler dxguid)
    if(IGNITE_VULKAN_SDK_ROOT)
        target_link_directories(UmbraShaderCompiler PRIVATE "${IGNITE_VULKAN_SDK_ROOT}/Lib")
    endif()
    target_link_libraries(UmbraShaderCompiler PRIVATE
        "$<${IGNITE_USE_DEBUG_CRT}:shaderc_sharedd>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-cd>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-cored>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-cppd>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-msld>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-glsld>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-hlsld>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-reflectd>"
        "$<${IGNITE_USE_DEBUG_CRT}:spirv-cross-utild>"
        "$<${IGNITE_USE_DEBUG_CRT}:SPIRV-Toolsd>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:shaderc_shared>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-c>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-core>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-cpp>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-msl>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-glsl>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-hlsl>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-reflect>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:spirv-cross-util>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:SPIRV-Tools>"
    )
elseif(UNIX)
    if(IGNITE_VULKAN_SDK_ROOT)
        target_link_directories(UmbraShaderCompiler PRIVATE "${IGNITE_VULKAN_SDK_ROOT}/lib")
    endif()
    target_link_libraries(UmbraShaderCompiler PRIVATE
        shaderc_shared spirv-cross-c spirv-cross-core spirv-cross-glsl
        spirv-cross-hlsl spirv-cross-msl spirv-cross-cpp spirv-cross-reflect
        pthread dl m rt
    )
endif()
set_target_properties(UmbraShaderCompiler PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(UmbraShaderCompiler)

set(_server_root "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/Networking/source")
ignite_collect_sources(_server_sources "${_server_root}/net")
add_library(Ignite.Server STATIC ${_server_sources})
target_include_directories(Ignite.Server PUBLIC
    "${_server_root}"
    "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/include"
)
set_target_properties(Ignite.Server PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
if(WIN32)
    set(_gns_debug "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Debug/GameNetworkingSockets.lib")
    set(_gns_release "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows/Release/GameNetworkingSockets.lib")
    target_link_libraries(Ignite.Server PRIVATE
        "$<${IGNITE_USE_DEBUG_CRT}:${_gns_debug}>"
        "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:${_gns_release}>"
    )
elseif(UNIX)
    set(_gns_linux "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux")
    target_link_directories(Ignite.Server PRIVATE "${_gns_linux}")
    target_link_libraries(Ignite.Server PRIVATE GameNetworkingSockets)
endif()
ignite_set_output_directories(Ignite.Server)

set(_mochi_root "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/MochiSharp.Native")
ignite_collect_sources(_mochi_sources "${_mochi_root}/Source")
add_library(MochiSharp.Native STATIC ${_mochi_sources})
target_include_directories(MochiSharp.Native PUBLIC
    "${_mochi_root}/Source"
    "${_mochi_root}/Source/MochiSharp"
    "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/NetCore/include"
)
target_compile_definitions(MochiSharp.Native PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(WIN32)
    set(_nethost_lib "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/ThirdParty/dotnet/host/fxr/9.0.11/x64/nethost.lib")
    target_link_libraries(MochiSharp.Native PRIVATE "${_nethost_lib}")
elseif(UNIX)
    target_link_libraries(MochiSharp.Native PRIVATE nethost)
endif()
target_precompile_headers(MochiSharp.Native PRIVATE "${_mochi_root}/Source/PCH.hpp")
set_target_properties(MochiSharp.Native PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
ignite_set_output_directories(MochiSharp.Native)

set(_effekseer_root "${IGNITE_THIRDPARTY_ROOT}/Effekseer/Dev/Cpp")
ignite_collect_sources(_effekseer_core_sources "${_effekseer_root}/Effekseer")
ignite_collect_sources(_effekseer_common_sources "${_effekseer_root}/EffekseerRendererCommon")
ignite_collect_sources(_effekseer_llgi_renderer_sources "${_effekseer_root}/EffekseerRendererLLGI")
ignite_collect_sources(_effekseer_vk_renderer_sources "${_effekseer_root}/EffekseerRendererVulkan")
file(GLOB _effekseer_llgi_core_sources CONFIGURE_DEPENDS
    "${_effekseer_root}/3rdParty/LLGI/src/*.cpp"
    "${_effekseer_root}/3rdParty/LLGI/src/PC/*.cpp"
    "${_effekseer_root}/3rdParty/LLGI/src/Vulkan/*.cpp"
)
if(WIN32)
    file(GLOB _effekseer_llgi_platform_sources CONFIGURE_DEPENDS
        "${_effekseer_root}/3rdParty/LLGI/src/Win/*.cpp"
    )
elseif(UNIX)
    file(GLOB _effekseer_llgi_platform_sources CONFIGURE_DEPENDS
        "${_effekseer_root}/3rdParty/LLGI/src/Linux/*.cpp"
    )
endif()
add_library(Effekseer STATIC
    ${_effekseer_core_sources}
    ${_effekseer_common_sources}
    ${_effekseer_llgi_renderer_sources}
    ${_effekseer_vk_renderer_sources}
    "${_effekseer_root}/EffekseerMaterialCompiler/GLSLGenerator/ShaderGenerator.cpp"
    "${_effekseer_root}/EffekseerMaterialCompiler/Common/ShaderGeneratorCommon.cpp"
    ${_effekseer_llgi_core_sources}
    ${_effekseer_llgi_platform_sources}
)
target_include_directories(Effekseer PUBLIC
    "${_effekseer_root}/Effekseer"
    "${_effekseer_root}/EffekseerRendererCommon"
    "${_effekseer_root}/EffekseerRendererLLGI"
    "${_effekseer_root}/EffekseerRendererVulkan"
    "${_effekseer_root}/3rdParty/LLGI/src"
    "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include"
)
if(IGNITE_VULKAN_SDK_ROOT)
    target_include_directories(Effekseer PUBLIC "${IGNITE_VULKAN_SDK_ROOT}/Include")
endif()
target_compile_definitions(Effekseer PRIVATE ENABLE_VULKAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(Effekseer PUBLIC Vulkan::Vulkan)
if(MSVC)
    target_compile_options(Effekseer PRIVATE /utf-8 /bigobj)
endif()
set_target_properties(Effekseer PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
ignite_set_output_directories(Effekseer)

set(_bc7enc_rdo_cmake_dir "${PROJECT_BINARY_DIR}/thirdparty/bc7enc_rdo")
file(MAKE_DIRECTORY "${_bc7enc_rdo_cmake_dir}")
file(WRITE "${_bc7enc_rdo_cmake_dir}/CMakeLists.txt" [=[
add_library(bc7enc_rdo STATIC
    "${IGNITE_THIRDPARTY_ROOT}/bc7enc_rdo/bc7enc.cpp"
    "${IGNITE_THIRDPARTY_ROOT}/bc7enc_rdo/rgbcx.cpp"
    "${IGNITE_THIRDPARTY_ROOT}/bc7enc_rdo/bc7decomp.cpp"
)
target_include_directories(bc7enc_rdo PUBLIC "${IGNITE_THIRDPARTY_ROOT}/bc7enc_rdo")
if(WIN32)
    target_compile_definitions(bc7enc_rdo PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(bc7enc_rdo PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
if(MSVC)
    foreach(_flag_var CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        string(REGEX REPLACE "/RTC[1csu]+" "" ${_flag_var} "${${_flag_var}}")
        string(REGEX REPLACE "/Od" "" ${_flag_var} "${${_flag_var}}")
    endforeach()
    target_compile_options(bc7enc_rdo PRIVATE /O2 /utf-8)
else()
    target_compile_options(bc7enc_rdo PRIVATE -O2)
endif()
]=])
add_subdirectory("${_bc7enc_rdo_cmake_dir}" "${_bc7enc_rdo_cmake_dir}/build" EXCLUDE_FROM_ALL)
ignite_set_output_directories(bc7enc_rdo)
