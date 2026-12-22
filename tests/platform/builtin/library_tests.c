// Libraries loaded at run time (api.md, Libraries; architecture.md, Libraries loaded at run time): from the
// executable's folder, then from the registered folders' lib, each by a child process that writes out the library build.zig builds
// from library/carried.c, whose bytes are embedded here; the line a failure logs; a library in two places; the names
// refused; a Mac app's Contents/Frameworks, through platform's private header; and the web and iOS, which load none.
// An APK's libraries need an app, so they are not tested here.

// readlink, setenv and the rest of folders.h's, which glibc declares under -std=c23 only when asked, before the first
// header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "platform/builtin/folders.h"
#include "platform/builtin/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if HAS_DISKS && !(defined(__APPLE__) && TARGET_OS_IOS)
#define HAS_LIBRARIES 1
#endif

// What the test's own sink heard in place of the harness's, which comes back when the test ends.
static struct {
    int count;
    cog_log_level level; // the last line's, as is the text
    char said[8192];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    heard.count++;
    heard.level = level;
    snprintf(heard.said, sizeof heard.said, "%s", message);
}

#if HAS_LIBRARIES

static const unsigned char library_bytes[] = {
#embed <carried_library>
};

// The part of a registered folder a library sits in.
#define LIBRARY_FOLDER SYSTEM "-" CPU "/lib"

// Removes the library beside the executable, which tests/platform's other processes share the folder of.
static char beside[64];

static void remove_beside(void) {
    char path[path_size];
    snprintf(path, sizeof path, "%s/%s", exe_folder, beside);
    remove_tree(path);
}

// Lets library go, so that Windows lets its file be removed.
static void unload(void *library) {
#if defined(_WIN32)
    FreeLibrary(library);
#else
    (void)library;
#endif
}

static void check_answers(void *library) {
    CHECK(library != nullptr);
    void *symbol = platform_api->library_get_symbol(library, "carried_get_answer");
    CHECK(symbol != nullptr);
    CHECK_EQ_INT(42, ((int (*)(void))symbol)());
}

TEST_CHILD(loads_from_a_registered_folder) {
    start_in_a_project();
    put_bytes(project, "files/" LIBRARY_FOLDER "/libcarried.so", library_bytes, sizeof library_bytes);
    put_file(project, "files/" SYSTEM "-" OTHER_CPU "/lib/libcarried.so", "another cpu's");
    put_file(project, "files/web/lib/libcarried.so", "another system's");
    put_file(project, "files/all/res/libcarried.so", "no library");
    cog_plugin_register_files("missing");
    cog_plugin_register_files("files");
    go_to(exe_folder);
    core_api->on_log(hear, nullptr);
    void *library = platform_api->library_load("libcarried.so");
    check_answers(library);
    CHECK_EQ_PTR(nullptr, platform_api->library_get_symbol(library, "carried_get_question"));
    CHECK_EQ_INT(0, heard.count);
    unload(library);
}

// Beside the executable, it is found before the registered folders are looked in, where two would be an error.
TEST_CHILD(loads_from_beside_the_executable) {
    start_in_a_project();
    snprintf(beside, sizeof beside, "cog-library-tests-%lu.so", process_id());
    put_bytes(exe_folder, beside, library_bytes, sizeof library_bytes);
    atexit(remove_beside);
    char carried[path_size];
    snprintf(carried, sizeof carried, "one/all/lib/%s", beside);
    put_file(project, carried, "1");
    snprintf(carried, sizeof carried, "two/all/lib/%s", beside);
    put_file(project, carried, "2");
    cog_plugin_register_files("one");
    cog_plugin_register_files("two");
    core_api->on_log(hear, nullptr);
    void *library = platform_api->library_load(beside);
    check_answers(library);
    CHECK_EQ_INT(0, heard.count);
    unload(library);
}

// A name in none, one that differs in case alone, a folder and a file that is no library.
TEST_CHILD(finds_no_library) {
    start_in_a_project();
    put_file(project, "files/all/lib/Carried.so", "of another case");
    make_folder("files/" SYSTEM);
    make_folder("files/" SYSTEM "/lib");
    make_folder("files/" SYSTEM "/lib/carried.so");
    put_file(project, "files/" LIBRARY_FOLDER "/carried.so", "no library");
    cog_plugin_register_files("files");
    core_api->on_log(hear, nullptr);
    CHECK_EQ_PTR(nullptr, platform_api->library_load("carried.so"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_INT(COG_LOG_INFO, heard.level);

    // Every path in turn, each with a reason.
    char expected[path_size * 2];
    snprintf(expected, sizeof expected,
             "platform_api->library_load: \"carried.so\" could not be loaded: \"%s/carried.so\": ", exe_folder);
    CHECK_EQ_INT(0, strncmp(expected, heard.said, strlen(expected)));
    const char *at = heard.said + strlen(expected);
    const char *const places[] = {"all", SYSTEM, SYSTEM "-" CPU};
    for (size_t i = 0; i < sizeof places / sizeof *places; i++) {
        snprintf(expected, sizeof expected, "; \"%s/files/%s/lib/carried.so\": ", project, places[i]);
        const char *next = strstr(at, expected);
        CHECK(next != nullptr);
        CHECK(next > at); // the reason of the one before
        at = next + strlen(expected);
        if (i == 1) CHECK_EQ_INT(0, strncmp("it is a folder; ", at, strlen("it is a folder; ")));
    }
    CHECK(*at != '\0');
}

// Checks that loading twice.so fails, saying it is at first and at second in the project.
static void check_found_twice(const char *first, const char *second) {
    char expected[path_size * 2 + 128];
    snprintf(expected, sizeof expected,
             "platform_api->library_load: \"twice.so\": it is in two places, \"%s/%s\" and \"%s/%s\"", project, first,
             project, second);
    heard.count = 0;
    CHECK_EQ_PTR(nullptr, platform_api->library_load("twice.so"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_INT(COG_LOG_ERROR, heard.level);
    CHECK_EQ_STR(expected, heard.said);
}

TEST_CHILD(finds_a_library_in_two_places) {
    start_in_a_project();
    put_bytes(project, "one/" LIBRARY_FOLDER "/twice.so", library_bytes, sizeof library_bytes);
    put_bytes(project, "two/" LIBRARY_FOLDER "/twice.so", library_bytes, sizeof library_bytes);
    cog_plugin_register_files("one");
    cog_plugin_register_files("two");
    core_api->on_log(hear, nullptr);
    check_found_twice("one/" LIBRARY_FOLDER "/twice.so", "two/" LIBRARY_FOLDER "/twice.so");
    // In two of one's parts too.
    put_file(project, "one/all/lib/twice.so", "1");
    check_found_twice("one/all/lib/twice.so", "one/" LIBRARY_FOLDER "/twice.so");
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        if (child.exit_code != 0) printf("%s", child.output);                                                          \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

#define NEEDS_LIBRARIES() (void)0
#else
#define NEEDS_LIBRARIES() SKIP("the web and iOS load no libraries")
#endif // HAS_LIBRARIES

TEST(a_library_loads_from_a_registered_folder_wherever_the_current_folder_is_and_gives_what_it_exports) {
    NEEDS_LIBRARIES();
#if HAS_LIBRARIES
    CHECK_CHILD_PASSED(loads_from_a_registered_folder);
#endif
}

TEST(a_library_beside_the_executable_wins_over_the_registered_folders) {
    NEEDS_LIBRARIES();
#if HAS_LIBRARIES
    CHECK_CHILD_PASSED(loads_from_beside_the_executable);
#endif
}

TEST(a_library_found_nowhere_gives_null_and_logs_every_path_tried_with_a_reason_in_one_line) {
    NEEDS_LIBRARIES();
#if HAS_LIBRARIES
    CHECK_CHILD_PASSED(finds_no_library);
#endif
}

TEST(a_library_in_two_registered_folders_or_two_of_one_s_parts_fails_naming_both) {
    NEEDS_LIBRARIES();
#if HAS_LIBRARIES
    CHECK_CHILD_PASSED(finds_a_library_in_two_places);
#endif
}

TEST(on_the_web_and_ios_loading_a_library_gives_null_saying_they_are_linked_statically) {
#if defined(__wasm__) || (defined(__APPLE__) && TARGET_OS_IOS)
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    CHECK_EQ_PTR(nullptr, platform_api->library_load("libcarried.so"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_INT(COG_LOG_INFO, heard.level);
    CHECK_EQ_STR("platform_api->library_load: \"libcarried.so\": libraries are linked statically on the web and iOS: "
                 "link it in the game's build",
                 heard.said);
#else
    SKIP("this system loads libraries");
#endif
}

TEST(a_library_s_name_that_is_no_file_s_is_refused) {
    EXPECT_ERROR("platform_api->library_load: the name is NULL");
    EXPECT_ERROR("platform_api->library_load: \"\": the name is empty");
    EXPECT_ERROR("platform_api->library_load: \"lib/carried.so\": the name may not contain");
    EXPECT_ERROR("platform_api->library_load: \"lib\\carried.so\": the name may not contain");
    EXPECT_ERROR("platform_api->library_load: \"C:carried.so\": the name may not contain");
    const char *const names[] = {nullptr, "", "lib/carried.so", "lib\\carried.so", "C:carried.so"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        CHECK_EQ_PTR(nullptr, platform_api->library_load(names[i]));
}

TEST(a_symbol_of_no_library_or_no_name_is_refused) {
    EXPECT_ERROR("platform_api->library_get_symbol: library is NULL");
    EXPECT_ERROR("platform_api->library_get_symbol: name is NULL");
    CHECK_EQ_PTR(nullptr, platform_api->library_get_symbol(nullptr, "carried_get_answer"));
    int library = 0; // never looked in
    CHECK_EQ_PTR(nullptr, platform_api->library_get_symbol(&library, nullptr));
}

TEST(a_bundled_executable_s_libraries_ship_in_contents_frameworks) {
#if defined(__APPLE__)
    char *folder = cog_apple_get_shipped_folder("/Applications/Game.app/Contents/MacOS/Game", "Frameworks");
    CHECK_EQ_STR("/Applications/Game.app/Contents/Frameworks", folder);
    core_api->free(folder);
#else
    SKIP("Apple's bundles only");
#endif
}
