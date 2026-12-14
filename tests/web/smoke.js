// The web's smoke run (architecture.md, Testing): the games beside this script, built for wasm32 by `zig build
// test-web` into folders of their own with cog.js and index.html, each served from localhost and run in Playwright's
// Chromium, headless and muted. Time is Playwright's clock, paused before each page loads and run forward by the test,
// so the frames from requestAnimationFrame, every 16 ms on it, and performance.now() repeat exactly.
//
//   node smoke.js <folder of the games' folders>
//
// Playwright comes from where node finds it: NODE_PATH names its node_modules, and PLAYWRIGHT_BROWSERS_PATH its
// browsers. Exits 1 if a check fails.

"use strict";

const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
const { chromium } = require("playwright");

const contentTypes = { ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm" };

// Serves /<serving>/<game>/<file> from the folder, <serving> being "wasm", which sends game.wasm as application/wasm,
// or "octet", which sends it as application/octet-stream.
function serve(folder) {
  const server = http.createServer((request, response) => {
    const [, serving, game, file] = new URL(request.url, "http://localhost").pathname.split("/");
    const filePath = path.join(folder, game ?? "", file ?? "");
    if (!["wasm", "octet"].includes(serving) || !game || !file || !fs.existsSync(filePath)) {
      response.writeHead(404).end();
      return;
    }
    let type = contentTypes[path.extname(file)] ?? "application/octet-stream";
    if (serving === "octet" && type === "application/wasm") type = "application/octet-stream";
    response.writeHead(200, { "Content-Type": type }).end(fs.readFileSync(filePath));
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// A page of game's, loaded with the clock paused and main run, and what it wrote to the console from the start:
// each message's type and text, and every error the page itself threw.
async function load(browser, origin, game, { serving = "wasm", withoutWebGpu = false } = {}) {
  const context = await browser.newContext();
  if (withoutWebGpu) await context.addInitScript(() => delete Navigator.prototype.gpu);
  const page = await context.newPage();
  const messages = [];
  page.on("console", (message) => messages.push({ type: message.type(), text: message.text() }));
  page.on("pageerror", (error) => messages.push({ type: "pageerror", text: String(error) }));
  await page.clock.install({ time: 1_000_000 });
  await page.clock.pauseAt(1_001_000);
  await page.goto(`${origin}/${serving}/${game}/index.html`);
  await page.evaluate(() => window.gameStarted);
  return { context, page, messages };
}

const texts = (messages, type) => messages.filter((m) => !type || m.type === type).map((m) => m.text);
const updateLines = (messages) => texts(messages).filter((text) => text.startsWith("INFO: update "));
const versionPattern = /^INFO: cog \d+\.\d+\.\d+$/;

function check(failures, condition, what) {
  if (!condition) failures.push(what);
}

function checkNoErrors(failures, messages) {
  const errors = messages.filter((m) => m.type === "error" || m.type === "pageerror");
  check(failures, errors.length === 0, `no errors, but: ${errors.map((m) => m.text).join(" | ")}`);
}

const scenarios = {
  // main once, the version logged, and the default rate's 60 updates a second, cog_get_time never decreasing.
  async "updates at 60 a second"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "updates");
    check(failures, texts(messages).filter((t) => t === "INFO: main").length === 1, "main logged once");
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    await page.clock.runFor(1000);
    const first = updateLines(messages).length;
    await page.clock.runFor(1000);
    const updates = updateLines(messages);
    // Updates fall due at 0, 1/60 s, ... from the loop's start: 60 by the last frame of the first second, 16 ms on.
    check(failures, first === 60, `60 updates in the first second, not ${first}`);
    check(failures, updates.length === 120, `120 updates in two seconds, not ${updates.length}`);
    const times = updates.map((line) => Number(line.split(" ")[3]));
    check(failures, times.every((time, i) => i === 0 || time >= times[i - 1]), "cog_get_time never decreases");
    check(failures, times.at(-1) - times[0] > 1.9, `cog_get_time advances with the clock: ${times[0]} to ${times.at(-1)}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "updates at 30 a second after cog_set_update_rate(30)"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "rate");
    check(failures, texts(messages).includes("INFO: main 0 argv ended"), "main(int, char **) run with no arguments");
    await page.clock.runFor(2000);
    const updates = updateLines(messages).length;
    check(failures, updates === 60, `60 updates in two seconds, not ${updates}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // TRACE and DEBUG through console.debug, INFO console.info, WARN console.warn, ERROR console.error; below the
  // minimum, nothing. The second pass reads memory through a view taken again after it grew.
  async "cog_log reaches the console at every level"(browser, origin, failures) {
    const { context, messages } = await load(browser, origin, "logs");
    const got = messages.map((m) => `${m.type} ${m.text}`);
    const expected = [
      "debug TRACE: all 0", "debug DEBUG: all 1", "info INFO: all 2", "warning WARN: all 3", "error ERROR: all 4",
      "warning WARN: warn 3", "error ERROR: warn 4",
    ];
    check(failures, JSON.stringify(got) === JSON.stringify(expected), `the console got ${JSON.stringify(got)}`);
    await context.close();
  },

  async "no update after COG_LOG_FATAL"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "fatal");
    await page.clock.runFor(1000);
    const lines = texts(messages);
    const fatal = lines.indexOf("FATAL: fatal in update 3");
    check(failures, fatal >= 0, "the fatal message logged");
    check(failures, updateLines(messages).length === 3, `3 updates, not ${updateLines(messages).length}`);
    check(failures, lines.slice(fatal).every((text) => !text.startsWith("INFO: update ")), "no update after it");
    const errors = texts(messages, "error");
    check(failures, errors.length === 2 && /unreachable/.test(errors[1]), `the fatal line and the trap logged: ${errors}`);
    await context.close();
  },

  async "no update after cog_quit"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "quit");
    await page.clock.runFor(1000);
    check(failures, updateLines(messages).length === 3, `3 updates, not ${updateLines(messages).length}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "starts with game.wasm served as application/octet-stream"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "updates", { serving: "octet" });
    await page.clock.runFor(1000);
    check(failures, texts(messages).includes("INFO: main"), "main ran");
    check(failures, updateLines(messages).length === 60, `60 updates, not ${updateLines(messages).length}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "without WebGPU the window's setter fails the engine and the message shows"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "window", { withoutWebGpu: true });
    await page.clock.runFor(1000);
    const errors = messages.filter((m) => m.type === "error" || m.type === "pageerror").map((m) => m.text);
    check(failures, errors.length === 1 && errors[0].includes("WebGPU"), `one error naming WebGPU, not ${JSON.stringify(errors)}`);
    check(failures, updateLines(messages).length === 0, `no update, not ${updateLines(messages).length}`);
    const shown = await page.evaluate(() => ({ canvas: document.querySelector("canvas") !== null, text: document.body.innerText }));
    check(failures, !shown.canvas && shown.text.includes("WebGPU"), `the message in the canvas's place: ${JSON.stringify(shown)}`);
    await context.close();
  },

  // The example quits in its first update.
  async "the minimal example runs and quits"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "minimal");
    await page.clock.runFor(1000);
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    checkNoErrors(failures, messages);
    await context.close();
  },
};

async function main() {
  const folder = process.argv[2];
  if (!folder) {
    console.error("usage: node smoke.js <folder of the games' folders>");
    process.exit(2);
  }
  const server = await serve(folder);
  const origin = `http://127.0.0.1:${server.address().port}`;
  const browser = await chromium.launch({ headless: true, args: ["--mute-audio"] });
  let failed = 0;
  try {
    for (const [name, scenario] of Object.entries(scenarios)) {
      const failures = [];
      try {
        await scenario(browser, origin, failures);
      } catch (error) {
        failures.push(String(error.stack ?? error));
      }
      console.log(`${failures.length ? "FAIL" : "ok  "} ${name}`);
      for (const failure of failures) console.log(`     ${failure}`);
      if (failures.length) failed++;
    }
  } finally {
    await browser.close();
    server.close();
  }
  console.log(failed ? `${failed} failed` : "all passed");
  process.exit(failed ? 1 : 0);
}

main();
