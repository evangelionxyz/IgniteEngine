if(NOT DEFINED IGNITE_SOURCE_DIR OR NOT DEFINED IGNITE_BUILD_DIR OR NOT DEFINED IGNITE_OUTPUT_DIR OR NOT DEFINED IGNITE_CONFIG)
    message(FATAL_ERROR "BuildManaged.cmake must be invoked by the Ignite CMake target")
endif()

find_program(IGNITE_DOTNET_EXECUTABLE dotnet REQUIRED)
if(IGNITE_CONFIG MATCHES "^(Debug|Debug-Profiling)$")
    set(_managed_config Debug)
else()
    set(_managed_config Release)
endif()

set(_managed_obj_dir "${IGNITE_BUILD_DIR}/managed-obj")
set(_managed_props "${CMAKE_CURRENT_LIST_DIR}/managed/Directory.Build.props")
set(_managed_targets "${CMAKE_CURRENT_LIST_DIR}/managed/Directory.Build.targets")
file(MAKE_DIRECTORY "${IGNITE_OUTPUT_DIR}" "${_managed_obj_dir}")

# Keep the managed project graph within one MSBuild invocation. CMake may
# already be building several native projects in parallel.
set(ENV{DOTNET_CLI_TELEMETRY_OPTOUT} 1)
execute_process(
    COMMAND "${IGNITE_DOTNET_EXECUTABLE}" build
        "${IGNITE_SOURCE_DIR}/IGN-Managed.slnx"
        --configuration "${_managed_config}"
        --disable-build-servers
        -m:1
        -p:Platform=x64
        "-p:OutputPath=${IGNITE_OUTPUT_DIR}/"
        "-p:BaseOutputPath=${IGNITE_OUTPUT_DIR}/"
        "-p:IGNITE_CMAKE_OBJ_DIR=${_managed_obj_dir}"
        "-p:DirectoryBuildPropsPath=${_managed_props}"
        "-p:DirectoryBuildTargetsPath=${_managed_targets}"
        -p:AppendTargetFrameworkToOutputPath=false
    WORKING_DIRECTORY "${IGNITE_SOURCE_DIR}"
    RESULT_VARIABLE _dotnet_result
)
if(NOT _dotnet_result EQUAL 0)
    message(FATAL_ERROR ".NET build failed with exit code ${_dotnet_result}")
endif()
