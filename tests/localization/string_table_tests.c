// String tables made in code, the chosen language, and a translation by its key: which text shows as tables come and
// go, how long its pointer lasts, what a key with no translation gives and logs, and every call from many threads at
// once. The harness fails a test on any error it does not expect, a missing translation's among them. A missing key is
// logged once in a process, so each test asks for keys of its own.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// The tables the running test made, destroyed as it ends, and the language with them.
static cog_resource tables[4];
static uint32_t table_count;

static void clean_up(void) {
    while (table_count) localization_api->table_destroy(tables[--table_count]);
    localization_api->set_language("");
}

// A new handle for a table the running test inserts into.
static cog_resource make_table_handle(void) {
    if (!table_count) test_at_end(clean_up);
    return tables[table_count++] = core_api->new_resource_id();
}

// Ends the test's latest table before the test does.
static void destroy_latest_table(void) {
    localization_api->table_destroy(tables[--table_count]);
}

static void insert_one(cog_resource res, const char *language, const char *key, const char *text) {
    localization_api->table_insert(res, language, &(cog_translation){key, text}, 1);
}

TEST(a_table_gives_each_text_in_the_chosen_language_copied) {
    cog_resource res = make_table_handle();
    char key[] = "menu.play", text[] = "Play";
    insert_one(res, "en", key, text);
    key[0] = text[0] = '?';
    const cog_translation russian[] = {{"menu.play", "Играть"}, {"menu.quit", "Выйти"}};
    localization_api->table_insert(res, "ru", russian, 2);
    localization_api->set_language("en");
    CHECK_EQ_STR("Play", localization_api->get("menu.play"));
    localization_api->set_language("ru");
    CHECK_EQ_STR("Играть", localization_api->get("menu.play"));
    CHECK_EQ_STR("Выйти", localization_api->get("menu.quit"));
}

TEST(a_key_with_no_text_in_the_chosen_language_gives_itself_and_no_other_languages) {
    cog_resource res = make_table_handle();
    insert_one(res, "en", "only.english", "English");
    insert_one(res, "de", "only.english", "");
    localization_api->set_language("de");
    EXPECT_ERROR("\"only.english\": no translation in \"de\"");
    const char *key = "only.english";
    CHECK(localization_api->get(key) == key);
    localization_api->set_language("fr");
    EXPECT_ERROR("\"only.english\": no translation in \"fr\"");
    CHECK(localization_api->get(key) == key);
}

TEST(a_key_gives_itself_while_no_language_is_chosen) {
    insert_one(make_table_handle(), "en", "unchosen", "Chosen");
    EXPECT_ERROR("\"unchosen\": no translation, since no language is chosen");
    CHECK_EQ_STR("unchosen", localization_api->get("unchosen"));
    localization_api->set_language("en");
    CHECK_EQ_STR("Chosen", localization_api->get("unchosen"));
    localization_api->set_language("");
    CHECK_EQ_STR("unchosen", localization_api->get("unchosen"));
}

static int logged;

static void count_log(void *, cog_log_level, const char *) {
    logged++;
}

TEST(a_missing_key_is_logged_once_for_each_language) {
    logged = 0;
    test_at_end(clean_up);
    core_api->on_log(count_log, nullptr);
    for (int i = 0; i < 3; i++) {
        localization_api->set_language("en");
        localization_api->get("missing.once");
        localization_api->get("missing.once");
        localization_api->set_language("ja");
        localization_api->get("missing.once");
    }
    CHECK_EQ_INT(2, logged);
    localization_api->get("missing.other");
    CHECK_EQ_INT(3, logged);
}

TEST(the_later_insert_wins_in_a_table_and_the_later_table_among_tables) {
    localization_api->set_language("en");
    cog_resource game = make_table_handle(), mod = make_table_handle();
    // An insert of no entries makes the table, so this one is the earlier.
    localization_api->table_insert(game, "en", nullptr, 0);
    insert_one(mod, "en", "win", "mod");
    insert_one(game, "en", "win", "game");
    CHECK_EQ_STR("mod", localization_api->get("win"));
    insert_one(mod, "en", "win", "mod again");
    CHECK_EQ_STR("mod again", localization_api->get("win"));
    // An empty text counts as none.
    insert_one(mod, "en", "win", "");
    CHECK_EQ_STR("game", localization_api->get("win"));
}

TEST(a_destroyed_table_takes_its_texts_and_shows_those_it_hid) {
    localization_api->set_language("en");
    cog_resource game = make_table_handle();
    insert_one(game, "en", "hidden", "game");
    cog_resource mod = make_table_handle();
    insert_one(mod, "en", "hidden", "mod");
    insert_one(mod, "en", "mods.own", "mod");
    CHECK_EQ_STR("mod", localization_api->get("mods.own"));
    destroy_latest_table();
    CHECK_EQ_STR("game", localization_api->get("hidden"));
    EXPECT_ERROR("\"mods.own\": no translation in \"en\"");
    CHECK_EQ_STR("mods.own", localization_api->get("mods.own"));
}

TEST(a_text_stays_valid_while_its_table_lives) {
    localization_api->set_language("en");
    cog_resource res = make_table_handle();
    insert_one(res, "en", "lasting", "first");
    const char *text = localization_api->get("lasting");
    insert_one(make_table_handle(), "en", "lasting", "other");
    insert_one(res, "en", "lasting", "second");
    // Enough to grow the table many times over.
    for (int i = 0; i < 2000; i++) {
        char key[32];
        snprintf(key, sizeof key, "lasting.%d", i);
        insert_one(res, "en", key, key);
    }
    destroy_latest_table();
    localization_api->set_language("fr");
    CHECK_EQ_STR("first", text);
    localization_api->set_language("en");
    CHECK_EQ_STR("second", localization_api->get("lasting"));
    CHECK_EQ_STR("lasting.0", localization_api->get("lasting.0"));
    CHECK_EQ_STR("lasting.1999", localization_api->get("lasting.1999"));
}

TEST(tags_are_compared_whole_and_without_case) {
    cog_resource res = make_table_handle();
    insert_one(res, "pt-BR", "tag", "Brasil");
    localization_api->set_language("pt-br");
    CHECK_EQ_STR("Brasil", localization_api->get("tag"));
    CHECK_EQ_STR("pt-br", localization_api->get_language());
    insert_one(res, "PT-br", "tag", "Brasil 2");
    CHECK_EQ_STR("Brasil 2", localization_api->get("tag"));
    localization_api->set_language("pt");
    EXPECT_ERROR("\"tag\": no translation in \"pt\"");
    CHECK_EQ_STR("tag", localization_api->get("tag"));
}

TEST(the_chosen_language_is_given_as_written_until_another_is) {
    test_at_end(clean_up);
    CHECK_EQ_STR("", localization_api->get_language());
    char language[] = "zh-Hant";
    localization_api->set_language(language);
    language[0] = '?';
    CHECK_EQ_STR("zh-Hant", localization_api->get_language());
    localization_api->set_language(localization_api->get_language());
    CHECK_EQ_STR("zh-Hant", localization_api->get_language());
    EXPECT_ERROR("localization_api->set_language: language is NULL");
    localization_api->set_language(nullptr);
    CHECK_EQ_STR("localization_api->set_language: language is NULL", core_api->get_last_error());
    CHECK_EQ_STR("zh-Hant", localization_api->get_language());
}

TEST(a_null_language_key_or_text_inserts_nothing_and_sets_the_last_error) {
    localization_api->set_language("en");
    cog_resource res = make_table_handle();
    insert_one(res, "en", "kept", "kept");
    const cog_translation no_key[] = {{"kept", "changed"}, {nullptr, "text"}};
    const cog_translation no_text[] = {{"kept", "changed"}, {"key", nullptr}};
    EXPECT_ERROR("localization_api->table_insert: language is NULL");
    localization_api->table_insert(res, nullptr, no_key, 1);
    CHECK_EQ_STR("localization_api->table_insert: language is NULL", core_api->get_last_error());
    EXPECT_ERROR("localization_api->table_insert: entries is NULL");
    localization_api->table_insert(res, "en", nullptr, 1);
    CHECK_EQ_STR("localization_api->table_insert: entries is NULL", core_api->get_last_error());
    EXPECT_ERROR("localization_api->table_insert: entries[1].key is NULL");
    localization_api->table_insert(res, "en", no_key, 2);
    CHECK_EQ_STR("localization_api->table_insert: entries[1].key is NULL", core_api->get_last_error());
    EXPECT_ERROR("localization_api->table_insert: entries[1].text is NULL");
    localization_api->table_insert(res, "en", no_text, 2);
    CHECK_EQ_STR("localization_api->table_insert: entries[1].text is NULL", core_api->get_last_error());
    CHECK_EQ_STR("kept", localization_api->get("kept"));
    EXPECT_ERROR("localization_api->get: key is NULL");
    CHECK_EQ_STR("", localization_api->get(nullptr));
    CHECK_EQ_STR("localization_api->get: key is NULL", core_api->get_last_error());
}

TEST(an_insert_into_a_destroyed_table_fails_and_makes_none) {
    localization_api->set_language("en");
    cog_resource res = make_table_handle();
    insert_one(res, "en", "stale", "text");
    destroy_latest_table();
    EXPECT_ERROR("is stale");
    insert_one(res, "en", "stale", "text");
    EXPECT_ERROR("\"stale\": no translation in \"en\"");
    CHECK_EQ_STR("stale", localization_api->get("stale"));
}

enum { items = 64, item_keys = 32 };

static cog_resource shared;
static bool worked[items];

// Fills the shared table, which the first of the items to come makes, and a table of its own, reading each text back
// while the others do the same.
static bool fill_tables(void *, uint32_t item) {
    cog_resource own = core_api->new_resource_id();
    bool right = true;
    for (int i = 0; i < item_keys; i++) {
        char key[32], own_key[32];
        snprintf(key, sizeof key, "shared.%u.%d", (unsigned)item, i);
        snprintf(own_key, sizeof own_key, "own.%u.%d", (unsigned)item, i);
        insert_one(shared, "en", key, own_key);
        insert_one(own, "en", own_key, key);
        const char *text = localization_api->get(key);
        right = right && strcmp(text, own_key) == 0 && strcmp(localization_api->get(own_key), key) == 0;
    }
    localization_api->table_destroy(own);
    worked[item] = right;
    return true;
}

static int fill_from_jobs(void *) {
    localization_api->set_language("en");
    shared = core_api->new_resource_id();
    cog_job job = core_api->job_run(fill_tables, nullptr, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int item = 0; item < items; item++) {
        if (!worked[item]) return 1;
        char key[32];
        snprintf(key, sizeof key, "shared.%d.%d", item, item_keys - 1);
        if (strcmp(localization_api->get(key), key) == 0) return 1;
    }
    return 0;
}

TEST_CHILD(calls_from_jobs) {
    test_register_headless();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, fill_from_jobs, nullptr));
}

TEST(tables_are_filled_and_read_from_many_threads_at_once) {
    struct test_child child;
    SPAWN(calls_from_jobs, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
