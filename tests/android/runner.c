// Android's test runner, a program for the host that `zig build test` runs once per test program for an Android
// target, and `zig build test-apk` once for the examples' APKs (architecture.md, Testing):
//
//     runner <device folder> <program> [<argument>...]
//     runner --apk <apk> <package> [<apk> <package>...]
//
// It checks that adb sees a device. Given a program, it pushes it into a folder of its own under the device folder,
// runs it there through adb shell with the arguments, the filter first, its temporary files there too and
// GITHUB_ACTIONS as the runner has it, then removes the folder, and exits with the program's exit code, which adb shell
// returns. Where the tests' server runs it, tests/network/server.js, it passes the server's port on in
// COG_NETWORK_SERVER too, reached on the device through adb reverse. The program's output comes through as it writes
// it. Given APKs, it takes each in turn: installs it, starts its CogActivity, waits with no time limit for the line cog
// logs as it starts, and where its example logs errors on purpose for its process to end by itself, then stops the
// package, prints the errors it logged and uninstalls it, and exits with 0 once every one's line came with no error
// logged. adb is found on PATH, else in the platform-tools of the SDK that ANDROID_HOME, then ANDROID_SDK_ROOT, names,
// and honours ANDROID_SERIAL, which names the device where several are attached.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

// What run gives when the program could not be started at all, as when it is not there.
constexpr int not_started = -1;

#if defined(_WIN32)

// Appends argument to command, quoted as CommandLineToArgvW and the C runtime split a command line back.
static void append_quoted(char *command, size_t size, const char *argument) {
    size_t at = strlen(command);
    if (at && at + 1 < size) command[at++] = ' ';
    if (at + 1 < size) command[at++] = '"';
    for (const char *c = argument;; c++) {
        size_t backslashes = 0;
        while (*c == '\\') backslashes++, c++;
        // Backslashes are literal unless a quote, or the closing one, follows them.
        size_t copies = *c == '"' || !*c ? backslashes * 2 : backslashes;
        for (size_t i = 0; i < copies && at + 1 < size; i++) command[at++] = '\\';
        if (!*c) break;
        if (*c == '"' && at + 1 < size) command[at++] = '\\';
        if (at + 1 < size) command[at++] = *c;
    }
    if (at + 1 < size) command[at++] = '"';
    command[at] = '\0';
}

// Runs argv[0], looked up on PATH unless it names a path, with its arguments up to a NULL, and gives its exit code, or
// not_started. Its output goes to the runner's own, but for its standard output where quiet.
static int run(const char *const *argv, bool quiet) {
    static char command[32768];
    command[0] = '\0';
    for (const char *const *a = argv; *a; a++) append_quoted(command, sizeof command, *a);
    static wchar_t wide[32768];
    if (!MultiByteToWideChar(CP_UTF8, 0, command, -1, wide, sizeof wide / sizeof *wide)) return not_started;
    STARTUPINFOW startup = {.cb = sizeof startup};
    HANDLE null_device = INVALID_HANDLE_VALUE;
    if (quiet) {
        SECURITY_ATTRIBUTES inherited = {.nLength = sizeof inherited, .bInheritHandle = TRUE};
        null_device = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = null_device;
        startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    PROCESS_INFORMATION process;
    BOOL started = CreateProcessW(nullptr, wide, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process);
    if (null_device != INVALID_HANDLE_VALUE) CloseHandle(null_device);
    if (!started) return not_started;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return (int)code;
}

static unsigned long process_id(void) {
    return GetCurrentProcessId();
}

static const char adb_in_platform_tools[] = "platform-tools\\adb.exe";

#else

static int run(const char *const *argv, bool quiet) {
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (quiet) posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    int error = posix_spawnp(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) return not_started;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return 1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

static unsigned long process_id(void) {
    return (unsigned long)getpid();
}

static const char adb_in_platform_tools[] = "platform-tools/adb";

#endif

// adb's path: "adb" when PATH finds it, else the SDK's, found as `adb version` runs.
static char adb_path[4096] = "adb";

static bool find_adb(void) {
    const char *version[] = {adb_path, "version", nullptr};
    if (run(version, true) != not_started) return true;
    const char *sdks[] = {getenv("ANDROID_HOME"), getenv("ANDROID_SDK_ROOT")};
    for (size_t i = 0; i < sizeof sdks / sizeof *sdks; i++) {
        if (!sdks[i] || !*sdks[i]) continue;
        snprintf(adb_path, sizeof adb_path, "%s/%s", sdks[i], adb_in_platform_tools);
        if (run(version, true) != not_started) return true;
    }
    return false;
}

// Appends text to the device's shell command as it is.
static void append_text(char *command, size_t size, const char *text) {
    strncat(command, text, size - strlen(command) - 1);
}

// Appends text to the device's shell command, quoted for its sh: inside single quotes, each one in it closing them,
// escaped, and opening them again.
static void append_for_shell(char *command, size_t size, const char *text) {
    size_t at = strlen(command);
    if (at + 1 < size) command[at++] = '\'';
    for (const char *c = text; *c; c++) {
        if (*c != '\'') {
            if (at + 1 < size) command[at++] = *c;
            continue;
        }
        for (const char *escaped = "'\\''"; *escaped && at + 1 < size; escaped++) command[at++] = *escaped;
    }
    if (at + 1 < size) command[at++] = '\'';
    command[at] = '\0';
}

// The last part of a host path, after its last slash or, on Windows, backslash.
static const char *base_name(const char *path) {
    const char *base = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\') base = c + 1;
    return base;
}

// The error lines the system logs in every app's process, as grep's patterns, which are no errors of the app's.
static const char *const system_lines[] = {
    // Mali's driver, as the app makes a Vulkan device, under the app's process name.
    ": setpriority success to [0-9]* : mali-",
    // ART on a debuggable system, as the emulator is, starting an app that is not debuggable.
    ": Not starting debugger since process cannot load the jdwp agent\\.$",
    // The emulator's graphics, as the app's window gets its surface.
    "^E/platform: Failed to open rendernode: No such file or directory$",
};

// The error lines an example logs on purpose, as logcat's tag format writes them, "<priority>/<tag>: <message>", by its
// package. As the harness's EXPECT_ERROR, each must come, so a reworded message cannot hide, and any other fails. An
// example that quits by itself has its run read to its end, and one that does not until it has logged as many errors.
static const struct expected_errors {
    const char *package;
    bool quits;
    const char *lines[4];
} expected_errors[] = {
    // The files example shows that cog refuses a path reaching outside the file space at the call, logging why.
    {"com.dvoyni.cog.test.files", true, {"E/cog: fs_api->read: \"../outside.txt\": paths may not contain \"..\""}},
    // The localization example shows a key with no translation as it is, here in English, the emulator's language.
    {"com.dvoyni.cog.test.localization", false, {"E/cog: \"shop.forgotten\": no translation in \"en\""}},
};

// The error lines the package's example logs on purpose, none where it declares none.
static const struct expected_errors *find_expected_errors(const char *package) {
    static const struct expected_errors none = {};
    for (size_t i = 0; i < sizeof expected_errors / sizeof *expected_errors; i++)
        if (strcmp(expected_errors[i].package, package) == 0) return &expected_errors[i];
    return &none;
}

// Installs the APK, starts its CogActivity and waits for cog's start line, "cog <major>.<minor>.<patch>", in logcat
// from the package's user ID, then, where its example logs errors on purpose, which may come some updates later, for
// its process to end by itself, as the system's am_proc_died event tells, so each line that never came is known never
// to come, or, where the example does not quit, for as many errors of cog's as it logs on purpose, all with no time
// limit. Then it stops the package and checks every error and fatal line its user ID logged since it was started, the
// system's own left out, against the lines its example logs on purpose: it prints each other one and each of those that
// never came. Then it uninstalls the package; 0 once the start line came and the errors were those expected, else 1.
// The lines are told by the user ID, not the process, which a game that quits at once has ended by the time it is looked
// for, and from the moment before the start, since a package installed may take the user ID of one uninstalled just
// before.
static int run_apk(const char *apk, const char *package) {
    const char *uninstall[] = {adb_path, "uninstall", package, nullptr};
    // A package left by a run that stopped early.
    run(uninstall, true);
    const char *install[] = {adb_path, "install", apk, nullptr};
    if (run(install, true) != 0) {
        fprintf(stderr, "adb could not install %s\n", apk);
        return 1;
    }

    // The device's shell, its exit code telling which part failed; logcat's times are to the millisecond.
    static char command[8192];
    command[0] = '\0';
    append_text(command, sizeof command, "package=");
    append_for_shell(command, sizeof command, package);
    append_text(command, sizeof command,
                "; uid=$(cmd package list packages -U \"$package\" | grep -F \"package:$package uid:\") || exit 2; "
                "uid=${uid##*uid:}; uid=${uid%%,*}; since=$(date +%s.%N); since=${since%??????}; "
                "am start -W -n \"$package/com.dvoyni.cog.CogActivity\" >/dev/null || exit 3; "
                "logcat -v brief -T \"$since\" --uid=\"$uid\" -s cog:I -m 1 -e ");
    append_for_shell(command, sizeof command, "^cog [0-9]+\\.[0-9]+\\.[0-9]+$");
    append_text(command, sizeof command, " || exit 4; ");
    const struct expected_errors *expected = find_expected_errors(package);
    if (expected->quits) {
        // The event's message is "[<user>,<pid>,<process>,<adjustment>,<state>]", the process named after the
        // package, whose dots the pattern escapes.
        char death_pattern[512] = "\\[[0-9]+,[0-9]+,";
        size_t at = strlen(death_pattern);
        for (const char *c = package; *c && at + 3 < sizeof death_pattern; c++) {
            if (*c == '.') death_pattern[at++] = '\\';
            death_pattern[at++] = *c;
        }
        death_pattern[at++] = ',';
        death_pattern[at] = '\0';
        append_text(command, sizeof command, "logcat -b events -v brief -T \"$since\" -s am_proc_died:I -m 1 -e ");
        append_for_shell(command, sizeof command, death_pattern);
        append_text(command, sizeof command, " >/dev/null || exit 6; ");
    } else if (*expected->lines) {
        // Whatever the errors say, so that a reworded one ends the wait, and fails below.
        int count = 0;
        while (expected->lines[count]) count++;
        char wait[128];
        snprintf(wait, sizeof wait,
                 "logcat -v brief -T \"$since\" --uid=\"$uid\" -s cog:E -m %d >/dev/null || exit 6; ", count);
        append_text(command, sizeof command, wait);
    }
    append_text(command, sizeof command,
                "am force-stop \"$package\"; "
                "errors=$(logcat -d -v tag -t \"$since\" --uid=\"$uid\" '*:E' | grep '^[EF]/' | "
                // The tag format pads a short tag with spaces before its colon.
                "sed 's/ *: /: /' | grep -v");
    for (size_t i = 0; i < sizeof system_lines / sizeof *system_lines; i++) {
        append_text(command, sizeof command, " -e ");
        append_for_shell(command, sizeof command, system_lines[i]);
    }
    // The lines other than those expected, the empty one left out too, then each expected one that never came.
    append_text(command, sizeof command, "); code=0; others=$(printf '%s\\n' \"$errors\" | grep -F -x -v -e ''");
    for (const char *const *line = expected->lines; *line; line++) {
        append_text(command, sizeof command, " -e ");
        append_for_shell(command, sizeof command, *line);
    }
    append_text(command, sizeof command, ") && { printf '%s\\n' \"$others\"; code=5; }");
    for (const char *const *line = expected->lines; *line; line++) {
        append_text(command, sizeof command, "; line=");
        append_for_shell(command, sizeof command, *line);
        append_text(command, sizeof command, "; printf '%s\\n' \"$errors\" | grep -F -x -q -e \"$line\" || ");
        append_text(command, sizeof command, "{ echo \"never came: $line\"; code=5; }");
    }
    append_text(command, sizeof command, "; exit $code");
    const char *shell[] = {adb_path, "shell", command, nullptr};
    int code = run(shell, false);
    static const char *const problems[] = {
        [2] = "has no user ID once installed",
        [3] = "could not be started",
        [4] = "did not run until cog's start line",
        [5] = "logged errors other than those its example declares, as above",
        [6] = "could not be watched to its end or its declared errors",
    };
    if (code) {
        bool known = code > 0 && code < (int)(sizeof problems / sizeof *problems) && problems[code];
        fprintf(stderr, "%s %s\n", package, known ? problems[code] : "could not be run through adb shell");
    }
    const char *stop[] = {adb_path, "shell", "am", "force-stop", package, nullptr};
    run(stop, true);
    if (run(uninstall, true) != 0) {
        fprintf(stderr, "adb could not uninstall %s\n", package);
        code = 1;
    }
    return code ? 1 : 0;
}

int main(int argc, char **argv) {
    bool apk = argc >= 4 && argc % 2 == 0 && strcmp(argv[1], "--apk") == 0;
    if (argc < 3 || (strcmp(argv[1], "--apk") == 0 && !apk)) {
        fprintf(stderr, "usage: runner <device folder> <program> [<argument>...]\n"
                        "       runner --apk <apk> <package> [<apk> <package>...]\n");
        return 2;
    }
    const char *device_folder = argv[1], *program = argv[2], *name = base_name(program);
    if (!find_adb()) {
        fprintf(stderr, "Android's tests run through adb, which is neither on PATH nor in the platform-tools of an SDK "
                        "ANDROID_HOME or ANDROID_SDK_ROOT names: install the Android SDK's platform-tools and put them "
                        "on PATH\n");
        return 1;
    }
    const char *state[] = {adb_path, "get-state", nullptr};
    if (run(state, true) != 0) {
        fprintf(stderr, "no Android device to run %s on: start an emulator, such as with `emulator -avd <name>`, or "
                        "attach a phone with USB debugging on; where several are attached, ANDROID_SERIAL names "
                        "the one to use\n",
                name);
        return 1;
    }
    if (apk) {
        // One after another, so that each has the device to itself.
        int code = 0;
        for (int i = 2; i < argc; i += 2) code |= run_apk(argv[i], argv[i + 1]);
        return code;
    }

    // The server's port, which the device then has as its own, given back once the program has ended.
    const char *server = getenv("COG_NETWORK_SERVER");
    char port[32] = "";
    if (server && *server) {
        snprintf(port, sizeof port, "tcp:%s", server);
        const char *reverse[] = {adb_path, "reverse", port, port, nullptr};
        if (run(reverse, true) != 0) {
            fprintf(stderr, "adb could not pass the tests' server's port %s on to the device\n", server);
            return 1;
        }
    }

    // A folder of the program's own, so that runs of several builds on one device never meet.
    char folder[1024], pushed[1100];
    snprintf(folder, sizeof folder, "%s/%s-%lu", device_folder, name, process_id());
    snprintf(pushed, sizeof pushed, "%s/%s", folder, name);
    const char *push[] = {adb_path, "push", program, pushed, nullptr};
    if (run(push, true) != 0) {
        fprintf(stderr, "adb could not push %s to %s\n", program, pushed);
        return 1;
    }

    // adb push keeps no mode from Windows, so the program is made executable there.
    static char command[32768];
    append_text(command, sizeof command, "cd ");
    append_for_shell(command, sizeof command, folder);
    append_text(command, sizeof command, " && chmod 755 ");
    append_for_shell(command, sizeof command, name);
    // Temporary files go into the folder too, so that they go with it.
    append_text(command, sizeof command, " && TMPDIR=");
    append_for_shell(command, sizeof command, folder);
    // GitHub Actions' disposable runner, which a test may disturb, runs the emulator too: the program hears so as it
    // would natively, as the audio output's test does, which opens an output only there.
    const char *actions = getenv("GITHUB_ACTIONS");
    if (actions && *actions) {
        append_text(command, sizeof command, " GITHUB_ACTIONS=");
        append_for_shell(command, sizeof command, actions);
    }
    if (*port) {
        append_text(command, sizeof command, " COG_NETWORK_SERVER=");
        append_for_shell(command, sizeof command, server);
    }
    append_text(command, sizeof command, " ./");
    append_for_shell(command, sizeof command, name);
    for (int i = 3; i < argc; i++) {
        append_text(command, sizeof command, " ");
        append_for_shell(command, sizeof command, argv[i]);
    }
    append_text(command, sizeof command, "; code=$?; cd / && rm -rf ");
    append_for_shell(command, sizeof command, folder);
    append_text(command, sizeof command, "; exit $code");
    const char *shell[] = {adb_path, "shell", command, nullptr};
    int code = run(shell, false);
    if (*port) {
        const char *give_back[] = {adb_path, "reverse", "--remove", port, nullptr};
        run(give_back, true);
    }
    if (code == not_started) {
        fprintf(stderr, "adb could not be started to run %s\n", name);
        return 1;
    }
    return code;
}
