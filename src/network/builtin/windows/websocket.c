// Windows' WebSockets (network.h), WinHTTP's own: a request that asks for the upgrade, then the handle WinHTTP gives
// for it, which frames, answers pings and keeps the connection alive. WinHTTP takes one send and one receive at a time.
//
// Everything of a WebSocket's is done by its run, on Windows' thread pool, one at a time. WinHTTP's callbacks, the
// timer and the game's threads only leave it news and wake it: WinHTTP may call back from inside a call of cog's, and a
// run that called WinHTTP again from there would nest without end, while the game's threads must not wait.

#include "network/builtin/network.h"
#include "network/builtin/windows/session.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// The most of a message received or sent at once. A larger one goes out in fragments, so that a close, which gives up
// where nothing has gone out for a while, hears that a slow connection still takes it.
constexpr DWORD max_piece_size = 64 * 1024;

// The close codes the client gives itself.
constexpr int dropped_code = 1006;
constexpr int bad_text_code = 1007;
constexpr int too_large_code = 1009;

// What has happened since the last run looked, each once at the most between two of cog's calls, but for the handles.
typedef struct news {
    bool is_request_sent, has_headers, has_received, has_sent, has_shut_down;
    WINHTTP_WEB_SOCKET_STATUS received;
    DWORD certificate_error; // what WinHTTP finds wrong with the server's certificate
    DWORD request_error, receive_error, send_error; // send_error a shutdown's too
    int close_code;          // the game's or a quit's, 0 for no close
    int closed_handle_count; // whose last callback has come
} news;

// A WebSocket's client, what cog_network_websocket's client points to.
typedef struct connection {
    cog_network_websocket *websocket;
    PTP_WORK work;   // the run
    PTP_TIMER timer; // wakes it once it may be late

    // Under the lock.
    news news;
    bool has_news;
    bool is_awake; // a run is under way or asked for, which will see the news

    // The run's own.
    HINTERNET server, socket; // NULL until made, and once closed
    HINTERNET request;        // NULL until made, then never changed, since the callbacks tell it from socket by it
    bool is_request_open;     // not closed yet
    int open_handle_count;    // of request and socket, those whose last callback is to come
    DWORD certificate_error;
    cog_network_message *message; // the one going out, sent_size bytes of it sent
    size_t sent_size;
    DWORD piece_size;        // what is being sent of it
    bool is_sending;         // WinHTTP has a piece, or the close, and takes nothing more
    bool is_deaf;            // whatever the server sends is dropped, but its close
    bool is_closing;         // a close is to go out, with close_code
    bool is_close_first;     // before what is unsent, which is then dropped
    bool is_close_begun;     // WinHTTP has the close, and nothing follows it
    bool is_close_sent;
    bool is_server_done;     // the server's close has come
    bool is_over;            // the handles are to be closed, and the WebSocket ended
    int close_code;
    DWORD send_error;        // why nothing more can be sent, though something may still come
    double progressed_at;    // core_api->get_time when a close began to be due, and when anything last went out
    int end_code;            // what the game reads, 0 until something settles it
    char end_reason[256];
    unsigned char bytes[max_piece_size]; // what a receive fills
} connection;

static uint32_t lock; // cog_network_lock's: guards each WebSocket's client, and what is said of it above

// ---- the news

// Has the run look. With the lock taken.
static void wake(connection *woken) {
    woken->has_news = true;
    if (woken->is_awake) return;
    woken->is_awake = true;
    SubmitThreadpoolWork(woken->work);
}

// WinHTTP's callback, from any thread, from inside a call of the run's too. The run frees the connection only once it
// has seen the last handle's closing, so nothing is touched after the lock is let go.
static void CALLBACK take_news(HINTERNET handle, DWORD_PTR payload, DWORD step, void *information, DWORD) {
    connection *told = (connection *)payload;
    cog_network_lock(&lock);
    news *news = &told->news;
    bool is_news = true;
    switch (step) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: news->is_request_sent = true; break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: news->has_headers = true; break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        news->has_received = true;
        news->received = *(const WINHTTP_WEB_SOCKET_STATUS *)information;
        break;
    case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE: news->has_sent = true; break;
    case WINHTTP_CALLBACK_STATUS_SHUTDOWN_COMPLETE: news->has_shut_down = true; break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE:
        news->certificate_error = cog_winhttp_get_certificate_error(*(const DWORD *)information);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: {
        // A WebSocket's says of which operation it is after the same as a request's.
        DWORD error = ((const WINHTTP_ASYNC_RESULT *)information)->dwError;
        if (handle == told->request) news->request_error = error;
        else if (((const WINHTTP_WEB_SOCKET_ASYNC_RESULT *)information)->Operation ==
                 WINHTTP_WEB_SOCKET_RECEIVE_OPERATION) news->receive_error = error;
        else news->send_error = error;
        break;
    }
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: news->closed_handle_count++; break;
    default: is_news = false; break;
    }
    if (is_news) wake(told);
    cog_network_unlock(&lock);
}

static void CALLBACK wake_as_late(PTP_CALLBACK_INSTANCE, void *payload, PTP_TIMER) {
    cog_network_lock(&lock);
    wake(payload);
    cog_network_unlock(&lock);
}

// ---- the end

// Settles what the game reads, once.
[[gnu::format(printf, 3, 4)]] static void settle(connection *settled, int code, const char *fmt, ...) {
    if (settled->end_code) return;
    settled->end_code = code;
    va_list args;
    va_start(args, fmt);
    vsnprintf(settled->end_reason, sizeof settled->end_reason, fmt, args);
    va_end(args);
}

// The connection failed for error, or ended before a close.
static void fail_connection(connection *failing, DWORD error) {
    char why[256];
    cog_winhttp_format_error(error, why, sizeof why);
    settle(failing, dropped_code, "%s", why);
    failing->is_over = true;
}

// Has the close with code go out, before what is unsent where is_first: the server's own or a fault of its, whose code
// a close of the game's then leaves as it is.
static void begin_closing(connection *closing, int code, bool is_first) {
    if (!closing->is_closing) closing->progressed_at = core_api->get_time();
    if (!closing->is_closing || is_first) closing->close_code = code;
    closing->is_closing = true;
    closing->is_close_first |= is_first;
}

// The server sent what may not be taken, as reason says: nothing more of its is, and it is told code. The connection is
// left for it to end then, since ending it here could lose the close on its way.
static void refuse_message(connection *refusing, int code, const char *reason) {
    settle(refusing, dropped_code, "%s", reason);
    refusing->is_deaf = true;
    begin_closing(refusing, code, true);
}

// ---- what comes in

static void receive_more(connection *receiving) {
    // WinHTTP wants somewhere to put these two, though it tells them to the callback alone.
    DWORD size;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
    DWORD error = WinHttpWebSocketReceive(receiving->socket, receiving->bytes, max_piece_size, &size, &type);
    if (error) fail_connection(receiving, error);
}

static void take_close(connection *taking) {
    USHORT code = 0;
    char reason[WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH];
    DWORD size = 0;
    DWORD error = WinHttpWebSocketQueryCloseStatus(taking->socket, &code, reason, sizeof reason, &size);
    if (error) {
        fail_connection(taking, error);
        return;
    }
    taking->is_server_done = true;
    settle(taking, code, "%.*s", (int)size, reason);
    begin_closing(taking, code, true); // 1005, for a close with no code, has WinHTTP send one with none
}

// Adds what came of a message to it, and gives the game the whole of it, but for text that is not UTF-8. Some
// versions of WinHTTP refuse such text themselves: the receive fails, as for any break of the protocol, and WinHTTP then
// sends no close.
static void take_piece(connection *taking, size_t size, bool is_text, bool is_last) {
    cog_network_websocket *websocket = taking->websocket;
    if (!cog_network_websocket_add_received(websocket, taking->bytes, size, is_text, false)) {
        refuse_message(taking, too_large_code, "its messages are past max_unread");
        return;
    }
    if (!is_last) return;
    // What is gathered has a hole where the game closed the WebSocket meanwhile, and goes nowhere.
    bool is_closed = __atomic_load_n(&websocket->is_closed_by_game, __ATOMIC_ACQUIRE);
    const cog_network_message *gathered = websocket->gathered_message;
    if (!is_closed && is_text && gathered) {
        if (cog_network_get_valid_utf8_length(gathered->bytes, gathered->size) < gathered->size) {
            refuse_message(taking, bad_text_code, "the server sent text that is not UTF-8");
            return;
        }
    }
    if (!cog_network_websocket_add_received(websocket, nullptr, 0, is_text, true))
        refuse_message(taking, too_large_code, "its messages are past max_unread");
}

static void take_received(connection *taking, const WINHTTP_WEB_SOCKET_STATUS *received) {
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type = received->eBufferType;
    if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
        take_close(taking);
        return;
    }
    bool is_whole_text = type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
    bool is_text = is_whole_text || type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE;
    bool is_last = is_whole_text || type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
    if (!taking->is_deaf) take_piece(taking, received->dwBytesTransferred, is_text, is_last);
    receive_more(taking);
}

// ---- what goes out

// Nothing more can be sent. What the server sent before it went, a close among it, may still come.
static void fail_sending(connection *failing, DWORD error) {
    failing->is_sending = false;
    failing->send_error = error;
    failing->progressed_at = core_api->get_time();
}

// Sends the next piece of the message going out, text cut between two characters.
static void send_piece(connection *sending) {
    const cog_network_message *message = sending->message;
    unsigned char *bytes = sending->message->bytes + sending->sent_size;
    size_t left = message->size - sending->sent_size;
    bool is_last = left <= max_piece_size;
    sending->piece_size = is_last ? (DWORD)left : max_piece_size;
    if (!is_last && message->is_text)
        while ((bytes[sending->piece_size] & 0xc0) == 0x80) sending->piece_size--;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type =
        message->is_text ? (is_last ? WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE
                                    : WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE)
                         : (is_last ? WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE
                                    : WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE);
    sending->is_sending = true;
    DWORD error = WinHttpWebSocketSend(sending->socket, type, left ? bytes : nullptr, sending->piece_size);
    if (error) fail_sending(sending, error);
}

// The piece WinHTTP had has gone out.
static void finish_piece(connection *finishing) {
    finishing->is_sending = false;
    finishing->progressed_at = core_api->get_time();
    finishing->sent_size += finishing->piece_size;
    if (finishing->sent_size < finishing->message->size) return;
    cog_network_websocket_finish_unsent(finishing->websocket, finishing->message);
    finishing->message = nullptr;
}

// Sends the next piece of what the game sent, or the close once it is due, unless WinHTTP is still at the last one.
static void send_more(connection *sending) {
    if (sending->is_sending || sending->is_close_begun || sending->send_error) return;
    if (!sending->is_close_first) {
        if (!sending->message) {
            sending->message = cog_network_websocket_take_unsent(sending->websocket);
            sending->sent_size = 0;
        }
        if (sending->message) {
            send_piece(sending);
            return;
        }
    }
    if (!sending->is_closing) return;
    // Not WinHttpWebSocketClose, which cancels the receive that the server's close comes by.
    sending->is_sending = sending->is_close_begun = true;
    DWORD error = WinHttpWebSocketShutdown(sending->socket, (USHORT)sending->close_code, nullptr, 0);
    if (error && error != ERROR_IO_PENDING) fail_sending(sending, error);
}

// ---- the upgrade

static void start_connection(connection *starting) {
    DWORD error = cog_winhttp_open_session();
    if (error) {
        fail_connection(starting, error);
        return;
    }
    const cog_websocket_desc *desc = &starting->websocket->desc;
    // WinHTTP knows no ws://: http:// for it, https:// for wss://.
    size_t size = strlen(desc->url) + 3;
    char *http_url = core_api->alloc(size);
    snprintf(http_url, size, "http%s", desc->url + 2);
    HINTERNET request = cog_winhttp_open_handle(http_url, "GET", desc->timeout, &starting->server, &error);
    core_api->free(http_url);
    if (!request) {
        starting->server = nullptr;
        fail_connection(starting, error);
        return;
    }
    starting->request = request;
    starting->is_request_open = true;
    // No limits, whatever the session's are: the timer ends what is late. That for a receive, 30 s by default, was
    // found not to hold after the upgrade, but Microsoft does not say so, and it would end a connection only quiet.
    if (WinHttpSetTimeouts(request, 0, 0, 0, 0) &&
        WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
        cog_winhttp_set_callback(request, take_news, starting)) {
        starting->open_handle_count = 1;
        if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                               (DWORD_PTR)starting))
            return;
    }
    fail_connection(starting, GetLastError());
}

static void close_request(connection *closing) {
    if (closing->is_request_open) WinHttpCloseHandle(closing->request);
    closing->is_request_open = false;
}

// The answer to the handshake came: takes the WebSocket's handle, which calls back as the request's does.
static void open_socket(connection *opening) {
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(opening->request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        fail_connection(opening, GetLastError());
        return;
    }
    if (status != HTTP_STATUS_SWITCH_PROTOCOLS) {
        settle(opening, dropped_code, "the server answered %lu, and opened no WebSocket", status);
        opening->is_over = true;
        return;
    }
    opening->socket = WinHttpWebSocketCompleteUpgrade(opening->request, (DWORD_PTR)opening);
    if (!opening->socket) {
        fail_connection(opening, GetLastError());
        return;
    }
    opening->open_handle_count++;
    close_request(opening);
    opening->progressed_at = core_api->get_time();
    cog_network_websocket_set_open(opening->websocket);
    receive_more(opening);
}

// ---- the run

static void follow_handshake(connection *following, const news *news) {
    if (!following->request) {
        start_connection(following);
    } else if (news->request_error) {
        bool is_certificate = news->request_error == ERROR_WINHTTP_SECURE_FAILURE && following->certificate_error;
        fail_connection(following, is_certificate ? following->certificate_error : news->request_error);
    } else if (news->has_headers) {
        open_socket(following);
    } else if (news->is_request_sent && !WinHttpReceiveResponse(following->request, nullptr)) {
        fail_connection(following, GetLastError());
    }
}

static void follow_messages(connection *following, const news *news) {
    if (news->has_sent) finish_piece(following);
    if (news->has_shut_down) {
        following->is_sending = false;
        following->is_close_sent = true;
        following->progressed_at = core_api->get_time();
    }
    if (news->send_error) fail_sending(following, news->send_error);
    // Before the receive's failure: what was received came first.
    if (news->has_received) take_received(following, &news->received);
    if (news->receive_error) fail_connection(following, news->receive_error);
}

// Ends what has come to its end or is late, else has the timer wake the run once it may be.
static void check_end(connection *checking) {
    if (checking->is_server_done && (checking->is_close_sent || checking->send_error)) checking->is_over = true;
    if (checking->is_over || (checking->socket && !checking->is_closing && !checking->send_error)) return;
    float timeout = checking->websocket->desc.timeout;
    double ends_at = checking->socket ? checking->progressed_at + cog_network_close_limit
                                      : checking->websocket->called_at + (double)timeout;
    if (core_api->get_time() < ends_at) {
        cog_winhttp_set_timer(checking->timer, ends_at);
        return;
    }
    if (checking->send_error) fail_connection(checking, checking->send_error);
    else if (checking->socket) settle(checking, dropped_code, "the server did not answer the close");
    else settle(checking, dropped_code, "it did not open in %g seconds", (double)timeout);
    checking->is_over = true;
}

// Ends its WebSocket, and frees it. No handle of it calls back any more.
static void end_connection(connection *ending) {
    // The hooks find none from here on.
    cog_network_lock(&lock);
    ending->websocket->client = nullptr;
    cog_network_unlock(&lock);
    SetThreadpoolTimer(ending->timer, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(ending->timer, TRUE);
    CloseThreadpoolTimer(ending->timer);
    CloseThreadpoolWork(ending->work); // which goes once this run has returned
    if (ending->server) WinHttpCloseHandle(ending->server);
    if (ending->message) cog_network_websocket_finish_unsent(ending->websocket, ending->message);
    cog_network_websocket_end(ending->websocket, ending->end_code, "%s", ending->end_reason);
    core_api->free(ending);
}

// Does what the news calls for. False once the connection has ended, and is freed.
static bool follow_news(connection *following, const news *news) {
    following->open_handle_count -= news->closed_handle_count;
    if (news->certificate_error) following->certificate_error = news->certificate_error;
    if (news->close_code) begin_closing(following, news->close_code, false);
    if (!following->is_over) {
        if (following->socket) follow_messages(following, news);
        else follow_handshake(following, news);
        if (following->socket && !following->is_over) send_more(following);
        check_end(following);
    }
    if (!following->is_over) return true;
    close_request(following);
    if (following->socket) WinHttpCloseHandle(following->socket);
    following->socket = nullptr;
    if (following->open_handle_count > 0) return true;
    end_connection(following);
    return false;
}

static void CALLBACK run_connection(PTP_CALLBACK_INSTANCE, void *payload, PTP_WORK) {
    connection *running = payload;
    for (;;) {
        cog_network_lock(&lock);
        news taken = running->news;
        running->news = (news){};
        running->is_awake = running->has_news;
        running->has_news = false;
        bool is_done = !running->is_awake;
        cog_network_unlock(&lock);
        if (is_done || !follow_news(running, &taken)) return;
    }
}

// ---- the game's side

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    connection *opening = core_api->alloc(sizeof *opening);
    *opening = (connection){.websocket = websocket};
    opening->work = CreateThreadpoolWork(run_connection, opening, nullptr);
    if (opening->work) opening->timer = CreateThreadpoolTimer(wake_as_late, opening, nullptr);
    if (!opening->timer) {
        fail_connection(opening, GetLastError());
        if (opening->work) CloseThreadpoolWork(opening->work);
        cog_network_websocket_end(websocket, opening->end_code, "%s", opening->end_reason);
        core_api->free(opening);
        return;
    }
    cog_network_lock(&lock);
    websocket->client = opening;
    wake(opening);
    cog_network_unlock(&lock);
}

void cog_network_builtin_send_websocket(cog_network_websocket *websocket) {
    cog_network_lock(&lock);
    if (websocket->client) wake(websocket->client);
    cog_network_unlock(&lock);
}

void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code) {
    cog_network_lock(&lock);
    connection *closing = websocket->client;
    if (closing) {
        closing->news.close_code = code;
        wake(closing);
    }
    cog_network_unlock(&lock);
}
