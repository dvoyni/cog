// iOS's test runner, a program for the Mac that `zig build test` runs once per test program for the arm64 Simulator
// (architecture.md, Testing):
//
//     runner <program> [<argument>...]
//
// It checks that a Simulator device is booted, then runs the program in it through `xcrun simctl spawn booted` with the
// arguments, the filter first, and GITHUB_ACTIONS as the runner has it, and exits with the program's exit code, which
// simctl returns. A spawned process sees the Mac's files, so the program runs where the build wrote it, by its full
// path, which it spawns its children by: nothing is copied. Its output comes through as it writes it.

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

// What run gives when the program could not be started at all, as when it is not there.
constexpr int not_started = -1;

// Runs argv[0], looked up on PATH, with its arguments up to a NULL, and gives its exit code, or not_started. Its output
// goes to the runner's own, but nowhere where quiet.
static int run(const char *const *argv, bool quiet) {
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (quiet) {
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    }
    pid_t pid;
    int error = posix_spawnp(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) return not_started;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return 1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

// The last part of a path, after its last slash.
static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: runner <program> [<argument>...]\n");
        return 2;
    }
    const char *name = base_name(argv[1]);
    // A booted device answers for its environment; with none, simctl says so and fails.
    const char *booted[] = {"xcrun", "simctl", "getenv", "booted", "HOME", nullptr};
    int state = run(booted, true);
    if (state == not_started) {
        fprintf(stderr, "the Simulator's tests run through xcrun, which is not on PATH: install Xcode\n");
        return 1;
    }
    if (state != 0) {
        fprintf(stderr, "no booted Simulator to run %s in: list the devices with `xcrun simctl list devices`, then boot "
                        "one, headless, with `xcrun simctl boot <name or UDID>`, or make one first with `xcrun simctl "
                        "create <name> <device type> <runtime>`\n",
                name);
        return 1;
    }
    // simctl spawn runs the process in the device's data folder, so a relative path would name nothing there.
    char program[PATH_MAX];
    if (!realpath(argv[1], program)) {
        fprintf(stderr, "%s: %s\n", argv[1], strerror(errno));
        return 1;
    }
    // GitHub Actions' disposable runner, which a test may disturb, runs the Simulator too: the program hears so as it
    // would natively, through the variable simctl passes on without its prefix.
    const char *actions = getenv("GITHUB_ACTIONS");
    if (actions && *actions) setenv("SIMCTL_CHILD_GITHUB_ACTIONS", actions, 1);
    // xcrun simctl spawn booted <program> <argument>..., NULL.
    const char *spawn[argc + 4];
    spawn[0] = "xcrun", spawn[1] = "simctl", spawn[2] = "spawn", spawn[3] = "booted", spawn[4] = program;
    for (int i = 2; i <= argc; i++) spawn[i + 3] = argv[i];
    return run(spawn, false);
}
