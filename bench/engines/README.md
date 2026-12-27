# cog beside other 2D engines

The same scenes in cog and in the engines a game's author would otherwise pick, for the size of their builds and their speed. The rules, and why each is as it is, are in the map, [cog: its 2D speed beside other engines, measured, raised and published](https://github.com/dvoyni/cog/issues/2083), and the ticket on [what the scenes hold, and how a run is measured and kept](https://github.com/dvoyni/cog/issues/2086).

- `empty/` is the smallest scene: one sprite, read from a PNG, in the middle of 1920 by 1080. Each scene is a folder like it, with one for each engine: its source, its page, and the options its build takes for that scene, so that an engine holds what the scene needs and no more.
- `sprites/` is the first scene for speed: sprites of 16 by 16 from an atlas of 16 images, `assets/sprites.png`, which `assets/make_sprites.js` draws, each with a velocity, spin, size and tint of its own, bouncing off the edges. One loop of the game's own code moves them all, a sixtieth of a second a frame, whatever the frame took, in every engine. The sprites are the same in each, by the same random numbers. A folder named `<engine>-fast` is the fast way that engine's docs give, a row of its own; its files stand over those of `<engine>/`.
- `shaders/` is the second: the same sprites, all drawn by one shader of the game's, a dissolve with a glowing edge over a noise it computes, each at a moment of its own, which the game's loop advances every frame and hands to the shader as that engine's docs say:
  - cog: the material's instance component, one material for all.
  - raylib: a uniform, so a shader mode and a draw call for each sprite; `raylib-fast` keeps one batch with the moment as the tint's alpha, a way raylib's docs do not name.
  - LÖVE: `Shader:send` before each draw; `love-fast`: an attribute attached to a SpriteBatch.
  - Ebitengine: a uniform of `DrawRectShader`; `ebiten-fast`: the vertices' custom value in one `DrawTrianglesShader32`.
  - Bevy: a `SpriteMaterial` for each sprite, as its dissolve example has; `bevy-fast`: one `Material2d` with a storage buffer, by each entity's `MeshTag`, which WebGL2 has no buffers for.
  - Godot: an instance uniform; `godot-fast`: the same through the RenderingServer. Its buffer has room for 65 536 of them, so sprites past 65 000 are drawn plain.
  - Defold: a vertex attribute of the sprite's material, which a script may set on 65 000 sprites; those past them stay whole.
  - PixiJS: a `Mesh` with a `Shader` for each sprite; `pixi-fast`: a `ParticleContainer` with the game's shader, the moment as the particle's alpha. Through WebGPU PixiJS draws no more than 2 047 meshes in a frame, by the size of its own buffer, so `pixi-webgpu` cannot take the shared load and is not run.
  - Phaser: a render node of the game's over its batch of quads, the moment as the image's second tint.
  - Bevy's own way through WebGPU draws 2 000 sprites in over a second a frame, so `bevy-webgpu` is not run either.
- `effects/` is the third: glows of 256 by 256, `assets/glow.png`, which `assets/make_glow.js` draws, moved as the sprites are, each added to what is under it, so that they fill the screen many times over, then a bloom of the game's over the whole screen: the pixels over a threshold at half the size, a blur across of 17 taps, one down, and that added to the scene. The number of glows grows; the bloom stays. It is the same shader in every engine, not an engine's own glow, and every target is of 8 bits a channel:
  - cog: a material with the blend `ADD` over cog's own sprite shader, a camera whose target is a texture, and four passes of the game's in its render callback; `cog-fast`: the sRGB numbers blended as they stand, as `docs/architecture.md` tells a game to, with an atlas made `linear`, a sprite shader of the game's and `RGBA8` targets.
  - raylib: `BLEND_ADDITIVE` into a `RenderTexture2D`, then each texture drawn through a shader into the next.
  - LÖVE: the blend mode `add` into a `Canvas`, then the same; `love-fast`: a SpriteBatch.
  - Ebitengine: `BlendLighter` into an image, then `DrawRectShader`. The images a shader reads are all of one size there, so the blur fills a quarter of an image as large as the screen; and a shader reads single pixels, so the linear filter is the shader's own.
  - Bevy: a `SpriteMaterial` that sets the blend, since a `Sprite` cannot add, and the passes in a plugin of the game's, as its example of a custom post-processing pass has; `bevy-fast`: one `Material2d` with a storage buffer of tints, by each entity's `MeshTag`.
  - Godot: a `CanvasItemMaterial` that adds, in a `SubViewport`, and a `SubViewport` with a `ColorRect` for each pass; `godot-fast`: the glows through the RenderingServer.
  - Defold: the sprite's blend mode `ADD`, and a render script with render targets. A pass is a sprite over the whole target, not the quad model its docs draw one with, since that would put the models' part of the engine into the web build.
  - PixiJS: the blend mode `add` under one `Filter` that goes through the passes, as its own blur does; `pixi-fast`: a `ParticleContainer`.
  - Phaser: the blend mode `ADD`, and a filter of the game's on the camera with a render node for each pass.
- `text/` is the fourth: a page of paragraphs, 500 characters each in JetBrains Mono, one text object to a paragraph, wrapped to a column. What grows is characters; 10 000 fill the screen, and further pages are drawn over the first. A number in every paragraph counts up each frame, so that every one is laid out again; at the end the shared load is taken once more with nothing changing but the page's place. The font is `vendor/jetbrains_mono/`'s, at 15 pixels an em, where a character is 9 pixels wide to the pixel, so that lines break at the same places in every engine; they are 19 pixels apart. The paragraphs are the same in each, `paragraph.h`'s.
  - cog: a text of gfx's shown by an entity with `cog_text`; its glyphs are a distance field, cog's default.
  - raylib: `DrawTextEx`. It wraps no text, so the game does, as raylib's example of text in a rectangle, each time a paragraph changes.
  - LÖVE: `love.graphics.printf`; `love-fast`: a Text object for each paragraph.
  - Ebitengine: `text.Draw` of `text/v2`. The game wraps, by the width of each word.
  - Bevy: a `Text2d` with `TextBounds`, under the page's entity.
  - Godot: a `Label` with `autowrap_mode`, under the page's node. Its web build has the simpler of Godot's two text servers, as its docs give for a smaller one.
  - Defold: a label component, under the page's object; its glyphs are a distance field, as in the font Defold's own labels start with. `game.project` makes room for 262 144 characters, where 8 192 is its default.
  - PixiJS: a `BitmapText`, which its docs give for text that changes often.
  - Phaser: a `BitmapText` too, its fixed-width font made by `RetroFont` from `assets/font.png`, which `assets/make_font.js` draws.
- `game/` is the last: a small game, drawn as one is, by `game.h`'s rules. A map of 64 by 38 tiles in two layers, a little larger than the screen, under a moving camera; people who walk it from wall to wall, each with a walk of 8 frames from one of four atlases, 20 puffs of smoke behind it, which grow, fade and stay where they were left, and 20 sparks before it, which add light; and a HUD of three bars that move, 40 slots with an item each and 20 labels, six of them changing every frame. What grows is people. All of them are drawn in order of how low they stand, each one's smoke, body and sparks together, so blending and textures change along the way, which breaks batches in every engine, and no engine's game gathers its sparks to avoid it. `assets/make_game.js` draws the pictures. Each engine does it with what it has for a game:
  - cog: an entity for each tile, person and particle, as cog has no tilemap or particles; the sparks with a material whose blend is `ADD`; the HUD by cog's `ui`, in a world of its own.
  - raylib: `DrawTextureRec` and `DrawTexturePro` for all of it, the people sorted by `qsort`, and `BeginBlendMode` around each one's sparks. It has no tilemap or particles.
  - LÖVE: a static SpriteBatch for each layer of tiles and two `ParticleSystem`s for each person; the people sorted by `table.sort`.
  - Ebitengine: `DrawImage` for all of it, the people sorted by `slices.SortFunc`, the sparks with `BlendLighter`. It has no tilemap or particles.
  - Bevy: a `TilemapChunk` for each layer, an entity with a `Sprite` for each person and particle, as Bevy has no particles, the sparks with a `SpriteMaterial` that adds; the HUD of Bevy's UI.
  - Godot: a `TileMapLayer` for each layer, a node for each person under one with `y_sort_enabled`, two `GPUParticles2D` in it, a `Camera2D` and `Control`s; `godot-fast`: `CPUParticles2D`.
  - Defold: a tilemap, a game object for each person with a sprite and two particle effects, whose material shares the sprites' tag so that all are sorted together by z, a camera and a GUI.
  - PixiJS: a `Sprite` for each tile, person and particle, the tiles in a render group of their own, and `zIndex` for the order, as it has no tilemap or particles; `pixi-fast`: two `ParticleContainer`s for each person.
  - Phaser: a `Tilemap`, two `ParticleEmitter`s for each person that follow it, `setDepth` for the order.
- `build_web.sh <scene> [engine ...]` makes each engine's web build of a scene, as small as the engine's own docs lead to with its source unpatched, into `zig-out/bench-engines/web/<scene>/`. What is done for each engine is written there beside it. cog's is what its docs offer as the smallest: ReleaseSmall, the plugins, decoders and font a scene uses registered alone, the minified `cog.js`, and `wasm-opt`, as `cogtool bundle web --wasm-opt` runs it.
- `build_desktop.sh <scene> [engine ...]` makes each engine's Linux build, as that engine releases a game, for speed, into `zig-out/bench-engines/desktop/<scene>/`.
- `sizes.js <scene>` opens each of the web builds in Chrome, checks that it draws the scene in a canvas of 1920 by 1080, and counts every file its page asks for: `node sizes.js empty`, with `NODE_PATH` where Playwright is. `desktop_sizes.js <scene>` counts the Linux builds' files.
- `run.js <scene> <desktop|web> [build ...]` measures the speed: each build in turn, three times, each time in a fresh process. An engine only draws and times its frames (`clock.h`); `controller.js` picks the loads for all of them. **The machine is to be free of any other load,** and its windows are to be left alone. `--smoke` measures nothing: it runs a small load and keeps a picture in the system's temporary folder. `smoke.sh <scene> [build ...]` does so for the desktop's builds on an Xvfb of its own, and refuses the desktop somebody uses, whose other windows a picture could hold.
  A load is held where its median frame is within a sixtieth of a second. In Effects it is the mean frame, the time over the frames drawn in it, since there the GPU is the limit, and a page is then given several frames at once and waits long for the next: PixiJS' median was 0.1 ms where it drew a frame in every 1.9.

  A page whose engine throws and draws no more is begun again, that load and those above it taken as not held: PixiJS's `ParticleContainer`s in the small game through WebGPU.

  With WebGPU a page can hand frames over faster than the GPU draws them, without end: PixiJS gave one in every 12.8 ms where the GPU needed more, and its picture was seven seconds late. So each frame there is timed until the GPU is done with it, and what the GPU fell behind by while a load was measured is added to what its frames took (`watchQueue` in `run.js`).
- `tables.js <scene>` prints the tables from the newest results.
- `comparison.js` brings [`docs/engine-comparison.md`](../../docs/engine-comparison.md), the page these numbers are published on, up to date with the newest results: its tables, and its charts in `docs/engine-comparison/`. The words around them are written by hand, so they are read again after it.
- A table of web numbers names the renderer beside each engine, WebGPU, WebGL2 or WebGL, as the page itself asked for it.
- `PROGRESS.md` is cog's starting point, the first tables of every engine beside it, and a row for each optimisation measured since.
- `results/` holds what every run found, a new file each time, none ever written over.

## What it needs

Linux on x86_64, cog's own Zig, Google Chrome, node with Playwright, and:

- from Homebrew: `godot`, `rustup`, `wasm-bindgen`, `binaryen`, `emscripten`, `scons`, `go` and `openjdk@25`, and `rustup target add wasm32-unknown-unknown`; `wasm-bindgen` is the version `empty/bevy/Cargo.toml` pins;
- in a folder of the engines' own files, `~/Projects/bench-engines`, or where `BENCH_ENGINES` says: `defold/bob.jar` of Defold 1.14.2, `raylib/src`, a clone of raylib at `6.2`, and `godot/src`, one of Godot at `4.8-stable`. The builds are kept there too, in `build/`, about 4 GB of them.

PixiJS, Phaser and their bundlers come from npm, as `package.json` says. Defold's build sends `game.appmanifest` to Defold's own server, `build.defold.com`, which links an engine without what it names: its tools do so whenever a game has one.

For the desktop builds: `love` from the system's packages, LLVM 22 from Homebrew, `zstd`, X11's headers, and in the engines' folder `raylib/raylib-6.2_linux_amd64`, raylib's own release.

## What is not the same in every engine

- **The game's own loop** is in the language each engine's docs teach: C in cog and raylib, Rust in Bevy, Go in Ebitengine, Lua in Defold and LÖVE, GDScript in Godot and JavaScript in PixiJS and Phaser. Its time is part of the frame, so a number tells what a game made the usual way gets, not what the engine's renderer alone can do.
- **Defold** lets a script tint 65 528 sprites of a collection and no more, so those past 65 000 stay white. A tint for each without breaking batches is a vertex attribute there, in a material of the scene's own, as its docs say.
- **Bevy and cog** draw blended sprites sorted by depth, as they always do; the others draw in the order given.
- **Blending** is in linear light in Bevy and cog: their targets are sRGB, so for each pixel blended the GPU decodes what is there, adds to it and encodes it again, which is right for light and costs more where glows cover the screen many times over. The others add the sRGB numbers as they stand, and so does `cog-fast` in Effects, with their tints and threshold. The tables of Effects tell which each does. The glows in Bevy and in cog's own way are tinted brighter to look alike, and the bloom's threshold there is the same grey in linear light.
- **Characters** in Text are a distance field in cog and Defold, drawn by a longer shader and sharp at any size, and pictures of the size drawn in the others. Godot and Phaser count the space a line ends in, so their column is a character wider.
- **Godot** runs on desktop through both its renderers, and on the web through its only one. Its web build has the interface to the page, which the empty scene's leaves out.
- **Particles** in the small game are moved by the engine in LÖVE, Godot, Defold and Phaser, in its own compiled code or on the GPU but for Phaser's, by the time that passed, and by the game's own loop, a sixtieth of a second a frame, in cog, raylib, Ebitengine, Bevy and PixiJS, which have none. Godot's `GPUParticles2D` move 30 times a second, its default, and are drawn between two places.
- **Phaser** has no documented fast way for sprites its game moves and turns.
- **Bevy** on the web gives each sprite a material of its own, whose data WebGPU is handed one by one, so the frames after many sprites are made take seconds. A load whose frames take longer than its whole time, or with a frame of a second among short ones, is measured again (`controller.js`). Each of its games calls `__wasm_call_ctors` itself at the start, as Bevy's own feature set does and the smaller one here does not: without it the linker has every call from the page run them all.
- **Defold** multiplies its window by the display's scale on desktop, so the scene sets the window's size once it runs.

The web builds are made for size, and that does not slow the slowest: Bevy through WebGL2 built for speed and Godot with its own release template drew no faster in a trial. Bevy through WebGPU drew about a quarter faster.
