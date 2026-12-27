// The harness's runner and checks, and main for every test program (test.h).

#include "test.h"

#include "fork.h"

#include "cog.h"
#include "core/builtin/core.h"

#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#if defined(__wasm__)
#include <wasi/api.h>
#else
#include <signal.h>
#endif

#if TARGET_OS_SIMULATOR
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#endif

#if defined(_WIN32)
#include <windows.h>
#elif !defined(__wasm__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#if defined(__wasm__)
// On the web, the harness's page: tests/web/harness.js, which a program's test page runs it on (architecture.md,
// Testing). It stands in for the WASI calls stdio and the arguments make, and gives these, in the "test" module.

// The runner is told each test's name as it starts, which it names when the test hangs.
[[clang::import_module("test"), clang::import_name("started")]] void test_web_started(const char *name, size_t length);

// Through JSPI: runs the TEST_CHILD named name in a new page of this program, waiting for it to end, and writes its
// output, cut to output_size - 1 bytes and terminated, to output. Gives its exit code, -1 if it trapped, the web's
// abort(), or -2 if it called cog_run, which returns at once on the web.
[[clang::import_module("test"), clang::import_name("spawn")]] int test_web_spawn(const char *name, size_t length,
                                                                                 char *output, size_t output_size);

[[clang::import_module("test"), clang::import_name("run_script")]] int test_web_run_script_import(const char *script,
                                                                                                  size_t length);
[[clang::import_module("test"), clang::import_name("trusted_click")]] void test_web_trusted_click_import(double x,
                                                                                                         double y);
[[clang::import_module("test"), clang::import_name("trusted_key_press")]] void
test_web_trusted_key_press_import(const char *key, size_t length);
[[clang::import_module("test"), clang::import_name("devtools")]] void
test_web_devtools_import(const char *method, size_t method_length, const char *params, size_t params_length);
[[clang::import_module("test"), clang::import_name("resize_viewport")]] void
test_web_resize_viewport_import(int w, int h);

// cog's entry, which cog.js calls, in platform's base: a program calling neither cog_run nor cog_test_run takes it, and
// the entry points with it, by this reference.
int cog_web_start(void);
[[gnu::used]] static int (*const entry_point_reference)(void) = cog_web_start;

int test_web_run_script(const char *script) {
    return test_web_run_script_import(script, strlen(script));
}

void test_web_trusted_click(double x, double y) {
    test_web_trusted_click_import(x, y);
}

void test_web_trusted_key_press(const char *key) {
    test_web_trusted_key_press_import(key, strlen(key));
}

void test_web_devtools(const char *method, const char *params) {
    test_web_devtools_import(method, strlen(method), params, strlen(params));
}

void test_web_resize_viewport(int w, int h) {
    test_web_resize_viewport_import(w, h);
}
#endif

// The registered tests and children, each in the order their constructors ran.
static struct test *first;
static struct test **last = &first;
static struct test *first_child;
static struct test **last_child = &first_child;

// This program's path, for its children.
static const char *program;

// The arguments after the filter, for test_arg.
static char **args;
static int arg_count;

// How a child ends when it calls abort(): 128 + SIGABRT, as a shell reports it.
constexpr int aborted_exit_code = 134;

constexpr int max_expected = 8;
constexpr int max_at_end = 4;

// An error a test declared with EXPECT_ERROR, and whether it came.
struct expected {
    const char *text, *file, *expr;
    int line;
    bool seen;
};

// The test running now: its outcome so far and the messages it printed, and
// what the harness's sink heard while it ran.
struct run {
    const char *name;
    enum test_outcome outcome;
    char *message;
    size_t size, length;
    // The sink's, which cog may call from any thread: guarded by log_lock.
    struct expected expected[max_expected];
    int expected_count;
    char unexpected[512]; // the first error logged that the test did not declare
    int unexpected_count;
    // What test_at_end set, called in reverse once the test ends.
    void (*at_end[max_at_end])(void);
    int at_end_count;
};

static struct run *current;
static atomic_flag log_lock = ATOMIC_FLAG_INIT;

static void lock(void) {
    while (atomic_flag_test_and_set_explicit(&log_lock, memory_order_acquire)) {}
}

static void unlock(void) {
    atomic_flag_clear_explicit(&log_lock, memory_order_release);
}

static void append(struct test ***tail, struct test *test) {
    test->next = nullptr;
    **tail = test;
    *tail = &test->next;
}

void test_register(struct test *test) {
    append(&last, test);
}

// A child's name is unique in its program, since a spawn runs the first child registered under it: a second one exits
// the program at once, naming it.
void test_register_child(struct test *child) {
    for (const struct test *t = first_child; t; t = t->next)
        if (!strcmp(t->name, child->name)) {
            fprintf(stderr, "TEST_CHILD(%s) is defined twice in this program, and a spawn would run the first\n",
                    child->name);
            exit(1);
        }
    append(&last_child, child);
}

// Appends to the running test's message, as much as fits.
static void vsay(const char *fmt, va_list args) {
    if (current->length + 1 >= current->size) return;
    int n = vsnprintf(current->message + current->length, current->size - current->length, fmt, args);
    if (n > 0) current->length += (size_t)n;
    if (current->length >= current->size) current->length = current->size - 1;
}

[[gnu::format(printf, 1, 2)]] static void say(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsay(fmt, args);
    va_end(args);
}

static void fail(const char *file, int line, const char *check, const char *expected_expr,
                 const char *actual_expr) {
    current->outcome = TEST_FAILED;
    if (actual_expr)
        say("%s:%d: %s(%s, %s) failed\n", file, line, check, expected_expr, actual_expr);
    else
        say("%s:%d: %s(%s) failed\n", file, line, check, expected_expr);
}

bool test_check(bool ok, const char *file, int line, const char *expr) {
    if (!ok) fail(file, line, "CHECK", expr, nullptr);
    return ok;
}

bool test_check_eq_int(intmax_t expected, intmax_t actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr) {
    if (expected == actual) return true;
    fail(file, line, "CHECK_EQ_INT", expected_expr, actual_expr);
    say("  expected: %" PRIdMAX "\n  actual:   %" PRIdMAX "\n", expected, actual);
    return false;
}

bool test_check_eq_uint(uintmax_t expected, uintmax_t actual, const char *file, int line,
                        const char *expected_expr, const char *actual_expr) {
    if (expected == actual) return true;
    fail(file, line, "CHECK_EQ_UINT", expected_expr, actual_expr);
    say("  expected: %" PRIuMAX "\n  actual:   %" PRIuMAX "\n", expected, actual);
    return false;
}

bool test_check_eq_float(double expected, double actual, double tolerance, const char *file,
                         int line, const char *expected_expr, const char *actual_expr) {
    double difference = expected - actual;
    // Equality first, so infinities of one sign pass; NaN fails both.
    if (expected == actual || (difference <= tolerance && -difference <= tolerance)) return true;
    fail(file, line, "CHECK_EQ_FLOAT", expected_expr, actual_expr);
    say("  expected: %.17g (within %g)\n  actual:   %.17g\n", expected, tolerance, actual);
    return false;
}

bool test_check_eq_str(const char *expected, const char *actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr) {
    if (expected == actual || (expected && actual && strcmp(expected, actual) == 0)) return true;
    fail(file, line, "CHECK_EQ_STR", expected_expr, actual_expr);
    say(expected ? "  expected: \"%s\"\n" : "  expected: %s\n", expected ? expected : "NULL");
    say(actual ? "  actual:   \"%s\"\n" : "  actual:   %s\n", actual ? actual : "NULL");
    return false;
}

bool test_check_eq_ptr(const void *expected, const void *actual, const char *file, int line,
                       const char *expected_expr, const char *actual_expr) {
    if (expected == actual) return true;
    fail(file, line, "CHECK_EQ_PTR", expected_expr, actual_expr);
    say("  expected: %p\n  actual:   %p\n", expected, actual);
    return false;
}

void test_skip(const char *fmt, ...) {
    if (current->outcome == TEST_PASSED) current->outcome = TEST_SKIPPED;
    va_list args;
    va_start(args, fmt);
    vsay(fmt, args);
    va_end(args);
    say("\n");
}

void test_expect_error(const char *text, const char *file, int line, const char *expr) {
    lock();
    if (current->expected_count < max_expected) {
        current->expected[current->expected_count++] = (struct expected){text, file, expr, line, false};
    } else {
        current->outcome = TEST_FAILED;
        say("%s:%d: EXPECT_ERROR(%s) failed: more than %d in one test\n", file, line, expr, max_expected);
    }
    unlock();
}

void test_at_end(void (*fn)(void)) {
    if (current->at_end_count < max_at_end) {
        current->at_end[current->at_end_count++] = fn;
    } else {
        current->outcome = TEST_FAILED;
        say("test_at_end failed: more than %d in one test\n", max_at_end);
    }
}

// cog's log sink while a test runs: it checks each error against the test's declarations.
static void harness_sink(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    lock();
    if (current) {
        if (level == COG_LOG_FATAL) {
            // cog aborts once this returns: the test's name and the message are all that is left to say.
            fprintf(stderr, "FATAL %s: %s\n", current->name, message);
        } else {
            bool declared = false;
            for (int i = 0; i < current->expected_count; i++)
                if (strstr(message, current->expected[i].text)) current->expected[i].seen = declared = true;
            if (!declared && current->unexpected_count++ == 0)
                snprintf(current->unexpected, sizeof current->unexpected, "%s", message);
        }
    }
    unlock();
}

// Makes the harness cog's log sink, at the default level, whatever the test set.
static void install_sink(void) {
    core_api->on_log(harness_sink, nullptr);
    core_api->set_log_level(COG_LOG_INFO);
}

// Fails the running test for what the sink heard: errors it did not declare, and declared ones that never came.
static void check_log(void) {
    if (current->unexpected_count > 0) {
        current->outcome = TEST_FAILED;
        say("unexpected error: %s\n", current->unexpected);
        if (current->unexpected_count > 1) say("  and %d more\n", current->unexpected_count - 1);
    }
    for (int i = 0; i < current->expected_count; i++) {
        struct expected *e = &current->expected[i];
        if (e->seen) continue;
        current->outcome = TEST_FAILED;
        say("%s:%d: EXPECT_ERROR(%s) failed: no such error was logged\n", e->file, e->line, e->expr);
    }
}

// Natively, the file in COG_TEST_TRACE's folder that names the test this process runs, so that a CI step stopped in a
// hang says which test it stopped in; removed once every test has run, so only a process stopped or crashed leaves
// one. Empty without COG_TEST_TRACE, and for a child.
static char trace_path[1024];

// Writes name into the trace file, in place of the test before it.
static void trace_test(const char *name) {
    if (!trace_path[0]) return;
    FILE *file = fopen(trace_path, "w");
    if (!file) return;
    fprintf(file, "%s\n", name);
    fclose(file);
}

// Runs a test or a child with the harness as cog's log sink, or with cog's own console.
static enum test_outcome run_with(const struct test *test, char *message, size_t size, bool harness_sinks) {
    struct run run = {.name = test->name, .outcome = TEST_PASSED, .message = message, .size = size};
    if (size > 0) message[0] = '\0';
    lock();
    struct run *outer = current;
    current = &run;
    unlock();
    if (harness_sinks) install_sink();
#if defined(__wasm__)
    if (!outer) test_web_started(test->name, strlen(test->name));
#else
    if (!outer) trace_test(test->name);
#endif
    // Each test's errors are logged at their first failure, however recently the test before failed the same way.
    cog_forget_logged_errors();
    test->fn();
    while (run.at_end_count > 0) run.at_end[--run.at_end_count]();
    if (harness_sinks) install_sink();
    lock();
    check_log();
    current = outer;
    unlock();
    return run.outcome;
}

enum test_outcome test_run_one(const struct test *test, char *message, size_t size) {
    return run_with(test, message, size, true);
}

bool test_shard_parse(const char *text, struct test_shard *shard) {
    int index, count, end = 0;
    if (sscanf(text, "%d/%d%n", &index, &count, &end) != 2 || text[end] != '\0' || index < 0 || index >= count)
        return false;
    *shard = (struct test_shard){index, count};
    return true;
}

struct test_counts test_run(const struct test *test, const char *filter, struct test_shard shard, FILE *out) {
    struct test_counts counts = {};
    char message[4096];
    for (int picked = 0; test; test = test->next) {
        if (filter && !strstr(test->name, filter)) continue;
        if (picked++ % shard.count != shard.index) continue;
        switch (test_run_one(test, message, sizeof message)) {
        case TEST_PASSED:
            counts.passed++;
            break;
        case TEST_FAILED:
            counts.failed++;
            if (out) fprintf(out, "FAIL %s\n%s", test->name, message);
            break;
        case TEST_SKIPPED:
            counts.skipped++;
            if (out) fprintf(out, "SKIP %s: %s", test->name, message);
            break;
        }
        if (out) fflush(out);
    }
    return counts;
}

static bool spawn_failed(const char *file, int line, const char *what, const char *why) {
    current->outcome = TEST_FAILED;
    say("%s:%d: %s failed: %s\n", file, line, what, why);
    return false;
}

// Whether the line at `line` is one the system wrote into a child's output, not cog or the child. Apple's frameworks
// log through NSLog and CFLog to stderr where no terminal reads it, as macOS's Text Services Manager does while the
// layout switches or Caps Lock toggles, each line starting with the time and the process, such as "2026-12-13
// 09:32:32.200 test-platform[10292:28752] TSM ...". Mali's Vulkan driver on Android writes a line to stderr as it
// loads, where it cannot read its kernel module's parameters, as under adb shell. cog's lines start with their level
// and a failed check's with its file, never so.
static bool is_system_line(const char *line) {
    static const char mali[] = "Could not open module param file '/sys/module/mali_kbase/";
    if (strncmp(line, mali, sizeof mali - 1) == 0) return true;
    for (const char *shape = "0000-00-00 00:00:00.000 "; *shape; shape++, line++)
        if (*shape == '0' ? *line < '0' || *line > '9' : *line != *shape) return false;
    line += strcspn(line, "[ \n");
    if (*line++ != '[') return false;
    size_t pid = strspn(line, "0123456789");
    if (!pid || line[pid] != ':') return false;
    line += pid + 1;
    size_t thread = strspn(line, "0123456789abcdefABCDEF");
    return thread && line[thread] == ']' && line[thread + 1] == ' ';
}

// Drops the lines the system wrote from a child's output.
static void drop_system_lines(char *output) {
    char *kept = output;
    for (const char *line = output; *line;) {
        size_t length = strcspn(line, "\n");
        if (line[length] == '\n') length++;
        if (!is_system_line(line)) {
            memmove(kept, line, length);
            kept += length;
        }
        line += length;
    }
    *kept = '\0';
}

// Keeps what fits of a child's output.
static void keep_output(struct test_child *child, size_t *length, const char *bytes, size_t n) {
    size_t room = sizeof child->output - 1 - *length;
    if (n > room) n = room;
    memcpy(child->output + *length, bytes, n);
    *length += n;
    child->output[*length] = '\0';
}

#if defined(_WIN32)
// Appends arg, in UTF-8, to the command line of room characters at *at, quoted
// as the C runtime splits it; false if it does not fit.
static bool append_argument(wchar_t *command, size_t room, size_t *at, const char *arg) {
    wchar_t wide[4096];
    if (MultiByteToWideChar(CP_UTF8, 0, arg, -1, wide, 4096) == 0) return false;
    size_t n = *at;
#define PUT(c)                                                                            \
    do {                                                                                  \
        if (n + 1 >= room) return false;                                                  \
        command[n++] = (c);                                                               \
    } while (0)
    if (n > 0) PUT(L' ');
    PUT(L'"');
    for (const wchar_t *c = wide;; c++) {
        size_t backslashes = 0;
        for (; *c == L'\\'; c++) backslashes++;
        // Backslashes double before a quote, the closing one included, and the quote is escaped.
        if (*c == L'\0' || *c == L'"') backslashes = backslashes * 2 + (*c == L'"');
        for (size_t i = 0; i < backslashes; i++) PUT(L'\\');
        if (*c == L'\0') break;
        PUT(*c);
    }
    PUT(L'"');
#undef PUT
    command[n] = L'\0';
    *at = n;
    return true;
}
#endif

#if !defined(_WIN32) && !defined(__wasm__)
// Starts argv[0] with its arguments, its stdout and stderr written to output, whose pipe's read_end it closes. Gives
// 0, or errno's value. `forked` is the TEST_CHILD the arguments run, or NULL: where the forker runs, it forks the child
// instead, and *pid is 0.
static int start_process(const char *const *argv, const char *forked, int read_end, int output, pid_t *pid) {
    if (forked && test_fork_started()) {
        *pid = 0;
        return test_fork_child(forked, output);
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addclose(&actions, read_end);
    posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, output, STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, output);
    int error = posix_spawn(pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    return error;
}

// Waits for what start_process started, giving waitpid's status; gives 0, or errno's value.
static int wait_for_process(pid_t pid, int *status) {
    if (pid == 0) return test_fork_wait(status);
    while (waitpid(pid, status, 0) < 0)
        if (errno != EINTR) return errno;
    return 0;
}
#endif

// Runs argv[0] with its arguments and waits for it to end, filling *child;
// `what` names the call in a failure. `forked` is the TEST_CHILD the arguments
// run, which start_process may fork, or NULL.
static bool run_process(const char *const *argv, const char *forked, struct test_child *child, const char *what,
                        const char *file, int line) {
    *child = (struct test_child){.exit_code = -1};
#if defined(__wasm__)
    (void)argv, (void)forked, (void)file, (void)line;
    test_skip("%s: no programs to run on the web", what);
    return false;
#else
    size_t length = 0;
    char buffer[512];
#if defined(_WIN32)
    (void)forked;
    static wchar_t command[32768], path[4096];
    if (MultiByteToWideChar(CP_UTF8, 0, argv[0], -1, path, 4096) == 0)
        return spawn_failed(file, line, what, "its path is too long");
    size_t at = 0;
    for (const char *const *arg = argv; *arg; arg++)
        if (!append_argument(command, sizeof command / sizeof *command, &at, *arg))
            return spawn_failed(file, line, what, "its command line is too long");

    SECURITY_ATTRIBUTES inherited = {.nLength = sizeof inherited, .bInheritHandle = TRUE};
    HANDLE read_end, write_end;
    if (!CreatePipe(&read_end, &write_end, &inherited, 0)) return spawn_failed(file, line, what, "CreatePipe");
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup = {
        .cb = sizeof startup,
        .dwFlags = STARTF_USESTDHANDLES,
        .hStdInput = GetStdHandle(STD_INPUT_HANDLE),
        .hStdOutput = write_end,
        .hStdError = write_end,
    };
    PROCESS_INFORMATION process;
    // With no console of its own, the child never attaches to one, nor opens a terminal's window, which could take the
    // foreground from a test's window: its output goes to the pipe alone.
    BOOL started =
        CreateProcessW(path, command, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    CloseHandle(write_end);
    if (!started) {
        CloseHandle(read_end);
        return spawn_failed(file, line, what, "CreateProcess");
    }
    DWORD got;
    while (ReadFile(read_end, buffer, sizeof buffer, &got, nullptr) && got > 0) keep_output(child, &length, buffer, got);
    CloseHandle(read_end);
    // Windows' C runtime writes the child's "\n" as "\r\n"; its lines end in "\n" here, as everywhere else.
    char *kept = child->output;
    for (const char *c = child->output; *c; c++)
        if (c[0] != '\r' || c[1] != '\n') *kept++ = *c;
    *kept = '\0';
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    child->exit_code = (int)code;
#else
    int pipe_ends[2];
    if (pipe(pipe_ends) != 0) return spawn_failed(file, line, what, strerror(errno));
    pid_t pid;
    int error = start_process(argv, forked, pipe_ends[0], pipe_ends[1], &pid);
    close(pipe_ends[1]);
    if (error) {
        close(pipe_ends[0]);
        return spawn_failed(file, line, what, strerror(error));
    }
    for (ssize_t got; (got = read(pipe_ends[0], buffer, sizeof buffer)) != 0;) {
        if (got > 0) keep_output(child, &length, buffer, (size_t)got);
        else if (errno != EINTR) break;
    }
    close(pipe_ends[0]);
    int status;
    error = wait_for_process(pid, &status);
    if (error) return spawn_failed(file, line, what, strerror(error));
    if (WIFEXITED(status)) child->exit_code = WEXITSTATUS(status);
#endif
    drop_system_lines(child->output);
    child->aborted = child->exit_code == aborted_exit_code;
    if (child->aborted) child->exit_code = -1;
    return true;
#endif
}

#if TARGET_OS_SIMULATOR
// Whether Metal gives this process a device: Metal's MTLCreateSystemDefaultDevice, which the engine's libraries link,
// looked up since the harness is C. Its device, retained, is let go at once.
static bool process_gets_metal(void) {
    CFTypeRef (*default_device)(void) = (CFTypeRef (*)(void))dlsym(RTLD_DEFAULT, "MTLCreateSystemDefaultDevice");
    CFTypeRef device = default_device ? default_device() : nullptr;
    if (device) CFRelease(device);
    return device;
}

bool (*test_gets_metal)(void) = process_gets_metal;

// What iOS's test runner spawns before running a program in the Simulator: where it fails, a spawned process gets no
// Metal, and the runner runs the program as an app instead.
TEST_CHILD(gets_a_metal_device) {
    test_register_builtins();
    test_get_apis();
    CHECK(process_gets_metal());
}
#endif

bool test_spawn(const char *name, struct test_child *child, const char *file, int line) {
#if defined(__wasm__)
    // A page of this program's own stands for the child's process.
    (void)file, (void)line;
    *child = (struct test_child){.exit_code = -1};
    int code = test_web_spawn(name, strlen(name), child->output, sizeof child->output);
    // What a child checks after cog_run would run before its first frame, where the browser runs them after main.
    if (code == -2) {
        test_skip("SPAWN(%s): its child calls cog_run, which returns at once on the web; the smoke run checks it", name);
        return false;
    }
    if (code == -1) child->aborted = true;
    else child->exit_code = code;
    drop_system_lines(child->output);
    return true;
#else
    char what[160];
    snprintf(what, sizeof what, "SPAWN(%s)", name);
    const char *path = program;
#if defined(_WIN32)
    // Windows runs this very file, whatever the program was started as.
    wchar_t wide[MAX_PATH];
    static char module[4 * MAX_PATH];
    DWORD wide_length = GetModuleFileNameW(nullptr, wide, MAX_PATH);
    if (wide_length == 0 || wide_length == MAX_PATH ||
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, module, sizeof module, nullptr, nullptr) == 0) {
        *child = (struct test_child){.exit_code = -1};
        return spawn_failed(file, line, what, "its path is too long");
    }
    path = module;
#endif
    const char *argv[] = {path, "--child", name, nullptr};
    if (!run_process(argv, name, child, what, file, line)) return false;
#if TARGET_OS_SIMULATOR
    // A process spawned in the Simulator may get no Metal, as where the Mac lends the Simulator no GPU: the engine, in
    // gfx's native device, then ends the child finding no GPU adapter. Where this process, which the child's Simulator
    // runs too, gets none either, the test skips, as on a machine lacking what it needs; with Metal, it fails.
    const char *no_adapter = child->exit_code == 1 ? strstr(child->output, "ERROR: cog_run: no GPU adapter: ") : nullptr;
    if (no_adapter && !test_gets_metal()) {
        const char *message = no_adapter + strlen("ERROR: ");
        test_skip("%s: the process spawned in the Simulator gets no Metal: %.*s", what, (int)strcspn(message, "\n"),
                  message);
        return false;
    }
#endif
    return true;
#endif
}

bool test_run_program(const char *const *argv, struct test_child *child, const char *file, int line) {
    char what[160];
    snprintf(what, sizeof what, "RUN_PROGRAM(%s)", argv[0]);
    return run_process(argv, nullptr, child, what, file, line);
}

#if !defined(__wasm__)
// A child's abort() ends it by this exit, quietly: no crash report, core dump,
// abort dialog or Windows Error Reporting.
static void exit_aborted(int) {
    _Exit(aborted_exit_code);
}
#endif

// A child's main: runs the TEST_CHILD `name`, printing its failures, if any.
static int run_child(const char *name) {
    const struct test *child = first_child;
    while (child && strcmp(child->name, name) != 0) child = child->next;
    if (!child) {
        printf("no TEST_CHILD named %s\n", name);
        return 2;
    }
#if !defined(__wasm__)
    signal(SIGABRT, exit_aborted);
#endif
    // What the child prints survives its abort.
    setvbuf(stdout, nullptr, _IONBF, 0);
    char message[4096];
    enum test_outcome outcome = run_with(child, message, sizeof message, false);
    fputs(message, stdout);
    return outcome == TEST_FAILED ? 1 : 0;
}

const char *test_arg(int i) {
    return i >= 0 && i < arg_count ? args[i] : nullptr;
}

#define TEST_API_DEFINE(module) const struct cog_##module##_api *module##_api;
TEST_APIS(TEST_API_DEFINE)

void test_get_apis(void) {
#define TEST_API_GET(module) module##_api = cog_##module##_api_get();
    TEST_APIS(TEST_API_GET)
}

void test_register_builtins(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
}

void test_register_headless(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_gfx_default_font_register();
    cog_network_headless_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_tween_builtin_register();
    cog_storefront_standalone_register();
    cog_localization_builtin_register();
    cog_decoder_register_builtins();
}

// The program's name without its directories, for the counts' line.
static const char *program_name(const char *path) {
    const char *name = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\') name = c + 1;
    return name;
}

#if defined(__wasm__)
// The program's arguments from the page, through WASI's calls, which it stands in for: cog's entry calls main with
// none.
static char **web_arguments(int *argc) {
    __wasi_size_t count, size;
    if (__wasi_args_sizes_get(&count, &size) != 0) {
        *argc = 0;
        return nullptr;
    }
    char **argv = calloc(count + 1, sizeof *argv);
    char *bytes = malloc(size);
    if (!argv || !bytes) abort();
    if (__wasi_args_get((uint8_t **)argv, (uint8_t *)bytes) != 0) count = 0;
    argv[count] = nullptr;
    *argc = (int)count;
    return argv;
}
#endif

// Ends the process with code, its output flushed. On Android it skips the static destructors: Mali's Vulkan driver
// crashes in its own as the process exits, its threads still running while the device it made lives.
static int end_process(int code) {
#if defined(__ANDROID__)
    fflush(nullptr);
    _Exit(code);
#endif
    return code;
}

int main(int argc, char **argv) {
#if defined(__wasm__)
    argv = web_arguments(&argc);
#endif
    program = argc > 0 ? argv[0] : "";
    if (argc == 3 && strcmp(argv[1], "--child") == 0) return end_process(run_child(argv[2]));
    // "--shard <index>/<count>", first, runs that shard of the tests; it is taken off before the filter is read.
    struct test_shard shard = test_whole;
    if (argc > 2 && strcmp(argv[1], "--shard") == 0) {
        if (!test_shard_parse(argv[2], &shard)) {
            fprintf(stderr, "%s: --shard names no shard, <index>/<count>: %s\n", program_name(program), argv[2]);
            return end_process(2);
        }
        argv[2] = argv[0];
        argv += 2;
        argc -= 2;
    }
    if (!test_fork_start(run_child)) {
        fprintf(stderr, "%s: its children cannot be forked: %s\n", program_name(program), strerror(errno));
        return 1;
    }
    // After the forker starts, so that a forked child, as one started anew, composes its own registry.
    test_register_builtins();
    test_get_apis();
    const char *filter = argc > 1 ? argv[1] : nullptr;
    if (argc > 2) args = argv + 2, arg_count = argc - 2;
#if !defined(__wasm__)
    const char *trace_folder = getenv("COG_TEST_TRACE");
#if defined(_WIN32)
    unsigned long process_id = GetCurrentProcessId();
#else
    unsigned long process_id = (unsigned long)getpid();
#endif
    if (trace_folder && *trace_folder)
        snprintf(trace_path, sizeof trace_path, "%s/%s-%lu.txt", trace_folder, program_name(program), process_id);
#endif
    // The report goes to stderr, which the build shows for a run whose output it captures.
    struct test_counts counts = test_run(first, filter, shard, stderr);
    test_fork_stop();
#if !defined(__wasm__)
    if (trace_path[0]) remove(trace_path);
#endif
    fprintf(stderr, "%s: %d passed, %d failed, %d skipped\n", argc > 0 ? program_name(argv[0]) : "tests",
            counts.passed, counts.failed, counts.skipped);
    return end_process(counts.failed ? 1 : 0);
}
