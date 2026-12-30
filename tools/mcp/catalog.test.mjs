// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { Client } from '@modelcontextprotocol/sdk/client/index.js';
import { StdioClientTransport } from '@modelcontextprotocol/sdk/client/stdio.js';

test('read-only catalog from a different working directory', async t => {
  const client = new Client({name: 'catalog-test', version: '1'});
  t.after(() => client.close());
  await client.connect(new StdioClientTransport({
    command: process.execPath, args: [fileURLToPath(new URL('catalog.mjs', import.meta.url))],
    cwd: fileURLToPath(new URL('../../tests', import.meta.url))
  }));
  assert.equal(client.getServerVersion().name, 'chadcn');
  const {tools} = await client.listTools();
  assert.equal(tools.length, 3);
  assert.ok(tools.every(tool => tool.annotations.readOnlyHint));
  const call = (name, args) => client.callTool({name, arguments: args});
  for (const [query, symbol, target] of [
    ['Button','shadcn::Button','shadcn::base'],
    ['Canvas','shadcn::Canvas','shadcn::canvas'],
    ['SketchCanvas','shadcn::SketchCanvas','shadcn::canvas'],
    ['PromptInput','shadcn::PromptInput','shadcn::ai'],
    ['FileViewer','shadcn::FileViewer','shadcn::ai'],
    ['CopyButton','shadcn::CopyButton','shadcn::werk'],
    ['CrmPipeline','shadcn::CrmPipeline','shadcn::collections'],
    ['UIMessage','shadcn::ai::UIMessage','shadcn::core'],
    ['VideoPlayer','shadcn::VideoPlayer','shadcn::media'],
    ['Backend','shadcn::gpu::Backend','shadcn::gpu'],
    ['attach','shadcn::gpu::attach','shadcn::gpu'],
    ['sketch','shadcn::artifact::sketch','header-only']
  ]) {
    const result = await call('shadcn_search', {query});
    const hit = JSON.parse(result.content[0].text).results.find(item => item.symbol === symbol);
    assert.equal(hit.target, target);
    const header = await call('shadcn_header', {file:hit.file, line:hit.line});
    assert.ok(header.content[0].text.split('\n')[1].includes(query));
  }
  assert.ok((await call('shadcn_header', {file:'../../VERSION'})).isError);
  assert.ok((await call('shadcn_header', {file:'core.hpp', line:0})).isError);
  assert.match((await call('shadcn_integration', {})).content[0].text, /find_package\(shadcn/);
});
