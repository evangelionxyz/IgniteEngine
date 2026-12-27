import { useMemo, useState } from "react";
import { Link } from "react-router-dom";
import { ArrowUpRight, Check, Copy, Expand } from "lucide-react";
import { AnimatePresence, motion } from "framer-motion";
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
import { highlightCode } from "../utils/highlightCode";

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

const HERO_EASE: [number, number, number, number] = [0.22, 1, 0.36, 1];

export function HomePage() {
  const [heroShotId, setHeroShotId] = useState(FEATURED_EXAMPLES[0].id);
  const [category, setCategory] = useState<ExampleCategory>("all");
  const [lightboxIndex, setLightboxIndex] = useState<number | null>(null);
  const [cloned, setCloned] = useState(false);

  const activeHero =
    FEATURED_EXAMPLES.find((s) => s.id === heroShotId) ?? FEATURED_EXAMPLES[0];

  const highlightedClone = useMemo(() => highlightCode(CLONE_CMD, "bash"), []);

  const galleryShots = useMemo(() => {
    if (category === "all") return EXAMPLE_SCREENSHOTS;
    return EXAMPLE_SCREENSHOTS.filter((s) => s.category === category);
  }, [category]);

  const handleCopyClone = async () => {
    try {
      await navigator.clipboard.writeText(CLONE_CMD);
      setCloned(true);
      setTimeout(() => setCloned(false), 1600);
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
      {/* Editorial Hero + Live Editor Showcase */}
      <section className="border-b border-[var(--border-subtle)] bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 pt-12 pb-16 lg:px-6 lg:pt-16 lg:pb-20">
          <div className="grid gap-10 lg:grid-cols-12 lg:items-end">
            <motion.div
              initial={{ opacity: 0, y: 12 }}
              animate={{ opacity: 1, y: 0 }}
              transition={{ duration: 0.42, ease: HERO_EASE }}
              className="lg:col-span-7"
            >
              <h1 className="m-0 max-w-[18ch] font-[var(--font-display)] text-[clamp(36px,5.2vw,56px)] leading-[1.06] font-semibold tracking-[-0.032em] text-[var(--ink)]">
                Ignite Engine
              </h1>
              <p className="mt-4 mb-0 max-w-[58ch] text-[17.5px] font-normal leading-[1.7] text-[var(--ink-secondary)] text-justify [hyphens:auto]">
                A work-in-progress C++23 game engine combining a Vulkan 1.4 / NRI renderer, zero-bake 5D Patch Global Illumination, a Rust GPUI editor, and .NET 10 C# plus Lua 5.4 scripting.
              </p>

              <div className="mt-8 flex flex-wrap items-center gap-3">
                <Link
                  to="/docs/setup"
                  className="inline-flex h-10 items-center rounded-xl bg-[var(--accent)] px-5 text-[14.5px] font-medium text-[var(--accent-fg)] transition-colors hover:bg-[var(--accent-hover)] hover:no-underline"
                >
                  Read documentation
                </Link>
                <a
                  href={GITHUB_URL}
                  target="_blank"
                  rel="noreferrer"
                  className="surface-control inline-flex h-10 items-center gap-2 rounded-xl ps-3.5 pe-4 text-[14.5px] font-medium text-[var(--ink)] hover:no-underline"
                >
                  <svg width="15" height="15" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
                    <path d="M8 0a8 8 0 0 0-2.53 15.59c.4.07.55-.17.55-.38l-.01-1.49c-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82a7.4 7.4 0 0 1 4 0c1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48l-.01 2.2c0 .21.15.46.55.38A8 8 0 0 0 8 0Z" />
                  </svg>
                  <span>GitHub source</span>
                </a>
                <Link
                  to="/docs/scgi"
                  className="inline-flex h-10 items-center rounded-xl bg-[var(--surface)] px-4 text-[14.5px] font-normal text-[var(--ink-secondary)] transition-colors hover:bg-[var(--surface-raised)] hover:text-[var(--ink)] hover:no-underline"
                >
                  SCGI reference
                </Link>
              </div>
            </motion.div>

            <motion.div
              initial={{ opacity: 0, y: 12 }}
              animate={{ opacity: 1, y: 0 }}
              transition={{ duration: 0.42, delay: 0.08, ease: HERO_EASE }}
              className="lg:col-span-5"
            >
              <div className="surface-card overflow-hidden rounded-xl bg-[var(--code-bg)]">
                <div className="flex items-center justify-between gap-2 border-b border-[var(--border-subtle)] bg-[var(--code-header)] px-3.5 py-2">
                  <span className="font-[var(--font-mono)] text-[12px] font-normal text-[var(--ink-muted)]">
                    Clone development branch
                  </span>
                  <button
                    type="button"
                    onClick={handleCopyClone}
                    aria-label={cloned ? "Clone command copied" : "Copy clone command"}
                    className="surface-control inline-flex cursor-pointer items-center gap-1.5 rounded-lg ps-2.5 pe-3 py-1 font-[var(--font-sans)] text-[12px] font-medium text-[var(--ink)]"
                  >
                    <AnimatePresence mode="wait" initial={false}>
                      {cloned ? (
                        <motion.span
                          key="check"
                          initial={{ opacity: 0, scale: 0.7 }}
                          animate={{ opacity: 1, scale: 1 }}
                          exit={{ opacity: 0, scale: 0.7 }}
                          transition={{ duration: 0.14 }}
                          className="inline-flex text-[var(--accent)]"
                        >
                          <Check size={12} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
                        </motion.span>
                      ) : (
                        <motion.span
                          key="copy"
                          initial={{ opacity: 0, scale: 0.7 }}
                          animate={{ opacity: 1, scale: 1 }}
                          exit={{ opacity: 0, scale: 0.7 }}
                          transition={{ duration: 0.14 }}
                          className="inline-flex text-[var(--ink-muted)]"
                        >
                          <Copy size={12} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
                        </motion.span>
                      )}
                    </AnimatePresence>
                    <span>{cloned ? "Copied" : "Copy"}</span>
                  </button>
                </div>
                <pre
                  role="region"
                  aria-label="Git clone command"
                  tabIndex={0}
                  className="m-0 overflow-x-auto bg-[var(--code-bg)] px-3.5 py-3"
                >
                  <code>{highlightedClone}</code>
                </pre>
              </div>

              <dl className="surface-card mt-3 grid grid-cols-3 divide-x divide-[var(--border-subtle)] overflow-hidden rounded-xl text-[13px]">
                <div className="px-3.5 py-2.5">
                  <dt className="text-[12px] font-normal text-[var(--ink-muted)]">Core</dt>
                  <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[13px] font-normal text-[var(--ink)]">
                    C++23 / Rust
                  </dd>
                </div>
                <div className="px-3.5 py-2.5">
                  <dt className="text-[12px] font-normal text-[var(--ink-muted)]">Graphics</dt>
                  <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[13px] font-normal text-[var(--ink)]">
                    Vulkan 1.4
                  </dd>
                </div>
                <div className="px-3.5 py-2.5">
                  <dt className="text-[12px] font-normal text-[var(--ink-muted)]">Scripting</dt>
                  <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[13px] font-normal text-[var(--ink)]">
                    C# &amp; Lua 5.4
                  </dd>
                </div>
              </dl>
            </motion.div>
          </div>

          {/* Framed Live Editor Showcase (concentric radius: rounded-2xl outer + p-2 -> rounded-lg inner) */}
          <motion.figure
            initial={{ opacity: 0, y: 16 }}
            animate={{ opacity: 1, y: 0 }}
            transition={{ duration: 0.48, delay: 0.14, ease: HERO_EASE }}
            className="surface-card mt-12 overflow-hidden rounded-2xl p-2"
          >
            <div className="flex flex-wrap items-center justify-between gap-2 px-2 pb-2">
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
                      <span className="relative z-10">{shot.shortLabel}</span>
                      {selected && (
                        <motion.span
                          layoutId="hero-scene-indicator"
                          transition={{ type: "spring", stiffness: 460, damping: 36 }}
                          aria-hidden="true"
                          className="pointer-events-none absolute inset-x-1 bottom-0 h-[2px] rounded-full bg-[var(--accent)]"
                        />
                      )}
                    </button>
                  );
                })}
              </div>
              <button
                type="button"
                onClick={() => openInLightbox(activeHero.id)}
                className="surface-control inline-flex shrink-0 cursor-pointer items-center gap-1.5 rounded-lg ps-2.5 pe-3 py-1.5 text-[13px] font-medium text-[var(--ink)]"
              >
                <Expand size={13} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
                <span>Inspect full size</span>
              </button>
            </div>

            <div className="overflow-hidden rounded-lg bg-[#0c0e13]">
              <AnimatePresence mode="wait">
                <motion.img
                  key={activeHero.id}
                  src={activeHero.src}
                  alt={activeHero.title}
                  width={activeHero.width}
                  height={activeHero.height}
                  fetchPriority={activeHero.id === FEATURED_EXAMPLES[0].id ? "high" : undefined}
                  initial={{ opacity: 0.25 }}
                  animate={{ opacity: 1 }}
                  exit={{ opacity: 0.25 }}
                  transition={{ duration: 0.22 }}
                  className="content-image block max-h-[680px] w-full rounded-lg object-cover object-top"
                />
              </AnimatePresence>
            </div>

            <figcaption className="flex flex-col gap-1 px-2.5 pt-3 pb-1.5 sm:flex-row sm:items-center sm:justify-between">
              <span className="text-[14px] font-normal text-[var(--ink-secondary)]">
                <span className="font-medium text-[var(--ink)]">{activeHero.title}:</span>{" "}
                {activeHero.caption}
              </span>
              <span className="shrink-0 font-[var(--font-mono)] text-[12px] font-normal text-[var(--ink-muted)]">
                {activeHero.width}×{activeHero.height}
              </span>
            </figcaption>
          </motion.figure>
        </div>
      </section>

      {/* Project Description & Core Subsystems */}
      <section className="border-b border-[var(--border-subtle)] bg-[var(--surface)]">
        <div className="mx-auto max-w-[1360px] px-4 py-16 lg:px-6 lg:py-20">
          <div className="max-w-[66ch]">
            <h2 className="m-0 font-[var(--font-display)] text-[26px] font-semibold tracking-[-0.025em] text-[var(--ink)]">
              Built for modern rendering and fast iteration
            </h2>
            <p className="mt-3.5 mb-0 text-[16.5px] font-normal leading-[1.74] text-[var(--ink-secondary)] text-justify [hyphens:auto]">
              Ignite Engine splits runtime simulation, rendering, physics, AI, terrain, and authoring UI into focused native modules documented from the ground up. Prototype gameplay in hot-reloadable Lua 5.4 or compiled .NET 10 C#, debug shaders and Vulkan barriers live, and ship standalone executables with zero editor overhead.
            </p>
          </div>

          <div className="mt-10 grid gap-5 sm:grid-cols-2 lg:grid-cols-3">
            {SUBSYSTEMS.map((sub) => (
              <Link
                key={sub.title}
                to={sub.to}
                className="surface-card surface-card-interactive group flex flex-col justify-between rounded-2xl p-6 hover:no-underline"
              >
                <div>
                  <h3 className="m-0 font-[var(--font-display)] text-[16.5px] font-medium text-[var(--ink)] transition-colors group-hover:text-[var(--accent)]">
                    {sub.title}
                  </h3>
                  <p className="mt-2.5 mb-0 text-[14.5px] font-normal leading-[1.68] text-[var(--ink-muted)] text-justify [hyphens:auto]">
                    {sub.desc}
                  </p>
                </div>
                <span className="mt-5 inline-flex items-center gap-1 text-[13.5px] font-medium text-[var(--accent)]">
                  <span>Read guide</span>
                  <ArrowUpRight
                    size={14}
                    strokeWidth={1.75}
                    absoluteStrokeWidth
                    aria-hidden="true"
                    className="transition-transform duration-150 group-hover:translate-x-0.5 group-hover:-translate-y-0.5"
                  />
                </span>
              </Link>
            ))}
          </div>
        </div>
      </section>

      {/* Quick Start Build Tabs */}
      <section className="border-b border-[var(--border-subtle)] bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 py-16 lg:px-6 lg:py-20">
          <div className="grid gap-10 lg:grid-cols-12">
            <div className="lg:col-span-4">
              <h2 className="m-0 font-[var(--font-display)] text-[26px] font-semibold tracking-[-0.025em] text-[var(--ink)]">
                From clone to first build
              </h2>
              <p className="mt-3.5 mb-0 text-[16px] font-normal leading-[1.74] text-[var(--ink-secondary)] text-justify [hyphens:auto]">
                Bootstrap scripts fetch the Vulkan SDK, Autodesk FBX SDK, AMD FidelityFX, and Premake5 automatically so you can open <code>IGN.slnx</code> or run <code>make</code> right away.
              </p>
              <div className="mt-6 flex flex-wrap gap-5">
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
      <section className="border-b border-[var(--border-subtle)] bg-[var(--surface)]" id="gallery">
        <div className="mx-auto max-w-[1360px] px-4 py-16 lg:px-6 lg:py-20">
          <div className="flex flex-col gap-4 sm:flex-row sm:items-end sm:justify-between">
            <div>
              <h2 className="m-0 font-[var(--font-display)] text-[26px] font-semibold tracking-[-0.025em] text-[var(--ink)]">
                Example screenshots
              </h2>
              <p className="mt-2 mb-0 text-[15.5px] font-normal text-[var(--ink-muted)]">
                All 12 engine captures from <code>ignite/editor/resources/examples</code>. Click any frame to inspect at full resolution.
              </p>
            </div>

            <div
              role="tablist"
              aria-label="Filter example screenshots"
              className="ignite-tablist border-b-0"
            >
              {EXAMPLE_CATEGORIES.map((cat) => {
                const selected = category === cat.id;
                return (
                  <button
                    key={cat.id}
                    type="button"
                    role="tab"
                    aria-selected={selected}
                    onClick={() => setCategory(cat.id)}
                    className="ignite-tab py-1.5 text-[13.5px]"
                  >
                    <span className="relative z-10">{cat.label}</span>
                    {selected && (
                      <motion.span
                        layoutId="gallery-category-indicator"
                        transition={{ type: "spring", stiffness: 460, damping: 36 }}
                        aria-hidden="true"
                        className="pointer-events-none absolute inset-x-1 bottom-0 h-[2px] rounded-full bg-[var(--accent)]"
                      />
                    )}
                  </button>
                );
              })}
            </div>
          </div>

          <motion.div layout className="mt-8 grid gap-5 sm:grid-cols-2 lg:grid-cols-3">
            <AnimatePresence mode="popLayout">
              {galleryShots.map((shot) => (
                <motion.figure
                  layout
                  key={shot.id}
                  initial={{ opacity: 0, scale: 0.97 }}
                  animate={{ opacity: 1, scale: 1 }}
                  exit={{ opacity: 0, scale: 0.97 }}
                  transition={{ duration: 0.2, ease: HERO_EASE }}
                  className="surface-card surface-card-interactive group m-0 overflow-hidden rounded-2xl p-2"
                >
                  <button
                    type="button"
                    onClick={() => openInLightbox(shot.id)}
                    aria-label={`Open full-size screenshot: ${shot.title}`}
                    className="block w-full cursor-pointer overflow-hidden rounded-lg border-0 bg-[#0c0e13] p-0 text-left"
                  >
                    <img
                      src={shot.src}
                      alt={shot.title}
                      width={shot.width}
                      height={shot.height}
                      loading="lazy"
                      className="content-image aspect-[16/9] w-full rounded-lg object-cover object-top transition-transform duration-300 ease-out group-hover:scale-[1.02]"
                    />
                  </button>
                  <figcaption className="px-2 pt-3 pb-1.5">
                    <div className="truncate font-[var(--font-display)] text-[14.5px] font-medium text-[var(--ink)]">
                      {shot.title}
                    </div>
                    <p className="mt-1 mb-0 line-clamp-2 text-[13.5px] font-normal leading-[1.55] text-[var(--ink-muted)]">
                      {shot.caption}
                    </p>
                  </figcaption>
                </motion.figure>
              ))}
            </AnimatePresence>
          </motion.div>
        </div>
      </section>

      {/* Documentation Directory */}
      <section className="bg-[var(--bg)]">
        <div className="mx-auto max-w-[1360px] px-4 py-16 lg:px-6 lg:py-20">
          <div className="flex flex-col gap-2 sm:flex-row sm:items-end sm:justify-between">
            <div>
              <h2 className="m-0 font-[var(--font-display)] text-[26px] font-semibold tracking-[-0.025em] text-[var(--ink)]">
                Explore documentation
              </h2>
              <p className="mt-2 mb-0 text-[15.5px] font-normal text-[var(--ink-muted)]">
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

          <div className="mt-10 grid gap-x-10 gap-y-10 lg:grid-cols-2">
            {DOC_NAV_GROUPS.map((group, idx) => {
              const isFullWidth =
                idx === DOC_NAV_GROUPS.length - 1 && DOC_NAV_GROUPS.length % 2 === 1;
              return (
                <div key={group.label} className={isFullWidth ? "lg:col-span-2" : undefined}>
                  <h3 className="m-0 border-b border-[var(--border-subtle)] pb-2.5 font-[var(--font-display)] text-[14px] font-medium text-[var(--ink-muted)]">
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
                          className="group flex flex-col gap-1 rounded-lg py-3.5 transition-colors hover:bg-[var(--surface)] hover:no-underline sm:px-3"
                        >
                          <span className="font-[var(--font-display)] text-[15.5px] font-medium text-[var(--ink)] transition-colors group-hover:text-[var(--accent)]">
                            {item.title}
                          </span>
                          <span className="text-[14px] font-normal leading-[1.58] text-[var(--ink-muted)]">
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
