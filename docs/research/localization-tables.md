# Formats of strings, plural rules, number styles, language matching, and what each adds to a build

Research for [#2055](https://github.com/dvoyni/cog/issues/2055), under the map [#2054](https://github.com/dvoyni/cog/issues/2054). It gives facts and trade-offs, and decides nothing; a line marked *Suggestion* is only that.

Data is Unicode CLDR 49.1, released 2026-12-23. "Games' languages" are 34 locales: ar, bg, cs, da, de, el, en, es, es-419, fi, fr, he, hi, hu, id, it, ja, ko, ms, nb, nl, pl, pt, pt-PT, ro, ru, sk, sv, th, tr, uk, vi, zh, zh-Hant. Sizes are measured as [How it was measured](#how-it-was-measured) says: what a part adds, raw and gzip, in bytes, where KB is 1000. Where only the web's are given, they are `raw / gzip`.

## Summary

1. **None of the small parts is a reason to leave it out.** On the web, a lookup in a packed table, `{name}` values, whole-number plurals for 32 languages and a language match add **3.5 KB, 1.8 KB in gzip**, together. That is 0.6 % of `examples/minimal`'s 298 KB in gzip.
2. **ICU is a reason.** One call to ICU4C's `u_formatMessage` with plurals adds **1.85 MB, 654 KB in gzip**, of code, and 3.2 MB, 1.19 MB in gzip, with the smallest data for the games' languages found to work: four times the example's whole program.
3. **Plural rules are tiny, and their languages few.** Every language's cardinals are 2.3 to 3.9 KB on the web, the games' 0.8 to 1.4. Whole numbers need less than decimals do. The games' languages have 1, 2, 3, 4 or 6 forms.
4. **The rules do change.** In the six years from CLDR 38 to 49.1, 12 languages had a cardinal rule changed, Spanish, Italian, Portuguese, Hebrew, Romanian and Vietnamese among them. A string that lacks the form a rule asks for must fall back to `other`.
5. **No text format costs much to read:** 0.3 KB for `key=value` lines, 0.5 for CSV, 0.9 for JSON or PO, 1.2 for XLIFF. The choice is about translators' tools. PO, XLIFF, CSV and JSON are read and written by all five services checked; Fluent by two of them.
6. **PO's plural forms are numbered by an expression in the file's header, not by CLDR's names,** and real files disagree on it. Reading them right takes an evaluator, 1.3 KB more.
7. **Matching the player's language by CLDR's whole method takes 135 KB, 51 in gzip. About 60 lines, 1.5 KB, 0.8 in gzip, give the same answer** for 526 of 670 tags against 30 shipped languages. For 143 of the rest CLDR sends the player to another language, English for most, where the short one gives none, and one differs outright.
8. **CLDR's matching does not give a `zh-TW` player a game's `zh-Hans`** where the game has no `zh-Hant`: it gives the default language. It does give `pt-PT` the game's `pt-BR`. cog has to choose both on purpose.
9. **Numbers:** 7 styles of separators cover the games' languages, 1.3 KB, 0.6 in gzip, with the code. All of them use the digits 0 to 9 by CLDR's defaults, Arabic included since CLDR 46, though Arabic in Egypt, Saudi Arabia and 19 other places does not.
10. **C libraries are few.** Only ci18n does the whole job in C under a free licence, at 4 to 12 KB on the web; it is ten months old. GNU's libintl is LGPL. SDL only reports the player's languages.

## 1. The formats

| | PO | XLIFF | CSV | JSON | Fluent | ICU MessageFormat |
|---|---|---|---|---|---|---|
| What it is | A file of entries, one per string | XML for exchange between tools | A table | A container; no meaning of its own | A file of messages with a small language in them | A syntax inside one string, not a file |
| Languages in a file | One, with the source beside it | One pair | As many as columns | One, usually | One | |
| Plural forms | `msgstr[0]`, `[1]`..., numbered by the header's `Plural-Forms`, a C expression in `n` ([gettext](https://github.com/autotools-mirror/gettext/blob/e8b356c/gettext-tools/doc/gettext.texi)) | None of its own in 1.2, where [a guide for PO](https://docs.oasis-open.org/xliff/v1.2/xliff-profile-po/xliff-profile-po-1.2-cd02.html) and Apple each add theirs. [XLIFF 2.2's module](https://docs.oasis-open.org/xliff/xliff-core/v2.2/xliff-extended-v2.2-part2.html), `pgs:switch` and `pgs:case`, takes CLDR's names and exact numbers | None. Godot adds a `?plural` column and rows below ([docs](https://github.com/godotengine/godot-docs/blob/a272665/tutorials/i18n/localization_using_spreadsheets.rst)) | By convention: i18next's v4 puts CLDR's names after a key | `[one]`, `*[other]`, in a selector, with CLDR's names, exact numbers and ordinals ([guide](https://github.com/projectfluent/fluent/blob/3dbb402/guide/selectors.md)) | `{n, plural, =0 {…} one {…} other {…}}`, `selectordinal`, and `offset` ([ICU's guide](https://unicode-org.github.io/icu/userguide/format_parse/messages/)) |
| Values | The program's own; in C `%2$d` reorders | Kept as inline `<ph>`, which may be reordered | The program's own | The program's own | Named, `{ $name }` | Named or numbered, `{name}` |
| Choice by gender and the like | No | 2.2's module | No | No | Any selector | `select` |
| For the translator | `#.` comments from the program, `#:` where it is used, `msgctxt` to part two equal strings | `<note>` | A column, by convention | None in plain JSON; a `description` in ARB and FormatJS | `#` above a message | None: the file around it has them |
| State | "Fuzzy", so an outdated string is not shown | `state` | None | None | None | |

- **MessageFormat 2** is Unicode's successor to ICU's syntax, [stable since CLDR 47](https://cldr.unicode.org/downloads/cldr-47), in 2025. That release's notes call ICU's own implementations a technical preview. No C one was found.
- **XLIFF 2.2** is a Committee Specification of March 2025, not yet an OASIS Standard. Weblate added XLIFF 2.0 in 5.15 and still marks it as in development.
- **PO's numbers are not CLDR's names.** gettext's own table gives Russian 3 forms ([plural-table.c](https://github.com/autotools-mirror/gettext/blob/e8b356c/gettext-tools/src/plural-table.c)). SuperTux's [`ru.po`](https://github.com/SuperTux/supertux/blob/master/data/locale/ru.po), kept in Transifex, declares 4, CLDR's `other` being the fourth. A reader that ignores the header picks a wrong form or none. gettext's table also gives Vietnamese 1 form, where CLDR 49 gives 2.
- **gettext chooses by an unsigned whole number** (`ngettext`), so it has no form for 1.5.
- **English as the key,** PO's habit, breaks each translation when the English is reworded, and needs `msgctxt` where one English word has two meanings. Keys such as `shop.buy` work in PO too; Weblate calls that monolingual PO.

### What services read and write

| Service | PO | XLIFF | CSV | JSON | Fluent | ICU's syntax |
|---|---|---|---|---|---|---|
| [Weblate](https://github.com/WeblateOrg/weblate/tree/b83254c/docs/formats) | Plurals, notes, context | Plurals, notes, context | Plurals, notes, context | Plain: none of them. i18next, ARB: plurals | Notes; no plurals | Not looked at |
| [Phrase](https://api.phrase.com/v2/formats) | Yes | 1.2 and 2 | Yes | 9 or more kinds | Yes | Not looked at |
| [Crowdin](https://github.com/crowdin/crowdin-api-client-js/blob/master/src/sourceFiles/index.ts) | Yes | 1.2 and 2 | Yes | Plain, i18next, ARB | Not among its API's file types | [Yes, forms filled in for the translator](https://support.crowdin.com/icu-message-syntax/) |
| [Lokalise](https://docs.lokalise.com/en/collections/2909229-supported-file-formats) | Yes | 1.2; 2.x for documents | Yes | 3 kinds, ARB | Not listed | [In XLIFF, `=0` lost at import](https://docs.lokalise.com/en/articles/1400816-xliff-in-web-and-mobile-projects-xlf-xliff) |
| [Transifex](https://help.transifex.com/en/collections/3519116-file-formats) | Plurals, notes, context | Plurals, notes, context, limits | Yes | Structured, and with ICU plurals | Not listed | In JSON |

Weblate's plurals are from the tables its documentation generates from its code. For Phrase, Crowdin and Lokalise a "yes" is that the format is on their list: how each treats plurals inside it was not checked but where the table says so.

### What reading each costs

The same 487 strings in each format, SuperTux's first plain Russian ones, with short keys made from the English; 19.1 KB of text, 5.6 in gzip. The reader is one written for this ticket, for the web; each gave all 487 back unchanged. "Time" is one run on the desktop, reading and sorting.

| Format | File | In gzip | Reader, web | Reader, Linux | Time |
|---|---|---|---|---|---|
| Packed: sorted hashes, offsets, texts | 23.5 KB | 9.3 KB | 217 / 116 | 240 / 177 | None: searched in place |
| `key=value` lines | 25.6 | 8.9 | 271 / 132 | 314 / 207 | 0.07 ms |
| CSV, one language | 25.7 | 8.9 | 467 / 235 | 555 / 399 | 0.07 |
| Fluent, plain messages | 26.7 | 8.9 | Not written | | |
| JSON, flat | 29.0 | 9.1 | 910 / 399 | 1310 / 853 | 0.07 |
| `.mo`, keyed | 33.4 | 12.4 | 173 / 96 | 280 / 177 | None: searched in place |
| PO, keyed | 34.5 | 9.4 | 925 / 463 | 1170 / 825 | 0.10 |
| PO, English as the key | 37.4 | 10.6 | the same | | |
| XLIFF 2, with the English | 68.8 | 13.9 | 1196 / 566 | 1509 / 918 | 0.10 |

- A text format also needs a table to look keys up in: 312 / 138 on the web, a sorted array.
- PO's row leaves out the header's plural expression. musl's evaluator of it, `pleval.c`, MIT, is 1257 / 550 on the web.
- The packed file keeps no keys, so a missing string can only show the key the caller passed, and a clash of two hashes must be refused where the file is made.
- A CSV of 12 languages holds all 12, so a game loads what it does not show, or a build step splits it.
- Values: `{name}` replaced by a text or a number is 456 / 217. ICU's `plural`, `selectordinal`, `select`, `offset`, `#` and quoting, written by hand as a subset, are 1933 / 883, without the plural rules.
- Fluent's and MessageFormat 2's readers were not written, so they have no size here. Both have functions, scoping and errors beyond ICU's subset, so they are larger.

*Suggestion:* the format translators use and the file the game ships need not be one. A build step, as `cogtool`'s data pack is, could take the first and write the second, and check keys, values and forms, at no cost to the game.

## 2. Plural rules

CLDR names six forms, `zero`, `one`, `two`, `few`, `many`, `other`, and gives each language a rule for those it has ([the standard](https://github.com/unicode-org/cldr/blob/release-49-1/docs/ldml/tr35-numbers.md#Language_Plural_Rules), [the rules as a chart](https://www.unicode.org/cldr/charts/49/supplemental/language_plural_rules.html)). The name is not the number: French `one` covers 0 and 1, and Russian `one` covers 21.

| | Locales | Different sets of rules | For whole numbers alone |
|---|---|---|---|
| Cardinals | 225 | 39 | 31 |
| Ordinals | 109 | 28 | 28 |
| Cardinals, the games' 32 | 32 | 14 | 11 |

The games' languages, for whole numbers:

| Forms | Languages |
|---|---|
| 1 | id, ja, ko, ms, th, zh |
| 2: one, other | bg, da, de, el, en, fi, hi, hu, nb, nl, sv, tr, vi |
| 3: one, few, other | cs, ro, sk |
| 3: one, many, other | es, fr, it, pt, pt-PT |
| 3: one, two, other | he |
| 4: one, few, many, other | pl, ru, uk |
| 6: all | ar |

- **`many` in es, fr, it and pt** is chosen only by a whole multiple of 1 000 000, "un million **de** …", so most games never meet it.
- **`other` in ru, uk and pl** is chosen only by decimals, so a string for whole numbers may lack it, and a fallback to `other` finds nothing there. Czech and Slovak have a fourth form, `many`, for decimals alone.
- **Decimals** need the digits as written, since 1 and 1.0 differ in English: "1 star", "1.0 stars". So a rule takes the text's count of decimals, not only a `double`.
- **Ordinals:** 20 of the 32 have one form. bg, en, es, fr, hi, hu, it, ms, ro, sv, uk and vi have more, English 4.
- **`=0` and `=1`:** the standard asks message apis to offer exact 0 and 1 beside the forms, for "None" and "a friend", since `one` is not always 1.

### Sizes

Generated from CLDR's own files, as C, both as `if`s, "code", and as bytes with a small reader, "table". Each includes the languages' names and the search for one, `pt-PT` falling to `pt`. All were run on every sample CLDR gives, 6204 cardinals and 1240 ordinals, with no wrong answer.

| | Web, code | Web, table | Linux, code | Linux, table |
|---|---|---|---|---|
| Cardinals, all, with decimals | 3901 / 1934 | 2735 / 1629 | 7070 / 3701 | 2952 / 1985 |
| Cardinals, all, whole numbers | 2651 / 1469 | 2303 / 1426 | 4462 / 2632 | 2520 / 1774 |
| Cardinals, games', with decimals | 1179 / 645 | 1403 / 759 | 2468 / 1573 | 1622 / 1050 |
| Cardinals, games', whole numbers | 843 / 489 | 1255 / 696 | 1844 / 1264 | 1472 / 988 |
| Ordinals, all | 2387 / 1238 | 1735 / 1067 | 4434 / 2308 | 1954 / 1370 |
| Ordinals, games' | 898 / 475 | 1171 / 658 | 2039 / 1274 | 1390 / 956 |
| Cardinals and ordinals, all, with decimals | | 3777 / 2208 | | 3994 / 2575 |

- The bare data of all cardinals is 1044 bytes of rules and 652 of names; the games' are 336 and 81.
- As a table, every language costs 1.3 KB more than the games' 32, 0.9 in gzip.
- A third way needs no table in the game: the strings' file carries its own language's rule, some tens of bytes, as PO's header does. The build step writes it, and a language added later needs no new cog.

### How often they change

CLDR is released about twice a year. Compared from the JSON of 38, December 2020, to 49.1, every change came in an October release:

| Release | Cardinals changed | Ordinals changed |
|---|---|---|
| 40, October 2021 | es, it, pt, pt-PT gain `many` | |
| 42, October 2022 | ca gains `many`; he loses it; mt gains `two`; is, ro and mo corrected | |
| 46, October 2024 | scn | |
| 48, October 2025 | | scn |
| 49, October 2026 | gl gains `many`; **vi gains `one`**; fr only written otherwise | af, bg, es |

French had `many` before 40. New languages came in 40, 42, 44, 46, 48 and 49. So about every second year a language games ship in gains or loses a form. A table translated earlier then lacks one, and it is the lookup's fallback to `other` that keeps it readable.

CLDR's data is under the [Unicode License V3](https://github.com/unicode-org/cldr/blob/release-49-1/LICENSE), free for any use with its notice shipped along, so cog's `NOTICES.txt` gains an entry.

## 3. Numbers

What a language needs, from CLDR's `numbers.json`: its digits, the mark for decimals, the mark between groups, how the groups are cut, the fewest digits before grouping starts, and the minus sign.

| Style | Languages |
|---|---|
| `1,234,567.8` | ar, en, es-419, he, ja, ko, ms, th, zh, zh-Hant |
| `1.234.567,8` | da, de, el, id, nl, pt, ro, tr, vi |
| `1.234.567,8`, but `1234` | es, it |
| `1 234 567,8`, a no-break space | cs, fi, nb, ru, sk, sv, uk |
| `1 234 567,8`, but `1234` | bg, hu, pl, pt-PT |
| `1 234 567,8`, a narrow no-break space, U+202F | fr |
| `12,34,567.8` | hi |

- fi, nb and sv write minus as U+2212, `−`; ar and he put a left-to-right mark, U+200E, before `-`. Both the spaces and these marks have to be in the game's cut-down font, or be skipped: a fact for whoever cuts one.
- **Digits:** by default every one of the 34 uses 0 to 9. Among all 657 locales 10 other systems are defaults. CLDR 46 changed plain `ar` from `٠١٢` to `012`, while `ar-EG`, `ar-SA` and 19 more regions keep `٠١٢`.
- Regions differ from their language in 121 locales: `de-CH` and `de-AT`, `es-MX`, `fr-CA`, `en-IN`, `pt-PT`.
- Percent differs too: `50%`, `50 %` with a no-break space, and Turkish `%50`. Eight patterns in all.
- Since 2020 the styles of es-419, hu, it and ar changed, once or twice each.

| | Web | Linux |
|---|---|---|
| The games' 34 | 1257 / 605 | 2034 / 1341 |
| All 657 | 3060 / 1514 | 3890 / 2384 |

Both write a `double` with a given count of decimals, with separators, minus and digits, and were checked against a second implementation on 2628 numbers. Without percent, currencies, "1.2K" or dates, which are far more data: Unreal ships 1.8 to 15.3 MB for all of ICU's (below).

## 4. Matching languages

### What CLDR does

[The method](https://github.com/unicode-org/cldr/blob/release-49-1/docs/ldml/tr35.md#LanguageMatching) takes the player's languages in order and the game's:

1. Each tag is filled up from the likely subtags, 7868 entries: `zh-TW` to `zh-Hant-TW`, `zh` to `zh-Hans-CN`, `pt` to `pt-Latn-BR`.
2. The distance is summed over region, script and language from an ordered table of 381 rows. Another region is 4 or 5, another script 50, another language 80, with exceptions: `ca` to `es` 20, `be` to `ru` 20, `gsw` to `de` 4.
3. The nearest wins if it is under a limit, which the standard leaves open. ICU's is the default script distance, 50 ([localematcher.cpp](https://github.com/unicode-org/icu/blob/release-79.1/icu4c/source/common/localematcher.cpp)). Otherwise the game's default.

| Player | Game has | CLDR with ICU's limit |
|---|---|---|
| zh-TW, zh-HK | zh-Hans, zh-Hant | zh-Hant |
| zh-SG | zh-Hans, zh-Hant | zh-Hans |
| **zh-TW** | **zh-Hans, en** | **None, so the default**: distance 54 |
| pt-PT | pt-BR | pt-BR |
| pt-AO | pt-BR, pt-PT | pt-PT |
| es-MX, es-US | es, es-419 | es-419 |
| en-AU, en-IN | en-US, en-GB | en-GB |
| no, nn | nb | nb |
| be, kk | ru, en | ru |
| uk | ru, en | None: CLDR has that row commented out |
| ca, eu, gl | es, en | es |
| sk | cs, en | cs |
| sr-Latn-RS | sr | sr, though in Cyrillic |

### The least that gives the right answer

This was compared with the whole method over 670 tags, CLDR's own list and a few the systems give, against 30 shipped languages (the games' but `he`, `hi`, `ms` and `sk`, `nb` as `no`):

1. Split the tag into language, script and region. Old names are renamed: `iw` to `he`, `in` to `id`, `tl` to `fil`; `nb` and `nn` are taken as `no`, `yue` as `zh-Hant`.
2. Only Chinese and Serbian compare scripts. Without one, `zh` in TW, HK and MO is `Hant`, else `Hans`; `sr` in ME is `Latn`, else `Cyrl`.
3. Among the game's tags of that language and script, the same region wins; then one on the same side, for `es` and `pt` the Americas or not, for `en` the United States and its territories or not; then any.
4. Otherwise none, and the game's default.

It differed from CLDR in two respects:

- `zh-US`, which CLDR 49 fills up as `Hant` and this as `Hans`. CLDR does so for 11 more regions, such as AU, GB, TH and VN, which were not among the 670.
- **Related languages:** for 143 tags CLDR gives another language where this gives none. Most of them give `en`, the usual default anyway. The rest are 34 languages: be, kk, uz, az, hy, ky, mn, tg, tk and tt to ru; ca, eu, gl and qu to es; sk to cs; ms, jv and su to id; lb, gsw and rm to de; br, oc and four African ones to fr; fy to nl; fo to da; ku to tr; ckb to ar; scn to it; bo and za to zh-Hans. A short list of pairs would hold them.

| | Web | Linux |
|---|---|---|
| The least | 1530 / 782 | 2049 / 1325 |
| CLDR's whole method, its data as text | 134 973 / 51 194 | 135 825 / 51 937 |

The least one was run as C too, and gave what its model did for 664 tags, as the whole one did. ICU's packed data for the same, `langInfo.res`, is 73.6 KB, code apart.

### What cog gives today

- `locale_api->get_language` gives the first language alone, while CLDR's method, [SDL's `SDL_GetPreferredLocales`](https://github.com/libsdl-org/SDL/blob/release-3.4.22/include/SDL3/SDL_locale.h) and the browser's `navigator.languages` have the player's list. A Catalan who also reads French gets a game's French only by the list.
- `cog_locale_make_tag` cuts a tag at `.` or `@`, so Linux's `sr_RS@latin` becomes `sr-RS`, and matches Cyrillic.
- Steam's plugin gives `zh-Hans`, `zh-Hant`, `es-419`, `pt-BR` and `no`, and the systems' forms are `zh-TW` or `zh-Hant-TW`, so both forms arrive at the match.

## 5. What engines do

| | Unity, Localization 1.5 | Godot 4.8 | Unreal | SDL 3 |
|---|---|---|---|---|
| Authored in | String tables in the editor; [CSV](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/CSV.html), Google Sheets, [XLIFF 1.2 and 2.0](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/XLIFF.html) in and out | [CSV](https://github.com/godotengine/godot-docs/blob/a272665/tutorials/i18n/localization_using_spreadsheets.rst), a column a language, or [PO and `.mo`](https://github.com/godotengine/godot-docs/blob/a272665/tutorials/i18n/localization_using_gettext.rst) | In the source and assets, gathered; [PO out and in](https://dev.epicgames.com/documentation/en-us/unreal-engine/localization-tools-in-unreal-engine); string tables from CSV | Nothing: [it reports the player's languages](https://github.com/libsdl-org/SDL/blob/release-3.4.22/include/SDL3/SDL_locale.h), and an event when they change |
| Shipped as | Assets, loaded through Addressables, one a language | A resource a language, compressed where it has no plurals or contexts | A binary `.locres` a language | |
| Key | A name, and a number that survives renaming | The key, or the English, and a context | Namespace and key, checked against the source text, so a stale translation is noticed | |
| Call | A `LocalizedString`, or `GetLocalizedString` | `tr(key, context)`, `tr_n(one, many, n, context)`; labels by themselves | `LOCTEXT(key, source)`, `FText::Format` | |
| Values | Named or numbered, [Smart Strings](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/Smart/SmartStrings.html) | The script's own formatting | [`{name}` or `{0}`](https://dev.epicgames.com/documentation/en-us/unreal-engine/text-localization-in-unreal-engine) | |
| Plurals | [`{0:plural:an apple\|{} apples}`](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/Smart/Plural-Formatter.html), CLDR's rules, forms by position | gettext's expressions: a table of its own by language, or the file's | `{n}\|plural(one=…,other=…)`, CLDR's names, and ordinals; also gender and Korean particles | |
| Missing string | [The language's fallbacks in turn](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/Locale.html), then a text the project sets | [The fallback language's, `en` by default, then the key](https://github.com/godotengine/godot/blob/4.8-stable/core/string/translation_domain.cpp) | Not found in its docs | |
| Changed while running | Each `LocalizedString` raises `StringChanged` | [`NOTIFICATION_TRANSLATION_CHANGED`](https://github.com/godotengine/godot/blob/4.8-stable/doc/classes/Node.xml) to every node; labels follow by themselves, the rest is the game's | Each `FText` remembers how it was made and is built again | |
| Closest language | The system's, else, its docs say, ["a suitable fallback locale"](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/LocaleSelector.html) | [A score](https://github.com/godotengine/godot/blob/4.8-stable/core/string/translation_server.cpp): the same language 5, and 1 more or less for each of script and region; TW, HK and MO taken as `Hant` | [From most to least exact](https://dev.epicgames.com/documentation/en-us/unreal-engine/localization-overview-for-unreal-engine): `zh-Hans-CN`, `zh-CN`, `zh-Hans`, `zh`; Latin America to `es-419` by a list in a config file | |
| Numbers | .NET's | Digits for some languages, no grouping | ICU's: `FText::AsNumber` | |

- **Unreal's price:** ICU's data ships with a game, by its docs 1.77 MB for English, 2.38 for five European languages, 5.99 with Chinese, Japanese and Korean, 15.3 for all.
- **Godot added plurals and contexts to CSV only in 4.6,** and warns that Excel saves CSV in the wrong encoding.
- **A score such as Godot's gives `zh-TW` a game's `zh-Hans`** where nothing nearer is there, the opposite of CLDR.
- **Testing:** Unity and Godot both can swap the texts for accented, longer ones, "[Ŝţåŕţ]", to find untranslated strings and labels too small, before any translation exists.
- **How a changed language reaches the screen** is where they differ most: an event a string, a message to everyone, or a text that remembers its key and values. A plain C call that returns text has none of them, and the game asks again.

## 6. C libraries

| | Licence | What it does | Web | Linux |
|---|---|---|---|---|
| [ci18n](https://github.com/ilyabrin/ci18n) 2.18, one C99 header | MIT | `key=value` and `.mo` files, named values, cardinals and ordinals for 71 languages, number styles, language fallback | Load and look up: 4357 / 2010. With plurals, values, numbers and the match: 11 801 / 5218. Its minimal build with plurals: 6934 / 3018 | 5028 / 3540, 21 495 / 12 355 and 7804 / 5132 |
| [GNU gettext's libintl](https://www.gnu.org/software/gettext/) 1.0 | LGPL 2.1 or later | `.mo` files, plurals by the header's expression | Not built | 23 611 / 14 172 |
| musl's `gettext`, `dcngettext.c` and `pleval.c` | MIT | The same, small, tied to musl | Zig's WASI libc has the evaluator, 1257 / 550, and leaves `ngettext` out | glibc has its own `gettext` |
| [ICU4C](https://github.com/unicode-org/icu) 79.1, C++ with a C api | Unicode V3 | Everything here, and dates, currencies, sorting and line breaking | Code: 1 850 722 / 653 818. With data for the games' languages: 3 206 082 / 1 190 904 | 2 342 768 / 1 032 461 and 3 698 128 / 1 569 576 |
| [ICU4X](https://github.com/unicode-org/icu4x) 2.4 | Unicode V3 | ICU in parts, in Rust, with C bindings | Not measured: it needs Rust | |
| [tinygettext](https://github.com/tinygettext/tinygettext) | zlib | PO files read as they are, for games: 0 A.D. | C++, so not measured | |

- **ci18n** first appeared in February 2026, has one maintainer and 2 stars. Its rules were not run against CLDR here; its own tests are said to be. Its limits are set when compiled, by default 1024 keys a language and 32 languages.
- **LGPL** asks that a player can relink the program with a changed libintl, which a static `libcog.a`, a web build or an iOS app makes hard. That is a reading of the licence, not legal advice.
- **ICU's data** can be cut by its own filter. The smallest set found to work, 1.36 MB, 537 KB in gzip, holds the plural rules and number styles of 32 languages and leaves out sorting, line breaking, currencies' names, units and dates. Those of 0.5 to 1.1 MB that were tried failed at run time. A smaller one that works may exist. Its full data is 33.6 MB.
- **No library in C for Fluent or MessageFormat 2** was found; Mozilla's are in Rust, JavaScript and Python.

## What this points at in the other tickets

- **[The scope](https://github.com/dvoyni/cog/issues/2057):** tables, values, plurals and the match are 3.5 KB on the web together, so size does not argue for leaving any out.
- **[Its place](https://github.com/dvoyni/cog/issues/2058):** at these sizes, whether each part can be left out matters little, but for ICU's.
- **[The strings' file](https://github.com/dvoyni/cog/issues/2059):** what translators edit and what the game loads are two questions. Lines a service cannot store, such as plural forms in plain CSV or JSON, have to be put in the string or the key.
- **[Values and plurals](https://github.com/dvoyni/cog/issues/2060):** whole numbers or decimals; the fallback to `other`, and to what where `other` itself is missing; exact 0 and 1; who keeps the rules current, cog's code or the strings' file.
- **[The language in use](https://github.com/dvoyni/cog/issues/2061):** `zh-TW` against a game with only `zh-Hans`; whether related languages count; a list of the player's languages, which `locale_api` does not give; `sr_RS@latin`.

## How it was measured

On Linux x86_64, with Zig 0.17.1, each part in its own program beside a base one, and the base's size taken away. The base already calls what any game has: `malloc`, `snprintf` with floats, `qsort`, `bsearch`, `strtod` and the string functions. The flags are `build.zig`'s for a release: its C flags, stripped, unused sections dropped, a reactor with no stack protector on the web.

```sh
zig build-exe -target wasm32-wasi -O small -fstrip -lc --gc-sections -fno-stack-protector \
    -mexec-model=reactor -femit-bin=part.wasm -cflags -std=c23 -fvisibility=hidden -- probe.c part.c
zig build-exe -target x86_64-linux-gnu -O fast -fstrip -lc --gc-sections \
    -femit-bin=part.elf -cflags -std=c23 -fvisibility=hidden -- probe.c part.c
stat -c %s part.wasm; gzip -9nc part.wasm | wc -c    # the web's raw and gzip
size -A part.elf; gzip -9nc part.elf | wc -c         # Linux's raw: its code and data sections
zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall    # minimal.wasm: 820 122 / 297 742
```

- The base is 43 065 / 17 937 on the web and 1036 bytes of sections on Linux, whose libc is outside the program. A part's gzip inside a whole game differs by some bytes.
- ICU and libintl were built with `zig cc` and `zig c++`, `-Os` for the web and `-O2` for Linux, with a section for each function, without exceptions, ICU's run-time types kept since it needs them, `configure --enable-static --disable-shared`, and data cut with `ICU_DATA_FILTER_FILE`. For the web ICU's locks were stubbed out, since WASI's C++ library has no `std::mutex`. Both ICU programs were run, the web's in node, and gave the right forms for en, ru and ar. Both, and libintl, were linked for Linux against glibc 2.38.
- libintl and ci18n were built and linked, and not run.
- The rules' code, the readers and the matches were written for this ticket and checked as said above. They are throwaway, and not kept.

## Not verified

- Unreal: what it shows for a missing translation, and its page on changing the culture at run time, which came back empty. The rest of its column is from its docs, not its source, which needs an account.
- Unity's column is its docs, not its code. How its system selector finds a fallback was not checked.
- Crowdin's support for Fluent outside its API's list, such as by an app in its store.
- Whether every service keeps PO's plural header, or an order of forms, when it writes a file back.
- CLDR's rules against native speakers: they are taken as right.
- Windows, macOS, Android and iOS: nothing was built for them.
