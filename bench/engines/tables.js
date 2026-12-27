// node tables.js <scene>: the scene's tables, from results/ (rows.js): its speed on desktop and on the web, each engine
// beside the size of the very build measured.

const { readScene, thousands } = require("./rows.js");

const scene = process.argv[2];
if (!scene) throw new Error("name a scene, such as sprites");
const { on } = readScene(scene);

for (const platform of ["desktop", "web"]) {
  const found = on(platform);
  if (!found) continue;
  const { rows, main, rest, middle, from, table } = found;
  console.log(`## ${platform === "web" ? "Web" : "Desktop"}\n`);
  console.log(table(main));
  const cog = main.find((r) => r.engine === "cog");
  if (cog) console.log(`\nThe median of the others holds ${thousands(Math.round(middle))}; cog holds ${(cog.held / middle).toFixed(2)} times that, and is ${main.indexOf(cog) + 1} of ${main.length}.`);
  if (rest.length) {
    console.log("\nOther renderers, and the fast ways:\n");
    console.log(table(rest));
  }
  const apart = rows.filter((r) => r.spread > 0.1);
  if (apart.length) console.log(`\nRuns over 10 % apart: ${apart.map((r) => `${r.build} ${Math.round(r.spread * 100)} %`).join(", ")}.`);
  console.log(`\nFrom ${from.join(" and ")}.\n`);
}
