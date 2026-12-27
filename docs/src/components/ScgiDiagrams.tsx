import { DiagramFigure } from "./DiagramFigure";

export function ScgiPipelineDiagram() {
  return (
    <DiagramFigure
      title="SCGI per-frame GPU pipeline (Steps 0–9)"
      minWidth={840}
      caption={
        <>
          Per-frame 5D World-Space Patch SCGI compute pipeline orchestrated by{" "}
          <code>SCGISystem</code>. Dashed amber feedback path shows multi-bounce ray tracing in Step
          5 reading the canonical spatially filtered <code>PatchSH[1]</code> buffer produced by Step
          6c.
        </>
      }
    >
      <svg
        viewBox="0 0 960 456"
        width="960"
        height="456"
        role="img"
        aria-labelledby="scgi-arch-t scgi-arch-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="scgi-arch-t">SCGI per-frame GPU pipeline</title>
        <desc id="scgi-arch-d">
          Steps 0 through 9 from acceleration structure update through OpenPBR integration with
          persistent PatchSH[0] temporal EMA and canonical PatchSH[1] multi-bounce feedback.
        </desc>
        <defs>
          <marker
            id="scgi-pipe-arr"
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
            id="scgi-pipe-arr-a"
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

        {/* Row 1 label */}
        <text
          x="28"
          y="30"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          CACHE MAINTENANCE &amp; ACCEL (STEPS 0–4)
        </text>

        {/* Step 0 */}
        <rect
          x="28"
          y="42"
          width="156"
          height="78"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="40" y="64" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 0
        </text>
        <text x="40" y="85" fill="var(--ink)" fontSize="14" fontWeight="600">
          Accel &amp; CDF
        </text>
        <text x="40" y="106" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          TLAS / HLBVH
        </text>

        <line
          x1="184"
          y1="81"
          x2="210"
          y2="81"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 1 */}
        <rect
          x="212"
          y="42"
          width="156"
          height="78"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="224" y="64" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 1
        </text>
        <text x="224" y="85" fill="var(--ink)" fontSize="14" fontWeight="600">
          Patch Clear
        </text>
        <text x="224" y="106" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Mode 0 / 1 / 2
        </text>

        <line
          x1="368"
          y1="81"
          x2="394"
          y2="81"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 2 */}
        <rect
          x="396"
          y="42"
          width="164"
          height="78"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="408" y="64" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 2
        </text>
        <text x="408" y="85" fill="var(--ink)" fontSize="14" fontWeight="600">
          Defrag &amp; Drain
        </text>
        <text x="408" y="106" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Queue &lt;= 1,024
        </text>

        <line
          x1="560"
          y1="81"
          x2="586"
          y2="81"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 3 */}
        <rect
          x="588"
          y="42"
          width="158"
          height="78"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="600" y="64" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 3
        </text>
        <text x="600" y="85" fill="var(--ink)" fontSize="14" fontWeight="600">
          Patch Alloc
        </text>
        <text x="600" y="106" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Half-res 2×2 jit
        </text>

        <line
          x1="746"
          y1="81"
          x2="772"
          y2="81"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 4 */}
        <rect
          x="774"
          y="42"
          width="158"
          height="78"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="5 3"
        />
        <text x="786" y="64" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 4 (opt)
        </text>
        <text x="786" y="85" fill="var(--ink)" fontSize="14" fontWeight="600">
          Light Hit Pool
        </text>
        <text x="786" y="106" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          &gt; 4 local lights
        </text>

        {/* Connector row 1 -> row 2 */}
        <path
          d="M 853 120 L 853 142 L 130 142 L 130 198"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Row 2 label */}
        <text
          x="28"
          y="188"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          WORLD-SPACE TRACE &amp; CANONICAL 3-STAGE FILTER (STEPS 5–6)
        </text>

        {/* Step 5 */}
        <rect
          x="28"
          y="200"
          width="206"
          height="84"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.3"
        />
        <text x="42" y="224" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 5
        </text>
        <text x="42" y="247" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Patch Ray Trace
        </text>
        <text x="42" y="269" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Out: PatchSHRaw
        </text>

        <line
          x1="234"
          y1="242"
          x2="270"
          y2="242"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 6a */}
        <rect
          x="272"
          y="200"
          width="196"
          height="84"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="286" y="224" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 6a (mode 0)
        </text>
        <text x="286" y="247" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Temporal EMA
        </text>
        <text x="286" y="269" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          In-place PatchSH[0]
        </text>

        <line
          x1="468"
          y1="242"
          x2="504"
          y2="242"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 6b */}
        <rect
          x="506"
          y="200"
          width="192"
          height="84"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="520" y="224" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 6b (mode 1)
        </text>
        <text x="520" y="247" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Spatial Stride 1
        </text>
        <text x="520" y="269" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          SH[0] → SHRaw
        </text>

        <line
          x1="698"
          y1="242"
          x2="734"
          y2="242"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 6c */}
        <rect
          x="736"
          y="200"
          width="196"
          height="84"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text
          x="750"
          y="224"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12"
          fontWeight="600"
        >
          Step 6c (mode 2)
        </text>
        <text x="750" y="247" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Spatial Stride 2
        </text>
        <text x="750" y="269" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          Out: PatchSH[1]
        </text>

        {/* Multi-bounce feedback loop above row 2 */}
        <path
          d="M 834 200 L 834 170 L 178 170 L 178 198"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          strokeDasharray="6 4"
          markerEnd="url(#scgi-pipe-arr-a)"
        />
        <text
          x="520"
          y="163"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12"
          fontWeight="600"
        >
          prev-bounce read (PatchSH[1])
        </text>

        {/* Connector row 2 -> row 3 */}
        <path
          d="M 834 284 L 834 316 L 166 316 L 166 348"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.5"
          markerEnd="url(#scgi-pipe-arr-a)"
        />

        {/* Row 3 label */}
        <text
          x="28"
          y="338"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          SCREEN-SPACE RESOLVE, DENOISE &amp; INTEGRATION (STEPS 7–9)
        </text>

        {/* Step 7 */}
        <rect
          x="28"
          y="350"
          width="276"
          height="82"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="44" y="374" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 7
        </text>
        <text x="44" y="397" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Screen Resolve (Q / H-res)
        </text>
        <text x="44" y="418" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          6-tier fallback · × intensity
        </text>

        <line
          x1="304"
          y1="391"
          x2="340"
          y2="391"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 8 */}
        <rect
          x="342"
          y="350"
          width="276"
          height="82"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="358" y="374" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 8
        </text>
        <text x="358" y="397" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Temporal + À-Trous Denoise
        </text>
        <text x="358" y="418" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          s=1,2,4 (Q) · s=1,2,4,8 (H)
        </text>

        <line
          x1="618"
          y1="391"
          x2="654"
          y2="391"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-pipe-arr)"
        />

        {/* Step 9 */}
        <rect
          x="656"
          y="350"
          width="276"
          height="82"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.4"
        />
        <text x="672" y="374" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 9
        </text>
        <text x="672" y="397" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Bilateral Upsample &amp; OpenPBR
        </text>
        <text x="672" y="418" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          diffuseOutput → lighting.hlsli
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function ScgiKeyDiagram() {
  return (
    <DiagramFigure
      title="32-bit packed 5D spatial hash key (keyLo)"
      minWidth={800}
      caption={
        <>
          Exact 32-bit packed key mirrored between <code>PackSCGIPatchKeyCPU</code> (
          <code>scgi_types.hpp</code>) and <code>SCGI_PackKeyFromCell</code> (
          <code>include/scgi_hash.hlsli</code>). Encoding <code>normalBin + 1</code> in the top
          nibble reserves <code>0x0</code> (empty) and <code>0xF</code> (tombstone).
        </>
      }
    >
      <svg
        viewBox="0 0 920 185"
        width="920"
        height="185"
        role="img"
        aria-labelledby="scgi-key-t scgi-key-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="scgi-key-t">32-bit packed SCGI patch key layout</title>
        <desc id="scgi-key-d">
          Bits 31-28 normalBin+1 (4 bits), bits 27-26 cascade (2 bits), bits 25-17 cz (9 bits), bits
          16-9 cy (8 bits), and bits 8-0 cx (9 bits).
        </desc>

        {/* Bit index labels */}
        <text x="28" y="32" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          31
        </text>
        <text x="150" y="32" textAnchor="end" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          28
        </text>
        <text x="164" y="32" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          27
        </text>
        <text x="242" y="32" textAnchor="end" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          26
        </text>
        <text x="256" y="32" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          25
        </text>
        <text x="458" y="32" textAnchor="end" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          17
        </text>
        <text x="472" y="32" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          16
        </text>
        <text x="656" y="32" textAnchor="end" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          9
        </text>
        <text x="670" y="32" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          8
        </text>
        <text x="892" y="32" textAnchor="end" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12.5">
          0
        </text>

        {/* Tick lines */}
        <line x1="28" y1="38" x2="28" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />
        <line x1="157" y1="38" x2="157" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />
        <line x1="249" y1="38" x2="249" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />
        <line x1="465" y1="38" x2="465" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />
        <line x1="663" y1="38" x2="663" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />
        <line x1="892" y1="38" x2="892" y2="48" stroke="var(--border-strong)" strokeWidth="1.2" />

        {/* Field boxes */}
        <rect
          x="28"
          y="48"
          width="129"
          height="74"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text
          x="92.5"
          y="80"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="13.5"
          fontWeight="600"
        >
          normalBin+1
        </text>
        <text
          x="92.5"
          y="104"
          textAnchor="middle"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          4 bits [1..14]
        </text>

        <rect
          x="157"
          y="48"
          width="92"
          height="74"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text
          x="203"
          y="80"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="13.5"
          fontWeight="600"
        >
          cascade
        </text>
        <text
          x="203"
          y="104"
          textAnchor="middle"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          2b (0..3)
        </text>

        <rect
          x="249"
          y="48"
          width="216"
          height="74"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text
          x="357"
          y="80"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="14.5"
          fontWeight="600"
        >
          cz (cell Z)
        </text>
        <text
          x="357"
          y="104"
          textAnchor="middle"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          9 bits (512 cells)
        </text>

        <rect
          x="465"
          y="48"
          width="198"
          height="74"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text
          x="564"
          y="80"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="14.5"
          fontWeight="600"
        >
          cy (cell Y)
        </text>
        <text
          x="564"
          y="104"
          textAnchor="middle"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          8 bits (256 cells)
        </text>

        <rect
          x="663"
          y="48"
          width="229"
          height="74"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text
          x="777.5"
          y="80"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="14.5"
          fontWeight="600"
        >
          cx (cell X)
        </text>
        <text
          x="777.5"
          y="104"
          textAnchor="middle"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          9 bits (512 cells)
        </text>

        {/* Legend footer */}
        <rect
          x="28"
          y="138"
          width="864"
          height="34"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text
          x="44"
          y="160"
          fill="var(--ink-secondary)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
        >
          Top nibble ∈ [1..14] → valid key never collides with EMPTY (0x00000000u) or TOMBSTONE (0xFFFFFFFFu)
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function ScgiCascadeMultiBounceDiagram() {
  return (
    <DiagramFigure
      title="4 nested cascades, canonical PatchSH feedback & 6-tier screen resolve"
      minWidth={860}
      caption={
        <>
          Spatial coverage and zero-blackout guarantees of 5D Patch SCGI. Left: 4 nested
          camera-centered cascades with 14-bin normal quantization. Center: non-ping-pong{" "}
          <code>PatchSH[0]</code> → <code>PatchSH[1]</code> buffer ownership feeding multi-bounce
          rays. Right: 6-tier screen resolve fallback ladder preventing dark silhouette seams.
        </>
      }
    >
      <svg
        viewBox="0 0 960 470"
        width="960"
        height="470"
        role="img"
        aria-labelledby="scgi-cmb-t scgi-cmb-d"
        className="mx-auto block h-auto w-full"
      >
        <title id="scgi-cmb-t">SCGI cascades, multi-bounce cache, and 6-tier resolve</title>
        <desc id="scgi-cmb-d">
          Three-column diagram showing four nested camera-centered world cascades and 14 normal
          bins, the canonical PatchSH[0] to PatchSH[1] multi-bounce feedback loop, and the six-tier
          screen resolve fallback ladder.
        </desc>
        <defs>
          <marker
            id="scgi-cmb-arr"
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
            id="scgi-cmb-arr-a"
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

        {/* Column 1: 4 Nested World Cascades + 14-bin normal */}
        <rect
          x="24"
          y="20"
          width="284"
          height="426"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text x="42" y="48" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          4 Nested World Cascades
        </text>
        <text x="42" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          cellSize = base × (1 &lt;&lt; c)
        </text>

        {/* Nested squares centered around (166, 200) */}
        <rect
          x="48"
          y="88"
          width="236"
          height="220"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
          strokeDasharray="6 3"
        />
        <text x="58" y="108" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          C3 · 8× cell
        </text>

        <rect
          x="74"
          y="116"
          width="184"
          height="168"
          rx="4"
          fill="var(--bg)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="84" y="136" fill="var(--ink-secondary)" fontFamily="var(--font-mono)" fontSize="12">
          C2 · 4× cell
        </text>

        <rect
          x="100"
          y="144"
          width="132"
          height="116"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.3"
        />
        <text x="110" y="164" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="12">
          C1 · 2× cell
        </text>

        <rect
          x="126"
          y="174"
          width="80"
          height="62"
          rx="3"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text
          x="166"
          y="200"
          textAnchor="middle"
          fill="var(--accent)"
          fontFamily="var(--font-mono)"
          fontSize="12.5"
          fontWeight="600"
        >
          C0
        </text>
        <text
          x="166"
          y="220"
          textAnchor="middle"
          fill="var(--ink)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          cam
        </text>

        {/* 14-bin normal card */}
        <rect
          x="44"
          y="330"
          width="244"
          height="96"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="58" y="356" fill="var(--ink)" fontSize="13.5" fontWeight="600">
          14-Bin Normal Quantizer
        </text>
        <text x="58" y="380" fill="var(--ink-secondary)" fontSize="12.5">
          • Bins 0..5: 6 cardinal axes
        </text>
        <text x="58" y="400" fill="var(--ink-secondary)" fontSize="12.5">
          • Bins 6..13: 8 octant diagonals
        </text>
        <text x="58" y="418" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          +0.02·cellSize boundary bias
        </text>

        {/* Column 2: Canonical SH & Multi-Bounce Loop */}
        <rect
          x="338"
          y="20"
          width="284"
          height="426"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text x="356" y="48" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          Canonical SH Cache Loop
        </text>
        <text x="356" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Zero ping-pong history loss
        </text>

        <rect
          x="362"
          y="92"
          width="236"
          height="74"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="378" y="118" fill="var(--ink)" fontSize="14" fontWeight="600">
          PatchSHRaw (Trace)
        </text>
        <text x="378" y="140" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 5 golden-angle rays
        </text>
        <text x="378" y="156" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Scratch reused in Step 6b
        </text>

        <line
          x1="480"
          y1="166"
          x2="480"
          y2="206"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-cmb-arr)"
        />
        <text x="490" y="191" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          6a: kConv + EMA
        </text>

        <rect
          x="362"
          y="208"
          width="236"
          height="74"
          rx="4"
          fill="var(--surface)"
          stroke="var(--border-strong)"
          strokeWidth="1.2"
        />
        <text x="378" y="234" fill="var(--ink)" fontSize="14" fontWeight="600">
          PatchSH[0] (EMA)
        </text>
        <text x="378"
          y="256"
          fill="var(--ink-muted)"
          fontFamily="var(--font-mono)"
          fontSize="12"
        >
          Persistent temporal history
        </text>
        <text x="378" y="272" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          sampleCap = 64 frames
        </text>

        <line
          x1="480"
          y1="282"
          x2="480"
          y2="322"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#scgi-cmb-arr-a)"
        />
        <text x="490" y="307" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          6b→6c: 3×3×3 filter
        </text>

        <rect
          x="362"
          y="324"
          width="236"
          height="84"
          rx="4"
          fill="var(--accent-soft)"
          stroke="var(--accent)"
          strokeWidth="1.5"
        />
        <text x="378" y="350" fill="var(--ink)" fontSize="14" fontWeight="600">
          PatchSH[1] (Canonical)
        </text>
        <text x="378" y="372" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          Read by Step 5, 7 &amp; Debug
        </text>
        <text x="378" y="392" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Bounce alloc ≤ 1,024/frame
        </text>

        {/* Feedback loop on left side of column 2 */}
        <path
          d="M 362 366 L 348 366 L 348 129 L 360 129"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          strokeDasharray="5 3"
          markerEnd="url(#scgi-cmb-arr-a)"
        />

        {/* Connector Column 2 -> Column 3 */}
        <line
          x1="598"
          y1="366"
          x2="650"
          y2="366"
          stroke="var(--accent)"
          strokeWidth="1.5"
          markerEnd="url(#scgi-cmb-arr-a)"
        />

        {/* Column 3: 6-tier Screen Resolve Fallback */}
        <rect
          x="652"
          y="20"
          width="284"
          height="426"
          rx="6"
          fill="var(--bg)"
          stroke="var(--border)"
          strokeWidth="1"
        />
        <text x="670" y="48" fill="var(--ink)" fontSize="14.5" fontWeight="600">
          6-Tier Resolve Ladder
        </text>
        <text x="670" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">
          Step 7 · Zero-blackout guarantee
        </text>

        {[
          { n: "1", title: "Jittered 2×2×2 trilinear", sub: "nDot ≥ 0.72 · plane ≤ 0.85", hi: true },
          { n: "2", title: "Unjittered 2×2×2 lookup", sub: "exact worldPos (0.70 / 0.90)", hi: false },
          { n: "3", title: "Exact single-cell hash", sub: "direct key · nDot ≥ 0.25", hi: false },
          { n: "4", title: "Relaxed 2×2×2 trilinear", sub: "nDot ≥ 0.35 · plane ≤ 1.50", hi: false },
          { n: "5", title: "Coarser cascade + 1", sub: "2×2×2 lookup (0.50 / 1.25)", hi: false },
          { n: "6", title: "Sky SH fallback", sub: "SCGI_EvalSkySH if enableIBL", hi: false },
        ].map((tier, idx) => {
          const y = 88 + idx * 58;
          return (
            <g key={tier.n}>
              <rect
                x="670"
                y={y}
                width="248"
                height="48"
                rx="4"
                fill={tier.hi ? "var(--accent-soft)" : "var(--surface)"}
                stroke={tier.hi ? "var(--accent)" : "var(--border-strong)"}
                strokeWidth={tier.hi ? "1.4" : "1.1"}
              />
              <text
                x="684"
                y={y + 20}
                fill={tier.hi ? "var(--accent)" : "var(--ink)"}
                fontSize="13"
                fontWeight="600"
              >
                {tier.n}. {tier.title}
              </text>
              <text
                x="684"
                y={y + 38}
                fill="var(--ink-muted)"
                fontFamily="var(--font-mono)"
                fontSize="12"
              >
                {tier.sub}
              </text>
            </g>
          );
        })}
      </svg>
    </DiagramFigure>
  );
}
