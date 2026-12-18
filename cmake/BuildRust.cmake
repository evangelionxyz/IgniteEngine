if(NOT DEFINED IGNITE_SOURCE_DIR OR NOT DEFINED IGNITE_BUILD_DIR OR NOT DEFINED IGNITE_CONFIG)
    message(FATAL_ERROR "BuildRust.cmake must be invoked by the Ignite CMake target")
endif()

find_program(IGNITE_CARGO_EXECUTABLE cargo REQUIRED)
set(_cargo_args build --manifest-path "${IGNITE_SOURCE_DIR}/crates/Cargo.toml" --target-dir "${IGNITE_BUILD_DIR}/cargo")
if(NOT IGNITE_CONFIG MATCHES "^(Debug|Debug-Profiling)$")
    list(APPEND _cargo_args --release)
endif()

execute_process(
    COMMAND "${IGNITE_CARGO_EXECUTABLE}" ${_cargo_args}
    WORKING_DIRECTORY "${IGNITE_SOURCE_DIR}"
    RESULT_VARIABLE _cargo_result
)
if(NOT _cargo_result EQUAL 0)
    message(FATAL_ERROR "Cargo build failed with exit code ${_cargo_result}")
endif()

if(IGNITE_CONFIG MATCHES "^(Debug|Debug-Profiling)$")
    set(_cargo_profile debug)
else()
    set(_cargo_profile release)
endif()

if(WIN32)
    set(_rust_runtime "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/ignite_core.dll")
    set(_rust_import_library "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/ignite_core.dll.lib")
    set(_rust_symbols "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/ignite_core.pdb")
    set(_rust_runtime_name ignite_core.dll)
else()
    set(_rust_runtime "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/libignite_core.so")
    set(_rust_symbols "")
    set(_rust_runtime_name libignite_core.so)
endif()

if(NOT EXISTS "${_rust_runtime}")
    message(FATAL_ERROR "Cargo completed but expected runtime was not produced: ${_rust_runtime}")
endif()
if(WIN32 AND NOT EXISTS "${_rust_import_library}")
    message(FATAL_ERROR "Cargo completed but expected import library was not produced: ${_rust_import_library}")
endif()
file(MAKE_DIRECTORY "${IGNITE_OUTPUT_DIR}")
file(COPY_FILE "${_rust_runtime}" "${IGNITE_OUTPUT_DIR}/${_rust_runtime_name}" ONLY_IF_DIFFERENT)
if(_rust_symbols AND EXISTS "${_rust_symbols}")
    file(COPY_FILE "${_rust_symbols}" "${IGNITE_OUTPUT_DIR}/ignite_core.pdb" ONLY_IF_DIFFERENT)
endif()

if(WIN32)
    set(_editor_args ${_cargo_args})
    list(APPEND _editor_args -p ignite_editor)
    execute_process(
        COMMAND "${IGNITE_CARGO_EXECUTABLE}" ${_editor_args}
        WORKING_DIRECTORY "${IGNITE_SOURCE_DIR}"
        RESULT_VARIABLE _editor_result
    )
    if(NOT _editor_result EQUAL 0)
        message(FATAL_ERROR "Cargo ignite_editor build failed with exit code ${_editor_result}")
    endif()

    set(_editor_executable "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/ignite_editor.exe")
    if(NOT EXISTS "${_editor_executable}")
        message(FATAL_ERROR "Cargo completed but expected editor executable was not produced: ${_editor_executable}")
    endif()
    file(COPY_FILE "${_editor_executable}" "${IGNITE_OUTPUT_DIR}/Ignite.EditorRs.exe" ONLY_IF_DIFFERENT)
endif()
