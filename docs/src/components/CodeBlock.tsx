import { useState } from "react";
import { Check, Copy } from "lucide-react";

interface CodeBlockProps {
  code: string;
  label?: string;
  language?: string;
}

export function CodeBlock({ code, label, language }: CodeBlockProps) {
  const [copied, setCopied] = useState(false);

  const handleCopy = async () => {
    try {
      await navigator.clipboard.writeText(code);
      setCopied(true);
      setTimeout(() => setCopied(false), 1500);
    } catch {
      setCopied(false);
    }
  };

  return (
    <figure className="my-4 overflow-hidden rounded-[4px] border border-[var(--border)] bg-[var(--surface)]">
      <div className="flex items-center justify-between gap-3 border-b border-[var(--border)] bg-[var(--surface)] px-3 py-1.5">
        <figcaption className="truncate font-[var(--font-mono)] text-[12.5px] text-[var(--ink-muted)]">
          {label ?? language ?? "code"}
        </figcaption>
        <button
          type="button"
          onClick={handleCopy}
          aria-label={copied ? "Code copied" : "Copy code"}
          className="inline-flex shrink-0 items-center gap-1.5 rounded-[2px] border border-[var(--border-strong)] bg-[var(--bg)] px-2.5 py-0.5 font-[var(--font-mono)] text-[12px] font-medium text-[var(--ink)] hover:bg-[var(--surface-raised)]"
        >
          {copied ? <Check size={12} aria-hidden="true" /> : <Copy size={12} aria-hidden="true" />}
          <span>{copied ? "Copied" : "Copy"}</span>
        </button>
      </div>
      <pre
        role="region"
        aria-label={label ? `${label} code snippet` : "Code snippet"}
        tabIndex={0}
        className="m-0 overflow-x-auto bg-[var(--bg)] p-3.5"
      >
        <code className={language ? `language-${language}` : undefined}>{code}</code>
      </pre>
    </figure>
  );
}
