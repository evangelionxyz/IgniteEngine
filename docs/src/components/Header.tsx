import { Link, useLocation } from "react-router-dom";
import { Menu, Moon, Search, Sun } from "lucide-react";
import { GITHUB_URL } from "../data/examples";

interface HeaderProps {
  onOpenSearch: () => void;
  onOpenMenu: () => void;
  onToggleTheme: () => void;
}

const NAV_LINKS = [
  { to: "/docs/overview", label: "Documentation", match: (p: string) => p.startsWith("/docs") && p !== "/docs/setup" && p !== "/docs/build" && p !== "/docs/scgi" },
  { to: "/docs/setup", label: "Setup", match: (p: string) => p === "/docs/setup" },
  { to: "/docs/build", label: "Build", match: (p: string) => p === "/docs/build" },
  { to: "/docs/scgi", label: "SCGI", match: (p: string) => p === "/docs/scgi" },
];

export function Header({ onOpenSearch, onOpenMenu, onToggleTheme }: HeaderProps) {
  const { pathname } = useLocation();

  return (
    <header className="sticky top-0 z-40 h-[var(--header-h)] border-b border-[var(--border-subtle)] bg-[var(--header-bg)] backdrop-blur-md">
      <div className="mx-auto flex h-full max-w-[1440px] items-center gap-3 px-4 lg:px-6">
        <button
          type="button"
          onClick={onOpenMenu}
          aria-label="Open navigation menu"
          className="surface-control inline-flex h-9 w-9 cursor-pointer items-center justify-center rounded-lg text-[var(--ink)] lg:hidden"
        >
          <Menu size={17} strokeWidth={1.6} absoluteStrokeWidth aria-hidden="true" />
        </button>

        <Link
          to="/"
          className="inline-flex shrink-0 items-center gap-2.5 font-[var(--font-display)] text-[15.5px] font-medium tracking-[-0.02em] text-[var(--ink)] hover:no-underline"
        >
          <svg
            width="22"
            height="22"
            viewBox="0 0 20 20"
            fill="none"
            aria-hidden="true"
            className="shrink-0"
          >
            <rect width="20" height="20" rx="5" fill="var(--accent)" />
            <path d="M10 3.5 14.5 11.2 10 16.5 5.5 11.2 10 3.5Z" fill="var(--accent-fg)" />
            <path d="M10 8 12.2 11.4 10 14 7.8 11.4 10 8Z" fill="var(--accent)" />
          </svg>
          <span>Ignite Engine</span>
        </Link>

        <nav aria-label="Primary" className="ml-5 hidden items-center gap-1 lg:flex">
          {NAV_LINKS.map((item) => {
            const active = item.match(pathname);
            return (
              <Link
                key={item.to}
                to={item.to}
                aria-current={active ? "page" : undefined}
                className={`rounded-lg px-3 py-1.5 text-[14px] transition-colors hover:no-underline ${
                  active
                    ? "bg-[var(--accent-soft)] font-medium text-[var(--accent)]"
                    : "font-normal text-[var(--ink-muted)] hover:bg-[var(--surface)] hover:text-[var(--ink)]"
                }`}
              >
                {item.label}
              </Link>
            );
          })}
        </nav>

        <div className="flex-1" />

        <button
          type="button"
          onClick={onOpenSearch}
          aria-label="Search documentation"
          className="surface-control inline-flex h-9 cursor-pointer items-center gap-2 rounded-lg ps-3 pe-2.5 text-[13.5px] font-normal text-[var(--ink-muted)] hover:text-[var(--ink)] sm:w-60"
        >
          <Search size={14} strokeWidth={1.5} absoluteStrokeWidth aria-hidden="true" className="shrink-0" />
          <span className="hidden flex-1 text-left sm:inline">Search docs...</span>
          <kbd className="hidden rounded-md border border-[var(--border-subtle)] bg-[var(--surface)] px-1.5 py-0.5 font-[var(--font-mono)] text-[11.5px] font-normal leading-none text-[var(--ink-muted)] sm:inline">
            Ctrl K
          </kbd>
        </button>

        <a
          href={GITHUB_URL}
          target="_blank"
          rel="noreferrer"
          aria-label="GitHub source code"
          className="surface-control hidden h-9 items-center gap-2 rounded-lg ps-3 pe-3.5 text-[13.5px] font-medium text-[var(--ink)] hover:no-underline sm:inline-flex"
        >
          <svg width="15" height="15" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
            <path d="M8 0a8 8 0 0 0-2.53 15.59c.4.07.55-.17.55-.38l-.01-1.49c-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82a7.4 7.4 0 0 1 4 0c1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48l-.01 2.2c0 .21.15.46.55.38A8 8 0 0 0 8 0Z" />
          </svg>
          <span>GitHub</span>
        </a>

        <button
          type="button"
          onClick={onToggleTheme}
          aria-label="Toggle color theme"
          className="theme-toggle surface-control inline-flex h-9 min-w-9 cursor-pointer items-center justify-center rounded-lg ps-2.5 pe-3 text-[13.5px] font-medium text-[var(--ink)]"
        >
          <span className="state-light">
            <Moon size={14} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
            <span className="hidden md:inline">Dark</span>
            <span className="sr-only">Switch to dark theme</span>
          </span>
          <span className="state-dark">
            <Sun size={14} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
            <span className="hidden md:inline">Light</span>
            <span className="sr-only">Switch to light theme</span>
          </span>
        </button>
      </div>
    </header>
  );
}
