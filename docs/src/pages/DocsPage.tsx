import { useEffect, useState } from "react";
import { Link, useParams } from "react-router-dom";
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
      { rootMargin: "-68px 0px -68% 0px", threshold: 0 },
    );
    els.forEach((el) => io.observe(el));
    return () => io.disconnect();
  }, [page]);

  return (
    <div className="mx-auto grid w-full max-w-[1440px] flex-1 lg:grid-cols-[256px_minmax(0,1fr)] xl:grid-cols-[256px_minmax(0,1fr)_220px]">
      {/* Left Documentation Sidebar */}
      <aside className="docs-sidebar hidden border-r border-[var(--border)] bg-[var(--surface)] lg:sticky lg:top-[var(--header-h)] lg:block lg:h-[calc(100vh-var(--header-h))] lg:overflow-y-auto">
        <nav aria-label="Documentation sections" className="px-3 py-5">
          {DOC_NAV_GROUPS.map((group) => (
            <div key={group.label} className="mb-5">
              <div className="px-2.5 pb-1.5 text-[12px] font-semibold text-[var(--ink-muted)]">
                {group.label}
              </div>
              <ul className="m-0 list-none p-0">
                {group.items.map((navItem) => {
                  const active = navItem.slug === item.slug;
                  return (
                    <li key={navItem.slug}>
                      <Link
                        to={`/docs/${navItem.slug}`}
                        aria-current={active ? "page" : undefined}
                        className={`block rounded-[2px] border-l-2 px-2.5 py-1.5 text-[13.5px] leading-[1.35] hover:bg-[var(--surface-raised)] hover:no-underline ${
                          active
                            ? "border-[var(--accent)] bg-[var(--surface-raised)] font-semibold text-[var(--ink)]"
                            : "border-transparent text-[var(--ink-secondary)]"
                        }`}
                      >
                        {navItem.title}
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
      <main id="main-content" className="min-w-0 px-4 py-8 sm:px-8 lg:px-12 lg:py-10">
        <article className="doc-prose mx-auto">
          <nav aria-label="Breadcrumb" className="mb-4 flex items-center gap-2 text-[12.5px] text-[var(--ink-muted)]">
            <Link to="/" className="text-[var(--ink-muted)] hover:text-[var(--ink)]">
              Home
            </Link>
            <span aria-hidden="true">/</span>
            <Link to="/docs/overview" className="text-[var(--ink-muted)] hover:text-[var(--ink)]">
              Docs
            </Link>
            <span aria-hidden="true">/</span>
            <span className="text-[var(--ink)]">{page.title}</span>
          </nav>

          <h1>{page.title}</h1>
          <p className="lead">{page.lead}</p>

          {page.body}

          <nav
            aria-label="Previous and next pages"
            className="mt-12 grid gap-3 border-t border-[var(--border)] pt-6 sm:grid-cols-2"
          >
            {prev ? (
              <Link
                to={`/docs/${prev.slug}`}
                className="flex flex-col rounded-[3px] border border-[var(--border)] bg-[var(--surface)] px-4 py-3 hover:border-[var(--border-strong)] hover:no-underline"
              >
                <span className="text-[11.5px] text-[var(--ink-muted)]">Previous</span>
                <span className="text-[14px] font-semibold text-[var(--ink)]">{prev.title}</span>
              </Link>
            ) : (
              <div />
            )}

            {next ? (
              <Link
                to={`/docs/${next.slug}`}
                className="flex flex-col rounded-[3px] border border-[var(--border)] bg-[var(--surface)] px-4 py-3 text-right hover:border-[var(--border-strong)] hover:no-underline"
              >
                <span className="text-[11.5px] text-[var(--ink-muted)]">Next</span>
                <span className="text-[14px] font-semibold text-[var(--ink)]">{next.title}</span>
              </Link>
            ) : (
              <div />
            )}
          </nav>
        </article>
      </main>

      {/* Right On-this-page TOC */}
      <aside
        aria-label="On this page"
        className="docs-toc hidden xl:sticky xl:top-[var(--header-h)] xl:block xl:h-[calc(100vh-var(--header-h))] xl:overflow-y-auto xl:px-4 xl:py-9"
      >
        <div className="mb-2.5 pl-2.5 text-[12px] font-semibold text-[var(--ink)]">On this page</div>
        <ul className="m-0 list-none border-l border-[var(--border)] p-0">
          {page.toc.map((entry) => {
            const active = activeHeading === entry.id;
            return (
              <li key={entry.id}>
                <a
                  href={`#${entry.id}`}
                  aria-current={active ? "location" : undefined}
                  className={`-ml-px block border-l-2 py-1 leading-[1.38] hover:text-[var(--ink)] hover:no-underline ${
                    entry.level === 3 ? "pl-5 text-[12px]" : "pl-2.5 text-[12.5px]"
                  } ${
                    active
                      ? "border-[var(--accent)] font-medium text-[var(--accent)]"
                      : "border-transparent text-[var(--ink-muted)]"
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
