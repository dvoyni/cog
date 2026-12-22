// Platform info and the device calls: the arguments refused, the GPU fields before and after the device, strings that
// stay put across threads, and URLs reaching the main thread's opener; on macOS the info matching the system's own
// tools, and keep-awake's IOKit assertion; on Windows the info matching the system's own calls, URLs reaching the
// main thread's ShellExecuteW with COM initialised, and keep-awake as the main thread's execution state; on Linux the
// info matching uname, /proc and the locale's variables, the GPU fields after the device, URLs reaching a stand-in
// xdg-open, keep-awake inhibiting a stand-in screensaver over D-Bus, quietly where there is none, and Wayland's idle
// inhibitor; on Android the info matching the system properties, getconf and /proc, and, in a plain executable, which
// has no activity, a URL logged and opened nowhere, and keep-awake and vibrating doing nothing; on iOS the info
// matching sysconf and, in the Simulator, its environment, and, in a plain executable, which has no app, a URL logged
// and opened nowhere, keep-awake doing nothing, and in the Simulator vibrating too (api.md, Platform info, Device, locale
// and browser; architecture.md, Platform info and device). Engine tests run in a child each.

// setenv, unsetenv, mkdtemp, mkfifo and readlink, which glibc declares under -std=c23 only when asked, before the first
// header.
#define _DEFAULT_SOURCE

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The arguments refused, in a child, whose main thread starts with no last error.

TEST_CHILD(vibrates_in_and_out_of_range) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->vibrate(0.5f, 0.1f);
    CHECK_EQ_STR("", core_api->get_last_error());
    platform_api->vibrate(1.5f, 0.1f);
    CHECK_EQ_STR("platform_api->vibrate: strength is 1.5, not from 0 to 1", core_api->get_last_error());
    platform_api->vibrate(-0.25f, 0.1f);
    CHECK_EQ_STR("platform_api->vibrate: strength is -0.25, not from 0 to 1", core_api->get_last_error());
    platform_api->vibrate(NAN, 0.1f);
    CHECK_EQ_STR("platform_api->vibrate: strength is nan, not from 0 to 1", core_api->get_last_error());
    platform_api->vibrate(0.5f, -1);
    CHECK_EQ_STR("platform_api->vibrate: seconds is -1, not 0 or more", core_api->get_last_error());
}

TEST(cog_vibrate_within_range_sets_no_error_and_a_strength_outside_0_to_1_or_negative_seconds_sets_the_last_error) {
    struct test_child child;
    SPAWN(vibrates_in_and_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->vibrate: strength is 1.5, not from 0 to 1\n"
                 "ERROR: platform_api->vibrate: strength is -0.25, not from 0 to 1\n"
                 "ERROR: platform_api->vibrate: strength is nan, not from 0 to 1\n"
                 "ERROR: platform_api->vibrate: seconds is -1, not 0 or more\n",
                 child.output);
}

TEST(cog_open_url_given_null_empty_or_text_without_a_scheme_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("browser_api->open_url: url is NULL");
    browser_api->open_url(nullptr, 0);
    CHECK_EQ_STR("browser_api->open_url: url is NULL", core_api->get_last_error());
    EXPECT_ERROR("browser_api->open_url: url is empty");
    browser_api->open_url("", 0);
    CHECK_EQ_STR("browser_api->open_url: url is empty", core_api->get_last_error());
    // A bare path, which Windows' ShellExecuteW would run as a program; a drive letter, which is no scheme; a colon
    // after a path's slash; and a colon with nothing before it.
    EXPECT_ERROR("browser_api->open_url: url \"notepad.exe\" has no scheme, such as https:");
    browser_api->open_url("notepad.exe", 0);
    CHECK_EQ_STR("browser_api->open_url: url \"notepad.exe\" has no scheme, such as https:", core_api->get_last_error());
    EXPECT_ERROR("browser_api->open_url: url \"C:\\Windows\\notepad.exe\" has no scheme, such as https:");
    browser_api->open_url("C:\\Windows\\notepad.exe", 0);
    EXPECT_ERROR("browser_api->open_url: url \"example.com/a:b\" has no scheme, such as https:");
    browser_api->open_url("example.com/a:b", 0);
    EXPECT_ERROR("browser_api->open_url: url \"://example.com\" has no scheme, such as https:");
    browser_api->open_url("://example.com", 0);
}

TEST(cog_open_url_given_a_flag_no_name_has_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("browser_api->open_url: flags 0x2 has flags no COG_BROWSER_* names");
    browser_api->open_url("https://example.com", 1u << 1);
    CHECK_EQ_STR("browser_api->open_url: flags 0x2 has flags no COG_BROWSER_* names", core_api->get_last_error());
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

#if TARGET_OS_OSX || defined(__linux__)

// A shell command's first line of output, without its newline: "" where it prints none.
static void first_line(const char *command, char *line, size_t size) {
    line[0] = '\0';
    struct test_child child;
    RUN_PROGRAM(((const char *const[]){"/bin/sh", "-c", command, nullptr}), &child);
    CHECK_EQ_INT(0, child.exit_code);
    snprintf(line, size, "%.*s", (int)strcspn(child.output, "\n"), child.output);
}

#endif

// The GPU fields read after the device is made, which on the web an offscreen run waits for before its body. Copied,
// since the strings are the engine's only until cog_test_run returns.
static char vendor_after[64], name_after[128], adapter_vendor[64], adapter_name[128];

static int body_reading_the_gpu(void *) {
    // Windowed, the web's device comes some steps after the window opens.
    do platform_api->test_step();
    while (!cog_gfx_has_device());
    cog_platform_info info = platform_api->get_platform_info();
    snprintf(vendor_after, sizeof vendor_after, "%s", info.gpu_vendor);
    snprintf(name_after, sizeof name_after, "%s", info.gpu_name);
    snprintf(adapter_vendor, sizeof adapter_vendor, "%s", cog_gfx_adapter_vendor());
    snprintf(adapter_name, sizeof adapter_name, "%s", cog_gfx_adapter_name());
    return 0;
}

// The GPU fields: "" before the device, the adapter's after, offscreen and windowed. On macOS the vendor is Apple's,
// and the GPU's name the one system_profiler gives, as "Apple M2 Pro", where it names a chipset; a virtual Mac's names
// none. The browser names the GPU's vendor but not the GPU itself, unless the user unmasks it, so on the web the name
// may be "".

static void check_the_gpu_around(const cog_test_desc *desc) {
    cog_platform_info before = platform_api->get_platform_info();
    CHECK_EQ_STR("", before.gpu_vendor);
    CHECK_EQ_STR("", before.gpu_name);
    CHECK_EQ_INT(0, cog_test_run(desc, body_reading_the_gpu, nullptr));
#if defined(__wasm__)
    CHECK(*vendor_after);
#else
    CHECK(*name_after);
#endif
    CHECK_EQ_STR(adapter_name, name_after);
    CHECK_EQ_STR(adapter_vendor, vendor_after);
#if TARGET_OS_OSX
    CHECK_EQ_STR("Apple", vendor_after);
    char chipset[128];
    first_line("system_profiler SPDisplaysDataType | sed -n 's/^ *Chipset Model: //p'", chipset, sizeof chipset);
    if (*chipset) CHECK_EQ_STR(chipset, name_after);
#endif
}

TEST_CHILD(reads_the_gpu_offscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    check_the_gpu_around(&(cog_test_desc){.offscreen = true, .size = {64, 64}});
}

TEST(offscreen_the_gpu_fields_are_empty_before_the_device_and_the_adapters_vendor_and_name_after) {
    struct test_child child;
    SPAWN(reads_the_gpu_offscreen, &child);
    check_child(&child);
}

TEST_CHILD(reads_the_gpu_windowed) {
    cog_plugin_register_builtins();
    test_get_apis();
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
static const char *first_language;
static char first_copy[string_count][128];
static uint32_t mismatches;

static void strings_of(const cog_platform_info *info, const char *language, const char *strings[string_count]) {
    strings[0] = info->os_name;
    strings[1] = info->os_version;
    strings[2] = info->device_vendor;
    strings[3] = info->device_name;
    strings[4] = info->cpu_name;
    strings[5] = info->gpu_vendor;
    strings[6] = info->gpu_name;
    strings[7] = language;
}

// Counts each string that differs from the first call's, or a first call's string changed meanwhile.
static bool call_again(void *, uint32_t) {
    cog_platform_info info = platform_api->get_platform_info();
    const char *now[string_count], *then[string_count];
    strings_of(&info, locale_api->get_language(), now);
    strings_of(&first, first_language, then);
    for (int i = 0; i < string_count; i++)
        if (strcmp(now[i], first_copy[i]) || strcmp(then[i], first_copy[i]))
            __atomic_fetch_add(&mismatches, 1, __ATOMIC_SEQ_CST);
    return true;
}

static int body_calling_from_many_threads(void *) {
    platform_api->test_step();
    first = platform_api->get_platform_info();
    first_language = locale_api->get_language();
    const char *strings[string_count];
    strings_of(&first, first_language, strings);
    for (int i = 0; i < string_count; i++) snprintf(first_copy[i], sizeof first_copy[i], "%s", strings[i]);
    cog_job job = core_api->job_run(call_again, nullptr, 256, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    platform_api->test_step();
    call_again(nullptr, 0);
    return 0;
}

TEST_CHILD(calls_from_many_threads) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_calling_from_many_threads,
                                 nullptr));
#if defined(__wasm__)
    CHECK(*first_copy[5]); // the GPU's vendor, the device being made, which the browser names though not the GPU
#else
    CHECK(*first_copy[6]); // the GPU's name, the device being made
#endif
    CHECK_EQ_UINT(0, mismatches);
}

TEST(the_strings_from_one_call_stay_valid_and_unchanged_across_later_calls_from_several_threads) {
    struct test_child child;
    SPAWN(calls_from_many_threads, &child);
    check_child(&child);
}

// URLs: from a worker to the main thread's opener, opening no browser, and nothing for NULL or ""; the same with
// COG_BROWSER_EXTERNAL.

static char opened[2][128];
static uint32_t opens;
static bool opened_on_the_main_thread;

// Set on the main thread alone, where the child's body runs.
static thread_local bool on_the_main_thread;
static uint32_t url_opened_from_thread;

static void record_url(const char *url) {
    if (opens < 2) snprintf(opened[opens], sizeof opened[opens], "%s", url);
    opens++;
    opened_on_the_main_thread = on_the_main_thread;
}

static bool open_url_from_a_worker(void *, uint32_t) {
    url_opened_from_thread = core_api->job_get_thread_index();
    browser_api->open_url("https://example.com/a?b=c#d", 0);
    return true;
}

static int body_opening_urls(void *) {
    browser_api->open_url(nullptr, 0);
    browser_api->open_url("", 0);
    cog_job job = core_api->job_run(open_url_from_a_worker, nullptr, 1, COG_JOB_HIGH);
    // Waited for without running it here, so a worker runs it; with none, core_api->job_wait runs it on this thread.
    if (core_api->job_get_worker_count() > 0)
        while (!core_api->job_is_done(job)) {}
    else
        core_api->job_wait(job);
    core_api->job_release(job);
    platform_api->test_step();
    browser_api->open_url("https://example.com/external", COG_BROWSER_EXTERNAL);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(opens_urls) {
    cog_plugin_register_builtins();
    test_get_apis();
    on_the_main_thread = true;
    cog_url_opener = record_url;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_opening_urls, nullptr));
    CHECK_EQ_UINT(2, opens);
    CHECK_EQ_STR("https://example.com/a?b=c#d", opened[0]);
    CHECK_EQ_STR("https://example.com/external", opened[1]);
    CHECK(opened_on_the_main_thread);
    if (core_api->job_get_worker_count() > 0) CHECK(url_opened_from_thread > 0);
}

TEST(cog_open_url_from_a_worker_reaches_the_main_threads_opener_external_too_and_null_or_empty_does_nothing) {
    struct test_child child;
    SPAWN(opens_urls, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: browser_api->open_url: url is NULL\nERROR: browser_api->open_url: url is empty\n", after_version(&child));
}

#if TARGET_OS_OSX

// The system's answers on macOS and keep-awake's IOKit assertion: macOS's own calls, which Windows' and Linux's
// tests below check with theirs.

// The system's answers, read in this process: no engine runs, so no GPU device exists.

TEST(platform_info_on_macos_matches_sw_vers_sysctl_and_the_preferred_languages) {
    cog_platform_info info = platform_api->get_platform_info();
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
        CHECK_EQ_STR(languages, locale_api->get_language());
    else
        CHECK(*locale_api->get_language()); // the system's own language where the user named none
}

// Keep-awake: IOKit's assertion, held from the start, let go and taken again at the step after each call, and gone
// once the engine stops.

static bool awake_at_start, awake_after_false, awake_after_true;

static int body_switching_keep_awake(void *) {
    awake_at_start = cog_macos_display_kept_awake();
    platform_api->set_keep_awake(false);
    platform_api->test_step();
    awake_after_false = cog_macos_display_kept_awake();
    platform_api->set_keep_awake(true);
    platform_api->test_step();
    awake_after_true = cog_macos_display_kept_awake();
    return 0;
}

TEST_CHILD(switches_keep_awake) {
    cog_plugin_register_builtins();
    test_get_apis();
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
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_keep_awake(false);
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

#if defined(_WIN32) || defined(__linux__) || TARGET_OS_IOS

// Frames with a fake clock and no surface, as cog_run's windowless loop drives them, so that no window or GPU device
// is made.

static double now;

static double fake_clock(void) {
    return now;
}

static void run_next_frame(void) {
    now += 1.0 / 60;
    cog_loop_frame();
    cog_loop_wait_for_update();
}

#endif

#if defined(_WIN32)

#include <objbase.h>
#include <windows.h>

// A UTF-16 string as UTF-8 into to, or "" where it does not fit.
static void copy_as_utf8(const wchar_t *text, char *to, size_t size) {
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, to, (int)size, nullptr, nullptr)) to[0] = '\0';
}

// A string value under HKEY_LOCAL_MACHINE's key, as UTF-8 with the spaces at either end dropped, or "".
static void read_registry_string(const wchar_t *key, const wchar_t *name, char *to, size_t size) {
    wchar_t value[256];
    DWORD bytes = sizeof value;
    to[0] = '\0';
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS) return;
    char text[512];
    copy_as_utf8(value, text, sizeof text);
    char *start = text + strspn(text, " ");
    size_t length = strlen(start);
    while (length && start[length - 1] == ' ') length--;
    snprintf(to, size, "%.*s", (int)length, start);
}

// The system's answers, read in this process with the calls the ticket names: no engine runs, so no GPU device exists.

TEST(platform_info_on_windows_matches_rtlgetversion_the_bios_and_cpu_registry_values_and_the_preferred_languages) {
    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_INT(COG_PLATFORM_WINDOWS, info.platform);
    CHECK_EQ_STR("Windows", info.os_name);
    RTL_OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof version};
    typedef LONG(WINAPI * get_version_fn)(RTL_OSVERSIONINFOW *);
    get_version_fn rtl_get_version =
        (get_version_fn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    CHECK(rtl_get_version);
    CHECK_EQ_INT(0, rtl_get_version(&version));
    char expected[256];
    snprintf(expected, sizeof expected, "%lu.%lu.%lu", version.dwMajorVersion, version.dwMinorVersion,
             version.dwBuildNumber);
    CHECK_EQ_STR(expected, info.os_version);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer", expected, sizeof expected);
    CHECK_EQ_STR(expected, info.device_vendor);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName", expected, sizeof expected);
    CHECK_EQ_STR(expected, info.device_name);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", expected,
                    sizeof expected);
    CHECK(*expected);
    CHECK_EQ_STR(expected, info.cpu_name);
    CHECK_EQ_UINT(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), info.cpu_cores);
    MEMORYSTATUSEX memory = {.dwLength = sizeof memory};
    CHECK(GlobalMemoryStatusEx(&memory));
    CHECK_EQ_UINT(memory.ullTotalPhys, info.ram_total);
    CHECK(info.ram_available > 0);
    CHECK(info.ram_available < info.ram_total);
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
    ULONG count = 0, length = 0;
    CHECK(GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length));
    wchar_t languages[1024];
    CHECK(length <= sizeof languages / sizeof *languages);
    CHECK(GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, languages, &length));
    CHECK(count > 0);
    copy_as_utf8(languages, expected, sizeof expected);
    CHECK(*expected);
    CHECK_EQ_STR(expected, locale_api->get_language());
}

// URLs: from a worker to the main thread's ShellExecuteW, replaced so that no browser opens, with COM initialised
// around it; nothing for NULL, "" or a bare path.

static char launched[128];
static uint32_t launches;
static DWORD main_thread, launched_on_thread;
static HRESULT com_at_launch;
static uint32_t opened_from_thread;

static bool record_launch(const wchar_t *url) {
    launches++;
    copy_as_utf8(url, launched, sizeof launched);
    launched_on_thread = GetCurrentThreadId();
    // S_FALSE where COM is already initialised on this thread as an apartment: undone at once.
    com_at_launch = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(com_at_launch)) CoUninitialize();
    return true;
}

static bool open_from_a_worker(void *, uint32_t) {
    opened_from_thread = core_api->job_get_thread_index();
    browser_api->open_url("https://example.com/caf\xc3\xa9?b=c#d", 0);
    return true;
}

TEST_CHILD(device_launches_urls_on_windows) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_launch_url = record_launch;
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    main_thread = GetCurrentThreadId();
    cog_loop_start();
    browser_api->open_url(nullptr, 0);
    browser_api->open_url("", 0);
    browser_api->open_url("C:\\Windows\\System32\\notepad.exe", 0);
    cog_job job = core_api->job_run(open_from_a_worker, nullptr, 1, COG_JOB_HIGH);
    // Waited for without running it here, so a worker runs it; with none, core_api->job_wait runs it on this thread.
    if (core_api->job_get_worker_count() > 0)
        while (!core_api->job_is_done(job)) {}
    else
        core_api->job_wait(job);
    core_api->job_release(job);
    CHECK_EQ_UINT(0, launches);
    run_next_frame();
    cog_loop_stop();
    CHECK_EQ_UINT(1, launches);
    CHECK_EQ_STR("https://example.com/caf\xc3\xa9?b=c#d", launched);
    CHECK_EQ_UINT(main_thread, launched_on_thread);
    CHECK_EQ_INT(S_FALSE, com_at_launch);
    if (core_api->job_get_worker_count() > 0) CHECK(opened_from_thread > 0);
}

TEST(on_windows_cog_open_url_from_a_worker_reaches_shellexecutew_on_the_main_thread_with_com_and_a_bare_path_does_nothing) {
    struct test_child child;
    SPAWN(device_launches_urls_on_windows, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: browser_api->open_url: url is NULL\n"
                 "ERROR: browser_api->open_url: url is empty\n"
                 "ERROR: browser_api->open_url: url \"C:\\Windows\\System32\\notepad.exe\" has no scheme, such as https:\n",
                 after_version(&child));
}

// Keep-awake: the main thread's execution state requires the display from the start, not at the frame after false,
// again at the frame after true, and not once the engine stops. SetThreadExecutionState with no flag reads it,
// changing nothing.

static bool display_required(void) {
    return SetThreadExecutionState(0) & ES_DISPLAY_REQUIRED;
}

TEST_CHILD(device_keeps_awake_on_windows) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    CHECK(!display_required());
    cog_loop_start();
    cog_device_start();
    CHECK(display_required());
    run_next_frame();
    CHECK(display_required());
    platform_api->set_keep_awake(false);
    CHECK(display_required());
    run_next_frame();
    CHECK(!display_required());
    CHECK(SetThreadExecutionState(0) & ES_CONTINUOUS);
    platform_api->set_keep_awake(true);
    run_next_frame();
    CHECK(display_required());
    cog_loop_stop();
    cog_device_stop();
    CHECK(!display_required());
}

TEST(on_windows_keep_awake_requires_the_display_from_the_start_not_after_false_again_after_true_and_not_once_stopped) {
    struct test_child child;
    SPAWN(device_keeps_awake_on_windows, &child);
    check_child(&child);
}

TEST_CHILD(device_starts_with_keep_awake_off_on_windows) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    platform_api->set_keep_awake(false);
    cog_loop_start();
    cog_device_start();
    run_next_frame();
    CHECK(!display_required());
    cog_loop_stop();
    cog_device_stop();
}

TEST(on_windows_keep_awake_turned_off_before_the_engine_starts_never_requires_the_display) {
    struct test_child child;
    SPAWN(device_starts_with_keep_awake_off_on_windows, &child);
    check_child(&child);
}

#endif

#if defined(__linux__) && !defined(__ANDROID__)

#include "dbus_standin.h"
#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/linux/x11.h"

#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>

// The system's answers, read in this process as the ticket has them read: no engine runs, so no GPU device exists.

TEST(platform_info_on_linux_matches_uname_dmi_cpuinfo_the_cores_online_and_meminfo) {
    cog_platform_info info = platform_api->get_platform_info();
    const char *strings[] = {info.os_name,  info.os_version, info.device_vendor, info.device_name,
                             info.cpu_name, info.gpu_vendor, info.gpu_name,      locale_api->get_language()};
    for (size_t i = 0; i < sizeof strings / sizeof *strings; i++) CHECK(strings[i]);
    char line[256];
    CHECK_EQ_INT(COG_PLATFORM_LINUX, info.platform);
    CHECK_EQ_STR("Linux", info.os_name);
    first_line("uname -r", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_STR(line, info.os_version);
    first_line("cat /sys/class/dmi/id/sys_vendor 2>/dev/null | sed 's/ *$//'", line, sizeof line);
    CHECK_EQ_STR(line, info.device_vendor);
    // The device tree's model where DMI names no product, as on arm64.
    first_line("{ cat /sys/class/dmi/id/product_name; tr -d '\\0' </proc/device-tree/model; } 2>/dev/null | "
               "sed -n '/[^ ]/{s/ *$//p;q;}'",
               line, sizeof line);
    CHECK_EQ_STR(line, info.device_name);
    // Empty where the CPU names no model, as arm64's do.
    first_line("sed -n 's/^model name[[:space:]]*: //p' /proc/cpuinfo | head -n 1", line, sizeof line);
    CHECK_EQ_STR(line, info.cpu_name);
    first_line("getconf _NPROCESSORS_ONLN", line, sizeof line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10), info.cpu_cores);
    first_line("sed -n 's/^MemTotal: *\\([0-9]*\\) kB$/\\1/p' /proc/meminfo", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10) * 1024, info.ram_total);
    CHECK(info.ram_available > 0);
    CHECK(info.ram_available < info.ram_total);
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
}

// The locale, from LC_ALL, LC_MESSAGES, then LANG, read once, at the first call, in a child each.

TEST_CHILD(device_reads_lang_alone) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("LC_ALL");
    unsetenv("LC_MESSAGES");
    setenv("LANG", "de_DE.UTF-8", 1);
    CHECK_EQ_STR("de-DE", locale_api->get_language());
}

TEST_CHILD(device_reads_lang_c) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("LC_ALL");
    unsetenv("LC_MESSAGES");
    setenv("LANG", "C", 1);
    CHECK_EQ_STR("", locale_api->get_language());
}

TEST_CHILD(device_reads_lc_messages_before_lang) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("LC_ALL");
    setenv("LC_MESSAGES", "fr_FR.UTF-8", 1);
    setenv("LANG", "de_DE.UTF-8", 1);
    CHECK_EQ_STR("fr-FR", locale_api->get_language());
}

TEST(on_linux_lang_de_de_utf8_gives_the_locale_de_de_lang_c_gives_none_and_lc_messages_comes_before_lang) {
    struct test_child child;
    SPAWN(device_reads_lang_alone, &child);
    check_child(&child);
    SPAWN(device_reads_lang_c, &child);
    check_child(&child);
    SPAWN(device_reads_lc_messages_before_lang, &child);
    check_child(&child);
}

// The GPU fields in an X11 window, as in any window above.

TEST_CHILD(device_reads_the_gpu_in_an_x11_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    check_the_gpu_around(&(cog_test_desc){.size = {64, 64}});
}

TEST(in_an_x11_window_the_gpu_fields_are_empty_before_the_device_and_the_adapters_vendor_and_name_after) {
    const char *display = getenv("DISPLAY");
    if (!display || !*display) SKIP("DISPLAY is not set, so no X11 window can open");
    struct test_child child;
    SPAWN(device_reads_the_gpu_in_an_x11_window, &child);
    check_child(&child);
}

// URLs: from a worker to a stand-in xdg-open first on PATH, at the next frame, which writes its argument into a FIFO
// the test reads, waiting for it with no time limit; nothing for NULL, "" or a bare path.

static bool open_example_from_a_worker(void *, uint32_t) {
    browser_api->open_url("https://example.com", 0);
    return true;
}

TEST_CHILD(device_opens_urls_through_xdg_open_on_linux) {
    cog_plugin_register_builtins();
    test_get_apis();
    char folder[] = "/tmp/cog-xdg-open-XXXXXX";
    CHECK(mkdtemp(folder));
    char script[64], fifo[64], path[4096];
    snprintf(script, sizeof script, "%s/xdg-open", folder);
    FILE *file = fopen(script, "w");
    CHECK(file);
    if (!file) return;
    fprintf(file, "#!/bin/sh\nprintf '%%s' \"$1\" >\"$COG_TEST_URL_FIFO\"\n");
    fclose(file);
    CHECK_EQ_INT(0, chmod(script, 0755));
    snprintf(fifo, sizeof fifo, "%s/url", folder);
    CHECK_EQ_INT(0, mkfifo(fifo, 0600));
    setenv("COG_TEST_URL_FIFO", fifo, 1);
    const char *system_path = getenv("PATH");
    snprintf(path, sizeof path, "%s:%s", folder, system_path ? system_path : "");
    setenv("PATH", path, 1);

    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_loop_start();
    browser_api->open_url(nullptr, 0);
    browser_api->open_url("", 0);
    browser_api->open_url("/usr/bin/xterm", 0);
    cog_job job = core_api->job_run(open_example_from_a_worker, nullptr, 1, COG_JOB_HIGH);
    // Waited for without running it here, so a worker runs it; with none, core_api->job_wait runs it on this thread.
    if (core_api->job_get_worker_count() > 0)
        while (!core_api->job_is_done(job)) {}
    else
        core_api->job_wait(job);
    core_api->job_release(job);
    run_next_frame();
    cog_loop_stop();

    // Opening the FIFO waits until the stand-in opens it to write.
    char url[128] = "";
    FILE *reader = fopen(fifo, "r");
    CHECK(reader);
    if (reader) {
        if (!fgets(url, sizeof url, reader)) url[0] = '\0';
        fclose(reader);
    }
    CHECK_EQ_STR("https://example.com", url);
    // No child of this process is left, running or a zombie: the one xdg-open was started by has been waited for.
    errno = 0;
    CHECK_EQ_INT(-1, waitpid(-1, nullptr, WNOHANG));
    CHECK_EQ_INT(ECHILD, errno);
    char command[96];
    snprintf(command, sizeof command, "rm -rf '%s'", folder);
    CHECK_EQ_INT(0, system(command));
}

TEST(on_linux_cog_open_url_from_a_worker_runs_xdg_open_with_it_leaving_no_zombie_and_null_empty_or_a_bare_path_does_nothing) {
    struct test_child child;
    SPAWN(device_opens_urls_through_xdg_open_on_linux, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: browser_api->open_url: url is NULL\n"
                 "ERROR: browser_api->open_url: url is empty\n"
                 "ERROR: browser_api->open_url: url \"/usr/bin/xterm\" has no scheme, such as https:\n",
                 after_version(&child));
}

// Keep-awake over D-Bus: a stand-in for the session's screensaver, served under dbus-run-session, answering Inhibit
// with cookies counted from 1 and recording each Inhibit and UnInhibit it is handed, in order.

static struct {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    char calls[1024];
    uint32_t call_count;
    uint32_t cookies_given; // the stand-in's thread's
} screensaver = {.lock = PTHREAD_MUTEX_INITIALIZER, .changed = PTHREAD_COND_INITIALIZER};

static void screensaver_record(const char *call) {
    pthread_mutex_lock(&screensaver.lock);
    size_t length = strlen(screensaver.calls);
    snprintf(screensaver.calls + length, sizeof screensaver.calls - length, "%s", call);
    screensaver.call_count++;
    pthread_cond_broadcast(&screensaver.changed);
    pthread_mutex_unlock(&screensaver.lock);
}

static void screensaver_handle(DBusMessage *call) {
    char record[256];
    bool on_path = standin_dbus.dbus_message_has_path(call, "/org/freedesktop/ScreenSaver");
    if (on_path && standin_dbus.dbus_message_is_method_call(call, "org.freedesktop.ScreenSaver", "Inhibit")) {
        const char *application = "", *reason = "";
        standin_dbus.dbus_message_get_args(call, nullptr, DBUS_TYPE_STRING, &application, DBUS_TYPE_STRING, &reason,
                                           DBUS_TYPE_INVALID);
        uint32_t cookie = ++screensaver.cookies_given;
        DBusMessage *reply = standin_dbus.dbus_message_new_method_return(call);
        if (reply) standin_dbus.dbus_message_append_args(reply, DBUS_TYPE_UINT32, &cookie, DBUS_TYPE_INVALID);
        standin_send(reply);
        snprintf(record, sizeof record, "Inhibit %s, %s: %u; ", application, reason, cookie);
        screensaver_record(record);
        return;
    }
    if (on_path && standin_dbus.dbus_message_is_method_call(call, "org.freedesktop.ScreenSaver", "UnInhibit")) {
        uint32_t cookie = 0;
        standin_dbus.dbus_message_get_args(call, nullptr, DBUS_TYPE_UINT32, &cookie, DBUS_TYPE_INVALID);
        snprintf(record, sizeof record, "UnInhibit %u; ", cookie);
        screensaver_record(record);
    }
    // The rest, Peer's Ping among them, answered empty where an answer is wanted.
    if (!standin_dbus.dbus_message_get_no_reply(call))
        standin_send(standin_dbus.dbus_message_new_method_return(call));
}

// Waits, with no time limit, until the stand-in has recorded count calls, then copies what it recorded.
static void screensaver_wait_for_calls(uint32_t count, char *copy, size_t size) {
    pthread_mutex_lock(&screensaver.lock);
    while (screensaver.call_count < count) pthread_cond_wait(&screensaver.changed, &screensaver.lock);
    snprintf(copy, size, "%s", screensaver.calls);
    pthread_mutex_unlock(&screensaver.lock);
}

TEST_CHILD(device_inhibits_the_screensaver_on_linux) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(standin_serve_as("org.freedesktop.ScreenSaver", screensaver_handle));
    char calls[1024];
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_loop_start();
    cog_device_start();
    screensaver_wait_for_calls(1, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; ", calls);
    run_next_frame();
    // Inhibit's answer received, so that releasing reads its cookie; UnInhibit waits for the next frame.
    cog_linux_screensaver_sync();
    platform_api->set_keep_awake(false);
    screensaver_wait_for_calls(1, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; ", calls);
    run_next_frame();
    screensaver_wait_for_calls(2, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; UnInhibit 1; ", calls);
    platform_api->set_keep_awake(true);
    run_next_frame();
    screensaver_wait_for_calls(3, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; UnInhibit 1; Inhibit test-platform, Playing a game: 2; ",
                 calls);
    cog_linux_screensaver_sync();
    cog_loop_stop();
    cog_device_stop();
    screensaver_wait_for_calls(4, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; UnInhibit 1; Inhibit test-platform, Playing a game: 2; "
                 "UnInhibit 2; ",
                 calls);
}

TEST(under_dbus_keep_awake_inhibits_the_sessions_screensaver_as_a_run_starts_and_uninhibits_its_cookie_at_the_frame_after_false) {
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) SKIP("libdbus-1.so.3 could not be loaded");
    struct test_child child;
    RUN_UNDER_DBUS(device_inhibits_the_screensaver_on_linux, &child);
    check_child(&child);
}

// The same through cog_test_run, with no window: inhibited as the body starts, and uninhibited once the run has ended.

static char calls_at_start[1024];

static int body_waiting_for_the_inhibition(void *) {
    screensaver_wait_for_calls(1, calls_at_start, sizeof calls_at_start);
    // Inhibit's answer received, so that the run's end reads its cookie.
    cog_linux_screensaver_sync();
    return 0;
}

TEST_CHILD(device_inhibits_the_screensaver_through_a_test_run_on_linux) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(standin_serve_as("org.freedesktop.ScreenSaver", screensaver_handle));
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}, .no_audio = true},
                                 body_waiting_for_the_inhibition, nullptr));
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; ", calls_at_start);
    char calls[1024];
    screensaver_wait_for_calls(2, calls, sizeof calls);
    CHECK_EQ_STR("Inhibit test-platform, Playing a game: 1; UnInhibit 1; ", calls);
}

TEST(under_dbus_an_offscreen_cog_test_run_inhibits_the_sessions_screensaver_before_its_body_and_uninhibits_it_as_it_ends) {
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) SKIP("libdbus-1.so.3 could not be loaded");
    struct test_child child;
    RUN_UNDER_DBUS(device_inhibits_the_screensaver_through_a_test_run_on_linux, &child);
    check_child(&child);
}

// Keep-awake taken, let go and taken again over frames, then let go as the engine stops: the run goes on, logging
// nothing, where no screensaver answers.
static void switch_keep_awake_over_frames(void) {
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_loop_start();
    cog_device_start();
    run_next_frame();
    platform_api->set_keep_awake(false);
    run_next_frame();
    platform_api->set_keep_awake(true);
    run_next_frame();
    cog_loop_stop();
    cog_device_stop();
    CHECK_EQ_UINT(3, platform_loop_frames());
}

TEST_CHILD(device_keeps_awake_without_a_session_bus_on_linux) {
    cog_plugin_register_builtins();
    test_get_apis();
    // No bus named, and a runtime folder of the test's own, which holds no bus socket.
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    char runtime[] = "/tmp/cog-runtime-XXXXXX";
    CHECK(mkdtemp(runtime));
    setenv("XDG_RUNTIME_DIR", runtime, 1);
    switch_keep_awake_over_frames();
    CHECK_EQ_INT(0, rmdir(runtime));
}

TEST(without_a_session_bus_keep_awake_logs_no_error_and_the_run_goes_on) {
    struct test_child child;
    SPAWN(device_keeps_awake_without_a_session_bus_on_linux, &child);
    check_child(&child);
}

TEST_CHILD(device_keeps_awake_without_a_screensaver_on_linux) {
    cog_plugin_register_builtins();
    test_get_apis();
    switch_keep_awake_over_frames();
}

TEST(on_a_session_bus_with_no_screensaver_keep_awake_logs_no_error_and_the_run_goes_on) {
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) SKIP("libdbus-1.so.3 could not be loaded");
    struct test_child child;
    RUN_UNDER_DBUS(device_keeps_awake_without_a_screensaver_on_linux, &child);
    check_child(&child);
}

// Keep-awake on Wayland: an idle inhibitor on the window's surface from the start, none at the step after false,
// again at the step after true, and none once the engine stops. The window's surface is a fake one, so no GPU device is
// made, and DISPLAY is unset, so the window is Wayland's whatever the compositor lacks.

static bool inhibited_at_start, inhibited_after_false, inhibited_after_true;

static int body_switching_the_idle_inhibitor(void *) {
    inhibited_at_start = cog_wayland_idle_inhibitor();
    platform_api->set_keep_awake(false);
    platform_api->test_step();
    inhibited_after_false = cog_wayland_idle_inhibitor();
    platform_api->set_keep_awake(true);
    platform_api->test_step();
    inhibited_after_true = cog_wayland_idle_inhibitor();
    return 0;
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

TEST_CHILD(device_inhibits_idle_on_wayland) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {64, 64}}, body_switching_the_idle_inhibitor, nullptr));
    CHECK(inhibited_at_start);
    CHECK(!inhibited_after_false);
    CHECK(inhibited_after_true);
    CHECK(!cog_wayland_idle_inhibitor());
}

// Why no Wayland window can hold an idle inhibitor here, NULL when one can: a compositor offering xdg-shell and
// idle-inhibit is needed.
static const char *why_no_idle_inhibitor(void) {
    const char *why = cog_wayland_connect();
    if (why) return why;
    bool offered = cog_wayland_wm_base && cog_wayland_idle_inhibit_manager;
    cog_wayland_disconnect();
    return offered ? nullptr : "the Wayland compositor lacks xdg-shell or idle-inhibit";
}

TEST(on_wayland_keep_awake_holds_an_idle_inhibitor_on_the_windows_surface_not_after_false_again_after_true_none_once_stopped) {
    const char *why_not = why_no_idle_inhibitor();
    if (why_not) SKIP("%s", why_not);
    struct test_child child;
    SPAWN(device_inhibits_idle_on_wayland, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The one line telling that the window is Wayland's anyway, where the compositor lacks what X11 would be taken for.
    static const char anyway[] = "WARN: cog_run: the window is Wayland's anyway";
    const char *output = after_version(&child);
    if (strncmp(output, anyway, sizeof anyway - 1) == 0) output = strchr(output, '\n') + 1;
    CHECK_EQ_STR("", output);
}

#endif

#if defined(__ANDROID__)

// The system's answers, read in this process as the ticket has them read: no engine runs, so no GPU device exists.

TEST(platform_info_on_android_matches_the_system_properties_the_cores_configured_and_meminfo) {
    cog_platform_info info = platform_api->get_platform_info();
    char line[256];
    CHECK_EQ_INT(COG_PLATFORM_ANDROID, info.platform);
    CHECK_EQ_STR("Android", info.os_name);
    first_line("getprop ro.build.version.release", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_STR(line, info.os_version);
    first_line("getprop ro.product.manufacturer", line, sizeof line);
    CHECK_EQ_STR(line, info.device_vendor);
    first_line("getprop ro.product.model", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_STR(line, info.device_name);
    // The kernel's model name, as x86_64's gives, else the SoC's maker and model, as on arm64.
    first_line("name=$(sed -n 's/^model name[[:space:]]*: //p' /proc/cpuinfo | head -n 1); "
               "maker=$(getprop ro.soc.manufacturer); model=$(getprop ro.soc.model); "
               "if [ -n \"$name\" ]; then echo \"$name\"; elif [ -n \"$model\" ]; then echo $maker $model; fi",
               line, sizeof line);
    CHECK_EQ_STR(line, info.cpu_name);
    first_line("getconf _NPROCESSORS_CONF", line, sizeof line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10), info.cpu_cores);
    first_line("sed -n 's/^MemTotal: *\\([0-9]*\\) kB$/\\1/p' /proc/meminfo", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_UINT(strtoull(line, nullptr, 10) * 1024, info.ram_total);
    CHECK(info.ram_available > 0);
    CHECK(info.ram_available < info.ram_total);
    first_line("locale=$(getprop persist.sys.locale); echo ${locale:-$(getprop ro.product.locale)}", line, sizeof line);
    CHECK(*line);
    CHECK_EQ_STR(line, locale_api->get_language());
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
}

// The device calls in a plain executable, as run through adb shell, which has no activity: a URL is logged and opens
// nothing, for want of a CogActivity, and keep-awake and vibrating do nothing, logging nothing.

TEST_CHILD(device_has_no_activity_on_android) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_loop_start();
    cog_device_start();
    browser_api->open_url("https://example.com", 0);
    platform_api->vibrate(0.5f, 0.2f);
    platform_api->set_keep_awake(false);
    run_next_frame();
    platform_api->set_keep_awake(true);
    run_next_frame();
    cog_loop_stop();
    cog_device_stop();
}

TEST(in_a_plain_executable_on_android_a_url_is_logged_for_want_of_a_cog_activity_and_keep_awake_and_vibrate_do_nothing) {
    struct test_child child;
    SPAWN(device_has_no_activity_on_android, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: https://example.com: no CogActivity is alive to open it from\n", after_version(&child));
}

#endif

#if TARGET_OS_IOS

#include <sys/utsname.h>
#include <unistd.h>

// The system's answers, read in this process: no engine runs, so no GPU device exists. In the Simulator the version and
// the model are the simulated device's, which its environment names, the CPU, its cores and the RAM the Mac's, and no
// RAM available is told, since the Simulator sets the app no limit. The cores and the RAM are checked against sysconf,
// and on a device the model against uname, which read them apart from sysctl; the CPU's name, which only sysctl tells,
// macOS's test checks.

TEST(platform_info_on_ios_gives_its_version_apple_the_model_the_cores_and_ram_and_a_locale) {
    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_INT(COG_PLATFORM_IOS, info.platform);
    CHECK_EQ_STR("iOS", info.os_name);
#if TARGET_OS_SIMULATOR
    CHECK_EQ_STR(getenv("SIMULATOR_RUNTIME_VERSION"), info.os_version);
    CHECK_EQ_STR(getenv("SIMULATOR_MODEL_IDENTIFIER"), info.device_name);
#else
    struct utsname system;
    CHECK_EQ_INT(0, uname(&system));
    CHECK_EQ_STR(system.machine, info.device_name);
    CHECK(info.ram_available > 0);
#endif
    CHECK(*info.os_version);
    CHECK(*info.device_name);
    CHECK_EQ_STR("Apple", info.device_vendor);
    CHECK(info.cpu_cores > 0);
    CHECK(info.cpu_cores <= (uint64_t)sysconf(_SC_NPROCESSORS_CONF));
    CHECK(info.ram_total > 0);
    CHECK_EQ_UINT((uint64_t)sysconf(_SC_PHYS_PAGES) * (uint64_t)sysconf(_SC_PAGESIZE), info.ram_total);
    CHECK(info.ram_available < info.ram_total);
    CHECK(*locale_api->get_language());
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
}

// The device calls in a plain executable, as xcrun simctl spawn runs, which has no UIApplication: a URL is logged and
// opens nothing, for want of an app, text NSURL refuses is logged as no URL, and keep-awake does nothing, logging
// nothing; in the Simulator, which has no haptics, so does vibrating.

TEST_CHILD(device_has_no_application_on_ios) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_loop_start();
    cog_device_start();
    browser_api->open_url("https://example.com", 0);
    browser_api->open_url("https://exa mple.com", 0);
#if TARGET_OS_SIMULATOR
    platform_api->vibrate(0.5f, 0.2f);
#endif
    platform_api->set_keep_awake(false);
    run_next_frame();
    platform_api->set_keep_awake(true);
    run_next_frame();
    cog_loop_stop();
    cog_device_stop();
}

TEST(in_a_plain_executable_on_ios_a_url_is_logged_for_want_of_an_app_and_keep_awake_and_the_simulators_vibrate_do_nothing) {
    struct test_child child;
    SPAWN(device_has_no_application_on_ios, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: https://example.com: no app runs to open it from\n"
                 "ERROR: https://exa mple.com: not a URL\n",
                 after_version(&child));
}

#endif
