export type ExampleCategory = "all" | "editor" | "rendering" | "physics" | "animation";

export interface ExampleScreenshot {
  id: string;
  src: string;
  title: string;
  shortLabel: string;
  caption: string;
  category: Exclude<ExampleCategory, "all">;
  width: number;
  height: number;
  tags: string[];
  featured?: boolean;
}

export const EXAMPLE_CATEGORIES: { id: ExampleCategory; label: string }[] = [
  { id: "all", label: "All captures" },
  { id: "editor", label: "Editor" },
  { id: "rendering", label: "Rendering & GI" },
  { id: "physics", label: "Physics & LOD" },
  { id: "animation", label: "Animation" },
];

export const EXAMPLE_SCREENSHOTS: ExampleScreenshot[] = [
  {
    id: "sponza-editor",
    src: "./examples/image_01.png",
    title: "Sponza Atrium in the Rust GPUI Editor",
    shortLabel: "Sponza Editor",
    caption:
      "Live Vulkan/NRI scene rendering inside the Ignite GPUI editor with Ultra scalability, TAA, GTAO, SSR, GPU thumbnail generation, and docked console diagnostics.",
    category: "editor",
    width: 1872,
    height: 1080,
    tags: ["GPUI", "TAA", "GTAO", "SSR"],
    featured: true,
  },
  {
    id: "ragdoll-navmesh",
    src: "./examples/image_02.png",
    title: "Ragdoll Physics & NavMesh TestBed",
    shortLabel: "Physics & NavMesh",
    caption:
      "Interactive TestBed scene combining articulated ragdoll dummies, baked NavMesh wireframe overlay, patrol guard bounds, and IK step-block characters.",
    category: "physics",
    width: 1872,
    height: 1080,
    tags: ["Jolt Physics", "Ragdoll", "NavMesh"],
    featured: true,
  },
  {
    id: "staticmesh-lod",
    src: "./examples/image_03.png",
    title: "StaticMesh & meshoptimizer LOD Editor",
    shortLabel: "Mesh & LOD",
    caption:
      "Buggy.mesh inspected inside a dedicated editor tab with 531,955 base triangles, meshoptimizer automatic LOD generation controls, and submesh material slot overrides.",
    category: "physics",
    width: 1872,
    height: 1080,
    tags: ["meshoptimizer", "LOD", "Submeshes"],
    featured: true,
  },
  {
    id: "sponza-gi-probes",
    src: "./examples/image_04.png",
    title: "Global Illumination Probes in Sponza",
    shortLabel: "GI Probes",
    caption:
      "Show GI Probes overlay visualizing irradiance sampling across the Sponza corridor alongside real-time SPIR-V shader reflection logs in the bottom console.",
    category: "rendering",
    width: 1872,
    height: 1080,
    tags: ["GI", "Irradiance", "SPIR-V"],
    featured: true,
  },
  {
    id: "openpbr-material",
    src: "./examples/image_10.png",
    title: "OpenPBR Material Editor",
    shortLabel: "Material Editor",
    caption:
      "Real-time UV sphere material preview for blinn3-fx.ixmat with full OpenPBR parameters including Base, Emission, Specular, Coat, Subsurface, Transmission, and Fuzz.",
    category: "rendering",
    width: 1872,
    height: 1080,
    tags: ["OpenPBR", "IBL", ".ixmat"],
    featured: true,
  },
  {
    id: "flight-helmet-sponza",
    src: "./examples/image_09.png",
    title: "FlightHelmet & Knight PBR Showcase",
    shortLabel: "PBR & Bloom",
    caption:
      "High-contrast metallic and emissive visor reflections in Sponza using TAA, HDR Bloom, and Reinhard tonemapping inside the multi-dock workspace.",
    category: "rendering",
    width: 1920,
    height: 1032,
    tags: ["HDR Bloom", "TAA", "Reinhard"],
  },
  {
    id: "damaged-helmet",
    src: "./examples/image_12.png",
    title: "DamagedHelmet OpenPBR Close-up",
    shortLabel: "DamagedHelmet",
    caption:
      "Physically based metallic, roughness, emissive, and HDR environment lighting running at 238 FPS with Vulkan validation layers enabled.",
    category: "rendering",
    width: 1920,
    height: 1152,
    tags: ["Vulkan", "IBL", "glTF"],
  },
  {
    id: "desert-character",
    src: "./examples/image_06.png",
    title: "Third-Person Character in Desert Lighting",
    shortLabel: "Desert Scene",
    caption:
      "Real-time outdoor directional lighting, soft shadows, and HDR sky reflections on a skinned character mesh.",
    category: "rendering",
    width: 1430,
    height: 696,
    tags: ["Shadows", "HDRI", "Character"],
  },
  {
    id: "tavern-interior",
    src: "./examples/image_08.png",
    title: "Stylized Tavern Interior & Live Shaders",
    shortLabel: "Tavern Scene",
    caption:
      "Multi-object stylized interior with live SPIR-V shader compilation and automatic descriptor reflection reported directly in the console panel.",
    category: "editor",
    width: 1919,
    height: 1079,
    tags: ["SPIR-V", "Reflection", "Scene"],
  },
  {
    id: "animator-preview",
    src: "./examples/image_07.png",
    title: "Animator Controller & Multi-Rig Preview",
    shortLabel: "Animator",
    caption:
      "Multiple skinned characters running live animation states driven by PlayerController.ac with parameter inspection and state transition previews.",
    category: "animation",
    width: 1919,
    height: 1079,
    tags: ["Animator", "State Machine", "Rigs"],
  },
  {
    id: "skeleton-sockets",
    src: "./examples/image_05.png",
    title: "Skeleton Tree & Joint Socket Editor",
    shortLabel: "Skeleton Editor",
    caption:
      "Dedicated skeletal mesh tab displaying joint hierarchy, gizmo socket placement on hand.l, and animation clip timeline scrubbing.",
    category: "animation",
    width: 1919,
    height: 1079,
    tags: ["Skeleton", "Sockets", "Timeline"],
  },
  {
    id: "armature-night",
    src: "./examples/image_11.png",
    title: "Mixamo Armature & Night HDRI",
    shortLabel: "Armature View",
    caption:
      "Full skeletal hierarchy manipulation with interactive transform gizmos under low-key night sky HDR environment lighting.",
    category: "animation",
    width: 1920,
    height: 1152,
    tags: ["Mixamo", "Hierarchy", "Gizmo"],
  },
];

export const FEATURED_EXAMPLES = EXAMPLE_SCREENSHOTS.filter((s) => s.featured);
export const GITHUB_URL = "https://github.com/evangelionxyz/IgniteEngine";
export const CLONE_CMD = "git clone --recursive https://github.com/evangelionxyz/IgniteEngine.git -b dev";
