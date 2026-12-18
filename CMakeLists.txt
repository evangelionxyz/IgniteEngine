cmake_minimum_required(VERSION 3.28)

project(IgniteEngine LANGUAGES C CXX)

if(WIN32)
    enable_language(RC)
endif()

include(cmake/IgniteOptions.cmake)

option(IGNITE_BUILD_EDITOR "Build Ignite.Editor" ON)
option(IGNITE_BUILD_RUNTIME "Build Ignite.Runtime" ON)
option(IGNITE_BUILD_NETWORK "Build Ignite.Network" ON)
option(IGNITE_BUILD_TESTS "Build Ignite.Test" ON)
option(IGNITE_BUILD_MANAGED "Add the optional .NET build target" OFF)
option(IGNITE_BUILD_RUST "Build and link the Rust core library" ON)

include(cmake/IgniteThirdParty.cmake)
include(cmake/IgniteNative.cmake)
include(cmake/IgniteLanguageTargets.cmake)
