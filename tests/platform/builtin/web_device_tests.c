// Platform info and the device calls on the web: the platform the web's, the locale the browser's language, the cores
// its hardware concurrency, the RAM its device memory where it offers one, and every string it does not tell ""; the
// GPU fields "" until the canvas's device exists and the adapter's after; a URL opened in a new page after the
// trusted click or key press before it, or at the next, not at a dispatched click or an Escape, the last one asked, and
// logged as the browser refuses it; a screen wake lock held while the page is visible, taken again as it shows, and
// released after platform_api->set_keep_awake(false) and as the engine stops; and the browser's vibrate given the
// duration, where it has one (api.md, Platform info, Device, locale and browser; architecture.md, Platform info and
// device). cog_test_run runs once per page, so each test runs its body in a child. The browser's window.open, wake lock
// and vibrate are stood in for, recording their calls, since a test's page cannot see Chromium's own: the stand-ins are
// put in place before the child's engine starts, which takes keep-awake at once.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// Calls the checks a body makes, its payload; the checks return early as one fails.
static int body_checking(void *payload) {
    ((void (*)(void))payload)();
    return 0;
}

// An offscreen run of checks, which needs no WebGPU.
static int run_offscreen(void (*checks)(void)) {
    return cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body_checking, (void *)checks);
}

// Steps while the page's script says so, with no time limit.
static void step_while(const char *script) {
    while (test_web_run_script(script)) platform_api->test_step();
}

// Whether script, a function's body run in the page, returns true given text, percent-encoded into its `text`.
static bool page_says(const char *script, const char *text) {
    char call[512];
    int length = snprintf(call, sizeof call, "const text = decodeURIComponent('");
    for (const unsigned char *c = (const unsigned char *)text; *c; c++)
        length += snprintf(call + length, sizeof call - (size_t)length, "%%%02X", *c);
    snprintf(call + length, sizeof call - (size_t)length, "'); %s", script);
    return test_web_run_script(call);
}

#define SKIP_WITHOUT_WEBGPU()                                                                                          \
    do {                                                                                                               \
        if (!test_web_run_script("return navigator.gpu !== undefined"))                                                \
            SKIP("the browser has no WebGPU, which the canvas needs");                                                 \
    } while (0)

// The platform info: the web's, the browser's language, cores and device memory, and "" for every string it does not
// tell; the GPU's are the adapter's, an offscreen body starting with the device made.

static void check_the_info(void) {
    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_INT(COG_PLATFORM_WEB, info.platform);
    CHECK(page_says("return text === navigator.language;", locale_api->get_language()));
    CHECK_EQ_INT(test_web_run_script("return navigator.hardwareConcurrency;"), info.cpu_cores);
    char ram_total[24];
    snprintf(ram_total, sizeof ram_total, "%llu", (unsigned long long)info.ram_total);
    CHECK(page_says("return Number(text) === (navigator.deviceMemory ?? 0) * 2 ** 30;", ram_total));
    CHECK_EQ_UINT(0, info.ram_available);
    const char *strings[] = {info.os_name, info.os_version, info.device_vendor, info.device_name,
                             info.cpu_name, info.gpu_vendor, info.gpu_name, locale_api->get_language()};
    for (size_t i = 0; i < sizeof strings / sizeof *strings; i++) CHECK(strings[i] != nullptr);
    CHECK_EQ_STR("", info.device_vendor);
    CHECK_EQ_STR("", info.device_name);
    CHECK_EQ_STR("", info.cpu_name);
    CHECK_EQ_STR(cog_gfx_adapter_vendor(), info.gpu_vendor);
    CHECK_EQ_STR(cog_gfx_adapter_name(), info.gpu_name);
}

TEST_CHILD(web_device_reads_the_info) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_offscreen(check_the_info));
}

TEST(on_the_web_the_info_is_the_webs_with_the_browsers_language_cores_and_memory_and_unknown_strings_empty) {
    struct test_child child;
    SPAWN(web_device_reads_the_info, &child);
    check_child(&child);
}

// The GPU fields: "" before the canvas opens, and the adapter's, a vendor named, once its device exists, some frames
// after.

static void check_the_gpu_once_the_device_exists(void) {
    while (!cog_gfx_has_device()) platform_api->test_step();
    cog_platform_info info = platform_api->get_platform_info();
    CHECK(*info.gpu_vendor);
    CHECK_EQ_STR(cog_gfx_adapter_vendor(), info.gpu_vendor);
    CHECK_EQ_STR(cog_gfx_adapter_name(), info.gpu_name);
}

TEST_CHILD(web_device_reads_the_gpu) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_STR("", platform_api->get_platform_info().gpu_vendor);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {64, 64}}, body_checking,
                                 (void *)check_the_gpu_once_the_device_exists));
}

TEST(on_the_web_the_gpu_vendor_is_empty_before_the_canvas_and_the_adapters_once_its_device_exists) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_device_reads_the_gpu, &child);
    check_child(&child);
}

// URLs: asked with no input before, no page opens through a dispatched click or a trusted Escape, which give no user
// activation; the next trusted click opens the last URL asked, once, in a new page with no opener.

// window.open stood in for: each call recorded, with whether the page had user activation then, and a stand-in for
// the page it opens given back, or none where cogOpensNothing is set, as a popup blocker gives none.
static const char stand_in_for_window_open[] =
    "window.cogOpened = [];"
    "window.open = (url, target) => {"
    "  if (window.cogOpensNothing) return null;"
    "  const opened = {url: String(url), target: String(target), active: navigator.userActivation.isActive,"
    "                  opener: window};"
    "  cogOpened.push(opened);"
    "  return opened;"
    "};";

// A click dispatched on the page by its script, untrusted: a mouse button's down, up and click.
static const char dispatch_click[] =
    "for (const type of ['pointerdown', 'mousedown', 'pointerup', 'mouseup', 'click'])"
    "  document.body.dispatchEvent(new (type.startsWith('pointer') ? PointerEvent : MouseEvent)(type,"
    "    {bubbles: true, clientX: 160, clientY: 120, pointerType: 'mouse'}));";

// Where the runner's trusted clicks land: inside the child's page, which fills the viewport.
static void click_the_page(void) {
    test_web_trusted_click(160, 120);
}

static void check_opening_urls_at_the_next_input(void) {
    // The child's page takes the focus with no input, so its keys reach it.
    test_web_run_script("window.focus();");
    browser_api->open_url("https://example.com/first", 0);
    browser_api->open_url("https://example.com/a?b=c#d", 0);
    platform_api->test_step();
    test_web_trusted_key_press("Escape");
    test_web_run_script(dispatch_click);
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_INT(0, test_web_run_script("return cogOpened.length;"));
    click_the_page();
    step_while("return cogOpened.length === 0;");
    CHECK(test_web_run_script("const [opened] = cogOpened; return opened.url === 'https://example.com/a?b=c#d' &&"
                              "  opened.target === '_blank' && opened.active && opened.opener === null;"));
    click_the_page();
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_INT(1, test_web_run_script("return cogOpened.length;"));
}

TEST_CHILD(web_device_opens_urls_at_the_next_input) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script(stand_in_for_window_open);
    CHECK_EQ_INT(0, run_offscreen(check_opening_urls_at_the_next_input));
}

TEST(on_the_web_a_url_asked_with_no_input_before_it_opens_one_new_page_at_the_next_trusted_one) {
    struct test_child child;
    SPAWN(web_device_opens_urls_at_the_next_input, &child);
    check_child(&child);
}

// Asked in an update after a click, a mouse button's release or a key press, a URL opens with no other input, once.

// The left button pressed or released where the clicks land, as a user's.
static void send_mouse_button(const char *type) {
    char params[128];
    snprintf(params, sizeof params,
             "{\"type\": \"%s\", \"x\": 160, \"y\": 120, \"button\": \"left\", \"clickCount\": 1}", type);
    test_web_devtools("Input.dispatchMouseEvent", params);
}

static void check_opening_urls_after_an_input(void) {
    click_the_page();
    platform_api->test_step();
    browser_api->open_url("https://example.com/click", 0);
    step_while("return cogOpened.length === 0;");
    CHECK(test_web_run_script("return cogOpened[0].url === 'https://example.com/click' && cogOpened[0].active;"));
    test_web_trusted_key_press("KeyA");
    platform_api->test_step();
    CHECK_EQ_INT(1, test_web_run_script("return cogOpened.length;"));
    browser_api->open_url("https://example.com/key", 0);
    step_while("return cogOpened.length === 1;");
    CHECK(test_web_run_script("return cogOpened.length === 2 && cogOpened[1].url === 'https://example.com/key';"));
}

TEST_CHILD(web_device_opens_urls_after_an_input) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script(stand_in_for_window_open);
    CHECK_EQ_INT(0, run_offscreen(check_opening_urls_after_an_input));
}

TEST(on_the_web_a_url_asked_in_the_update_after_a_click_or_a_key_press_opens_without_another) {
    struct test_child child;
    SPAWN(web_device_opens_urls_after_an_input, &child);
    check_child(&child);
}

// The button held for longer than a URL is waited for after its press, whose timers are dropped in place of the wait:
// its release has one asked then open.
static void check_opening_a_url_after_a_long_press(void) {
    test_web_run_script("window.cogSetTimeout = window.setTimeout; window.setTimeout = () => 0;");
    send_mouse_button("mousePressed");
    test_web_run_script("window.setTimeout = window.cogSetTimeout;");
    send_mouse_button("mouseReleased");
    platform_api->test_step();
    browser_api->open_url("https://example.com/release", 0);
    step_while("return cogOpened.length === 0;");
    CHECK(test_web_run_script("return cogOpened[0].url === 'https://example.com/release' && cogOpened[0].active;"));
}

TEST_CHILD(web_device_opens_a_url_after_a_long_press) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script(stand_in_for_window_open);
    CHECK_EQ_INT(0, run_offscreen(check_opening_a_url_after_a_long_press));
}

TEST(on_the_web_a_url_asked_as_a_mouse_button_held_long_is_released_opens_without_another_input) {
    struct test_child child;
    SPAWN(web_device_opens_a_url_after_a_long_press, &child);
    check_child(&child);
}

// A refusal: the browser opening no page, as a popup blocker does, or throwing, is logged with why.

static void check_refused_urls(void) {
    test_web_run_script("window.cogOpensNothing = true;");
    browser_api->open_url("https://example.com/blocked", 0);
    platform_api->test_step();
    click_the_page();
    platform_api->test_step();
    test_web_run_script("window.open = () => { throw new TypeError('no pages today'); };");
    browser_api->open_url("https://example.com/thrown", 0);
    platform_api->test_step();
    click_the_page();
    platform_api->test_step();
    platform_api->test_step();
}

TEST_CHILD(web_device_logs_refused_urls) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script(stand_in_for_window_open);
    CHECK_EQ_INT(0, run_offscreen(check_refused_urls));
}

TEST(on_the_web_a_url_the_browser_opens_no_page_for_is_logged_with_why) {
    struct test_child child;
    SPAWN(web_device_logs_refused_urls, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "browser_api->open_url: the browser refused a new page: it opened none, as a popup blocker does\n"));
    CHECK(strstr(child.output, "browser_api->open_url: the browser refused a new page: no pages today\n"));
}

// Keep-awake: a screen wake lock taken as the engine starts; released by the browser as the page hides, and taken again
// as it shows; released after platform_api->set_keep_awake(false), not taken as the page shows then, and taken again
// after true; let go as soon as it comes when keep-awake is turned off while it is asked; and released as the engine
// stops.

// navigator.wakeLock stood in for: each lock granted kept in cogWakeLocks, a sentinel the browser releases as it
// would, refused while the page is hidden; with cogWakeLockDeferred set, a request waits until cogGrantWakeLock().
static const char stand_in_for_the_wake_lock[] =
    "window.cogWakeLocks = [];"
    "const grant = (type) => {"
    "  const sentinel = new EventTarget();"
    "  Object.assign(sentinel, {type, released: false});"
    "  sentinel.release = () => {"
    "    if (!sentinel.released) { sentinel.released = true; sentinel.dispatchEvent(new Event('release')); }"
    "    return Promise.resolve();"
    "  };"
    "  cogWakeLocks.push(sentinel);"
    "  return sentinel;"
    "};"
    "Object.defineProperty(navigator, 'wakeLock', {configurable: true, value: {request: (type) => {"
    "  if (document.visibilityState !== 'visible')"
    "    return Promise.reject(new DOMException('the page is hidden', 'NotAllowedError'));"
    "  if (!window.cogWakeLockDeferred) return Promise.resolve(grant(type));"
    "  return new Promise((resolve) => (window.cogGrantWakeLock = () => resolve(grant(type))));"
    "}}});"
    "window.cogWakeLocksHeld = () => cogWakeLocks.filter((sentinel) => !sentinel.released).length;";

static const char *page_visibility(const char *state) {
    static char script[512];
    snprintf(script, sizeof script,
             "if ('%s' === 'hidden') cogWakeLocks.forEach((sentinel) => sentinel.release());"
             "Object.defineProperty(document, 'visibilityState', {get: () => '%s', configurable: true});"
             "document.dispatchEvent(new Event('visibilitychange'));",
             state, state);
    return script;
}

static void check_keeping_awake(void) {
    step_while("return cogWakeLocks.length === 0;");
    CHECK(test_web_run_script("return cogWakeLocksHeld() === 1 && cogWakeLocks[0].type === 'screen';"));
    // Hidden, the browser releases it; shown, it is taken again.
    test_web_run_script(page_visibility("hidden"));
    platform_api->test_step();
    CHECK(test_web_run_script("return cogWakeLocks.length === 1 && cogWakeLocksHeld() === 0;"));
    test_web_run_script(page_visibility("visible"));
    step_while("return cogWakeLocks.length === 1;");
    CHECK_EQ_INT(1, test_web_run_script("return cogWakeLocksHeld();"));
    // Turned off: released, and not taken as the page shows again.
    platform_api->set_keep_awake(false);
    step_while("return cogWakeLocksHeld() !== 0;");
    test_web_run_script(page_visibility("hidden"));
    platform_api->test_step();
    test_web_run_script(page_visibility("visible"));
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_INT(2, test_web_run_script("return cogWakeLocks.length;"));
    // Turned on again: taken.
    platform_api->set_keep_awake(true);
    step_while("return cogWakeLocks.length === 2;");
    CHECK_EQ_INT(1, test_web_run_script("return cogWakeLocksHeld();"));
    // Turned off while a request is still waiting: let go as soon as it is granted.
    platform_api->set_keep_awake(false);
    step_while("return cogWakeLocksHeld() !== 0;");
    test_web_run_script("window.cogWakeLockDeferred = true;");
    platform_api->set_keep_awake(true);
    step_while("return window.cogGrantWakeLock === undefined;");
    platform_api->set_keep_awake(false);
    platform_api->test_step();
    test_web_run_script("cogGrantWakeLock();");
    step_while("return cogWakeLocks.length === 3;");
    platform_api->test_step();
    CHECK(test_web_run_script("return cogWakeLocks.length === 4 && cogWakeLocksHeld() === 0;"));
    // On again, held as the engine stops: a step after the grant lets it reach the engine.
    test_web_run_script("window.cogWakeLockDeferred = false;");
    platform_api->set_keep_awake(true);
    step_while("return cogWakeLocksHeld() === 0;");
    platform_api->test_step();
}

TEST_CHILD(web_device_keeps_awake) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script(stand_in_for_the_wake_lock);
    CHECK_EQ_INT(0, run_offscreen(check_keeping_awake));
    CHECK(test_web_run_script("return cogWakeLocks.length === 5 && cogWakeLocksHeld() === 0;"));
}

TEST(on_the_web_keep_awake_holds_a_screen_wake_lock_while_visible_and_releases_it_once_turned_off) {
    struct test_child child;
    SPAWN(web_device_keeps_awake, &child);
    check_child(&child);
}

// Without a wake lock, as in a browser that has none, keep-awake does nothing and logs nothing.

static void check_keeping_awake_without_a_wake_lock(void) {
    platform_api->test_step();
    platform_api->set_keep_awake(false);
    platform_api->test_step();
    platform_api->set_keep_awake(true);
    platform_api->test_step();
}

TEST_CHILD(web_device_keeps_awake_without_a_wake_lock) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script("Object.defineProperty(navigator, 'wakeLock', {configurable: true, value: undefined});");
    CHECK_EQ_INT(0, run_offscreen(check_keeping_awake_without_a_wake_lock));
}

TEST(on_the_web_without_a_wake_lock_keep_awake_does_nothing_and_logs_nothing) {
    struct test_child child;
    SPAWN(web_device_keeps_awake_without_a_wake_lock, &child);
    check_child(&child);
}

// Vibrating: the browser's vibrate given the duration in milliseconds; where it has none, nothing happens and nothing
// is logged.

static void check_vibrating(void) {
    platform_api->vibrate(0.5f, 0.2f);
    step_while("return cogVibrations.length === 0;");
    CHECK(test_web_run_script("return cogVibrations.length === 1 && cogVibrations[0] === 200;"));
}

TEST_CHILD(web_device_vibrates) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script("window.cogVibrations = [];"
                        "Object.defineProperty(navigator, 'vibrate', {configurable: true,"
                        "  value: (pattern) => { cogVibrations.push(pattern); return true; }});");
    CHECK_EQ_INT(0, run_offscreen(check_vibrating));
}

TEST(on_the_web_cog_vibrate_calls_the_browsers_vibrate_with_the_duration_in_milliseconds) {
    struct test_child child;
    SPAWN(web_device_vibrates, &child);
    check_child(&child);
}

static void check_vibrating_without_vibrate(void) {
    platform_api->vibrate(0.5f, 0.2f);
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST_CHILD(web_device_vibrates_without_vibrate) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script("Object.defineProperty(navigator, 'vibrate', {configurable: true, value: undefined});");
    CHECK_EQ_INT(0, run_offscreen(check_vibrating_without_vibrate));
}

TEST(on_the_web_without_the_browsers_vibrate_cog_vibrate_does_nothing_and_logs_nothing) {
    struct test_child child;
    SPAWN(web_device_vibrates_without_vibrate, &child);
    check_child(&child);
}

#endif
