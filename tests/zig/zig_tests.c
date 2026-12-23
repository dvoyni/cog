// The harness's side of the Zig binding's tests, bindings/zig/cog_tests.zig, which are Zig but for what test.h's macros
// and structs give C alone.

#include "test.h"

// Registers each of the binding's tests and its child, in Zig.
void zig_tests_register(void);

[[gnu::constructor]] static void register_zig_tests(void) {
    zig_tests_register();
}

// Runs a Zig test's child, named as the test is, which must write exactly output, and be aborted or exit with 0.
void zig_test_run_child(const char *name, const char *output, bool is_aborted) {
    struct test_child child;
    if (!test_spawn(name, &child, __FILE__, __LINE__)) return;
    CHECK_EQ_STR(output, child.output);
    CHECK_EQ_INT(is_aborted, child.aborted);
    CHECK_EQ_INT(is_aborted ? -1 : 0, child.exit_code);
}
