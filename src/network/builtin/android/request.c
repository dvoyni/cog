// Android's requests (network.h), sent through Java's HttpURLConnection, which blocks: each on a thread of cog's own
// while it is sent, 8 at once, the rest waiting their turn. One more thread, the watcher, ends each request whose
// timeout runs out, waiting or not, and closes the connection of each that ended while its thread was held in Java. The
// threads start as requests are sent, and end once there are none.

#include "core/builtin/core.h"
#include "network/builtin/android/java.h"
#include "network/builtin/network.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

constexpr int max_running = 8;

// As many redirects as a browser follows: https://fetch.spec.whatwg.org/#http-redirect-fetch.
constexpr int max_redirects = 20;

// How much of a body or an answer passes between C and Java at a time.
constexpr size_t piece_size = 16 * 1024;

static const char http_connection[] = "java/net/HttpURLConnection";
static const char url_class[] = "java/net/URL";

// A request sent, from its call until it has ended and no thread is held for it.
typedef struct exchange {
    struct exchange *next; // the one sent after it
    // NULL once it has ended, though its thread may be held in Java still. Whoever takes it, under the lock, ends it.
    cog_network_request *request;
    double deadline;    // by core_api->get_time
    bool is_running;    // a thread sends it, and frees this
    jobject connection; // a global reference to the one it is on, for the watcher to close; NULL for none
} exchange;

static struct {
    uint32_t lock; // cog_network_lock's: guards all of this, and each exchange's fields and request
    exchange *exchanges; // in the order sent
    int thread_count;    // those sending, each with a request
    bool is_watched;     // the watcher runs
    uint32_t wakes;      // changed, and woken on, to have the watcher look again
} client;

// ---- under the lock

static void remove_exchange(exchange *removing) {
    exchange **link = &client.exchanges;
    while (*link != removing) link = &(*link)->next;
    *link = removing->next;
    core_api->free(removing);
}

// Takes ending's request, for the caller to end once it has let the lock go; NULL where it has ended. An exchange still
// waiting goes with it.
static cog_network_request *take_request(exchange *ending) {
    cog_network_request *request = ending->request;
    if (!request) return nullptr;
    request->client = nullptr;
    ending->request = nullptr;
    if (!ending->is_running) remove_exchange(ending);
    return request;
}

// ---- one request, on its thread

// What is sent next: the request as the game gave it, or as a redirect leaves it.
typedef struct hop {
    jobject url; // a java.net.URL
    const char *method;
    bool has_body;
    bool keeps_authorization;   // it goes where the game sent it
    bool keeps_content_headers; // those of the body
} hop;

// Ends sending's request, unless it has ended: failed, for Java's pending exception, or else for reason.
static void fail_exchange(JNIEnv *env, exchange *sending, const char *reason) {
    char thrown[256];
    if (env && cog_java_take_exception(env, thrown, sizeof thrown)) reason = thrown;
    cog_network_lock(&client.lock);
    cog_network_request *request = take_request(sending);
    cog_network_unlock(&client.lock);
    if (request) cog_network_request_fail(request, "%s", reason);
}

static void finish_exchange(exchange *sending, int status) {
    cog_network_lock(&client.lock);
    cog_network_request *request = take_request(sending);
    cog_network_unlock(&client.lock);
    if (request) cog_network_request_finish(request, status);
}

// The java.net.URL text gives, from the one at base where it is relative; NULL, with an exception pending, for none.
static jobject make_url(JNIEnv *env, jobject base, jstring text) {
    jmethodID make = cog_java_get_method(env, url_class, "<init>", "(Ljava/net/URL;Ljava/lang/String;)V");
    if (!make) return nullptr;
    jclass class = (*env)->FindClass(env, url_class);
    return (*env)->NewObject(env, class, make, base, text);
}

// The first hop of sending; false where it has ended.
static bool make_first_hop(JNIEnv *env, exchange *sending, hop *out_hop) {
    cog_network_lock(&client.lock);
    const cog_network_request *request = sending->request;
    jstring url = nullptr;
    if (request) {
        const cog_request_desc *desc = &request->desc;
        const char *method = cog_network_get_method_name(desc->method);
        bool takes_body = strcmp(method, "POST") == 0 || strcmp(method, "PUT") == 0 || strcmp(method, "PATCH") == 0;
        *out_hop = (hop){.method = method, .has_body = takes_body || desc->body.size > 0, .keeps_authorization = true,
                         .keeps_content_headers = true};
        url = (*env)->NewStringUTF(env, desc->url);
    }
    cog_network_unlock(&client.lock);
    if (!url) return false;
    out_hop->url = make_url(env, nullptr, url);
    return out_hop->url;
}

static void add_header(JNIEnv *env, jobject connection, const cog_request_header *header) {
    if ((*env)->ExceptionCheck(env)) return;
    jstring name = (*env)->NewStringUTF(env, header->name), value = (*env)->NewStringUTF(env, header->value);
    cog_java_call_void(env, connection, http_connection, "addRequestProperty",
                       "(Ljava/lang/String;Ljava/lang/String;)V", name, value);
    (*env)->DeleteLocalRef(env, name);
    (*env)->DeleteLocalRef(env, value);
}

// The game's headers that go with the hop at, and the body's type where the game gave none, which Java would call a
// form's.
static void add_headers(JNIEnv *env, jobject connection, const cog_request_desc *desc, const hop *at) {
    bool has_type = false;
    for (uint32_t i = 0; i < desc->header_count; i++) {
        const cog_request_header *header = &desc->headers[i];
        if (!at->keeps_authorization && strcasecmp(header->name, "Authorization") == 0) continue;
        if (!at->keeps_content_headers && strncasecmp(header->name, "Content-", 8) == 0) continue;
        if (strcasecmp(header->name, "Content-Type") == 0) has_type = true;
        add_header(env, connection, header);
    }
    if (at->has_body && !has_type)
        add_header(env, connection, &(cog_request_header){"Content-Type", "application/octet-stream"});
}

// A connection for sending's hop, which connects as it is first used; NULL where the request has ended.
static jobject open_connection(JNIEnv *env, exchange *sending, const hop *at) {
    jobject connection =
        cog_java_call_object(env, at->url, url_class, "openConnection", "()Ljava/net/URLConnection;");
    // cog follows them itself, since Java follows none between http:// and https://, and at most 5.
    cog_java_call_void(env, connection, http_connection, "setInstanceFollowRedirects", "(Z)V", false);
    cog_java_call_void(env, connection, http_connection, "setUseCaches", "(Z)V", false);
    jobject reference = connection ? (*env)->NewGlobalRef(env, connection) : nullptr;
    if (!reference) return nullptr;
    cog_network_lock(&client.lock);
    const cog_network_request *request = sending->request;
    if (request) {
        sending->connection = reference;
        // The watcher keeps the time. These end a thread it could not free, as one that was about to connect.
        double left = sending->deadline - core_api->get_time();
        jint milliseconds = left > 0.001 ? (jint)(left * 1000) : 1;
        cog_java_call_void(env, connection, http_connection, "setConnectTimeout", "(I)V", milliseconds);
        cog_java_call_void(env, connection, http_connection, "setReadTimeout", "(I)V", milliseconds);
        cog_java_call_void(env, connection, http_connection, "setRequestMethod", "(Ljava/lang/String;)V",
                           (*env)->NewStringUTF(env, at->method));
        add_headers(env, connection, &request->desc, at);
    }
    cog_network_unlock(&client.lock);
    if (request) return connection;
    (*env)->DeleteGlobalRef(env, reference);
    return nullptr;
}

// Sends the body, in pieces of piece, which connects. Its length told ahead keeps Java from sending it again by itself
// over a new connection, where the server may have it already.
static void send_body(JNIEnv *env, exchange *sending, jobject connection, jbyteArray piece) {
    cog_network_lock(&client.lock);
    size_t size = sending->request ? sending->request->desc.body.size : 0;
    cog_network_unlock(&client.lock);
    cog_java_call_void(env, connection, http_connection, "setDoOutput", "(Z)V", true);
    cog_java_call_void(env, connection, http_connection, "setFixedLengthStreamingMode", "(J)V", (jlong)size);
    jobject stream =
        cog_java_call_object(env, connection, http_connection, "getOutputStream", "()Ljava/io/OutputStream;");
    jmethodID write = cog_java_get_method(env, "java/io/OutputStream", "write", "([BII)V");
    for (size_t sent = 0; sent < size && !(*env)->ExceptionCheck(env);) {
        jsize count = (jsize)(size - sent < piece_size ? size - sent : piece_size);
        cog_network_lock(&client.lock);
        const cog_network_request *request = sending->request;
        if (request) (*env)->SetByteArrayRegion(env, piece, 0, count, (const jbyte *)request->desc.body.ptr + sent);
        cog_network_unlock(&client.lock);
        if (!request) return;
        (*env)->CallVoidMethod(env, stream, write, piece, 0, count);
        sent += (size_t)count;
    }
    cog_java_call_void(env, stream, "java/io/OutputStream", "close", "()V");
}

// Reads the answer's body into the request, in pieces of piece; false where it takes no more, or Java threw.
static bool read_answer(JNIEnv *env, exchange *sending, jobject stream, jbyteArray piece) {
    jmethodID read = cog_java_get_method(env, "java/io/InputStream", "read", "([B)I");
    while (!(*env)->ExceptionCheck(env)) {
        jint count = (*env)->CallIntMethod(env, stream, read, piece);
        if ((*env)->ExceptionCheck(env)) return false;
        if (count < 0) return true;
        jbyte bytes[piece_size];
        (*env)->GetByteArrayRegion(env, piece, 0, count, bytes);
        cog_network_lock(&client.lock);
        bool is_taken = sending->request && cog_network_request_add_answer(sending->request, bytes, (size_t)count);
        cog_network_unlock(&client.lock);
        if (!is_taken) return false;
    }
    return false;
}

static bool is_redirect(jint status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// The scheme of url, and the host and the port as it writes them.
typedef struct origin { char scheme[16], authority[512]; } origin;

static origin get_origin(JNIEnv *env, jobject url) {
    origin result;
    jstring scheme = cog_java_call_object(env, url, url_class, "getProtocol", "()Ljava/lang/String;");
    jstring authority = cog_java_call_object(env, url, url_class, "getAuthority", "()Ljava/lang/String;");
    cog_java_copy_text(env, scheme, result.scheme, sizeof result.scheme);
    cog_java_copy_text(env, authority, result.authority, sizeof result.authority);
    return result;
}

// Turns at into where an answer of status with location sends it, as a browser follows it: as a GET after a 303, and
// after a 301 or a 302 to a POST, and without its Authorization where the host is another. Gives why it is not
// followed, or NULL, which it is also where Java threw.
static const char *follow_redirect(JNIEnv *env, hop *at, jint status, jstring location) {
    jobject url = make_url(env, at->url, location);
    if (!url) return nullptr;
    origin from = get_origin(env, at->url), to = get_origin(env, url);
    bool is_secure = strcasecmp(to.scheme, "https") == 0;
    if (!is_secure && strcasecmp(to.scheme, "http") != 0) return "it is redirected to neither https:// nor http://";
    if (!is_secure && strcasecmp(from.scheme, "https") == 0) return "it is redirected from https:// to http://";
    if (strcasecmp(from.scheme, to.scheme) != 0 || strcasecmp(from.authority, to.authority) != 0)
        at->keeps_authorization = false;
    bool is_post = strcmp(at->method, "POST") == 0, is_head = strcmp(at->method, "HEAD") == 0;
    if ((status == 303 && !is_head) || (is_post && (status == 301 || status == 302))) {
        at->method = "GET";
        at->has_body = at->keeps_content_headers = false;
    }
    at->url = url;
    return nullptr;
}

// Sends sending's hop and reads its answer, ending the request but where a redirect leads on: true then, with *at where
// to.
static bool send_hop(JNIEnv *env, exchange *sending, jobject connection, hop *at, bool may_follow, jbyteArray piece) {
    if (at->has_body) send_body(env, sending, connection, piece);
    bool is_sent = !(*env)->ExceptionCheck(env);
    jint status = cog_java_call_int(env, connection, http_connection, "getResponseCode", "()I");
    // Java throws once at a 407 that no proxy gave, and then gives it. What kept an answer from coming it throws again.
    if (is_sent && (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        status = cog_java_call_int(env, connection, http_connection, "getResponseCode", "()I");
    }
    jstring location = nullptr;
    if (is_redirect(status)) {
        jstring name = (*env)->NewStringUTF(env, "Location");
        location = cog_java_call_object(env, connection, http_connection, "getHeaderField",
                                        "(Ljava/lang/String;)Ljava/lang/String;", name);
    }
    // An answer from 400 on, whose getInputStream throws, is read as the error's; NULL for one with no body.
    const char *getter = status < 400 ? "getInputStream" : "getErrorStream";
    jobject stream = cog_java_call_object(env, connection, http_connection, getter, "()Ljava/io/InputStream;");
    const char *reason = "its answer is no HTTP";
    bool is_answered = false;
    if (location) reason = may_follow ? follow_redirect(env, at, status, location) : "it is redirected with no end";
    else if (status > 0) is_answered = !stream || read_answer(env, sending, stream, piece);
    if ((*env)->ExceptionCheck(env) || (!is_answered && reason)) {
        fail_exchange(env, sending, reason);
        cog_java_call_void(env, connection, http_connection, "disconnect", "()V");
        return false;
    }
    // Its connection is then kept for the next request to the same server.
    if (stream) cog_java_call_void(env, stream, "java/io/InputStream", "close", "()V");
    (*env)->ExceptionClear(env);
    if (is_answered) finish_exchange(sending, status);
    return !is_answered;
}

static void send_exchange(JNIEnv *env, exchange *sending) {
    if ((*env)->PushLocalFrame(env, 64) != JNI_OK) {
        fail_exchange(env, sending, "the Java VM is out of memory");
        return;
    }
    jbyteArray piece = (*env)->NewByteArray(env, (jsize)piece_size);
    hop at;
    bool is_led_on = piece && make_first_hop(env, sending, &at);
    for (int redirects = 0; is_led_on; redirects++) {
        jobject connection = open_connection(env, sending, &at);
        is_led_on = connection && send_hop(env, sending, connection, &at, redirects < max_redirects, piece);
        cog_network_lock(&client.lock);
        jobject reference = sending->connection;
        sending->connection = nullptr;
        cog_network_unlock(&client.lock);
        if (reference) (*env)->DeleteGlobalRef(env, reference);
    }
    // What was thrown before there was an answer to read, unless the request has ended.
    fail_exchange(env, sending, "Java's client opens no connection for it");
    (*env)->PopLocalFrame(env, nullptr);
}

// ---- the threads

// The oldest request waiting, now running; NULL for none, with the calling thread counted as ended.
static exchange *take_waiting_exchange(void) {
    cog_network_lock(&client.lock);
    exchange *waiting = client.exchanges;
    while (waiting && waiting->is_running) waiting = waiting->next;
    if (waiting) waiting->is_running = true;
    else client.thread_count--;
    cog_network_unlock(&client.lock);
    return waiting;
}

static void send_requests(void *) {
    const char *why_not = nullptr;
    JNIEnv *env = cog_java_attach(&why_not);
    for (exchange *sending; (sending = take_waiting_exchange());) {
        if (env) send_exchange(env, sending);
        else fail_exchange(nullptr, sending, why_not);
        cog_network_lock(&client.lock);
        remove_exchange(sending);
        cog_network_unlock(&client.lock);
    }
    if (env) cog_java_detach();
}

// Ends the first request whose time has run out, or closes the first connection left by one that has ended, letting the
// lock go meanwhile; false where there is neither, with the next deadline, INFINITY for none.
static bool end_late_or_left(JNIEnv *env, double *out_next_deadline) {
    double now = core_api->get_time();
    *out_next_deadline = INFINITY;
    for (exchange *at = client.exchanges; at; at = at->next) {
        if (at->request && at->deadline <= now) {
            cog_network_request *late = take_request(at);
            cog_network_unlock(&client.lock);
            cog_network_request_fail(late, "it took longer than its timeout, %g seconds", (double)late->desc.timeout);
            cog_network_lock(&client.lock);
            return true;
        }
        if (at->request && at->deadline < *out_next_deadline) *out_next_deadline = at->deadline;
        if (!at->request && at->connection) {
            jobject left = at->connection;
            at->connection = nullptr;
            cog_network_unlock(&client.lock);
            // What its thread waits for in Java then throws there.
            cog_java_call_void(env, left, http_connection, "disconnect", "()V");
            (*env)->ExceptionClear(env);
            (*env)->DeleteGlobalRef(env, left);
            cog_network_lock(&client.lock);
            return true;
        }
    }
    return false;
}

// Runs until no request is left to end.
static void watch_requests(void *) {
    const char *why_not;
    JNIEnv *env = cog_java_attach(&why_not); // where it is NULL, no request gets a connection
    cog_network_lock(&client.lock);
    for (;;) {
        double deadline;
        if (end_late_or_left(env, &deadline)) continue;
        if (deadline == INFINITY) break;
        uint32_t wakes = client.wakes;
        cog_network_unlock(&client.lock);
        double left = deadline - core_api->get_time();
        cog_wait_for(&client.wakes, wakes, left > 0 ? (uint32_t)(left * 1000) + 1 : 1);
        cog_network_lock(&client.lock);
    }
    client.is_watched = false;
    cog_network_unlock(&client.lock);
    if (env) cog_java_detach();
}

// ---- the game's side

void cog_network_builtin_send_request(cog_network_request *request) {
    exchange *sending = core_api->alloc(sizeof *sending);
    *sending = (exchange){.request = request, .deadline = request->sent_at + (double)request->desc.timeout};
    cog_network_lock(&client.lock);
    request->client = sending;
    exchange **end = &client.exchanges;
    while (*end) end = &(*end)->next;
    *end = sending;
    if (!client.is_watched) client.is_watched = cog_thread_start(watch_requests, nullptr);
    if (client.thread_count < max_running && cog_thread_start(send_requests, nullptr)) client.thread_count++;
    if (!client.is_watched || client.thread_count == 0) request = take_request(sending);
    else request = nullptr;
    client.wakes++;
    cog_network_unlock(&client.lock);
    cog_wake_one(&client.wakes);
    if (request) cog_network_request_fail(request, "the system gives no thread to send it on");
}

void cog_network_builtin_cancel_request(cog_network_request *request) {
    cog_network_lock(&client.lock);
    bool is_taken = request->client && take_request(request->client);
    client.wakes++;
    cog_network_unlock(&client.lock);
    cog_wake_one(&client.wakes);
    if (is_taken) cog_network_request_fail(request, "closed");
}
