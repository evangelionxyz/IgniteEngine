import { useEffect, useId, useRef } from "react";
import { ChevronLeft, ChevronRight, X } from "lucide-react";
import type { ExampleScreenshot } from "../data/examples";

interface LightboxDialogProps {
  shots: ExampleScreenshot[];
  activeIndex: number | null;
  onClose: () => void;
  onChangeIndex: (index: number) => void;
}

export function LightboxDialog({
  shots,
  activeIndex,
  onClose,
  onChangeIndex,
}: LightboxDialogProps) {
  const titleId = useId();
  const dialogRef = useRef<HTMLDialogElement | null>(null);
  const activeShot = activeIndex !== null ? shots[activeIndex] : null;

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (activeIndex !== null && !dialog.open) {
      dialog.showModal();
    } else if (activeIndex === null && dialog.open) {
      dialog.close();
    }
  }, [activeIndex]);

  // Fallback light-dismiss for browsers without closedby support (Safari)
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

  useEffect(() => {
    if (activeIndex === null) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "ArrowRight") onChangeIndex((activeIndex + 1) % shots.length);
      if (e.key === "ArrowLeft") onChangeIndex((activeIndex - 1 + shots.length) % shots.length);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [activeIndex, shots.length, onChangeIndex]);

  return (
    <dialog
      ref={dialogRef}
      aria-labelledby={titleId}
      onClose={onClose}
      className="m-auto w-[min(94vw,1160px)]"
      {...({ closedby: "any" } as Record<string, string>)}
    >
      {activeShot && activeIndex !== null ? (
        <div className="flex flex-col bg-[var(--bg)]">
          <div className="flex items-center justify-between gap-4 border-b border-[var(--border)] bg-[var(--surface)] px-4 py-2.5">
            <div className="min-w-0">
              <h2 id={titleId} className="m-0 truncate text-[14.5px] font-semibold text-[var(--ink)]">
                {activeShot.title}
              </h2>
              <p className="m-0 font-[var(--font-mono)] text-[12px] text-[var(--ink-muted)]">
                {activeIndex + 1} / {shots.length} — {activeShot.width}×{activeShot.height}
              </p>
            </div>
            <div className="flex shrink-0 items-center gap-1.5">
              <button
                type="button"
                aria-label="Previous screenshot"
                onClick={() => onChangeIndex((activeIndex - 1 + shots.length) % shots.length)}
                className="inline-flex h-8 w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] text-[var(--ink)] hover:bg-[var(--surface-raised)]"
              >
                <ChevronLeft size={16} aria-hidden="true" />
              </button>
              <button
                type="button"
                aria-label="Next screenshot"
                onClick={() => onChangeIndex((activeIndex + 1) % shots.length)}
                className="inline-flex h-8 w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] text-[var(--ink)] hover:bg-[var(--surface-raised)]"
              >
                <ChevronRight size={16} aria-hidden="true" />
              </button>
              <form method="dialog">
                <button
                  type="submit"
                  aria-label="Close screenshot viewer"
                  className="inline-flex h-8 w-8 items-center justify-center rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] text-[var(--ink)] hover:bg-[var(--surface-raised)]"
                >
                  <X size={16} aria-hidden="true" />
                </button>
              </form>
            </div>
          </div>

          <div className="overflow-auto bg-[var(--surface)] p-3">
            <img
              src={activeShot.src}
              alt={activeShot.title}
              width={activeShot.width}
              height={activeShot.height}
              fetchPriority="low"
              className="mx-auto block max-h-[70dvh] w-auto rounded-[2px] border border-[var(--border)] object-contain"
            />
          </div>

          <p className="m-0 border-t border-[var(--border)] px-4 py-3 text-[14px] leading-[1.55] text-[var(--ink-secondary)]">
            {activeShot.caption}
          </p>
        </div>
      ) : null}
    </dialog>
  );
}
