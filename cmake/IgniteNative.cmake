include_guard(GLOBAL)

function(ignite_configure_native_target target)
    target_include_directories(${target} PRIVATE ${IGNITE_COMMON_INCLUDE_DIRS})
    ignite_apply_native_settings(${target})
    get_target_property(_target_type "${target}" TYPE)
    if(WIN32 AND _target_type STREQUAL "SHARED_LIBRARY")
        set_target_properties(${target} PROPERTIES PREFIX "")
    endif()
    ignite_set_output_directories(${target})
endfunction()

function(ignite_link_external_dependencies target)
    target_link_libraries(${target} PRIVATE SDL3::SDL3 Vulkan::Vulkan)

    if(WIN32)
        target_link_libraries(${target} PRIVATE
            d3d11 d3d12 dxgi d3dcompiler dxguid winmm ws2_32 version bcrypt delayimp
        )
        target_link_libraries(${target} PRIVATE
            "${IGNITE_THIRDPARTY_ROOT}/Mono/lib/windows/libmono-static-sgen.lib"
            "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/windows/x64/fmod_vc.lib"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/Iex-3_4.lib"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXR-3_4.lib"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXRCore-3_4.lib"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXRUtil-3_4.lib"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/IlmThread-3_4.lib"
            "${IGNITE_THIRDPARTY_ROOT}/Imath/lib/win32/Imath-3_2.lib"
        )
        target_link_directories(${target} PRIVATE
            "${IGNITE_THIRDPARTY_ROOT}/SDL3/build/Release"
            "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/windows/x64"
            "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32"
            "${IGNITE_THIRDPARTY_ROOT}/Imath/lib/win32"
        )
        if(IGNITE_VULKAN_SDK_ROOT)
            target_link_directories(${target} PRIVATE "${IGNITE_VULKAN_SDK_ROOT}/Lib")
        endif()
        if(IGNITE_FBX_SDK_ROOT)
            target_link_libraries(${target} PRIVATE
                "$<${IGNITE_USE_DEBUG_CRT}:${IGNITE_FBX_SDK_ROOT}/lib/x64/debug/libfbxsdk-md.lib>"
                "$<${IGNITE_USE_DEBUG_CRT}:${IGNITE_FBX_SDK_ROOT}/lib/x64/debug/libxml2.lib>"
                "$<${IGNITE_USE_DEBUG_CRT}:${IGNITE_FBX_SDK_ROOT}/lib/x64/debug/alembic.lib>"
                "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:${IGNITE_FBX_SDK_ROOT}/lib/x64/release/libfbxsdk-md.lib>"
                "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:${IGNITE_FBX_SDK_ROOT}/lib/x64/release/libxml2.lib>"
                "$<$<NOT:${IGNITE_USE_DEBUG_CRT}>:${IGNITE_FBX_SDK_ROOT}/lib/x64/release/alembic.lib>"
            )
        endif()
    elseif(UNIX)
        target_link_libraries(${target} PRIVATE
            pthread dl m rt glib-2.0
            SDL3::SDL3
            OpenEXRUtil OpenEXR OpenEXRCore IlmThread Iex Imath
            "$<${IGNITE_CONFIG_IS_DEBUG}:fmodL>"
            "$<$<NOT:${IGNITE_CONFIG_IS_DEBUG}>:fmod>"
        )
        target_link_directories(${target} PRIVATE
            "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64"
            /usr/lib /usr/local/lib
        )
        if(IGNITE_VULKAN_SDK_ROOT)
            target_link_directories(${target} PRIVATE "${IGNITE_VULKAN_SDK_ROOT}/lib")
        endif()
        if(IGNITE_FBX_SDK_ROOT)
            target_link_directories(${target} PRIVATE "${IGNITE_FBX_SDK_ROOT}/lib/debug" "${IGNITE_FBX_SDK_ROOT}/lib/release")
            target_link_libraries(${target} PRIVATE fbxsdk)
        endif()
    endif()
endfunction()

function(ignite_stage_existing_runtime_files target)
    set(_existing_files)
    foreach(_candidate IN LISTS ARGN)
        if(EXISTS "${_candidate}" AND NOT IS_DIRECTORY "${_candidate}")
            list(APPEND _existing_files "${_candidate}")
        endif()
    endforeach()

    if(_existing_files)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                ${_existing_files} "$<TARGET_FILE_DIR:${target}>"
            VERBATIM
        )
    endif()
endfunction()

function(ignite_stage_config_runtime_file target debug_file release_file)
    if(EXISTS "${debug_file}" AND EXISTS "${release_file}")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${debug_file},${release_file}>"
                "$<TARGET_FILE_DIR:${target}>"
            VERBATIM
        )
    elseif(EXISTS "${debug_file}")
        ignite_stage_existing_runtime_files(${target} "${debug_file}")
    elseif(EXISTS "${release_file}")
        ignite_stage_existing_runtime_files(${target} "${release_file}")
    endif()
endfunction()

set(_core_root "${PROJECT_SOURCE_DIR}/ignite/core")
ignite_collect_sources(_core_sources "${_core_root}/src")
add_library(Ignite.Core SHARED ${_core_sources})
target_include_directories(Ignite.Core PUBLIC "${_core_root}/src" "${_core_root}/src/ignite")
target_compile_definitions(Ignite.Core PRIVATE IGN_CORE_DLL_EXPORTS VULKAN_HPP_NO_SPACESHIP_OPERATOR JPH_SHARED_LIBRARY JPH_OBJECT_STREAM)
target_link_libraries(Ignite.Core PRIVATE Lua)
ignite_configure_native_target(Ignite.Core)
ignite_link_external_dependencies(Ignite.Core)

if(WIN32)
    set(_core_runtime_files
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/deflate.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXR-3_4.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXRCore-3_4.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/OpenEXRUtil-3_4.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/Iex-3_4.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenEXR/lib/win32/IlmThread-3_4.dll"
        "${IGNITE_THIRDPARTY_ROOT}/OpenJPH/lib/win32/openjph.0.26.dll"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/windows/x64/fmod.dll"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/windows/x64/fmodL.dll"
        "${IGNITE_THIRDPARTY_ROOT}/MochiSharp/ThirdParty/dotnet/host/fxr/9.0.11/x64/nethost.dll"
    )
    if(IGNITE_VULKAN_SDK_ROOT)
        list(APPEND _core_runtime_files "${IGNITE_VULKAN_SDK_ROOT}/Bin/dxcompiler.dll")
    endif()
    ignite_stage_existing_runtime_files(Ignite.Core ${_core_runtime_files})
    if(IGNITE_FBX_SDK_ROOT)
        ignite_stage_config_runtime_file(Ignite.Core
            "${IGNITE_FBX_SDK_ROOT}/lib/x64/debug/libfbxsdk.dll"
            "${IGNITE_FBX_SDK_ROOT}/lib/x64/release/libfbxsdk.dll"
        )
    endif()
elseif(UNIX)
    set(_core_runtime_files
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmod.so"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmod.so.14"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmod.so.14.13"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmodL.so"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmodL.so.14"
        "${IGNITE_THIRDPARTY_ROOT}/FMOD/lib/linux/x64/libfmodL.so.14.13"
    )
    if(IGNITE_VULKAN_SDK_ROOT)
        file(GLOB _dxcompiler_runtime_files "${IGNITE_VULKAN_SDK_ROOT}/lib/libdxcompiler.so*")
        list(APPEND _core_runtime_files ${_dxcompiler_runtime_files})
    endif()
    ignite_stage_existing_runtime_files(Ignite.Core ${_core_runtime_files})
endif()

set(_physics_root "${PROJECT_SOURCE_DIR}/ignite/physics")
ignite_collect_sources(_physics_sources "${_physics_root}/src")
add_library(Ignite.Physics SHARED ${_physics_sources})
target_include_directories(Ignite.Physics PUBLIC "${_physics_root}/src" "${_physics_root}/src/ignite")
target_compile_definitions(Ignite.Physics PRIVATE
    IGN_PHYSICS_DLL_EXPORTS JPH_SHARED_LIBRARY JPH_OBJECT_STREAM
    VULKAN_HPP_NO_SPACESHIP_OPERATOR
)
target_link_libraries(Ignite.Physics PRIVATE Ignite.Core Lua JOLT BOX2D SPDLOG)
if(UNIX)
    target_link_libraries(Ignite.Physics PRIVATE pthread dl m rt glib-2.0)
endif()
ignite_configure_native_target(Ignite.Physics)

set(_engine_root "${PROJECT_SOURCE_DIR}/ignite/engine")
ignite_collect_sources(_engine_sources "${_engine_root}/src")
add_library(Ignite.Engine SHARED ${_engine_sources})
target_include_directories(Ignite.Engine PUBLIC "${_engine_root}/src" "${_engine_root}/src/ignite")
target_compile_definitions(Ignite.Engine PRIVATE
    IGN_DLL_EXPORTS IMGUI_DEFINE_MATH_OPERATORS VULKAN_HPP_NO_SPACESHIP_OPERATOR
    JPH_SHARED_LIBRARY JPH_OBJECT_STREAM RMLUI_STATIC_LIB RMLUI_SDL_VERSION_MAJOR=3
)
target_precompile_headers(Ignite.Engine PRIVATE "${_engine_root}/src/ignite_pch.hpp")
target_link_libraries(Ignite.Engine PRIVATE
    Ignite.Server Ignite.Physics Ignite.Core IMGUI BOX2D STB JOLT SPDLOG TINYGLTF
    NRI ZLIB Lua msdf-atlas-gen msdfgen freetype tracy MochiSharp.Native
    UmbraShaderCompiler IgniteRmlUi meshoptimizer FastNoise Effekseer bc7enc_rdo
)
ignite_configure_native_target(Ignite.Engine)
ignite_link_external_dependencies(Ignite.Engine)
if(WIN32)
    set(_gns_root "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows")
    ignite_stage_config_runtime_file(Ignite.Engine
        "${_gns_root}/Debug/GameNetworkingSockets.dll"
        "${_gns_root}/Release/GameNetworkingSockets.dll"
    )
    ignite_stage_config_runtime_file(Ignite.Engine
        "${_gns_root}/Debug/libcrypto-3-x64.dll"
        "${_gns_root}/Release/libcrypto-3-x64.dll"
    )
    ignite_stage_config_runtime_file(Ignite.Engine
        "${_gns_root}/Debug/libprotobufd.dll"
        "${_gns_root}/Release/libprotobuf.dll"
    )
elseif(UNIX)
    ignite_stage_existing_runtime_files(Ignite.Engine
        "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libGameNetworkingSockets.so"
        "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Linux/libprotobuf.so.23"
    )
endif()

function(ignite_add_application target project_root)
    ignite_collect_sources(_app_sources "${project_root}/src")
    add_executable(${target} ${_app_sources})
    target_include_directories(${target} PRIVATE "${project_root}/src")
    target_compile_definitions(${target} PRIVATE
        IMGUI_DEFINE_MATH_OPERATORS VULKAN_HPP_NO_SPACESHIP_OPERATOR
        JPH_SHARED_LIBRARY JPH_OBJECT_STREAM RMLUI_STATIC_LIB RMLUI_SDL_VERSION_MAJOR=3
    )
    target_link_libraries(${target} PRIVATE
        Ignite.Engine Ignite.Core Ignite.Physics Ignite.Server
        JOLT BOX2D STB SPDLOG TINYGLTF NRI ZLIB Lua
        msdf-atlas-gen msdfgen freetype tracy MochiSharp.Native
        UmbraShaderCompiler IMGUI IgniteRmlUi meshoptimizer
    )
    ignite_configure_native_target(${target})
    ignite_link_external_dependencies(${target})

    if(WIN32)
        set(_gns_root "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_gns_root}/Debug/GameNetworkingSockets.dll,${_gns_root}/Release/GameNetworkingSockets.dll>"
                "$<TARGET_FILE_DIR:${target}>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_gns_root}/Debug/libcrypto-3-x64.dll,${_gns_root}/Release/libcrypto-3-x64.dll>"
                "$<TARGET_FILE_DIR:${target}>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_gns_root}/Debug/libprotobufd.dll,${_gns_root}/Release/libprotobuf.dll>"
                "$<TARGET_FILE_DIR:${target}>"
            VERBATIM
        )
    endif()
endfunction()

if(IGNITE_BUILD_EDITOR)
    set(_editor_root "${PROJECT_SOURCE_DIR}/ignite/editor")
    ignite_add_application(Ignite.Editor "${_editor_root}")
    target_precompile_headers(Ignite.Editor PRIVATE "${_editor_root}/src/pch.hpp")
    if(WIN32)
        foreach(_resource IN ITEMS
            "${_editor_root}/Ignite.Editor.rc"
            "${_editor_root}/resource.h"
            "${_editor_root}/ignite-icon256px.ico"
            "${_editor_root}/ignite-icon256px.png"
        )
            if(EXISTS "${_resource}")
                target_sources(Ignite.Editor PRIVATE "${_resource}")
            endif()
        endforeach()
    endif()
    add_custom_target(Ignite.EditorResources
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${_editor_root}/resources"
            "$<TARGET_FILE_DIR:Ignite.Editor>/resources"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${_editor_root}/resources"
            "${PROJECT_SOURCE_DIR}/bin/$<CONFIG>/resources"
        VERBATIM
    )
    add_dependencies(Ignite.Editor Ignite.EditorResources)
endif()

if(IGNITE_BUILD_RUNTIME)
    set(_runtime_root "${PROJECT_SOURCE_DIR}/ignite/runtime")
    ignite_add_application(Ignite.Runtime "${_runtime_root}")
    target_precompile_headers(Ignite.Runtime PRIVATE "${_runtime_root}/src/pch.hpp")
endif()

if(IGNITE_BUILD_NETWORK)
    ignite_collect_sources(_network_sources "${PROJECT_SOURCE_DIR}/ignite/net/src")
    add_executable(Ignite.Network ${_network_sources})
    target_link_libraries(Ignite.Network PRIVATE
        Ignite.Engine Ignite.Core Ignite.Physics Ignite.Server
        JOLT BOX2D STB SPDLOG TINYGLTF NRI ZLIB Lua
        msdf-atlas-gen msdfgen freetype tracy MochiSharp.Native
        UmbraShaderCompiler IMGUI IgniteRmlUi meshoptimizer
    )
    ignite_configure_native_target(Ignite.Network)
    ignite_link_external_dependencies(Ignite.Network)
    if(WIN32)
        set(_network_gns_root "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows")
        add_custom_command(TARGET Ignite.Network POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_network_gns_root}/Debug/GameNetworkingSockets.dll,${_network_gns_root}/Release/GameNetworkingSockets.dll>"
                "$<TARGET_FILE_DIR:Ignite.Network>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_network_gns_root}/Debug/libcrypto-3-x64.dll,${_network_gns_root}/Release/libcrypto-3-x64.dll>"
                "$<TARGET_FILE_DIR:Ignite.Network>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_network_gns_root}/Debug/libprotobufd.dll,${_network_gns_root}/Release/libprotobuf.dll>"
                "$<TARGET_FILE_DIR:Ignite.Network>"
            VERBATIM
        )
    endif()
endif()

if(IGNITE_BUILD_TESTS)
    set(_test_root "${PROJECT_SOURCE_DIR}/ignite/test")
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" IGNITE_REPO_ROOT_DIR)
    set(IGNITE_PROJECTS_DIR "${IGNITE_REPO_ROOT_DIR}/projects")
    set(IGNITE_TEST_PROJECTS_DIR "${IGNITE_PROJECTS_DIR}/TestProjects")
    set(IGNITE_EXTERNAL_ASSETS_DIR "${IGNITE_PROJECTS_DIR}/ExternalAssets")
    set(_test_generated_dir "${CMAKE_BINARY_DIR}/generated/ignite_test")
    configure_file(
        "${_test_root}/ignite_test_paths.hpp.in"
        "${_test_generated_dir}/ignite_test_paths.hpp"
        @ONLY
    )

    ignite_collect_sources(_test_sources "${_test_root}/src")
    add_executable(Ignite.Test ${_test_sources})
    target_include_directories(Ignite.Test PRIVATE
        "${_test_root}/src"
        "${_test_generated_dir}"
    )
    target_compile_definitions(Ignite.Test PRIVATE
        VULKAN_HPP_NO_SPACESHIP_OPERATOR JPH_SHARED_LIBRARY JPH_OBJECT_STREAM
        RMLUI_STATIC_LIB RMLUI_SDL_VERSION_MAJOR=3
    )
    target_link_libraries(Ignite.Test PRIVATE
        gtest_main Ignite.Engine Ignite.Server Ignite.Core Ignite.Physics
        JOLT ZLIB Lua UmbraShaderCompiler IMGUI BOX2D STB SPDLOG
        TINYGLTF NRI msdf-atlas-gen msdfgen freetype tracy MochiSharp.Native
        IgniteRmlUi meshoptimizer
    )
    ignite_configure_native_target(Ignite.Test)
    ignite_link_external_dependencies(Ignite.Test)
    if(WIN32)
        set(_test_gns_root "${IGNITE_THIRDPARTY_ROOT}/Ignite-Server/ThirdParty/GameNetworkingSockets/lib/Windows")
        add_custom_command(TARGET Ignite.Test POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_test_gns_root}/Debug/GameNetworkingSockets.dll,${_test_gns_root}/Release/GameNetworkingSockets.dll>"
                "$<TARGET_FILE_DIR:Ignite.Test>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_test_gns_root}/Debug/libcrypto-3-x64.dll,${_test_gns_root}/Release/libcrypto-3-x64.dll>"
                "$<TARGET_FILE_DIR:Ignite.Test>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<IF:${IGNITE_USE_DEBUG_CRT},${_test_gns_root}/Debug/libprotobufd.dll,${_test_gns_root}/Release/libprotobuf.dll>"
                "$<TARGET_FILE_DIR:Ignite.Test>"
            VERBATIM
        )
    endif()
    include(CTest)
    add_test(NAME Ignite.Test COMMAND Ignite.Test)
    set_tests_properties(Ignite.Test PROPERTIES
        WORKING_DIRECTORY "${IGNITE_OUTPUT_ROOT}/$<CONFIG>"
    )
endif()
