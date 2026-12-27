// node run.js <scene> <desktop|web> [--smoke] [--runs n] [build ...]: measures a scene in each build named, or in every
// one that build_desktop.sh or build_web.sh left, one at a time, each run in a fresh process, and keeps all it found in
// a new file in results/. What a run is stands in controller.js. The machine is to be free of any other load, a build
// included. --smoke runs one small load and keeps a picture in place of results: it measures nothing, and runs a
// desktop build on a display of its own alone, by smoke.sh.

const { execFileSync, spawn } = require("child_process");
const fs = require("fs");
const http = require("http");
const os = require("os");
const path = require("path");
const readline = require("readline");

const { encodePng } = require("./assets/png.js");
const { chromeFlags, engineVersions, startResult, writeResult } = require("./common.js");
const { startController } = require("./controller.js");

const LONGEST_RUN = 480000;

const options = process.argv.slice(2);
const takeFlag = (name) => options.includes(name) && options.splice(options.indexOf(name), 1).length > 0;
const smoke = takeFlag("--smoke");
const runsAt = options.indexOf("--runs");
const runs = smoke ? 1 : runsAt < 0 ? 3 : Number(options.splice(runsAt, 2)[1]);
const [scene, platform, ...named] = options;
if (!scene || !["desktop", "web"].includes(platform)) throw new Error("node run.js <scene> <desktop|web> [--smoke] [--runs n] [build ...]");
// The load every build is measured at, a smoke's, and what a load is judged by (controller.js). Large glows fill the screen
// many times over at far fewer than small sprites, and there the GPU is the limit.
const SCENES = {
  effects: { shared: 5000, smoke: 300, by: "mean" },
  text: { shared: 10000, smoke: 10000, by: "median", step: 500, still: true },
  game: { shared: 200, smoke: 60, by: "median", step: 10 },
};
const { smoke: SMOKE, ...RULES } = SCENES[scene] || { shared: 50000, smoke: 2000, by: "median" };
const { shared: SHARED, by: BY } = RULES;
if (smoke && platform === "desktop" && !process.env.BENCH_OWN_DISPLAY) throw new Error("a desktop smoke opens windows and takes pictures: run it by smoke.sh");
const builds = path.join(__dirname, "../../zig-out/bench-engines", platform, scene);
const pictures = path.join(os.tmpdir(), `bench-${scene}-${platform}`);

// A desktop build's program and what it draws through, which its process is checked for. Godot has two renderers.
const DESKTOP = {
  cog: { command: ["./game"], renderer: "Vulkan" },
  "cog-fast": { command: ["./game"], renderer: "Vulkan" },
  raylib: { command: ["./game"], renderer: "OpenGL" },
  "raylib-fast": { command: ["./game"], renderer: "OpenGL" },
  love: { command: ["./game"], renderer: "OpenGL", env: { LD_LIBRARY_PATH: "." } },
  "love-fast": { command: ["./game"], renderer: "OpenGL", env: { LD_LIBRARY_PATH: "." } },
  ebiten: { command: ["./game"], renderer: "OpenGL" },
  "ebiten-fast": { command: ["./game"], renderer: "OpenGL" },
  bevy: { command: ["./game"], renderer: "Vulkan" },
  "bevy-fast": { command: ["./game"], renderer: "Vulkan" },
  "godot-vulkan": { folder: "godot", command: ["./game", "--rendering-method", "forward_plus"], renderer: "Vulkan" },
  "godot-opengl": { folder: "godot", command: ["./game", "--rendering-method", "gl_compatibility"], renderer: "OpenGL" },
  "godot-fast-vulkan": { folder: "godot-fast", command: ["./game", "--rendering-method", "forward_plus"], renderer: "Vulkan" },
  "godot-fast-opengl": { folder: "godot-fast", command: ["./game", "--rendering-method", "gl_compatibility"], renderer: "OpenGL" },
  defold: { command: [`./${scene}.x86_64`], renderer: "OpenGL" },
};

const run = (command, ...args) => {
  try {
    return execFileSync(command, args, { encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] });
  } catch {
    return "";
  }
};

// The processes begun by pid, itself among them.
function processTree(pid) {
  const children = new Map();
  for (const line of run("ps", "-eo", "pid=,ppid=").trim().split("\n")) {
    const [child, parent] = line.trim().split(/\s+/).map(Number);
    children.set(parent, [...(children.get(parent) || []), child]);
  }
  const tree = [pid];
  for (let i = 0; i < tree.length; i++) tree.push(...(children.get(tree[i]) || []));
  return tree;
}

// The memory of the processes, in bytes, a page shared by several told once.
function measureMemory(pids) {
  let kilobytes = 0;
  for (const pid of pids)
    try {
      kilobytes += Number(fs.readFileSync(`/proc/${pid}/smaps_rollup`, "utf8").match(/^Pss:\s+(\d+)/m)[1]);
    } catch {}
  return kilobytes * 1024;
}

const isOnNvidia = (pids) => run("nvidia-smi").split("\n").some((line) => pids.some((pid) => line.split(/\s+/).includes(String(pid))));

// The size in pixels of the windows a process has, by X's own account.
function windowSizes(pids) {
  const ids = [...run("xwininfo", "-root", "-tree").matchAll(/^\s+(0x[0-9a-f]+) .*?(\d+)x(\d+)\+/gm)];
  const sizes = new Set();
  for (const [, id, w, h] of ids)
    if (Number(w) > 200 && pids.includes(Number(run("xprop", "-id", id, "_NET_WM_PID").split("=")[1]))) sizes.add(`${w}x${h}`);
  return [...sizes].join();
}

async function runDesktop(build) {
  const { folder = build, command, env, renderer } = DESKTOP[build];
  const cwd = path.join(builds, folder);
  const child = spawn(command[0], command.slice(1), { cwd, env: { ...process.env, ...env }, stdio: ["pipe", "pipe", "pipe"] });
  const controller = startController({ ...RULES, only: smoke ? SMOKE : 0 });
  const said = [];
  let memory = 0, onNvidia = false, size = "", libraries = "";
  child.stderr.on("data", (data) => said.push(String(data)));
  child.stdin.on("error", () => {});
  const lines = readline.createInterface({ input: child.stdout });
  lines.on("line", (line) => {
    if (!line.startsWith("BENCH")) return said.push(line);
    const next = controller.next(line.slice(6).split(",").filter(Boolean).map(Number));
    // Between two loads, while the program waits.
    if (controller.loads.length === 1) {
      const pids = processTree(child.pid);
      memory = measureMemory(pids);
      onNvidia = isOnNvidia(pids);
      size = windowSizes(pids);
      libraries = pids.map((pid) => { try { return fs.readFileSync(`/proc/${pid}/maps`, "utf8"); } catch { return ""; } }).join();
    }
    child.stdin.write(`${next}\n`);
  });
  if (smoke) setTimeout(() => takePicture(build), 5000);
  const timer = setTimeout(() => child.kill("SIGKILL"), LONGEST_RUN);
  const code = await new Promise((resolve) => child.on("close", (exit, signal) => resolve(signal || exit)));
  clearTimeout(timer);
  const drewThrough = { Vulkan: /libGLX_nvidia|libvulkan_lvp|libnvidia-glvkspirv|libvulkan/, OpenGL: /libnvidia-glcore|libgallium|swrast|libGLX_/ }[renderer].test(libraries);
  return { renderer, onNvidia, drewThrough, size, memory, code, said: said.join("\n").slice(-600), ...controller.result() };
}

// The whole display, which for a smoke is one of its own (smoke.sh), never the desktop somebody uses.
function takePicture(build) {
  fs.mkdirSync(pictures, { recursive: true });
  const xwd = execFileSync("xwd", ["-root", "-silent"], { maxBuffer: 1 << 28 });
  const [head, width, height, line, colors] = [0, 16, 20, 48, 76].map((at) => xwd.readUInt32BE(at));
  const rgba = Buffer.alloc(width * height * 4, 255);
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      const from = head + colors * 12 + y * line + x * 4, to = (y * width + x) * 4;
      [rgba[to], rgba[to + 1], rgba[to + 2]] = [xwd[from + 2], xwd[from + 1], xwd[from]];
    }
  fs.writeFileSync(path.join(pictures, `${build}.png`), encodePng(width, rgba, height));
}

const TYPES = { html: "text/html", js: "text/javascript", wasm: "application/wasm", png: "image/png", ttf: "font/ttf" };
function serve(folder) {
  const server = http.createServer((request, response) => {
    const name = decodeURIComponent(new URL(request.url, "http://x").pathname).replace(/^\/$/, "/index.html");
    fs.readFile(path.join(folder, name), (error, bytes) => {
      if (error) return response.writeHead(404).end();
      // Isolated, a page's clock steps by 5 us in place of 100.
      response.writeHead(200, {
        "content-type": TYPES[name.split(".").pop()] || "application/octet-stream",
        "cross-origin-opener-policy": "same-origin",
        "cross-origin-embedder-policy": "require-corp",
      }).end(bytes);
    });
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// In a page: hands the controller each load's times with how much further the GPU fell behind while they were measured. A
// frame handed to WebGPU is timed until the GPU is done with it, one every 20 ms. Where the last ones are not done when
// the load ends, the page is given the same load again, which is not measured, and a frame only where the GPU has caught up,
// so that no load is measured with another's frames before it.
function watchQueue(controller) {
  const SLACK = 100, SHORT = 50;
  let count = 0, started = 0, frames = [], waiting;
  if (window.GPUQueue) {
    const submit = GPUQueue.prototype.submit;
    GPUQueue.prototype.submit = function (...rest) {
      submit.apply(this, rest);
      const frame = { at: performance.now(), done: 0 };
      if (frames.length && frame.at - frames.at(-1).at < 20) return;
      frames.push(frame);
      this.onSubmittedWorkDone().then(() => (frame.done = performance.now()));
    };
    const request = window.requestAnimationFrame;
    window.requestAnimationFrame = (draw) => {
      const drawOnceNear = (time) => (waiting && isBehind() ? request.call(window, drawOnceNear) : draw(time));
      return request.call(window, drawOnceNear);
    };
  }
  const isBehind = () => {
    const oldest = frames.find((frame) => !frame.done);
    return oldest && performance.now() - oldest.at > SHORT;
  };
  const lastBefore = (time) => frames.findLast((frame) => frame.at <= time);
  function next(times) {
    const now = performance.now();
    const load = waiting || { times, first: lastBefore(started + controller.WARM_UP), last: frames.at(-1) };
    const late = load.first?.done ? load.first.done - load.first.at : 0;
    // The oldest frame not done tells how far behind the GPU is by now, at the least.
    const oldest = frames.find((frame) => !frame.done && frame.at <= load.last.at);
    if (oldest && (waiting || !load.first?.done || now - oldest.at > late + SLACK)) {
      waiting = load;
      return count;
    }
    const behind = waiting && load.first ? Math.max(0, load.last.done - load.last.at - late) : 0;
    waiting = undefined;
    frames = [];
    count = controller.next(load.times, behind);
    started = performance.now();
    return count;
  }
  return { next };
}

// breaks is the load at which the engine stopped with an error in a run before this one.
async function runWeb(build, breaks) {
  const { chromium } = require("playwright");
  const server = await serve(path.join(builds, build));
  const browser = await chromium.launch({ executablePath: "/usr/bin/google-chrome", headless: false, args: chromeFlags(build) });
  const said = [];
  let memory = 0, stoppedAt;
  try {
    const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
    page.on("pageerror", (error) => said.push(error.message));
    page.on("console", (message) => {
      if (message.text() === "BENCH first load done") {
        const pids = processTree(process.pid).filter((pid) => { try { return /--type=(renderer|gpu-process)/.test(fs.readFileSync(`/proc/${pid}/cmdline`, "utf8")); } catch { return false; } });
        memory = measureMemory(pids);
      } else if (message.type() === "error") said.push(message.text());
    });
    await page.addInitScript(`${startController}
      ${watchQueue}
      const controller = (window.benchController = startController(${JSON.stringify({ ...RULES, only: smoke ? SMOKE : 0, breaks })}));
      let asked = 0, threw = false;
      window.addEventListener("error", () => (threw = true));
      // An engine that threw and has asked for no load for longer than any takes draws no more.
      window.hasStopped = () => threw && performance.now() - asked > 30000 && controller.current();
      const queue = watchQueue(controller);
      window.benchNext = (times) => {
        asked = performance.now();
        const next = queue.next(typeof times === "string" ? times.split(",").filter(Boolean).map(Number) : [...times]);
        if (controller.loads.length === 1) console.log("BENCH first load done");
        if (next === 0) window.benchResult = controller.result();
        return next;
      };
      const getContext = HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
        const context = getContext.call(this, type, ...rest);
        if (!context || type === "2d") return context;
        this.renderer = { webgpu: "WebGPU", webgl2: "WebGL2", webgl: "WebGL" }[type] || type;
        if (type.startsWith("webgl")) this.adapter = context.getParameter(context.getExtension("WEBGL_debug_renderer_info").UNMASKED_RENDERER_WEBGL);
        return context;
      };
      if (window.GPU) {
        const requestAdapter = GPU.prototype.requestAdapter;
        GPU.prototype.requestAdapter = async function (...rest) {
          const adapter = await requestAdapter.apply(this, rest);
          window.webgpuAdapter = adapter ? adapter.info.vendor + " " + adapter.info.architecture : "none";
          return adapter;
        };
      }`);
    await page.goto(`http://127.0.0.1:${server.address().port}/`);
    if (smoke) {
      await page.waitForTimeout(5000);
      fs.mkdirSync(pictures, { recursive: true });
      await page.screenshot({ path: path.join(pictures, `${build}.png`) });
    }
    let failure = "";
    await page.waitForFunction(() => window.benchResult || window.hasStopped(), null, { timeout: smoke ? 90000 : LONGEST_RUN, polling: 1000 }).catch((error) => (failure = error.message.split("\n")[0]));
    if (!smoke) stoppedAt = await page.evaluate(() => !window.benchResult && window.hasStopped());
    // The page's own canvas: an engine may try a renderer on another first.
    const drawn = await page.evaluate(() => {
      const canvas = document.querySelector("canvas");
      return { renderer: canvas?.renderer, adapter: canvas?.adapter || window.webgpuAdapter, size: `${canvas?.width}x${canvas?.height}`, result: benchController.result() };
    });
    if (!stoppedAt) return { ...(breaks && { breaks }), renderer: drawn.renderer, adapter: drawn.adapter, onNvidia: /nvidia/i.test(drawn.adapter), size: drawn.size, memory, code: failure || 0, said: said.join("\n").slice(-600), ...drawn.result };
  } finally {
    await browser.close();
    server.close();
  }
  console.log(`     ${build} stopped at ${stoppedAt}: ${said.at(-1)}`);
  return runWeb(build, stoppedAt);
}

const sorted = (list) => list.toSorted((a, b) => a - b);
const mean = ({ times, behind = 0 }) => (times.reduce((sum, time) => sum + time, 0) + behind) / times.length;
const quantile = (times, q) => sorted(times)[Math.min(times.length - 1, Math.floor(times.length * q))];

(async () => {
  const every = platform === "desktop" ? Object.keys(DESKTOP).filter((b) => fs.existsSync(path.join(builds, DESKTOP[b].folder || b))) : fs.readdirSync(builds).sort();
  const measured = [];
  let failed = false;
  // Every build once, then again, so that what changes with time falls on all alike.
  for (let n = 0; n < runs; n++)
    for (const build of named.length ? named : every) {
      const found = await (platform === "desktop" ? runDesktop : runWeb)(build).catch((error) => ({ code: error.message, loads: [], held: 0 }));
      const first = found.loads[0];
      const isGood = found.loads.some((load) => load.times.length > 0) && found.code === 0 && found.size === "1920x1080" && (smoke || (found.onNvidia && found.drewThrough !== false));
      failed ||= !isGood;
      measured.push({ build, run: n + 1, good: isGood, ...found });
      console.log(`${isGood ? "ok  " : "BAD "} ${build} run ${n + 1}: ${found.renderer} ${found.adapter || ""} ${found.size}, loads ${found.loads.length}, ` +
        (smoke ? `frames ${first?.times.length}` : `held ${found.held}, at ${first?.count}: ${BY} ${first && (BY === "mean" ? mean(first).toFixed(3) : quantile(first.times, 0.5))} ms, p99 ${first && quantile(first.times, 0.99)} ms, ${Math.round(found.memory / 1e6)} MB`) +
        (found.still ? `, still ${quantile(found.still.times, 0.5)} ms` : "") +
        (isGood ? "" : ` | code ${found.code}, nvidia ${found.onNvidia}, library ${found.drewThrough} | ${found.said}`));
    }
  if (!smoke) writeResult({ ...startResult(`${platform}-speed`, scene), versions: engineVersions(), shared: SHARED, by: BY, runs: measured });
  if (failed) process.exitCode = 1;
})();
