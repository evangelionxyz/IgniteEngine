export interface DocNavItem {
  slug: string;
  title: string;
  summary: string;
  keywords: string[];
}

export interface DocNavGroup {
  label: string;
  items: DocNavItem[];
}

export const DOC_NAV_GROUPS: DocNavGroup[] = [
  {
    label: "Getting started",
    items: [
      {
        slug: "overview",
        title: "Overview & architecture",
        summary: "Core languages, repository layout, multi-process binaries, and build configurations.",
        keywords: ["architecture", "c++23", "vulkan", "nri", "rust", "gpui", "dotnet", "lua", "layout", "overview"],
      },
      {
        slug: "setup",
        title: "Prerequisites & setup",
        summary: "Required compilers, SDK versions, recursive clone, and what gen.bat / gen.sh install.",
        keywords: ["prerequisites", "clone", "submodules", "setup.py", "gen.bat", "gen.sh", "vulkan sdk", "fbx", "fidelityfx", "premake"],
      },
      {
        slug: "build",
        title: "Building Ignite Engine",
        summary: "Step-by-step build instructions for Windows Premake, Linux/WSL2, CMake, Docker, and shaders.",
        keywords: ["msbuild", "make", "cmake", "docker", "shaders", "spir-v", "cargo", "ignite_editor", "release", "debug"],
      },
      {
        slug: "testing",
        title: "Testing & verification",
        summary: "GoogleTest suites, Rust FFI/GPUI tests, Lua stub validation, and Vulkan sync checks.",
        keywords: ["gtest", "ignite.test", "cargo test", "lua stubs", "validation", "sync hazard", "scgi*"],
      },
    ],
  },
  {
    label: "Engine subsystems",
    items: [
      {
        slug: "rendering",
        title: "Rendering, TAA & SSR",
        summary: "OpenPBR lighting, decoupled anti-aliasing invariants, Hi-Z SSR denoising, and scalability.",
        keywords: ["openpbr", "taa", "fxaa", "msaa", "ssr", "gtao", "hi-z", "karis", "scalability", "gamesettings"],
      },
      {
        slug: "scgi",
        title: "5D Patch SCGI",
        summary: "Complete step-by-step implementation of the zero-bake world-space patch global illumination pipeline.",
        keywords: ["scgi", "global illumination", "rayquery", "hlbvh", "hash grid", "spherical harmonics", "atrous", "sponza"],
      },
      {
        slug: "editor",
        title: "GPUI editor & assets",
        summary: "7-stage Rust editor, docking, GPU thumbnails, collision-safe imports, undo/redo, and flat FFI.",
        keywords: ["gpui", "editor", "dock", "thumbnails", "hot reload", "undo", "redo", "ffi", "asset importer"],
      },
      {
        slug: "scripting",
        title: "Scripting, net & packaging",
        summary: "Lua 5.4 decorators, C# scripting, authoritative multiplayer server, and standalone game export.",
        keywords: ["lua", "c#", "csharp", "serializefield", "networking", "ignite.network", "package", "standalone"],
      },
      {
        slug: "automation",
        title: "Agent control & MCP",
        summary: "Headless batch command scripts, live JSON-RPC MCP server, readiness gate, and GI diagnostics.",
        keywords: ["mcp", "agent", "command-script", "headless", "offscreen", "automation", "capture_screenshot"],
      },
    ],
  },
];

export const ALL_DOC_ITEMS: DocNavItem[] = DOC_NAV_GROUPS.flatMap((g) => g.items);

export function getDocItem(slug: string | undefined): DocNavItem {
  return ALL_DOC_ITEMS.find((item) => item.slug === slug) ?? ALL_DOC_ITEMS[0];
}

export function getAdjacentDocs(slug: string): { prev: DocNavItem | null; next: DocNavItem | null } {
  const idx = ALL_DOC_ITEMS.findIndex((item) => item.slug === slug);
  if (idx < 0) return { prev: null, next: null };
  return {
    prev: idx > 0 ? ALL_DOC_ITEMS[idx - 1] : null,
    next: idx < ALL_DOC_ITEMS.length - 1 ? ALL_DOC_ITEMS[idx + 1] : null,
  };
}
