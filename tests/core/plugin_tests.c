// The registry: registering runs the plugin constructor at once with what is there, which it keeps, wraps, replaces or
// drops; a get matches the major and at least the minor, the patch ignored; a miss is NULL and logs nothing; the
// entries grow with the names; and gets from jobs once the engine runs. Each test's body runs in a SPAWNed child, a
// fresh process, since the registry has no reset.

#include "test.h"

#include "cog.h"

#include <stdio.h>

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
static const void *given_current;
static uint32_t given_version;
static int constructed;

static void *construct_first(const void *current, uint32_t *out_version) {
    given_current = current;
    given_version = *out_version;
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

static void *construct_wrapping(const void *current, uint32_t *out_version) {
    given_current = current;
    given_version = *out_version;
    wrapped = current;
    *out_version = COG_VERSION_NUM(1, 2, 0);
    return (void *)&wrapping;
}

static void *construct_keeping(const void *current, uint32_t *out_version) {
    given_current = current;
    given_version = *out_version;
    return (void *)current;
}

static void *construct_dropping(const void *current, uint32_t *out_version) {
    given_current = current;
    given_version = *out_version;
    *out_version = GREETER_API_VERSION;
    return nullptr;
}

TEST_CHILD(registers_and_gets) {
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
    given_current = &first;
    given_version = 99;
    cog_plugin_register(GREETER_API, construct_first);
    CHECK_EQ_INT(1, constructed);
    CHECK_EQ_PTR(nullptr, given_current);
    CHECK_EQ_UINT(0, given_version);
    const greeter_api *got = cog_plugin_get(GREETER_API, GREETER_API_VERSION);
    CHECK_EQ_PTR(&first, got);
    CHECK_EQ_INT(1, got->greet());
}

TEST(a_registered_api_is_got_by_its_name_and_its_constructor_ran_at_once_with_nothing_there) {
    CHECK_CHILD_PASSED(registers_and_gets);
}

TEST_CHILD(overrides) {
    cog_plugin_register(GREETER_API, construct_first);
    const greeter_api *before = cog_plugin_get(GREETER_API, GREETER_API_VERSION);
    cog_plugin_register(GREETER_API, construct_wrapping);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_UINT(GREETER_API_VERSION, given_version);
    const greeter_api *after = cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 2, 0));
    CHECK_EQ_PTR(&wrapping, after);
    CHECK_EQ_INT(11, after->greet());
    CHECK_EQ_PTR(&first, before);
    CHECK_EQ_INT(1, before->greet());
}

TEST(a_later_constructor_is_given_the_api_there_with_its_version_and_what_it_returns_takes_its_place) {
    CHECK_CHILD_PASSED(overrides);
}

TEST_CHILD(keeps) {
    cog_plugin_register(GREETER_API, construct_first);
    cog_plugin_register(GREETER_API, construct_keeping);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
}

TEST(a_constructor_returning_what_it_was_given_with_its_version_as_given_keeps_it) {
    CHECK_CHILD_PASSED(keeps);
}

TEST_CHILD(drops) {
    cog_plugin_register(GREETER_API, construct_first);
    cog_plugin_register(GREETER_API, construct_dropping);
    CHECK_EQ_PTR(&first, given_current);
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, 0));
    cog_plugin_register(GREETER_API, construct_keeping);
    CHECK_EQ_PTR(nullptr, given_current);
    CHECK_EQ_UINT(0, given_version);
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
}

TEST(a_constructor_returning_null_drops_the_api_and_the_next_is_given_nothing_with_version_0) {
    CHECK_CHILD_PASSED(drops);
}

TEST_CHILD(matches_versions) {
    cog_plugin_register(GREETER_API, construct_first); // 1.2.3
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 0, 0)));
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 1, 999)));
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 2, 0)));
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 2, 999)));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, COG_VERSION_NUM(1, 3, 0)));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, COG_VERSION_NUM(0, 2, 3)));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, COG_VERSION_NUM(2, 0, 0)));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, 0));
}

TEST(a_get_matches_the_same_major_with_a_minor_at_least_the_one_asked_and_ignores_the_patch) {
    CHECK_CHILD_PASSED(matches_versions);
}

TEST_CHILD(misses) {
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
    cog_plugin_register(GREETER_API, construct_first);
    CHECK_EQ_PTR(nullptr, cog_plugin_get("game.unknown", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_plugin_get("game.greeter.", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_plugin_get("game.greete", GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(nullptr, GREETER_API_VERSION));
    CHECK_EQ_PTR(nullptr, cog_plugin_get(GREETER_API, COG_VERSION_NUM(2, 0, 0)));
    CHECK_EQ_STR("", cog_get_last_error());
}

TEST(a_miss_returns_null_logs_nothing_and_sets_no_error) {
    CHECK_CHILD_PASSED(misses);
}

TEST_CHILD(registers_null) {
    cog_plugin_register(GREETER_API, construct_first);
    cog_plugin_register(nullptr, construct_dropping);
    CHECK_EQ_STR("cog_plugin_register: name is NULL", cog_get_last_error());
    cog_plugin_register(GREETER_API, nullptr);
    CHECK_EQ_STR("cog_plugin_register: constructor is NULL", cog_get_last_error());
    CHECK_EQ_PTR(&first, cog_plugin_get(GREETER_API, GREETER_API_VERSION));
}

TEST(registering_a_null_name_or_constructor_does_nothing_and_reports_it) {
    struct test_child child;
    SPAWN(registers_null, &child);
    CHECK_EQ_STR("ERROR: cog_plugin_register: name is NULL\nERROR: cog_plugin_register: constructor is NULL\n",
                 child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// Many apis, each a slot of its own, registered under names written into one buffer, which the registry copies.
enum { many = 1000 };

static int slots[many];
static int next_slot;

static void *construct_next_slot(const void *, uint32_t *out_version) {
    *out_version = COG_VERSION_NUM(1, 0, 0);
    return &slots[next_slot++];
}

static void name_of(char (*name)[32], int i) {
    snprintf(*name, sizeof *name, "game.api.%d", i);
}

TEST_CHILD(grows) {
    char name[32];
    for (int i = 0; i < many; i++) {
        name_of(&name, i);
        cog_plugin_register(name, construct_next_slot);
    }
    for (int i = 0; i < many; i++) {
        name_of(&name, i);
        CHECK_EQ_PTR(&slots[i], cog_plugin_get(name, COG_VERSION_NUM(1, 0, 0)));
    }
}

TEST(the_entries_grow_with_the_names_with_no_limit_and_the_names_are_copied) {
    CHECK_CHILD_PASSED(grows);
}

// Each item gets the api, from the workers where there are some.
enum { items = 64 };

static const void *got_by_item[items];

static bool get_in_item(void *, uint32_t index) {
    got_by_item[index] = cog_plugin_get(GREETER_API, GREETER_API_VERSION);
    return true;
}

static void check_gets_from_jobs(void) {
    cog_job job = cog_job_run(get_in_item, nullptr, items, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    for (int i = 0; i < items; i++) CHECK_EQ_PTR(&first, got_by_item[i]);
}

static int body_getting_from_jobs(void *) {
    check_gets_from_jobs();
    return 0;
}

TEST_CHILD(gets_from_jobs) {
    cog_plugin_register(GREETER_API, construct_first);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_getting_from_jobs,
                                 nullptr));
}

TEST(jobs_get_the_apis_registered_before_cog_test_run) {
    struct test_child child;
    SPAWN(gets_from_jobs, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
