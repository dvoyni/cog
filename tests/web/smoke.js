// The web's smoke run (architecture.md, Testing): the games beside this script, built for wasm32 by `zig build
// test-web` into folders of their own with cog.js and index.html, each served from localhost and run in Playwright's
// Chromium, headless and muted. Time is Playwright's clock, paused before each page loads and run forward by the test,
// so performance.now() repeats exactly, and the frames from requestAnimationFrame come every 16 ms on it. Where they
// fall in its grid of 16 ms depends on the real time between the clock's install and its pause, which it replays into
// the page in whole milliseconds, so a check that counts updates runs the clock to a time whose last 16 ms holds no
// update's slot: the last frame, somewhere in those 16 ms, then sees the same updates due wherever the grid falls. It
// is a whole millisecond, since Playwright runs its clock to the next whole one. A game that needs a GPU
// device runs in a second Chromium, launched as runner.js launches it for the test programs, where it has one. Then the
// test programs in programs/, built into program-<name> folders with the harness's page, run through runner.js, as
// `zig build test` runs each module's on the web, to check what the runner makes of their outcomes. Last, the bundles
// `cogtool bundle web` made in bundle-<name> folders, of the minimal example and the window game, with cogtool's
// fixture folder as their files, each served and run as a static host serves it. Then each example named after the
// folder, in a folder of its own with the files it ships, runs 60 frames in the browser that has a device, logging no
// error. The release game's music plays there past its loop's end, rendered as the test tells. Pop, the example in Zig,
// runs there too, in the folder cog.addGame makes, clicked and reloaded, and in the
// bundle cog.addBundle makes, until its files are loaded. A scenario that has not ended after scenarioTimeout seconds of
// real time fails, named with the last lines its page wrote, and ends the run, as runner.js's test timeout does for a
// test.
//
//   node smoke.js <folder of the games' and programs' folders> <example>...
//
// Playwright comes from where node finds it: NODE_PATH names its node_modules, and PLAYWRIGHT_BROWSERS_PATH its
// browsers. Exits 1 if a check fails.

"use strict";

const { spawn } = require("node:child_process");
const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
const { chromium } = require("playwright");
const { launchChromium } = require("./runner.js");
const networkServer = require("../network/server.js");

const contentTypes = {
  ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png", ".txt": "text/plain",
};

// Serves /<serving>/<game>/<file> from the folder, <file> being a path under the game's folder, <serving> being
// "wasm", which sends game.wasm as application/wasm, or "octet", which sends it as application/octet-stream.
function serve(folder) {
  const server = http.createServer((request, response) => {
    const [, serving, game, ...file] = new URL(request.url, "http://localhost").pathname.split("/").map(decodeURIComponent);
    const gameFolder = path.join(folder, game ?? "");
    const filePath = path.join(gameFolder, ...file);
    if (!["wasm", "octet"].includes(serving) || !game || !filePath.startsWith(gameFolder + path.sep) ||
      !fs.existsSync(filePath) || !fs.statSync(filePath).isFile()) {
      response.writeHead(404).end();
      return;
    }
    let type = contentTypes[path.extname(filePath)] ?? "application/octet-stream";
    if (serving === "octet" && type === "application/wasm") type = "application/octet-stream";
    // Its length too, as a static host sends it: the read-only disk's stat is a HEAD request whose Content-Length is
    // the size (architecture.md, Files), and Node sends none for a header written before the body is given.
    const body = fs.readFileSync(filePath);
    response.writeHead(200, { "Content-Type": type, "Content-Length": body.length }).end(body);
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// The times a check runs the clock to, from the loop's start, as the page loads: each one's last 16 ms holds no slot of
// its rate, 1/60 s or 1/30 s, so the updates due by its last frame are those due by it. Each is a whole millisecond,
// since Playwright runs its clock to the next whole one, which past 1016 would reach the slot at 1016.67. 1016 ms at
// 60 a second takes slots 0 to 60, past 1000 ms and short of 1016.67; 2016 ms slots 0 to 120; and 2025 ms at 30 a
// second slots 0 to 60, past 2000 ms and short of 2033.33.
const past1sAt60 = 1016, past2sAt60 = 2016, past2sAt30 = 2025;

// The seconds of real time a scenario may take before it fails as hanging, as runner.js's test timeout.
const scenarioTimeout = 120;

// What the page load last loaded wrote, for a scenario that hangs to be named with.
let lastPageMessages = [];

// Runs Pop's page, act before each frame's time, until Pop logs text or an error.
async function runUntilPopLogs(page, messages, text, act = async () => {}) {
  while (!texts(messages).includes(`INFO: ${text}`) && !getExampleErrors(messages).length) {
    await act();
    await page.clock.runFor(16);
  }
}

// A page of game's, loaded with the clock paused and main run, and what it wrote to the console from the start:
// each message's type and text, and every error the page itself threw. withoutWebGpu takes navigator.gpu away,
// withoutAdapter has its requestAdapter answer null, and withoutCanvasContext has the canvas give no WebGPU context.
// watchDevices counts the page's adapter requests in adapterRequests, keeps the devices the browser gives in devices,
// logging "device" to the console as each is given, counts the devices destroyed in destroys, logging "destroy" as
// each is, and counts the frames drawn, the canvas's textures taken, in framesDrawn; withoutSecondAdapter, with it,
// has every adapter request after the first answer null. webSocketServer, a host and a port, takes the place of
// game.example in a WebSocket's address, and logs "a WebSocket's message" to the console as each comes. audioFrames has
// the mix rendered as the test tells, that many frames of it (replaceAudioContext). A bundle's page, which sets no
// gameStarted, has run main once cog's start line, its version, has reached the console.
async function load(browser, origin, game,
  { serving = "wasm", withoutWebGpu = false, withoutAdapter = false, withoutCanvasContext = false, bundled = false,
    watchDevices = false, withoutSecondAdapter = false, webSocketServer = null, audioFrames = 0 } = {}) {
  const context = await browser.newContext();
  if (withoutWebGpu) await context.addInitScript(() => delete Navigator.prototype.gpu);
  if (withoutAdapter) await context.addInitScript(() => (GPU.prototype.requestAdapter = async () => null));
  if (webSocketServer) {
    await context.addInitScript((server) => {
      window.WebSocket = class extends WebSocket {
        constructor(url) {
          super(url.replace("game.example", server));
          this.addEventListener("message", () => console.log("a WebSocket's message"));
        }
      };
    }, webSocketServer);
  }
  if (audioFrames) await context.addInitScript(replaceAudioContext, audioFrames);
  if (watchDevices) {
    await context.addInitScript((withoutSecondAdapter) => {
      window.adapterRequests = 0;
      window.devices = [];
      window.destroys = 0;
      window.framesDrawn = 0;
      const getCurrentTexture = GPUCanvasContext.prototype.getCurrentTexture;
      GPUCanvasContext.prototype.getCurrentTexture = function () {
        framesDrawn++;
        return getCurrentTexture.call(this);
      };
      const requestAdapter = GPU.prototype.requestAdapter;
      GPU.prototype.requestAdapter = async function (options) {
        if (++adapterRequests > 1 && withoutSecondAdapter) return null;
        return requestAdapter.call(this, options);
      };
      const requestDevice = GPUAdapter.prototype.requestDevice;
      GPUAdapter.prototype.requestDevice = async function (descriptor) {
        const device = await requestDevice.call(this, descriptor);
        devices.push(device);
        console.log("device");
        return device;
      };
      const destroy = GPUDevice.prototype.destroy;
      GPUDevice.prototype.destroy = function () {
        destroys++;
        console.log("destroy");
        return destroy.call(this);
      };
    }, withoutSecondAdapter);
  }
  if (withoutCanvasContext) {
    await context.addInitScript(() => {
      const getContext = HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
        return type === "webgpu" ? null : getContext.call(this, type, ...rest);
      };
    });
  }
  const page = await context.newPage();
  const messages = [];
  lastPageMessages = messages;
  page.on("console", (message) => messages.push({ type: message.type(), text: message.text() }));
  page.on("pageerror", (error) => messages.push({ type: "pageerror", text: String(error) }));
  const started = bundled
    ? page.waitForEvent("console", { predicate: (message) => versionPattern.test(message.text()), timeout: 0 })
    : null;
  // Awaited below, unless loading fails first.
  started?.catch(() => {});
  await page.clock.install({ time: 1_000_000 });
  await page.clock.pauseAt(1_001_000);
  await page.goto(`${origin}/${serving}/${game}/index.html`);
  await (bundled ? started : page.evaluate(() => window.gameStarted));
  return { context, page, messages };
}

// Run in the page: puts in AudioContext's place one that plays nothing and whose time moves only as renderAudio, the
// page's from then on, renders its next frames, so that what the game plays depends on no real time. mixRendered gives
// the whole of it, frames long, once the last are rendered. framesFed counts those the game has fed its one streamed
// voice.
function replaceAudioContext(frames) {
  let context = null;
  window.framesFed = 0;
  window.AudioContext = class extends OfflineAudioContext {
    constructor({ sampleRate }) {
      super({ numberOfChannels: 2, length: frames, sampleRate });
      context = this;
    }
    get state() { return "running"; }
    get baseLatency() { return 0; }
    async resume() {}
    async suspend() {}
    async close() {}
    suspendAt(frame) { return super.suspend(frame / this.sampleRate); }
    goOn() { return super.resume(); }
  };
  let rendered = 0;
  window.renderAudio = async (count) => {
    const reached = rendered + count < frames ? context.suspendAt(rendered + count) : null;
    if (rendered) context.goOn();
    else window.mixRendered = context.startRendering();
    rendered += count;
    await (reached ?? mixRendered);
  };
  window.AudioWorkletNode = class extends AudioWorkletNode {
    constructor(context, name, options) {
      super(context, name, options);
      const { channels, queuedChunks } = options.processorOptions;
      const count = (chunk) => (framesFed += chunk.samples.length / channels);
      queuedChunks.forEach(count);
      const postMessage = this.port.postMessage;
      this.port.postMessage = function (message, transfer) {
        if (message.samples) count(message);
        postMessage.call(this, message, transfer);
      };
    }
  };
}

// Hides the page for the game only, or shows it again: its visibilityState is replaced, so its frames go on.
const setVisibility = (page, state) => page.evaluate((state) => {
  Object.defineProperty(document, "visibilityState", { get: () => state, configurable: true });
  document.dispatchEvent(new Event("visibilitychange"));
}, state);

// An example, built as a game with the files it ships, run in the browser that has a device: 60 frames, and where it
// opens a window, 60 drawn once its device has come. An example in exampleEnds runs instead until the line that ends
// its work, however many frames that takes, and one in exampleStarts first runs until the line that says it is loaded.
// Each logs the errors exampleErrors has for it, each of them, and no other.
async function runExample(browser, origin, failures, name) {
  const { context, page, messages } = await load(browser, origin, name, { watchDevices: true });
  const expected = exampleErrors[name] ?? [];
  const errors = () => getExampleErrors(messages).map((m) => m.text);
  const hasOtherError = () => errors().some((error) => !expected.includes(error));
  const isEnd = exampleEnds[name];
  if (isEnd) {
    const ended = () => messages.some((m) => m.type === "pageerror" || isEnd(m.text));
    while (!ended()) await page.clock.runFor(16);
  } else {
    const start = exampleStarts[name];
    while (start && !hasOtherError() && !texts(messages).includes(start)) await page.clock.runFor(16);
    await page.clock.runFor(60 * 16);
    if (await page.evaluate(() => adapterRequests > 0)) {
      while (!hasOtherError() && !(await page.evaluate(() => framesDrawn))) await page.clock.runFor(16);
      const before = await page.evaluate(() => framesDrawn);
      await page.clock.runFor(60 * 16);
      const drawn = (await page.evaluate(() => framesDrawn)) - before;
      check(failures, drawn === 60, `60 frames drawn once its device came, not ${drawn}`);
    }
    // An expected one may wait on fetches in real time.
    while (!hasOtherError() && errors().length < expected.length) await page.clock.runFor(16);
  }
  check(failures, JSON.stringify(errors()) === JSON.stringify(expected),
    `the errors ${JSON.stringify(expected)} alone, not ${JSON.stringify(errors())}`);
  await context.close();
}

// The browser's own line for a 404, which it writes to the console as an error, is the read-only disk's not found
// (architecture.md, Files), as when a read falls through the mounts above it, so it is no error of an example's.
const notFound = "Failed to load resource: the server responded with a status of 404 (Not Found)";
const getExampleErrors = (messages) =>
  messages.filter((m) => (m.type === "error" || m.type === "pageerror") && m.text !== notFound);

// The examples whose work comes to an end of its own, waiting on fetches in real time rather than on frames, so that
// 60 frames may end it or not: whether a line is the one that ends it. files walks its file space, listing, reading and
// stat'ing, and last refuses a path out of it, which cog logs at the call before the example's own line saying so.
const exampleEnds = {
  files: (text) => text.startsWith("INFO: ../outside.txt is refused: "),
};

// The examples that show little until their files are there, fetched in real time, so that 60 frames may end before:
// the line each logs then. prefabs puts its turrets into the world, models its level, characters its figure and
// chest, faces its head, lods its meadow, shadows its yard, and terrain its island.
const exampleStarts = {
  characters: "INFO: the characters are shown",
  faces: "INFO: the face is shown",
  lods: "INFO: the meadow is shown",
  models: "INFO: the level is shown",
  prefabs: "INFO: the prefabs are loaded",
  shadows: "INFO: the yard is shown",
  terrain: "INFO: the island is shown",
};

// The errors an example logs on purpose: files' refused path, and the key that localization shows with no translation,
// in English, the language of Playwright's pages.
const exampleErrors = {
  files: ['ERROR: fs_api->read: "../outside.txt": paths may not contain ".."'],
  localization: ['ERROR: "shop.forgotten": no translation in "en"'],
};

const exampleScenarioName = (name) =>
  `the ${name} example runs ${name in exampleEnds ? "to its end" : "60 frames"} with no error logged` +
  (name in exampleErrors ? " but those it means to" : "");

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

// A test program's run by runner.js, given runner's options and the program's arguments: its exit code and what it
// printed.
function runTests(folder, program, { runnerOptions = [], args = [] } = {}) {
  const runner = spawn(process.execPath, [path.join(__dirname, "runner.js"), `--name=${program}`, ...runnerOptions,
    path.join(folder, `program-${program}`), ...args]);
  let output = "";
  runner.stdout.on("data", (bytes) => (output += bytes));
  runner.stderr.on("data", (bytes) => (output += bytes));
  return new Promise((resolve) => runner.on("close", (code) => resolve({ code, output })));
}

const scenarios = {
  // main once, the version logged, and the default rate's 60 updates a second, core_api->get_time never decreasing.
  async "updates at 60 a second"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "updates");
    check(failures, texts(messages).filter((t) => t === "INFO: main").length === 1, "main logged once");
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    await page.clock.runFor(past1sAt60);
    const first = updateLines(messages).length;
    await page.clock.runFor(past2sAt60 - past1sAt60);
    const updates = updateLines(messages);
    // Updates fall due at 0, 1/60 s, ... from the loop's start.
    check(failures, first === 61, `61 updates by ${past1sAt60} ms, not ${first}`);
    check(failures, updates.length === 121, `121 updates by ${past2sAt60} ms, not ${updates.length}`);
    const times = updates.map((line) => Number(line.split(" ")[3]));
    check(failures, times.every((time, i) => i === 0 || time >= times[i - 1]), "core_api->get_time never decreases");
    check(failures, times.at(-1) - times[0] > 1.9, `core_api->get_time advances with the clock: ${times[0]} to ${times.at(-1)}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "updates at 30 a second after platform_api->set_update_rate(30)"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "rate");
    check(failures, texts(messages).includes("INFO: main 0 argv ended"), "main(int, char **) run with no arguments");
    await page.clock.runFor(past2sAt30);
    const updates = updateLines(messages).length;
    check(failures, updates === 61, `61 updates by ${past2sAt30} ms, not ${updates}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // On headless platform an animation frame runs at most one update, once wall time reaches its slot, though the frames
  // come every 16 ms, and the loop's clock moves by exactly its step; the 70th update quits, and none runs after.
  async "headless platform's frames at 30 a second, one update each, until it quits"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "headless");
    await page.clock.runFor(past2sAt30);
    const updates = updateLines(messages);
    check(failures, updates.length === 61, `61 updates by ${past2sAt30} ms, not ${updates.length}`);
    const times = updates.map((line) => line.split(" ")[3]);
    check(failures, times.every((time, i) => time === (i / 30).toFixed(6)), `a step an update: ${times.join(" ")}`);
    const frames = updates.map((line) => line.split(" ")[4]);
    check(failures, new Set(frames).size === updates.length, `an animation frame an update: ${frames.join(" ")}`);
    await page.clock.runFor(1000);
    check(failures, updateLines(messages).length === 70, `70 updates, not ${updateLines(messages).length}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // TRACE and DEBUG through console.debug, INFO console.info, WARN console.warn, ERROR console.error; below the
  // minimum, nothing. The second pass reads memory through a view taken again after it grew.
  async "core_api->log reaches the console at every level"(browser, origin, failures) {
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

  async "no update after platform_api->quit"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "quit");
    await page.clock.runFor(1000);
    check(failures, updateLines(messages).length === 3, `3 updates, not ${updateLines(messages).length}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // The frame that quits leaves the save's write to the browser, waiting for nothing it cannot have, and the browser
  // stores it.
  async "a game quitting with a save in flight ends its frames and the browser stores the save"(browser, origin,
    failures) {
    const { context, page, messages } = await load(browser, origin, "saves");
    await page.clock.runFor(1000);
    check(failures, texts(messages).includes("INFO: saved and quit"), "the game saved and quit");
    const saved = await page.evaluate(() => new Promise((resolve, reject) => {
      const opening = indexedDB.open("cog-smoke-saves");
      opening.onerror = () => reject(opening.error);
      opening.onsuccess = () => {
        const reading = opening.result.transaction("files").objectStore("files").get("progress.txt");
        reading.onsuccess = () =>
          resolve(reading.result === undefined ? null : new TextDecoder().decode(reading.result));
        reading.onerror = () => reject(reading.error);
      };
    }));
    check(failures, saved === "level 3", `the save stored, not ${JSON.stringify(saved)}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // The quit drops the request without a linger and leaves the other to the browser, whose answer, which comes once the
  // game has stopped, calls nothing in it.
  async "a game quitting with requests in flight drops the one with no linger and leaves the other to the browser"(
    browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "requests");
    const headers = { "Access-Control-Allow-Origin": "*" };
    const scoreAsked = Promise.withResolvers();
    await page.route("https://game.example/*", (route) => {
      const url = route.request().url();
      if (url.endsWith("/news")) return route.fulfill({ headers, body: "none" });
      if (url.endsWith("/score")) scoreAsked.resolve(route); // the ranks' is never answered
    });
    const dropped = page.waitForEvent("requestfailed", { predicate: (request) => request.url().endsWith("/ranks"), timeout: 0 });
    // The answer, not the request's end: the stopped game reads no further, and Chromium may then tell of no end.
    const kept = page.waitForEvent("response", { predicate: (response) => response.url().endsWith("/score"), timeout: 0 });
    const hasQuit = () => texts(messages).some((text) => text.startsWith("INFO: answered "));
    while (!hasQuit()) await page.clock.runFor(16);
    const [score] = await Promise.all([scoreAsked.promise, dropped]);
    check(failures, texts(messages).includes("INFO: answered 200 none"), "the first request answered");
    await score.fulfill({ headers, body: "taken" });
    await kept;
    await page.clock.runFor(1000);
    check(failures, score.request().postData() === "12", "the request with a linger sent whole");
    const own = messages.filter((m) => m.type === "pageerror" || /^(WARN|ERROR|FATAL): /.test(m.text));
    check(failures, own.length === 0, `nothing logged of either: ${own.map((m) => m.text).join(" | ")}`);
    await context.close();
  },

  // The WebSockets stay open while the page is hidden and the game runs no update: what comes then is read once it is
  // shown, and one past its max_unread closes at once, hidden as it is. The frames go on, as below, and show that no
  // update reads them meanwhile. The game's quit then lets what it sent on one still connecting go out, and closes it.
  async "a hidden page's WebSockets keep what comes for the resume, and one past max_unread closes meanwhile"(
    browser, origin, failures) {
    const port = await networkServer.start();
    const ask = async (address) => (await fetch(`http://127.0.0.1:${port}/${address}`)).text();
    const { context, page, messages } = await load(browser, origin, "websockets", { webSocketServer: `127.0.0.1:${port}` });
    const runUntil = async (happened) => {
      while (!happened() && !messages.some((m) => m.type === "pageerror")) await page.clock.runFor(16);
    };
    const count = (text) => texts(messages).filter((each) => each === text).length;
    await runUntil(() => count("INFO: sent"));
    await setVisibility(page, "hidden");
    const hiddenAt = messages.length;
    await Promise.all(["release/kept", "release/limited"].map(ask));
    const limit = (text) => /^WARN: .*\/limited closed with 1006: more than max_unread, 10 bytes/.test(text);
    await runUntil(() => count("a WebSocket's message") === 4 && texts(messages).some(limit));
    const own = () => texts(messages).slice(hiddenAt).filter((text) => text.startsWith("INFO: "));
    check(failures, own().length === 0, `nothing read while hidden, but ${JSON.stringify(own())}`);
    await setVisibility(page, "visible");
    const last = "INFO: kept open, limited closed with 1006";
    await runUntil(() => count(last));
    const expected = ["INFO: resume", "INFO: kept got one", "INFO: kept got two", "INFO: limited got one", last];
    check(failures, JSON.stringify(own()) === JSON.stringify(expected), `read once shown: ${JSON.stringify(own())}`);
    const told = await ask("messages/last");
    check(failures, told === "text goodbye\nclose 1000", `the server told goodbye as the game quit, not ${JSON.stringify(told)}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  // Hidden, the page's animation frames stop, so the last update runs inside the visibility change; none runs while
  // hidden; shown again, resume comes first, updates go on, and the time hidden is not caught up: each frame, 16 ms
  // apart, owes at most one slot of 1/60 s, so no two updates share a frame's core_api->get_time, where catching up would run
  // max_lag's worth, 15, in the first frame. The page is hidden for the game only, its visibilityState replaced, so the
  // frames go on and show that no update runs.
  async "a hidden page suspends inside its visibility change and resumes shown with nothing caught up"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "hidden");
    await page.clock.runFor(past1sAt60);
    await setVisibility(page, "hidden");
    const atHiding = texts(messages).slice(-2);
    check(failures, atHiding[0] === "INFO: suspend" && atHiding[1].startsWith("INFO: update 62 "),
      `suspend and the last update inside the visibility change, not ${JSON.stringify(atHiding)}`);
    await page.clock.runFor(1000);
    check(failures, updateLines(messages).length === 62, `no update while hidden, but ${updateLines(messages).length - 62}`);
    await setVisibility(page, "visible");
    check(failures, texts(messages).at(-1).startsWith("INFO: update 62 "), "nothing heard as the page shows");
    await page.clock.runFor(1000);
    const afterShowing = texts(messages).slice(texts(messages).findIndex((t) => t.startsWith("INFO: update 62 ")) + 1);
    check(failures, afterShowing[0] === "INFO: resume", `resume first once shown, not ${afterShowing[0]}`);
    const times = updateLines(messages).slice(62).map((line) => Number(line.split(" ")[3]));
    check(failures, times.length > 0, "updates go on once shown");
    check(failures, times.every((time, i) => i === 0 || time > times[i - 1]),
      `no two updates in one frame once shown, nothing caught up: ${times.slice(0, 16).join(" ")}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "starts with game.wasm served as application/octet-stream"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "updates", { serving: "octet" });
    await page.clock.runFor(past1sAt60);
    check(failures, texts(messages).includes("INFO: main"), "main ran");
    check(failures, updateLines(messages).length === 61, `61 updates, not ${updateLines(messages).length}`);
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

  // The window opens, so gfx asks for an adapter; answered null at a later frame, the engine stops, logging why.
  async "with requestAdapter answering null the engine logs why, stops and the message shows"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "window", { withoutAdapter: true });
    await page.clock.runFor(1000);
    const errors = messages.filter((m) => m.type === "error" || m.type === "pageerror").map((m) => m.text);
    const why = "ERROR: cog_run: no GPU adapter: the browser offers no WebGPU adapter";
    check(failures, errors.length === 1 && errors[0] === why, `one error saying why, not ${JSON.stringify(errors)}`);
    const updates = updateLines(messages).length;
    await page.clock.runFor(1000);
    const after = updateLines(messages).length - updates;
    check(failures, after === 0, `no update after it, but ${after}`);
    const shown = await page.evaluate(() => ({ canvas: document.querySelector("canvas") !== null, text: document.body.innerText }));
    check(failures, !shown.canvas && shown.text.includes("WebGPU"), `the message in the canvas's place: ${JSON.stringify(shown)}`);
    await context.close();
  },

  // The window opens, so gfx makes the canvas's surface; with no WebGPU context from the canvas, the engine stops at
  // once, logging why.
  async "with the canvas giving no WebGPU context the engine logs why, stops and the message shows"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "window", { withoutCanvasContext: true });
    await page.clock.runFor(1000);
    const errors = messages.filter((m) => m.type === "error" || m.type === "pageerror").map((m) => m.text);
    const why = "ERROR: cog_run: the window's surface cannot be made: the canvas gives no WebGPU context";
    check(failures, errors.length === 1 && errors[0] === why, `one error saying why, not ${JSON.stringify(errors)}`);
    check(failures, updateLines(messages).length === 0, `no update, not ${updateLines(messages).length}`);
    const shown = await page.evaluate(() => ({ canvas: document.querySelector("canvas") !== null, text: document.body.innerText }));
    check(failures, !shown.canvas && shown.text.includes("WebGPU"), `the message in the canvas's place: ${JSON.stringify(shown)}`);
    await context.close();
  },

  // Device loss under cog_run, in the browser that has a device. The game loses its device as it first renders: the next
  // frame destroys it and renders nothing, and none renders until a new adapter, then a new device, have come some
  // frames later while updates run; the lost event comes once, at the start of an update, and the screen renders again,
  // cleared green on the new device where the first render cleared it red, as a pixel read back from it says.
  async "platform_api->test_lose_device loses the device at the next frame and the screen renders again on a new device"(_, origin, failures, _folder, gpuBrowser) {
    const { context, page, messages } = await load(gpuBrowser, origin, "lose", { watchDevices: true });
    // Until the engine renders again, or fails, logging why.
    const failed = () => messages.some((m) => m.type === "error" || m.type === "pageerror");
    while ((!texts(messages).includes("INFO: render 2") || !texts(messages).includes("INFO: lost")) && !failed())
      await page.clock.runFor(16);
    const lines = texts(messages);
    const at = (text, from = 0) => lines.indexOf(text, from);
    const first = at("INFO: render 1"), destroyed = at("destroy"), given = at("device", destroyed), second = at("INFO: render 2");
    check(failures, first >= 0 && first < destroyed && destroyed < given && given < second,
      `render 1, destroy, a new device, then render 2: ${JSON.stringify(lines.slice(first))}`);
    const isUpdate = (text) => text.startsWith("INFO: update ");
    check(failures, lines.slice(first + 1, destroyed).every(isUpdate), "the next frame destroys the device, rendering nothing");
    const meanwhile = lines.slice(destroyed + 1, given);
    check(failures, meanwhile.length > 0 && meanwhile.every(isUpdate), `updates run until the new device: ${JSON.stringify(meanwhile)}`);
    const lost = at("INFO: lost");
    check(failures, lost > given && isUpdate(lines[lost + 1] ?? ""), "the lost event after the new device, at the start of an update");
    check(failures, lines.filter((text) => text === "INFO: lost").length === 1, "the lost event once");
    const counts = await page.evaluate(() => [adapterRequests, devices.length, destroys]);
    check(failures, JSON.stringify(counts) === "[2,2,1]", `two adapters, two devices, one destroyed, not ${counts}`);
    while (!texts(messages).some((text) => text.startsWith("INFO: read ")) && !failed()) await page.clock.runFor(16);
    const read = texts(messages).find((text) => text.startsWith("INFO: read "));
    check(failures, read === "INFO: read 0 255 0 255", `the screen drawn green again, not "${read}"`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "with no adapter given after a loss the engine logs why, stops and the message shows"(_, origin, failures, _folder, gpuBrowser) {
    const { context, page, messages } =
      await load(gpuBrowser, origin, "lose", { watchDevices: true, withoutSecondAdapter: true });
    const errors = () => messages.filter((m) => m.type === "error" || m.type === "pageerror").map((m) => m.text);
    while (!errors().length) await page.clock.runFor(16);
    const why = "ERROR: cog_run: the lost GPU device cannot be made again: the browser offers no WebGPU adapter";
    const updates = updateLines(messages).length;
    await page.clock.runFor(1000);
    check(failures, JSON.stringify(errors()) === JSON.stringify([why]), `one error saying why, not ${JSON.stringify(errors())}`);
    const after = updateLines(messages).length - updates;
    check(failures, after === 0, `no update after it, but ${after}`);
    const shown = await page.evaluate(() => ({ canvas: document.querySelector("canvas") !== null, text: document.body.innerText }));
    check(failures, !shown.canvas && shown.text.includes("WebGPU"), `the message in the canvas's place: ${JSON.stringify(shown)}`);
    await context.close();
  },

  // The runner, on the test programs in programs/.

  async "the runner exits 1 when a test fails, and an error a test did not declare fails it"(browser, origin, failures, folder) {
    const { code, output } = await runTests(folder, "outcomes");
    check(failures, code === 1, `exit code 1, not ${code}`);
    check(failures, output.includes("FAIL fails\n"), "the failed check's test failed");
    check(failures, output.includes("FAIL logs_an_undeclared_error\nunexpected error: an error no test declared\n"),
      "the undeclared error's test failed, naming it");
    check(failures, !output.includes("FAIL logs_a_declared_error"), "the declared error's test passed");
    check(failures, output.includes("test: 2 passed, 2 failed, 0 skipped\n"), `2 passed and 2 failed: ${output}`);
  },

  async "the filter runs only the tests whose names contain it"(browser, origin, failures, folder) {
    const passes = await runTests(folder, "outcomes", { args: ["passes"] });
    check(failures, passes.code === 0, `exit code 0 for "passes", not ${passes.code}`);
    check(failures, passes.output.includes("test: 1 passed, 0 failed, 0 skipped\n"), `one test: ${passes.output}`);
    const declared = await runTests(folder, "outcomes", { args: ["a_declared"] });
    check(failures, declared.code === 0, `exit code 0 for "a_declared", not ${declared.code}`);
    check(failures, declared.output.includes("test: 1 passed, 0 failed, 0 skipped\n"), `one test: ${declared.output}`);
  },

  async "a test that traps fails the program, named"(browser, origin, failures, folder) {
    const { code, output } = await runTests(folder, "trapping");
    check(failures, code === 1, `exit code 1, not ${code}`);
    check(failures, output.includes("trapping, in traps: trapped: RuntimeError: unreachable"), `the trap named: ${output}`);
  },

  async "a test that stops stepping fails the program within the timeout, named"(browser, origin, failures, folder) {
    const { code, output } = await runTests(folder, "hanging", { runnerOptions: ["--test-timeout=2"] });
    check(failures, code === 1, `exit code 1, not ${code}`);
    check(failures, output.includes("hanging, in stops_stepping: no end after 2 s"), `the hang named: ${output}`);
  },

  async "a program's launch option reaches Chromium"(browser, origin, failures, folder) {
    const autoplay = "--chromium-arg=--autoplay-policy=no-user-gesture-required";
    const allowed = await runTests(folder, "autoplay", { runnerOptions: [autoplay] });
    check(failures, allowed.code === 0, `audio starts with the autoplay rule relaxed: ${allowed.output}`);
    const refused = await runTests(folder, "autoplay");
    check(failures, refused.code === 1, `audio waits for a gesture without: ${refused.output}`);
  },

  // The example quits in its first update.
  async "the minimal example runs and quits"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "minimal");
    await page.clock.runFor(1000);
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    checkNoErrors(failures, messages);
    await context.close();
  },

  // Pop, the example in Zig, in cog.addGame's folder, whose page is cog's as a bundle's is. Clicks at one place, which
  // a disc is near as the game starts, its random numbers the same each time, pop the first disc that drifts under it.
  // Each is one press, and none follows the one that popped, so one disc is popped, and the best score is 1.
  async "Pop, in Zig, pops a disc clicked and reads its best score back after a reload"(_, origin, failures, _folder,
    gpuBrowser) {
    const { context, page, messages } = await load(gpuBrowser, origin, "pop", { bundled: true, watchDevices: true });
    const isLogged = (text) => texts(messages).includes(`INFO: ${text}`);
    const runUntilLogged = (text, act) => runUntilPopLogs(page, messages, text, act);
    await runUntilLogged("hint.txt, pop.wav and disc.prefab.json are loaded");
    const { width, height } = page.viewportSize();
    await runUntilLogged("a disc is popped: score 1", () => page.mouse.click(width * 3 / 4, height * 3 / 4));
    await runUntilLogged("the best score is saved: 1");
    check(failures, (await page.evaluate(() => framesDrawn)) > 0, "frames drawn");
    check(failures, !isLogged("the best score is read back: 1"), "no best score before the reload");
    // A reload waits for the frames the GPU still has to draw, which on a busy machine, whose clock here runs ahead of
    // them, may take longer than Playwright lets it.
    await page.evaluate(() => Promise.all(devices.map((device) => device.queue.onSubmittedWorkDone())));
    await page.reload();
    await runUntilLogged("the best score is read back: 1");
    const errors = getExampleErrors(messages).map((m) => m.text);
    check(failures, errors.length === 0, `no errors, but: ${errors.join(" | ")}`);
    await context.close();
  },

  async "Pop's bundle, by cog.addBundle, starts with its files and its own icon"(_, origin, failures, folder, gpuBrowser) {
    const { context, page, messages } = await load(gpuBrowser, origin, "bundle-pop", { bundled: true, watchDevices: true });
    await runUntilPopLogs(page, messages, "hint.txt, pop.wav and disc.prefab.json are loaded");
    const errors = getExampleErrors(messages).map((m) => m.text);
    check(failures, errors.length === 0, `no errors, but: ${errors.join(" | ")}`);
    const favicon = (game) => fs.readFileSync(path.join(folder, game, "favicon.png"));
    check(failures, !favicon("bundle-pop").equals(favicon("bundle-minimal")), "a favicon made from --icon, not cog's");
    await context.close();
  },

  // The release game's data.pack holds the web's version of its music, Opus, and the game plays it, round again after
  // its 1 280 000 frames: the next second is the first over again, so the loop lost no frame and gained none.
  async "wickwalk plays its web build's Opus music, and its loop joins with no frame lost"(_, origin, failures, folder,
    gpuBrowser) {
    const pack = fs.readFileSync(path.join(folder, "wickwalk", "data.pack"));
    check(failures, pack.includes("OpusHead") && !pack.includes("\x01vorbis"), "data.pack holds the music as Opus alone");
    const musicFrames = 1_280_000, second = 48_000, step = 9600;
    const audioFrames = musicFrames + second;
    const { context, page, messages } = await load(gpuBrowser, origin, "wickwalk", { audioFrames });
    for (let rendered = 0; rendered < audioFrames && !getExampleErrors(messages).length; ) {
      // What is rendered next is fed, and half as much again, so that none of it is still on its way. The mix is sure
      // to feed no further than 0.4 s, 19 200 frames, past what the voice last told it has played, up to 4096 behind.
      if ((await page.evaluate(() => framesFed)) >= rendered + 1.5 * step) {
        const count = Math.min(step, audioFrames - rendered);
        await page.evaluate((count) => renderAudio(count), count);
        rendered += count;
      }
      await page.clock.runFor(16);
    }
    const errors = getExampleErrors(messages).map((m) => m.text);
    check(failures, errors.length === 0, `no errors, but: ${errors.join(" | ")}`);
    if (!errors.length) {
      const { loudest, furthest } = await page.evaluate(async ({ musicFrames, second }) => {
        const mix = await mixRendered;
        let loudest = 0, furthest = 0;
        for (const samples of [mix.getChannelData(0), mix.getChannelData(1)]) {
          for (let i = 0; i < second; i++) {
            loudest = Math.max(loudest, Math.abs(samples[i]));
            furthest = Math.max(furthest, Math.abs(samples[musicFrames + i] - samples[i]));
          }
        }
        return { loudest, furthest };
      }, { musicFrames, second });
      check(failures, loudest > 0.01, `the music heard, not ${loudest} at its loudest`);
      check(failures, furthest < 1e-4, `the second round the first over again, not ${furthest} from it`);
    }
    await context.close();
  },

  // The bundles cogtool bundle web made, beside this script's games.

  async "a bundled example starts, its canvas filling the window, titled by --name"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "bundle-minimal", { bundled: true });
    await page.clock.runFor(1000);
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    const title = await page.title();
    check(failures, title === "cog's minimal & co", `titled by --name, not "${title}"`);
    const fill = await page.evaluate(() => {
      const box = document.querySelector("canvas").getBoundingClientRect();
      return { x: box.x, y: box.y, width: box.width, height: box.height, windowWidth: innerWidth, windowHeight: innerHeight };
    });
    check(failures, fill.x === 0 && fill.y === 0 && fill.width === fill.windowWidth && fill.height === fill.windowHeight &&
      fill.width > 0 && fill.height > 0, `the canvas fills the window: ${JSON.stringify(fill)}`);
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "a bundle's NOTICES.txt, favicon and files answer 200 beside index.html"(browser, origin, failures) {
    const bundle = `${origin}/wasm/bundle-minimal`;
    const get = (file) => fetch(`${bundle}/${file.split("/").map(encodeURIComponent).join("/")}`);
    const notices = await get("NOTICES.txt");
    check(failures, notices.status === 200 && (await notices.text()).length > 0, `NOTICES.txt answers ${notices.status}`);
    const favicon = await get("favicon.png");
    const png = Buffer.from(await favicon.arrayBuffer());
    check(failures, favicon.status === 200 && png.subarray(0, 8).equals(Buffer.from("\x89PNG\r\n\x1a\n", "latin1")),
      `favicon.png answers ${favicon.status} with a PNG`);
    // The --files folder, cogtool's fixture, walked as a pack walks it: names starting with a dot left out.
    const fixture = path.join(__dirname, "..", "cogtool", "fixture");
    const walk = (folder) => fs.readdirSync(folder, { withFileTypes: true }).flatMap((entry) => entry.name.startsWith(".")
      ? [] : entry.isDirectory() ? walk(path.join(folder, entry.name)).map((name) => `${entry.name}/${name}`) : [entry.name]);
    const files = walk(fixture);
    check(failures, files.length > 0, "the fixture has files");
    for (const file of files) {
      const response = await get(file);
      const same = Buffer.from(await response.arrayBuffer()).equals(fs.readFileSync(path.join(fixture, file)));
      check(failures, response.status === 200 && same, `${file} answers ${response.status}${same ? "" : ", not its bytes"}`);
    }
    const hidden = await get(".hidden");
    check(failures, hidden.status === 404, `.hidden, left out, answers ${hidden.status}`);
  },

  async "a bundled example starts with game.wasm served as application/octet-stream"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "bundle-minimal", { serving: "octet", bundled: true });
    await page.clock.runFor(1000);
    check(failures, texts(messages).filter((t) => versionPattern.test(t)).length === 1, "the version logged once");
    checkNoErrors(failures, messages);
    await context.close();
  },

  async "without WebGPU a bundle's page shows its message in the canvas's place, the failed start logged once"(browser, origin, failures) {
    const { context, page, messages } = await load(browser, origin, "bundle-window", { withoutWebGpu: true, bundled: true });
    await page.clock.runFor(1000);
    const errors = messages.filter((m) => m.type === "error" || m.type === "pageerror").map((m) => m.text);
    check(failures, errors.length === 1 && errors[0].includes("WebGPU"), `one error naming WebGPU, not ${JSON.stringify(errors)}`);
    check(failures, updateLines(messages).length === 0, `no update, not ${updateLines(messages).length}`);
    const shown = await page.evaluate(() => {
      const message = document.querySelector(".failure");
      return { canvas: document.querySelector("canvas") !== null, text: message?.innerText ?? "", height: message?.offsetHeight ?? 0 };
    });
    check(failures, !shown.canvas && shown.text.includes("WebGPU") && shown.height === await page.evaluate(() => innerHeight),
      `the page's message, filling the canvas's place: ${JSON.stringify(shown)}`);
    await context.close();
  },
};

async function main() {
  const [folder, ...examples] = process.argv.slice(2);
  if (!folder) {
    console.error("usage: node smoke.js <folder of the games' and programs' folders> <example>...");
    process.exit(2);
  }
  for (const name of examples)
    scenarios[exampleScenarioName(name)] = (_, origin, failures, _folder, gpuBrowser) =>
      runExample(gpuBrowser, origin, failures, name);
  const server = await serve(folder);
  const origin = `http://127.0.0.1:${server.address().port}`;
  const browser = await chromium.launch({ headless: true, args: ["--mute-audio"] });
  // The games needing a device run where the test programs do, as runner.js launches Chromium.
  const gpuBrowser = await launchChromium("the smoke run");
  if (!gpuBrowser) process.exit(1);
  let failed = 0;
  try {
    for (const [name, scenario] of Object.entries(scenarios)) {
      const failures = [];
      lastPageMessages = [];
      let timer;
      const hanging = new Promise((resolve) => (timer = setTimeout(resolve, scenarioTimeout * 1000, true)));
      const ending = scenario(browser, origin, failures, folder, gpuBrowser)
        .catch((error) => failures.push(String(error.stack ?? error)))
        .then(() => false);
      const hung = await Promise.race([ending, hanging]);
      clearTimeout(timer);
      if (hung) {
        const lines = lastPageMessages.slice(-20).map((m) => `${m.type}: ${m.text}`);
        failures.push(`no end after ${scenarioTimeout} s; the page's last lines:\n       ${lines.join("\n       ")}`);
      }
      console.log(`${failures.length ? "FAIL" : "ok  "} ${name}`);
      for (const failure of failures) console.log(`     ${failure}`);
      if (failures.length) failed++;
      // The scenario still runs, so nothing after it could trust the browsers.
      if (hung) break;
    }
  } finally {
    // As runner.js closes its browser: one that a hung scenario left stuck is left to the process's exit.
    const closing = Promise.all([browser.close(), gpuBrowser.close()]);
    await Promise.race([closing, new Promise((resolve) => setTimeout(resolve, 5000).unref())]);
    server.close();
  }
  console.log(failed ? `${failed} failed` : "all passed");
  process.exit(failed ? 1 : 0);
}

main();
