// node sizes.js <scene>: the size of each engine's web build of a scene, as build_web.sh left it in
// zig-out/bench-engines/web/<scene>/. Each is opened in Chrome, at 1920 by 1080, and what counts is every file its page
// asks for, each raw, by gzip -9 and by brotli at 11, its highest; the page has to draw the scene, in a canvas of that
// size, or it does not count. A new file in results/ keeps it all, and the table is printed, each engine with the
// renderer its page draws through. It needs Playwright, as test-web does, and Google Chrome.

const fs = require("fs");
const http = require("http");
const path = require("path");
const { promisify } = require("util");
const zlib = require("zlib");
const { chromium } = require("playwright");

const { chromeFlags, engineVersions, startResult, writeResult } = require("./common.js");

const TYPES = { html: "text/html", js: "text/javascript", wasm: "application/wasm", png: "image/png" };
const gzip = promisify(zlib.gzip);
const brotli = promisify(zlib.brotliCompress);

const scene = process.argv[2];
if (!scene) throw new Error("name a scene, such as empty");
const builds = path.join(__dirname, "../../zig-out/bench-engines/web", scene);

function serve(folder, asked) {
  const server = http.createServer((request, response) => {
    const name = decodeURIComponent(new URL(request.url, "http://x").pathname).replace(/^\/$/, "/index.html");
    fs.readFile(path.join(folder, name), (error, bytes) => {
      if (error) {
        asked.missing.push(name);
        response.writeHead(404).end();
        return;
      }
      asked.files.set(name, bytes);
      response.writeHead(200, { "content-type": TYPES[name.split(".").pop()] || "application/octet-stream" }).end(bytes);
    });
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// How many pixels of the picture are the scene's: the empty scene's are its sprite's orange, and the game's its grass's
// green, which no engine's page has, and another's any bright ones on black, which no page shows before its engine
// draws; a glow alone is dim.
function countScenePixels(page, picture) {
  return page.evaluate(async ([data, scene, bright]) => {
    const image = await createImageBitmap(await (await fetch(data)).blob());
    const canvas = new OffscreenCanvas(image.width, image.height);
    const context = canvas.getContext("2d");
    context.drawImage(image, 0, 0);
    const { data: p } = context.getImageData(0, 0, image.width, image.height);
    let count = 0, black = 0;
    for (let i = 0; i < p.length; i += 4) {
      if (p[i] + p[i + 1] + p[i + 2] === 0) black++;
      if (scene === "empty") count += p[i] > 245 && p[i + 1] > 110 && p[i + 1] < 252 && p[i + 2] > 30 && p[i + 2] < 180;
      else if (scene === "game") count += p[i + 1] > 80 && p[i + 1] > p[i] * 1.4 && p[i + 1] > p[i + 2] * 1.4;
      else count += p[i] + p[i + 1] + p[i + 2] > bright;
    }
    return ["empty", "game"].includes(scene) || black > p.length / 8 ? count : 0;
  }, [`data:image/png;base64,${picture.toString("base64")}`, scene, scene === "effects" ? 30 : 300]);
}

async function sizeOf(name) {
  const asked = { files: new Map(), missing: [] };
  const server = await serve(path.join(builds, name), asked);
  const browser = await chromium.launch({ executablePath: "/usr/bin/google-chrome", headless: false, args: chromeFlags(name) });
  const errors = [];
  let pixels = 0, canvas = "", renderer = "";
  try {
    const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
    page.on("pageerror", (error) => errors.push(error.message));
    page.on("console", (message) => message.type() === "error" && errors.push(message.text()));
    // What each canvas draws through, as the engine asked for it.
    await page.addInitScript((count) => {
      window.benchNext = () => count; // a small load for good, where the scene asks for one (controller.js)
      const getContext = HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
        const context = getContext.call(this, type, ...rest);
        if (context) this.renderer = { webgpu: "WebGPU", webgl2: "WebGL2", webgl: "WebGL" }[type] || type;
        return context;
      };
    }, { effects: 20, game: 60 }[scene] || 2000);
    await page.goto(`http://127.0.0.1:${server.address().port}/`);
    // Up to 15 s for the scene, then a moment for whatever is fetched late.
    for (let i = 0; i < 30 && pixels < 1000; i++) {
      await page.waitForTimeout(500);
      pixels = await countScenePixels(page, await page.screenshot());
    }
    await page.waitForTimeout(1000);
    renderer = await page.evaluate(() => [...document.querySelectorAll("canvas")].map((c) => c.renderer).join());
    canvas = await page.evaluate(() => [...document.querySelectorAll("canvas")].map((c) => `${c.width}x${c.height}`).join());
  } finally {
    await browser.close();
    server.close();
  }
  const files = await Promise.all([...asked.files].map(async ([file, bytes]) => ({
    file,
    raw: bytes.length,
    gzip: (await gzip(bytes, { level: 9 })).length,
    brotli: (await brotli(bytes, { params: { [zlib.constants.BROTLI_PARAM_QUALITY]: 11, [zlib.constants.BROTLI_PARAM_SIZE_HINT]: bytes.length } })).length,
  })));
  const total = (kind) => files.reduce((sum, file) => sum + file[kind], 0);
  return { name, renderer, drew: pixels >= 1000 && canvas === "1920x1080", canvas, pixels, raw: total("raw"), gzip: total("gzip"), brotli: total("brotli"), files, missing: asked.missing, errors };
}

(async () => {
  const names = fs.readdirSync(builds).sort();
  const sizes = [];
  const next = async () => {
    for (let name; (name = names.shift()); ) sizes.push(await sizeOf(name).catch((error) => ({ name, drew: false, errors: [error.message] })));
  };
  await Promise.all([next(), next(), next(), next()]);
  sizes.sort((a, b) => a.brotli - b.brotli);
  // A build that draws nothing says nothing of its engine: the run is not kept.
  if (sizes.every((s) => s.drew)) writeResult({ ...startResult("web-sizes", scene), versions: engineVersions(), sizes });

  const kilobytes = (bytes) => (bytes / 1000).toFixed(bytes < 1e5 ? 1 : 0);
  console.log("| Engine | Web renderer | brotli, KB | gzip, KB | raw, KB |\n|---|---|---|---|---|");
  for (const s of sizes) {
    if (s.drew) console.log(`| ${s.name.replace(/-web.*/, "")} | ${s.renderer} | ${kilobytes(s.brotli)} | ${kilobytes(s.gzip)} | ${kilobytes(s.raw)} |`);
    else console.log(`| ${s.name} | ${s.renderer} | drew nothing: ${(s.errors || []).join("; ").slice(0, 200)} missing ${s.missing}, pixels ${s.pixels}, canvas ${s.canvas} | | |`);
  }
  if (sizes.some((s) => !s.drew)) process.exitCode = 1;
})();
