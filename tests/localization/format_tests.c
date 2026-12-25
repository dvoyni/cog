// Values put in a text by their number: their order, what passes through as it is, what a wrong text shows and logs,
// and where the string lives. The harness fails a test on any error it does not expect. A wrong text is logged once in
// a process, so each test has wrong texts of its own.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// What format gives text with the values listed.
#define FORMAT(text, ...)                                                                                              \
    localization_api->format((text), (const char *const[]){__VA_ARGS__},                                               \
                             sizeof((const char *const[]){__VA_ARGS__}) / sizeof(const char *))

TEST(a_text_puts_the_values_in_its_own_order_repeats_them_and_leaves_some_out) {
    CHECK_EQ_STR("Ada gained 3.", FORMAT("{0} gained {1}.", "Ada", "3"));
    CHECK_EQ_STR("3: Ada", FORMAT("{1}: {0}", "Ada", "3"));
    CHECK_EQ_STR("Ada, Ada!", FORMAT("{0}, {0}!", "Ada", "3"));
    CHECK_EQ_STR("3", FORMAT("{1}", "Ada", "3"));
    CHECK_EQ_STR("k", FORMAT("{10}", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k"));
    CHECK_EQ_STR("Ada3", FORMAT("{ 0 }{\t1\n}", "Ada", "3"));
    CHECK_EQ_STR("[]", FORMAT("[{0}]", ""));
    CHECK_EQ_STR("l'Ада", FORMAT("l'{0}", "Ада"));
}

TEST(braces_that_hold_no_number_first_stay_as_written) {
    CHECK_EQ_STR("\\i{food} 3 \\l{ja}", FORMAT("\\i{food} {0} \\l{ja}", "3"));
    CHECK_EQ_STR("\\i{2x} {} {-1} { 3", FORMAT("\\i{2x} {} {-1} { {0}", "3"));
    CHECK_EQ_STR("{name 3}} {", FORMAT("{name {0}}} {", "3"));
}

TEST(a_markers_name_comes_from_a_value_its_braces_kept) {
    CHECK_EQ_STR("\\i{food}: 3", FORMAT("\\i{0}: {1}", "food", "3"));
    CHECK_EQ_STR("3\\l{ja}x\\l{}", FORMAT("{0}\\l{ 1 }x\\l{}", "3", "ja"));
    // A backslash of its own before the marker, and one before a letter that starts none.
    CHECK_EQ_STR("\\\\\\i{food}", FORMAT("\\\\\\i{0}", "food"));
    CHECK_EQ_STR("\\\\ifood", FORMAT("\\\\i{0}", "food"));
    CHECK_EQ_STR("ifood \\nfood", FORMAT("i{0} \\n{0}", "food"));
}

TEST(a_value_is_never_read_for_placeholders) {
    CHECK_EQ_STR("{0} {1} {9} \\", FORMAT("{0} {1}", "{0}", "{1} {9} \\"));
    CHECK_EQ_STR("{0}", FORMAT("{{0}}", "0"));
}

TEST(a_text_with_no_placeholders_is_given_back_itself) {
    const char *const texts[] = {"", "menu.play", "\\i{food} } {"};
    const char *values[] = {"Ada"};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_PTR(texts[i], localization_api->format(texts[i], values, 1));
        CHECK_EQ_PTR(texts[i], localization_api->format(texts[i], nullptr, 0));
    }
}

TEST(a_placeholder_with_no_value_shows_as_written) {
    EXPECT_ERROR("\"{0} and { 1 }\": { 1 } has no value");
    CHECK_EQ_STR("Ada and { 1 }", FORMAT("{0} and { 1 }", "Ada"));
    EXPECT_ERROR("\"{1} then {0}\": {1} has no value");
    CHECK_EQ_STR("{1} then Ada", FORMAT("{1} then {0}", "Ada", nullptr));
    EXPECT_ERROR("\"none {0}\": {0} has no value");
    CHECK_EQ_STR("none {0}", localization_api->format("none {0}", nullptr, 1));
    // 2 to the 32nd, the 64th and past it, which would be value 0 if they wrapped round.
    EXPECT_ERROR("{4294967296} has no value");
    CHECK_EQ_STR("{4294967296}Ada", FORMAT("{4294967296}{0}", "Ada"));
    EXPECT_ERROR("{18446744073709551616} has no value");
    CHECK_EQ_STR("{18446744073709551616}Ada", FORMAT("{18446744073709551616}{0}", "Ada"));
    EXPECT_ERROR("{100000000000000000000000000000000} has no value");
    CHECK_EQ_STR("{100000000000000000000000000000000}Ada", FORMAT("{100000000000000000000000000000000}{0}", "Ada"));
}

TEST(a_placeholder_that_does_not_close_shows_as_written_and_the_rest_is_filled) {
    EXPECT_ERROR("\"{0 and {1}\": {0 does not close");
    CHECK_EQ_STR("{0 and 3", FORMAT("{0 and {1}", "Ada", "3"));
    EXPECT_ERROR("\"{1} {0\": {0 does not close");
    CHECK_EQ_STR("3 {0", FORMAT("{1} {0", "Ada", "3"));
    EXPECT_ERROR("\"{1} {0, \": {0 does not close");
    CHECK_EQ_STR("3 {0, ", FORMAT("{1} {0, ", "Ada", "3"));
}

TEST(a_placeholder_cog_cannot_read_shows_as_written_whole) {
    EXPECT_ERROR("\"{0, date} {1}\": {0, date} is not a placeholder cog reads");
    CHECK_EQ_STR("{0, date} 3", FORMAT("{0, date} {1}", "Ada", "3"));
    EXPECT_ERROR("{0 1} is not a placeholder cog reads");
    CHECK_EQ_STR("{0 1} 3", FORMAT("{0 1} {1}", "Ada", "3"));
    EXPECT_ERROR("{0,} is not a placeholder cog reads");
    CHECK_EQ_STR("{0,} 3", FORMAT("{0,} {1}", "Ada", "3"));
    EXPECT_ERROR("{0, select, a {{1}} other {}} is not a placeholder cog reads");
    CHECK_EQ_STR("{0, select, a {{1}} other {}} 3", FORMAT("{0, select, a {{1}} other {}} {1}", "Ada", "3"));
}

static int logged;

static void count_log(void *, cog_log_level, const char *) {
    __atomic_add_fetch(&logged, 1, __ATOMIC_RELAXED);
}

TEST(a_wrong_text_is_logged_once) {
    logged = 0;
    core_api->on_log(count_log, nullptr);
    char text[] = "{7} and {8} once";
    for (int i = 0; i < 3; i++) FORMAT(text, "Ada");
    CHECK_EQ_INT(1, logged);
    // Told by what it says, not by where it is.
    FORMAT("{7} and {8} once", "Ada");
    CHECK_EQ_INT(1, logged);
    text[1] = '6';
    FORMAT(text, "Ada");
    CHECK_EQ_INT(2, logged);
}

TEST(a_null_text_gives_an_empty_one_and_sets_the_last_error) {
    EXPECT_ERROR("localization_api->format: text is NULL");
    CHECK_EQ_STR("", FORMAT(nullptr, "Ada"));
    CHECK_EQ_STR("localization_api->format: text is NULL", core_api->get_last_error());
}

// Every text of up to 5 of the characters that mean something, each in a block of its own size, so that a sanitizer or
// the allocator sees a read past its end.
TEST(no_text_crashes_and_one_with_no_value_put_in_shows_as_written) {
    static const char letters[] = {'{', '}', '0', ',', ' ', 'i', '\\'};
    core_api->on_log(count_log, nullptr);
    for (int size = 1; size <= 5; size++) {
        int texts = 1;
        for (int i = 0; i < size; i++) texts *= (int)sizeof letters;
        for (int number = 0; number < texts; number++) {
            char *text = core_api->alloc((size_t)size + 1);
            for (int i = 0, rest = number; i < size; i++, rest /= (int)sizeof letters)
                text[i] = letters[rest % (int)sizeof letters];
            text[size] = '\0';
            const char *without = localization_api->format(text, nullptr, 0);
            const char *with = FORMAT(text, "0");
            bool right = without == text && strlen(with) <= (size_t)size;
            core_api->free(text);
            CHECK(right);
        }
    }
}

static const cog_core_api *counted_core;
static thread_local int allocations; // the calling thread's

static void *count_alloc(size_t size) {
    allocations++;
    return counted_core->alloc(size);
}

// core with each thread's allocations counted, an arena's blocks among them.
static void *construct_counting_core(void *, const void *current, uint32_t *) {
    static cog_core_api api;
    counted_core = current;
    api = *counted_core;
    api.alloc = count_alloc;
    return &api;
}

enum { late_updates_wanted = 20, lines = 200 };

static bool has_grown[1024];   // by thread, whether an update has run there: each thread has its own arena
static int late_updates;       // those run where the arena has grown
static int late_allocations;   // by format, in them
static bool all_right;

static void format_lines(void *) {
    char value[1000];
    memset(value, 'v', sizeof value - 1);
    value[sizeof value - 1] = '\0';
    const char *strings[lines];
    int before = allocations;
    for (int i = 0; i < lines; i++) {
        value[0] = (char)('a' + i % 26);
        strings[i] = FORMAT("<{0}>", value);
    }
    uint32_t thread = core_api->job_get_thread_index();
    if (has_grown[thread]) {
        late_allocations += allocations - before;
        late_updates++;
    }
    has_grown[thread] = true;
    // Each is whole until the update returns.
    for (int i = 0; i < lines; i++)
        all_right = all_right && strlen(strings[i]) == sizeof value + 1 && strings[i][1] == 'a' + i % 26;
}

static int run_updates(void *) {
    platform_api->on_update(format_lines, nullptr);
    while (late_updates < late_updates_wanted && platform_api->test_step()) {}
    return 0;
}

TEST_CHILD(formats_in_every_update) {
    test_register_headless();
    cog_api_register(COG_CORE_API, construct_counting_core, nullptr);
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    all_right = true;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, run_updates, nullptr));
    CHECK_EQ_INT(late_updates_wanted, late_updates);
    CHECK_EQ_INT(0, late_allocations);
    CHECK(all_right);
}

TEST(formatting_in_every_update_takes_no_memory_once_the_arena_has_grown) {
    struct test_child child;
    SPAWN(formats_in_every_update, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

enum { items = 64, wrong_texts = 8 };

static bool format_in_an_item(void *payload, uint32_t item) {
    bool *worked = payload;
    char value[16], expected[32];
    snprintf(value, sizeof value, "%u", (unsigned)item);
    snprintf(expected, sizeof expected, "%s of %s", value, value);
    // Wrong texts too, each from several items, to be remembered from several threads at once.
    char wrong[32];
    snprintf(wrong, sizeof wrong, "{1} in item %u", (unsigned)(item % wrong_texts));
    const char *kept = FORMAT(wrong, value);
    worked[item] = strcmp(FORMAT("{0} of {0}", value), expected) == 0 && kept == wrong;
    return true;
}

TEST(texts_are_formatted_on_many_threads_at_once) {
    static bool worked[items];
    logged = 0;
    core_api->on_log(count_log, nullptr);
    cog_job job = core_api->job_run(format_in_an_item, worked, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int item = 0; item < items; item++) CHECK(worked[item]);
    CHECK_EQ_INT(wrong_texts, logged);
}
