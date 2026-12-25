// Makes plural_samples.h, whole numbers of each plural form in every language of Unicode's CLDR, for plural_tests.c.
//
// Run by hand from cog's root, for a new release of CLDR, after tools/cldr/tables.py, which says what RELEASE is:
//
//   node tests/localization/plural_samples.js RELEASE
//
// The numbers are the samples CLDR lists after each rule, `@integer 1, 21~24, …`. The rules before them, from which
// tables.py makes cog's, are not read here, and nothing here comes from tables.py or from what it wrote.

"use strict";
const fs = require("fs");
const path = require("path");

const release = process.argv[2];
const read = (file) => JSON.parse(fs.readFileSync(path.join(release, file), "utf8"));

const forms = ["zero", "one", "two", "few", "many", "other"];

// The samples as CLDR writes them, `~` between the ends of a range, but for the `…` and for `2c6`, which is 2000000.
function readSamples(rule) {
    const samples = rule?.match(/@integer ([^@]*)/)?.[1].trim();
    return samples?.replace(/, …$/, "").replace(/c(\d+)/g, (_, zeros) => "0".repeat(zeros));
}

const tagsBySamples = new Map();
const rules = read("cldr-core/supplemental/plurals.json").supplemental["plurals-type-cardinal"];
for (const [tag, ruleByForm] of Object.entries(rules)) {
    const key = JSON.stringify(forms.map((form) => readSamples(ruleByForm[`pluralRule-count-${form}`]) ?? null));
    tagsBySamples.set(key, [...(tagsBySamples.get(key) ?? []), tag]);
}

function quoteTags(tags) {
    const lines = [""];
    for (const tag of tags) {
        if (lines.at(-1).length + tag.length > 105) lines.push("");
        lines[lines.length - 1] += `${tag} `;
    }
    return lines.map((line) => `"${line}"`).join("\n     ");
}

const rows = [...tagsBySamples].map(([key, tags]) => {
    const samples = JSON.parse(key).map((text) => (text === null ? "nullptr" : `"${text}"`));
    return `    {{${samples.join(",\n      ")}},\n     ${quoteTags(tags)}},\n`;
});
const version = read("cldr-core/package.json").version;
fs.writeFileSync("tests/localization/plural_samples.h",
    `// Made by tests/localization/plural_samples.js from Unicode CLDR ${version}: not edited by hand.\n\n` +
    `static const plural_sample plural_samples[] = {\n${rows.join("")}};\n`);
