// A files wrapper counting the calls other modules make of `cog.fs`, for a test that composes it after the builtins in a
// child, as a game's plugin wraps an api (architecture.md, Plugins): it wraps the registered files and passes every call
// on, so it sees core's resources and gfx's includes reach files through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it, counted atomically, since loaders run on workers.
static struct test_fs_calls {
    int64_t read, get_data, close, get_path_problem, check_path;
} test_fs_calls;

static const cog_fs_api *test_fs_calls_wrapped;
static cog_fs_api test_fs_calls_api;

#define TEST_FS_CALLS_COUNT(field) __atomic_add_fetch(&test_fs_calls.field, 1, __ATOMIC_RELAXED)

static cog_file test_fs_calls_read(const char *path) {
    TEST_FS_CALLS_COUNT(read);
    return test_fs_calls_wrapped->read(path);
}

static cog_bytes test_fs_calls_get_data(cog_file file) {
    TEST_FS_CALLS_COUNT(get_data);
    return test_fs_calls_wrapped->get_data(file);
}

static void test_fs_calls_close(cog_file file) {
    TEST_FS_CALLS_COUNT(close);
    test_fs_calls_wrapped->close(file);
}

static const char *test_fs_calls_get_path_problem(const char *path) {
    TEST_FS_CALLS_COUNT(get_path_problem);
    return test_fs_calls_wrapped->get_path_problem(path);
}

static bool test_fs_calls_check_path(const char *call, const char *path) {
    TEST_FS_CALLS_COUNT(check_path);
    return test_fs_calls_wrapped->check_path(call, path);
}

// The API constructor: current with those calls counted, at current's version.
static void *test_fs_calls_fs(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_fs_calls_wrapped = (const cog_fs_api *)current;
    test_fs_calls_api = *test_fs_calls_wrapped;
    test_fs_calls_api.read = test_fs_calls_read;
    test_fs_calls_api.get_data = test_fs_calls_get_data;
    test_fs_calls_api.close = test_fs_calls_close;
    test_fs_calls_api.get_path_problem = test_fs_calls_get_path_problem;
    test_fs_calls_api.check_path = test_fs_calls_check_path;
    return &test_fs_calls_api;
}

// A child's composition: the builtins, then the counting files, and the apis filled.
static inline void test_compose_counting_fs(void) {
    cog_plugin_register_builtins();
    cog_api_register(COG_FS_API, test_fs_calls_fs, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_FS_CALLS(field) __atomic_load_n(&test_fs_calls.field, __ATOMIC_RELAXED)
