// Vite's config for PixiJS' custom builds: one page's script, minified, its renderer the one RENDERER_FILE names.
import path from "node:path";

const { ENTRY, OUT, MODULES, RENDERER_FILE } = process.env;

export default {
  root: path.dirname(ENTRY),
  logLevel: "warn",
  resolve: {
    alias: [
      { find: "renderer", replacement: RENDERER_FILE },
      { find: /^pixi\.js$/, replacement: path.join(MODULES, "pixi.js/lib/index.mjs") },
      { find: /^pixi\.js\/filters$/, replacement: path.join(MODULES, "pixi.js/lib/filters/init.mjs") },
      { find: /^pixi\.js\/(.*)$/, replacement: path.join(MODULES, "pixi.js/lib/scene/$1/init.mjs") },
    ],
  },
  build: {
    target: "esnext",
    outDir: OUT,
    emptyOutDir: false,
    modulePreload: false,
    rollupOptions: {
      input: ENTRY,
      output: { entryFileNames: "game.js", chunkFileNames: "[name]-[hash].js" },
    },
  },
};
