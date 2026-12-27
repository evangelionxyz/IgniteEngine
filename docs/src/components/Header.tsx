import { Link, useLocation } from "react-router-dom";
import { Menu, Moon, Search, Sun } from "lucide-react";
import { GITHUB_URL } from "../data/examples";

interface HeaderProps {
  onOpenSearch: () => void;
  onOpenMenu: () => void;
  onToggleTheme: () => void;
}

export function Header({ onOpenSearch, onOpenMenu, onToggleTheme }: HeaderProps) {
  const { pathname } = useLocation();
  const isDocs = pathname.startsWith("/docs");

  return (
    <header className="sticky top-0 z-40 h-[var(--header-h)] border-b border-[var(--border)] bg-[var(--bg)]">
      <div className="mx-auto flex h-full max-w-[1440px] items-center gap-3 px-4 lg:px-6">
        <button
          type="button"
          onClick={onOpenMenu}
          aria-label="Open navigation menu"
          className="inline-flex h-8 w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] text-[var(--ink)] hover:bg-[var(--surface-raised)] lg:hidden"
        >
          <Menu size={16} aria-hidden="true" />
        </button>

        <Link
          to="/"
          className="inline-flex shrink-0 items-center gap-2 text-[14px] font-semibold tracking-[-0.015em] text-[var(--ink)] hover:no-underline"
        >
          <svg
            width="20"
            height="20"
            viewBox="0 0 20 20"
            fill="none"
            aria-hidden="true"
            className="shrink-0"
          >
            <rect width="20" height="20" rx="2" fill="var(--accent)" />
            <path d="M10 3.5 14.5 11.2 10 16.5 5.5 11.2 10 3.5Z" fill="var(--accent-fg)" />
            <path d="M10 8 12.2 11.4 10 14 7.8 11.4 10 8Z" fill="var(--accent)" />
          </svg>
          <span>Ignite Engine</span>
        </Link>

        <nav aria-label="Primary" className="ml-4 hidden items-center gap-1 lg:flex">
          <Link
            to="/docs/overview"
            aria-current={isDocs ? "page" : undefined}
            className={`rounded-[2px] px-2.5 py-1 text-[13.5px] hover:no-underline ${
              isDocs
                ? "font-semibold text-[var(--ink)]"
                : "text-[var(--ink-muted)] hover:text-[var(--ink)]"
            }`}
          >
            Documentation
          </Link>
          <Link
            to="/docs/setup"
            className="rounded-[2px] px-2.5 py-1 text-[13.5px] text-[var(--ink-muted)] hover:text-[var(--ink)] hover:no-underline"
          >
            Setup
          </Link>
          <Link
            to="/docs/build"
            className="rounded-[2px] px-2.5 py-1 text-[13.5px] text-[var(--ink-muted)] hover:text-[var(--ink)] hover:no-underline"
          >
            Build
          </Link>
          <Link
            to="/docs/scgi"
            className="rounded-[2px] px-2.5 py-1 text-[13.5px] text-[var(--ink-muted)] hover:text-[var(--ink)] hover:no-underline"
          >
            SCGI
          </Link>
        </nav>

        <div className="flex-1" />

        <button
          type="button"
          onClick={onOpenSearch}
          aria-label="Search documentation"
          className="inline-flex h-8 items-center gap-2 rounded-[2px] border border-[var(--border-strong)] bg-[var(--surface)] px-2.5 text-[12.5px] text-[var(--ink-muted)] hover:bg-[var(--surface-raised)] hover:text-[var(--ink)] sm:w-52"
        >
          <Search size={14} aria-hidden="true" className="shrink-0" />
          <span className="hidden flex-1 text-left sm:inline">Search docs...</span>
          <kbd className="hidden rounded-[2px] border border-[var(--border)] bg-[var(--bg)] px-1 font-[var(--font-mono)] text-[10.5px] leading-4 text-[var(--ink-muted)] sm:inline">
            Ctrl K
          </kbd>
        </button>

        <a
          href={GITHUB_URL}
          target="_blank"
          rel="noreferrer"
          aria-label="GitHub source code"
          className="hidden h-8 items-center gap-1.5 rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2.5 text-[12.5px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)] hover:no-underline sm:inline-flex"
        >
          <svg width="14" height="14" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">
            <path d="M8 0a8 8 0 0 0-2.53 15.59c.4.07.55-.17.55-.38l-.01-1.49c-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82a7.4 7.4 0 0 1 4 0c1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48l-.01 2.2c0 .21.15.46.55.38A8 8 0 0 0 8 0Z" />
          </svg>
          <span>GitHub</span>
        </a>

        <button
          type="button"
          onClick={onToggleTheme}
          aria-label="Toggle color theme"
          className="theme-toggle inline-flex h-8 min-w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2 text-[12.5px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)]"
        >
          <span className="state-light">
            <Moon size={14} aria-hidden="true" />
            <span className="hidden md:inline">Dark</span>
            <span className="sr-only">Switch to dark theme</span>
          </span>
          <span className="state-dark">
            <Sun size={14} aria-hidden="true" />
            <span className="hidden md:inline">Light</span>
            <span className="sr-only">Switch to light theme</span>
          </span>
        </button>
      </div>
    </header>
  );
}
