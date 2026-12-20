if(NOT DEFINED IGNITE_SOURCE_DIR OR NOT DEFINED IGNITE_BUILD_DIR OR
   NOT DEFINED IGNITE_OUTPUT_DIR OR NOT DEFINED IGNITE_CONFIG OR
   NOT DEFINED IGNITE_ENGINE_LIB_DIR)
    message(FATAL_ERROR "BuildRustEditor.cmake must be invoked by the Ignite CMake target")
endif()

find_program(IGNITE_CARGO_EXECUTABLE cargo REQUIRED)
set(_cargo_args build --manifest-path "${IGNITE_SOURCE_DIR}/crates/Cargo.toml"
    --target-dir "${IGNITE_BUILD_DIR}/cargo" -p ignite_editor)
if(IGNITE_CONFIG MATCHES "^(Debug|Debug-Profiling)$")
    set(_cargo_profile debug)
else()
    set(_cargo_profile release)
    list(APPEND _cargo_args --release)
endif()

# Cargo's build script must use the import library for this CMake configuration.
set(ENV{IGNITE_ENGINE_LIB_DIR} "${IGNITE_ENGINE_LIB_DIR}")
execute_process(
    COMMAND "${IGNITE_CARGO_EXECUTABLE}" ${_cargo_args}
    WORKING_DIRECTORY "${IGNITE_SOURCE_DIR}"
    RESULT_VARIABLE _cargo_result
)
if(NOT _cargo_result EQUAL 0)
    message(FATAL_ERROR "Cargo ignite_editor build failed with exit code ${_cargo_result}")
endif()

file(MAKE_DIRECTORY "${IGNITE_OUTPUT_DIR}")
file(COPY_FILE "${IGNITE_BUILD_DIR}/cargo/${_cargo_profile}/ignite_editor.exe"
    "${IGNITE_OUTPUT_DIR}/Ignite.EditorRs.exe" ONLY_IF_DIFFERENT)
