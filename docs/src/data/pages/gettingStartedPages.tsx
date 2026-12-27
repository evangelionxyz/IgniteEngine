import { Accordion } from "../../components/Accordion";
import { CodeBlock } from "../../components/CodeBlock";
import { DataTable } from "../../components/DataTable";
import { Tabs, type TabItem } from "../../components/Tabs";
import {
  BootstrapFlowDiagram,
  BuildShaderPipelineDiagram,
  EngineArchitectureDiagram,
  TestVerificationDiagram,
} from "../../components/diagrams/FoundationDiagrams";
import type { DocPageContent } from "../types";

export const BUILD_TABS: TabItem[] = [
  {
    id: "windows",
    label: "Windows (Premake)",
    content: (
      <div>
        <p className="mb-3 text-[14px] text-[var(--ink-secondary)]">
          Bootstrap dependencies (Vulkan SDK 1.4+, Autodesk FBX SDK, AMD FidelityFX SDK, and
          Premake5) and generate the Visual Studio 2026 solutions (<code>IGN.slnx</code> and{" "}
          <code>IGN-Managed.slnx</code>):
        </p>
        <CodeBlock
          label="cmd / PowerShell — bootstrap & build"
          language="cmd"
          code={`# 1. Clone recursively on the active dev branch
git clone --recursive https://github.com/evangelionxyz/IgniteEngine.git -b dev
cd IgniteEngine

# 2. Download SDKs and generate Visual Studio project files
gen.bat

# 3. Restore and build (capped to 6 parallel jobs on a 12-thread CPU)
msbuild IGN.slnx /t:Restore /p:Configuration=Debug /p:Platform=x64
msbuild IGN.slnx /t:Build /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal`}
        />
        <p className="mt-2 text-[13.5px] text-[var(--ink-muted)]">
          Replace <code>Debug</code> with <code>Release</code>, <code>Shipping</code>, or any{" "}
          <code>*-Profiling</code> variant. All native and managed outputs land under{" "}
          <code>bin/&lt;Config&gt;/</code>.
        </p>
      </div>
    ),
  },
  {
    id: "linux",
    label: "Linux / WSL2",
    content: (
      <div>
        <p className="mb-3 text-[14px] text-[var(--ink-secondary)]">
          <code>gen.sh</code> supports both Debian/Ubuntu (<code>apt-get</code>) and Arch Linux (
          <code>pacman</code>), configures the newest Clang, symlinks <code>libnethost</code> and{" "}
          <code>libxml2.so.2</code>, installs <code>csc</code>/<code>msbuild</code> wrappers, and
          generates GNU Makefiles:
        </p>
        <CodeBlock
          label="bash — bootstrap & make"
          language="bash"
          code={`chmod +x gen.sh
./gen.sh

# Build native C++ Editor
make -j$(nproc) config=debug Ignite.Editor

# Build C# ScriptEngine
make -j$(nproc) config=debug Ignite.ScriptEngine

# Build and run GoogleTest suite
make -j$(nproc) config=debug Ignite.Test
./bin/Debug/Ignite.Test`}
        />
        <p className="mt-2 text-[13.5px] text-[var(--ink-muted)]">
          For optimized builds, pass <code>config=release</code> (outputs go to{" "}
          <code>bin/Release/</code>).
        </p>
      </div>
    ),
  },
  {
    id: "cmake",
    label: "CMake (experimental)",
    content: (
      <div>
        <p className="mb-3 text-[14px] text-[var(--ink-secondary)]">
          CMake 3.28+ runs in parallel with Premake and includes <code>Ignite.Editor</code>,{" "}
          <code>Ignite.Runtime</code>, <code>Ignite.Network</code>, <code>Ignite.Test</code>, the
          Rust core (<code>ignite-rust</code>), and the optional .NET target (
          <code>ignite-managed</code>):
        </p>
        <CodeBlock
          label="Visual Studio Developer PowerShell"
          language="powershell"
          code={`cmake -S . -B bin/build -G "Visual Studio 18 2026" -A x64
cmake --build bin/build --config Debug --parallel 6

# Run registered native tests
ctest --test-dir bin/build -C Debug --output-on-failure

# Build language targets individually
cmake --build bin/build --config Debug --target ignite-rust
cmake --build bin/build --config Debug --target ignite-managed`}
        />
        <p className="mt-2 text-[13.5px] text-[var(--ink-muted)]">
          Note: <code>scripts/premake5.lua</code>, <code>gen.bat</code>, and <code>gen.sh</code>{" "}
          remain the primary supported build path until CMake reaches full CI parity.
        </p>
      </div>
    ),
  },
  {
    id: "docker",
    label: "Docker",
    content: (
      <div>
        <p className="mb-3 text-[14px] text-[var(--ink-secondary)]">
          Build inside the repository Dockerfile for a reproducible Linux toolchain environment:
        </p>
        <CodeBlock
          label="bash — containerized build"
          language="bash"
          code={`# 1. Build the image once
docker build -t ignite-image:latest .

# 2. Mount the repository and launch a shell
docker run -it --rm -v "\${PWD}:/workspace" ignite-image:latest

# 3. Inside container: generate Makefiles and build
python3 scripts/setup.py
make -j$(nproc) config=debug Ignite.Editor
make -j$(nproc) config=debug Ignite.ScriptEngine
make -j$(nproc) config=debug Ignite.Test
./bin/Debug/Ignite.Test`}
        />
      </div>
    ),
  },
];

export const GETTING_STARTED_PAGES: Record<string, DocPageContent> = {
  overview: {
    slug: "overview",
    title: "Overview & architecture",
    lead: "Ignite Engine is a work-in-progress C++23 game engine combining a Vulkan 1.4 / NRI renderer, a Rust GPUI editor shell, dual .NET 10 C# and Lua 5.4 gameplay scripting, and strict C-ABI boundaries.",
    toc: [
      { id: "architecture", label: "Layered architecture" },
      { id: "stack", label: "Technology stack" },
      { id: "repo-layout", label: "Repository layout" },
      { id: "targets", label: "Targets & binaries" },
      { id: "configs", label: "Build configurations" },
      { id: "boundaries", label: "Process & ABI boundaries" },
    ],
    body: (
      <>
        <p>
          Rather than collapsing the authoring environment, gameplay scripting, graphics backend,
          and dedicated server into a single monolithic executable, Ignite separates each layer behind
          stable, layout-verified boundaries. Native C++23 owns simulation, rendering, asset I/O,
          and serialization inside <code>Ignite.Engine</code>; Rust owns both foundational core
          utilities (<code>ignite_core</code>) and the GPUI desktop authoring shell (
          <code>ignite_editor</code>); managed gameplay runs in .NET 10 CoreCLR and Lua 5.4.
        </p>

        <h2 id="architecture">Layered architecture</h2>
        <EngineArchitectureDiagram />

        <h2 id="stack">Technology stack</h2>
        <DataTable
          caption="Core engine technologies"
          headers={["Layer", "Technology", "Responsibility"]}
          rows={[
            [
              "Core & Runtime",
              <code>C++23 + Rust</code>,
              "Scene graph (EnTT), VFS & .ignpak archives, asset manager, command history, audio, and UUID/math/serialization primitives.",
            ],
            [
              "Rendering",
              <code>Vulkan 1.4 / NRI</code>,
              "Default Vulkan backend (optional D3D12 via -dx12), OpenPBR HLSL → SPIR-V shaders via DXC, 5D Patch SCGI, TAA, XeGTAO, and Hi-Z SSR.",
            ],
            [
              "Editor UI",
              <code>Rust + GPUI</code>,
              "7 authoring stages, recursive split docking, VSCode-style edge sidebars, native Rope code editor, and async GPU thumbnail caching.",
            ],
            [
              "Scripting",
              <code>.NET 10 C# &amp; Lua 5.4</code>,
              "Compiled gameplay assemblies hosted via HostFXR/CoreCLR alongside hot-reloadable Lua scripts with Inspector decorators.",
            ],
            [
              "Simulation & Assets",
              <code>Jolt / Box2D / FMOD / FBX</code>,
              "3D rigid bodies, ragdolls, vehicles, character controllers, 2D physics, FMOD audio buses, custom grid/graph A* navmeshes, glTF & FBX import.",
            ],
          ]}
        />

        <h2 id="repo-layout">Repository layout</h2>
        <DataTable
          caption="Top-level directory structure"
          headers={["Directory", "Contents"]}
          rows={[
            [
              <code>ignite/core/</code>,
              "Shared C++23 primitives: UUIDs, math (AABB, OBB, Frustum, Ray, Transform), ThreadPool, WorkerManager, canonical AssetType enum, and Rust C-ABI wrappers.",
            ],
            [
              <code>ignite/engine/</code>,
              "Main engine shared library: Application, LayerStack, Subsystem base, DeviceManager (VK/DX12), VFS, EnTT Scene, WorldPartition, AssetManager, NRI renderer, scripting, networking, and flat C API.",
            ],
            [
              <code>ignite/physics/</code>,
              "Jolt Physics 3D and Box2D 2D world wrappers, colliders, joints, ragdolls, character controllers, and vehicle simulation.",
            ],
            [
              <code>ignite/net/</code>,
              "Dedicated authoritative multiplayer server executable (Ignite.Network).",
            ],
            [
              <code>ignite/editor/</code>,
              "Editor resources, HLSL/HLSLi shader sources, Lua API stubs (ignite.d.lua), legacy C++ editor target, and example renders.",
            ],
            [
              <code>ignite/runtime/</code>,
              "Standalone player host (Ignite.Runtime) that auto-discovers a .ixproj in the current or executable directory.",
            ],
            [
              <code>ignite/test/</code>,
              "GoogleTest C++ and GPU readback verification suite (Ignite.Test) with 80+ test suites.",
            ],
            [
              <code>crates/</code>,
              "Cargo workspace containing ignite_core (Rust C ABI), ignite_engine_sys (low-level #[repr(C)] FFI bindings), and ignite_editor (GPUI shell).",
            ],
            [
              <code>scriptengine/</code>,
              "Managed .NET 10 C# runtime and editor scripting assemblies (Ignite.ScriptEngine, Ignite.Managed, MochiSharp).",
            ],
            [
              <code>scripts/</code>,
              "Premake5 workspace scripts, setup.py dependency bootstrapper, gen_lua_stubs.py, gen_component_bindings.py, and ignite_mcp_server.py.",
            ],
          ]}
        />

        <h2 id="targets">Targets &amp; binaries</h2>
        <p>
          Premake organizes projects into four logical groups (<code>App</code>,{" "}
          <code>App/Tests</code>, <code>Engine</code>, and <code>Managed</code>) producing these
          primary artifacts in <code>bin/&lt;Config&gt;/</code>:
        </p>
        <ul>
          <li>
            <code>Ignite.Engine</code> — Core C++23 engine DLL exporting the engine subsystems and
            the flat C ABI consumed by Rust.
          </li>
          <li>
            <code>Ignite.Editor</code> — Authoring editor built with the Rust GPUI workspace linked
            against <code>Ignite.Engine</code>.
          </li>
          <li>
            <code>Ignite.Runtime</code> — Standalone runtime player executable shipped alongside
            exported games (default window <code>1640 × 940</code>, maximized unless{" "}
            <code>--windowed</code> is passed).
          </li>
          <li>
            <code>Ignite.Network</code> — Headless authoritative multiplayer server (default port{" "}
            <code>8192</code>, <code>60 Hz</code> tick rate).
          </li>
          <li>
            <code>Ignite.ScriptEngine</code> — Managed .NET 10 C# assembly loaded into the engine
            via HostFXR.
          </li>
          <li>
            <code>Ignite.Test</code> — Native and GPU-backed GoogleTest verification binary.
          </li>
        </ul>

        <h2 id="configs">Build configurations</h2>
        <p>
          <code>scripts/premake5.lua</code> defines six x64 configurations shared across Windows and
          Linux builds:
        </p>
        <DataTable
          caption="Premake x64 configurations"
          headers={["Configuration", "Optimization", "Purpose"]}
          rows={[
            [
              <code>Debug</code>,
              "Unoptimized",
              "Full debug symbols, assertions, and opt-in Vulkan validation layers.",
            ],
            [
              <code>Release</code>,
              "Optimized",
              "Performance testing, GPU readback suites, and visual rendering checks.",
            ],
            [
              <code>Shipping</code>,
              "Max / stripped",
              "Distribution configuration intended for packaged standalone games.",
            ],
            [
              <code>Debug-Profiling</code>,
              "Unoptimized",
              "Debug build compiled with Tracy CPU/GPU profiler instrumentation enabled.",
            ],
            [
              <code>Release-Profiling</code>,
              "Optimized",
              "Release build with Tracy frame marks, scopes, and plots active.",
            ],
            [
              <code>Shipping-Profiling</code>,
              "Max",
              "Shipping-level optimization retaining Tracy profiling markers.",
            ],
          ]}
        />

        <h2 id="boundaries">Process &amp; ABI boundaries</h2>
        <p>
          Cross-language communication avoids passing C++ standard library types across DLL or
          language boundaries:
        </p>
        <ul>
          <li>
            <strong>Rust ↔ C++ Engine (<code>ignite_engine_sys</code>):</strong> Hot paths such as
            camera state, render settings, frame statistics, GPU pass timings, engine status, and
            prefab isolation pass flat <code>#[repr(C)]</code> structs validated by matching C++{" "}
            <code>static_assert</code> and Rust <code>size_of</code>/<code>offset_of</code> tests.
          </li>
          <li>
            <strong>C++ Core ↔ Rust Core (<code>ignite_core</code>):</strong> Lower-level logging,
            frame lifecycle (<code>Frame::Begin</code>/<code>End</code>), memory helpers, project
            hooks, and serialization primitives are exposed via C headers under{" "}
            <code>ignite/core/src/ignite/core/rust/</code>.
          </li>
          <li>
            <strong>C++ Engine ↔ .NET 10 C#:</strong> CoreCLR is hosted in-process via HostFXR;
            function pointer tables (<code>ComponentScriptGlueAPI</code> and{" "}
            <code>CoreScriptGlueAPI</code>) are kept in lockstep with C# structs by{" "}
            <code>scripts/gen_component_bindings.py --check</code>.
          </li>
          <li>
            <strong>Dedicated Server Process:</strong> <code>Ignite.Network</code> runs as a
            separate authoritative process communicating over <code>NetProtocol</code> packets so
            server simulation ticks independently of any rendering client.
          </li>
        </ul>
      </>
    ),
  },

  setup: {
    slug: "setup",
    title: "Prerequisites & setup",
    lead: "Install the required compilers and SDKs, clone the repository with recursive submodules, and provision external dependencies via gen.bat or gen.sh.",
    toc: [
      { id: "prerequisites", label: "Prerequisites matrix" },
      { id: "clone", label: "Recursive clone" },
      { id: "bootstrap-flow", label: "Bootstrap flow" },
      { id: "provisioning", label: "What setup scripts provision" },
      { id: "regeneration", label: "Premake regeneration" },
      { id: "troubleshooting", label: "Setup notes" },
    ],
    body: (
      <>
        <h2 id="prerequisites">Prerequisites matrix</h2>
        <DataTable
          caption="Required host toolchain versions"
          headers={["Component", "Windows", "Linux / WSL2"]}
          rows={[
            ["C++ Compiler", "Visual Studio 2026 (C++23)", "GCC 14+ or Clang 18+"],
            ["Rust Toolchain", "stable (cargo & rustc)", "stable (cargo & rustc)"],
            [".NET SDK", ".NET 10.0 SDK", ".NET 10.0 SDK"],
            ["Python", "Python 3.10+ (requests module)", "Python 3.10+"],
            ["Vulkan SDK", "Vulkan SDK 1.4+", "Vulkan SDK 1.4+ (auto-downloaded if missing)"],
            ["CMake (optional)", "CMake 3.28+", "CMake 3.28+"],
          ]}
        />

        <h2 id="clone">Recursive clone</h2>
        <p>
          Active development lives on the <code>dev</code> branch. Always clone with{" "}
          <code>--recursive</code> so third-party submodules (including NRI and vendored GPUI
          dependencies) are checked out immediately:
        </p>
        <CodeBlock
          label="Clone recursively on dev"
          language="bash"
          code={`git clone --recursive https://github.com/evangelionxyz/IgniteEngine.git -b dev
cd IgniteEngine`}
        />
        <p>If you cloned earlier without submodules, initialize them before running setup:</p>
        <CodeBlock
          label="Initialize missing submodules"
          language="bash"
          code={`git submodule update --init --recursive`}
        />

        <h2 id="bootstrap-flow">Bootstrap flow</h2>
        <BootstrapFlowDiagram />

        <h2 id="provisioning">What setup scripts provision</h2>
        <p>
          Both <code>gen.bat</code> (Windows) and <code>gen.sh</code> (Linux / WSL2) prepare your
          environment and invoke <code>scripts/setup.py</code>, which downloads SDKs into{" "}
          <code>scripts/downloads/</code> and generates project files:
        </p>
        <ol>
          <li>
            <strong>Host tooling prep:</strong> On Windows, <code>gen.bat</code> ensures the Python{" "}
            <code>requests</code> module is installed, updates git submodules, upgrades{" "}
            <code>pip</code>, and elevates via <code>ensure_admin()</code>. On Linux,{" "}
            <code>gen.sh</code> detects <code>pacman</code> (Arch) or <code>apt-get</code>{" "}
            (Debian/Ubuntu), installs graphics/audio/shader dependencies, selects the newest LLVM
            Clang as <code>CC</code>/<code>CXX</code>, and symlinks <code>libxml2.so.2</code> and{" "}
            <code>libnethost</code>.
          </li>
          <li>
            <strong>Vulkan SDK 1.4+:</strong> Installed or located automatically via{" "}
            <code>dp.install_vulkan_sdk()</code>. On Linux, <code>configure_vulkan_sdk()</code>{" "}
            links <code>libdxcompiler.so</code> and <code>libshaderc_shared.so</code> into{" "}
            <code>/usr/local/lib/</code> and registers <code>/etc/ld.so.conf.d/vulkansdk.conf</code>.
          </li>
          <li>
            <strong>Autodesk FBX SDK:</strong> Downloaded via <code>dp.install_fbx_sdk()</code>.
            On Linux, <code>gen.sh</code> ensures the <code>/opt/fbxsdk/2020.3.9</code> symlink
            exists and exports <code>FBX_SDK</code>.
          </li>
          <li>
            <strong>AMD FidelityFX SDK:</strong> Runtime headers and libraries are provisioned via{" "}
            <code>dp.install_fidelity_fx()</code> for upscaling and post-processing support.
          </li>
          <li>
            <strong>Premake5 project generation:</strong> <code>dp.install_premake5()</code> fetches
            Premake5 and runs both <code>scripts/premake5.lua</code> and{" "}
            <code>scripts/premake5-managed.lua</code>. On Windows it targets <code>vs2026</code>{" "}
            (emitting <code>IGN.slnx</code>, <code>IGN-Managed.slnx</code>, and mixed-mode{" "}
            <code>.vcxproj.user</code> debugger files for <code>Ignite.Editor</code> and{" "}
            <code>Ignite.Engine</code>). On Linux it emits GNU Makefiles (<code>gmake</code> with{" "}
            <code>--cc=clang --os=linux</code>) plus C# <code>.csproj</code> files (via the{" "}
            <code>vs2022</code> action).
          </li>
        </ol>

        <h2 id="regeneration">Premake regeneration</h2>
        <p>
          Premake globs <code>src/**.cpp</code> and <code>src/**.hpp</code>. Whenever you add,
          rename, or remove C++ source files, regenerate solutions directly without re-running SDK
          installers:
        </p>
        <CodeBlock
          label="PowerShell — fast Premake regeneration (Windows)"
          language="powershell"
          code={`D:\\Dev\\IgniteEngine\\scripts\\downloads\\premake5.exe --file=scripts/premake5.lua vs2026
D:\\Dev\\IgniteEngine\\scripts\\downloads\\premake5.exe --file=scripts/premake5-managed.lua vs2026`}
        />
        <CodeBlock
          label="bash — fast Premake regeneration (Linux)"
          language="bash"
          code={`./scripts/downloads/premake5 --file=scripts/premake5.lua gmake --cc=clang --os=linux
./scripts/downloads/premake5 --file=scripts/premake5-managed.lua vs2022`}
        />

        <h2 id="troubleshooting">Setup notes</h2>
        <Accordion
          heading="Common bootstrap details"
          items={[
            {
              id: "win-admin",
              title: "Why does gen.bat prompt for Administrator elevation?",
              content: (
                <p>
                  <code>scripts/setup.py</code> calls <code>ensure_admin()</code> on Windows because
                  the Vulkan SDK and Autodesk FBX SDK installers write system-wide registry keys and
                  SDK directories.
                </p>
              ),
            },
            {
              id: "linux-wrappers",
              title: "Linux libnethost and csc / msbuild wrappers",
              content: (
                <p>
                  <code>gen.sh</code> symlinks <code>libnethost.so</code> /{" "}
                  <code>libnethost.a</code> into <code>/usr/local/lib/</code> for C++ CoreCLR
                  linking (<code>-lnethost</code>) and writes <code>/usr/local/bin/csc</code> and{" "}
                  <code>/usr/local/bin/msbuild</code> wrappers that forward Premake C# builds to{" "}
                  <code>dotnet build</code> and <code>dotnet msbuild</code>.
                </p>
              ),
            },
            {
              id: "managed-props",
              title: "How C# outputs land in bin/<Config>/",
              content: (
                <p>
                  A <code>premake.override</code> hook in <code>scripts/premake5.lua</code>{" "}
                  generates a <code>Directory.Build.props</code> file next to every C# project,
                  setting <code>BaseOutputPath</code> to <code>bin/</code>, enabling{" "}
                  <code>AllowUnsafeBlocks</code> and <code>Nullable</code>, and turning off{" "}
                  <code>AppendTargetFrameworkToOutputPath</code> so native and managed DLLs sit
                  side-by-side.
                </p>
              ),
            },
            {
              id: "mixed-debug",
              title: "Mixed native + .NET debugging in Visual Studio",
              content: (
                <p>
                  Premake automatically writes <code>.vcxproj.user</code> files for{" "}
                  <code>Ignite.Editor</code> and <code>Ignite.Engine</code> with{" "}
                  <code>LocalDebuggerDebuggerType=NativeWithManagedCore</code> and symbol paths
                  pointing to <code>bin/&lt;Config&gt;/</code> so F5 hits breakpoints in both C++ and
                  C#.
                </p>
              ),
            },
          ]}
        />
      </>
    ),
  },

  build: {
    slug: "build",
    title: "Building Ignite Engine",
    lead: "Build native C++23 targets, the Rust GPUI editor workspace, the .NET 10 ScriptEngine, and synchronize HLSL shaders and SPIR-V caches.",
    toc: [
      { id: "pipeline", label: "Build & shader pipeline" },
      { id: "platform-builds", label: "Platform build steps" },
      { id: "rust-editor", label: "Rust GPUI editor" },
      { id: "targeted-msbuild", label: "Targeted native builds" },
      { id: "shader-sync", label: "HLSL → SPIR-V shader sync" },
      { id: "cmake-options", label: "CMake options" },
    ],
    body: (
      <>
        <h2 id="pipeline">Build &amp; shader pipeline</h2>
        <BuildShaderPipelineDiagram />

        <h2 id="platform-builds">Platform build steps</h2>
        <Tabs ariaLabel="Build platform instructions" items={BUILD_TABS} defaultId="windows" />

        <h2 id="rust-editor">Rust GPUI editor</h2>
        <p>
          When iterating on the Rust GPUI shell or low-level FFI bindings inside{" "}
          <code>crates/</code>, prepend the matching native output directory to <code>PATH</code>{" "}
          (so <code>Ignite.Engine.dll</code> resolves at link/test/launch time):
        </p>
        <CodeBlock
          label="PowerShell — build ignite_editor crate"
          language="powershell"
          code={`$env:PATH = "D:\\Dev\\IgniteEngine\\bin\\Debug;$env:PATH"
cargo build --manifest-path D:\\Dev\\IgniteEngine\\crates\\Cargo.toml -p ignite_editor`}
        />
        <p>
          The Cargo workspace contains three crates: <code>ignite_core</code> (Rust C ABI library
          linked by C++), <code>ignite_engine_sys</code> (<code>#[repr(C)]</code> bindings to{" "}
          <code>Ignite.Engine</code>), and <code>ignite_editor</code> (the GPUI desktop app).
        </p>

        <h2 id="targeted-msbuild">Targeted native builds</h2>
        <p>
          Keep CPU usage bounded on developer machines (for example <code>/m:6 /p:CL_MPCount=6</code>{" "}
          on a 12-thread CPU) when rebuilding a single project such as <code>Ignite.Runtime</code>:
        </p>
        <CodeBlock
          label="PowerShell — locate VS 2026 MSBuild & build Ignite.Runtime"
          language="powershell"
          code={`$vswhere = "\${env:ProgramFiles(x86)}\\Microsoft Visual Studio\\Installer\\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find "MSBuild\\**\\Bin\\amd64\\MSBuild.exe" | Select-Object -First 1
& $msbuild D:\\Dev\\IgniteEngine\\IGN.slnx /t:App\\Ignite_Runtime /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal`}
        />

        <h2 id="shader-sync">HLSL → SPIR-V shader sync</h2>
        <p>
          Executables load HLSL from <code>&lt;cwd&gt;/resources/shaders</code> and cache compiled
          SPIR-V bytecode under <code>&lt;cwd&gt;/resources/shaders/bin/*.spirv</code>. Always sync
          modified <code>.hlsl</code> / <code>.hlsli</code> files into the target configuration
          directory before running the editor or GPU tests:
        </p>
        <CodeBlock
          label="PowerShell — sync shaders to Debug and Release"
          language="powershell"
          code={`Copy-Item -Path D:\\Dev\\IgniteEngine\\ignite\\editor\\resources\\shaders\\* -Destination D:\\Dev\\IgniteEngine\\bin\\Debug\\resources\\shaders\\ -Recurse -Force
Copy-Item -Path D:\\Dev\\IgniteEngine\\ignite\\editor\\resources\\shaders\\* -Destination D:\\Dev\\IgniteEngine\\bin\\Release\\resources\\shaders\\ -Recurse -Force`}
        />
        <p>
          <strong>Cache invalidation for shared headers:</strong> Changing a shared include file (
          <code>.hlsli</code>) does not always invalidate dependent compiled shaders automatically.
          Delete the affected <code>.spirv</code> files (or clear the cache folder) to force DXC
          recompilation on next launch:
        </p>
        <CodeBlock
          label="PowerShell — invalidate stale SPIR-V cache"
          language="powershell"
          code={`# Remove one shader's cached SPIR-V
Remove-Item -Force -ErrorAction SilentlyContinue D:\\Dev\\IgniteEngine\\bin\\Release\\resources\\shaders\\bin\\<shader>.spirv

# Or clear the entire Release SPIR-V cache to force a clean recompile
Remove-Item -Force -ErrorAction SilentlyContinue D:\\Dev\\IgniteEngine\\bin\\Release\\resources\\shaders\\bin\\*.spirv`}
        />

        <h2 id="cmake-options">CMake options</h2>
        <p>
          The parallel CMake entry point in <code>CMakeLists.txt</code> exposes six boolean toggles:
        </p>
        <DataTable
          caption="CMakeLists.txt build toggles"
          headers={["Option", "Default", "Description"]}
          rows={[
            [<code>IGNITE_BUILD_EDITOR</code>, <code>ON</code>, "Build Ignite.Editor."],
            [
              <code>IGNITE_BUILD_RUNTIME</code>,
              <code>ON</code>,
              "Build Ignite.Runtime standalone host.",
            ],
            [
              <code>IGNITE_BUILD_NETWORK</code>,
              <code>ON</code>,
              "Build Ignite.Network dedicated server.",
            ],
            [
              <code>IGNITE_BUILD_TESTS</code>,
              <code>ON</code>,
              "Build Ignite.Test native GoogleTest suite.",
            ],
            [
              <code>IGNITE_BUILD_RUST</code>,
              <code>ON</code>,
              "Build and link the Rust core C ABI library (ignite-rust).",
            ],
            [
              <code>IGNITE_BUILD_MANAGED</code>,
              <code>ON</code>,
              "Add the .NET managed build target (ignite-managed).",
            ],
          ]}
        />
      </>
    ),
  },

  testing: {
    slug: "testing",
    title: "Testing & verification",
    lead: "Verify native C++ subsystems, GPU readback rendering tests, Rust #[repr(C)] ABI parity, Lua/component binding stubs, and Vulkan synchronization hygiene.",
    toc: [
      { id: "matrix", label: "Verification matrix" },
      { id: "gtest", label: "GoogleTest (Ignite.Test)" },
      { id: "suites", label: "Key test suite filters" },
      { id: "cargo-test", label: "Rust ABI & GPUI tests" },
      { id: "stubs", label: "Lua & component binding checks" },
      { id: "vk-sync", label: "Vulkan sync validation" },
    ],
    body: (
      <>
        <h2 id="matrix">Verification matrix</h2>
        <TestVerificationDiagram />

        <h2 id="gtest">GoogleTest (Ignite.Test)</h2>
        <p>
          Always launch <code>Ignite.Test.exe</code> with the working directory set to{" "}
          <code>bin/Debug</code> or <code>bin/Release</code> so relative <code>resources/</code> and{" "}
          <code>test-resources/</code> assets resolve correctly:
        </p>
        <CodeBlock
          label="PowerShell — run full or filtered C++ tests"
          language="powershell"
          code={`Push-Location D:\\Dev\\IgniteEngine\\bin\\Debug
.\\Ignite.Test.exe
Pop-Location

# Run SCGI unit & GPU readback suite in Release
Push-Location D:\\Dev\\IgniteEngine\\bin\\Release
.\\Ignite.Test.exe --gtest_filter="SCGI*"
Pop-Location

# Targeted editor, hierarchy, undo & asset import suites
.\\Ignite.Test.exe --gtest_filter="AssetImporterUniqueNaming*:SceneHierarchy*:SceneDuplication*:UndoRedoSystem*:ThumbnailsAndWatcher*"`}
        />

        <h2 id="suites">Key test suite filters</h2>
        <p>
          <code>ignite/test/src/</code> registers focused suites covering CPU logic, serialization,
          networking, and live Vulkan/NRI GPU readbacks:
        </p>
        <DataTable
          caption="Representative Ignite.Test GoogleTest suites"
          headers={["Filter", "Area", "Source file(s)"]}
          rows={[
            [
              <code>SCGI*</code>,
              "5D Patch SCGI hash, SH, HLBVH, buddy atlas, global SDF, GPU pipeline & settings isolation",
              <code>scgi_tests.cpp</code>,
            ],
            [
              <code>GI*</code>,
              "GI asset I/O, box projection, capture, GTAO, leaking, and SH math tests",
              <code>gi_*_tests.cpp</code>,
            ],
            [
              <code>RenderGraphTest*:RenderPipelineTest*</code>,
              "Render graph pass scheduling, barrier transitions, and pipeline compilation",
              <code>render_graph_test.cpp</code>,
            ],
            [
              <code>M4*</code>,
              "Clustered lighting, auto exposure, bloom/color grading, decals, FidelityFX, volumetric fog/clouds",
              <code>m4_rendering_test.cpp</code>,
            ],
            [
              <code>WorldAsset*:StreamingAndWorldPartitionTest*</code>,
              "WorldAsset serialization, cell bounds, validation, and streaming hysteresis",
              <code>world_asset_test.cpp</code>,
            ],
            [
              <code>AssetManager*:AssetPackager*:ThumbnailsAndWatcher*</code>,
              "Async loading, .ignpak round-trips, GPU thumbnail readback, and FileWatcher debounce",
              <code>test_thumbnails_and_watcher.cpp</code>,
            ],
            [
              <code>SceneHierarchy*:SceneDuplication*:UndoRedoSystem*</code>,
              "Folder/sibling ordering, subtree cloning, and EntitySubtreeSnapshot undo/redo",
              <code>test_hierarchy_undo_and_assets.cpp</code>,
            ],
            [
              <code>Net*</code>,
              "Protocol framing, replication masks, client prediction, and NetManager lifecycle",
              <code>net_*_test.cpp</code>,
            ],
            [
              <code>Physics2D*:Physics3D*:CharacterController*</code>,
              "Jolt 3D bodies, Box2D 2D bodies, and character controller sweeps",
              <code>physics_2d_test.cpp</code>,
            ],
            [
              <code>RustInterop*</code>,
              "C++ ↔ ignite_core Rust C ABI round-trip verification",
              <code>rust_test.cpp</code>,
            ],
            [
              <code>Lua*:CSharpScripting*</code>,
              "Lua 5.4 runtime, serialized fields, hot-reload, and C# managed hosting",
              <code>lua_script_test.cpp</code>,
            ],
            [
              <code>Terrain*</code>,
              "Tile streaming, LODs, brushes, culling, splats, foliage, and serialization",
              <code>terrain_test.cpp</code>,
            ],
          ]}
        />

        <h2 id="cargo-test">Rust ABI &amp; GPUI tests</h2>
        <p>
          Pass explicit package flags so Cargo executes both the <code>#[repr(C)]</code> layout
          assertions in <code>crates/ignite_engine_sys/src/lib.rs</code> (covering{" "}
          <code>IgniteCameraState</code>, <code>IgniteAppConfig</code>,{" "}
          <code>IgniteAssetRegistryEntry</code>, <code>IgniteSharedSurfaceInfo</code>,{" "}
          <code>IgniteCameraSettings</code>, <code>IgniteRenderSettings</code>,{" "}
          <code>IgniteSCGISettings</code>, <code>IgniteGpuPassTiming</code>,{" "}
          <code>IgniteRenderStats</code>, <code>IgniteEngineStatus</code>,{" "}
          <code>IgniteGIStatus</code>, and <code>IgnitePrefabIsolation</code>) and the headless GPUI
          editor tests under <code>crates/ignite_editor/tests/headless_editor_tests.rs</code>:
        </p>
        <CodeBlock
          label="PowerShell — test ignite_engine_sys and ignite_editor"
          language="powershell"
          code={`$env:PATH = "D:\\Dev\\IgniteEngine\\bin\\Debug;$env:PATH"
cargo test --manifest-path D:\\Dev\\IgniteEngine\\crates\\Cargo.toml -p ignite_engine_sys -p ignite_editor`}
        />

        <h2 id="stubs">Lua &amp; component binding checks</h2>
        <p>
          Run both consistency scripts whenever Lua bindings or ECS component glue structs change:
        </p>
        <CodeBlock
          label="Verify Lua type stubs and C++/C# component ABI parity"
          language="powershell"
          code={`# Check ignite/editor/resources/lua/ignite.d.lua against lua.cpp
python D:\\Dev\\IgniteEngine\\scripts\\gen_lua_stubs.py --check

# Check CompType enum, ComponentScriptGlueAPI, and CoreScriptGlueAPI parity
python D:\\Dev\\IgniteEngine\\scripts\\gen_component_bindings.py --check`}
        />

        <h2 id="vk-sync">Vulkan sync validation</h2>
        <p>
          In Debug builds, <code>DeviceManager_VK</code> enables core Vulkan validation by default
          and keeps expensive checks (such as synchronization validation and GPU-AV) opt-in via{" "}
          <code>VulkanValidationSettings</code> and <code>IGNITE_VK_*</code> environment variables.
          After touching compute passes, barriers, TAA, or SSR shaders, launch with sync validation
          enabled and verify zero <code>SYNC-HAZARD</code>, <code>Validation Error</code>, or{" "}
          <code>VUID-</code> messages:
        </p>
        <CodeBlock
          label="PowerShell — enable Vulkan sync validation layer"
          language="powershell"
          code={`$env:IGNITE_VK_SYNC_VALIDATION = "1"
.\\bin\\Debug\\Ignite.Editor.exe --project="D:\\Path\\To\\Project.ixproj"`}
        />
      </>
    ),
  },
};
