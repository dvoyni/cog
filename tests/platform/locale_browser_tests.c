// The language and links through their apis alone, on each of platform's plugins in turn, builtin's and headless's: the
// language read before the engine starts, and a plugin of the test's own taking the place of each, as a store's does,
// which sees the calls arrive and hands them on to the one it replaced (api.md, locale and browser; architecture.md,
// Plugins and Platform info and device). Each composes its child as a game would. The URLs handed on are refused ones,
// so that no browser opens.

#include "cog.h"
#include "run.h"
#include "test.h"

#include <string.h>

// ---- a store's plugin, over platform's

static const cog_locale_api *replaced_locale;
static const cog_browser_api *replaced_browser;
static const char *picked_language = ""; // the one picked in the store, "" for none
static uint32_t languages_asked, urls_asked, flags_seen;

static const char *get_picked_language(void) {
    languages_asked++;
    return *picked_language ? picked_language : replaced_locale->get_language();
}

static void see_url(const char *url, uint32_t flags) {
    urls_asked++;
    flags_seen = flags;
    replaced_browser->open_url(url, flags);
}

static void *wrap_locale(void *, const void *current, uint32_t *) {
    static const cog_locale_api store_locale = {.get_language = get_picked_language};
    replaced_locale = current;
    return (void *)&store_locale;
}

static void *wrap_browser(void *, const void *current, uint32_t *) {
    static const cog_browser_api store_browser = {.open_url = see_url};
    replaced_browser = current;
    return (void *)&store_browser;
}

// ---- the checks, each on both of platform's plugins

static void take_over_the_language(void (*register_platform)(void)) {
    cog_core_builtin_register();
    register_platform();
    test_get_apis();
    const char *system_language = locale_api->get_language();
    CHECK(system_language);
    CHECK(!strpbrk(system_language, "_.@"));
    cog_api_register(COG_LOCALE_API, wrap_locale, nullptr);
    CHECK(replaced_locale == locale_api);
    test_get_apis();
    CHECK(locale_api->get_language() == system_language);
    picked_language = "pt-BR";
    CHECK_EQ_STR("pt-BR", locale_api->get_language());
    CHECK_EQ_UINT(2, languages_asked);
}

static void take_over_the_links(void (*register_platform)(void)) {
    cog_core_builtin_register();
    register_platform();
    test_get_apis();
    cog_api_register(COG_BROWSER_API, wrap_browser, nullptr);
    CHECK(replaced_browser == browser_api);
    test_get_apis();
    browser_api->open_url("", COG_BROWSER_EXTERNAL);
    CHECK_EQ_UINT(COG_BROWSER_EXTERNAL, flags_seen);
    CHECK_EQ_STR("browser_api->open_url: url is empty", core_api->get_last_error());
    browser_api->open_url(nullptr, 0);
    CHECK_EQ_UINT(0, flags_seen);
    CHECK_EQ_STR("browser_api->open_url: url is NULL", core_api->get_last_error());
    CHECK_EQ_UINT(2, urls_asked);
}

TEST_CHILD(takes_over_the_language_on_builtin) {
    take_over_the_language(cog_platform_builtin_register);
}

TEST_CHILD(takes_over_the_language_on_headless) {
    take_over_the_language(cog_platform_headless_register);
}

TEST(a_plugin_takes_the_place_of_the_language_and_hands_on_to_builtins_and_headlesss_before_the_engine_starts) {
    struct test_child child;
    SPAWN(takes_over_the_language_on_builtin, &child);
    check_child(&child);
    SPAWN(takes_over_the_language_on_headless, &child);
    check_child(&child);
}

TEST_CHILD(takes_over_the_links_on_builtin) {
    take_over_the_links(cog_platform_builtin_register);
}

TEST_CHILD(takes_over_the_links_on_headless) {
    take_over_the_links(cog_platform_headless_register);
}

static void check_handed_on(struct test_child *child) {
    CHECK_EQ_INT(0, child->exit_code);
    CHECK_EQ_STR("ERROR: browser_api->open_url: url is empty\nERROR: browser_api->open_url: url is NULL\n",
                 child->output);
}

TEST(a_plugin_takes_the_place_of_the_links_sees_each_url_with_its_flags_and_hands_it_on_to_builtins_and_headlesss) {
    struct test_child child;
    SPAWN(takes_over_the_links_on_builtin, &child);
    check_handed_on(&child);
    SPAWN(takes_over_the_links_on_headless, &child);
    check_handed_on(&child);
}
