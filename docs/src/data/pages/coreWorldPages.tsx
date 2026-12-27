import { CodeBlock } from "../../components/CodeBlock";
import { DataTable } from "../../components/DataTable";
import {
  AppFrameLoopDiagram,
  AssetPipelineDiagram,
  EcsSceneGraphDiagram,
  VfsResolutionDiagram,
  WorldPartitionDiagram,
} from "../../components/diagrams/FoundationDiagrams";
import type { DocPageContent } from "../types";

export const CORE_WORLD_PAGES: Record<string, DocPageContent> = {
  "core-runtime": {
    slug: "core-runtime",
    title: "Core, lifecycle & VFS",
    lead: "Deep dive into Application, LayerStack, Subsystem ordering, DeviceManager (Vulkan/NRI & D3D12), VFS and .ignpak archives, FileWatcher, SignalBus, CommandHistory, ThreadPool/WorkerManager, InputSystem, Tracy profiling, ignite_core, and Ignite.Runtime.",
    toc: [
      { id: "application", label: "Application & LayerStack" },
      { id: "frame-loop", label: "Dual-thread frame loop" },
      { id: "subsystems", label: "Subsystem base & init order" },
      { id: "device-manager", label: "DeviceManager (VK & DX12)" },
      { id: "vfs", label: "VFS & PackFileSystem" },
      { id: "services", label: "FileWatcher, SignalBus & Commands" },
      { id: "threading", label: "ThreadPool & WorkerManager" },
      { id: "input", label: "InputSystem & cursor modes" },
      { id: "profiler", label: "Profiler & Tracy macros" },
      { id: "rust-core", label: "ignite_core Rust C ABI" },
      { id: "runtime-host", label: "Ignite.Runtime host" },
    ],
    body: (
      <>
        <p>
          Ignite's runtime foundation spans two cooperating modules:{" "}
          <code>ignite/core/src/ignite/</code> (pure primitives, math, UUIDs, thread pools,{" "}
          <code>AssetType</code>, and Rust C-ABI headers) and{" "}
          <code>ignite/engine/src/ignite/core/</code> (the host <code>Application</code>, device
          abstraction, virtual filesystem, pub/sub signals, command stacks, input routing, and
          profiling macros).
        </p>

        <h2 id="application">Application &amp; LayerStack</h2>
        <p>
          <code>Application</code> (<code>ignite/engine/src/ignite/core/application.hpp</code>) is
          configured via <code>ApplicationCreateInfo</code> (window dimensions,{" "}
          <code>useGui</code>, <code>usePhysics</code>, <code>useAudio</code>,{" "}
          <code>headless</code>, <code>offscreen</code>, optional <code>nativeWindowHandle</code>{" "}
          for embedded GPUI hosting, and default <code>graphicsApi = nri::GraphicsAPI::VK</code>;
          passing <code>-dx12</code> switches to <code>nri::GraphicsAPI::D3D12</code>).
        </p>
        <p>
          Runtime behavior is composed as an ordered <code>LayerStack</code> (
          <code>layer_stack.hpp</code>) backed by <code>std::list&lt;Layer *&gt;</code>:
        </p>
        <ul>
          <li>
            <strong>Lifecycle:</strong> <code>PushLayer()</code> inserts at the back and calls{" "}
            <code>OnAttach()</code>. On shutdown, layers detach and delete in reverse order.
          </li>
          <li>
            <strong>Dispatch order:</strong> <code>OnUpdate(dt)</code>, <code>OnRender()</code>, and{" "}
            <code>OnEvent(e)</code> walk <code>rbegin() → rend()</code> (topmost layer first, with{" "}
            <code>e.Handled</code> short-circuiting event propagation). <code>OnGuiRender()</code>{" "}
            walks forward while skipping <code>m_ImGuiLayer</code> itself.
          </li>
        </ul>

        <h2 id="frame-loop">Dual-thread frame loop</h2>
        <AppFrameLoopDiagram />
        <p>
          In non-headless runs, <code>Application::StartRenderThread()</code> spawns{" "}
          <code>RenderThreadFunc()</code> with per-frame-in-flight command allocators and buffers
          (default <code>maxFramesInFlight = 3</code>) guarded by a monotonic NRI fence. Cross-thread
          work uses <code>SubmitToMainThread()</code>, <code>SubmitToRenderThread()</code>, and{" "}
          <code>SubmitWorkerCommandList()</code>. Notably, per-frame mouse delta is{" "}
          <strong>not</strong> reset at the start of <code>Tick()</code>—it is cleared at the end
          after layers and scripts consume accumulated sub-pixel motion injected by GPUI.
        </p>

        <h2 id="subsystems">Subsystem base &amp; init order</h2>
        <p>
          Global engine services inherit from <code>Subsystem</code> (<code>subsystem.hpp</code>),
          which defines virtual <code>Init()</code> and <code>Shutdown()</code> hooks.{" "}
          <code>Application::AddSubsystem()</code> initializes and appends each service in order:
        </p>
        <ol>
          <li><code>AssetManager</code> — asset registry, async loaders, and FileWatcher hooks</li>
          <li><code>EditorInputSystem</code> &amp; <code>GameInputSystem</code> — active defaults to Editor</li>
          <li><code>Renderer</code> — NRI graphics renderer bound to <code>DeviceManager</code></li>
          <li><code>lua::LuaEngine</code> — Lua 5.4 VM and global bindings</li>
          <li><code>GameUISystem</code> — RmlUi / in-game UI integration</li>
          <li><code>ImGuiLayer</code> (when <code>useGui</code> is true)</li>
          <li><code>AssetWorker</code> — dedicated background asset job queue</li>
          <li><code>FmodAudio</code> (when <code>useAudio</code> is true)</li>
          <li><code>NetworkManager</code> — client/server session coordinator</li>
        </ol>
        <p>
          During teardown, <code>Application::~Application()</code> stops the render thread,
          shuts down <code>FileWatcher</code> and <code>WorkerManager</code>, waits for GPU idle,
          detaches layers, and explicitly shuts down <code>AssetManager</code> immediately{" "}
          <em>before</em> <code>Renderer</code> so cached GPU assets release safely while the
          device is still valid.
        </p>

        <h2 id="device-manager">DeviceManager (VK &amp; DX12)</h2>
        <p>
          <code>DeviceManager</code> (<code>device/device_manager.hpp</code>) abstracts swapchains,
          adapter enumeration, DPI scaling, queues (graphics, compute, copy), and NRI interfaces (
          <code>CoreInterface</code>, <code>HelperInterface</code>,{" "}
          <code>UpscalerInterface</code>, and optional <code>RayTracingInterface</code>).
        </p>
        <DataTable
          caption="DeviceManager backend implementations"
          headers={["Backend", "File", "Key capabilities"]}
          rows={[
            [
              <code>DeviceManager_VK</code>,
              <code>device_manager_vk.hpp</code>,
              "Default backend. Vulkan 1.4 dynamic dispatch, update-after-bind descriptors, FP16, storage image extended formats, RayQuery & ray-tracing pipeline, offscreen shared surfaces (Windows D3D11/DXGI interop for GPUI), and per-check VulkanValidationSettings.",
            ],
            [
              <code>DeviceManager_DX12</code>,
              <code>device_manager_dx12.hpp</code>,
              "Windows alternate (-dx12). Direct3D 12 + DXGI 1.5, tearing detection, DescriptorHeapAllocator, NRI wrapper, offscreen shared handles, and IGNITE_D3D12_VALIDATION debug layer opt-in.",
            ],
          ]}
        />
        <p>
          By default, <code>Application</code> requests triple buffering (
          <code>swapChainBufferCount = 3</code>), compute queue, ray-tracing extensions,
          per-monitor DPI scaling, and <code>enableHeapDirectlyIndexed = true</code>.
        </p>

        <h2 id="vfs">VFS &amp; PackFileSystem</h2>
        <VfsResolutionDiagram />
        <p>
          The VFS layer (<code>core/vfs/vfs.hpp</code>) exposes a uniform <code>IFileSystem</code>{" "}
          interface (<code>DirectoryExists</code>, <code>FileExists</code>, <code>ReadFile</code>,{" "}
          <code>WriteFile</code>, <code>EnumerateFiles</code>, <code>EnumerateDirectories</code>):
        </p>
        <ul>
          <li>
            <strong><code>NativeFileSystem</code>:</strong> Direct OS disk I/O using Win32{" "}
            <code>FindFirstFileA</code> or POSIX <code>glob64</code> (with{" "}
            <code>std::filesystem</code> fallback on Android API &lt; 28).
          </li>
          <li>
            <strong><code>RelativeFileSystem</code>:</strong> Roots access to a base directory.{" "}
            <code>ResolveAndSanitize()</code> rejects any path escaping via <code>..</code>.
          </li>
          <li>
            <strong><code>RootFileSystem</code>:</strong> Mount table dispatching virtual paths to
            mounted filesystems by prefix matching on <code>'/'</code> boundaries.
          </li>
          <li>
            <strong><code>PackFileSystem</code> (<code>.ignpak</code>):</strong> Read-only archive
            opened from disk, an in-memory byte vector, or a stream callback. Format version 1 uses
            magic <code>"IGNPAK\0\0"</code>, a packed <code>PackHeader</code> (entry count, TOC
            offset/size), and TOC entries carrying path, <code>assetHandle</code>,{" "}
            <code>assetType</code>, <code>PackCompression</code> (<code>None</code> or{" "}
            <code>Zlib</code>), sizes, data offset, and <code>crc32</code>.{" "}
            <code>BootstrapGamePack()</code> discovers <code>game.ignpak</code>, extracts loose
            files with a <code>.ignpak.stamp</code> cache marker, and switches working directory.
          </li>
        </ul>
        <p>
          VFS also supplies <code>WaitForFileReady()</code>, which polls file size, write time, and
          stream readability across 5 consecutive 25 ms reads (~125 ms stability) so hot-reloading
          tolerates MSBuild's two-phase write-and-rename cycle.
        </p>

        <h2 id="services">FileWatcher, SignalBus &amp; Commands</h2>
        <ul>
          <li>
            <strong><code>FileWatcher</code> (<code>core/file_watcher.hpp</code>):</strong> Global
            directory/file watcher sharing one OS watcher per directory. Callbacks always fire on
            the main thread inside <code>FileWatcher::Update()</code>, bursts are debounced (default{" "}
            <code>150 ms</code>, configurable via <code>SetDebounceMs()</code>), and events that did
            not modify last-write-time are dropped to prevent read-triggered feedback loops.
          </li>
          <li>
            <strong><code>SignalBus</code> (<code>core/signal_bus.hpp</code>):</strong> Type-safe
            in-process pub/sub keyed by <code>std::type_index</code>. <code>Subscribe&lt;T&gt;</code>
            , <code>Unsubscribe&lt;T&gt;</code>, and <code>Emit&lt;T&gt;</code> lock individually;{" "}
            <code>Emit()</code> snapshots listeners before invoking callbacks to avoid deadlocks
            on re-entry. Wrap emits touching main-thread state in{" "}
            <code>Application::SubmitToMainThread()</code>.
          </li>
          <li>
            <strong><code>CommandHistory</code> &amp; <code>CommandManager</code> (
            <code>core/command.hpp</code>):</strong> Provides <code>ICommand</code>,{" "}
            <code>LambdaCommand</code>, and <code>CompoundCommand</code> with nested{" "}
            <code>BeginTransaction()</code> / <code>EndTransaction()</code> /{" "}
            <code>CancelTransaction()</code> support. <code>CommandManager</code> hosts the active
            scene stack (default depth <code>200</code>) plus per-asset editor stacks keyed by{" "}
            <code>uint64_t assetKey</code>, tracking saved revisions and estimated memory usage.
          </li>
        </ul>

        <h2 id="threading">ThreadPool &amp; WorkerManager</h2>
        <p>
          <code>ThreadPool</code> (<code>ignite/core/src/ignite/core/threadpool.hpp</code>) supports
          both <code>std::future</code>-returning <code>Enqueue()</code> jobs and C++20 coroutine{" "}
          <code>co_await pool.Schedule()</code> resumption via <code>SchedulerAwaiter</code>.
        </p>
        <p>
          <code>WorkerManager</code> (<code>worker_manager.hpp</code>) owns three dedicated pools
          initialized by <code>Application</code>:
        </p>
        <ul>
          <li><code>WorkerType::Asset</code> — mesh, texture, and asset import/decoding tasks.</li>
          <li><code>WorkerType::General</code> — CPU-bound engine simulation and parallel jobs.</li>
          <li><code>WorkerType::IO</code> — disk/archive I/O (default <code>2</code> threads).</li>
        </ul>

        <h2 id="input">InputSystem &amp; cursor modes</h2>
        <p>
          <code>InputSystem</code> (<code>core/input/input_system.hpp</code>) derives from{" "}
          <code>Subsystem</code> and comes in two concrete instances:{" "}
          <code>EditorInputSystem</code> and <code>GameInputSystem</code> (which tracks optional
          remapped <code>gameplayMousePosition</code>). Action queries bind through{" "}
          <code>InputMapping</code> assets (<code>.ixinput</code>) and reference-counted{" "}
          <code>m_ActionPressCounts</code> so overlapping bindings stay accurate. Supported cursor
          modes: <code>Normal</code>, <code>Hidden</code>, <code>Disabled</code>, and{" "}
          <code>Captured</code>, with a force-unlock override for editor transitions.
        </p>

        <h2 id="profiler">Profiler &amp; Tracy macros</h2>
        <p>
          <code>core/profiler/profiler.hpp</code> wraps Tracy instrumentation behind{" "}
          <code>IGN_PROFILE_*</code> macros (compiling to no-ops unless <code>TRACY_ENABLE</code> is
          defined by the <code>*-Profiling</code> Premake configurations):
        </p>
        <CodeBlock
          label="Tracy profiling macros (profiler.hpp)"
          language="cpp"
          code={`IGN_PROFILE_FRAME();
IGN_PROFILE_FRAME_NAMED("Main Frame");
IGN_PROFILE_FUNCTION();
IGN_PROFILE_SCOPE("RenderThread::LayerRender");
IGN_PROFILE_THREAD_NAME("Render Thread");
IGN_PROFILE_PLOT("Delta Time (s)", m_DeltaTime);`}
        />

        <h2 id="rust-core">ignite_core Rust C ABI</h2>
        <p>
          Alongside the GPUI editor, Ignite links a Rust core crate (
          <code>crates/ignite_core/src/lib.rs</code>) directly into native C++ targets. On startup,{" "}
          <code>Application</code> runs <code>rust::Core::TestConnection()</code>, registers{" "}
          <code>IgniteRustLogCallback</code>, and initializes the Rust runtime with{" "}
          <code>rust::Core::Init()</code>. Every frame brackets work with{" "}
          <code>rust::Frame::Begin(dt)</code> and <code>rust::Frame::End()</code>. Modules include{" "}
          <code>asset</code>, <code>core</code> (hashing, signal bus, time), <code>ecs</code>,{" "}
          <code>frame</code>, <code>project</code>, <code>serial</code>, and C-callable{" "}
          <code>ffi/*</code> shims mirrored under <code>ignite/core/src/ignite/core/rust/</code>.
        </p>

        <h2 id="runtime-host">Ignite.Runtime host</h2>
        <p>
          <code>Ignite.Runtime</code> (<code>ignite/runtime/src/runtime_app.cpp</code> and{" "}
          <code>runtime_layer.cpp</code>) is the thin standalone player executable packaged with
          exported games. It pushes a single <code>RuntimeLayer</code>, sets{" "}
          <code>graphicsApi = nri::GraphicsAPI::VK</code>, initializes <code>AgentController</code>{" "}
          from CLI arguments, and discovers the project file in priority order:
        </p>
        <ol>
          <li>Explicit CLI path argument (<code>--project=&lt;path&gt;</code>)</li>
          <li>First <code>.ixproj</code> found in the current working directory</li>
          <li>First <code>.ixproj</code> found next to the executable</li>
        </ol>
        <p>
          Supported presentation flags include <code>--nogui</code> / <code>--headless</code> (sets{" "}
          <code>useGui = false</code> and <code>offscreen = true</code>), <code>--offscreen</code>,
          and <code>--windowed</code> (disables default maximized launch).
        </p>
      </>
    ),
  },

  "scene-ecs": {
    slug: "scene-ecs",
    title: "Scene graph, ECS & serialization",
    lead: "EnTT-backed Scene and Entity wrappers, SceneManager hierarchy operations, ComponentReflectionRegistry, Prefabs, EntitySubtreeSnapshot undo/redo, WorldPartition streaming, and JSON/binary serialization formats.",
    toc: [
      { id: "ecs-overview", label: "Scene & EnTT ECS" },
      { id: "scene-manager", label: "SceneGraph & SceneManager" },
      { id: "reflection", label: "ComponentReflection & bindings" },
      { id: "prefabs", label: "Prefabs & EntitySnapshot" },
      { id: "undo", label: "EntityCommandManager undo/redo" },
      { id: "world-partition", label: "WorldAsset & WorldPartition" },
      { id: "serializers", label: "Serializers & file formats" },
    ],
    body: (
      <>
        <h2 id="ecs-overview">Scene &amp; EnTT ECS</h2>
        <EcsSceneGraphDiagram />
        <p>
          <code>Scene</code> (<code>ignite/engine/src/ignite/scene/scene.hpp</code>) inherits from{" "}
          <code>Asset</code> so scenes can be referenced by UUID handle, tracked in the asset
          registry, and transitioned asynchronously. Each scene owns:
        </p>
        <ul>
          <li>
            <code>entt::registry *registry</code> — contiguous packed component storage for all{" "}
            <code>CompType</code> entries defined in <code>icomponent.hpp</code>.
          </li>
          <li>
            <code>std::unordered_map&lt;UUID, entt::entity&gt; entities</code> — stable persistent
            UUID lookup independent of recycled EnTT integer handles.
          </li>
          <li>
            <code>std::vector&lt;UUID&gt; rootEntityOrder</code> — deterministic top-level sibling
            order for the hierarchy panel and scene serialization.
          </li>
          <li>
            <strong>Embedded runtime systems:</strong> <code>physics::Physics2D</code>,{" "}
            <code>physics::Physics3D</code>, <code>lua::ScriptRuntime</code>,{" "}
            <code>ScriptScheduler</code>, <code>NavCrowd</code>, network entity map (
            <code>m_NetEntities</code>), and <code>ESceneState</code> (<code>None</code>,{" "}
            <code>Stop</code>, <code>Play</code>, <code>Simulate</code>, <code>Paused</code>).
          </li>
        </ul>
        <p>
          <code>Entity</code> (<code>scene/entity.hpp</code>) is a lightweight handle pairing{" "}
          <code>entt::entity</code> and <code>Scene *</code>. Calling{" "}
          <code>AddComponent&lt;T&gt;()</code> or <code>AddOrReplaceComponent&lt;T&gt;()</code>{" "}
          automatically invokes <code>Scene::OnComponentAdded&lt;T&gt;()</code> when <code>T</code>{" "}
          derives from <code>IComponent</code>. Play/simulate readiness is gated by{" "}
          <code>Scene::IsReadyToPlay()</code> and <code>GetAssetLoadProgress()</code>.
        </p>

        <h2 id="scene-manager">SceneGraph &amp; SceneManager</h2>
        <p>
          While <code>scene_graph.hpp</code> remains a lightweight placeholder class, all live
          hierarchy, lifecycle, cloning, and prefab operations are implemented as static methods on{" "}
          <code>SceneManager</code> (<code>scene/scene_manager.hpp</code>):
        </p>
        <ul>
          <li>
            <strong>Creation &amp; folders:</strong> <code>CreateEntity()</code>,{" "}
            <code>CreateFolder()</code>, <code>CreatePrimitive()</code>,{" "}
            <code>CreateCamera()</code>, <code>CreateWorldEnvironment()</code>,{" "}
            <code>CreateSprite()</code>, <code>CreateCircle()</code>,{" "}
            <code>CreatePointLight2D()</code>, and collision-safe{" "}
            <code>GenerateUniqueEntityName()</code>.
          </li>
          <li>
            <strong>Explicit ordering:</strong> <code>SyncHierarchyOrder()</code>,{" "}
            <code>GetSiblingIndex()</code>, <code>MoveEntity()</code>, and{" "}
            <code>ReorderRelativeTo()</code> (supporting <code>Above</code>, <code>Inside</code>,
            and <code>Below</code> drop positions) keep <code>rootEntityOrder</code> and{" "}
            <code>IDComponent::children</code> synchronized.
          </li>
          <li>
            <strong>Duplication &amp; cloning:</strong> <code>DuplicateEntity()</code>,{" "}
            <code>CloneEntityTree()</code>, <code>CloneEntityTreeWithMap()</code>, and{" "}
            <code>SceneManager::Copy()</code> clone component packs via{" "}
            <code>ComponentGroup&lt;...&gt;</code> variadic fold expressions.
          </li>
          <li>
            <strong>Deferred scene transitions:</strong> <code>Transition(nextSceneHandle)</code>{" "}
            and <code>RequestStop()</code> queue state changes executed cleanly at the end of{" "}
            <code>Application::Tick()</code> via <code>ExecutePendingTransition()</code>.
          </li>
        </ul>

        <h2 id="reflection">ComponentReflection &amp; bindings</h2>
        <p>
          <code>ComponentReflectionRegistry</code> (<code>scene/component_reflection.hpp</code>)
          stores runtime descriptors (<code>ReflectComponentDesc</code>) for each{" "}
          <code>CompType</code>, mapping C++, display, Lua, and C# names plus per-field metadata (
          <code>ReflectFieldDesc</code>: byte <code>offset</code>, <code>ReflectFieldType</code>,
          min/max, drag speed, <code>readOnly</code>, <code>serialize</code>,{" "}
          <code>exposeToScript</code>).
        </p>
        <p>
          To prevent C++/C# drift across the 45+ engine components in <code>icomponent.hpp</code>,{" "}
          <code>scripts/gen_component_bindings.py</code> validates that:
        </p>
        <ol>
          <li>Every <code>CompType</code> enum entry is accounted for.</li>
          <li>
            <code>ComponentScriptGlueAPI</code> (C++) and <code>ComponentNativeAPI.API</code> (C#)
            have identical field counts and order.
          </li>
          <li>
            <code>CoreScriptGlueAPI</code> (C++) and <code>CoreNativeAPI.API</code> (C#) have
            identical field counts and order.
          </li>
        </ol>
        <CodeBlock
          label="Validate component reflection & C++/C# ABI parity"
          language="powershell"
          code={`python D:\\Dev\\IgniteEngine\\scripts\\gen_component_bindings.py --check
python D:\\Dev\\IgniteEngine\\scripts\\gen_component_bindings.py --report`}
        />

        <h2 id="prefabs">Prefabs &amp; EntitySnapshot</h2>
        <p>
          A <code>Prefab</code> (<code>scene/prefab.hpp</code>, extension <code>.ixprefab</code>)
          is an <code>Asset</code> wrapping its own internal <code>m_PrefabScene</code> and{" "}
          <code>m_RootEntityUUID</code>. You can author prefabs from live entities (
          <code>Prefab::CreateFromEntity()</code>) or imported mesh node hierarchies (
          <code>Prefab::CreateFromMeshHierarchy()</code>).
        </p>
        <ul>
          <li>
            <strong>Instantiation &amp; syncing:</strong> <code>SceneManager::InstantiatePrefab()</code>
            , <code>UnpackPrefab()</code>, <code>ApplyPrefabChanges()</code>,{" "}
            <code>SyncAllPrefabInstances()</code>, and{" "}
            <code>SyncAllPrefabInstancesAcrossProject()</code> propagate edits across open and
            on-disk scenes.
          </li>
          <li>
            <strong>By-value snapshots (<code>entity_snapshot.hpp</code>):</strong>{" "}
            <code>EntitySnapshot</code> captures editable fields for undo/play-stop restore while
            intentionally omitting runtime-only physics handles (<code>b2BodyId</code>,{" "}
            <code>JPH::Body*</code>). For full hierarchy undo/redo,{" "}
            <code>EntitySubtreeSnapshot</code> captures serialized JSON alongside{" "}
            <code>parentUUID</code>, <code>siblingIndex</code>, and exact <code>childOrders</code>.
          </li>
        </ul>

        <h2 id="undo">EntityCommandManager undo/redo</h2>
        <p>
          Scene editing commands plug directly into <code>CommandManager::GetSceneHistory()</code>{" "}
          (default depth <code>200</code>). Under <code>ignite/engine/src/ignite/scene/</code>:
        </p>
        <ul>
          <li>
            <code>EntityCreateCommand</code> (<code>entity_command_manager.hpp</code>): Stores an{" "}
            <code>EntitySubtreeSnapshot</code>. On <code>Undo()</code>, it refreshes the snapshot
            right before destroying the entity so any components added or edited right after
            creation survive a subsequent <code>Redo()</code>.
          </li>
          <li>
            <code>EntityManagerCommand</code>: General create/destroy closure command driven by{" "}
            <code>CommandState</code>.
          </li>
          <li>
            Dedicated commands cover property edits (<code>component_property_command.hpp</code>),
            destruction (<code>entity_destroy_command.hpp</code>), renaming (
            <code>entity_rename_command.hpp</code>), and reparenting (
            <code>entity_reparent_command.hpp</code>).
          </li>
        </ul>

        <h2 id="world-partition">WorldAsset &amp; WorldPartition</h2>
        <WorldPartitionDiagram />
        <p>
          Large open worlds split persistent scene content from spatially streamed cells:
        </p>
        <ul>
          <li>
            <strong><code>WorldAsset</code> (<code>world/world_asset.hpp</code>, extension{" "}
            <code>.ixworld</code>):</strong> Format version <code>1</code>. Stores{" "}
            <code>persistentSceneHandle</code>, <code>worldOrigin</code>, <code>cellSize</code>{" "}
            (default <code>1000 × 1000</code>), and a vector of <code>WorldCellDescriptor</code>{" "}
            entries (<code>id</code>, <code>coordinateXZ</code>, <code>payloadHandle</code>,{" "}
            <code>priority</code>, <code>alwaysLoaded</code>). Includes <code>Validate()</code> and{" "}
            <code>GetCellBoundsXZ()</code>.
          </li>
          <li>
            <strong><code>WorldPartition</code> (<code>world/world_partition.hpp</code>):</strong>{" "}
            Tracks each cell across <code>Unloaded</code>, <code>Loading</code>,{" "}
            <code>Loaded</code>, and <code>Unloading</code> states using XZ distance against{" "}
            <code>WorldPartitionConfig</code> defaults (<code>loadingRadius = 1500.0f</code>,{" "}
            <code>unloadingRadius = 1800.0f</code>, <code>maxLoadsPerFrame = 2</code>,{" "}
            <code>maxMountsPerFrame = 1</code>). Mounted cells merge into the active scene via{" "}
            <code>Scene::MergeSubScene(subScene, cellId)</code> and detach via{" "}
            <code>Scene::UnloadSubScene(cellId)</code>. Calling <code>SyncTerrainStreaming()</code>{" "}
            keeps terrain tiles aligned with the same streaming origin.
          </li>
        </ul>

        <h2 id="serializers">Serializers &amp; file formats</h2>
        <DataTable
          caption="Core serialization classes & on-disk formats"
          headers={["Class / Format", "Header / Ext", "Structure & purpose"]}
          rows={[
            [
              <code>Serializer</code>,
              <code>serializer.hpp</code>,
              "nlohmann::json wrapper with ADL serializers for glm::vec2/3/4, ivec2/3, quaternions, UUIDs, and char16_t.",
            ],
            [
              <code>SceneSerializer</code>,
              <code>.ixscene</code>,
              "JSON document containing Scene.Version and Scene.Entities serialized in deterministic hierarchy order via EntitySerializer. Also exposes GetSceneHierarchyJson() for editor panels.",
            ],
            [
              <code>EntitySerializer</code>,
              <code>entity_serializer.hpp</code>,
              "Per-entity component serializer/deserializer shared by .ixscene, prefabs, and EntitySubtreeSnapshot.",
            ],
            [
              <code>BinarySerializer</code>,
              <code>binary_serializer.hpp</code>,
              "Binary payload reader/writer using a 56-byte FileHeader (4B engineVersion, 4B magic, 3B format, 1B zlib flag, 8B payloadSize, 36B userDetails). Handles skeletons, animations, meshes, PNG/EXR textures, terrain tiles, and .bin thumbnails.",
            ],
            [
              <code>Project (.ixproj)</code>,
              <code>.ixproj / .ixreg</code>,
              "JSON project descriptor storing Name, Version, AssetPath, ScriptsPath, AssetRegistry (AssetRegistry.ixreg), DefaultSceneHandle, Configuration, Physics (Jolt), Server (port/tick/snapshot rates), Editor (undoHistoryLimit, recordSelectionUndo), and Navigation settings.",
            ],
          ]}
        />
      </>
    ),
  },

  assets: {
    slug: "assets",
    title: "Asset pipeline & management",
    lead: "Canonical AssetType registry, AssetManager coroutine lifecycle, AssetWorker throttling, AssetImporter (glTF/FBX/textures/audio/fonts), MaterialManager, collision-safe naming, FileWatcher hot-reload, .ignpak packaging, and async GPU ThumbnailGenerator.",
    toc: [
      { id: "pipeline", label: "End-to-end asset pipeline" },
      { id: "asset-types", label: "AssetType registry" },
      { id: "lifecycle", label: "AssetManager & AssetState" },
      { id: "worker", label: "Async AssetWorker & throttling" },
      { id: "importer", label: "AssetImporter & formats" },
      { id: "materials", label: "MaterialManager" },
      { id: "naming-reload", label: "Unique naming & hot-reload" },
      { id: "packager", label: "AssetPackager (.ignpak)" },
      { id: "thumbnails", label: "GPU ThumbnailGenerator" },
    ],
    body: (
      <>
        <h2 id="pipeline">End-to-end asset pipeline</h2>
        <AssetPipelineDiagram />

        <h2 id="asset-types">AssetType registry</h2>
        <p>
          <code>ignite/core/src/ignite/asset/asset_types.hpp</code> defines the canonical{" "}
          <code>AssetType</code> enum (39 entries, mirrored to C as <code>Ignite_AssetType</code>{" "}
          and Rust as <code>IgniteAssetType</code>) along with case-insensitive extension mapping (
          <code>GetAssetTypeFromExtension()</code>) and <code>AssetHandle = UUID</code>:
        </p>
        <DataTable
          caption="Key AssetType mappings (asset_types.hpp)"
          headers={["Category", "AssetType", "Extensions"]}
          rows={[
            [
              "Project & World",
              <code>Project, Scene, World, Prefab, ScriptableObject</code>,
              <code>.ixproj, .ixscene, .ixworld, .ixprefab, .ixso</code>,
            ],
            [
              "Meshes",
              <code>Mesh (raw), StaticMesh, SkeletalMesh</code>,
              <code>.fbx, .gltf, .glb, .obj → .mesh, .skmesh</code>,
            ],
            [
              "Materials & Lookdev",
              <code>Material, Material2D, Environment, Shader</code>,
              <code>.ixmat, .ixmat2d, .ixenv, .hlsl</code>,
            ],
            [
              "Textures & Sprites",
              <code>Texture, TextureCube, SpriteSheet</code>,
              <code>.png, .jpg, .jpeg, .exr, .hdr, .ixsp</code>,
            ],
            [
              "Animation",
              <code>Skeleton, SkeletalAnimation, AnimationMontage, BlendSpace, LocomotionController, AnimatorController, Animation2D, AnimatorController2D</code>,
              <code>.ixskel, .ixanim, .mtg, .bsp, .ixloco, .ac, .anim2d, .ac2d</code>,
            ],
            [
              "Audio & Fonts",
              <code>Audio, AudioMixer, SoundCue, Font</code>,
              <code>.wav, .mp3, .flac, .otf, .ttf</code>,
            ],
            [
              "Scripts & UI",
              <code>LuaScript, CSharpScript, Widget, RmlDocument, RmlStyleSheet, InputMapping, Terrain</code>,
              <code>.lua, .cs, .wdgt, .rml/.html, .rcss/.css, .ixinput, .ter</code>,
            ],
          ]}
        />
        <p>
          Sidecar metadata files use <code>.meta</code> (<code>Asset::GetMetaFilePath()</code>) to
          persist source file paths across reimports via{" "}
          <code>Asset::ReadSourcePathFromMetaFile()</code>.
        </p>

        <h2 id="lifecycle">AssetManager &amp; AssetState</h2>
        <p>
          <code>AssetManager</code> (<code>asset/asset_manager.hpp</code>) tracks every registered
          asset in an <code>AssetRecord</code> holding its <code>AssetMetaData</code>,{" "}
          <code>Ref&lt;Asset&gt;</code>, monotonic request <code>generation</code>, error string,
          progress, active <code>shared_task&lt;Ref&lt;Asset&gt;&gt;</code> coroutine, and atomic{" "}
          <code>AssetState</code> (<code>asset_state.hpp</code>):
        </p>
        <ul>
          <li>
            <code>Unloaded → Queued → Loading → Finalizing → Ready</code> on normal asynchronous
            loads triggered by <code>GetAsset&lt;T&gt;()</code>, <code>LoadAssetAsync()</code>, or{" "}
            <code>RequestAssetAsync()</code>.
          </li>
          <li>
            <code>Failed</code> records import/decode errors and supports explicit{" "}
            <code>RetryAsset(handle)</code>.
          </li>
          <li>
            <code>Unloading</code> releases unused assets during periodic sweeps unless paused via{" "}
            <code>PauseUnloadAssets()</code>.
          </li>
          <li>
            <strong>Render-thread guardrail:</strong> Calling <code>GetAssetImmediate&lt;T&gt;()</code>{" "}
            on the render thread triggers <code>VerifyNotRenderThread()</code> assertion because
            synchronous disk/GPU waits would deadlock or stall presentation.
          </li>
          <li>
            <strong>Deferred GPU release:</strong> Replaced textures, mesh instances, and assets
            call <code>DeferReleaseResource(resource, framesToWait = 4)</code> so in-flight GPU
            command buffers finish before memory is destroyed.
          </li>
        </ul>

        <h2 id="worker">Async AssetWorker &amp; throttling</h2>
        <p>
          <code>AssetWorker</code> (<code>asset/asset_worker.hpp</code>) provides a named subsystem
          queue for background jobs with status/progress reporting callbacks (used by editor status
          bars and thumbnail cache checks). Inside <code>AssetManager</code>, concurrent asset
          decoding is bounded by a RAII <code>ThrottleGuard</code> enforcing{" "}
          <code>MAX_CONCURRENT_LOAD_BYTES = 64 MiB</code> so parallel imports of large textures or
          meshes do not spike memory pressure.
        </p>

        <h2 id="importer">AssetImporter &amp; formats</h2>
        <p>
          <code>AssetImporter</code> (<code>asset/asset_importer.hpp</code>) dispatches both raw
          source imports and native binary deserialization:
        </p>
        <ul>
          <li>
            <strong>Static &amp; Skeletal Meshes (<code>.fbx</code>, <code>.gltf</code>,{" "}
            <code>.glb</code>, <code>.obj</code>):</strong> Configured via{" "}
            <code>StaticMeshImportPayload</code> / <code>SkeletalMeshImportPayload</code> (options
            for materials, embedded/external textures, mesh combining, automatic prefab generation,
            existing skeleton targeting, and source tracking). Emits <code>.mesh</code>,{" "}
            <code>.skmesh</code>, <code>.ixskel</code>, <code>.ixanim</code>, and generated{" "}
            <code>.ixmat</code> / <code>.ixprefab</code> assets.
          </li>
          <li>
            <strong>Embedded textures:</strong> Raw mesh containers carrying embedded textures are
            extracted into unique sibling texture assets using <code>BuildUniqueAssetPath()</code>{" "}
            while suppressing self-triggered FileWatcher events (<code>SuppressWatchPath(path, 1500)</code>).
          </li>
          <li>
            <strong>Textures &amp; HDRI:</strong> <code>.png</code>, <code>.jpg</code>,{" "}
            <code>.jpeg</code>, <code>.exr</code>, and <code>.hdr</code> with optional custom{" "}
            <code>TextureCreateInfo</code>.
          </li>
          <li>
            <strong>Audio &amp; Fonts:</strong> FMOD sounds (<code>.wav</code>, <code>.mp3</code>,{" "}
            <code>.flac</code>) and TrueType/OpenType fonts (<code>.ttf</code>, <code>.otf</code>).
          </li>
          <li>
            <strong>Scripts, UI &amp; Terrain:</strong> <code>.lua</code>, <code>.cs</code>,{" "}
            <code>.wdgt</code>, <code>.rml</code>/<code>.html</code>, <code>.rcss</code>/
            <code>.css</code>, <code>.ter</code>, <code>.ixscene</code>, <code>.ixworld</code>, and{" "}
            <code>.ixprefab</code>.
          </li>
        </ul>

        <h2 id="materials">MaterialManager</h2>
        <p>
          <code>MaterialManager</code> (<code>asset/material_manager.hpp</code>) provides a
          project-scoped lookup cache mapping human-readable material names and{" "}
          <code>AssetHandle</code> UUIDs to live <code>Ref&lt;Material&gt;</code> instances, with{" "}
          <code>CreateUniqueMaterial()</code>, <code>CloneMaterial()</code>,{" "}
          <code>RegisterMaterialAsset()</code>, and <code>SaveMaterial()</code> /{" "}
          <code>LoadMaterial()</code> helpers.
        </p>

        <h2 id="naming-reload">Unique naming &amp; hot-reload</h2>
        <p>
          Multi-asset imports never silently clobber existing project assets, while source-file
          hot-reloads update the existing asset in place:
        </p>
        <ul>
          <li>
            <strong>Collision-safe unique naming:</strong>{" "}
            <code>AssetImporter::BuildUniqueAssetPath()</code> sanitizes names via{" "}
            <code>SanitizeAssetName()</code> and appends <code>_1</code>, <code>_2</code>, … while
            checking disk paths, the asset registry, and an optional{" "}
            <code>reservedLowerPaths</code> batch set.
          </li>
          <li>
            <strong>Source tracking &amp; in-place hot-reload:</strong> Calling{" "}
            <code>AssetManager::TrackMeshSourceAsset(handle)</code> watches both the raw mesh source
            file (e.g. <code>.gltf</code>/<code>.fbx</code>) and its companion <code>.bin</code>{" "}
            buffer. When modified, the reimport runs with <code>overwriteExisting = true</code>,
            swaps GPU instances via <code>Application::SubmitToRenderThread()</code>, defers
            releasing old instances by 4 frames, and emits <code>AssetChangeSignal</code> on the
            main thread.
          </li>
          <li>
            <strong>Suppression window:</strong> Self-writes call{" "}
            <code>SuppressWatchPath(filepath, durationMs = 600)</code> (and <code>1500 ms</code>{" "}
            during texture/material extraction) so editor saves never trigger redundant reimports.
          </li>
        </ul>

        <h2 id="packager">AssetPackager (.ignpak)</h2>
        <p>
          <code>AssetPackager</code> (<code>ignite/engine/src/ignite/project/asset_packager.hpp</code>)
          bundles a project's <code>.ixproj</code>, <code>AssetRegistry.ixreg</code>,{" "}
          <code>GameSettings.ign</code>, <code>Assets/</code>, optional <code>Scripts/</code>,{" "}
          <code>Baked/</code> (GI data), optional <code>Bin/</code> (compiled C#), and engine
          resources (including precompiled <code>resources/shaders/bin/*.spirv</code>) into a single{" "}
          <code>.ignpak</code> archive. Raw <code>.hlsl</code>/<code>.hlsli</code> sources are
          excluded by default (<code>includeShaderSources = false</code>), and eligible entries are
          zlib-compressed at level <code>6</code>.
        </p>

        <h2 id="thumbnails">GPU ThumbnailGenerator</h2>
        <p>
          <code>ThumbnailGenerator</code> (<code>graphics/thumbnail_generator.hpp</code>) renders
          and caches asset previews without stalling editor frame rates:
        </p>
        <ol>
          <li>
            <strong>Disk cache check on AssetWorker:</strong> Looks up{" "}
            <code>&lt;project&gt;/.cache/thumbnails/{"{key}"}.bin</code> validated against the
            asset's source file timestamp. On hit, it uploads the compact RGBA buffer directly.
          </li>
          <li>
            <strong>Amortized GPU render on miss:</strong> Renders using an isolated{" "}
            <code>AssetSceneRenderer</code> at most once every <code>2</code> frames (configurable
            via <code>SetRenderIntervalFrames()</code>), deduplicating concurrent requests by{" "}
            <code>(assetPath, size)</code>.
          </li>
          <li>
            <strong>3-slot async readback ring:</strong> Uses{" "}
            <code>kReadbackSlotCount = 3</code> staging buffers and a non-blocking NRI fence polled
            once per frame in <code>ProcessFrame()</code> (plus deterministic{" "}
            <code>FlushPendingReadbacks()</code> for tests/shutdown).
          </li>
          <li>
            <strong>Generation invalidation:</strong> Project switches call{" "}
            <code>IncrementGeneration()</code> so stale in-flight readbacks are discarded cleanly.
          </li>
        </ol>
      </>
    ),
  },
};
