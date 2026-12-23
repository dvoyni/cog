// The registry: registering runs the API constructor at once with its payload and what is there, which it keeps, wraps,
// replaces or drops; a get matches the major and at least the minor, the patch ignored; a miss is NULL and logs
// nothing; the entries grow with the names; lifetimes, each phase of every one run in its order; gets from jobs once
// the engine runs; folders of carried files, joined with the current folder at the call and given back in order; and
// loaders registered by pattern before cog_test_run and from jobs after it, Resources' own tests checking their rules.
// Each test's body runs in a SPAWNed child, a fresh process, since the registry has no reset, those running the engine
// on headless.

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#elif !defined(__wasm__)
#include <unistd.h>
#endif

// What a child wrote when it passed: nothing, cog's console included, so nothing was logged.
#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// A game's api, as it would write one: a struct of functions and its version.
typedef struct greeter_api {
    int (*greet)(void);
} greeter_api;

#define GREETER_API "game.greeter"
#define GREETER_API_VERSION COG_VERSION_NUM(1, 2, 3)

static int greet_first(void) {
    return 1;
}

static const greeter_api first = {greet_first};

// What each constructor was last given.
static const void *given_payload, *given_current;
static uint32_t given_version;
static int constructed;

static void note_given(const void *payload, const void *current, uint32_t version) {
    given_payload = payload;
    given_current = current;
    given_version = version;
}

static void *construct_first(void *payload, const void *current, uint32_t *out_version) {
    note_given(payload, current, *out_version);
    constructed++;
    *out_version = GREETER_API_VERSION;
    return (void *)&first;
}

// A wrapper: calls into what it wraps, kept in a static of its own, and adds to it.
static const greeter_api *wrapped;

static int greet_wrapping(void) {
    return wrapped->greet() + 10;
}

static const greeter_api wrapping = {greet_wrapping};

static void *construct_wrapping(void *payload, const void *current, uint32_t *out_version) {
    note_given(payload, current, *out_version);
    wrapped = current;
    *out_version = COG_VERSION_NUM(1, 2, 0);
    return (void *)&wrapping;
}

static void *construct_keeping(void *payload, const void *current, uint32_t *out_version) {
    note_given(payload, current, *out_version);
    return (void *)current;
}

static void *construct_dropping(void *payload, const void *current, uint32_t *out_version) {
    note_given(payload, current, *out_version);
    *out_version = GREETER_API_VERSION;
    return nullptr;
}

TEST_CHILD(registers_and_gets) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, GREETER_API_VERSION));
    given_current = &first;
    given_version = 99;
    cog_api_register(GREETER_API, construct_first, nullptr);
    CHECK_EQ_INT(1, constructed);
    CHECK_EQ_PTR(nullptr, given_current);
    CHECK_EQ_UINT(0, given_version);
    const greeter_api *got = cog_api_get(GREETER_API, GREETER_API_VERSION);
    CHECK_EQ_PTR(&first, got);
    CHECK_EQ_INT(1, got->greet());
}

TEST(a_registered_api_is_got_by_its_name_and_its_constructor_ran_at_once_with_nothing_there) {
    CHECK_CHILD_PASSED(registers_and_gets);
}

TEST_CHILD(overrides) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr);
    const greeter_api *before = cog_api_get(GREETER_API, GREETER_API_VERSION);
    cog_api_register(GREETER_API, construct_wrapping, nullptr);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_UINT(GREETER_API_VERSION, given_version);
    const greeter_api *after = cog_api_get(GREETER_API, COG_VERSION_NUM(1, 2, 0));
    CHECK_EQ_PTR(&wrapping, after);
    CHECK_EQ_INT(11, after->greet());
    CHECK_EQ_PTR(&first, before);
    CHECK_EQ_INT(1, before->greet());
}

TEST(a_later_constructor_is_given_the_api_there_with_its_version_and_what_it_returns_takes_its_place) {
    CHECK_CHILD_PASSED(overrides);
}

TEST_CHILD(keeps) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr);
    cog_api_register(GREETER_API, construct_keeping, nullptr);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, GREETER_API_VERSION));
}

TEST(a_constructor_returning_what_it_was_given_with_its_version_as_given_keeps_it) {
    CHECK_CHILD_PASSED(keeps);
}

TEST_CHILD(drops) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr);
    cog_api_register(GREETER_API, construct_dropping, nullptr);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, 0));
    cog_api_register(GREETER_API, construct_keeping, nullptr);
    CHECK_EQ_PTR(nullptr, given_current);
    CHECK_EQ_UINT(0, given_version);
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, GREETER_API_VERSION));
}

TEST(a_constructor_returning_null_drops_the_api_and_the_next_is_given_nothing_with_version_0) {
    CHECK_CHILD_PASSED(drops);
}

// Registers constructor with a payload no other call gives, which it must be given.
static void check_giving_payload(cog_api_constructor constructor) {
    static char payloads[8], *next = payloads;
    void *payload = next++;
    cog_api_register(GREETER_API, constructor, payload);
    CHECK_EQ_PTR(payload, given_payload);
}

TEST_CHILD(gives_payloads) {
    cog_plugin_register_builtins();
    test_get_apis();
    check_giving_payload(construct_first);
    check_giving_payload(construct_wrapping);
    check_giving_payload(construct_keeping);
    CHECK_EQ_PTR(&wrapping, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 2, 0)));
    check_giving_payload(construct_first); // replaces the wrapper
    CHECK_EQ_PTR(&wrapping, given_current);
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, GREETER_API_VERSION));
    check_giving_payload(construct_dropping);
    cog_api_register(GREETER_API, construct_first, nullptr);
    CHECK_EQ_PTR(nullptr, given_payload);
}

TEST(a_constructor_is_given_the_payload_it_was_registered_with_whether_it_wraps_keeps_replaces_or_drops) {
    CHECK_CHILD_PASSED(gives_payloads);
}

TEST_CHILD(matches_versions) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr); // 1.2.3
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 0, 0)));
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 1, 999)));
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 2, 0)));
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 2, 999)));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, COG_VERSION_NUM(1, 3, 0)));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, COG_VERSION_NUM(0, 2, 3)));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, COG_VERSION_NUM(2, 0, 0)));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, 0));
}

TEST(a_get_matches_the_same_major_with_a_minor_at_least_the_one_asked_and_ignores_the_patch) {
    CHECK_CHILD_PASSED(matches_versions);
}

TEST_CHILD(misses) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, GREETER_API_VERSION));
    cog_api_register(GREETER_API, construct_first, nullptr);
    CHECK_EQ_PTR(nullptr, cog_api_get("game.unknown", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_api_get("game.greeter.", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_api_get("game.greete", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_api_get(nullptr, GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_api_get(GREETER_API, COG_VERSION_NUM(2, 0, 0)));
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(a_miss_returns_null_logs_nothing_and_sets_no_error) {
    CHECK_CHILD_PASSED(misses);
}

TEST_CHILD(registers_null) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr);
    cog_api_register(nullptr, construct_dropping, nullptr);
    CHECK_EQ_STR("cog_api_register: name is NULL", core_api->get_last_error());
    cog_api_register(GREETER_API, nullptr, nullptr);
    CHECK_EQ_STR("cog_api_register: constructor is NULL", core_api->get_last_error());
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, GREETER_API_VERSION));
}

TEST(registering_a_null_name_or_constructor_does_nothing_and_reports_it) {
    struct test_child child;
    SPAWN(registers_null, &child);
    CHECK_EQ_STR("ERROR: cog_api_register: name is NULL\nERROR: cog_api_register: constructor is NULL\n",
                 child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// Many apis of one constructor, each its payload, a slot of its own, registered under names written into one buffer,
// which the registry copies.
enum { many = 1000 };

static int slots[many];

static void *construct_from_payload(void *payload, const void *, uint32_t *out_version) {
    *out_version = COG_VERSION_NUM(1, 0, 0);
    return payload;
}

static void name_of(char (*name)[32], int i) {
    snprintf(*name, sizeof *name, "game.api.%d", i);
}

TEST_CHILD(grows) {
    cog_plugin_register_builtins();
    test_get_apis();
    char name[32];
    for (int i = 0; i < many; i++) {
        name_of(&name, i);
        cog_api_register(name, construct_from_payload, &slots[i]);
    }
    for (int i = 0; i < many; i++) {
        name_of(&name, i);
        CHECK_EQ_PTR(&slots[i], cog_api_get(name, COG_VERSION_NUM(1, 0, 0)));
    }
}

TEST(the_entries_grow_with_the_names_with_no_limit_and_the_names_are_copied) {
    CHECK_CHILD_PASSED(grows);
}

// Each item gets the api, from the workers where there are some.
enum { items = 64 };

static const void *got_by_item[items];

static bool get_in_item(void *, uint32_t index) {
    got_by_item[index] = cog_api_get(GREETER_API, GREETER_API_VERSION);
    return true;
}

static void check_gets_from_jobs(void) {
    cog_job job = core_api->job_run(get_in_item, nullptr, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int i = 0; i < items; i++) CHECK_EQ_PTR(&first, got_by_item[i]);
}

static int body_getting_from_jobs(void *) {
    check_gets_from_jobs();
    return 0;
}

TEST_CHILD(gets_from_jobs) {
    test_register_headless();
    test_get_apis();
    cog_api_register(GREETER_API, construct_first, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, body_getting_from_jobs, nullptr));
}

TEST(jobs_get_the_apis_registered_before_cog_test_run) {
    struct test_child child;
    SPAWN(gets_from_jobs, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- lifetimes

// The functions called, in order, each as its phase's first letter, S for shutdown, and its plugin's payload.
static char called[2 * many + 1];
static size_t called_length;

static void note_call(char phase, void *payload) {
    called[called_length++] = phase;
    called[called_length++] = *(const char *)payload;
    called[called_length] = '\0';
}

static void note_init(void *payload) {
    note_call('i', payload);
}

static void note_frame(void *payload) {
    note_call('f', payload);
}

static uint64_t updates_given;

static void note_between_updates(void *payload, uint64_t updates) {
    note_call('b', payload);
    updates_given = updates;
}

static void note_suspend(void *payload) {
    note_call('s', payload);
}

static void note_resume(void *payload) {
    note_call('r', payload);
}

static void note_shutdown(void *payload) {
    note_call('S', payload);
}

static const cog_plugin_lifetime noting_lifetime = {
    note_init, note_frame, note_between_updates, note_suspend, note_resume, note_shutdown,
};

// How many updates check_phase says have run, more than 32 bits hold.
constexpr uint64_t updates_run = (uint64_t)UINT32_MAX + 1;

// Runs phase, checking it called expected, and nothing else.
static void check_phase(const char *expected, cog_plugin_phase phase) {
    called_length = 0;
    called[0] = '\0';
    cog_plugin_run_phase(phase, updates_run);
    CHECK_EQ_STR(expected, called);
}

TEST_CHILD(runs_phases_in_order) {
    cog_core_builtin_register();
    test_get_apis();
    check_phase("", COG_PLUGIN_INIT);
    cog_plugin_register_lifetime(&noting_lifetime, "1");
    cog_plugin_register_lifetime(&noting_lifetime, "2");
    cog_plugin_register_lifetime(&noting_lifetime, "3");
    check_phase("i1i2i3", COG_PLUGIN_INIT);
    check_phase("f1f2f3", COG_PLUGIN_FRAME);
    CHECK_EQ_UINT(0, updates_given);
    check_phase("b1b2b3", COG_PLUGIN_BETWEEN_UPDATES);
    CHECK_EQ_UINT(updates_run, updates_given);
    check_phase("s3s2s1", COG_PLUGIN_SUSPEND);
    check_phase("r1r2r3", COG_PLUGIN_RESUME);
    check_phase("S3S2S1", COG_PLUGIN_SHUTDOWN);
}

TEST(init_frame_between_updates_and_resume_run_in_the_order_registered_and_suspend_and_shutdown_in_reverse_each_with_its_payload) {
    CHECK_CHILD_PASSED(runs_phases_in_order);
}

TEST_CHILD(copies_lifetimes) {
    cog_core_builtin_register();
    test_get_apis();
    cog_plugin_lifetime lifetime = {.init = note_init, .between_updates = note_between_updates,
                                    .suspend = note_suspend};
    cog_plugin_register_lifetime(&lifetime, "1");
    lifetime = (cog_plugin_lifetime){.frame = note_frame, .resume = note_resume, .shutdown = note_shutdown};
    cog_plugin_register_lifetime(&lifetime, "2");
    lifetime = (cog_plugin_lifetime){};
    cog_plugin_register_lifetime(&lifetime, "3");
    check_phase("i1", COG_PLUGIN_INIT);
    check_phase("f2", COG_PLUGIN_FRAME);
    check_phase("b1", COG_PLUGIN_BETWEEN_UPDATES);
    check_phase("s1", COG_PLUGIN_SUSPEND);
    check_phase("r2", COG_PLUGIN_RESUME);
    check_phase("S2", COG_PLUGIN_SHUTDOWN);
}

TEST(a_lifetime_is_copied_and_its_null_fields_are_not_called) {
    CHECK_CHILD_PASSED(copies_lifetimes);
}

// A plugin of the greeter's, with a lifetime.
static void register_greeter(cog_api_constructor constructor, void *payload) {
    cog_api_register(GREETER_API, constructor, nullptr);
    cog_plugin_register_lifetime(&noting_lifetime, payload);
}

TEST_CHILD(runs_a_replaced_plugin) {
    cog_core_builtin_register();
    test_get_apis();
    register_greeter(construct_wrapping, "1");
    register_greeter(construct_first, "2");
    CHECK_EQ_PTR(&first, cog_api_get(GREETER_API, GREETER_API_VERSION));
    check_phase("i1i2", COG_PLUGIN_INIT);
    cog_api_register(GREETER_API, construct_dropping, nullptr);
    check_phase("f1f2", COG_PLUGIN_FRAME);
    check_phase("S2S1", COG_PLUGIN_SHUTDOWN);
}

TEST(two_plugins_of_one_api_both_have_their_lifetimes_run_and_so_does_one_whose_api_was_dropped) {
    CHECK_CHILD_PASSED(runs_a_replaced_plugin);
}

TEST_CHILD(grows_lifetimes) {
    cog_core_builtin_register();
    test_get_apis();
    static char expected[2 * many + 1];
    for (int i = 0; i < many; i++) {
        static const char digits[] = "0123456789";
        const char *digit = &digits[i % 10];
        cog_plugin_register_lifetime(&noting_lifetime, (void *)digit);
        expected[2 * i] = 'f';
        expected[2 * i + 1] = *digit;
    }
    check_phase(expected, COG_PLUGIN_FRAME);
}

TEST(the_lifetimes_grow_with_the_plugins_with_no_limit) {
    CHECK_CHILD_PASSED(grows_lifetimes);
}

TEST_CHILD(refuses_a_null_lifetime_and_an_unknown_phase) {
    cog_core_builtin_register();
    test_get_apis();
    cog_plugin_register_lifetime(&noting_lifetime, "1");
    cog_plugin_register_lifetime(nullptr, "2");
    CHECK_EQ_STR("cog_plugin_register_lifetime: lifetime is NULL", core_api->get_last_error());
    check_phase("i1", COG_PLUGIN_INIT);
    check_phase("", (cog_plugin_phase)6);
    CHECK_EQ_STR("cog_plugin_run_phase: phase is 6, none of cog_plugin_phase's", core_api->get_last_error());
}

TEST(a_null_lifetime_or_an_unknown_phase_does_nothing_and_reports_it) {
    struct test_child child;
    SPAWN(refuses_a_null_lifetime_and_an_unknown_phase, &child);
    CHECK_EQ_STR("ERROR: cog_plugin_register_lifetime: lifetime is NULL\n"
                 "ERROR: cog_plugin_run_phase: phase is 6, none of cog_plugin_phase's\n",
                 child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- folders of carried files

enum { path_size = 4096 };

// folder's path in the current folder, "/" between names, as the registry gives it; folder alone on the web.
static const char *join_with_current_folder(const char *folder) {
    static char path[path_size];
    char current[path_size - 64] = "";
#if defined(_WIN32)
    wchar_t wide[path_size];
    GetCurrentDirectoryW(path_size, wide);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, current, sizeof current, nullptr, nullptr);
    for (char *c = current; *c; c++)
        if (*c == '\\') *c = '/';
#elif !defined(__wasm__)
    if (!getcwd(current, sizeof current)) return "no current folder";
#endif
    size_t length = strlen(current);
    bool slash = length > 0 && current[length - 1] != '/';
    snprintf(path, sizeof path, "%s%s%s", current, slash ? "/" : "", folder);
    return path;
}

static void go_to_the_folder_above(void) {
#if defined(_WIN32)
    CHECK(SetCurrentDirectoryW(L".."));
#elif !defined(__wasm__)
    CHECK_EQ_INT(0, chdir(".."));
#endif
}

TEST_CHILD(registers_folders) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_PTR(nullptr, cog_plugin_get_files(0));
    char folder[32] = "files", first_path[path_size];
    snprintf(first_path, sizeof first_path, "%s", join_with_current_folder("files"));
    cog_plugin_register_files(folder);
    strcpy(folder, "other"); // copied
    const char *got = cog_plugin_get_files(0);
    CHECK_EQ_STR(first_path, got);
    CHECK_EQ_PTR(nullptr, cog_plugin_get_files(1));

    // One registered stays where the current folder was then; the next is in the one it is now.
    go_to_the_folder_above();
    cog_plugin_register_files("plugins/steam/files/");
    CHECK_EQ_PTR(got, cog_plugin_get_files(0));
    CHECK_EQ_STR(first_path, got);
    CHECK_EQ_STR(join_with_current_folder("plugins/steam/files"), cog_plugin_get_files(1));

    char name[32];
    for (int i = 2; i < many; i++) {
        name_of(&name, i);
        cog_plugin_register_files(name);
    }
    for (int i = 2; i < many; i++) {
        name_of(&name, i);
        CHECK_EQ_STR(join_with_current_folder(name), cog_plugin_get_files((uint32_t)i));
    }
    CHECK_EQ_PTR(got, cog_plugin_get_files(0));
    CHECK_EQ_PTR(nullptr, cog_plugin_get_files(many));
    CHECK_EQ_PTR(nullptr, cog_plugin_get_files(UINT32_MAX));
}

TEST(a_registered_folder_is_joined_with_the_current_folder_at_the_call_and_given_in_the_order_registered) {
    CHECK_CHILD_PASSED(registers_folders);
}

TEST_CHILD(registers_bad_folders) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_files(nullptr);
    CHECK_EQ_STR("cog_plugin_register_files: folder is NULL", core_api->get_last_error());
    cog_plugin_register_files("");
    CHECK_EQ_STR("cog_plugin_register_files: folder is empty", core_api->get_last_error());
    // Each absolute on one system is refused on every one.
    cog_plugin_register_files("/files");
    CHECK_EQ_STR("cog_plugin_register_files: \"/files\": the folder may not be absolute", core_api->get_last_error());
    cog_plugin_register_files("\\files");
    cog_plugin_register_files("C:/files");
    CHECK_EQ_PTR(nullptr, cog_plugin_get_files(0));
}

TEST(registering_a_null_empty_or_absolute_folder_does_nothing_and_reports_it) {
    struct test_child child;
    SPAWN(registers_bad_folders, &child);
    CHECK_EQ_STR("ERROR: cog_plugin_register_files: folder is NULL\n"
                 "ERROR: cog_plugin_register_files: folder is empty\n"
                 "ERROR: cog_plugin_register_files: \"/files\": the folder may not be absolute\n"
                 "ERROR: cog_plugin_register_files: \"\\files\": the folder may not be absolute\n"
                 "ERROR: cog_plugin_register_files: \"C:/files\": the folder may not be absolute\n",
                 child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- loaders

TEST_CHILD(matches_without_and_with_core) {
    cog_plugin_loader loader;
    char tie[256] = "";
    CHECK(!cog_plugin_match_loader("a.txt", &loader, tie, sizeof tie));
    cog_core_builtin_register();
    CHECK(cog_plugin_match_loader("a.txt", &loader, tie, sizeof tie));
    CHECK(loader.fn == cog_data_load);
    CHECK(loader.read_file);
    CHECK_EQ_STR("", tie);
}

TEST(core_s_register_function_registers_the_loader_of_every_other_id_and_before_it_there_is_none) {
    CHECK_CHILD_PASSED(matches_without_and_with_core);
}

// Which loader each id reached: its payload, or -1 for none yet.
enum { loader_ids = 64 };

static _Atomic int reached[loader_ids];

// Notes its payload for the id's last character's index into reached, "a" 0 on, and creates the id as CPU data.
static void note_loader(void *payload, cog_resource res, const char *id, cog_bytes, bool) {
    reached[id[strlen(id) - 1] - 'a'] = (int)(intptr_t)payload;
    core_api->data_create(res, (cog_bytes){"x", 1});
}

// Runs frames' background steps, which the workers do where there are some, until id is no longer pending, however
// long that takes, and gives its state.
static cog_resource_state settle(const char *id) {
    cog_resource_state state;
    while ((state = core_api->get_resource_state(id)) == COG_RESOURCE_PENDING) cog_job_run_background(nullptr);
    return state;
}

// Loads id and gives the loader's payload it reached once it settled ready, or -1.
static int load_payload(const char *id) {
    reached[id[strlen(id) - 1] - 'a'] = -1;
    core_api->resources_load(&id, 1);
    int by = settle(id) == COG_RESOURCE_READY ? reached[id[strlen(id) - 1] - 'a'] : -1;
    core_api->resources_unload(&id, 1);
    return by;
}

static void check_loading_early(void) {
    CHECK_EQ_INT(1, load_payload("early/a"));
    CHECK_EQ_INT(2, load_payload("early/x.dat/b"));
}

static int body_loading_early(void *) {
    check_loading_early();
    return 0;
}

TEST_CHILD(registers_loaders_early) {
    test_register_headless();
    test_get_apis();
    cog_plugin_register_loader("early/*", false, note_loader, (void *)1);
    cog_plugin_register_loader("early/x.dat/*", false, note_loader, (void *)2);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, body_loading_early, nullptr));
}

// What a child running the engine wrote when it passed: cog's start line alone, so nothing else was logged.
#define CHECK_RUNNING_CHILD_PASSED(name)                                                                               \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK(strncmp(child.output, "INFO: cog ", strlen("INFO: cog ")) == 0);                                        \
        CHECK_EQ_PTR(child.output + strlen(child.output) - 1, strchr(child.output, '\n'));                             \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

TEST(loaders_registered_before_cog_test_run_load_their_ids_after_the_most_specific_winning) {
    CHECK_RUNNING_CHILD_PASSED(registers_loaders_early);
}

// Each item registers, or removes, the loader of "jobs/<letter>*" with its index as payload.
static bool register_in_item(void *, uint32_t index) {
    char pattern[16];
    snprintf(pattern, sizeof pattern, "jobs/%c*", 'a' + (int)index);
    cog_plugin_register_loader(pattern, false, note_loader, (void *)(intptr_t)(index + 1));
    return true;
}

static bool remove_in_item(void *, uint32_t index) {
    char pattern[16];
    snprintf(pattern, sizeof pattern, "jobs/%c*", 'a' + (int)index);
    cog_plugin_register_loader(pattern, false, nullptr, nullptr);
    return true;
}

static void run_items(bool (*fn)(void *, uint32_t)) {
    cog_job job = core_api->job_run(fn, nullptr, 26, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

static void check_registering_from_jobs(void) {
    cog_plugin_register_loader("jobs/*", false, note_loader, (void *)100);
    run_items(register_in_item);
    char id[16];
    for (int i = 0; i < 26; i++) {
        snprintf(id, sizeof id, "jobs/%c/%c", 'a' + i, 'a' + i);
        CHECK_EQ_INT(i + 1, load_payload(id));
    }
    run_items(remove_in_item);
    for (int i = 0; i < 26; i++) {
        snprintf(id, sizeof id, "jobs/%c/again/%c", 'a' + i, 'a' + i);
        CHECK_EQ_INT(100, load_payload(id));
    }
}

static int body_registering_from_jobs(void *) {
    check_registering_from_jobs();
    return 0;
}

TEST_CHILD(registers_loaders_from_jobs) {
    test_register_headless();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, body_registering_from_jobs, nullptr));
}

TEST(loaders_registered_and_removed_from_jobs_after_cog_test_run_load_their_ids) {
    CHECK_RUNNING_CHILD_PASSED(registers_loaders_from_jobs);
}
