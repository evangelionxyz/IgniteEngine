import { DiagramFigure } from "../DiagramFigure";

const FONT_SANS = "var(--font-sans)";
const FONT_MONO = "var(--font-mono)";

function Box({
  x,
  y,
  w,
  h,
  title,
  lines = [],
  accent = false,
  dashed = false,
}: {
  x: number;
  y: number;
  w: number;
  h: number;
  title: string;
  lines?: string[];
  accent?: boolean;
  dashed?: boolean;
}) {
  const cx = x + w / 2;
  const totalLines = 1 + lines.length;
  const lineGap = 18;
  const startY = y + h / 2 - ((totalLines - 1) * lineGap) / 2 + 4;

  return (
    <g>
      <rect
        x={x}
        y={y}
        width={w}
        height={h}
        rx={6}
        fill={accent ? "var(--accent-soft)" : "var(--bg)"}
        stroke={accent ? "var(--accent)" : "var(--border-strong)"}
        strokeWidth={accent ? 1.5 : 1.2}
        strokeDasharray={dashed ? "6 4" : undefined}
      />
      <text
        x={cx}
        y={startY}
        textAnchor="middle"
        fill="var(--ink)"
        fontFamily={FONT_SANS}
        fontSize={14}
        fontWeight={600}
      >
        {title}
      </text>
      {lines.map((line, idx) => (
        <text
          key={idx}
          x={cx}
          y={startY + (idx + 1) * lineGap}
          textAnchor="middle"
          fill={accent ? "var(--ink)" : "var(--ink-secondary)"}
          fontFamily={FONT_MONO}
          fontSize={12}
        >
          {line}
        </text>
      ))}
    </g>
  );
}

function LayerBand({
  x,
  y,
  w,
  h,
  label,
}: {
  x: number;
  y: number;
  w: number;
  h: number;
  label: string;
}) {
  return (
    <g>
      <rect
        x={x}
        y={y}
        width={w}
        height={h}
        rx={8}
        fill="var(--surface-raised)"
        stroke="var(--border)"
        strokeWidth={1}
      />
      <text
        x={x + 16}
        y={y + 24}
        fill="var(--ink-muted)"
        fontFamily={FONT_SANS}
        fontSize={12}
        fontWeight={700}
        letterSpacing="0.06em"
      >
        {label}
      </text>
    </g>
  );
}

/* -------------------------------------------------------------------------- */
/* 1. EngineArchitectureDiagram (overview)                                    */
/* -------------------------------------------------------------------------- */
export function EngineArchitectureDiagram() {
  return (
    <DiagramFigure
      title="Ignite Engine layered architecture"
      minWidth={840}
      caption={
        <>
          Process and library layers connected through explicit C-ABI boundaries. The Rust GPUI
          editor and managed .NET 10 / Lua 5.4 runtimes never depend on C++ STL layouts across DLL
          or crate edges.
        </>
      }
    >
      <svg
        viewBox="0 0 940 616"
        width="100%"
        role="img"
        aria-labelledby="ea-title ea-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="ea-title">Ignite Engine layered architecture</title>
        <desc id="ea-desc">
          Five stacked architectural layers showing host processes at the top, stable ABI
          boundaries, engine core and world systems, simulation and rendering backends, and the
          ignite/core foundation at the bottom.
        </desc>
        <defs>
          <marker
            id="ea-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="ea-accent-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Layer 1: Hosts */}
        <LayerBand x={24} y={24} w={892} h={124} label="HOST PROCESSES & BINARIES" />
        <Box
          x={44}
          y={60}
          w={260}
          h={72}
          accent
          title="Ignite.Editor (Rust GPUI)"
          lines={["crates/ignite_editor", "7 stages · docks · code view"]}
        />
        <Box
          x={340}
          y={60}
          w={260}
          h={72}
          title="Ignite.Runtime"
          lines={["ignite/runtime/src", "standalone player host"]}
        />
        <Box
          x={636}
          y={60}
          w={260}
          h={72}
          title="Ignite.Network"
          lines={["ignite/net/src", "60 Hz server · port 8192"]}
        />

        {/* Connectors 1 -> 2 */}
        <line x1={174} y1={132} x2={174} y2={196} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ea-accent-arrow)" />
        <line x1={470} y1={132} x2={470} y2={196} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />
        <line x1={766} y1={132} x2={766} y2={196} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />

        {/* Layer 2: Stable ABI & Scripting Bridges */}
        <LayerBand x={24} y={164} w={892} h={124} label="STABLE C ABI & SCRIPTING BOUNDARIES" />
        <Box
          x={44}
          y={200}
          w={260}
          h={72}
          accent
          title="ignite_engine_sys FFI"
          lines={["engine_api.h · #[repr(C)]", "size_of & offset_of verified"]}
        />
        <Box
          x={340}
          y={200}
          w={260}
          h={72}
          title=".NET 10 ScriptEngine"
          lines={["HostFXR / CoreCLR", "scriptengine/Ignite"]}
        />
        <Box
          x={636}
          y={200}
          w={260}
          h={72}
          title="Lua 5.4 Runtime"
          lines={["LuaEngine · ScriptRuntime", "ignite.d.lua type stubs"]}
        />

        {/* Connectors 2 -> 3 */}
        <line x1={174} y1={272} x2={174} y2={336} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ea-accent-arrow)" />
        <line x1={470} y1={272} x2={470} y2={336} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />
        <line x1={766} y1={272} x2={766} y2={336} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />

        {/* Layer 3: Engine Core & World */}
        <LayerBand x={24} y={304} w={892} h={124} label="IGNITE.ENGINE (C++23 SHARED LIBRARY)" />
        <Box
          x={44}
          y={340}
          w={196}
          h={72}
          title="Application & VFS"
          lines={["LayerStack · SignalBus", "Native & .ignpak VFS"]}
        />
        <Box
          x={276}
          y={340}
          w={196}
          h={72}
          title="Scene & EnTT ECS"
          lines={["SceneManager · Prefab", "WorldPartition · JSON"]}
        />
        <Box
          x={508}
          y={340}
          w={196}
          h={72}
          title="Asset Pipeline"
          lines={["AssetManager · Worker", "Importer · Thumbnails"]}
        />
        <Box
          x={740}
          y={340}
          w={156}
          h={72}
          title="Automation"
          lines={["AgentController", "MCP JSON-RPC"]}
        />

        {/* Connectors 3 -> 4 */}
        <line x1={142} y1={412} x2={142} y2={476} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />
        <line x1={374} y1={412} x2={374} y2={476} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />
        <line x1={606} y1={412} x2={606} y2={476} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />
        <line x1={818} y1={412} x2={818} y2={476} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ea-arrow)" />

        {/* Layer 4: Backends & Foundation */}
        <LayerBand x={24} y={444} w={892} h={148} label="BACKENDS, RUST CORE & FOUNDATION" />
        <Box
          x={44}
          y={480}
          w={260}
          h={92}
          accent
          title="NRI Graphics Backend"
          lines={["Vulkan 1.4 (default)", "Direct3D 12 (-dx12)", "DXC · HLSL → SPIR-V"]}
        />
        <Box
          x={340}
          y={480}
          w={260}
          h={92}
          title="Simulation & Audio"
          lines={["Jolt Physics 3D · Box2D", "FMOD Studio / Core", "Custom Grid A* NavMesh"]}
        />
        <Box
          x={636}
          y={480}
          w={260}
          h={92}
          title="ignite/core & ignite_core"
          lines={["UUID · Math · AssetType", "ThreadPool · WorkerMgr", "Rust C ABI (crates/ignite_core)"]}
        />
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 2. BootstrapFlowDiagram (setup)                                            */
/* -------------------------------------------------------------------------- */
export function BootstrapFlowDiagram() {
  return (
    <DiagramFigure
      title="Repository bootstrap & project generation flow"
      minWidth={840}
      caption={
        <>
          Both <code>gen.bat</code> (Windows) and <code>gen.sh</code> (Linux / WSL2) synchronize
          submodules, prepare host compilers and compatibility symlinks, invoke{" "}
          <code>scripts/setup.py</code>, and emit platform build files via Premake5.
        </>
      }
    >
      <svg
        viewBox="0 0 940 364"
        width="100%"
        role="img"
        aria-labelledby="bf-title bf-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="bf-title">Repository bootstrap and project generation flow</title>
        <desc id="bf-desc">
          Flowchart from recursive git clone through gen.bat or gen.sh into scripts/setup.py,
          provisioning Vulkan, FBX, FidelityFX, and Premake5, then generating Visual Studio 2026
          solutions on Windows or GNU Makefiles and .csproj files on Linux.
        </desc>
        <defs>
          <marker
            id="bf-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="bf-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Step 1: Clone */}
        <Box
          x={24}
          y={136}
          w={188}
          h={92}
          title="1. Recursive Clone"
          lines={["git clone --recursive", "-b dev", "init NRI & GPUI crates"]}
        />

        {/* Split to Windows / Linux */}
        <path
          d="M 212 162 L 240 162 L 240 82 L 264 82"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          markerEnd="url(#bf-arrow)"
        />
        <path
          d="M 212 202 L 240 202 L 240 282 L 264 282"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          markerEnd="url(#bf-arrow)"
        />

        {/* Step 2A: gen.bat */}
        <Box
          x={268}
          y={36}
          w={200}
          h={92}
          title="2a. gen.bat (Win)"
          lines={["ensure pip requests", "submodule update", "ensure_admin() UAC"]}
        />

        {/* Step 2B: gen.sh */}
        <Box
          x={268}
          y={236}
          w={200}
          h={92}
          title="2b. gen.sh (Linux)"
          lines={["apt-get / pacman pkgs", "libnethost & libxml2", "csc / msbuild wrappers"]}
        />

        {/* Merge to setup.py */}
        <path
          d="M 468 82 L 496 82 L 496 162 L 520 162"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.6}
          markerEnd="url(#bf-accent)"
        />
        <path
          d="M 468 282 L 496 282 L 496 202 L 520 202"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.6}
          markerEnd="url(#bf-accent)"
        />

        {/* Step 3: setup.py */}
        <Box
          x={524}
          y={116}
          w={196}
          h={132}
          accent
          title="3. scripts/setup.py"
          lines={[
            "Vulkan SDK 1.4+",
            "Autodesk FBX SDK",
            "AMD FidelityFX SDK",
            "Premake5 binary",
            "→ scripts/downloads/",
          ]}
        />

        {/* Split to outputs */}
        <path
          d="M 720 162 L 744 162 L 744 82 L 760 82"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          markerEnd="url(#bf-arrow)"
        />
        <path
          d="M 720 202 L 744 202 L 744 282 L 760 282"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          markerEnd="url(#bf-arrow)"
        />

        {/* Step 4A: Win outputs */}
        <Box
          x={764}
          y={36}
          w={152}
          h={92}
          title="4a. vs2026"
          lines={["IGN.slnx", "IGN-Managed.slnx", ".vcxproj.user"]}
        />

        {/* Step 4B: Linux outputs */}
        <Box
          x={764}
          y={236}
          w={152}
          h={92}
          title="4b. gmake + cs"
          lines={["GNU Makefiles", "C# .csproj", "Directory.Build.props"]}
        />
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 3. BuildShaderPipelineDiagram (build)                                      */
/* -------------------------------------------------------------------------- */
export function BuildShaderPipelineDiagram() {
  return (
    <DiagramFigure
      title="Multi-language build outputs & HLSL shader sync pipeline"
      minWidth={840}
      caption={
        <>
          Native C++ targets, Rust crates, and managed .NET 10 assemblies emit into{" "}
          <code>bin/&lt;Config&gt;/</code>. HLSL sources must be synced to{" "}
          <code>resources/shaders/</code>; editing shared <code>.hlsli</code> headers requires
          removing stale cached <code>.spirv</code> binaries.
        </>
      }
    >
      <svg
        viewBox="0 0 940 392"
        width="100%"
        role="img"
        aria-labelledby="bs-title bs-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="bs-title">Multi-language build and HLSL shader pipeline</title>
        <desc id="bs-desc">
          Two parallel tracks showing C++, Rust, and C# builds outputting to bin/Config, and HLSL
          shader sources syncing into resources/shaders then compiling via DXC into cached SPIR-V
          binaries under resources/shaders/bin.
        </desc>
        <defs>
          <marker
            id="bs-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="bs-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Top band: Code builds */}
        <LayerBand x={24} y={24} w={892} h={164} label="CODE BUILD GRAPH → BIN/<CONFIG>/" />
        <Box
          x={44}
          y={60}
          w={204}
          h={108}
          title="C++23 Native"
          lines={["MSBuild / Make / CMake", "Ignite.Engine.dll", "Ignite.Runtime.exe", "Ignite.Network.exe"]}
        />
        <Box
          x={284}
          y={60}
          w={204}
          h={108}
          accent
          title="Rust Workspace"
          lines={["cargo build", "ignite_core (C ABI)", "ignite_engine_sys", "ignite_editor (GPUI)"]}
        />
        <Box
          x={524}
          y={60}
          w={188}
          h={108}
          title=".NET 10 Managed"
          lines={["dotnet build", "Ignite.Managed.dll", "Ignite.ScriptEngine", "MochiSharp"]}
        />
        <Box
          x={748}
          y={60}
          w={148}
          h={108}
          accent
          title="bin/<Config>/"
          lines={["Debug · Release", "Shipping (+Prof)", "PATH resolves DLLs"]}
        />

        <line x1={248} y1={114} x2={280} y2={114} stroke="var(--border-strong)" strokeWidth={1.4} markerEnd="url(#bs-arrow)" />
        <line x1={488} y1={114} x2={520} y2={114} stroke="var(--border-strong)" strokeWidth={1.4} markerEnd="url(#bs-arrow)" />
        <line x1={712} y1={114} x2={744} y2={114} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#bs-accent)" />

        {/* Bottom band: Shader sync */}
        <LayerBand x={24} y={220} w={892} h={148} label="HLSL SHADER SYNC & SPIR-V CACHE" />
        <Box
          x={44}
          y={258}
          w={228}
          h={90}
          title="Authoring Sources"
          lines={["ignite/editor/resources/", "shaders/*.hlsl & *.hlsli"]}
        />
        <Box
          x={318}
          y={258}
          w={196}
          h={90}
          accent
          title="Copy / Sync Step"
          lines={["Copy-Item -Recurse", "bin/<Cfg>/resources/shaders"]}
        />
        <Box
          x={560}
          y={258}
          w={156}
          h={90}
          title="DXC Compile"
          lines={["Runtime compile", "on cache miss"]}
        />
        <Box
          x={752}
          y={258}
          w={144}
          h={90}
          title="SPIR-V Cache"
          lines={["shaders/bin/", "*.spirv"]}
        />

        <line x1={272} y1={303} x2={314} y2={303} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#bs-accent)" />
        <line x1={514} y1={303} x2={556} y2={303} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#bs-arrow)" />
        <line x1={716} y1={303} x2={748} y2={303} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#bs-arrow)" />

        {/* Invalidation callout arrow */}
        <path
          d="M 824 258 L 824 238 L 638 238 L 638 254"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.3}
          strokeDasharray="5 4"
          markerEnd="url(#bs-accent)"
        />
        <text
          x={731}
          y={233}
          textAnchor="middle"
          fill="var(--accent)"
          fontFamily={FONT_MONO}
          fontSize={12}
        >
          delete stale .spirv after .hlsli edits
        </text>
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 4. TestVerificationDiagram (testing)                                       */
/* -------------------------------------------------------------------------- */
export function TestVerificationDiagram() {
  return (
    <DiagramFigure
      title="Four-layer verification matrix"
      minWidth={840}
      caption={
        <>
          Engine changes are verified across native GoogleTest suites (including GPU readbacks),
          Rust <code>#[repr(C)]</code> ABI layout and headless GPUI tests, Lua stub parity checks,
          and runtime Vulkan synchronization validation.
        </>
      }
    >
      <svg
        viewBox="0 0 940 310"
        width="100%"
        role="img"
        aria-labelledby="tv-title tv-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="tv-title">Four-layer verification matrix</title>
        <desc id="tv-desc">
          Four verification pillars: Ignite.Test GoogleTest suites, cargo test for FFI ABI and
          headless GPUI, Lua stub verification script, and Vulkan sync validation, all converging on
          a verified build gate.
        </desc>
        <defs>
          <marker
            id="tv-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="tv-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        <Box
          x={24}
          y={28}
          w={204}
          h={112}
          accent
          title="1. Ignite.Test (C++)"
          lines={["GoogleTest + GPU readback", "SCGI* · RenderGraphTest", "WorldAsset · UndoRedo"]}
        />
        <Box
          x={256}
          y={28}
          w={204}
          h={112}
          title="2. cargo test (Rust)"
          lines={["ignite_engine_sys ABI", "size_of / offset_of asserts", "ignite_editor headless UI"]}
        />
        <Box
          x={488}
          y={28}
          w={204}
          h={112}
          title="3. Binding Checks"
          lines={["gen_lua_stubs.py --check", "gen_component_bindings", "C++ ↔ C# ↔ Lua parity"]}
        />
        <Box
          x={720}
          y={28}
          w={196}
          h={112}
          title="4. Vulkan Sync Layer"
          lines={["IGNITE_VK_SYNC_", "VALIDATION=1", "0 SYNC-HAZARD / VUID"]}
        />

        {/* Converging connectors */}
        <path d="M 126 140 L 126 176 L 470 176 L 470 202" fill="none" stroke="var(--accent)" strokeWidth={1.5} markerEnd="url(#tv-accent)" />
        <path d="M 358 140 L 358 176 L 470 176" fill="none" stroke="var(--border-strong)" strokeWidth={1.5} />
        <path d="M 590 140 L 590 176 L 470 176" fill="none" stroke="var(--border-strong)" strokeWidth={1.5} />
        <path d="M 818 140 L 818 176 L 470 176" fill="none" stroke="var(--border-strong)" strokeWidth={1.5} />

        {/* Gate box */}
        <Box
          x={250}
          y={206}
          w={440}
          h={76}
          accent
          title="Verified Engine Build & Ready-to-Merge Gate"
          lines={["Zero ABI drift · clean GPU readbacks · no barrier hazards"]}
        />
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 5. AppFrameLoopDiagram (core-runtime)                                      */
/* -------------------------------------------------------------------------- */
export function AppFrameLoopDiagram() {
  return (
    <DiagramFigure
      title="Application dual-thread frame loop (Main Thread ↔ Render Thread)"
      minWidth={860}
      caption={
        <>
          <code>Application::Tick()</code> coordinates simulation on the main thread and hands off
          rendering work to <code>RenderThreadFunc()</code> via <code>m_FrameCV</code>, waiting on{" "}
          <code>m_RenderComplete</code> before presenting the swapchain and flushing{" "}
          <code>rust::Frame::End()</code>.
        </>
      }
    >
      <svg
        viewBox="0 0 960 398"
        width="100%"
        role="img"
        aria-labelledby="fl-title fl-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="fl-title">Application dual-thread frame loop</title>
        <desc id="fl-desc">
          Two horizontal swimlanes showing the Main Thread stages (FileWatcher, SDL events, Rust
          Frame Begin, Submissions, Audio/Net, Layer OnUpdate, Scene transitions, BeginFrame,
          Present, Frame End, ResetMouseDelta) synchronized via condition variable m_FrameCV with
          the Render Thread stages (TextureStreamer, Renderer BeginFrame, Layer OnRender, ImGui,
          Worker CommandBuffer submit).
        </desc>
        <defs>
          <marker
            id="fl-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="fl-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Main Thread swimlane */}
        <LayerBand x={24} y={24} w={912} h={148} label="MAIN THREAD — Application::Run() / Tick(dt)" />
        <Box
          x={40}
          y={60}
          w={160}
          h={92}
          title="1. Events & Watch"
          lines={["FileWatcher::Update", "SDL_PollEvent", "rust::Frame::Begin"]}
        />
        <Box
          x={226}
          y={60}
          w={164}
          h={92}
          title="2. Systems"
          lines={["MainThread queue", "FmodAudio::Update", "NetworkManager"]}
        />
        <Box
          x={416}
          y={60}
          w={164}
          h={92}
          accent
          title="3. Update Layers"
          lines={["Layer::OnUpdate", "Scene transitions", "DM::BeginFrame"]}
        />
        <Box
          x={606}
          y={60}
          w={136}
          h={92}
          dashed
          title="4. Wait CV"
          lines={["m_FrameCV.wait", "m_RenderComplete"]}
        />
        <Box
          x={768}
          y={60}
          w={152}
          h={92}
          title="5. Present & End"
          lines={["DM::Present()", "rust::Frame::End", "ResetMouseDelta"]}
        />

        <line x1={200} y1={106} x2={222} y2={106} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={390} y1={106} x2={412} y2={106} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={580} y1={106} x2={602} y2={106} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={742} y1={106} x2={764} y2={106} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />

        {/* Render Thread swimlane */}
        <LayerBand x={24} y={224} w={912} h={148} label="RENDER THREAD — Application::RenderThreadFunc()" />
        <Box
          x={40}
          y={260}
          w={172}
          h={92}
          title="Pre-Frame Queue"
          lines={["RenderThread funcs", "only when no frame", "is currently ready"]}
        />
        <Box
          x={248}
          y={260}
          w={164}
          h={92}
          title="Begin & Uploads"
          lines={["TextureStreamer", "m_Renderer->", "BeginFrame(counter)"]}
        />
        <Box
          x={448}
          y={260}
          w={164}
          h={92}
          accent
          title="Layer Render"
          lines={["Layer::OnRender()", "ImGui Begin/End", "or clear backbuffer"]}
        />
        <Box
          x={648}
          y={260}
          w={156}
          h={92}
          title="Worker Submit"
          lines={["QueueSubmit worker", "CommandBuffers", "under QueueMutex"]}
        />
        <Box
          x={826}
          y={260}
          w={94}
          h={92}
          title="Post"
          lines={["Drain late", "tasks"]}
        />

        <line x1={212} y1={306} x2={244} y2={306} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={412} y1={306} x2={444} y2={306} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={612} y1={306} x2={644} y2={306} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />
        <line x1={804} y1={306} x2={822} y2={306} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#fl-arrow)" />

        {/* Cross-thread sync arrows */}
        <path
          d="M 498 152 L 498 196 L 330 196 L 330 256"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.7}
          markerEnd="url(#fl-accent)"
        />
        <text
          x={414}
          y={190}
          textAnchor="middle"
          fill="var(--accent)"
          fontFamily={FONT_MONO}
          fontSize={12}
        >
          m_CurrentFrameReady = true
        </text>

        <path
          d="M 726 260 L 726 196 L 674 196 L 674 156"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.7}
          markerEnd="url(#fl-accent)"
        />
        <text
          x={772}
          y={198}
          textAnchor="start"
          fill="var(--accent)"
          fontFamily={FONT_MONO}
          fontSize={12}
        >
          m_RenderComplete = true
        </text>
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 6. VfsResolutionDiagram (core-runtime)                                     */
/* -------------------------------------------------------------------------- */
export function VfsResolutionDiagram() {
  return (
    <DiagramFigure
      title="Virtual File System (VFS) & .ignpak mount resolution"
      minWidth={840}
      caption={
        <>
          <code>RootFileSystem</code> resolves virtual paths by matching registered mount prefixes.
          Loose disk access flows through <code>RelativeFileSystem</code> (which rejects{" "}
          <code>..</code> traversal) into <code>NativeFileSystem</code>, while packaged builds serve
          from read-only <code>PackFileSystem</code> (<code>.ignpak</code>) archives.
        </>
      }
    >
      <svg
        viewBox="0 0 940 340"
        width="100%"
        role="img"
        aria-labelledby="vr-title vr-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="vr-title">Virtual File System and .ignpak mount resolution</title>
        <desc id="vr-desc">
          Path request entering RootFileSystem FindMountPoint, branching to either
          RelativeFileSystem plus NativeFileSystem for loose files, or PackFileSystem for .ignpak
          archives with optional zlib decompression and CRC32 check.
        </desc>
        <defs>
          <marker
            id="vr-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="vr-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        <Box
          x={24}
          y={124}
          w={176}
          h={92}
          title="Caller Request"
          lines={["ReadFile(path)", "FileExists(path)", "EnumerateFiles()"]}
        />

        <line x1={200} y1={170} x2={236} y2={170} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#vr-accent)" />

        <Box
          x={240}
          y={114}
          w={212}
          h={112}
          accent
          title="RootFileSystem"
          lines={["FindMountPoint(path)", "prefix match on '/'", "returns relative path"]}
        />

        {/* Upper branch: Relative -> Native */}
        <path
          d="M 452 146 L 486 146 L 486 84 L 516 84"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          markerEnd="url(#vr-arrow)"
        />
        <Box
          x={520}
          y={36}
          w={188}
          h={96}
          title="RelativeFileSystem"
          lines={["ResolveAndSanitize()", "blocks '..' escape", "basePath + relative"]}
        />
        <line x1={708} y1={84} x2={736} y2={84} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#vr-arrow)" />
        <Box
          x={740}
          y={36}
          w={176}
          h={96}
          title="NativeFileSystem"
          lines={["Loose disk I/O", "Win32 FindFirstFile", "POSIX glob64"]}
        />

        {/* Lower branch: PackFileSystem */}
        <path
          d="M 452 194 L 486 194 L 486 256 L 516 256"
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.6}
          markerEnd="url(#vr-accent)"
        />
        <Box
          x={520}
          y={208}
          w={188}
          h={96}
          accent
          title="PackFileSystem"
          lines={["IGNPAK v1 header", "TOC + crc32 lookup", "read-only archive"]}
        />
        <line x1={708} y1={256} x2={736} y2={256} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#vr-accent)" />
        <Box
          x={740}
          y={208}
          w={176}
          h={96}
          title="Pack Sources"
          lines={["File / Memory / Stream", "Optional Zlib inflate", "BootstrapGamePack()"]}
        />
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 7. EcsSceneGraphDiagram (scene-ecs)                                        */
/* -------------------------------------------------------------------------- */
export function EcsSceneGraphDiagram() {
  return (
    <DiagramFigure
      title="EnTT Scene ECS, reflection, prefabs & serialization"
      minWidth={860}
      caption={
        <>
          <code>Scene</code> owns the <code>entt::registry</code> alongside UUID lookup maps and
          explicit sibling ordering (<code>rootEntityOrder</code>). Reflection, undo snapshots, and
          JSON serialization all inspect the same component set.
        </>
      }
    >
      <svg
        viewBox="0 0 960 404"
        width="100%"
        role="img"
        aria-labelledby="es-title es-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="es-title">EnTT Scene ECS, reflection, prefabs and serialization</title>
        <desc id="es-desc">
          Scene container with entt::registry, UUID map, and rootEntityOrder feeding SceneManager
          operations, connected to ComponentReflectionRegistry with gen_component_bindings.py parity
          check, Prefab and EntitySubtreeSnapshot undo/redo, and SceneSerializer .ixscene JSON.
        </desc>
        <defs>
          <marker
            id="es-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="es-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Center Scene container */}
        <LayerBand x={24} y={24} w={912} h={164} label="SCENE INSTANCE (ignite/scene/scene.hpp)" />
        <Box
          x={44}
          y={62}
          w={204}
          h={106}
          accent
          title="entt::registry"
          lines={["Packed component pools", "IDComponent · Transform", "45+ CompType entries"]}
        />
        <Box
          x={284}
          y={62}
          w={196}
          h={106}
          title="UUID Lookup & Order"
          lines={["entities[UUID] → handle", "rootEntityOrder[]", "IDComponent::children"]}
        />
        <Box
          x={516}
          y={62}
          w={196}
          h={106}
          title="SceneManager"
          lines={["Create / Clone / Move", "ReorderRelativeTo()", "SyncHierarchyOrder()"]}
        />
        <Box
          x={748}
          y={62}
          w={168}
          h={106}
          title="Runtime Systems"
          lines={["Physics2D / Physics3D", "Lua ScriptRuntime", "NavCrowd · Scheduler"]}
        />

        <line x1={248} y1={115} x2={280} y2={115} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#es-accent)" />
        <line x1={480} y1={115} x2={512} y2={115} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#es-arrow)" />
        <line x1={712} y1={115} x2={744} y2={115} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#es-arrow)" />

        {/* Connectors downward */}
        <line x1={164} y1={188} x2={164} y2={244} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#es-arrow)" />
        <line x1={480} y1={188} x2={480} y2={244} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#es-accent)" />
        <line x1={796} y1={188} x2={796} y2={244} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#es-arrow)" />

        {/* Bottom row */}
        <Box
          x={24}
          y={248}
          w={280}
          h={124}
          title="ComponentReflectionRegistry"
          lines={[
            "ReflectFieldDesc (offset, range)",
            "Lua / C# / Inspector metadata",
            "gen_component_bindings.py",
            "C++ ↔ C# API struct parity",
          ]}
        />
        <Box
          x={340}
          y={248}
          w={280}
          h={124}
          accent
          title="Prefabs & Undo Snapshots"
          lines={[
            "Prefab::m_PrefabScene (.ixprefab)",
            "SyncAllPrefabInstances()",
            "EntitySubtreeSnapshot (JSON)",
            "EntityCreateCommand (depth 200)",
          ]}
        />
        <Box
          x={656}
          y={248}
          w={280}
          h={124}
          title="Serializers & Formats"
          lines={[
            "SceneSerializer (.ixscene JSON)",
            "EntitySerializer (tree order)",
            "BinarySerializer (FileHeader)",
            "Project (.ixproj + .ixreg)",
          ]}
        />
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 8. WorldPartitionDiagram (scene-ecs)                                       */
/* -------------------------------------------------------------------------- */
export function WorldPartitionDiagram() {
  const cell = 66;
  const gx = 56;
  const gy = 56;
  // Center of 4x4 grid is between cell (1,1) and (2,2), camera slightly offset
  const camX = gx + 148;
  const camY = gy + 132;

  const gridState = [
    ["Unloaded", "Unloaded", "Unloaded", "Unloaded"],
    ["Unloaded", "Loading", "Loaded", "Unloaded"],
    ["Always", "Loaded", "Loaded", "Unloading"],
    ["Unloaded", "Loading", "Unloaded", "Unloaded"],
  ];

  const fillFor = (s: string) => {
    if (s === "Loaded") return "var(--accent-soft)";
    if (s === "Always") return "var(--surface-raised)";
    if (s === "Loading" || s === "Unloading") return "var(--bg)";
    return "var(--surface)";
  };

  const strokeFor = (s: string) => {
    if (s === "Loaded" || s === "Always") return "var(--accent)";
    if (s === "Loading" || s === "Unloading") return "var(--border-strong)";
    return "var(--border)";
  };

  return (
    <DiagramFigure
      title="WorldPartition XZ streaming grid & cell lifecycle"
      minWidth={840}
      caption={
        <>
          <code>WorldPartition</code> divides a <code>WorldAsset</code> into XZ cells (default{" "}
          <code>1000 × 1000</code>). Hysteresis between <code>loadingRadius</code> (<code>1500</code>)
          and <code>unloadingRadius</code> (<code>1800</code>) prevents thrashing at cell borders.
        </>
      }
    >
      <svg
        viewBox="0 0 940 374"
        width="100%"
        role="img"
        aria-labelledby="wp-title wp-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="wp-title">WorldPartition XZ streaming grid and cell lifecycle</title>
        <desc id="wp-desc">
          Left side shows a 4x4 XZ grid of world cells centered on streamingOrigin with inner
          loadingRadius 1500 and outer unloadingRadius 1800 hysteresis rings. Right side shows the
          cell state machine transitioning between Unloaded, Loading, Loaded, and Unloading with
          per-frame load and mount caps.
        </desc>
        <defs>
          <marker
            id="wp-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="wp-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Left panel frame */}
        <LayerBand x={24} y={24} w={370} h={326} label="WORLD ASSET XZ GRID (cellSize 1000)" />

        {/* 4x4 cells */}
        {gridState.map((row, r) =>
          row.map((st, c) => (
            <g key={`${r}-${c}`}>
              <rect
                x={gx + c * (cell + 6)}
                y={gy + r * (cell + 6)}
                width={cell}
                height={cell}
                rx={4}
                fill={fillFor(st)}
                stroke={strokeFor(st)}
                strokeWidth={st === "Loaded" ? 1.5 : 1.1}
                strokeDasharray={st === "Loading" || st === "Unloading" ? "4 3" : undefined}
              />
              <text
                x={gx + c * (cell + 6) + cell / 2}
                y={gy + r * (cell + 6) + cell / 2 + 4}
                textAnchor="middle"
                fill={st === "Unloaded" ? "var(--ink-muted)" : "var(--ink)"}
                fontFamily={FONT_MONO}
                fontSize={12}
              >
                {st === "Unloaded"
                  ? `${c - 1},${r - 1}`
                  : st === "Always"
                  ? "Always"
                  : st === "Loaded"
                  ? "Loaded"
                  : st === "Loading"
                  ? "Load.."
                  : "Unload"}
              </text>
            </g>
          ))
        )}

        {/* Hysteresis rings */}
        <circle
          cx={camX}
          cy={camY}
          r={118}
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.5}
          strokeDasharray="6 4"
        />
        <circle
          cx={camX}
          cy={camY}
          r={88}
          fill="none"
          stroke="var(--accent)"
          strokeWidth={1.8}
        />
        {/* Streaming origin */}
        <circle cx={camX} cy={camY} r={6} fill="var(--accent)" />
        <text
          x={camX}
          y={camY + 18}
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily={FONT_MONO}
          fontSize={12}
          fontWeight={600}
        >
          Origin
        </text>

        {/* Legend labels under grid */}
        <text x={44} y={338} fill="var(--accent)" fontFamily={FONT_MONO} fontSize={12}>
          — load ≤ 1500
        </text>
        <text x={166} y={338} fill="var(--ink-secondary)" fontFamily={FONT_MONO} fontSize={12}>
          -- unload &gt; 1800
        </text>

        {/* Right panel: State machine */}
        <LayerBand x={430} y={24} w={486} h={326} label="CELL RUNTIME STATE MACHINE" />
        <Box
          x={458}
          y={68}
          w={188}
          h={82}
          title="Unloaded"
          lines={["Outside radius", "No scene mounted"]}
        />
        <Box
          x={698}
          y={68}
          w={188}
          h={82}
          title="Loading"
          lines={["pendingScene async", "maxLoadsPerFrame = 2"]}
        />
        <Box
          x={698}
          y={212}
          w={188}
          h={82}
          accent
          title="Loaded"
          lines={["Scene::MergeSubScene()", "maxMountsPerFrame = 1"]}
        />
        <Box
          x={458}
          y={212}
          w={188}
          h={82}
          title="Unloading"
          lines={["Scene::UnloadSubScene()", "dist > unloadingRadius"]}
        />

        <line x1={646} y1={109} x2={694} y2={109} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#wp-accent)" />
        <text x={670} y={100} textAnchor="middle" fill="var(--accent)" fontFamily={FONT_MONO} fontSize={12}>
          ≤ R
        </text>

        <line x1={792} y1={150} x2={792} y2={208} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#wp-accent)" />
        <text x={802} y={184} textAnchor="start" fill="var(--accent)" fontFamily={FONT_MONO} fontSize={12}>
          mount
        </text>

        <line x1={698} y1={253} x2={650} y2={253} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#wp-arrow)" />
        <text x={674} y={244} textAnchor="middle" fill="var(--ink-secondary)" fontFamily={FONT_MONO} fontSize={12}>
          &gt; R2
        </text>

        <line x1={552} y1={212} x2={552} y2={154} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#wp-arrow)" />
        <text x={562} y={186} textAnchor="start" fill="var(--ink-secondary)" fontFamily={FONT_MONO} fontSize={12}>
          done
        </text>

        <text
          x={673}
          y={330}
          textAnchor="middle"
          fill="var(--ink-muted)"
          fontFamily={FONT_MONO}
          fontSize={12}
        >
          SyncTerrainStreaming() keeps terrain tiles aligned with origin
        </text>
      </svg>
    </DiagramFigure>
  );
}

/* -------------------------------------------------------------------------- */
/* 9. AssetPipelineDiagram (assets)                                           */
/* -------------------------------------------------------------------------- */
export function AssetPipelineDiagram() {
  return (
    <DiagramFigure
      title="Asset importing, async lifecycle, hot-reload & GPU thumbnails"
      minWidth={860}
      caption={
        <>
          Assets flow from raw source files through <code>AssetImporter</code> into{" "}
          <code>AssetManager</code>, which enforces a 64 MiB concurrent-load throttle, defers GPU
          resource destruction by 4 frames, and coordinates <code>ThumbnailGenerator</code> and{" "}
          <code>AssetPackager</code>.
        </>
      }
    >
      <svg
        viewBox="0 0 960 400"
        width="100%"
        role="img"
        aria-labelledby="ap-title ap-desc"
        style={{ display: "block", fontFamily: FONT_SANS }}
      >
        <title id="ap-title">Asset importing, async lifecycle, hot-reload and GPU thumbnails</title>
        <desc id="ap-desc">
          Pipeline showing source files monitored by FileWatcher flowing into AssetImporter,
          AssetManager async state machine (Unloaded, Queued, Loading, Finalizing, Ready, Failed,
          Unloading) backed by AssetWorker and WorkerManager, then branching to ThumbnailGenerator
          binary cache and AssetPackager .ignpak output.
        </desc>
        <defs>
          <marker
            id="ap-arrow"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--border-strong)" />
          </marker>
          <marker
            id="ap-accent"
            viewBox="0 0 10 10"
            refX="8"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Top row: Import & Watch */}
        <Box
          x={24}
          y={28}
          w={204}
          h={96}
          title="Source Files"
          lines={[".fbx · .gltf · .glb · .png", ".wav · .ttf · .hlsl · .lua"]}
        />
        <Box
          x={268}
          y={28}
          w={212}
          h={96}
          title="FileWatcher (150ms)"
          lines={["SuppressWatchPath()", "TrackMeshSourceAsset()", "overwriteExisting = true"]}
        />
        <Box
          x={520}
          y={28}
          w={208}
          h={96}
          accent
          title="AssetImporter"
          lines={["BuildUniqueAssetPath()", "_1, _2 collision safety", ".mesh / .skmesh / .ixmat"]}
        />
        <Box
          x={768}
          y={28}
          w={168}
          h={96}
          title="AssetWorker Pools"
          lines={["WorkerType::Asset", "WorkerType::IO (2)", "MAX 64 MiB throttle"]}
        />

        <line x1={228} y1={76} x2={264} y2={76} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ap-arrow)" />
        <line x1={480} y1={76} x2={516} y2={76} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ap-accent)" />
        <line x1={728} y1={76} x2={764} y2={76} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ap-arrow)" />

        {/* Middle band: AssetManager state machine */}
        <LayerBand x={24} y={162} w={912} h={108} label="ASSET MANAGER — AssetState LIFECYCLE (shared_task coroutine · + Unloading)" />
        <Box x={44} y={196} w={132} h={52} title="Unloaded" />
        <Box x={208} y={196} w={124} h={52} title="Queued" />
        <Box x={364} y={196} w={128} h={52} title="Loading" />
        <Box x={524} y={196} w={136} h={52} title="Finalizing" />
        <Box x={692} y={196} w={112} h={52} accent title="Ready" />
        <Box x={828} y={196} w={90} h={52} dashed title="Failed" />

        <line x1={176} y1={222} x2={204} y2={222} stroke="var(--border-strong)" strokeWidth={1.4} markerEnd="url(#ap-arrow)" />
        <line x1={332} y1={222} x2={360} y2={222} stroke="var(--border-strong)" strokeWidth={1.4} markerEnd="url(#ap-arrow)" />
        <line x1={492} y1={222} x2={520} y2={222} stroke="var(--border-strong)" strokeWidth={1.4} markerEnd="url(#ap-arrow)" />
        <line x1={660} y1={222} x2={688} y2={222} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ap-accent)" />
        {/* Dashed failure branch from Loading -> Failed underneath Finalizing & Ready */}
        <path
          d="M 428 248 L 428 262 L 873 262 L 873 252"
          fill="none"
          stroke="var(--border-strong)"
          strokeWidth={1.3}
          strokeDasharray="4 3"
          markerEnd="url(#ap-arrow)"
        />

        {/* Down arrow from Importer/Worker into AssetManager */}
        <line x1={624} y1={124} x2={624} y2={158} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ap-accent)" />

        {/* Bottom row: Downstream consumers */}
        <Box
          x={24}
          y={298}
          w={276}
          h={78}
          title="SignalBus & Deferred Free"
          lines={["AssetChangeSignal on main thread", "DeferReleaseResource(res, 4 frames)"]}
        />
        <Box
          x={340}
          y={298}
          w={280}
          h={78}
          accent
          title="ThumbnailGenerator (GPU)"
          lines={["3 async readback slots · 1 / 2 frames", ".cache/thumbnails/{key}.bin"]}
        />
        <Box
          x={660}
          y={298}
          w={276}
          h={78}
          title="AssetPackager (.ignpak)"
          lines={["Assets/ · Scripts/ · Baked/ · SPIR-V", "Zlib compression (level 6)"]}
        />

        <line x1={162} y1={264} x2={162} y2={294} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ap-arrow)" />
        <line x1={480} y1={264} x2={480} y2={294} stroke="var(--accent)" strokeWidth={1.6} markerEnd="url(#ap-accent)" />
        <line x1={798} y1={264} x2={798} y2={294} stroke="var(--border-strong)" strokeWidth={1.5} markerEnd="url(#ap-arrow)" />
      </svg>
    </DiagramFigure>
  );
}
