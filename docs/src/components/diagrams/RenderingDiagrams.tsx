import { DiagramFigure } from "../DiagramFigure";

export function RenderGraphPipelineDiagram() {
  return (
    <DiagramFigure
      title="SceneRenderer RenderGraph frame pipeline & async compute phases"
      minWidth={860}
      caption={
        <>
          End-to-end execution order recorded by <code>SceneRenderer::Render()</code> into{" "}
          <code>RenderGraph</code> (<code>scene_renderer.cpp</code>). Transient render targets and
          buffers are pooled and aliased by <code>RenderGraphResourcePool</code>; subsystems marked
          with dashed borders manage internal barriers via{" "}
          <code>RGPassBuilder::ProduceExternalTexture()</code>.
        </>
      }
    >
      <svg
        viewBox="0 0 960 470"
        width="960"
        height="470"
        role="img"
        aria-labelledby="rg-pipe-t rg-pipe-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="rg-pipe-t">SceneRenderer RenderGraph frame pipeline</title>
        <desc id="rg-pipe-d">
          Three horizontal rows tracing passes from AuxTargetClear, ShadowPass, SkyIBL, and
          SCGI.AccelUpdate through DepthNormalPrepass, Hi-Z pyramids, GTAO, SSR, SCGI.PatchGI,
          ColorPass, UIPass, MSAAResolve, OutlineJFA, FSR3 or TAAResolvePass, Bloom, AutoExposure,
          Volumetrics, GizmoPass, CompositePass, and FXAAPass.
        </desc>
        <defs>
          <marker
            id="rg-arr"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker
            id="rg-arr-a"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Phase band 1 header */}
        <rect
          x="24"
          y="20"
          width="912"
          height="122"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="40"
          y="44"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          ROW 1 · SETUP, SHADOWS &amp; ENVIRONMENT (PreAsyncGraphics)
        </text>

        <rect
          x="40"
          y="58"
          width="192"
          height="72"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="54" y="82" fill="var(--ink)" fontSize="14" fontWeight="600">
          AuxTargetClear
        </text>
        <text x="54" y="102" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Graphics · Widget/Gizmo
        </text>
        <text x="54" y="119" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          + Selection / Debug RTs
        </text>

        <line
          x1="232"
          y1="94"
          x2="266"
          y2="94"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="268"
          y="58"
          width="192"
          height="72"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="282" y="82" fill="var(--ink)" fontSize="14" fontWeight="600">
          ShadowPass
        </text>
        <text x="282" y="102" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          4-cascade CSM +
        </text>
        <text x="282" y="119" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Local Cube Arrays (8P/4S)
        </text>

        <line
          x1="460"
          y1="94"
          x2="494"
          y2="94"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="496"
          y="58"
          width="192"
          height="72"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="5 3"
        />
        <text x="510" y="82" fill="var(--ink)" fontSize="14" fontWeight="600">
          Sky LUT &amp; SkyIBL
        </text>
        <text x="510" y="102" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Compute · ProceduralSky
        </text>
        <text x="510" y="119" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          GGX Prefilter + L2 SH
        </text>

        <line
          x1="688"
          y1="94"
          x2="722"
          y2="94"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="724"
          y="58"
          width="196"
          height="72"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.3"
          strokeDasharray="5 3"
        />
        <text x="738" y="82" fill="var(--ink)" fontSize="14" fontWeight="600">
          SCGI.AccelUpdate
        </text>
        <text x="738" y="102" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          Compute · LOD 0 pool
        </text>
        <text x="738" y="119" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          TLAS / HLBVH + Emissive
        </text>

        {/* Connector row 1 -> row 2 */}
        <path
          d="M 822 130 L 822 154 L 136 154 L 136 176"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        {/* Phase band 2 header */}
        <rect
          x="24"
          y="164"
          width="912"
          height="132"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="40"
          y="188"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          ROW 2 · PREPASS, ASYNC COMPUTE GI/AO/SSR &amp; MAIN COLOR (Fork / Overlap / Join)
        </text>

        <rect
          x="40"
          y="202"
          width="192"
          height="76"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="54" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">
          DepthNormalPrepass
        </text>
        <text x="54" y="246" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Graphics · RG16F oct N
        </text>
        <text x="54" y="264" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          + shared scene depth
        </text>

        <line
          x1="232"
          y1="240"
          x2="266"
          y2="240"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="268"
          y="202"
          width="192"
          height="76"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="5 3"
        />
        <text x="282" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">
          Hi-Z Pyramids
        </text>
        <text x="282" y="246" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          HiZMax (GPUCuller)
        </text>
        <text x="282" y="264" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          MinZHiZ (SSR + SCGI)
        </text>

        <line
          x1="460"
          y1="240"
          x2="494"
          y2="240"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr-a)"
        />

        <rect
          x="496"
          y="202"
          width="192"
          height="76"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.3"
          strokeDasharray="5 3"
        />
        <text x="510" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">
          GTAO · SSR · SCGI
        </text>
        <text x="510" y="246" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          AsyncCompute wave
        </text>
        <text x="510" y="264" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          + ParticleSimulate
        </text>

        <line
          x1="688"
          y1="240"
          x2="722"
          y2="240"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr-a)"
        />

        <rect
          x="724"
          y="202"
          width="196"
          height="76"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.4"
        />
        <text x="738" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">
          ColorPass + Overlays
        </text>
        <text x="738" y="246" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          OpenPBR · Terrain · 2D
        </text>
        <text x="738" y="264" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          UIPass · DebugPass
        </text>

        {/* Connector row 2 -> row 3 */}
        <path
          d="M 822 278 L 822 302 L 136 302 L 136 324"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        {/* Phase band 3 header */}
        <rect
          x="24"
          y="312"
          width="912"
          height="136"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="40"
          y="336"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          ROW 3 · RESOLVE, POST-PROCESSING &amp; PRESENT (PostAsyncGraphics)
        </text>

        <rect
          x="40"
          y="350"
          width="192"
          height="78"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="54" y="374" fill="var(--ink)" fontSize="14" fontWeight="600">
          Resolve &amp; Outlines
        </text>
        <text x="54" y="394" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          MSAAResolve · CopyPrev
        </text>
        <text x="54" y="412" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          OutlineJFA · SCGI Debug
        </text>

        <line
          x1="232"
          y1="389"
          x2="266"
          y2="389"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="268"
          y="350"
          width="192"
          height="78"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.3"
        />
        <text x="282" y="374" fill="var(--ink)" fontSize="14" fontWeight="600">
          FSR3 / TAAResolve
        </text>
        <text x="282" y="394" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          HDR RGBA16_SFLOAT
        </text>
        <text x="282" y="412" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          taaHistoryRT[0..1]
        </text>

        <line
          x1="460"
          y1="389"
          x2="494"
          y2="389"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="496"
          y="350"
          width="192"
          height="78"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="5 3"
        />
        <text x="510" y="374" fill="var(--ink)" fontSize="14" fontWeight="600">
          Post Effects
        </text>
        <text x="510" y="394" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Bloom · AutoExposure
        </text>
        <text x="510" y="412" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          VolumetricClouds / Fog
        </text>

        <line
          x1="688"
          y1="389"
          x2="722"
          y2="389"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#rg-arr)"
        />

        <rect
          x="724"
          y="350"
          width="196"
          height="78"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.4"
        />
        <text x="738" y="374" fill="var(--ink)" fontSize="14" fontWeight="600">
          Composite &amp; FXAA
        </text>
        <text x="738" y="394" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Tonemap · Grade · DOF
        </text>
        <text x="738" y="412" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          RGBA8_UNORM Output
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function BindlessGpuSceneDiagram() {
  return (
    <DiagramFigure
      title="Data-driven GPU scene, bindless heap, culling & clustered light grid"
      minWidth={860}
      caption={
        <>
          CPU extraction builds a reusable <code>FramePacket</code> once per camera.{" "}
          <code>FrameContext</code> streams per-frame constant and storage buffers,{" "}
          <code>BindlessSystem</code> indexes up to 16,384 textures, <code>GPUCuller</code> writes{" "}
          <code>DrawIndexedIndirectCmd</code> arguments, and <code>ClusteredLightGrid</code> bins
          local lights into 3,456 froxels.
        </>
      }
    >
      <svg
        viewBox="0 0 960 436"
        width="960"
        height="436"
        role="img"
        aria-labelledby="bindless-t bindless-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="bindless-t">Bindless GPU Scene and Culling Architecture</title>
        <desc id="bindless-d">
          Diagram mapping CPU FramePacket into FrameContext buffers, BindlessSystem heap, GPUCuller
          Hi-Z indirect commands, ClusteredLightGrid froxels, and GPUSceneBuffer GI spatial grid
          feeding into OpenPBR shading.
        </desc>
        <defs>
          <marker
            id="bs-arr"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker
            id="bs-arr-a"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Left Column: CPU Extraction */}
        <rect
          x="24"
          y="36"
          width="210"
          height="148"
          rx="5"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="40" y="64" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          FramePacket (CPU)
        </text>
        <text x="40" y="88" fill="var(--ink-secondary)" fontSize="12.5">
          SoA static &amp; skeletal lists
        </text>
        <text x="40" y="108" fill="var(--ink-secondary)" fontSize="12.5">
          Parallel SIMD AABB cull
        </text>
        <text x="40" y="128" fill="var(--ink-secondary)" fontSize="12.5">
          Terrains, lights, decals
        </text>
        <text
          x="40"
          y="156"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          frame_packet.hpp
        </text>

        <rect
          x="24"
          y="224"
          width="210"
          height="150"
          rx="5"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="40" y="252" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          BindlessSystem
        </text>
        <text x="40" y="276" fill="var(--ink-secondary)" fontSize="12.5">
          Max 16,384 textures
        </text>
        <text x="40" y="296" fill="var(--ink-secondary)" fontSize="12.5">
          Slot 0 = fallback white
        </text>
        <text x="40" y="316" fill="var(--ink-secondary)" fontSize="12.5">
          Deferred free + update-
        </text>
        <text x="40" y="334" fill="var(--ink-secondary)" fontSize="12.5">
          after-bind descriptor set
        </text>
        <text
          x="40"
          y="358"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          bindless_system.hpp
        </text>

        {/* Middle Column: GPU Buffers & Culling */}
        <rect
          x="292"
          y="26"
          width="318"
          height="84"
          rx="5"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="310" y="54" fill="var(--ink)" fontSize="14" fontWeight="600">
          FrameContext (Ring Buffers)
        </text>
        <text
          x="310"
          y="76"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          Camera · Scene · CSM · GI · Lights
        </text>
        <text
          x="310"
          y="96"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          Object · Bone · InstanceIdx · Probes
        </text>

        <rect
          x="292"
          y="136"
          width="318"
          height="84"
          rx="5"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.3"
        />
        <text x="310" y="164" fill="var(--ink)" fontSize="14" fontWeight="600">
          GPUCuller (Max-Z Hi-Z + Indirect)
        </text>
        <text
          x="310"
          y="186"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          kMaxHiZMips = 8 · 3 frames in flight
        </text>
        <text
          x="310"
          y="206"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          DrawIndexedIndirectCmd + visibleIdx
        </text>

        <rect
          x="292"
          y="246"
          width="318"
          height="78"
          rx="5"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="310" y="272" fill="var(--ink)" fontSize="14" fontWeight="600">
          ClusteredLightGrid (3D Froxels)
        </text>
        <text
          x="310"
          y="294"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          16 × 9 × 24 = 3,456 clusters
        </text>
        <text
          x="310"
          y="312"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          256 point · 128 spot · 64/cluster
        </text>

        <rect
          x="292"
          y="344"
          width="318"
          height="50"
          rx="5"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="5 3"
        />
        <text x="310" y="366" fill="var(--ink)" fontSize="13.5" fontWeight="600">
          GPUSceneBuffer (GI Spatial Grid)
        </text>
        <text
          x="310"
          y="384"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          32×16×32 cells · 4,096 inst · 144m
        </text>

        {/* Right Column: Shader Consumer */}
        <rect
          x="676"
          y="76"
          width="260"
          height="268"
          rx="6"
          fill="var(--bg)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text x="696" y="108" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12.5" fontWeight="600">
          GPU EXECUTION
        </text>
        <text x="696" y="136" fill="var(--ink)" fontSize="15" fontWeight="600">
          OpenPBR ColorPass
        </text>
        <text x="696" y="164" fill="var(--ink-secondary)" fontSize="12.5">
          • Direct Sun + 4-cascade CSM
        </text>
        <text x="696" y="186" fill="var(--ink-secondary)" fontSize="12.5">
          • Point/Spot via light grid
        </text>
        <text x="696" y="208" fill="var(--ink-secondary)" fontSize="12.5">
          • Bindless albedo/N/ORM/emissive
        </text>
        <text x="696" y="230" fill="var(--ink-secondary)" fontSize="12.5">
          • Bindless GTAO / SSR / SCGI
        </text>
        <text x="696" y="252" fill="var(--ink-secondary)" fontSize="12.5">
          • SkyIBL + box-projected probes
        </text>
        <text x="696" y="274" fill="var(--ink-secondary)" fontSize="12.5">
          • Fuzz, coat, transmission, SSS
        </text>
        <text
          x="696"
          y="314"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          ResourceDescriptorHeap[...]
        </text>

        {/* Connectors Left -> Middle */}
        <path
          d="M 234 78 L 264 78 L 264 68 L 290 68"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr)"
        />
        <path
          d="M 234 114 L 264 114 L 264 178 L 290 178"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr-a)"
        />
        <path
          d="M 234 146 L 254 146 L 254 285 L 290 285"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr)"
        />
        <path
          d="M 234 166 L 244 166 L 244 369 L 290 369"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.2"
          strokeDasharray="4 3"
          markerEnd="url(#bs-arr)"
        />

        {/* Connectors Middle -> Right */}
        <path
          d="M 610 68 L 642 68 L 642 128 L 674 128"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr)"
        />
        <path
          d="M 610 178 L 674 178"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr-a)"
        />
        <path
          d="M 610 285 L 642 285 L 642 238 L 674 238"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#bs-arr)"
        />
        <path
          d="M 234 334 L 264 334 L 264 410 L 806 410 L 806 346"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          strokeDasharray="5 3"
          markerEnd="url(#bs-arr-a)"
        />
        <text
          x="636"
          y="402"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          Global descriptor heap
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function TaaSsrFlowDiagram() {
  return (
    <DiagramFigure
      title="TAA temporal accumulation & half-res Hi-Z SSR rewind/denoise invariants"
      minWidth={860}
      caption={
        <>
          Top lane illustrates decoupled anti-aliasing with HDR <code>RGBA16_SFLOAT</code>{" "}
          <code>taaHistoryRT[0..1]</code>, dilated closest-depth velocity, and YCoCg variance
          clipping (never pre-blurred or sharpened in-loop). Bottom lane illustrates half-resolution{" "}
          <code>SSR</code> with Hi-Z rewind before descending mips and zero-extra-VRAM previous
          <code>m_SSRFinal</code> reprojection.
        </>
      }
    >
      <svg
        viewBox="0 0 960 440"
        width="960"
        height="440"
        role="img"
        aria-labelledby="taa-ssr-t taa-ssr-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="taa-ssr-t">TAA and Hi-Z SSR data flow</title>
        <desc id="taa-ssr-d">
          Two swimlanes detailing TAA invariants (dilated velocity, RGBA16_SFLOAT history, YCoCg
          variance clip, Karis weights) and SSR invariants (MinZHiZ rewind, animated Bayer4x4
          dither, 5x5 Karis bilateral denoise, and temporal reuse).
        </desc>
        <defs>
          <marker
            id="ts-arr"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker
            id="ts-arr-a"
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Top Lane: TAA */}
        <rect
          x="24"
          y="20"
          width="912"
          height="190"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="42"
          y="46"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          LANE A · TAA RESOLVE (HDR RGBA16_SFLOAT · NO IN-LOOP SHARPEN / PRE-BLUR)
        </text>

        <rect
          x="42"
          y="68"
          width="176"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="56" y="94" fill="var(--ink)" fontSize="14" fontWeight="600">
          3×3 Dilated Depth
        </text>
        <text x="56" y="116" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          vel = prevClosest
        </text>
        <text x="56" y="134" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          − closestUV
        </text>

        <line
          x1="218"
          y1="110"
          x2="254"
          y2="110"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr)"
        />

        <rect
          x="256"
          y="68"
          width="202"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="270" y="94" fill="var(--ink)" fontSize="14" fontWeight="600">
          YCoCg Variance Clip
        </text>
        <text x="270" y="116" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          gamma = lerp(1.25, 0.75)
        </text>
        <text x="270" y="134" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          ClipAABB + Karis 1/(1+L)
        </text>

        <line
          x1="458"
          y1="110"
          x2="494"
          y2="110"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr-a)"
        />

        <rect
          x="496"
          y="68"
          width="196"
          height="84"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.4"
        />
        <text x="510" y="94" fill="var(--ink)" fontSize="14" fontWeight="600">
          taaHistoryRT[0..1]
        </text>
        <text x="510" y="116" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          RGBA16_SFLOAT HDR
        </text>
        <text x="510" y="134" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          or FSR3Upscale override
        </text>

        <line
          x1="692"
          y1="110"
          x2="728"
          y2="110"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr)"
        />

        <rect
          x="730"
          y="68"
          width="188"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="744" y="94" fill="var(--ink)" fontSize="14" fontWeight="600">
          Composite / Present
        </text>
        <text x="744" y="116" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Bloom · AutoExposure
        </text>
        <text x="744" y="134" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          RGBA8_UNORM (+FXAA)
        </text>

        {/* TAA history feedback loop */}
        <path
          d="M 594 152 L 594 186 L 357 186 L 357 154"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.3"
          strokeDasharray="5 3"
          markerEnd="url(#ts-arr-a)"
        />
        <text x="396" y="179" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          prevHistory sample at uv + velocityUV
        </text>

        {/* Bottom Lane: SSR */}
        <rect
          x="24"
          y="230"
          width="912"
          height="190"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="42"
          y="256"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          LANE B · HALF-RES HI-Z SSR (m_TAAFrameIndex++ EVERY FRAME FOR DITHER ANIMATION)
        </text>

        <rect
          x="42"
          y="278"
          width="176"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="56" y="304" fill="var(--ink)" fontSize="14" fontWeight="600">
          MinZHiZPyramid
        </text>
        <text x="56" y="326" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          R32F · up to 6 mips
        </text>
        <text x="56" y="344" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Shared: SSR + SCGI
        </text>

        <line
          x1="218"
          y1="320"
          x2="254"
          y2="320"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr)"
        />

        <rect
          x="256"
          y="278"
          width="202"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="270" y="304" fill="var(--ink)" fontSize="14" fontWeight="600">
          Hi-Z Raymarch
        </text>
        <text x="270" y="326" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Rewind t=tPrev on hit
        </text>
        <text x="270" y="344" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Bayer4×4 + clamp &lt;= 8
        </text>

        <line
          x1="458"
          y1="320"
          x2="494"
          y2="320"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr-a)"
        />

        <rect
          x="496"
          y="278"
          width="196"
          height="84"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.4"
        />
        <text x="510" y="304" fill="var(--ink)" fontSize="14" fontWeight="600">
          5×5 Karis Bilateral
        </text>
        <text x="510" y="326" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          N^8 + 3×3 var clamp
        </text>
        <text x="510" y="344" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Out: m_SSRFinal
        </text>

        <line
          x1="692"
          y1="320"
          x2="728"
          y2="320"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#ts-arr)"
        />

        <rect
          x="730"
          y="278"
          width="188"
          height="84"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="744" y="304" fill="var(--ink)" fontSize="14" fontWeight="600">
          OpenPBR Specular
        </text>
        <text x="744" y="326" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          ssrTextureIndex
        </text>
        <text x="744" y="344" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          + IBL / probe fallback
        </text>

        {/* SSR prev-slot feedback */}
        <path
          d="M 594 362 L 594 396 L 357 396 L 357 364"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.3"
          strokeDasharray="5 3"
          markerEnd="url(#ts-arr-a)"
        />
        <text x="380" y="389" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          prev m_SSRFinal slot reuse (zero extra VRAM)
        </text>
      </svg>
    </DiagramFigure>
  );
}
