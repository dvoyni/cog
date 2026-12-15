// The dex builder, a program for the host that `zig build dex` runs (architecture.md, Platform code):
//
//     dex <CogActivity.java> <classes folder> <dex folder>
//
// It compiles CogActivity.java with javac against the Android platform's android.jar into the classes folder, then
// turns its classes into classes.dex in the dex folder with the build-tools' d8, which `zig build dex` copies beside
// the source. It pins what the dex's bytes depend on, so that CI, rebuilding it, finds the committed one unchanged:
// the build-tools, whose d8 writes its version into the dex, the platform, the Java release javac targets, and the JDK
// whose javac compiles it, which it checks before compiling, since JDKs order some bytecode differently, such as an
// anonymous class's captured local and its outer instance. The SDK is the one ANDROID_HOME, then ANDROID_SDK_ROOT,
// names; javac and java are JAVA_HOME's, else PATH's.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

// The build-tools release whose d8 makes the dex.
static const char build_tools_version[] = "37.0.0";
// The Android platform whose android.jar javac compiles against.
static const char platform_version[] = "android-35";
// The lowest API level the dex runs on: cog's oldest Android (architecture.md, Targets).
static const char min_api_level[] = "29";
// The Java release javac targets, which d8 takes in.
static const char java_release[] = "11";
// The major version of the JDK whose javac made the committed dex.
static const char jdk_major_version[] = "25";

// The package's folder under the classes folder, where javac writes CogActivity's classes.
static const char package_folder[] = "com/dvoyni/cog";

// What run gives when the program could not be started at all, as when it is not there.
constexpr int not_started = -1;

#if defined(_WIN32)

static const char executable_suffix[] = ".exe";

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
// not_started. Its standard output goes into the file output names, where given, else to the dex builder's own.
static int run(const char *const *argv, const char *output) {
    static char command[32768];
    command[0] = '\0';
    for (const char *const *a = argv; *a; a++) append_quoted(command, sizeof command, *a);
    static wchar_t wide[32768];
    if (!MultiByteToWideChar(CP_UTF8, 0, command, -1, wide, sizeof wide / sizeof *wide)) return not_started;
    STARTUPINFOW startup = {.cb = sizeof startup};
    HANDLE output_file = INVALID_HANDLE_VALUE;
    if (output) {
        SECURITY_ATTRIBUTES inherited = {.nLength = sizeof inherited, .bInheritHandle = TRUE};
        output_file = CreateFileA(output, GENERIC_WRITE, 0, &inherited, CREATE_ALWAYS, 0, nullptr);
        if (output_file == INVALID_HANDLE_VALUE) return not_started;
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = output_file;
        startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    PROCESS_INFORMATION process;
    BOOL started = CreateProcessW(nullptr, wide, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process);
    if (output_file != INVALID_HANDLE_VALUE) CloseHandle(output_file);
    if (!started) return not_started;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return (int)code;
}

static bool file_exists(const char *path) {
    DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// Calls found with each name in folder that ends in suffix, in the order the system lists them; false where the
// folder cannot be read.
static bool list_folder(const char *folder, const char *suffix, void (*found)(const char *name)) {
    char pattern[4096];
    snprintf(pattern, sizeof pattern, "%s\\*%s", folder, suffix);
    WIN32_FIND_DATAA entry;
    HANDLE search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do found(entry.cFileName);
    while (FindNextFileA(search, &entry));
    FindClose(search);
    return true;
}

#else

static const char executable_suffix[] = "";

static int run(const char *const *argv, const char *output) {
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (output) posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    pid_t pid;
    int error = posix_spawnp(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) return not_started;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return 1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

static bool file_exists(const char *path) {
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode);
}

static bool list_folder(const char *folder, const char *suffix, void (*found)(const char *name)) {
    DIR *directory = opendir(folder);
    if (!directory) return errno == ENOENT;
    size_t suffix_length = strlen(suffix);
    for (struct dirent *entry; (entry = readdir(directory));) {
        size_t length = strlen(entry->d_name);
        if (length > suffix_length && !strcmp(entry->d_name + length - suffix_length, suffix)) found(entry->d_name);
    }
    closedir(directory);
    return true;
}

#endif

// The class files javac wrote, by name, sorted so that d8 takes them in the same order on every system.
static char class_names[64][256];
static size_t class_count;

static void add_class_name(const char *name) {
    if (class_count < sizeof class_names / sizeof *class_names)
        snprintf(class_names[class_count++], sizeof *class_names, "%s", name);
}

static int compare_names(const void *a, const void *b) {
    return strcmp(a, b);
}

// The JDK's tool name: in JAVA_HOME's bin, else the bare name, which PATH resolves.
static void find_java_tool(char *path, size_t size, const char *name) {
    const char *home = getenv("JAVA_HOME");
    if (home && *home)
        snprintf(path, size, "%s/bin/%s%s", home, name, executable_suffix);
    else
        snprintf(path, size, "%s", name);
}

// The JDK to install, named for the messages that ask for it.
static void print_jdk_to_install(void) {
    fprintf(stderr, "install JDK %s, such as Eclipse Temurin %s, and set JAVA_HOME to it or put its bin on PATH\n",
            jdk_major_version, jdk_major_version);
}

// Whether javac, whose `javac -version` line is in version_file, is of the pinned JDK; says why not where it is not.
static bool check_javac_version(const char *javac, const char *version_file) {
    const char *version_argv[] = {javac, "-version", nullptr};
    int code = run(version_argv, version_file);
    if (code == not_started) {
        fprintf(stderr, "zig build dex: no JDK's javac at %s: ", javac);
        print_jdk_to_install();
        return false;
    }
    char line[256] = "";
    FILE *file = fopen(version_file, "r");
    if (file) {
        if (!fgets(line, sizeof line, file)) line[0] = '\0';
        fclose(file);
    }
    line[strcspn(line, "\r\n")] = '\0';
    // "javac 25.0.5": the major version runs to the first dot, or a dash in an early-access build's.
    const char *version = strncmp(line, "javac ", 6) ? "" : line + 6;
    size_t major_length = strcspn(version, ".-");
    if (code != 0 || major_length != strlen(jdk_major_version) || strncmp(version, jdk_major_version, major_length)) {
        fprintf(stderr,
                "zig build dex: %s is \"%s\", not of JDK %s, whose javac made the committed classes.dex, and another "
                "JDK's makes different bytes: ",
                javac, line, jdk_major_version);
        print_jdk_to_install();
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: dex <CogActivity.java> <classes folder> <dex folder>\n");
        return 2;
    }
    const char *source = argv[1], *classes_folder = argv[2], *dex_folder = argv[3];

    const char *sdk = getenv("ANDROID_HOME");
    if (!sdk || !*sdk) sdk = getenv("ANDROID_SDK_ROOT");
    if (!sdk || !*sdk) {
        fprintf(stderr, "zig build dex needs the Android SDK, which neither ANDROID_HOME nor ANDROID_SDK_ROOT names: "
                        "install its command-line tools and set ANDROID_HOME to it\n");
        return 1;
    }
    char android_jar[4096], d8_jar[4096];
    snprintf(android_jar, sizeof android_jar, "%s/platforms/%s/android.jar", sdk, platform_version);
    snprintf(d8_jar, sizeof d8_jar, "%s/build-tools/%s/lib/d8.jar", sdk, build_tools_version);
    if (!file_exists(android_jar)) {
        fprintf(stderr, "zig build dex: the SDK at %s has no %s: install it with sdkmanager \"platforms;%s\"\n", sdk,
                android_jar, platform_version);
        return 1;
    }
    if (!file_exists(d8_jar)) {
        fprintf(stderr, "zig build dex: the SDK at %s has no %s: install it with sdkmanager \"build-tools;%s\"\n", sdk,
                d8_jar, build_tools_version);
        return 1;
    }

    char javac[4096], java[4096], version_file[4096];
    find_java_tool(javac, sizeof javac, "javac");
    find_java_tool(java, sizeof java, "java");
    snprintf(version_file, sizeof version_file, "%s/javac-version.txt", dex_folder);
    if (!check_javac_version(javac, version_file)) return 1;
    remove(version_file);

    const char *javac_argv[] = {javac,   "--release", java_release, "-encoding",    "UTF-8", "-classpath",
                                android_jar, "-d",    classes_folder, source,      nullptr};
    if (run(javac_argv, nullptr) != 0) {
        fprintf(stderr, "zig build dex: javac could not compile %s\n", source);
        return 1;
    }

    char package[4096];
    snprintf(package, sizeof package, "%s/%s", classes_folder, package_folder);
    if (!list_folder(package, ".class", add_class_name) || class_count == 0) {
        fprintf(stderr, "zig build dex: javac wrote no classes into %s\n", package);
        return 1;
    }
    qsort(class_names, class_count, sizeof *class_names, compare_names);

    static char class_paths[64][4096];
    const char *d8_argv[16 + 64] = {java,      "-cp",       d8_jar,  "com.android.tools.r8.D8", "--release",
                                    "--min-api", min_api_level, "--lib", android_jar,               "--output",
                                    dex_folder};
    size_t at = 11;
    for (size_t i = 0; i < class_count; i++) {
        snprintf(class_paths[i], sizeof *class_paths, "%s/%s", package, class_names[i]);
        d8_argv[at++] = class_paths[i];
    }
    d8_argv[at] = nullptr;
    int code = run(d8_argv, nullptr);
    if (code == not_started) {
        fprintf(stderr, "zig build dex: no java at %s to run d8 with: ", java);
        print_jdk_to_install();
        return 1;
    }
    if (code != 0) {
        fprintf(stderr, "zig build dex: d8 could not turn %s's classes into a dex\n", source);
        return 1;
    }
    return 0;
}
