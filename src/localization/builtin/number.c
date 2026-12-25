// A number written as a language writes it, in the digits 0 to 9 (architecture.md, Localization, Numbers).

#include "localization/builtin/localization.h"

#include <string.h>

struct localization_number_style {
    char decimal[2], group[4];       // the decimal mark, and the one between groups
    uint8_t last_group, other_group; // the digits in the group before the decimal mark, and in each before it
    uint8_t fewest;                  // the digits there must be before the last group for any group to be cut
    const char *tags;                // the languages written so, as localization_match_tag reads them
};

// number_styles, the root's first, which names no language.
#include "localization/builtin/number_styles.h"

const localization_number_style *localization_find_number_style(const char *tag) {
    const localization_number_style *found = number_styles;
    localization_tag_match closest = LOCALIZATION_TAG_NONE;
    for (size_t i = 0; i < sizeof number_styles / sizeof *number_styles; i++) {
        localization_tag_match match = localization_match_tag(number_styles[i].tags, tag);
        if (match <= closest) continue;
        closest = match;
        found = &number_styles[i];
    }
    return found;
}

static size_t count_digits(const char *at) {
    return strspn(at, "0123456789");
}

size_t localization_write_number(const localization_number_style *style, const char *value, char *out) {
    const char *digits = value + (*value == '-');
    size_t whole = count_digits(digits);
    const char *point = digits + whole;
    size_t decimals = *point == '.' ? count_digits(point + 1) : 0;
    const char *end = decimals ? point + 1 + decimals : point;
    if (!whole || *end) return 0;

    bool is_grouped = whole >= (size_t)style->last_group + style->fewest;
    size_t group_size = strlen(style->group), size = 0;
    for (const char *at = value; at < end; at++) {
        size_t left = at < point ? (size_t)(point - at) : 0; // of the whole part's digits, this one counted
        if (is_grouped && at > digits && left >= style->last_group &&
            (left - style->last_group) % style->other_group == 0) {
            if (out) memcpy(out + size, style->group, group_size);
            size += group_size;
        }
        if (out) out[size] = at == point ? *style->decimal : *at;
        size++;
    }
    return size;
}
