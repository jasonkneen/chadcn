// SPDX-License-Identifier: MIT
import { readFileSync, readdirSync } from 'node:fs';
import { McpServer } from '@modelcontextprotocol/sdk/server/mcp.js';
import { StdioServerTransport } from '@modelcontextprotocol/sdk/server/stdio.js';
import { z } from 'zod';

const include = new URL('../../include/shadcn/', import.meta.url);
const version = readFileSync(new URL('../../VERSION', import.meta.url), 'utf8').trim();
const server = new McpServer({name: 'shadcn-cpp', version});
const annotations = {readOnlyHint: true, openWorldHint: false};
const reply = (text, isError = false) => ({content: [{type: 'text', text}], isError});

function headers() {
  return readdirSync(include, {withFileTypes: true})
    .filter(entry => entry.isFile() && /^[a-z0-9_]+\.hpp$/.test(entry.name))
    .map(entry => entry.name).sort();
}

function lines(file) {
  return readFileSync(new URL(file, include), 'utf8').split('\n');
}

function target(file) {
  if (file === 'artifact.hpp') return 'header-only';
  if (file === 'core.hpp' || file === 'ai_core.hpp') return 'shadcn::core';
  if (file === 'media.hpp') return 'shadcn::media';
  if (file === 'gpu.hpp') return 'shadcn::gpu';
  if (['widgets', 'controls', 'navigation', 'data', 'rows', 'overlays', 'werk_icons']
    .includes(file.slice(0, -4))) return 'shadcn::base';
  if (['canvas.hpp', 'sketch_canvas.hpp'].includes(file)) return 'shadcn::canvas';
  if (['ai', 'ai_elements_ext', 'feedback', 'inline_artifact', 'artifact_plugin',
       'werk_files', 'werk_changes'].includes(file.slice(0, -4))) return 'shadcn::ai';
  if (file.startsWith('werk')) return 'shadcn::werk';
  if (['agent_composer', 'agent_controls', 'billing', 'business', 'effects', 'feedback_form',
       'knowledge', 'studio_blocks', 'workbench'].includes(file.slice(0, -4))) return 'shadcn::collections';
  return 'shadcn::widgets';
}

server.registerTool('shadcn_search', {
  description: 'Find public types and artifact helpers by name, header or doc comment. Empty query lists headers. Line numbers are one-based.',
  annotations,
  inputSchema: {query: z.string().max(128).default(''), offset: z.number().int().nonnegative().default(0)}
}, ({query, offset}) => {
  const key = query.trim().toLowerCase();
  const hits = [];
  for (const file of headers()) {
    const header = {file, target: target(file)};
    if (!key || file.toLowerCase().includes(key)) hits.push(header);
    if (!key) continue;
    const namespace = file === 'ai_core.hpp' ? 'shadcn::ai' :
      file === 'gpu.hpp' ? 'shadcn::gpu' :
      file === 'artifact.hpp' ? 'shadcn::artifact' : 'shadcn';
    let doc = '';
    for (const [index, line] of lines(file).entries()) {
      if (line.startsWith('///')) {
        doc += ' ' + line.slice(3).trim();
        continue;
      }
      // Only top-level definitions, skipping Qt and internal forward declarations.
      const name = line.match(/^(?:class|struct|enum class) (\w+)[^;{]*\{/)?.[1] ??
        (file === 'gpu.hpp' ? line.match(/^(?:\[\[nodiscard\]\] )?(?:bool|void|Statistics) (\w+)\(/)?.[1] : undefined) ??
        (file === 'artifact.hpp' ? line.match(/^inline (?:std::string|void) (\w+)\(/)?.[1] : undefined);
      if (name && [name, file, doc].some(value => value.toLowerCase().includes(key))) {
        hits.push({...header, symbol: namespace + '::' + name, line: index + 1, summary: doc.trim().slice(0, 180)});
      }
      doc = '';
    }
  }
  hits.sort((a,b) => Number(b.symbol?.toLowerCase().endsWith('::' + key) ?? false)
                   - Number(a.symbol?.toLowerCase().endsWith('::' + key) ?? false));
  return reply(JSON.stringify({version, total: hits.length, results: hits.slice(offset, offset + 40)}));
});

server.registerTool('shadcn_header', {
  description: 'Read a public header by basename from shadcn_search. Inspect constructors, ownership, signals and platform guards.',
  annotations,
  inputSchema: {file: z.string().max(100), line: z.number().int().positive().default(1)}
}, ({file, line}) => {
  if (!headers().includes(file)) return reply('Unknown public header. Use shadcn_search.', true);
  const source = lines(file);
  if (line > source.length) return reply('Line outside header.', true);
  return reply('#include <shadcn/' + file + '>  // ' + target(file) + '\n' +
    source.slice(line - 1, line + 79).map((s,i) => (line + i) + ' ' + s).join('\n'));
});

server.registerTool('shadcn_integration', {
  description: 'Read the repository guide for building, installing and consuming native, core, Qt WebAssembly and WASI components.',
  annotations, inputSchema: {}
}, () => reply(readFileSync(new URL('../../docs/consuming.md', import.meta.url), 'utf8')));

await server.connect(new StdioServerTransport());
