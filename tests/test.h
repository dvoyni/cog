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
// test without one, and ends with the counts of passed, failed and skipped
// tests. Any failure makes it exit with 1.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

struct test {
    const char *name;
    void (*fn)(void);
    struct test *next;
};

// Defines a test named `name`, registered before main runs. Registration is a
// constructor, which Mach-O, ELF, PE/COFF and wasm32-wasi all run.
#define TEST(name)                                                                        \
    static void test_fn_##name(void);                                                     \
    static struct test test_##name = {#name, test_fn_##name, nullptr};                   \
    [[gnu::constructor]] static void test_register_##name(void) { test_register(&test_##name); } \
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

// The runner, which the harness's own tests drive with tests of their own.

enum test_outcome { TEST_PASSED, TEST_FAILED, TEST_SKIPPED };

struct test_counts {
    int passed, failed, skipped;
};

// Runs one test apart from the one running, and gives its outcome and the
// message a failure or skip printed: file, line and expression, or the reason.
enum test_outcome test_run_one(const struct test *test, char *message, size_t size);

// Runs the tests from `first` on whose names contain `filter`, all of them for
// NULL or "", and counts their outcomes. Each failure and skip is printed to
// `out` with its message; a NULL `out` prints nothing.
struct test_counts test_run(const struct test *first, const char *filter, FILE *out);
