// Translations loaded from files, through headless platform's frames, with a file system of the test's own: cog's
// loader of "*.strings.json" and a loader of the test's for a format of its own, when their texts show and are gone,
// which file wins, and what a wrong or a missing file leaves.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// ---- the files

typedef struct file {
    const char *path;
    const char *text;
} file;

static const file *files;
static size_t file_count;

// The path whose read waits for answer_held, and that read once it is made.
static const char *held_path;
static cog_fs_request held_request;

static void answer_read(cog_fs_request request, const char *path) {
    for (size_t i = 0; i < file_count; i++) {
        if (strcmp(files[i].path, path) != 0) continue;
        fs_api->complete_read(request, COG_FS_OK, (cog_bytes){files[i].text, strlen(files[i].text)});
        return;
    }
    fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static void read_file(void *, cog_fs_request request, const char *path) {
    if (held_path && strcmp(held_path, path) == 0) held_request = request;
    else answer_read(request, path);
}

static void stat_file(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void list_files(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void release_file(void *, cog_fs_request) {}

static const cog_fs_reader reader = {read_file, stat_file, list_files, release_file, nullptr};

// ---- the run

static void (*run_checks)(void);

static int run_body(void *) {
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(fs_api->create(&reader, nullptr), "", 0);
    localization_api->set_language("en");
    run_checks();
    return 0;
}

// Runs checks in a child, over headless platform, with those files.
static void run_with_files(const file *with, size_t count, void (*checks)(void)) {
    files = with;
    file_count = count;
    run_checks = checks;
    test_register_headless();
    test_get_apis();
    core_api->set_log_level(COG_LOG_ERROR);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, run_body, nullptr));
}

#define RUN_WITH_FILES(with, checks) run_with_files((with), sizeof(with) / sizeof *(with), (checks))

// Steps until path's load is over, and gives how it ended.
static cog_resource_state settle(const char *path) {
    while (core_api->get_resource_state(path) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return core_api->get_resource_state(path);
}

static cog_resource_state load(const char *path) {
    localization_api->load_translations(path);
    return settle(path);
}

static void unload(const char *path) {
    core_api->resources_unload(&path, 1);
}

// Steps until held_path's read waits.
static void wait_for_held(void) {
    while (!held_request.id) platform_api->test_step();
}

static void answer_held(void) {
    answer_read(held_request, held_path);
    held_path = nullptr;
    held_request = (cog_fs_request){};
}

// A child prints the errors cog logged, and nothing else.
#define CHECK_CHILD(name, errors)                                                                                      \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR(errors, child.output);                                                                            \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- loading

static bool heard_loading, heard_loaded;

// Progress comes with updates.
static void update(void *) {}

static void hear_progress(void *, bool loading, float) {
    if (loading) heard_loading = true;
    else heard_loaded = heard_loading;
}

static void check_languages(void) {
    platform_api->on_update(update, nullptr);
    core_api->on_resource_progress(hear_progress, nullptr);
    held_path = "one.strings.json";
    localization_api->load_translations("one.strings.json");
    wait_for_held();
    CHECK(platform_api->test_step());
    CHECK(heard_loading);
    CHECK(!heard_loaded);
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("one.strings.json"));
    CHECK_EQ_STR("Play", localization_api->get("menu.play"));
    CHECK(platform_api->test_step());
    CHECK(heard_loaded);
    CHECK_EQ_INT(COG_RESOURCE_READY, load("several.strings.json"));
    CHECK_EQ_STR("Quit", localization_api->get("menu.quit"));
    localization_api->set_language("ru");
    CHECK_EQ_STR("Играть", localization_api->get("menu.play"));
    CHECK_EQ_STR("Выйти", localization_api->get("menu.quit"));
}

TEST_CHILD(languages) {
    static const file with[] = {
        {"one.strings.json", "{\"en\": {\"menu.play\": \"Play\"}}"},
        {"several.strings.json", " {\n\t\"ru\" : { \"menu.play\":\"Играть\" , \"menu.quit\":\"Выйти\" },\r\n"
                                 "\"en\":{\"menu.quit\":\"Quit\"}}\n "},
    };
    RUN_WITH_FILES(with, check_languages);
}

TEST(a_file_of_one_language_and_one_of_several_load_and_count_as_loading) {
    CHECK_CHILD(languages, "");
}

static void check_places(void) {
    held_path = "game.strings.json";
    localization_api->load_translations("game.strings.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, load("mod.strings.json"));
    wait_for_held();
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("game.strings.json"));
    CHECK_EQ_STR("mod", localization_api->get("shared"));
    CHECK_EQ_STR("game", localization_api->get("own"));
    // A call for a file loaded already, and a reload, leave its place.
    CHECK_EQ_INT(COG_RESOURCE_READY, load("game.strings.json"));
    core_api->resource_reload("game.strings.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("game.strings.json"));
    CHECK_EQ_STR("mod", localization_api->get("shared"));
    // Its two loads undone, the next one is a new one.
    unload("game.strings.json");
    unload("game.strings.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, load("game.strings.json"));
    CHECK_EQ_STR("game", localization_api->get("shared"));
}

TEST_CHILD(places) {
    static const file with[] = {
        {"game.strings.json", "{\"en\": {\"shared\": \"game\", \"own\": \"game\"}}"},
        {"mod.strings.json", "{\"en\": {\"shared\": \"mod\"}}"},
    };
    RUN_WITH_FILES(with, check_places);
}

TEST(the_file_whose_load_was_asked_for_later_wins_whatever_order_they_finish_in) {
    CHECK_CHILD(places, "");
}

static void check_pending(void) {
    held_path = "slow.strings.json";
    localization_api->load_translations("slow.strings.json");
    wait_for_held();
    CHECK_EQ_STR("slow", localization_api->get("slow"));
    CHECK_EQ_STR("absent", localization_api->get("absent"));
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("slow.strings.json"));
    CHECK_EQ_STR("Slow", localization_api->get("slow"));
    CHECK_EQ_STR("absent", localization_api->get("absent"));
}

TEST_CHILD(pending) {
    static const file with[] = {{"slow.strings.json", "{\"en\": {\"slow\": \"Slow\"}}"}};
    RUN_WITH_FILES(with, check_pending);
}

TEST(a_missing_key_is_logged_only_once_no_file_is_loading) {
    CHECK_CHILD(pending, "ERROR: \"absent\": no translation in \"en\"\n");
}

static void check_unload(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("gone.strings.json"));
    CHECK_EQ_INT(COG_RESOURCE_READY, load("gone.strings.json"));
    unload("gone.strings.json");
    CHECK_EQ_STR("Gone", localization_api->get("gone"));
    unload("gone.strings.json");
    CHECK_EQ_STR("gone", localization_api->get("gone"));
    CHECK_EQ_INT(COG_RESOURCE_READY, load("gone.strings.json"));
    CHECK_EQ_STR("Gone", localization_api->get("gone"));
}

TEST_CHILD(unloaded) {
    static const file with[] = {{"gone.strings.json", "{\"en\": {\"gone\": \"Gone\"}}"}};
    RUN_WITH_FILES(with, check_unload);
}

TEST(a_files_texts_go_with_its_last_unload_and_come_back_with_a_new_load) {
    CHECK_CHILD(unloaded, "ERROR: \"gone\": no translation in \"en\"\n");
}

static file changing[] = {{"kept.strings.json", "{\"en\": {\"first\": \"1\", \"second\": \"2\"}}"}};

static void check_reload(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("kept.strings.json"));
    // Before any get: the reload alone tells that the file was whole.
    changing[0].text = "{\"en\": {\"first\": \"changed\", \"second\": \"changed\"}}";
    core_api->resource_reload("kept.strings.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("kept.strings.json"));
    CHECK_EQ_STR("1", localization_api->get("first"));
    CHECK_EQ_STR("2", localization_api->get("second"));
    // Its texts show while it reloads.
    held_path = "kept.strings.json";
    core_api->resource_reload("kept.strings.json");
    wait_for_held();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("kept.strings.json"));
    CHECK_EQ_STR("1", localization_api->get("first"));
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("kept.strings.json"));
}

TEST_CHILD(reloaded) {
    RUN_WITH_FILES(changing, check_reload);
}

TEST(a_reload_keeps_a_files_table_as_it_is) {
    CHECK_CHILD(reloaded, "");
}

TEST(a_null_file_loads_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("localization_api->load_translations: file is NULL");
    localization_api->load_translations(nullptr);
    CHECK_EQ_STR("localization_api->load_translations: file is NULL", core_api->get_last_error());
}

// ---- cog's loader of JSON

static void check_escapes(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("escapes.strings.json"));
    CHECK_EQ_STR("\"\\/\b\f\n\r\t", localization_api->get("short"));
    CHECK_EQ_STR("A\u00e9\u07ff\u0800\u20ac\uffff!", localization_api->get("units"));
    CHECK_EQ_STR("\U00010000\U0001f600\U0010ffff", localization_api->get("pairs"));
    CHECK_EQ_STR("\\i{food}", localization_api->get("marker"));
    CHECK_EQ_STR("quoted", localization_api->get("a \"key\""));
    CHECK_EQ_STR("last", localization_api->get("twice"));
}

TEST_CHILD(escapes) {
    static const file with[] = {{"escapes.strings.json", "{\"en\": {"
                                 "\"short\": \"\\\"\\\\\\/\\b\\f\\n\\r\\t\","
                                 "\"units\": \"\\u0041\\u00E9\\u07ff\\u0800\\u20aC\\uffff!\","
                                 "\"pairs\": \"\\ud800\\udc00\\uD83D\\uDE00\\udbff\\udfff\","
                                 "\"marker\": \"\\\\i{food}\","
                                 "\"a \\\"key\\\"\": \"quoted\","
                                 "\"twice\": \"first\", \"twice\": \"last\"}}"}};
    RUN_WITH_FILES(with, check_escapes);
}

TEST(jsons_escapes_are_read) {
    CHECK_CHILD(escapes, "");
}

// The errors logged since they were last cleared, each on a line of its own. A test run's loaders run on this thread.
static char errors[1024];

static void keep_error(void *, cog_log_level, const char *message) {
    size_t used = strlen(errors);
    snprintf(errors + used, sizeof errors - used, "%s\n", message);
}

static file wrong[1];

// Loads text as a file of a new name, since cog logs one message once, which must fail with that error.
static void check_wrong(const char *text, const char *error) {
    static int count;
    char path[64], expected[256];
    snprintf(path, sizeof path, "wrong%d.strings.json", count++);
    snprintf(expected, sizeof expected, "\"%s\": %s\n", path, error);
    wrong[0] = (file){path, text};
    errors[0] = '\0';
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load(path));
    CHECK_EQ_STR(expected, errors);
    unload(path);
}

static void check_wrong_files(void) {
    core_api->on_log(keep_error, nullptr);
    check_wrong("", "line 1: expected an object");
    check_wrong("\n\nstrings", "line 3: expected an object");
    check_wrong("[]", "line 1: expected an object");
    check_wrong("{\n\"en\": \"text\"}", "line 2: expected an object");
    check_wrong("{\"en\": {\"left\": \"behind\",\n\"count\": 1}}", "line 2: expected a string");
    check_wrong("{\"en\": {\"left\": \"behind\",\n\"more\": {\"deep\": \"er\"}}}", "line 2: expected a string");
    check_wrong("{\"en\": {\"left\": \"behind\",\n\n}}", "line 3: expected a field's name");
    check_wrong("{\"en\": {\"left\": \"behind\"\n\"more\": \"text\"}}", "line 2: expected , or }");
    check_wrong("{\"en\": {\"left\" \"behind\"}}", "line 1: expected :");
    check_wrong("{\"en\": {\"left\": \"behind\"}}\n{}", "line 2: expected the end of the file");
    check_wrong("{\"en\": {\"left\": \"beh\nind\"}}", "line 1: a string holds a control character");
    static const char *const escapes[] = {"\\x", "\\\n", "\\u12", "\\u12g4", "\\u0000", "\\ud800", "\\ud800\\n",
                                          "\\ud800\\u0041", "\\udc00", "\\ud800\\ud800"}; // the first four are no JSON
    for (size_t i = 0; i < sizeof escapes / sizeof *escapes; i++) {
        char text[64];
        snprintf(text, sizeof text, "{\"en\": {\"left\": \"%s\"}}", escapes[i]);
        check_wrong(text, i < 4 ? "line 1: wrong escape in a string"
                                : "line 1: a string holds \\u0000 or half a surrogate pair");
    }
    errors[0] = '\0';
    CHECK_EQ_STR("left", localization_api->get("left"));
    CHECK_EQ_STR("\"left\": no translation in \"en\"\n", errors);
}

TEST_CHILD(wrong_files) {
    RUN_WITH_FILES(wrong, check_wrong_files);
}

TEST(a_wrong_file_fails_with_its_line_and_leaves_nothing_behind) {
    CHECK_CHILD(wrong_files, "");
}

static void check_cut_files(void) {
    core_api->on_log(keep_error, nullptr);
    static const char whole[] = "{\"en\": {\"left\": \"\\n\\ud83d\\ude00\", \"b\": \"\"}, \"ru\": {}}";
    static char cut[sizeof whole];
    for (size_t size = 0; size < sizeof whole - 1; size++) {
        memcpy(cut, whole, size);
        cut[size] = '\0';
        // Which problem it is depends on where it ends.
        char path[64];
        snprintf(path, sizeof path, "cut%zu.strings.json", size);
        wrong[0] = (file){path, cut};
        errors[0] = '\0';
        CHECK_EQ_INT(COG_RESOURCE_FAILED, load(path));
        CHECK(strstr(errors, ".strings.json\": line 1: "));
        unload(path);
    }
    static char deep[100001];
    memset(deep, '{', sizeof deep - 1);
    check_wrong(deep, "line 1: expected a field's name");
}

TEST_CHILD(cut_files) {
    RUN_WITH_FILES(wrong, check_cut_files);
}

TEST(a_file_that_ends_anywhere_or_nests_deep_fails) {
    CHECK_CHILD(cut_files, "");
}

static void check_missing_and_empty(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("empty.strings.json"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load("none.strings.json"));
}

TEST_CHILD(missing_and_empty) {
    static const file with[] = {{"empty.strings.json", "{}"}};
    RUN_WITH_FILES(with, check_missing_and_empty);
}

TEST(an_empty_object_loads_and_a_missing_file_fails) {
    CHECK_CHILD(missing_and_empty, "ERROR: \"none.strings.json\": file not found\n");
}

// ---- a game's loader of its own format

// Inserts a row at a time: a first line of languages, then a key and its text in each, between tabs.
static void insert_rows(cog_resource res, cog_bytes rows) {
    char text[256], languages[2][8], key[16], texts[2][32];
    snprintf(text, sizeof text, "%.*s", (int)rows.size, (const char *)rows.ptr);
    const char *line = text;
    sscanf(line, "%7s %7s", languages[0], languages[1]);
    while ((line = strchr(line, '\n')) && sscanf(++line, "%15s %31s %31s", key, texts[0], texts[1]) == 3)
        for (int i = 0; i < 2; i++)
            localization_api->table_insert(res, languages[i], &(cog_translation){key, texts[i]}, 1);
}

static void read_more_rows(void *, cog_resource res, cog_file_state, cog_bytes data) {
    insert_rows(res, data);
}

static void load_rows(void *, cog_resource res, const char *, cog_bytes bytes, cog_bytes, bool) {
    insert_rows(res, bytes);
    fs_api->resource_read(res, "more.tsv", read_more_rows, nullptr);
}

static void check_own_loader(void) {
    core_api->loader_register("*.strings.tsv", COG_LOADER_READ_FILE, load_rows, nullptr);
    held_path = "more.tsv";
    localization_api->load_translations("own.strings.tsv");
    wait_for_held();
    // Its first rows are in, and wait for the rest.
    CHECK_EQ_STR("play", localization_api->get("play"));
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("own.strings.tsv"));
    CHECK_EQ_STR("Play", localization_api->get("play"));
    CHECK_EQ_STR("Quit", localization_api->get("quit"));
    CHECK_EQ_STR("Save", localization_api->get("save"));
    localization_api->set_language("de");
    CHECK_EQ_STR("Spielen", localization_api->get("play"));
    CHECK_EQ_STR("Beenden", localization_api->get("quit"));
    CHECK_EQ_STR("Speichern", localization_api->get("save"));
}

TEST_CHILD(own_loader) {
    static const file with[] = {
        {"own.strings.tsv", "en\tde\nplay\tPlay\tSpielen\nquit\tQuit\tBeenden\n"},
        {"more.tsv", "en\tde\nsave\tSave\tSpeichern\n"},
    };
    RUN_WITH_FILES(with, check_own_loader);
}

TEST(a_games_loader_inserts_a_row_at_a_time_and_none_shows_before_all_do) {
    CHECK_CHILD(own_loader, "");
}

static bool loads_again;

// Loads the pack again as its first load is destroyed, before the table under it is, as another thread might.
static void destroy_header(void *) {
    if (!loads_again) return;
    loads_again = false;
    load("again.pack");
}

static const cog_resource_type header_type = {.name = "pack header", .destroy = destroy_header};

static void load_pack(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static int header;
    core_api->resource_put(res, &header_type, &header, COG_RESOURCE_READY, "load_pack");
    localization_api->table_insert(core_api->resource_id("again.pack#strings"), "en",
                                   &(cog_translation){"again", "Again"}, 1);
}

static void check_load_while_destroying(void) {
    core_api->loader_register("*.pack", 0, load_pack, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, load("again.pack"));
    loads_again = true;
    unload("again.pack");
    CHECK(!loads_again);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("again.pack"));
    CHECK_EQ_STR("Again", localization_api->get("again"));
}

TEST_CHILD(loaded_while_destroying) {
    static const file with[] = {{"unused", ""}};
    RUN_WITH_FILES(with, check_load_while_destroying);
}

TEST(a_load_that_overtakes_the_last_ones_destroying_keeps_its_texts) {
    CHECK_CHILD(loaded_while_destroying, "");
}
