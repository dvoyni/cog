// node comparison.js: brings docs/engine-comparison.md up to date with results/. Its charts are drawn again into
// docs/engine-comparison/, one for each scene and platform, each for GitHub's light and dark themes; and what stands
// between a comment naming a part of the page and the comment "end" after it is written again: the summary, the sizes,
// each scene's tables and the links to its sources. The words around them are written by hand.

const fs = require("fs");
const path = require("path");

const { readScene, thousands } = require("./rows.js");

const docs = path.join(__dirname, "../../docs");
const page = path.join(docs, "engine-comparison.md");
const pictures = path.join(docs, "engine-comparison");

const SCENES = { sprites: "Sprites", shaders: "Shaders", effects: "Effects", text: "Text", game: "The small game" };
const PLATFORMS = { desktop: "Linux desktop", web: "Web, in Chrome" };

// cog is in colour and every other engine grey, a fast way lighter than an engine's own.
const THEMES = {
  light: { surface: "#ffffff", text: "#191919", dim: "#666666", axis: "#c2c2c2", cog: "#257de0", cogFast: "#9dc4f2", other: "#8f8f8f", otherFast: "#cfcfcf" },
  dark: { surface: "#0d1117", text: "#efefef", dim: "#9c9c9c", axis: "#474747", cog: "#338ced", cogFast: "#295f9c", other: "#9a9a9a", otherFast: "#555555" },
};

const isFast = (row) => row.plain.endsWith("-fast");
const escape = (text) => text.replaceAll("&", "&amp;").replaceAll("<", "&lt;");

// The rows a chart shows: every engine's own way, and its fast way by the faster of its renderers, most held first.
function chosen({ main, rest }) {
  const fast = rest.filter((row, i) => isFast(row) && rest.findIndex((other) => other.plain === row.plain) === i);
  return [...main, ...fast].sort((a, b) => b.held - a.held);
}

// A chart as SVG: a bar for each row from zero, as long as what it holds.
function drawChart(scene, platform, rows, { nameOf, loads, isLinear }, colors) {
  const width = 860, left = 320, right = 80, top = 78, step = 27, bar = 16;
  const height = top + rows.length * step + 12;
  const most = Math.max(...rows.map((row) => row.held));
  const title = `${SCENES[scene]}: ${loads.toLowerCase()} held at 60 frames a second`;
  const parts = [
    `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}" role="img" font-family="system-ui, -apple-system, 'Segoe UI', 'Noto Sans', Helvetica, Arial, sans-serif" font-size="13">`,
    `<title>${escape(title)}. ${PLATFORMS[platform]}. ${rows.map((row) => `${escape(nameOf(row))} ${thousands(row.held)}`).join("; ")}.</title>`,
    `<rect width="${width}" height="${height}" fill="${colors.surface}"/>`,
    `<text x="12" y="24" font-size="16" font-weight="600" fill="${colors.text}">${escape(title)}</text>`,
    `<text x="12" y="45" fill="${colors.dim}">${PLATFORMS[platform]}. More is better.</text>`,
  ];
  // The key: a square and a word for each colour the chart has.
  const keys = [[colors.cog, "cog"], [colors.other, "another engine"], ...(rows.some((row) => isFast(row) && row.engine !== "cog") ? [[colors.otherFast, "its fast way"]] : []),
    ...(rows.some((row) => row.plain === "cog-fast") ? [[colors.cogFast, "cog's fast way"]] : [])];
  let at = left;
  for (const [color, word] of keys) {
    parts.push(`<rect x="${at}" y="35" width="11" height="11" rx="2" fill="${color}"/><text x="${at + 17}" y="45" fill="${colors.dim}">${word}</text>`);
    at += 34 + word.length * 7;
  }
  rows.forEach((row, i) => {
    const y = top + i * step, long = Math.max(1, (row.held / most) * (width - left - right)), round = Math.min(4, long);
    const fill = row.engine === "cog" ? (isFast(row) ? colors.cogFast : colors.cog) : isFast(row) ? colors.otherFast : colors.other;
    const weight = row.build === "cog" ? ' font-weight="600"' : "";
    parts.push(
      `<text x="${left - 10}" y="${y + 13}" text-anchor="end" fill="${colors.text}"${weight}>${escape(nameOf(row))}<tspan fill="${colors.dim}" font-weight="400" font-size="11" dx="6">${row.renderer}${isLinear(row) ? ", linear light" : ""}</tspan></text>`,
      `<path d="M${left} ${y}h${(long - round).toFixed(1)}q${round} 0 ${round} ${round}v${bar - 2 * round}q0 ${round} ${-round} ${round}h${(round - long).toFixed(1)}z" fill="${fill}"/>`,
      `<text x="${(left + long + 7).toFixed(1)}" y="${y + 13}" fill="${colors.text}"${weight}>${thousands(row.held)}</text>`);
  });
  parts.push(`<path d="M${left} ${top - 6}V${height - 8}" stroke="${colors.axis}"/>`, "</svg>");
  return parts.join("\n") + "\n";
}

const parts = {};
const summary = ["| Scene | Platform | cog holds | Place | First of the others | The others' median | cog to it |", "|---|---|---|---|---|---|---|"];
const builds = {}; // by scene, each engine's own web build's size

fs.mkdirSync(pictures, { recursive: true });
for (const [scene, title] of Object.entries(SCENES)) {
  const read = readScene(scene);
  for (const platform of Object.keys(PLATFORMS)) {
    const found = read.on(platform);
    const { main, rest, middle, table } = found;
    for (const [theme, colors] of Object.entries(THEMES))
      fs.writeFileSync(path.join(pictures, `${scene}-${platform}-${theme}.svg`), drawChart(scene, platform, chosen(found), read, colors));
    const cog = main.find((row) => row.engine === "cog"), first = main.find((row) => row.engine !== "cog");
    summary.push(`| ${title} | ${platform} (${cog.renderer}) | **${thousands(cog.held)}** | ${main.indexOf(cog) + 1} of ${main.length} | ${read.nameOf(first)} (${first.renderer}), ${thousands(first.held)} | ${thousands(Math.round(middle))} | ${(cog.held / middle).toFixed(2)} times |`);
    parts[`${scene} ${platform}`] = [table(main), ...(rest.length ? ["Other renderers, and the fast ways:", table(rest)] : [])].join("\n\n");
    if (platform === "web") builds[scene] = Object.fromEntries(main.map((row) => [read.nameOf(row), row.size]));
  }
  const sources = fs.readdirSync(path.join(__dirname, scene), { withFileTypes: true }).filter((entry) => entry.isDirectory()).map((entry) => `[${entry.name}](../bench/engines/${scene}/${entry.name}/)`);
  parts[`${scene} sources`] = `Sources: ${sources.join(", ")}.`;
}
parts.summary = summary.join("\n");

// The empty game has no speed: its sizes are read by themselves, the smaller of an engine's two.
const empty = JSON.parse(fs.readFileSync(path.join(__dirname, "results", fs.readdirSync(path.join(__dirname, "results")).filter((name) => name.endsWith("-web-sizes-empty.json")).sort().pop()), "utf8")).sizes;
const kilobytes = (bytes) => `${bytes < 1e5 ? (bytes / 1000).toFixed(1) : thousands(Math.round(bytes / 1000))} KB`;
const spaced = (size) => size.replace(/^\d+(?= )/, thousands);
const ids = { raylib: "raylib", PixiJS: "pixi", Phaser: "phaser", cog: "cog", Defold: "defold", Bevy: "bevy", Ebitengine: "ebiten", Godot: "godot" };
const smallest = (name) => Math.min(...empty.filter((size) => size.name.split("-")[0] === ids[name]).map((size) => size.brotli));
parts.sizes = [`| Engine | Empty | ${Object.values(SCENES).join(" | ")} |`, `|---|---|${"---|".repeat(Object.keys(SCENES).length)}`,
  ...Object.keys(ids).sort((a, b) => smallest(a) - smallest(b)).map((name) => {
    const cells = [name, kilobytes(smallest(name)), ...Object.keys(SCENES).map((scene) => spaced(builds[scene][name]))];
    return `| ${cells.map((cell) => (name === "cog" ? `**${cell}**` : cell)).join(" | ")} |`;
  })].join("\n");

let text = fs.readFileSync(page, "utf8");
for (const [name, part] of Object.entries(parts)) {
  const begin = `<!-- ${name} -->\n`, at = text.indexOf(begin);
  if (at < 0) throw new Error(`the page has no part named ${name}`);
  const end = text.indexOf("<!-- end -->", at);
  text = `${text.slice(0, at)}${begin}\n${part}\n\n${text.slice(end)}`;
}
// A number is never broken over two lines, nor parted from its unit.
fs.writeFileSync(page, text.replace(/(\d) (?=\d{3}(?!\d)|KB|MB|times)/g, "$1\u00a0"));
