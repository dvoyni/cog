// The runner of a test program on the web (architecture.md, Testing): `zig build test` for wasm32 builds each module's
// test program into a folder with cog.js, harness.html and the files its tests read, and runs this on it. It serves the
// folder from localhost, loads harness.html in Playwright's Chromium, muted, prints what the program writes to the
// console on stderr, as a native test program reports, and exits with the program's exit code, or 1 if it trapped, hung
// or could not start.
//
//   node runner.js [--name=<program>] [--test-timeout=<seconds>] [--isolated] [--chromium-arg=<flag>]... <folder>
//     [<argument>...]
//
// The arguments after the folder are the program's after argv[0]: the filter, then those its tests read. A test that
// runs longer than the timeout, 120 s unless given, fails the program, naming it: it hangs, or stopped stepping. Each
// --chromium-arg is added to Chromium's command line, for programs whose tests need a launch option of their own,
// such as the autoplay rule's. --isolated serves the page isolated from other origins, whose clock then steps by 5 µs in
// place of 100, for a benchmark. A program that a server runs through this, as network's is run by
// tests/network/server.js, is given that server's port as natively, COG_NETWORK_SERVER in its environment, and with it
// GITHUB_ACTIONS, where its tests fail rather than skip.
//
// Chromium has WebGPU through SwiftShader. It is Playwright's full Chromium, never its headless shell, which finds no
// WebGPU adapter on Linux and elsewhere destroys a device once the canvas has shown a frame of it. On Linux it runs
// headed, so it needs a display: CI runs it under Xvfb. Elsewhere it runs headless. On Linux its Vulkan feature is
// enabled too, without which its buffers mapped at creation fail after the canvas has shown a few frames. Playwright
// comes from where node finds it: NODE_PATH names its node_modules, and PLAYWRIGHT_BROWSERS_PATH its browsers. The
// smoke run launches its browser for games that need a device through launchChromium too, and zip_game.js serves and
// launches as this does.

"use strict";

const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");

const contentTypes = { ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm" };

// Serves the files under folder at their paths, a HEAD request with the file's Content-Length and no body. Anything
// else, a folder or a path leading out of folder included, is not found. Isolated, as --isolated has it.
function serve(folder, isolated = false) {
  const root = path.resolve(folder);
  const server = http.createServer((request, response) => {
    let filePath;
    try {
      filePath = path.resolve(root, `.${decodeURIComponent(new URL(request.url, "http://localhost").pathname)}`);
    } catch {
      filePath = root;
    }
    if (!filePath.startsWith(root + path.sep) || !fs.statSync(filePath, { throwIfNoEntry: false })?.isFile()) {
      response.writeHead(404).end();
      return;
    }
    const bytes = fs.readFileSync(filePath);
    response.writeHead(200, {
      "Content-Type": contentTypes[path.extname(filePath)] ?? "application/octet-stream",
      "Content-Length": bytes.length,
      ...(isolated ? { "Cross-Origin-Opener-Policy": "same-origin", "Cross-Origin-Embedder-Policy": "require-corp" } : {}),
    });
    response.end(request.method === "HEAD" ? undefined : bytes);
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

function parseArguments(args) {
  const options = { name: "test program", testTimeout: 120, isolated: false, chromiumArgs: [], folder: null, programArgs: [] };
  for (const [i, arg] of args.entries()) {
    const [flag, value] = arg.split(/=(.*)/s);
    if (flag === "--name") options.name = value;
    else if (flag === "--test-timeout") options.testTimeout = Number(value);
    else if (flag === "--isolated") options.isolated = true;
    else if (flag === "--chromium-arg") options.chromiumArgs.push(value);
    else {
      options.folder = arg;
      options.programArgs = args.slice(i + 1);
      break;
    }
  }
  if (!options.folder || !(options.testTimeout > 0)) {
    console.error("usage: node runner.js [--name=<program>] [--test-timeout=<seconds>] [--isolated] [--chromium-arg=<flag>]... <folder> [<argument>...]");
    process.exit(2);
  }
  return options;
}

// Runs the program, printing its output, and gives its exit code.
// Chromium as the header says, muted, with WebGPU through SwiftShader and chromiumArgs added to its command line; null
// on Linux without a display, which it says, naming programName, what runs in it.
function launchChromium(programName, chromiumArgs = []) {
  const headed = process.platform === "linux";
  if (headed && !process.env.DISPLAY) {
    console.error(`${programName}: Chromium runs headed on Linux and needs a display: run under xvfb-run`);
    return null;
  }
  const { chromium } = require("playwright");
  return chromium.launch({
    headless: !headed,
    channel: "chromium",
    args: ["--mute-audio", "--enable-unsafe-webgpu", "--use-webgpu-adapter=swiftshader",
      ...(process.platform === "linux" ? ["--enable-features=Vulkan"] : []), ...chromiumArgs],
  });
}

async function runProgram(options) {
  const launching = launchChromium(options.name, options.chromiumArgs);
  if (!launching) return 1;
  const server = await serve(options.folder, options.isolated);
  const browser = await launching;
  try {
    const page = await browser.newPage();
    let resolveCode;
    const code = new Promise((resolve) => (resolveCode = resolve));
    let test = null, child = null, timer = null;
    const nameRunningTest = () => (test ? `, in ${test}${child ? `, in its child ${child}` : ""}` : "");
    const fail = (why) => {
      console.error(`${options.name}${nameRunningTest()}: ${why}`);
      resolveCode(1);
    };
    // Each test, and each child, is given the timeout anew; so is the program's start.
    const watch = () => {
      clearTimeout(timer);
      timer = setTimeout(() => fail(`no end after ${options.testTimeout} s: it hangs, or stopped stepping`),
        options.testTimeout * 1000);
    };
    page.on("console", (message) => console.error(message.text()));
    page.on("pageerror", (error) => fail(`the page threw: ${error.stack ?? error}`));
    page.on("crash", () => fail("the page crashed"));
    // The reports come through a binding of the DevTools protocol's own, which answers nothing: Playwright's exposed
    // functions give the page user activation as they return, which would leave none for a test to look for.
    const devtools = await page.context().newCDPSession(page);
    await devtools.send("Runtime.enable");
    await devtools.send("Runtime.addBinding", { name: "harnessReport" });
    devtools.on("Runtime.bindingCalled", ({ name, payload }) => {
      if (name !== "harnessReport") return;
      const report = JSON.parse(payload);
      if (report.started) [test, child] = [report.started, null];
      if (report.child) child = report.child;
      if (report.started || report.child) watch();
      if (!report.ended) return;
      const end = report.ended;
      if (end.aborted) fail(`trapped: ${end.error}`);
      else if (end.framesFollow) fail("main called cog_run: a test program's main returns its exit code");
      else resolveCode(end.exitCode >= 0 && end.exitCode <= 255 ? end.exitCode : 1);
    });
    await page.exposeFunction("harnessInput", async (input) => {
      if (input.click) await page.mouse.click(...input.click);
      if (input.keyPress) await page.keyboard.press(input.keyPress);
      if (input.devtools) await devtools.send(input.devtools.method, input.devtools.params);
    });
    await page.exposeFunction("harnessResizeViewport", (width, height) => page.setViewportSize({ width, height }));
    watch();
    const { COG_NETWORK_SERVER, GITHUB_ACTIONS } = process.env;
    const environment = COG_NETWORK_SERVER ? { COG_NETWORK_SERVER, GITHUB_ACTIONS } : {};
    const query = new URLSearchParams({
      args: JSON.stringify(options.programArgs), environment: JSON.stringify(environment),
    });
    page.goto(`http://127.0.0.1:${server.address().port}/harness.html?${query}`).catch((error) => fail(String(error)));
    const exitCode = await code;
    clearTimeout(timer);
    server.close();
    return exitCode;
  } finally {
    // A page stuck in a loop may keep Chromium from closing; the process ends regardless.
    await Promise.race([browser.close(), new Promise((resolve) => setTimeout(resolve, 5000).unref())]);
  }
}

module.exports = { launchChromium, serve };

if (require.main === module) runProgram(parseArguments(process.argv.slice(2))).then((code) => process.exit(code));
