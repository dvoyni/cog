// node desktop_sizes.js <scene>: the size of each engine's Linux build of a scene, as build_desktop.sh left it: every
// file a player gets, as it is and in one tar by gzip -9 and by zstd at 19. A new file in results/ keeps it all.

const { execSync } = require("child_process");
const fs = require("fs");
const path = require("path");

const { engineVersions, startResult, writeResult } = require("./common.js");

const scene = process.argv[2];
if (!scene) throw new Error("name a scene, such as sprites");
const builds = path.join(__dirname, "../../zig-out/bench-engines/desktop", scene);

const count = (command) => Number(execSync(command, { shell: "/bin/bash", encoding: "utf8", maxBuffer: 1 << 28 }));
const sizes = fs.readdirSync(builds).sort().map((name) => {
  const folder = path.join(builds, name);
  const files = fs.readdirSync(folder, { recursive: true }).filter((file) => fs.statSync(path.join(folder, file)).isFile())
    .map((file) => ({ file, raw: fs.statSync(path.join(folder, file)).size }));
  const tar = `tar c --sort=name -C '${folder}' .`;
  return { name, raw: files.reduce((sum, file) => sum + file.raw, 0), gzip: count(`${tar} | gzip -9 | wc -c`), zstd: count(`${tar} | zstd -19 -T0 -q | wc -c`), files };
}).sort((a, b) => a.raw - b.raw);
writeResult({ ...startResult("desktop-sizes", scene), versions: engineVersions(), sizes });
console.log("| Engine | MB | gzip, MB | zstd, MB |\n|---|---|---|---|");
for (const s of sizes) console.log(`| ${s.name} | ${[s.raw, s.gzip, s.zstd].map((n) => (n / 1e6).toFixed(1)).join(" | ")} |`);
