// Numbers written the chosen language's way, `{0, number}`: every language CLDR has against ICU, which language a tag
// gets, the game's own digits, and what is no number. The harness fails a test on any error it does not expect.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// The number in the language tag, by itself.
static const char *write_number(const char *tag, const char *number) {
    localization_api->set_language(tag);
    return localization_api->format("{0, number}", (const char *const[]){number}, 1);
}

// How the languages in tags, each with a space after it, write numbers.
typedef struct number_sample {
    const char *texts[3];
    const char *tags;
} number_sample;

#include "number_samples.h"

TEST(every_language_of_cldr_writes_its_numbers_as_icu_does) {
    static const char *const numbers[] = {"-1234567.5", "12345", "1234"};
    for (size_t i = 0; i < sizeof number_samples / sizeof *number_samples; i++) {
        const number_sample *sample = &number_samples[i];
        for (const char *at = sample->tags; *at; at = strchr(at, ' ') + 1) {
            char tag[32];
            snprintf(tag, sizeof tag, "%.*s", (int)strcspn(at, " "), at);
            for (int number = 0; number < 3; number++) {
                const char *text = write_number(tag, numbers[number]);
                if (strcmp(sample->texts[number], text) != 0) printf("%s:\n", tag);
                CHECK_EQ_STR(sample->texts[number], text);
            }
        }
    }
}

TEST(a_tag_gets_its_regions_style_else_its_languages_else_the_roots) {
    static const struct {
        const char *tag, *text;
    } cases[] = {
        {"de-CH", "1'234.5"},      {"de-Latn-CH-1996", "1'234.5"}, {"de", "1.234,5"},     {"de-XX", "1.234,5"},
        {"DE-ch", "1'234.5"},      {"de_CH", "1'234.5"},           {"EN_in", "1,234.5"},  {"d", "1,234.5"},
        {"pt-PT-x-game", "1234,5"}, {"pt-P", "1.234,5"},           {"pa-Arab-PK", "1,234.5"},
        {"xx", "1,234.5"},         {"xx-CH", "1,234.5"},           {"dex", "1,234.5"},    {"-CH", "1,234.5"},
        {"", "1,234.5"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        CHECK_EQ_STR(cases[i].text, write_number(cases[i].tag, "1234.5"));
}

TEST(a_number_keeps_every_digit_the_game_gave) {
    static const struct {
        const char *tag, *number, *text;
    } cases[] = {
        {"de", "1.50", "1,50"},
        {"de", "0", "0"},
        {"de", "-0.00", "-0,00"},
        {"de", "0001234", "0.001.234"},
        {"de", "-123", "-123"},
        {"de", "-1234", "-1.234"},
        {"de", "0.1234567", "0,1234567"},
        {"en", "123456789012345678901234567890.12345678901234567890",
         "123,456,789,012,345,678,901,234,567,890.12345678901234567890"},
        {"hi", "-123456789012345678901234567890", "-1,23,45,67,89,01,23,45,67,89,01,23,45,67,890"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        CHECK_EQ_STR(cases[i].text, write_number(cases[i].tag, cases[i].number));
}

TEST(numbers_stand_among_other_values_and_a_plain_one_stays_as_given) {
    localization_api->set_language("de");
    const char *const values[] = {"2026", "12345.6", "food"};
    CHECK_EQ_STR("2026: 12.345,6 food, 2.026, 12345.6",
                 localization_api->format("{0}: {1,number} {2}, {\t0 , number\n}, {1}", values, 3));
}

static int logged;

static void count_log(void *, cog_log_level, const char *) {
    logged++;
}

TEST(a_value_that_is_no_number_is_put_in_as_given_and_logged_once_for_each_text) {
    static const char *const wrong[] = {"",   "-",   "+1",    "1e6", ".5", "5.",   "1.2.3", "--1",
                                        " 1", "1 ",  "1,234", "Ada", "1-", "0x10", "-.5",   "nan", "٣"};
    localization_api->set_language("de");
    EXPECT_ERROR("\"{0, number} coins\": {0, number} has a value that is not a number");
    CHECK_EQ_STR("1e6 coins", localization_api->format("{0, number} coins", (const char *const[]){"1e6"}, 1));
    logged = 0;
    core_api->on_log(count_log, nullptr);
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        char shown[64];
        snprintf(shown, sizeof shown, "%s, 1.234", wrong[i]);
        const char *const values[] = {wrong[i], "1234"};
        CHECK_EQ_STR(shown, localization_api->format("{0, number}, {1, number}", values, 2));
    }
    CHECK_EQ_INT(1, logged);
}

TEST(a_kind_that_only_looks_like_number_shows_as_written) {
    static const char *const texts[] = {"{0, numbers}", "{0, numbe}", "{0 number}", "{0, number, x}", "{0, Number}",
                                        "{0, num ber}"};
    for (size_t i = 0; i < sizeof texts / sizeof *texts; i++) {
        EXPECT_ERROR("is not a placeholder cog reads");
        CHECK_EQ_STR(texts[i], localization_api->format(texts[i], (const char *const[]){"1234"}, 1));
    }
}

enum { items = 64 };

static bool write_in_an_item(void *payload, uint32_t item) {
    bool *worked = payload;
    localization_api->set_language(item % 2 ? "de" : "de-CH");
    const char *text = localization_api->format("{0, number} {0, number}", (const char *const[]){"1234"}, 1);
    // One language for the whole text, whichever it is by now.
    worked[item] = strcmp(text, "1.234 1.234") == 0 || strcmp(text, "1'234 1'234") == 0;
    return true;
}

TEST(numbers_are_written_while_other_threads_change_the_language) {
    static bool worked[items];
    cog_job job = core_api->job_run(write_in_an_item, worked, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int item = 0; item < items; item++) CHECK(worked[item]);
}
