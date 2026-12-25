// Which entry of a table made from Unicode's CLDR a language tag has (architecture.md, Localization, Numbers).
//
// An entry's words are its languages, apart by spaces: "de" is German everywhere, and "en-AT-BE" English in Austria and
// in Belgium alone, a script standing where a region does, as in "pa-Arab".

#include "localization/builtin/localization.h"

#include <string.h>

// ASCII's lower case, with a tag's '_' as '-'.
static char fold_letter(char c) {
    if (c == '_') return '-';
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static bool is_part_end(char c) {
    return !c || c == '-' || c == '_' || c == ' ';
}

// Whether the parts of two tags at a and b are the same.
static bool is_same_part(const char *a, const char *b) {
    while (!is_part_end(*a) && fold_letter(*a) == fold_letter(*b)) a++, b++;
    return is_part_end(*a) && is_part_end(*b);
}

// The part after the one at part, or NULL where that is its tag's last.
static const char *find_next_part(const char *part) {
    while (!is_part_end(*part)) part++;
    return fold_letter(*part) == '-' ? part + 1 : nullptr;
}

localization_tag_match localization_match_tag(const char *words, const char *tag) {
    localization_tag_match match = LOCALIZATION_TAG_NONE;
    for (const char *word = words; word; word = strchr(word, ' '), word = word ? word + 1 : nullptr) {
        if (!is_same_part(word, tag)) continue;
        const char *region = find_next_part(word);
        if (!region) match = LOCALIZATION_TAG_LANGUAGE;
        for (; region; region = find_next_part(region))
            for (const char *part = find_next_part(tag); part; part = find_next_part(part))
                if (is_same_part(region, part)) return LOCALIZATION_TAG_REGION;
    }
    return match;
}
