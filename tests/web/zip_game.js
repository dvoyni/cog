// An example linked from the web zip with its README's line by tests/build/zip_links.sh, outside cog's build
// (architecture.md, Testing), which runs this on it: served from its folder, beside the zip's cog.js, on the smoke
// run's page, in Chromium launched as runner.js launches it, until it has drawn 60 frames, or until its engine has
// stopped, its canvas gone; it must log no error.
//
//   node zip_game.js <game.wasm>
//
// Exits 1 if it fails.

"use strict";

const fs = require("node:fs");
const path = require("node:path");
const { launchChromium, serve } = require("./runner.js");

async function main() {
  const wasm = process.argv[2];
  if (!wasm || path.basename(wasm) !== "game.wasm") {
    console.error("usage: node zip_game.js <game.wasm>");
    return 2;
  }
  const folder = path.dirname(path.resolve(wasm));
  fs.copyFileSync(path.join(__dirname, "index.html"), path.join(folder, "index.html"));
  const launching = launchChromium("the zip's game");
  if (!launching) return 1;
  const [server, browser] = await Promise.all([serve(folder), launching]);
  try {
    const page = await browser.newPage();
    await page.addInitScript(() => {
      window.framesDrawn = 0;
      const getCurrentTexture = GPUCanvasContext.prototype.getCurrentTexture;
      GPUCanvasContext.prototype.getCurrentTexture = function () {
        framesDrawn++;
        return getCurrentTexture.call(this);
      };
    });
    const errors = [];
    page.on("console", (message) => {
      console.log(message.text());
      if (message.type() === "error") errors.push(message.text());
    });
    page.on("pageerror", (error) => errors.push(String(error)));
    await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
    await page.evaluate(() => window.gameStarted);
    await page.waitForFunction(() => framesDrawn >= 60 || !document.querySelector("canvas"), null,
      { timeout: 0, polling: "raf" });
    const drawn = await page.evaluate(() => framesDrawn);
    if (drawn < 60) errors.push(`${drawn} frames drawn before the engine stopped`);
    for (const error of errors) console.error(`the zip's game: ${error}`);
    return errors.length ? 1 : 0;
  } finally {
    server.close();
    await browser.close();
  }
}

main().then((code) => process.exit(code));
