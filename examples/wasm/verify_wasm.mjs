import fs from "node:fs";
import assert from "node:assert/strict";
import { runWasiModule } from "./wasi.js";

const wasmPath = new URL("./dist/shadcn_demo.wasm", import.meta.url);
const bytes = fs.readFileSync(wasmPath);
const mod = await WebAssembly.compile(bytes);

// 1. Themes
const themesRes = await runWasiModule(mod, ["--themes"]);
assert.equal(themesRes.exitCode, 0, themesRes.stderr);
const themesData = JSON.parse(themesRes.stdout);
assert.equal(themesData.compiler, "ftlc-wasm32-wasi");
assert.equal(themesData.themes.length, 24);
assert.ok(themesData.themes.find((t) => t.name === "violet").light.colors.primary !== themesData.themes.find((t) => t.name === "neutral").light.colors.primary);

// 2. Easing
const easingRes = await runWasiModule(mod, ["--easing", "0.4", "0", "0.2", "1", "16"]);
assert.equal(easingRes.exitCode, 0, easingRes.stderr);
const easingData = JSON.parse(easingRes.stdout);
assert.equal(easingData.samples.length, 17);
assert.equal(easingData.samples[0].y, 0);
assert.equal(easingData.samples[16].y, 1);

// 3. Chat
const initRes = await runWasiModule(mod, ["--chat", "init"]);
assert.equal(initRes.exitCode, 0, initRes.stderr);
const initData = JSON.parse(initRes.stdout);
assert.equal(initData.messages.length, 2);
assert.equal(initData.usage.percent, 8);

const approveRes = await runWasiModule(mod, ["--chat", "approve"]);
const approveData = JSON.parse(approveRes.stdout);
const toolPart = approveData.messages[1].parts.find((p) => p.kind === "tool");
assert.equal(toolPart.toolState, "output-available");

const sendRes = await runWasiModule(mod, ["--chat", "send", "Hello WASM"]);
const sendData = JSON.parse(sendRes.stdout);
assert.equal(sendData.messages.length, 4);

// The WASI catalog points at the Qt WebAssembly app, not JavaScript widget copies.
const werk = async query => {
  const res = await runWasiModule(mod, ["--werk", query]);
  assert.equal(res.exitCode, 0, res.stderr);
  return JSON.parse(res.stdout);
};
const previews = await werk("");
const sources = JSON.parse(fs.readFileSync(new URL("./dist/sources.json", import.meta.url), "utf8"));
const controls = previews.flatMap(preview => preview.controls.split(" "));
assert.equal(new Set(previews.map(page => page.id)).size, 29);
assert.equal(controls.length, 113);
assert.equal(new Set(controls).size, controls.length);
for (const name of new Set(previews.map(page => page.module))) {
  assert.ok(sources[`werk-${name}`]?.code.includes(`shadcn/werk_${name}.hpp`), name);
}
const qtGallery = fs.readFileSync(new URL("./dist/qt/shadcn_gallery.wasm", import.meta.url));
assert.ok(WebAssembly.validate(qtGallery), "Build the Qt gallery with bash tools/build-qt-wasm.sh");
for (const method of ["navigate", "setReducedMotion", "receive"]) {
  assert.ok(qtGallery.includes(method), `Missing gallery host binding: ${method}`);
}
for (const { id } of previews) assert.ok(qtGallery.includes(id), `Missing Qt demo: ${id}`);
assert.deepEqual((await werk("diff viewer")).map(page => page.id), ["werk-diff"]);
assert.deepEqual((await werk("MentionPicker")).map(page => page.id), ["werk-composer"]);
assert.deepEqual(await werk("no such control"), []);

// 4. The compiler, running as WebAssembly, builds a program that uses shadcn::core
const compiler = await WebAssembly.compile(fs.readFileSync(new URL("./dist/ftlc.wasm", import.meta.url)));
const library = JSON.parse(fs.readFileSync(new URL("./dist/library.json", import.meta.url), "utf8"));
const compile = (source) =>
  runWasiModule(
    compiler,
    ["-std=c++23", "-O1", "-Wall", "-I", "/include", "/main.cpp", ...Object.keys(library).filter((p) => p.endsWith(".cpp")), "-o", "/main.wasm"],
    { name: "ftlc", files: { ...library, "/main.cpp": source } },
  );
const good = await compile(`#include <print>
#include <shadcn/core.hpp>
int main() {
  auto theme = shadcn::Theme::preset(shadcn::ThemePreset::Violet, shadcn::ColorMode::Dark);
  std::print("radius {}", theme.radius());
}`);
assert.equal(good.exitCode, 0, good.stderr);
assert.equal(good.stderr, "");
const program = await runWasiModule(await WebAssembly.compile(good.file("/main.wasm")));
assert.equal(program.stdout, "radius 10");
const bad = await compile("int main() { return missing; }");
assert.notEqual(bad.exitCode, 0);
assert.match(bad.stderr.replace(/\x1b\[[\d;]*m/g, ""), /main\.cpp:1:21: error: use of undeclared identifier 'missing'/);
assert.equal(bad.file("/main.wasm"), undefined);

console.log(
  `WASM VERIFY OK: ${(bytes.length / 1024).toFixed(1)} KB | ` +
  `themes=${themesData.themes.length} (${themesRes.durationMs.toFixed(1)}ms) | ` +
  `easing=${easingData.samples.length} pts | chat approve+send OK | Werk=${controls.length} controls | compiler ${good.durationMs.toFixed(0)}ms`
);
