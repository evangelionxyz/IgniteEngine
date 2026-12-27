import type { DocPageContent } from "./types";
import { CodeBlock } from "../components/CodeBlock";
import { DataTable } from "../components/DataTable";
import { Accordion } from "../components/Accordion";
import {
  ScgiCascadeMultiBounceDiagram,
  ScgiKeyDiagram,
  ScgiPipelineDiagram,
} from "../components/ScgiDiagrams";

interface StepMetaProps {
  items: { k: string; v: string }[];
}

function StepMeta({ items }: StepMetaProps) {
  return (
    <dl className="my-4 grid grid-cols-1 border border-[var(--border)] bg-[var(--surface)] text-[13px] sm:grid-cols-2 lg:grid-cols-4">
      {items.map((item, idx) => (
        <div
          key={item.k}
          className={`px-3.5 py-2.5 ${idx < items.length - 1 ? "border-b border-[var(--border)] lg:border-r lg:border-b-0" : ""} ${
            idx === 0 ? "sm:border-r" : ""
          } ${idx === 2 ? "sm:border-r sm:border-b-0" : ""}`}
        >
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">{item.k}</dt>
          <dd className="m-0 mt-1 break-words font-[var(--font-mono)] text-[13px] text-[var(--ink)]">
            {item.v}
          </dd>
        </div>
      ))}
    </dl>
  );
}

export const SCGI_DOC_PAGE: DocPageContent = {
  slug: "scgi",
  title: "5D World-Space Patch SCGI",
  lead: "Compute-first, zero-bake Surface Cache Global Illumination (ignite::SCGISystem) decoupled from viewport resolution, backed by hardware RayQuery or GPU Compute HLBVH.",
  toc: [
    { id: "scgi-overview", label: "Architecture overview" },
    { id: "scgi-source-map", label: "Source file map" },
    { id: "scgi-structs", label: "Data structures & VRAM" },
    { id: "scgi-key", label: "5D spatial hash & key" },
    { id: "scgi-cascades-mb", label: "Cascades, feedback & resolve" },
    { id: "scgi-steps", label: "Step-by-step pipeline" },
    { id: "scgi-step-0", label: "0. Accel & CDF", level: 3 },
    { id: "scgi-step-1", label: "1. Patch clear", level: 3 },
    { id: "scgi-step-2", label: "2. Defrag & drain", level: 3 },
    { id: "scgi-step-3", label: "3. Patch alloc", level: 3 },
    { id: "scgi-step-4", label: "4. Light hit pool", level: 3 },
    { id: "scgi-step-5", label: "5. Patch ray trace", level: 3 },
    { id: "scgi-step-6", label: "6. 3-stage filter", level: 3 },
    { id: "scgi-step-7", label: "7. Screen resolve", level: 3 },
    { id: "scgi-step-8", label: "8. Temporal & A-Trous", level: 3 },
    { id: "scgi-step-9", label: "9. Upsample & OpenPBR", level: 3 },
    { id: "scgi-presets", label: "Scalability presets" },
    { id: "scgi-debug", label: "Debug modes 13–17" },
    { id: "scgi-guardrails", label: "Hardware guardrails" },
    { id: "scgi-tests", label: "Build & test suite" },
  ],
  body: (
    <>
      <dl className="mb-7 grid grid-cols-2 border border-[var(--border)] bg-[var(--surface)] sm:grid-cols-4">
        <div className="border-r border-b border-[var(--border)] px-4 py-3 sm:border-b-0">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Hash capacity</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            131,072 slots
          </dd>
        </div>
        <div className="border-b border-[var(--border)] px-4 py-3 sm:border-r sm:border-b-0">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">World cascades</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            4 nested levels
          </dd>
        </div>
        <div className="border-r border-[var(--border)] px-4 py-3">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Normal bins</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            14 (6 card + 8 oct)
          </dd>
        </div>
        <div className="px-4 py-3">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Trace backends</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            HW RayQuery / HLBVH
          </dd>
        </div>
      </dl>

      <h2 id="scgi-overview">Architecture overview</h2>
      <p>
        Unlike offline lightmaps or card/SDF baking pipelines, SCGI allocates world-space diffuse irradiance patches on demand from the half-resolution depth/normal prepass and caches L1 spherical harmonics (<code>SCGIPatchSHL1</code>) inside a direct-indexed 128K open-addressing hash table. Because rays are traced per active world-space patch instead of per screen pixel, ray-tracing cost is decoupled from output resolution and remains temporally persistent across camera rotation and movement.
      </p>
      <ul>
        <li><strong>Zero offline baking:</strong> Static submeshes are pooled directly at LOD 0 into dynamic vertex/index buffers with CPU 8-bin SAH BLASes and either hardware TLAS (<code>VK_KHR_ray_query</code> / DXR 1.1) or GPU Compute HLBVH.</li>
        <li><strong>Single-word lock-free addressing:</strong> Direct-indexed slots enforce <code>patchIdx == slotIdx</code> with a single 32-bit atomic key (<code>keyLo</code>), eliminating 2-word CAS races and free-stack exhaustion.</li>
        <li><strong>Non-ping-pong canonical cache:</strong> <code>PatchSH[0]</code> stores persistent temporal EMA history while <code>PatchSH[1]</code> stores the spatially filtered L1 irradiance read by multi-bounce ray tracing, screen resolve, and debug views.</li>
        <li><strong>Full alpha-cutout &amp; terrain support:</strong> Masked foliage and chains use hardware <code>FORCE_NON_OPAQUE</code> candidates with mip-0 bindless alpha testing, and heightfield terrains are ray-marched analytically via <code>SCGI_TraceTerrain</code>.</li>
      </ul>
      <ScgiPipelineDiagram />

      <h2 id="scgi-source-map">Source file map</h2>
      <DataTable
        caption="Active 5D Patch SCGI implementation files"
        headers={["Path", "Layer", "Role"]}
        rows={[
          [<code>ignite/engine/src/ignite/graphics/gi/scgi_types.hpp</code>, "C++", "Constants, byte-exact GPU structs (static_assert), and CPU hash/normal mirrors."],
          [<code>ignite/engine/src/ignite/graphics/gi/scgi_system.{"{hpp,cpp}"}</code>, "C++", "Orchestrates compute dispatches, barriers, CB ring buffer (8 slots), lighting change detection, and SCGIViewState."],
          [<code>ignite/engine/src/ignite/graphics/gi/scgi_patch_cache.{"{hpp,cpp}"}</code>, "C++", "Owns hash table, metadata, active list/stamps, bounce queue, and PatchSH[0/1/Raw] buffers."],
          [<code>ignite/engine/src/ignite/graphics/gi/scgi_scene_accel.{"{hpp,cpp}"}</code>, "C++", "Dynamic LOD 0 mesh pooling, BLAS/TLAS creation (NRI RayTracing), emissive extraction, and terrain descriptor."],
          [<code>ignite/engine/src/ignite/graphics/gi/scgi_hlbvh.{"{hpp,cpp}"}</code>, "C++", "CPU 8-bin SAH BLAS builder, emissive CDF normalization, and GPU Compute HLBVH TLAS dispatcher."],
          [<code>ignite/engine/src/ignite/graphics/renderer/iscene_renderer.cpp</code>, "C++", "SceneRenderSettings::ApplyIndividualScalability() presets (Low/Medium/High/Ultra)."],
          [<code>ignite/editor/resources/shaders/include/scgi_common.hlsli</code>, "HLSL", "Byte-exact struct mirrors, SH L1 helpers, cosine convolution, WangHash, firefly clamping."],
          [<code>ignite/editor/resources/shaders/include/scgi_hash.hlsli</code>, "HLSL", "32-bit key packing, cascade selection, 14-bin normal quantizer, single-exit probe loops."],
          [<code>ignite/editor/resources/shaders/include/scgi_trace.hlsli</code>, "HLSL", "Unified SCGI_TraceScene / SCGI_TraceAnyHit (RayQuery + HLBVH), mip-0 alpha test, terrain march."],
          [
            <div className="flex flex-col gap-1">
              <code>ignite/editor/resources/shaders/include/scgi_light_pool_impl.hlsli</code>
              <code>ignite/editor/resources/shaders/include/scgi_patch_trace_impl.hlsli</code>
              <code>ignite/editor/resources/shaders/include/scgi_debug_view_impl.hlsli</code>
            </div>,
            "HLSL",
            "Shared implementations compiled twice for *_rt.compute.hlsl and *_bvh.compute.hlsl entry points.",
          ],
          [
            <div className="flex flex-col gap-1">
              <code>ignite/editor/resources/shaders/scgi_hlbvh_build.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_patch_clear.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_patch_defrag.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_patch_alloc.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_patch_filter.compute.hlsl</code>
            </div>,
            "HLSL",
            "World-space acceleration structure and patch cache maintenance passes (Steps 0–3, 6).",
          ],
          [
            <div className="flex flex-col gap-1">
              <code>ignite/editor/resources/shaders/scgi_screen_resolve.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_screen_denoise.compute.hlsl</code>
              <code>ignite/editor/resources/shaders/scgi_screen_upsample.compute.hlsl</code>
            </div>,
            "HLSL",
            "Screen-space resolve, temporal reprojection, A-Trous filter, and joint bilateral upsample (Steps 7–9).",
          ],
          [<code>ignite/editor/resources/shaders/include/lighting.hlsli</code>, "HLSL", "Samples bindless scgiDiffuseTextureIndex into OpenPBR diffuse indirect lighting."],
          [<code>crates/ignite_editor/src/panels/scene_renderer.rs</code>, "Rust", "Editor UI panel exposing SCGI controls, tracer selection, and debug views 13–17."],
          [<code>ignite/test/src/scgi_tests.cpp</code>, "Test", "19 GoogleTest unit & GPU readback tests (including Sponza masked poles & back-corridor smoothness)."],
        ]}
      />

      <h2 id="scgi-structs">Data structures &amp; VRAM budget</h2>
      <p>
        Every GPU struct in <code>scgi_types.hpp</code> is 16-byte aligned and verified by <code>static_assert</code> to match <code>include/scgi_common.hlsli</code> byte-for-byte.
      </p>
      <DataTable
        caption="GPU structures & fixed cache allocation footprint"
        headers={["Struct", "Size", "Capacity / Scope", "Fixed VRAM", "Key fields & notes"]}
        numericCols={[1, 3]}
        rows={[
          [<code>SCGIVertex</code>, "32 B", "Dynamic pool", "Scene", "pos, u, normal, v — compact LOD 0 hit attribute interpolation."],
          [<code>SCGIMeshInstanceGPU</code>, "192 B", "Up to 2,048", "384 KB", "worldMatrix, invWorldMatrix, baseColorFactor (.a = effective cutoff if Masked), emissiveAndLum, pool offsets, bindless indices, materialFlags."],
          [<code>SCGIBVHNode</code>, "32 B", "BLAS pool", "Scene", "boundsMin, leftFirst, boundsMax, triCount. Leaf when triCount > 0."],
          [<code>SCGITLASNode</code>, "48 B", "2 * N - 1", "192 KB", "GPU HLBVH binary radix node with parent link for atomic bottom-up AABB refit."],
          [<code>SCGIInstanceAABB</code>, "32 B", "Up to 2,048", "64 KB", "World AABB input fed into HLBVH Morton code generation (Mode 0)."],
          [<code>SCGIEmissiveTriGPU</code>, "64 B", "4,096 max", "256 KB", "World triangle vertices, area, normalized cdf, pdf, radiance."],
          [<code>SCGILightHitPoint</code>, "48 B", "8,192 max", "384 KB", "Lit point/spot surface hit for 8-candidate bidirectional RIS reconnection."],
          [<code>SCGIPatchHashSlot</code>, "16 B", "131,072", "2.00 MB", "keyLo == 0 empty, 0xFFFFFFFF tombstone. patchIdx == slotIdx."],
          [<code>SCGIPatchMeta</code>, "32 B", "131,072", "4.00 MB", "worldPos, lastFrameSeen, worldNormal, sampleCount."],
          [<code>SCGIPatchSHL1</code>, "64 B", "131,072 × 3", "24.00 MB", "PatchSH[0] (EMA), PatchSH[1] (filtered), PatchSHRaw (trace/scratch)."],
          [<code>GPUTerrainSDFDesc</code>, "48 B", "1 (CB)", "CB", "worldOrigin, worldSize, maxHeight, heightmap & splat bindless indices."],
        ]}
      />
      <p>
        Including auxiliary index buffers (<code>ActiveList</code>, <code>ActiveStamp</code>, and <code>FreeStack</code> at 512 KB each = 1.50 MB), the fixed patch cache occupies roughly <strong>31.5 MB</strong> of VRAM regardless of viewport resolution.
      </p>
      <p>
        Material flags in <code>SCGIMeshInstanceGPU::materialFlags</code> drive TLAS intersection behavior and alpha testing: <code>SCGI_MAT_FLAG_DOUBLE_SIDED = 1</code>, <code>SCGI_MAT_FLAG_ALPHA_CUTOUT = 2</code>, and <code>SCGI_MAT_FLAG_EMISSIVE = 4</code>. For <code>MaterialType::Masked</code>, the CPU pre-scales the effective alpha cutoff into <code>baseColorFactor.a</code>:
      </p>
      <CodeBlock
        label="Effective alpha cutoff encoding"
        language="cpp"
        code={`effCutoff = clamp(rawCutoff / max(g.baseColorFactor.a, 1e-4f), 0.01f, 0.999f);`}
      />

      <Accordion
        heading="HLSL struct definitions & constants"
        items={[
          {
            id: "scgi-consts",
            title: "Core constants & material flags",
            meta: "scgi_common.hlsli",
            content: (
              <CodeBlock
                label="include/scgi_common.hlsli — Constants"
                language="hlsl"
                code={`#define SCGI_HASH_CAPACITY     131072u
#define SCGI_MAX_PATCHES       131072u
#define SCGI_NUM_CASCADES      4u
#define SCGI_MAX_LIGHT_POOL    8192u
#define SCGI_MAX_EMISSIVE_TRIS 4096u
#define SCGI_INVALID_INDEX     0xFFFFFFFFu

#define SCGI_MAT_FLAG_DOUBLE_SIDED 1u
#define SCGI_MAT_FLAG_ALPHA_CUTOUT 2u
#define SCGI_MAT_FLAG_EMISSIVE     4u`}
              />
            ),
          },
          {
            id: "scgi-patch-structs",
            title: "Patch cache structs (SCGIPatchHashSlot, SCGIPatchMeta, SCGIPatchSHL1)",
            meta: "112 B combined",
            content: (
              <>
                <p>
                  <code>SCGIPatchSHL1</code> follows the engine's Y-up L1 spherical harmonics ordering in <code>sh.hlsli</code>: <code>(Y00, Y1-1(y), Y10(z), Y11(x))</code>. Unconvolved radiance SH is multiplied by <code>kConv = (1, 2/3, 2/3, 2/3)</code> in Step 6a to produce diffuse irradiance divided by π.
                </p>
                <CodeBlock
                  label="include/scgi_common.hlsli — Patch structs"
                  language="hlsl"
                  code={`// 16 bytes: keyLo == 0 empty, keyLo == 0xFFFFFFFF tombstone
struct SCGIPatchHashSlot {
    uint keyLo;
    uint keyHi;
    uint patchIndex;
    uint _pad;
};

// 32 bytes
struct SCGIPatchMeta {
    float3 worldPos;
    uint   lastFrameSeen;
    float3 worldNormal;
    uint   sampleCount;
};

// 64 bytes (mirrors sh.hlsli L1 ordering)
struct SCGIPatchSHL1 {
    float4 cR;   // Y00, Y1-1(y), Y10(z), Y11(x)
    float4 cG;
    float4 cB;
    float4 meta; // x = variance, y = valid (0/1), z = sampleCount, w = cascade
};`}
                />
              </>
            ),
          },
          {
            id: "scgi-geom-structs",
            title: "Geometry & lighting structs (SCGIMeshInstanceGPU, SCGIEmissiveTriGPU, SCGILightHitPoint)",
            meta: "304 B",
            content: (
              <CodeBlock
                label="include/scgi_common.hlsli — Instance and lighting structs"
                language="hlsl"
                code={`struct SCGIMeshInstanceGPU {
    float4x4 worldMatrix;
    float4x4 invWorldMatrix;
    float4   baseColorFactor; // .a = effCutoff for Masked materials
    float4   emissiveAndLum;  // rgb = linear emissive, w = emissionLuminance
    uint     vertexOffset, indexOffset, blasNodeOffset, blasTriOffset;
    int      albedoTexIndex, emissiveTexIndex;
    uint     materialFlags, entityId;
};

struct SCGIEmissiveTriGPU {
    float3 v0; float area;
    float3 v1; float cdf;
    float3 v2; float pdf;
    float3 radiance; uint instanceIndex;
};

struct SCGILightHitPoint {
    float3 worldPos; float pdf;
    float3 worldNormal; uint lightType; // 0 = point, 1 = spot
    float3 radiance; float valid;
};`}
              />
            ),
          },
        ]}
      />

      <h2 id="scgi-key">5D spatial hash grid &amp; 32-bit key packing</h2>
      <p>
        Each patch is addressed by a 5-tuple <code>(cx, cy, cz, cascade, normalBin)</code> packed into a single 32-bit atomic integer <code>keyLo</code> (<code>keyHi = 0</code>). Packing <code>normalBin + 1</code> into the top 4 bits produces values in <code>[1..14]</code>, mathematically guaranteeing a valid key can never collide with <code>SCGI_KEY_EMPTY (0x00000000)</code> or <code>SCGI_KEY_TOMBSTONE (0xFFFFFFFF)</code>.
      </p>
      <ScgiKeyDiagram />
      <ul>
        <li><strong>Cascade level (<code>SCGI_SelectCascade</code>):</strong> Computes Chebyshev distance <code>maxDist = max(|worldPos - camPos|)</code>. Inside <code>baseHalfExtent</code> selects cascade <code>0</code>; outside selects <code>min(ceil(log2(maxDist / baseHalfExtent)), activeCascades - 1)</code>. Cell size doubles per level: <code>cellSize = max(baseCellSize, 0.05) * (1 &lt;&lt; cascade)</code>.</li>
        <li><strong>Cell boundary nudge:</strong> Positions are shifted by <code>biasedPos = worldPos + n * (cellSize * 0.02)</code> so axis-aligned walls and floors sitting exactly on grid planes never Z-fight between adjacent cells.</li>
        <li><strong>14-bin normal quantization (<code>SCGI_QuantizeNormal14</code>):</strong> Snaps to 6 cardinal axis bins <code>[0..5]</code> when <code>maxAxis &gt; 0.78 || (maxAxis - minAxis) &gt; 0.45</code>; otherwise encodes the 8 octant diagonal signs into <code>[6..13]</code>.</li>
        <li><strong>Linear probing:</strong> <code>SCGI_WangHash(key) &amp; (131072 - 1)</code> with up to <code>SCGI_MAX_PROBES = 64</code> linear probes. Both lookup and insert use a single-exit <code>done</code> flag loop to prevent AMD LLPC <code>OpSwitch</code> / multi-exit <code>OpPhi</code> miscompilation across atomics.</li>
      </ul>
      <CodeBlock
        label="include/scgi_hash.hlsli — Pack key & single-exit atomic probe"
        language="hlsl"
        code={`static uint SCGI_PackKeyFromCell(int3 cell, uint cascade, uint normalBin)
{
    return (uint(cell.x) & 0x1FFu)
        | ((uint(cell.y) & 0xFFu) << 9u)
        | ((uint(cell.z) & 0x1FFu) << 17u)
        | ((cascade & 0x3u) << 26u)
        | (((normalBin + 1u) & 0xFu) << 28u);
}

static uint SCGI_HashLookup(StructuredBuffer<SCGIPatchHashSlot> table, uint key)
{
    uint result = SCGI_INVALID_INDEX;
    bool done = false;
    uint baseSlot = SCGI_HashKey32(key);
    [loop]
    for (uint i = 0u; i < SCGI_MAX_PROBES && !done; ++i)
    {
        uint slotIdx = (baseSlot + i) & SCGI_HASH_MASK;
        uint cur = table[slotIdx].keyLo;
        if (cur == SCGI_KEY_EMPTY)  done = true;
        else if (cur == key)      { result = slotIdx; done = true; }
    }
    return result;
}`}
      />

      <h2 id="scgi-cascades-mb">Cascades, multi-bounce feedback &amp; resolve ladder</h2>
      <p>
        Three invariants guarantee stable world-space convergence without ping-pong history loss or black silhouette holes: four nested camera-centered cascades scale cell resolution smoothly with distance, permanent buffer ownership separates temporal EMA (<code>PatchSH[0]</code>) from spatially filtered multi-bounce reads (<code>PatchSH[1]</code>), and Step 7 falls back cleanly across six lookup tiers down to sky SH.
      </p>
      <ScgiCascadeMultiBounceDiagram />

      <h2 id="scgi-steps">Step-by-step frame pipeline</h2>
      <p>
        Each frame invokes <code>SCGISystem</code> passes in strict order with explicit NRI buffer/texture barriers ensuring zero SRV/UAV aliasing.
      </p>

      <h3 id="scgi-step-0">Step 0 — Acceleration structure &amp; emissive CDF</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchAccelUpdate" },
          { k: "Fallback shader", v: "scgi_hlbvh_build.compute.hlsl" },
          { k: "Threadgroup", v: "[numthreads(64, 1, 1)]" },
          { k: "Instance cap", v: "2,048 TLAS / 4,096 Emissive" },
        ]}
      />
      <p>
        Collects visible static submeshes at <strong>LOD 0</strong> into persistent host-upload pools (<code>m_VertexPool</code>, <code>m_IndexPool</code>) alongside a CPU 8-bin SAH BLAS (<code>SCGIHLBVH</code>). Emissive triangles without emissive textures are accumulated into a power-weighted CDF via <code>SCGIHLBVH::BuildEmissiveCDF</code>. Active terrain components populate <code>GPUTerrainSDFDesc</code>.
      </p>
      <ul>
        <li><strong>Hardware RayQuery TLAS:</strong> BLAS geometries are built with <code>BottomLevelGeometryBits::NONE</code> so per-instance flags control opacity dynamically: <code>FORCE_NON_OPAQUE | TRIANGLE_CULL_DISABLE</code> for <code>MaterialType::Masked</code>, <code>FORCE_OPAQUE | TRIANGLE_CULL_DISABLE</code> for double-sided meshes, and <code>FORCE_OPAQUE</code> for standard opaque geometry.</li>
        <li><strong>Compute HLBVH TLAS fallback:</strong> Executes 5 shader modes: <strong>Mode 0</strong> 30-bit Morton codes + clear refit flags, <strong>Mode 1</strong> bitonic sort, <strong>Mode 2</strong> Karras (2012) parallel binary radix tree, <strong>Mode 3</strong> bottom-up atomic AABB refit, and <strong>Mode 4</strong> trivial 0/1-instance tree.</li>
      </ul>

      <h3 id="scgi-step-1">Step 1 — Patch clear &amp; dynamic lighting reactivity</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGIPatchCache::ClearIfNeeded" },
          { k: "Shader", v: "scgi_patch_clear.compute.hlsl" },
          { k: "Threadgroup", v: "[numthreads(64, 1, 1)]" },
          { k: "Registers", v: "b0, u0..u8" },
        ]}
      />
      <p>
        Before clearing, <code>SCGISystem::UpdateLightingChangeState</code> hashes direct + emissive light power and compares against the previous frame:
      </p>
      <ul>
        <li><strong>Mode 0 (per-frame):</strong> Resets only <code>u_ActiveCount[0] = 0</code> while keeping <code>u_FreeCounter[0]</code> intact so Step 2 can drain the bounce allocation queue written by the previous frame.</li>
        <li><strong>Mode 1 (full reset):</strong> Zeros hash slots, metadata, stamps, bounce stack, and all SH buffers on scene reload or cache reset.</li>
        <li><strong>Mode 2 (SH-only flush):</strong> Triggered when direct light drops to zero or total lighting power drops by <strong>&gt; 65%</strong>. Preserves hash topology while clearing <code>PatchSH0/1/Raw</code>, sets <code>m_ZeroBounceFrames = 2</code> (<code>alphaMin = 1.0</code>, bounce scale <code>0.0</code>), and sets <code>m_LightingAdaptFrames = 6</code>. Other light edits trigger <code>m_LightingAdaptFrames = 12</code> (<code>alphaMin &gt;= 0.40</code>).</li>
      </ul>

      <h3 id="scgi-step-2">Step 2 — Rolling defrag &amp; bounce queue drain</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGIPatchCache::DispatchDefrag" },
          { k: "Shader", v: "scgi_patch_defrag.compute.hlsl" },
          { k: "Threadgroup", v: "[numthreads(64, 1, 1)]" },
          { k: "Registers", v: "b0, u0..u8" },
        ]}
      />
      <ol>
        <li><strong>Bounce queue drain:</strong> Reads up to <code>min(u_FreeCounter[0], 1024)</code> off-screen bounce patches pushed by the previous frame's Step 5, deduplicates via <code>InterlockedExchange(u_ActiveStamp[bIdx], frameIdx + 1)</code>, updates <code>lastFrameSeen</code>, and appends them to <code>u_ActiveList</code>.</li>
        <li><strong>Rolling sweep:</strong> Scans <code>defragBudget</code> slots per frame starting at a rolling cursor (default <code>16,384</code> slots/frame = full 128K sweep every 8 frames).</li>
        <li><strong>Eviction criteria:</strong> Evicts a slot if <code>age &gt; evictionFrames</code>, <code>staleUntraced</code> (<code>sampleCount == 0 &amp;&amp; age &gt; 8</code>), <code>wrongCascade &amp;&amp; age &gt; 4</code>, or <code>outOfRange</code> (<code>maxDist &gt; outerExtent</code>). Writes <code>SCGI_KEY_EMPTY</code> if the next slot is empty, else <code>SCGI_KEY_TOMBSTONE</code>, and zeros <code>PatchSH0/1</code>, <code>sampleCount</code>, and <code>ActiveStamp</code>.</li>
      </ol>

      <h3 id="scgi-step-3">Step 3 — Half-res visible patch allocation</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGIPatchCache::DispatchAlloc" },
          { k: "Shader", v: "scgi_patch_alloc.compute.hlsl" },
          { k: "Dispatch", v: "ceil(hW/8) × ceil(hH/8) × 1" },
          { k: "Registers", v: "b0, t0..t1, u0..u7" },
        ]}
      />
      <p>
        Thread <code>(0, 0)</code> resets <code>u_FreeCounter[0] = 0</code> safely after the Step 2 drain barrier. A rotating 2×2 sub-pixel jitter <code>(frameIdx &amp; 1, (frameIdx &gt;&gt; 1) &amp; 1)</code> visits every full-resolution pixel over 4 frames:
      </p>
      <ul>
        <li>Reconstructs <code>worldPos</code> and octahedral normal from the depth/normal prepass, flipping <code>N</code> to face the camera.</li>
        <li>Inserts or finds the slot with lock-free <code>SCGI_HashFindOrInsert</code> and marks <code>u_ActiveStamp[patchIdx] = frameIdx + 1</code>.</li>
        <li>On first insert, zeros <code>PatchSH0</code> and <code>PatchSH1</code> and writes initial metadata. Once per active patch per frame (<code>prevStamp != stampVal</code>), refreshes <code>worldPos</code>, <code>worldNormal</code>, and <code>lastFrameSeen</code> so rays never stay anchored inside crevices or masked leaf pixels, then appends <code>patchIdx</code> to <code>u_ActiveList</code>.</li>
      </ul>

      <h3 id="scgi-step-4">Step 4 — Local-light hit pool (optional)</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchLightHitPool" },
          { k: "Shaders", v: "scgi_light_pool_{rt,bvh}.compute.hlsl" },
          { k: "Condition", v: "enableRIS && localLights > 4" },
          { k: "Pool budget", v: "1,024 rays/light (cap 8,192)" },
        ]}
      />
      <p>
        Skipped automatically when there are 1–4 point/spot lights: direct per-hit evaluation inside Step 5 produces cleaner irradiance without <code>1/d²</code> RIS fireflies on small scenes such as Cornell Box. When <code>localLights &gt; 4</code>, traces uniform sphere rays (point lights) or cone rays (spot lights) and stores lit hit positions, normals, directional PDFs, and outgoing diffuse radiance into <code>m_LightHitPoolBuf</code>.
      </p>

      <h3 id="scgi-step-5">Step 5 — Multi-bounce patch ray trace</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchTraceAndFilter" },
          { k: "Shaders", v: "scgi_patch_trace_{rt,bvh}.compute.hlsl" },
          { k: "Dispatch", v: "ceil(131072 / 64) = 2,048 groups" },
          { k: "Registers", v: "b0..b3, t0..t12, u0..u4, s0..s1" },
        ]}
      />
      <p>
        Dispatches across active patches (threads past <code>t_ActiveCount[0]</code> exit immediately). Runs <code>numIters = (bounceCount &gt;= 4) ? 3 : (bounceCount == 3 ? 2 : 1)</code> iterations with subsequent bounce iterations tracing <code>max(2, raysPerPatch / 2)</code> rays and <code>bounceScale = 0.85</code> (iter 0 uses <code>1.0</code>).
      </p>
      <ul>
        <li><strong>Warm-up ray boost:</strong> Fresh patches (<code>sampleCount &lt; 16</code>) trace <code>min(baseRays * warmUpMult, 16)</code> rays to converge quickly after camera cuts or disocclusions.</li>
        <li><strong>Stratified golden-angle hemisphere:</strong> Samples <code>u0 = (r + rand) / N</code> and <code>u1 = frac(jPhi + r * 0.61803398875 + jitter)</code> uniformly over the upper hemisphere, projecting into L1 SH with analytical weight <code>2π / validRays</code>.</li>
        <li><strong>Bias &amp; backface handling:</strong> Cascade-scaled ray origin bias <code>clamp(cellSize * 0.12, 0.03, 0.20)</code>, sun shadow bias <code>max(0.04, cellSize * 0.10)</code>. Short-range interior backface hits (<code>!hit.isFrontFace &amp;&amp; hit.t &lt; cellSize * 0.5</code>) re-trace past the wall once and skip if still trapped.</li>
        <li><strong>Unified tracing &amp; alpha cutout:</strong> Hardware <code>RayQuery</code> tests <code>CANDIDATE_NON_OPAQUE_TRIANGLE</code> via <code>SCGI_AlphaTestCandidate</code> at mip 0 using <code>NonUniformResourceIndex(SafeBindlessIndex(...))</code>; software HLBVH uses a 2-level stack traversal plus 24-step/4-bisection <code>SCGI_TraceTerrain</code>.</li>
        <li><strong>Radiosity evaluation:</strong> Sums emissive hit (balance-heuristic MIS weighted when explicit emissive sampling is active), direct sun shadow ray, direct local lights (when RIS is off) or 8-candidate RIS reconnection (when RIS is on), explicit emissive triangle CDF binary search (14 steps), sky fallback (<code>SCGI_SampleSkyRadiance</code>), and <code>EvalBounceFromPrevCache</code> from canonical <code>PatchSH[1]</code> (with <code>cascade + 1</code> fallback and off-screen <code>BouncePatchAlloc</code> enqueueing up to 1,024 slots). Clamps single-ray luminance to <code>clamp(sunIntensity * 0.25, 10.0, 16.0)</code>.</li>
      </ul>
      <CodeBlock
        label="include/scgi_patch_trace_impl.hlsli — Stratified rays & backface continuation"
        language="hlsl"
        code={`float rayBias = clamp(cellSize * 0.12f, 0.03f, 0.20f);
float maxRayLum = clamp(g_SunColor.w * 0.25f, 10.0f, 16.0f);

[loop]
for (uint r = 0u; r < numRays; ++r)
{
    float u0 = (float(r) + SCGI_Rand01(rng)) / float(numRays);
    float u1 = frac(jPhi + float(r) * 0.61803398875f
        + (SCGI_Rand01(rng) - 0.5f) * (0.5f / float(numRays)));
    float3 rd = SampleUniformHemisphere(float2(u0, u1), N);

    SCGIRayHit hit = SCGI_TraceScene(ro, rd, 0.02f, maxDist, instCount, tlasRoot, g_Terrain);
    if (hit.hit && !hit.isFrontFace && hit.t < cellSize * 0.5f)
    {
        hit = SCGI_TraceScene(hit.worldPos + rd * 0.02f, rd, 0.01f, max(maxDist - hit.t, 0.1f),
            instCount, tlasRoot, g_Terrain);
        if (hit.hit && !hit.isFrontFace && hit.t < cellSize * 0.5f)
            continue;
    }
    // ... accumulate direct sun, local/RIS, emissive MIS, sky, prevBounce ...
}
float hemiWeight = (2.0f * SCGI_PI) / float(validRays);`}
      />

      <h3 id="scgi-step-6">Step 6 — Canonical 3-stage non-ping-pong patch filter</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchTraceAndFilter" },
          { k: "Shader", v: "scgi_patch_filter.compute.hlsl" },
          { k: "Threadgroup", v: "[numthreads(64, 1, 1)]" },
          { k: "Registers", v: "b0, t0..t5, u0" },
        ]}
      />
      <p>
        Earlier ping-pong schemes lost temporal history whenever a patch missed a single 2×2 jitter frame. The canonical layout fixes buffer ownership permanently and reuses <code>PatchSHRaw</code> as intermediate scratch between spatial steps — zero SRV/UAV aliasing:
      </p>
      <DataTable
        caption="Patch filter stage buffer ownership & non-aliasing matrix"
        headers={["Stage", "t4 SRV", "t5 SRV", "u0 UAV", "Algorithm"]}
        rows={[
          ["6a (mode 0)", <code>PatchSHRaw</code>, <code>PatchSH[1] (unused)</code>, <code>PatchSH[0]</code>, "Cosine convolution (1, 2/3, 2/3, 2/3) + in-place temporal EMA (prevSamples <= 64). Steady-state firefly cap max(lumPrev * 4.5, 0.5) only when alphaMin < 0.35 && prevSamples >= 4."],
          ["6b (mode 1)", <code>PatchSH[0]</code>, <code>PatchSH[1] (unused)</code>, <code>PatchSHRaw</code>, "3×3×3 plane-weighted spatial filter (stride 1): nDot >= 0.72, planeDist <= 0.65 * cellSize, confW = sqrt(clamp(samples, 1, 32)), centerW = lerp(0.5, 2.2, (samples-1)/16)."],
          ["6c (mode 2)", <code>PatchSHRaw</code>, <code>PatchSH[0]</code>, <code>PatchSH[1]</code>, "Adaptive 3×3×3 spatial filter (stride 2): nDot >= 0.75, planeDist <= 0.75 * cellSize. Blends centerW between 4.5 (converged) and 0.65 (fresh/noisy via relVar). Reads t5 for inactive neighbors."],
          ["Copy (mode 3)", <code>PatchSHRaw (unused)</code>, <code>PatchSH[0]</code>, <code>PatchSH[1]</code>, "Direct copy when spatialFilter == false."],
        ]}
      />
      <aside className="my-5 rounded-[4px] border border-[var(--border)] border-l-[3px] border-l-[var(--accent)] bg-[var(--surface)] px-4 py-3.5 text-[14.5px]">
        <strong className="block text-[13.5px] font-semibold text-[var(--ink)]">
          Why clean EMA replaced temporal variance weighting
        </strong>
        <p className="m-0 mt-1.5 text-[var(--ink-secondary)]">
          Amplifying <code>alpha</code> with <code>relDiff / lumCurr</code> caused dark back-corridor patches to overreact to single-ray variance spikes, creating persistent polka dots. Clean sample-capped EMA paired with soft steady-state firefly clamping eliminates variance feedback while keeping light toggles instant (bypassed whenever <code>alphaMin &gt;= 0.40</code>).
        </p>
      </aside>

      <h3 id="scgi-step-7">Step 7 — Quarter / half-res screen resolve</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchScreenResolve" },
          { k: "Shader", v: "scgi_screen_resolve.compute.hlsl" },
          { k: "Dispatch", v: "ceil(rW/8) × ceil(rH/8) × 1" },
          { k: "Outputs", v: "u_QuarterIrr, u_QuarterDN" },
        ]}
      />
      <p>
        Reads canonical <code>PatchSH[1]</code>. When <code>patchWarping</code> is enabled, offsets the query position along the surface tangent plane by Interleaved Gradient Noise (<code>±0.25 * cellSize</code>) to soften residual cell boundaries. A <strong>6-tier zero-blackout fallback ladder</strong> ensures no visible pixel ever drops to black:
      </p>
      <ol>
        <li>Jittered 2×2×2 plane-weighted trilinear lookup (<code>minNDot = 0.72</code>, <code>maxPlaneMult = 0.85</code>).</li>
        <li>Unjittered 2×2×2 trilinear at exact <code>worldPos</code> (<code>0.70 / 0.90</code>) if warping was enabled.</li>
        <li>Exact single-cell hash lookup (<code>dot(N, mn) &gt;= 0.25</code>).</li>
        <li>Relaxed 2×2×2 trilinear (<code>0.35 / 1.50</code>).</li>
        <li>Coarser <code>cascade + 1</code> 2×2×2 trilinear (<code>0.50 / 1.25</code>).</li>
        <li>Sky SH fallback (<code>SCGI_EvalSkySH</code>) when <code>enableIBL != 0</code>.</li>
      </ol>
      <p>
        Writes <code>u_QuarterIrr</code> (<code>R11G11B10_UFLOAT</code> when supported, else <code>RGBA16F</code>) <strong>pre-multiplied by <code>intensity</code></strong> and <code>u_QuarterDN = (linearDist, OctEncode(N), 1.0)</code>.
      </p>

      <h3 id="scgi-step-8">Step 8 — Temporal reprojection &amp; A-Trous denoise</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchScreenDenoise" },
          { k: "Shader", v: "scgi_screen_denoise.compute.hlsl" },
          { k: "Quarter-res steps", v: "1, 2, 4 (finalSlot = 0)" },
          { k: "Half-res steps", v: "1, 2, 4, 8 (finalSlot = 1)" },
        ]}
      />
      <ul>
        <li><strong>Mode 0 (Temporal):</strong> Reprojects <code>worldPos</code> through <code>g_PrevViewProj</code>. Crucially, <code>t_PrevDN</code> is <strong>point-loaded</strong> (never bilinearly filtered, which corrupts octahedral normals). Validates against <code>expectedPrevDist = length(worldPos - g_PrevCamPos.xyz)</code> with <code>depthRel &lt; 0.08</code> and <code>nDot &gt; 0.85</code>, accumulating up to <code>32</code> frames in <code>quarterHistory</code>.</li>
        <li><strong>Mode 1 (A-Trous 3×3):</strong> Uses separable kernel <code>{"{0.25, 0.5, 0.25}"}</code>, normal edge weight <code>pow(saturate(dot(currN, sN)), 16.0)</code>, and grazing-angle depth tolerance <code>depthWeightScale = lerp(4.0, 18.0, abs(dot(currN, -worldRay)))</code> so angled walls and arches smooth cleanly without leaking across silhouettes. Half-res mode adds a <code>step = 8</code> pass (±30 full-res pixel radius) tracked via <code>view.finalResolveSlot</code>.</li>
      </ul>

      <h3 id="scgi-step-9">Step 9 — Joint bilateral upsample &amp; OpenPBR integration</h3>
      <StepMeta
        items={[
          { k: "Entry point", v: "SCGISystem::DispatchScreenUpsample" },
          { k: "Shader", v: "scgi_screen_upsample.compute.hlsl" },
          { k: "Consumer", v: "include/lighting.hlsli:483–489" },
          { k: "Output", v: "Bindless view.diffuseOutput" },
        ]}
      />
      <p>
        Performs a 2×2 joint bilateral tap (<code>nW = pow(dot, 12.0)</code>, <code>depthScale = lerp(5.0, 16.0, grazing)</code>) from <code>quarterIrradiance[finalResolveSlot]</code>. If all 4 taps fail (<code>wSum &lt; 1e-4</code>), falls back to a relaxed 3×3 neighborhood tap (<code>pow(dot, 4.0) + 0.02</code>, <code>exp(-dRel * 6.0)</code>) to prevent black fringe pixels on sharp silhouettes.
      </p>
      <p>
        In <code>lighting.hlsli</code>, SCGI diffuse irradiance is sampled directly with <strong>no second <code>scgiIntensity</code> multiply</strong> (intensity was already applied once in Step 7) and integrated into OpenPBR alongside GTAO, SSR, and reflection probes:
      </p>
      <CodeBlock
        label="include/lighting.hlsli:483–503 — OpenPBR indirect diffuse integration"
        language="hlsl"
        code={`else if (gi.giBackend == 2 && gi.scgiDiffuseTextureIndex >= 0 && material.blendMode != 1)
{
    float2 halfTexelSCGI = gi.viewportInvSizeAndFlags.xy;
    float2 scgiUV = clamp(input.position.xy * gi.viewportInvSizeAndFlags.xy, halfTexelSCGI, 1.0f - halfTexelSCGI);
    Texture2D scgiDiffTex = ResourceDescriptorHeap[SafeBindlessIndex(gi.scgiDiffuseTextureIndex)];
    combinedDiff = max(scgiDiffTex.SampleLevel(sampler0, scgiUV, 0.0f).rgb, float3(0.0f, 0.0f, 0.0f));
}
float3 diffuseIndirect = kD * surface.baseWeight * surface.baseColor * combinedDiff
    * MultiBounceAO(ao, surface.baseColor);`}
      />

      <h2 id="scgi-presets">Scalability presets</h2>
      <p>
        GI scalability presets live in <code>SceneRenderSettings::ApplyIndividualScalability()</code> (<code>iscene_renderer.cpp</code>) and are strictly isolated from Anti-Aliasing and Bloom settings.
      </p>
      <DataTable
        caption="SCGI presets from iscene_renderer.cpp:555–645"
        headers={["Parameter", "Low", "Medium", "High", "Ultra"]}
        numericCols={[1, 2, 3, 4]}
        rows={[
          [<code>scgiActiveCascades</code>, "2", "3", "4", "4"],
          [<code>scgiBaseCellSize</code>, "0.35 m", "0.28 m", "0.25 m", "0.18 m"],
          [<code>scgiBaseHalfExtent</code>, "6.0 m", "8.0 m", "8.0 m", "10.0 m"],
          [<code>scgiBounceCount</code>, "1", "1", "2", "3"],
          [<code>scgiRaysPerPatch</code>, "2", "4", "4", "8"],
          [<code>scgiWarmUpMultiplier</code>, "2×", "3×", "4×", "4×"],
          [<code>scgiResolveHalfRes</code>, "false (Q-res)", "false (Q-res)", "false (Q-res)", "true (H-res)"],
          [<code>scgiEnableRIS</code>, "false", "true", "true", "true"],
          [<code>scgiBouncePatchAlloc</code>, "false", "false", "true", "true"],
          [<code>scgiIntegrateScale</code>, "0.50", "0.75", "1.00", "1.00"],
        ]}
      />

      <h2 id="scgi-debug">Debug modes 13–17</h2>
      <p>
        Exposed via the Scene Renderer panel (<code>crates/ignite_editor/src/panels/scene_renderer.rs</code>) and dispatched through <code>scgi_debug_view_{"{rt,bvh}"}.compute.hlsl</code>.
      </p>
      <DataTable
        caption="SCGI viewport debug modes (include/scgi_debug_view_impl.hlsli)"
        headers={["Mode", "Label", "Visualization"]}
        rows={[
          [<code>13</code>, "SCGI Patches", "Deterministic WangHash color per 5D cell and normal bin to verify quantization and cell sizing."],
          [<code>14</code>, "SCGI Irradiance", "Raw filtered L1 SH irradiance stored directly inside the world-space patch cache (PatchSH[1])."],
          [<code>15</code>, "SCGI Cascades", "Color-coded nested cascade rings: green (0), blue (1), amber (2), red (3)."],
          [<code>16</code>, "SCGI RayHits", "Traces 1 primary camera ray per pixel through the active RT/HLBVH backend showing hit albedo, normal shading, and emission."],
          [<code>17</code>, "SCGI Diffuse", "Final denoised and bilaterally upsampled view.diffuseOutput texture before albedo multiplication."],
        ]}
      />

      <h2 id="scgi-guardrails">Hardware guardrails &amp; root-cause notes</h2>
      <Accordion
        heading="Production constraints & resolved fixes"
        items={[
          {
            id: "gr-llpc",
            title: "AMD LLPC control-flow & bindless indexing",
            meta: "Vulkan / SPIR-V",
            content: (
              <ul>
                <li>Keep <code>SCGI_HashLookup</code>, <code>SCGI_HashFindOrInsert</code>, and <code>SCGI_TraceTerrain</code> as <strong>single-exit loops</strong> using a boolean <code>done</code> flag. Multi-exit loops containing atomics or <code>OpSwitch</code> can trigger AMD LLPC <code>OpPhi</code> miscompilation.</li>
                <li>Wrap every dynamic bindless descriptor lookup inside ray-hit loops with <code>NonUniformResourceIndex(SafeBindlessIndex(...))</code> so divergent waves never read invalid textures.</li>
                <li>DXC rejects ternary <code>?:</code> on structs such as <code>SCGIPatchSHL1</code>; always use explicit <code>if / else</code> branches.</li>
              </ul>
            ),
          },
          {
            id: "gr-barriers",
            title: "Vulkan barriers, SRV/UAV hygiene & CB ring buffer",
            meta: "NRI",
            content: (
              <ul>
                <li><code>SCGISystem::kCBSlots = 8</code> exceeds <code>ISceneRenderer::m_CommandBufferSlots = 6</code> so in-flight command buffers never overwrite live constant data.</li>
                <li>Step 6 never aliases an SRV and UAV to the same buffer inside one dispatch: <code>PatchSH[0]</code> is updated in-place solely via <code>u0</code> during Stage 6a, and read as <code>t4</code>/<code>t5</code> only after an explicit compute UAV→SRV barrier.</li>
                <li>Freshly created <code>SCGIViewState</code> textures are transitioned from <code>UNDEFINED</code> to <code>SHADER_RESOURCE</code> once before first use.</li>
              </ul>
            ),
          },
          {
            id: "gr-sponza-poles",
            title: "Sponza poles dark-spot fixes (alpha-cutout & origin refresh)",
            meta: "Resolved",
            content: (
              <ul>
                <li>Aligned pooled meshes to <strong>LOD 0</strong> and switched BLAS flags to <code>NONE</code> so per-instance TLAS flags enforce <code>FORCE_NON_OPAQUE</code> for <code>MaterialType::Masked</code> foliage and chains.</li>
                <li>Pre-scaled effective alpha cutoff into <code>baseColorFactor.a</code> and tested textures at <strong>mip 0</strong> inside <code>SCGI_AlphaTestCandidate</code>.</li>
                <li>Added per-frame <code>worldPos</code>/<code>worldNormal</code> refresh in Step 3 so patches never stay pinned to occluded crevices or leaf silhouettes, plus cascade-scaled ray bias and short-range backface continuation/skip in Step 5.</li>
              </ul>
            ),
          },
          {
            id: "gr-polka-dots",
            title: "Back-corridor polka-dot fixes (canonical cache & denoise)",
            meta: "Resolved",
            content: (
              <ul>
                <li>Eliminated <code>relDiff / lumCurr</code> temporal variance amplification and replaced ping-pong SH buffers with the canonical 3-stage non-ping-pong filter (<code>PatchSH[0]</code> EMA, <code>PatchSH[1]</code> filtered).</li>
                <li>Adopted stratified golden-angle uniform hemisphere sampling and drained up to <code>1,024</code> off-screen bounce patches per frame in Step 2.</li>
                <li>Fixed screen temporal reprojection to compare against <code>g_PrevCamPos.xyz</code> using point-loaded <code>t_PrevDN</code>, added grazing-angle depth tolerance to A-Trous, added half-res <code>step = 8</code>, and removed the duplicate <code>scgiIntensity</code> multiply in <code>lighting.hlsli</code>.</li>
              </ul>
            ),
          },
        ]}
      />

      <h2 id="scgi-tests">Build &amp; test suite</h2>
      <p>
        After modifying any SCGI HLSL shader or C++ file, sync shaders to runtime directories, build in Release with bounded CPU workers, and run the 19-test <code>SCGI*</code> GoogleTest suite in <code>ignite/test/src/scgi_tests.cpp</code>.
      </p>
      <CodeBlock
        label="PowerShell — Release build & SCGI test filter"
        language="powershell"
        code={`# Build Ignite.Test and Ignite.Editor in Release (max 6 parallel jobs)
msbuild IGN.slnx /p:Configuration=Release /p:Platform=x64 /m:6 /p:CL_MPCount=6

# Run all 19 SCGI unit & GPU readback tests
.\\bin\\Release-windows-x86_64\\Ignite.Test\\Ignite.Test.exe --gtest_filter="SCGI*"`}
      />
      <DataTable
        caption="SCGI GoogleTest coverage (19 tests)"
        headers={["Area", "Suite", "Tests"]}
        rows={[
          ["Legacy Card / SDF / Atlas", "SCGIMeshCardsAndSDFTests, SCGIMeshSerializationTests, SCGIBuddyAtlasAllocatorTests, SCGIGlobalSDFScrollTests", "AABBCardsAndDegeneratePlaneSkipping, AnalyticCubeAndSphereSDFSignAndDistance, MSCGRoundTripAndLegacyAndUnknownVersionSkip, SplitCoalesceNonOverlapAndLRUEviction, NonOverlappingSlabsAndTeleportRebuild"],
          ["Settings & Isolation", "SCGISettingsIsolationTests, SCGIScalabilityPresetTests, SCGILightingWorkItemTests, SCGIScreenProbeSHTests, SCGIAsyncComputeScheduleTests", "GIBackendRoundTripAndAAIsolation, PresetsRespectAAAndBloomIsolation, MixedTileSizesAndRoundRobinCoverage, HemisphereWhiteFurnaceAndCosineLobe, FourPhaseForkOverlapJoin"],
          ["5D Patch Core (CPU)", "SCGIPatchHashTests, SCGIHLBVHTests, SCGIPatchSHTests", "CascadesNormalBinsAndSentinelGuards, SAHBLASAndEmissiveCDF, UniformHemisphereL1CosineConvolutionIsExact"],
          ["GPU Pipeline & Real Scenes", "SCGIGPUPipelineTests", "CardCaptureGlobalSDFAndDebugViews, NonZeroBounceRadiancePointLightAndSun, RealSCGITestSceneAndDebugReadback, RealSponzaDefaultSceneReadback, SponzaCameraMoveAndLightToggle, SponzaMaskedPolesAndBackCorridorSmoothness"],
        ]}
      />
    </>
  ),
};
