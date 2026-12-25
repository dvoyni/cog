# What fills cog's web build, and what can come off it

For [web: what fills cog's web build, and what can come off it](https://github.com/dvoyni/cog/issues/2091), 2026-12-25, at cog 86e24edd with Zig 0.17.1, Binaryen 134, terser 5.51.4 and brotli at quality 11.

Every number is measured here from cog's own source, unless a source is named. Kilobytes are of 1000 bytes. **The empty game** is `bench/engines/empty/cog/main.c` on the branch `dvoyni/benchmark-engines`: one PNG sprite through scene, with core, platform, gfx, ecs, scene and the PNG decoder registered and nothing else.

## In short

- The empty game is 219.5 KB in brotli: 177.5 of `game.wasm`, 41.7 of `cog.js`, 0.2 of page.
- Four changes that take nothing from a game bring it to **174.2**: `-Oz`, comments off the embedded WGSL, `wasm-opt -Oz`, and a minified `cog.js`. All 45 of cog's web smoke checks pass with the four together.
- Cutting `cog.js` to what a game imports saves a small game 5 KB more, and one that registers every builtin 0.2 to 0.4.
- The rest is code that is linked and not used. Text is the largest such part: about 30 KB with the default font.
- Phaser's 135 KB is within reach only with text out of the game. PixiJS' 75 is not in reach by any of this.
- **What `-Oz` and `wasm-opt` do to speed is not measured.** The benchmark's rule is that the build whose size is told is the one whose speed is, so they wait for the Sprites run.

## What fills it

### game.wasm, 597 575 bytes, 177 510 in brotli

From the linker's map: `wasm-ld --Map` over the same objects, whose output is byte for byte the one `zig cc` writes. The brotli column is how much smaller the whole file gets with those bytes cut out, so the parts do not add up to the whole.

| Part | Code | Data | Brotli |
|---|---|---|---|
| gfx, without `stb_truetype` | 170 854 | 21 302 | 60 169 |
| gfx's `stb_truetype` | 25 433 | 0 | 8 866 |
| scene | 141 729 | 41 187 | 45 253 |
| platform | 63 023 | 2 784 | 16 053 |
| libc and compiler_rt | 32 202 | 5 682 | 16 103 |
| string literals of every module, merged by the linker | 0 | 29 401 | 8 583 |
| core | 25 379 | 468 | 7 565 |
| ecs | 25 522 | 386 | 6 372 |
| decoder (PNG) | 1 974 | 100 | 644 |
| the game | 1 059 | 0 | 301 |

What is embedded:

- The default font, `cog:fonts/default`, JetBrains Mono's Latin-1: 16 044 bytes, 9 038 in brotli, the largest single item.
- The WGSL: 39.2 KB in scene and 1.0 in gfx, about half of it comments and indentation.

libc's 16 KB is mostly `printf_core` (9.6 KB of code, 3.6 in brotli) and what it brings, such as 128-bit float arithmetic for `long double`, then `qsort_r` and the trigonometry's large-argument reduction.

### cog.js, 179 911 bytes, 41 727 in brotli

| Part | Bytes | Brotli |
|---|---|---|
| gfx, `webgpu.js` and `bitmap.js` | 55 116 | 10 455 |
| platform | 50 799 | about 12 300 |
| audio | 29 032 | 6 814 |
| the layout of `webgpu.h` | 20 024 | 3 824 |
| the decoders | 13 138 | about 3 200 |
| network | 9 087 | about 2 100 |
| core | 2 634 | 621 |

Every game has the whole file, whatever it registers. The empty game imports 115 of its 162 functions.

## What can come off, and takes nothing from a game

Each row is on top of the ones above it. Sizes in brotli, the empty game.

| Change | Saves | Total after |
|---|---|---|
| today | | 219.5 |
| cog's C compiled with `-Oz`, where ReleaseSmall gives `-Os` | 10.5 | 209.0 |
| comments and indentation off the embedded WGSL | 5.6 | 203.4 |
| `wasm-opt -Oz` over the linked `game.wasm` | 9.0 | 194.4 |
| `cog.js` minified | 20.2 | 174.2 |

Three of cog's examples, which register every builtin, `game.wasm` and `cog.js` in brotli:

| Example | Today | With the four |
|---|---|---|
| minimal | 258.1 + 41.7 | 219.6 + 21.5 |
| sprites | 262.0 + 41.7 | 226.8 + 21.5 |
| wickwalk | 275.9 + 41.7 | 240.0 + 21.5 |

**Checked:** `zig build test-web` passes with `-Oz` and the bare WGSL. `tests/web/smoke.js` then passes, 45 of 45, over the same folders after `wasm-opt` and the minified `cog.js`, and again with each game's `cog.js` cut to its imports.

### `-Oz`

One flag in `build.zig`'s `c_flags` for the web in ReleaseSmall. Not tried: `-Oz` on libc, which Zig builds itself.

`-flto` is worth less: 3.3 KB over `-Os`. `-fmerge-all-constants` saves 0.1.

For scale, ReleaseFast is 192.4 KB where today's is 177.5, and 182.6 after `wasm-opt`.

### WGSL comments

cog's preprocessor writes its directives as `//#if`, `//#else` and `//#endif`, so only a `//` with no `#` after it is a comment. The measured strip leaves each line in its place, empty, so that an error's line number stays right. It would happen in cog's build, between `src/*/builtin/wgsl/` and `#embed`, for every target.

### wasm-opt

- It is a tool of Binaryen's, which cog neither builds nor ships. It needs the wasm features named, since a stripped module no longer lists them: `--enable-bulk-memory --enable-bulk-memory-opt --enable-sign-ext --enable-nontrapping-float-to-int --enable-mutable-globals --enable-multivalue --enable-reference-types --enable-extended-const`.
- 47 KB of what it takes before compression is padding the linker leaves in addresses, 2.9 KB in brotli. `wasm-ld --compress-relocations` takes the same off, but `zig cc` 0.17.1 refuses that option.
- `--converge` gains nothing steady.
- Three places it could run: the game's own step, named in cog's docs with the flags; `cogtool bundle web`, given its path, as it already runs `apksigner` for Android; or not at all.

### Minifying cog.js

| How | Bytes | Brotli | Gzip |
|---|---|---|---|
| today | 179 911 | 41 727 | 48 481 |
| comments and indentation off, names kept | 124 075 | 26 242 | 30 109 |
| terser, names kept | 107 946 | 25 071 | 28 335 |
| terser, names shortened | 77 107 | 21 540 | 24 243 |
| the same, cut to the empty game's imports | 60 372 | 16 500 | 18 607 |

cog's build joins the scripts itself, with no bundler and no npm (architecture.md, Repository). Ways to keep that:

1. **A minified file committed,** as `classes.dex` is: `zig build minify-js` runs a pinned terser, and CI, which has node and npm already, fails where the file differs. A game's build needs nothing. Costs: a 77 KB file that changes with every change to a script, and node for whoever changes one.
2. **A lexer in cog's build** that drops comments and indentation: 15.5 of the 20.2 KB, with no tool and no committed file. It must know strings, templates and regular expressions.
3. **Left to the game.** Every game does it, or does not.

In each, Debug keeps the readable file.

### Cutting cog.js to a game's imports

`game.wasm` names what it imports from `cog.js`, and each function there is one assignment, so what is not imported can be found without guessing. It saves the empty game 5.0 KB and an example that registers every builtin 0.2 to 0.4. It must run after the game is linked, so in `cogtool bundle web`, and dropping what the removed functions alone used needs a real JavaScript tool there.

A coarser cut needs none: one `cog.js` of parts, audio's, network's and the sound decoders' left out by the bundler where nothing of theirs is imported. Not measured apart.

## What a game does not use and still links

An api is a struct of every function in it, so registering a module links all of it. These are what the empty game never calls, measured as above on today's build. **They are bounds, not savings:** other code calls some of it, so a split would give less.

| Part | Brotli |
|---|---|
| Text: the default font, `font.c`, `text.c`, `stb_truetype`, scene's texts and their shader | 29.6 |
| the same with scene's debug drawing, which draws text | 33.7 |
| of that, the default font alone | 9.0 |
| scene's debug drawing alone | 3.9 |
| lit and unlit shaders, lighting and lights | 3.5 |
| scene's sounds and animation | 2.6 |
| the image distance field and the design size | 1.9 |
| readbacks | 1.2 |
| the tests' steps in platform | 1.0 |

How they could come off is known already: the decoders were taken off the same way, each linked by its own register call.

Built and measured over the 174.2 KB:

| Change | Saves | Total after | What a game loses |
|---|---|---|---|
| the default font cut to ASCII | 3.5 | 170.7 | accents in debug text, and in text with no font of the game's |
| the default font registered by a call of its own | 9.5 | 164.7 | text with nothing loaded, unless it makes the call |

With all of text behind a register call the empty game would come to 140 at the very least, by the bound.

## Not measured

- Speed under `-Oz` and `wasm-opt`.
- Browsers other than Chromium with the minified file.
