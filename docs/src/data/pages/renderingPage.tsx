import { Link } from "react-router-dom";
import type { DocPageContent } from "../types";
import { CodeBlock } from "../../components/CodeBlock";
import { DataTable } from "../../components/DataTable";
import { Accordion } from "../../components/Accordion";
import {
  BindlessGpuSceneDiagram,
  RenderGraphPipelineDiagram,
  TaaSsrFlowDiagram,
} from "../../components/diagrams/RenderingDiagrams";

export const RENDERING_DOC_PAGE: DocPageContent = {
  slug: "rendering",
  title: "Rendering pipeline, AA & SSR",
  lead: "Ground-up guide to Ignite Engine's Vulkan 1.4 / NRI rendering stack: RenderGraph execution, bindless descriptors, GPU culling, clustered lighting, OpenPBR shading, decoupled AA/TAA, XeGTAO, Hi-Z SSR, post-processing, 2D, and Game UI.",
  toc: [
    { id: "rg-overview", label: "RenderGraph & frame architecture" },
    { id: "bindless-gpu", label: "Bindless heap, culling & light grid" },
    { id: "openpbr-sky", label: "OpenPBR, sky & IBL prefiltering" },
    { id: "aa-taa", label: "Decoupled AA & TAA invariants" },
    { id: "gtao-ssr", label: "XeGTAO, Min-Z Hi-Z & SSR" },
    { id: "post-effects", label: "Post-processing & scene effects" },
    { id: "ui-2d", label: "2D rendering & RmlUi game UI" },
    { id: "scalability-isolation", label: "Scalability tiers & GameSettings.ign" },
  ],
  body: (
    <>
      <dl className="mb-7 grid grid-cols-2 border border-[var(--border)] bg-[var(--surface)] sm:grid-cols-4">
        <div className="border-r border-b border-[var(--border)] px-4 py-3 sm:border-b-0">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Graphics API</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            Vulkan 1.4 / NRI
          </dd>
        </div>
        <div className="border-b border-[var(--border)] px-4 py-3 sm:border-r sm:border-b-0">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Bindless cap</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            16,384 textures
          </dd>
        </div>
        <div className="border-r border-[var(--border)] px-4 py-3">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">Light froxels</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            16×9×24 (3,456)
          </dd>
        </div>
        <div className="px-4 py-3">
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">AA modes</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[14.5px] font-semibold text-[var(--ink)]">
            NONE / MSAA / FXAA / TAA
          </dd>
        </div>
      </dl>

      <h2 id="rg-overview">RenderGraph &amp; frame architecture</h2>
      <p>
        Ignite's renderer lives in <code>ignite/engine/src/ignite/graphics/</code> and builds on NVIDIA's Rendering Interface (<code>NRI</code>) with HLSL shaders compiled to SPIR-V via DXC. Each rendered camera view records a deterministic frame into three collaborating primitives:
      </p>
      <ul>
        <li>
          <strong><code>FramePacket</code> (<code>renderer/frame_packet.hpp</code>):</strong> Extracted once per camera/frame into cache-friendly parallel Structure-of-Arrays (SoA) vectors (<code>staticMeshes</code> + <code>staticMeshAABBs</code>, <code>skeletalMeshes</code> + <code>skeletalMeshAABBs</code>, <code>terrains</code>, <code>decals</code>, and local shadow light items). Heap capacity is retained across frames and culled via <code>FramePacket::CullAABBsParallel</code> (SIMD frustum culling once counts exceed 256).
        </li>
        <li>
          <strong><code>FrameContext</code> (<code>frame_context.hpp</code>):</strong> Owns per-frame-in-flight GPU ring buffers (<code>cameraBuffer</code>, <code>sceneBuffer</code>, <code>csmBuffer</code>, <code>pointLightBuffer</code>, <code>spotLightBuffer</code>, <code>giBuffer</code>, <code>objectBuffer</code>, <code>boneBuffer</code>, <code>instanceIndexBuffer</code>, and <code>reflectionProbeBuffer</code>) plus linear frame allocators (<code>ObjectAllocator</code>, <code>BoneAllocator</code>, <code>InstanceIndexAllocator</code>) and per-cascade CSM binding sets.
        </li>
        <li>
          <strong><code>RenderGraph</code> &amp; <code>RenderGraphResourcePool</code> (<code>render_graph.hpp</code>):</strong> Declares graphics, compute, transfer, and custom passes with explicit read/write resource accesses. Compilation automatically culls unused passes, schedules barriers, aliases transient textures/buffers across non-overlapping lifetimes, evicts idle pooled resources (default 120 frames), and partitions work across four async-compute phases: <code>PreAsyncGraphics</code>, <code>AsyncCompute</code>, <code>OverlappedGraphics</code>, and <code>PostAsyncGraphics</code>.
        </li>
      </ul>
      <p>
        <code>ISceneRenderer</code> manages <code>m_CommandBufferSlots</code> (6 slots) with separate graphics and compute command allocators and fences (<code>m_CommandFence</code>, <code>m_AsyncComputeFence</code>), while retaining referenced <code>Asset</code> and <code>RenderTarget</code> handles until the corresponding GPU fence retires. <code>SceneRenderer::BuildRenderPlan()</code> inspects the scene first so empty or minimal viewports skip unneeded passes cleanly.
      </p>
      <p>
        Encapsulated subsystems that manage their own multi-mip internal barriers (such as <code>Bloom</code>, <code>GTAO</code>, <code>SSR</code>, <code>MinZHiZPyramid</code>, <code>AutoExposure</code>, <code>FSRUpscaler</code>, and <code>SCGISystem</code>) call <code>RGPassBuilder::ProduceExternalTexture()</code> so <code>RenderGraph</code> tracks lifetimes without issuing redundant layout transitions.
      </p>
      <RenderGraphPipelineDiagram />

      <DataTable
        caption="Primary RenderGraph passes recorded by SceneRenderer::Render() (scene_renderer.cpp)"
        headers={["Pass name", "Type", "Responsibility & key resources"]}
        rows={[
          [<code>AuxTargetClear</code>, "Graphics", "Clears optional selection, widget, gizmo, and debug render targets."],
          [<code>ShadowPass</code>, "Graphics", "4-cascade directional CSM with far-cascade staggering + cached/dynamic local shadow cube arrays (8 point, 4 spot)."],
          [<><code>ProceduralSkyLUT</code> / <code>SkyIBL</code></>, "Compute", "Updates transmittance, multi-scattering, and sky-view LUTs; prefilters cubemap GGX mips & L2 SH."],
          [<code>SCGI.AccelUpdate</code>, "Compute", "Pools LOD 0 static submeshes into hardware RayQuery TLAS or Compute HLBVH + emissive CDF."],
          [<code>DepthNormalPrepass</code>, "Graphics", "Writes RG16F octahedral view-space normals and shared scene depth buffer."],
          [<><code>HiZMaxPyramid</code> / <code>MinZHiZPyramid</code></>, "Compute", "Max-Z pyramid (8 mips) for GPUCuller; shared half-res Min-Z pyramid (6 mips) for SSR & SCGI."],
          [<><code>GTAO</code> / <code>SSR</code> / <code>SCGI.PatchGI</code></>, "Compute", "Half-res ambient occlusion, Hi-Z specular reflections, and 5D world-space patch GI (async compute eligible)."],
          [<code>ParticleSimulate</code>, "Compute", "Advances GPU particle rings before main color rendering."],
          [<code>ColorPass</code>, "Graphics", "OpenPBR opaque/masked/transparent meshes, heightfield terrain, decals, 2D sprites, and sky."],
          [<><code>UIPass</code> / <code>DebugPass</code></>, "Graphics", "RmlUi / Widget canvas overlay and debug geometry, navmesh, probes, and bounding boxes."],
          [<><code>MSAAResolve</code> / <code>SSRCopyPrevColor</code></>, "Transfer", "Resolves multisampled color to single-sample HDR and snapshots prevSceneColor for next-frame SSR."],
          [<><code>OutlineJFA</code> / <code>SCGI.DebugView</code></>, "Compute", "Jump Flood Algorithm selection outlines (steps 1..64) and SCGI diagnostic modes 13–17."],
          [<><code>FSR3Upscale</code> / <code>TAAResolvePass</code></>, "Compute / Gfx", "Either FidelityFX FSR3 upscaling or linear HDR TAA resolving into ping-pong taaHistoryRT[0..1]."],
          [<><code>Bloom</code> / <code>AutoExposure</code> / <code>Volumetrics</code></>, "Gfx / Compute", "Multi-mip HDR bloom, 256-bin luminance eye adaptation, volumetric clouds, and froxel fog."],
          [<><code>GizmoPass</code> / <code>CompositePass</code> / <code>FXAAPass</code></>, "Graphics", "Tonemapping, color grading, DOF, vignette, outline blend, gizmos, and final RGBA8_UNORM present (+ optional FXAA)."],
        ]}
      />

      <h2 id="bindless-gpu">Bindless heap, culling &amp; light grid</h2>
      <p>
        To eliminate per-draw descriptor binding churn across thousands of meshes, decals, and ray-tracing hit shaders, Ignite pairs a global update-after-bind texture heap with GPU-driven culling and clustered local light binning.
      </p>
      <BindlessGpuSceneDiagram />

      <DataTable
        caption="Core GPU scene, culling, and lighting subsystems"
        headers={["Class", "Header", "Key limits & behavior"]}
        rows={[
          [
            <code>BindlessSystem</code>,
            <code>graphics/bindless_system.hpp</code>,
            "Single global DescriptorSet holding up to 16,384 textures (clamped to device limits). Index 0 is reserved for the fallback white texture. Uses deferred index freeing and batched FlushPendingWrites() with mutable/partially-bound support when available.",
          ],
          [
            <code>GPUCuller</code>,
            <code>graphics/gpu_culler.hpp</code>,
            "Builds an 8-mip Max-Z Hi-Z pyramid (kMaxHiZMips = 8) with 3 in-flight FrameBuffers slots. Culls CullMeshInstanceGPU AABBs against frustum + Hi-Z and emits DrawIndexedIndirectCmd arguments plus visible object index buffers for indirect opaque & terrain draws.",
          ],
          [
            <code>ClusteredLightGrid</code>,
            <code>renderer/clustered_light_grid.hpp</code>,
            "Partitions view frustum into 16×9×24 = 3,456 3D froxels supporting up to 256 point lights and 128 spot lights (64 lights per cluster). Outputs ClusterAABB, ClusterLightSlice, and flat light index lists.",
          ],
          [
            <code>GPUSceneBuffer</code>,
            <code>graphics/gi/gpu_scene_buffer.hpp</code>,
            "Tracks up to 4,096 static/movable GI instances and 24,576 surface-cache cards inside a camera-centered 32×16×32 spatial grid (144 m world extent) with dirty world-AABB tracking for O(1) Global SDF and GI lookups.",
          ],
        ]}
      />

      <p>
        In HLSL shaders, every dynamic descriptor fetch is guarded through <code>SafeBindlessIndex()</code> (and wrapped in <code>NonUniformResourceIndex(...)</code> inside divergent loops such as ray queries or masked-foliage alpha testing) so AMD and NVIDIA wavefronts never dereference out-of-range descriptors.
      </p>

      <h2 id="openpbr-sky">OpenPBR, sky &amp; IBL prefiltering</h2>
      <p>
        Surface shading follows the <strong>OpenPBR</strong> material model encoded directly inside <code>Material_GPUData</code> (<code>graphics/gpu_data.hpp</code>). <code>Material</code> assets support three pipeline types (<code>Opaque</code>, <code>Transparent</code>, <code>Masked</code>) and bind six PBR texture slots (base color, emissive, metallic, roughness, normal, occlusion) alongside configurable cull modes and samplers.
      </p>
      <DataTable
        caption="OpenPBR lobes packed into Material_GPUData (gpu_data.hpp)"
        headers={["Lobe", "Key parameters", "Notes"]}
        rows={[
          ["Base & Metalness", <code>baseWeight, baseColorFactor, metallicFactor, alphaCutoff</code>, "Supports packed channel selection (metallicChannel, roughnessChannel) and Masked alpha cutoff."],
          ["Specular & Anisotropy", <code>specularWeight, specularIOR, specularColor, specularAnisotropy, specularRotation</code>, "Kulla-Conty multi-scatter energy compensation toggled via useMultiScatter."],
          ["Clear Coat", <code>coatWeight, coatColor, coatRoughness, coatIOR, coatDarkening</code>, "Squared normal-incidence transmittance with base darkening beneath dielectric coats."],
          ["Subsurface", <code>subsurfaceWeight, subsurfaceScale, subsurfaceColor, subsurfaceRadius</code>, "Per-channel RGB mean-free-path ratio approximation."],
          ["Transmission", <code>transmissionWeight, transmissionDepth, transmissionScatter, transmissionColor</code>, "Thin-slab Beer's law absorption for glass and translucent dielectrics."],
          ["Fuzz & Emission", <code>fuzzWeight, fuzzRoughness, fuzzColor, emissiveFactor, emissionLuminance</code>, "Microflake sheen lobe and HDR nits emission scale."],
        ]}
      />
      <h3>Atmospheric sky &amp; split-sum IBL</h3>
      <ul>
        <li>
          <strong><code>Environment</code> &amp; <code>ProceduralSky</code> (<code>objects/environment.hpp</code>, <code>objects/procedural_sky.hpp</code>):</strong> Switches seamlessly between equirectangular <code>SkyType::HDRI</code> and physically based <code>SkyType::ProceduralSky</code> driven by <code>AtmosphereParams</code> (Rayleigh, Mie, ozone absorption, planet/atmosphere radii, ground albedo, sun angular radius, and camera altitude). Generates transmittance, multi-scattering, and sky-view LUTs lazily only when atmosphere, sun, or altitude parameters change.
        </li>
        <li>
          <strong><code>IBLPrefilter</code> (<code>graphics/gi/ibl_prefilter.hpp</code>):</strong> Compute pipeline that (1) converts HDRI or sky-view LUTs into cubemap mip 0, (2) generates full 2×2 cubemap mip chains, (3) runs Karis GGX importance-sampled specular prefiltering, (4) projects mip 0 into cosine-convolved L2 spherical harmonics (<code>ProbeSHOutputGPU</code>), and (5) computes octahedral visibility moments (8×8 + 1px border = 10×10 tile) for probe relocation.
        </li>
        <li>
          <strong>Local Reflection Probes (<code>ReflectionProbe_GPUData</code>):</strong> Up to <code>MAX_REFLECTION_PROBES = 32</code> box-projected cubemap array probes with inner/influence AABBs, priority sorting, blend weights, and per-probe SH fallbacks.
        </li>
        <li>
          <strong>Diffuse Global Illumination:</strong> Configurable via <code>GIBackend</code>: <code>Off</code>, baked <code>IrradianceVolume</code>, or compute-first <Link to="/docs/scgi">5D World-Space Patch SCGI</Link> (<code>scgiDiffuseTextureIndex</code>).
        </li>
      </ul>

      <h2 id="aa-taa">Decoupled AA &amp; TAA invariants</h2>
      <p>
        Anti-aliasing is strictly decoupled from <code>GraphicsScalability</code>. Changing <code>Low</code>, <code>Medium</code>, <code>High</code>, or <code>Ultra</code> quality presets never overwrites <code>sampleMethod</code> or its tuning fields. Supported modes are <code>NONE</code>, <code>MSAA</code> (<code>sampleCount</code>), <code>FXAA</code> (<code>subpixQuality</code>, <code>edgeThreshold</code>, <code>edgeThresholdMin</code>), and <code>TAA</code> (<code>blendFactor</code>).
      </p>
      <p>
        In the current <code>RenderGraph</code> pipeline, <code>TAAResolvePass</code> (<code>passes/taa_pass.cpp</code>) resolves linear HDR scene color into ping-pong <code>taaHistoryRT[0..1]</code> before <code>Bloom</code>, <code>AutoExposure</code>, and <code>CompositePass</code> run (and <code>FSR3Upscale</code> supersedes it when upscaling is active). When modifying TAA shaders or targets, <strong>never regress these five invariants</strong>:
      </p>
      <ol>
        <li>
          <strong>Dilated closest-depth computes velocity, never direct <code>historyUV</code>:</strong> After picking <code>closestUV</code> in the 3×3 cross and reprojecting through <code>taaReprojection</code>, compute <code>velocityUV = prevClosestUV - closestUV</code> and sample <code>input.uv + velocityUV</code>. Setting <code>historyUV = prevClosestUV</code> directly causes stationary angled walls and columns to advect by <code>(±1, ±1)</code> px every frame (oil-painting brushstrokes).
        </li>
        <li>
          <strong><code>taaHistoryRT</code> must stay <code>nri::Format::RGBA16_SFLOAT</code>:</strong> Never downgrade to <code>RGBA8_UNORM</code>. At low <code>blendFactor</code> (<code>0.05–0.10</code>), 8-bit quantization truncates small frame deltas to zero, freezing history into flat posterized blotches. Always reset <code>target-&gt;taaHistoryValid = false</code> on creation or resize (<code>scene_renderer_targets.cpp</code>).
        </li>
        <li>
          <strong>No pre-blur and no in-loop sharpening:</strong> Use the exact center texel as <code>centerRGB</code> before blending into history, and never apply unsharp-mask/CAS sharpening inside the feedback loop (compounding every frame produces high-frequency grain).
        </li>
        <li>
          <strong>YCoCg variance clipping &amp; Karis luma weights:</strong> Compute 3×3 YCoCg mean <code>mu</code>, std <code>sigma</code> (floored at <code>float3(0.001, 0.0005, 0.0005)</code>), clip history via <code>varianceGamma = lerp(1.25f, 0.75f, saturate(motionPixels * 0.5f))</code> intersected with <code>[minYCoCg, maxYCoCg]</code>, and blend using Karis weights <code>1.0 / (1.0 + luma)</code> to stabilize specular highlights.
        </li>
        <li>
          <strong>Increment <code>m_TAAFrameIndex</code> unconditionally every frame:</strong> Even when AA is set to <code>FXAA</code> or <code>NONE</code>, GTAO and SSR temporal dithering depend on <code>m_TAAFrameIndex</code> advancing every frame.
        </li>
      </ol>

      <CodeBlock
        label="TAA velocity derivation invariant (HLSL)"
        language="hlsl"
        code={`// Reproject the closest depth sample inside the 3x3 cross
float2 velocityUV = prevClosestUV - closestUV;
float2 historyUV  = input.uv + velocityUV;

// NEVER write: historyUV = prevClosestUV; (causes static-camera oil-painting advection)`}
      />

      <h2 id="gtao-ssr">XeGTAO, Min-Z Hi-Z &amp; SSR</h2>
      <p>
        Screen-space ambient occlusion and reflections share depth/normal prepass products and maintain strict synchronization hygiene verified under <code>IGNITE_VK_SYNC_VALIDATION=1</code>.
      </p>
      <TaaSsrFlowDiagram />

      <h3>XeGTAO (<code>graphics/gtao.hpp</code>)</h3>
      <p>
        Half-resolution ground-truth ambient occlusion runs three compute stages: (1) full-res HW depth prefilter into a scaled linear view-Z mip chain (<code>kMaxDepthMips = 5</code>), (2) scalable slices × steps horizon integration using prepass octahedral normals, and (3) separable H+V edge-aware bilateral denoise with optional 2×2 or 3×3 bilateral upsample (<code>gtaoUpsampleMode</code>). In OpenPBR shading, <code>gi::MultiBounceAO(ao, albedo)</code> (Jimenez 2016) restores inter-reflection color energy inside crevices.
      </p>

      <h3>Min-Z Hi-Z pyramid &amp; SSR (<code>min_z_hiz.hpp</code>, <code>ssr.hpp</code>)</h3>
      <p>
        <code>MinZHiZPyramid</code> constructs a shared per-camera half-resolution <code>R32F</code> minimum-depth pyramid (<code>kMaxDepthMips = 6</code>, standard Z <code>[0, 1]</code>) reused by both <code>SSR</code> and <code>SCGISystem</code>. SSR adds three critical invariants to eliminate speckled reflections on both FXAA and TAA:
      </p>
      <ul>
        <li>
          <strong>Rewind before descending mips:</strong> In <code>ssr_trace.compute.hlsl</code>, when <code>currSS.z &gt;= hizDepth &amp;&amp; mip &gt; 0</code>, rewind <code>t = tPrev</code>, decrement <code>mip = max(mip - 1, 0)</code>, and step forward by <code>float(1 &lt;&lt; mip)</code>. Decrementing mip in place after overshooting thin geometry produces salt-and-pepper noise. Traversal caps mip at <code>min(int(maxDepthMip), 3)</code> with thickness <code>max(0.12f, surfLinearZ * 0.05f)</code>.
        </li>
        <li>
          <strong>Golden-ratio animated dithering &amp; radiance clamp:</strong> Offset <code>Bayer4x4(DTid.xy)</code> by <code>frac(float(frameIndex &amp; 255u) * 0.61803399f)</code> each frame, clamp sampled HDR radiance to <code>&lt;= 8.0</code>, and fade smoothly near screen borders and max ray distance.
        </li>
        <li>
          <strong>5×5 Karis-weighted bilateral spatial + temporal denoise:</strong> <code>ssr_denoise.compute.hlsl</code> filters <code>m_SSRRaw</code> with a Gaussian depth/normal kernel (<code>pow(saturate(dot(sn, centerN)), 8.0)</code>) multiplied by Karis weight <code>1.0 / (1.0 + Luma(s.rgb))</code>. History reprojects into the previous ring slot's <code>m_SSRFinal</code> (zero extra VRAM), clamped to <code>mu ± 1.5 * sigma</code>, blending at <code>lerp(0.12f, 0.60f, saturate(motionPx * 0.25f))</code>. Always pass the active frame projection (jittered when TAA is active, unjittered otherwise) into <code>SSR::Build()</code>, and reset <code>target-&gt;ssrHistoryValid = false</code> on resize or whenever <code>prevSceneColor</code> resets.
        </li>
      </ul>

      <h2 id="post-effects">Post-processing &amp; scene effects</h2>
      <DataTable
        caption="Post-processing, selection, decal, and particle systems"
        headers={["System", "Header", "Pipeline summary"]}
        rows={[
          [
            <code>FSRUpscaler</code>,
            <code>graphics/fsr_upscaler.hpp</code>,
            "Wraps FidelityFX FSR3 via NRI UpscalerType::FSR. Generates camera-reprojection motion vectors, maps renderScale to UpscalerMode, outputs upscaled HDR color, and transitions to SHADER_RESOURCE on exit.",
          ],
          [
            <code>AutoExposure</code>,
            <code>graphics/auto_exposure.hpp</code>,
            "Builds a 256-bin GPU luminance histogram from HDR scene color and temporally adapts a persistent 1×1 R32_SFLOAT exposure texture sampled in CompositePass.",
          ],
          [
            <code>Bloom</code>,
            <code>graphics/bloom.hpp</code>,
            "Progressive downsample/upsample chain with soft-knee HDR threshold and separable horizontal/vertical Gaussian blur passes (3–5 iterations scaled by postProcessing preset).",
          ],
          [
            <>
              <code>VolumetricClouds</code> &amp; <code>VolumetricFogSystem</code>
            </>,
            <code>renderer/volumetric_{"{clouds,fog}"}.hpp</code>,
            "Per-camera raymarched clouds and froxel-based volumetric fog with light-shaft intensity composited during CompositePass.",
          ],
          [
            <code>OutlineJFA</code>,
            <code>graphics/outline_jfa.hpp</code>,
            "Compute Jump Flood Algorithm generating crisp selection outlines over selected entity IDs across 7 flood steps (1, 2, 4, 8, 16, 32, 64).",
          ],
          [
            <code>DecalSystem</code>,
            <code>renderer/decal_system.hpp</code>,
            "Gathers visible DecalComponents sorted by sortPriority (cap 256/frame), packs unit OBB matrices and bindless albedo/normal/roughness indices into Decal_GPUData.",
          ],
          [
            <code>ParticleSystem</code>,
            <code>objects/particle_system.hpp</code>,
            "GPU compute simulation & billboard/velocity-aligned rendering with Alpha or Additive blend caches. Built-in presets: Smoke, Fire, Spark, Plasma, MuzzleFlash (burst), Shockwave, and Custom.",
          ],
        ]}
      />

      <h2 id="ui-2d">2D rendering &amp; RmlUi game UI</h2>
      <p>
        Alongside the 3D OpenPBR path, Ignite includes dedicated batched 2D and hardware-accelerated UI renderers that share the same NRI device, command buffers, and <code>BindlessSystem</code> heap:
      </p>
      <ul>
        <li>
          <strong><code>Renderer2D</code> (<code>renderer/renderer_2d.hpp</code>):</strong> Batches quads, lines, SDF circles, and MSDF font glyphs with per-framebuffer PSO caches and binding set caches. Supports 2D dynamic lighting (up to <code>MAX_POINT_LIGHTS_2D = 32</code>), selection ID passes (<code>FlushSelect</code>), and static <code>PreRenderCacheData</code> replay to skip redundant CPU geometry rebuilds. Used for 2D sprites, viewport debug overlays, and world-space/screen-space text.
        </li>
        <li>
          <strong><code>GameUISystem</code> (<code>graphics/ui/game_ui_system.hpp</code>):</strong> Engine subsystem integrating RmlUi with SDL3 input, viewport-mapped pointer transforms, built-in RmlUi debugger toggle, and live hot-reload file watching for <code>.rml</code> and <code>.rcss</code> documents.
        </li>
        <li>
          <strong><code>RmlUiRenderInterface</code> (<code>graphics/ui/rmlui_nri_backend.hpp</code>):</strong> Full NRI backend with 4 frame-buffered vertex/index/uniform slots, 10 shader programs (<code>Color</code>, <code>Texture</code>, <code>Gradient</code>, <code>Creation</code>, <code>Passthrough</code>, <code>ColorMatrix</code>, <code>Blur</code>, <code>DropShadow</code>, <code>BlendMask</code>, <code>ClipMask</code>), stencil clip-mask modes, scissor projection, layer stack pooling for CSS filters/masks, and PremultipliedAlpha / Replace / None blend pipelines.
        </li>
      </ul>

      <h2 id="scalability-isolation">Scalability tiers &amp; GameSettings.ign</h2>
      <p>
        <code>SceneRenderSettings::ApplyIndividualScalability()</code> (<code>renderer/iscene_renderer.cpp</code>) maps independent quality categories across four tiers while leaving anti-aliasing and per-scene artistic post-processing untouched.
      </p>
      <DataTable
        caption="GraphicsScalability tier budgets (iscene_renderer.cpp:546–760)"
        headers={["Setting", "Low", "Medium", "High", "Ultra"]}
        numericCols={[1, 2, 3, 4]}
        rows={[
          [<code>shadowQuality</code>, "LOW", "MEDIUM", "HIGH", "ULTRA"],
          [<code>renderScale</code>, "0.65", "0.80", "1.00", "1.00"],
          [<code>gtaoResolutionScale</code>, "0.35", "0.50", "0.50", "0.50"],
          [<code>gtaoSliceCount × Steps</code>, "2 × 2", "2 × 2", "3 × 3", "4 × 4"],
          [<code>gtaoUpsampleMode</code>, "0 (bilinear)", "1 (2×2 bilat)", "1 (2×2 bilat)", "2 (3×3 bilat)"],
          [<code>enableSSR</code>, "false", "true", "true", "true"],
          [<code>ssrResolutionScale</code>, "—", "0.25", "0.50", "0.50"],
          [<code>ssrMaxRoughness</code>, "—", "0.45", "0.60", "0.75"],
          [<code>ssrMaxSteps / binary</code>, "—", "20 / 3", "32 / 4", "48 / 5"],
          [<code>enableSpecularAA</code>, "false", "true", "true", "true"],
          [<code>enableBloom (preset)</code>, "false", "true", "true", "true"],
          [<code>bloomResolutionScale / iters</code>, "0.50 / 3", "0.50 / 4", "0.75 / 5", "0.75 / 5"],
        ]}
      />

      <Accordion
        heading="Three-tier GameSettings.ign isolation invariants"
        items={[
          {
            id: "iso-aa",
            title: "Dedicated AntiAliasing JSON section",
            meta: "GameSettings.ign",
            content: (
              <p>
                <code>ISceneRenderer::SerializeToFile()</code> and <code>DeserializeFromFile()</code> store anti-aliasing under its own <code>"AntiAliasing"</code> JSON object (with fallback reads for legacy <code>SceneRenderer</code> keys). Both <code>EditorLayer</code> and <code>RuntimeLayer</code> load this file, and <code>GamePackager</code> copies it alongside exported builds.
              </p>
            ),
          },
          {
            id: "iso-bloom",
            title: "Per-scene artistic post-processing isolation",
            meta: "CameraComponent",
            content: (
              <p>
                <code>SceneRenderSettings::SyncToScene()</code> propagates <code>pp.sampleMethod</code>, AO overrides, <code>upscalingMode</code>, and <code>renderScale</code> — but <strong>never</strong> overwrites <code>pp.enableBloom</code>. Likewise, editing <code>CameraComponent::postProcessing</code> via <code>Ignite_Component_SetJson(CompType_Camera)</code> never calls <code>SyncFromPostProcessing</code>, <code>SyncToScene</code>, or writes <code>GameSettings.ign</code>.
              </p>
            ),
          },
          {
            id: "iso-reset",
            title: "Clean scene-switch defaults",
            meta: "SceneRenderer",
            content: (
              <p>
                <code>SceneRenderer::SetActiveScene()</code> and <code>CollectSceneLighting()</code> reset <code>m_SceneGPUData</code> environment defaults and <code>m_PostProcessingData</code>; <code>EditorHostLayer::SetActiveScene()</code> resets <code>m_EditorCamera.postProcessing</code> and <code>lens</code>; and <code>SceneRenderer::Render()</code> starts from clean <code>PostProcessing&#123;&#125;</code> (<code>enableBloom = false</code>) when no primary camera exists.
              </p>
            ),
          },
        ]}
      />
    </>
  ),
};
