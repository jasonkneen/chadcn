// SPDX-License-Identifier: MIT
import { constants, lstatSync, opendirSync, readFileSync } from 'node:fs';
import { isAbsolute, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { homedir } from 'node:os';

const installed = fileURLToPath(new URL('../../', import.meta.url));
const skill = '.agents/skills/shadcn-cpp-controls/SKILL.md';
const include = 'include/shadcn';
const artifact = `${include}/artifact.hpp`;
const helpers = `${include}/artifacts`;
const guest = [artifact, `${include}/core.hpp`, 'src/core.cpp', `${include}/ai_core.hpp`, 'src/ai_core.cpp'];

// The installation is trusted configuration, never a request parameter or the
// agent's cwd. Take a new, bounded snapshot even for edits with identical mtimes.
function snapshot(forGuide) {
  const configured = process.env.WERK_SHADCN_ROOT ?? installed;
  if (!isAbsolute(configured)) throw new Error('WERK_SHADCN_ROOT must be absolute.');
  const root = resolve(configured);
  const required = forGuide ? [skill, artifact] : guest;
  const paths = new Set(required);
  let entries = 1024, bytes = 4 * 1024 * 1024;

  // Check directory components too: e.g. artifacts/ itself might be a link.
  function stat(name) {
    let path = root;
    for (const part of name.split('/')) {
      if (!lstatSync(path, {throwIfNoEntry:false})?.isDirectory()) return;
      path = join(path, part);
    }
    return lstatSync(path, {throwIfNoEntry:false});
  }

  function discover(dir, depth) {
    if (!stat(dir)?.isDirectory()) return;
    const stream = opendirSync(join(root, dir));
    try {
      for (let entry; (entry = stream.readSync());) {
        if (--entries < 0) throw new Error('Too many shadcn-cpp directory entries.');
        const {name} = entry;
        if (!/^[\w][\w.-]{0,127}$/.test(name) || name.includes('..')) continue;
        const relative = `${dir}/${name}`;
        if (entry.isDirectory() && depth) discover(relative, depth - 1);
        if (entry.isFile() && name.endsWith('.hpp')) paths.add(relative);
      }
    } finally {
      stream.closeSync();
    }
  }

  try {
    if (forGuide) discover(include, 0);
    discover(helpers, 8);
    if (paths.size > 256) throw new Error('Too many shadcn-cpp library files.');
    const files = new Map();
    for (const name of [...paths].sort()) {
      const info = stat(name);
      if (!info?.isFile() || info.size > 512 * 1024) {
        if (!required.includes(name)) continue;
        throw new Error(`Missing, unsafe or oversized shadcn-cpp input: ${name}`);
      }
      bytes -= info.size;
      if (bytes < 0) throw new Error('The shadcn-cpp library is too large.');
      files.set(name, readFileSync(join(root, name), {
        encoding:'utf8', flag:constants.O_RDONLY | (constants.O_NOFOLLOW ?? 0),
      }));
    }
    return files;
  } catch (error) {
    if (error.path) throw new Error(`Cannot read the shadcn-cpp library (${error.code}).`);
    throw error;
  }
}

// Keep non-UI prompts and provider slash commands untouched. Supply the
// latest catalog to both ACP and HTTP models, including follow-up UI requests.
export function withLibraryGuide(text, desktop) {
  // A theme's --color-canvas token is not a request for a C++ canvas artifact.
  if (text.startsWith('Werk theme edit\n')) return text;
  if (!/^\/shadcn(?:\s|$)/i.test(text) && (text.startsWith('/') ||
      !/\b(?:artifact[s]?|canvas|nodes?|sketch|diagram|workflow|freehand|shadcn|controls?|widgets?|components?|ui|interface|dashboard|visuali[sz]e|draw|drawing|graph|preview|mockup|wireframe|jsx)\b|c\+\+/i.test(text))) return text;
  const plugins = new Set();
  if (desktop) {
    const folder = process.env.WERK_WIDGET_DIR || join(homedir(),'.config','shadcn-cpp','widgets');
    if (isAbsolute(folder) && lstatSync(folder,{throwIfNoEntry:false})?.isDirectory()) {
      const dir=opendirSync(folder);
      try {
        for (let f; plugins.size<128 && (f=dir.readSync());) {
          const tag=f.name.match(/^([A-Z][A-Za-z0-9]{0,63})-[a-f0-9]{16}\.(?:so|dylib|dll)$/)?.[1];
          if (tag && f.isFile()) plugins.add(tag);
        }
      } finally { dir.closeSync(); }
    }
  }
  const extra = plugins.size ? `\nInstalled native widget tags for widget(tag, label): ${[...plugins].sort().join(', ')}.` : '';
  return `${libraryGuide()}${extra}\n\nFor requests to create or show an interactive canvas, sketch, or graph here, return a runnable Werk C++ artifact. Do not replace working features with unavailable badges. For repository work, follow the requested scope.\n\nUser request:\n${text.replace(/^\/shadcn\s*/i, '')}`;
}

// Same virtual filenames as tools/bundle_sources.py; only the two core .cpp
// files become translation units in compiler-worker.js.
export function artifactLibrary() {
  return Object.fromEntries([...snapshot(false)].map(([name, text]) => ['/' + name, text]));
}

// Scan the public headers' declaration conventions, not method bodies, nested
// types or namespace detail. Ignore braces and apparent declarations in literals.
function* publicTokens(source, namespace) {
  const tokens = /^[ \t]*#.*|\/\/.*|\/\*[\s\S]*?\*\/|R"(\w*)\([\s\S]*?\)\1"|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|(?:\bnamespace\s+([\w:]+)\s*)?([{}])|\b(?:class|struct|inline)\b/gm;
  const scopes = [''];
  for (const token of source.matchAll(tokens)) {
    const [, , name, brace] = token;
    const scope = scopes.at(-1);
    if (brace === '{') scopes.push(name && scope != null ? (scope ? `${scope}::${name}` : name) : null);
    else if (brace === '}') scopes.pop();
    else if (scope === '' || scope === namespace) yield token;
  }
}

function nativeControls(headers) {
  const groups = new Map(), bases = new Map();
  for (const [file, source] of headers) {
    const names = [];
    for (const token of publicTokens(source, 'shadcn')) {
      if (token[0] !== 'class' && token[0] !== 'struct') continue;
      const declaration = source.slice(token.index, token.index + 256).match(
        /^(?:class|struct)\s+(?:\w+_EXPORT\s+)?(\w+)\s*(?:final\s*)?:\s*public\s+(?:shadcn::)?(\w+)/);
      if (!declaration) continue;
      const [, name, base] = declaration;
      names.push(name);
      bases.set(name, base);
    }
    if (names.length) groups.set(file.slice(include.length + 1), names);
  }
  // Resolve derived controls across headers, excluding non-widget Qt classes
  // such as models, layouts, styles and delegates.
  function isWidget(name) {
    const seen = new Set();
    while (bases.has(name) && !seen.has(name)) {
      seen.add(name);
      name = bases.get(name);
    }
    return /^Q\w*(?:Widget|Frame|Label|Button|Box|Edit|Bar|View|Area|Menu|Slider|Dialog|Window|Browser|Splitter|SplitterHandle)$/.test(name);
  }
  const lines = [];
  for (const [header, names] of groups) {
    const controls = names.filter(isWidget);
    if (controls.length) lines.push(`${header}: ${controls.join(' ')}`);
  }
  return lines.join('\n');
}

function helperApi(file, source) {
  const signatures = [];
  let description = '';
  for (const token of publicTokens(source, 'shadcn::artifact')) {
    if (token[0].startsWith('//') && !description && !signatures.length) {
      const line = token[0].replace(/^\/\/[!/]?/, '').trim();
      if (/^\p{L}/u.test(line) && !/^(SPDX|Copyright|namespace\b)/i.test(line)) description = line.slice(0, 160);
    }
    if (token[0] !== 'inline') continue;
    // Allow multiline parameters, including empty {} defaults, but never copy
    // a body, a preprocessor directive or comments into the prompt.
    const signature = source.slice(token.index, token.index + 512).match(
      /^inline\s+(?:constexpr\s+)?[\w:]+\s+\w+\s*\((?:[^(){};#/]|\{\s*\})*\)(?:\s+noexcept)?(?:\s*->\s*[\w:]+)?(?=\s*[{;])/);
    if (signature) signatures.push(signature[0].replace(/\s+/g, ' '));
  }
  const header = `<${file.slice('include/'.length)}>`;
  return [description ? `${header} — ${description}` : header, ...signatures].join('\n');
}

// This is the declarative host vocabulary, not a second widget registry. Never
// infer JSX support from a C++ type name or a new guest header.
const jsx = `## Declarative JSX tags (rendered by the host, case-sensitive)
Use one root, no scripts, handlers or extra output. For tags without a helper use a C++ raw string, e.g. render(R"(<div className="flex flex-col gap-2"><Label htmlFor="n">Name</Label><Input id="n" /></div>)");
- Canvas (height, preset) with Node (id, title, x, y, description) and Edge (source, target, label) children; Sketch (height) for freehand.
- Button and Badge (variant), Label, Input, Textarea, Checkbox, Switch, Slider, Progress, Separator, Avatar, Skeleton, Spinner, Kbd.
- RadioGroup with RadioGroupItem; Select with SelectTrigger, SelectValue, SelectItem. Set defaultValue to an item's value.
- Tabs: match TabsTrigger and TabsContent by value. Accordion: AccordionItem containing AccordionTrigger and AccordionContent.
- Card: CardHeader, CardTitle, CardDescription, CardContent, CardFooter. Alert: AlertTitle, AlertDescription.
- Table: TableHeader, TableBody, TableFooter, TableRow, TableHead, TableCell.
- Layout/text: div, section, p, span, h1–h6, ul, ol, li, strong, em, pre, code, br; className supports a subset of Tailwind.`;

export function libraryGuide() {
  const files = snapshot(true);
  const instructions = files.get(skill).replace(/^\uFEFF?---[ \t]*\r?\n(?:.*\r?\n)*?---[ \t]*(?:\r?\n|$)/, '').trim();
  const api = [], native = [];
  for (const [file, source] of files) {
    if (file === artifact || file.startsWith(helpers + '/')) api.push(helperApi(file, source));
    else if (file !== skill) native.push([file, source]);
  }
  return [instructions,
    `## FTL C++23 helpers (WASI guest, namespace shadcn::artifact)
Include the listed header for each helper. Pass plain text for labels; join child markup with + and call render once. The guest also has <shadcn/core.hpp> and <shadcn/ai_core.hpp>. Qt widgets run in the host, not in WASI.`,
    ...api, jsx,
    `## Native Qt widgets by header (shadcn::, include/shadcn/)
For native code only. These names are NOT automatically JSX tags or FTL helpers.\n${nativeControls(native)}`,
  ].join('\n\n');
}
