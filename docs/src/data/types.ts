import type { ReactNode } from "react";

export interface TocEntry {
  id: string;
  label: string;
  level?: 2 | 3;
}

export interface DocPageContent {
  slug: string;
  title: string;
  lead: string;
  toc: TocEntry[];
  body: ReactNode;
}
