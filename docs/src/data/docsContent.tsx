import type { DocPageContent, TocEntry } from "./types";
import { BUILD_TABS, GETTING_STARTED_PAGES } from "./pages/gettingStartedPages";
import { CORE_WORLD_PAGES } from "./pages/coreWorldPages";
import { RENDERING_DOC_PAGE } from "./pages/renderingPage";
import { SCGI_DOC_PAGE } from "./scgiPage";
import { SIMULATION_PAGES } from "./pages/simulationPages";
import { TOOLING_PAGES } from "./pages/toolingPages";

export type { DocPageContent, TocEntry };
export { BUILD_TABS };

export const DOC_PAGES: Record<string, DocPageContent> = {
  ...GETTING_STARTED_PAGES,
  ...CORE_WORLD_PAGES,
  rendering: RENDERING_DOC_PAGE,
  scgi: SCGI_DOC_PAGE,
  ...SIMULATION_PAGES,
  ...TOOLING_PAGES,
};
