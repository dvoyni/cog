// The harness's runner and checks, and main for every test program (test.h).

#include "test.h"

#include <inttypes.h>
#include <stdarg.h>
#include <string.h>

// The registered tests, in the order their constructors ran.
static struct test *first;
static struct test **last = &first;

// The test running now: its outcome so far and the messages it printed.
struct run {
    enum test_outcome outcome;
    char *message;
    size_t size, length;
};

static struct run *current;

void test_register(struct test *test) {
    test->next = nullptr;
    *last = test;
    last = &test->next;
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

enum test_outcome test_run_one(const struct test *test, char *message, size_t size) {
    struct run run = {TEST_PASSED, message, size, 0};
    if (size > 0) message[0] = '\0';
    struct run *outer = current;
    current = &run;
    test->fn();
    current = outer;
    return run.outcome;
}

struct test_counts test_run(const struct test *test, const char *filter, FILE *out) {
    struct test_counts counts = {};
    char message[4096];
    for (; test; test = test->next) {
        if (filter && !strstr(test->name, filter)) continue;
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

// The program's name without its directories, for the counts' line.
static const char *program_name(const char *path) {
    const char *name = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\') name = c + 1;
    return name;
}

int main(int argc, char **argv) {
    const char *filter = argc > 1 ? argv[1] : nullptr;
    struct test_counts counts = test_run(first, filter, stdout);
    printf("%s: %d passed, %d failed, %d skipped\n", argc > 0 ? program_name(argv[0]) : "tests",
           counts.passed, counts.failed, counts.skipped);
    return counts.failed ? 1 : 0;
}
