// Windows' requests (network.h), sent through WinHTTP, whose callbacks, on Windows' own threads, take each a step
// further. Each is started on Windows' thread pool, where the first opens WinHTTP's session, so that the thread that
// sends it waits for nothing.
//
// cog follows redirects itself: Microsoft does not say what WinHTTP makes of a PUT after a 303, and it takes the game's
// Authorization to whatever server a redirect names.

#include "network/builtin/network.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

// As many redirects as a browser follows: https://fetch.spec.whatwg.org/#http-redirect-fetch.
constexpr int max_redirects = 20;

// How much of an answer is read at once. WinHTTP may call back from inside a read that need not wait, which reads again,
// so Microsoft asks for 8 KB or more, else such reads fill the stack.
constexpr DWORD read_size = 64 * 1024;

// A request WinHTTP sends, by one handle of WinHTTP's for each server or address a redirect leads it to, one after
// another. It is freed only once the last handle's last callback has come.
typedef struct transfer {
    // Its own, each used by one step at a time.
    cog_network_request *request;
    char *url;          // where it goes now, from core_api->alloc
    const char *method; // the desc's own, or, where a redirect changed it, "GET", which takes no body
    bool has_left_server; // a redirect led it away from the server the game named
    int redirect_count;
    HINTERNET connection;     // the handle's
    DWORD certificate_error;  // what WinHTTP finds wrong with the server's certificate, 0 for nothing
    int status;               // the answer's
    uint64_t missing_size;    // the bytes of the answer still to come, where it tells its length
    double ends_at;           // on core_api->get_time, when its time runs out

    // Under the client's lock.
    struct transfer *next; // among those started
    HINTERNET handle;      // NULL while it is being made and once it is closed
    uint32_t call_count;   // the calls with handle that run now, inside which it is not closed
    bool is_handle_done;   // handle is to be closed: the request ends, or a redirect leads it elsewhere
    bool is_ending;        // the request ends once handle's last callback has come
    DWORD error;           // Windows' or WinHTTP's, which the request fails for, or 0
    const char *reason;    // cog's own, or NULL

    unsigned char bytes[]; // read_size, what a read fills
} transfer;

static struct {
    uint32_t lock; // cog_network_lock's, never held as WinHTTP is called, which may call back at once
    transfer *transfers; // those started and not yet ended, which the timer looks through
    // Made once, by the first request.
    HINTERNET session;
    PTP_TIMER timer; // fires as the first of transfers runs out of time: WinHTTP has no limit for a request as a whole
    DWORD error;     // why there is none of the two, or 0
} client;

static INIT_ONCE opened = INIT_ONCE_STATIC_INIT;

// ---- a handle's closing: once, by whoever finds it done with no call of it running, since none may begin after

// The handle to close, now the caller's, where it is time, else NULL. With the lock taken: the caller closes it with the
// lock let go, and touches the transfer no more, which the closing may free.
static HINTERNET take_done_handle(transfer *taking) {
    if (!taking->is_handle_done || taking->call_count) return nullptr;
    HINTERNET handle = taking->handle;
    taking->handle = nullptr;
    return handle;
}

// Whether the handle may be called: end_call then comes after the calls.
static bool begin_call(transfer *calling) {
    cog_network_lock(&client.lock);
    bool can_call = calling->handle && !calling->is_handle_done;
    if (can_call) calling->call_count++;
    cog_network_unlock(&client.lock);
    return can_call;
}

static void end_call(transfer *calling) {
    cog_network_lock(&client.lock);
    calling->call_count--;
    HINTERNET done = take_done_handle(calling);
    cog_network_unlock(&client.lock);
    if (done) WinHttpCloseHandle(done);
}

// Has the transfer end, for error or reason, or well where neither is given, unless it is ending already. With the lock
// taken.
static void mark_ending(transfer *ending, DWORD error, const char *reason) {
    if (ending->is_ending) return;
    ending->is_ending = ending->is_handle_done = true;
    ending->error = error;
    ending->reason = reason;
}

// The same between begin_call and end_call, which then closes the handle, or before there is one.
static void end_transfer(transfer *ending, DWORD error, const char *reason) {
    cog_network_lock(&client.lock);
    mark_ending(ending, error, reason);
    cog_network_unlock(&client.lock);
}

// ---- a request's end

// Writes what Windows says of error, in the user's language, and its number, into text.
static void format_error(DWORD error, char *text, size_t size) {
    wchar_t wide[256];
    char narrow[3 * sizeof wide / sizeof *wide];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM |
                                      FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                                  GetModuleHandleW(L"winhttp.dll"), error, 0, wide, sizeof wide / sizeof *wide, nullptr);
    while (length && wide[length - 1] == L' ') length--;
    int narrow_length = length ? WideCharToMultiByte(CP_UTF8, 0, wide, (int)length, narrow, sizeof narrow, nullptr,
                                                     nullptr) : 0;
    snprintf(text, size, "%.*s (Windows' error %lu)", narrow_length, narrow, error);
}

// Frees the transfer, which has no handle left, and ends its request.
static void finish_transfer(transfer *finishing) {
    cog_network_request *request = finishing->request;
    cog_network_lock(&client.lock);
    request->client = nullptr;
    transfer **link = &client.transfers;
    while (*link && *link != finishing) link = &(*link)->next;
    if (*link) *link = finishing->next;
    cog_network_unlock(&client.lock);

    int status = finishing->status;
    DWORD error = finishing->error;
    const char *reason = finishing->reason;
    char why[256];
    if (error) format_error(error, why, sizeof why);
    core_api->free(finishing->url);
    core_api->free(finishing);
    if (error || reason) cog_network_request_fail(request, "%s", error ? why : reason);
    else cog_network_request_finish(request, status);
}

// ---- the handle a request goes out by

// The first length bytes of text, ASCII's alone as a checked desc and a resolved url are, after prefix: from
// core_api->alloc.
static wchar_t *widen(const char *prefix, const char *text, size_t length) {
    size_t prefix_length = strlen(prefix);
    wchar_t *wide = core_api->alloc((prefix_length + length + 1) * sizeof *wide);
    for (size_t i = 0; i < prefix_length; i++) wide[i] = (wchar_t)prefix[i];
    for (size_t i = 0; i < length; i++) wide[prefix_length + i] = (unsigned char)text[i];
    wide[prefix_length + length] = 0;
    return wide;
}

static bool is_secure(const char *url) {
    return _strnicmp(url, "https://", 8) == 0;
}

// Whether the game's header goes out with sending, as a browser has it after a redirect: Authorization is for the server
// the game named alone, and what tells of a body goes with it.
static bool takes_header(const transfer *sending, const char *name) {
    if (sending->has_left_server && _stricmp(name, "Authorization") == 0) return false;
    return sending->method == sending->request->desc.method || _strnicmp(name, "Content-", 8) != 0;
}

static bool add_headers(HINTERNET handle, const transfer *sending) {
    const cog_request_desc *desc = &sending->request->desc;
    for (uint32_t i = 0; i < desc->header_count; i++) {
        const char *name = desc->headers[i].name, *value = desc->headers[i].value;
        if (!takes_header(sending, name)) continue;
        size_t size = strlen(name) + 2 + strlen(value) + 1;
        char *line = core_api->alloc(size);
        snprintf(line, size, "%s: %s", name, value);
        wchar_t *wide = widen("", line, size - 1);
        bool is_added = WinHttpAddRequestHeaders(handle, wide, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
        DWORD error = is_added ? 0 : GetLastError();
        core_api->free(wide);
        core_api->free(line);
        SetLastError(error);
        if (!is_added) return false;
    }
    return true;
}

static void CALLBACK take_step(HINTERNET handle, DWORD_PTR payload, DWORD step, void *information, DWORD size);

// Readies handle to send. Its callback is set last: from then on, closing it calls back once more.
static bool set_options(HINTERNET handle, transfer *sending) {
    DWORD disabled = WINHTTP_DISABLE_COOKIES;
    // The timer ends the request before this does, whose default is 90 s.
    DWORD milliseconds = (DWORD)(sending->request->desc.timeout * 1000) + 1;
    DWORD_PTR payload = (DWORD_PTR)sending;
    DWORD steps = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES |
                  WINHTTP_CALLBACK_FLAG_SECURE_FAILURE;
    return WinHttpSetOption(handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled) &&
           WinHttpSetOption(handle, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &milliseconds, sizeof milliseconds) &&
           // Says there is none to a server that asks for the client's certificate and can do without, else it fails.
           (!is_secure(sending->url) ||
            WinHttpSetOption(handle, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0)) &&
           add_headers(handle, sending) &&
           WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &payload, sizeof payload) &&
           WinHttpSetStatusCallback(handle, take_step, steps, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
}

// The handle that sends the transfer to its url, its connection made with it, or NULL with why in *out_error.
static HINTERNET open_handle(transfer *opening, DWORD *out_error) {
    // The host, its port after the last colon, but for those inside an IPv6 address's brackets, and the path.
    bool is_https = is_secure(opening->url);
    const char *host = opening->url + strlen(is_https ? "https://" : "http://");
    size_t server_length = strcspn(host, "/?#");
    const char *bracket = memchr(host, ']', server_length), *after = bracket ? bracket : host;
    const char *colon = memchr(after, ':', server_length - (size_t)(after - host));
    unsigned long port = colon ? strtoul(colon + 1, nullptr, 10) : INTERNET_DEFAULT_PORT;
    if (port > UINT16_MAX) {
        *out_error = ERROR_WINHTTP_INVALID_URL;
        return nullptr;
    }
    const char *path = host + server_length;
    wchar_t *wide_host = widen("", host, colon ? (size_t)(colon - host) : server_length);
    wchar_t *wide_path = widen(*path == '/' ? "" : "/", path, strcspn(path, "#"));
    wchar_t *wide_method = widen("", opening->method, strlen(opening->method));

    HINTERNET handle = nullptr;
    opening->connection = WinHttpConnect(client.session, wide_host, (INTERNET_PORT)port, 0);
    if (opening->connection)
        handle = WinHttpOpenRequest(opening->connection, wide_method, wide_path, nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    WINHTTP_FLAG_ESCAPE_DISABLE | (is_https ? WINHTTP_FLAG_SECURE : 0));
    bool is_ready = handle && set_options(handle, opening);
    *out_error = is_ready ? 0 : GetLastError();
    core_api->free(wide_host);
    core_api->free(wide_path);
    core_api->free(wide_method);
    if (is_ready) return handle;
    if (handle) WinHttpCloseHandle(handle);
    if (opening->connection) WinHttpCloseHandle(opening->connection);
    return nullptr;
}

// Sends the transfer to its url, or ends it where it cannot be sent, or was ended meanwhile.
static void send_transfer(transfer *sending) {
    DWORD error;
    HINTERNET handle = open_handle(sending, &error);
    if (!handle) {
        end_transfer(sending, error, nullptr);
        finish_transfer(sending);
        return;
    }
    cog_network_lock(&client.lock);
    sending->handle = handle;
    sending->call_count = 1;
    bool is_ending = sending->is_ending;
    cog_network_unlock(&client.lock);
    // WinHTTP reads the body until the handle's last callback, and the request, which holds it, stays as long.
    cog_bytes body = sending->method == sending->request->desc.method ? sending->request->desc.body : (cog_bytes){};
    if (!is_ending && !WinHttpSendRequest(handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, (void *)body.ptr, (DWORD)body.size,
                                          (DWORD)body.size, (DWORD_PTR)sending))
        end_transfer(sending, GetLastError(), nullptr);
    end_call(sending);
}

// ---- the steps, each inside begin_call and end_call

static void read_more(HINTERNET handle, transfer *reading) {
    if (!WinHttpReadData(handle, reading->bytes, read_size, nullptr)) end_transfer(reading, GetLastError(), nullptr);
}

// Where the answer says to go instead, from core_api->alloc, or NULL where it does not.
static char *read_location(HINTERNET handle) {
    DWORD size = 0;
    if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size,
                            WINHTTP_NO_HEADER_INDEX) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return nullptr;
    wchar_t *wide = core_api->alloc(size);
    char *location = nullptr;
    if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, wide, &size,
                            WINHTTP_NO_HEADER_INDEX)) {
        int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
        location = core_api->alloc((size_t)length + 1);
        location[0] = 0;
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, location, length, nullptr, nullptr);
    }
    core_api->free(wide);
    return location;
}

// Whether a redirect with status is asked for with a GET, and no body, in the place of method, as a browser does.
static bool is_method_lost(const char *method, DWORD status) {
    if (status == HTTP_STATUS_REDIRECT_METHOD) return strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0;
    return strcmp(method, "POST") == 0 && (status == HTTP_STATUS_MOVED || status == HTTP_STATUS_REDIRECT);
}

// Has the transfer go to location once its handle is closed, or ends it where it may not.
static void follow_redirect(transfer *following, DWORD status, const char *location) {
    char *url = cog_network_resolve_url(following->url, location);
    const char *why_not = nullptr;
    if (following->redirect_count++ == max_redirects) why_not = "it was redirected more than 20 times";
    else if (!is_secure(url) && _strnicmp(url, "http://", 7) != 0)
        why_not = "it was redirected to what is neither https:// nor http://";
    else if (is_secure(following->url) && !is_secure(url)) why_not = "it was redirected from https:// to http://";
    if (why_not) {
        core_api->free(url);
        end_transfer(following, 0, why_not);
        return;
    }
    if (is_method_lost(following->method, status)) following->method = "GET";
    if (!cog_network_has_same_server(following->url, url)) following->has_left_server = true;
    core_api->free(following->url);
    following->url = url;

    cog_network_lock(&client.lock);
    following->is_handle_done = true;
    cog_network_unlock(&client.lock);
}

static bool is_redirect(DWORD status) {
    return status == HTTP_STATUS_MOVED || status == HTTP_STATUS_REDIRECT || status == HTTP_STATUS_REDIRECT_METHOD ||
           status == HTTP_STATUS_REDIRECT_KEEP_VERB || status == HTTP_STATUS_PERMANENT_REDIRECT;
}

static void take_headers(HINTERNET handle, transfer *taking) {
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        end_transfer(taking, GetLastError(), nullptr);
        return;
    }
    char *location = is_redirect(status) ? read_location(handle) : nullptr;
    if (location) {
        follow_redirect(taking, status, location);
        core_api->free(location);
        return;
    }
    taking->status = (int)status;
    // WinHTTP ends an answer cut before the length it told as if it were whole. One it unpacks tells none here, and a
    // HEAD's and a 304's tell a body's that does not come.
    wchar_t length[32];
    size = sizeof length;
    if (strcmp(taking->method, "HEAD") != 0 && status != HTTP_STATUS_NOT_MODIFIED &&
        WinHttpQueryHeaders(handle, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length, &size,
                            WINHTTP_NO_HEADER_INDEX))
        taking->missing_size = _wcstoui64(length, nullptr, 10);
    read_more(handle, taking);
}

// size bytes of the answer came, 0 at its end.
static void take_answer(HINTERNET handle, transfer *taking, DWORD size) {
    if (size == 0) {
        end_transfer(taking, 0, taking->missing_size ? "the connection was cut before the answer's end" : nullptr);
        return;
    }
    taking->missing_size -= size < taking->missing_size ? size : taking->missing_size;
    if (cog_network_request_add_answer(taking->request, taking->bytes, size)) read_more(handle, taking);
    else end_transfer(taking, 0, nullptr); // which base fails
}

// WinHTTP's error for what it finds wrong with a certificate, which says more than that something is.
static DWORD get_certificate_error(DWORD flags) {
    static const struct { DWORD flag, error; } errors[] = {
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED, ERROR_WINHTTP_SECURE_CERT_REVOKED},
        {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, ERROR_WINHTTP_SECURE_INVALID_CA},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID, ERROR_WINHTTP_SECURE_CERT_CN_INVALID},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID, ERROR_WINHTTP_SECURE_CERT_DATE_INVALID},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE, ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE},
        {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT, ERROR_WINHTTP_SECURE_INVALID_CERT},
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++)
        if (flags & errors[i].flag) return errors[i].error;
    return 0;
}

// The handle's last callback came: the transfer goes where a redirect leads it, or ends.
static void leave_handle(transfer *leaving) {
    WinHttpCloseHandle(leaving->connection);
    cog_network_lock(&client.lock);
    bool is_ending = leaving->is_ending;
    if (!is_ending) leaving->is_handle_done = false;
    cog_network_unlock(&client.lock);
    if (is_ending) finish_transfer(leaving);
    else send_transfer(leaving);
}

// WinHTTP's callback, from any thread, from inside a call of cog's too, one at a time for a handle.
static void CALLBACK take_step(HINTERNET handle, DWORD_PTR payload, DWORD step, void *information, DWORD size) {
    transfer *stepping = (transfer *)payload;
    if (step == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
        leave_handle(stepping);
        return;
    }
    if (!begin_call(stepping)) return; // its handle is closed, or is about to be
    switch (step) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        if (!WinHttpReceiveResponse(handle, nullptr)) end_transfer(stepping, GetLastError(), nullptr);
        break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: take_headers(handle, stepping); break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: take_answer(handle, stepping, size); break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE:
        stepping->certificate_error = get_certificate_error(*(const DWORD *)information);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: {
        DWORD error = ((const WINHTTP_ASYNC_RESULT *)information)->dwError;
        bool is_certificate = error == ERROR_WINHTTP_SECURE_FAILURE && stepping->certificate_error;
        end_transfer(stepping, is_certificate ? stepping->certificate_error : error, nullptr);
        break;
    }
    default: break;
    }
    end_call(stepping);
}

// ---- a request's time

// Sets the timer for the first transfer to run out of time, where one may. With the lock taken.
static void set_timer(void) {
    const transfer *first = nullptr;
    for (const transfer *each = client.transfers; each; each = each->next)
        if (!each->is_ending && (!first || each->ends_at < first->ends_at)) first = each;
    if (!first) return;
    double left = first->ends_at - core_api->get_time();
    // Below 0 it counts from now, in 100 ns.
    ULARGE_INTEGER due = {.QuadPart = (ULONGLONG)(-(left > 0 ? (LONGLONG)(left * 1e7) : 0) - 1)};
    FILETIME time = {due.LowPart, due.HighPart};
    SetThreadpoolTimer(client.timer, &time, 0, 0);
}

// A transfer whose time ran out, marked so, its handle in *out_handle, NULL where a call of it runs; false for none.
// With the lock taken.
static bool take_late_handle(HINTERNET *out_handle) {
    double now = core_api->get_time();
    for (transfer *each = client.transfers; each; each = each->next) {
        if (each->is_ending || each->ends_at > now) continue;
        mark_ending(each, ERROR_WINHTTP_TIMEOUT, nullptr);
        *out_handle = take_done_handle(each);
        return true;
    }
    return false;
}

static void CALLBACK end_late_transfers(PTP_CALLBACK_INSTANCE, void *, PTP_TIMER) {
    for (;;) {
        HINTERNET late = nullptr;
        cog_network_lock(&client.lock);
        bool is_taken = take_late_handle(&late);
        if (!is_taken) set_timer();
        cog_network_unlock(&client.lock);
        if (!is_taken) return;
        if (late) WinHttpCloseHandle(late);
    }
}

// ---- the start

static bool open_session(void) {
    client.timer = CreateThreadpoolTimer(end_late_transfers, nullptr, nullptr);
    if (!client.timer) return false;
    client.session = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    DWORD unpacked = WINHTTP_DECOMPRESSION_FLAG_ALL, redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    return client.session &&
           WinHttpSetOption(client.session, WINHTTP_OPTION_DECOMPRESSION, &unpacked, sizeof unpacked) &&
           WinHttpSetOption(client.session, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects) &&
           WinHttpSetTimeouts(client.session, 0, 0, 0, 0); // none: the timer ends what is late
}

static BOOL CALLBACK open_client(INIT_ONCE *, void *, void **) {
    if (!open_session()) client.error = GetLastError();
    return TRUE;
}

static void CALLBACK start_transfer(PTP_CALLBACK_INSTANCE, void *payload) {
    transfer *starting = payload;
    InitOnceExecuteOnce(&opened, open_client, nullptr, nullptr);
    const char *why_not = starting->request->desc.body.size > MAXDWORD ? "its body is larger than the 4 GB WinHTTP sends"
                                                                      : nullptr;
    if (client.error || why_not) {
        end_transfer(starting, client.error, why_not);
        finish_transfer(starting);
        return;
    }
    cog_network_lock(&client.lock);
    starting->next = client.transfers;
    client.transfers = starting;
    set_timer();
    cog_network_unlock(&client.lock);
    send_transfer(starting);
}

// ---- the game's side

void cog_network_builtin_send_request(cog_network_request *request) {
    const cog_request_desc *desc = &request->desc;
    transfer *sending = core_api->alloc(sizeof *sending + read_size);
    char *url = core_api->alloc(strlen(desc->url) + 1);
    strcpy(url, desc->url);
    *sending = (transfer){.request = request, .url = url, .method = desc->method,
                          .ends_at = request->sent_at + desc->timeout};
    request->client = sending; // before any other thread knows of it
    if (TrySubmitThreadpoolCallback(start_transfer, sending, nullptr)) return;
    end_transfer(sending, GetLastError(), nullptr);
    finish_transfer(sending);
}

void cog_network_builtin_cancel_request(cog_network_request *request) {
    HINTERNET canceled = nullptr;
    cog_network_lock(&client.lock);
    transfer *canceling = request->client;
    if (canceling) {
        mark_ending(canceling, ERROR_WINHTTP_OPERATION_CANCELLED, nullptr);
        canceled = take_done_handle(canceling);
    }
    cog_network_unlock(&client.lock);
    if (canceled) WinHttpCloseHandle(canceled);
}
