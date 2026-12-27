import { useEffect, useId, useRef } from "react";
import { Link, useLocation } from "react-router-dom";
import { X } from "lucide-react";
import { DOC_NAV_GROUPS } from "../data/navigation";
import { GITHUB_URL } from "../data/examples";

interface MobileNavDrawerProps {
  open: boolean;
  onClose: () => void;
}

export function MobileNavDrawer({ open, onClose }: MobileNavDrawerProps) {
  const titleId = useId();
  const dialogRef = useRef<HTMLDialogElement | null>(null);
  const { pathname } = useLocation();

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (open && !dialog.open) dialog.showModal();
    else if (!open && dialog.open) dialog.close();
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

  return (
    <dialog
      ref={dialogRef}
      aria-labelledby={titleId}
      onClose={onClose}
      className="drawer-dialog"
      {...({ closedby: "any" } as Record<string, string>)}
    >
      <div className="flex h-full flex-col bg-[var(--surface)]">
        <div className="flex items-center justify-between border-b border-[var(--border)] px-4 py-3">
          <h2 id={titleId} className="m-0 text-[14px] font-semibold text-[var(--ink)]">
            Navigation
          </h2>
          <form method="dialog">
            <button
              type="submit"
              aria-label="Close navigation menu"
              className="inline-flex h-8 w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] text-[var(--ink)]"
            >
              <X size={15} aria-hidden="true" />
            </button>
          </form>
        </div>

        <nav aria-label="Mobile documentation navigation" className="scroller flex-1 overflow-y-auto px-3 py-4">
          <ul className="m-0 mb-5 list-none p-0">
            <li>
              <Link
                to="/"
                onClick={onClose}
                aria-current={pathname === "/" ? "page" : undefined}
                className="block rounded-[2px] px-2.5 py-1.5 text-[13.5px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)] hover:no-underline"
              >
                Home
              </Link>
            </li>
            <li>
              <a
                href={GITHUB_URL}
                target="_blank"
                rel="noreferrer"
                className="block rounded-[2px] px-2.5 py-1.5 text-[13.5px] text-[var(--ink-secondary)] hover:bg-[var(--surface-raised)] hover:no-underline"
              >
                GitHub repository
              </a>
            </li>
          </ul>

          {DOC_NAV_GROUPS.map((group) => (
            <div key={group.label} className="mb-5">
              <div className="px-2.5 pb-1.5 text-[12px] font-semibold text-[var(--ink-muted)]">
                {group.label}
              </div>
              <ul className="m-0 list-none p-0">
                {group.items.map((item) => {
                  const active = pathname === `/docs/${item.slug}`;
                  return (
                    <li key={item.slug}>
                      <Link
                        to={`/docs/${item.slug}`}
                        onClick={onClose}
                        aria-current={active ? "page" : undefined}
                        className={`block rounded-[2px] border-l-2 px-2.5 py-1.5 text-[13.5px] hover:bg-[var(--surface-raised)] hover:no-underline ${
                          active
                            ? "border-[var(--accent)] bg-[var(--surface-raised)] font-semibold text-[var(--ink)]"
                            : "border-transparent text-[var(--ink-secondary)]"
                        }`}
                      >
                        {item.title}
                      </Link>
                    </li>
                  );
                })}
              </ul>
            </div>
          ))}
        </nav>
      </div>
    </dialog>
  );
}
