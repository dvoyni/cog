// node tables.js <scene>: the scene's tables, from results/, for each build the newest file with good runs of it: its speed on desktop and on the
// web, each engine beside the size of the very build measured. An engine's row is the middle of its runs by the load
// held. Of an engine with two renderers the faster is in the main table; the other, the fast ways an engine's docs
// give are in the one below it.

const fs = require("fs");
const path = require("path");

const scene = process.argv[2];
if (!scene) throw new Error("name a scene, such as sprites");
const folder = path.join(__dirname, "results");
const newest = (kind) => {
  const name = fs.readdirSync(folder).filter((file) => file.endsWith(`-${kind}-${scene}.json`)).sort().pop();
  return name && { name, ...JSON.parse(fs.readFileSync(path.join(folder, name), "utf8")) };
};

// Builds of cog's once measured and no longer made: their rows are in PROGRESS.md.
const RETIRED = ["cog-before", "cog-oz", "cog-oz-wasm-opt"];

// The newest good runs of each build still made, and the files they are from.
function newestRuns(kind) {
  const runs = new Map(), names = new Set();
  let shared, by;
  for (const file of fs.readdirSync(folder).filter((name) => name.endsWith(`-${kind}-${scene}.json`)).sort().reverse()) {
    const result = JSON.parse(fs.readFileSync(path.join(folder, file), "utf8"));
    shared ??= result.shared;
    by ??= result.by ?? "median";
    for (const [build, found] of Map.groupBy(result.runs.filter((run) => run.good && !RETIRED.includes(run.build)), (run) => run.build))
      if (!runs.has(build)) {
        runs.set(build, found);
        names.add(file);
      }
  }
  return runs.size && { runs, shared, by, name: [...names].join(", ") };
}

const NAMES = { cog: "cog", raylib: "raylib", love: "LÖVE", ebiten: "Ebitengine", bevy: "Bevy", godot: "Godot", defold: "Defold", pixi: "PixiJS", phaser: "Phaser" };
const WAYS = {
  "love-fast": "SpriteBatch", "raylib-fast": "one batch", "ebiten-fast": "DrawTrianglesShader32", "bevy-fast": "Material2d and MeshTag",
  "godot-fast": "RenderingServer", "pixi-fast": "ParticleContainer", "cog-fast": "sRGB numbers blended",
  ...(scene === "text" && { "love-fast": "Text objects" }),
  ...(scene === "game" && { "godot-fast": "CPUParticles2D" }),
};
const LOADS = { effects: "Glows", text: "Characters", game: "People" }[scene] || "Sprites";

// What each engine's glyphs are in Text: a distance field, or pictures of the characters at their size.
const GLYPHS = scene === "text" && (({ engine }) => (["cog", "defold"].includes(engine) ? "SDF" : "bitmap"));

// What a build blends a glow, a character or a particle with what is under it as: linear light, its target sRGB, or the sRGB numbers as they stand.
const BLENDING = ["effects", "text", "game"].includes(scene) && (({ engine, plain }) => (["cog", "bevy"].includes(engine) && plain !== "cog-fast" ? "linear" : "sRGB"));

const quantile = (times, q) => times.toSorted((a, b) => a - b)[Math.min(times.length - 1, Math.floor(times.length * q))];
const mean = ({ times, behind = 0 }) => (times.reduce((sum, time) => sum + time, 0) + behind) / times.length;
const thousands = (n) => String(n).replace(/\B(?=(\d{3})+$)/g, " ");

function readRows(speed, sizes, platform) {
  return [...speed.runs].map(([build, runs]) => {
    runs.sort((a, b) => a.held - b.held);
    const middle = runs[runs.length >> 1];
    const shared = middle.loads.find((load) => load.count === speed.shared);
    const plain = build.replace(/-(vulkan|opengl|webgpu|webgl2)$/, "");
    const size = sizes?.sizes.find((s) => s.name === (platform === "web" ? build : plain));
    return {
      build, plain, engine: plain.split("-")[0], renderer: middle.renderer, held: middle.held, runs: runs.length,
      spread: runs.length > 1 ? (runs.at(-1).held - runs[0].held) / middle.held : 0,
      typical: speed.by === "mean" ? mean(shared) : quantile(shared.times, 0.5), p99: quantile(shared.times, 0.99), still: middle.still && quantile(middle.still.times, 0.5), memory: middle.memory,
      size: size && (platform === "web" ? `${(size.brotli / 1000).toFixed(size.brotli < 1e5 ? 1 : 0)} KB` : `${(size.raw / 1e6).toFixed(1)} MB`),
    };
  }).sort((a, b) => b.held - a.held);
}

function printRows(rows, platform, shared, by) {
  console.log(`| Engine | ${platform === "web" ? "Web renderer" : "Renderer"} |${BLENDING ? " Blending |" : ""} ${GLYPHS ? "Glyphs | " : ""}${LOADS} held at 60 fps | ${by === "mean" ? "Mean" : "Median"} at ${thousands(shared)}, ms | p99, ms |${GLYPHS ? " Still page, median, ms |" : ""} Memory, MB | Build${platform === "web" ? ", brotli" : ""} |`);
  console.log(`|---|---|---|---|---|---|---|${BLENDING ? "---|" : ""}${GLYPHS ? "---|---|" : ""}`);
  for (const r of rows) {
    const name = NAMES[r.engine] + (WAYS[r.plain] ? `, ${WAYS[r.plain]}` : "");
    const cells = [name, r.renderer, ...(BLENDING ? [BLENDING(r)] : []), ...(GLYPHS ? [GLYPHS(r)] : []), thousands(r.held), r.typical?.toFixed(1) ?? "no frame", r.p99?.toFixed(1) ?? "no frame", ...(GLYPHS ? [r.still?.toFixed(2) ?? "?"] : []), Math.round(r.memory / 1e6), r.size ?? "?"];
    console.log(`| ${cells.map((cell) => (r.build === "cog" ? `**${cell}**` : cell)).join(" | ")} |`);
  }
}

for (const platform of ["desktop", "web"]) {
  const speed = newestRuns(`${platform}-speed`), sizes = newest(`${platform}-sizes`);
  if (!speed) continue;
  const rows = readRows(speed, sizes, platform);
  const main = [], rest = [];
  for (const row of rows) (WAYS[row.plain] || main.some((r) => r.engine === row.engine) ? rest : main).push(row);
  console.log(`## ${platform === "web" ? "Web" : "Desktop"}\n`);
  printRows(main, platform, speed.shared, speed.by);
  const others = main.filter((r) => r.engine !== "cog").map((r) => r.held).sort((a, b) => a - b);
  const middle = others.length % 2 ? others[others.length >> 1] : (others[others.length / 2 - 1] + others[others.length / 2]) / 2;
  const cog = main.find((r) => r.engine === "cog");
  if (cog) console.log(`\nThe median of the others holds ${thousands(Math.round(middle))}; cog holds ${(cog.held / middle).toFixed(2)} times that, and is ${main.indexOf(cog) + 1} of ${main.length}.`);
  if (rest.length) {
    console.log("\nOther renderers, and the fast ways:\n");
    printRows(rest, platform, speed.shared, speed.by);
  }
  const apart = rows.filter((r) => r.spread > 0.1);
  if (apart.length) console.log(`\nRuns over 10 % apart: ${apart.map((r) => `${r.build} ${Math.round(r.spread * 100)} %`).join(", ")}.`);
  console.log(`\nFrom ${speed.name}${sizes ? ` and ${sizes.name}` : ""}.\n`);
}
