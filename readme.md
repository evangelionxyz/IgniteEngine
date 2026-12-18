# Ignite Engine

Work in progress C++ Game Engine

[![CI-Pipeline](https://github.com/evangelionxyz/IgniteEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/evangelionxyz/IgniteEngine/actions/workflows/ci.yml)
[![GitHub Stars](https://img.shields.io/github/stars/evangelionxyz/IgniteEngine?style=flat&label=stars)](https://github.com/evangelionxyz/IgniteEngine/stargazers)
[![XERJ Corpus Hub contributor](https://hub.xerj.org/contributors/evangelionxyz/badge.svg)](https://hub.xerj.org/contributors/evangelionxyz)

## Prerequisites

- **C++ Compiler**: C++23 compliant (`MSVC v143+` / VS 2022+ on Windows, `GCC 14+` or `Clang 18+` on Linux)
- **Rust Toolchain**: `cargo` & `rustc` (stable)
- **.NET SDK**: .NET 10.0 SDK
- **Python**: Python 3.10+
- **Vulkan SDK**: Vulkan SDK 1.4+ (automatically downloaded on Linux if not present)
- **CMake**: 3.28+

## Installation

### Clone Repository Recursively

We actively develop on the `dev` branch. Clone with `--recursive` to initialize git submodules:
```bash
git clone --recursive https://github.com/evangelionxyz/IgniteEngine.git -b dev
```

## Experimental CMake Build

CMake is being brought up in parallel with Premake. `scripts/premake5.lua`, `gen.bat`, and `gen.sh` remain the supported build path until the CMake build has been validated across the engine targets and CI. CMake binaries and managed outputs go to `bin-cmake/`; the Editor resource bundle is also copied to `bin/<config>/resources` for the existing runtime path.

Configure and build the native targets with the same compiler toolchain and SDKs used by the Premake build:

From a Visual Studio Developer PowerShell, configure with the VS 2026 multi-config generator so all six Ignite configurations are available:

```cmd
cmake -S . -B bin-cmake/vs2026-build -G "Visual Studio 18 2026" -A x64
cmake --build bin-cmake/vs2026-build --config Debug --parallel 6
```

The CMake build includes `Ignite.Editor`, `Ignite.Runtime`, `Ignite.Network`, and `Ignite.Test` by default. The Rust core is built and linked by default because the native targets call its C ABI. The .NET build remains opt-in; enable it with `-DIGNITE_BUILD_MANAGED=ON`. Both custom build targets can also be invoked separately as `ignite-rust` and `ignite-managed`. Use `ctest --test-dir bin-cmake/vs2026-build -C Debug --output-on-failure` to run the registered native test target. This initial CMake pass still expects the external SDKs and bundled binary dependencies that the existing setup scripts provision; missing inputs should be resolved before considering it a Premake replacement.

## Windows Build

1. Run the bootstrap script to download dependencies, build prerequisites, and generate Visual Studio project files:
```cmd
gen.bat
```

2. Restore and Build with MSBuild (or open `IGN.slnx` in Visual Studio):
```cmd
msbuild IGN.slnx /t:Restore /p:Configuration=Debug /p:Platform=x64
msbuild IGN.slnx /t:Build /p:Configuration=Debug /p:Platform=x64
```

To build in Release configuration, replace `Debug` with `Release`.

## Linux Build (Native & WSL2)

1. Run the bootstrap script to install system packages via `apt`, configure SDKs, install .NET tooling symlinks, and generate GNU Makefiles:
```bash
chmod +x gen.sh
./gen.sh
```

2. Build the Editor:
```bash
make -j$(nproc) config=debug Ignite.Editor
```

3. Build the C# Script Engine:
```bash
make -j$(nproc) config=debug Ignite.ScriptEngine
```

4. Build and Run the Test Suite:
```bash
make -j$(nproc) config=debug Ignite.Test
./bin/Debug/Ignite.Test
```

> **Note**: For Release builds, use `config=release` (binaries are emitted to `bin/Release/`).

## Docker Build

```bash
# 1. Build the Docker image once
docker build -t ignite-image:latest .

# 2. Run container with source tree mounted
docker run -it --rm -v "${PWD}:/workspace" ignite-image:latest

# 3. Inside container: generate project files
python3 scripts/setup.py

# 4. Build C++ Editor
make -j$(nproc) config=debug Ignite.Editor

# 5. Build C# ScriptEngine
make -j$(nproc) config=debug Ignite.ScriptEngine

# 6. Build and run tests
make -j$(nproc) config=debug Ignite.Test
./bin/Debug/Ignite.Test
```

## Preview

<div style='display:flex;flex-direction:column;width:80%;margin:auto; gap:12px'>
  <img src="ignite/editor/resources/examples/image_01.png">
  <img src="ignite/editor/resources/examples/image_02.png">
  <img src="ignite/editor/resources/examples/image_03.png">
  <img src="ignite/editor/resources/examples/image_04.png">
  <img src="ignite/editor/resources/examples/image_05.png">
  <img src="ignite/editor/resources/examples/image_06.png">
  <img src="ignite/editor/resources/examples/image_07.png">
  <img src="ignite/editor/resources/examples/image_08.png">
  <img src="ignite/editor/resources/examples/image_09.png">
  <img src="ignite/editor/resources/examples/image_10.png">
  <img src="ignite/editor/resources/examples/image_11.png">
  <img src="ignite/editor/resources/examples/image_12.png">
</div>
