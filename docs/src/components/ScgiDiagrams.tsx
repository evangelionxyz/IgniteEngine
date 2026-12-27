export function ScgiPipelineDiagram() {
  return (
    <figure className="my-5 overflow-hidden rounded-[4px] border border-[var(--border)] bg-[var(--bg)]">
      <div className="overflow-x-auto bg-[var(--surface)] p-4">
        <svg
          viewBox="0 0 780 280"
          width="780"
          height="280"
          role="img"
          aria-labelledby="scgi-arch-t scgi-arch-d"
          className="mx-auto block h-auto max-w-full"
        >
          <title id="scgi-arch-t">SCGI per-frame GPU pipeline</title>
          <desc id="scgi-arch-d">
            Steps 0 through 9 from acceleration structure update through OpenPBR integration with persistent PatchSH[0] and PatchSH[1] feedback.
          </desc>
          <defs>
            <marker id="ign-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
              <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
            </marker>
            <marker id="ign-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
              <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
            </marker>
          </defs>

          <rect x="10" y="20" width="136" height="54" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="20" y="39" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 0</text>
          <text x="20" y="55" fill="var(--ink)" fontSize="11.5" fontWeight="600">Accel &amp; CDF</text>
          <text x="20" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">TLAS / HLBVH</text>

          <line x1="146" y1="47" x2="166" y2="47" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="168" y="20" width="128" height="54" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="178" y="39" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 1</text>
          <text x="178" y="55" fill="var(--ink)" fontSize="11.5" fontWeight="600">Patch Clear</text>
          <text x="178" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">Mode 0 / 1 / 2</text>

          <line x1="296" y1="47" x2="316" y2="47" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="318" y="20" width="142" height="54" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="328" y="39" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 2</text>
          <text x="328" y="55" fill="var(--ink)" fontSize="11.5" fontWeight="600">Defrag &amp; Drain</text>
          <text x="328" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">Queue &lt;= 1024</text>

          <line x1="460" y1="47" x2="480" y2="47" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="482" y="20" width="136" height="54" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="492" y="39" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 3</text>
          <text x="492" y="55" fill="var(--ink)" fontSize="11.5" fontWeight="600">Patch Alloc</text>
          <text x="492" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">Half-res 2x2 jit</text>

          <line x1="618" y1="47" x2="638" y2="47" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="640" y="20" width="130" height="54" rx="3" fill="var(--bg)" stroke="var(--border-strong)" strokeDasharray="4 3" />
          <text x="650" y="39" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 4 (opt)</text>
          <text x="650" y="55" fill="var(--ink)" fontSize="11.5" fontWeight="600">Light Hit Pool</text>
          <text x="650" y="68" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">&gt; 4 local lights</text>

          <path d="M 705 74 L 705 94 L 96 94 L 96 122" fill="none" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="10" y="124" width="186" height="56" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="20" y="143" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 5</text>
          <text x="20" y="159" fill="var(--ink)" fontSize="11.5" fontWeight="600">Patch Ray Trace</text>
          <text x="20" y="172" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">Out: PatchSHRaw</text>

          <line x1="196" y1="152" x2="222" y2="152" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="224" y="124" width="168" height="56" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="234" y="143" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 6a (mode 0)</text>
          <text x="234" y="159" fill="var(--ink)" fontSize="11.5" fontWeight="600">Temporal EMA</text>
          <text x="234" y="172" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">In-place PatchSH[0]</text>

          <line x1="392" y1="152" x2="418" y2="152" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="420" y="124" width="160" height="56" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="430" y="143" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 6b (mode 1)</text>
          <text x="430" y="159" fill="var(--ink)" fontSize="11.5" fontWeight="600">Spatial Step 1</text>
          <text x="430" y="172" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">SH[0] -&gt; SHRaw</text>

          <line x1="580" y1="152" x2="606" y2="152" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="608" y="124" width="162" height="56" rx="3" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.2" />
          <text x="618" y="143" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="9.5" fontWeight="600">Step 6c (mode 2)</text>
          <text x="618" y="159" fill="var(--ink)" fontSize="11.5" fontWeight="600">Spatial Step 2</text>
          <text x="618" y="172" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">Out: PatchSH[1]</text>

          <path d="M 689 124 L 689 106 L 138 106 L 138 122" fill="none" stroke="var(--accent)" strokeWidth="1.15" strokeDasharray="4 3" markerEnd="url(#ign-arr-a)" />
          <text x="348" y="102" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="9">prev-bounce read (PatchSH[1])</text>

          <path d="M 689 180 L 689 198 L 116 198 L 116 214" fill="none" stroke="var(--accent)" strokeWidth="1.2" markerEnd="url(#ign-arr-a)" />

          <rect x="10" y="216" width="222" height="52" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="20" y="234" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 7</text>
          <text x="20" y="249" fill="var(--ink)" fontSize="11.5" fontWeight="600">Screen Resolve (Q/H-res)</text>
          <text x="20" y="261" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">6-tier fallback + intensity</text>

          <line x1="232" y1="242" x2="262" y2="242" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="264" y="216" width="242" height="52" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="274" y="234" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 8</text>
          <text x="274" y="249" fill="var(--ink)" fontSize="11.5" fontWeight="600">Temporal + A-Trous Denoise</text>
          <text x="274" y="261" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">s=1,2,4 (Q) | s=1,2,4,8 (H)</text>

          <line x1="506" y1="242" x2="536" y2="242" stroke="var(--ink-muted)" strokeWidth="1.2" markerEnd="url(#ign-arr)" />

          <rect x="538" y="216" width="232" height="52" rx="3" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="548" y="234" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">Step 9</text>
          <text x="548" y="249" fill="var(--ink)" fontSize="11.5" fontWeight="600">Bilateral Upsample &amp; PBR</text>
          <text x="548" y="261" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9">diffuseOutput -&gt; lighting.hlsli</text>
        </svg>
      </div>
      <figcaption className="border-t border-[var(--border)] px-3.5 py-2 text-[12.5px] text-[var(--ink-muted)]">
        Per-frame SCGI GPU pipeline. Dashed amber path shows multi-bounce feedback reading canonical filtered <code>PatchSH[1]</code>.
      </figcaption>
    </figure>
  );
}

export function ScgiKeyDiagram() {
  return (
    <figure className="my-5 overflow-hidden rounded-[4px] border border-[var(--border)] bg-[var(--bg)]">
      <div className="overflow-x-auto bg-[var(--surface)] p-4">
        <svg
          viewBox="0 0 760 104"
          width="760"
          height="104"
          role="img"
          aria-labelledby="scgi-key-t scgi-key-d"
          className="mx-auto block h-auto max-w-full"
        >
          <title id="scgi-key-t">32-bit packed SCGI patch key layout</title>
          <desc id="scgi-key-d">
            Bits 31-28 normalBin+1 (4 bits), 27-26 cascade (2 bits), 25-17 cz (9 bits), 16-9 cy (8 bits), 8-0 cx (9 bits).
          </desc>
          <text x="16" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">31</text>
          <text x="90" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">28</text>
          <text x="112" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">27</text>
          <text x="148" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">26</text>
          <text x="170" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">25</text>
          <text x="342" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">17</text>
          <text x="364" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">16</text>
          <text x="518" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">9</text>
          <text x="538" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">8</text>
          <text x="734" y="16" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">0</text>

          <rect x="16" y="24" width="91" height="44" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.2" />
          <text x="61.5" y="44" textAnchor="middle" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="10.5" fontWeight="600">normalBin+1</text>
          <text x="61.5" y="59" textAnchor="middle" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="9.5">4b [1..14]</text>

          <rect x="107" y="24" width="56" height="44" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="135" y="44" textAnchor="middle" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="10.5" fontWeight="600">cascade</text>
          <text x="135" y="59" textAnchor="middle" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">2b 0..3</text>

          <rect x="163" y="24" width="196" height="44" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="261" y="44" textAnchor="middle" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="11" fontWeight="600">cz (cell Z)</text>
          <text x="261" y="59" textAnchor="middle" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">9b (512 cells)</text>

          <rect x="359" y="24" width="174" height="44" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="446" y="44" textAnchor="middle" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="11" fontWeight="600">cy (cell Y)</text>
          <text x="446" y="59" textAnchor="middle" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">8b (256 cells)</text>

          <rect x="533" y="24" width="211" height="44" fill="var(--bg)" stroke="var(--border-strong)" />
          <text x="638.5" y="44" textAnchor="middle" fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="11" fontWeight="600">cx (cell X)</text>
          <text x="638.5" y="59" textAnchor="middle" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="9.5">9b (512 cells)</text>

          <text x="16" y="90" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="10">
            Top nibble is never 0x0 (EMPTY = 0u) and never 0xF (TOMBSTONE = 0xFFFFFFFFu).
          </text>
        </svg>
      </div>
      <figcaption className="border-t border-[var(--border)] px-3.5 py-2 text-[12.5px] text-[var(--ink-muted)]">
        Exact 32-bit packed key mirrored between <code>PackSCGIPatchKeyCPU</code> and <code>SCGI_PackKeyFromCell</code>.
      </figcaption>
    </figure>
  );
}
