# Shaping and right-to-left text: what they take, the libraries, their size, and what in cog's text stands in the way

Research for [#2056](https://github.com/dvoyni/cog/issues/2056), map [#2054](https://github.com/dvoyni/cog/issues/2054). Facts and trade-offs; nothing here is a decision, and what is only my opinion is marked **recommended**. cog's lines are at `1420a582`, the Go engine's at `6986f91c` (`git show 6986f91c:<path>`). **Measured** was built or run for this ticket in December 2026, **known** is read from code or a specification, **estimated** is worked out from the two. Section 8 lists what was not verified.

## In short

- **Without shaping, Arabic cannot be read, and Hindi and Thai are wrong.** Arabic needs joined forms and right-to-left order, Devanagari needs its signs reordered and conjuncts formed, Thai needs its tone marks lifted off the vowels above. Hebrew without points needs order alone. Vietnamese is right today when its text is in NFC.
- **On Steam that is about 1% of players.** Thai is 0.85% and Vietnamese 0.21% of November 2026's survey. Arabic is listed at 0.00%, but Steam's own client cannot be set to Arabic, Hebrew, Persian or Hindi, so the survey cannot count them.
- **A shaper with bidi adds 80 to 120 KB in gzip to the web's game**: `kb_text_shape.h` 80 KB, HarfBuzz's smallest configuration with SheenBidi 119 KB, whole HarfBuzz with SheenBidi 272 KB.
- **HarfBuzz's smallest configuration shaped every word tried exactly as the whole one did.** `kb_text_shape.h` agreed on nearly all, but crashed on one ordinary Khmer word, misplaced the hamza of `لإ` in Arabic, and refuses untrusted fonts and Unicode's isolates.
- **HarfBuzz is C++, yet needs no C++ library at run time**, only its headers to compile. Its whole configuration imports WASI on the web, which cog's check forbids; its two smaller ones do not.
- **No browser shapes for a game today.** Canvas gives widths and pixels. A `shapeText()` that gives clusters' positions, but no glyph numbers, is proposed for Chrome and shipped nowhere.
- **Arabic by presentation forms costs 9 KB in gzip,** and unvocalised words read right, but only in fonts that map those old code points: six of ten fonts tried lack forms for a tenth to nearly all of the words. It does nothing for Thai or Hindi.
- **cog's atlas is ready for shaping, its layout and caret calls are not.** Glyphs are already kept by glyph index. The largest changes are the layout loop in `text.c`, a caret call that gives one x for each offset, and a selection drawn as one rectangle a line.
- **The Go engine shaped with a port of HarfBuzz**, and its shape held up: shape a paragraph once, break it into lines, then order each line. What it had to write itself, and fix most, was line measuring, trailing spaces and presses on mixed lines.

## 1. What each script needs, and who reads it

| Script | To be read at all | To look right | cog today |
|---|---|---|---|
| Arabic, Persian, Urdu | Right-to-left order; each letter's form by its neighbours; the lam-alef ligature | Vowel marks attached by the font (`mark`, `mkmk`), its ligatures and joins (`liga`, `calt`, `curs`); Urdu's Nastaliq is built wholly of these | Isolated letters in reverse order: unreadable |
| Hebrew | Right-to-left order | Points attached by `mark`, where text has them | Right letters, wrong order |
| Thai | Tone marks above the vowel sign, not on it | The same, and line breaks between words, found with a dictionary | Tone marks collide with vowels above, as in `ที่` and `น้ำ`; a line never breaks inside a phrase |
| Devanagari and other Indic | Vowel signs reordered around the consonant, conjuncts formed | Marks attached, regional forms | `हिन्दी` shows its sign on the wrong side and a virama in place of the conjunct |
| Khmer, Myanmar, Lao | As Thai for spaces; Khmer and Myanmar also reorder and stack | The same | Wrong |
| Vietnamese | Nothing, in NFC | Marks placed by `mark` where text is decomposed | Right in NFC; decomposed marks misplaced |
| Latin, Cyrillic, Greek | Nothing | Ligatures (`liga`), and `locl` for Serbian, Bulgarian, Romanian, Turkish and others | Right, without either |
| Chinese, Japanese, Korean | Nothing | `locl`, where one font holds several regions' forms; vertical text needs `vert` | Right, if each language has its own font |

Sources:

- **Arabic.** Unicode 17.0, [chapter 9](https://www.unicode.org/versions/Unicode17.0.0/core-spec/chapter-9/): "Most letters in Arabic, Syriac and Mandaic assume different forms depending on their position in a word"; "lam-alef ligatures are considered obligatory" when the font's style supports them; "Hebrew, Samaritan, and Arabic are usually written unvocalized". Features: [OpenType, Arabic](https://learn.microsoft.com/en-us/typography/script-development/arabic).
- **Order.** [UAX #9](https://www.unicode.org/reports/tr9/): lines are reordered by levels after breaking (L1, L2), brackets in right-to-left text are mirrored (L4), and values put into a sentence are kept apart by isolates (FSI, U+2068, and PDI, U+2069).
- **Devanagari.** [Chapter 12](https://www.unicode.org/versions/Unicode17.0.0/core-spec/chapter-12/): text is stored in "phonetic order", which its figure 12-9 shows drawn in another. [OpenType, Devanagari](https://learn.microsoft.com/en-us/typography/script-development/devanagari) gives the syllable steps, among them "Reorder characters".
- **Thai.** [Chapter 16](https://www.unicode.org/versions/Unicode17.0.0/core-spec/chapter-16/): "Thai words are not separated by spaces." [UAX #14](https://www.unicode.org/reports/tr14/) leaves class SA (Thai, Lao, Khmer) to "additional, language-specific context analysis", and [UAX #29](https://www.unicode.org/reports/tr29/) says its words require "dictionary lookup or other mechanisms". A translator can also mark breaks with U+200B, zero width space.
- **Vietnamese.** [Chapter 7](https://www.unicode.org/versions/Unicode17.0.0/core-spec/chapter-7/): NFC "represents the combination of vowel letter and tone mark as a single unit".
- **`locl`.** [OpenType's feature list](https://learn.microsoft.com/en-us/typography/opentype/spec/features_ko): "several letters in the Bulgarian and Serbian alphabets have forms distinct from their Russian counterparts", and "this feature should always be applied", chosen by the text's language. So the shaper must be told the language, not only the script.

Measured gains for scripts that already read right: in Noto Sans, Serbian `б` takes glyph 2092 in place of 457, and 357 of 12 391 English words change by a ligature (234 in Roboto).

### Players

Language of the Steam client, [Steam's survey](https://store.steampowered.com/hwsurvey/Steam-Hardware-Software-Survey-Welcome-to-Steam), November 2026:

| Needs shaping or order | % | Needs neither, or gains by `locl` | % |
|---|---|---|---|
| Thai | 0.85 | English | 39.50 |
| Vietnamese (decomposed text only) | 0.21 | Simplified Chinese | 21.90 |
| Arabic | 0.00 | Russian | 10.22 |
| Hebrew, Persian, Urdu, Hindi and other Indic | not listed | Spanish, both | 5.54 |
| | | Portuguese, both | 4.71 |
| | | Japanese 2.27, Korean 1.30, Traditional Chinese 1.27 | 4.84 |
| | | Bulgarian 0.05, Romanian 0.13, Turkish 1.28, Ukrainian 0.77 | 2.23 |

**The survey cannot measure Arabic.** [Steamworks](https://partner.steamgames.com/doc/store/localization/languages) says "the Steam UI itself is not currently translated into Arabic and players cannot select Arabic as one of the languages to run Steam in"; a game may still ship Arabic depots. Hebrew, Hindi, Persian, Urdu, Bangla, Tamil and Khmer are "Game Support Only": a store page may name them, and the Steamworks APIs do not. Those players are counted under another language, mostly English. Phones and the web are not in the survey, and no source for them was looked for.

## 2. The libraries

A game's text passes four steps: order by direction (bidi), splitting into runs of one script, font and direction, shaping of each run, and line breaking. Of the small libraries only `kb_text_shape.h` does all of it.

| Library, version read | Licence | Language | Does | Unicode data | Threads |
|---|---|---|---|---|---|
| [HarfBuzz](https://github.com/harfbuzz/harfbuzz) 15.2.0 | Old MIT | C++, C api | Shaping, every script OpenType names. No bidi, script runs or breaks | 18.0, its own | Safe, unless built with `HB_NO_MT`, which `HB_TINY` sets |
| [kb_text_shape.h](https://github.com/JimmyLefevre/kb) 2.34a | zlib | C, one header of 1.95 MB | Shaping, bidi, script runs, line, word and grapheme breaks | 18.0, its own | A shape configuration can be shared; a context and a scratchpad are one thread's |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) 3.1.0 | Apache 2.0, with a NOTICE | C | Bidi, script runs, mirroring | 18.0, its own | Claimed safe |
| [FriBidi](https://github.com/fribidi/fribidi) 1.0.18 | **LGPL 2.1** | C | Bidi, Arabic to presentation forms, UTF-32 only | 14.0 in its release's tables | Not looked into |
| [libunibreak](https://github.com/adah1972/libunibreak) 8.0.1 | zlib | C | Line, word and grapheme breaks | 17.0, its own | Not looked into |

Also kept up, not measured: [HarfRust](https://github.com/harfbuzz/harfrust) (MIT, HarfBuzz in Rust), [libraqm](https://github.com/HOST-Oman/libraqm) (MIT, C, joins HarfBuzz to a bidi library, over FreeType), [Skribidi](https://github.com/memononen/Skribidi) (MIT, C, a layout library, no release made), [utf8proc](https://github.com/JuliaStrings/utf8proc) (graphemes and normalization), [libthai](https://github.com/tlwg/libthai) (LGPL, Thai words by dictionary) and [ICU](https://github.com/unicode-org/icu) (all but shaping, C++). HarfRust would add a Rust toolchain to a build that needs only Zig.

FriBidi's LGPL asks that a player can relink the library, which a static `libcog.a` in a closed game, and any phone or web build, makes hard.

### Beside `stb_truetype`

A shaper replaces two calls, the character map and the kerning (`src/gfx/builtin/base/stb_truetype.c:81-96`), and gives glyph indices with offsets. `stb_truetype` still rasterizes them, from the same file in memory. No outlines are asked of the shaper. HarfBuzz reads the font's bytes where they lie; kb parses them into a block of its own.

### HarfBuzz

- **Measured: it links with no C++ library.** Built with `-fno-exceptions -fno-rtti -fno-threadsafe-statics`, the program needs libc and libm alone. It needs libc++'s headers to compile, which Zig ships.
- **Locks.** On Linux and Android it takes `std::mutex`, which lives in libc++, unless `HAVE_PTHREAD` is defined (`src/hb-mutex.hh`). On cog's web target, with no threads, it needs `HB_NO_MT`.
- **WASI.** Measured: whole and `HB_MINI` import `fd_write`, `fd_close`, `fd_seek`, `environ_get`, `environ_sizes_get` and `proc_exit`, which `zig build check-web` refuses. `HB_LEAN` and `HB_TINY` import nothing.
- **`errno`.** `HB_LEAN` and `HB_TINY` do not compile against wasi-libc until `<errno.h>` is included before `harfbuzz.cc`, since they rename `errno`.
- **What `HB_TINY` drops** (`src/hb-config.hh`): locks, Apple's AAT tables, variable fonts, vertical text, the old `kern` table, glyphs past 65 535, and fallback shaping for Arabic, Hebrew and Thai fonts with no layout tables. `HB_CONFIG_OVERRIDE_LAST_H` brings any one back; section 3 has the size of two such sets. cog would need the locks, or a lock of its own, since it lays text out on any thread, and the `kern` table, which `stb_truetype` reads today.

### `kb_text_shape.h`

It fits cog's way of vendoring best: one C header, `KB_TEXT_SHAPE_STATIC`, its own allocator and no C library if asked. Its header states the limits:

- "This library provides NO SECURITY GUARANTEE whatsoever. DO NOT use it on untrusted font files." (lines 4-6). A game's own fonts are trusted; a mod's or a player's are not.
- "Explicit direction control characters are not supported", the isolates included (lines 1565-1574). A value put into a right-to-left sentence is what isolates are for.
- No old Indic fonts (`beng` and not `bng2`), Thai fonts of private code points, or AAT.
- **It gives each run a direction and no level.** Measured: `x لا 123 لا` and `x لا abc لا` come back with the same four directions, though UAX #9 orders them differently. Mixed lines are ambiguous from its output alone, so correct order needs another bidi pass.

### Do they shape alike

Measured, native, word by word against whole HarfBuzz, comparing glyph, advance and offset. Texts: HarfBuzz's own `perf/texts`, and the Universal Declaration of Human Rights from [eric-muller/udhr](https://github.com/eric-muller/udhr). Fonts: Noto, and Vazirmatn, Amiri and Roboto.

| Words | `HB_TINY` differs | kb differs | What kb does |
|---|---|---|---|
| Persian, 9150 | 0 | 6 to 8 by font | A leading ZWNJ, a lone tatweel mark |
| Arabic, 663 | 0 | 9 | All `لإ`: the hamza goes on the wrong letter, seen when drawn |
| Hindi, 10 000 | 0 | 2 | Marks with no letter |
| Hebrew 631, Thai 244, Tamil 697 | 0 | 0 | |
| Bengali, 636 | 0 | 10 | ZWNJ's order |
| Myanmar, 896 | 0 | 102 | Not explained; the one looked at matched when shaped alone |
| Urdu in Nastaliq 624, Khmer 451 | 0 | 32; crashes | Urdu's are mostly words with digits; Khmer below |
| Vietnamese, partly decomposed, 527 | 0 | 47 | Places a mark where HarfBuzz takes one glyph |
| English, 12 391 | 0 | 0 | |

- **kb crashes on Khmer.** `តែយ៉ាងណាក៏ដោយ`, a word of the Declaration, in Noto Sans Khmer reads a NULL anchor in `kbts__ResolveAnchorXy` (`kb_text_shape.h:16454`), in Debug, in ReleaseFast and under AddressSanitizer. OpenType allows that anchor to be NULL. It is not reported upstream.
- On HarfBuzz's own in-house tests, which look for corners, kb agreed on 854 of 1034 and `HB_TINY` on 798; most of both misses are AAT, fallback shaping and old fonts, which `HB_TINY` leaves out on purpose.

## 3. Sizes

Measured with Zig 0.17.1. Each figure is a small program that reads a font and shapes a text, less the same program with no library, whose own allocator and memory functions cog already has. Bytes, raw / `gzip -9n`.

| What is linked | Web, ReleaseSmall | Native, ReleaseFast |
|---|---|---|
| **Shaper and bidi** | | |
| kb: bidi, runs, breaks, shaping | 493 277 / **79 584** | 551 912 / 114 326 |
| `HB_TINY` + SheenBidi | 366 415 / **119 037** | 443 448 / 191 276 |
| the same + locks (native) + old `kern` | 376 925 / **120 815** | 466 840 / 200 422 |
| HarfBuzz whole + SheenBidi | 925 491 / **271 669** | 1 178 416 / 485 164 |
| **Shaper alone** | | |
| kb, no runs or breaks called | 480 562 / 73 120 | 534 392 / 104 320 |
| `HB_TINY` | 289 131 / 99 828 | 363 536 / 169 896 |
| `HB_TINY` + locks (native) + old `kern` | 299 640 / 102 920 | 386 944 / 178 977 |
| the same + Arabic, Hebrew, Thai fallbacks | 339 899 / 117 474 | 443 616 / 202 217 |
| `HB_LEAN` | 536 999 / 162 677 | 763 840 / 319 157 |
| `HB_MINI` | 609 598 / 197 779 | 736 216 / 333 241 |
| HarfBuzz whole | 848 250 / 253 331 | 1 098 520 / 463 599 |
| **Bidi alone** | | |
| SheenBidi, levels and runs | 29 259 / 7 898 | 31 312 / 10 810 |
| SheenBidi, scripts and mirrors too | 77 037 / 18 316 | 80 608 / 22 226 |
| FriBidi, with its Arabic forms | 97 645 / 11 462 | 97 464 / 14 074 |
| **No shaper** (section 5) | | |
| SheenBidi and Arabic's forms, less `stb_truetype` | 31 123 / 8 928 | 32 992 / 11 650 |
| **Breaks** | | |
| libunibreak, lines alone | 90 270 / 10 065 | 91 624 / 11 482 |
| libunibreak, lines, words, graphemes | 132 764 / 24 682 | 133 864 / 27 519 |
| **For scale:** `stb_truetype` | 17 627 / 8 003 | 27 936 / 16 542 |

- kb is mostly tables that compress well: the largest of the small ones raw, the smallest in gzip.
- HarfBuzz has its own script data, so `HB_TINY` with SheenBidi's levels alone would be about 318 KB raw and 108 KB in gzip on the web (estimated by adding).
- cog has turned down 87 KB in gzip before, for WOFF2 (`docs/architecture.md`, Fonts).

**How they were built.** A `build.zig` following cog's own (`build.zig:180`, `:288`, `cogPartLibrary`): C with `-std=c23 -fvisibility=hidden -fobjc-arc`, C++ with `-std=c++17 -fvisibility=hidden -fvisibility-inlines-hidden -fno-exceptions -fno-rtti -fno-threadsafe-statics`, all with `-ffunction-sections -fdata-sections`, stripped, position independent natively, no stack protector on the web, unused sections dropped by the linker. Each library is a static one linked into the program, a reactor on the web.

```sh
zig build --prefix out/native -Dtarget=x86_64-linux-gnu -Doptimize=ReleaseFast
zig build --prefix out/web -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
gzip -9nc out/web/bin/<variant>.wasm | wc -c
```

HarfBuzz takes `-DHB_NO_MT` on the web and `-DHAVE_PTHREAD=1` natively, and its configuration `-DHB_TINY`, `-DHB_LEAN` or `-DHB_MINI`. Sources: HarfBuzz 15.2.0, kb at `bb4b226e`, SheenBidi 3.1.0, FriBidi's 1.0.18 release archive, libunibreak 8.0.1.

## 4. Shaping by the browser

**Not today.**

- The canvas's [`TextMetrics`](https://html.spec.whatwg.org/multipage/canvas.html#textmetrics) has a width, bounding boxes and baselines. The browser shapes the text inside `measureText` and `fillText`, and gives out neither glyphs nor their positions.
- Measuring a string's growing prefixes gives caret places in simple text. It gives no glyphs, no mark offsets and no order in mixed text.
- **Proposed:** `shapeText()`, in [whatwg/html#11000](https://github.com/whatwg/html/pull/11000), an open pull request last touched on 7 December 2026. [Chrome's entry](https://chromestatus.com/feature/5075532483657728) is "Proposed", Firefox "No signal", Safari "Neutral" with [a sketch of its own](https://github.com/WebKit/explainers/pull/137).
- Even that gives no glyph numbers. Its [`GlyphRun`](https://github.com/fserb/canvas2D/blob/master/spec/enhanced-textmetrics.md) has a text range, `x`, `y`, `width` and a way to draw itself. cog could place clusters by it, but would then have to take their pixels from the canvas and key its atlas by cluster and font, not by glyph index.
- The browser would shape with its own copy of the font, given to it by `FontFace`, whose loading is asynchronous, and layout in cog is synchronous. Native targets would still need a shaper, so the web's layout could differ from theirs.

**What the browser can give:** `Intl.Segmenter` splits text into words and graphemes in Chrome 87, Safari 14.1 and Firefox 125 and later ([MDN's data](https://github.com/mdn/browser-compat-data/blob/main/javascript/builtins/Intl/Segmenter.json)). It may serve Thai's line breaks on the web with nothing linked; its results for Thai were not tried.

## 5. Arabic by presentation forms, with bidi and no shaper

Unicode has code points for the isolated, final, initial and medial forms, U+FB50 to U+FDFF and U+FE70 to U+FEFF. A prototype chose them by joining rules, with a table of 76 letters made from `UnicodeData.txt` 17.0 and the lam-alef ligatures, over SheenBidi's levels, and drew them through `stb_truetype`.

**Cost:** 31 KB raw and 9 KB in gzip on the web, of which SheenBidi is 29 and 8.

**What it gets right:** unvocalised Arabic and Persian, in a font with the forms, reads right.

**What it gets wrong:**

- **Many fonts lack the code points.** Of 9150 Persian words, these cannot be drawn:

  | Font | Words lacking a form |
  |---|---|
  | Noto Naskh Arabic, Noto Sans Arabic, Amiri | 0 |
  | Vazirmatn | 1 |
  | IBM Plex Sans Arabic | 1103 |
  | Tajawal | 2644, of the 3867 whose letters it has |
  | Almarai | 5679 |
  | Cairo | 5998 |
  | Rubik | 9130 |
  | Noto Nastaliq Urdu | 9148 |

- **Vowel marks** sit at the font's default place, not attached to their letter.
- **The font's own ligatures, joins and kerning are lost.** Widths differ from HarfBuzz's in 743 of the words in Noto Naskh, 3015 in Noto Sans Arabic, 4203 in Vazirmatn and 5964 in Amiri, whose `الله` and `محمد` lose their shapes.
- **It is a dead end by Unicode's own word.** Chapter 9: the forms are there "for compatibility with preexisting standards and legacy implementations", and "it is not expected that every Arabic font will contain all of these forms".
- It gives nothing to Thai, Indic scripts, `locl` or ligatures, though its bidi half serves Hebrew in full.
- A font cut down for shipping must keep the forms' code points, which are not in the game's texts.

## 6. What in cog takes a glyph for a code point, or left to right, for granted

### Already right

| Where | Why |
|---|---|
| `src/gfx/builtin/base/font.c:36-45`, `:310-333` | A glyph is kept by font and glyph index, not by character |
| `font.c:362-367` | `cog_gfx_font_glyph` takes a glyph index |
| `src/gfx/builtin/base/stb_truetype.c:24` | A face is only read once made, by any number of threads |
| `src/scene/builtin/text.c` | Its mesh is made from each glyph's sprite and rectangle, whatever their order |
| `src/ui/builtin/layout.c:1043-1187` | Measures a text by its width and lines, with no direction |

### gfx, the api and characters

| `include/cog/plugins/gfx.h` | What it assumes |
|---|---|
| 857 | `cog_gfx_next_codepoint`: text is read a code point at a time |
| 878-906 | `cog_gfx_next_character`: a character is a code point and marks of eleven ranges. Hebrew points, Arabic vowel marks and Thai and Indic signs are not among them, nor joiners and emoji sequences |
| alignment | Left, center and right only; no start or end that follows the text's direction |
| the style | No language and no direction, which `locl` and a paragraph's order need |

### gfx, layout: `src/gfx/builtin/base/text.c`

| Line | What it assumes |
|---|---|
| 1-12, 540-613 | One pass, character by character, the pen moving right |
| 81-86, 223-262 | A character is one first code point |
| 568-570 | One code point gives one glyph, from a font chosen for it alone |
| 572 | Kerning is between two neighbouring characters |
| 580-588 | A mark goes after its letter by its own advance; no offset from the font |
| 590-603 | A word that does not fit is laid out again from its start, and a broken one goes on from a character. A joined script's forms change with what is beside them |
| 521, 589 | `letter_spacing` after every character, which would pull joined Arabic letters apart |
| 552 | Controls under U+0020 place nothing, but the joiners, U+200E, U+200F and the isolates are looked up as glyphs |
| 186-194, 557 | Lines break at U+0020 and beside wide characters: never in Thai, Lao or Khmer, nor at U+200B |
| 463-477, 518-520 | A line is moved whole by its alignment, and nothing in it is reordered |
| 549 | A mask stands for each character |
| 818-821 | A composition is inserted by byte offset; its text would be shaped with what is around it |
| 863-871 | Room for as many glyphs as bytes. A shaper can give more: some fonts split a letter from its dots |
| 1109-1122 | Measuring lays out twice by the same path, so it follows whatever layout does |

### gfx, carets: the same file

| Line | What it assumes |
|---|---|
| 480 | One caret place for each character, at its pen, its left edge |
| 1156-1170 | Offsets grow along the places, for a binary search |
| 1197-1204 | `text_get_caret`: one x for each offset. Where directions meet there are two |
| 1206-1219 | `text_get_offset_at`: the nearest x is the nearest place |
| 1221-1229 | `text_get_line`: the line's first and last offsets are its two ends on screen |

### gfx, fonts: `src/gfx/builtin/base/font.c`

| Line | What it assumes |
|---|---|
| 382-405 | A fallback is chosen for each code point, so a letter and its mark may come from two fonts, and a word from several |
| 407-431 | A character gives its glyph and advance; there is no offset |
| 433-447 | Kerning is a pair's |
| 449-462 | `font_preload` walks code points, so it misses every glyph only shaping reaches: Arabic's forms, conjuncts, ligatures |

**Markers** (`docs/architecture.md`, Markup): an icon counts as a Latin letter, which is a strong left-to-right character in bidi; a picture is usually U+FFFC, which is neutral. A `\l{}` run changes the font alone, not the language, and a run's edge would cut a word's shaping.

**Fonts cut down for shipping** (`docs/architecture.md:744-753`): the advice drops `GSUB`, "until localization brings shaping", and keeps `kern` alone. Shaping needs `GSUB`, `GDEF` and GPOS's `mark` and `mkmk`, so every font a game cut by that advice must be cut again.

### ui: `src/ui/builtin/`

| Where | What it assumes |
|---|---|
| `field.c:92-124` | Moves and deletions go by gfx's character |
| `field.c:130-186` | Words are runs of letters or single ideographs: a Thai phrase is one word |
| `field.c:418-424` | `max_length` counts those characters |
| `field.c:549-569` | The left arrow goes to the character before, and Home and End to the line's first and last offsets |
| `field.c:638-644` | Left and right leave a selection at its first and last offset |
| `field.c:583-606` | Up and down keep a column by the caret's one x |
| `field.c:861-892` | A point left of the caret is before it; so for drags, `937-959` |
| `field.c:1041-1077` | A selection is one rectangle a line, from its first x to its last: of negative width in Hebrew, and wrong in a mixed line, where it is several. The same for a composition, `1168-1183` |
| `field.c:1149-1166` | A long line starts at the left and slides left |
| `field.c:1214-1222`, `1249-1257` | The caret is drawn rightwards from its x |
| `layout.c:131-133` | A row starts at the left; nothing mirrors a screen |
| `layout.c:1195-1217` | A text is placed by left, center or right |
| `focus.c:45`, `126`, `387`, `521-522` | Left is backwards, in sliders and scrolling |

## 7. The Go engine

It shaped with [go-text/typesetting](https://github.com/go-text/typesetting) 0.3.5, a port of HarfBuzz 12.3.0 with bidi, line breaks and graphemes, chosen in `plugins/canvas/docs/research/glyphs.md`.

**How** (`plugins/canvas/font/shaper.go`):

1. A paragraph ends at each mandatory break. Its direction is that of its first strong character (`layOutContent`, 476).
2. It is split into runs by direction, script, font and language. The language picks a font set and `locl` forms (494-513, 889).
3. Each run is shaped once, at an em of 1024 units, to keep rounding out (161-164).
4. Lines are chosen over the shaped clusters and cut from them, with no second shaping (`breakLines` 598, `cutLineRuns` 759). A word too long is broken between graphemes.
5. Each line's runs are put in visual order, its trailing spaces at the paragraph's end (`placeLine`, 696).
6. A ligature's width is shared evenly among its graphemes, for carets inside it (`placeClusters`, 808).
7. Alignment is start, center or end, by the paragraph's direction (858). An icon is shaped as U+FFFC.

**Its api** (`plugins/canvas/textlayout.go`): a cluster under a point, a cluster's position, `SelectionRects`, which gives several rectangles for a mixed line, and `IsLineRightToLeft`. Its fields turned the arrows round by the line's direction (`goesForward`, `libs/ui/editedtext.go:208`), and did not step visually inside a mixed line. No mirroring of rows or screens was found.

**What held up**

- Glyphs kept by glyph index: cog has that already.
- Shape once, break, then reorder.
- An api of clusters and rectangles in place of one x: nothing above gfx knew about bidi.
- A language on the text and its spans.

**What did not come free,** by the issues that fixed it and `plugins/canvas/docs/design.md`:

- The library's own line breaker was replaced, to measure narrowest widths and long words (#991, #1001, #1080).
- Trailing spaces (#1004, #1042), and presses past the end of a mixed line and words the library's iterator skipped (#1055), took fixes of their own.
- A shaper was not safe for two threads, so there was one for each job, and shaping cost enough that layouts were cached.
- Whole fonts for four CJK languages kept about 60 MB in memory.

## 8. Trade-offs, and what was not verified

| Route | Web, gzip | Gives | Lacks |
|---|---|---|---|
| Nothing | 0 | Latin, Cyrillic, CJK, Vietnamese in NFC | The rest |
| Bidi alone | 8 KB | Hebrew | Arabic, Thai, Indic |
| Bidi and presentation forms | 9 KB | Hebrew, plain Arabic and Persian in some fonts | Marks, most fonts' design, Thai, Indic |
| kb | 80 KB | Nearly all, in C, with breaks | Isolates, bidi levels, safety with untrusted fonts; it crashed on Khmer |
| `HB_TINY` + SheenBidi | 119 KB | Every script tried, as whole HarfBuzz | Line breaks for Thai; C++ in the build |

**Recommended,** for the owner to weigh: `HB_TINY` with its locks and `kern` table back, and SheenBidi, for its results were the only ones with no difference; and to change the caret and selection calls first, since that api is needed by any of the last four routes. A shaper that a game registers by name, as decoders are, would leave the cost to games that need it; whether the layout can be divided so was not studied.

Not measured or verified:

- **Speed and memory** of any library.
- Sizes inside a real cog game, with link-time optimization or `wasm-opt`, and on targets other than x86_64 Linux and the web.
- HarfRust, ICU, Skribidi, libraqm and libthai, and the systems' own shapers (CoreText, DirectWrite, Android's).
- The size of a Thai dictionary, and `Intl.Segmenter`'s Thai words.
- The cause of kb's differences in Myanmar.
- That a reader of each language finds the shaping right. "Reads right" here is my own look at drawn words against whole HarfBuzz's, not a native reader's.
- Players on phones and the web, and how many Steam players read Arabic, Hebrew, Persian or Hindi.
