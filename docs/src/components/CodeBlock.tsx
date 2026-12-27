import { useMemo, useState } from "react";
import { Check, Copy } from "lucide-react";
import { AnimatePresence, motion } from "framer-motion";
import { highlightCode } from "../utils/highlightCode";

interface CodeBlockProps {
  code: string;
  label?: string;
  language?: string;
}

const LANG_DISPLAY: Record<string, string> = {
  cpp: "C++",
  hlsl: "HLSL",
  lua: "Lua",
  csharp: "C#",
  json: "JSON",
  bash: "Bash",
  powershell: "PowerShell",
  cmd: "CMD",
};

export function CodeBlock({ code, label, language }: CodeBlockProps) {
  const [copied, setCopied] = useState(false);
  const trimmedCode = code.replace(/\n$/, "");
  const lines = useMemo(() => trimmedCode.split("\n"), [trimmedCode]);
  const showLineNumbers = lines.length >= 4;
  const highlighted = useMemo(
    () => highlightCode(trimmedCode, language),
    [trimmedCode, language],
  );

  const langTag = language
    ? LANG_DISPLAY[language.toLowerCase()] ?? language
    : undefined;

  const handleCopy = async () => {
    try {
      await navigator.clipboard.writeText(trimmedCode);
      setCopied(true);
      setTimeout(() => setCopied(false), 1600);
    } catch {
      setCopied(false);
    }
  };

  return (
    <figure className="surface-card my-6 overflow-hidden rounded-xl bg-[var(--code-bg)]">
      <div className="flex items-center justify-between gap-3 border-b border-[var(--border-subtle)] bg-[var(--code-header)] px-4 py-2">
        <div className="flex min-w-0 items-center gap-2.5">
          <figcaption className="truncate font-[var(--font-mono)] text-[12.5px] font-normal text-[var(--ink-secondary)]">
            {label ?? langTag ?? "snippet"}
          </figcaption>
          {label && langTag && (
            <span className="shrink-0 rounded-md bg-[var(--surface-elevated)] px-2 py-0.5 font-[var(--font-mono)] text-[11.5px] font-normal text-[var(--ink-muted)]">
              {langTag}
            </span>
          )}
        </div>
        <button
          type="button"
          onClick={handleCopy}
          aria-label={copied ? "Code copied" : "Copy code"}
          className="surface-control inline-flex shrink-0 cursor-pointer items-center gap-1.5 rounded-lg ps-2.5 pe-3 py-1 font-[var(--font-sans)] text-[12.5px] font-medium text-[var(--ink)]"
        >
          <AnimatePresence mode="wait" initial={false}>
            {copied ? (
              <motion.span
                key="check"
                initial={{ opacity: 0, scale: 0.7 }}
                animate={{ opacity: 1, scale: 1 }}
                exit={{ opacity: 0, scale: 0.7 }}
                transition={{ duration: 0.14 }}
                className="inline-flex text-[var(--accent)]"
              >
                <Check size={13} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
              </motion.span>
            ) : (
              <motion.span
                key="copy"
                initial={{ opacity: 0, scale: 0.7 }}
                animate={{ opacity: 1, scale: 1 }}
                exit={{ opacity: 0, scale: 0.7 }}
                transition={{ duration: 0.14 }}
                className="inline-flex text-[var(--ink-muted)]"
              >
                <Copy size={13} strokeWidth={1.75} absoluteStrokeWidth aria-hidden="true" />
              </motion.span>
            )}
          </AnimatePresence>
          <span>{copied ? "Copied" : "Copy"}</span>
        </button>
      </div>

      <pre
        role="region"
        aria-label={label ? `${label} code snippet` : "Code snippet"}
        tabIndex={0}
        className="m-0 overflow-x-auto bg-[var(--code-bg)] px-4 py-4"
      >
        <div className="flex">
          {showLineNumbers && (
            <span
              aria-hidden="true"
              className="mr-5 select-none text-right font-[var(--font-mono)] text-[12.5px] leading-[1.68] text-[var(--code-gutter)]"
            >
              {lines.map((_, idx) => (
                <span key={idx} className="block">
                  {idx + 1}
                </span>
              ))}
            </span>
          )}
          <code className={language ? `language-${language} block flex-1` : "block flex-1"}>
            {highlighted}
          </code>
        </div>
      </pre>
    </figure>
  );
}
