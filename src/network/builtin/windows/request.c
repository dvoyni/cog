// Windows' requests (network.h), sent through WinHTTP, whose callbacks, on Windows' own threads, take each a step
// further. Each is started on Windows' thread pool, where the first opens WinHTTP's session (session.h), so that the
// thread that sends it waits for nothing.
//
// cog follows redirects itself: Microsoft does not say what WinHTTP makes of a PUT after a 303, and it takes the game's
// Authorization to whatever server a redirect names.

#include "network/builtin/network.h"
#include "network/builtin/windows/session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// How much of an answer is read at once. WinHTTP may call back from inside a read that need not wait, which reads
// again, so Microsoft asks for 8 KB or more, else such reads fill the stack.
constexpr DWORD read_size = 64 * 1024;

// A request WinHTTP sends, by one handle of WinHTTP's for each server or address a redirect leads it to, one after
// another. It is freed only once the last handle's last callback has come.
typedef struct transfer {
    // Its own, each used by one step at a time.
    cog_network_request *request;
    cog_network_route route;  // where it goes now, by its redirects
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
    PTP_TIMER timer; // fires as the first of transfers runs out of time: WinHTTP has no limit for a request as a whole
    DWORD error;     // why there is none, or no session, or 0
} client;

static INIT_ONCE opened = INIT_ONCE_STATIC_INIT;

// ---- a handle's closing: once, by whoever finds it done with no call of it running, since none may begin after

// The handle to close, now the caller's, where it is time, else NULL. With the lock taken: the caller closes it with
// the lock let go, and touches the transfer no more, which the closing may free.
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
    if (error) cog_winhttp_format_error(error, why, sizeof why);
    core_api->free(finishing->route.url);
    core_api->free(finishing);
    if (error || reason) cog_network_request_fail(request, "%s", error ? why : reason);
    else cog_network_request_finish(request, status);
}

// ---- the handle a request goes out by

static bool add_headers(HINTERNET handle, const transfer *sending) {
    const cog_request_desc *desc = &sending->request->desc;
    for (uint32_t i = 0; i < desc->header_count; i++) {
        const char *name = desc->headers[i].name, *value = desc->headers[i].value;
        if (!cog_network_takes_header(&sending->route, name)) continue;
        size_t size = strlen(name) + 2 + strlen(value) + 1;
        char *line = core_api->alloc(size);
        snprintf(line, size, "%s: %s", name, value);
        wchar_t *wide = cog_winhttp_widen("", line, size - 1);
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

// The handle that sends the transfer to its url, its connection made with it, or NULL with why in *out_error.
static HINTERNET open_handle(transfer *opening, DWORD *out_error) {
    // The timer ends the request before its headers are too late.
    HINTERNET handle = cog_winhttp_open_handle(opening->route.url, opening->route.method,
                                               opening->request->desc.timeout, &opening->connection, out_error);
    if (!handle || (add_headers(handle, opening) && cog_winhttp_set_callback(handle, take_step, opening)))
        return handle;
    *out_error = GetLastError();
    WinHttpCloseHandle(handle);
    WinHttpCloseHandle(opening->connection);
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
    cog_bytes body = sending->route.has_lost_body ? (cog_bytes){} : sending->request->desc.body;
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

// Has the transfer go to location once its handle is closed, or ends it where it may not.
static void follow_redirect(transfer *following, DWORD status, const char *location) {
    const char *why_not = cog_network_follow_redirect(&following->route, (int)status, location);
    if (why_not) {
        end_transfer(following, 0, why_not);
        return;
    }
    cog_network_lock(&client.lock);
    following->is_handle_done = true;
    cog_network_unlock(&client.lock);
}

static void take_headers(HINTERNET handle, transfer *taking) {
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        end_transfer(taking, GetLastError(), nullptr);
        return;
    }
    char *location = cog_network_is_redirect((int)status) ? read_location(handle) : nullptr;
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
    if (strcmp(taking->route.method, "HEAD") != 0 && status != HTTP_STATUS_NOT_MODIFIED &&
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
        stepping->certificate_error = cog_winhttp_get_certificate_error(*(const DWORD *)information);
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
    if (first) cog_winhttp_set_timer(client.timer, first->ends_at);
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

static BOOL CALLBACK open_client(INIT_ONCE *, void *, void **) {
    client.timer = CreateThreadpoolTimer(end_late_transfers, nullptr, nullptr);
    client.error = client.timer ? cog_winhttp_open_session() : GetLastError();
    return TRUE;
}

static void CALLBACK start_transfer(PTP_CALLBACK_INSTANCE, void *payload) {
    transfer *starting = payload;
    InitOnceExecuteOnce(&opened, open_client, nullptr, nullptr);
    const char *why_not = nullptr;
    if (starting->request->desc.body.size > MAXDWORD) why_not = "its body is larger than the 4 GB WinHTTP sends";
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
    *sending = (transfer){.request = request, .route = cog_network_make_route(desc),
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
