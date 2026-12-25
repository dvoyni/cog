// Makes number_samples.h, how every language of Unicode's CLDR writes three numbers, for number_tests.c.
//
// Run by hand from cog's root, for a new release of CLDR, after tools/cldr/tables.py, which says what RELEASE is:
//
//   node tests/localization/number_samples.js RELEASE
//
// ICU writes the numbers, Node's Intl, by its own code from its own copy of CLDR, so nothing here comes from
// tables.py or from what it wrote. Node's CLDR must be of RELEASE's major version. RELEASE gives the list of tags, and
// the marks of the few languages ICU has none of, put in place of English's.

"use strict";
const fs = require("fs");
const path = require("path");

const release = process.argv[2];
const read = (file) => JSON.parse(fs.readFileSync(path.join(release, file), "utf8"));

const numbers = [-1234567.5, 12345, 1234];
const version = read("cldr-core/package.json").version;
if (process.versions.cldr.split(".")[0] !== version.split(".")[0])
    throw new Error(`Node has CLDR ${process.versions.cldr}, not ${version}`);

function formatByIcu(tag) {
    const format = new Intl.NumberFormat(tag, { numberingSystem: "latn" });
    return numbers.map((number) => format.format(number));
}

function formatWithMarks(tag) {
    const marks = read(`cldr-numbers-full/main/${tag}/numbers.json`).main[tag].numbers;
    const { decimal, group } = marks["symbols-numberSystem-latn"];
    if (marks["decimalFormats-numberSystem-latn"].standard !== "#,##0.###" || marks.minimumGroupingDigits !== "1")
        throw new Error(`${tag} cuts its groups another way than English, and ICU does not have it`);
    const format = new Intl.NumberFormat("en");
    return numbers.map((number) => format.formatToParts(number)
        .map(({ type, value }) => ({ decimal, group })[type] ?? value).join(""));
}

const tagsBySample = new Map();
for (const tag of read("cldr-core/availableLocales.json").availableLocales.full) {
    // Of a language it has not, Intl would take the system's.
    const isInIcu = tag === "und" || Intl.NumberFormat.supportedLocalesOf(tag).length > 0;
    const sample = (isInIcu ? formatByIcu(tag) : formatWithMarks(tag))
        // What cog writes its own way: every space is U+00A0, and minus a plain one, with no direction mark.
        .map((text) => text.replace(/\p{Zs}/gu, "\u00a0").replace(/\u200e|\u200f|\u061c/g, "").replace("\u2212", "-"));
    const key = JSON.stringify(sample);
    tagsBySample.set(key, [...(tagsBySample.get(key) ?? []), tag]);
}

const quote = (text) => `"${text.replace(/[^ -~]/g, (c) => `\\u${c.charCodeAt(0).toString(16).padStart(4, "0")}`)}"`;
function quoteTags(tags) {
    const lines = [""];
    for (const tag of tags) {
        if (lines.at(-1).length + tag.length > 105) lines.push("");
        lines[lines.length - 1] += `${tag} `;
    }
    return lines.map(quote).join("\n     ");
}

const rows = [...tagsBySample].map(([key, tags]) =>
    `    {{${JSON.parse(key).map(quote).join(", ")}},\n     ${quoteTags(tags)}},\n`);
fs.writeFileSync("tests/localization/number_samples.h",
    `// Made by tests/localization/number_samples.js with ICU ${process.versions.icu}, CLDR ${process.versions.cldr}, ` +
    `for the tags of CLDR ${version}:\n// not edited by hand.\n\n` +
    `static const number_sample number_samples[] = {\n${rows.join("")}};\n`);
