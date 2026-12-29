// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import test from 'node:test';
import { artifactLibrary, libraryGuide } from './werk-library.mjs';

const skill = '.agents/skills/shadcn-cpp-controls/SKILL.md';
const addon = 'include/shadcn/artifacts/charts/trend.hpp';

function fixture(t) {
  const root = mkdtempSync(join(tmpdir(), 'werk-library-'));
  const previous = process.env.WERK_SHADCN_ROOT;
  process.env.WERK_SHADCN_ROOT = root;
  t.after(() => {
    if (previous === undefined) delete process.env.WERK_SHADCN_ROOT;
    else process.env.WERK_SHADCN_ROOT = previous;
    rmSync(root, {recursive:true, force:true});
  });
  function put(name, text) {
    const path = join(root, name);
    mkdirSync(dirname(path), {recursive:true});
    writeFileSync(path, text);
  }
  const base = {
    '/include/shadcn/artifact.hpp':'namespace shadcn::artifact { inline void render(std::string_view markup) { /* PRIVATE */ } }',
    '/include/shadcn/core.hpp':'// core v1', '/src/core.cpp':'// PRIVATE core v1',
    '/include/shadcn/ai_core.hpp':'// AI types', '/src/ai_core.cpp':'// PRIVATE AI',
  };
  for (const [path, text] of Object.entries(base)) put(path.slice(1), text);
  put(skill, '---\r\nname: PRIVATE\r\n---\r\nFirst live example.');
  put('include/shadcn/widgets.hpp', `namespace shadcn {
    // class PRIVATE : public QWidget {};
    namespace detail { class PRIVATE : public QWidget {}; }
    class Gauge : public QFrame { private: class PRIVATE : public QWidget {}; };
    class PRIVATE : public QObject {};
  }`);
  put('examples/wasm/dist/library.json', 'not a bundle');
  return {base, root, put};
}

test('guest sources and prompt follow edits and new headers without rebuilding or reimporting', t => {
  const {base, root, put} = fixture(t);
  assert.deepEqual(artifactLibrary(), base);
  const first = libraryGuide();
  assert.equal(typeof first, 'string');
  assert.ok(first.startsWith('First live example.'));
  assert.match(first, /inline void render\(std::string_view markup\)/);
  assert.match(first, /widgets\.hpp: Gauge/);
  assert.doesNotMatch(first, /PRIVATE|TrendGauge|trend\.hpp/);

  put(skill, 'Second live example.');
  put('src/core.cpp', '// PRIVATE core v2');
  put('include/shadcn/charts.hpp', 'namespace shadcn { class TrendGauge final : public Gauge {}; }');
  const helper = `#pragma once
// Display a compact trend.
namespace shadcn::artifact {
inline std::string trend(std::string_view title = {},
                         int height = 80) { return "PRIVATE"; }
namespace detail { inline void PRIVATE() {} }
}`;
  put(addon, helper);
  put('include/shadcn/artifacts/charts/private.cpp', '// PRIVATE');
  assert.deepEqual(artifactLibrary(), {...base, '/src/core.cpp':'// PRIVATE core v2', ['/' + addon]:helper});
  const second = libraryGuide();
  assert.ok(second.startsWith('Second live example.'));
  assert.match(second, /charts\.hpp: TrendGauge/);
  assert.ok(second.includes('<shadcn/artifacts/charts/trend.hpp> — Display a compact trend.'));
  assert.ok(second.includes('inline std::string trend(std::string_view title = {}, int height = 80)'));
  for (const word of ['WASI', 'JSX', 'Canvas', 'Node', 'Edge', 'Sketch', 'Button', 'Accordion', 'Native Qt']) assert.ok(second.includes(word));
  assert.doesNotMatch(second, /PRIVATE|First live example|#pragma|return/);
  assert.ok(!second.includes(root));
  rmSync(join(root, addon));
  assert.ok(!('/' + addon in artifactLibrary()));
  assert.doesNotMatch(libraryGuide(), /trend\.hpp/);
});

test('only safe regular library files under the configured installation are read', t => {
  const {base, root, put} = fixture(t);
  put('include/shadcn/artifacts/.hidden.hpp', '// PRIVATE');
  put('include/shadcn/artifacts/bad name.hpp', '// PRIVATE');
  put('include/shadcn/artifacts/huge.hpp', 'x'.repeat(600 * 1024));
  if (process.platform !== 'win32') {
    put('elsewhere/linked.hpp', '// PRIVATE');
    symlinkSync(join(root, 'elsewhere'), join(root, 'include/shadcn/artifacts/linked'));
    symlinkSync(join(root, 'elsewhere/linked.hpp'), join(root, 'include/shadcn/artifacts/link.hpp'));
  }
  assert.deepEqual(artifactLibrary(), base);
  assert.doesNotMatch(libraryGuide(), /PRIVATE|huge\.hpp|linked|link\.hpp/);
  process.env.WERK_SHADCN_ROOT = '.';
  assert.throws(artifactLibrary, /absolute/);
  assert.throws(libraryGuide, /absolute/);
});
