// Run with Playwright installed and a static gallery server on localhost.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const base = process.argv[2] || "http://127.0.0.1:8791/";
(async () => {
  const browser = await chromium.launch({ channel: process.env.CHROME_CHANNEL || "chrome" });
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on("pageerror", (error) => errors.push(error.message));
    // Keep test prompts off real bridges, even if the server also hosts agents.
    await page.route("**/api/**", route => {
      if (route.request().method() !== "GET") errors.push("Unexpected agent request");
      return route.fulfill({ status: 404, json: {} });
    });
    await page.goto(base);
    await page.waitForSelector(".grid a");
    const urls = await page.locator(".grid a").evaluateAll((links) => links.map((link) => link.href));
    assert.equal(new Set(urls).size, urls.length);
    assert.ok(urls.length > 150);
    await page.setViewportSize({ width: 390, height: 844 });
    assert.equal(await page.evaluate(() => document.body.scrollWidth), 390);
    await page.fill("#search", "calendar");
    await page.locator(".grid a").click();
    const ready = (slug) => page.waitForSelector(`#gallery[data-page="${slug}"]`, { timeout: 5000 });
    await ready("component-calendar");
    assert.equal(await page.locator("#page-picker").inputValue(), "#components");
    await page.selectOption("#page-picker", "#workflow");
    await ready("workflow");
    await page.goBack();
    await ready("component-calendar");
    assert.equal(await page.locator("#page-picker").inputValue(), "#components");
    await page.click("nav a");
    await page.getByRole("button", { name: "Werk" }).click();
    assert.ok((await page.locator(".grid a").count()) >= 29);
    await page.setViewportSize({ width: 1360, height: 900 });
    await page.goto(base + "#workflow");
    await ready("workflow");
    await page.waitForSelector("#status", { state: "hidden" });
    await page.click('.categories a[href="#themes"]');
    await ready("themes");
    assert.equal(await page.locator(".categories [aria-current]").textContent(), "Themes & Core");
    for (const url of urls) {
      const slug = new URL(url).hash.slice(1);
      await page.evaluate((id) => {
        location.hash = id;
      }, slug);
      await ready(slug);
      assert.equal(await page.locator(".categories [aria-current]").count(), 1);
      assert.ok((await page.title()).includes("chadcn"));
      await page.evaluate(() => new Promise((resolve) => requestAnimationFrame(() => resolve())));
    }
    // The Qt controls are painted on a canvas. Pin the logical viewport for these clicks.
    await page.setViewportSize({ width: 1360, height: 980 });
    await page.goto(base + "gallery.html?preview-test#studio");
    await ready("studio");
    await page.waitForSelector("#status", { state: "hidden" });
    await page.waitForFunction(() => document.querySelector("#gallery").offsetHeight > 800);
    const output = page.locator('iframe[title="Program output"]');
    const program = page.frameLocator('iframe[title="Program output"]');
    // Allow the Qt layout to settle after the offline agent list arrives.
    await page.waitForFunction(() => performance.getEntriesByType("resource").filter(
      entry => entry.name.endsWith("/api/agents")).length >= 2);
    await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve()))));
    await page.mouse.click(635, 430); // Compile and run the SVG palette
    await program.locator("svg rect").first().waitFor({ state: "visible", timeout: 10000 });
    assert.ok(await output.evaluate((frame) => {
      const r = frame.getBoundingClientRect();
      return r.left > innerWidth / 2 && r.bottom <= innerHeight &&
        document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2) === frame;
    }), "The generated document must be above Qt and inside the result pane");
    await page.mouse.click(536, 430); // Example program menu
    await output.waitFor({ state: "hidden" });
    await page.mouse.click(332, 535); // Sandbox terminal
    await output.waitFor({ state: "detached" });
    await page.mouse.click(635, 430);
    const input = program.locator("#input");
    await input.click({ timeout: 10000 });
    await input.fill("echo preview-ready");
    await input.press("Enter");
    await program.getByText("preview-ready", { exact: true }).first().waitFor({ timeout: 5000 });
    await page.mouse.click(534, 350);
    await page.keyboard.type("Make a blue counter button");
    await page.mouse.click(1202, 350);
    const counter = program.getByRole("button", { name: "0", exact: true });
    await counter.click({ timeout: 10000 });
    await program.getByRole("button", { name: "1", exact: true }).waitFor({ timeout: 3000 });
    await page.click('.categories a[href="#workflow"]');
    await output.waitFor({ state: "hidden" });
    assert.deepEqual(errors, []);
    console.log(`Verified search, mobile width, legacy links and ${urls.length} gallery routes`);
  } finally {
    await browser.close();
  }
})();
