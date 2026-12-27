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
    <figure className="diagram-figure surface-card my-8 overflow-hidden rounded-2xl">
      {title && (
        <div className="border-b border-[var(--border-subtle)] bg-[var(--surface)] px-5 py-3 text-[14px] font-medium text-[var(--ink)]">
          {title}
        </div>
      )}
      <div className="overflow-x-auto bg-[var(--surface)] px-5 py-6 sm:px-8 sm:py-8">
        <div style={{ minWidth: `${minWidth}px` }} className="mx-auto">
          {children}
        </div>
      </div>
      <figcaption className="border-t border-[var(--border-subtle)] bg-[var(--surface-elevated)] px-5 py-3.5 text-[14px] font-normal leading-[1.65] text-[var(--ink-secondary)] text-justify [hyphens:auto]">
        {caption}
      </figcaption>
    </figure>
  );
}
