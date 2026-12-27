import { useEffect, useId, useRef, useState } from "react";
import type { KeyboardEvent, ReactNode } from "react";
import { motion } from "framer-motion";

export interface TabItem {
  id: string;
  label: string;
  content: ReactNode;
}

interface TabsProps {
  ariaLabel: string;
  items: TabItem[];
  defaultId?: string;
}

export function Tabs({ ariaLabel, items, defaultId }: TabsProps) {
  const baseId = useId();
  const [selectedId, setSelectedId] = useState(defaultId ?? items[0]?.id ?? "");
  const tabRefs = useRef<Record<string, HTMLButtonElement | null>>({});
  const panelRefs = useRef<Record<string, HTMLDivElement | null>>({});

  // Sync tab selection when find-in-page reveals a hidden="until-found" panel
  useEffect(() => {
    const cleanups: (() => void)[] = [];
    for (const item of items) {
      const panel = panelRefs.current[item.id];
      if (!panel) continue;
      const onBeforeMatch = () => setSelectedId(item.id);
      panel.addEventListener("beforematch", onBeforeMatch);
      cleanups.push(() => panel.removeEventListener("beforematch", onBeforeMatch));
    }
    return () => cleanups.forEach((fn) => fn());
  }, [items]);

  const selectTab = (id: string, focus = false) => {
    setSelectedId(id);
    const btn = tabRefs.current[id];
    if (btn) {
      btn.scrollIntoView({ block: "nearest", inline: "nearest" });
      if (focus) btn.focus();
    }
  };

  const handleKeyDown = (e: KeyboardEvent<HTMLButtonElement>, idx: number) => {
    let nextIdx = -1;
    if (e.key === "ArrowRight") nextIdx = (idx + 1) % items.length;
    else if (e.key === "ArrowLeft") nextIdx = (idx - 1 + items.length) % items.length;
    else if (e.key === "Home") nextIdx = 0;
    else if (e.key === "End") nextIdx = items.length - 1;
    if (nextIdx >= 0) {
      e.preventDefault();
      selectTab(items[nextIdx].id, true);
    }
  };

  return (
    <div>
      <div
        role="tablist"
        aria-label={ariaLabel}
        className="ignite-tablist"
        {...({ focusgroup: "tablist nomemory" } as Record<string, string>)}
      >
        {items.map((item, idx) => {
          const isSelected = item.id === selectedId;
          return (
            <button
              key={item.id}
              ref={(el) => {
                tabRefs.current[item.id] = el;
              }}
              type="button"
              role="tab"
              id={`${baseId}-tab-${item.id}`}
              aria-selected={isSelected}
              tabIndex={isSelected ? 0 : -1}
              onClick={() => selectTab(item.id, false)}
              onKeyDown={(e) => handleKeyDown(e, idx)}
              className="ignite-tab"
              {...(isSelected ? ({ focusgroupstart: "" } as Record<string, string>) : {})}
            >
              <span className="relative z-10">{item.label}</span>
              {isSelected && (
                <motion.span
                  layoutId={`${baseId}-indicator`}
                  transition={{ type: "spring", stiffness: 460, damping: 36 }}
                  aria-hidden="true"
                  className="pointer-events-none absolute inset-x-0 bottom-0 h-[2px] rounded-full bg-[var(--accent)]"
                />
              )}
            </button>
          );
        })}
      </div>

      {items.map((item) => {
        const isSelected = item.id === selectedId;
        return (
          <div
            key={item.id}
            ref={(el) => {
              panelRefs.current[item.id] = el;
            }}
            role="tabpanel"
            aria-labelledby={`${baseId}-tab-${item.id}`}
            tabIndex={isSelected ? 0 : undefined}
            {...(!isSelected ? ({ hidden: "until-found" } as Record<string, string>) : {})}
          >
            <div className="ignite-tabpanel-inner">{item.content}</div>
          </div>
        );
      })}
    </div>
  );
}
