include_guard(GLOBAL)

if(CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_CONFIGURATION_TYPES
        "Debug;Release;Shipping;Debug-Profiling;Release-Profiling;Shipping-Profiling"
        CACHE STRING "Ignite build configurations" FORCE
    )
elseif(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Ignite build configuration" FORCE)
endif()

set(IGNITE_CONFIG_IS_DEBUG "$<OR:$<CONFIG:Debug>,$<STREQUAL:$<CONFIG>,Debug-Profiling>>")
set(IGNITE_CONFIG_IS_RELEASE "$<OR:$<CONFIG:Release>,$<STREQUAL:$<CONFIG>,Release-Profiling>>")
set(IGNITE_CONFIG_IS_SHIPPING "$<OR:$<CONFIG:Shipping>,$<STREQUAL:$<CONFIG>,Shipping-Profiling>>")
set(IGNITE_CONFIG_IS_DEBUG_PROFILING "$<STREQUAL:$<CONFIG>,Debug-Profiling>")
set(IGNITE_CONFIG_IS_RELEASE_PROFILING "$<STREQUAL:$<CONFIG>,Release-Profiling>")
set(IGNITE_CONFIG_IS_SHIPPING_PROFILING "$<STREQUAL:$<CONFIG>,Shipping-Profiling>")
set(IGNITE_CONFIG_HAS_SYMBOLS "$<OR:$<CONFIG:Debug>,$<CONFIG:Release>,$<STREQUAL:$<CONFIG>,Debug-Profiling>,$<STREQUAL:$<CONFIG>,Release-Profiling>>")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(IGNITE_ENABLE_ASAN "Enable AddressSanitizer on Ignite native targets" OFF)
option(IGNITE_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer on Ignite native targets (Clang/GCC only)" OFF)

set(_ignite_is_clang_cl FALSE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(_ignite_is_clang_cl TRUE)
endif()

if(IGNITE_ENABLE_ASAN AND (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR _ignite_is_clang_cl))
    # MSVC and clang-cl ASan are incompatible with /RTC1 (enabled by default in Debug)
    foreach(_flag_var CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        string(REGEX REPLACE "/RTC[1csu]+" "" ${_flag_var} "${${_flag_var}}")
    endforeach()
endif()

if((IGNITE_ENABLE_ASAN OR IGNITE_ENABLE_UBSAN) AND _ignite_is_clang_cl)
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" -print-resource-dir
        OUTPUT_VARIABLE _ignite_clang_resource_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(_ignite_clang_resource_dir)
        file(TO_CMAKE_PATH "${_ignite_clang_resource_dir}/lib/windows" IGNITE_CLANG_RT_DIR)
    endif()
endif()

if(IGNITE_ENABLE_ASAN AND _ignite_is_clang_cl)
    # clang-cl ASan on Windows does not support the debug CRT (/MDd)
    set(IGNITE_USE_DEBUG_CRT "0")
else()
    set(IGNITE_USE_DEBUG_CRT "${IGNITE_CONFIG_IS_DEBUG}")
endif()

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<${IGNITE_USE_DEBUG_CRT}:Debug>DLL"
    )
endif()

if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
        "$<${IGNITE_CONFIG_HAS_SYMBOLS}:ProgramDatabase>"
    )
endif()

set(IGNITE_SOURCE_ROOT "${PROJECT_SOURCE_DIR}")
set(IGNITE_THIRDPARTY_ROOT "${PROJECT_SOURCE_DIR}/thirdparty")
set(IGNITE_OUTPUT_ROOT "${PROJECT_SOURCE_DIR}/bin" CACHE PATH
    "Output directory for CMake builds (kept separate from Premake's bin directory)"
)

foreach(_kind RUNTIME LIBRARY ARCHIVE PDB COMPILE_PDB)
    set(CMAKE_${_kind}_OUTPUT_DIRECTORY "${IGNITE_OUTPUT_ROOT}/$<CONFIG>")
endforeach()

function(ignite_set_output_directories target)
    foreach(_kind RUNTIME LIBRARY ARCHIVE PDB COMPILE_PDB)
        set_target_properties(${target} PROPERTIES
            ${_kind}_OUTPUT_DIRECTORY "${IGNITE_OUTPUT_ROOT}/$<CONFIG>"
        )
    endforeach()
endfunction()

function(ignite_collect_sources out_var root)
    file(GLOB_RECURSE _files CONFIGURE_DEPENDS
        "${root}/*.c"
        "${root}/*.cc"
        "${root}/*.cpp"
        "${root}/*.cxx"
    )
    set(${out_var} "${_files}" PARENT_SCOPE)
endfunction()

function(ignite_collect_project_files out_var root)
    file(GLOB_RECURSE _files CONFIGURE_DEPENDS
        "${root}/*.c"
        "${root}/*.cc"
        "${root}/*.cpp"
        "${root}/*.cxx"
        "${root}/*.h"
        "${root}/*.hh"
        "${root}/*.hpp"
        "${root}/*.hxx"
        "${root}/*.inl"
    )
    set(${out_var} "${_files}" PARENT_SCOPE)
endfunction()

function(ignite_apply_native_settings target)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_definitions(${target} PRIVATE
        "$<${IGNITE_CONFIG_IS_DEBUG}:IGN_DEBUG_BUILD>"
        "$<${IGNITE_CONFIG_IS_DEBUG}:DEBUG>"
        "$<${IGNITE_USE_DEBUG_CRT}:_DEBUG>"
        "$<${IGNITE_CONFIG_IS_DEBUG}:JPH_FLOATING_POINT_EXCEPTIONS_ENABLED>"
        "$<${IGNITE_CONFIG_IS_DEBUG}:JPH_DEBUG_RENDERER>"
        "$<${IGNITE_CONFIG_IS_DEBUG}:JPH_PROFILE_ENABLED>"
        "$<${IGNITE_CONFIG_IS_DEBUG_PROFILING}:IGN_ENABLE_TRACY>"
        "$<${IGNITE_CONFIG_IS_RELEASE}:IGN_RELEASE_BUILD>"
        "$<${IGNITE_CONFIG_IS_RELEASE}:NDEBUG>"
        "$<${IGNITE_CONFIG_IS_RELEASE_PROFILING}:IGN_ENABLE_TRACY>"
        "$<${IGNITE_CONFIG_IS_RELEASE_PROFILING}:JPH_PROFILE_ENABLED>"
        "$<${IGNITE_CONFIG_IS_SHIPPING}:IGN_SHIPPING_BUILD>"
        "$<${IGNITE_CONFIG_IS_SHIPPING}:NDEBUG>"
        "$<${IGNITE_CONFIG_IS_SHIPPING_PROFILING}:IGN_ENABLE_TRACY>"
        "$<${IGNITE_CONFIG_IS_SHIPPING_PROFILING}:JPH_PROFILE_ENABLED>"
    )

    if(WIN32)
        target_compile_definitions(${target} PRIVATE
            PLATFORM_WINDOWS
            NOMINMAX
            WIN32
            _WINDOWS
            _WIN32_WINNT=0x0A00
            _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
            _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS
            _CRT_SECURE_NO_WARNINGS
            IGNITE_WITH_DX12
            IGNITE_WITH_VULKAN
            VK_USE_PLATFORM_WIN32_KHR
        )
        target_compile_options(${target} PRIVATE
            "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>"
            "$<$<CXX_COMPILER_ID:MSVC>:/bigobj>"
            "$<$<CXX_COMPILER_ID:MSVC>:/wd4099>"
            "$<$<CXX_COMPILER_ID:MSVC>:/arch:AVX2>"
            "$<$<CXX_COMPILER_ID:GNU>:-mavx2>"
            "$<$<AND:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_FRONTEND_VARIANT:MSVC>>:/clang:-mavx2>"
            "$<$<AND:$<CXX_COMPILER_ID:Clang>,$<NOT:$<CXX_COMPILER_FRONTEND_VARIANT:MSVC>>>:-mavx2>"
        )
    elseif(UNIX)
        target_compile_definitions(${target} PRIVATE PLATFORM_LINUX IGNITE_WITH_VULKAN)
        target_compile_options(${target} PRIVATE
            "$<$<CXX_COMPILER_ID:GNU>:-mavx2>"
            "$<$<CXX_COMPILER_ID:Clang>:-mavx2>"
        )
    endif()

    if(IGNITE_ENABLE_ASAN)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            target_compile_options(${target} PRIVATE /fsanitize=address /Zi)
            # Prevent std::vector/std::string ABI mismatch with non-ASan prebuilt .libs (OpenEXR, FBX SDK, Mono)
            target_compile_definitions(${target} PRIVATE
                _DISABLE_VECTOR_ANNOTATION
                _DISABLE_STRING_ANNOTATION
            )
        elseif(_ignite_is_clang_cl)
            target_compile_options(${target} PRIVATE -fsanitize=address /Oy- /Zi)
            target_compile_definitions(${target} PRIVATE
                _DISABLE_VECTOR_ANNOTATION
                _DISABLE_STRING_ANNOTATION
            )
            if(IGNITE_CLANG_RT_DIR AND EXISTS "${IGNITE_CLANG_RT_DIR}/clang_rt.asan_dynamic-x86_64.lib")
                target_link_libraries(${target} PRIVATE
                    "${IGNITE_CLANG_RT_DIR}/clang_rt.asan_dynamic-x86_64.lib"
                    "${IGNITE_CLANG_RT_DIR}/clang_rt.asan_dynamic_runtime_thunk-x86_64.lib"
                )
            endif()
        else()
            target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
            target_link_options(${target} PRIVATE -fsanitize=address)
        endif()
    endif()

    if(IGNITE_ENABLE_UBSAN)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            message(WARNING "IGNITE_ENABLE_UBSAN is not supported by MSVC cl.exe; use Clang/clang-cl or Linux for UBSan.")
        elseif(_ignite_is_clang_cl)
            target_compile_options(${target} PRIVATE -fsanitize=undefined /Oy- /Zi)
            # clang_rt.asan_dynamic already bundles UBSan; only link standalone UBSan when ASan is off
            if(NOT IGNITE_ENABLE_ASAN AND IGNITE_CLANG_RT_DIR AND EXISTS "${IGNITE_CLANG_RT_DIR}/clang_rt.ubsan_standalone-x86_64.lib")
                target_link_libraries(${target} PRIVATE
                    "${IGNITE_CLANG_RT_DIR}/clang_rt.ubsan_standalone-x86_64.lib"
                    "${IGNITE_CLANG_RT_DIR}/clang_rt.ubsan_standalone_cxx-x86_64.lib"
                )
            endif()
        else()
            target_compile_options(${target} PRIVATE -fsanitize=undefined -fno-omit-frame-pointer -g)
            target_link_options(${target} PRIVATE -fsanitize=undefined)
        endif()
    endif()
endfunction()

set(IGNITE_COMMON_INCLUDE_DIRS
    "${PROJECT_SOURCE_DIR}/ignite/core/src"
    "${PROJECT_SOURCE_DIR}/ignite/engine/src"
    "${PROJECT_SOURCE_DIR}/ignite/physics/src"
    "${PROJECT_SOURCE_DIR}/ignite/editor/src"
    "${PROJECT_SOURCE_DIR}/ignite/runtime/src"
    "${PROJECT_SOURCE_DIR}/ignite/test/src"
    "${PROJECT_SOURCE_DIR}/ignite/net/src"
    "${IGNITE_THIRDPARTY_ROOT}/BOX2D/include"
    "${IGNITE_THIRDPARTY_ROOT}/D3D12MemoryAllocator/include"
    "${IGNITE_THIRDPARTY_ROOT}/D3D12MemoryAllocator/src"
    "${IGNITE_THIRDPARTY_ROOT}/DirectX-Headers/include"
    "${IGNITE_THIRDPARTY_ROOT}/Effekseer/Dev/Cpp/Effekseer"
    "${IGNITE_THIRDPARTY_ROOT}/Effekseer/Dev/Cpp/EffekseerRendererCommon"
    "${IGNITE_THIRDPARTY_ROOT}/Effekseer/Dev/Cpp/EffekseerRendererLLGI"
    "${IGNITE_THIRDPARTY_ROOT}/Effekseer/Dev/Cpp/EffekseerRendererVulkan"
    "${IGNITE_THIRDPARTY_ROOT}/entt"
    "${IGNITE_THIRDPARTY_ROOT}/Filewatcher/include"
    "${IGNITE_THIRDPARTY_ROOT}/FMOD/include"
    "${IGNITE_THIRDPARTY_ROOT}/GLM"
    "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/Networking/source"
    "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/include"
    "${IGNITE_THIRDPARTY_ROOT}/ImGui"
    "${IGNITE_THIRDPARTY_ROOT}/imgui_node_editor"
    "${IGNITE_THIRDPARTY_ROOT}/Imath/include/Imath"
    "${IGNITE_THIRDPARTY_ROOT}/JOLT"
    "${IGNITE_THIRDPARTY_ROOT}/JSON"
    "${IGNITE_THIRDPARTY_ROOT}/lua"
    "${IGNITE_THIRDPARTY_ROOT}/meshoptimizer/src"
    "${IGNITE_THIRDPARTY_ROOT}/MONO/include"
    "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdf-atlas-gen"
    "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdfgen"
    "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdfgen/include"
    "${IGNITE_THIRDPARTY_ROOT}/MSDF-ATLAS-GEN/msdfgen/freetype/include"
    "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/MochiSharp.Native/Source"
    "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/NetCore/include"
    "${IGNITE_THIRDPARTY_ROOT}/NRI/Include"
    "${IGNITE_THIRDPARTY_ROOT}/NRI/Source"
    "${IGNITE_THIRDPARTY_ROOT}/Nuklear"
    "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/include"
    "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/include/OpenEXR"
    "${IGNITE_THIRDPARTY_ROOT}/RmlUi/Include"
    "${IGNITE_THIRDPARTY_ROOT}/RmlUi/Backends"
    "${IGNITE_THIRDPARTY_ROOT}/SPDLOG/include"
    "${IGNITE_THIRDPARTY_ROOT}/STB/include"
    "${IGNITE_THIRDPARTY_ROOT}/SDL3/include"
    "${IGNITE_THIRDPARTY_ROOT}/TINYGLTF/include"
    "${IGNITE_THIRDPARTY_ROOT}/tracy/public"
    "${IGNITE_THIRDPARTY_ROOT}/UmbraShaderCompiler/Include"
    "${IGNITE_THIRDPARTY_ROOT}/Vulkan-Headers/include"
    "${IGNITE_THIRDPARTY_ROOT}/VulkanMemoryAllocator/include"
    "${IGNITE_THIRDPARTY_ROOT}/VulkanMemoryAllocator/src"
    "${IGNITE_THIRDPARTY_ROOT}/YAML/include"
    "${IGNITE_THIRDPARTY_ROOT}/ZLIB"
)

if(NOT IGNITE_VULKAN_SDK_ROOT AND DEFINED ENV{VULKAN_SDK})
    file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}" IGNITE_VULKAN_SDK_ROOT)
else()
    set(IGNITE_VULKAN_SDK_ROOT "${IGNITE_VULKAN_SDK_ROOT}" CACHE PATH "Vulkan SDK root")
endif()
if(IGNITE_VULKAN_SDK_ROOT)
    list(APPEND IGNITE_COMMON_INCLUDE_DIRS "${IGNITE_VULKAN_SDK_ROOT}/Include")
endif()

if(NOT IGNITE_FBX_SDK_ROOT AND DEFINED ENV{FBX_SDK})
    file(TO_CMAKE_PATH "$ENV{FBX_SDK}" IGNITE_FBX_SDK_ROOT)
else()
    set(IGNITE_FBX_SDK_ROOT "${IGNITE_FBX_SDK_ROOT}" CACHE PATH "Autodesk FBX SDK root")
endif()
if(IGNITE_FBX_SDK_ROOT)
    list(APPEND IGNITE_COMMON_INCLUDE_DIRS "${IGNITE_FBX_SDK_ROOT}/include")
endif()
