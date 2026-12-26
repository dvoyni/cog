# What loading a large glTF costs, and what cgltf, meshopt and Draco change

For [gltf: what loading a large file costs, and what cgltf, meshopt and Draco change](https://github.com/dvoyni/cog/issues/2130), 2026-12-26, at cog b7e7384e with Zig 0.17.1. The choices are made in the tickets after it: [the mesh layout](https://github.com/dvoyni/cog/issues/2134), [the reader and the extensions](https://github.com/dvoyni/cog/issues/2135) and [loading without a hitch](https://github.com/dvoyni/cog/issues/2136).

Every number is measured here, unless marked **read**, with its source. Kilobytes are of 1000 bytes. *Web* is WebAssembly with no SIMD, as cog's web build is today. *First* is the first run in a fresh process, which is what a page's load gets.

## In short

- **Images are most of a level's load.** A level of 54 MB is ready in 0.9 to 1.1 s in Chromium and 0.5 s natively. Its 48 images take about 1.1 s of one thread's work natively to decode; all the work on its geometry and JSON is 58 to 65 ms on the web.
- **The hitches on the web are four single steps:** copying the arrived file into the game's memory, 20 ms; the loader, 58 to 65 ms as one item; the meshes' upload, 28 to 33 ms in one frame; and the images' upload, up to 82 to 98 ms in one frame, 157 at worst. Cutting the loader into items cures only the second. On a machine four times slower the loader is 230 to 240 ms.
- **A loader cut by primitive has steps of a few milliseconds,** but for two: the JSON, 14.5 ms with cgltf and 2.5 with a reader of cog's own, and tangents, 112 ms for the largest primitive with MikkTSpace and 14 with meshoptimizer's.
- **A character with many clips is nearly all JSON:** 2 MB of the Knight's 3.7, and 95 % of the time its loader takes.
- **cgltf adds 18.8 KB to the gzipped game; a prototype of cog's own adds 10.5** and reads the level's JSON 6 to 11 times faster on the web, but it reads no skins or clips yet.
- **`cgltf_parse` refuses a file whose scene names a node that is no root.** [482 of the 3384 pack files](https://github.com/dvoyni/cog/issues/2129) are such files. cgltf also has over a dozen reports of memory errors open since May with no answer.
- **meshopt is cheap and Draco is not.** After gzip, the level's geometry goes from 12.3 MB to 3.1 with meshopt and 2.1 with Draco. meshopt adds 2.5 KB gzipped and decodes the level in 15 ms on the web, 6 with SIMD; Draco adds 44.4 KB and takes 153 ms, SIMD or not.
- **Neither touches the images,** 24 MB of the level's 54.

## The three models

| | File | JSON | Geometry | Images | Primitives | Vertices | Triangles |
|---|---|---|---|---|---|---|---|
| **Prop**, DamagedHelmet | 3.77 MB | 2 KB | 0.56 MB | 5 JPEGs of 2048², 3.2 MB | 1 | 14,556 | 15,452 |
| **Character**, KayKit's Knight | 3.66 MB | **1.97 MB**, 76 clips | 1.7 MB, clips included | 1 PNG, 14 KB | 15 | 7,024 | |
| **Level**, composed | 54.2 MB | 0.46 MB | 29.8 MB | 33 JPEGs of 2048², 15 PNGs, 24.0 MB | 236 | 726,049 | 906,268 |

The level's images are 592 MB once decoded to RGBA. Its largest primitive has 115,200 vertices and 277,248 indices.

## Where the time goes

### The level, part by part

Milliseconds, one thread. *Longest* is the largest primitive alone, on the web. The rows in bold are what a load needs at the least.

| Part | Native | Web, median | Web, first | Longest |
|---|---|---|---|---|
| **JSON**, cgltf's parser | 1.7 | 8.4 | 14.5 | the same, one step |
| `cgltf_validate` | 0.12 | 1.2 | 1.6 | the same, one step |
| **Vertices**, copied and interleaved to 32 bytes, by typed loops | 0.88 | 1.1 | 1.5 | 0.16 |
| the same by `cgltf_accessor_unpack_floats`, then interleaved | 2.0 | 1.9 | 4.2 | 0.29 |
| the same by `cgltf_accessor_read_float`, a vertex at a time | 7.0 | 23.8 | 24.4 | 3.7 |
| **Indices** to 32 bits, by a typed loop | 0.68 | 0.82 | 1.2 | 0.08 |
| the same by `cgltf_accessor_read_index` | 2.8 | 8.7 | 12.7 | 0.8 |
| **`mesh_create`**, its work before the GPU | 5.5 | 11.8 | 15.3 | 1.6 |
| of which bounds | 3.75 | 9.6 | 9.7 | 1.43 |
| bounds by a plain loop over floats | 0.32 | 2.0 | | |
| Smooth normals, made for every primitive | 3.2 | 5.0 | 5.2 | 0.57 |
| Flat normals, as the specification asks | 4.6 | 6.9 | 10.1 | 0.89 |
| Tangents, MikkTSpace, for every primitive | **681** | **939** | **971** | **112** |
| Tangents, meshoptimizer's | 77 | 105 | 109 | 14.3 |
| Tangents, sums at each vertex | 9.2 | 15.7 | 16.6 | 1.8 |

- **As a `.gltf`** only the JSON differs, 0.68 MB with its indents: 2.0 ms natively, 8.8 on the web, 17 first.
- **SIMD** switched on for the compiler changes these parts hardly at all. `-O3` in place of `-Os` helps cgltf's accessors, 23.8 to 10.1 ms, and its parser, 8.4 to 7.4.
- **`mesh_create`'s bounds** are its largest part, 5 to 12 times slower than a plain loop.

### The prop and the character

Milliseconds: native, web median, web first.

| Part | Prop | Character |
|---|---|---|
| JSON, cgltf | 0.01, 0.02, 1.2 | **4.2, 7.8, 16.7** |
| Vertices, typed loops | 0.02, 0.02, 0.07 | 0.01, 0.01, 0.05 |
| `mesh_create` before the GPU | 0.11, 0.22, 0.70 | 0.05, 0.11, 0.32 |
| Smooth normals | 0.06, 0.09, 0.17 | 0.03, 0.04, 0.10 |
| Tangents, MikkTSpace | 11.5, 14.4, 24.8 | 4.7, 6.0, 9.4 |
| Tangents, meshoptimizer's | 1.2, 1.6, 3.1 | 0.6, 0.9, 1.6 |

### Images

- **Natively,** by cog's decoders on one thread: the level's 33 JPEGs take 1018 ms, the longest 63; its 15 PNGs 54 to 57, the longest 17.
- **In Chromium** the browser decodes off the main thread, and the call itself holds it for 0.2 to 0.4 ms.

The same twelve images of 2048² in four formats:

| Format | Size | Native, one thread | Chromium, all at once | Chromium, each alone |
|---|---|---|---|---|
| JPEG | 7.06 MB | 476 ms | 177 ms | 39 ms |
| PNG | 42.1 MB | 421 ms | 149 ms | 31 ms |
| WebP, quality 85 | 2.59 MB | 185 ms | 121 ms | 28 ms |
| WebP, lossless | 26.9 MB | 557 ms | 219 ms | 51 ms |

### Uploads, on the main thread

| | Native | Web |
|---|---|---|
| A texture of 2048² with its mips, from pixels | 2.5 to 3.2 ms | 1.4 ms |
| The same from the browser's decoded image | | 3.3 ms; the level's 48 take 139 to 184 |
| The level's meshes, 28 MB | 3.8 ms | 7.1 ms warm, 28 to 33 in the load's own frame |
| One mesh of 3.7 MB | 0.38 ms | 0.70 ms |

## Whole loads through cog

A throwaway game loads each file with one loader: cgltf, typed loops, `mesh_create` and `texture_create_image`, with no normals or tangents made. Five runs each, the files from a server on the same machine.

| | Ready | The loader, one item | of which JSON, meshes, images' bytes | Longest frame |
|---|---|---|---|---|
| **Web,** level `.glb` | 919 to 1071 ms | **58 to 65 ms** | 13 to 16, 35 to 40, 9 | 82 to 98 ms, once 157 |
| level `.gltf`, images beside | **634 to 796 ms** | not kept apart | | 49 to 89 ms |
| level `.glb`, processor slowed 4 times | 2.5 to 2.7 s | **230 to 241 ms** | 50 to 53, 145 to 152, 36 | not kept apart |
| prop | 128 to 175 ms | 3.3 to 3.6 ms | | 15 to 22 ms |
| character | 70 ms | 17 to 18 ms | 16.5 to 17.4 of JSON | |
| **Native,** level `.glb` | 499 to 538 ms | 31 to 101 ms, on a worker | 3, 16 to 19, the rest | |
| level `.gltf` | 422 to 445 ms | | | |
| prop | 100 ms | 1.7 ms | | |
| character | 50 ms | 10.3 ms | 10 of JSON | |

### The longest steps on the web, and what cuts each

For the level's `.glb`, in the order they come:

| Step | Time | Slowed 4 times | Can it be cut |
|---|---|---|---|
| The file copied into the game's memory | 20 ms | up to 181 | by reading in pieces; with images beside, the largest is 30 MB and 11 ms |
| JSON | 13 to 16 ms | 50 to 53 | not with cgltf; a reader of cog's own takes 2.5 |
| Meshes made | 35 to 40 ms | 145 to 152 | by primitive, the longest then about 2 ms |
| Images' bytes copied out of the `.glb` | 9 ms | 36 | by image; none with images beside |
| Meshes uploaded | 28 to 33 ms in one frame | 103 to 110 | only by making them over several frames |
| Images uploaded | **82 to 98 ms** in one frame, 15 to 22 images at once | | by a limit a frame, about 3.3 ms each |

**Uploads are outside the background budget.** Images that finish decoding together are all uploaded in the next frame, however the loader is cut. The longest time between two updates was 137 to 267 ms.

### Memory

| | Before | Most |
|---|---|---|
| The game's memory, level `.glb` | 17.3 MB | 170.9 MB, never given back, since WebAssembly's memory only grows |
| The same, `.gltf` with images beside | 17.3 MB | **117 to 124 MB** |
| Chromium's page process, `.glb` | 313 MB | 1029 MB |
| The same, `.gltf` | 320 MB | 939 MB |
| Chromium's GPU process | | 200 to 250 MB more |
| A native process, `.glb` | 193 MB | 1020 to 1160 MB |

- **All the images are decoded at once,** on the web and natively: 592 MB of pixels at the same time. A phone may not have that; no phone was tried.
- **cgltf's own memory** is 0.8 MB for the level on the web, 1.9 at its peak, and 3.2 for the Knight, 8.9 at its peak.

## Layouts, normals and tangents

For [the mesh layout](https://github.com/dvoyni/cog/issues/2134). The level's 726,049 vertices:

| A vertex | Bytes | Memory | Native | Web | Longest |
|---|---|---|---|---|---|
| Position, normal, UV, all floats | 32 | 23.2 MB | 0.88 ms | 1.1 ms | 0.16 ms |
| the same with a tangent of four floats | 48 | 34.9 MB | not measured | | |
| Position in floats, normal `snorm8x4`, UV `float16x2` | 20 | 14.5 MB | 1.6 ms | 5.6 ms | 0.79 ms |
| the same, position `unorm16x4` | 16 | 11.6 MB | 1.9 ms | 7.2 ms | 1.03 ms |

- **Packing is cheap:** 4 to 6 ms for the whole level on the web.
- **Positions of 16 bits** need a scale and an offset for each mesh, in its node or in the shader.
- **A quantized file's formats** fit cog's four-component ones, since glTF pads three components of 8 or 16 bits to 4 bytes. [`KHR_mesh_quantization`](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_mesh_quantization) also allows positions and UVs that are plain integers, not normalized (**read**). WebGPU hands those to a shader as integers, and cog's shaders read floats, so they must be converted. gltfpack writes such positions by default; gltf-transform writes normalized ones.

Tangents against MikkTSpace's, which normal maps are baked for, at each corner under a normal map, for the prop, Khronos' WaterBottle and the level:

| | Within 1° | Added to the gzipped game | Level on the web, longest |
|---|---|---|---|
| [MikkTSpace](https://github.com/mmikk/MikkTSpace) | itself | 7.7 KB | 939 ms, 112 |
| [meshoptimizer's](https://github.com/zeux/meshoptimizer) `meshopt_generateTangents`, its compatible mode | **100.0 %** on all three | **1.9 KB** | 104 ms, 14.3 |
| the same, its default mode | 87, 88 and 94 % | 1.9 KB | 105 ms, 14.3 |
| Sums at each vertex | 87, 79 and 93 %, up to 1.8 % of them mirrored | not measured | 15.7 ms, 1.8 |

- **A vertex may need two tangents,** so it must be split: 0.0 %, 1.6 % and 0.1 % of the vertices in the three files.
- **Only primitives under a normal map need tangents:** in the level 24 of 236, though with 562,680 of its vertices.

## The readers

For [the reader and the extensions](https://github.com/dvoyni/cog/issues/2135). Readers of JSON alone are in [their own ticket](https://github.com/dvoyni/cog/issues/2128).

*Added* is to a game with core, platform, gfx, ecs, scene and the PNG and JPEG decoders, 209.2 KB gzipped. Times are the least for reading and checking: native, web, and web first.

| Reader | Added, gzipped | Brotli | Native binary | Knight, 1.97 MB of JSON | Level `.glb` |
|---|---|---|---|---|---|
| [cgltf](https://github.com/jkuhlmann/cgltf) | 18.8 KB | 16.2 | 88 KB | 4.7, 8.0, 18 ms | 1.8, 8.5, 15.3 ms |
| **a prototype of cog's own** | **10.5 KB** | 9.2 | 31 KB | **2.6, 3.1, 5.7 ms** | **0.56, 0.80, 2.5 ms** |
| [tinygltf](https://github.com/syoyo/tinygltf) v3, now in C | as cgltf: 19.5 to its 19.4 in an empty program | | | 19.1, 11.6, 27 ms | 23.8, 5.6, 31 ms |
| [fastgltf](https://github.com/spnda/fastgltf), C++20 | did not compile for the web with Zig | | 948 KB as a program | 2.7 ms | 19.2 ms, since it copies the file |

- **The prototype is about 100 dense lines** and reads no skins or clips, which will add to it. Its accessors, views, nodes and counts equal cgltf's on 16 files.
- **None of the others beats cgltf** for cog: tinygltf is no smaller and mostly slower, and fastgltf is C++ and has no web build here.

### What cgltf checks

- **It refuses files artists use.** `cgltf_parse` itself, not only `cgltf_validate`, returns `cgltf_result_invalid_gltf` where a scene names a node that has a parent ([`cgltf.h`](https://github.com/jkuhlmann/cgltf/blob/master/cgltf.h), `cgltf_fixup_pointers`). Tried on a file of two nodes, with v1.15 and with master. Taking such files means removing that check from cgltf's source.
- **`cgltf_validate` checks** that accessors lie in their views and views in their buffers, that indices are below the vertex count, that attributes have equal counts, sparse accessors, meshopt's fields, cycles of nodes, and animations. It checks indices only where the buffers are already loaded.
- **On the web it misses an overflow.** A file of 210 bytes with a count of 1,073,741,825 is refused natively and passes on the web, where `size_t` has 32 bits, so a loader that trusts it reads outside the file.
- **It says little of an error:** one of nine codes, with no place and no name.
- **Damaged JSON, 20,000 changes each** of CesiumMan's and DamagedHelmet's, under the address and undefined behaviour sanitizers, native: nothing read out of bounds in the files that passed, only misaligned reads. The prototype was clean as well, after one missing check was added.

### How alive cgltf is

**Read,** from [its repository](https://github.com/jkuhlmann/cgltf) on 2026-12-26:

- MIT, one header of 7,175 lines. The last release is v1.15, February 2025; the last commit February 2026.
- **Over a dozen reports of memory errors are open since May 2026 with no answer,** such as [#287](https://github.com/jkuhlmann/cgltf/issues/287), [#295](https://github.com/jkuhlmann/cgltf/issues/295), [#302](https://github.com/jkuhlmann/cgltf/issues/302) and [#316](https://github.com/jkuhlmann/cgltf/issues/316), and fixes wait in [#293](https://github.com/jkuhlmann/cgltf/pull/293) and [#296](https://github.com/jkuhlmann/cgltf/pull/296).
- v1.15 does not read `KHR_meshopt_compression`; master does.

## meshopt and Draco

### What a download saves

The JSON and the geometry with the images left out, in MB: as it is, after `gzip -9`, after `brotli -q 11`. The level's meshes stored twice are left out here, so that every tool packs the same 655,387 triangles; the file itself, with them, is 30.2, 16.4 and 9.1.

| | Level | Prop | Character |
|---|---|---|---|
| As exported | 23.20, 12.26, 9.03 | 0.560, 0.298, 0.224 | 3.37, 1.13, 0.93 |
| Quantized, no decoder needed | 16.64, 7.95, 5.67 | 0.443, 0.227, 0.168 | 2.78, 1.04, 0.87 |
| meshopt as Blender writes it, `EXT` | 9.13, 6.09, 5.47 | 0.222, 0.165, 0.157 | **4.60**, 0.92, 0.81 |
| the same, `KHR` | 8.78, 6.05, 5.46 | 0.214, 0.164, 0.156 | 4.35, 0.89, 0.78 |
| meshopt, gltf-transform, medium | 7.29, 4.14, 3.64 | 0.237, 0.190, 0.180 | 2.39, 0.91, 0.85 |
| meshopt, gltf-transform, high | 5.86, **3.10**, 2.75 | 0.186, 0.148, 0.140 | 1.84, 0.39, 0.34 |
| meshopt, `gltfpack -cc` | 4.50, **2.53**, 2.33 | 0.135, 0.105, 0.101 | 1.12, **0.30**, 0.28 |
| meshopt, `gltfpack -cz -ce khr` | 4.26, 2.47, 2.28 | 0.128, 0.101, 0.097 | 1.09, 0.29, 0.27 |
| Draco, gltf-transform | 2.56, **2.07**, 2.00 | 0.079, 0.076, 0.076 | 3.07, 1.02, 0.85 |

- **Quantizing alone** takes a third off the level after gzip, with no decoder.
- **Draco does nothing for clips,** which are most of the Knight. meshopt packs them too.
- **Blender's meshopt makes the Knight larger** before gzip: each of its 8,839 small views gets its own piece of JSON.
- **Of the whole level,** 24.0 MB is images: with duplicates left out, 47.2 MB becomes 27.1 with meshopt and gzip, and 26.1 with Draco.
- **What is lost** differs: the tools round to different numbers of bits, 14 for Draco's positions. gltfpack ran on the level with positions in floats, `-vpf`, since its one grid over models of very different sizes broke the small ones.

### What decoding costs

The whole file in milliseconds, then the longest single step on the web.

| | Native | Web | Web with SIMD | Longest, web | Longest, SIMD |
|---|---|---|---|---|---|
| **Level,** meshopt as Blender writes it | 6.2 | 24.2 | 10.6 | 1.5 | 1.1 |
| meshopt, gltf-transform, high | 3.7 | 15.3 | 6.4 | 1.8 | 1.8 |
| meshopt, `gltfpack -cc` | 3.7 | 15.4 | 6.4 | 5.9 | 2.1 |
| **Draco** | 117 | 153, first 175 | 154 | **21** | 21 |
| **Prop,** meshopt, high | 0.09 | 0.43 | 0.16 | 0.15 | 0.05 |
| Draco | 3.7 | 4.4, first 11 | 4.3 | 4.4 | 4.3 |
| **Character,** meshopt, high | 0.25 | 1.6 | 0.5 | 0.9 | 0.3 |
| Draco | 2.1 | 3.1 | 3.1 | 0.5 | 0.5 |

- **meshopt decodes a view at a time,** so it cuts into short steps. gltfpack puts the whole file in five views, so its steps are longer.
- **Every browser that runs cog has SIMD** (**read**): WebGPU came with Chrome 113, Safari 26 and Firefox 141, SIMD with Chrome 91, Safari 16.4 and Firefox 89 ([MDN's data](https://github.com/mdn/browser-compat-data)). cog's web build does not switch it on; doing so adds 0.4 KB gzipped.

### What each adds to a game

| | `game.wasm` | Gzipped | Brotli | Native binary | Licence |
|---|---|---|---|---|---|
| [meshopt's decoder](https://github.com/zeux/meshoptimizer), v1.3, both extensions | 7.0 KB | **2.5 KB** | 2.4 | 9 KB | MIT |
| the same with SIMD | 12.7 KB | 3.1 KB | 3.1 | | |
| [Draco's decoder](https://github.com/google/draco), 1.5.9 | 198.5 KB | **44.4 KB** | 34.4 | 427 KB | Apache 2.0 |

Both are C++. meshopt's decoder links into a C program as it is, with no C++ library; Draco needs libc++. On damaged data under the sanitizers neither made an error: 3,000 changes to each of two files for meshopt, 1,500 for Draco.

### Who writes them, and their standing

**Read,** each from its source:

| | Status | Written by |
|---|---|---|
| [`EXT_meshopt_compression`](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Vendor/EXT_meshopt_compression) | a vendor's extension, complete | Blender from 5.2, its default of the two; gltfpack; gltf-transform |
| [`KHR_meshopt_compression`](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_meshopt_compression), its successor | release candidate, merged January 2026 | Blender from 5.2; gltfpack |
| [`KHR_mesh_quantization`](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_mesh_quantization) | ratified | gltfpack, gltf-transform; not Blender |
| [`KHR_draco_mesh_compression`](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_draco_mesh_compression) | ratified | Blender, gltf-transform |

- **[Blender 5.2](https://developer.blender.org/docs/release_notes/5.2/pipeline_io/)** writes and reads both meshopt extensions. meshopt, Draco and tangents are all off by default. What it writes decodes back to 32-bit floats, so it saves download and no memory.
- **One decoder reads both meshopt extensions.** The successor adds a newer vertex codec and a filter for colours.
- **The free packs have neither:** [none of 3404 files](https://github.com/dvoyni/cog/issues/2129) uses meshopt or Draco.
- **Draco may get a successor:** a draft, [`KHR_pmc_mesh_compression`](https://github.com/KhronosGroup/glTF/pull/2633), is open.

## Found on the way

- **A first texture made inside a loader breaks gfx's defaults.** Where the first `texture_get`, atlas or sampler of a game is made from inside a loader, gfx embeds its defaults there, and creating `cog:sprites/white`'s atlas is refused, since a loader may create only under its own id. A glTF loader that gets its images by id does this. Any gfx get before loading avoids it. Seen natively and on the web.
- **cog's JPEG decoder refuses two of the level's 33 images** on native, both progressive and from [ABeautifulGame](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/ABeautifulGame), with "bad huffman code" and "Corrupt JPEG". Chromium and libjpeg read them; 19 other progressive ones decode. The two were saved again as baseline for the native runs.

## How it was measured

- **Machine:** Ryzen 9 7950X3D, an NVIDIA GPU, Linux, pinned to four cores, with another job on the machine. Each part repeats for 200 to 600 ms.
- **Builds:** `zig cc -O3` natively; `wasm32-wasi`, `-Os`, on the web, `-msimd128` where it says SIMD. `mesh_create`'s part is its code copied from `src/scene/builtin/mesh.c`.
- **The web:** the parts, the readers and the decoders ran in node 26, the same V8 as Chromium's. Images, uploads and whole loads ran in Playwright 1.66's Chromium, with a window and the real GPU, since headless it draws in software. The processor slowed 4 times is Chromium's own throttling, a stand-in for a slower machine.
- **Sizes:** ReleaseSmall's `libcog.a` linked with a program that calls the reader or decoder, against one that does not.
- **Models:** [DamagedHelmet](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/DamagedHelmet), CC BY 4.0; [KayKit](https://github.com/KayKit-Game-Assets)'s Knight, CC0. The level is put together by a script, laid out as Blender writes it, from ABeautifulGame, CC BY 4.0, and FlightHelmet's geometry, SheenChair, ToyCar and KayKit's Dungeon Remastered, 203 pieces, all CC0.
- **Versions:** cgltf v1.15, and master of 2026-02-02 where said; meshoptimizer 1.3; Draco 1.5.9; tinygltf 3.1.0; fastgltf 1.0.3; [gltf-transform](https://gltf-transform.dev) 4.5.1; [gltfpack](https://github.com/zeux/meshoptimizer/tree/master/gltf) of meshoptimizer 1.3.
- **Emulated:** Blender's meshopt files, made by a script after [its exporter's source](https://projects.blender.org/blender/blender/src/branch/main/scripts/addons_core/io_scene_gltf2), not by Blender.
- **Not measured:** phones, Safari, Firefox, Windows, macOS, and a download over a real network.

## A recommendation

Not a decision:

- **Reader:** one of cog's own over cog's JSON reader. It is smaller and faster, can take the files cgltf refuses, and can say where a file is wrong.
- **meshopt:** its decoder registered by a game that wants it, both extensions, with `KHR_mesh_quantization` read always. **Draco:** left out.
- **Tangents:** meshoptimizer's in its compatible mode, only under a normal map.
- **Loading:** the loader cut by primitive, and a limit on uploads a frame, without which the longest hitch stays. The docs advise images beside the file.
