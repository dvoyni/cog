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

// Whether this system tells an answer in pieces cut between two of them from a whole one, as all do but Apple's older ones
// (architecture.md, Each system's client).
static inline bool is_cut_between_pieces_told(void) {
#if defined(__APPLE__)
    return __builtin_available(macOS 15.4, iOS 18.4, *);
#else
    return true;
#endif
}

// Why this system runs no test of the server's WebSockets yet: cog has no client for them. The ticket that writes one
// takes its system out of here.
static inline const char *why_no_websockets(void) {
#if (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__) || defined(__wasm__)
    return nullptr;
#else
    return "cog opens no WebSocket on this system yet";
#endif
}

// Ends the test where there is no server to talk to: skipped, saying so, but failed on GitHub Actions, which has Node.
#define REQUIRE_SERVER()                                                                                               \
    do {                                                                                                               \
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

// Defines a TEST_CHILD named name whose body runs inside cog_test_run, on builtin network over headless platform.
#define CHILD_WITH_SERVER(name)                                                                                        \
    static void name##_body(void);                                                                                     \
    static int name##_run(void *) {                                                                                    \
        name##_body();                                                                                                 \
        return 0;                                                                                                      \
    }                                                                                                                  \
    TEST_CHILD(name) {                                                                                                 \
        compose_with_server();                                                                                         \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, name##_run, nullptr));                                        \
    }                                                                                                                  \
    static void name##_body(void)

// Runs the TEST_CHILD name with the server there, and checks that it passed, printing nothing.
#define RUN_CHILD_WITH_SERVER(name)                                                                                    \
    do {                                                                                                               \
        REQUIRE_SERVER();                                                                                              \
        struct test_child child_;                                                                                      \
        SPAWN(name, &child_);                                                                                          \
        if (strcmp(child_.output, no_network) == 0) END_WITHOUT("%s", no_network);                                     \
        if (strncmp(child_.output, no_java_vm, strlen(no_java_vm)) == 0) END_WITHOUT("%s", child_.output);             \
        CHECK_EQ_STR("", child_.output);                                                                               \
        CHECK_EQ_INT(0, child_.exit_code);                                                                             \
    } while (0)

// Defines a TEST named name whose body runs in a child, as CHILD_WITH_SERVER's does, with the server there.
#define TEST_WITH_SERVER(name)                                                                                         \
    TEST(name) {                                                                                                       \
        RUN_CHILD_WITH_SERVER(name##_child);                                                                           \
    }                                                                                                                  \
    CHILD_WITH_SERVER(name##_child)

// The same for one of WebSockets.
#define TEST_WITH_WEBSOCKETS(name)                                                                                     \
    TEST(name) {                                                                                                       \
        if (why_no_websockets()) SKIP("%s", why_no_websockets());                                                      \
        RUN_CHILD_WITH_SERVER(name##_child);                                                                           \
    }                                                                                                                  \
    CHILD_WITH_SERVER(name##_child)

// ---- in the child

static struct {
    int count;
    char last[512];
} warnings; // what cog logged at COG_LOG_WARN, from any thread, each before what it is about reads FAILED or CLOSED

// The child's log sink: keeps each warning, and prints an error, which fails the test.
static void keep_warning(void *, cog_log_level level, const char *message) {
    if (level == COG_LOG_WARN) {
        warnings.count++;
        snprintf(warnings.last, sizeof warnings.last, "%s", message);
    }
    if (level > COG_LOG_WARN) printf("%s\n", message);
}

// Registers core, headless platform and builtin network, and keeps what cog logs. On Android it starts the Java VM
// first, and ends the child where it cannot.
static inline void compose_with_server(void) {
    if (!start_java_vm()) exit(0);
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_network_builtin_register();
    test_get_apis();
    core_api->on_log(keep_warning, nullptr);
}

// The url of the server's at path, over scheme, such as "http" or "wss": good until 4 later calls.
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

// An answer's body as text, cut to fit.
static inline const char *read_text(cog_request request) {
    static char text[4096];
    cog_bytes body = network_api->request_get_body(request);
    size_t size = body.size < sizeof text ? body.size : sizeof text - 1;
    if (size) memcpy(text, body.ptr, size);
    text[size] = 0;
    return text;
}

// Checks that request is READY with status and text, and closes it.
static inline void check_text(int status, const char *text, cog_request request) {
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK_EQ_INT(status, network_api->request_get_status(request));
    CHECK_EQ_STR(text, read_text(request));
    network_api->request_close(request);
}

// GitHub's address, where the server reaches it. Where it does not, "", with no_network printed, which skips the test.
static inline const char *find_github(void) {
    static char address[64];
    // As long as the system takes to say that nothing answers.
    cog_request request =
        send_and_wait((cog_request_desc){.url = format_server_url("http", "/github"), .timeout = 600});
    if (network_api->request_get_status(request) == 200) snprintf(address, sizeof address, "%s", read_text(request));
    else printf("%s", no_network);
    network_api->request_close(request);
    return address;
}

// Steps until websocket has a message, or none is to come, and gives whether it has.
static inline bool wait_for_message(cog_websocket websocket, cog_websocket_message *out_message) {
    for (;;) {
        // Before the messages, so that a CLOSED one has no more to come.
        bool is_closed = network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CLOSED;
        if (network_api->websocket_receive(websocket, out_message)) return true;
        if (is_closed || !platform_api->test_step()) return false;
    }
}
