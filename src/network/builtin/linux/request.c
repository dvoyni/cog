// Linux's requests (network.h), sent through libcurl's multi interface, all on one thread of cog's own, which the first
// request starts, which loads libcurl, and which then sleeps while there is nothing to do.

// strcasecmp and pthread_sigmask, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/builtin/core.h"
#include "network/builtin/linux/curl.h"
#include "network/builtin/network.h"

#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <unistd.h>

// As many redirects as a browser follows: https://fetch.spec.whatwg.org/#http-redirect-fetch.
constexpr long max_redirects = 20;

// A request libcurl sends.
typedef struct transfer {
    struct transfer *next; // among those queued, then among those under way
    cog_network_request *request;
    CURL *easy;
    struct curl_slist *headers;
    char error[CURL_ERROR_SIZE]; // libcurl's reason, where it has more to say than its code
} transfer;

static struct {
    uint32_t lock; // cog_network_lock's: guards the four that follow
    bool is_running; // the thread has been started
    bool lacks_library; // libcurl could not be loaded, so the thread sends nothing and ends
    transfer *queued_transfers, **queued_transfers_end; // sent and not yet taken by the thread, in order
    int wake_fd; // an eventfd's, which wakes the thread, made before it starts
    bool is_exiting; // atomic: the process exits, so the thread is to end
    uint32_t has_ended; // atomic, and woken as it is set: the thread calls libcurl no more
    // The thread's own.
    CURLM *multi;
    transfer *transfers_under_way;
} client = {.queued_transfers_end = &client.queued_transfers};

static const char no_library[] = "libcurl could not be loaded";

// ---- what the thread sends

// The answer's body, as it comes.
static size_t take_answer(char *bytes, size_t size, size_t count, void *payload) {
    transfer *taking = payload;
    return cog_network_request_add_answer(taking->request, bytes, size * count) ? size * count : 0;
}

// Each line of the answer's headers. At their end, before libcurl follows a redirect, says how it may: from https:// to
// https:// alone, and after a 303 as a GET, whatever method was sent.
static size_t take_header(char *line, size_t size, size_t count, void *payload) {
    transfer *taking = payload;
    if (size * count == 0 || (line[0] != '\r' && line[0] != '\n')) return size * count;
    const char *url = "";
    long status = 0;
    cog_curl.curl_easy_getinfo(taking->easy, CURLINFO_EFFECTIVE_URL, &url);
    cog_curl.curl_easy_getinfo(taking->easy, CURLINFO_RESPONSE_CODE, &status);
    bool is_secure = strncasecmp(url, "https:", 6) == 0;
    cog_curl.curl_easy_setopt(taking->easy, CURLOPT_REDIR_PROTOCOLS,
                              (long)(is_secure ? CURLPROTO_HTTPS : CURLPROTO_HTTP | CURLPROTO_HTTPS));
    if (status == 303) cog_curl.curl_easy_setopt(taking->easy, CURLOPT_CUSTOMREQUEST, nullptr);
    return size * count;
}

static void add_header(transfer *adding, const cog_request_header *header) {
    const char *name = header->name, *value = header->value;
    size_t size = strlen(name) + 2 + strlen(value) + 1;
    char *line = core_api->alloc(size);
    // libcurl takes "Name:" for a header to leave out, and "Name;" for one with an empty value.
    if (value[strspn(value, " \t")]) snprintf(line, size, "%s: %s", name, value);
    else snprintf(line, size, "%s;", name);
    adding->headers = cog_curl.curl_slist_append(adding->headers, line);
    core_api->free(line);
}

static bool has_header(const cog_request_desc *desc, const char *name) {
    for (uint32_t i = 0; i < desc->header_count; i++)
        if (strcasecmp(desc->headers[i].name, name) == 0) return true;
    return false;
}

// The method and the body. libcurl's own POST turns into a GET at a 301 or a 302, as a browser's does; the others keep
// their method and body there.
static void set_method(transfer *setting) {
    const cog_request_desc *desc = &setting->request->desc;
    CURL *easy = setting->easy;
    if (strcmp(desc->method, "GET") == 0) return;
    if (strcmp(desc->method, "HEAD") == 0) {
        cog_curl.curl_easy_setopt(easy, CURLOPT_NOBODY, 1L);
        return;
    }
    bool is_post = strcmp(desc->method, "POST") == 0;
    if (!is_post) {
        cog_curl.curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, desc->method);
        cog_curl.curl_easy_setopt(easy, CURLOPT_POSTREDIR, (long)(CURL_REDIR_POST_301 | CURL_REDIR_POST_302));
        if (!desc->body.size && strcmp(desc->method, "PUT") != 0) return;
    }
    cog_curl.curl_easy_setopt(easy, CURLOPT_POST, 1L);
    cog_curl.curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, (int64_t)desc->body.size);
    cog_curl.curl_easy_setopt(easy, CURLOPT_POSTFIELDS, desc->body.size ? desc->body.ptr : "");
    // The headers libcurl adds to a body by itself: a type the game did not name, and a question before a large one,
    // which it waits a second for the answer of.
    if (!has_header(desc, "Content-Type"))
        setting->headers = cog_curl.curl_slist_append(setting->headers, "Content-Type:");
    setting->headers = cog_curl.curl_slist_append(setting->headers, "Expect:");
}

static void set_options(transfer *setting, long milliseconds) {
    const cog_request_desc *desc = &setting->request->desc;
    CURL *easy = setting->easy;
    set_method(setting);
    for (uint32_t i = 0; i < desc->header_count; i++) add_header(setting, &desc->headers[i]);
    cog_curl.curl_easy_setopt(easy, CURLOPT_URL, desc->url);
    cog_curl.curl_easy_setopt(easy, CURLOPT_HTTPHEADER, setting->headers);
    cog_curl.curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
    cog_curl.curl_easy_setopt(easy, CURLOPT_MAXREDIRS, max_redirects);
    cog_curl.curl_easy_setopt(easy, CURLOPT_ACCEPT_ENCODING, ""); // all it unpacks
    cog_curl.curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, milliseconds);
    cog_curl.curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, milliseconds); // else 300 s
    cog_curl.curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L); // for a program with threads
    // Leaves a host still looked for to its own thread, where ending such a request would wait for it, and every other
    // request with it. An older libcurl refuses it, and waits.
    cog_curl.curl_easy_setopt(easy, CURLOPT_QUICK_EXIT, 1L);
    cog_curl.curl_easy_setopt(easy, CURLOPT_ERRORBUFFER, setting->error);
    cog_curl.curl_easy_setopt(easy, CURLOPT_PRIVATE, setting);
    cog_curl.curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, take_answer);
    cog_curl.curl_easy_setopt(easy, CURLOPT_WRITEDATA, setting);
    cog_curl.curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, take_header);
    cog_curl.curl_easy_setopt(easy, CURLOPT_HEADERDATA, setting);
}

// Frees ending, and ends its request with the answer's status, or as failed for reason where there is one.
static void end_transfer(transfer *ending, int status, const char *reason) {
    // libcurl reads the request's body until it has let its handle go, and writes its reason into ending until then.
    char why[CURL_ERROR_SIZE];
    if (reason) snprintf(why, sizeof why, "%s", reason);
    if (ending->easy) {
        cog_curl.curl_multi_remove_handle(client.multi, ending->easy);
        cog_curl.curl_easy_cleanup(ending->easy);
        cog_curl.curl_slist_free_all(ending->headers);
    }
    cog_network_request *request = ending->request;
    core_api->free(ending);
    if (reason) cog_network_request_fail(request, "%s", why);
    else cog_network_request_finish(request, status);
}

static void start_transfer(transfer *starting) {
    const cog_network_request *request = starting->request;
    double left = request->desc.timeout - (core_api->get_time() - request->sent_at);
    starting->easy = cog_curl.curl_easy_init();
    if (!starting->easy) {
        end_transfer(starting, 0, "libcurl gives no handle to send it with");
        return;
    }
    // One whose time ran out as it waited still has libcurl say so.
    set_options(starting, left > 0.001 ? (long)(left * 1000) : 1);
    CURLMcode code = cog_curl.curl_multi_add_handle(client.multi, starting->easy);
    if (code != CURLM_OK) {
        end_transfer(starting, 0, cog_curl.curl_multi_strerror(code));
        return;
    }
    starting->next = client.transfers_under_way;
    client.transfers_under_way = starting;
}

// The requests queued, which are the caller's from then on.
static transfer *take_queued_transfers(void) {
    cog_network_lock(&client.lock);
    transfer *queued = client.queued_transfers;
    client.queued_transfers = nullptr;
    client.queued_transfers_end = &client.queued_transfers;
    cog_network_unlock(&client.lock);
    return queued;
}

static void start_queued_transfers(void) {
    for (transfer *starting = take_queued_transfers(), *next; starting; starting = next) {
        next = starting->next;
        start_transfer(starting);
    }
}

static void end_closed_transfers(void) {
    for (transfer **link = &client.transfers_under_way; *link;) {
        transfer *closed = *link;
        if (!__atomic_load_n(&closed->request->is_closed, __ATOMIC_ACQUIRE)) {
            link = &closed->next;
            continue;
        }
        *link = closed->next;
        end_transfer(closed, 0, "closed");
    }
}

static void end_done_transfers(void) {
    int left;
    for (CURLMsg *message; (message = cog_curl.curl_multi_info_read(client.multi, &left));) {
        if (message->msg != CURLMSG_DONE) continue;
        CURLcode result = message->data.result;
        transfer *done = nullptr;
        long status = 0;
        cog_curl.curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &done);
        cog_curl.curl_easy_getinfo(message->easy_handle, CURLINFO_RESPONSE_CODE, &status);
        transfer **link = &client.transfers_under_way;
        while (*link != done) link = &(*link)->next;
        *link = done->next;
        const char *reason = done->error[0] ? done->error : cog_curl.curl_easy_strerror(result);
        end_transfer(done, (int)status, result == CURLE_OK ? nullptr : reason);
    }
}

static void fail_queued_transfers(void) {
    cog_network_lock(&client.lock);
    client.lacks_library = true;
    cog_network_unlock(&client.lock);
    for (transfer *failing = take_queued_transfers(), *next; failing; failing = next) {
        next = failing->next;
        end_transfer(failing, 0, no_library);
    }
}

// As the process exits: ends the thread, and the requests under way with it, before what libcurl stands on is taken
// down, which would crash it in the middle of one.
static void end_client(void) {
    __atomic_store_n(&client.is_exiting, true, __ATOMIC_RELEASE);
    eventfd_write(client.wake_fd, 1);
    while (!__atomic_load_n(&client.has_ended, __ATOMIC_ACQUIRE)) cog_wait(&client.has_ended, 0);
}

// Sends what is queued, until the process exits.
static void run_requests(void) {
    for (;;) {
        // Before what it woke the thread for is looked at, so that a wake after that look wakes it again.
        eventfd_t wakes;
        eventfd_read(client.wake_fd, &wakes);
        if (__atomic_load_n(&client.is_exiting, __ATOMIC_ACQUIRE)) return;
        start_queued_transfers();
        end_closed_transfers();
        int running;
        cog_curl.curl_multi_perform(client.multi, &running);
        end_done_transfers();
        struct curl_waitfd wake = {.fd = client.wake_fd, .events = CURL_WAIT_POLLIN};
        cog_curl.curl_multi_wait(client.multi, &wake, 1, INT_MAX, nullptr);
    }
}

static void run_client(void *) {
    // A write to a connection the server closed raises it here, where the TLS library writes.
    sigset_t broken_pipe;
    sigemptyset(&broken_pipe);
    sigaddset(&broken_pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &broken_pipe, nullptr);

    client.multi = cog_curl_load() ? cog_curl.curl_multi_init() : nullptr;
    if (client.multi) run_requests();
    else fail_queued_transfers();
    __atomic_store_n(&client.has_ended, 1, __ATOMIC_RELEASE);
    cog_wake_all(&client.has_ended);
}

// ---- the game's side

// Makes the thread and what wakes it, under the client's lock; false where the system gives none.
static bool start_client(void) {
    client.wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (client.wake_fd < 0) return false;
    if (!cog_thread_start("cog requests", run_client, nullptr)) {
        close(client.wake_fd);
        return false;
    }
    atexit(end_client);
    return true;
}

void cog_network_builtin_send_request(cog_network_request *request) {
    transfer *sending = core_api->alloc(sizeof *sending);
    *sending = (transfer){.request = request};
    cog_network_lock(&client.lock);
    if (!client.is_running) client.is_running = start_client();
    const char *why_not = nullptr;
    if (!client.is_running) why_not = "the system gives no thread to send it on";
    else if (client.lacks_library) why_not = no_library;
    else {
        *client.queued_transfers_end = sending;
        client.queued_transfers_end = &sending->next;
    }
    cog_network_unlock(&client.lock);
    if (why_not) end_transfer(sending, 0, why_not);
    else eventfd_write(client.wake_fd, 1);
}

// is_closed, which is set, tells the thread which.
void cog_network_builtin_cancel_request(cog_network_request *) {
    eventfd_write(client.wake_fd, 1);
}
