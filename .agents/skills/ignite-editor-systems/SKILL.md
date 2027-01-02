---
name: ignite-editor-systems
description: Work with Ignite Editor and Engine asset importing (unique naming, embedded textures, hot-reload), GPU thumbnail caching, scene hierarchy folders/reordering/duplication, and the unified scene/selection/asset-editor undo-redo architecture.
---

# Ignite Editor & Asset Pipeline Systems

Use this skill when modifying asset import naming, FileWatcher hot-reload, GPU thumbnail caching, Scene Hierarchy ordering/folders/duplication, or Undo/Redo across Scene, Entity selection, and Asset Editor tabs.

## 1. Asset Importing, Unique Naming & Hot-Reload
- **Collision-Safe Paths** (`ignite/engine/src/ignite/asset/asset_importer.hpp`):
  - Always allocate non-overwrite output paths through `AssetImporter::BuildUniqueAssetPath(directory, baseName, extension, assetManager, &reservedLowerPaths, checkExisting)` and sanitize names with `AssetImporter::SanitizeAssetName`.
  - Collisions produce `_1`, `_2`, ... suffixes rather than overwriting existing files; `reservedLowerPaths` deduplicates within a single multi-asset import batch.
- **Embedded & Mesh Texture Naming** (`ignite/engine/src/ignite/graphics/objects/mesh.cpp`):
  - Embedded/unnamed glTF textures are named `<MeshStem>_<SlotType>_texture` across `BaseColor`, `Emissive`, `MetallicRoughness`, `Normal`, and `Occlusion`. Non-embedded textures keep their URI/image stem and deduplicate on collision.
- **Interactive Import vs. Hot-Reload Overwrite**:
  - Interactive imports (`AssetImporterPanel`) keep `StaticMeshImportPayload::overwriteExisting = false` and mutex-guard `PrepareAssetForImport`.
  - In-place source reimports (`AssetManager::OnMeshSourceFileChanged`) set `overwriteExisting = true` so `BuildUniqueAssetPath(..., checkExisting=false)` updates existing assets in place while `reservedLowerPaths` still prevents intra-import collisions.
  - Hot-reload and lifetime APIs on `AssetManager`: `ReloadAssetAsync`, `ReloadAssetImmediate`, `TrackMeshSourceAsset`, `UntrackMeshSourceAsset`, `SuppressWatchPath`, `DeferReleaseResource`.
- **Render-Thread `GetAssetImmediate` Rule (Critical)**:
  - **Never** call `AssetManager::GetAssetImmediate`, `LoadAssetImmediate`, or `ImportAssetImmedate` directly on the Render Thread (`OnRender`, `OnGuiRender`, render passes, `ParticleSystem::Render`, `SceneCaptureRenderer`, etc.). Doing so causes stuttering, deadlocks, and triggers `[Asset Manager] GetAssetImmediate called on the Render Thread!`.
  - On the Render Thread, always use non-blocking `TryGetAsset(handle)` / `GetAsset<T>(handle)` (which triggers async loading on misses), **or** wrap any required synchronous `GetAssetImmediate` call inside `Application::SubmitToMainThread([...]() { ... })`.
  - Guard shared helper paths with `Application::IsOnRenderThread()` before falling back to `GetAssetImmediate`. `AssetManager::GetAssetImmediateInternal` also enforces this safety net by deferring render-thread misses via `Application::SubmitToMainThread`.
- **C# `ScriptComponent` Asset-Handle Rule**:
  - `ScriptComponent` stores both `scriptHandle` (`AssetHandle` pointing to the `.cs` asset) and `className` (resolved from the actual class inside the `.cs` source via `CSharpScript::ExtractClassNameFromSource` / `ScriptEngine::ResolveClassNameFromScriptAsset`).
  - The Inspector displays a `.cs` Asset Slot (drag-and-drop from Content Browser) + class dropdown (`availableScripts`) — never a raw manual text input for `className`.
- **Asset Registry Window Rule**:
  - `PanelId::AssetRegistry` must **not** be docked by default in any stage (`Material`, `Vfx`, `Scripting`, `Animation`, `Export`); open it exclusively from the top Menu bar (`Window -> Asset Registry`).

## 2. GPU Thumbnail Generation & Binary Cache
- `ThumbnailGenerator` (`ignite/engine/src/ignite/graphics/thumbnail_generator.hpp`):
  - Caches RGBA thumbnails per asset on disk under `<project>/.cache/thumbnails/{key}.bin` and validates timestamps.
  - Renders cache misses in `ProcessFrame(frameContext)` with frame pacing (`SetRenderIntervalFrames`, default `2`) and async readback slots (`kReadbackSlotCount = 3`).
  - Call `InvalidateThumbnail` when assets change on disk, `FlushPendingReadbacks(timeoutMs)` in deterministic tests, and `Shutdown()` before graphics device destruction.

## 3. Scene Hierarchy Folders, Reordering & Unique Duplication
- **Folders & Sibling Ordering** (`ignite/engine/src/ignite/scene/component.hpp`, `scene.hpp`, `scene_manager.hpp`):
  - Folders use `EntityType_Folder = BIT(7)` (skipped by viewport picking; rendered in hierarchy with `resources/ui/editor/ic_editor_folder.png`).
  - Top-level sibling order is stored in `Scene::rootEntityOrder` (child order in `IDComponent::children`).
  - Mutate hierarchy exclusively via `SceneManager::CreateFolder`, `MoveEntity`, `ReorderRelativeTo(..., HierarchyDropPosition::Above|Inside|Below)`, `SyncHierarchyOrder`, and `GetSiblingIndex`.
- **Unique Duplication & Cleanup**:
  - `SceneManager::GenerateUniqueEntityName(scene, baseName)` produces `Cube` -> `Cube (1)` -> `Cube (2)` without stacking ` (1) (1)`.
  - `SceneManager::DuplicateEntity(scene, entity, addToParent, recordUndo)` places clones beside the source and records a single subtree undo command (`EntityCreateCommand`).
  - Scene/Entity/Prefab serializers traverse DFS and persist `"Order"` indices; `Scene::~Scene()` clears `NetworkManager::m_ActiveScene` if pointing to `this`.

## 4. Unified Undo/Redo Architecture
- **Core Stack & Transactions** (`ignite/engine/src/ignite/core/command.hpp`):
  - Derive commands from `ICommand` (implement `GetName()` and `GetMemoryUsage()`), or use `LambdaCommand` / `CompoundCommand` / `ScopedCommandTransaction`.
  - `CommandHistory` (default `200`, configurable) supports nested transactions, saved revision tracking (`MarkSaved()` / `IsAtSavedRevision()`), re-entrancy guards (`IsExecutingUndoRedo()`), and `GetEstimatedMemoryUsage()`.
  - `CommandManager` manages both `GetSceneHistory()` and per-asset histories (`GetOrCreateAssetHistory(assetKey)`, `FindAssetHistory`, `RemoveAssetHistory`) plus total memory queries.
- **Scene & Blender-Style Selection Undo**:
  - `EntitySubtreeSnapshot` (`entity_snapshot.hpp`) powers `EntityCreateCommand` and `EntityDestroyCommand` for full subtree, component, and sibling-order restore.
  - `EntityHierarchyMoveCommand`, `ComponentAddCommand`, and `ComponentRemoveCommand` handle structural edits.
  - `ScenePanel` records selection transitions via `SetSelectedEntities`, `ClearSelection`, and `SetSelectedEntity` when `ProjectInfo::editorSettings.recordSelectionUndo` is enabled.
- **Asset Editor Undo** (`ignite/editor/src/panels/asset_editor_undo.hpp`, `widget_canvas.hpp`):
  - Uses `IAssetSnapshot` (`CaptureAssetSnapshot`) + `AssetSnapshotCommand` (`UpdateAssetUndoTracking`, `MarkSaved()` on save) across all 16 asset editor types (using `WidgetCanvas::SerializeToString()`/`DeserializeFromString()` for UI widgets).
- **Project Settings & Routing** (`editor_layer.cpp`, `project.hpp`):
  - `Ctrl+Z` / `Ctrl+Shift+Z` / `Ctrl+Y` and `Edit -> Undo/Redo` route to the focused Asset Editor tab or active Scene.
  - Project Settings -> `"Editor / Undo"` persists `ProjectInfo::EditorSettings` (`undoHistoryLimit = 200`, `recordSelectionUndo = true`) in `.ixproj` and displays live/projected memory usage.

## 5. Global Illumination & GTAO Tooling (`editor_layer.cpp`, `gi_baker.hpp`)
- **`Lighting` Menu & Status Badge**: `Bake GI`, `Bake Reflection Probes`, `Bake All`, `Clear Baked Data`, `Cancel GI Bake`, `Show GI Probes`, and `Debug Mode` (`GI Diffuse` 9, `GI Specular` 10, `AO` 11, `Probe Weights` 12). The status bar displays a `GI Out of Date - Rebake` button whenever `IsSceneGIOutOfDate(scene)` is true (`ComputeSceneBakeHash`).
- **Scene Renderer Panel**: Shows `GPU Pass Timings (ms)` (`DepthNormalPrepass`, `GTAO`, `SSR`, `SkyIBL`, `ShadowPass`, `ColorPass`, `CompositePass`) and `Global Illumination & AO` overrides (`giModeOverride`, `aoModeOverride`, `enableDepthPrepass`, `enableSpecularAA`, `enableSSR`, `ssrIntensity`, `ssrMaxRoughness`, `showGIProbes`). All `GPUTimer` zones also emit `IGN_PROFILE_PLOT` to Tracy.
- **Graphics Scalability & Decoupled Anti-Aliasing (`GameSettings.ign`)**: `SceneRenderSettings` stores `GraphicsScalability` (`Low`, `Medium`, `High`, `Ultra` for `overall` and categories: `shadows`, `globalIllumination`, `ambientOcclusion`, `reflections`, `resolutionScale`, `postProcessing`) plus an independent `"AntiAliasing"` section (`NONE`, `MSAA`, `FXAA`, `TAA` and their parameters) that does not change when switching scalability presets. Edited via the `Scalability` toolbar popup (`ScenePanel::RenderToolbar`) or Scene Renderer panel, persisted in `<ProjectDir>/GameSettings.ign`, loaded in both `EditorLayer::OnOpenProject` and `RuntimeLayer::OnOpenProject`, and copied by `GamePackager`.
- **Direct Submesh Materials & Component Thumbnails**: `StaticMeshComponent` and `SkeletalMeshComponent` no longer use `overrideMaterials`; submesh materials are read/written directly via `MeshInstance::GetMaterialAssetHandle()` / `SetMaterial()` (falling back to `Renderer::GetDefaultMaterial()`). `ScenePanel` renders Content Browser GPU thumbnails (`ContentBrowserPanel::GetAssetThumbnail`) on Mesh and Material slots.
- **Gizmo First-Click Guard**: Clicking an entity in the viewport while a gizmo operation is active sets `m_Data.blockGizmoUntilMouseRelease = true` until mouse release so the initial selection click never accidentally translates/rotates/scales the entity.

## 6. Rust GPUI Editor, Flat FFI Structs & Input Pipeline
- **Reusable UI Components First (`crates/ignite_editor/src/ui/controls.rs`)**:
  - Always use the shared controls in `crates/ignite_editor/src/ui/controls.rs` (`ui_button`, `icon_button`, `segmented_pill`, `ui_checkbox`, `ui_switch`, `ui_badge`, `color_swatch`, `collapsible_card`, `progress_bar`) and sibling modules in `crates/ignite_editor/src/ui/` (`drag_number`, `text_input`, `asset_slot`, `popover`, `modal`, `scroll_area`, `tree_view`).
  - Never hand-roll ad-hoc local button/toggle/badge helpers (such as `fn small_btn(...)` with hardcoded `.w(px(...))`) inside panel files — fixing or tuning a control in `controls.rs` must automatically propagate to every panel.
  - Reserve fixed square widths (`icon_button`, `mini_button`) strictly for single-icon or single-glyph controls; labeled buttons must always use `ui_button(...)` so padding adapts to text width with zero overflow. If a new variant or size is needed, add it to `controls.rs`.
- **Reusable UI Modules (`crates/ignite_editor/src/ui/`)**:
  - `motion.rs`: snappy entrance/exit-only springs (`SPRING_SNAPPY`, `SPRING_PANEL`, `SPRING_POPUP`).
  - `sidebar_dock.rs` & `dock.rs`: Left/Right/Bottom VSCode/VS pin-unpin flyout sidebars, recursive split docking with globally unique `group_id`s, cross-sidebar drag-and-drop, and `DockNode::open_side_by_side_with`.
  - `stage.rs`: 7 Blender-style stages (`Editing`, `Material`, `Vfx`, `Scripting`, `Animation`, `Compositing`, `Export`) with Left/Right toggleable rail.
  - `thumbnail_cache.rs` & `asset_slot.rs`: shared GPU `AssetThumbnailCache` (8/frame budget), dashed drag-over highlight **only** on compatible asset drags (notified immediately via `overlay::notify_asset_drag_targets`), and click-to-open quick asset picker.
  - `unsaved_assets.rs` & `modal.rs`: unified dirty tracking (C++ assets/scene/project + `CodeEditorPanel` tabs) surfaced via Status Bar popover and 3-action confirmation modals.
  - `code_view.rs` & `panels/code_editor.rs`: `ropey::Rope`-backed C# (primary focus) & Lua 5.4 Code Editor rendered natively with GPUI `TextSystem`/`StyledText`, docked side-by-side with `Viewport` on `.cs`/`.lua` double-click, with `Build C#`, `Open in Visual Studio (.slnx)`, and Lua hot-reload. **Never show raw source code in the Inspector** — display only exposed serialized fields with default values.
  - **Content Browser & Scripts Rule**: Rooted at `{project_directory}` (showing `Assets/` and `Scripts/`). All `.cs`/`.lua` creations are enforced inside `{project_directory}/Scripts` (serialized as `ScriptsPath` in `.ixproj`).
  - **Native Extension Filters & Loading Toast**: Vendored GPUI exposes `FileDialogFilter` and `PathPromptOptions::{filters, starting_directory}` wired to Windows COM `IFileDialog`. Project opening and async asset loading display a bottom-right `LoadingNotificationState` card in `overlay.rs`.
  - **Clean Monochrome UI & Color Discipline**: Keep editor chrome, panels, buttons, counts, metadata/metric badges, and general labels strictly monochrome (`TEXT`, `TEXT_SECONDARY`, `TEXT_MUTED`, neutral `ui_badge(..., None)`). Never apply decorative or "rainbow" accent colors (`ACCENT_*`, `STATUS_INFO`, `STATUS_SUCCESS`, `STATUS_WARNING`) to arbitrary text, counts, buttons, or badges. Reserve color coding strictly for (1) **asset type color codes** (e.g. Content Browser asset type tags/icons, Asset Slot type indicators) and (2) **true destructive/error/warning alerts** (delete buttons, error banners, broken-reference warnings).
  - **Scrollable Modal Bodies**: Whenever placing `scroll_area(..., AxisMode::Vertical, ...)` inside a centered modal dialog, give its wrapper an explicit bounded height derived from `window.viewport_size().height` (e.g. `.h(px(max_body_h)).w_full().overflow_hidden()`) rather than relying only on `.flex_1().max_h(...)`, so GPUI computes a concrete viewport height and mouse-wheel scrolling always works.
- **Flat `#[repr(C)]` FFI over Hot-Path JSON** (`ignite/engine/src/ignite/api/engine_api.h`, `crates/ignite_engine_sys/src/types.rs`, `crates/ignite_editor/src/engine.rs`):
  - Never serialize/parse JSON on per-frame, 250ms status, camera popover, or renderer stats paths. Use flat ABI-checked structs with matching C++ `static_assert(sizeof(...))` and Rust `size_of` unit tests: `IgniteCameraSettings` (64 B), `IgniteRenderSettings` (132 B), `IgniteRenderStats` (1232 B) + `IgniteGpuPassTiming` (72 B), `IgniteEngineStatus` (148 B), `IgniteGIStatus` (20 B), and `IgnitePrefabIsolation` (132 B).
  - Keep `AssetType` (all 43 variants including `CSharpScript`, `VfxEffect`, `SurfaceAudioTable`) and `IgniteAssetHeader` (64 B) ABI parity between `ignite/core/src/ignite/core/asset_types.hpp` / `asset_header.hpp` and `crates/ignite_core/src/asset/asset_types.rs` / `asset_header.rs`.
- **Low-Latency Win32 Input & Camera Pipeline**:
  - `thirdparty/gpui/crates/gpui_platform_windows/src/window/events.rs`: `WM_GPUI_VSYNC_FRAME` calls `drain_pending_input_messages()` before `draw_window` so posted frame messages never starve `WM_KEYUP`/`WM_RBUTTONUP` on heavy scenes.
  - `crates/ignite_editor/src/panels/viewport.rs` & `workspace.rs`: `ViewportPanel` keeps `.track_focus()` for blurring `TextInput`s on click, but `EditorWorkspace::on_global_key_down/up` is the **single** keyboard dispatcher (do not add duplicate key handlers on `ViewportPanel`). Relative camera drags poll deltas once per frame right before `Ignite_Tick(dt)` via `poll_camera_drag()` + `sync_nav_keys()` (`GetAsyncKeyState`), using `Ignite_Input_InjectMouseDelta` and `Ignite_Input_SetRelativeDragActive(true)` so `EditorCamera::UpdateMouseState()` never falls back to stale position subtraction.
  - `Application::Tick()` (`ignite/engine/src/ignite/core/application.cpp`) runs `FileWatcher::Update()` for embedded hot-reload and calls `ResetMouseDelta()` at the **end** of `Tick()` (never the start).
- **C++ Backend Validation & Canonical Extensions** (`ignite/engine/src/ignite/core/path_validator.hpp/.cpp`):
  - `ignite::validation::ValidateProjectName` enforces `^[A-Za-z][A-Za-z0-9_]{1,63}$` and rejects Windows reserved names (`CON`, `NUL`, `COM1-9`, `LPT1-9`).
  - `HasAllowedExtension` and `GetAssetTypeFromExtension` are ASCII case-insensitive. `Ignite_Asset_Create` derives extensions from `GetAssetExtensionFromType`.
  - Enforce `IsPathContainedIn` on asset/folder/prefab/importer destination paths, run `Ignite_Project_New`/`Open` on the main thread, validate schema/name/dir before `CloseActive()`, and report rejections through thread-local `Ignite_GetLastError()`.

## 7. Standardized Native Binary Assets (`IGNA`), `.ixtex`, Zero YAML & JSON Diff Export
- **Unified 64-Byte `IgniteAssetHeader` (`ignite/core/src/ignite/core/asset_header.hpp` & `crates/ignite_core/src/asset/asset_header.rs`)**:
  - Every native binary Ignite asset MUST start with the 64-byte little-endian `IgniteAssetHeader`: `fileMagic[4] = "IGNA"`, canonical 4CC `typeMagic[4]` (`ITEX`, `MESH`, `SKMS`, `SKEL`, `ANIM`, `TERR`, `IMAT`, `MT2D`, `SCEN`, `WRLD`, `PREF`, `IENV`, `WDGT`, `ISPR`, `AN2D`, `AC3D`, `AC2D`, `MONT`, `BLND`, `LOCO`, `ICUE`, `IMIX`, `ISRF`, `IVFX`, `IXSO`, `INPT`, `IACT`, `ICTX`, `IREG`), `formatVersion` (`uint16_t`), `headerSize` (`64`), `flags` (`ZLIB`, `CBOR`, `HAS_EDITOR_META`, `STREAMING_MIPS`), baked `assetHandle` (`uint64_t`), `assetType` (`uint32_t`), `engineVersion`, `payloadOffset`, `payloadSize`, `uncompressedSize`, and `payloadChecksum` (IEEE 802.3 CRC32).
  - Never invent ad-hoc top-level file magics or leave `FileHeader` unused. Maintain C++/Rust ABI parity (`static_assert(sizeof(IgniteAssetHeader) == 64)` and Rust `size_of` test, plus all 43 `AssetType` variants).
- **Zero YAML Anywhere (Pure JSON Only for Human-Readable Files)**:
  - `yaml-cpp`, `serde_yaml`, and `scripts/thirdparty_scripts/yaml-cpp.lua` are completely removed from IgniteEngine (no YAML emitters, parsers, or fallbacks).
  - **Human-Readable Text (Pure JSON / Code)**: `.ixproj`, `GameSettings.ign`, Editor UI/dock layout & user preferences, `.cs`, `.lua`, `.hlsl`, `.rml`/`.html`, `.rcss`/`.css`.
  - **Native Binary (`IGNA`) — ALL Engine Assets (No Legacy Fallback)**:
    - **Tier A (22 types via `IGNA` + CBOR + optional Zlib in `Serializer::SerializeBinary` / `SerializeBinaryWithMagic`)**: `Material` (`IMAT`), `Material2D` (`MT2D`), `Scene` (`SCEN`), `WorldAsset` (`WRLD`), `Prefab` (`PREF`), `WidgetCanvas` (`WDGT`, keeping `SerializeToString()` JSON for undo snapshots), `SpriteSheet` (`ISPR`), `Animation2D` (`AN2D`), `AnimatorController` (`AC3D`), `AnimatorController2D` (`AC2D`), `AnimationMontage` (`MONT`), `BlendSpace` (`BLND`), `LocomotionController` (`LOCO`), `SoundCue` (`ICUE`), `AudioMixer` (`IMIX`), `SurfaceAudioTable` (`ISRF`), `VfxEffect` (`IVFX`), `ScriptableObject` (`IXSO`), `InputMapping` (`INPT`), `InputAction` (`IACT`), `InputMappingContext` (`ICTX`), `.meta` sidecars (`AssetType::Metadata`), and `AssetRegistry.ixreg` (`IREG`).
    - **Tier B (Packed Binary with 64B `IGNA` Header + CRC32 + Atomic Write)**: `.ixtex` (`ITEX`), `.mesh` (`MESH`), `.skmesh` (`SKMS`), `.ixskel` (`SKEL`), `.ixanim` (`ANIM`), and `.ter` (`TERR` with absolute tile offsets).
    - **Rust `ignite_core` Parity**: `crates/ignite_core` reads/writes `IGNA`+CBOR+Zlib (`ciborium` + `flate2`) via `encode_igna_cbor_bytes` / `decode_igna_cbor_bytes`, supporting binary `SceneFile` and `AssetRegistryFile` alongside human-readable JSON export.
- **Deterministic Git-Diff Export (`AssetJsonExporter`)**:
  - `ignite/engine/src/ignite/serializer/asset_json_exporter.hpp/.cpp` (and C FFI `Ignite_Asset_ExportToJsonFile` / `Ignite_Asset_ExportToJsonString`) exports ALL Tier A & Tier B `IGNA` binary assets (CBOR/`IREG`, `.ixtex`, `.ter`, `.mesh`, `.skmesh`, `.ixskel`, `.ixanim`, generic binary) and plain JSON text files to canonical sorted-key (`nlohmann::json`), 2-space indented JSON (`"$schema": "ignite.asset.export.v1"`) for Unreal-style git diffing.
- **Native Binary `.ixtex` Texture Pipeline (`thirdparty/bc7enc_rdo`, `texture_compressor.hpp/.cpp`, `ixtex_format.hpp/.cpp`)**:
  - Never copy raw `.png`/`.jpg`/`.tga`/`.exr`/`.hdr`/`.dds` source images into `Assets/` during import; cook them into `.ixtex` (`IGNA` / `ITEX`) using `bc7enc_rdo` (compiled with speed optimization even in Debug) with auto-selected GPU block compression (`DefaultColor` -> BC1/BC7 sRGB, `ColorAlpha` -> BC7 sRGB, `NormalMap` -> BC5, `MaskLinear` -> BC4, `ORMPacked` -> BC7 UNORM, `HDR` -> `RGBA16_SFLOAT`, `UI2D` -> uncompressed `RGBA8`), and zero-reencode passthrough for `.dds`.
  - Bake sampler/format metadata into the `.ixtex` header (no `.meta` sidecars) and store tail mips (`<= 64x64`) immediately after the mip table for single-read bootstrapping (`IxTexIO::ReadHeaderAndTail`) and O(1) offset-based `TextureStreamer` promotion (`IxTexIO::ReadMipRange`). Keep external source path/hash in the optional Editor Footer for lossless re-import; `AssetPackager` strips the editor footer via `IxTexIO::StripEditorFooterInMemory` before writing pack files.

## 8. Verification
Run the targeted C++ and Rust regression suites after modifying any of the subsystems above:
```powershell
Push-Location D:\Dev\IgniteEngine\bin\Debug
.\Ignite.Test.exe --gtest_filter="PathValidatorAndExtensionTests*:InputDeltaPreservationTests*:SceneRenderSettingsIsolationTests*:AssetImporterUniqueNaming*:SceneHierarchy*:SceneDuplication*:UndoRedoSystem*:WidgetCanvasUndo*:ThumbnailsAndWatcher*"
$code = $LASTEXITCODE
Pop-Location
if ($code -ne 0) { exit $code }
cargo test --manifest-path D:\Dev\IgniteEngine\crates\Cargo.toml -p ignite_engine_sys -p ignite_editor
```

