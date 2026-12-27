import { useId } from "react";
import type { CSSProperties, ReactNode } from "react";

interface DataTableProps {
  caption: string;
  headers: string[];
  rows: ReactNode[][];
  numericCols?: number[];
}

export function DataTable({ caption, headers, rows, numericCols = [] }: DataTableProps) {
  const captionId = useId();
  const labelVars: Record<string, string> = {};
  headers.forEach((h, i) => {
    if (i > 0) labelVars[`--label-${i + 1}`] = `'${h.replace(/'/g, "\\'")}'`;
  });

  return (
    <div tabIndex={0} role="region" aria-labelledby={captionId} className="table-wrapper">
      <table style={labelVars as CSSProperties}>
        <caption id={captionId}>{caption}</caption>
        <thead>
          <tr>
            {headers.map((h, i) => (
              <th
                key={h}
                scope="col"
                className={numericCols.includes(i) ? "text-right" : undefined}
              >
                {h}
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {rows.map((row, rIdx) => (
            <tr key={rIdx}>
              {row.map((cell, cIdx) =>
                cIdx === 0 ? (
                  <th key={cIdx} scope="row">
                    {cell}
                  </th>
                ) : (
                  <td
                    key={cIdx}
                    className={numericCols.includes(cIdx) ? "text-right font-[var(--font-mono)]" : undefined}
                  >
                    {cell}
                  </td>
                ),
              )}
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
