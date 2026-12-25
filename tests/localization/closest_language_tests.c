// The closest language a game has to the player's: what each player gets, by a table, and what gives none.

#include "test.h"

#include "cog.h"

typedef struct closest_case {
    const char *wanted, *languages[4], *closest;
} closest_case;

// Checks each case up to the one with no wanted, a failed one named by the tag wanted.
static void check_closest(const closest_case *cases, int line) {
    for (const closest_case *tested = cases; tested->wanted; tested++) {
        uint32_t count = 0;
        while (count < 4 && tested->languages[count]) count++;
        const char *closest = localization_api->find_closest(tested->wanted, tested->languages, count);
        test_check_eq_str(tested->closest, closest, __FILE__, line, tested->wanted, "closest");
    }
}

#define CHECK_CLOSEST(...) check_closest((const closest_case[]){__VA_ARGS__, {0}}, __LINE__)

TEST(chinese_and_serbian_are_told_by_script_first) {
    CHECK_CLOSEST(
        {"zh-TW", {"zh-Hans", "zh-Hant"}, "zh-Hant"}, {"zh-HK", {"zh-Hans", "zh-Hant"}, "zh-Hant"},
        {"zh-MO", {"zh-Hans", "zh-Hant"}, "zh-Hant"}, {"zh-Hant-TW", {"zh-Hans", "zh-Hant"}, "zh-Hant"},
        {"zh-CN", {"zh-Hant", "zh-Hans"}, "zh-Hans"}, {"zh-SG", {"zh-Hant", "zh-Hans"}, "zh-Hans"},
        {"zh", {"zh-Hant", "zh-Hans"}, "zh-Hans"},    {"zh-TW", {"en", "zh-Hans"}, "zh-Hans"},
        {"zh-CN", {"en", "zh-Hant"}, "zh-Hant"},      {"zh-Hans-HK", {"zh-HK", "zh-CN"}, "zh-CN"},
        {"zh-Hant", {"zh-HK", "zh-TW"}, "zh-TW"},     {"yue", {"zh-Hans", "zh-Hant"}, "zh-Hant"},
        {"zh-yue-HK", {"zh-CN", "zh-TW"}, "zh-TW"},   {"sr-RS", {"sr-Latn", "sr-Cyrl"}, "sr-Cyrl"},
        {"sr-ME", {"sr", "sr-Latn"}, "sr-Latn"},      {"sr-Latn-RS", {"sr-RS", "sr-ME"}, "sr-ME"},
        {"sr-Latn", {"sr"}, "sr"});
}

TEST(the_nearest_region_wins_then_the_same_side_then_the_first) {
    CHECK_CLOSEST(
        {"pt-PT", {"pt-BR", "pt-PT"}, "pt-PT"},       {"pt-PT", {"en", "pt-BR"}, "pt-BR"},
        {"pt-AO", {"pt-BR", "pt-PT"}, "pt-PT"},       {"pt", {"pt-PT", "pt-BR"}, "pt-BR"},
        {"es-MX", {"es", "es-419"}, "es-419"},        {"es-MX", {"es-419", "es-MX"}, "es-MX"},
        {"es-MX", {"es"}, "es"},                      {"es-ES", {"es-419", "es"}, "es"},
        {"es-419", {"es-ES", "es-AR"}, "es-AR"},      {"es-DE", {"es-419", "es"}, "es"},
        {"en-AU", {"en-US", "en-GB"}, "en-GB"},       {"en-AU", {"en-US"}, "en-US"},
        {"en-PR", {"en-GB", "en"}, "en"},             {"en-CA", {"en-GB", "en-US"}, "en-US"},
        {"fr-FR", {"fr-CA", "fr"}, "fr"},             {"sv", {"sv-FI", "sv-SE"}, "sv-SE"},
        {"fr-BE", {"fr-CA", "fr"}, "fr-CA"});
}

TEST(a_languages_names_are_one_language) {
    CHECK_CLOSEST(
        {"iw-IL", {"en", "he"}, "he"}, {"he", {"iw"}, "iw"},           {"in-ID", {"id"}, "id"}, {"id", {"in"}, "in"},
        {"tl-PH", {"fil"}, "fil"},     {"no", {"nb"}, "nb"},           {"nb-NO", {"no"}, "no"}, {"nn-NO", {"nb"}, "nb"},
        {"nb", {"nn"}, "nn"},          {"nn-NO", {"nb", "nn"}, "nn"},
        {"nb-NO", {"nn", "nb"}, "nb"}, {"yue", {"zh-Hant", "yue"}, "yue"}, {"zh-Hant", {"yue", "zh-Hant"}, "zh-Hant"});
}

TEST(another_language_is_never_close) {
    CHECK_CLOSEST({"ca-ES", {"es", "en"}}, {"uk-UA", {"ru", "en"}}, {"fi", {"fil"}}, {"fil", {"fi"}});
}

TEST(a_tag_is_read_in_any_form_a_system_writes) {
    CHECK_CLOSEST(
        {"PT_br", {"pt-PT", "pt-BR"}, "pt-BR"},             {"zh_hant_hk", {"ZH-HANS", "ZH-HANT"}, "ZH-HANT"},
        {"ru_RU.UTF-8", {"en", "ru"}, "ru"},                {"pt.UTF-8", {"pt-PT", "pt-BR"}, "pt-BR"},
        {"de-DE-1996", {"de-AT", "de"}, "de"},              {"zh-TW-x-hans", {"zh-Hans", "zh-Hant"}, "zh-Hant"},
        {"en-u-gb-buddhist", {"en-GB", "en-US"}, "en-US"},  {"ca-ES-valencia", {"es", "ca"}, "ca"});
}

TEST(a_tag_that_names_no_language_has_none_close) {
    CHECK_CLOSEST({"", {"en", ""}}, {"-", {"en", "-"}}, {"C", {"en", "C"}}, {"x-en", {"en", "x-en"}},
                  {"POSIX", {"en", "POSIX"}}, {"english", {"en", "english"}}, {"-en", {"en"}}, {"\xff\xfe", {"en"}},
                  {"en", {"", "_", "----"}});
    CHECK_CLOSEST({"en-", {"en"}, "en"}, {"en--US", {"en-GB", "en"}, "en"}, {"en-\xc3\xa9", {"en"}, "en"});
    CHECK(localization_api->find_closest("en", nullptr, 0) == nullptr);
}

TEST(the_closest_is_the_pointer_the_game_gave) {
    char first[] = "EN-gb", second[] = "en-GB";
    const char *const languages[] = {first, second};
    CHECK(localization_api->find_closest("en-GB", languages, 2) == first);
}

TEST(a_null_wanted_or_language_gives_none_and_sets_the_last_error) {
    const char *const languages[] = {"en", nullptr};
    EXPECT_ERROR("localization_api->find_closest: wanted is NULL");
    CHECK(localization_api->find_closest(nullptr, languages, 1) == nullptr);
    CHECK_EQ_STR("localization_api->find_closest: wanted is NULL", core_api->get_last_error());
    EXPECT_ERROR("localization_api->find_closest: languages is NULL");
    CHECK(localization_api->find_closest("en", nullptr, 1) == nullptr);
    EXPECT_ERROR("localization_api->find_closest: languages[1] is NULL");
    CHECK(localization_api->find_closest("en", languages, 2) == nullptr);
    CHECK_EQ_STR("localization_api->find_closest: languages[1] is NULL", core_api->get_last_error());
}
