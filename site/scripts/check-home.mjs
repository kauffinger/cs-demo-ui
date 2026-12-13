// Run after astro build and preview. Set CHROMIUM to use a system browser.
import { createHash } from "node:crypto";
import assert from "node:assert/strict";
import { chromium } from "playwright";

const home = process.argv[2] ?? "http://localhost:4321/";
const api = "https://api.github.com/repos/kauffinger/cs-demo-ui/releases/latest";
const releases = "https://github.com/kauffinger/cs-demo-ui/releases";
const zipName = "cs-demo-ui-windows-x64.zip";
const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
try {
  for (const javaScriptEnabled of [true, false]) {
    const page = await browser.newPage({ javaScriptEnabled, reducedMotion: javaScriptEnabled ? "no-preference" : "reduce" });
    if (javaScriptEnabled) {
      await page.clock.install();
      await page.clock.pauseAt(new Date(Date.now() + 3000));
    }
    await page.route(api, route => route.fulfill({ json: {
      tag_name: "v2.0.0", assets: [{ name: zipName }, { name: "SHA256SUMS.txt" }],
    }}));
    await page.goto(home);
    await page.evaluate(() => document.fonts.ready);
    const start = page.locator(".hm-launch a");
    const panel = page.locator("#cope");
    const download = page.locator("#download-zip");
    const sums = page.locator("#download-sums");
    const actions = page.locator(".hm-launch a, .hm-ways a");
    assert.deepEqual(await actions.evaluateAll(links => links.map(a => a.getAttribute("href"))), [
      "#cope", "https://steamcommunity.com/sharedfiles/filedetails/?id=3854129104",
    ]);
    assert.equal(await page.locator('a[href^="/report"]').count(), 0);
    assert.equal((await page.request.get(new URL("/report/", home).href)).status(), 404);
    assert.equal(await page.locator(".arena p").textContent(), "Practice LIVE with the COPE workshop map.");
    for (const width of [320, 390, 768, 1366]) {
      await page.setViewportSize({ width, height: 800 });
      const positions = await actions.evaluateAll(links => links.map(a => a.getBoundingClientRect()));
      const [app, map] = positions;
      assert(app.bottom <= map.top, `Action order at ${width}px`);
      assert(positions.every(r => r.width > 0 && r.left >= 0 && r.right <= width));
    }
    assert.equal(await page.locator('a[href="/play/"]').count(), 0);
    assert.equal(await panel.isVisible(), false);
    await start.press("Enter");
    await panel.waitFor({ state: "visible" });
    if (javaScriptEnabled) await download.waitFor({ state: "visible" });
    await page.evaluate(() => window.scrollTo(0, 0));
    assert.equal(await page.locator(".pg-bar").evaluate(bar => bar.getBoundingClientRect().top), 0,
      "Scrolling back to the top after opening Download COPE should reveal the whole navigation bar");
    const before = await panel.innerText();
    assert.equal(await panel.locator(".hm-confirm b a").getAttribute("href"), releases + "/latest");
    for (const warning of [
      "code-signed", "Run anyway", "VAC is off", "no guarantee against a ban",
      "a separate PC you own and a different Steam account", "Never download it anywhere else",
    ]) {
      assert(before.includes(warning));
      if (javaScriptEnabled) assert(before.indexOf(warning) < before.indexOf(await download.innerText()));
    }
    assert.equal(await download.getAttribute("href"), null);
    const verify = panel.getByText("Optional · Check the ZIP before extracting it");
    assert(await verify.isVisible());
    assert(before.includes("Extract All") && before.includes("cs-demo-ui.exe"));
    assert.equal(await sums.isVisible(), false);
    assert.equal(await page.locator("#zip-check").isVisible(), false);
    if (javaScriptEnabled) {
      await page.locator("#download-sums[href]").waitFor({ state: "attached" });
      await page.clock.runFor(9999);
      assert.equal(await download.getAttribute("href"), null);
      assert.equal(await download.getAttribute("aria-disabled"), "true");
      await page.clock.runFor(1);
      const base = releases + "/download/v2.0.0/";
      assert.equal(await download.getAttribute("href"), base + zipName);
      assert.equal(await sums.getAttribute("href"), base + "SHA256SUMS.txt");
      assert.equal(await download.innerText(), "I understand, download anyway");
      await page.route(base + zipName, route => route.fulfill({
        headers: { "Content-Disposition": "attachment; filename=" + zipName },
        contentType: "application/zip", body: Buffer.from("504b0506" + "00".repeat(18), "hex"),
      }));
      const [file] = await Promise.all([page.waitForEvent("download"), download.press("Enter")]);
      assert.equal(file.url(), base + zipName);
      assert.equal(page.url(), home + "#cope");
    }
    await verify.press("Enter");
    assert(await sums.isVisible());
    assert.equal(await page.locator("#zip-check").isVisible(), javaScriptEnabled);
    if (javaScriptEnabled) await checkZip(page);
    await panel.getByText("Check manually with PowerShell").press("Enter");
    await panel.getByText("Optional · Ask AI to explain the code").press("Enter");
    assert.match(await page.locator("#checksum").innerText(), /Get-FileHash.*cs-demo-ui-windows-x64.zip/);
    assert.equal(await page.locator("[data-copy=checksum]").isVisible(), javaScriptEnabled);
    for (const width of [320, 390, 768, 1366]) {
      await page.setViewportSize({ width, height: 800 });
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), String(width));
    }
    await page.locator('.hm-heading a').press("Enter");
    await panel.waitFor({state:"hidden"});
    if (javaScriptEnabled) {
      await page.locator('#download-zip:not([href])').waitFor({ state: "attached" });
      await page.route(api, route => route.fulfill({ status: 404, json: {} }));
    }
    await page.goto(home + "#safe");
    await panel.waitFor({ state: "visible" });
    if (javaScriptEnabled) {
      await page.locator('#private-release').waitFor();
      assert.equal(await download.getAttribute("href"), null);
      await page.clock.runFor(10000);
      assert.equal(await download.getAttribute("href"), releases + "/download/v1.14.1/cs-demo-ui-1.14.1-windows-x64.zip");
    }
    console.log("Homepage passed, JavaScript enabled:", javaScriptEnabled);
    await page.close();
  }
} finally {
  await browser.close();
}

async function checkZip(page) {
  const requests = [];
  page.on("request", request => requests.push(request.url()));
  const zip = page.locator("#archive");
  const sums = page.locator("#sums");
  const output = page.locator("#zip-check output");
  const file = (name, buffer) => ({ name, buffer, mimeType: "application/octet-stream" });
  const archive = Buffer.from("504b0506" + "00".repeat(18), "hex"); // Empty ZIP
  const hash = createHash("sha256").update(archive).digest("hex").toUpperCase();
  const entry = hash + "  cs-demo-ui-windows-x64.zip\r\n";
  const manifest = text => sums.setInputFiles(file("SHA256SUMS.txt", Buffer.from(text)));
  const expectState = async state => {
    await page.locator('#zip-check output[data-state="' + state + '"]').waitFor({ timeout: 3000 });
  };

  await zip.setInputFiles(file("cs-demo-ui-windows-x64 (1).zip", archive));
  await manifest(hash + "  symbols.zip\r\n" + entry);
  await expectState("match");
  const altered = Buffer.from(archive);
  altered[5] ^= 1;
  await zip.setInputFiles(file("changed.zip", altered));
  await expectState("error");
  assert.match(await output.innerText(), /No match/);
  await zip.setInputFiles(file("original.zip", archive));
  await expectState("match");
  for (const invalid of [entry + entry, entry.slice(1), hash + "  symbols.zip"]) {
    await manifest(invalid);
    await expectState("error");
    assert.match(await output.innerText(), /unique checksum/);
  }
  await manifest(entry);
  await expectState("match");
  await manifest(entry.replace("-windows", "-1.14.1-windows"));
  await expectState("match");
  await sums.setInputFiles([]);
  assert.equal(await output.getAttribute("data-state"), "");
  assert.deepEqual(requests, []);
}
