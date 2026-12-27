import { useEffect, useId, useRef, useState } from "react";
import type { ReactNode } from "react";

export interface AccordionItem {
  id: string;
  title: string;
  meta?: string;
  content: ReactNode;
  defaultOpen?: boolean;
}

interface AccordionProps {
  heading: string;
  items: AccordionItem[];
}

export function Accordion({ heading, items }: AccordionProps) {
  const headingId = useId();
  const sectionRef = useRef<HTMLElement | null>(null);
  const [allOpen, setAllOpen] = useState(items.every((i) => i.defaultOpen));

  useEffect(() => {
    const el = sectionRef.current;
    if (!el) return;
    const sync = () => {
      const details = el.querySelectorAll<HTMLDetailsElement>(":scope > details");
      setAllOpen(details.length > 0 && Array.from(details).every((d) => d.open));
    };
    el.addEventListener("toggle", sync, { capture: true });
    return () => el.removeEventListener("toggle", sync, { capture: true });
  }, []);

  const handleToggleAll = () => {
    const el = sectionRef.current;
    if (!el) return;
    const targetOpen = !allOpen;
    el.querySelectorAll<HTMLDetailsElement>(":scope > details").forEach((d) => {
      d.open = targetOpen;
    });
    setAllOpen(targetOpen);
  };

  return (
    <div className="my-5">
      <div className="mb-2.5 flex items-center justify-between gap-3">
        <h3 id={headingId} className="m-0 text-[15.5px] font-semibold text-[var(--ink)]">
          {heading}
        </h3>
        <button
          type="button"
          onClick={handleToggleAll}
          aria-expanded={allOpen}
          className="rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2.5 py-1 font-[var(--font-mono)] text-[12px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)]"
        >
          {allOpen ? "Collapse all" : "Expand all"}
        </button>
      </div>

      <section
        ref={sectionRef}
        className="ignite-accordion"
        aria-labelledby={headingId}
      >
        {items.map((item) => (
          <details key={item.id} open={item.defaultOpen}>
            <summary>
              <span>{item.title}</span>
              {item.meta ? (
                <span className="ml-auto font-[var(--font-mono)] text-[12.5px] font-normal text-[var(--ink-muted)]">
                  {item.meta}
                </span>
              ) : null}
            </summary>
            <div className="ignite-accordion-body">{item.content}</div>
          </details>
        ))}
      </section>
    </div>
  );
}
