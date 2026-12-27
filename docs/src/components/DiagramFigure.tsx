import type { ReactNode } from "react";

export interface DiagramFigureProps {
  title?: string;
  caption: ReactNode;
  minWidth?: number;
  children: ReactNode;
}

export function DiagramFigure({
  title,
  caption,
  minWidth = 780,
  children,
}: DiagramFigureProps) {
  return (
    <figure className="diagram-figure my-7 overflow-hidden rounded-[6px] border border-[var(--border)] bg-[var(--bg)]">
      {title && (
        <div className="border-b border-[var(--border)] bg-[var(--surface)] px-5 py-2.5 text-[13.5px] font-semibold text-[var(--ink)]">
          {title}
        </div>
      )}
      <div className="overflow-x-auto bg-[var(--surface)] px-5 py-6 sm:px-8 sm:py-8">
        <div style={{ minWidth: `${minWidth}px` }} className="mx-auto">
          {children}
        </div>
      </div>
      <figcaption className="border-t border-[var(--border)] bg-[var(--bg)] px-5 py-3 text-[13.5px] leading-[1.55] text-[var(--ink-secondary)]">
        {caption}
      </figcaption>
    </figure>
  );
}
