---
name: ignite-build-test
description: Build Ignite Engine (IGN.slnx) with CPU limits, regenerate Premake projects, sync HLSL shaders, verify Lua API stubs, and run the Ignite.Test.exe GoogleTest suite.
---

# Ignite Build, Shader Sync & Test Workflow

Use this skill whenever building C++ code, modifying HLSL shaders, adding/removing source files, editing Lua bindings, or verifying changes against `Ignite.Test.exe`.

## 1. Adding or Removing Source Files
Premake scans `src/**.cpp` and `src/**.hpp`. After creating, renaming, or deleting source files:
```powershell
D:\Dev\IgniteEngine\scripts\downloads\premake5.exe --file=scripts/premake5.lua vs2026
```

## 2. Building Solution (`Debug|x64`)
Locate Visual Studio 2026 MSBuild via `vswhere` and cap parallelism (`/m:6 /p:CL_MPCount=6`, roughly half of max CPU threads on a 12-thread machine; avoid bare `/m`):
```powershell
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\amd64\MSBuild.exe" | Select-Object -First 1
& $msbuild D:\Dev\IgniteEngine\IGN.slnx /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal
```
To build `Ignite.Engine` + `Ignite.Test` incrementally (must pass `SolutionDir` when targeting a `.vcxproj` directly):
```powershell
& $msbuild D:\Dev\IgniteEngine\ignite\test\Ignite.Test.vcxproj /p:SolutionDir=D:\Dev\IgniteEngine\ /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal
```
To build a single target quickly (e.g., runtime only):
```powershell
& $msbuild D:\Dev\IgniteEngine\IGN.slnx /t:App\Ignite_Runtime /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal
```
Verify exit code `0` with `0 Error(s)`.

## 3. Syncing Updated Shaders (Required)
Binaries load shaders from `<cwd>/resources/shaders` (`bin/Debug/resources/shaders` or `bin/Release/resources/shaders`), and cache compiled SPIR-V under `<cwd>/resources/shaders/bin/*.spirv`. Always sync from source after editing `.hlsl` or `.hlsli` files and remove stale `.spirv` files for modified shaders before running tests or executables:
```powershell
Copy-Item -Path D:\Dev\IgniteEngine\ignite\editor\resources\shaders\* -Destination D:\Dev\IgniteEngine\bin\Debug\resources\shaders\ -Recurse -Force
Copy-Item -Path D:\Dev\IgniteEngine\ignite\editor\resources\shaders\* -Destination D:\Dev\IgniteEngine\bin\Release\resources\shaders\ -Recurse -Force
# Optional when forcing recompilation of edited shaders:
# Remove-Item -Force -ErrorAction SilentlyContinue D:\Dev\IgniteEngine\bin\Debug\resources\shaders\bin\<shader>.spirv,D:\Dev\IgniteEngine\bin\Release\resources\shaders\bin\<shader>.spirv
```

## 4. Verifying Lua API Stubs
Whenever adding or updating bindings in `ignite/engine/src/ignite/scripting/lua/lua.cpp`, update `ignite/editor/resources/lua/ignite.d.lua` and verify:
```powershell
python D:\Dev\IgniteEngine\scripts\gen_lua_stubs.py --check
```

## 5. Running GoogleTest (`Ignite.Test.exe`)
`Ignite.Test.exe` is **CWD-independent** — test paths resolve via the generated `ignite_test_paths.hpp` header and `ignite/test/src/test_paths.hpp` helpers (overridable via `IGNITE_REPO_ROOT`, `IGNITE_PROJECTS_DIR`, `IGNITE_TEST_PROJECTS_DIR`, `IGNITE_EXTERNAL_ASSETS_DIR`):
```powershell
# Works from bin/Debug OR from the repo root:
D:\Dev\IgniteEngine\bin\Debug\Ignite.Test.exe
```
Filter specific suites during iteration:
```powershell
D:\Dev\IgniteEngine\bin\Debug\Ignite.Test.exe --gtest_filter="PathValidatorAndExtensionTests*:InputDeltaPreservationTests*:SceneRenderSettingsIsolationTests*:AssetImporterUniqueNaming*:SceneHierarchy*:SceneDuplication*:UndoRedoSystem*:WidgetCanvasUndo*:ThumbnailsAndWatcher*"
```

## 6. Testing Rust GPUI Editor & FFI (`crates/`)
Prepend `D:\Dev\IgniteEngine\bin\Debug` to `$env:PATH` so `Ignite.Engine.dll` resolves during `cargo test`, then build/test `ignite_core` (header/ABI/JSON tests), `ignite_engine_sys` (ABI layout checks), and `ignite_editor` (unit + headless `#[gpui::test]` suites):
```powershell
$env:PATH = "D:\Dev\IgniteEngine\bin\Debug;$env:PATH"
cargo test --manifest-path D:\Dev\IgniteEngine\crates\Cargo.toml -p ignite_core --lib
cargo build --manifest-path D:\Dev\IgniteEngine\crates\Cargo.toml -p ignite_editor
cargo test --manifest-path D:\Dev\IgniteEngine\crates\Cargo.toml -p ignite_engine_sys -p ignite_editor
```

### Test Authoring Hygiene (`test_paths.hpp` & `SharedTestProjectFixture`)
- **Generated Paths Only**: Include `test_paths.hpp` (`RepoRoot()`, `ProjectsDir()`, `TestProjectsDir()`, `ExternalAssetsDir()`, `TestProject(name)`, `CoreFixture(relPath)`, `StarterProjectDir(name)`, `BistroDir()`, `MakeTempDir(testName, cleanFirst)`). Guard optional external fixtures with `IGNITE_REQUIRE_TEST_PATH(pathExpr)` (calls `GTEST_SKIP()` cleanly when absent).
- **No Hardcoded Drive Paths or `test-resources/`**: Never hardcode drive-letter paths (except `C:/Windows/Fonts/...`) and never reference or copy `test-resources/` into `bin/<Config>/`.
- **5 Consolidated Domain Projects**: Reuse `SharedTestProjectFixture<Tag>` (`shared_test_project.hpp`) instead of spawning per-test projects:
  - `PhysicsAndCCTest` (`generateCSharpProject = false`)
  - `GameplayAndInputTest` (`generateCSharpProject = false`)
  - `AssetAndSceneTest` (`generateCSharpProject = false`)
  - `RenderingAndGITest` (`generateCSharpProject = false`)
  - `ScriptingTest` (`generateCSharpProject = true`, built once per suite)
  - Use `MakeTempDir("<TestName>")` under `projects/TestProjects/.temp/` strictly for destructive `Project::Create`/`Open`/`Delete`/packager tests.
- **Skip C# Scaffolding**: Always set `ProjectInfo::generateCSharpProject = false` for non-C# tests so `.slnx`/`.csproj`/`dotnet` build hooks are skipped.
- Qualify `ignite::UUID` explicitly in tests that pull in Windows SDK headers (`vfs.hpp` -> `<Windows.h>`/`<rpc.h>` defines global `::UUID`), preventing `error C2872: 'UUID': ambiguous symbol`.
- Whenever a test calls `Project::Open(...)` or activates a `Project` with C# scripting, release local `Ref<Project>` handles and call `Project::CloseActive()` before the test finishes so HostFXR / CoreCLR shuts down cleanly prior to CRT static teardown.
