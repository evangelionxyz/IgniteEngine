import { useEffect, useId, useMemo, useRef, useState } from "react";
import { useNavigate } from "react-router-dom";
import { Search, X } from "lucide-react";
import { ALL_DOC_ITEMS } from "../data/navigation";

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
    if (!q) return ALL_DOC_ITEMS;
    return ALL_DOC_ITEMS.filter(
      (item) =>
        item.title.toLowerCase().includes(q) ||
        item.summary.toLowerCase().includes(q) ||
        item.keywords.some((k) => k.includes(q)),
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
      className="mx-auto mt-[12dvh] w-[min(92vw,580px)]"
      {...({ closedby: "any" } as Record<string, string>)}
    >
      <div className="flex flex-col bg-[var(--bg)]">
        <div className="flex items-center gap-2 border-b border-[var(--border)] px-3 py-2.5">
          <h2 id={titleId} className="sr-only">
            Search documentation
          </h2>
          <search className="flex flex-1 items-center gap-2">
            <Search size={15} className="shrink-0 text-[var(--ink-muted)]" aria-hidden="true" />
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
              placeholder="Search setup, CMake, SCGI, TAA, Lua, MCP..."
              className="w-full bg-transparent text-[14px] text-[var(--ink)] placeholder:text-[var(--ink-muted)] focus:outline-none"
            />
          </search>
          <form method="dialog">
            <button
              type="submit"
              aria-label="Close search"
              className="inline-flex h-7 w-7 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--surface)] text-[var(--ink)] hover:bg-[var(--surface-raised)]"
            >
              <X size={14} aria-hidden="true" />
            </button>
          </form>
        </div>

        <ul className="scroller m-0 max-h-[55dvh] list-none overflow-y-auto p-1.5">
          {matches.length === 0 ? (
            <li className="px-3 py-6 text-center text-[13px] text-[var(--ink-muted)]">
              No documentation pages match "{query}". Try searching for "build", "scgi", or "lua".
            </li>
          ) : (
            matches.map((item) => (
              <li key={item.slug}>
                <button
                  type="button"
                  onClick={() => go(item.slug)}
                  className="flex w-full flex-col gap-0.5 rounded-[2px] px-3 py-2 text-left hover:bg-[var(--surface)] focus-visible:bg-[var(--surface)]"
                >
                  <span className="text-[13.5px] font-semibold text-[var(--ink)]">{item.title}</span>
                  <span className="text-[12.5px] text-[var(--ink-muted)]">{item.summary}</span>
                </button>
              </li>
            ))
          )}
        </ul>
      </div>
    </dialog>
  );
}
