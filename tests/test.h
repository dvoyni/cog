// cog's own test harness (architecture.md, Testing).
//
// Each module's tests are one program in tests/<module>/, built with test.c,
// which holds main. A test registers by name where it is defined:
//
//     TEST(vec2_add_sums_each_component) {
//         CHECK_EQ_FLOAT(3.0, cog_vec2_add(a, b).x, 1e-6);
//     }
//
// A failed check or a skip ends the test by returning from the function it is
// written in, so checks sit in the test's body or in void helpers.
//
// The program runs the tests whose names contain its first argument, every
// test without one or with "", and gives the arguments after it to its tests
// through test_arg. Given "--shard <index>/<count>" before them, it runs that
// shard of those tests alone. It reports on stderr each failure and skip, then the counts of
// passed, failed and skipped tests. Any failure makes it exit with 1. On the web it runs in a page of
// Playwright's Chromium, whose runner, tests/web/runner.js, passes it its
// arguments, prints its output and exits with its code.
//
// While a test runs, the harness is cog's log sink: an error cog logs, at
// COG_LOG_ERROR or above, fails the test unless the test declared it with
// EXPECT_ERROR. A test that sets its own sink or log level gets the harness's
// back once it ends.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

struct test {
    const char *name;
    void (*fn)(void);
    struct test *next;
};

// Defines a test named `name`, registered before main runs. Registration is a
// constructor, which Mach-O, ELF, PE/COFF and wasm32-wasi all run.
#define TEST(name) TEST_DEFINE(name, test_register)

// Defines a body named `name` and registers it with `registrar`.
#define TEST_DEFINE(name, registrar)                                                      \
    static void test_fn_##name(void);                                                     \
    static struct test test_##name = {#name, test_fn_##name, nullptr};                   \
    [[gnu::constructor]] static void test_register_##name(void) { registrar(&test_##name); } \
    static void test_fn_##name(void)

// Fails the test unless `cond` holds, naming the file, line and expression.
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!test_check((cond), __FILE__, __LINE__, #cond)) return;                       \
    } while (0)

// The typed equalities fail the test unless `actual` equals `expected`, and
// print both values. Each argument is evaluated once.
#define CHECK_EQ_INT(expected, actual)                                                    \
    do {                                                                                  \
        if (!test_check_eq_int((expected), (actual), __FILE__, __LINE__, #expected, #actual)) \
            return;                                                                       \
    } while (0)

#define CHECK_EQ_UINT(expected, actual)                                                   \
    do {                                                                                  \
        if (!test_check_eq_uint((expected), (actual), __FILE__, __LINE__, #expected, #actual)) \
            return;                                                                       \
    } while (0)

// Passes when `actual` is within `tolerance` of `expected`, or equal to it.
// NaN never passes.
#define CHECK_EQ_FLOAT(expected, actual, tolerance)                                       \
    do {                                                                                  \
        if (!test_check_eq_float((expected), (actual), (tolerance), __FILE__, __LINE__,   \
                                 #expected, #actual))                                     \
            return;                                                                       \
    } while (0)

// Compares the strings' bytes; two NULLs are equal, and NULL equals no string.
#define CHECK_EQ_STR(expected, actual)                                                    \
    do {                                                                                  \
        if (!test_check_eq_str((expected), (actual), __FILE__, __LINE__, #expected, #actual)) \
            return;                                                                       \
    } while (0)

#define CHECK_EQ_PTR(expected, actual)                                                    \
    do {                                                                                  \
        if (!test_check_eq_ptr((expected), (actual), __FILE__, __LINE__, #expected, #actual)) \
            return;                                                                       \
    } while (0)

// Ends the test as skipped, for want of what this machine lacks. The reason
// is printf-formatted and printed with the test's name. A skip is never a pass.
#define SKIP(...)                                                                         \
    do {                                                                                  \
        test_skip(__VA_ARGS__);                                                           \
        return;                                                                           \
    } while (0)

// Declares an error the test expects cog to log: any logged error whose
// message contains `text` passes, and the test fails if none comes by its end.
#define EXPECT_ERROR(text) test_expect_error((text), __FILE__, __LINE__, #text)

// Calls fn once the running test ends, passed, failed or skipped, each after
// those set later. A test that leaves what outlives it, such as cog's mounts,
// undoes it there, so that no other test depends on running before or after it.
void test_at_end(void (*fn)(void));

// A body a test runs in a child process with SPAWN, registered by name like a
// test but never run as one. The child logs to cog's console: the harness's
// sink is not installed there, so EXPECT_ERROR fails. Its checks work, and a
// failed one makes the child exit with 1.
#define TEST_CHILD(name) TEST_DEFINE(name, test_register_child)

// How a child process ended, and what it wrote.
struct test_child {
    bool aborted;      // ended by abort()
    int exit_code;     // when it exited instead; -1 for any other end
    char output[4096]; // its stdout and stderr together, but for lines the system wrote into them, such as
                       // NSLog's, lines ending in "\n" on every system, cut to fit
};

// Runs the TEST_CHILD `name` in a new process of this program and waits for it
// to end, filling `*child`. It fails the test if the child cannot be started.
// Under kcov the process is forked, as fork.h says, in place of started anew.
// On the web a new page of the program stands for the process, and a trap,
// the web's abort(), ends it as aborted; a child that calls cog_run, which
// returns at once there, skips the test. In the Simulator, a child the engine
// ends for want of a GPU adapter skips the test, saying so, where this process
// gets no Metal either.
#define SPAWN(name, child)                                                                \
    do {                                                                                  \
        if (!test_spawn(#name, (child), __FILE__, __LINE__)) return;                      \
    } while (0)

// Runs the program at `argv[0]`, with the arguments after it up to a NULL,
// each in UTF-8, and waits for it to end, filling `*child` as SPAWN does. It
// fails the test if the program cannot be started, and skips it on the web.
#define RUN_PROGRAM(argv, child)                                                          \
    do {                                                                                  \
        if (!test_run_program((argv), (child), __FILE__, __LINE__)) return;              \
    } while (0)

// The program's arguments after the filter, which its build passes it: the
// i-th from 0, or NULL past the last.
const char *test_arg(int i);

// The apis the tests call through, one X(module) each as its module becomes an
// api, in cog.h's order: X(tween) declares `tween_api`, a `const struct
// cog_tween_api *`, which test_get_apis fills with cog_tween_api_get().
#define TEST_APIS(X) X(core) X(platform) X(fs) X(locale) X(browser) X(text_input) X(gfx) X(audio) X(ecs) X(scene) \
    X(skeletal_anim) X(terrain) X(ui) X(tween) X(storefront) X(network) X(localization) X(mcp)

#define TEST_API_DECLARE(module) extern const struct cog_##module##_api *module##_api;
TEST_APIS(TEST_API_DECLARE)

// Fills each `<module>_api` from the registry, NULL where it misses. The
// harness's main registers the builtins once, after starting the forker, and
// calls it, for the tests run in its own process. A child starts with an empty
// registry and composes its own, the builtins then any fake of its own, and
// calls it after (architecture.md, Testing).
void test_get_apis(void);

// Registers the builtins, and with them cog's decoders: for a child that reads images or sounds. One that tests
// registering itself calls cog's own instead (architecture.md, Testing).
void test_register_builtins(void);

// Registers headless platform, gfx, network and audio and the other modules' builtins, one by one, gfx's default
// font and cog's decoders: for a child that runs the engine and checks nothing only a device gives, pixels, the mix, a
// real window or the system's input, an error only the GPU reports, or a server's answer. It calls this where another
// calls test_register_builtins, so before any fake of its own and test_get_apis (architecture.md, Testing).
void test_register_headless(void);

#if defined(__wasm__)
// The test's page on the web, where SPAWN runs a child in a page of its own.
//
// Runs `script`, JavaScript, as a function's body in the page, as with `new
// Function`, and gives what it returns as an int. An event it dispatches, as a
// test of the web's input does, reaches the page untrusted, so it gives no user
// activation, which fullscreen, the pointer lock, audio's start and opening a
// URL need.
int test_web_run_script(const char *script);

// The runner's trusted input, which Playwright sends as a user's, so it gives
// the page user activation; each returns once the page has had it: a click at
// x, y in the page's CSS pixels, and a key pressed and released, named as
// Playwright names keys, such as "KeyA" or "Enter".
void test_web_trusted_click(double x, double y);
void test_web_trusted_key_press(const char *key);

// Sends the DevTools protocol's method, such as "Input.imeSetComposition", with
// params, a JSON object, through the runner's session with the page, and
// returns once it has answered: Chromium's own input, as an IME's composition.
void test_web_devtools(const char *method, const char *params);

// Resizes the page's viewport, the runner's, to w by h CSS pixels, as a user
// resizing the browser's window would, and returns once it has; a child's
// page, which fills the viewport, follows it. The viewport stays so for the
// tests after, so a test gives it back its size.
void test_web_resize_viewport(int w, int h);
#endif

// What the macros call.

void test_register(struct test *test);
bool test_check(bool ok, const char *file, int line, const char *expr);
bool test_check_eq_int(intmax_t expected, intmax_t actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr);
bool test_check_eq_uint(uintmax_t expected, uintmax_t actual, const char *file, int line,
                        const char *expected_expr, const char *actual_expr);
bool test_check_eq_float(double expected, double actual, double tolerance, const char *file,
                         int line, const char *expected_expr, const char *actual_expr);
bool test_check_eq_str(const char *expected, const char *actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr);
bool test_check_eq_ptr(const void *expected, const void *actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr);
[[gnu::format(printf, 1, 2)]] void test_skip(const char *fmt, ...);
void test_expect_error(const char *text, const char *file, int line, const char *expr);
void test_register_child(struct test *child);
bool test_spawn(const char *name, struct test_child *child, const char *file, int line);
bool test_run_program(const char *const *argv, struct test_child *child, const char *file, int line);

// The runner, which the harness's own tests drive with tests of their own.

#if TARGET_OS_SIMULATOR
// Whether this process gets Metal, which SPAWN asks before skipping a test whose child the engine ended for want of a
// GPU adapter: Metal's own answer, unless the harness's tests put theirs in place.
extern bool (*test_gets_metal)(void);
#endif

enum test_outcome { TEST_PASSED, TEST_FAILED, TEST_SKIPPED };

struct test_counts {
    int passed, failed, skipped;
};

// Runs one test apart from the one running, and gives its outcome and the
// message a failure or skip printed: file, line and expression, or the reason.
enum test_outcome test_run_one(const struct test *test, char *message, size_t size);

// One of `count` shards of the tests a filter picks, so that a program's tests
// can run as `count` processes at once: the shard at `index`, from 0, runs
// the filter's index-th test, then every count-th after it.
struct test_shard {
    int index, count;
};

// The one shard of all the tests.
static const struct test_shard test_whole = {0, 1};

// Reads `text`, --shard's "<index>/<count>", into `*shard`. False, leaving
// `*shard` as it was, where it names no shard.
bool test_shard_parse(const char *text, struct test_shard *shard);

// Runs the tests from `first` on whose names contain `filter`, all of them for
// NULL or "", those of `shard` alone, and counts their outcomes. Each failure
// and skip is printed to `out` with its message; a NULL `out` prints nothing.
struct test_counts test_run(const struct test *first, const char *filter, struct test_shard shard, FILE *out);
