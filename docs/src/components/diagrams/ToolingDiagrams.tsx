import { DiagramFigure } from "../DiagramFigure";

/**
 * 1. Rust GPUI Editor <-> Flat #[repr(C)] FFI <-> Native Ignite.Engine.dll architecture.
 */
export function EditorFfiArchitectureDiagram() {
  return (
    <DiagramFigure
      title="Rust GPUI editor and native C-ABI boundary"
      minWidth={860}
      caption={
        <>
          Process and ABI architecture connecting <code>crates/ignite_editor</code> (GPUI),{" "}
          <code>crates/ignite_engine_sys</code>, and <code>Ignite.Engine.dll</code>. Hot-path polling
          uses ABI-verified <code>#[repr(C)]</code> structs while viewport rendering transfers a Win32
          NT shared texture and fence handle directly into GPUI.
        </>
      }
    >
      <svg
        viewBox="0 0 960 448"
        width="100%"
        role="img"
        aria-labelledby="effi-title effi-desc"
        style={{ display: "block", fontFamily: "var(--font-sans)" }}
      >
        <title id="effi-title">GPUI Editor and FFI Architecture</title>
        <desc id="effi-desc">
          Three-tier diagram showing the Rust GPUI editor layer communicating through the flat
          #[repr(C)] C ABI boundary with the native Ignite.Engine.dll host, command history,
          thumbnail generator, and shared GPU surface.
        </desc>
        <defs>
          <marker
            id="effi-arrow"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
          <marker
            id="effi-arrow-muted"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--ink-secondary)" />
          </marker>
        </defs>

        {/* Tier 1: Rust GPUI Editor */}
        <rect
          x="24"
          y="20"
          width="912"
          height="136"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="42" y="45" fontSize="14" fontWeight="700" fill="var(--ink)">
          Rust GPUI Editor Shell (crates/ignite_editor)
        </text>
        <text
          x="918"
          y="45"
          textAnchor="end"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          owns OS message loop
        </text>

        {/* T1 Box 1 */}
        <rect
          x="42"
          y="60"
          width="268"
          height="80"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="176" y="84" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          7 Stages &amp; Dock Tree
        </text>
        <text
          x="176"
          y="105"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          stage · dock · sidebar_dock
        </text>
        <text x="176" y="125" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Recursive splits &amp; pin/unpin flyouts
        </text>

        {/* T1 Box 2 */}
        <rect
          x="346"
          y="60"
          width="268"
          height="80"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="480" y="84" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Panels &amp; Asset Editors
        </text>
        <text x="480" y="105" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Hierarchy · Inspector · Content Browser
        </text>
        <text x="480" y="125" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          16+ asset editors · ropey Code Editor
        </text>

        {/* T1 Box 3 */}
        <rect
          x="650"
          y="60"
          width="268"
          height="80"
          rx="6"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.2"
        />
        <text x="784" y="84" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Viewports &amp; Thumb Cache
        </text>
        <text
          x="784"
          y="105"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          WindowsSharedSurface
        </text>
        <text x="784" y="125" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          AssetThumbnailCache (budget 8/frame)
        </text>

        {/* Arrows Tier 1 <-> Tier 2 */}
        <line
          x1="176"
          y1="142"
          x2="176"
          y2="188"
          stroke="var(--ink-secondary)"
          strokeWidth="1.5"
          markerEnd="url(#effi-arrow-muted)"
        />
        <line
          x1="480"
          y1="142"
          x2="480"
          y2="188"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#effi-arrow)"
          markerStart="url(#effi-arrow)"
        />
        <line
          x1="784"
          y1="188"
          x2="784"
          y2="142"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#effi-arrow)"
        />
        <text x="190" y="170" fontSize="12" fill="var(--ink-muted)">
          JSON CRUD / UI
        </text>
        <text x="494" y="170" fontSize="12" fill="var(--ink-muted)">
          #[repr(C)] + callbacks
        </text>
        <text x="798" y="170" fontSize="12" fill="var(--ink-muted)">
          NT HANDLE + fence
        </text>

        {/* Tier 2: C ABI Boundary */}
        <rect
          x="24"
          y="190"
          width="912"
          height="78"
          rx="8"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
          strokeDasharray="6 4"
        />
        <text x="42" y="216" fontSize="14" fontWeight="700" fill="var(--ink)">
          Stable C-ABI Boundary · crates/ignite_engine_sys ↔ engine_api.h
        </text>
        <text
          x="42"
          y="240"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          extern "C" IGN_API · static_assert(sizeof(...)) ↔ Rust size_of::&lt;T&gt;() tests
        </text>
        <text
          x="918"
          y="240"
          textAnchor="end"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          Ignite_Viewport_GetSharedSurfaceInfo
        </text>

        {/* Arrows Tier 2 <-> Tier 3 */}
        <line
          x1="176"
          y1="270"
          x2="176"
          y2="314"
          stroke="var(--ink-secondary)"
          strokeWidth="1.5"
          markerEnd="url(#effi-arrow-muted)"
        />
        <line
          x1="480"
          y1="270"
          x2="480"
          y2="314"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#effi-arrow)"
          markerStart="url(#effi-arrow)"
        />
        <line
          x1="784"
          y1="314"
          x2="784"
          y2="270"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#effi-arrow)"
        />
        <text x="190" y="297" fontSize="12" fill="var(--ink-muted)">
          Scene / Asset API
        </text>
        <text x="494" y="297" fontSize="12" fill="var(--ink-muted)">
          Tick / Pick / Gizmo
        </text>
        <text x="798" y="297" fontSize="12" fill="var(--ink-muted)">
          Zero-copy surface
        </text>

        {/* Tier 3: Native Engine DLL */}
        <rect
          x="24"
          y="316"
          width="912"
          height="114"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="42" y="340" fontSize="14" fontWeight="700" fill="var(--ink)">
          Native Engine Runtime (Ignite.Engine.dll)
        </text>

        {/* T3 Box 1 */}
        <rect
          x="42"
          y="352"
          width="268"
          height="66"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="176" y="376" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          CommandManager
        </text>
        <text x="176" y="398" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Scene (depth 200) + per-asset stacks
        </text>

        {/* T3 Box 2 */}
        <rect
          x="346"
          y="352"
          width="268"
          height="66"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="480" y="376" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          NativeEmbeddedApp &amp; Host
        </text>
        <text x="480" y="398" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          EditorHostLayer · HostedAssetEditor
        </text>

        {/* T3 Box 3 */}
        <rect
          x="650"
          y="352"
          width="268"
          height="66"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="784" y="376" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          GPU Renderer &amp; Thumbnails
        </text>
        <text x="784" y="398" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          NRI Vulkan/D3D12 · 3-slot readback
        </text>
      </svg>
    </DiagramFigure>
  );
}

/**
 * 2. Dual Scripting Runtime (.NET 10 C# CoreCLR + Lua 5.4 VM).
 */
export function DualScriptingRuntimeDiagram() {
  return (
    <DiagramFigure
      title="Dual gameplay scripting runtimes (.NET 10 C# and Lua 5.4)"
      minWidth={860}
      caption={
        <>
          Ignite executes compiled C# assemblies hosted through <code>MochiSharp</code> / CoreCLR
          alongside hot-reloadable Lua 5.4 scripts inside isolated environments. Both runtimes share
          the same EnTT scene, scheduler, input, physics, networking, and RmlUi game UI systems.
        </>
      }
    >
      <svg
        viewBox="0 0 960 444"
        width="100%"
        role="img"
        aria-labelledby="dscr-title dscr-desc"
        style={{ display: "block", fontFamily: "var(--font-sans)" }}
      >
        <title id="dscr-title">Dual Scripting Runtime Architecture</title>
        <desc id="dscr-desc">
          Side-by-side diagram comparing the .NET 10 C# CoreCLR scripting host and the Lua 5.4
          ScriptRuntime, both connecting downward to the shared EnTT scene, ScriptScheduler,
          networking, physics, and GameUISystem layer.
        </desc>
        <defs>
          <marker
            id="dscr-arrow"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Left Container: .NET 10 C# */}
        <rect
          x="24"
          y="20"
          width="436"
          height="274"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="42" y="46" fontSize="14.5" fontWeight="700" fill="var(--ink)">
          .NET 10 C# Runtime (CoreCLR / HostFXR)
        </text>

        <rect
          x="42"
          y="62"
          width="400"
          height="62"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="242" y="86" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Managed Project &amp; Engine API
        </text>
        <text
          x="242"
          y="108"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          Scripts/*.cs · scriptengine/Ignite/*.cs
        </text>

        <line
          x1="242"
          y1="124"
          x2="242"
          y2="146"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
        />

        <rect
          x="42"
          y="148"
          width="400"
          height="62"
          rx="6"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.2"
        />
        <text x="242" y="172" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          ScriptEngine &amp; ScriptHost
        </text>
        <text x="242" y="194" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          MochiSharp ALC hot-reload · ScriptableObject
        </text>

        <line
          x1="242"
          y1="210"
          x2="242"
          y2="226"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
        />

        <rect
          x="42"
          y="228"
          width="400"
          height="50"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text
          x="242"
          y="258"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          CoreInternalCalls · ComponentInternalCalls
        </text>

        {/* Right Container: Lua 5.4 */}
        <rect
          x="500"
          y="20"
          width="436"
          height="274"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="518" y="46" fontSize="14.5" fontWeight="700" fill="var(--ink)">
          Lua 5.4 Runtime (Embedded VM)
        </text>

        <rect
          x="518"
          y="62"
          width="400"
          height="62"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="718" y="86" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Lua Modules &amp; Type Stubs
        </text>
        <text
          x="718"
          y="108"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          Scripts/*.lua · ignite.d.lua (LuaCATS)
        </text>

        <line
          x1="718"
          y1="124"
          x2="718"
          y2="146"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
        />

        <rect
          x="518"
          y="148"
          width="400"
          height="62"
          rx="6"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.2"
        />
        <text x="718" y="172" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          LuaEngine, LuaVM &amp; ScriptRuntime
        </text>
        <text x="718" y="194" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Isolated env refs · FileWatch hot-reload
        </text>

        <line
          x1="718"
          y1="210"
          x2="718"
          y2="226"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
        />

        <rect
          x="518"
          y="228"
          width="400"
          height="50"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text
          x="718"
          y="258"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          Ignite.* · SerializeField · Ignite.UI
        </text>

        {/* Arrows Down to Shared Layer */}
        <line
          x1="242"
          y1="294"
          x2="242"
          y2="340"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
          markerStart="url(#dscr-arrow)"
        />
        <line
          x1="718"
          y1="294"
          x2="718"
          y2="340"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#dscr-arrow)"
          markerStart="url(#dscr-arrow)"
        />
        <text x="256" y="322" fontSize="12" fill="var(--ink-muted)">
          on_create / update / fixed / net
        </text>
        <text x="732" y="322" fontSize="12" fill="var(--ink-muted)">
          60 Hz fixed + collision hooks
        </text>

        {/* Bottom Shared Container */}
        <rect
          x="24"
          y="342"
          width="912"
          height="84"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="42" y="366" fontSize="14" fontWeight="700" fill="var(--ink)">
          Shared Native Engine Subsystems
        </text>
        <text
          x="480"
          y="398"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
        >
          EnTT Scene · Scheduler · Physics 3D/2D · RmlUi · Net
        </text>
      </svg>
    </DiagramFigure>
  );
}

/**
 * 3. GamePackager & AssetPackager standalone export pipeline (Windows + Android).
 */
export function GamePackagingLayoutDiagram() {
  return (
    <DiagramFigure
      title="Standalone export pipeline (Windows and Android APK)"
      minWidth={860}
      caption={
        <>
          <code>GamePackager::PackageProject()</code> gathers project files, compiled shaders, and
          optional <code>game.ignpak</code> zlib archives built by <code>AssetPackager</code> to emit
          self-contained Windows runtime folders or Android NDK/Gradle APK builds.
        </>
      }
    >
      <svg
        viewBox="0 0 960 364"
        width="100%"
        role="img"
        aria-labelledby="gpkg-title gpkg-desc"
        style={{ display: "block", fontFamily: "var(--font-sans)" }}
      >
        <title id="gpkg-title">Game Packaging and Export Layout</title>
        <desc id="gpkg-desc">
          Flowchart showing project source assets entering GamePackager and AssetPackager, branching
          to a Windows standalone executable package and an Android APK package.
        </desc>
        <defs>
          <marker
            id="gpkg-arrow"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Left: Project Inputs */}
        <rect
          x="24"
          y="46"
          width="244"
          height="272"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="146" y="76" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          Project Inputs
        </text>
        <text
          x="44"
          y="108"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • &lt;Project&gt;.ixproj / .ixreg
        </text>
        <text
          x="44"
          y="136"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • GameSettings.ign
        </text>
        <text
          x="44"
          y="164"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • Assets/ &amp; Baked/ (GI)
        </text>
        <text
          x="44"
          y="192"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • Scripts/ (.cs &amp; .lua)
        </text>
        <text
          x="44"
          y="220"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • Bin/ (compiled C# DLL)
        </text>
        <text
          x="44"
          y="248"
          fontSize="12.5"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          • resources/shaders/bin/
        </text>
        <text x="44" y="274" fontSize="12" fill="var(--ink-muted)">
          Pre-compiled *.spirv (no DXC)
        </text>

        {/* Arrow Inputs -> Packager */}
        <line
          x1="268"
          y1="182"
          x2="316"
          y2="182"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#gpkg-arrow)"
        />

        {/* Center: GamePackager + AssetPackager */}
        <rect
          x="320"
          y="64"
          width="260"
          height="236"
          rx="8"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text x="450" y="96" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          GamePackager
        </text>
        <text
          x="450"
          y="118"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          PackageProject()
        </text>

        <rect
          x="342"
          y="138"
          width="216"
          height="78"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="450" y="164" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          AssetPackager
        </text>
        <text
          x="450"
          y="185"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          game.ignpak (zlib 1–9)
        </text>
        <text x="450" y="204" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Optional Win · Always Android
        </text>

        <text x="450" y="248" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Builds missing script assemblies
        </text>
        <text x="450" y="270" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Validates output path &amp; copies deps
        </text>

        {/* Arrows Packager -> Outputs */}
        <path
          d="M 580 144 C 606 144, 608 102, 636 102"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#gpkg-arrow)"
        />
        <path
          d="M 580 220 C 606 220, 608 262, 636 262"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#gpkg-arrow)"
        />

        {/* Right Top: Windows Standalone */}
        <rect
          x="640"
          y="24"
          width="296"
          height="152"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="660" y="52" fontSize="14" fontWeight="700" fill="var(--ink)">
          Windows Standalone
        </text>
        <text
          x="660"
          y="78"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          &lt;GameName&gt;.exe (Ignite.Runtime)
        </text>
        <text
          x="660"
          y="102"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          &lt;GameName&gt;_Server.exe (optional)
        </text>
        <text
          x="660"
          y="126"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          *.dll · runtimes/ · resources/
        </text>
        <text x="660" y="152" fontSize="12" fill="var(--ink-muted)">
          Loose asset tree or game.ignpak
        </text>

        {/* Right Bottom: Android APK */}
        <rect
          x="640"
          y="196"
          width="296"
          height="148"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="660" y="224" fontSize="14" fontWeight="700" fill="var(--ink)">
          Android APK (minSdk 26 / target 35)
        </text>
        <text
          x="660"
          y="250"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          libignite_runtime.so · libSDL3.so
        </text>
        <text
          x="660"
          y="274"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          arm64-v8a &amp; x86_64 · linux-bionic
        </text>
        <text
          x="660"
          y="298"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          assets/game.ignpak · MainActivity
        </text>
        <text x="660" y="324" fontSize="12" fill="var(--ink-muted)">
          Built via NDK CMake + Ninja + Gradle
        </text>
      </svg>
    </DiagramFigure>
  );
}

/**
 * 4. Dedicated Authoritative Server, Client Prediction, & Remote Interpolation Loop.
 */
export function NetReplicationLoopDiagram() {
  return (
    <DiagramFigure
      title="Authoritative replication, client prediction, and interpolation loop"
      minWidth={860}
      caption={
        <>
          Packet flow over <code>NetProtocol</code> v3 connecting a local predicting client, the 60 Hz
          authoritative <code>Ignite.Network</code> server (port 8192), and remote clients interpolating
          buffered transform snapshots with a 100 ms render delay.
        </>
      }
    >
      <svg
        viewBox="0 0 960 416"
        width="100%"
        role="img"
        aria-labelledby="nrep-title nrep-desc"
        style={{ display: "block", fontFamily: "var(--font-sans)" }}
      >
        <title id="nrep-title">Multiplayer Replication and Prediction Loop</title>
        <desc id="nrep-desc">
          Diagram showing Local Client sending redundant InputCmd packets to the 60 Hz authoritative
          server, receiving acknowledged SnapshotMsg packets for ClientPrediction rewind and replay,
          and Remote Client smoothing entity transforms via NetworkTransformInterpolator.
        </desc>
        <defs>
          <marker
            id="nrep-arrow"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
          <marker
            id="nrep-arrow-muted"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--ink-secondary)" />
          </marker>
        </defs>

        {/* Left Box: Local Client */}
        <rect
          x="24"
          y="28"
          width="268"
          height="244"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="158" y="56" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          Local Client (Owner)
        </text>
        <text
          x="158"
          y="78"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          NetClientSystem
        </text>

        <rect
          x="42"
          y="96"
          width="232"
          height="72"
          rx="6"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.2"
        />
        <text x="158" y="120" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          ClientPrediction
        </text>
        <text x="158" y="140" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          128-state history buffer
        </text>
        <text x="158" y="158" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Rewind &amp; replay if err &gt; 0.05
        </text>

        <rect
          x="42"
          y="184"
          width="232"
          height="70"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="158" y="210" textAnchor="middle" fontSize="13" fontWeight="600" fill="var(--ink)">
          Visual Offset Decay
        </text>
        <text x="158" y="232" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          blendSpeed = 15.0 / sec
        </text>

        {/* Center Box: Authoritative Server */}
        <rect
          x="346"
          y="28"
          width="268"
          height="244"
          rx="8"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.6"
        />
        <text x="480" y="56" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          Ignite.Network Server
        </text>
        <text
          x="480"
          y="78"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          port 8192 · 60 Hz tick · 20 Hz snap
        </text>

        <rect
          x="364"
          y="96"
          width="232"
          height="72"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="480" y="120" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          NetServerSystem
        </text>
        <text x="480" y="140" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Validates owner claims
        </text>
        <text x="480" y="158" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          reject &gt;8m · snap &gt;0.5m · blend 0.5
        </text>

        <rect
          x="364"
          y="184"
          width="232"
          height="70"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="480" y="210" textAnchor="middle" fontSize="13" fontWeight="600" fill="var(--ink)">
          NetServerReplication
        </text>
        <text x="480" y="232" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          dirty NetCompFlag masks
        </text>

        {/* Right Box: Remote Client */}
        <rect
          x="668"
          y="28"
          width="268"
          height="244"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="802" y="56" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          Remote Client (Observer)
        </text>
        <text
          x="802"
          y="78"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          NetClientReplication
        </text>

        <rect
          x="686"
          y="96"
          width="232"
          height="72"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="802" y="120" textAnchor="middle" fontSize="13" fontWeight="600" fill="var(--ink)">
          Transform Interpolator
        </text>
        <text x="802" y="140" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          32-snapshot deque · delay 100 ms
        </text>
        <text x="802" y="158" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          max extrapolation 150 ms
        </text>

        <rect
          x="686"
          y="184"
          width="232"
          height="70"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="802" y="210" textAnchor="middle" fontSize="13" fontWeight="600" fill="var(--ink)">
          ComponentSync Apply
        </text>
        <text x="802" y="232" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Lights, meshes, audio, physics
        </text>

        {/* Arrows Local <-> Server */}
        <line
          x1="292"
          y1="118"
          x2="344"
          y2="118"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#nrep-arrow)"
        />
        <text x="319" y="108" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Input
        </text>
        <line
          x1="344"
          y1="158"
          x2="292"
          y2="158"
          stroke="var(--ink-secondary)"
          strokeWidth="1.6"
          markerEnd="url(#nrep-arrow-muted)"
        />
        <text x="319" y="177" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Ack
        </text>

        {/* Arrows Server -> Remote */}
        <line
          x1="614"
          y1="132"
          x2="666"
          y2="132"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#nrep-arrow)"
        />
        <text x="641" y="121" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          Snap
        </text>
        <line
          x1="614"
          y1="219"
          x2="666"
          y2="219"
          stroke="var(--ink-secondary)"
          strokeWidth="1.6"
          markerEnd="url(#nrep-arrow-muted)"
        />
        <text x="641" y="208" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Sync
        </text>

        {/* Bottom Wire Protocol Strip */}
        <rect
          x="24"
          y="308"
          width="912"
          height="84"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="42" y="336" fontSize="14" fontWeight="700" fill="var(--ink)">
          NetProtocol v3 Wire Encoding (net_protocol.hpp)
        </text>
        <text
          x="42"
          y="366"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          MsgType (1B) · Reliable: Hello/Welcome/Spawn/Despawn/Sync/Chat · Unreliable: Input(≤8)/Snapshot/Ping
        </text>
        <text
          x="918"
          y="336"
          textAnchor="end"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          Pos ±16384 @ 2048/u · Smallest-3 Quat (32b)
        </text>
      </svg>
    </DiagramFigure>
  );
}

/**
 * 5. AgentController & MCP stdio JSON-RPC 2.0 Automation Pipeline.
 */
export function McpAutomationDiagram() {
  return (
    <DiagramFigure
      title="MCP server and AgentController automation pipeline"
      minWidth={860}
      caption={
        <>
          <code>scripts/ignite_mcp_server.py</code> speaks JSON-RPC 2.0 over stdio and drives Ignite
          binaries through atomic watch-file polling (<code>--watch-command-file</code> /{" "}
          <code>--response-file</code>), batch JSON scripts (<code>--command-script</code>), and
          direct build/test subprocesses.
        </>
      }
    >
      <svg
        viewBox="0 0 960 364"
        width="100%"
        role="img"
        aria-labelledby="mcpa-title mcpa-desc"
        style={{ display: "block", fontFamily: "var(--font-sans)" }}
      >
        <title id="mcpa-title">MCP and AgentController Automation Diagram</title>
        <desc id="mcpa-desc">
          Four-column flow diagram from an AI client over stdio JSON-RPC 2.0 into
          ignite_mcp_server.py, across live watch-file, batch script, and build/test transports, to
          AgentController inside Ignite Editor, Runtime, or dedicated server.
        </desc>
        <defs>
          <marker
            id="mcpa-arrow"
            viewBox="0 0 10 10"
            refX="8.5"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 1 1 L 9 5 L 1 9 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Col 1: AI Agent */}
        <rect
          x="24"
          y="108"
          width="174"
          height="148"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="111" y="148" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          AI Agent / IDE
        </text>
        <text x="111" y="176" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          MCP Client
        </text>
        <text
          x="111"
          y="204"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          JSON-RPC 2.0
        </text>
        <text x="111" y="226" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          stdio (NDJSON / CL)
        </text>

        <line
          x1="198"
          y1="182"
          x2="236"
          y2="182"
          stroke="var(--accent)"
          strokeWidth="1.8"
          markerEnd="url(#mcpa-arrow)"
          markerStart="url(#mcpa-arrow)"
        />

        {/* Col 2: MCP Server */}
        <rect
          x="240"
          y="58"
          width="212"
          height="248"
          rx="8"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text x="346" y="88" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          ignite_mcp_server.py
        </text>
        <text x="346" y="110" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          16 tools · pure stdlib
        </text>

        <rect
          x="258"
          y="130"
          width="176"
          height="68"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="346" y="156" textAnchor="middle" fontSize="12.5" fontWeight="600" fill="var(--ink)">
          ManagedSession Pool
        </text>
        <text x="346" y="178" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          PID · logs · cmd/res
        </text>

        <rect
          x="258"
          y="214"
          width="176"
          height="68"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="346" y="240" textAnchor="middle" fontSize="12.5" fontWeight="600" fill="var(--ink)">
          Atomic JSON Write
        </text>
        <text
          x="346"
          y="262"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          tmp → os.replace()
        </text>

        {/* Arrows Col 2 -> Col 3 */}
        <path
          d="M 452 132 C 472 132, 474 84, 492 84"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#mcpa-arrow)"
        />
        <line
          x1="452"
          y1="182"
          x2="492"
          y2="182"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#mcpa-arrow)"
        />
        <path
          d="M 452 232 C 472 232, 474 280, 492 280"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#mcpa-arrow)"
        />

        {/* Col 3: 3 Channels */}
        <rect
          x="496"
          y="36"
          width="206"
          height="84"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border-strong)"
          strokeWidth="1.3"
        />
        <text x="599" y="64" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Live Watch Channel
        </text>
        <text
          x="599"
          y="85"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          --watch-command-file
        </text>
        <text
          x="599"
          y="104"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          --response-file
        </text>

        <rect
          x="496"
          y="140"
          width="206"
          height="84"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border-strong)"
          strokeWidth="1.3"
        />
        <text x="599" y="168" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Batch Script Mode
        </text>
        <text
          x="599"
          y="189"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          --command-script
        </text>
        <text
          x="599"
          y="208"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          --command-report
        </text>

        <rect
          x="496"
          y="244"
          width="206"
          height="84"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border-strong)"
          strokeWidth="1.3"
        />
        <text x="599" y="272" textAnchor="middle" fontSize="13.5" fontWeight="600" fill="var(--ink)">
          Subprocess Tools
        </text>
        <text x="599" y="294" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          MSBuild · shader sync
        </text>
        <text x="599" y="313" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Ignite.Test · Network
        </text>

        {/* Arrows Col 3 -> Col 4 */}
        <path
          d="M 702 84 C 722 84, 724 134, 740 134"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#mcpa-arrow)"
        />
        <line
          x1="702"
          y1="182"
          x2="740"
          y2="182"
          stroke="var(--accent)"
          strokeWidth="1.6"
          markerEnd="url(#mcpa-arrow)"
        />

        {/* Col 4: AgentController */}
        <rect
          x="744"
          y="64"
          width="192"
          height="236"
          rx="8"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.5"
        />
        <text x="840" y="96" textAnchor="middle" fontSize="14" fontWeight="700" fill="var(--ink)">
          AgentController
        </text>
        <text
          x="840"
          y="118"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
        >
          AgentExecutionContext
        </text>

        <rect
          x="760"
          y="138"
          width="160"
          height="68"
          rx="6"
          fill="var(--surface-raised)"
          stroke="var(--border)"
          strokeWidth="1.2"
        />
        <text x="840" y="164" textAnchor="middle" fontSize="12.5" fontWeight="600" fill="var(--ink)">
          Readiness Gate
        </text>
        <text
          x="840"
          y="186"
          textAnchor="middle"
          fontSize="12"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
        >
          IsReadyToPlay()
        </text>

        <text x="840" y="232" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          scene · project · camera
        </text>
        <text x="840" y="254" textAnchor="middle" fontSize="12" fill="var(--ink-secondary)">
          sceneRenderer · giBaker
        </text>
        <text x="840" y="276" textAnchor="middle" fontSize="12" fill="var(--ink-muted)">
          Editor / Runtime / Game
        </text>
      </svg>
    </DiagramFigure>
  );
}
