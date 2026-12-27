import { Link } from "react-router-dom";
import { GITHUB_URL } from "../data/examples";

export function Footer() {
  return (
    <footer className="border-t border-[var(--border-subtle)] bg-[var(--surface)]">
      <div className="mx-auto flex max-w-[1440px] flex-col gap-4 px-4 py-9 text-[14px] font-normal text-[var(--ink-muted)] sm:flex-row sm:items-center sm:justify-between lg:px-6">
        <p className="m-0">
          <span className="font-[var(--font-display)] font-medium text-[var(--ink)]">Ignite Engine</span>
          {" — "}Work-in-progress C++23 game engine documentation.
        </p>
        <div className="flex flex-wrap items-center gap-6">
          <Link to="/docs/setup" className="text-[var(--ink-secondary)] hover:text-[var(--ink)]">
            Project setup
          </Link>
          <Link to="/docs/build" className="text-[var(--ink-secondary)] hover:text-[var(--ink)]">
            Build guide
          </Link>
          <Link to="/docs/scgi" className="text-[var(--ink-secondary)] hover:text-[var(--ink)]">
            5D Patch SCGI
          </Link>
          <a
            href={GITHUB_URL}
            target="_blank"
            rel="noreferrer"
            className="text-[var(--ink-secondary)] hover:text-[var(--ink)]"
          >
            GitHub source
          </a>
        </div>
      </div>
    </footer>
  );
}
