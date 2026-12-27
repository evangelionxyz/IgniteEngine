import { CodeBlock } from "../../components/CodeBlock";
import { DataTable } from "../../components/DataTable";
import { Accordion } from "../../components/Accordion";
import {
  DualScriptingRuntimeDiagram,
  EditorFfiArchitectureDiagram,
  GamePackagingLayoutDiagram,
  McpAutomationDiagram,
  NetReplicationLoopDiagram,
} from "../../components/diagrams/ToolingDiagrams";
import type { DocPageContent } from "../types";

export const TOOLING_PAGES: Record<string, DocPageContent> = {
  editor: {
    slug: "editor",
    title: "GPUI editor & FFI",
    lead: "Built in Rust with GPUI, the Ignite editor decouples authoring UI from the native C++23 runtime across a stable C-ABI boundary, with 7 workspace stages, recursive docking, GPU thumbnail caching, unified undo/redo, and zero-copy shared viewport surfaces.",
    toc: [
      { id: "architecture", label: "Process & FFI architecture" },
      { id: "stages-docking", label: "7 stages & docking layout" },
      { id: "viewports", label: "Viewport & game viewport" },
      { id: "panels", label: "Core authoring panels" },
      { id: "asset-editors", label: "Asset editors & code editor" },
      { id: "thumbnails", label: "Binary GPU thumbnail cache" },
      { id: "undo-redo", label: "Unified undo/redo" },
      { id: "ffi-structs", label: "Flat #[repr(C)] FFI structs" },
    ],
    body: (
      <>
        <p>
          Rather than embedding ImGui directly inside the engine loop for production authoring,
          Ignite runs a dedicated Rust workspace under <code>crates/</code>: <code>ignite_editor</code>{" "}
          (GPUI UI shell), <code>ignite_engine_sys</code> (raw C-ABI bindings and ABI layout tests),
          and <code>Ignite.Engine.dll</code> (hosting <code>NativeEmbeddedApp</code> and{" "}
          <code>EditorHostLayer</code>). Before calling <code>Ignite_Init</code>, the Rust host
          invokes <code>Ignite_SetHostOwnsMessageLoop(true)</code> so GPUI drives the OS event loop
          while stepping the native engine through <code>Ignite_Tick(deltaTime)</code>.
        </p>

        <h2 id="architecture">Process &amp; FFI architecture</h2>
        <EditorFfiArchitectureDiagram />
        <p>
          <code>EngineBridge</code> (<code>crates/ignite_editor/src/engine.rs</code>) mediates calls
          across two distinct lanes defined in{" "}
          <code>ignite/engine/src/ignite/api/engine_api.h</code>:
        </p>
        <ul>
          <li>
            <strong>Flat struct hot paths:</strong> Per-frame stats, 250 ms engine/worker status
            polling, camera settings, scalability sliders, SCGI parameters, GI bake progress, AI
            debug flags, and prefab isolation bypass JSON allocation completely via{" "}
            <code>#[repr(C)]</code> structs verified by matching C++ <code>static_assert</code> and
            Rust <code>size_of</code> unit tests.
          </li>
          <li>
            <strong>JSON mutation &amp; query lane:</strong> Dynamic schemas—such as generic
            component inspector read/write (<code>Ignite_Component_GetJson</code> /{" "}
            <code>SetJson</code>), undo history lists, shader enumeration, and asset importer
            inspection—serialize UTF-8 JSON payloads across borrowed engine-owned buffers.
          </li>
          <li>
            <strong>Asynchronous native callbacks:</strong> <code>IgniteLogCallback</code>,{" "}
            <code>IgniteEntitySelectedCallback</code>, and{" "}
            <code>IgniteGizmoOperationChangedCallback</code> push viewport-originated changes back
            to the Rust UI without feedback loops. Hierarchy-driven selection updates call silent{" "}
            <code>Sync*</code> functions that never re-emit callbacks.
          </li>
        </ul>

        <h2 id="stages-docking">7 stages &amp; docking layout</h2>
        <p>
          <code>crates/ignite_editor/src/ui/stage.rs</code> models a Blender-style vertical Stage
          Switcher Rail (<code>EditorStage</code>) dockable on either the left or right edge
          (<code>StageRailSide</code>). Each stage stores its own independent center dock tree and
          edge sidebar configuration in <code>EditorLayoutConfig.stage_layouts</code>:
        </p>
        <DataTable
          caption="Authoring stages (crates/ignite_editor/src/ui/stage.rs & dock.rs)"
          headers={["Stage", "Center dock", "Left / Right / Bottom sidebars", "Auto-routed asset types"]}
          rows={[
            [
              <strong>Editing</strong>,
              <code>Viewport</code>,
              "Hierarchy, ProjectHub · Inspector · ContentBrowser, Console",
              <code>Scene</code>,
            ],
            [
              <strong>Material</strong>,
              "Hosted editor tabs",
              "AssetRegistry · Inspector · ContentBrowser, Console",
              <code>Material, Material2D</code>,
            ],
            [
              <strong>VFX</strong>,
              "Hosted editor tabs",
              "AssetRegistry · Inspector · ContentBrowser, Console",
              <code>ParticleSystem</code>,
            ],
            [
              <strong>Scripting</strong>,
              <code>CodeEditor</code>,
              "AssetRegistry · Inspector · ContentBrowser, Console",
              <code>CSharpScript, LuaScript, RmlDocument, RmlStyleSheet</code>,
            ],
            [
              <strong>Animation</strong>,
              "Hosted editor tabs",
              "AssetRegistry · Inspector · AnimTimeline, ContentBrowser, Console",
              <code>SkeletalAnimation, AnimationMontage, AnimatorController, BlendSpace, Animation2D, AnimatorController2D, LocomotionController</code>,
            ],
            [
              <strong>Compositing</strong>,
              <code>Viewport</code>,
              "Hierarchy · SceneRenderer, Inspector · Console, ContentBrowser",
              "Manual toggle",
            ],
            [
              <strong>Game Export</strong>,
              <code>Export</code>,
              "AssetRegistry · Inspector · ContentBrowser, Console",
              "Manual toggle",
            ],
          ]}
        />
        <p>
          Inside every stage, panels live in a recursive <code>DockNode</code> tree
          (<code>dock.rs</code>) composed of proportional <code>Split</code> regions (horizontal or
          vertical) and leaf <code>Tabs</code> groups. Left, Right, and Bottom edges are managed by{" "}
          <code>sidebar_dock.rs</code> (<code>SidebarEdgeState</code>), supporting Visual Studio-style
          pin/unpin auto-hide flyout drawers that overlay the viewport without reflowing layout.
          Each sidebar edge can also contain its own nested <code>DockNode</code> split tree.
        </p>
        <p>
          <code>crates/ignite_editor/src/layout_persistence.rs</code> persists window geometry,
          active stage, rail side, and dock trees to <code>&lt;ProjectDir&gt;/EditorLayout.ign</code>{" "}
          (falling back to <code>%APPDATA%/IgniteEngine/DefaultEditorLayout.ign</code>), stripping
          ephemeral <code>PanelId::AssetEditor</code> tabs before saving. Auxiliary window
          visibility, camera projection/orientation, and scene-renderer debug flags persist to{" "}
          <code>&lt;ProjectDir&gt;/EditorStates.ign</code>.
        </p>

        <h2 id="viewports">Viewport &amp; game viewport</h2>
        <p>
          Both <code>ViewportPanel</code> (<code>panels/viewport.rs</code>) and{" "}
          <code>GameViewportPanel</code> (<code>panels/game_viewport.rs</code>) present native NRI
          render targets zero-copy through GPUI&apos;s <code>WindowsSharedSurface</code> using Win32
          NT texture and fence handles returned by{" "}
          <code>Ignite_Viewport_GetSharedSurfaceInfo</code> and{" "}
          <code>Ignite_GameViewport_GetSharedSurfaceInfo</code>.
        </p>
        <ul>
          <li>
            <strong>Two-phase resize protocol:</strong> Dragging a dock splitter immediately sends
            camera projection updates (<code>Ignite_ResizeCamera</code> /{" "}
            <code>Ignite_GameViewport_ResizeCamera</code>) so aspect ratio stays crisp, while
            deferring GPU render-target reallocation until mouse-up (or a 32 ms settle window for
            discrete resizes) to prevent swapchain/texture thrashing.
          </li>
          <li>
            <strong>Sub-pixel relative mouse dragging:</strong> During orbit or fly camera drags,
            <code>ViewportPanel</code> locks the OS cursor via Win32{" "}
            <code>GetCursorPos</code>/<code>SetCursorPos</code>, hides it, and feeds raw deltas
            through <code>Ignite_Input_InjectMouseDelta</code> with{" "}
            <code>SetRelativeDragActive(true)</code> so integer coordinate truncation never causes
            stutter.
          </li>
          <li>
            <strong>Gameplay input isolation:</strong> <code>GameViewportPanel</code> supports fixed
            aspect presets (<code>Free</code>, <code>16:9</code>, <code>16:10</code>,{" "}
            <code>4:3</code>, <code>21:9</code>, <code>1:1</code>) and gates gameplay input via{" "}
            <code>Ignite_Input_SetGameplayInputEnabled</code> so WASD/mouse only drive scripts when
            the Game Viewport is focused during Play or Simulate.
          </li>
        </ul>

        <h2 id="panels">Core authoring panels</h2>
        <ul>
          <li>
            <strong>Hierarchy (<code>panels/hierarchy.rs</code>):</strong> Displays scene entities
            and organizational folders with Shift/Ctrl range multi-selection powered by the shared{" "}
            <code>SelectionState&lt;T&gt;</code> helper (<code>selection.rs</code>). Drag-and-drop
            maps to atomic undoable batch operations (<code>Ignite_Scene_ReorderBatchRelativeTo</code>,{" "}
            <code>MoveToRoot</code>, <code>GroupInFolder</code>, <code>UngroupFolder</code>).
          </li>
          <li>
            <strong>Inspector (<code>panels/inspector.rs</code>):</strong> Routes contextually to
            either the selected scene entity (with generic JSON component panels from{" "}
            <code>inspector_components.rs</code> and exposed C#/Lua script fields) or the currently
            focused <code>AssetEditor</code> tab.
          </li>
          <li>
            <strong>Content Browser (<code>panels/content_browser.rs</code>):</strong> Folder
            navigation, drag-and-drop asset placement onto the viewport ({" "}
            <code>Ignite_Viewport_DropAsset</code>), asset CRUD (create, duplicate, rename, move,
            delete, reimport), and async mesh import dialogs backed by{" "}
            <code>Ignite_Importer_ImportMeshAsync</code>.
          </li>
          <li>
            <strong>Supporting panels:</strong> <code>Console</code>, <code>SceneRenderer</code>{" "}
            (scalability/AA/SCGI/GI bake controls), <code>Network</code> (connect/host/chat/lag
            simulation), <code>AssetRegistry</code>, <code>AnimTimeline</code>, <code>Export</code>,
            and <code>ProjectHub</code>.
          </li>
        </ul>

        <h2 id="asset-editors">Asset editors &amp; code editor</h2>
        <p>
          Double-clicking an asset invokes <code>Ignite_AssetEditor_Open(handle)</code>, which
          instantiates a native <code>HostedAssetEditor</code> inside <code>EditorHostLayer</code>{" "}
          (complete with its own <code>AssetSceneRenderer</code>, <code>EditorCamera</code>, and
          auxiliary shared GPU surface for 3D/widget previews) and opens a Rust{" "}
          <code>AssetEditorPanel</code> tab (<code>crates/ignite_editor/src/panels/asset_editors/mod.rs</code>).
        </p>
        <DataTable
          caption="Hosted asset editor dispatch arms (panels/asset_editors/mod.rs)"
          headers={["Category", "Asset types", "Shared live GPU preview"]}
          rows={[
            ["Materials & Textures", <code>Material, Material2D, Texture</code>, "3D sphere/mesh preview for Material; RGBA texture viewer for Texture"],
            ["Geometry & World", <code>StaticMesh, TerrainData / Terrain</code>, "3D orbit preview with wireframe & forced LOD controls"],
            ["2D Animation", <code>SpriteSheet, Animation2D, AnimatorController2D</code>, "Grid/timeline & state-graph canvases"],
            ["3D Skeletal & Anim", <code>SkeletalMesh, Skeleton, SkeletalAnimation, AnimationMontage, AnimatorController, BlendSpace</code>, "3D rig preview, blend-space canvas & dedicated AnimTimeline"],
            ["UI & Data", <code>Widget, ScriptableObject</code>, "Interactive RmlUi/widget surface with debugger toggle"],
            ["Scripts", <code>CSharpScript, LuaScript</code>, "Routes directly to the docked Rope-backed Code Editor"],
          ]}
        />
        <p>
          The embedded <code>CodeEditorPanel</code> (<code>panels/code_editor.rs</code>) uses{" "}
          <code>ropey::Rope</code> buffers rendered through GPUI&apos;s native{" "}
          <code>TextSystem</code>, <code>StyledText</code>, and <code>uniform_list</code> for
          virtualized scrolling. Saving a <code>.lua</code> file calls{" "}
          <code>Ignite_Script_ReloadLuaFile</code> and refreshes the Inspector; saving{" "}
          <code>.rml</code>/<code>.rcss</code> files triggers{" "}
          <code>Ignite_UI_TriggerHotReload</code>; and saving <code>.cs</code> files can trigger
          an optional asynchronous <code>dotnet build</code> (<code>auto_build_csharp</code>).
        </p>

        <h2 id="thumbnails">Binary GPU thumbnail cache</h2>
        <p>
          <code>ThumbnailGenerator</code> (<code>ignite/engine/src/ignite/graphics/thumbnail_generator.hpp</code>)
          avoids frame-rate spikes in large asset folders by combining a disk cache with amortized
          async GPU readbacks:
        </p>
        <ol>
          <li>
            <strong>Worker cache lookup:</strong> Requests first check{" "}
            <code>&lt;project&gt;/.cache/thumbnails/{"{key}"}.bin</code> on <code>AssetWorker</code>,
            comparing the stored <code>sourceTimestamp</code> against disk.
          </li>
          <li>
            <strong>Frame-paced GPU render:</strong> On cache miss, at most one thumbnail renders
            every <code>m_RenderIntervalFrames</code> frames (default <code>2</code>), reading back
            through a 3-slot ring (<code>kReadbackSlotCount = 3</code>) of command allocators,
            buffers, and fences.
          </li>
          <li>
            <strong>Bounded Rust UI polling:</strong> <code>AssetThumbnailCache</code>{" "}
            (<code>ui/thumbnail_cache.rs</code>) caches decoded GPUI <code>RenderImage</code>{" "}
            handles keyed by <code>AssetHandle</code> (<code>u64</code>) with a per-frame polling
            budget (default <code>8</code>) and states <code>Ready</code>, <code>Pending</code>,
            and <code>Unavailable</code>.
          </li>
        </ol>

        <h2 id="undo-redo">Unified undo/redo</h2>
        <p>
          <code>CommandManager</code> (<code>ignite/engine/src/ignite/core/command.hpp</code>)
          provides a single architecture for both the active scene history ({" "}
          <code>GetSceneHistory()</code>, default depth <code>200</code>) and isolated per-asset
          editor stacks (<code>GetOrCreateAssetHistory(assetKey)</code>). Commands derive from{" "}
          <code>ICommand</code> (<code>LambdaCommand</code>, <code>CompoundCommand</code>) and
          group multi-step edits atomically via RAII <code>ScopedCommandTransaction</code>. Each
          <code>CommandHistory</code> tracks <code>m_CurrentRevision</code> vs.{" "}
          <code>m_SavedRevision</code> to power dirty indicators and reports estimated heap memory
          usage directly in the asset editor toolbar.
        </p>
        <p>
          Every scene mutation (entity creation, deletion, batch duplicate, reparent, folder
          grouping, and gizmo transforms) records snapshots on the scene stack; pressing{" "}
          <code>Ctrl+Z</code> / <code>Ctrl+Y</code> while an asset editor tab is focused routes to
          that asset&apos;s own stack via <code>Ignite_AssetEditor_Undo</code> / <code>Redo</code>.
        </p>

        <h2 id="ffi-structs">Flat #[repr(C)] FFI structs</h2>
        <p>
          Run <code>cargo test -p ignite_engine_sys</code> to verify byte sizes, alignments, and
          field offsets against the C++ <code>static_assert</code> checks in{" "}
          <code>engine_api.h</code>:
        </p>
        <DataTable
          caption="ABI-verified C/Rust structs (engine_api.h / crates/ignite_engine_sys/src/lib.rs)"
          headers={["Struct", "Size", "Alignment", "Purpose"]}
          numericCols={[1, 2]}
          rows={[
            [<code>IgniteAppConfig</code>, "32 B", "8 B", "Window handle (or null offscreen), dimensions, API selector (0=VK, 1=D3D12)."],
            [<code>IgniteSharedSurfaceInfo</code>, "48 B", "8 B", "Win32 NT shared texture & fence handles, fenceValue, generation, DXGI format."],
            [<code>IgniteAssetRegistryEntry</code>, "24 B", "8 B", "Asset handle, AssetType enum (0..37), loaded flag, and path length."],
            [<code>IgniteCameraState</code>, "56 B", "4 B", "Editor camera transform, yaw/pitch, FOV, clip planes, ortho size, focus target."],
            [<code>IgniteCameraSettings</code>, "64 B", "4 B", "Navigation mode, view preset, fly/focus speed, damping, snap, and inertia."],
            [<code>IgniteRenderSettings</code>, "136 B", "4 B", "Scalability tiers, AA, AO, SSR, bloom, render scale, and debug toggles."],
            [<code>IgniteSCGISettings</code>, "48 B", "4 B", "5D patch SCGI bounces, backend, cascades, rays/patch, and read-only HW flags."],
            [<code>IgniteGpuPassTiming</code>, "72 B", "8 B", "64-byte UTF-8 pass name and GPU duration in milliseconds (double)."],
            [<code>IgniteRenderStats</code>, "1232 B", "8 B", "Total GPU ms, draw calls, geometry/2D counts, memory bytes, and 16 pass timings."],
            [<code>IgniteEngineStatus</code>, "148 B", "4 B", "Asset worker completed/total jobs, progress, loading flag, 128-byte status string."],
            [<code>IgniteGIStatus</code>, "20 B", "4 B", "Reflection probe counts, bake progress, hasVolume/outOfDate/isBaking flags."],
            [<code>IgnitePrefabIsolation</code>, "132 B", "4 B", "Active flag and 128-byte isolated prefab name."],
            [<code>IgniteAIDebugFlags</code>, "8 B", "1 B", "NavMesh, crowd velocities, BT labels, perception cones, IK, and ragdoll toggles."],
          ]}
        />
      </>
    ),
  },

  scripting: {
    slug: "scripting",
    title: "Scripting & packaging",
    lead: "Ignite supports a dual gameplay scripting model—compiled .NET 10 C# via CoreCLR/HostFXR and hot-reloadable Lua 5.4—plus RmlUi/Widget UI bindings and standalone Windows and Android APK packaging.",
    toc: [
      { id: "dual-model", label: "Dual scripting architecture" },
      { id: "csharp", label: ".NET 10 C# runtime & API" },
      { id: "scheduler", label: "ScriptScheduler & ScriptableObjects" },
      { id: "lua", label: "Lua 5.4 VM, decorators & hot-reload" },
      { id: "ui-bindings", label: "Game UI & Widget bindings" },
      { id: "packaging", label: "GamePackager & .ignpak archives" },
      { id: "android", label: "Android platform target" },
    ],
    body: (
      <>
        <p>
          All gameplay scripts live under <code>{"{project_directory}"}/Scripts/</code>. Choose C#
          for strongly typed, compiled game systems, data assets, and Visual Studio debugging, or
          Lua 5.4 for rapid iteration with zero compile step and instant save-time hot-reload. Both
          runtimes can run side-by-side inside the same scene.
        </p>

        <h2 id="dual-model">Dual scripting architecture</h2>
        <DualScriptingRuntimeDiagram />

        <h2 id="csharp">.NET 10 C# runtime &amp; API</h2>
        <p>
          <code>ScriptEngine</code> (<code>ignite/engine/src/ignite/scripting/script_engine.hpp</code>)
          owns the lifecycle of the managed runtime, delegating CoreCLR/HostFXR hosting to{" "}
          <code>ScriptHost</code> (<code>script_host.hpp</code>) built atop{" "}
          <code>MochiSharp</code> (<code>mochi::HostInstance</code> and collectible{" "}
          <code>mochi::AssemblyLoadContext</code>).
        </p>
        <ul>
          <li>
            <strong>Hot-reloadable assemblies:</strong> <code>ScriptEngine</code> watches the
            compiled project DLL via <code>FileWatch</code>. Before unloading the active{" "}
            <code>AssemblyLoadContext</code>, it captures serialized field values (including{" "}
            <code>List&lt;Entity&gt;</code> ID lists via <code>GetEntityListFieldIds</code>), resets
            the load context, loads the new assembly, and restores field state seamlessly.
          </li>
          <li>
            <strong>Supported field reflection:</strong> <code>ScriptFieldType</code> marshals
            primitives (<code>bool</code>, <code>char</code>, integers, <code>float</code>,{" "}
            <code>double</code>, <code>string</code>), math types (<code>Vec2</code>–
            <code>Vec4</code>, <code>Quat</code>, <code>Color</code>), <code>Enum</code>,{" "}
            <code>Asset</code>, <code>Entity</code>, and matching <code>List&lt;T&gt;</code>{" "}
            collections to the Inspector and scene serializer.
          </li>
          <li>
            <strong>C# attributes (<code>scriptengine/Ignite/Core/Attributes.cs</code>):</strong>{" "}
            <code>[SerializeField]</code> persists private fields to disk;{" "}
            <code>[UISlider(min, max)]</code> renders range sliders in the Inspector;{" "}
            <code>[CreateAssetMenu(FileName = ..., MenuName = ...)]</code> registers custom{" "}
            <code>ScriptableObject</code> creation entries in the Content Browser.
          </li>
          <li>
            <strong>Managed API layout (<code>scriptengine/Ignite/</code>):</strong> Organized into{" "}
            <code>Core/</code> (<code>Entity</code>, <code>ScriptableObject</code>,{" "}
            <code>Widget</code>, <code>Input</code>, <code>Physics</code>, <code>Physics2D</code>,{" "}
            <code>Net</code>, <code>Debug</code>), <code>Core/Component/</code> (transforms, lights,
            cameras, sprites, meshes, audio, animator, particles, 2D/3D physics,{" "}
            <code>NetworkIdentityComponent</code>, <code>WidgetComponent</code>),{" "}
            <code>Math/</code>, <code>Asset/</code>, <code>Scene/</code>, and <code>Widget/</code>{" "}
            (<code>WidgetButton</code>, <code>WidgetImage</code>, <code>WidgetLabel</code>,{" "}
            <code>WidgetPanel</code>).
          </li>
          <li>
            <strong>Native bridge:</strong> <code>CoreInternalCalls</code>,{" "}
            <code>ComponentInternalCalls</code>, and <code>ScriptReflectionBridge</code> connect
            managed methods to <code>core_script_glue.cpp</code> and{" "}
            <code>component_script_glue.cpp</code>.
          </li>
        </ul>

        <h2 id="scheduler">ScriptScheduler &amp; ScriptableObjects</h2>
        <p>
          <code>ScriptScheduler</code> (<code>ignite/engine/src/ignite/scripting/script_scheduler.hpp</code>)
          provides thread-safe delayed tasks and yieldable step coroutines scoped to optional owner
          entity UUIDs (automatically cleaned up with <code>CancelAllForEntity</code>):
        </p>
        <ul>
          <li><code>ScheduleAfter(delaySeconds, callback, ownerEntityUUID)</code> — one-shot timer.</li>
          <li><code>ScheduleEvery(intervalSeconds, callback, maxRepeats, ownerEntityUUID)</code> — repeating timer (<code>0</code> = infinite).</li>
          <li><code>ScheduleNextFrame(callback, ownerEntityUUID)</code> — deferred next-frame callback.</li>
          <li><code>ScheduleCoroutine(stepFn, ownerEntityUUID)</code> — returning <code>&gt;= 0</code> waits that many seconds (<code>0</code> = next frame); returning <code>&lt; 0</code> completes and removes the task.</li>
        </ul>
        <p>
          <code>ScriptableObject</code> (<code>scriptable_object.hpp</code>) derives from{" "}
          <code>Asset</code> (<code>AssetType::ScriptableObject</code>) and stores a fully qualified
          C# class name plus a map of <code>ScriptInstanceField</code> values, allowing designers to
          author reusable configuration assets outside any single scene.
        </p>

        <h2 id="lua">Lua 5.4 VM, decorators &amp; hot-reload</h2>
        <p>
          <code>LuaEngine</code> (<code>ignite/engine/src/ignite/scripting/lua/lua_engine.hpp</code>)
          registers the embedded Lua 5.4 subsystem, while each scene owns a{" "}
          <code>ignite::lua::ScriptRuntime</code> (<code>lua_script_runtime.hpp</code>) wrapping a{" "}
          <code>LuaVM</code>. The VM supports <code>LuaLibraryMode::Full</code> and{" "}
          <code>LuaLibraryMode::Sandboxed</code>, protects stack discipline with RAII{" "}
          <code>LuaStackGuard</code>, and gives every entity script its own isolated environment
          table (<code>CreateIsolatedEnvironment</code>) so globals never collide across scripts.
        </p>
        <p>
          Each script returns a table containing lifecycle hooks (<code>on_create</code>,{" "}
          <code>on_update</code>, <code>on_fixed_update</code> at 60 Hz, collision callbacks,{" "}
          <code>on_destroy</code>, and network callbacks) plus Inspector-decorated fields:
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
        <p>
          <code>ScriptRuntime</code> watches loaded <code>.lua</code> paths via{" "}
          <code>FileWatchToken</code> and queues changes into <code>m_PendingReloads</code>; saving
          in either the GPUI Code Editor or an external IDE calls{" "}
          <code>ProcessPendingReloads()</code> cleanly on the game thread while preserving serialized
          field overrides.
        </p>
        <p>
          API IntelliSense types live in <code>ignite/editor/resources/lua/ignite.d.lua</code>{" "}
          (LuaCATS annotations). Whenever bindings in{" "}
          <code>ignite/engine/src/ignite/scripting/lua/lua.cpp</code> change, verify there is zero
          drift with:
        </p>
        <CodeBlock
          label="Verify LuaCATS stub synchronization"
          language="powershell"
          code={`python D:\\Dev\\IgniteEngine\\scripts\\gen_lua_stubs.py --check`}
        />

        <h2 id="ui-bindings">Game UI &amp; Widget bindings</h2>
        <p>
          In-game interfaces use RmlUi documents (<code>.rml</code> / <code>.rcss</code>) managed by{" "}
          <code>GameUISystem</code>. Lua scripts control the UI layer directly via{" "}
          <code>Ignite.UI</code> registered in{" "}
          <code>ignite/engine/src/ignite/scripting/lua/lua_bindings_ui.cpp</code>:
        </p>
        <ul>
          <li><code>Ignite.UI.IsMouseOverUI()</code> &amp; <code>GetHoveredElement()</code> — block world clicks when hovering HUD controls.</li>
          <li><code>SetDebuggerVisible(bool)</code>, <code>IsDebuggerVisible()</code>, <code>ToggleDebugger()</code> — toggle the live RmlUi element debugger.</li>
          <li><code>TriggerHotReload()</code> &amp; <code>SetHotReloadEnabled(bool)</code> — force or toggle <code>.rml</code>/<code>.rcss</code> hot reloading.</li>
        </ul>
        <p>
          On the C# side, entities with <code>WidgetComponent</code> interact with{" "}
          <code>Ignite.Widget</code>, <code>WidgetButton</code>, <code>WidgetImage</code>,{" "}
          <code>WidgetLabel</code>, and <code>WidgetPanel</code>.
        </p>

        <h2 id="packaging">GamePackager &amp; .ignpak archives</h2>
        <GamePackagingLayoutDiagram />
        <p>
          <code>GamePackager::PackageProject()</code> (<code>ignite/engine/src/ignite/project/game_packager.hpp</code>)
          can be triggered from the editor&apos;s <strong>Game Export</strong> stage,{" "}
          <strong>File → Package Game…</strong>, the <code>package_game</code> automation command,
          or the <code>ignite_package_game</code> MCP tool.
        </p>
        <p>
          For Windows exports, it renames <code>Ignite.Runtime.exe</code> to{" "}
          <code>&lt;GameName&gt;.exe</code> (and optionally copies{" "}
          <code>&lt;GameName&gt;_Server.exe</code> when <code>includeDedicatedServer = true</code>),
          bundles engine DLLs, <code>runtimes/</code>, <code>resources/shaders/bin/*.spirv</code>,{" "}
          <code>.ixproj</code>, <code>.ixreg</code>, and <code>GameSettings.ign</code>. When{" "}
          <code>RuntimeApp</code> (<code>ignite/runtime/src/runtime_app.cpp</code>) launches, it
          auto-discovers the <code>.ixproj</code> in its executable directory. Setting{" "}
          <code>packAssets = true</code> (optional on Windows, always forced on Android) invokes{" "}
          <code>AssetPackager::BuildPack()</code> (<code>asset_packager.hpp</code>) to compress
          project assets, scripts, GI bakes, and pre-compiled SPIR-V shaders (omitting{" "}
          <code>.hlsl</code>/<code>.hlsli</code> sources by default) into a single zlib-compressed{" "}
          <code>game.ignpak</code> archive (level <code>1..9</code>, default <code>6</code>).
        </p>

        <h2 id="android">Android platform target</h2>
        <p>
          <code>ignite/android/CMakeLists.txt</code> cross-compiles the Vulkan/NRI runtime into{" "}
          <code>libignite_runtime.so</code> for <code>arm64-v8a</code> and <code>x86_64</code>{" "}
          using the Android NDK, CMake, Ninja, and Gradle (defaults: <code>minSdk = 26</code>,{" "}
          <code>targetSdk = 35</code>, <code>compileSdk = 36</code>).
        </p>
        <Accordion
          heading="Android runtime & toolchain details"
          items={[
            {
              id: "android-activity",
              title: "MainActivity & CoreCLR environment setup",
              meta: "MainActivity.java",
              content: (
                <p>
                  <code>ignite/android/template/app/src/main/java/com/ignite/runtime/MainActivity.java</code>{" "}
                  extends <code>SDLActivity</code>. Before <code>SDL_main</code> runs, it sets{" "}
                  <code>IGNITE_NATIVE_LIB_DIR</code>, <code>DOTNET_EnableWriteXorExecute=0</code>,
                  and <code>DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1</code> so bundled self-contained{" "}
                  <code>linux-bionic</code> CoreCLR initializes cleanly alongside optional FMOD
                  Java audio initialization.
                </p>
              ),
            },
            {
              id: "android-deps",
              title: "Bundled native libraries in ignite/android/CMakeLists.txt",
              meta: "C++23 / Vulkan",
              content: (
                <p>
                  Cross-compiled directly from vendored sources with zero network fetches:{" "}
                  <code>SDL3</code> (shared), <code>NRI</code> (static Vulkan + NONE backends with{" "}
                  <code>VK_USE_PLATFORM_ANDROID_KHR</code>), <code>Jolt Physics</code>,{" "}
                  <code>Box2D</code>, <code>Lua 5.4</code>, <code>zlib</code>,{" "}
                  <code>yaml-cpp</code>, <code>ImGui</code>, <code>stb</code>,{" "}
                  <code>TinyGLTF</code>, and <code>FreeType</code>/<code>MSDF-Atlas-Gen</code>.
                </p>
              ),
            },
            {
              id: "android-discovery",
              title: "Automatic toolchain discovery",
              meta: "AndroidToolchainPaths",
              content: (
                <p>
                  <code>GamePackager::DiscoverAndroidToolchain()</code> inspects{" "}
                  <code>ANDROID_HOME</code>, <code>JAVA_HOME</code>, and <code>GRADLE_HOME</code>{" "}
                  (plus fallback devkit paths) to locate the SDK, latest NDK, CMake, Ninja, JDK,
                  Gradle, <code>adb</code>, and <code>dotnet</code> binaries automatically.
                </p>
              ),
            },
          ]}
        />
      </>
    ),
  },

  networking: {
    slug: "networking",
    title: "Multiplayer networking",
    lead: "Ignite provides an authoritative dedicated server (Ignite.Network), a compact binary NetProtocol v3 wire format, bitmasked component replication, client-side prediction with rewind/replay reconciliation, and snapshot interpolation for remote entities.",
    toc: [
      { id: "loop-overview", label: "Authoritative replication loop" },
      { id: "dedicated-server", label: "Dedicated server (Ignite.Network)" },
      { id: "wire-protocol", label: "NetProtocol v3 & quantization" },
      { id: "identity-masks", label: "NetworkIdentity & component masks" },
      { id: "prediction", label: "Client prediction & reconciliation" },
      { id: "interpolation", label: "Remote entity interpolation" },
    ],
    body: (
      <>
        <p>
          Networking runs inside <code>NetworkManager</code>{" "}
          (<code>ignite/engine/src/ignite/net/network_manager.hpp</code>), a core engine{" "}
          <code>Subsystem</code> that orchestrates both client and server stacks on the game thread
          while marshaling socket IO through <code>PumpEvents()</code>. It supports dedicated
          headless servers, listen/host servers, and runtime clients connecting over IP/port.
        </p>

        <h2 id="loop-overview">Authoritative replication loop</h2>
        <NetReplicationLoopDiagram />

        <h2 id="dedicated-server">Dedicated server (Ignite.Network)</h2>
        <p>
          <code>ServerApp</code> (<code>ignite/net/src/ignite/app.hpp</code>) loads the project
          (auto-discovering a packaged <code>.ixproj</code> in its working or executable directory
          when <code>--project</code> is omitted), applies <code>ServerSettings</code> defaults,
          loads the scene, and ticks <code>NetServerSystem</code> on a fixed 60 Hz cadence:
        </p>
        <CodeBlock
          label="Launch dedicated server & connect runtime client"
          language="powershell"
          code={`# Start authoritative 60 Hz server on port 8192 (20 Hz snapshots)
.\\Ignite.Network.exe --port 8192 --project MyGame.ixproj --scene Main.ixscene --tickrate 60 --snapshotrate 20

# Connect standalone runtime client
.\\Ignite.Runtime.exe --project MyGame.ixproj --connect 127.0.0.1:8192`}
        />
        <DataTable
          caption="NetServerSystem::Config defaults (ignite/engine/src/ignite/net/net_server_system.hpp)"
          headers={["Parameter", "Default", "Behavior"]}
          numericCols={[1]}
          rows={[
            [<code>port</code>, "8192", "UDP listen port for incoming client connections."],
            [<code>tickRate</code>, "60 Hz", "Fixed simulation & event-pump cadence."],
            [<code>snapshotRate</code>, "20 Hz", "Broadcast cadence for unreliable transform snapshots."],
            [<code>maxClients</code>, "32", "Maximum simultaneous handshaked clients."],
            [<code>handshakeTimeoutSec</code>, "5.0 s", "Disconnects sockets that fail to complete Hello/Welcome."],
            [<code>chatMinIntervalSec</code>, "0.25 s", "Per-client rate limit for reliable Chat messages."],
            [<code>ownerTeleportThreshold</code>, "8.0 m", "Owner-claimed positions further than this are rejected."],
            [<code>ownerSnapThreshold</code>, "0.5 m", "Errors above this snap server position fully to claim."],
            [<code>ownerBlend</code>, "0.5", "Per-tick blend factor for minor owner position drift."],
          ]}
        />
        <p>
          For QA and local testing, <code>NetworkManager::SetSimulationSettings(lagMs, lossPercent)</code>{" "}
          exposes synthetic latency and packet loss directly in the editor&apos;s Network panel and
          through <code>Ignite_Network_SetSimulation</code>.
        </p>

        <h2 id="wire-protocol">NetProtocol v3 &amp; quantization</h2>
        <p>
          <code>ignite/engine/src/ignite/net/net_protocol.hpp</code> defines{" "}
          <code>PROTOCOL_VERSION = 3</code> with a 1-byte <code>MsgType</code> header and compact
          quantization helpers:
        </p>
        <ul>
          <li>
            <strong>Fixed-point positions:</strong> <code>QuantizePos</code> clamps coordinates to{" "}
            <code>±16384.0</code> and scales by <code>2048.0</code> into <code>int32_t</code>{" "}
            (~0.0005 unit precision).
          </li>
          <li>
            <strong>Smallest-three quaternions:</strong> <code>QuantizeQuat</code> packs the 2-bit
            index of the largest component plus three 10-bit normalized signed components into a
            single 32-bit <code>uint32_t</code>.
          </li>
          <li>
            <strong>Redundant unreliable inputs:</strong> Each <code>InputMsg</code> carries up to{" "}
            <code>MAX_INPUTS_PER_PACKET = 8</code> recent <code>InputCmd</code> records (quantized
            <code>int8_t</code> move vector, <code>yaw</code>, <code>buttons</code> bitmask, and
            optional owner-claimed position/velocity) so single dropped packets do not stall motion.
          </li>
        </ul>
        <DataTable
          caption="NetProtocol v3 message types (net_protocol.hpp)"
          headers={["MsgType", "Direction", "Reliability", "Payload"]}
          rows={[
            [<code>Hello</code>, "C → S", "Reliable", "Protocol version (v3) and player name (max 32 chars)."],
            [<code>Welcome</code>, "S → C", "Reliable", "Assigned clientId, serverTick, tickRate, snapshotRate."],
            [<code>Reject</code>, "S → C", "Reliable", "Rejection reason string (version mismatch, server full, kick)."],
            [<code>Spawn</code>, "S → C", "Reliable", "netId, ownerClient, prefab name, quantized pos/rot."],
            [<code>Despawn</code>, "S → C", "Reliable", "netId of removed entity."],
            [<code>Input</code>, "C → S", "Unreliable", "Up to 8 redundant InputCmd frames (oldest first)."],
            [<code>Snapshot</code>, "S → C", "Unreliable", "EntityState array (max 4096) + last accepted input seq."],
            [<code>Ping / Pong</code>, "Both", "Unreliable", "RTT keep-alive probe."],
            [<code>Chat</code>, "Both", "Reliable", "Rate-limited chat message broadcast."],
            [<code>ComponentSync</code>, "S → C", "Reliable", "Dirty component state sync masked by NetCompFlag."],
          ]}
        />

        <h2 id="identity-masks">NetworkIdentity &amp; component masks</h2>
        <p>
          Attach <code>NetworkIdentityComponent</code>{" "}
          (<code>ignite/engine/src/ignite/scene/component.hpp</code>) to every replicated entity.
          Key fields are <code>netId</code> (assigned by <code>NetServerReplication</code> starting
          at <code>1000</code>), <code>ownerClient</code> (<code>0</code> = server-owned),{" "}
          <code>isLocalPlayer</code>, <code>replicate</code>, <code>prefab</code>,{" "}
          <code>syncComponentsMask</code>, and <code>dirtyComponentsMask</code>. Call{" "}
          <code>MarkDirty(flags)</code> whenever gameplay mutates replicated state.
        </p>
        <p>
          <code>NetCompFlag</code> bitmasks control exactly which components replicate:
        </p>
        <ul>
          <li><code>NetComp_Transform</code> (<code>1 &lt;&lt; 0</code>) · <code>NetComp_PointLight</code> (<code>1 &lt;&lt; 1</code>) · <code>NetComp_DirectionalLight</code> (<code>1 &lt;&lt; 2</code>) · <code>NetComp_SpotLight</code> (<code>1 &lt;&lt; 3</code>)</li>
          <li><code>NetComp_Sprite2D</code> (<code>1 &lt;&lt; 4</code>) · <code>NetComp_Circle2D</code> (<code>1 &lt;&lt; 5</code>) · <code>NetComp_Text</code> (<code>1 &lt;&lt; 6</code>) · <code>NetComp_StaticMesh</code> (<code>1 &lt;&lt; 7</code>)</li>
          <li><code>NetComp_AudioSource</code> (<code>1 &lt;&lt; 8</code>) · <code>NetComp_Rigidbody</code> (<code>1 &lt;&lt; 9</code>) · <code>NetComp_Camera</code> (<code>1 &lt;&lt; 10</code>) · <code>NetComp_CharacterController</code> (<code>1 &lt;&lt; 11</code>)</li>
        </ul>
        <p>
          Both C# (<code>ScriptEngine::InvokeNetworkEvent</code> / <code>InvokeNetworkInput</code>)
          and Lua (<code>ScriptRuntime::InvokeNetworkEvent</code> / <code>InvokeNetworkInput</code>)
          receive connection events and owner inputs directly from the network manager.
        </p>

        <h2 id="prediction">Client prediction &amp; reconciliation</h2>
        <p>
          <code>ClientPrediction</code> (<code>ignite/engine/src/ignite/net/net_prediction.hpp</code>)
          keeps the local player responsive under network latency:
        </p>
        <ol>
          <li>
            <strong>Record predicted state:</strong> After each local simulation step,{" "}
            <code>Record(seq, tick, pos, rot, cmd)</code> pushes the frame into a bounded deque (
            <code>kMaxHistory = 128</code>).
          </li>
          <li>
            <strong>Reconcile on Snapshot:</strong> When an authoritative snapshot acknowledges{" "}
            <code>ackedSeq</code>, <code>Reconcile()</code> compares the stored prediction against{" "}
            <code>serverPos</code>. If error exceeds <code>m_ErrorThreshold</code> (default{" "}
            <code>0.05</code>), it rewinds to the server state, replays every unacknowledged{" "}
            <code>InputCmd</code> using <code>SimulationFn</code>, and stores the delta in{" "}
            <code>m_VisualOffset</code>.
          </li>
          <li>
            <strong>Smooth error decay:</strong> Each render frame,{" "}
            <code>UpdateVisualOffset(dt, 15.0f)</code> decays the visual offset smoothly to zero
            so minor corrections never pop the camera or avatar. Persistent hard errors above{" "}
            <code>5.0 m</code> held for <code>0.75 s</code> force a snap inside{" "}
            <code>NetClientReplication</code>.
          </li>
        </ol>

        <h2 id="interpolation">Remote entity interpolation</h2>
        <p>
          Non-owned remote entities are smoothed by <code>NetworkTransformInterpolator</code>{" "}
          (<code>ignite/engine/src/ignite/net/net_interpolator.hpp</code>), which buffers up to{" "}
          <code>32</code> timestamped snapshots (dropping duplicates/out-of-order entries) and
          evaluates at <code>renderTime = currentTime - 0.1 s</code>:
        </p>
        <ul>
          <li>
            <strong>Between two snapshots:</strong> Linearly interpolates position and scale and
            performs shortest-path quaternion <code>slerp</code> (flipping <code>q1</code> when{" "}
            <code>dot(s0, q1) &lt; 0</code>).
          </li>
          <li>
            <strong>Brief packet gap:</strong> Extrapolates linearly along the last velocity vector
            up to <code>m_MaxExtrapolation = 0.15 s</code> before clamping cleanly to the latest
            authoritative sample.
          </li>
        </ul>
      </>
    ),
  },

  automation: {
    slug: "automation",
    title: "Agent control & MCP",
    lead: "Automate Ignite.Editor, Ignite.Runtime, packaged standalone games, and Ignite.Network reproducibly through AgentController CLI scripts or the pure-Python JSON-RPC 2.0 MCP server.",
    toc: [
      { id: "mcp-pipeline", label: "Automation architecture" },
      { id: "cli-flags", label: "CLI flags & batch scripts" },
      { id: "mcp-tools", label: "MCP server tool catalog" },
      { id: "watch-protocol", label: "Atomic watch-file protocol" },
      { id: "readiness-gi", label: "Readiness gate & GI diagnostics" },
    ],
    body: (
      <>
        <p>
          <code>AgentController</code> (<code>ignite/engine/src/ignite/core/agent_controller.hpp</code>)
          runs inside the engine runtime and executes JSON commands against an{" "}
          <code>AgentExecutionContext</code> containing pointers to the active <code>scene</code>,{" "}
          <code>project</code>, <code>sceneRenderer</code>, <code>giBaker</code>, and{" "}
          <code>camera</code>, plus lifecycle callbacks (<code>onSceneReplaced</code>,{" "}
          <code>onPlay</code>, <code>onStop</code>, <code>onSimulate</code>).
        </p>

        <h2 id="mcp-pipeline">Automation architecture</h2>
        <McpAutomationDiagram />

        <h2 id="cli-flags">CLI flags &amp; batch scripts</h2>
        <p>
          Pass <code>AgentController</code> flags alongside runtime presentation flags (parsed in{" "}
          <code>runtime_app.cpp</code>) to execute deterministic CI checks, captures, or packaging
          jobs without manual interaction:
        </p>
        <DataTable
          caption="AgentController & presentation CLI flags (agent_controller.cpp / runtime_app.cpp)"
          headers={["Flag", "Value", "Purpose"]}
          rows={[
            [<code>--command-script</code>, "path", "Load a JSON command array and execute sequentially."],
            [<code>--command-report</code>, "path", "Write structured JSON execution results on completion."],
            [<code>--quit-after-script</code>, "flag", "Exit the process automatically once the script finishes."],
            [<code>--watch-command-file</code>, "path", "Poll an atomic JSON command file for live control."],
            [<code>--response-file</code>, "path", "Write correlated JSON replies matching request_id."],
            [<code>--windowed</code>, "flag", "Launch non-maximized desktop window."],
            [<code>--offscreen</code>, "flag", "Render offscreen without presenting a desktop swapchain."],
            [<code>--headless / --nogui</code>, "flag", "Disable GUI chrome and enable offscreen rendering."],
          ]}
        />
        <CodeBlock
          label="PowerShell — run batch command script & emit JSON report"
          language="powershell"
          code={`D:\\Dev\\IgniteEngine\\bin\\Debug\\Ignite.Editor.exe \`
  --project="D:\\Path\\To\\Project.ixproj" \`
  --windowed \`
  --command-script "D:\\Path\\To\\commands.json" \`
  --command-report "D:\\Path\\To\\report.json" \`
  --quit-after-script`}
        />
        <CodeBlock
          label="commands.json — entity creation, play verification, and screenshot"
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

        <h2 id="mcp-tools">MCP server tool catalog</h2>
        <p>
          Launch <code>python scripts/ignite_mcp_server.py</code> (zero third-party Python
          dependencies) for interactive JSON-RPC 2.0 stdio automation. It supports both
          newline-delimited JSON-RPC (MCP 2024-11-05+) and <code>Content-Length</code> framing. Run{" "}
          <code>python scripts/ignite_mcp_server.py --self-test</code> to verify initialization and
          tool registration.
        </p>
        <DataTable
          caption="All 16 tools exposed by scripts/ignite_mcp_server.py"
          headers={["Category", "MCP Tool", "Description"]}
          rows={[
            ["Build & Test", <code>ignite_build_solution</code>, "Build IGN.slnx via MSBuild/vswhere and optionally sync shaders."],
            ["Build & Test", <code>ignite_sync_shaders</code>, "Copy modified HLSL/HLSLI files to bin/<config>/resources/shaders/."],
            ["Build & Test", <code>ignite_run_tests</code>, "Sync shaders and run Ignite.Test.exe with optional --gtest_filter."],
            ["Live Sessions", <code>ignite_launch_app</code>, "Start Editor, Runtime, or packaged exe with watch-file MCP control."],
            ["Live Sessions", <code>ignite_send_command</code>, "Send live AgentController JSON command (create_entity, run_lua, physics_raycast, etc.)."],
            ["Live Sessions", <code>ignite_stop_app</code>, "Gracefully quit and stop any managed session."],
            ["Live Sessions", <code>ignite_run_command_script</code>, "Execute a batch --command-script and return the parsed report."],
            ["Live Sessions", <code>ignite_list_sessions</code>, "List active and exited sessions with PID, logs, and uptime."],
            ["Packaging & Net", <code>ignite_package_game</code>, "Export standalone Windows game via live session or headless runtime."],
            ["Packaging & Net", <code>ignite_start_server</code>, "Start headless Ignite.Network.exe with port, tick rate, and scene."],
            ["GI & Timings", <code>ignite_bake_gi</code>, "Start a time-sliced irradiance-volume GI bake."],
            ["GI & Timings", <code>ignite_bake_reflection_probes</code>, "Bake all reflection probes in the active scene."],
            ["GI & Timings", <code>ignite_clear_baked_gi</code>, "Clear baked GI volume and reflection probe references."],
            ["GI & Timings", <code>ignite_get_gi_status</code>, "Poll active GI bake progress and completion status."],
            ["GI & Timings", <code>ignite_set_gi_debug_mode</code>, "Set GI debug view (0 = color, 9..12 = diffuse/spec/AO/probe weights)."],
            ["GI & Timings", <code>ignite_get_gpu_timings</code>, "Read latest SceneRenderer GPU timestamp zones in milliseconds."],
          ]}
        />

        <h2 id="watch-protocol">Atomic watch-file protocol</h2>
        <p>
          To prevent partial-read JSON corruption on Windows, <code>ignite_mcp_server.py</code>{" "}
          writes every live command to a unique <code>.tmp</code> sibling file and swaps it into
          place with <code>os.replace()</code> (retrying up to 8 times on transient{" "}
          <code>PermissionError</code>). It also enforces a minimum <code>20 ms</code> gap between
          writes so NTFS file modification timestamps strictly advance. Each request embeds a unique{" "}
          <code>request_id</code> UUID and polls <code>res_file</code> until a matching{" "}
          <code>request_id</code> appears or <code>timeout_sec</code> elapses.
        </p>

        <h2 id="readiness-gi">Readiness gate &amp; GI diagnostics</h2>
        <p>
          Because assets load asynchronously on <code>AssetWorker</code>, <code>get_status</code>{" "}
          (and <code>ping</code>) reports <code>scene_ready</code> backed by{" "}
          <code>Scene::IsReadyToPlay()</code>. Both <code>play</code> and <code>simulate</code>{" "}
          commands refuse execution and return an error while <code>IsReadyToPlay()</code> is{" "}
          <code>false</code>, so automation scripts should poll <code>get_status</code> (or wait
          frames via <code>wait_frames</code>) until <code>scene_ready</code> becomes{" "}
          <code>true</code>. <code>ignite_launch_app</code> performs this poll automatically when{" "}
          <code>wait_for_ready</code> is enabled (default).
        </p>
        <p>
          When verifying lighting or performance regressions automatically, pair{" "}
          <code>ignite_bake_gi</code> and <code>ignite_get_gi_status</code> with{" "}
          <code>ignite_set_gi_debug_mode</code> (modes <code>9..12</code> inspect diffuse, specular,
          AO, and probe weights), then read exact pass durations via{" "}
          <code>ignite_get_gpu_timings</code> before calling <code>capture_screenshot</code>.
        </p>
      </>
    ),
  },
};
