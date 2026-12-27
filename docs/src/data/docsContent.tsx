import type { ReactNode } from "react";
import { CodeBlock } from "../components/CodeBlock";
import { DataTable } from "../components/DataTable";
import { Tabs } from "../components/Tabs";
import { Accordion } from "../components/Accordion";
import { SCGI_DOC_PAGE } from "./scgiPage";

export interface TocEntry {
  id: string;
  label: string;
  level?: 2 | 3;
}

export interface DocPageContent {
  slug: string;
  title: string;
  lead: string;
  toc: TocEntry[];
  body: ReactNode;
}

export const BUILD_TABS = [
  {
    id: "windows",
    label: "Windows (Premake)",
    content: (
      <div>
        <p className="mb-3 text-[13.5px] text-[var(--ink-secondary)]">
          Bootstrap dependencies (Vulkan SDK, Autodesk FBX SDK, FidelityFX, Premake5) and generate the Visual Studio 2026 solution (<code>IGN.slnx</code>):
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
        <p className="mt-2 text-[13px] text-[var(--ink-muted)]">
          Replace <code>Debug</code> with <code>Release</code> or <code>Shipping</code> for optimized builds. Outputs are placed under <code>bin/&lt;Config&gt;/</code>.
        </p>
      </div>
    ),
  },
  {
    id: "linux",
    label: "Linux / WSL2",
    content: (
      <div>
        <p className="mb-3 text-[13.5px] text-[var(--ink-secondary)]">
          <code>gen.sh</code> supports both Debian/Ubuntu (<code>apt-get</code>) and Arch Linux (<code>pacman</code>), configures Clang/Vulkan/FBX/libnethost symlinks, and generates GNU Makefiles:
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
        <p className="mt-2 text-[13px] text-[var(--ink-muted)]">
          For optimized builds, pass <code>config=release</code> (outputs go to <code>bin/Release/</code>).
        </p>
      </div>
    ),
  },
  {
    id: "cmake",
    label: "CMake (experimental)",
    content: (
      <div>
        <p className="mb-3 text-[13.5px] text-[var(--ink-secondary)]">
          CMake 3.28+ runs in parallel with Premake and includes <code>Ignite.Editor</code>, <code>Ignite.Runtime</code>, <code>Ignite.Network</code>, <code>Ignite.Test</code>, and the Rust core by default:
        </p>
        <CodeBlock
          label="Visual Studio Developer PowerShell"
          language="powershell"
          code={`cmake -S . -B bin/build -G "Visual Studio 18 2026" -A x64
cmake --build bin/build --config Debug --parallel 6

# Run registered native tests
ctest --test-dir bin/build -C Debug --output-on-failure

# Optional .NET managed build target
cmake -S . -B bin/build -DIGNITE_BUILD_MANAGED=ON`}
        />
      </div>
    ),
  },
  {
    id: "docker",
    label: "Docker",
    content: (
      <div>
        <p className="mb-3 text-[13.5px] text-[var(--ink-secondary)]">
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

export const DOC_PAGES: Record<string, DocPageContent> = {
  overview: {
    slug: "overview",
    title: "Overview & architecture",
    lead: "Ignite Engine is a work-in-progress C++23 game engine combining a Vulkan/NRI renderer, a Rust GPUI editor shell, and dual .NET 10 C# / Lua 5.4 gameplay scripting.",
    toc: [
      { id: "stack", label: "Technology stack" },
      { id: "repo-layout", label: "Repository layout" },
      { id: "targets", label: "Targets & binaries" },
      { id: "configs", label: "Build configurations" },
    ],
    body: (
      <>
        <p>
          Rather than wrapping everything inside a single monolithic executable, Ignite separates its engine runtime, graphics pipeline, physics, networking, and authoring UI into clear layers connected by stable C ABI boundaries.
        </p>

        <h2 id="stack">Technology stack</h2>
        <DataTable
          caption="Core engine technologies"
          headers={["Layer", "Technology", "Responsibility"]}
          rows={[
            ["Core & Runtime", <code>C++23</code>, "Scene graph (EnTT), VFS, asset manager, command history, audio, and serialization."],
            ["Rendering", <code>Vulkan 1.4 / NRI</code>, "OpenPBR shaders (HLSL → SPIR-V via DXC), RayQuery / HLBVH SCGI, TAA, XeGTAO, and Hi-Z SSR."],
            ["Editor UI", <code>Rust + GPUI</code>, "7-stage authoring workspace, recursive docking, native code editor, and GPU thumbnail cache."],
            ["Scripting", <code>.NET 10 C# &amp; Lua 5.4</code>, "Compiled gameplay assemblies via HostFXR/CoreCLR plus hot-reloadable Lua scripts with serialized fields."],
            ["Physics & Assets", <code>Jolt / meshoptimizer / FBX</code>, "Rigid bodies, ragdolls, character controllers, LOD generation, glTF & Autodesk FBX import."],
          ]}
        />

        <h2 id="repo-layout">Repository layout</h2>
        <DataTable
          caption="Top-level directory structure"
          headers={["Directory", "Contents"]}
          rows={[
            [<code>ignite/core/</code>, "Shared primitives, logging, math, UUIDs, and canonical AssetType definitions."],
            [<code>ignite/engine/</code>, "Main engine DLL, NRI Vulkan renderer, 5D patch SCGI, asset importer, scripting, and flat C API (engine_api.h)."],
            [<code>ignite/physics/</code>, "Physics world integration, colliders, ragdolls, joints, and raycasts."],
            [<code>ignite/net/</code>, "Authoritative networking layer and dedicated server executable (Ignite.Network)."],
            [<code>ignite/editor/</code>, "Legacy C++ editor resources, HLSL shaders, Lua stubs (ignite.d.lua), and example captures."],
            [<code>ignite/runtime/</code>, "Standalone player host that auto-discovers <Project>.ixproj in its executable directory."],
            [<code>ignite/test/</code>, "GoogleTest C++ and GPU readback test suite (Ignite.Test)."],
            [<code>crates/</code>, "Rust workspace housing ignite_core, ignite_engine_sys (FFI bindings), and ignite_editor (GPUI UI)."],
            [<code>scriptengine/</code>, "Managed .NET 10 C# runtime and editor scripting assemblies."],
            [<code>scripts/</code>, "Premake5 definitions, Python dependency bootstrapper, Lua stub generator, and MCP automation server."],
          ]}
        />

        <h2 id="targets">Targets &amp; binaries</h2>
        <ul>
          <li><code>Ignite.Editor</code> — Authoring editor built with the Rust GPUI workspace linked against <code>Ignite.Engine.dll</code>.</li>
          <li><code>Ignite.Runtime</code> — Lightweight standalone runtime packaged alongside exported games.</li>
          <li><code>Ignite.Network</code> — Dedicated authoritative multiplayer server (default port <code>8192</code>, 60 Hz tick rate).</li>
          <li><code>Ignite.ScriptEngine</code> — Managed C# scripting assembly loaded by HostFXR.</li>
          <li><code>Ignite.Test</code> — Native and GPU-backed GoogleTest verification binary.</li>
        </ul>

        <h2 id="configs">Build configurations</h2>
        <p>
          <code>scripts/premake5.lua</code> defines six x64 configurations for Windows and Linux builds:
        </p>
        <DataTable
          caption="Premake x64 configurations"
          headers={["Configuration", "Purpose"]}
          rows={[
            [<code>Debug</code>, "Unoptimized build with full symbols and Vulkan validation support."],
            [<code>Release</code>, "Optimized build for performance testing and visual rendering checks."],
            [<code>Shipping</code>, "Stripped distribution configuration for packaged games."],
            [<code>Debug-Profiling</code>, "Debug build with Tracy profiler instrumentation enabled."],
            [<code>Release-Profiling</code>, "Release build with GPU/CPU Tracy frame zones enabled."],
            [<code>Shipping-Profiling</code>, "Shipping-level optimization retaining profiler markers."],
          ]}
        />
      </>
    ),
  },

  setup: {
    slug: "setup",
    title: "Prerequisites & setup",
    lead: "Install the required compilers and SDKs, clone the repository with submodules, and bootstrap external dependencies using gen.bat or gen.sh.",
    toc: [
      { id: "prerequisites", label: "Prerequisites" },
      { id: "clone", label: "Clone the repository" },
      { id: "bootstrap", label: "What setup scripts provision" },
      { id: "troubleshooting", label: "Setup notes" },
    ],
    body: (
      <>
        <h2 id="prerequisites">Prerequisites</h2>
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

        <h2 id="clone">Clone the repository</h2>
        <p>
          Active development lives on the <code>dev</code> branch. Always pass <code>--recursive</code> so third-party submodules (including NRI and vendored GPUI crates) are initialized:
        </p>
        <CodeBlock
          label="Clone recursively on dev"
          language="bash"
          code={`git clone --recursive https://github.com/evangelionxyz/IgniteEngine.git -b dev
cd IgniteEngine`}
        />
        <p>
          If you already cloned without submodules, run:
        </p>
        <CodeBlock
          label="Initialize missing submodules"
          language="bash"
          code={`git submodule update --init --recursive`}
        />

        <h2 id="bootstrap">What setup scripts provision</h2>
        <p>
          Both <code>gen.bat</code> (Windows) and <code>gen.sh</code> (Linux) delegate to <code>scripts/setup.py</code>, which downloads dependencies into <code>scripts/downloads/</code> and generates project files:
        </p>
        <ol>
          <li><strong>Vulkan SDK 1.4+:</strong> Installs or locates the SDK and configures <code>VULKAN_SDK</code> plus runtime libraries (<code>libdxcompiler.so</code>, <code>libshaderc_shared.so</code> on Linux).</li>
          <li><strong>Autodesk FBX SDK:</strong> Downloads the FBX SDK and ensures <code>libxml2.so.2</code> compatibility symlinks exist on modern Linux distros.</li>
          <li><strong>AMD FidelityFX SDK:</strong> Provisions FidelityFX runtime headers and libraries.</li>
          <li><strong>Premake5 project generation:</strong> Runs <code>scripts/premake5.lua</code> and <code>scripts/premake5-managed.lua</code> to emit <code>IGN.slnx</code> / <code>IGN-Managed.slnx</code> (<code>vs2026</code> on Windows) or GNU Makefiles + C# <code>.csproj</code> files (Linux).</li>
        </ol>

        <h2 id="troubleshooting">Setup notes</h2>
        <Accordion
          heading="Common bootstrap details"
          items={[
            {
              id: "win-admin",
              title: "Why does gen.bat prompt for Administrator elevation?",
              content: (
                <p>
                  <code>scripts/setup.py</code> calls <code>ensure_admin()</code> on Windows because the Vulkan SDK and Autodesk FBX SDK installers write system-wide registry entries and SDK directories.
                </p>
              ),
            },
            {
              id: "linux-symlinks",
              title: "Linux libnethost and csc/msbuild wrappers",
              content: (
                <p>
                  <code>gen.sh</code> automatically symlinks <code>libnethost.so</code> / <code>libnethost.a</code> into <code>/usr/local/lib/</code> for C++ CoreCLR linking and creates <code>/usr/local/bin/csc</code> and <code>/usr/local/bin/msbuild</code> wrappers that forward Premake C# builds to <code>dotnet</code>.
                </p>
              ),
            },
            {
              id: "new-sources",
              title: "Adding or removing C++ source files",
              content: (
                <p>
                  Premake scans <code>src/**.cpp</code> and <code>src/**.hpp</code>. Whenever you add, rename, or remove source files, regenerate projects without re-running installers:
                </p>
              ),
            },
          ]}
        />
        <CodeBlock
          label="Regenerate Premake solution quickly (Windows)"
          language="powershell"
          code={`D:\\Dev\\IgniteEngine\\scripts\\downloads\\premake5.exe --file=scripts/premake5.lua vs2026`}
        />
      </>
    ),
  },

  build: {
    slug: "build",
    title: "Building Ignite Engine",
    lead: "Build native C++ targets, the Rust GPUI editor, C# ScriptEngine, and sync HLSL shaders to runtime output directories.",
    toc: [
      { id: "platform-builds", label: "Platform build steps" },
      { id: "rust-editor", label: "Rust GPUI editor" },
      { id: "shader-sync", label: "Syncing HLSL shaders" },
      { id: "cmake-options", label: "CMake options" },
    ],
    body: (
      <>
        <h2 id="platform-builds">Platform build steps</h2>
        <Tabs ariaLabel="Build platform instructions" items={BUILD_TABS} defaultId="windows" />

        <h2 id="rust-editor">Rust GPUI editor</h2>
        <p>
          When iterating on the Rust editor UI or FFI bindings in <code>crates/</code>, prepend the native output directory to <code>PATH</code> so <code>Ignite.Engine.dll</code> resolves cleanly:
        </p>
        <CodeBlock
          label="PowerShell — build ignite_editor crate"
          language="powershell"
          code={`$env:PATH = "D:\\Dev\\IgniteEngine\\bin\\Debug;$env:PATH"
cargo build --manifest-path D:\\Dev\\IgniteEngine\\crates\\Cargo.toml -p ignite_editor`}
        />
        <p>
          You can also build a single native target quickly through MSBuild while keeping CPU usage bounded (<code>/m:6 /p:CL_MPCount=6</code> on 12-thread machines):
        </p>
        <CodeBlock
          label="PowerShell — locate VS 2026 MSBuild & build Ignite.Runtime"
          language="powershell"
          code={`$vswhere = "\${env:ProgramFiles(x86)}\\Microsoft Visual Studio\\Installer\\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find "MSBuild\\**\\Bin\\amd64\\MSBuild.exe" | Select-Object -First 1
& $msbuild D:\\Dev\\IgniteEngine\\IGN.slnx /t:App\\Ignite_Runtime /p:Configuration=Debug /p:Platform=x64 /m:6 /p:CL_MPCount=6 /v:minimal`}
        />

        <h2 id="shader-sync">Syncing HLSL shaders</h2>
        <p>
          Binaries load HLSL from <code>&lt;cwd&gt;/resources/shaders</code> and cache compiled SPIR-V binaries under <code>&lt;cwd&gt;/resources/shaders/bin/*.spirv</code>. Always copy modified <code>.hlsl</code> / <code>.hlsli</code> files before launching tests or the editor:
        </p>
        <CodeBlock
          label="PowerShell — sync shaders to Debug and Release"
          language="powershell"
          code={`Copy-Item -Path D:\\Dev\\IgniteEngine\\ignite\\editor\\resources\\shaders\\* -Destination D:\\Dev\\IgniteEngine\\bin\\Debug\\resources\\shaders\\ -Recurse -Force
Copy-Item -Path D:\\Dev\\IgniteEngine\\ignite\\editor\\resources\\shaders\\* -Destination D:\\Dev\\IgniteEngine\\bin\\Release\\resources\\shaders\\ -Recurse -Force

# Force recompilation when modifying shared headers (.hlsli)
Remove-Item -Force -ErrorAction SilentlyContinue D:\\Dev\\IgniteEngine\\bin\\Release\\resources\\shaders\\bin\\<shader>.spirv`}
        />

        <h2 id="cmake-options">CMake options</h2>
        <p>
          The parallel CMake build in <code>CMakeLists.txt</code> exposes the following options:
        </p>
        <DataTable
          caption="CMakeLists.txt build toggles"
          headers={["Option", "Default", "Description"]}
          rows={[
            [<code>IGNITE_BUILD_EDITOR</code>, <code>ON</code>, "Build Ignite.Editor."],
            [<code>IGNITE_BUILD_RUNTIME</code>, <code>ON</code>, "Build Ignite.Runtime standalone host."],
            [<code>IGNITE_BUILD_NETWORK</code>, <code>ON</code>, "Build Ignite.Network dedicated server."],
            [<code>IGNITE_BUILD_TESTS</code>, <code>ON</code>, "Build Ignite.Test native GoogleTest suite."],
            [<code>IGNITE_BUILD_RUST</code>, <code>ON</code>, "Build and link the Rust core C ABI library."],
            [<code>IGNITE_BUILD_MANAGED</code>, <code>ON</code>, "Enable the .NET managed target (ignite-managed)."],
          ]}
        />
      </>
    ),
  },

  testing: {
    slug: "testing",
    title: "Testing & verification",
    lead: "Verify C++ engine subsystems, GPU readback rendering tests, Rust ABI layout parity, Lua API stubs, and Vulkan synchronization hygiene.",
    toc: [
      { id: "gtest", label: "GoogleTest (Ignite.Test)" },
      { id: "cargo-test", label: "Rust FFI & GPUI tests" },
      { id: "lua-stubs", label: "Lua stub verification" },
      { id: "vk-sync", label: "Vulkan sync validation" },
    ],
    body: (
      <>
        <h2 id="gtest">GoogleTest (Ignite.Test)</h2>
        <p>
          Run <code>Ignite.Test.exe</code> with the working directory set to <code>bin/Debug</code> (or <code>bin/Release</code>) so relative <code>resources/</code> and <code>test-resources/</code> paths resolve:
        </p>
        <CodeBlock
          label="PowerShell — run full or filtered C++ tests"
          language="powershell"
          code={`Push-Location D:\\Dev\\IgniteEngine\\bin\\Debug
.\\Ignite.Test.exe
Pop-Location

# Filter SCGI unit & GPU readback suite (19 tests)
Push-Location D:\\Dev\\IgniteEngine\\bin\\Release
.\\Ignite.Test.exe --gtest_filter="SCGI*"
Pop-Location

# Targeted editor & pipeline suites
.\\Ignite.Test.exe --gtest_filter="PathValidatorAndExtensionTests*:InputDeltaPreservationTests*:SceneRenderSettingsIsolationTests*:AssetImporterUniqueNaming*:SceneHierarchy*:SceneDuplication*:UndoRedoSystem*"`}
        />

        <h2 id="cargo-test">Rust FFI &amp; GPUI tests</h2>
        <p>
          Pass explicit package flags so Cargo validates C/Rust <code>#[repr(C)]</code> ABI sizes and headless GPUI widget tests:
        </p>
        <CodeBlock
          label="PowerShell — test ignite_engine_sys and ignite_editor"
          language="powershell"
          code={`$env:PATH = "D:\\Dev\\IgniteEngine\\bin\\Debug;$env:PATH"
cargo test --manifest-path D:\\Dev\\IgniteEngine\\crates\\Cargo.toml -p ignite_engine_sys -p ignite_editor`}
        />

        <h2 id="lua-stubs">Lua stub verification</h2>
        <p>
          Whenever bindings in <code>ignite/engine/src/ignite/scripting/lua/lua.cpp</code> change, update <code>ignite/editor/resources/lua/ignite.d.lua</code> and run:
        </p>
        <CodeBlock
          label="Verify Lua type stubs"
          language="powershell"
          code={`python D:\\Dev\\IgniteEngine\\scripts\\gen_lua_stubs.py --check`}
        />

        <h2 id="vk-sync">Vulkan sync validation</h2>
        <p>
          After modifying compute passes, barrier layouts, TAA, or SSR shaders, run the Debug editor with Vulkan synchronization validation enabled and confirm zero <code>SYNC-HAZARD</code>, <code>Validation Error</code>, or <code>VUID-</code> messages:
        </p>
        <CodeBlock
          label="Enable Vulkan sync validation layer"
          language="powershell"
          code={`$env:IGNITE_VK_SYNC_VALIDATION = "1"
.\\bin\\Debug\\Ignite.Editor.exe --project="D:\\Path\\To\\Project.ixproj"`}
        />
      </>
    ),
  },

  rendering: {
    slug: "rendering",
    title: "Rendering, TAA & SSR",
    lead: "Vulkan/NRI rendering invariants covering OpenPBR shading, oil-painting-free TAA, Hi-Z Screen-Space Reflections, XeGTAO, and decoupled scalability.",
    toc: [
      { id: "aa-isolation", label: "Decoupled anti-aliasing" },
      { id: "taa-invariants", label: "TAA invariants" },
      { id: "ssr-invariants", label: "Hi-Z SSR & denoise" },
      { id: "scalability-tiers", label: "Settings isolation" },
    ],
    body: (
      <>
        <h2 id="aa-isolation">Decoupled anti-aliasing</h2>
        <p>
          Anti-aliasing is independent of <code>GraphicsScalability</code> (<code>Low</code>, <code>Medium</code>, <code>High</code>, <code>Ultra</code>). Changing quality presets never overwrites <code>sampleMethod</code> or its parameters. Supported modes: <code>NONE</code>, <code>MSAA</code>, <code>FXAA</code>, and <code>TAA</code>.
        </p>
        <p>
          <code>GameSettings.ign</code> stores a dedicated <code>"AntiAliasing"</code> JSON section loaded by both <code>EditorLayer</code> and <code>RuntimeLayer</code> and copied by <code>GamePackager</code>.
        </p>

        <h2 id="taa-invariants">TAA invariants</h2>
        <ul>
          <li><strong>Dilated closest-depth computes velocity, not direct history UV:</strong> In <code>composite.pixel.hlsl</code>, compute <code>velocityUV = prevClosestUV - closestUV</code> and sample <code>input.uv + velocityUV</code>. Setting <code>historyUV = prevClosestUV</code> causes recursive diagonal advection (oil-painting brushstrokes) when the camera is stationary.</li>
          <li><strong>HDR history format:</strong> <code>taaHistoryRT[0..2]</code> must remain <code>RGBA16_SFLOAT</code> (never <code>RGBA8_UNORM</code>) so low blend factors (<code>0.05–0.10</code>) do not quantize small deltas into flat posterized blotches.</li>
          <li><strong>No pre-blur or in-loop sharpening:</strong> Blend directly against the center tonemapped texel using 3×3 YCoCg variance clipping and Karis luma weights (<code>1 / (1 + luma)</code>).</li>
          <li><strong>Always increment <code>m_TAAFrameIndex</code>:</strong> Keeps GTAO and SSR temporal dithering animated under FXAA and NONE too.</li>
        </ul>

        <h2 id="ssr-invariants">Hi-Z SSR &amp; denoise</h2>
        <ul>
          <li><strong>Rewind before descending mips:</strong> When <code>currSS.z &gt;= hizDepth &amp;&amp; mip &gt; 0</code> in <code>ssr_trace.compute.hlsl</code>, rewind <code>t = tPrev</code>, decrement <code>mip</code>, and step forward by <code>1 &lt;&lt; mip</code> to eliminate thin-wall overshoot noise.</li>
          <li><strong>Animated Bayer4×4 dithering &amp; clamping:</strong> Offset by golden ratio per frame and clamp radiance to <code>&lt;= 8.0</code>.</li>
          <li><strong>5×5 Karis-weighted bilateral filter:</strong> <code>ssr_denoise.compute.hlsl</code> applies a Gaussian depth/normal filter weighted by <code>pow(saturate(dot(sn, centerN)), 8.0)</code> and reprojects history into the previous frame's <code>m_SSRFinal</code> slot with zero extra VRAM.</li>
        </ul>

        <h2 id="scalability-tiers">Settings isolation</h2>
        <p>
          Per-scene artistic post-processing (for example <code>pp.enableBloom</code> on <code>CameraComponent</code>) is isolated from global engine quality presets. <code>SceneRenderSettings::SyncToScene()</code> propagates anti-aliasing and render scale budgets without overwriting scene bloom settings.
        </p>
      </>
    ),
  },

  scgi: SCGI_DOC_PAGE,

  editor: {
    slug: "editor",
    title: "GPUI editor & assets",
    lead: "Built in Rust with GPUI, the Ignite editor provides 7 authoring stages, pin/unpin docking, GPU thumbnail caching, unified undo/redo, and flat C-ABI FFI.",
    toc: [
      { id: "stages", label: "7 authoring stages" },
      { id: "assets", label: "Asset import & thumbnails" },
      { id: "undo", label: "Unified undo/redo" },
      { id: "ffi", label: "Flat #[repr(C)] FFI" },
    ],
    body: (
      <>
        <h2 id="stages">7 authoring stages</h2>
        <p>
          <code>crates/ignite_editor/src/ui/stage.rs</code> organizes workflows into seven toggleable stages: <strong>Editing</strong>, <strong>Material</strong>, <strong>Vfx</strong>, <strong>Scripting</strong>, <strong>Animation</strong>, <strong>Compositing</strong>, and <strong>Export</strong>. Panels live inside recursive split docks (<code>dock.rs</code>) and VSCode-style pin/unpin edge sidebars (<code>sidebar_dock.rs</code>).
        </p>

        <h2 id="assets">Asset import &amp; thumbnails</h2>
        <ul>
          <li><strong>Collision-safe unique naming:</strong> <code>AssetImporter::BuildUniqueAssetPath</code> appends <code>_1</code>, <code>_2</code>, … rather than overwriting existing files during multi-asset imports.</li>
          <li><strong>In-place hot-reload:</strong> Watching source mesh files via <code>FileWatcher::Update()</code> uses <code>overwriteExisting = true</code> to update existing assets cleanly in place.</li>
          <li><strong>Binary thumbnail cache:</strong> <code>ThumbnailGenerator</code> renders RGBA previews with frame pacing and async readback slots, caching results under <code>&lt;project&gt;/.cache/thumbnails/{"{key}"}.bin</code>.</li>
          <li><strong>Embedded code editor:</strong> Double-clicking <code>.cs</code> or <code>.lua</code> scripts opens a <code>ropey::Rope</code>-backed editor tab side-by-side with the viewport.</li>
        </ul>

        <h2 id="undo">Unified undo/redo</h2>
        <p>
          <code>CommandManager</code> manages both the active scene stack (<code>GetSceneHistory()</code>, default depth <code>200</code>) and per-asset editor stacks across all 16 asset editor types. Blender-style selection undo records transitions when <code>recordSelectionUndo</code> is enabled in <code>.ixproj</code>, while <code>EntitySubtreeSnapshot</code> restores deleted/duplicated subtrees, components, and sibling hierarchy order.
        </p>

        <h2 id="ffi">Flat #[repr(C)] FFI</h2>
        <p>
          Hot paths (per-frame stats, 250ms status polling, camera popovers, and prefab isolation) bypass JSON serialization and pass ABI-checked C structs verified by matching C++ <code>static_assert</code> and Rust <code>size_of</code> unit tests:
        </p>
        <DataTable
          caption="ABI-checked flat FFI structs (engine_api.h / ignite_engine_sys)"
          headers={["Struct", "Size", "Purpose"]}
          numericCols={[1]}
          rows={[
            [<code>IgniteCameraSettings</code>, "64 B", "Active camera projection, lens, and FOV state."],
            [<code>IgniteRenderSettings</code>, "132 B", "Scalability, AA, AO, SSR, and SCGI runtime controls."],
            [<code>IgniteRenderStats</code>, "1232 B", "Frame counters and GPU pass timing summary."],
            [<code>IgniteGpuPassTiming</code>, "72 B", "Individual named GPU timestamp zone (ms)."],
            [<code>IgniteEngineStatus</code>, "148 B", "Play/simulate readiness, scene state, and unsaved flags."],
            [<code>IgniteGIStatus</code>, "20 B", "GI bake progress and out-of-date indicator."],
            [<code>IgnitePrefabIsolation</code>, "132 B", "Active prefab editing isolation metadata."],
          ]}
        />
      </>
    ),
  },

  scripting: {
    slug: "scripting",
    title: "Scripting, net & packaging",
    lead: "Author gameplay in C# (.NET 10) or hot-reloadable Lua 5.4 under Scripts/, synchronize entities with Ignite.Network.exe, and export standalone executables.",
    toc: [
      { id: "lua", label: "Lua 5.4 lifecycle & decorators" },
      { id: "csharp", label: "C# scripting" },
      { id: "networking", label: "Multiplayer networking" },
      { id: "packaging", label: "Standalone packaging" },
    ],
    body: (
      <>
        <h2 id="lua">Lua 5.4 lifecycle &amp; decorators</h2>
        <p>
          All <code>.lua</code> and <code>.cs</code> scripts live inside <code>{`{project_directory}/Scripts/`}</code>. Lua modules return a table exposing lifecycle callbacks (<code>on_create</code>, <code>on_update</code>, <code>on_fixed_update</code> at 60 Hz, collision hooks, and <code>on_destroy</code>) plus decorated properties surfaced automatically in the Inspector:
        </p>
        <CodeBlock
          label="Scripts/bounce_pad.lua"
          language="lua"
          code={`local script = {}

script.bounce_speed = Ignite.SerializeField(16.5)
    :min(1.0):max(50.0):slider(5.0, 35.0)
    :tooltip("Launch speed")
script.cooldown = Ignite.SerializeField(0.35):range(0.05, 2.0):speed(0.05)
script.target = Ignite.EntityField()
script.fx_material = Ignite.AssetField("Material")

function script.on_fixed_update(entity, dt)
    local tr = entity:get_component("Transform")
    local rb = entity:get_component("Rigidbody")
    if Ignite.Input.IsKeyPressed(Ignite.Key.W) then
        rb:apply_force(tr.forward * script.bounce_speed)
    end
end

return script`}
        />

        <h2 id="csharp">C# scripting</h2>
        <p>
          C# scripts are hosted by .NET 10 CoreCLR / HostFXR and edited in the docked GPUI Code Editor or Visual Studio (<code>{`{project}.slnx`}</code>). Fields marked with <code>[SerializeField]</code> or declared <code>public</code> appear directly in the entity Inspector with default values.
        </p>

        <h2 id="networking">Multiplayer networking</h2>
        <p>
          Attach <code>NetworkIdentityComponent</code> to synchronized entities (<code>netId</code>, <code>ownerClientId</code>, <code>isLocalPlayer</code>, <code>syncComponentsMask</code>). Run the dedicated server and connect a runtime client:
        </p>
        <CodeBlock
          label="Launch dedicated server & client"
          language="powershell"
          code={`# Start authoritative 60 Hz server
.\\Ignite.Network.exe --port 8192 --project MyGame.ixproj --scene Main.ixscene --tickrate 60

# Connect runtime client
.\\Ignite.Runtime.exe --project MyGame.ixproj --connect 127.0.0.1:8192`}
        />

        <h2 id="packaging">Standalone packaging</h2>
        <p>
          Export via <strong>File → Package Game…</strong>, the <code>package_game</code> automation command, or the <code>ignite_package_game</code> MCP tool. The packager outputs <code>&lt;GameName&gt;.exe</code> (renamed <code>Ignite.Runtime.exe</code>), optional <code>&lt;GameName&gt;_Server.exe</code>, required DLLs, <code>resources/shaders/</code>, <code>runtimes/</code>, <code>.ixproj</code>, <code>.ixreg</code>, <code>Assets/</code>, <code>Scripts/</code>, <code>Bin/</code>, and <code>GameSettings.ign</code>.
        </p>
      </>
    ),
  },

  automation: {
    slug: "automation",
    title: "Agent control & MCP",
    lead: "Automate Ignite.Editor, Ignite.Runtime, and Ignite.Network reproducibly through --command-script JSON batches or the stdio MCP server.",
    toc: [
      { id: "batch", label: "Batch command scripts" },
      { id: "mcp", label: "Live MCP server" },
      { id: "example-script", label: "Example command array" },
      { id: "readiness", label: "Readiness gate & flags" },
    ],
    body: (
      <>
        <h2 id="batch">Batch command scripts</h2>
        <p>
          Execute headless or windowed workflows without manual UI clicks using <code>--command-script</code> and <code>--command-report</code>:
        </p>
        <CodeBlock
          label="PowerShell — run batch automation script"
          language="powershell"
          code={`D:\\Dev\\IgniteEngine\\bin\\Debug\\Ignite.Editor.exe \`
  --project="D:\\Path\\To\\Project.ixproj" \`
  --windowed \`
  --command-script "D:\\Path\\To\\commands.json" \`
  --command-report "D:\\Path\\To\\report.json" \`
  --quit-after-script`}
        />
        <p>
          Supported presentation flags: <code>--windowed</code>, <code>--offscreen</code>, <code>--headless</code>, and <code>--nogui</code>.
        </p>

        <h2 id="mcp">Live MCP server</h2>
        <p>
          Launch <code>python scripts/ignite_mcp_server.py</code> (JSON-RPC 2.0 over stdio) to drive builds, tests, live apps, screenshots, packaging, and GI diagnostics interactively:
        </p>
        <ul>
          <li><strong>Build &amp; test:</strong> <code>ignite_build_solution</code>, <code>ignite_sync_shaders</code>, <code>ignite_run_tests</code>.</li>
          <li><strong>Live sessions:</strong> <code>ignite_launch_app</code>, <code>ignite_send_command</code>, <code>ignite_stop_app</code>, <code>ignite_run_command_script</code>, <code>ignite_list_sessions</code>.</li>
          <li><strong>Packaging &amp; server:</strong> <code>ignite_package_game</code>, <code>ignite_start_server</code>.</li>
          <li><strong>GI &amp; timings:</strong> <code>ignite_bake_gi</code>, <code>ignite_bake_reflection_probes</code>, <code>ignite_clear_baked_gi</code>, <code>ignite_get_gi_status</code>, <code>ignite_set_gi_debug_mode</code>, <code>ignite_get_gpu_timings</code>.</li>
        </ul>

        <h2 id="example-script">Example command array</h2>
        <CodeBlock
          label="commands.json"
          language="json"
          code={`[
  { "command": "create_entity", "name": "HeroCube", "primitive": "Cube", "position": [0, 2, 0] },
  { "command": "add_component", "entity": "HeroCube", "type": "Rigidbody", "properties": { "body_type": "dynamic", "mass": 1.0 } },
  { "command": "set_camera", "position": [0, 3, 7], "target": [0, 1, 0], "fov": 60 },
  { "command": "play" },
  { "command": "wait_frames", "count": 20 },
  { "command": "capture_screenshot", "path": "D:/Temp/render_check.png" },
  { "command": "stop" }
]`}
        />

        <h2 id="readiness">Readiness gate &amp; flags</h2>
        <p>
          <code>get_status</code> exposes <code>scene_ready</code> (<code>Scene::IsReadyToPlay()</code>). Both <code>play</code> and <code>simulate</code> return an error while assets are still loading, so poll <code>get_status</code> or <code>wait_frames</code> until <code>scene_ready</code> is <code>true</code>.
        </p>
      </>
    ),
  },
};
