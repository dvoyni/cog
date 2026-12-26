# JSON readers: the ones there are, and cog's own two

For [json: the readers there are, and cog's own two, by speed and by what they add to a build](https://github.com/dvoyni/cog/issues/2128), 2026-12-26, at cog b7e7384e with Zig 0.17.1. The choice is made in [the ticket after it](https://github.com/dvoyni/cog/issues/2131).

Every number is measured here, unless marked **read**, with its source. Kilobytes are of 1000 bytes.

## In short

- **A pull reader of cog's own comes near the fastest library and is seven times smaller.** A sketch of 170 lines reads a whole level's glTF (6006 nodes, 1.8 MB of JSON as in a `.glb`) in 1.6 ms natively and 2.3 ms on the web, allocates nothing, and adds 4.7 KB to the gzipped `game.wasm`, 2.9 of which is the glTF code that calls it. On a large file's first read, which is what loading a level is, it is ahead of every library.
- **yyjson is the fastest library in C:** 1.0 ms and 1.6 ms on the same file. It adds 32 KB gzipped, a tenth of the minimal game, and its tree takes 6.6 MB.
- **The number reader decides the web's speed, not the parser.** libc's `strtod` is slow there: every reader that calls it takes 22 to 38 ms on that file, where the same reader with another number function takes 3 to 8. It also adds 5.6 KB, since the minimal game does not link it. Of those measured, only yyjson, simdjson and the sketch have a number function of their own.
- **MCP's `json.c` is a good base, and too slow as it is:** 10.7 ms natively, 38 on the web. Its check of the text is quick, 1.4 ms where yyjson's whole read is 0.8, and takes no broken file. What costs is that it checks each value again at every level it is walked, and `strtod`.
- **Localization's `strings_file.c` is fast and no base:** it knows only objects of strings.
- **The browser's `JSON.parse` is no gain:** 4.9 ms with a walk in JavaScript written for glTF, 6.4 with its tree handed to C whole, against 2.3 for the sketch.
- **jsmn needs `JSMN_PARENT_LINKS`.** Without it, reading is quadratic: 207 ms on that file instead of 5.

## The readers side by side

The file is Bistro's as in a `.glb`: 1.8 MB with no spaces, 6006 nodes, 551 meshes, 2772 accessors. *Time* is the least of the repeats for the same job, below. *Memory* is the most the reader holds beside the file. *Web build* is what `game.wasm` gains, `gzip -9`, over the minimal example's 305.2 KB: with the job, then with a bare parse.

| Reader | Shape | Native, ms | Web, ms | Memory, MB | Web build, KB |
|---|---|---|---|---|---|
| **cog's own, a sketch** | pull | 1.58 | 2.27 | 0 | **4.7**, 1.9 |
| the same, `strtod` for long numbers | pull | 2.25 | 9.51 | 0 | 10.2, 7.0 |
| **MCP's `json.c`**, as it is | text in place | 10.7 | 38.4 | 0 | 9.7, 0.5 |
| [yyjson](https://github.com/ibireme/yyjson) 0.13.0, what a game needs of it | tree | **1.01** | **1.55** | 6.6 | 32.0, 29.2 |
| the same without its number function | tree | 2.97 | 22.4 | 6.6 | 19.1, 15.8 |
| [sj.h](https://github.com/rxi/sj.h) 0.4 | pull | 3.54 | 22.6 | 0 | 9.4, 0.4 |
| the same with the sketch's number function | pull | 2.08 | 3.00 | 0 | 4.5, 0.4 |
| [json.c](https://github.com/tidwall/json.c) of tidwall | text in place | 6.51 | 26.5 | 0 | 13.5, 2.0 |
| [jsmn](https://github.com/zserge/jsmn) with parent links | tokens | 4.99 | 25.3 | 4.4 | 9.7, 0.9 |
| the same with the sketch's number function | tokens | 3.59 | 5.38 | 4.4 | 5.0, 0.9 |
| [json.h](https://github.com/sheredom/json.h) of sheredom | tree | 8.38 | 27.8 | 10.5 | 12.1, 4.0 |
| [cJSON](https://github.com/DaveGamble/cJSON) | tree | 12.7 | 32.7 | 12.9 | 9.5, 6.9 |
| [pdjson](https://github.com/skeeto/pdjson) | pull | 8.19 | 31.6 | 0, and a copy of each string kept | 11.2, 2.7 |
| [cgltf](https://github.com/jkuhlmann/cgltf), the whole of glTF | structs | 6.19 | 28.3 | 10.9 | 17.2 |
| the same with the sketch's number function | structs | 4.88 | 8.02 | 10.9 | 12.7 |
| [simdjson](https://github.com/simdjson/simdjson) 5.5.0, in C++, for comparison | pull over an index | 1.81 | 4.06 | 10.1 | 44.4 |
| the browser's `JSON.parse`, walked in JavaScript | tree | | 4.87 | the browser's | not measured |
| the same, its tree written into memory for C | tree | | 6.38 | the browser's, and 16 bytes a value | 2.9, and 0.7 in `cog.js` |

- **cgltf does more than the others' job:** it reads every part of glTF and some twenty extensions, and reads nothing but glTF, so prefabs would need another reader. The version is `master` at 85cd6238.
- **yyjson "what a game needs"** is its build with the writer, the incremental reader, files, JSON Pointer and the non-standard syntax [switched off](https://github.com/ibireme/yyjson/blob/0.13.0/src/yyjson.h). Whole, it adds 40.8 KB and is no faster.
- **simdjson** has no code for WebAssembly's SIMD, so on the web it runs its plain fallback. It also brings libc++ and imports from WASI, which cog's web build may not have.
- **On a desktop** the size is of no weight: the minimal game's 9.6 MB on Linux gains 13 KB with the sketch, 16 with MCP's, 81 with cgltf, 97 with yyjson.

### On files of other sizes

Least / median, ms, the same job.

**Natively,** x86_64, ReleaseFast:

| Reader | prop, 1.9 KB | VirtualCity, 235 KB | Bistro, 1.8 MB | Bistro as `.gltf`, 4.8 MB | 10 000 nodes, 12.4 MB |
|---|---|---|---|---|---|
| the sketch | 0.0013 / 0.0014 | 0.19 / 0.20 | 1.58 / 1.60 | 2.36 / 2.41 | 9.85 / 9.93 |
| MCP's | 0.0083 / 0.0086 | 1.43 / 1.48 | 10.7 / 11.4 | 15.9 / 16.2 | 65.0 / 66.6 |
| yyjson | 0.0009 / 0.0009 | 0.12 / 0.12 | 1.01 / 1.03 | 5.03 / 5.16 | 7.12 / 7.28 |
| sj.h, the sketch's numbers | 0.0019 / 0.0019 | 0.27 / 0.29 | 2.08 / 2.19 | 3.86 / 4.03 | 13.2 / 14.3 |
| jsmn, the sketch's numbers | 0.0032 / 0.0033 | 0.49 / 0.50 | 3.59 / 3.70 | 7.74 / 8.17 | 22.9 / 24.7 |
| tidwall's | 0.0052 / 0.0054 | 0.89 / 0.90 | 6.51 / 6.56 | 10.5 / 10.7 | 36.9 / 37.8 |
| cJSON | 0.0071 / 0.0072 | 1.19 / 1.24 | 12.7 / 18.1 | 14.6 / 19.3 | 103 / 114 |
| cgltf | 0.0051 / 0.0052 | 0.81 / 0.86 | 6.19 / 6.41 | 9.91 / 10.4 | 55.2 / 55.9 |
| simdjson | 0.0015 / 0.0016 | 0.22 / 0.22 | 1.81 / 1.86 | 1.94 / 1.97 | 10.7 / 10.9 |

**On the web,** Chromium 160, ReleaseSmall:

| Reader | prop, 1.9 KB | VirtualCity, 235 KB | Bistro, 1.8 MB | Bistro as `.gltf`, 4.8 MB | 10 000 nodes, 12.4 MB |
|---|---|---|---|---|---|
| the sketch | 0.0020 / 0.0021 | 0.29 / 0.31 | 2.27 / 2.31 | 2.96 / 3.04 | 14.0 / 14.8 |
| MCP's | 0.024 / 0.024 | 5.28 / 5.49 | 38.4 / 38.9 | 43.7 / 44.4 | 208 / 213 |
| yyjson | 0.0015 / 0.0016 | 0.19 / 0.20 | 1.55 / 1.60 | 2.83 / 2.96 | 9.90 / 10.4 |
| sj.h, the sketch's numbers | 0.0029 / 0.0030 | 0.38 / 0.39 | 3.00 / 3.12 | 4.42 / 4.58 | 19.0 / 19.3 |
| jsmn, the sketch's numbers | 0.0049 / 0.0052 | 0.71 / 0.78 | 5.38 / 5.70 | 13.6 / 14.2 | 35.1 / 38.1 |
| tidwall's | 0.014 / 0.015 | 3.71 / 3.76 | 26.5 / 27.5 | 31.5 / 32.8 | 139 / 141 |
| cJSON | 0.017 / 0.017 | 4.01 / 4.14 | 32.7 / 38.6 | 31.1 / 36.7 | 198 / 211 |
| cgltf | 0.016 / 0.016 | 3.88 / 3.94 | 28.3 / 28.5 | 34.3 / 34.5 | 146 / 148 |
| cgltf, the sketch's numbers | 0.0085 / 0.0088 | 1.12 / 1.15 | 8.02 / 8.27 | 14.1 / 14.2 | 55.2 / 56.5 |
| `JSON.parse`, walked in JavaScript | 0.0047 / 0.0049 | 0.38 / 0.40 | 4.87 / 5.62 | 7.45 / 8.29 | 26.1 / 29.0 |
| `JSON.parse`, its tree given to C | 0.0067 / 0.0071 | 0.66 / 0.69 | 6.38 / 7.20 | 8.46 / 9.71 | 39.9 / 41.4 |

- **A prop costs nothing with any of them:** the slowest takes 24 µs.
- **Written with indents,** as a `.gltf` is, the same document is about twice to three times the bytes, and on the two large ones the sketch passes yyjson natively. A tree also takes room for the file's size, not its values': yyjson's grows from 6.6 MB to 9.6.
- **Buffers inside the `.gltf`,** a prop of 5 MB nearly all base64: natively the sketch takes 0.45 ms, yyjson 0.87, MCP's 9.9, cJSON 4.0; on the web 0.56, 1.5, 16.5 and 6.1. yyjson and cJSON copy that text into memory of their own, 10 and 5 MB.

### The first time

A game reads a level once, with memory not yet touched and, on the web, code the browser has not yet optimised. The first run in a fresh process or browser, ms, the median of three, Bistro as in a `.glb`:

| Reader | Native | Web |
|---|---|---|
| the sketch | 1.98 | 5.1 |
| sj.h, the sketch's numbers | 2.58 | 6.9 |
| yyjson | 3.42 | 9.4 |
| simdjson | 2.70 | 10.3 |
| jsmn, the sketch's numbers | 4.83 | 13.4 |
| `JSON.parse`, walked in JavaScript | | 17.1 |
| `JSON.parse`, its tree given to C | | 20.6 |
| cgltf | 7.09 | 48 |
| MCP's | 11.2 | 47 |
| cJSON | 11.0 | 44 |

Natively this is not the first file of the process but the first run on it. On the web it is the first thing the page runs. Here a reader that allocates nothing is ahead of yyjson on both.

## cog's own two

| | MCP's `json.c` | localization's `strings_file.c` |
|---|---|---|
| Reads | any JSON | an object of objects of strings |
| Shape | the text is checked once, then each value is a piece of it: next child, field by name, number, string copied out | pulls a character at a time and inserts each text as it is read |
| Checks | all of RFC 8259, UTF-8 too: of the 283 files of [JSONTestSuite](https://github.com/nst/JSONTestSuite) with one right answer, none wrong | strict, but for UTF-8, which it does not check |
| Says of a broken file | "the text is not JSON", with no place | the line and what was expected |
| Deepest | 64 | 2 |
| Allocates | nothing | the file's size, for the texts |
| Writes JSON | yes | no |
| Speed, only checking or reading | 1.39 ms on Bistro's 1.8 MB, 1.3 GB/s | 0.74 ms on 10 000 texts, 0.92 MB, half of them Russian, their insertion left out, where yyjson takes 0.79 and MCP's check 0.86 |

- **MCP's as a base:** the scanning functions need no change. `cog_mcp_json_take_next` calls the checking `take_value` again on each child, so a number of a node's translation is read five times, which is nothing in MCP's small messages. Walking the text once, with the reader kept between calls, is what the sketch does. Its number function copies the text, asks for the locale's decimal point and calls `strtod`.
- **`arguments.c`** is not a reader: it checks a tool's parameters by their declared kinds over `json.c`.
- **Localization's as a base:** what is worth keeping is its messages and its line, counted only when the file is wrong, which costs a good file nothing. The sketch does the same.
- **Both could sit on one shared reader.** A pull reader fits localization's loader as it is. MCP reads fields by name in any order, which over a pull reader means keeping where each value starts, as it does now.

## The sketch

170 lines of C23, written to have a number for "cog's own", not to be merged. It is a pull reader: `begin` an object or a list, take the next field or item, read a number, a string or a bool, or skip. Nothing is kept, so the caller reads each value where it stands, in the file's order.

- Strict RFC 8259, with UTF-8 checked, in skipped values too: none wrong of the same 283 files.
- Strings are scanned eight bytes at a time, in plain 64-bit arithmetic, no SIMD. That is slow for text that is not ASCII, 1.17 ms on the strings file, where a byte at a time takes 0.86.
- A string is given as it is in the file. Its escapes are taken out by the caller, where it needs that.
- **Its number function is not exact for a `double`:** it gathers up to 19 digits in 64 bits and scales by a power of ten. Every number of the four files gives the same `float` as `strtod`. Of 10 million random floats written with 9 digits, none came out wrong as a `float`, nor of 10 million doubles between -100 and 100 with 17 digits; of 10 million doubles with 17 digits over the whole of a float's range, 12 did. As a `double`, one in nine to one in five is 1 to 3 units off in its last place. glTF's numbers go into floats.
- **Exact doubles cost either size or speed.** Falling back to `strtod` for the numbers past 2^53 or 10^22 adds 5.4 KB on the web and takes 9.5 ms on Bistro instead of 2.3, since a tenth of its numbers do. yyjson's exact one, with its table, is a large part of its 32 KB: without it yyjson is 13 KB smaller even with `strtod` in its place. A smaller exact one, by Eisel and Lemire's method cut to a float's range, is likely, and was not tried.

## Broken files

What each does with the 95 files of JSONTestSuite that must be read and the 188 that must be refused:

| Reader | Refuses good ones | Takes broken ones | Says where |
|---|---|---|---|
| the sketch, MCP's, yyjson, simdjson, json.h, pdjson | 0 | 0 | the sketch and pdjson by line; json.h by line and offset; yyjson by offset, with a function for the line; MCP's not |
| tidwall's | 1 | 0 | offset |
| jsmn, strict | 5, all a lone value | 66 | offset |
| cJSON | 0 | 33 | offset |
| sj.h | 0 | 89, `[1 true]` and `[1:2]` among them | line and column |
| cgltf | not comparable: it takes only glTF | | not at all, one of nine codes |

cJSON's count is partly this use of it: `cJSON_ParseWithLength` lets text follow the value unless asked otherwise. None crashed.

## What each would cost to keep

Read, from each repository on 2026-12-26.

| Reader | Licence | Source | Last push | To note |
|---|---|---|---|---|
| yyjson | MIT | two files, 756 KB | December 2026 | also writes JSON; its exact numbers and its writer would serve prefabs' files and MCP |
| jsmn | MIT | one header, 12 KB | June 2024 | reads no numbers and no escapes; a token does not say where the next one beside it is |
| sj.h | Unlicense | one header, 4 KB | September 2025 | reads no numbers and no escapes, checks little |
| tidwall's json.c | MIT | two files, 39 KB | October 2026 | walks as MCP's does, scanning a value again at each level |
| json.h | Unlicense | one header, 113 KB | December 2026 | a number stays text |
| cJSON | MIT | two files, 97 KB | September 2026 | the last error is a global, so two threads reading at once race for it |
| pdjson | Unlicense | two files, 31 KB | August 2026 | the repository is archived |
| cgltf | MIT | one header, 206 KB | February 2026 | holds jsmn inside it, with parent links and strict; its `CGLTF_ATOF` takes another number function |
| simdjson | Apache 2.0 or MIT | two files, 14.9 MB | December 2026 | C++, which none of cog's sources is; needs 64 bytes past the text's end |

Not tried: [parson](https://github.com/kgabis/parson), a tree with a `malloc` a value over `strtod`, as cJSON is; [mjson](https://github.com/cesanta/mjson), which finds a value by its path from the start each time; RapidJSON, sonic-cpp and glaze, in C++.

## How it was measured

- **Machine:** Ryzen 9 7950X3D, Linux, the runs pinned to one core natively and to four in the browser, with another job on the machine. Three passes, minutes apart, each repeating a file for 30 to 60 ms and at least five times. Least is the least of all; median is the middle pass's.
- **Builds:** natively `zig cc -O2`, which is what cog's ReleaseFast gives its C, for x86_64 with no newer instructions; on the web `wasm32-wasi`, `-Os`, a reactor, as cog's ReleaseSmall is.
- **The job** is the same code over every reader but cgltf: nodes with their transforms and children, meshes, primitives and attributes, accessors, buffer views, materials, textures, images, buffers and scenes, read into plain structs, everything else skipped. The structs' own memory is kept between runs and is in no number. Every reader's structs were hashed and are equal, on every file, natively and on the web; cgltf's were not compared.
- **The web** is Chromium 160 headless, `performance.now()` in steps of 5 µs, short runs repeated in a batch.
- **`JSON.parse`** includes decoding the bytes into a string; a `Response.json()` on a file fetched alone would skip that, but cog's files come from packs too. Its tree for Bistro takes 3 MB in V8 beside the text, measured in Node.
- **Sizes:** the minimal example linked with cog's own ReleaseSmall `libcog.a`, with and without a call to the reader. `strtod` alone adds 13.9 KB, 5.6 gzipped.
- **Files:** [glTF-Sample-Assets](https://github.com/KhronosGroup/glTF-Sample-Assets) at 6927e3f7: DamagedHelmet, the prop, and NodePerformanceTest, 10 002 nodes, both from Blender's exporter, and VirtualCity, 234 nodes; and [niagara_bistro](https://github.com/zeux/niagara_bistro) at 2bdb6a41, from FBX2glTF. The `.glb` form is the same document written with no spaces.
- **Commits:** jsmn 25647e69, cJSON 6d9f2443, json.h 4a572c7e, pdjson 57eb2c44, sj.h 5cb5df45, json.c 104d8cbf, JSONTestSuite 1ef36fa0.

## A recommendation

Not a decision: one pull reader of cog's own, grown from the sketch and `json.c`'s scanning functions, for glTF, prefabs and localization, with MCP moved onto it when convenient. Its number function is the part to settle, above all whether prefabs need exact doubles. yyjson is the choice if cog would rather keep no parser of its own and 32 KB on the web is acceptable.
