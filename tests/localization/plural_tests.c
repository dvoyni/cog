// Plural forms: every language CLDR has against CLDR's own samples, which wording a value gets, which language's rule a
// tag has, and wrong plurals. The harness fails a test on any error it does not expect. A wrong text is logged once in
// a process, so each test has wrong texts of its own.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// What format gives text with the values listed.
#define FORMAT(text, ...)                                                                                              \
    localization_api->format((text), (const char *const[]){__VA_ARGS__},                                               \
                             sizeof((const char *const[]){__VA_ARGS__}) / sizeof(const char *))

static const char all_forms[] = "{0, plural, zero {zero} one {one} two {two} few {few} many {many} other {other}}";

// The name of the form number has in the language tag.
static const char *get_form(const char *tag, const char *number) {
    localization_api->set_language(tag);
    return FORMAT(all_forms, number);
}

// Some numbers of each form, zero to other, in the languages in tags, each with a space after it. NULL for a form that
// no whole number has there.
typedef struct plural_sample {
    const char *numbers[6];
    const char *tags;
} plural_sample;

#include "plural_samples.h"

// Checks that the samples, numbers and ranges such as `2~17` apart by commas, have the form named in the language
// chosen, and adds how many there are to checked.
static void check_samples(const char *samples, const char *form, const char *tag, int *checked) {
    for (const char *at = samples; at;) {
        char *end;
        unsigned long first = strtoul(at, &end, 10), last = *end == '~' ? strtoul(end + 1, &end, 10) : first;
        for (unsigned long i = first; i <= last; i++, ++*checked) {
            char number[24];
            snprintf(number, sizeof number, "%lu", i);
            const char *found = FORMAT(all_forms, number);
            if (strcmp(form, found) != 0) printf("%s, %s:\n", tag, number);
            CHECK_EQ_STR(form, found);
        }
        at = *end == ',' ? end + 2 : nullptr;
    }
}

TEST(every_whole_number_among_cldrs_samples_has_its_form_in_every_language) {
    static const char *const forms[] = {"zero", "one", "two", "few", "many", "other"};
    int checked = 0;
    for (size_t i = 0; i < sizeof plural_samples / sizeof *plural_samples; i++) {
        const plural_sample *sample = &plural_samples[i];
        for (const char *at = sample->tags; *at; at = strchr(at, ' ') + 1) {
            char tag[32];
            snprintf(tag, sizeof tag, "%.*s", (int)strcspn(at, " "), at);
            localization_api->set_language(tag);
            for (int form = 0; form < 6; form++) check_samples(sample->numbers[form], forms[form], tag, &checked);
        }
    }
    CHECK(checked > 4000);
}

TEST(a_whole_number_of_any_length_has_its_form) {
    static const struct {
        const char *tag, *number, *form;
    } cases[] = {
        {"ru", "100000000000000000000000000000001", "one"},
        {"ru", "100000000000000000000000000000011", "many"},
        {"ru", "18446744073709551618", "many"}, // 2 to the 64th and 2, which would be 2 if it wrapped round
        {"en", "4294967297", "other"},
        {"en", "10000001", "other"},
        {"fr", "1000000000000000000000000000000", "many"},
        {"fr", "1000000000000000000000000000001", "other"},
        {"fr", "1999999", "other"},
        {"fr", "2000000", "many"},
        {"kw", "3000000100000", "two"},
        {"kw", "3000001000000", "other"},
        {"ru", "0000000000000000000000000000021", "one"},
        {"en", "0000000000000000000000000000001", "one"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        CHECK_EQ_STR(cases[i].form, get_form(cases[i].tag, cases[i].number));
}

TEST(an_exact_count_wins_over_the_form_of_its_rule) {
    static const char text[] = "{0, plural, =0 {no coins} one {{0} coin} =21 {a hand} other {{0} coins}}";
    localization_api->set_language("en");
    CHECK_EQ_STR("no coins", FORMAT(text, "0"));
    CHECK_EQ_STR("1 coin", FORMAT(text, "1"));
    CHECK_EQ_STR("5 coins", FORMAT(text, "5"));
    localization_api->set_language("ru");
    CHECK_EQ_STR("a hand", FORMAT(text, "21"));
    CHECK_EQ_STR("31 coin", FORMAT(text, "31"));
    // Wherever it stands, and as numbers are the same, not as they are written.
    CHECK_EQ_STR("one", FORMAT("{0, plural, one {form} other {x} =1 {one}}", "1"));
    CHECK_EQ_STR("no coins", FORMAT(text, "-0"));
    CHECK_EQ_STR("no coins", FORMAT(text, "000"));
    CHECK_EQ_STR("one", FORMAT("{0, plural, =001 {one} other {x}}", "1"));
    CHECK_EQ_STR("below", FORMAT("{0, plural, =-1 {below} =1 {one} other {x}}", "-1"));
    CHECK_EQ_STR("one", FORMAT("{0, plural, =-1 {below} =1 {one} other {x}}", "1"));
    CHECK_EQ_STR("x", FORMAT("{0, plural, =4294967296 {wrapped} other {x}}", "0"));
}

TEST(placeholders_in_a_wording_are_read_and_markers_pass_through) {
    localization_api->set_language("de");
    static const char text[] = "{1}: {0,plural,one{\\i{coin} {0}}other{\\i{coins} {0, number} \\l{ja} \\i{2}}}!";
    CHECK_EQ_STR("Ada: \\i{coin} 1!", FORMAT(text, "1", "Ada", "x"));
    CHECK_EQ_STR("Ada: \\i{coins} 12.345 \\l{ja} \\i{x}!", FORMAT(text, "12345", "Ada", "x"));
    // A marker's name by the count, its braces kept.
    CHECK_EQ_STR("\\i{coins} 3", FORMAT("\\i{0, plural, one {coin} other {coins}} {0}", "3"));
    // A value with braces of its own is not read.
    CHECK_EQ_STR("{0} }", FORMAT("{0, plural, other {{1}}}", "3", "{0} }"));
    // Nothing at all is a wording too, and its spaces are kept.
    CHECK_EQ_STR("[]", FORMAT("[{0, plural, one {} other { s }}]", "1"));
    CHECK_EQ_STR("[ s ]", FORMAT("[{\n0 , plural\t,\none{} other\n{ s } }]", "2"));
}

TEST(a_plural_in_a_plurals_wording_is_read) {
    localization_api->set_language("en");
    static const char text[] = "{0, plural, one {{0} cat and {1, plural, one {{1} dog} other {{1} dogs}}} "
                               "other {{0} cats and {1, plural, one {{1} dog} other {{1} dogs}}}}.";
    CHECK_EQ_STR("1 cat and 2 dogs.", FORMAT(text, "1", "2"));
    CHECK_EQ_STR("2 cats and 1 dog.", FORMAT(text, "2", "1"));
}

TEST(a_missing_form_gives_other_else_the_last_one_written) {
    localization_api->set_language("ru");
    CHECK_EQ_STR("other", FORMAT("{0, plural, other {other} one {one}}", "2"));
    CHECK_EQ_STR("few", FORMAT("{0, plural, one {one} few {few}}", "5"));
    CHECK_EQ_STR("none", FORMAT("{0, plural, one {one} few {few} =0 {none}}", "5"));
    CHECK_EQ_STR("one", FORMAT("{0, plural, one {one} few {few}}", "1"));
    CHECK_EQ_STR("one", FORMAT("{0, plural, few {few} one {one}}", "1.5"));
}

TEST(a_value_that_is_not_a_whole_number_gives_other_and_a_negative_one_its_sizes_form) {
    static const char *const others[] = {"1.0", "1.5", "0.1", "", "-", "+1", " 1", "1 ", "1e0", "one", "--1", "1,0"};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) CHECK_EQ_STR("other", get_form("en", others[i]));
    CHECK_EQ_STR("one", get_form("en", "-1"));
    CHECK_EQ_STR("few", get_form("ru", "-22"));
    CHECK_EQ_STR("zero", get_form("ar", "-0"));
}

TEST(a_region_has_its_own_rule_else_its_languages_and_an_unknown_language_has_other_alone) {
    static const struct {
        const char *tag, *number, *form;
    } cases[] = {
        {"pt", "0", "one"},       {"pt-BR", "0", "one"},      {"pt-PT", "0", "other"}, {"PT_pt", "0", "other"},
        {"pt-Latn-PT", "0", "other"}, {"ru-RU", "2", "few"},  {"xx", "1", "other"},    {"xx-PT", "1", "other"},
        {"", "1", "other"},       {"ja", "1", "other"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        CHECK_EQ_STR(cases[i].form, get_form(cases[i].tag, cases[i].number));
}

TEST(a_plural_that_does_not_close_shows_as_written) {
    localization_api->set_language("en");
    EXPECT_ERROR("{0 does not close");
    CHECK_EQ_STR("a {0, plural, one {coin} other {coins}", FORMAT("a {0, plural, one {coin} other {coins}", "1"));
    EXPECT_ERROR("{0 does not close");
    CHECK_EQ_STR("Ada {0, plural, one {coin", FORMAT("{1} {0, plural, one {coin", "1", "Ada"));
}

static int logged;

static void count_log(void *, cog_log_level, const char *) {
    logged++;
}

TEST(a_plural_cog_cannot_read_shows_as_written_whole) {
    static const char *const plurals[] = {
        "{0, plural}",
        "{0, plural,}",
        "{0, plural, }",
        "{0, plural one {a}}",
        "{0, plurals, one {a}}",
        "{0, plural, {a}}",
        "{0, plural, uno {a} other {b}}",
        "{0, plural, One {a} other {b}}",
        "{0, plural, one}",
        "{0, plural, one {a} other}",
        "{0, plural, one {a} , other {b}}",
        "{0, plural, offset:1 one {a} other {b}}",
        "{0, plural, = {a} other {b}}",
        "{0, plural, =- {a} other {b}}",
        "{0, plural, =1.0 {a} other {b}}",
        "{0, plural, = 1 {a} other {b}}",
        "{0, selectordinal, one {a} other {b}}",
    };
    localization_api->set_language("en");
    EXPECT_ERROR("{1, plural, one {a} other {b}} has no value");
    CHECK_EQ_STR("{1, plural, one {a} other {b}}", FORMAT("{1, plural, one {a} other {b}}", "1"));
    EXPECT_ERROR("{0, plural, none {a}} is not a placeholder cog reads");
    CHECK_EQ_STR("{0, plural, none {a}}", FORMAT("{0, plural, none {a}}", "1"));
    logged = 0;
    core_api->on_log(count_log, nullptr);
    for (size_t i = 0; i < sizeof plurals / sizeof *plurals; i++) {
        char text[64], shown[64];
        snprintf(text, sizeof text, "%s {1}", plurals[i]);
        snprintf(shown, sizeof shown, "%s Ada", plurals[i]);
        CHECK_EQ_STR(shown, FORMAT(text, "1", "Ada"));
        CHECK_EQ_INT((int)i + 1, logged);
    }
}

TEST(a_wrong_plural_is_logged_once_for_each_text) {
    logged = 0;
    core_api->on_log(count_log, nullptr);
    localization_api->set_language("en");
    for (int i = 0; i < 3; i++) FORMAT("{0, plural, one {a} other {b}, {0, plural, none}", "1");
    CHECK_EQ_INT(1, logged);
    // One inside a wording too, once that is chosen.
    static const char inner[] = "{0, plural, one {{5}} other {{6}}}";
    CHECK_EQ_STR("{5}", FORMAT(inner, "1"));
    CHECK_EQ_STR("{6}", FORMAT(inner, "2"));
    CHECK_EQ_INT(2, logged);
}

// A text of count plurals, each in the last one's wording, around `x`.
static char *make_nested_plurals(int count) {
    static const char open[] = "{0,plural,other{";
    size_t open_size = sizeof open - 1;
    char *text = core_api->alloc((size_t)count * (open_size + 2) + 2), *at = text;
    for (int i = 0; i < count; i++, at += open_size) memcpy(at, open, open_size);
    *at++ = 'x';
    memset(at, '}', (size_t)count * 2);
    at[count * 2] = '\0';
    return text;
}

TEST(plurals_are_read_8_deep_and_a_deeper_one_shows_as_written) {
    char *eight = make_nested_plurals(8), *ten = make_nested_plurals(10), *two = make_nested_plurals(2);
    CHECK_EQ_STR("x", FORMAT(eight, "1"));
    EXPECT_ERROR("is in too many plurals");
    CHECK_EQ_STR(two, FORMAT(ten, "1"));
    char *hostile = make_nested_plurals(100000);
    logged = 0;
    core_api->on_log(count_log, nullptr);
    CHECK_EQ_INT((100000 - 8) * 18 + 1, (int)strlen(FORMAT(hostile, "1")));
    CHECK_EQ_INT(1, logged);
    core_api->free(eight);
    core_api->free(ten);
    core_api->free(two);
    core_api->free(hostile);
}

// Every text of up to 5 of a plural's pieces after its start, each in a block of its own size, so that a sanitizer or
// the allocator sees a read past its end.
TEST(no_plural_crashes) {
    static const char *const pieces[] = {"{", "}", "=", "0", "one", " ", "other{"};
    enum { piece_count = sizeof pieces / sizeof *pieces };
    core_api->on_log(count_log, nullptr);
    localization_api->set_language("en");
    for (int length = 0; length <= 5; length++) {
        int texts = 1;
        for (int i = 0; i < length; i++) texts *= piece_count;
        for (int number = 0; number < texts; number++) {
            char text[64] = "{0,plural,";
            for (int i = 0, rest = number; i < length; i++, rest /= piece_count)
                strcat(text, pieces[rest % piece_count]);
            size_t size = strlen(text) + 1;
            char *exact = memcpy(core_api->alloc(size), text, size);
            bool right = strlen(FORMAT(exact, "1")) < size && FORMAT(exact, nullptr) == exact;
            core_api->free(exact);
            CHECK(right);
        }
    }
}

enum { items = 64 };

static bool choose_in_an_item(void *payload, uint32_t item) {
    bool *worked = payload;
    localization_api->set_language(item % 2 ? "en" : "pt");
    const char *text = FORMAT("{0, plural, one {one} other {other}} {1, number}", "0", "1234.5");
    // One language for the whole text, whichever it is by now.
    worked[item] = strcmp(text, "other 1,234.5") == 0 || strcmp(text, "one 1.234,5") == 0;
    return true;
}

TEST(forms_are_chosen_while_other_threads_change_the_language) {
    static bool worked[items];
    cog_job job = core_api->job_run(choose_in_an_item, worked, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int item = 0; item < items; item++) CHECK(worked[item]);
}
