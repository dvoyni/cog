# Makes localization's tables of Unicode CLDR, which are committed, from CLDR's release in JSON
# (docs/architecture.md, Localization: Numbers, Plural forms), and copies its licence beside them, which NOTICES.txt
# takes.
#
# Run by hand from cog's root, for a new release, with Python 3 alone. RELEASE is an empty folder outside the repository
# that cldr-<version>-json-full.zip, from https://github.com/unicode-org/cldr-json/releases, was unpacked into:
#
#   python3 -I tools/cldr/tables.py RELEASE
#   node tests/localization/number_samples.js RELEASE     what the tests expect of them, by ICU
#   node tests/localization/plural_samples.js RELEASE     and by CLDR's own samples
#
# A tag is a language, and may have a script and a region after it, "de", "pa-Arab-PK"; "und" is CLDR's root. A table
# names the tags of each of its entries once, as few as tell them all: tags that differ from their language's, the
# languages that differ from the root, and nothing of the rest. They are words apart by spaces: "de" is the language in
# all its regions, "en-AT-BE" is English in Austria and in Belgium alone.

import json
import pathlib
import re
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


def write_table(name, struct, version, rows):
    (OUT / f"{name}.h").write_text(
        f"// Made by tools/cldr/tables.py from Unicode CLDR {version}, under LICENSE.cldr: not edited by hand.\n\n"
        f"static const {struct} {name}[] = {{\n" + "".join(rows) + "};\n",
        encoding="utf-8", newline="\n")


def write_number_styles(release, version, tags):
    rows = [f"    {{{write_text(decimal)}, {write_text(group)}, {last}, {others}, {fewest},\n     {write_words(words)}}},\n"
            for (decimal, group, last, others, fewest), words
            in group_tags({tag: read_number_style(release, tag) for tag in tags})]
    write_table("number_styles", "localization_number_style", version, rows)


def read_relation(relation):
    """A relation of CLDR's, such as `n % 100 != 12..14`, for a whole number: whether it holds for all of them or for
    none, or the digits it reads from the end, 7 for them all, `=` or `!`, and the ranges it compares them with."""
    operand, power, comparison, values = re.fullmatch(r"([a-z]) (?:% 1(0+) )?(!?=) ([\d.,]+)", relation).groups()
    ranges = [tuple(int(end) for end in (part.split("..") * 2)[:2]) for part in values.split(",")]
    if operand not in "ni":  # its decimals, or its power of ten where it is written short: 0
        return any(first <= 0 <= last for first, last in ranges) == (comparison == "=")
    digits = len(power) if power else 7
    # plural.c keeps a number's last 6 digits, and of its size whether it has more.
    if (power and digits > 6) or max(last for _, last in ranges) >= 1000000:
        sys.exit(f"plural.c cannot tell {relation}")
    return digits, comparison[0], ranges


def join_ranges(ranges):
    joined = []
    for first, last in sorted(ranges):
        if joined and first <= joined[-1][1] + 1:
            joined[-1][1] = max(last, joined[-1][1])
        else:
            joined.append([first, last])
    return joined


def pack_condition(condition):
    """A form's condition as plural.c reads it, or "" where no whole number meets it."""
    parts = []
    for part in condition.split(" or "):
        relations = [read_relation(relation) for relation in part.split(" and ")]
        if False in relations:
            continue
        relations = [relation for relation in relations if relation is not True]
        if not relations:
            sys.exit(f"every whole number meets {condition}")
        # What the last part asks of the same digits is one relation with this one.
        is_alone = parts and len(relations) == len(parts[-1]) == 1
        if is_alone and relations[0][1] == "=" and relations[0][:2] == parts[-1][0][:2]:
            relations[0][2].extend(parts.pop()[0][2])
        parts.append(relations)
    return "|".join("&".join(
        f"{digits}{comparison}" + ",".join(f"{first}-{last}" if first < last else f"{first}"
                                           for first, last in join_ranges(ranges))
        for digits, comparison, ranges in relations) for relations in parts)


def pack_plural_rule(forms):
    rule = ""
    for form in ["zero", "one", "two", "few", "many"]:
        condition = pack_condition(forms[f"pluralRule-count-{form}"].split("@")[0].strip()) \
            if f"pluralRule-count-{form}" in forms else ""
        if condition:
            rule += f"{form[0]}{condition} "
    return rule


def write_plural_rules(release, version):
    forms_by_tag = read(release, "cldr-core/supplemental/plurals.json")["supplemental"]["plurals-type-cardinal"]
    rows = [f"    {{{write_text(rule)},\n     {write_words(words)}}},\n"
            for rule, words in group_tags({tag: pack_plural_rule(forms) for tag, forms in forms_by_tag.items()})]
    write_table("plural_rules", "plural_rule", version, rows)


def main():
    release = pathlib.Path(sys.argv[1])
    version = read(release, "cldr-core/package.json")["version"]
    tags = read(release, "cldr-core/availableLocales.json")["availableLocales"]["full"]
    write_number_styles(release, version, tags)
    write_plural_rules(release, version)
    licence = (release / "cldr-core/LICENSE").read_text(encoding="utf-8")
    (OUT / "LICENSE.cldr").write_text(licence, encoding="utf-8", newline="\n")


main()
