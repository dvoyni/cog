// Platform info and the device calls: the arguments refused, and on macOS the info matching the system's own tools,
// the GPU fields before and after the device, strings that stay put across threads, URLs reaching the main thread's
// opener, and keep-awake's IOKit assertion (api.md, Platform info, Device; architecture.md, Platform info and device).
// Engine tests run in a child each.

#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The arguments refused, in a child, whose main thread starts with no last error.

TEST_CHILD(vibrates_in_and_out_of_range) {
    cog_vibrate(0.5f, 0.1f);
    CHECK_EQ_STR("", cog_get_last_error());
    cog_vibrate(1.5f, 0.1f);
    CHECK_EQ_STR("cog_vibrate: strength is 1.5, not from 0 to 1", cog_get_last_error());
    cog_vibrate(-0.25f, 0.1f);
    CHECK_EQ_STR("cog_vibrate: strength is -0.25, not from 0 to 1", cog_get_last_error());
    cog_vibrate(NAN, 0.1f);
    CHECK_EQ_STR("cog_vibrate: strength is nan, not from 0 to 1", cog_get_last_error());
    cog_vibrate(0.5f, -1);
    CHECK_EQ_STR("cog_vibrate: seconds is -1, not 0 or more", cog_get_last_error());
}

TEST(cog_vibrate_within_range_sets_no_error_and_a_strength_outside_0_to_1_or_negative_seconds_sets_the_last_error) {
    struct test_child child;
    SPAWN(vibrates_in_and_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_vibrate: strength is 1.5, not from 0 to 1\n"
                 "ERROR: cog_vibrate: strength is -0.25, not from 0 to 1\n"
                 "ERROR: cog_vibrate: strength is nan, not from 0 to 1\n"
                 "ERROR: cog_vibrate: seconds is -1, not 0 or more\n",
                 child.output);
}

TEST(cog_open_url_given_null_or_empty_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("cog_open_url: url is NULL");
    cog_open_url(nullptr);
    CHECK_EQ_STR("cog_open_url: url is NULL", cog_get_last_error());
    EXPECT_ERROR("cog_open_url: url is empty");
    cog_open_url("");
    CHECK_EQ_STR("cog_open_url: url is empty", cog_get_last_error());
}

// The locale tag's form, shared by every system.

static void check_tag(const char *expected, const char *given) {
    char locale[36];
    snprintf(locale, sizeof locale, "%s", given);
    cog_locale_make_tag(locale);
    CHECK_EQ_STR(expected, locale);
}

TEST(the_locale_tag_drops_the_encoding_and_modifier_joins_with_dashes_and_is_empty_for_c_and_posix) {
    check_tag("en-US", "en-US");
    check_tag("en-US", "en_US.UTF-8");
    check_tag("sr-RS", "sr_RS@latin");
    check_tag("zh-Hans-CN", "zh-Hans-CN");
    check_tag("en", "en");
    check_tag("", "C");
    check_tag("", "C.UTF-8");
    check_tag("", "POSIX");
    check_tag("", "");
}

#if TARGET_OS_OSX

#include <pthread.h>

// A shell command's first line of output, without its newline: "" where it prints none.
static void first_line(const char *command, char *line, size_t size) {
    line[0] = '\0';
    struct test_child child;
    RUN_PROGRAM(((const char *const[]){"/bin/sh", "-c", command, nullptr}), &child);
    CHECK_EQ_INT(0, child.exit_code);
    snprintf(line, size, "%.*s", (int)strcspn(child.output, "\n"), child.output);
}

// The system's answers, read in this process: no engine runs, so no GPU device exists.

TEST(platform_info_on_macos_matches_sw_vers_sysctl_and_the_preferred_languages) {
    cog_platform_info info = cog_get_platform_info();
    char line[256];
    CHECK_EQ_INT(COG_PLATFORM_MACOS, info.platform);
    CHECK_EQ_STR("macOS", info.os_name);
    first_line("sw_vers -productVersion", line, sizeof line);
    CHECK_EQ_STR(line, info.os_version);
    CHECK_EQ_STR("Apple", info.device_vendor);
    first_line("sysctl -n hw.model", line, sizeof line);
    CHECK_EQ_STR(line, info.device_name);
    first_line("sysctl -n machdep.cpu.brand_string", line, sizeof line);
    CHECK_EQ_STR(line, info.cpu_name);
    first_line("sysctl -n hw.logicalcpu", line, sizeof line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10), info.cpu_cores);
    first_line("sysctl -n hw.memsize", line, sizeof line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10), info.ram_total);
    CHECK(info.ram_available > 0);
    CHECK(info.ram_available < info.ram_total);
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
    // The first of the user's languages, as `defaults` prints the list: "(", then `    "en-US",` or `    en,`.
    char languages[256] = "";
    first_line("defaults read -g AppleLanguages 2>/dev/null | sed -n '2s/[\" ,]//gp'", languages, sizeof languages);
    if (*languages)
        CHECK_EQ_STR(languages, info.locale);
    else
        CHECK(*info.locale); // the system's own language where the user named none
}

// The GPU fields: "" before the device, the adapter's after, offscreen and windowed. The GPU's name is the one
// system_profiler gives, as "Apple M2 Pro", where it names a chipset; a virtual Mac's names none, and there it is the
// one the adapter reports.

// Copied, since the strings are the engine's only until cog_test_run returns.
static char vendor_after[64], name_after[128], adapter_name[128];

static int body_reading_the_gpu(void *) {
    cog_test_step();
    cog_platform_info info = cog_get_platform_info();
    snprintf(vendor_after, sizeof vendor_after, "%s", info.gpu_vendor);
    snprintf(name_after, sizeof name_after, "%s", info.gpu_name);
    snprintf(adapter_name, sizeof adapter_name, "%s", cog_gfx_adapter_name());
    return 0;
}

static void check_the_gpu_around(const cog_test_desc *desc) {
    cog_platform_info before = cog_get_platform_info();
    CHECK_EQ_STR("", before.gpu_vendor);
    CHECK_EQ_STR("", before.gpu_name);
    CHECK_EQ_INT(0, cog_test_run(desc, body_reading_the_gpu, nullptr));
    CHECK_EQ_STR("Apple", vendor_after);
    char chipset[128];
    first_line("system_profiler SPDisplaysDataType | sed -n 's/^ *Chipset Model: //p'", chipset, sizeof chipset);
    if (*chipset) {
        CHECK_EQ_STR(chipset, name_after);
    } else {
        CHECK(*name_after);
        CHECK_EQ_STR(adapter_name, name_after);
    }
}

TEST_CHILD(reads_the_gpu_offscreen) {
    check_the_gpu_around(&(cog_test_desc){.offscreen = true, .size = {64, 64}});
}

TEST(offscreen_the_gpu_fields_are_empty_before_the_device_and_the_adapters_vendor_and_name_after) {
    struct test_child child;
    SPAWN(reads_the_gpu_offscreen, &child);
    check_child(&child);
}

TEST_CHILD(reads_the_gpu_windowed) {
    check_the_gpu_around(&(cog_test_desc){.size = {64, 64}});
}

TEST(windowed_the_gpu_fields_are_empty_before_the_device_and_the_adapters_vendor_and_name_after) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_gpu_windowed, &child);
    check_child(&child);
}

// Strings from one call stay valid and unchanged as calls on several threads follow.

constexpr int string_count = 8;

static cog_platform_info first;
static char first_copy[string_count][128];
static uint32_t mismatches;

static void strings_of(const cog_platform_info *info, const char *strings[string_count]) {
    strings[0] = info->os_name;
    strings[1] = info->os_version;
    strings[2] = info->device_vendor;
    strings[3] = info->device_name;
    strings[4] = info->cpu_name;
    strings[5] = info->gpu_vendor;
    strings[6] = info->gpu_name;
    strings[7] = info->locale;
}

// Counts each string that differs from the first call's, or a first call's string changed meanwhile.
static bool call_again(void *, uint32_t) {
    cog_platform_info info = cog_get_platform_info();
    const char *now[string_count], *then[string_count];
    strings_of(&info, now);
    strings_of(&first, then);
    for (int i = 0; i < string_count; i++)
        if (strcmp(now[i], first_copy[i]) || strcmp(then[i], first_copy[i]))
            __atomic_fetch_add(&mismatches, 1, __ATOMIC_SEQ_CST);
    return true;
}

static int body_calling_from_many_threads(void *) {
    cog_test_step();
    first = cog_get_platform_info();
    const char *strings[string_count];
    strings_of(&first, strings);
    for (int i = 0; i < string_count; i++) snprintf(first_copy[i], sizeof first_copy[i], "%s", strings[i]);
    cog_job job = cog_job_run(call_again, nullptr, 256, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    cog_test_step();
    call_again(nullptr, 0);
    return 0;
}

TEST_CHILD(calls_from_many_threads) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_calling_from_many_threads,
                                 nullptr));
    CHECK(*first_copy[6]); // the GPU's name, the device being made
    CHECK_EQ_UINT(0, mismatches);
}

TEST(the_strings_from_one_call_stay_valid_and_unchanged_across_later_calls_from_several_threads) {
    struct test_child child;
    SPAWN(calls_from_many_threads, &child);
    check_child(&child);
}

// URLs: from a worker to the main thread's opener, opening no browser, and nothing for NULL or "".

static char opened[128];
static uint32_t opens;
static bool opened_on_the_main_thread;
static uint32_t opened_from_thread;

static void record_url(const char *url) {
    opens++;
    snprintf(opened, sizeof opened, "%s", url);
    opened_on_the_main_thread = pthread_main_np() == 1;
}

static bool open_from_a_worker(void *, uint32_t) {
    opened_from_thread = cog_job_get_thread_index();
    cog_open_url("https://example.com/a?b=c#d");
    return true;
}

static int body_opening_urls(void *) {
    cog_open_url(nullptr);
    cog_open_url("");
    cog_job job = cog_job_run(open_from_a_worker, nullptr, 1, COG_JOB_HIGH);
    // Waited for without running it here, so a worker runs it; with none, cog_job_wait runs it on this thread.
    if (cog_job_get_worker_count() > 0)
        while (!cog_job_is_done(job)) {}
    else
        cog_job_wait(job);
    cog_job_release(job);
    cog_test_step();
    return 0;
}

TEST_CHILD(opens_urls) {
    cog_url_opener = record_url;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_opening_urls, nullptr));
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_STR("https://example.com/a?b=c#d", opened);
    CHECK(opened_on_the_main_thread);
    if (cog_job_get_worker_count() > 0) CHECK(opened_from_thread > 0);
}

TEST(cog_open_url_from_a_worker_reaches_the_main_threads_opener_and_null_or_empty_does_nothing) {
    struct test_child child;
    SPAWN(opens_urls, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_open_url: url is NULL\nERROR: cog_open_url: url is empty\n", after_version(&child));
}

// Keep-awake: IOKit's assertion, held from the start, let go and taken again at the step after each call, and gone
// once the engine stops.

static bool awake_at_start, awake_after_false, awake_after_true;

static int body_switching_keep_awake(void *) {
    awake_at_start = cog_macos_display_kept_awake();
    cog_set_keep_awake(false);
    cog_test_step();
    awake_after_false = cog_macos_display_kept_awake();
    cog_set_keep_awake(true);
    cog_test_step();
    awake_after_true = cog_macos_display_kept_awake();
    return 0;
}

TEST_CHILD(switches_keep_awake) {
    CHECK(!cog_macos_display_kept_awake());
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_switching_keep_awake,
                                 nullptr));
    CHECK(awake_at_start);
    CHECK(!awake_after_false);
    CHECK(awake_after_true);
    CHECK(!cog_macos_display_kept_awake());
}

TEST(keep_awake_holds_the_display_assertion_by_default_not_after_false_again_after_true_and_none_once_stopped) {
    struct test_child child;
    SPAWN(switches_keep_awake, &child);
    check_child(&child);
}

static bool awake_in_body = true;

static int body_reading_keep_awake(void *) {
    awake_in_body = cog_macos_display_kept_awake();
    return 0;
}

TEST_CHILD(starts_with_keep_awake_off) {
    cog_set_keep_awake(false);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_reading_keep_awake,
                                 nullptr));
    CHECK(!awake_in_body);
}

TEST(keep_awake_turned_off_before_the_engine_starts_takes_no_assertion) {
    struct test_child child;
    SPAWN(starts_with_keep_awake_off, &child);
    check_child(&child);
}

#endif
