if(NOT DEFINED IGNITE_SOURCE_DIR OR NOT DEFINED IGNITE_BUILD_DIR OR NOT DEFINED IGNITE_OUTPUT_DIR OR NOT DEFINED IGNITE_CONFIG)
    message(FATAL_ERROR "BuildManaged.cmake must be invoked by the Ignite CMake target")
endif()

find_program(IGNITE_DOTNET_EXECUTABLE dotnet REQUIRED)
if(IGNITE_CONFIG MATCHES "^(Debug|Debug-Profiling)$")
    set(_managed_config Debug)
else()
    set(_managed_config Release)
endif()

set(_managed_config_dir "${IGNITE_BUILD_DIR}/managed-cmake")
set(_managed_obj_dir "${IGNITE_BUILD_DIR}/managed-obj")
set(_managed_props "${_managed_config_dir}/Ignite.Directory.Build.props")
set(_managed_targets "${_managed_config_dir}/Ignite.Directory.Build.targets")
file(MAKE_DIRECTORY "${IGNITE_OUTPUT_DIR}" "${_managed_config_dir}" "${_managed_obj_dir}")

set(_managed_props_content [=[<Project>
  <PropertyGroup>
    <BaseIntermediateOutputPath>$(IGNITE_CMAKE_OBJ_DIR)/$(MSBuildProjectName)/</BaseIntermediateOutputPath>
    <DebugType>pdbonly</DebugType>
    <Nullable>enable</Nullable>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <GenerateRuntimeConfigurationFiles>true</GenerateRuntimeConfigurationFiles>
    <CopyLocalLockFileAssemblies>true</CopyLocalLockFileAssemblies>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <ImplicitUsings>enable</ImplicitUsings>
  </PropertyGroup>
</Project>
]=])
set(_managed_targets_content [=[<Project>
  <PropertyGroup>
    <IntermediateOutputPath>$(IGNITE_CMAKE_OBJ_DIR)/$(Configuration)/$(MSBuildProjectName)/</IntermediateOutputPath>
  </PropertyGroup>
</Project>
]=])

function(ignite_write_file_if_different path content)
    if(EXISTS "${path}")
        file(READ "${path}" _existing_content)
    else()
        set(_existing_content "")
    endif()
    if(NOT "${_existing_content}" STREQUAL "${content}")
        file(WRITE "${path}" "${content}")
    endif()
endfunction()

ignite_write_file_if_different("${_managed_props}" "${_managed_props_content}")
ignite_write_file_if_different("${_managed_targets}" "${_managed_targets_content}")

execute_process(
    COMMAND "${IGNITE_DOTNET_EXECUTABLE}" build
        "${IGNITE_SOURCE_DIR}/IGN-Managed.slnx"
        --configuration "${_managed_config}"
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
