import { useEffect, useState } from "react";
import { Link, useParams } from "react-router-dom";
import { ChevronLeft, ChevronRight } from "lucide-react";
import { motion } from "framer-motion";
import { DOC_PAGES } from "../data/docsContent";
import { DOC_NAV_GROUPS, getAdjacentDocs, getDocItem } from "../data/navigation";

export function DocsPage() {
  const { slug } = useParams();
  const item = getDocItem(slug);
  const page = DOC_PAGES[item.slug] ?? DOC_PAGES.overview;
  const { prev, next } = getAdjacentDocs(item.slug);
  const [activeHeading, setActiveHeading] = useState(page.toc[0]?.id ?? "");

  useEffect(() => {
    window.scrollTo({ top: 0, behavior: "auto" });
    setActiveHeading(page.toc[0]?.id ?? "");
  }, [item.slug, page.toc]);

  useEffect(() => {
    const els = page.toc
      .map((entry) => document.getElementById(entry.id))
      .filter((el): el is HTMLElement => el !== null);
    if (els.length === 0 || !("IntersectionObserver" in window)) return;

    const visible = new Set<string>();
    const io = new IntersectionObserver(
      (entries) => {
        for (const entry of entries) {
          if (entry.isIntersecting) visible.add(entry.target.id);
          else visible.delete(entry.target.id);
        }
        const first = els.find((el) => visible.has(el.id));
        if (first) setActiveHeading(first.id);
      },
      { rootMargin: "-74px 0px -68% 0px", threshold: 0 },
    );
    els.forEach((el) => io.observe(el));
    return () => io.disconnect();
  }, [page]);

  return (
    <div className="mx-auto grid w-full max-w-[1440px] flex-1 lg:grid-cols-[260px_minmax(0,1fr)] xl:grid-cols-[260px_minmax(0,1fr)_224px]">
      {/* Left Documentation Sidebar */}
      <aside className="docs-sidebar hidden border-r border-[var(--border-subtle)] bg-[var(--bg)] lg:sticky lg:top-[var(--header-h)] lg:block lg:h-[calc(100vh-var(--header-h))] lg:overflow-y-auto">
        <nav aria-label="Documentation sections" className="px-3.5 py-7">
          {DOC_NAV_GROUPS.map((group) => (
            <div key={group.label} className="mb-6">
              <div className="px-3 pb-1.5 text-[12.5px] font-normal text-[var(--ink-muted)]">
                {group.label}
              </div>
              <ul className="m-0 list-none space-y-0.5 p-0">
                {group.items.map((navItem) => {
                  const active = navItem.slug === item.slug;
                  return (
                    <li key={navItem.slug} className="relative">
                      <Link
                        to={`/docs/${navItem.slug}`}
                        aria-current={active ? "page" : undefined}
                        className={`relative block rounded-lg px-3 py-1.5 text-[14px] leading-[1.4] transition-colors hover:no-underline ${
                          active
                            ? "font-medium text-[var(--accent)]"
                            : "font-normal text-[var(--ink-secondary)] hover:bg-[var(--surface)] hover:text-[var(--ink)]"
                        }`}
                      >
                        {active && (
                          <motion.span
                            layoutId="docs-sidebar-active"
                            transition={{ type: "spring", stiffness: 450, damping: 36 }}
                            aria-hidden="true"
                            className="pointer-events-none absolute inset-0 rounded-lg bg-[var(--accent-soft)]"
                          />
                        )}
                        <span className="relative z-10">{navItem.title}</span>
                      </Link>
                    </li>
                  );
                })}
              </ul>
            </div>
          ))}
        </nav>
      </aside>

      {/* Main Article */}
      <main id="main-content" className="min-w-0 px-5 py-9 sm:px-9 lg:px-12 lg:py-12">
        <motion.article
          key={item.slug}
          initial={{ opacity: 0, y: 8 }}
          animate={{ opacity: 1, y: 0 }}
          transition={{ duration: 0.24, ease: [0.22, 1, 0.36, 1] }}
          className="doc-prose mx-auto"
        >
          <nav
            aria-label="Breadcrumb"
            className="mb-5 flex items-center gap-2 text-[13.5px] font-normal text-[var(--ink-muted)]"
          >
            <Link to="/" className="text-[var(--ink-muted)] hover:text-[var(--ink)]">
              Home
            </Link>
            <span aria-hidden="true" className="opacity-50">/</span>
            <Link to="/docs/overview" className="text-[var(--ink-muted)] hover:text-[var(--ink)]">
              Docs
            </Link>
            <span aria-hidden="true" className="opacity-50">/</span>
            <span className="text-[var(--ink-secondary)]">{page.title}</span>
          </nav>

          <h1>{page.title}</h1>
          <p className="lead">{page.lead}</p>

          {page.body}

          <nav
            aria-label="Previous and next pages"
            className="mt-14 grid gap-4 border-t border-[var(--border-subtle)] pt-8 sm:grid-cols-2"
          >
            {prev ? (
              <Link
                to={`/docs/${prev.slug}`}
                className="surface-card surface-card-interactive group flex flex-col gap-1 rounded-xl px-4 py-3.5 hover:no-underline"
              >
                <span className="inline-flex items-center gap-1 text-[12.5px] font-normal text-[var(--ink-muted)]">
                  <ChevronLeft size={14} strokeWidth={1.5} absoluteStrokeWidth aria-hidden="true" />
                  <span>Previous</span>
                </span>
                <span className="font-[var(--font-display)] text-[15.5px] font-medium text-[var(--ink)] transition-colors group-hover:text-[var(--accent)]">
                  {prev.title}
                </span>
              </Link>
            ) : (
              <div />
            )}

            {next ? (
              <Link
                to={`/docs/${next.slug}`}
                className="surface-card surface-card-interactive group flex flex-col items-end gap-1 rounded-xl px-4 py-3.5 text-right hover:no-underline"
              >
                <span className="inline-flex items-center gap-1 text-[12.5px] font-normal text-[var(--ink-muted)]">
                  <span>Next</span>
                  <ChevronRight size={14} strokeWidth={1.5} absoluteStrokeWidth aria-hidden="true" />
                </span>
                <span className="font-[var(--font-display)] text-[15.5px] font-medium text-[var(--ink)] transition-colors group-hover:text-[var(--accent)]">
                  {next.title}
                </span>
              </Link>
            ) : (
              <div />
            )}
          </nav>
        </motion.article>
      </main>

      {/* Right On-this-page TOC */}
      <aside
        aria-label="On this page"
        className="docs-toc hidden xl:sticky xl:top-[var(--header-h)] xl:block xl:h-[calc(100vh-var(--header-h))] xl:overflow-y-auto xl:px-4 xl:py-11"
      >
        <div className="mb-3 pl-3 text-[12.5px] font-normal text-[var(--ink-muted)]">
          On this page
        </div>
        <ul className="relative m-0 list-none border-l border-[var(--border-subtle)] p-0">
          {page.toc.map((entry) => {
            const active = activeHeading === entry.id;
            return (
              <li key={entry.id} className="relative">
                {active && (
                  <motion.span
                    layoutId="docs-toc-active"
                    transition={{ type: "spring", stiffness: 450, damping: 36 }}
                    aria-hidden="true"
                    className="pointer-events-none absolute -left-px inset-y-0.5 w-[2px] rounded-full bg-[var(--accent)]"
                  />
                )}
                <a
                  href={`#${entry.id}`}
                  aria-current={active ? "location" : undefined}
                  className={`block py-1.5 leading-[1.4] transition-colors hover:text-[var(--ink)] hover:no-underline ${
                    entry.level === 3 ? "pl-5 text-[12.5px]" : "pl-3 text-[13px]"
                  } ${
                    active
                      ? "font-medium text-[var(--accent)]"
                      : "font-normal text-[var(--ink-muted)]"
                  }`}
                >
                  {entry.label}
                </a>
              </li>
            );
          })}
        </ul>
      </aside>
    </div>
  );
}
