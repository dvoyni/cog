# cog beside other 2D engines

The same scenes in cog and in the engines a game's author would otherwise pick, for the size of their builds and their speed. The rules, and why each is as it is, are in the map, [cog: its 2D speed beside other engines, measured, raised and published](https://github.com/dvoyni/cog/issues/2083), and the ticket on [what the scenes hold, and how a run is measured and kept](https://github.com/dvoyni/cog/issues/2086).

- `empty/` is the smallest scene: one sprite, read from a PNG, in the middle of 1920 by 1080. Each scene is a folder like it, with one for each engine: its source, its page, and the options its build takes for that scene, so that an engine holds what the scene needs and no more.
- `build_web.sh <scene> [engine ...]` makes each engine's web build of a scene, as small as the engine's own docs lead to with its source unpatched, into `zig-out/bench-engines/web/<scene>/`. What is done for each engine is written there beside it.
- `sizes.js <scene>` opens each of those in Chrome, checks that it draws the sprite in a canvas of 1920 by 1080, and counts every file its page asks for: `node sizes.js empty`, with `NODE_PATH` where Playwright is.
- A table of web numbers names the renderer beside each engine, WebGPU, WebGL2 or WebGL, as the page itself asked for it.
- `results/` holds what every run found, a new file each time, none ever written over.

## What it needs

Linux on x86_64, cog's own Zig, Google Chrome, node with Playwright, and:

- from Homebrew: `godot`, `rustup`, `wasm-bindgen`, `binaryen`, `emscripten`, `scons`, `go` and `openjdk@25`, and `rustup target add wasm32-unknown-unknown`; `wasm-bindgen` is the version `empty/bevy/Cargo.toml` pins;
- in a folder of the engines' own files, `~/Projects/bench-engines`, or where `BENCH_ENGINES` says: `defold/bob.jar` of Defold 1.14.2, `raylib/src`, a clone of raylib at `6.2`, and `godot/src`, one of Godot at `4.8-stable`. The builds are kept there too, in `build/`, about 4 GB of them.

PixiJS, Phaser and their bundlers come from npm, as `package.json` says. Defold's build sends `game.appmanifest` to Defold's own server, `build.defold.com`, which links an engine without what it names: its tools do so whenever a game has one.
