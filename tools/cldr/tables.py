# Makes localization's tables of Unicode CLDR, which are committed, from CLDR's release in JSON
# (docs/architecture.md, Localization: Numbers), and copies its licence beside them, which NOTICES.txt takes.
#
# Run by hand from cog's root, for a new release, with Python 3 alone. RELEASE is an empty folder outside the repository
# that cldr-<version>-json-full.zip, from https://github.com/unicode-org/cldr-json/releases, was unpacked into:
#
#   python3 -I tools/cldr/tables.py RELEASE
#   node tests/localization/number_samples.js RELEASE     what the tests expect of them, by ICU
#
# A tag is a language, and may have a script and a region after it, "de", "pa-Arab-PK"; "und" is CLDR's root. A table
# names the tags of each of its entries once, as few as tell them all: tags that differ from their language's, the
# languages that differ from the root, and nothing of the rest. They are words apart by spaces: "de" is the language in
# all its regions, "en-AT-BE" is English in Austria and in Belgium alone.

import json
import pathlib
import sys
import unicodedata

OUT = pathlib.Path("src/localization/builtin")


def read(release, path):
    return json.loads((release / path).read_text(encoding="utf-8"))


def group_tags(entry_by_tag):
    """The words that name each entry's tags, the root's entry first with none."""
    words_by_entry = {entry_by_tag["und"]: {}}
    for tag, entry in sorted(entry_by_tag.items()):
        language, *rest = tag.split("-")
        shorter = ["-".join([language, *rest[:count]]) for count in reversed(range(len(rest)))]
        above = next((other for other in shorter if other in entry_by_tag), "und")
        if entry == entry_by_tag[above]:
            continue
        if len(rest) > 1:
            sys.exit(f"{tag} differs from {above}, which a word cannot say")
        words_by_entry.setdefault(entry, {}).setdefault((language, not rest), []).extend(rest)
    return [(entry, " ".join("-".join([language, *rest]) for (language, _), rest in words.items()))
            for entry, words in words_by_entry.items()]


def write_text(text):
    """text in a C string's quotes, what is not ASCII escaped."""
    return '"' + "".join(c if c.isascii() else f"\\u{ord(c):04x}" for c in text) + '"'


def write_words(words):
    """words in C strings, a line each."""
    lines = [""]
    for word in words.split():
        if len(lines[-1]) + len(word) > 105:
            lines.append("")
        lines[-1] += word + " "
    lines[-1] = lines[-1].rstrip()
    return "\n     ".join(f'"{line}"' for line in lines)


def read_number_style(release, tag):
    """How tag writes a number in the digits 0 to 9: its marks, the digits of the last group and of those before it, and
    the fewest before the first mark between groups."""
    numbers = read(release, f"cldr-numbers-full/main/{tag}/numbers.json")["main"][tag]["numbers"]
    symbols = numbers["symbols-numberSystem-latn"]
    # cog writes every kind of space as U+00A0.
    group = "".join("\u00a0" if unicodedata.category(c) == "Zs" else c for c in symbols["group"])
    whole = numbers["decimalFormats-numberSystem-latn"]["standard"].split(".")[0]
    _, *groups = whole.split(",")
    return symbols["decimal"], group, len(groups[-1]), len(groups[0]), int(numbers["minimumGroupingDigits"])


def write_number_styles(release, version, tags):
    rows = [f"    {{{write_text(decimal)}, {write_text(group)}, {last}, {others}, {fewest},\n     {write_words(words)}}},\n"
            for (decimal, group, last, others, fewest), words
            in group_tags({tag: read_number_style(release, tag) for tag in tags})]
    (OUT / "number_styles.h").write_text(
        f"// Made by tools/cldr/tables.py from Unicode CLDR {version}, under LICENSE.cldr: not edited by hand.\n\n"
        "static const localization_number_style number_styles[] = {\n" + "".join(rows) + "};\n",
        encoding="utf-8", newline="\n")


def main():
    release = pathlib.Path(sys.argv[1])
    version = read(release, "cldr-core/package.json")["version"]
    tags = read(release, "cldr-core/availableLocales.json")["availableLocales"]["full"]
    write_number_styles(release, version, tags)
    licence = (release / "cldr-core/LICENSE").read_text(encoding="utf-8")
    (OUT / "LICENSE.cldr").write_text(licence, encoding="utf-8", newline="\n")


main()
