// How a test talks to the tests' server, tests/network/server.js, on every system (architecture.md, Testing): the
// server's port, which its runner passes it; a test's body, run in a child that steps the engine as it waits, since a
// page's requests move only then; and what cog logged of a request that failed.

#pragma once

#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

#if defined(__ANDROID__)
#include <dlfcn.h>
#include <jni.h>
#endif

// The server's port, as text, or NULL where the program runs without it.
static inline const char *get_server_port(void) {
    const char *port = getenv("COG_NETWORK_SERVER");
    return port && *port ? port : nullptr;
}

// Why this system runs no test of the server's yet: cog has no client for it. The ticket that writes one takes its
// system out of here.
static inline const char *why_no_client(void) {
#if defined(__linux__)
    return nullptr;
#else
    return "cog sends nothing on this system yet";
#endif
}

// Ends the test where there is no server to talk to: skipped, saying so, but failed on GitHub Actions, which has Node.
#define REQUIRE_SERVER()                                                                                               \
    do {                                                                                                               \
        if (why_no_client()) SKIP("%s", why_no_client());                                                              \
        if (!get_server_port()) END_WITHOUT("no server to talk to: node, which runs it, was not found on PATH");       \
    } while (0)

// Ends the test for want of why, printf-formatted: skipped, but failed on GitHub Actions, which has it.
#define END_WITHOUT(...)                                                                                               \
    do {                                                                                                               \
        if (!on_github_actions()) SKIP(__VA_ARGS__);                                                                   \
        char why_[256];                                                                                                \
        snprintf(why_, sizeof why_, __VA_ARGS__);                                                                      \
        test_check(false, __FILE__, __LINE__, why_);                                                                   \
        return;                                                                                                        \
    } while (0)

// What a child prints, and nothing else, where the server reaches no GitHub.
static const char no_network[] = "no network: the server reaches no https://api.github.com";

// What a child on Android prints first, and why after it, where it cannot start the Java VM requests need.
static const char no_java_vm[] = "a plain executable starts no Java VM here: ";

#if defined(__ANDROID__)
static JNIEnv *java_env; // the child's main thread's

// Starts the Java VM that Android's client calls, as an app's process has it from its start; false, with why printed,
// where this Android gives a plain executable none. libnativehelper readies ART first, since without that the VM
// aborts, through functions an older Android, such as 10 and 11, may lack.
static inline bool start_java_vm(void) {
    void *library = dlopen("libnativehelper.so", RTLD_NOW);
    if (!library) {
        printf("%s%s\n", no_java_vm, dlerror());
        return false;
    }
    void *(*make_invocation)(void) = dlsym(library, "JniInvocationCreate");
    bool (*ready_invocation)(void *, const char *) = dlsym(library, "JniInvocationInit");
    typeof(JNI_CreateJavaVM) *create_vm = dlsym(library, "JNI_CreateJavaVM");
    if (!make_invocation || !ready_invocation || !create_vm) {
        printf("%sits libnativehelper.so has none of the calls that start it\n", no_java_vm);
        return false;
    }
    JavaVM *vm;
    JavaVMInitArgs args = {.version = JNI_VERSION_1_6};
    jint code = ready_invocation(make_invocation(), nullptr) ? create_vm(&vm, &java_env, &args) : JNI_ERR;
    if (code != JNI_OK) printf("%sJNI_CreateJavaVM gives %d\n", no_java_vm, code);
    return code == JNI_OK;
}
#else
static inline bool start_java_vm(void) {
    return true;
}
#endif

// Defines a TEST named name whose body runs in a child, on builtin network over headless platform, inside
// cog_test_run, with the server there.
#define TEST_WITH_SERVER(name)                                                                                         \
    static void name##_body(void);                                                                                     \
    static int name##_run(void *) {                                                                                    \
        name##_body();                                                                                                 \
        return 0;                                                                                                      \
    }                                                                                                                  \
    TEST_CHILD(name##_child) {                                                                                         \
        if (!start_java_vm()) return;                                                                                  \
        cog_core_builtin_register();                                                                                   \
        cog_platform_headless_register();                                                                              \
        cog_network_builtin_register();                                                                                \
        test_get_apis();                                                                                               \
        core_api->on_log(keep_warning, nullptr);                                                                       \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, name##_run, nullptr));                                        \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        REQUIRE_SERVER();                                                                                              \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        if (strcmp(child.output, no_network) == 0) END_WITHOUT("%s", no_network);                                      \
        if (strncmp(child.output, no_java_vm, strlen(no_java_vm)) == 0) END_WITHOUT("%s", child.output);               \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    }                                                                                                                  \
    static void name##_body(void)

// ---- in the child

static struct {
    int count;
    char last[512];
} warnings; // what cog logged at COG_LOG_WARN, from any thread, each before the request it is about reads FAILED

// The child's log sink: keeps each warning, and prints an error, which fails the test.
static void keep_warning(void *, cog_log_level level, const char *message) {
    if (level == COG_LOG_WARN) {
        warnings.count++;
        snprintf(warnings.last, sizeof warnings.last, "%s", message);
    }
    if (level > COG_LOG_WARN) printf("%s\n", message);
}

// The url of the server's at path, over scheme, "http" or "https": good until 4 later calls.
static inline const char *format_server_url(const char *scheme, const char *path) {
    static char urls[4][256];
    static int next;
    char *url = urls[next++ % 4];
    snprintf(url, sizeof urls[0], "%s://127.0.0.1:%s%s", scheme, get_server_port(), path);
    return url;
}

// Steps until request has ended, and gives its state.
static inline cog_request_state wait_for_request(cog_request request) {
    while (network_api->request_get_state(request) == COG_REQUEST_PENDING)
        if (!platform_api->test_step()) break;
    return network_api->request_get_state(request);
}

// Sends desc and waits for it.
static inline cog_request send_and_wait(cog_request_desc desc) {
    cog_request request = network_api->request_send(&desc);
    wait_for_request(request);
    return request;
}

// Sends a GET to the server's path and waits for it.
static inline cog_request get_from_server(const char *path) {
    return send_and_wait((cog_request_desc){.url = format_server_url("http", path)});
}
