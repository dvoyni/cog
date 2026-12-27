// The minifier of cog.js, which `zig build minify-js` runs (architecture.md, Repository):
//
//     node minify.js <cog.js> <cog.min.js>
//
// It writes cog.js, joined by cog's build, minified by terser, its names shortened but for its exports and its
// properties, which `zig build minify-js` copies over the committed src/cog.min.js. It takes the pinned terser alone,
// since another release may write other bytes and CI, minifying it again, compares them with the committed ones.
// terser comes from where node finds it: NODE_PATH names its node_modules.

"use strict";

const fs = require("node:fs");

// The terser release whose output is committed.
const terserVersion = "5.51.4";

function loadTerser() {
  const toInstall =
    `install it with npm install --prefix <folder> terser@${terserVersion} and set NODE_PATH to <folder>/node_modules`;
  let version;
  try {
    version = require("terser/package.json").version;
  } catch (error) {
    if (error.code !== "MODULE_NOT_FOUND") throw error;
    console.error(`zig build minify-js: node finds no terser: ${toInstall}`);
    return null;
  }
  if (version !== terserVersion) {
    console.error(`zig build minify-js: node finds terser ${version}, not ${terserVersion}, whose output is committed: ${toInstall}`);
    return null;
  }
  return require("terser");
}

async function main() {
  const [source, output] = process.argv.slice(2);
  if (!source || !output) {
    console.error("usage: node minify.js <cog.js> <cog.min.js>");
    return 2;
  }
  const terser = loadTerser();
  if (!terser) return 1;
  // A module's top-level names are its own, so they are shortened too.
  const { code } = await terser.minify(fs.readFileSync(source, "utf8"), { module: true });
  fs.writeFileSync(output, `${code}\n`);
  return 0;
}

main().then((code) => (process.exitCode = code));
