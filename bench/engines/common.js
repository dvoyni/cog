// What the benchmark's scripts share: Chrome's flags for an engine, the versions of all, and the files of results.

const { execFileSync } = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const root = path.join(__dirname, "../..");
const run = (command, ...args) => execFileSync(command, args, { cwd: root, encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] }).trim();

// The builds that draw through WebGPU; the others through WebGL.
const usesWebGPU = (build) => /^cog\b/.test(build) || build.endsWith("-webgpu");

// The frame cap off for all. WebGPU needs Chrome's Vulkan on Linux, or a software renderer answers it, and WebGL must
// not have it, or some engines wait for the display in every frame. The scale is 1 whatever the display's, since an
// engine whose canvas follows it, as Bevy's does, would draw four times the pixels of the others at a scale of 2.
function chromeFlags(build) {
  const flags = ["--disable-frame-rate-limit", "--disable-gpu-vsync", "--force-device-scale-factor=1"];
  if (usesWebGPU(build)) flags.push("--enable-unsafe-webgpu", "--enable-features=Vulkan");
  return flags;
}

function engineVersions() {
  const engines = process.env.BENCH_ENGINES || path.join(os.homedir(), "Projects/bench-engines");
  const packages = JSON.parse(fs.readFileSync(path.join(__dirname, "package.json"), "utf8"));
  return {
    cog: run("git", "describe", "--always", "--dirty"),
    zig: run("zig", "version"),
    godot: run("godot", "--version"),
    ebiten: fs.readFileSync(path.join(__dirname, "empty/ebiten/go.mod"), "utf8").match(/ebiten\/v2 v(\S+)/)[1],
    go: run("go", "env", "GOVERSION"),
    bevy: fs.readFileSync(path.join(__dirname, "empty/bevy/Cargo.toml"), "utf8").match(/"=(\S+?)"/)[1],
    raylib: run("git", "-C", path.join(engines, "raylib/src"), "describe", "--tags", "--always"),
    emscripten: run("emcc", "--version").match(/\d+\.\d+\.\d+/)[0],
    defold: run("java", "-jar", path.join(engines, "defold/bob.jar"), "--version").match(/version: (\S+)/)[1],
    pixi: packages.dependencies["pixi.js"],
    phaser: packages.dependencies.phaser,
    chrome: run("google-chrome", "--version").match(/[\d.]+/)[0],
  };
}

function startResult(kind, scene) {
  const now = new Date();
  return {
    kind,
    scene,
    date: now.toISOString(),
    machine: { cpu: os.cpus()[0].model.trim(), threads: os.cpus().length, os: `${os.type()} ${os.release()}` },
  };
}

// A new file each time, named by its time: none is ever written over.
function writeResult(result) {
  const folder = path.join(__dirname, "results");
  fs.mkdirSync(folder, { recursive: true });
  const name = `${result.date.slice(0, 19).replaceAll(":", "")}-${result.kind}-${result.scene}.json`;
  fs.writeFileSync(path.join(folder, name), JSON.stringify(result, null, 1) + "\n", { flag: "wx" });
  console.error(`kept in results/${name}`);
}

module.exports = { chromeFlags, engineVersions, startResult, usesWebGPU, writeResult };
