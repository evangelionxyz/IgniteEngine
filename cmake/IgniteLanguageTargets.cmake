include_guard(GLOBAL)

set(_ignite_cmake_scripts "${PROJECT_SOURCE_DIR}/cmake")

add_custom_target(ignite-rust
    COMMAND "${CMAKE_COMMAND}"
        "-DIGNITE_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DIGNITE_BUILD_DIR=${PROJECT_BINARY_DIR}"
        "-DIGNITE_OUTPUT_DIR=${IGNITE_OUTPUT_ROOT}/$<CONFIG>"
        "-DIGNITE_CONFIG=$<CONFIG>"
        -P "${_ignite_cmake_scripts}/BuildRust.cmake"
    VERBATIM
    USES_TERMINAL
)

add_custom_target(ignite-managed
    COMMAND "${CMAKE_COMMAND}"
        "-DIGNITE_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DIGNITE_BUILD_DIR=${PROJECT_BINARY_DIR}"
        "-DIGNITE_OUTPUT_DIR=${IGNITE_OUTPUT_ROOT}/$<CONFIG>"
        "-DIGNITE_CONFIG=$<CONFIG>"
        -P "${_ignite_cmake_scripts}/BuildManaged.cmake"
    VERBATIM
    USES_TERMINAL
)

if(IGNITE_BUILD_RUST)
    if(WIN32)
        set(_rust_link_library
            "${PROJECT_BINARY_DIR}/cargo/$<IF:${IGNITE_CONFIG_IS_DEBUG},debug,release>/ignite_core.dll.lib"
        )
    elseif(UNIX)
        set(_rust_link_library
            "${PROJECT_BINARY_DIR}/cargo/$<IF:${IGNITE_CONFIG_IS_DEBUG},debug,release>/libignite_core.so"
        )
    endif()

    foreach(_target IN ITEMS Ignite.Core Ignite.Physics Ignite.Engine Ignite.Editor Ignite.Runtime Ignite.Network Ignite.Test)
        if(TARGET "${_target}")
            target_link_libraries("${_target}" PRIVATE "${_rust_link_library}")
            add_dependencies("${_target}" ignite-rust)
        endif()
    endforeach()

    # The Rust editor imports the engine DLL. Build it after the native import
    # library exists, while keeping the independent Rust core ahead of native links.
    if(WIN32 AND IGNITE_BUILD_EDITOR)
        add_custom_target(ignite-rust-editor ALL
            COMMAND "${CMAKE_COMMAND}"
                "-DIGNITE_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
                "-DIGNITE_BUILD_DIR=${PROJECT_BINARY_DIR}"
                "-DIGNITE_OUTPUT_DIR=${IGNITE_OUTPUT_ROOT}/$<CONFIG>"
                "-DIGNITE_CONFIG=$<CONFIG>"
                "-DIGNITE_ENGINE_LIB_DIR=$<TARGET_LINKER_FILE_DIR:Ignite.Engine>"
                -P "${_ignite_cmake_scripts}/BuildRustEditor.cmake"
            DEPENDS Ignite.Engine ignite-rust
            VERBATIM
            USES_TERMINAL
        )
        if(TARGET Ignite.EditorResources)
            add_dependencies(ignite-rust-editor Ignite.EditorResources)
        endif()
        if(TARGET Ignite.Editor)
            add_dependencies(Ignite.Editor ignite-rust-editor)
        endif()
    endif()
endif()

if(IGNITE_BUILD_MANAGED)
    foreach(_target IN ITEMS Ignite.Editor Ignite.Runtime Ignite.Test)
        if(TARGET "${_target}")
            add_dependencies("${_target}" ignite-managed)
        endif()
    endforeach()
endif()
