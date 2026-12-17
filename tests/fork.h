// The harness's children forked from the test program, in place of the program started anew, on desktop Linux alone.
//
// kcov counts a line by the breakpoint it writes into the program's memory, which a fork copies and an exec drops, so
// it counts what a forked child runs and nothing an exec'd one does (architecture.md, Testing). Under COG_TEST_FORK,
// which `zig build test -Dkcov` sets, main starts the forker before it does anything else: a process that forks each
// child SPAWN asks for. So a child starts as a new process of the program does, with nothing the tests before it left.

#pragma once

#if defined(__linux__) && !defined(__ANDROID__)

// Starts the forker, where COG_TEST_FORK is set, its children running run_child, given their name, and exiting with
// the code it returns. false, with errno set, if it cannot start.
bool test_fork_start(int (*run_child)(const char *name));

// Whether the forker runs, so that the calls below may be made.
bool test_fork_started(void);

// Has the forker run the TEST_CHILD name, with this process's environment as it is now and its stdout and stderr
// written to output. Gives 0, or errno's value if it could not be asked.
int test_fork_child(const char *name, int output);

// Waits for the child last asked for to end, giving waitpid's status; gives errno's value if it could not be forked.
int test_fork_wait(int *status);

// Ends the forker, if it runs, and waits for it: kcov stops tracing once the program itself ends.
void test_fork_stop(void);

#else

#include <errno.h>

// Elsewhere the forker never runs.
static inline bool test_fork_start(int (*)(const char *)) {
    return true;
}

static inline bool test_fork_started(void) {
    return false;
}

static inline int test_fork_child(const char *, int) {
    return ENOSYS;
}

static inline int test_fork_wait(int *) {
    return ENOSYS;
}

static inline void test_fork_stop(void) {}

#endif
