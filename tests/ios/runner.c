// iOS's test runner, a program for the Mac that `zig build test` runs once per test program for the arm64 Simulator
// (architecture.md, Testing):
//
//     runner <cogtool> <cog> <program> [<argument>...]
//
// It checks that a Simulator device is booted, then runs the program in it through `xcrun simctl spawn booted` with the
// arguments, the filter first, and GITHUB_ACTIONS and COG_NETWORK_SERVER as the runner has them, and exits with the
// program's exit code, which simctl returns. A spawned process sees the Mac's files, so the program runs where the build wrote it, by its full
// path, which it spawns its children by: nothing is copied. Its output comes through as it writes it.
//
// A spawned process may get no Metal, as where the Mac lends the Simulator no GPU, while an app's process gets it. So
// first the program's own child gets_a_metal_device asks Metal in a spawned process, and where it gets none, or where
// COG_SIMULATOR_APP is set, the program runs as an app instead: <cogtool>, the host's, bundles it for the Simulator
// with the notices in the folder <cog>, then simctl installs it, launches it with the arguments and its console, which
// carries its output, and uninstalls it. simctl gives no app's exit code, so the program's last line, the counts it
// writes as it ends, tells its outcome: it passed where it counts no test failed. Several runners run at once, and iOS
// suspends an app another one covers, so apps take turns, by a lock on a file.

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

// What run gives when the program could not be started at all, as when it is not there.
constexpr int not_started = -1;

// Waits for the process pid to end, and gives its exit code, 1 for any other end.
static int wait_for(pid_t pid) {
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return 1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

// Starts argv[0], looked up on PATH, with its arguments up to a NULL, its output going to output, or to the runner's
// own where output is -1: its pid, or 0 where it could not be started.
static pid_t start(const char *const *argv, int output) {
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (output >= 0) {
        posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&actions, output, STDERR_FILENO);
    }
    pid_t pid;
    int error = posix_spawnp(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    return error ? 0 : pid;
}

// Runs argv as start does, and gives its exit code, or not_started. Its output goes to the runner's own, but nowhere
// where quiet.
static int run(const char *const *argv, bool quiet) {
    int output = quiet ? open("/dev/null", O_WRONLY) : -1;
    pid_t pid = start(argv, output);
    if (output >= 0) close(output);
    return pid ? wait_for(pid) : not_started;
}

// The last part of a path, after its last slash.
static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

// Whether a process spawned in the booted device gets Metal, as the program's child gets_a_metal_device answers.
static bool spawned_process_gets_metal(const char *program) {
    const char *child[] = {"xcrun", "simctl", "spawn", "booted", program, "--child", "gets_a_metal_device", nullptr};
    return run(child, true) == 0;
}

// What the app's console showed: whether the program's counts came, and the failures they count.
typedef struct console {
    const char *name, *id;
    bool counted;
    int failed;
} console;

// Takes one line of the app's console, its pty's "\r" taken off: simctl's own naming the app's process, "<id>: <pid>",
// is left out; the program's are printed, its counts read.
static void take_line(console *console, const char *line) {
    size_t id_length = strlen(console->id);
    if (strncmp(line, console->id, id_length) == 0 && line[id_length] == ':') return;
    puts(line);
    size_t name_length = strlen(console->name);
    int passed, failed, skipped, end = 0;
    if (strncmp(line, console->name, name_length) == 0 &&
        sscanf(line + name_length, ": %d passed, %d failed, %d skipped%n", &passed, &failed, &skipped, &end) == 3 &&
        line[name_length + end] == '\0') {
        console->counted = true;
        console->failed = failed;
    }
}

// Launches the installed app id with the arguments and its console, reading it line by line until the app ends, and
// gives whether it counted no failure.
static bool launch(console *console, int argument_count, char **arguments) {
    const char *command[argument_count + 7];
    command[0] = "xcrun", command[1] = "simctl", command[2] = "launch", command[3] = "--console-pty";
    command[4] = "booted", command[5] = console->id;
    for (int i = 0; i <= argument_count; i++) command[i + 6] = arguments[i];
    int pipe_ends[2];
    if (pipe(pipe_ends) != 0) {
        fprintf(stderr, "%s: no pipe for its console: %s\n", console->name, strerror(errno));
        return false;
    }
    pid_t pid = start(command, pipe_ends[1]);
    close(pipe_ends[1]);
    FILE *output = fdopen(pipe_ends[0], "r");
    char *line = nullptr;
    size_t size = 0;
    ssize_t length;
    while (output && (length = getline(&line, &size, output)) >= 0) {
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = '\0';
        take_line(console, line);
    }
    free(line);
    if (output) fclose(output);
    int launched = pid ? wait_for(pid) : not_started;
    fflush(stdout);
    if (launched != 0) {
        fprintf(stderr, "%s: xcrun simctl launch failed\n", console->name);
        return false;
    }
    if (!console->counted) {
        fprintf(stderr, "%s: its app ended without the line counting its tests, so it never ran to its end\n",
                console->name);
        return false;
    }
    return console->failed == 0;
}

// Waits until no other runner's app runs, and holds its place until the runner ends, which closes the file.
static void take_app_turn() {
    const char *temporary = getenv("TMPDIR");
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/cog-ios-test-runner.lock", temporary && *temporary ? temporary : "/tmp");
    int file = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (file < 0 || flock(file, LOCK_EX) != 0) fprintf(stderr, "%s: no lock: %s\n", path, strerror(errno));
}

// Runs the program as an app: bundled into a folder of its own, installed, launched with the arguments and uninstalled,
// that folder deleted. Gives the runner's exit code.
static int run_as_app(const char *cogtool, const char *cog, const char *program, int argument_count,
                      char **arguments) {
    take_app_turn();
    const char *name = base_name(program);
    // An id's words take letters and digits alone.
    char id[PATH_MAX] = "com.dvoyni.cog.test.";
    for (const char *c = name, *letter = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; *c; c++)
        if (strchr(letter, *c)) strncat(id, c, 1);
    const char *temporary = getenv("TMPDIR");
    char folder[PATH_MAX];
    snprintf(folder, sizeof folder, "%s/cog-%s-XXXXXX", temporary && *temporary ? temporary : "/tmp", name);
    if (!mkdtemp(folder)) {
        fprintf(stderr, "%s: no folder to bundle it in: %s\n", name, strerror(errno));
        return 1;
    }
    char app[PATH_MAX];
    snprintf(app, sizeof app, "%s/%s.app", folder, name);
    const char *bundle[] = {cogtool, "bundle", "ios", "--simulator", "--out", folder, "--cog", cog, "--name", name,
                            "--id", id, "--version", "0.1.0", program, nullptr};
    const char *install[] = {"xcrun", "simctl", "install", "booted", app, nullptr};
    const char *uninstall[] = {"xcrun", "simctl", "uninstall", "booted", id, nullptr};
    const char *delete_folder[] = {"rm", "-rf", folder, nullptr};
    bool passed = false;
    if (run(bundle, false) != 0)
        fprintf(stderr, "%s: cogtool could not bundle it as a Simulator app\n", name);
    else if (run(install, false) != 0)
        fprintf(stderr, "%s: xcrun simctl install failed\n", name);
    else {
        passed = launch(&(console){.name = name, .id = id}, argument_count, arguments);
        run(uninstall, false);
    }
    run(delete_folder, false);
    return passed ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: runner <cogtool> <cog> <program> [<argument>...]\n");
        return 2;
    }
    const char *name = base_name(argv[3]);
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
    if (!realpath(argv[3], program)) {
        fprintf(stderr, "%s: %s\n", argv[3], strerror(errno));
        return 1;
    }
    // GitHub Actions' disposable runner, which a test may disturb, runs the Simulator too: the program hears so as it
    // would natively, through the variable simctl passes on without its prefix, to a spawned process and an app alike.
    const char *actions = getenv("GITHUB_ACTIONS");
    if (actions && *actions) setenv("SIMCTL_CHILD_GITHUB_ACTIONS", actions, 1);
    // The port of the tests' server on the Mac, whose localhost is the Simulator's too.
    const char *port = getenv("COG_NETWORK_SERVER");
    if (port) setenv("SIMCTL_CHILD_COG_NETWORK_SERVER", port, 1);
    const char *asked = getenv("COG_SIMULATOR_APP");
    if (asked && *asked) {
        printf("%s: COG_SIMULATOR_APP is set, so it runs as a Simulator app\n", name);
        return run_as_app(argv[1], argv[2], program, argc - 4, argv + 4);
    }
    if (!spawned_process_gets_metal(program)) {
        printf("%s: a process spawned in the Simulator gets no Metal, so it runs as a Simulator app\n", name);
        return run_as_app(argv[1], argv[2], program, argc - 4, argv + 4);
    }
    // xcrun simctl spawn booted <program> <argument>..., NULL.
    const char *spawn[argc + 2];
    spawn[0] = "xcrun", spawn[1] = "simctl", spawn[2] = "spawn", spawn[3] = "booted", spawn[4] = program;
    for (int i = 4; i <= argc; i++) spawn[i + 1] = argv[i];
    return run(spawn, false);
}
