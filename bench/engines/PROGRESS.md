# cog's speed, from the starting point on

What cog's optimisation starts from, and a row for each step after it. `tables.js` prints the newest runs, so the first tables are kept here as they were. Nothing below is rewritten once a step is measured: a step adds its row, and its raw results a new file in `results/`.

## Sprites: steps

| Step | Date | cog's commit | Desktop (Vulkan): held at 60 | median at 50 000, ms | p99, ms | Web (WebGPU): held at 60 | median at 25 000, ms | median at 50 000, ms | p99 at 50 000, ms | Desktop build | Web build, brotli |
|---|---|---|---|---|---|---|---|---|---|---|---|
| The starting point | 2026-12-25 | `b7e7384e` | 70 700 | 10.8 | 16.0 | 23 900 | 16.9 | 46.1 | 72.5 | 11.6 MB | 223 KB |
| Neighbouring chunks uploaded in one buffer update | 2026-12-25 | `99212118` | 80 500 | 9.0 | 14.0 | 59 500 | not run | 13.0 | 14.2 | 11.6 MB | 223 KB |
| Many entities derived, gathered and ordered together, and SIMD on the web | 2026-12-25 | `23ad1ec2` | 270 800 | 2.7 | 3.1 | 113 800 | not run | 6.3 | 7.1 | 11.6 MB | 225 KB |
| `cog.js` minified, WGSL without comments, no default font, `wasm-opt` | 2026-12-26 | `99e7c57d` | 237 800 | 2.7 | 3.0 | 104 400 | not run | 7.0 | 7.8 | 11.6 MB | 181 KB |

**A step is judged by the median frame at a fixed load,** which repeats from run to run: at 50 000 sprites cog's three runs gave 10.8 to 11.0 ms on desktop and 45.4 to 46.1 on the web, and at 25 000 on the web 16.6 to 16.9. The load held at 60 is what is published, but on the web it moved between 20 100 and 25 000 with the same build, since a load near the limit may fall on either side of it. A gain of less than about 3 % is not told from chance by three runs.

## Sprites: the steps, one by one

### Neighbouring chunks uploaded in one buffer update

[web: why cog holds a third of its desktop's sprites, found and fixed](https://github.com/dvoyni/cog/issues/2097). The web's median frame at 50 000 went from 46.1 ms to 13.0, 3.5 times as fast, and desktop's from 10.8 to 9.0, 17 % less. cog is third of seven on desktop, past Bevy, and still fourth of eight on the web, holding 2.5 times what it did.

- **The cause:** scene uploaded the world transforms chunk by chunk, about 43 sprites at a time, so 50 000 sprites took 1 163 buffer writes a frame. On the web gfx makes each write inside two error scopes, and the browser answers each scope with a message of its own: 2 332 a frame, about 35 of the 54 ms the page's thread was busy while traced.
- **The fix:** chunks whose slots follow one another in the buffer go up in one update of at most 256 KB: 14 writes a frame. No public api changed.
- **The three runs:** 12.4, 12.7 and 13.0 ms on the web, 9.0, 9.0 and 9.1 on desktop. The table's row is the middle run by the load held.
- **Tried and not taken:** updates of 64 KB and of 4 MB, the same within the runs' spread; SIMD, nothing over `-O2`. `-O2` in place of `-Os` is about 6 % faster for 17 KB more in brotli, in short trials, and is left to [web: -Oz and wasm-opt, taken or not by what they do to speed](https://github.com/dvoyni/cog/issues/2096).
- **What is left** on the web is nearly all cog's own code, which desktop runs too. Profiled on the web at 50 000, of 12.6 ms: transforms and bounds 6.3, the game's own loop 1.2, drawing 4.9, of which the upload is 1.3. Once sprites have been destroyed and made again they are out of order, and scene's sort of them takes about 3 ms more at 64 900, which is why the web holds 59 500 and not about 65 000: the search reaches 62 100 and 64 900 after a smaller load, and both then take more a sprite than 70 700 does.

### Many entities derived, gathered and ordered together, and SIMD on the web

[desktop: where cog's Sprites frame goes, and what brings it nearer the first](https://github.com/dvoyni/cog/issues/2098). Desktop's median frame at 50 000 went from 9.0 ms to 2.7 and the web's from 13.0 to 6.3. cog is first of seven on desktop, holding 1.35 times raylib's (OpenGL) sprites, and second of eight on the web, past PixiJS (WebGPU) and Phaser (WebGL). From the starting point the frame is 4.0 times as fast on desktop and 7.4 times on the web.

- **The cause:** the frame was cog's own code, about 4 ms of update and 5 of drawing on desktop, the driver about 0.1. Scene took its entities one by one: each one's record and columns looked up alone, its mesh and material looked up again, and all of them sorted twice, though they were in order already.
- **The fixes,** each with the median at 50 000 on desktop in short trials, from 9.0 ms: entities outside the tree derived chunk by chunk, neighbours' mesh and material looked up once, and nothing sorted that is in order, 4.8; smaller records and bounds computed in place, 4.1; the update split over threads, 3.5; a box tested against all of the frustum's planes at once, 3.3; the walk that finds what draws split over threads, 2.7. On the web, which has one thread, the same code gave 12.8 to about 8 in short trials, SIMD to 6.9 and each chunk's columns looked up once to about 6.3. No public api changed.
- **SIMD on the web:** every browser with WebGPU has it. An earlier trial found nothing in it over `-O2`; over `-Os`, and with the code now working on whole columns, it takes about 17 % off.
- **The long frames in pairs** were the update's job moving between the processor's two halves, one of which has the larger cache: with the game kept to either half they all but vanished. They are a trait of this machine, and with the update split over threads they are nearly gone: the p99 went from 14.0 ms to 3.1.
- **The slowdown after sprites are destroyed and made again** is gone: they are put in their places by number, not sorted.
- **The three runs:** 2.67, 2.67 and 2.68 ms on desktop, all holding 270 800; 6.2, 6.3 and 7.1 on the web, holding 113 800, 113 800 and 104 400. The web's third run was slower at every percentile, its p99 10.4, and why is not known. The table's row is the middle run by the load held.
- **Tried and not taken:** sine and cosine from one reduction of the angle, comparing in place of `memcmp`, and gfx's writes not copied while rendering: nothing measurable.
- **What is left** on the web, of about 6.5 ms: transforms and bounds 1.7, gathering 1.0, the sprites' sines and cosines in the game's own code 1.0, the upload 0.7, laying out the draw 0.5. No idea left for scene is worth 5 %; the compiler's mode may be, and is [web: -Oz and wasm-opt, taken or not by what they do to speed](https://github.com/dvoyni/cog/issues/2096).

### The compiler's mode on the web, tried and left as it is

[web: -Oz and wasm-opt, taken or not by what they do to speed](https://github.com/dvoyni/cog/issues/2096). No row, since cog's build did not change. These are short trials on the web (WebGPU) at 50 000 sprites, their builds interleaved, 3 runs of each and 5 or more of the first two; the sizes are `game.wasm` alone, in brotli:

| cog's web library | Median, ms | `game.wasm`, KB |
|---|---|---|
| `-Os`, as built today | 6.1 to 7.0 | 180.5 |
| `-Os`, then `wasm-opt` | 6.1 to 6.9 | 171.0 |
| `-O2` | 7.5 to 7.7 | 196.5 |
| `-Oz` | 9.0 to 9.7 | 168.9 |
| `-Oz`, scene's five hot files at `-Os` | 6.2 to 6.8 | 171.6 |
| the same, then `wasm-opt` | 6.3 to 6.4 | 162.4 |

- **`-Os` stays.** `-Oz` leaves scene's small functions as calls and its columns taken one value at a time. With five of scene's files kept at `-Os` Sprites loses nothing, but it runs no UI, text or animation: cog's own UI benchmark, built natively, lays out 25 to 40 % slower at `-Oz`. With all of scene, ecs and gfx's shared code at `-Os` only 2 KB of the 9 are left.
- **`-O2` is no longer the faster one.** It was about 6 % faster before the step above; now it is slower as well as larger, most of it in the walk that derives transforms, 2.3 ms beside 1.7.
- **`wasm-opt` is taken,** by `cogtool bundle web` where given its path. `-O3` gives the size `-Oz` does, 170.4 KB beside 171.0.
- **The same build runs at one of two speeds,** about 6.2 or 6.8 ms, from start to start, and the profiles differ in the browser's buffer writes alone, 0.7 ms or 1.3. That may be the slower third run in the step above too.

## Sprites: what the starting point shows

- **The cost grows with the sprites.** On desktop a frame takes 217 to 241 ns a sprite at every load from 50 000 to 100 000. On the web it takes 663 to 825 ns a sprite from 12 500 to 35 400, and 908 to 923 at 50 000.
- **The web takes 4.3 times desktop's frame** at 50 000 sprites. raylib takes 1.2 times its own, 4.3 ms through WebGL2 beside 3.6 through OpenGL.
- **Some frames are long.** On desktop at 50 000, 9 to 15 % of them take over 1.25 times the median, about 15.6 ms and mostly in pairs; near 100 000 they are 1 to 7 %.
- **Why was not known** then: nothing had been profiled.

What is ahead of cog, held at 60:

| | Desktop | Web |
|---|---|---|
| Next | Bevy (Vulkan) 73 800, 1.04 times cog | PixiJS (WebGPU) 77 100, 3.2 times |
| Then | LÖVE (OpenGL) 118 900, 1.7 times | Phaser (WebGL) 95 800, 4.0 times |
| First | raylib (OpenGL) 200 000, 2.8 times | raylib (WebGL2) 183 400, 7.7 times |

The work on it: [web: why cog holds a third of its desktop's sprites, found and fixed](https://github.com/dvoyni/cog/issues/2097) and [desktop: where cog's Sprites frame goes, and what brings it nearer the first](https://github.com/dvoyni/cog/issues/2098).

## Sprites: the first tables, 2026-12-25

Three runs of each build in fresh processes, one at a time on a free machine, the middle one by the load held: AMD Ryzen 9 7950X3D, NVIDIA RTX 4070 SUPER, Linux 7.0, X11, 1920 by 1080, vsync off, Chrome 159.0.8154.112. cog in ReleaseFast on desktop and ReleaseSmall on the web, Godot 4.8, Ebitengine 2.10.7, Bevy 0.20.1, raylib 6.2, Defold 1.14.2, PixiJS 8.24.0, Phaser 4.3.0, and LÖVE 11.5. What is not the same in every engine is in `README.md`.

Bevy through WebGPU has no row: its runs were rejected, since its loads had too few frames. It held up to 9 700 in them, and may hold more.

### Desktop

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| raylib | OpenGL | 200 000 | 3.6 | 3.9 | 52 | 0.9 MB |
| LÖVE | OpenGL | 118 900 | 5.9 | 6.4 | 123 | 10.3 MB |
| Bevy | Vulkan | 73 800 | 7.4 | 10.7 | 718 | 34.2 MB |
| **cog** | **Vulkan** | **70 700** | **10.8** | **16.0** | **177** | **11.6 MB** |
| Ebitengine | OpenGL | 44 000 | 18.8 | 26.1 | 308 | 8.9 MB |
| Godot | Vulkan | 38 600 | 21.2 | 23.7 | 577 | 75.8 MB |
| Defold | OpenGL | 22 900 | 39.5 | 66.4 | 337 | 6.2 MB |

The median of the others holds 58 900; cog holds 1.20 times that, and is 4 of 7.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| LÖVE, SpriteBatch | OpenGL | 100 000 | 5.7 | 6.3 | 94 | 10.3 MB |
| Godot, RenderingServer | Vulkan | 59 500 | 13.2 | 14.6 | 487 | 75.8 MB |
| Godot, RenderingServer | OpenGL | 54 500 | 14.5 | 17.8 | 206 | 75.8 MB |
| Godot | OpenGL | 12 000 | 74.1 | 80.6 | 309 | 75.8 MB |

From 2026-12-25T140002-desktop-speed-sprites.json, 2026-12-25T130522-desktop-speed-sprites.json and 2026-12-25T123903-desktop-sizes-sprites.json.

### Web

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| raylib | WebGL2 | 183 400 | 4.3 | 4.5 | 260 | 44.6 KB |
| Phaser | WebGL | 95 800 | 7.5 | 8.1 | 393 | 139 KB |
| PixiJS | WebGPU | 77 100 | 10.2 | 11.1 | 490 | 77.4 KB |
| **cog** | **WebGPU** | **23 900** | **46.1** | **72.5** | **667** | **223 KB** |
| Defold | WebGL2 | 14 200 | 63.0 | 88.0 | 434 | 595 KB |
| Ebitengine | WebGL2 | 11 500 | 72.1 | 74.8 | 524 | 2369 KB |
| Godot | WebGL2 | 9 700 | 93.4 | 94.7 | 513 | 2748 KB |
| Bevy | WebGL2 | 3 100 | 284.5 | 292.7 | 986 | 2262 KB |

The median of the others holds 14 200; cog holds 1.68 times that, and is 4 of 8.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGPU | 565 700 | 1.7 | 12.4 | 447 | 82.2 KB |
| PixiJS, ParticleContainer | WebGL2 | 496 800 | 0.5 | 0.6 | 330 | 84.6 KB |
| PixiJS | WebGL2 | 70 700 | 9.9 | 10.5 | 399 | 79.8 KB |
| Godot, RenderingServer | WebGL2 | 35 400 | 22.0 | 23.9 | 440 | 2748 KB |
| cog, `-Oz` | WebGPU | 23 900 | 47.3 | 69.9 | 663 | 213 KB |
| cog, `-Oz`, `wasm-opt` | WebGPU | 22 900 | 47.2 | 73.0 | 667 | 203 KB |

Runs over 10 % apart: godot-fast 13 %, cog 21 %.

From 2026-12-25T140233-web-speed-sprites.json, 2026-12-25T134248-web-speed-sprites.json and 2026-12-25T123942-web-sizes-sprites.json.

## Shaders: the first tables, 2026-12-25

[benchmark: Shaders in every engine, and its table](https://github.com/dvoyni/cog/issues/2099). Measured as Sprites was, on the same machine and with the same versions, cog at `a9d6e363`. What the scene is and how each engine hands its shader a sprite's own number is in `README.md`.

cog is first on both, and a shader of the game's costs it little: beside plain sprites it holds 4 % fewer on both, and its median at 50 000 goes from 2.7 ms to 2.8 on desktop and from 6.3 to 6.4 on the web. The engines whose docs give the number as a uniform or as a material for each sprite, raylib, LÖVE, Ebitengine, Bevy and PixiJS, draw each sprite apart, and fall to less than half of what they hold in Sprites; their fast ways, which draw all at once, are the rows to compare cog's batching with. On desktop none of those reaches cog; on the web PixiJS' particles and raylib in one batch, a way raylib's docs do not name, are ahead of it.

Two builds were not run: PixiJS' meshes through WebGPU, of which it draws no more than 2 047 in a frame, and Bevy's own way through WebGPU, over a second a frame at 2 000 sprites. Bevy's own way has no median at 50 000 on desktop, since no load there had three frames after its warm-up, and its web's is of two frames.

### Desktop

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| **cog** | **Vulkan** | **259 300** | **2.8** | **3.1** | **170** | **11.6 MB** |
| LÖVE | OpenGL | 33 900 | 24.1 | 26.9 | 129 | 10.3 MB |
| Godot | Vulkan | 26 100 | 33.7 | 37.1 | 746 | 75.8 MB |
| Ebitengine | OpenGL | 18 500 | 45.0 | 50.0 | 327 | 8.9 MB |
| Defold | OpenGL | 15 500 | 64.5 | 113.4 | 386 | 6.2 MB |
| raylib | OpenGL | 4 900 | 164.3 | 168.4 | 121 | 0.9 MB |
| Bevy | Vulkan | 800 | no frame | no frame | 3548 | 34.9 MB |

The median of the others holds 17 000; cog holds 15.25 times that, and is 1 of 7.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| raylib, one batch | OpenGL | 227 700 | 3.5 | 3.7 | 54 | 0.9 MB |
| Ebitengine, DrawTrianglesShader32 | OpenGL | 218 100 | 3.3 | 3.8 | 179 | 8.9 MB |
| Bevy, Material2d and MeshTag | Vulkan | 161 000 | 6.3 | 8.8 | 422 | 34.7 MB |
| LÖVE, SpriteBatch | OpenGL | 118 900 | 6.0 | 6.9 | 98 | 10.3 MB |
| Godot, RenderingServer | Vulkan | 37 000 | 23.6 | 25.6 | 639 | 75.8 MB |
| Godot, RenderingServer | OpenGL | 35 400 | 24.8 | 27.8 | 308 | 75.8 MB |
| Godot | OpenGL | 9 700 | 92.8 | 97.2 | 420 | 75.8 MB |

Runs over 10 % apart: cog 12 %, raylib-fast 12 %, love-fast 13 %, bevy 13 %.

From 2026-12-25T163259-desktop-speed-shaders.json and 2026-12-25T155154-desktop-sizes-shaders.json.

### Web

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| **cog** | **WebGPU** | **109 000** | **6.4** | **8.1** | **478** | **226 KB** |
| Phaser | WebGL | 87 800 | 8.2 | 9.0 | 405 | 139 KB |
| PixiJS | WebGL2 | 16 200 | 61.5 | 62.9 | 535 | 82.2 KB |
| Defold | WebGL2 | 8 900 | 109.0 | 166.0 | 499 | 596 KB |
| Godot | WebGL2 | 8 200 | 102.9 | 109.6 | 615 | 2749 KB |
| Ebitengine | WebGL2 | 4 100 | 201.2 | 309.5 | 522 | 2378 KB |
| raylib | WebGL2 | 3 500 | 159.0 | 188.5 | 255 | 45.1 KB |
| Bevy | WebGL2 | 400 | 1902.0 | 1902.0 | 1834 | 2290 KB |

The median of the others holds 8 200; cog holds 13.29 times that, and is 1 of 8.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGL2 | 475 700 | 0.9 | 1.0 | 330 | 85.1 KB |
| PixiJS, ParticleContainer | WebGPU | 436 200 | 1.9 | 13.8 | 442 | 82.7 KB |
| raylib, one batch | WebGL2 | 191 500 | 4.4 | 5.1 | 257 | 45.2 KB |
| Ebitengine, DrawTrianglesShader32 | WebGL2 | 100 000 | 7.4 | 7.9 | 474 | 2373 KB |
| Bevy, Material2d and MeshTag | WebGPU | 38 600 | 22.5 | 24.1 | 504 | 1822 KB |
| Godot, RenderingServer | WebGL2 | 20 100 | 37.4 | 42.1 | 574 | 2749 KB |

Runs over 10 % apart: raylib-fast 17 %.

From 2026-12-25T171011-web-speed-shaders.json and 2026-12-25T155051-web-sizes-shaders.json.

## Effects: the first tables, 2026-12-26

[benchmark: Effects in every engine, and its table](https://github.com/dvoyni/cog/issues/2100). Measured as Sprites was, on the same machine and with the same versions, cog at `4d968803`, and the web's builds with WebGPU at `1b2cc663`, whose cog is the same. What the scene is, and how each engine adds its glows and makes its bloom, is in `README.md`.

cog is fifth of seven on desktop, 0.79 times the others' median, and fourth of eight on the web, 2.01 times it. Of the first tier, it is ahead of Defold on both, and of Godot on the web; on desktop Godot (Vulkan) holds 1.35 times cog's.

- **The GPU is the limit,** so a load is judged by its mean frame. cog takes 0.58 to 0.63 us a glow at every load on both, raylib and LÖVE 0.32 to 0.37 on desktop.
- **cog and Bevy blend in linear light,** the others add the sRGB numbers as they stand, which is cheaper. Between the two cog holds 2.0 times Bevy's own way on desktop and 2.7 times on the web, and Bevy's fast way holds 1.14 and 1.09 times cog's. Blending is not all of it: in short trials on desktop at 5 000 glows, cog's shader took 3.3 ms into an sRGB target and into a plain one alike, and a shader that only samples 3.0 and 1.8. So linear light stops at about 29 000 glows, under the median, and cog keeps it all the same: [scene: linear light the only way to blend, or a game's choice](https://github.com/dvoyni/cog/issues/2105).
- **A sprite's cheaper pixels,** [scene: a sprite's pixels cost less on the GPU](https://github.com/dvoyni/cog/issues/2104), are the last step of cog's: the build before it has a row, 19 100 on desktop and 18 300 on the web, so it gave 42 and 48 % more glows.
- **The web's builds with WebGPU were measured twice.** The first time a page's frames were counted as it handed them over, and those of PixiJS and of Bevy's fast way were ahead of the GPU by seconds: 61 700 and 40 000 glows told for 41 800 and 29 500. Bevy's own way was told too low, 4 800 for 10 000, since the frames that make room for its first glows fell into what was measured. The rows below are the second run's. In Sprites and Shaders the builds with WebGPU, tried again at the load they held, were not ahead of the GPU, but for Bevy's own way in Sprites, which the trial could not tell.
- **p99 on the web is long where the mean is short:** Chrome gives such a page several frames at once and then waits, up to 39 ms at 5 000 glows for Phaser, PixiJS and raylib.

### Desktop

| Engine | Renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| LÖVE | OpenGL | sRGB | 49 700 | 1.8 | 2.6 | 55 | 10.3 MB |
| raylib | OpenGL | sRGB | 47 600 | 1.8 | 2.7 | 39 | 0.9 MB |
| Godot | Vulkan | sRGB | 36 700 | 1.7 | 2.5 | 462 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | 32 200 | 2.7 | 3.5 | 83 | 8.9 MB |
| **cog** | **Vulkan** | **linear** | **27 100** | **3.1** | **3.9** | **114** | **11.6 MB** |
| Defold | OpenGL | sRGB | 21 800 | 3.0 | 4.7 | 198 | 6.3 MB |
| Bevy | Vulkan | linear | 13 500 | 3.2 | 4.7 | 338 | 35.0 MB |

The median of the others holds 34 450; cog holds 0.79 times that, and is 5 of 7.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| LÖVE, SpriteBatch | OpenGL | sRGB | 49 700 | 1.8 | 2.6 | 65 | 10.3 MB |
| Godot, RenderingServer | Vulkan | sRGB | 49 700 | 1.7 | 2.4 | 452 | 75.8 MB |
| Bevy, Material2d and MeshTag | Vulkan | linear | 30 800 | 2.9 | 3.7 | 272 | 34.7 MB |
| Godot, RenderingServer | OpenGL | sRGB | 24 900 | 3.6 | 4.2 | 163 | 75.8 MB |
| cog, before its last change | Vulkan | linear | 19 100 | 4.4 | 5.0 | 112 | 11.6 MB |
| Godot | OpenGL | sRGB | 10 900 | 7.4 | 8.0 | 167 | 75.8 MB |

From 2026-12-26T064638-desktop-speed-effects.json and 2026-12-25T200840-desktop-sizes-effects.json.

### Web

| Engine | Web renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| PixiJS | WebGL2 | sRGB | 47 600 | 1.8 | 36.6 | 241 | 99.8 KB |
| raylib | WebGL2 | sRGB | 45 600 | 1.9 | 29.1 | 203 | 60.5 KB |
| Phaser | WebGL | sRGB | 40 000 | 2.2 | 39.3 | 235 | 153 KB |
| **cog** | **WebGPU** | **linear** | **27 100** | **3.1** | **7.4** | **543** | **241 KB** |
| Defold | WebGL2 | sRGB | 13 500 | 5.3 | 6.0 | 273 | 605 KB |
| Ebitengine | WebGL2 | sRGB | 10 900 | 7.6 | 8.5 | 270 | 2393 KB |
| Bevy | WebGPU | linear | 10 000 | 7.4 | 9.1 | 492 | 1852 KB |
| Godot | WebGL2 | sRGB | 8 800 | 8.8 | 11.2 | 354 | 2757 KB |

The median of the others holds 13 500; cog holds 2.01 times that, and is 4 of 8.

Other renderers, the fast ways, and cog's builds to come:

| Engine | Web renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGPU | sRGB | 51 900 | 1.7 | 7.5 | 536 | 101 KB |
| PixiJS, ParticleContainer | WebGL2 | sRGB | 49 700 | 1.8 | 64.0 | 228 | 103 KB |
| PixiJS | WebGPU | sRGB | 41 800 | 2.1 | 36.2 | 533 | 97.4 KB |
| Bevy, Material2d and MeshTag | WebGPU | linear | 29 500 | 2.9 | 3.2 | 524 | 1841 KB |
| Godot, RenderingServer | WebGL2 | sRGB | 23 800 | 3.9 | 4.7 | 342 | 2758 KB |
| cog, before its last change | WebGPU | linear | 18 300 | 4.5 | 8.6 | 521 | 240 KB |
| Bevy | WebGL2 | linear | 3 200 | 25.7 | 26.8 | 319 | 2306 KB |

From 2026-12-26T081201-web-speed-effects.json, 2026-12-26T072406-web-speed-effects.json and 2026-12-25T200809-web-sizes-effects.json.

## After the size cuts, 2026-12-26

[benchmark: cog's web size and speed measured again after the size cuts](https://github.com/dvoyni/cog/issues/2103). cog alone, at `99e7c57d`, three runs of each build, as before; the other engines' runs are the first tables'. `tables.js` prints every table with these.

**The web's build is a fifth smaller,** in brotli (WebGPU): `cog.js` minified, cog's WGSL embedded without its comments, the default font left out where no scene draws text, and `wasm-opt`. raylib, PixiJS and Phaser stay smaller, Phaser by 42 KB; Defold, the next larger, is 3.3 times the empty game.

| Scene | Before, KB | Now, KB |
|---|---|---|
| The empty game | 220 | 177 |
| Sprites | 225 | 181 |
| Shaders | 226 | 181 |
| Effects | 241 | 196 |

**Speed is what it was,** and so is cog's place in every table:

| Scene | Platform | Before: held at 60 | a frame, ms | Now: held at 60 | a frame, ms | Place |
|---|---|---|---|---|---|---|
| Sprites | Desktop (Vulkan) | 270 800 | 2.7 | 237 800 | 2.7 | 1 of 7 |
| Sprites | Web (WebGPU) | 113 800 | 6.3 | 104 400 | 7.0 | 2 of 8 |
| Shaders | Desktop (Vulkan) | 259 300 | 2.8 | 259 300 | 2.9 | 1 of 7 |
| Shaders | Web (WebGPU) | 109 000 | 6.4 | 104 400 | 6.7 | 1 of 8 |
| Effects | Desktop (Vulkan) | 27 100 | 3.1 | 27 100 | 3.2 | 5 of 7 |
| Effects | Web (WebGPU) | 27 100 | 3.1 | 28 300 | 3.1 | 4 of 8 |

A frame is the median at 50 000 sprites, and in Effects the mean at 5 000 glows.

- **Desktop's Sprites holds fewer by chance, not by a change.** This processor has two halves, one with 96 MB of cache and one with 32, and a run is as fast as where the system puts its threads. The cog of the step before and this one, turn about at 200 000 sprites, two runs of each: 42 to 43 ns a sprite on the large cache's half, 60 to 61 on the other, 59 to 60 where the system chose, the two alike each time. The three runs here took 69 to 70, and Shaders' go from one speed to the other, 64 and 73, in the first tables too. No engine is held to a half, since a player's is not.
- **The web's Sprites is within what it was,** 6.4 to 7.0 ms in these runs and 6.1 to 7.0 before.

**cog's fast way in Effects is the first of all, on both.** It blends the sRGB numbers as they stand, as most of the others do, with today's api, a sprite shader of the game's and an RGBA8 target ([benchmark: Effects in cog with the sRGB numbers blended, documented and given a row](https://github.com/dvoyni/cog/issues/2107)). It holds twice cog's own way, which blends in linear light:

| Effects | Blending | Desktop: glows held at 60 | mean at 5 000, ms | Web: glows held at 60 | mean at 5 000, ms |
|---|---|---|---|---|---|
| cog, sRGB numbers blended | sRGB | 54 200 (Vulkan) | 1.7 | 54 200 (WebGPU) | 1.7 |
| The next fastest | sRGB | 49 700, LÖVE (OpenGL) and Godot's RenderingServer (Vulkan) | 1.8 and 1.7 | 51 900, PixiJS' ParticleContainer (WebGPU) | 1.7 |
| cog | linear | 27 100 (Vulkan) | 3.2 | 28 300 (WebGPU) | 3.1 |

The sprite shader's own cost was tried once more and left: [scene: a sprite that is not sliced samples the cheapest way](https://github.com/dvoyni/cog/issues/2106) gave 1 %.

## Text: the first tables, 2026-12-26

[benchmark: Text in every engine, and its table](https://github.com/dvoyni/cog/issues/2110). cog at `1089f81b`, whose library is `99e7c57d`'s, three runs of each build, all good. Paragraphs of 500 characters, each laid out again every frame; the still page is the same 10 000 characters, only moved. A character's glyphs are pictures at their size or a distance field (SDF), and the blending in linear light or of the sRGB numbers.

### Desktop

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE | OpenGL | sRGB | bitmap | 397 500 | 0.4 | 0.7 | 0.37 | 50 | 10.3 MB |
| raylib | OpenGL | sRGB | bitmap | 113 000 | 1.5 | 1.6 | 1.18 | 38 | 0.9 MB |
| Bevy | Vulkan | linear | bitmap | 108 000 | 1.7 | 2.3 | 0.47 | 234 | 37.9 MB |
| **cog** | **Vulkan** | **linear** | **SDF** | **95 000** | **1.6** | **2.0** | **0.16** | **149** | **11.5 MB** |
| Defold | OpenGL | sRGB | SDF | 95 000 | 1.3 | 1.5 | 1.00 | 183 | 6.3 MB |
| Godot | Vulkan | sRGB | bitmap | 61 500 | 2.5 | 2.9 | 0.24 | 444 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | bitmap | 43 500 | 4.3 | 5.6 | 3.13 | 132 | 12.0 MB |

The median of the others holds 101 500; cog holds 0.94 times that, and is 4 of 7.

Other renderers, and the fast ways:

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE, Text objects | OpenGL | sRGB | bitmap | 415 000 | 0.3 | 0.7 | 0.09 | 60 | 10.3 MB |
| Godot | OpenGL | sRGB | bitmap | 61 500 | 2.7 | 2.9 | 0.42 | 144 | 75.8 MB |

Runs over 10 % apart: godot-vulkan 30 %.

From 2026-12-26T131706-desktop-speed-text.json and 2026-12-26T124922-desktop-sizes-text.json.

### Web

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Phaser | WebGL | sRGB | bitmap | 160 000 | 0.8 | 1.2 | 0.42 | 253 | 154 KB |
| raylib | WebGL2 | sRGB | bitmap | 113 000 | 1.5 | 1.8 | 1.16 | 169 | 53.8 KB |
| Bevy | WebGL2 | linear | bitmap | 38 500 | 4.2 | 4.6 | 0.75 | 266 | 2667 KB |
| PixiJS | WebGL2 | sRGB | bitmap | 34 000 | 4.0 | 5.1 | 0.07 | 659 | 117 KB |
| Defold | WebGL2 | sRGB | SDF | 26 000 | 4.0 | 4.0 | 3.00 | 244 | 616 KB |
| Godot | WebGL2 | sRGB | bitmap | 22 000 | 7.4 | 8.3 | 0.65 | 329 | 2990 KB |
| **cog** | **WebGPU** | **linear** | **SDF** | **13 500** | **8.9** | **14.6** | **0.54** | **513** | **187 KB** |
| Ebitengine | WebGL2 | sRGB | bitmap | 10 500 | 15.7 | 24.5 | 13.48 | 294 | 3248 KB |

The median of the others holds 34 000; cog holds 0.40 times that, and is 7 of 8.

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Bevy | WebGPU | linear | bitmap | 38 500 | 4.9 | 5.3 | 1.46 | 367 | 2209 KB |
| PixiJS | WebGPU | sRGB | bitmap | 32 500 | 4.2 | 5.2 | 0.78 | 717 | 115 KB |

From 2026-12-26T134329-web-speed-text.json and 2026-12-26T124845-web-sizes-text.json.

**cog is under the median on both,** 0.94 times it on desktop and 0.40 on the web, seventh of eight there: the lowest it stands in any scene. Against the first tier: on desktop it holds as many as Defold and 1.5 times Godot's, on the web half of Defold's and 0.6 of Godot's. Its still page is the fastest of the normal ways on desktop, 0.16 ms, and on the web third, behind PixiJS and Phaser, so what costs is a text that changes, not drawing it.

**Where a changed text's time goes,** by a profile of each:

- **On the web, in the browser, over new GPU buffers.** Each changed text's glyphs go into a buffer made anew, never into the one it had: at 10 000 characters, 20 texts, a frame makes 22 buffers, 20 bind groups and 83 error scopes, and two thirds of the page's main thread is in the browser's own code. The cost goes by texts: 9.3 ms at 20 of them, 5.6 at 10, 3.3 at 5. So Sprites was held back before its writes were joined.
- **On desktop, by glyph.** Every glyph's handle is looked up several times a frame, each under core's lock: as it is laid out, as the layout is asked whether its glyphs are there, by gfx and again by scene, and as its corners are written, six vertices of 24 bytes for each. Laying out is 37 % of the time, building and handing over the meshes 41 %.

**LÖVE is first on desktop by far,** 397 500 characters, 4 times raylib: by its source a glyph there is a look-up in a table and four vertices put at the end of one buffer, which all texts share. **Phaser is first on the web,** 160 000 (WebGL), in the same way, and its font is of one width, made from one picture, so it has the least to look up.

## The update beside the present: tried and not taken, 2026-12-26

For [the update that waits for the present before it](https://github.com/dvoyni/cog/issues/2101). Short trials, both builds pinned to the same half of the processor and run in turn, not runs of `run.js`: nothing of them is in `results/` or in a table. NVIDIA's Vulkan on X11.

**A heavy frame spends next to nothing in submit and present,** so there is little to run beside an update (vsync off, one run each):

| Scene, load | Frame, ms | Acquire | Render | Submit and present | Update and the rest |
|---|---|---|---|---|---|
| Sprites, 200 000 | 11.66 | 0.02 | 5.63 | 0.17 | 5.85 |
| Text, 95 000 | 17.51 | 0.01 | 0.44 | 0.25 | 16.82 |
| Effects, 40 000 | 23.54 | 20.73 | 1.41 | 0.18 | 1.23 |
| Shaders, 100 000 | 5.93 | 0.01 | 2.79 | 0.13 | 2.99 |

**With the update started before submit and present** (vsync off, four rounds each, the mean of the rounds' medians):

| Scene, load | Today, ms | Beside, ms | |
|---|---|---|---|
| Sprites, 200 000 | 8.53 | 8.31 | 2.6 % less, in each round |
| Shaders, 200 000 | 8.94 | 8.85 | 1.0 % less, in each round |
| Text, 95 000 | 18.58 | 18.76 | no difference beyond chance |

**With vsync on it makes input older:** an update and a render of 1 ms each show an input 32.4 ms after it was read, in place of 16.7, and of 12 and 6 ms 24.1 in place of 18.1. The frames are as many: 60 a second, and 46.3 in place of 45.8. So the loop stays as it is.

## Text: the glyphs of a scene in one buffer, 2026-12-26

For [scene: the glyphs of texts that change go up together, with no buffer made for each](https://github.com/dvoyni/cog/issues/2112). cog at `6bb47917`, three runs of each of its builds, all good; the other engines' rows are the first tables'.

- **A scene's glyph meshes are runs of one buffer,** which the frame's first draw writes once with all that changed; before, each changed text made a buffer.
- **A glyph is four corners of 20 bytes,** 80, over indices that never change; before, six of 24, 144.
- **A view's draws read their instances from one range, bound once,** each from its own first instance, which `gfx_api->draw` and `draw_indexed` now take; before, each draw had a bind group of its own.

What each is worth, by short trials on the web (WebGPU), one run of each build, the median frame:

| Build | Buffers made, writes, bind groups and error scopes a frame, at 10 000 | 10 000 characters, ms | 13 500, ms | 34 000, ms |
|---|---|---|---|---|
| Before | 22, 0, 19, 83 | 8.98 | 12.01 | 28.63 |
| **All three** | **2, 1, 1, 8** | **1.69** | **2.17** | **5.17** |
| The same, but a write for each text | 2, 20, 1, 46 | 2.05 | 2.60 | 6.39 |
| The same, but a bind group for each draw | 2, 1, 20, 46 | 2.17 | 2.79 | 7.14 |

cog's step, by the runs of the tables:

| | Characters held at 60 fps | Median at 10 000, ms | Build |
|---|---|---|---|
| Web (WebGPU), before | 13 500 | 8.9 | 187 KB |
| **Web (WebGPU), now** | **113 000** | **1.8** | **188 KB** |
| Desktop (Vulkan), before | 95 000 | 1.6 | 11.5 MB |
| **Desktop (Vulkan), now** | **113 000** | **1.2** | **11.5 MB** |

**cog is second on both,** level with raylib: 3.32 times the others' median on the web, where it was seventh of eight, and 1.11 times it on desktop, where it was fourth of seven. It is ahead of the first tier on both: 1.2 times Defold's characters and 1.8 times Godot's on desktop, 4.3 and 5.1 times on the web. LÖVE on desktop and Phaser on the web stay first. One run of the three on desktop held 160 000, the middle one 113 000.

**The web's still page is no slower, though its median went from 0.54 ms to 1.30.** The build before, tried again beside this one, takes 1.32 now. A run draws as many frames in its 4 s as it did, 2 400 to 2 551 against 2 182 to 2 397: the first runs' came unevenly, half of them in 0.3 ms and others in 2 to 7, so their median told too little.

### Desktop

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE | OpenGL | sRGB | bitmap | 397 500 | 0.4 | 0.7 | 0.37 | 50 | 10.3 MB |
| **cog** | **Vulkan** | **linear** | **SDF** | **113 000** | **1.2** | **1.7** | **0.16** | **114** | **11.5 MB** |
| raylib | OpenGL | sRGB | bitmap | 113 000 | 1.5 | 1.6 | 1.18 | 38 | 0.9 MB |
| Bevy | Vulkan | linear | bitmap | 108 000 | 1.7 | 2.3 | 0.47 | 234 | 37.9 MB |
| Defold | OpenGL | sRGB | SDF | 95 000 | 1.3 | 1.5 | 1.00 | 183 | 6.3 MB |
| Godot | Vulkan | sRGB | bitmap | 61 500 | 2.5 | 2.9 | 0.24 | 444 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | bitmap | 43 500 | 4.3 | 5.6 | 3.13 | 132 | 12.0 MB |

The median of the others holds 101 500; cog holds 1.11 times that, and is 2 of 7.

Other renderers, and the fast ways:

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE, Text objects | OpenGL | sRGB | bitmap | 415 000 | 0.3 | 0.7 | 0.09 | 60 | 10.3 MB |
| Godot | OpenGL | sRGB | bitmap | 61 500 | 2.7 | 2.9 | 0.42 | 144 | 75.8 MB |

Runs over 10 % apart: cog 42 %, godot-vulkan 30 %.

From 2026-12-26T155209-desktop-speed-text.json, 2026-12-26T131706-desktop-speed-text.json and 2026-12-26T153014-desktop-sizes-text.json.

### Web

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Phaser | WebGL | sRGB | bitmap | 160 000 | 0.8 | 1.2 | 0.42 | 253 | 154 KB |
| **cog** | **WebGPU** | **linear** | **SDF** | **113 000** | **1.8** | **2.1** | **1.30** | **353** | **188 KB** |
| raylib | WebGL2 | sRGB | bitmap | 113 000 | 1.5 | 1.8 | 1.16 | 169 | 53.8 KB |
| Bevy | WebGL2 | linear | bitmap | 38 500 | 4.2 | 4.6 | 0.75 | 266 | 2667 KB |
| PixiJS | WebGL2 | sRGB | bitmap | 34 000 | 4.0 | 5.1 | 0.07 | 659 | 117 KB |
| Defold | WebGL2 | sRGB | SDF | 26 000 | 4.0 | 4.0 | 3.00 | 244 | 616 KB |
| Godot | WebGL2 | sRGB | bitmap | 22 000 | 7.4 | 8.3 | 0.65 | 329 | 2990 KB |
| Ebitengine | WebGL2 | sRGB | bitmap | 10 500 | 15.7 | 24.5 | 13.48 | 294 | 3248 KB |

The median of the others holds 34 000; cog holds 3.32 times that, and is 2 of 8.

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Bevy | WebGPU | linear | bitmap | 38 500 | 4.9 | 5.3 | 1.46 | 367 | 2209 KB |
| PixiJS | WebGPU | sRGB | bitmap | 32 500 | 4.2 | 5.2 | 0.78 | 717 | 115 KB |

From 2026-12-26T154900-web-speed-text.json, 2026-12-26T134329-web-speed-text.json and 2026-12-26T152859-web-sizes-text.json.

### The other scenes, measured again

| Scene | Desktop (Vulkan), held | Before | Web (WebGPU), held | Before | Web build, brotli | Before |
|---|---|---|---|---|---|---|
| Sprites | 270 800 | 237 800 | 104 400 | 104 400 | 182 KB | 181 KB |
| Shaders | 259 300 | 259 300 | 104 400 | 104 400 | 183 KB | 181 KB |
| Effects | 27 100 | 27 100 | 27 100 | 28 300 | 197 KB | 196 KB |
| Effects, sRGB numbers blended | 54 200 | 54 200 | 54 200 | 54 200 | 197 KB | 196 KB |

None is slower beyond chance, and no place changes. Shaders on the web, tried against the build before in five pairs at 50 000, took 7.05 ms and 7.29. The empty game's web build is 178 KB, 177 before.

A first round of these runs was thrown away: another program was compiling beside it.

## Text: a glyph looked up once, 2026-12-26

For [gfx, scene: a glyph looked up once when its text changes](https://github.com/dvoyni/cog/issues/2113). cog at `1b35e1ea`, three runs of Text on each, all good and all holding the same load; the other engines' rows are the first tables'.

- **A font keeps what a layout asks of its own glyphs:** the character's index, the advance, the box, the sprite and its place in the atlas, and the kerning of the pairs met lately. Before, each character took about five look-ups under the registry's lock and read the font's file.
- **A layout hands scene each glyph's place,** `glyph_places`, so scene looks up only icons and glyphs not uploaded yet.
- **A layout found whole stays whole** until the graphics device is lost, so asking again costs nothing.

cog's step, by the runs of the tables:

| | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Build |
|---|---|---|---|---|
| Web (WebGPU), before | 113 000 | 1.8 | 2.1 | 188 KB |
| **Web (WebGPU), now** | **247 000** | **1.2** | **3.8** | **188 KB** |
| Desktop (Vulkan), before | 113 000 | 1.2 | 1.7 | 11.5 MB |
| **Desktop (Vulkan), now** | **320 000** | **0.4** | **0.6** | **11.5 MB** |

**cog is first on the web and second on desktop,** where LÖVE holds 1.24 times its characters: 7.26 and 3.15 times the others' median. Against the first tier it holds 3.4 times Defold's characters and 5.2 times Godot's on desktop, 9.5 and 11.2 times on the web.

**The web's p99 went up, 2.1 ms to 3.8 at 10 000,** and at 40 000 from about 7 to 11 or 13. About one frame in 26 at 10 000 takes over 1.6 times the median, and at 40 000 one in four or five. Each WebGPU call timed in a trial, the slow frames spend the time in `popErrorScope`, 1.6 ms of it at 10 000 where the others spend 0.2: the page waits there for Chrome's GPU process, which takes frames slower than cog now hands them over. With vsync on, the same build had no such frame in some 180 at each of 10 000, 40 000 and 80 000. From 160 000 up there are none with vsync off either.

**What is left on desktop,** by `perf` at 113 000: laying out 26 %, copying memory 13, a glyph's place 12, kerning 6, the character's text read 6. No single change seen there is judged to gain over about 5 %; that is read off the profile, not tried.

### Desktop

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE | OpenGL | sRGB | bitmap | 397 500 | 0.4 | 0.7 | 0.37 | 50 | 10.3 MB |
| **cog** | **Vulkan** | **linear** | **SDF** | **320 000** | **0.4** | **0.6** | **0.16** | **114** | **11.5 MB** |
| raylib | OpenGL | sRGB | bitmap | 113 000 | 1.5 | 1.6 | 1.18 | 38 | 0.9 MB |
| Bevy | Vulkan | linear | bitmap | 108 000 | 1.7 | 2.3 | 0.47 | 234 | 37.9 MB |
| Defold | OpenGL | sRGB | SDF | 95 000 | 1.3 | 1.5 | 1.00 | 183 | 6.3 MB |
| Godot | Vulkan | sRGB | bitmap | 61 500 | 2.5 | 2.9 | 0.24 | 444 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | bitmap | 43 500 | 4.3 | 5.6 | 3.13 | 132 | 12.0 MB |

The median of the others holds 101 500; cog holds 3.15 times that, and is 2 of 7.

Other renderers, and the fast ways:

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE, Text objects | OpenGL | sRGB | bitmap | 415 000 | 0.3 | 0.7 | 0.09 | 60 | 10.3 MB |
| Godot | OpenGL | sRGB | bitmap | 61 500 | 2.7 | 2.9 | 0.42 | 144 | 75.8 MB |

Runs over 10 % apart: godot-vulkan 30 %.

From 2026-12-26T192527-desktop-speed-text.json, 2026-12-26T131706-desktop-speed-text.json and 2026-12-26T193227-desktop-sizes-text.json.

### Web

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| **cog** | **WebGPU** | **linear** | **SDF** | **247 000** | **1.2** | **3.8** | **1.45** | **357** | **188 KB** |
| Phaser | WebGL | sRGB | bitmap | 160 000 | 0.8 | 1.2 | 0.42 | 253 | 154 KB |
| raylib | WebGL2 | sRGB | bitmap | 113 000 | 1.5 | 1.8 | 1.16 | 169 | 53.8 KB |
| Bevy | WebGL2 | linear | bitmap | 38 500 | 4.2 | 4.6 | 0.75 | 266 | 2667 KB |
| PixiJS | WebGL2 | sRGB | bitmap | 34 000 | 4.0 | 5.1 | 0.07 | 659 | 117 KB |
| Defold | WebGL2 | sRGB | SDF | 26 000 | 4.0 | 4.0 | 3.00 | 244 | 616 KB |
| Godot | WebGL2 | sRGB | bitmap | 22 000 | 7.4 | 8.3 | 0.65 | 329 | 2990 KB |
| Ebitengine | WebGL2 | sRGB | bitmap | 10 500 | 15.7 | 24.5 | 13.48 | 294 | 3248 KB |

The median of the others holds 34 000; cog holds 7.26 times that, and is 1 of 8.

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Bevy | WebGPU | linear | bitmap | 38 500 | 4.9 | 5.3 | 1.46 | 367 | 2209 KB |
| PixiJS | WebGPU | sRGB | bitmap | 32 500 | 4.2 | 5.2 | 0.78 | 717 | 115 KB |

From 2026-12-26T192915-web-speed-text.json, 2026-12-26T134329-web-speed-text.json and 2026-12-26T193331-web-sizes-text.json.

### The other scenes

They draw no text and were not measured again. Their builds, made anew from this commit:

| Scene | Web build (WebGPU), brotli | Before | Desktop build |
|---|---|---|---|
| Empty | 179 KB | 178 KB | not built |
| Sprites | 182 KB | 182 KB | 11.6 MB |
| Shaders | 183 KB | 183 KB | 11.6 MB |
| Effects | 197 KB | 197 KB | 11.6 MB |
| Effects, sRGB numbers blended | 197 KB | 197 KB | 11.6 MB |

## The small game: the first tables, 2026-12-26

[benchmark: the small game in every engine, and its table](https://github.com/dvoyni/cog/issues/2111). cog at `c60e12eb`, whose library is `1b35e1ea`'s, three runs of each build, all good. The load is people walking a tile map of 4 864 tiles in two layers, each with 20 puffs of smoke and 20 sparks that add, all drawn by how low they stand, under a HUD of 3 bars, 40 slots and 20 labels; 910 people are 36 400 particles.

### Desktop

| Engine | Renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| Defold | OpenGL | sRGB | 3 980 | 1.5 | 2.0 | 193 | 6.4 MB |
| LÖVE | OpenGL | sRGB | 3 200 | 0.7 | 1.0 | 92 | 10.3 MB |
| raylib | OpenGL | sRGB | 1 980 | 1.7 | 2.6 | 67 | 1.0 MB |
| Godot | Vulkan | sRGB | 1 400 | 1.0 | 1.9 | 633 | 75.9 MB |
| Ebitengine | OpenGL | sRGB | 1 130 | 4.2 | 6.7 | 142 | 12.1 MB |
| **cog** | **Vulkan** | **linear** | **910** | **4.3** | **5.0** | **191** | **11.8 MB** |
| Bevy | Vulkan | linear | 460 | 5.4 | 7.0 | 384 | 44.3 MB |

The median of the others holds 1 690; cog holds 0.54 times that, and is 6 of 7.

Other renderers, and the fast ways:

| Engine | Renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| Godot, CPUParticles2D | Vulkan | sRGB | 1 530 | 1.5 | 1.7 | 521 | 75.9 MB |
| Godot, CPUParticles2D | OpenGL | sRGB | 1 180 | 2.3 | 2.5 | 192 | 75.9 MB |
| Godot | OpenGL | sRGB | 250 | 11.4 | 17.7 | 194 | 75.9 MB |

From 2026-12-26T223718-desktop-speed-game.json and 2026-12-27T004054-desktop-sizes-game.json.

### Web

| Engine | Web renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| raylib | WebGL2 | sRGB | 1 740 | 2.5 | 5.6 | 272 | 94.4 KB |
| Defold | WebGL2 | sRGB | 1 460 | 3.0 | 5.0 | 312 | 726 KB |
| PixiJS | WebGL2 | sRGB | 910 | 1.6 | 1.9 | 417 | 150 KB |
| Phaser | WebGL | sRGB | 800 | 2.5 | 4.1 | 434 | 218 KB |
| **cog** | **WebGPU** | **linear** | **620** | **5.0** | **6.8** | **473** | **265 KB** |
| Godot | WebGL2 | sRGB | 220 | 14.6 | 21.8 | 474 | 3105 KB |
| Ebitengine | WebGL2 | sRGB | 160 | 18.8 | 19.6 | 364 | 3275 KB |
| Bevy | WebGL2 | linear | 120 | 26.0 | 28.6 | 420 | 3097 KB |

The median of the others holds 800; cog holds 0.78 times that, and is 5 of 8.

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGL2 | sRGB | 1 600 | 1.4 | 3.1 | 410 | 154 KB |
| PixiJS, ParticleContainer | WebGPU | sRGB | 1 010 | 1.9 | 4.5 | 514 | 151 KB |
| PixiJS | WebGPU | sRGB | 830 | 2.0 | 2.3 | 534 | 148 KB |
| Godot, CPUParticles2D | WebGL2 | sRGB | 770 | 4.0 | 5.3 | 452 | 3105 KB |
| Bevy | WebGPU | linear | 0 | 24.6 | 25.8 | 571 | 2641 KB |

From 2026-12-26T233601-web-speed-game.json, 2026-12-26T231835-web-speed-game.json and 2026-12-27T004003-web-sizes-game.json.

Bevy through WebGPU held no load, not even 10 people, the fewest tried. PixiJS's `ParticleContainer`s through WebGPU stop with an error, "ubo batch got too big", at 1 040 people, 2 080 containers in a frame, so 1 010 is where they end, not where they fall under 60.

**cog is under the median on both,** 0.54 times it on desktop, sixth of seven, and 0.78 on the web, fifth of eight. Against the first tier: on desktop it holds 0.23 of Defold's people and 0.65 of Godot's, on the web 0.42 of Defold's and 2.8 times Godot's, whose CPU particles hold 1.24 times cog's there. raylib moves its particles by the game's loop, as cog does, and holds 2.2 times as many on desktop and 2.8 on the web.

**Where cog's time goes** on desktop, by clocks set around its parts, at 900 people, 16 ms a frame, the GPU about a third busy:

| Part of the frame | ms |
|---|---|
| `scene_sprites_derive`, each changed sprite's data | 4.6 |
| `scene_derive`, world transforms and bounds | 5.0 |
| sorting the view's draws | 2.0 |
| the rest of rendering | 3.4 |
| the game's own code, which moves everything | 0.7 |

A particle that fades changes its colour every frame. Each changed sprite is then written alone, on one thread, its world looked up under a lock, and its bounds are derived once by its chunk and once more alone, under two locks more. Sprites that only move, as in Sprites, pay neither. It is [scene: sprites that change every frame derived by their chunks, their bounds once](https://github.com/dvoyni/cog/issues/2181). The map's tiles stand still, and take part only in the sort and the drawing, 4 864 beside 36 000 particles, so a tilemap has no ticket.

**Linear light is not the cause.** The same game with the sRGB numbers blended, a trial build of its own kept nowhere, took turns with cog as it is: 870, 870 and 870 people against 830, 870 and 870, and 4.4 ms at 200 against 4.3 (`2026-12-26T232401-desktop-trial-game.json`, there named `cog-fast`). cog's own runs differ by as much between the two rounds: 910 to 950 people in the table's.

### Bevy's web builds, measured again

Every web build of Bevy's before this one ran all its constructors again at each call from the page. Bevy's own feature set calls them once, at the start; the benchmark's smaller set left that call out and kept the constructors. It was the benchmark's mistake, and Bevy's rows on the web in the tables above were too low. Each game now makes that call. Rebuilt and measured again, three runs each:

| Scene | Bevy's build | Held before | Held now |
|---|---|---|---|
| Sprites | WebGL2 | 3 100 | 5 600 |
| Sprites | WebGPU | no good run | 8 900, one good run of three |
| Shaders | WebGL2 | 400 | 700 |
| Shaders, Material2d and MeshTag | WebGPU | 38 600 | 38 600 |
| Effects | WebGPU | 10 000 | 10 400 |
| Effects | WebGL2 | 3 200 | 6 800 |
| Effects, Material2d and MeshTag | WebGPU | 29 500 | 30 800 |
| Text | WebGPU | 38 500 | 41 500 |
| Text | WebGL2 | 38 500 | 40 000 |

In Sprites, two of its runs through WebGPU lost the graphics device at 50 000 sprites, as its own way in Shaders does at each run. cog's place and the median of the others stay as they were in every scene; the tables above are not rewritten, and `tables.js` prints the new rows. The builds' sizes are the same to two kilobytes. Bevy on desktop runs its constructors once and was right.

## The small game: sprites that change every frame, 2026-12-27

[scene: sprites that change every frame derived by their chunks, their bounds once](https://github.com/dvoyni/cog/issues/2181). cog at `fae8b51b`; the other engines' numbers are the first tables'.

| Step | Date | cog's commit | Desktop (Vulkan): people held at 60 | median at 200, ms | p99, ms | Web (WebGPU): people held at 60 | median at 200, ms | p99, ms | Desktop build | Web build, brotli |
|---|---|---|---|---|---|---|---|---|---|---|
| The first tables | 2026-12-26 | `c60e12eb` | 910 | 4.3 | 5.0 | 620 | 5.0 | 6.8 | 11.8 MB | 265 KB |
| Changed sprites derived by their chunks, their bounds once | 2026-12-27 | `fae8b51b` | 1 980 | 2.2 | 2.6 | 910 | 3.5 | 4.8 | 11.8 MB | 266 KB |

**cog is above the median on both.** On desktop it holds 2.2 times what it did, 1.17 times the others' median of 1 690: third of seven, level with raylib (OpenGL) and past Godot (Vulkan), 1 400, and its CPU particles, 1 530. On the web it holds 1.5 times what it did, 1.14 times the median of 800: third of eight, level with PixiJS (WebGL2) and past Phaser (WebGL). Defold holds 3 980 on desktop (OpenGL) and 1 460 on the web (WebGL2), 2.0 and 1.6 times cog's. The three runs held 1 980, 1 980 and 2 070 on desktop, 910, 910 and 870 on the web.

- **The cause:** a sprite whose colour, picture or size changed was derived alone, on one thread, written through a lookup of its world under a lock; then its bounds were derived twice where it moved too, the second time alone, under two locks more.
- **The fix:** a changed sprite is written into its chunk's own columns, each column stamped once, many chunks on several threads; each sprite shown is looked up once an update, not once an entity; and bounds are derived once, by chunks. Nothing of it is about particles, and no public api changed.
- **`scene_api->update` alone,** timed with no window or GPU at 36 000 sprites outside the tree but where said, before and after, in ms:

| What changes every frame | Before | After |
|---|---|---|
| place and colour, as a particle's | 7.5 | 0.67 |
| colour | 3.5 | 0.35 |
| picture, no two neighbours' the same | 3.6 | 0.37 |
| place | 0.48 | 0.43 |
| nothing | 0.02 | 0.02 |
| place and colour, in the tree | 4.9 | 4.6 |

- **A first try was slower in one case:** with each thread looking its sprites up, neighbours of different pictures took 9.7 ms in place of 3.6, the threads waiting on each other for the lock. Hence one lookup of each sprite before the chunks are split.
- **Where only the colour changed** the bounds are still computed and compared, though never stamped: it is within the 0.35 ms.
- **In the tree** little is gained by a sprite that moves, since the walk of the tree is on one thread.
- **What is left on desktop,** profiled at 1 900 people, 14.4 ms a frame, the GPU about a third busy and not at its full clock: rendering on the main thread is about 10.5 ms, and `qsort` of the view's 80 000 draws alone about 5.8 of it. In a game whose blended draws keep an order, that sort is what a frame now waits for. It is a ticket of its own, [scene: a view's draws put in order without comparing them all every frame](https://github.com/dvoyni/cog/issues/2182).

### The other scenes, measured again

cog's middle run of three, before and after:

| Scene | Desktop (Vulkan): held at 60 | median, ms | Web (WebGPU): held at 60 | median, ms |
|---|---|---|---|---|
| Sprites, at 50 000 | 270 800, now 295 300 | 2.7, now 2.6 | 104 400, now 104 400 | 6.9, now 7.0 |
| Shaders, at 50 000 | 259 300, now 282 800 | 2.8, now 2.7 | 104 400, now 104 400 | 6.5, now 6.6 |
| Effects, at 5 000 (mean) | 27 100, now 27 100 | 3.2, now 3.2 | 27 100, now 27 100 | 3.1, now 3.1 |
| Text, at 10 000 | 320 000, now 397 500 | 0.46, now 0.48 | 247 000, now 247 000 | 1.20, now 1.23 |

None holds less. The 0.02 to 0.03 ms more in Text at 10 000 are not the change's: `scene_api->update` with 20 texts laid out again, timed alone with the two libraries in turns, took 0.053 ms after and 0.058 before. Text on desktop holds 1.24 times what it did, 3.92 times the others' median, level with LÖVE (OpenGL), whose Text objects, its fast way, hold 415 000. No place changed but that one and the small game's.

**The builds:** each web build is 1.2 to 1.4 KB larger in brotli, all of it `game.wasm`: the empty game 180 KB, Sprites 183, Shaders 184, Effects 199, Text 190, the small game 266. They are counted from the builds' files as `sizes.js` counts them, every other file being the same to the byte as in its last run, so `results/` has no new web sizes and `tables.js` still prints the old. Desktop's are as they were, 11.5 to 11.8 MB.

## The small game: a view's draws put in order without comparing them, 2026-12-27

[scene: a view's draws put in order without comparing them all every frame](https://github.com/dvoyni/cog/issues/2182). cog at `b2c70a13`; the other engines' numbers are the first tables'.

| Step | Date | cog's commit | Desktop (Vulkan): people held at 60 | median at 200, ms | p99, ms | Web (WebGPU): people held at 60 | median at 200, ms | p99, ms | Desktop build | Web build, brotli |
|---|---|---|---|---|---|---|---|---|---|---|
| Changed sprites derived by their chunks, their bounds once | 2026-12-27 | `fae8b51b` | 1 980 | 2.2 | 2.6 | 910 | 3.5 | 4.8 | 11.8 MB | 266 KB |
| Draws ordered by their keys' bytes, looks found once by each thread | 2026-12-27 | `b2c70a13` | 2 690 | 1.8 | 2.1 | 1 130 | 2.5 | 3.4 | 11.8 MB | 267 KB |

**cog holds 1.36 times what it did on desktop and 1.24 times on the web:** 1.59 times the others' median of 1 690 on desktop and 1.41 times that of 800 on the web, all three runs the same on each. It is third of seven on desktop, now ahead of raylib (OpenGL), 1 980, behind Defold, 3 980, and LÖVE, 3 200 (both OpenGL); and third of eight on the web, now ahead of PixiJS (WebGL2), 910, behind raylib, 1 740, and Defold, 1 460 (both WebGL2). PixiJS' ParticleContainer, its fast way, holds 1 600 there (WebGL2), more than cog. Since the first tables cog holds 3.0 times as many on desktop and 1.8 times on the web.

- **Two causes, not one.** The sort compared a view's entries with one another, through a table of their looks. And the threads that gather what draws waited on each other: wherever two neighbours' material or atlas differed, a thread took the locks of the mesh's and the material's lookups, then that of the list of looks. The profile that named the sort did not show the second, where the main thread waits and does no work.
- **The fix:** an entry has one number of 64 bits, its draw order and depth, or for an opaque one its look and depth, and entries are put in order by its bytes, comparing none; a view in order already is left as it is. Each thread's share of the gather remembers up to 32 looks it found, not only the last. Opaque draws gain as much, and no public api changed.
- **Rendering alone,** timed on the CPU with no window or GPU, before and after, in ms:

| What is drawn | Before | After |
|---|---|---|
| 1 900 people, 77 900 sprites, ordered by height as in the game | 9.7 | 3.0 |
| the same, all at one depth, so in order already | 5.0 | 2.6 |
| the same, opaque | 9.4 | 2.2 |
| 200 people, ordered by height | 0.76 | 0.34 |

- **The memory an order needs is kept between frames.** It is too large for a block of a thread's arena, so taken from there the system gave and cleared it again every frame: in a first try of this change that cost about 0.9 ms at 1 900 people, and made a view in order already slower than before.
- **What is left on desktop,** profiled at 2 700 people, about 16 ms a frame, the GPU under a fifth busy: the order is about 6 % of the main thread's time. The largest single part is copying memory, 16 %; the rest is spread over some thousands of draws a frame, in scene, gfx and wgpu, no function of them much above 5 %.

### The other scenes, measured again

cog's middle run of three, before and after:

| Scene | Desktop (Vulkan): held at 60 | median, ms | Web (WebGPU): held at 60 | median, ms |
|---|---|---|---|---|
| Sprites, at 50 000 | 295 300, now 295 300 | 2.6, now 2.5 | 104 400, now 113 800 | 7.0, now 6.3 |
| Shaders, at 50 000 | 282 800, now 248 300 | 2.7, now 2.7 | 104 400, now 100 000 | 6.6, now 7.1 |
| Effects, at 5 000 (mean) | 27 100, now 27 100 | 3.2, now 3.2 | 27 100, now 27 100 | 3.1, now 3.1 |
| Text, at 10 000 | 397 500, now 397 500 | 0.48, now 0.47 | 247 000, now 247 000 | 1.23, now 1.22 |

**Shaders' lower numbers are not the change's.** Both libraries were run again in turns:

- On desktop, three runs each: both held 270 800, 282 800 and 282 800.
- On the web a launch takes one of two speeds, about 6.6 ms at 50 000 or about 7.3, whichever library it has: 8 of 12 launches were at the slower with this one and 7 of 12 with the one before. So web Shaders' number moves by about a tenth from one measurement to the next.

No place changed.

**The builds:** each web build is 0.2 to 0.6 KB larger in brotli, counted as in the section above: the empty game 180 KB, Sprites 184, Shaders 185, Effects 199, Text 190, the small game 267. Desktop's are as they were.

## cog measured again with main merged in, 2026-12-27

[benchmark: cog measured again with main merged in, for the page](https://github.com/dvoyni/cog/issues/2189). cog at `2724cdc5`, every scene from that one commit; the other engines' speed is the first tables', since their versions have not changed. The full suite was green on Linux and on a Mac before it. These are the numbers for `docs/engine-comparison.md`.

| Scene | Desktop (Vulkan): held at 60 | at the shared load, ms | place | times the others' median | Web (WebGPU): held at 60 | at the shared load, ms | place | times the others' median |
|---|---|---|---|---|---|---|---|---|
| Sprites | 248 300 | 2.5 | 1 of 7 | 4.22 | 109 000 | 6.3 | 2 of 8 | 7.68 |
| Shaders | 270 800 | 2.7 | 1 of 7 | 15.93 | 100 000 | 7.1 | 1 of 8 | 12.20 |
| Effects | 27 100 | 3.2 | 5 of 7 | 0.79 | 27 100 | 3.1 | 4 of 8 | 2.01 |
| Effects, the sRGB numbers blended | 54 200 | 1.7 | | | 51 900 | 1.7 | | |
| Text | 349 000 | 0.5 | 2 of 7 | 3.44 | 247 000 | 1.2 | 1 of 8 | 7.26 |
| The small game | 2 470 | 1.8 | 3 of 7 | 1.46 | 1 130 | 2.5 | 3 of 8 | 1.41 |

**One place is lost: Text on desktop,** level with LÖVE (OpenGL) before, 397 500 characters, and now second to it. And cog's fast way in Effects on the web holds 51 900, level with PixiJS' ParticleContainer (WebGPU), where it held 54 200; its three runs held 51 900, 51 900 and 54 200.

Sprites, Text and the small game held less on desktop than the same morning, so the build of `b2c70a13` and this one were run in turns at one high load, the median frame in ms:

| Threads | Sprites, 270 000: before | now | Text, 370 000: before | now | The small game, 2 600: before | now |
|---|---|---|---|---|---|---|
| where the system puts them, 4 runs | 14.6 | 14.8 | 15.4 | 17.2 | 14.7 | 14.6 |
| on the processor's half with the larger cache, 2 runs | 12.3 | 12.3 | 14.4 | 15.1 | 11.8 | 11.7 |
| on its other half, 2 runs | 16.7 | 16.8 | 15.6 | 17.0 | 14.0 | 14.2 |

- **Sprites and the small game are as they were.** What differs is the half of the 7950X3D their threads land on, which changes from start to start and makes a frame up to a third longer. The numbers above are kept as the runs gave them, as every other engine's are.
- **Text is slower by the new loop:** the main thread now sleeps while the update runs, where it applied the GPU work the update queued beside it. It is a ticket of its own, [platform: the main thread applies the GPU work an update queues while it waits for it](https://github.com/dvoyni/cog/issues/2194).

**The builds,** counted again for every engine, all but cog's as they were, or within 1 KB in two of Bevy's: cog's web build in brotli is 181 KB empty, 184 in Sprites and Shaders, 199 in Effects, 190 in Text and 267 in the small game; its Linux build 11.5 to 11.8 MB.

## The small game: less work for the same draws, 2026-12-28

[scene, gfx: what keeps the small game behind Defold's, and what brings it nearer](https://github.com/dvoyni/cog/issues/2191). cog at `49381c05` with this change; the other engines' speed and sizes are as they were.

| Step | Date | cog's commit | Desktop (Vulkan): people held at 60 | median at 200, ms | p99, ms | Web (WebGPU): people held at 60 | median at 200, ms | p99, ms | Desktop build | Web build, brotli |
|---|---|---|---|---|---|---|---|---|---|---|
| Measured again with main merged in, above | 2026-12-27 | `2724cdc5` | 2 470 | 1.8 | 2.0 | 1 130 | 2.5 | 3.1 | 11.8 MB | 267 KB |
| State given once, runs of neighbours ordered as one, culling on several threads | 2026-12-28 | `49381c05` and this | 3 340 | 1.4 | 1.7 | 1 600 | 2.5 | 3.8 | 11.9 MB | 287 KB |

**cog is second on both:** of seven on desktop, behind Defold, 3 980, and level with LÖVE, 3 200 (both OpenGL); of eight on the web, behind raylib, 1 740, and now ahead of Defold, 1 460 (both WebGL2). It holds 1.98 and 2.00 times the others' median. Its three runs held 3 340, 3 490 and 3 340 on desktop, 1 340, 1 600 and 1 600 on the web.

**The cause was no single part.** Profiled before anything changed, at 2 600 people, about 111 000 sprites in 8 000 draws, the main thread copied memory 15 % of its time, the driver took 12 %, putting the draws in order 6 %, and the rest was spread over what is done for each draw. So each step does less of something, and the public api, the shaders' side and the order of the draws are as they were.

Each step beside the one before, their builds in turns, the median frame in ms, desktop at 2 600 people on the processor's half with the larger cache, the web at 1 100, where one build moved by a tenth between the three sittings these are from:

| Step | Desktop | Web |
|---|---|---|
| Before | 11.5 | 12.1 to 13.2 |
| An update made in the render callback written from where its data is, which the device alone copies | 11.3 | not run |
| A pass given only the pipeline, bind groups and buffers it does not have, and a group of bindings not looked up again while nothing in it changed | 8.9 | not run |
| A binding set again to what it is passed over, by gfx and by scene | 8.4 | 10.9 |
| Neighbours of one depth, order and look put in order as one: a layer of tiles, an emitter's particles | 7.6 | 10.3 |
| What a view culls looked at on several threads | 7.3 | the same, 10.9 beside 10.9 |

- **The first step** gave under 3 % alone, and 3.2 % on desktop and 2.8 % on the web once the rest was in, so it stays. The last gives 4 % in the small game on desktop, 4 % in Sprites and 7 % in Shaders, and nothing on the web, which has one thread, and no slower there.
- **Tried and not taken,** each under 3 %: gathering what moved on several threads, 2.3 %; each look's pipeline found once a pass, 0.7 %; uploads gathered to 1 MB, 0.9 % on desktop and nothing on the web. Wider digits for the sort gave about 0.1 ms, timed alone.
- **What runs of neighbours cost** where there are none, each sprite at a depth of its own: about 0.1 to 0.25 ms for 100 000 sprites, timed alone; for the small game's the sort alone went from 0.80 ms to 0.18.
- **What is left on desktop,** of the main thread's time at 2 600 people: draws recorded 16 % and encoded 10 %, and the driver 16 %, most of it for them; what moved gathered and copied to the device 18 %; gathering what draws 11 % and laying it out 8 %. The number of draws is the largest, and is a ticket of its own: [scene: fewer draws where neighbours differ only in atlas or blending](https://github.com/dvoyni/cog/issues/2327).

### Every scene, measured again

| Scene | Desktop (Vulkan): held at 60 | at the shared load, ms | place | times the others' median | Web (WebGPU): held at 60 | at the shared load, ms | place | times the others' median |
|---|---|---|---|---|---|---|---|---|
| Sprites | 336 300 | 2.4 | 1 of 7 | 5.71 | 118 900 | 6.2 | 2 of 8 | 8.37 |
| Shaders | 308 400 | 2.5 | 1 of 7 | 18.14 | 104 400 | 7.2 | 1 of 8 | 12.73 |
| Effects | 27 100 | 3.3 | 5 of 7 | 0.79 | 28 300 | 3.1 | 4 of 8 | 2.10 |
| Effects, the sRGB numbers blended | 54 200 | 1.8 | | | 54 200 | 1.7 | | |
| Text | 493 500 | 0.4 | 1 of 7 | 4.86 | 293 500 | 1.0 | 1 of 8 | 8.63 |
| The small game | 3 340 | 1.4 | 2 of 7 | 1.98 | 1 600 | 2.5 | 2 of 8 | 2.00 |

These hold what `main` gained since `2724cdc5` too, Text above all. This change alone, both libraries in turns at one high load, the median frame in ms, desktop's threads on the half with the larger cache:

| Scene | Desktop: load | before | now | Web: load | before | now |
|---|---|---|---|---|---|---|
| Sprites | 200 000 | 7.9 | 6.9 | 100 000 | 13.6 or 14.9 | 13.6 or 14.9 |
| Shaders | 200 000 | 8.3 | 7.1 | 100 000 | 14.2 or 15.6 | 14.2 or 15.4 |
| Effects (mean) | 20 000 | 12.3 | 12.3 | 20 000 | 12.4 | 12.2 |
| Text | 300 000 | 10.6 | 9.7 | 250 000 | 16.4 | 14.5 |

None is slower. On the web a launch of Sprites or Shaders takes one of two speeds, whichever library it has. Text on desktop held 349 000, 493 500 and 515 500 characters in its three runs, though at 300 000 seven runs in turns gave 9.6 to 9.7 ms each with its threads kept on one half of the processor. The runs that count leave them where the system puts them.

**The builds:** the web's are 18 to 20 KB larger in brotli than on 2026-12-27, 200 KB empty, 203 in Sprites, 204 in Shaders, 218 in Effects, 209 in Text and 287 in the small game. This change is 0.5 to 0.7 KB of it; the rest came to `main` in between. The Linux builds are 11.7 to 11.9 MB. Only cog's were counted: `rows.js` now takes the newest size of each build, as it did the newest runs.
