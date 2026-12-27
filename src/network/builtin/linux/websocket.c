// Linux's WebSockets (network.h): libcurl makes each its connection, with the proxy and the TLS, and base's framing goes
// over it (base.h, The framing), so libcurl needs no WebSocket of its own, which many systems' lacks. Each is on a
// thread of cog's own, with a libcurl multi handle of its own, since one shared would take a connection it only made
// for idle, and may close it as another is made.

// pthread_sigmask, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/builtin/core.h"
#include "network/builtin/linux/curl.h"
#include "network/builtin/network.h"

#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

// A WebSocket's client, what cog_network_websocket's client points to.
typedef struct connection {
    struct connection *next; // among those whose thread runs
    cog_network_websocket *websocket;
    cog_network_framing *framing;
    int wake_fd; // an eventfd's, which wakes the thread
    // The thread's own.
    CURLM *multi;
    CURL *easy;
    int socket;
    bool has_failed;             // the connection failed or ended
    char error[CURL_ERROR_SIZE]; // why, or what libcurl says of it so far
} connection;

static struct {
    uint32_t lock; // cog_network_lock's: guards each WebSocket's client and the two that follow
    connection *connections;
    bool has_exit_handler;
    bool is_exiting;        // atomic: the process exits, so the threads are to end
    uint32_t running_count; // atomic, and woken at 0: the threads that may call libcurl
} client;

// ---- the connection

// The connection failed with code, or ended before: why is libcurl's own words, where it has more to say than its code.
static void fail_connection(connection *failing, CURLcode code) {
    failing->has_failed = true;
    if (!failing->error[0]) snprintf(failing->error, sizeof failing->error, "%s", cog_curl.curl_easy_strerror(code));
}

static bool is_exiting(void) {
    return __atomic_load_n(&client.is_exiting, __ATOMIC_ACQUIRE);
}

static void clear_wake(const connection *woken) {
    eventfd_t wakes;
    eventfd_read(woken->wake_fd, &wakes);
}

static void set_options(connection *setting, long milliseconds) {
    CURL *easy = setting->easy;
    // libcurl's own ws:// would do the handshake itself, where it is known at all: http:// for it, https:// for wss://.
    const char *url = setting->websocket->desc.url;
    size_t size = strlen(url) + 3;
    char *http_url = core_api->alloc(size);
    snprintf(http_url, size, "http%s", url + 2);
    cog_curl.curl_easy_setopt(easy, CURLOPT_URL, http_url); // which it copies
    core_api->free(http_url);
    cog_curl.curl_easy_setopt(easy, CURLOPT_CONNECT_ONLY, 1L);
    cog_curl.curl_easy_setopt(easy, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1); // else TLS may agree on HTTP/2
    cog_curl.curl_easy_setopt(easy, CURLOPT_HTTPPROXYTUNNEL, 1L); // a proxy passes http:// on as requests, not as bytes
    cog_curl.curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, milliseconds); // else 300 s
    cog_curl.curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);   // for a program with threads
    cog_curl.curl_easy_setopt(easy, CURLOPT_QUICK_EXIT, 1L); // leaves a host still looked for to its own thread
    cog_curl.curl_easy_setopt(easy, CURLOPT_ERRORBUFFER, setting->error);
}

// Connects, and gives whether it has: not where it failed, or took too long, or the process exits.
static bool connect_to_server(connection *connecting) {
    connecting->multi = cog_curl.curl_multi_init();
    connecting->easy = cog_curl.curl_easy_init();
    if (!connecting->multi || !connecting->easy) {
        snprintf(connecting->error, sizeof connecting->error, "libcurl gives no handle to connect with");
        return false;
    }
    int milliseconds_left = cog_network_framing_get_milliseconds_left(connecting->framing);
    if (!milliseconds_left) return false;
    set_options(connecting, milliseconds_left);
    cog_curl.curl_multi_add_handle(connecting->multi, connecting->easy);
    for (;;) {
        clear_wake(connecting);
        if (is_exiting()) return false;
        int running;
        cog_curl.curl_multi_perform(connecting->multi, &running);
        if (!running) break;
        milliseconds_left = cog_network_framing_get_milliseconds_left(connecting->framing);
        if (!milliseconds_left) return false;
        struct curl_waitfd wake = {.fd = connecting->wake_fd, .events = CURL_WAIT_POLLIN};
        cog_curl.curl_multi_wait(connecting->multi, &wake, 1, milliseconds_left, nullptr);
    }
    int left;
    const CURLMsg *message = cog_curl.curl_multi_info_read(connecting->multi, &left);
    CURLcode result = message ? message->data.result : CURLE_FAILED_INIT;
    if (result == CURLE_OK)
        result = cog_curl.curl_easy_getinfo(connecting->easy, CURLINFO_ACTIVESOCKET, &connecting->socket);
    if (result != CURLE_OK) {
        fail_connection(connecting, result);
        return false;
    }
    connecting->error[0] = 0; // of an address tried before the one that answered
    return true;
}

// ---- the stream

// Reads once, and gives whether there was anything.
static bool read_stream(connection *reading) {
    unsigned char bytes[16 * 1024];
    size_t size = 0;
    CURLcode code = cog_curl.curl_easy_recv(reading->easy, bytes, sizeof bytes, &size);
    if (code == CURLE_AGAIN) return false;
    if (code != CURLE_OK) {
        fail_connection(reading, code);
        return false;
    }
    if (!size) {
        reading->has_failed = true;
        snprintf(reading->error, sizeof reading->error, "the server ended the connection with no close");
        return false;
    }
    cog_network_framing_receive(reading->framing, bytes, size);
    return true;
}

// Writes once, and gives whether anything went.
static bool write_stream(connection *writing) {
    cog_bytes output = cog_network_framing_get_output(writing->framing);
    if (!output.size) return false;
    size_t size = 0;
    CURLcode code = cog_curl.curl_easy_send(writing->easy, output.ptr, output.size, &size);
    if (code == CURLE_AGAIN) return false;
    if (code != CURLE_OK) {
        // What the server sent before it went, a close among it, is still there to be read.
        while (read_stream(writing)) {}
        fail_connection(writing, code);
        return false;
    }
    cog_network_framing_advance_output(writing->framing, size);
    return size > 0;
}

// Moves the framing's bytes both ways, until it or the stream ends, or the process exits.
static void run_stream(connection *running) {
    for (;;) {
        // Before what it woke the thread for is looked at, so that a wake after that look wakes it again.
        clear_wake(running);
        if (is_exiting()) return;
        bool has_moved = read_stream(running);
        has_moved |= write_stream(running);
        int milliseconds_left = cog_network_framing_get_milliseconds_left(running->framing);
        if (running->has_failed || !milliseconds_left) return;
        if (has_moved) continue;
        bool has_output = cog_network_framing_get_output(running->framing).size;
        struct pollfd polled[] = {
            {.fd = running->wake_fd, .events = POLLIN},
            {.fd = running->socket, .events = (short)(has_output ? POLLIN | POLLOUT : POLLIN)},
        };
        poll(polled, 2, milliseconds_left);
    }
}

// Ends its WebSocket, and frees it.
static void end_connection(connection *ending) {
    // The hooks touch the framing under the lock alone, and find none from here on.
    cog_network_lock(&client.lock);
    ending->websocket->client = nullptr;
    cog_network_unlock(&client.lock);
    cog_network_framing_end(ending->framing, "%s", ending->error);
    if (ending->easy) {
        if (ending->multi) cog_curl.curl_multi_remove_handle(ending->multi, ending->easy);
        cog_curl.curl_easy_cleanup(ending->easy);
    }
    if (ending->multi) cog_curl.curl_multi_cleanup(ending->multi);
    close(ending->wake_fd);
    core_api->free(ending);
}

static void run_connection(void *payload) {
    // A write to a connection the server closed raises it here, where the TLS library writes.
    sigset_t broken_pipe;
    sigemptyset(&broken_pipe);
    sigaddset(&broken_pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &broken_pipe, nullptr);

    connection *running = payload;
    if (!cog_curl_load()) snprintf(running->error, sizeof running->error, "libcurl could not be loaded");
    else if (connect_to_server(running)) run_stream(running);

    // As the process exits its WebSocket is left as it is, for nobody is there to read it.
    cog_network_lock(&client.lock);
    connection **link = &client.connections;
    while (*link != running) link = &(*link)->next;
    *link = running->next;
    cog_network_unlock(&client.lock);
    if (!is_exiting()) end_connection(running);
    if (__atomic_sub_fetch(&client.running_count, 1, __ATOMIC_ACQ_REL) == 0) cog_wake_all(&client.running_count);
}

// As the process exits: ends the threads, before what libcurl stands on is taken down, which would crash it.
static void end_connections(void) {
    __atomic_store_n(&client.is_exiting, true, __ATOMIC_RELEASE);
    cog_network_lock(&client.lock);
    for (connection *ending = client.connections; ending; ending = ending->next) eventfd_write(ending->wake_fd, 1);
    cog_network_unlock(&client.lock);
    for (uint32_t count; (count = __atomic_load_n(&client.running_count, __ATOMIC_ACQUIRE));)
        cog_wait(&client.running_count, count);
}

// ---- the game's side

// Makes what wakes opening's thread, and the thread; false where the system gives none.
static bool start_connection(connection *opening) {
    opening->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (opening->wake_fd < 0) return false;
    cog_network_lock(&client.lock);
    if (!client.has_exit_handler) atexit(end_connections);
    client.has_exit_handler = true;
    opening->next = client.connections;
    client.connections = opening;
    __atomic_add_fetch(&client.running_count, 1, __ATOMIC_RELAXED);
    bool is_started = cog_thread_start("cog websocket", run_connection, opening);
    if (!is_started) {
        client.connections = opening->next;
        __atomic_sub_fetch(&client.running_count, 1, __ATOMIC_RELAXED);
    }
    cog_network_unlock(&client.lock);
    if (!is_started) close(opening->wake_fd);
    return is_started;
}

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    connection *opening = core_api->alloc(sizeof *opening);
    *opening = (connection){.websocket = websocket, .framing = cog_network_framing_make(websocket)};
    websocket->client = opening;
    if (start_connection(opening)) return;
    websocket->client = nullptr;
    cog_network_framing_end(opening->framing, "the system gives no thread to hold it on");
    core_api->free(opening);
}

void cog_network_builtin_send_websocket(cog_network_websocket *websocket) {
    cog_network_lock(&client.lock);
    const connection *sending = websocket->client;
    if (sending) eventfd_write(sending->wake_fd, 1);
    cog_network_unlock(&client.lock);
}

void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code) {
    cog_network_lock(&client.lock);
    const connection *closing = websocket->client;
    if (closing) {
        cog_network_framing_close(closing->framing, code);
        eventfd_write(closing->wake_fd, 1);
    }
    cog_network_unlock(&client.lock);
}
