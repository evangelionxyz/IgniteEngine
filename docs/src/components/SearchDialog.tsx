import { useEffect, useId, useMemo, useRef, useState } from "react";
import { useNavigate } from "react-router-dom";
import { Search, X } from "lucide-react";
import { ALL_DOC_ENTRIES } from "../data/navigation";

interface SearchDialogProps {
  open: boolean;
  onClose: () => void;
}

export function SearchDialog({ open, onClose }: SearchDialogProps) {
  const titleId = useId();
  const inputId = useId();
  const dialogRef = useRef<HTMLDialogElement | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const [query, setQuery] = useState("");
  const navigate = useNavigate();

  const matches = useMemo(() => {
    const q = query.trim().toLowerCase();
    if (!q) return ALL_DOC_ENTRIES;
    return ALL_DOC_ENTRIES.filter(
      (item) =>
        item.title.toLowerCase().includes(q) ||
        item.groupLabel.toLowerCase().includes(q) ||
        item.summary.toLowerCase().includes(q) ||
        item.keywords.some((k) => k.toLowerCase().includes(q)),
    );
  }, [query]);

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (open && !dialog.open) {
      setQuery("");
      dialog.showModal();
      inputRef.current?.focus();
    } else if (!open && dialog.open) {
      dialog.close();
    }
  }, [open]);

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog || "closedBy" in HTMLDialogElement.prototype) return;
    const onClick = (e: MouseEvent) => {
      if (e.target !== dialog) return;
      const r = dialog.getBoundingClientRect();
      const inside =
        r.top <= e.clientY &&
        e.clientY <= r.top + r.height &&
        r.left <= e.clientX &&
        e.clientX <= r.left + r.width;
      if (!inside) dialog.close();
    };
    dialog.addEventListener("click", onClick);
    return () => dialog.removeEventListener("click", onClick);
  }, []);

  const go = (slug: string) => {
    dialogRef.current?.close();
    navigate(`/docs/${slug}`);
  };

  return (
    <dialog
      ref={dialogRef}
      aria-labelledby={titleId}
      onClose={onClose}
      className="mx-auto mt-[12dvh] w-[min(92vw,600px)]"
      {...({ closedby: "any" } as Record<string, string>)}
    >
      <div className="flex flex-col bg-[var(--surface-elevated)]">
        <div className="flex items-center gap-2.5 border-b border-[var(--border-subtle)] px-4 py-3">
          <h2 id={titleId} className="sr-only">
            Search documentation
          </h2>
          <search className="flex flex-1 items-center gap-2.5">
            <Search size={16} strokeWidth={1.5} absoluteStrokeWidth className="shrink-0 text-[var(--ink-muted)]" aria-hidden="true" />
            <label htmlFor={inputId} className="sr-only">
              Filter documentation pages
            </label>
            <input
              ref={inputRef}
              id={inputId}
              type="search"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              onKeyDown={(e) => {
                if (e.key === "Enter" && matches.length > 0) {
                  e.preventDefault();
                  go(matches[0].slug);
                }
              }}
              placeholder="Search setup, ECS, physics, SCGI, Lua, networking, MCP..."
              className="w-full bg-transparent text-[15px] font-normal text-[var(--ink)] placeholder:text-[var(--ink-muted)] focus:outline-none"
            />
          </search>
          <form method="dialog">
            <button
              type="submit"
              aria-label="Close search"
              className="surface-control inline-flex h-8 w-8 cursor-pointer items-center justify-center rounded-lg text-[var(--ink-muted)] hover:text-[var(--ink)]"
            >
              <X size={15} strokeWidth={1.5} absoluteStrokeWidth aria-hidden="true" />
            </button>
          </form>
        </div>

        <ul className="scroller m-0 max-h-[55dvh] list-none overflow-y-auto p-2">
          {matches.length === 0 ? (
            <li className="px-4 py-8 text-center text-[14px] font-normal text-[var(--ink-muted)]">
              No documentation pages match "{query}". Try searching for "ecs", "physics", "scgi", or "lua".
            </li>
          ) : (
            matches.map((item) => (
              <li key={item.slug}>
                <button
                  type="button"
                  onClick={() => go(item.slug)}
                  className="flex w-full cursor-pointer flex-col gap-1 rounded-lg px-3.5 py-2.5 text-left transition-colors hover:bg-[var(--surface)] focus-visible:bg-[var(--surface)]"
                >
                  <div className="flex w-full items-center justify-between gap-2">
                    <span className="text-[14.5px] font-medium text-[var(--ink)]">{item.title}</span>
                    <span className="shrink-0 rounded-md bg-[var(--surface)] px-2 py-0.5 text-[12px] font-normal text-[var(--ink-muted)]">
                      {item.groupLabel}
                    </span>
                  </div>
                  <span className="text-[13.5px] font-normal leading-[1.5] text-[var(--ink-muted)]">{item.summary}</span>
                </button>
              </li>
            ))
          )}
        </ul>
      </div>
    </dialog>
  );
}
