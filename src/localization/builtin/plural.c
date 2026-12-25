// Which plural form a whole number has in a language (architecture.md, Localization, Plural forms).
//
// A rule is a text: for each form but `other`, the first letter of its name, what its numbers are, and a space, as in
// Russian's "o1=1&2!11 f1=2-4&2!12-14 m1=0,5-9|2=11-14 ". `1=2-4` is a number whose last digit, 1 of them, is 2 to 4,
// and `2!12-14` one whose last 2 are not 12 to 14; `7=` asks for the number itself. `&` comes before `|`.

#include "localization/builtin/localization.h"

#include <string.h>

typedef struct plural_rule {
    const char *rule;
    const char *tags; // the languages that have it, as localization_find_entry reads them
} plural_rule;

// plural_rules, the root's first, which names no language and has `other` alone.
#include "localization/builtin/plural_rules.h"

const char *localization_find_plural_rule(const char *tag) {
    return plural_rules[localization_find_entry(&plural_rules->tags, sizeof *plural_rules,
                                                sizeof plural_rules / sizeof *plural_rules, tag)]
        .rule;
}

static uint32_t read_rule_number(const char **at) {
    uint32_t number = 0;
    for (; **at >= '0' && **at <= '9'; ++*at) number = number * 10 + (uint32_t)(**at - '0');
    return number;
}

// Whether number is as the condition at *at asks, which is left after it.
static bool read_condition(const char **at, uint32_t number) {
    uint32_t divisor = 1;
    for (uint32_t digits = read_rule_number(at); digits; digits--) divisor *= 10;
    uint32_t rest = number % divisor;
    bool is_wanted = **at == '=', is_among = false;
    do {
        ++*at; // the '=' or '!', or a ','
        uint32_t first = read_rule_number(at), last = first;
        if (**at == '-') ++*at, last = read_rule_number(at);
        is_among = is_among || (rest >= first && rest <= last);
    } while (**at == ',');
    return is_among == is_wanted;
}

localization_plural_form localization_choose_plural_form(const char *rule, const char *digits, size_t count) {
    // The number, or where it is longer one of 7 digits with the same last 6, which no rule tells from it.
    uint32_t number = 0;
    for (size_t i = 0; i < count; i++) {
        number = number * 10 + (uint32_t)(digits[i] - '0');
        if (number >= 2000000) number = 1000000 + number % 1000000;
    }
    for (const char *at = rule; *at; at++) {
        char letter = *at;
        bool has_form = false, is_part = true; // of the conditions joined by '&' so far
        do {
            at++; // the letter, or a '&' or '|'
            is_part = read_condition(&at, number) && is_part;
            if (*at == '&') continue;
            has_form = has_form || is_part;
            is_part = true;
        } while (*at != ' ');
        static const char letters[] = "zotfm"; // in the order of localization_plural_form
        if (has_form) return (localization_plural_form)(strchr(letters, letter) - letters);
    }
    return LOCALIZATION_PLURAL_OTHER;
}
