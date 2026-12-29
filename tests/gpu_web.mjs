// SPDX-License-Identifier: MIT
// Run against a GPU-enabled Qt wasm_singlethread build. No service backend
// or writes to the gallery's distributable files are required.
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { existsSync } from 'node:fs';
import { mkdir, readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { basename, extname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const project = fileURLToPath(new URL('../', import.meta.url));
const engine = resolve(process.env.SHADCN_3CPP_DIR || join(project, '../3cpp'));
const { chromium } = createRequire(join(engine, 'package.json'))('playwright-core');
const web = join(project, 'examples/wasm');
const build = resolve(process.argv[2] || join(web, 'dist/qt'));
const output = process.env.SHADCN_GPU_CAPTURES;
if (output) await mkdir(output, {recursive: true});
const chrome = process.env.CHROME || ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
    '/usr/bin/google-chrome', '/usr/bin/chromium'].find(existsSync);
const types = {'.js': 'text/javascript', '.html': 'text/html', '.wasm': 'application/wasm', '.svg': 'image/svg+xml'};
assert(existsSync(join(build, 'shadcn_gallery.wasm')), 'Build the WebAssembly gallery first');
const server = createServer(async (request, response) => {
    const name = basename(request.url.split('?')[0]);
    if (name === 'favicon.ico') return response.writeHead(204).end();
    if (request.url === '/api/health') {
        // Agent Composer's own example server is deliberately offline.
        return response.writeHead(200, {'Content-Type': 'application/json'}).end('{"ok":false}');
    }
    if (!/^[a-zA-Z0-9_]+[.](js|html|wasm|svg)$/.test(name)) return response.writeHead(404).end();
    const root = ['index.html', 'app.js', 'services.js', 'acp.js', 'cpp.js'].includes(name) ? web : build;
    try {
        let bytes = await readFile(join(root, name));
        if (name === 'app.js') {
            // Supply the gallery's existing CLI flags for single-control and
            // reference runs. The real loader, rendering and widgets are unchanged.
            bytes = String(bytes).replace('const args = ["--page", route()];',
                'const args = window.testArgs || ["--page", route()];');
        }
        response.writeHead(200, {'Content-Type': types[extname(name)]}).end(bytes);
    } catch {
        response.writeHead(404).end();
    }
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
let browser;
const errors = [];
const base = 'http://127.0.0.1:' + server.address().port + '/index.html#';
async function load(scene, mode = 'gpu', dpr = 1) {
    const page = await browser.newPage({viewport: {width: 1120, height: 780}, deviceScaleFactor: dpr,
        reducedMotion: mode === 'live' ? 'no-preference' : 'reduce'});
    page.on('pageerror', e => errors.push(String(e)));
    page.on('response', r => { if (r.status() >= 400) console.warn(r.status(), r.url()); });
    page.on('console', m => {
        if (m.type() === 'error' || /validation error|uncaptured error/i.test(m.text())) errors.push(m.text());
    });
    await page.addInitScript(({scene, mode}) => {
        if (scene.startsWith('ai-')) window.testArgs = ['--component', scene];
        if (mode === 'painter') window.testArgs = [...(window.testArgs || ['--page', scene]), '--painter'];
        if (mode === 'missing') Object.defineProperty(navigator, 'gpu', {value: undefined});
        window.stats = {adapters: 0, draws: 0, instances: 0, reads: 0, submitted: 0, writes: 0};
        const wrap = (p, key, before) => {
            const original = p[key];
            p[key] = function(...args) { before(...args); return original.apply(this, args); };
        };
        if (navigator.gpu) {
            wrap(GPU.prototype, 'requestAdapter', () => ++stats.adapters);
            wrap(GPUCanvasContext.prototype, 'configure', config => { window.testDevice = config.device; });
            wrap(GPURenderPassEncoder.prototype, 'draw', (n, i) => { ++stats.draws; stats.instances += i || 1; });
            wrap(GPUQueue.prototype, 'submit', () => ++stats.submitted);
            wrap(GPUQueue.prototype, 'writeBuffer', () => ++stats.writes);
            wrap(GPUCommandEncoder.prototype, 'copyTextureToBuffer', () => ++stats.reads);
        }
        wrap(WebGL2RenderingContext.prototype, 'readPixels', () => ++stats.reads);
    }, {scene, mode});
    await page.goto(base + scene);
    await page.waitForSelector('#status[hidden]', {state: 'attached', timeout: 30000});
    if (mode !== 'missing' && mode !== 'painter') {
        await page.waitForFunction(() => stats.draws > 0, null, {timeout: 12000});
        await page.locator('canvas.shadcn-webgpu:visible').first().waitFor({timeout: 5000});
    }
    await settle(page);
    return page;
}
async function settle(page) {
    await page.evaluate(() => new Promise(r => requestAnimationFrame(() => requestAnimationFrame(() => r()))));
    await page.waitForTimeout(110);
}
const stats = page => page.evaluate(() => window.stats);
const photo = (page, name, clip) => page.screenshot({path: output && join(output, name + '.png'), clip});
async function difference(page, actual, expected) {
    // Compare browser screenshots off the rendering path, including the Qt foreground.
    return page.evaluate(async images => {
        const pixels = await Promise.all(images.map(async encoded => {
            const blob = new Blob([Uint8Array.from(atob(encoded), c => c.charCodeAt(0))], {type: 'image/png'});
            const image = await createImageBitmap(blob);
            const ctx = new OffscreenCanvas(image.width, image.height).getContext('2d');
            ctx.drawImage(image, 0, 0);
            return ctx.getImageData(0, 0, image.width, image.height).data;
        }));
        const [a, b] = pixels;
        if (a.length !== b.length) throw Error('Image sizes differ');
        let sum = 0;
        for (let i = 0; i < a.length; ++i) sum += Math.abs(a[i]-b[i]);
        return sum / (255 * a.length);
    }, [actual, expected].map(b => b.toString('base64')));
}
async function checkScene(scene) {
    const page = await load(scene);
    const layer = page.locator('canvas.shadcn-webgpu:visible').first();
    const bounds = await layer.boundingBox();
    const clip = {x: Math.max(0, bounds.x), y: Math.max(0, bounds.y),
        width: Math.min(1120, bounds.x + bounds.width) - Math.max(0, bounds.x),
        height: Math.min(780, bounds.y + bounds.height) - Math.max(0, bounds.y)};
    const accelerated = await photo(page, scene + '-webgpu', clip);
    const sample = await stats(page);
    assert.equal(sample.reads, 0);
    assert.equal(sample.adapters, 1);
    if (scene === 'motion-effects') {
        await page.waitForTimeout(250);
        assert.equal((await stats(page)).draws, sample.draws, 'Reduced motion must settle');
    }
    if (scene === 'ai-canvas' || scene === 'agent-composer') assert(sample.instances > 10);
    const cpu = await load(scene, 'painter');
    assert.equal((await stats(cpu)).adapters, 0);
    const reference = await photo(cpu, scene + '-painter', clip);
    const mae = await difference(page, accelerated, reference);
    console.log(scene, sample, {mae});
    assert(mae < 0.012, 'GPU/CPU crop mismatch for ' + scene);
    await cpu.close();
    if (scene === 'motion-effects') {
        // No event or timer is pending on a reduced-motion page.
        await page.evaluate(() => window.testDevice.destroy());
        await layer.waitFor({state: 'hidden', timeout: 5000});
        await settle(page);
        const lost = await photo(page, 'device-lost', clip);
        assert(await difference(page, lost, reference) < .001, 'Device loss did not restore Qt painting');
        const missing = await load(scene, 'missing');
        assert.equal((await stats(missing)).draws, 0);
        assert(await difference(page, await photo(missing, 'unavailable', clip), reference) < .001);
        await missing.close();
    }
    await page.close();
}
async function interact() {
    const page = await load('motion-effects', 'live', 2);
    const canvas = page.locator('canvas.shadcn-webgpu:visible').first();
    const box = await canvas.boundingBox();
    assert.equal(await canvas.evaluate(c => c.width), box.width * 2);
    const click = async offset => {
        await page.mouse.click(box.x + box.width / 2 + offset, box.y + box.height - 28);
        await settle(page);
    };
    const before = await stats(page);
    await page.waitForFunction(n => stats.draws > n + 3, before.draws);
    await click(69); // Pause
    // Button color and focus transitions can invalidate the backing store
    // briefly after a click even if the timeline itself has stopped.
    await page.waitForTimeout(460);
    await photo(page, 'paused', box);
    const paused = await stats(page);
    await page.waitForTimeout(240);
    assert.equal((await stats(page)).draws, paused.draws, 'Pause did not stop animation');
    await click(-62); // Beams
    const beams = await photo(page, 'beams', box);
    await click(5); // Glass
    const glass = await photo(page, 'glass', box);
    const sample = await stats(page);
    assert(sample.draws > sample.submitted, 'Glass must record a second pass');
    assert(await difference(page, glass, beams) > .006);
    const option = async (x, y, name) => {
        await page.mouse.click(box.x + x, box.y + box.height + y);
        await settle(page);
        return photo(page, name, box);
    };
    // Compare the paused shader output only. A changing label or switch
    // outside the canvas cannot satisfy any of these assertions.
    const grid = await option(499, 31, 'glass-grid');
    assert(await difference(page, grid, glass) > .002, 'Grid should reveal the lens');
    const clear = await option(554, 31, 'glass-clear');
    assert(await difference(page, grid, clear) > .001, 'Clear preset did not change glass');
    const straight = await option(257, 90, 'glass-low-refraction');
    assert(await difference(page, clear, straight) > .0001, 'Refraction slider did not bend the grid');
    const blurred = await option(189, 90, 'glass-blurred');
    assert(await difference(page, straight, blurred) > .0001, 'Blur slider did not change glass');
    const frosted = await option(620, 31, 'glass-frosted');
    assert(await difference(page, frosted, clear) > .001, 'Frosted preset did not change glass');
    const reset = await option(688, 31, 'glass-reset');
    assert(await difference(page, glass, reset) < .001, 'Reset should restore the original lens');
    const resumed = await stats(page);
    await click(69); // Play
    await page.waitForFunction(n => stats.draws > n + 5, resumed.draws);
    await page.mouse.click(1050, 28);
    await page.waitForFunction(() => document.body.dataset.mode === 'dark');
    await settle(page);
    await photo(page, 'glass-dark', box);
    await page.setViewportSize({width: 648, height: 600});
    await page.waitForFunction(w => document.querySelector('#gallery > div').shadowRoot
        .querySelector('canvas.shadcn-webgpu').width < w, box.width * 2);
    await page.evaluate(() => { location.hash = 'agent-composer'; });
    await page.waitForFunction(() => document.querySelector('#gallery').dataset.page === 'agent-composer');
    await settle(page);
    assert.equal(await page.locator('canvas.shadcn-webgpu:visible').count(), 1);
    const end = await stats(page);
    assert.equal(end.adapters, 1);
    assert.equal(end.reads, 0);
    console.log('Interactive, high DPI, resize, navigation', end);
    await page.close();
}
try {
    browser = await chromium.launch({executablePath: chrome, headless: true,
        args: ['--enable-gpu', '--enable-unsafe-webgpu', '--disable-renderer-backgrounding']});
    for (const scene of ['motion-effects', 'ai-persona', 'ai-canvas', 'agent-composer']) await checkScene(scene);
    await interact();
    assert.deepEqual(errors, []);
    console.log('WebGPU gallery passed');
} finally {
    await browser?.close();
    server.close();
    if (errors.length) console.error(errors);
}
