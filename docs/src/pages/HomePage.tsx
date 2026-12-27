import { useMemo, useState } from "react";
import { Link } from "react-router-dom";
import { Check, Copy, Expand } from "lucide-react";
import {
  CLONE_CMD,
  EXAMPLE_CATEGORIES,
  EXAMPLE_SCREENSHOTS,
  FEATURED_EXAMPLES,
  GITHUB_URL,
  type ExampleCategory,
} from "../data/examples";
import { BUILD_TABS } from "../data/docsContent";
import { DOC_NAV_GROUPS } from "../data/navigation";
import { Tabs } from "../components/Tabs";
import { LightboxDialog } from "../components/LightboxDialog";

const SUBSYSTEMS = [
  {
    title: "Core runtime, ECS & assets",
    desc: "Application layer stack, VFS, EnTT scene graph, .ixscene serialization, prefabs, FBX/glTF import, LODs, and hot-reloadable asset registry.",
    to: "/docs/core-runtime",
  },
  {
    title: "Vulkan 1.4 & NRI renderer",
    desc: "OpenPBR materials, shadows, decoupled NONE/MSAA/FXAA/TAA, XeGTAO, Hi-Z Screen-Space Reflections, and live SPIR-V shader reflection.",
    to: "/docs/rendering",
  },
  {
    title: "5D World-Space Patch SCGI",
    desc: "Compute-first global illumination with a 131K direct-indexed hash table, 4 cascades, HW RayQuery, and GPU HLBVH fallback.",
    to: "/docs/scgi",
  },
  {
    title: "Physics, animation & audio",
    desc: "Jolt 3D & Box2D 2D physics, vehicles & character controllers, Animator state machines, BlendSpaces, IK, ragdolls, and FMOD DSP mixing.",
    to: "/docs/physics",
  },
  {
    title: "AI navigation & terrain",
    desc: "Custom grid/graph A* NavMesh & NavCrowd steering, BehaviorTrees & perception, streamed heightfield terrain, GPU culling, RVT, and foliage.",
    to: "/docs/ai-terrain",
  },
  {
    title: "GPUI editor, scripting & MCP",
    desc: "7-stage Rust editor with flat #[repr(C)] FFI, .NET 10 C# & Lua 5.4 scripting, authoritative 60 Hz networking, packaging, and MCP automation.",
    to: "/docs/editor",
  },
];

export function HomePage() {
  const [heroShotId, setHeroShotId] = useState(FEATURED_EXAMPLES[0].id);
  const [category, setCategory] = useState<ExampleCategory>("all");
  const [lightboxIndex, setLightboxIndex] = useState<number | null>(null);
  const [cloned, setCloned] = useState(false);

  const activeHero =
    FEATURED_EXAMPLES.find((s) => s.id === heroShotId) ?? FEATURED_EXAMPLES[0];

  const galleryShots = useMemo(() => {
    if (category === "all") return EXAMPLE_SCREENSHOTS;
    return EXAMPLE_SCREENSHOTS.filter((s) => s.category === category);
  }, [category]);

  const handleCopyClone = async () => {
    try {
      await navigator.clipboard.writeText(CLONE_CMD);
      setCloned(true);
      setTimeout(() => setCloned(false), 1500);
    } catch {
      setCloned(false);
    }
  };

  const openInLightbox = (id: string) => {
    const idx = EXAMPLE_SCREENSHOTS.findIndex((s) => s.id === id);
    if (idx >= 0) setLightboxIndex(idx);
  };

  return (
    <main id="main-content" className="flex-1">
      {/* Asymmetric Editorial Hero + Live Editor Showcase */}
      <section className="border-b border-[var(--border)] bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 pt-12 pb-12 lg:px-6 lg:pt-16 lg:pb-16">
          <div className="grid gap-10 lg:grid-cols-12 lg:items-end">
            <div className="lg:col-span-7">
              <h1 className="m-0 max-w-[18ch] text-[clamp(32px,5vw,52px)] leading-[1.08] font-bold tracking-[-0.03em] text-[var(--ink)]">
                Ignite Engine
              </h1>
              <p className="mt-4 mb-0 max-w-[60ch] text-[17px] leading-[1.58] text-[var(--ink-secondary)]">
                A work-in-progress C++23 game engine combining a Vulkan 1.4 / NRI renderer, zero-bake 5D Patch Global Illumination, a Rust GPUI editor, and .NET 10 C# plus Lua 5.4 scripting.
              </p>

              <div className="mt-7 flex flex-wrap items-center gap-3">
                <Link
                  to="/docs/setup"
                  className="inline-flex h-10 items-center rounded-[2px] border border-[var(--accent)] bg-[var(--accent)] px-4 text-[14px] font-semibold text-[var(--accent-fg)] hover:bg-[var(--accent-hover)] hover:no-underline"
                >
                  Read documentation
                </Link>
                <a
                  href={GITHUB_URL}
                  target="_blank"
                  rel="noreferrer"
                  className="inline-flex h-10 items-center gap-2 rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-4 text-[14px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)] hover:no-underline"
                >
                  <svg width="15" height="15" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
                    <path d="M8 0a8 8 0 0 0-2.53 15.59c.4.07.55-.17.55-.38l-.01-1.49c-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82a7.4 7.4 0 0 1 4 0c1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48l-.01 2.2c0 .21.15.46.55.38A8 8 0 0 0 8 0Z" />
                  </svg>
                  <span>GitHub source code</span>
                </a>
                <Link
                  to="/docs/scgi"
                  className="inline-flex h-10 items-center rounded-[2px] border border-[var(--border)] bg-[var(--surface)] px-3.5 text-[14px] font-medium text-[var(--ink-secondary)] hover:bg-[var(--surface-raised)] hover:text-[var(--ink)] hover:no-underline"
                >
                  SCGI reference
                </Link>
              </div>
            </div>

            <div className="lg:col-span-5">
              <div className="overflow-hidden rounded-[3px] border border-[var(--border)] bg-[var(--surface)]">
                <div className="flex items-center justify-between gap-2 border-b border-[var(--border)] px-3 py-2">
                  <span className="font-[var(--font-mono)] text-[12.5px] font-medium text-[var(--ink-muted)]">
                    Clone development branch
                  </span>
                  <button
                    type="button"
                    onClick={handleCopyClone}
                    aria-label={cloned ? "Clone command copied" : "Copy clone command"}
                    className="inline-flex items-center gap-1 rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2.5 py-0.5 font-[var(--font-mono)] text-[12px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)]"
                  >
                    {cloned ? <Check size={12} aria-hidden="true" /> : <Copy size={12} aria-hidden="true" />}
                    <span>{cloned ? "Copied" : "Copy"}</span>
                  </button>
                </div>
                <pre
                  role="region"
                  aria-label="Git clone command"
                  tabIndex={0}
                  className="m-0 overflow-x-auto bg-[var(--bg)] px-3 py-2.5"
                >
                  <code>{CLONE_CMD}</code>
                </pre>
              </div>
              <dl className="mt-3 grid grid-cols-3 border border-[var(--border)] bg-[var(--surface)] text-[13px]">
                <div className="border-r border-[var(--border)] px-3 py-2">
                  <dt className="text-[12px] text-[var(--ink-muted)]">Core</dt>
                  <dd className="m-0 font-[var(--font-mono)] font-medium text-[var(--ink)]">C++23 / Rust</dd>
                </div>
                <div className="border-r border-[var(--border)] px-3 py-2">
                  <dt className="text-[12px] text-[var(--ink-muted)]">Graphics</dt>
                  <dd className="m-0 font-[var(--font-mono)] font-medium text-[var(--ink)]">Vulkan 1.4</dd>
                </div>
                <div className="px-3 py-2">
                  <dt className="text-[12px] text-[var(--ink-muted)]">Scripting</dt>
                  <dd className="m-0 font-[var(--font-mono)] font-medium text-[var(--ink)]">C# &amp; Lua 5.4</dd>
                </div>
              </dl>
            </div>
          </div>

          {/* Framed Live Editor Showcase */}
          <figure className="mt-10 overflow-hidden rounded-[4px] border border-[var(--border-strong)] bg-[var(--surface)]">
            <div className="flex flex-wrap items-center justify-between gap-2 border-b border-[var(--border)] bg-[var(--surface)] px-3 py-2">
              <div
                role="tablist"
                aria-label="Featured editor scenes"
                className="ignite-tablist border-b-0"
              >
                {FEATURED_EXAMPLES.map((shot) => {
                  const selected = shot.id === activeHero.id;
                  return (
                    <button
                      key={shot.id}
                      type="button"
                      role="tab"
                      aria-selected={selected}
                      onClick={() => setHeroShotId(shot.id)}
                      className="ignite-tab py-1.5 text-[13.5px]"
                    >
                      {shot.shortLabel}
                    </button>
                  );
                })}
              </div>
              <button
                type="button"
                onClick={() => openInLightbox(activeHero.id)}
                className="inline-flex shrink-0 items-center gap-1.5 rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2.5 py-1 text-[13px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)]"
              >
                <Expand size={13} aria-hidden="true" />
                <span>Inspect full size</span>
              </button>
            </div>

            <div className="bg-[#0c0d10]">
              <img
                key={activeHero.id}
                src={activeHero.src}
                alt={activeHero.title}
                width={activeHero.width}
                height={activeHero.height}
                fetchPriority={activeHero.id === FEATURED_EXAMPLES[0].id ? "high" : undefined}
                className="block max-h-[680px] w-full object-cover object-top"
              />
            </div>

            <figcaption className="flex flex-col gap-1 border-t border-[var(--border)] bg-[var(--bg)] px-4 py-3 sm:flex-row sm:items-center sm:justify-between">
              <span className="text-[14px] text-[var(--ink-secondary)]">
                <strong className="font-semibold text-[var(--ink)]">{activeHero.title}:</strong>{" "}
                {activeHero.caption}
              </span>
              <span className="shrink-0 font-[var(--font-mono)] text-[12.5px] text-[var(--ink-muted)]">
                {activeHero.width}×{activeHero.height}
              </span>
            </figcaption>
          </figure>
        </div>
      </section>

      {/* Project Description & Core Subsystems */}
      <section className="border-b border-[var(--border)] bg-[var(--surface)]">
        <div className="mx-auto max-w-[1360px] px-4 py-14 lg:px-6 lg:py-16">
          <div className="max-w-[66ch]">
            <h2 className="m-0 text-[24px] font-semibold tracking-[-0.02em] text-[var(--ink)]">
              Built for modern rendering and fast iteration
            </h2>
            <p className="mt-3 mb-0 text-[16px] leading-[1.62] text-[var(--ink-secondary)]">
              Ignite Engine splits runtime simulation, rendering, physics, AI, terrain, and authoring UI into focused native modules documented from the ground up. Prototype gameplay in hot-reloadable Lua 5.4 or compiled .NET 10 C#, debug shaders and Vulkan barriers live, and ship standalone executables with zero editor overhead.
            </p>
          </div>

          <div className="mt-8 grid gap-px border border-[var(--border)] bg-[var(--border)] sm:grid-cols-2 lg:grid-cols-3">
            {SUBSYSTEMS.map((sub) => (
              <div
                key={sub.title}
                className="flex flex-col justify-between bg-[var(--bg)] p-5"
              >
                <div>
                  <h3 className="m-0 text-[15.5px] font-semibold text-[var(--ink)]">{sub.title}</h3>
                  <p className="mt-2 mb-0 text-[14px] leading-[1.58] text-[var(--ink-muted)]">
                    {sub.desc}
                  </p>
                </div>
                <Link
                  to={sub.to}
                  className="mt-4 inline-block text-[13.5px] font-medium text-[var(--accent)]"
                >
                  Read guide
                </Link>
              </div>
            ))}
          </div>
        </div>
      </section>

      {/* Quick Start Build Tabs */}
      <section className="border-b border-[var(--border)] bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 py-14 lg:px-6 lg:py-16">
          <div className="grid gap-10 lg:grid-cols-12">
            <div className="lg:col-span-4">
              <h2 className="m-0 text-[24px] font-semibold tracking-[-0.02em] text-[var(--ink)]">
                From clone to first build
              </h2>
              <p className="mt-3 mb-0 text-[15.5px] leading-[1.62] text-[var(--ink-secondary)]">
                Bootstrap scripts fetch the Vulkan SDK, Autodesk FBX SDK, AMD FidelityFX, and Premake5 automatically so you can open <code>IGN.slnx</code> or run <code>make</code> right away.
              </p>
              <div className="mt-5 flex flex-wrap gap-4">
                <Link to="/docs/setup" className="text-[14px] font-medium text-[var(--accent)]">
                  Prerequisites &amp; setup
                </Link>
                <Link to="/docs/build" className="text-[14px] font-medium text-[var(--accent)]">
                  Full build guide
                </Link>
              </div>
            </div>
            <div className="lg:col-span-8">
              <Tabs ariaLabel="Quick start build platform" items={BUILD_TABS} defaultId="windows" />
            </div>
          </div>
        </div>
      </section>

      {/* Curated Example Screenshots Gallery (All 12 captures) */}
      <section className="border-b border-[var(--border)] bg-[var(--surface)]" id="gallery">
        <div className="mx-auto max-w-[1360px] px-4 py-14 lg:px-6 lg:py-16">
          <div className="flex flex-col gap-4 sm:flex-row sm:items-end sm:justify-between">
            <div>
              <h2 className="m-0 text-[24px] font-semibold tracking-[-0.02em] text-[var(--ink)]">
                Example screenshots
              </h2>
              <p className="mt-2 mb-0 text-[15px] text-[var(--ink-muted)]">
                All 12 engine captures from <code>ignite/editor/resources/examples</code>. Click any frame to inspect at full resolution.
              </p>
            </div>

            <div
              role="tablist"
              aria-label="Filter example screenshots"
              className="ignite-tablist border-b-0"
            >
              {EXAMPLE_CATEGORIES.map((cat) => (
                <button
                  key={cat.id}
                  type="button"
                  role="tab"
                  aria-selected={category === cat.id}
                  onClick={() => setCategory(cat.id)}
                  className="ignite-tab py-1.5 text-[13.5px]"
                >
                  {cat.label}
                </button>
              ))}
            </div>
          </div>

          <div className="mt-7 grid gap-4 sm:grid-cols-2 lg:grid-cols-3">
            {galleryShots.map((shot) => (
              <figure
                key={shot.id}
                className="group m-0 overflow-hidden rounded-[3px] border border-[var(--border)] bg-[var(--bg)]"
              >
                <button
                  type="button"
                  onClick={() => openInLightbox(shot.id)}
                  aria-label={`Open full-size screenshot: ${shot.title}`}
                  className="block w-full overflow-hidden border-0 bg-[#0c0d10] p-0 text-left cursor-pointer"
                >
                  <img
                    src={shot.src}
                    alt={shot.title}
                    width={shot.width}
                    height={shot.height}
                    loading="lazy"
                    className="aspect-[16/9] w-full object-cover object-top"
                  />
                </button>
                <figcaption className="flex items-start justify-between gap-2 border-t border-[var(--border)] px-3.5 py-2.5">
                  <div className="min-w-0">
                    <div className="truncate text-[14px] font-semibold text-[var(--ink)]">
                      {shot.title}
                    </div>
                    <p className="mt-0.5 mb-0 line-clamp-2 text-[13px] leading-[1.48] text-[var(--ink-muted)]">
                      {shot.caption}
                    </p>
                  </div>
                </figcaption>
              </figure>
            ))}
          </div>
        </div>
      </section>

      {/* Documentation Directory */}
      <section className="bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 py-14 lg:px-6 lg:py-16">
          <div className="flex flex-col gap-2 sm:flex-row sm:items-end sm:justify-between">
            <div>
              <h2 className="m-0 text-[24px] font-semibold tracking-[-0.02em] text-[var(--ink)]">
                Explore documentation
              </h2>
              <p className="mt-1.5 mb-0 text-[15px] text-[var(--ink-muted)]">
                16 ground-up guides organized across 5 layers from bootstrap and ECS to SCGI, simulation, and MCP automation.
              </p>
            </div>
            <Link
              to="/docs/overview"
              className="shrink-0 text-[14px] font-medium text-[var(--accent)]"
            >
              Start at Overview
            </Link>
          </div>
          <div className="mt-8 grid gap-x-10 gap-y-10 lg:grid-cols-2">
            {DOC_NAV_GROUPS.map((group, idx) => {
              const isFullWidth = idx === DOC_NAV_GROUPS.length - 1 && DOC_NAV_GROUPS.length % 2 === 1;
              return (
                <div key={group.label} className={isFullWidth ? "lg:col-span-2" : undefined}>
                  <h3 className="m-0 border-b border-[var(--border)] pb-2 text-[14px] font-semibold text-[var(--ink-muted)]">
                    {group.label}
                  </h3>
                  <ul
                    className={
                      isFullWidth
                        ? "m-0 grid list-none gap-x-10 p-0 md:grid-cols-2"
                        : "m-0 list-none p-0"
                    }
                  >
                    {group.items.map((item) => (
                      <li key={item.slug} className="border-b border-[var(--border-subtle)]">
                        <Link
                          to={`/docs/${item.slug}`}
                          className="flex flex-col gap-1 py-3.5 hover:bg-[var(--surface)] hover:no-underline sm:px-2"
                        >
                          <span className="text-[15px] font-semibold text-[var(--ink)]">
                            {item.title}
                          </span>
                          <span className="text-[13.5px] leading-[1.5] text-[var(--ink-muted)]">
                            {item.summary}
                          </span>
                        </Link>
                      </li>
                    ))}
                  </ul>
                </div>
              );
            })}
          </div>
        </div>
      </section>

      <LightboxDialog
        shots={EXAMPLE_SCREENSHOTS}
        activeIndex={lightboxIndex}
        onClose={() => setLightboxIndex(null)}
        onChangeIndex={setLightboxIndex}
      />
    </main>
  );
}
