import type { ReactNode } from "react";

type TokenKind = "plain" | "kw" | "ty" | "fn" | "num" | "str" | "cmt" | "pp" | "op";

interface Token {
  kind: TokenKind;
  value: string;
}

const CPP_KEYWORDS = new Set([
  "alignas", "alignof", "and", "auto", "bool", "break", "case", "catch", "class",
  "co_await", "co_return", "co_yield", "concept", "const", "consteval", "constexpr",
  "constinit", "continue", "default", "delete", "do", "else", "enum", "explicit",
  "export", "extern", "false", "for", "friend", "goto", "if", "inline", "mutable",
  "namespace", "new", "noexcept", "not", "nullptr", "operator", "or", "override",
  "private", "protected", "public", "requires", "return", "sizeof", "static",
  "static_assert", "static_cast", "reinterpret_cast", "const_cast", "dynamic_cast",
  "struct", "switch", "template", "this", "thread_local", "throw", "true", "try",
  "typedef", "typename", "union", "using", "virtual", "void", "volatile", "while",
  "final",
]);

const CPP_TYPES = new Set([
  "int", "long", "short", "char", "float", "double", "unsigned", "signed", "size_t",
  "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
  "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64",
  "string", "string_view", "vector", "array", "span", "optional", "unique_ptr",
  "shared_ptr", "weak_ptr", "unordered_map", "map", "set", "pair", "tuple",
  "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4",
  "mat3", "mat4", "quat", "Ref", "Scope", "Entity", "Scene", "UUID",
  "TransformComponent", "MeshComponent", "MaterialComponent", "CameraComponent",
  "RigidBodyComponent", "ColliderComponent", "AnimatorComponent", "AudioSourceComponent",
  "NavAgentComponent", "TerrainComponent",
]);

const HLSL_KEYWORDS = new Set([
  "struct", "cbuffer", "tbuffer", "constant", "const", "static", "groupshared",
  "uniform", "in", "out", "inout", "return", "if", "else", "for", "while", "do",
  "switch", "case", "default", "break", "continue", "discard", "true", "false",
  "register", "packoffset", "row_major", "column_major", "precise", "globallycoherent",
  "nointerpolation", "linear", "centroid", "noperspective", "sample", "unroll", "loop",
  "branch", "flatten", "numthreads", "namespace", "typedef", "void",
]);

const HLSL_TYPES = new Set([
  "bool", "int", "uint", "dword", "half", "float", "double", "min16float", "min16int", "min16uint",
  "float2", "float3", "float4", "float2x2", "float3x3", "float4x4", "float3x4", "float4x3",
  "int2", "int3", "int4", "uint2", "uint3", "uint4", "bool2", "bool3", "bool4",
  "half2", "half3", "half4",
  "Texture1D", "Texture2D", "Texture2DArray", "Texture3D", "TextureCube", "TextureCubeArray",
  "RWTexture2D", "RWTexture3D", "RWTexture2DArray",
  "Buffer", "RWBuffer", "ByteAddressBuffer", "RWByteAddressBuffer",
  "StructuredBuffer", "RWStructuredBuffer", "AppendStructuredBuffer", "ConsumeStructuredBuffer",
  "ConstantBuffer", "SamplerState", "SamplerComparisonState",
  "RaytracingAccelerationStructure", "RayQuery", "RayDesc",
]);

const LUA_KEYWORDS = new Set([
  "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto",
  "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while",
]);

const LUA_BUILTINS = new Set([
  "self", "math", "string", "table", "pairs", "ipairs", "next", "type", "tonumber",
  "tostring", "print", "require", "pcall", "xpcall", "error", "assert", "setmetatable",
  "getmetatable", "Engine", "Scene", "Input", "Audio", "Physics", "Entity", "Vec3", "Vec2", "Quat",
]);

const SHELL_KEYWORDS = new Set([
  "git", "cd", "cmake", "make", "ninja", "cargo", "rustc", "dotnet", "npm", "npx",
  "python", "python3", "pip", "curl", "wget", "mkdir", "rm", "cp", "mv", "ls", "dir",
  "echo", "export", "set", "if", "then", "else", "fi", "for", "in", "do", "done",
  "sudo", "apt", "brew", "choco", "winget", "pwsh", "powershell", "cmd", "call",
  "msbuild", "devenv", "glslc", "dxc", "premake5", "docker", "podman",
]);

function normalizeLang(lang?: string): string {
  const l = (lang ?? "").trim().toLowerCase();
  if (l === "c++" || l === "cc" || l === "cxx" || l === "h" || l === "hpp" || l === "c") return "cpp";
  if (l === "cs" || l === "c#") return "csharp";
  if (l === "ps1" || l === "pwsh" || l === "powershell") return "powershell";
  if (l === "sh" || l === "zsh" || l === "shell" || l === "bash") return "bash";
  if (l === "bat" || l === "cmd") return "cmd";
  return l || "plain";
}

function tokenizeCLike(code: string, keywords: Set<string>, types: Set<string>, isHlsl: boolean): Token[] {
  const tokens: Token[] = [];
  const len = code.length;
  let i = 0;

  while (i < len) {
    const ch = code[i];
    const next = code[i + 1];

    // Line comment
    if (ch === "/" && next === "/") {
      const start = i;
      while (i < len && code[i] !== "\n") i++;
      tokens.push({ kind: "cmt", value: code.slice(start, i) });
      continue;
    }

    // Block comment
    if (ch === "/" && next === "*") {
      const start = i;
      i += 2;
      while (i < len && !(code[i] === "*" && code[i + 1] === "/")) i++;
      i = Math.min(len, i + 2);
      tokens.push({ kind: "cmt", value: code.slice(start, i) });
      continue;
    }

    // Preprocessor directive (#include, #define, etc.)
    if (ch === "#") {
      const start = i;
      i++;
      while (i < len && /[a-zA-Z0-9_]/.test(code[i])) i++;
      tokens.push({ kind: "pp", value: code.slice(start, i) });
      continue;
    }

    // HLSL attribute like [numthreads(8, 8, 1)] or [branch]
    if (isHlsl && ch === "[" && /[a-zA-Z_]/.test(next ?? "")) {
      const start = i;
      let depth = 0;
      while (i < len) {
        if (code[i] === "[") depth++;
        else if (code[i] === "]") {
          depth--;
          if (depth === 0) {
            i++;
            break;
          }
        }
        if (code[i] === "\n") break;
        i++;
      }
      tokens.push({ kind: "pp", value: code.slice(start, i) });
      continue;
    }

    // String or char literal
    if (ch === '"' || ch === "'") {
      const quote = ch;
      const start = i;
      i++;
      while (i < len && code[i] !== quote && code[i] !== "\n") {
        if (code[i] === "\\") i++;
        i++;
      }
      if (i < len && code[i] === quote) i++;
      tokens.push({ kind: "str", value: code.slice(start, i) });
      continue;
    }

    // Number literal
    if (/[0-9]/.test(ch) || (ch === "." && /[0-9]/.test(next ?? ""))) {
      const start = i;
      if (ch === "0" && (next === "x" || next === "X" || next === "b" || next === "B")) {
        i += 2;
        while (i < len && /[0-9a-fA-F_uUlL]/.test(code[i])) i++;
      } else {
        while (i < len && /[0-9._eE+\-fFuUlLhH]/.test(code[i])) {
          if ((code[i] === "+" || code[i] === "-") && code[i - 1] !== "e" && code[i - 1] !== "E") break;
          i++;
        }
      }
      tokens.push({ kind: "num", value: code.slice(start, i) });
      continue;
    }

    // Identifier
    if (/[a-zA-Z_]/.test(ch)) {
      const start = i;
      while (i < len && /[a-zA-Z0-9_]/.test(code[i])) i++;
      const word = code.slice(start, i);

      // Peek for function call
      let peek = i;
      while (peek < len && code[peek] === " ") peek++;
      const isCall = code[peek] === "(";

      if (keywords.has(word)) {
        tokens.push({ kind: "kw", value: word });
      } else if (types.has(word)) {
        tokens.push({ kind: "ty", value: word });
      } else if (isHlsl && /^SV_[A-Za-z0-9_]+$/.test(word)) {
        tokens.push({ kind: "pp", value: word });
      } else if (isCall) {
        tokens.push({ kind: "fn", value: word });
      } else if (/^[A-Z][a-zA-Z0-9_]*$/.test(word) && /[a-z]/.test(word)) {
        tokens.push({ kind: "ty", value: word });
      } else {
        tokens.push({ kind: "plain", value: word });
      }
      continue;
    }

    // Operators
    if (/[+\-*/%=!<>&|^~?:]/.test(ch)) {
      const start = i;
      while (i < len && /[+\-*/%=!<>&|^~?:]/.test(code[i])) i++;
      tokens.push({ kind: "op", value: code.slice(start, i) });
      continue;
    }

    // Plain / whitespace / punctuation
    const start = i;
    i++;
    while (
      i < len &&
      !/[a-zA-Z0-9_"'/#+\-*/%=!<>&|^~?:]/.test(code[i]) &&
      !(isHlsl && code[i] === "[")
    ) {
      i++;
    }
    tokens.push({ kind: "plain", value: code.slice(start, i) });
  }

  return tokens;
}

function tokenizeLua(code: string): Token[] {
  const tokens: Token[] = [];
  const len = code.length;
  let i = 0;

  while (i < len) {
    const ch = code[i];
    const next = code[i + 1];

    // Comment
    if (ch === "-" && next === "-") {
      const start = i;
      if (code[i + 2] === "[" && code[i + 3] === "[") {
        i += 4;
        while (i < len && !(code[i] === "]" && code[i + 1] === "]")) i++;
        i = Math.min(len, i + 2);
      } else {
        while (i < len && code[i] !== "\n") i++;
      }
      tokens.push({ kind: "cmt", value: code.slice(start, i) });
      continue;
    }

    // Strings
    if (ch === '"' || ch === "'") {
      const quote = ch;
      const start = i;
      i++;
      while (i < len && code[i] !== quote && code[i] !== "\n") {
        if (code[i] === "\\") i++;
        i++;
      }
      if (i < len && code[i] === quote) i++;
      tokens.push({ kind: "str", value: code.slice(start, i) });
      continue;
    }

    // Numbers
    if (/[0-9]/.test(ch)) {
      const start = i;
      while (i < len && /[0-9a-fA-FxX._eE]/.test(code[i])) i++;
      tokens.push({ kind: "num", value: code.slice(start, i) });
      continue;
    }

    // Identifiers
    if (/[a-zA-Z_]/.test(ch)) {
      const start = i;
      while (i < len && /[a-zA-Z0-9_]/.test(code[i])) i++;
      const word = code.slice(start, i);
      let peek = i;
      while (peek < len && code[peek] === " ") peek++;
      const isCall = code[peek] === "(";

      if (LUA_KEYWORDS.has(word)) {
        tokens.push({ kind: "kw", value: word });
      } else if (LUA_BUILTINS.has(word)) {
        tokens.push({ kind: "ty", value: word });
      } else if (isCall) {
        tokens.push({ kind: "fn", value: word });
      } else {
        tokens.push({ kind: "plain", value: word });
      }
      continue;
    }

    tokens.push({ kind: "plain", value: ch });
    i++;
  }

  return tokens;
}

function tokenizeJson(code: string): Token[] {
  const tokens: Token[] = [];
  const len = code.length;
  let i = 0;

  while (i < len) {
    const ch = code[i];

    if (ch === '"') {
      const start = i;
      i++;
      while (i < len && code[i] !== '"') {
        if (code[i] === "\\") i++;
        i++;
      }
      if (i < len && code[i] === '"') i++;
      const value = code.slice(start, i);
      let peek = i;
      while (peek < len && /\s/.test(code[peek])) peek++;
      tokens.push({ kind: code[peek] === ":" ? "ty" : "str", value });
      continue;
    }

    if (/[0-9-]/.test(ch) && (ch !== "-" || /[0-9]/.test(code[i + 1] ?? ""))) {
      const start = i;
      i++;
      while (i < len && /[0-9.eE+\-]/.test(code[i])) i++;
      tokens.push({ kind: "num", value: code.slice(start, i) });
      continue;
    }

    if (/[a-zA-Z]/.test(ch)) {
      const start = i;
      while (i < len && /[a-zA-Z]/.test(code[i])) i++;
      const word = code.slice(start, i);
      if (word === "true" || word === "false" || word === "null") {
        tokens.push({ kind: "kw", value: word });
      } else {
        tokens.push({ kind: "plain", value: word });
      }
      continue;
    }

    tokens.push({ kind: "plain", value: ch });
    i++;
  }

  return tokens;
}

function tokenizeShell(code: string, isCmd: boolean): Token[] {
  const tokens: Token[] = [];
  const lines = code.split("\n");

  lines.forEach((line, lineIdx) => {
    if (lineIdx > 0) tokens.push({ kind: "plain", value: "\n" });

    const trimmed = line.trimStart();
    if ((!isCmd && trimmed.startsWith("#")) || (isCmd && /^rem\b/i.test(trimmed))) {
      tokens.push({ kind: "cmt", value: line });
      return;
    }

    const len = line.length;
    let i = 0;
    let isFirstWord = true;

    while (i < len) {
      const ch = line[i];

      // Inline comment
      if (!isCmd && ch === "#" && (i === 0 || /\s/.test(line[i - 1]))) {
        tokens.push({ kind: "cmt", value: line.slice(i) });
        break;
      }

      // Whitespace
      if (/\s/.test(ch)) {
        const start = i;
        while (i < len && /\s/.test(line[i])) i++;
        tokens.push({ kind: "plain", value: line.slice(start, i) });
        continue;
      }

      // Quoted strings
      if (ch === '"' || ch === "'") {
        const quote = ch;
        const start = i;
        i++;
        while (i < len && line[i] !== quote) {
          if (line[i] === "\\" || line[i] === "`") i++;
          i++;
        }
        if (i < len && line[i] === quote) i++;
        tokens.push({ kind: "str", value: line.slice(start, i) });
        isFirstWord = false;
        continue;
      }

      // Environment / PowerShell variables ($env:FOO, $var, %VAR%)
      if (ch === "$" || (isCmd && ch === "%")) {
        const start = i;
        i++;
        while (i < len && /[a-zA-Z0-9_:{}.\-]/.test(line[i])) i++;
        if (isCmd && line[i] === "%") i++;
        tokens.push({ kind: "ty", value: line.slice(start, i) });
        isFirstWord = false;
        continue;
      }

      // Pipe / chain / PowerShell call operator resets command position
      if (ch === "|" || ch === ";" || ch === "&") {
        const start = i;
        if ((ch === "&" && line[i + 1] === "&") || (ch === "|" && line[i + 1] === "|")) {
          i += 2;
        } else {
          i += 1;
        }
        tokens.push({ kind: "op", value: line.slice(start, i) });
        isFirstWord = true;
        continue;
      }

      // Word token
      const start = i;
      while (i < len && !/[\s"'|;&]/.test(line[i])) i++;
      if (i === start) {
        tokens.push({ kind: "plain", value: line[i] });
        i++;
        continue;
      }
      const word = line.slice(start, i);

      if (word.startsWith("-") || (isCmd && word.startsWith("/"))) {
        tokens.push({ kind: "pp", value: word });
      } else if (/^https?:\/\//.test(word)) {
        tokens.push({ kind: "str", value: word });
      } else if (isFirstWord && (SHELL_KEYWORDS.has(word.toLowerCase()) || /^[./\\]/.test(word) || word.endsWith(".bat") || word.endsWith(".sh") || word.endsWith(".ps1") || word.endsWith(".exe"))) {
        tokens.push({ kind: "kw", value: word });
      } else if (isFirstWord && /^[A-Z][a-z]+-[A-Z][a-zA-Z]+$/.test(word)) {
        // PowerShell Verb-Noun cmdlet
        tokens.push({ kind: "fn", value: word });
      } else if (/^[0-9]+(\.[0-9]+)?$/.test(word)) {
        tokens.push({ kind: "num", value: word });
      } else if (/^[A-Za-z_][A-Za-z0-9_]*=/.test(word)) {
        const eqIdx = word.indexOf("=");
        tokens.push({ kind: "ty", value: word.slice(0, eqIdx) });
        tokens.push({ kind: "op", value: "=" });
        tokens.push({ kind: "str", value: word.slice(eqIdx + 1) });
      } else {
        tokens.push({ kind: "plain", value: word });
      }
      isFirstWord = false;
    }
  });

  return tokens;
}

function tokenize(code: string, language?: string): Token[] {
  const lang = normalizeLang(language);
  switch (lang) {
    case "cpp":
    case "csharp":
      return tokenizeCLike(code, CPP_KEYWORDS, CPP_TYPES, false);
    case "hlsl":
      return tokenizeCLike(code, HLSL_KEYWORDS, HLSL_TYPES, true);
    case "lua":
      return tokenizeLua(code);
    case "json":
      return tokenizeJson(code);
    case "bash":
    case "powershell":
      return tokenizeShell(code, false);
    case "cmd":
      return tokenizeShell(code, true);
    default:
      return [{ kind: "plain", value: code }];
  }
}

export function highlightCode(code: string, language?: string): ReactNode[] {
  const tokens = tokenize(code, language);
  return tokens.map((tok, idx) =>
    tok.kind === "plain" ? (
      tok.value
    ) : (
      <span key={idx} className={`tok-${tok.kind}`}>
        {tok.value}
      </span>
    ),
  );
}
