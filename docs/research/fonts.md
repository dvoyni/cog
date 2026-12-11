# Fonts: a C library for glyph rasters, SDFs and kerning, and a default font to embed

Date: 2026-12-11.
Ticket: [Fonts research: a C library for glyph rasters, SDFs and kerning, and a small Latin font cog:fonts/default can embed](https://github.com/dvoyni/cog/issues/1429).
Design under study: the "Fonts:" paragraph of [architecture.md, Graphics (gfx)](https://github.com/dvoyni/cog/blob/03ee7f8b/docs/architecture.md#graphics-gfx) and [api.md, Fonts](https://github.com/dvoyni/cog/blob/03ee7f8b/docs/api.md), at `03ee7f8b`.

## Summary

**The library.**
- Use [stb_truetype] 1.28 (2026-11-12) for parsing, metrics, kerning and anti-aliased rasters. It is public domain or MIT, one header, and adds about 21 KB on macOS, 28 to 43 KB on Windows and Linux, and 39 KB (21 KB gzipped) to `game.wasm`.
- It compiles with `zig cc` for every desktop target, iOS (with the SDK headers) and `wasm32-wasi`; Android was not tried, as no NDK was installed. A release wasm build imports nothing from WASI.
- It reads TrueType and CFF (`.otf`) outlines. It does not read CFF2, variations, hinting or embedded bitmaps.
- Kerning comes from the first `kern` subtable and from GPOS pair adjustment (lookup type 2, formats 1 and 2, also through extension lookups). Against HarfBuzz, it matched every kerned ASCII pair in 5 of 7 fonts, and missed 11 to 12% of the pairs in the other 2.
- **Do not use `stbtt_GetGlyphSDF` for cog's SDFs.** It ignores cubic curves, so every OTF (CFF) font comes out broken; it leaves seams where contours overlap; and it costs about 3.5 ms per CJK glyph.
  - Instead, build the SDF from stb_truetype's coverage raster at 2 times the size, with an exact Euclidean distance transform. That works for every outline, costs the same as `stbtt_GetGlyphSDF` on Latin and a quarter of it on CJK, and stays within 0.11 SDF pixels of the analytic field on average.
- stb_truetype must only see trusted fonts. With the font placed against a guard page, it crashed on 393 of 2000 corrupted fonts. libschrift and FreeType crashed on none.
- **FreeType** 2.15 is the robust alternative: fuzzed, with CFF, hinting, bitmap strikes and two SDF renderers. But it adds 213 to 416 KB, its license makes every game credit it, and on wasm it needs WebAssembly exception handling for `setjmp`.
- **libschrift** is small (10 to 13 KB), bounds-checked and ISC, but it reads TrueType outlines only and kerning from `kern` only.

**Pixel fonts.**
- Rasterize at the font's design em size, or a whole multiple of it, with the pen and the baseline on whole pixels. Fonts drawn on a pixel grid then come out with no soft pixels at all: ProggyClean, unscii and Press Start 2P had none, against 43 to 57% at 1.5 times the size.
- Threshold at 50% for fonts that are slightly off the grid (Silkscreen had about 1 to 3% soft pixels), and sample with nearest filtering.
- This works the same with stb_truetype and libschrift. FreeType also has a 1-bit renderer and reads embedded bitmap strikes and BDF/PCF files, which stb_truetype cannot read.

**Later shaping.**
- A shaper sits beside the rasterizer. It needs the font file in memory and returns glyph indices and positions; the rasterizer only has to draw by glyph index, which stb_truetype does.
- [kb_text_shape] (C, zlib, 0.48 MB, 77 KB gzipped on wasm) or [HarfBuzz] (C++, Old MIT, 0.29 MB with `HB_TINY` or 0.85 MB by default on wasm) would replace stb_truetype's cmap and kerning in layout, not its rasterizer.
- To keep the choice open now, key the glyph sprites of a font by glyph index rather than by codepoint, and keep layout a separate step that outputs glyph indices and byte offsets.

**The default font.**
- MIT, BSD or public-domain fonts ask a game for nothing new beyond the notice cog's MIT license already asks for.
- OFL fonts can be embedded, also as a subset, but every game must then ship the OFL text and the copyright. A subset is a Modified Version, so it must be renamed when the font has a Reserved Font Name ([OFL FAQ] 1.20, 1.21, 2.6).
- ASCII subsets without hinting weigh 6 to 23 KB, and Latin-1 subsets 12 to 35 KB (2 to 16 KB gzipped).
- Recommended, in order:
  1. **Go Mono** (BSD-3): designed to tell 0 from O and 1 from I and l, complete Latin-1, 23 KB.
  2. **ProggyForever** (MIT): made to be embedded as Dear ImGui's default, 8 KB ASCII or 18 KB Latin-1, but young and missing 3 Latin-1 characters.
  3. For crisp pixel debug text, **ProggyClean** (MIT) at 16 px em, or **unscii-16** (public domain).
- Monospace suits debug text, where numbers should line up.

## Method

- Machine: Apple M2 Pro, macOS 26.7.3. Compiler: Zig 0.17.1 (`/opt/homebrew/bin/zig`). Node 26.15.0 ran the wasm modules. fontTools 4.69.1, installed with pip into its own virtual environment, measured the subsets exactly; nothing was estimated.
- Sources were pinned:
  - stb at [`21866938`][stb-tree];
  - FreeType [2.15.0][ft-tarball];
  - libschrift at [`20820ee2`][sft-tree];
  - kb_text_shape 2.33 at [`0432c210`][kb-tree];
  - HarfBuzz [15.2.0][hb-tree].
- Each download went into its own empty directory, apart from the test programs. The fonts used locally are system fonts from `/System/Library/Fonts` and the candidate fonts listed below. No font or image is committed here.
- The test programs (C, and a few lines of JavaScript for Node) lived in a scratch directory and are not committed. Each is described where its results appear, with the exact commands.
- "Size added" means: the loaded sections of a small program that loads a font from memory and calls the library, minus the same program without the library. It was built with `-Os`, stripped, with unused sections removed, and includes the libc and libm parts the library pulls in.

## 1. stb_truetype

### What it is

- One header, `stb_truetype.h`, 5321 lines, version 1.28 of 2026-11-12. Versions 1.27 and 1.28 came after five years without a release (1.26 was 2021-08-28), with "many fixes, support vertical layout, underlines, font name" ([header, L63-L65][stb-L63]).
- License: MIT or public domain (Unlicense), at the user's choice ([end of the header][stb-license]). Under the public-domain option, a game owes no notice.
- The header warns, as its first lines: "NO SECURITY GUARANTEE -- DO NOT USE THIS ON UNTRUSTED FONT FILES. This library does no range checking of the offsets found in the file, meaning an attacker can use it to read arbitrary memory" ([L6-L9][stb-L6]).
- The stb README adds: "Security issues reported in stb_truetype will be closed without explanation" ([README][stb-readme]).
  - Two reports from November 2026, a stack overflow from recursive compound glyphs ([#2045]) and an integer overflow in the bitmap size ([#2046]), were closed within hours. On the second, a maintainer wrote: "won't fix (stb_truetype is not safe to use with untrusted data in the first place and clearly states so)".
- stb is in OSS-Fuzz, but its fuzzers cover stb_image, stb_vorbis and the C lexer, not stb_truetype ([tests/ossfuzz.sh][stb-ossfuzz]).
- The header lists hinting, "crashproof on bad data" and non-Microsoft cmaps under Todo ([L20-L27][stb-L20]).

### Outlines

- TrueType outlines come from `glyf` and `loca`. Without `glyf`, it reads a `CFF ` table with Type 2 charstrings, including CID-keyed fonts ([L1431-L1477][stb-L1431]).
  - It does not look for `CFF2`, so CFF2 fonts fail to load. macOS's `SFIndia.ttc` failed `stbtt_InitFont` in the experiment.
- The CFF buffer is opened with a fixed 512 MB size instead of the table's size ([L1441][stb-L1441]). This is why truncated OTF files crash it so often (see Robustness).
- It does not read `fvar` or `gvar`. A variable font draws its default instance.
- It has no hinting ("@TODO implement hinting", [L2085][stb-L2085]) and no embedded bitmaps (`EBDT`, `EBLC`, `CBDT`, `sbix`).
- It does not handle composite glyphs that place components by matching points ([L1883][stb-L1883]), nor cmap format 2 for old CJK encodings ([L1544][stb-L1544]). Both reach an `STBTT_assert(0)`, so cog should define `STBTT_assert` as a log rather than `assert`.
- Collections: `stbtt_GetNumberOfFonts` and `stbtt_GetFontOffsetForIndex` read `.ttc` files.

### Metrics

- Font metrics: `hhea` ascent, descent and line gap (`stbtt_GetFontVMetrics`), the `OS/2` typographic values (`stbtt_GetFontVMetricsOS2`), the bounding box, and, new in 1.27, the underline position and thickness from `post` ([L779-L800][stb-L779]).
- Glyph metrics: advance and left side bearing from `hmtx` (`stbtt_GetGlyphHMetrics`), and vertical metrics from `vmtx`, new in 1.27 ([L816][stb-L816]).
- Scale: `stbtt_ScaleForMappingEmToPixels` maps the em to pixels; `stbtt_ScaleForPixelHeight` maps ascent minus descent ([L762-L777][stb-L762]). cog's `raster_size` and text `size` are em sizes, so cog uses the first.
- Everything works on the raw font bytes, without building tables ("Notes", [L253-L258][stb-L253]). A codepoint lookup took 9 to 16 ns in the experiment.
- Threads: since the "const correct struct API" change of 2026-10-31, every query takes a `const stbtt_fontinfo *`. CFF buffers are copied by value ([L2040-L2080][stb-L2040]). The only remaining write is a lazy lookup of the `SVG ` table ([L2794][stb-L2794]), which cog would not call.
  - So one `stbtt_fontinfo` can serve layout and background rasterization on several threads, as architecture.md requires.
  - An older report of races in the CFF code ([#1093]) predates this change.

### Kerning

`stbtt_GetGlyphKernAdvance` asks GPOS first, then `kern` if GPOS gave 0 ([L2694-L2705][stb-L2694]).

- **`kern`:** only the first subtable, and only if it is horizontal and format 0 ([L2423-L2450][stb-L2423]). The Apple `kern` table with a 32-bit version is not read.
- **GPOS** ([L2560-L2692][stb-L2560]):
  - It walks every lookup in the lookup list, without reading the feature or script lists.
  - It reads lookup type 2 (pair adjustment), and type 9 (extension) when it wraps a type 2.
  - PairPos format 1 (glyph pairs) and format 2 (class pairs) are read. Format 2 class definitions of both formats are supported.
  - Only `valueFormat1` 4 (X advance) or 68 (X advance plus its device table, which is ignored) with `valueFormat2` 0 is read. Other value formats return 0.
  - The first matching subtable wins. Lookups that should add up are not summed.
- `stbtt_GetKerningTable` lists the `kern` pairs only, not GPOS.

The experiment compared this with HarfBuzz 15.2.0 on every pair of printable ASCII characters (see 2.7).
Arial, Verdana, STIXGeneral (CFF), DejaVu Sans and Atkinson Hyperlegible matched exactly. In SF and Inter, both variable fonts, stb_truetype missed 104 and 121 pairs that HarfBuzz applies. In Inter it also kerned 34 pairs that HarfBuzz leaves alone, and gave 6 pairs a different value.

### Anti-aliased rasters

- `stbtt_MakeGlyphBitmapSubpixel` renders coverage with a box filter, with a subpixel shift ([L885-L938][stb-L885]).
- `stbtt_PackSetOversampling` and the `Prefilter` variants oversample and filter, for better small text.
- Cubic curves from CFF fonts are flattened into lines like quadratics ([L3788-L3795][stb-L3788]), so bitmaps of OTF fonts are correct.
- The header notes that coverage is overestimated where shapes overlap ([L135-L142][stb-L135]).

### SDF: `stbtt_GetGlyphSDF`

Its parameters ([L965-L1012][stb-L965]):

- `scale`: as for a bitmap.
- `glyph`: a glyph index; `stbtt_GetCodepointSDF` takes a codepoint.
- `padding`: extra pixels around the glyph that still hold distances, for outlines and glows.
- `onedge_value`: the value 0 to 255 stored on the outline.
- `pixel_dist_scale`: how much the value changes per SDF pixel away from the edge. Positive means larger is inside.
- Outputs: `width`, `height` (padding included), and `xoff`, `yoff`, the origin.

The header's own example uses padding 5, on-edge 180 and scale 36, which spends most of the range outside, for outline effects. raylib uses padding 4, on-edge 128 and scale 64 ([rtext.c L620-L627][raylib-rtext]). The experiment used padding 6, on-edge 128 and scale 128/6, so the field reaches 6 pixels outside and 6 inside.

The header says it computes the field "analytically at each SDF pixel", that it is "unclear if this is true in practice", and that "the algorithm has not been optimized at all" ([L1005-L1012][stb-L1005]). The code shows what that means ([L4584-L4880][stb-L4584]):

- For each pixel, it casts a ray to find the winding number, then measures the distance to every segment of the glyph. The cost grows with pixels times segments.
- **Only lines and quadratic curves are handled.** Cubic segments, which every CFF glyph is made of, are skipped both in the winding test and in the distances (`precompute[i] = 0.0f`, [L4738-L4756][stb-L4738]). The issue is known since 2018 and still open: "stbtt_GetGlyphSDF doesn't handle STBTT_vcubic vertex type" ([#659]). A maintainer notes that the distance to a cubic needs a fifth-degree polynomial.
- **Overlapping contours leave seams.** The distance is measured to every contour, also to edges that lie inside another contour, so the field drops to the edge value inside the glyph there. This was closed in November 2026 as won't fix: "a valid bug for 'wrong'-ish fonts, but I don't see any feasible way to fix it" ([#1524]). Variable fonts, and fonts built without removing overlaps, have such contours.

## 2. Experiment

### 2.1 Build

`sdf_bench.c` includes `stb_truetype.h` and `stb_image_write.h` with `STBTT_assert` defined as nothing. For printable ASCII (U+0020 to U+007E) it:

- times `stbtt_GetGlyphSDF` at 48 px em, the default `raster_size`, with padding 6, on-edge 128 and scale 128/6;
- times the raster SDF of 2.4 at 4 and 8 times the size, and compares it with the analytic field pixel by pixel;
- times `stbtt_GetGlyphBitmap` at 48 and 16 px;
- counts kerning pairs;
- writes two PNG sheets: the raw SDF atlas, and a sample line drawn at 10 to 160 px from each field and as a direct bitmap.

The drawing of a field copies what `cog:shaders/text` would do: bilinear sampling, then coverage `clamp(0.5 + d·k, 0, 1)`, where `d` is the distance in SDF pixels and `k` the screen pixels per SDF pixel.

```sh
STB=dl-stb   # stb_truetype.h, stb_image_write.h, stb_image.h at 21866938
zig cc -O2 -std=c99 -Wall -Wextra -I $STB -o sdf_bench sdf_bench.c -lm
./sdf_bench "/System/Library/Fonts/Supplemental/Arial.ttf" 0 out/arial 48 6 128 7
```

It compiled with no warnings under `-Wall -Wextra`.

### 2.2 Speed at 48 px

Native results (`-O2`, median of 5 to 7 runs, 95 glyphs, `stbtt_GetGlyphSDF`):

| Font | Outline | Vertices per glyph | Time | Per glyph | Slowest glyph |
|---|---|---|---|---|---|
| Arial | TrueType | 18.5 | 42.0 ms | 0.44 ms | `@` 3.1 ms |
| SF (`SFNS.ttf`, variable) | TrueType | 23 | 48.3 ms | 0.51 ms | `@` 2.4 ms |
| Verdana | TrueType | 19.6 | 48.7 ms | 0.51 ms | `Q` 2.3 ms |
| Georgia | TrueType | 33.1 | 84.7 ms | 0.89 ms | `@` 2.7 ms |
| STIXGeneral | CFF | 19.2 | 9.2 ms | 0.10 ms | wrong output, see 2.3 |

- For comparison, anti-aliased bitmaps of the same 95 glyphs took 0.30 ms at 48 px and 0.15 ms at 16 px for Arial. An SDF costs 140 times a bitmap.
- **CJK**, through `sdf_range.c` on 96 glyphs U+6C34 to U+6C93 of STHeiti Light (83.7 vertices per glyph): 356 ms, or 3.7 ms per glyph.
- **wasm:** `wasm_probe.c` exports the same calls from a `wasm32-wasi` reactor. Node's V8 ran it about as fast as native:
  - Arial 42.1 ms, Georgia 80.8 ms, SF 46.1 ms for 94 glyphs;
  - STHeiti 331 ms for the 96 CJK glyphs, 3.45 ms each.

The web build is single-threaded and runs background items each frame within a budget. At 4 ms a frame, the printable ASCII of one font takes about 10 frames. A screen of new CJK text takes over 300 ms, and a text node waits for all its glyphs.

### 2.3 Quality

- **TrueType fonts** (Arial, Verdana, Georgia): the SDF atlas sheets show clean fields.
  - Drawn at 13 px, the SDF lines look like the direct bitmaps, slightly softer.
  - At 160 px, 3.3 times the raster size, corners are a little rounded and edges stay smooth.
- **CFF font** (STIXGeneral.otf): half its vertices (899 of 1821) are cubic.
  - In the SDF atlas, every curved glyph (`O`, `C`, `S`, the digits) is missing its curves or shows solid blocks where inside and outside are swapped. Only straight-line glyphs such as `H`, `I`, `<` and `=` are roughly right, and even they have streaks from their curved serifs.
  - Drawn as text, the analytic line is unreadable at every size. The raster SDF lines and the bitmaps of the same font are correct.
  - The analytic field differed from the raster one by 1.9 SDF pixels on average and up to 12.
- **Overlapping contours** (SF, a variable font): 22 of 95 glyphs differ from the 8 times raster SDF by more than 1 pixel, up to 3.0 pixels for `N`. Inside them, 1 to 19 pixels per glyph sit on the edge value although they are more than 1.5 pixels inside, for example 13 in `N`, 16 in `A`, 19 in `M`.
  - Drawn 8 times larger, `N` shows faint marks where its diagonal meets the stems. At the edge value the coverage is 0.5, so these become half-transparent lines one screen pixel wide, at every size.
  - Arial, whose overlaps are removed, has no such glyph.

### 2.4 SDF from a raster

`raster_sdf()` in `sdf_bench.c` makes an SDF with the same box and value mapping as `stbtt_GetGlyphSDF`:

1. rasterize the glyph with `stbtt_MakeGlyphBitmapSubpixel` at `ss` times the scale, into the padded box;
2. threshold at 128;
3. run the exact two-pass Euclidean distance transform of [Felzenszwalb and Huttenlocher][felzenszwalb] twice, to the nearest inside and to the nearest outside pixel;
4. take the signed distance, half a pixel at the edge, averaged over the 4 high-resolution pixels around each low-resolution pixel centre, and scale it into 0 to 255.

Speed and error against the analytic field, on TrueType fonts where that field is right (`sdf_range.c`, `sdf_diff.c`):

| | Arial | Georgia | STHeiti (CJK) | Mean error | Max error |
|---|---|---|---|---|---|
| `stbtt_GetGlyphSDF` | 0.45 ms | 0.89 ms | 3.71 ms | — | — |
| raster, 2× | 0.43 ms | 0.45 ms | 0.91 ms | 0.11 px | 0.84 px |
| raster, 4× | 1.71 ms | 1.77 ms | 3.58 ms | 0.06 px | 0.56 px |
| raster, 8× | 6.8 ms | 7.3 ms | — | 0.03 px | 0.42 px |

Times are per glyph; errors are in SDF pixels, over Arial and Georgia.

- The raster method does not depend on the number of segments, so it is 4 times faster on CJK at 2×. Its error shows as small nicks at 160 px with 4×.
- It is correct for CFF outlines, because the rasterizer flattens cubics, and for overlapping contours, because the coverage raster is their union.
- The distance transform here is a plain first version. An anti-aliased distance transform working from the coverage values ([Gustavson and Strand, cited in FreeType's `ftbsdf.c`][ft-bsdf]) needs no supersampling for similar accuracy. FreeType's `bsdf` renderer, which does that, took 0.35 ms per glyph (see 3.1).

```sh
zig cc -O2 -std=c99 -I $STB -I scripts -o sdf_range sdf_range.c -lm
./sdf_range "/System/Library/Fonts/STHeiti Light.ttc" 0 0x6c34 0x6c93 3
zig cc -O2 -std=c99 -I $STB -I scripts -o sdf_diff sdf_diff.c -lm
./sdf_diff "/System/Library/Fonts/Supplemental/Arial.ttf" 0 0x20 0x7e
```

### 2.5 wasm32-wasi

```sh
zig cc -target wasm32-wasi -O2 -s -mexec-model=reactor -I $STB -o probe_O2.wasm wasm_probe.c
zig cc -target wasm32-wasi -Os -s -mexec-model=reactor -I $STB -o probe_Os.wasm wasm_probe.c
node wasm_time.mjs probe_O2.wasm "/System/Library/Fonts/Supplemental/Arial.ttf" 9
```

- It compiled with no change. `-Os` gave 39,671 bytes (21,798 gzipped), against 546 bytes for an empty reactor that only calls `malloc`.
- A small Python script read the import section. At `-O2` and `-Os` the module imports nothing. `zig cc` defines `NDEBUG` at `-O2` and `-Os`, so `assert` compiles away.
- At `-O0` the module imports 29 WASI functions (`fd_write`, `path_open`, `proc_exit` and others). This is not stb_truetype: a 3-line program calling `malloc`, `memset` and `strlen` imports the same 29 at `-O0`. Zig 0.17.1's own libc, built in Debug mode, links its panic handler and stack-trace printer.

### 2.6 Malformed fonts

`robust_test.c` copies a font so that it ends exactly at a `PROT_NONE` guard page, so that any read past its end faults. It then feeds variants to one library, each in a forked child with a 5 s alarm:

- 3 in 4 cases flip 1 to 16 random bytes;
- 1 in 4 cases truncate the file to a random length.

Each case loads the font, rasterizes ASCII at 24 px and asks for kerning. The FreeType here is the lean build of 3.1.

```sh
zig cc -O1 -g -I $STB -I patched-libschrift -I ftcfg/lean -I freetype-2.15.0/include \
  -o robust_test robust_test.c patched-libschrift/schrift.c ft-lean-native/*.o -lm
./robust_test stb subsets/GoMono-latin1.ttf 2000 7
./robust_test stb /System/Library/Fonts/Supplemental/STIXGeneral.otf 1000 3
```

| Library | Go Mono subset (TrueType), 2000 cases | STIXGeneral (CFF), 1000 cases |
|---|---|---|
| stb_truetype 1.28 | **393 crashed**: 197 of 500 truncated, 196 of 1500 mutated | **245 crashed**: 242 of 250 truncated |
| libschrift 0.10.2 | 0 | cannot load CFF |
| FreeType 2.15.0 | 0 | 0 |

No case hung. The guard page catches reads past the end only, so the stb_truetype numbers are a lower bound.

### 2.7 Kerning against HarfBuzz

`kern_compare.c` shapes every pair of printable ASCII characters with HarfBuzz 15.2.0 (script Latin, language English, default features). It compares the first glyph's advance change with `stbtt_GetGlyphKernAdvance`.

| Font | Kerned, same value | HarfBuzz only | stb only | Different |
|---|---|---|---|---|
| Arial (`kern` and GPOS) | 88 | 0 | 0 | 0 |
| Verdana | 277 | 0 | 0 | 0 |
| SF (variable) | 834 | 104 | 0 | 0 |
| STIXGeneral (CFF) | 368 | 0 | 0 | 0 |
| DejaVu Sans | 220 | 0 | 0 | 0 |
| Inter (variable) | 890 | 121 | 34 | 6 |
| Atkinson Hyperlegible | 336 | 0 | 0 | 0 |

A kerning lookup took 92 to 176 ns per pair (`kern_speed.c`), because GPOS is walked on every call. A long text laid out often would gain from a pair cache per font.

## 3. Alternatives

### 3.1 FreeType

- **License:** FreeType is offered under the FreeType License or GPLv2, at the user's choice ([LICENSE.TXT][ft-license]). A game would take the FreeType License, the [FTL][ft-ftl]:
  - "If you use it, or only parts of it, in a program, you must acknowledge somewhere in your documentation that you have used the FreeType code."
  - "Redistribution in binary form must provide a disclaimer that states that the software is based in part of the work of the FreeType Team, in the distribution documentation."
  - The FTL suggests the line "Portions of this software are copyright © <year> The FreeType Project (https://freetype.org). All rights reserved."
  - Statically linked into cog, this credit would be owed by every game.
- **SDF:** FreeType 2.11.0 (2021-07-18) added `FT_RENDER_MODE_SDF` with two renderers ([CHANGES][ft-changes-2110]):
  - `sdf` works from outlines (lines, conics and cubics) and follows Chlumsky's thesis, with a subdivision optimization ([ftsdf.c][ft-sdf]).
  - `bsdf` converts a bitmap, using Danielsson's 8-point sequential Euclidean distance mapping (the "8SSEDT" family of sweeps) and Gustavson and Strand's anti-aliased transform on the coverage values ([ftbsdf.c][ft-bsdf]).
  - The `spread` property, default 8 pixels, sets the range ([ftdriver.h L824-L890][ft-spread]). The documentation warns that `sdf` "has limited support for handling intersecting contours and *cannot* handle self-intersecting contours", and recommends `bsdf` as "more stable". An `overlaps` property renders each contour separately and merges them ([ftsdf.c L3485-L3520][ft-overlaps]).
- **Kerning:** `FT_Get_Kerning` reads the `kern` table. GPOS pair kerning needs the compile option `TT_CONFIG_OPTION_GPOS_KERNING`, added in 2.13.3 and off by default. It is "rudimentary", reads only lookups of the `kern` feature with `valueFormat1` 4, and the authors point to HarfBuzz for proper kerning ([ftoption.h L825-L838][ft-gpos], [CHANGES 2.13.3][ft-changes-2133]).
  - In the experiment, with the option on, it found Arial's and STIXGeneral's pairs, and none in SF.
- **Other features:** hinting, embedded bitmaps (`TT_CONFIG_OPTION_EMBEDDED_BITMAPS`, on by default), BDF and PCF drivers, CFF2 and variable fonts, and, new in 2.15.0, OpenType fonts with more than 65536 glyphs ([CHANGES 2.15.0][ft-changes-2150]).
- **Maintenance and robustness:** releases continue: 2.14.1 (2025-09), 2.14.2 and 2.14.3 (2026-03, "potential security problems"), and 2.15.0 (2026-10-12) ([freetype.org]).
  - It has been fuzzed with libFuzzer since 2.6.2 in 2015 ([CHANGES][ft-changes-262]) and runs in OSS-Fuzz with the address and undefined sanitizers ([OSS-Fuzz project][ossfuzz-ft]). Its CHANGES record rounds of "fuzzer fixes to better reject malformed fonts".
  - It still has CVEs: 2.15.0 mentions CVE-2026-95512, found with AI tools. It crashed on none of the 3000 malformed fonts above.

Speed, natively, 94 glyphs at 48 px, spread 6 (`ft_bench.c`, lean build below):

| Font | `sdf` | `bsdf` | AA bitmap | 1-bit bitmap |
|---|---|---|---|---|
| Arial | 94 ms (1.00 ms each) | 34 ms (0.36) | 0.23 ms | 0.27 ms |
| Georgia | 137 ms (1.46) | 36 ms (0.38) | 0.30 ms | 0.38 ms |
| SF | 87 ms (0.93) | 32 ms (0.34) | 0.23 ms | 0.26 ms |
| STIXGeneral (CFF) | 179 ms (1.91) | 33 ms (0.35) | 0.38 ms | 0.45 ms |

**Build with `zig cc`.** `build_ft.sh` compiles the files listed in [INSTALL.ANY][ft-installany] with `-DFT2_BUILD_LIBRARY` and a custom `ftmodule.h` holding these modules: TrueType, CFF, sfnt, psaux, psnames, pshinter, smooth, raster (1-bit), sdf and bsdf. Two option sets were built:

- *default*: FreeType's own `ftoption.h`; it also needs `src/base/ftmm.c` and `src/gzip/ftgzip.c`;
- *lean*: no bytecode interpreter, no variations, no WOFF, gzip or LZW, no SVG or COLR, no Mac resource forks and no Adobe glyph list, with GPOS kerning on.

Both built for macOS, Linux and Windows, and ran on macOS. For `wasm32-wasi`, two problems appeared:

1. FreeType includes `<setjmp.h>` in `ftstdlib.h` and uses `setjmp` to validate cmaps while loading a face ([ttcmap.c L4414][ft-ttcmap]). Zig's wasi libc refuses `setjmp.h` unless WebAssembly exception handling is on: "compile with `-mllvm -wasm-enable-sjlj` and use an engine that implements the Exception handling proposal" ([setjmp.h in Zig 0.17.1][zig-setjmp]).
   - With `-mexception-handling -mllvm -wasm-enable-sjlj` it compiled, but linking failed on the undefined symbol `__c_longjmp`. One line of assembly that defines the tag made it link: `.globl __c_longjmp` / `.tagtype __c_longjmp i32` / `__c_longjmp:`.
   - Node ran it. A browser must then support WebAssembly exception handling.
2. `ftsystem.c` uses `stdio`. A 30-line replacement that allocates with `malloc` and refuses to open files avoided WASI imports. The module then imports nothing.

```sh
FT_SYSTEM_OVERRIDE=ftsystem_mem.c bash build_ft.sh freetype-2.15.0 ftcfg/lean ft-lean-wasm wasm32-wasi -Os \
  -mexception-handling -mllvm -wasm-enable-sjlj
zig cc -target wasm32-wasi -Os -s -mexec-model=reactor -mexception-handling -mllvm -wasm-enable-sjlj \
  -Wl,--gc-sections -I ftcfg/lean -I freetype-2.15.0/include -o ft_lean_Os.wasm \
  ft_probe_wasm.c c_longjmp_tag.c ft-lean-wasm/*.o
```

### 3.2 libschrift

- "A lightweight TrueType font rendering library", about 1500 lines of C99, ISC license ([README][sft-readme], [LICENSE][sft-license]). The README's aims include "Be reasonably secure, which especially means to not crash, leak memory / resources or expose major security vulnerabilities on corrupted / malicious / random inputs", and it ships a `stress` tool.
- Limitations from its README: "Support for most TrueType (.ttf) and certain OpenType (.otf) fonts. No bitmap or PostScript fonts. No hinting."
  - Files whose version is not `0x00010000` or `true` are rejected ([schrift.c L537][sft-magic]), so STIXGeneral.otf failed to load.
  - Kerning reads the `kern` table only ([schrift.c L294-L356][sft-kern]), so SF and Inter got no kerning.
- No SDF. Its anti-aliased rasterizer is fast: 0.20 to 0.25 ms for 94 glyphs at 48 px.
- Maintenance: v0.10.2 was released in 2022. After a gap from 2023, a bounds-check fix for cmap format 12 and `kern` was merged on 2026-09-13 ([commit 20820ee2][sft-tree]). It is not in OSS-Fuzz. It crashed on none of the 2000 malformed fonts.
- `wasm32-wasi` needed a change: `schrift.c` declares its own `static reallocarray`, which clashes with wasi libc's, and includes `sys/mman.h` for `sft_loadfile`. Renaming the function and defining `_WASI_EMULATED_MMAN` made it compile. The unused `mmap` is then removed by the linker.

### 3.3 Other C libraries

No other maintained C library rasterizes OpenType outlines on its own.

- **Fontstash**, "not actively maintained", builds its atlas on stb_truetype ([README][fontstash]).
- **PlutoVG** parses fonts with an embedded copy of stb_truetype, beside a rasterizer taken from FreeType ([source][plutovg]).
- **[Skribidi]** (MIT, C, 2025, "a nimble bidirectional text stack for building UIs") draws glyphs itself, as alpha, color or SDF. It "leans heavily on Harfbuzz for text shaping and accessing font data", with SheenBidi, libunibreak and budouxc. It is prior art for v0.2.0's UI library rather than a rasterizer for v0.1.0.
- **kb_text_shape** shapes but "does **not** handle rasterization" (see 5).
- **OpenType Sanitizer**, which browsers use to check untrusted fonts, is C++.

### 3.4 SDF generators

| Method | Where | Handles cubics | Overlaps | Cost | Notes |
|---|---|---|---|---|---|
| Analytic, brute force | `stbtt_GetGlyphSDF` | no | seams | pixels × segments; 0.45 ms Latin, 3.7 ms CJK | exact on TrueType fonts without overlaps |
| Analytic, subdivision | FreeType `sdf` | yes | `overlaps` property; not self-intersections | 0.9 to 1.9 ms | |
| Distance transform of a coverage raster | FreeType `bsdf`; this experiment; [TinySDF]; [Valve 2007][valve2007] | yes | union, correct | pixels only; 0.35 to 0.45 ms Latin, 0.9 ms CJK at 2× | error 0.11 px at 2×, 0.06 px at 4× |
| Multi-channel | [msdfgen] (C++, MIT) | yes | yes | higher | sharp corners; for the roadmap's "MSDF for sharper corners at large sizes" |

- TinySDF draws glyphs with the browser's Canvas 2D and runs the Felzenszwalb and Huttenlocher transform, in JavaScript ([TinySDF README][tinysdf]). It is prior art for SDFs from a raster; cog does not need the browser for this.
- In the Valve paper, "a distance field is generated from a high resolution image, and then stored into a channel of a lower-resolution texture" ([Green, SIGGRAPH 2007][valve2007]).
- msdfgen's author also wrote the thesis that FreeType's `sdf` follows. It produces multi-channel fields that "reproduce sharp corners almost perfectly" ([msdfgen README][msdfgen]). It is C++, so it is only prior art for a later MSDF.

### 3.5 Comparison

Size added (KB = 1000 bytes; method as above):

| | macOS arm64 | Linux x86_64 (musl, static) | Windows x86_64 (GNU) | Linux arm64 (musl, static) | wasm32-wasi (gzipped) |
|---|---|---|---|---|---|
| stb_truetype: SDF, bitmap, kerning | 21.0 | 42.5 | 28.1 | 37.0 | 39.1 (21.4) |
| libschrift: bitmap, kerning | 9.7 | 12.9 | 11.6 | 12.3 | 11.5 (5.1) |
| FreeType lean: TT, CFF, AA, 1-bit, sdf, bsdf | 218.0 | 235.8 | 213.1 | 221.2 | 213.5 (89.4) |
| FreeType default options, same modules | 381.2 | 416.4 | 383.7 | 389.1 | 387.0 (170.9) |

stb_truetype's larger size on Linux comes from the static libm functions it calls (`pow`, `acos`, `cos`, `fmod`). stb_truetype also compiled for `aarch64-ios` with the iPhoneOS 27.2 SDK headers passed through `-isystem`; the other libraries were not tried for iOS. Android was not tried, as no NDK was installed.

| | stb_truetype | FreeType | libschrift |
|---|---|---|---|
| License, what a game owes | public domain: nothing | FTL: a credit in its documentation | ISC: the notice |
| Outlines | TrueType, CFF; no CFF2, no variations | all, variations included | TrueType only |
| Kerning | `kern` and GPOS pairs (formats 1 and 2) | `kern`; GPOS pairs behind an option | `kern` only |
| Hinting, bitmap strikes | no | yes | no |
| SDF | analytic, broken on CFF and overlaps | `sdf` and `bsdf` | none |
| `wasm32-wasi` with `zig cc` | as is | needs WebAssembly exception handling, a tag, a new `ftsystem.c` | one rename, one define |
| Malformed fonts | crashes; reports closed unfixed | fuzzed; no crash here | bounds-checked; no crash here |
| Maintenance | 1.27 and 1.28 in Nov 2026 after 5 years | regular releases | quiet; one fix in 2026 |

**Choice for v0.1.0: stb_truetype, with cog's own SDF from its raster.**

- cog loads fonts from the game's own files and packs, which are as trusted as its code. stb_truetype is the smallest library that reads both TTF and OTF, with GPOS kerning, on every target, and owes no notice.
- Its two SDF defects disappear when the SDF comes from its coverage raster.
- FreeType becomes worth its size and its credit only if games must open fonts they do not ship, such as user-supplied fonts in mods, or need hinting or bitmap strikes.

## 4. Pixel fonts

Outlines rasterized with anti-aliasing come out soft unless their edges fall exactly on pixel boundaries. A pixel font is drawn on a grid: each of its pixels is a square of `g` font units. Its design em size in pixels is the units per em divided by `g`.

The grid was found as the greatest common divisor of all coordinates and advances (`pixel_grid.py`):

| Font | Units per em | Grid | Design em | Line height |
|---|---|---|---|---|
| ProggyClean | 2048 | 128 | 16 px | 13 px, ascent 9.5 px |
| unscii-8, unscii-16 | 32, 64 | 4 | 8 px, 16 px | 8, 16 px |
| Press Start 2P | 1000 | 125 | 8 px | 8 px |
| Cozette Vector | 2048 | 157.5, rounded | 13 px | |
| Silkscreen | 1000 | 125 for 98% of coordinates; round letters have off-grid points | 8 px | |

`pixel_test.c` rasterized printable ASCII with `stbtt_MakeGlyphBitmapSubpixel`, with no subpixel shift and the pen rounded to whole pixels. It counted inked pixels with coverage between 16 and 239:

| Font | 1× | 2× | 3× | 1.5× |
|---|---|---|---|---|
| ProggyClean at 16 px | 0% | 0% | 0% | 56.8% |
| unscii-8 at 8 px | 0% | 0% | 0% | 48.6% |
| unscii-16 at 16 px | 0% | 0% | 0% | 45.5% |
| Press Start 2P at 8 px | 0% | 0% | 0% | 43.3% |
| Cozette Vector at 13 px | 0% | 0% | 0% | 55.1% |
| Silkscreen at 8 px | 0.9% | 3.2% | 2.2% | 59.0% |

So hard edges come from these steps:

1. rasterize at the design em size, the font's `raster_size`;
2. keep the baseline and the pen on whole pixels. ProggyClean's ascent is 9.5 px, so a layout that puts the top of the line at a pixel boundary would put the baseline between pixels;
3. threshold coverage at 50%, which only changes fonts slightly off the grid;
4. sample with nearest filtering, which keeps the edges hard at whole multiples.

The sample sheet shows ProggyClean crisp at 16 px and blurred at 24 px.

- **stb_truetype and libschrift:** these steps; both only have the anti-aliased rasterizer. Neither reads fonts that only hold bitmaps (`EBDT`/`EBLC` in an `.otb`, or BDF, PCF and FNT files).
- **FreeType:** the same steps, or `FT_RENDER_MODE_MONO`, "1-bit bitmaps (with 2 levels of opacity)" ([freetype.h L3760][ft-rendermode]). It also uses embedded bitmap strikes at matching sizes (`TT_CONFIG_OPTION_EMBEDDED_BITMAPS`, on by default, [ftoption.h L615][ft-ebdt]) and reads BDF, PCF and Windows FNT through its drivers ([INSTALL.ANY][ft-installany]).

All the pixel fonts tested here ship outlines, which is common for pixel fonts sold as TTF. An SDF of such a font drawn at its design size with whole-pixel placement also looked crisp, because its edges sit exactly half a pixel from the pixel centres. At other sizes it rounds the corners of its squares.

## 5. Shaping in v0.2.0

The roadmap places right-to-left text and complex shaping with localization in v0.2.0. A full text stack has three steps ([kb_text_shape header][kb-overview]):

1. segmentation into runs of one direction and script;
2. shaping each run into glyphs and positions;
3. rasterization.

v0.1.0's stb_truetype does the third step and a crude second one (cmap plus pair kerning).

**What a shaper needs from the font library:**

- the font file in memory. Both shapers below parse `cmap`, `hmtx`, `GSUB` and `GPOS` themselves, from the same bytes cog already keeps;
- nothing at run time from the rasterizer, except drawing by glyph index;
- in return, glyph indices, advances and offsets in font units, and clusters that map glyphs back to the text.

stb_truetype draws by glyph index (`stbtt_GetGlyphBitmap`, `stbtt_GetGlyphShape`). HarfBuzz can also hand out outlines (`hb_font_draw_glyph`, [hb-font.h][hb-draw]), which is how Skribidi rasterizes without another font library.

**[kb_text_shape]**, version 2.33 (2026-11-29), zlib license:

- C, one header of 1.9 MB, mostly Unicode tables.
- It provides "Unicode segmentation (LTR/RTL breaking, script, line, word, grapheme breaking)" and "OpenType text shaping", where "all OpenType shapers are supported" ([header L71-L84][kb-overview]).
- Its context API includes "automatic segmentation into paragraphs and runs, shaping, and font fallback" ([L179-L180][kb-context]), which matches cog's chained fallback fonts. Variable fonts are supported ([L190][kb-variable]).
- It does not support explicit direction control characters, Indic fonts of the old shaping model, or word breaking for CJK ([L1518-L1550][kb-limits]).
- "This library provides NO SECURITY GUARANTEE whatsoever. DO NOT use it on untrusted font files" ([L4-L6][kb-security]).
- Its README shows it with stb_truetype doing the rasterization ([README][kb-readme]).
- Built here for `wasm32-wasi` with `-Os`: 481 KB, 77 KB gzipped, no imports. On macOS it adds 479 KB. It shaped "office AVATAR" in Arial into 13 glyphs.

**[HarfBuzz]** 15.2.0 (2026-11-19), "Old MIT" license ([COPYING][hb-copying]):

- C++ with a C API. It builds from one file, `src/harfbuzz.cc`, with `zig c++ -fno-exceptions -fno-rtti`.
- [CONFIG.md][hb-config] describes size profiles. `HB_TINY` disables thread safety, AAT and legacy shaping and "non-shaping functionality".
- For single-threaded `wasm32-wasi`:
  - the default profile needs `HB_NO_MT`, because the libc++ there has no `std::mutex`;
  - `HB_TINY` turns on `HB_NO_ERRNO`, whose `#define errno _hb_errno` ([hb.hh L449-L455][hb-errno]) breaks libc++'s headers, so an override header must `#undef HB_NO_ERRNO`.

| HarfBuzz build | wasm32-wasi | gzipped | WASI imports | macOS arm64 |
|---|---|---|---|---|
| `HB_TINY` | 291 KB | 101 KB | 0 | 299 KB |
| default with `HB_NO_MT` | 850 KB | 254 KB | 6 (`environ_get`, `fd_write` and others) | 844 KB |

The `HB_TINY` module shaped an Arabic phrase with Geeza Pro into 13 glyphs. HarfBuzz is in OSS-Fuzz with shape, subset and raster fuzzers ([OSS-Fuzz project][ossfuzz-hb]). Its security policy notes it is "mostly maintained by two developers" ([SECURITY.md][hb-security]).

**Bidi and breaking beside HarfBuzz:**

- [SheenBidi] is C and Apache 2.0.
- [FriBidi] is LGPL 2.1, which is awkward for a statically linked game.
- Skribidi combines HarfBuzz, SheenBidi, libunibreak and budouxc.

**Keeping the choice open now:**

- Key a font's glyph sprites by glyph index, and fallback glyphs by (fallback font, glyph index), never by codepoint. Shaped text uses glyphs that no codepoint maps to: ligatures, contextual forms, marks.
- Keep layout a separate step that outputs glyph indices with positions and byte offsets. `cog_gfx_text_glyph` already carries `byte_offset`, which is what clusters map to. In v0.2.0 the shaper replaces that step, and rasterization, atlases and drawing stay.
- Keep the font file in memory, as designed. The shaper reads the same bytes.

## 6. The default font

### 6.1 What each license asks of a game

cog embeds `cog:fonts/default` in every game's executable, so a game owes what the font's license asks of a binary.

- **MIT** (ProggyClean, ProggyForever, Cozette, and Hack's own changes): the copyright and permission notice "shall be included in all copies or substantial portions". cog's own MIT license already asks this, so it is one more notice in the same place.
- **BSD-3** (Go fonts): "Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution" ([Go fonts README][go-readme]).
- **Public domain** (unscii-8 and unscii-16; "unscii-16-full" is GPL because of Unifont, [unscii]): nothing.
- **CC0**, such as Kenney's pixel fonts: nothing, as for public domain. Their site refused automated downloads, so they were not measured.
- **Apache 2.0** (Droid Sans Mono, [AOSP fonts notice][aosp-fonts]): a copy of the license, a NOTICE file's attributions if there is one, and "prominent notices stating that You changed the files" ([Apache 2.0, section 4][apache2]). A subset is a changed file.
- **Bitstream Vera** (Bitstream Vera Sans Mono; DejaVu, whose own changes are public domain; part of Hack):
  - "The above copyright and trademark notices and this permission notice shall be included in all copies of one or more of the Font Software typefaces."
  - The fonts may be changed "only if the fonts are renamed to names not containing either the words 'Bitstream' or the word 'Vera'" ([COPYRIGHT.TXT][vera], [DejaVu LICENSE][dejavu-license]).
  - A subset of Bitstream Vera itself must be renamed. DejaVu's and Hack's names already avoid those words.
  - Dear ImGui's maintainer cites this license's "legal friction" as the reason ProggyForever was redrawn from scratch rather than embedding ProggyVector ([ProggyForever README][pf-readme]).
- **OFL 1.1**, see 6.2.

### 6.2 OFL: embedding and Reserved Font Names

From the [OFL text][ofl-text] and the [OFL FAQ][ofl-faq] (1.1-update8):

- Bundling with any software is allowed, including commercial games. The program does not become OFL: "Only the portions based on the Font Software are required to be released under the OFL" (FAQ 1.3, 1.4).
- Condition 2: copies must contain "the above copyright notice and this license", as text files, headers, or "machine-readable metadata fields within text or binary files as long as those fields can be easily viewed by the user". A font's name table inside an executable is not easily viewed, so a game needs the notice in its own files.
  - FAQ 1.20, for mobile apps: "At a minimum you must include the copyright statement, the license notice and the license text. A mention of this information in your About box or Changelog ... is good practice."
- Condition 5: the font "must be distributed entirely under this license". cog's repository would hold one OFL file beside its MIT code.
- Subsetting is modification. The OFL defines a Modified Version as "any derivative made by adding to, deleting, or substituting ... any of the components of the Original Version, by changing formats or by porting". FAQ 2.6 says of webfonts: "Removing any parts of the font ... is considered modification", which "would not normally allow the use of RFNs".
  - FAQ 1.21, on fonts built into firmware: "If you do transform the fonts and change their formats when you include them in your firmware you must respect any names reserved by the font authors via the RFN mechanism and pick your own font name."
  - The rename applies to "the primary font name as presented to the users" (condition 3).
- So an embedded subset of a font with Reserved Font Names must get a new name in its name table:
  - Source Code Pro ("Source");
  - IBM Plex Mono ("Plex");
  - Press Start 2P ("Press Start 2P").
- The Google Fonts copies of JetBrains Mono, Noto Sans Mono, Roboto Mono, Fira Mono, Cousine, Atkinson Hyperlegible (Mono), Inter and Silkscreen declare none ([google/fonts][gf-tree], each family's `OFL.txt`).

### 6.3 Candidates

**Sizes** were measured with fontTools 4.69.1 (`measure_fonts.py`):

- Variable fonts were first instanced at weight 400, Inter also at optical size 14 and Noto Sans Mono at width 100.
- Then `fontTools.subset` ran with: ASCII is U+0020 to U+007E, Latin-1 adds U+00A0 to U+00FF; layout features `kern` only; name IDs 0 to 6, 13 and 14 kept, so copyright and license stay; hinting removed, since stb_truetype ignores it; `.notdef` outline kept; glyph names dropped; `DSIG`, `STAT`, `meta`, `FFTM`, `GDEF`, `GSUB` dropped.
- The equivalent command is `pyftsubset FONT --unicodes=U+0020-007E,U+00A0-00FF --layout-features=kern --name-IDs=0,1,2,3,4,5,6,13,14 --no-hinting --notdef-outline --no-glyph-names`.
- Gzip is level 9, which approximates the download cost in a compressed `game.wasm`.

**Legibility** was judged from lines that `legibility.c` drew with stb_truetype at 13 px and 16 px em: once from a 48 px SDF, as `cog:fonts/default` would be drawn, and once as a direct anti-aliased bitmap. The line was "fps 59.8 dt=16.7ms pos(12.5, -3.0) Il1|O0 rnm cl/d {}[] ÆØÅ éüß".

| Font | License | Style | Glyphs | Full TTF | ASCII subset (gz) | Latin-1 subset (gz) | Notes |
|---|---|---|---|---|---|---|---|
| ProggyForever | MIT | vector, mono | 194 | 20,020 | 8,352 (5,939) | 17,908 (10,869) | no U+00A0, U+00AC, U+00AD; designed for 16 px em |
| ProggyClean | MIT | pixel, 16 px em, mono | 257 | 41,208 | 17,188 (2,632) | 35,200 (4,538) | no license in its name table |
| Cozette Vector | MIT | pixel style, 13 px em, mono | 6,047 | 649,328 | 9,264 (3,765) | 17,204 (6,285) | |
| unscii-8 | public domain | pixel, 8 px em, mono | 3,163 | 245,268 | 6,212 (2,204) | 12,800 (3,951) | heavy, blocky |
| unscii-16 | public domain | pixel, 16 px em (8×16), mono | 3,212 | 280,672 | 6,452 (2,394) | 13,696 (4,414) | heavy, blocky |
| Go Mono | BSD-3 | vector slab serif, mono | 712 | 173,248 | 12,616 (7,699) | 23,032 (12,327) | DIN 1450 forms; 48,248 with hinting |
| Go Regular | BSD-3 | vector sans, proportional | 712 | 148,672 | 11,320 (6,991) | 20,472 (11,184) | no kerning at all |
| DejaVu Sans Mono | Vera + public domain | mono | 3,377 | 340,712 | 13,240 (7,594) | 19,304 (11,302) | |
| DejaVu Sans | Vera + public domain | proportional | 6,253 | 757,076 | 22,708 (9,511) | 31,056 (13,867) | 2,064 kerning pairs in Latin-1 |
| Bitstream Vera Sans Mono | Vera | mono | 269 | 49,224 | 12,744 (7,416) | 18,968 (11,288) | a subset must be renamed |
| Hack | MIT + Vera | mono | 1,573 | 309,408 | 17,548 (9,406) | 30,940 (15,654) | |
| Droid Sans Mono | Apache 2.0 | mono | 895 | 108,128 | 8,108 (5,921) | 13,364 (9,182) | 0 and O look alike |
| JetBrains Mono | OFL, no RFN | mono | 1,179 | 187,208 | 9,472 (6,023) | 16,152 (9,436) | |
| Source Code Pro | OFL, RFN "Source" | mono | 1,568 | 212,340 | 9,784 (6,658) | 16,284 (10,487) | a subset must be renamed |
| IBM Plex Mono | OFL, RFN "Plex" | mono | 1,033 | 135,580 | 9,204 (5,997) | 16,064 (9,709) | a subset must be renamed |
| Noto Sans Mono | OFL, no RFN | mono | 3,920 | 1,708,408 | 9,448 (6,477) | 15,384 (9,786) | no U+00AD |
| Roboto Mono | OFL, no RFN | mono | 1,006 | 183,700 | 12,272 (8,575) | 20,364 (13,761) | |
| Fira Mono | OFL, no RFN | mono | 1,485 | 174,596 | 8,556 (6,161) | 15,040 (10,169) | |
| Cousine | OFL, no RFN | mono | 2,396 | 296,856 | 8,952 (6,612) | 14,956 (10,590) | |
| Atkinson Hyperlegible Mono | OFL, no RFN | mono | 380 | 53,960 | 9,452 (6,321) | 16,336 (10,096) | no U+00AD, U+00B5 |
| Atkinson Hyperlegible | OFL, no RFN | proportional | 369 | 54,348 | 11,224 (7,052) | 19,532 (11,714) | 857 kerning pairs |
| Inter | OFL, no RFN | proportional | 2,933 | 876,576 | 17,760 (9,326) | 29,508 (14,485) | I and l look alike; 4,975 kerning pairs |
| Press Start 2P | OFL, RFN | pixel, 8 px em, mono | 658 | 118,204 | 7,440 (2,951) | 15,276 (5,359) | a subset must be renamed |
| Silkscreen | OFL, no RFN | pixel, 8 px em, proportional | 228 | 32,220 | 7,032 (2,376) | 12,244 (4,011) | capitals-like; a few off-grid points |

Sizes are in bytes. Removing hinting matters: Go Mono's Latin-1 subset is 23,032 bytes without hinting and 48,248 with it.

What the samples showed:

- **13 px em, monospace:** all the vector monospace fonts read well, from the SDF and from bitmaps alike, and the two looked nearly the same.
  - All of them keep `I l 1 |` apart, and all but one keep `O 0` apart with a dotted or slashed zero.
  - Droid Sans Mono draws `0` like `O`.
  - ProggyForever is small and narrow at 13 px, since its design matches ProggyClean's 13 px line at 16 px em.
- **13 px em, proportional:** Inter's `I` and `l` look alike, and DejaVu Sans's nearly so. Go Regular and Atkinson Hyperlegible keep them apart. The Go fonts follow DIN 1450 by "carefully differentiating zero from capital O; numeral 1 from capital I (eye) and lowercase l (ell)" ([Go fonts blog][go-blog]).
- **16 px em, pixel fonts:** ProggyClean is pixel-perfect, from the SDF and from the bitmap. unscii-16 is crisp but heavy. ProggyForever at 16 px reads like a smooth ProggyClean. Cozette Vector is slightly soft above its 13 px design.
- **Monospace or proportional:** debug text shows numbers, coordinates and timings that change every frame. Monospace keeps them from jumping. Proportional text reads better in prose and game UI, but a game draws that with its own fonts.

### 6.4 Recommendation

1. **Go Mono** (BSD-3, by Bigelow & Holmes for the Go project, [go-blog]).
   - Its forms follow the DIN 1450 legibility standard, which separates 0 from O and 1 from I and l.
   - It covers all of Latin-1 and beyond (712 glyphs).
   - It is mature: released in 2016, last updated in 2022 to version 2.010 ([history][go-history]).
   - Embedded as a Latin-1 subset without hinting: 23 KB, 12 KB gzipped. ASCII only: 12.6 KB.
   - A game owes the BSD notice, as it owes cog's MIT notice.
   - Its slab serifs are a programmer's look rather than a neutral one.
2. **ProggyForever** (MIT, [pf-readme]).
   - Redrawn in 2026 as an MIT font "designed to be embeddable inside Dear ImGui sources by default", with ProggyClean's look. Dear ImGui now embeds a partial copy of it beside ProggyClean, and picks it from 15 px up ([Dear ImGui FONTS.md][imgui-fonts]).
   - It is the smallest good option: 8.4 KB ASCII, 17.9 KB Latin-1 (5.9 and 10.9 KB gzipped).
   - It is young, has 194 glyphs, lacks no-break space, `¬` and soft hyphen, and needs 16 px em to read well.
3. **ProggyClean** (MIT) or **unscii-16** (public domain), if debug text should be a pixel font.
   - Either is crisp at 16 px em and its multiples with the steps of section 4. unscii-16 owes nothing at all.
   - As a general default for `cog_node_set_text` they look blocky, and ProggyClean's Latin-1 subset is 35 KB raw, 4.5 KB gzipped.

OFL fonts without a Reserved Font Name, such as JetBrains Mono at 16 KB, are fine technically. They are not preferred because every game would then carry the OFL beside cog's MIT license, and the font in cog's repository would stay under the OFL. Fonts with a Reserved Font Name need a renamed subset.

## 7. Against the design docs

These findings contradict or extend architecture.md, api.md or the map's assumptions:

1. **No font library is listed.** architecture.md's [External libraries](https://github.com/dvoyni/cog/blob/03ee7f8b/docs/architecture.md#external-libraries) table has no font library, and says "On web the browser provides everything". For fonts it does not: stb_truetype must be compiled into cog on every target, `game.wasm` included. Proposed: add "gfx (fonts) | stb_truetype | compiled from source into cog | the same, compiled into `game.wasm`".
2. **SDF is the default for TTF and OTF**, but `stbtt_GetGlyphSDF` is wrong for OTF (CFF) fonts and leaves seams where contours overlap. Proposed: gfx builds SDFs from stb_truetype's coverage raster with a distance transform (2× supersampling with an exact transform, or an anti-aliased transform at 1×), and never calls `stbtt_GetGlyphSDF`.
3. **Fonts are trusted input.** stb_truetype crashes on malformed fonts and its maintainers do not fix such reports. Proposed: state in architecture.md that fonts must come from the game itself; a game that loads user-supplied fonts must check them first.
4. **The outline width needs a bound.** `cog_node_set_text_outline` takes a width in ems with no limit. An SDF only holds distances up to its spread, for example 6 or 8 pixels at a 48 px raster, which is 0.125 to 0.17 em. Proposed: fix the spread per font and clamp the outline to it, or document the maximum.
5. **The web build pays for SDFs on the main thread:** 0.4 to 0.9 ms per Latin glyph and 3.5 ms per CJK glyph in wasm. Text nodes wait for every glyph. `cog_gfx_font_preload` matters on the web; the raster method cuts CJK cost by 4.
6. **`raster_size` should be named an em size.** api.md says "pixel size glyphs are rasterized at". For pixel fonts that must be the em size (ProggyClean: 16 px em for a 13 px line), and layout must keep baselines and pens on whole pixels for `COG_GFX_FONT_PIXEL`.
7. **`cog:fonts/default` is "SDF" while debug text uses it "at a fixed pixel size".** The two agree only if that size suits the font: 13 px em or more for Go Mono (tested at 13), 16 px em for Proggy designs. Decide the default font and the debug size together.
8. **Variable and CFF2 fonts:** stb_truetype draws a variable font's default instance and cannot open CFF2 fonts. The docs promise "TTF and OTF" without saying so.
9. **Debug wasm builds import WASI** (side finding for the web ticket). With Zig 0.17.1, a `-O0` `wasm32-wasi` build imports 29 WASI functions from Zig's own libc even for `malloc` and `memset`; release builds import none. architecture.md's "the module imports nothing from WASI" holds for release builds only.
10. **Glyph identity:** keying glyph sprites by glyph index, not codepoint, keeps v0.2.0's shaping from undoing the atlas design (section 5).

## Open questions

- Which SDF spread and which outline limit (point 4)? FreeType's documentation says a spread of 2 is enough for plain glyphs; cog's outlines need more.
- Mips for SDF atlases: at 13 px a 48 px field is minified about 3.7 times. Bilinear sampling without mips was fine for still text in the samples; moving or scaled text was not tested.
- Should the embedded font be stored compressed? Natively, stb_image's zlib decoder is already linked; on the web stb_image is not, but the server compresses `game.wasm` anyway.
- How do games carry third-party notices? cog's MIT notice and the default font's notice could ship as one generated file per game.
- Should kerning be cached per font pair (92 to 176 ns per lookup through GPOS)?
- The Android build was not compiled here (no NDK). stb_truetype uses only libc and libm, so no trouble is expected.
- If v0.2.0 picks HarfBuzz, should it also take over outline access (`hb_font_draw_glyph`), giving CFF2 and variable fonts, so that stb_truetype keeps only its rasterizer?
- ProggyForever is a few months old; is its upstream likely to fill the missing Latin-1 characters?

[stb_truetype]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h
[stb-tree]: https://github.com/nothings/stb/tree/21866938dc8288aec83f31bb02e655a0d3847cd7
[stb-readme]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/README.md
[stb-ossfuzz]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/tests/ossfuzz.sh
[stb-license]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L5281-L5321
[stb-L6]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L6-L9
[stb-L20]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L20-L27
[stb-L63]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L63-L65
[stb-L135]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L135-L142
[stb-L253]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L253-L258
[stb-L762]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L762-L777
[stb-L779]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L779-L800
[stb-L816]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L816
[stb-L885]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L885-L938
[stb-L965]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L965-L1012
[stb-L1005]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L1005-L1012
[stb-L1431]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L1431-L1477
[stb-L1441]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L1441-L1442
[stb-L1544]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L1543-L1545
[stb-L1883]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L1882-L1885
[stb-L2040]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2040-L2080
[stb-L2085]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2085
[stb-L2423]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2423-L2450
[stb-L2560]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2560-L2692
[stb-L2694]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2694-L2705
[stb-L2794]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L2794
[stb-L3788]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L3788-L3795
[stb-L4584]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L4584-L4880
[stb-L4738]: https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h#L4738-L4756
[#659]: https://github.com/nothings/stb/issues/659
[#1093]: https://github.com/nothings/stb/issues/1093
[#1524]: https://github.com/nothings/stb/issues/1524
[#2045]: https://github.com/nothings/stb/issues/2045
[#2046]: https://github.com/nothings/stb/issues/2046
[raylib-rtext]: https://github.com/raysan5/raylib/blob/87eb268381a3850b1a5274406b35bdf8af4c1e52/src/rtext.c#L620-L627
[ft-tarball]: https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz
[freetype.org]: https://freetype.org/
[ft-license]: https://github.com/freetype/freetype/blob/VER-2-15-0/LICENSE.TXT
[ft-ftl]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/FTL.TXT
[ft-changes-2150]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/CHANGES#L1-L50
[ft-changes-2133]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/CHANGES#L251-L258
[ft-changes-2110]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/CHANGES#L519-L527
[ft-changes-262]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/CHANGES#L1577-L1579
[fontstash]: https://github.com/memononen/fontstash/blob/b5ddc9741061343740d85d636d782ed3e07cf7be/README.md
[plutovg]: https://github.com/sammycage/plutovg/tree/557a81886f082cd57532cab0a9880e8393ecf52c/source
[go-history]: https://github.com/golang/image/commits/eae7e8f60254a10df19f06d97f8ea61e95408f32/font/gofont/ttfs/Go-Mono.ttf
[ft-sdf]: https://github.com/freetype/freetype/blob/VER-2-15-0/src/sdf/ftsdf.c#L30-L110
[ft-overlaps]: https://github.com/freetype/freetype/blob/VER-2-15-0/src/sdf/ftsdf.c#L3485-L3520
[ft-bsdf]: https://github.com/freetype/freetype/blob/VER-2-15-0/src/sdf/ftbsdf.c#L28-L110
[ft-spread]: https://github.com/freetype/freetype/blob/VER-2-15-0/include/freetype/ftdriver.h#L824-L890
[ft-gpos]: https://github.com/freetype/freetype/blob/VER-2-15-0/include/freetype/config/ftoption.h#L825-L838
[ft-ebdt]: https://github.com/freetype/freetype/blob/VER-2-15-0/include/freetype/config/ftoption.h#L608-L615
[ft-rendermode]: https://github.com/freetype/freetype/blob/VER-2-15-0/include/freetype/freetype.h#L3746-L3780
[ft-ttcmap]: https://github.com/freetype/freetype/blob/VER-2-15-0/src/sfnt/ttcmap.c#L4414
[ft-installany]: https://github.com/freetype/freetype/blob/VER-2-15-0/docs/INSTALL.ANY
[ossfuzz-ft]: https://github.com/google/oss-fuzz/tree/9ee3f0b0708c70596200910939338bc9eebbaae2/projects/freetype2
[ossfuzz-hb]: https://github.com/google/oss-fuzz/tree/9ee3f0b0708c70596200910939338bc9eebbaae2/projects/harfbuzz
[zig-setjmp]: https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/include/wasm-wasi-musl/setjmp.h
[sft-tree]: https://github.com/tomolt/libschrift/tree/20820ee2fa2f1cec2b1c60d87f149909e47b2e33
[sft-readme]: https://github.com/tomolt/libschrift/blob/20820ee2fa2f1cec2b1c60d87f149909e47b2e33/README.md
[sft-license]: https://github.com/tomolt/libschrift/blob/20820ee2fa2f1cec2b1c60d87f149909e47b2e33/LICENSE
[sft-magic]: https://github.com/tomolt/libschrift/blob/20820ee2fa2f1cec2b1c60d87f149909e47b2e33/schrift.c#L537
[sft-kern]: https://github.com/tomolt/libschrift/blob/20820ee2fa2f1cec2b1c60d87f149909e47b2e33/schrift.c#L294-L356
[Skribidi]: https://github.com/memononen/Skribidi/blob/dee63d6ba76aeddd49dea6d1b2508cf9aa391f46/readme.md
[kb_text_shape]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h
[kb-tree]: https://github.com/JimmyLefevre/kb/tree/0432c21056f56b14100ef9dfea96e4c66ed17085
[kb-readme]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/README.md
[kb-security]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h#L4-L6
[kb-overview]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h#L60-L84
[kb-context]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h#L176-L180
[kb-variable]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h#L190
[kb-limits]: https://github.com/JimmyLefevre/kb/blob/0432c21056f56b14100ef9dfea96e4c66ed17085/kb_text_shape.h#L1518-L1550
[HarfBuzz]: https://github.com/harfbuzz/harfbuzz/tree/15.2.0
[hb-tree]: https://github.com/harfbuzz/harfbuzz/tree/15.2.0
[hb-copying]: https://github.com/harfbuzz/harfbuzz/blob/15.2.0/COPYING
[hb-config]: https://github.com/harfbuzz/harfbuzz/blob/15.2.0/CONFIG.md
[hb-errno]: https://github.com/harfbuzz/harfbuzz/blob/15.2.0/src/hb.hh#L449-L455
[hb-draw]: https://github.com/harfbuzz/harfbuzz/blob/15.2.0/src/hb-font.h#L1098
[hb-security]: https://github.com/harfbuzz/harfbuzz/blob/15.2.0/SECURITY.md
[SheenBidi]: https://github.com/Tehreer/SheenBidi
[FriBidi]: https://github.com/fribidi/fribidi
[msdfgen]: https://github.com/Chlumsky/msdfgen/tree/ec84cd53590bb114c5a7fa4fe7be5adafec6276a
[TinySDF]: https://github.com/mapbox/tiny-sdf/blob/81da9d8c66bbaa55018296d00cc1f11755a0e004/README.md
[tinysdf]: https://github.com/mapbox/tiny-sdf/blob/81da9d8c66bbaa55018296d00cc1f11755a0e004/README.md
[felzenszwalb]: https://theoryofcomputing.org/articles/v008a019/
[valve2007]: https://steamcdn-a.akamaihd.net/apps/valve/2007/SIGGRAPH2007_AlphaTestedMagnification.pdf
[ofl-text]: https://openfontlicense.org/open-font-license-official-text/
[ofl-faq]: https://openfontlicense.org/ofl-faq/
[OFL FAQ]: https://openfontlicense.org/ofl-faq/
[gf-tree]: https://github.com/google/fonts/tree/97b86ff6f36da243cc5de16185f9e82eebec2970/ofl
[go-blog]: https://go.dev/blog/go-fonts
[go-readme]: https://github.com/golang/image/blob/eae7e8f60254a10df19f06d97f8ea61e95408f32/font/gofont/ttfs/README
[imgui-fonts]: https://github.com/ocornut/imgui/blob/045bcaec66267d6bdde62a1c58babdf9fec679a8/docs/FONTS.md
[pf-readme]: https://github.com/ocornut/proggyforever/blob/f8868ba43bb42c4d88454d03ad81cbd139789f72/README.md
[unscii]: http://viznut.fi/unscii/
[aosp-fonts]: https://android.googlesource.com/platform/frameworks/base/+/refs/heads/android10-release/data/fonts/README.txt
[apache2]: https://www.apache.org/licenses/LICENSE-2.0
[vera]: https://download.gnome.org/sources/ttf-bitstream-vera/1.10/
[dejavu-license]: https://github.com/dejavu-fonts/dejavu-fonts/blob/version_2_37/LICENSE
