// network's base, its builtin's code that reaches no server: the header its sources share, which builtin's network.h
// includes and another implementation includes alone (architecture.md, Network, Headless and Repository).

#ifndef COG_NETWORK_BASE_H
#define COG_NETWORK_BASE_H

#include "cog.h"
#include "core/api.h"

#include <stddef.h>
#include <stdint.h>

// ---- The lock (lock.c) between the game's threads and a client's own, 0 while unlocked. It holds in single-thread mode
// too, where cog_mutex does nothing, since a system's client runs beside the game's one thread there as well.

void cog_network_lock(uint32_t *lock);
void cog_network_unlock(uint32_t *lock);

// ---- Requests (request.c). network_api->request_send copies what it is given and hands the copy to the
// implementation's client, which sends it off the calling thread and ends it once, from any thread, with an answer or
// a failure. A request lives until the game has closed its handle and its client has ended it, so each may come first.

typedef struct cog_network_request {
    // What the game asked, copied, with every default filled in and the method's name in capitals. Unchanged while the request lives.
    cog_request_desc desc;
    double sent_at; // core_api->get_time at the call, which desc.timeout counts from
    // The client's own, NULL when it is given the request: base never reads it. What it points to is the client's to
    // free before it ends the request. A cancel may come from the game's thread meanwhile, so the client reads and
    // clears this under a lock that outlives the request, never one inside what it points to.
    void *client;
    // Atomic: the game closed the request, or quit without waiting for it, so nobody waits for its answer. A client that
    // works through a request step by step looks at it between them, and ends the request where it is set.
    bool is_closed;

    // Base's own.
    struct cog_network_request *next_in_flight;
    uint32_t refs; // atomic: its handle's, its client's until it ends it, and that of a quit cancelling it
    bool is_handed_over; // send_request has returned, so cancel_request may be called
    cog_request_state state;
    int status;
    unsigned char *answer; // the body so far, answer_size bytes in answer_capacity
    size_t answer_size, answer_capacity;
    bool is_answer_too_large;
    cog_request_header headers[]; // desc's, then its strings and its body
} cog_network_request;

// What a client calls as a request's answer comes, on one thread at a time.
//
// Adds the size bytes at bytes, unpacked, to the answer's body. False once the body would be larger than max_answer, or
// the game closed the request: the client then takes no more of the answer and ends the request, in either way, which
// base turns into the failure it is.
bool cog_network_request_add_answer(cog_network_request *request, const void *bytes, size_t size);

// Each ends the request, READY with the answer's status, or FAILED for the reason fmt gives, such as "no such host",
// logged at COG_LOG_WARN after the method and the url without its query, unless the game closed the request. The client
// touches the request no more: it may be freed before this returns.
void cog_network_request_finish(cog_network_request *request, int status);
[[gnu::format(printf, 2, 3)]] void cog_network_request_fail(cog_network_request *request, const char *fmt, ...);

// What a suspend and a quit do to the requests in flight and to the live WebSockets, for the lifetime of an
// implementation whose client has them: the main thread's, its suspend and its shutdown. Each waits until every request
// with a linger has ended, or its linger or most_seconds has run out since the call. A suspend leaves the rest to the
// system, every WebSocket too. A quit cancels them, silently, as a close does: at once those with no linger, and each
// of the others as its linger runs out. It closes each WebSocket, as silently, and in the same wait gives them, with
// those the game closed just before, 1 second at most to end. On the web, whose page cannot wait, neither waits, and
// requests with a linger go on.
void cog_network_wait_at_suspend(double most_seconds);
void cog_network_wait_at_quit(void);

// Ends every request in flight as FAILED, logging nothing: headless's frame, for an implementation whose client ends
// none itself.
void cog_network_fail_requests_in_flight(void);

// A request or a WebSocket has ended, off its list already: a quit and a suspend that wait look again.
void cog_network_wake_waits(void);

// ---- WebSockets (websocket.c). network_api->websocket_open hands a copy of its desc to the implementation's client,
// which connects off the calling thread and ends the WebSocket once, from any thread. Base queues the messages of both
// ways: a client adds each piece it receives, and takes what the game sent as it can send it. A WebSocket lives until the
// game has closed its handle and its client has ended it, so each may come first.

typedef struct cog_network_message {
    struct cog_network_message *next; // base's own
    size_t size;
    bool is_text;
    unsigned char bytes[];
} cog_network_message;

typedef struct cog_network_message_queue { cog_network_message *first, *last; } cog_network_message_queue;

typedef struct cog_network_websocket {
    // What the game asked, copied, with every default filled in. Unchanged while the WebSocket lives.
    cog_websocket_desc desc;
    double called_at; // core_api->get_time at the call, which desc.timeout counts from
    void *client;     // the client's own, NULL when it is given the WebSocket, under a request's client's rules
    // Atomic: the game closed the WebSocket, or quit, so nobody reads what it receives, though the connection may be
    // OPEN still.
    bool is_closed_by_game;

    // Base's own.
    struct cog_network_websocket *next_live;
    uint32_t refs; // atomic: its handle's, its client's until it ends it, and that of a send or a quit's close running
    bool is_handed_over; // open_websocket has returned, so close_websocket may be called
    cog_websocket_state state;
    int close_code;
    cog_network_message_queue received_messages;
    size_t received_size; // the bytes received_messages take, each one's struct among them
    cog_network_message *read_message;     // the last one the game was given, until its next receive
    cog_network_message *gathered_message; // the one arriving in pieces, with room for gathered_capacity bytes
    size_t gathered_capacity;
    bool is_past_max_unread; // what the server sent was more than may wait, so nothing more of it is taken
    cog_network_message_queue unsent_messages;
    size_t unsent_size, unsent_count; // the bytes, and the number, of unsent_messages and of those the client has taken
                                      // and not finished
    char url[];
} cog_network_websocket;

// What a client calls as a WebSocket goes on, each on one thread at a time, and none beside the end or after it: a hook
// that calls one does so under the lock that guards client.
//
// The server took the connection: the WebSocket is OPEN. The client then takes what the game sent while it connected.
void cog_network_websocket_set_open(cog_network_websocket *websocket);

// Adds the size bytes at bytes to the message arriving, which waits for the game once is_last. A client given whole
// messages adds each as one last piece. No other message's piece comes before the last. Text is UTF-8, which the client
// checks where its system has not.
//
// False once more than max_unread bytes would wait for the game, this message's among them, each one that waits already
// counting its struct too, so that messages of no bytes meet the limit as well: the client then takes nothing more,
// tells the server 1009, or 1000 where its system sends no such code, as a browser, and ends the WebSocket, with any
// code and reason, which base turns into 1006 and what happened. A client whose system refuses so large a message
// itself, before there is anything to add, ends it with 1006 and a reason of its own. True, the piece dropped, once the
// game has closed the WebSocket.
bool cog_network_websocket_add_received(cog_network_websocket *websocket, const void *bytes, size_t size, bool is_text,
                                        bool is_last);

// Takes the oldest message the game sent, NULL for none. Its bytes stay, counted as unsent, until the client finishes
// it, sent or not, which it does with each before it ends the WebSocket. It may take others meanwhile.
cog_network_message *cog_network_websocket_take_unsent(cog_network_websocket *websocket);
void cog_network_websocket_finish_unsent(cog_network_websocket *websocket, cog_network_message *message);

// Ends the WebSocket, CLOSED with code, as a browser gives it: the server's, 1005 where its close had none, and 1006
// where it dropped or never opened. Why, which fmt gives, such as "no such host" or the server's own reason, "" for
// none, is logged at COG_LOG_WARN after the url without its query, what no log should print left out, unless the game
// closed the WebSocket. What is unsent is dropped. The client touches the WebSocket no more: it may be freed before
// this returns.
[[gnu::format(printf, 3, 4)]] void cog_network_websocket_end(cog_network_websocket *websocket, int code,
                                                             const char *fmt, ...);

// Ends every WebSocket whose client has not, with 1006, logging nothing: headless's frame, for an implementation whose
// client ends none itself.
void cog_network_drop_live_websockets(void);

// A quit's part, for cog_network_wait_at_quit: closes each WebSocket the game has not, with 1001, or 1000 on the web,
// whose page may send no other. Then whether any is still to end, those the game closed before among them.
void cog_network_close_websockets_at_quit(void);
bool cog_network_is_closing_websockets(void);

// ---- The framing (framing.c and handshake.c): the WebSocket protocol, RFC 6455, for a system whose client has none,
// Linux and Android, which alone build it. It moves no byte itself: the client writes what the framing gives it to a
// stream it has connected, TLS and all, and hands it what the stream gives. One thread may write as another reads, each
// blocked as long as it likes: the framing guards what the two share.

// Seconds with nothing sent after which a client ends a WebSocket that is closing, whose server never answers the close
// or takes nothing more. The game has let go of the handle by then, or its server is broken.
constexpr double cog_network_close_limit = 5;

typedef struct cog_network_framing cog_network_framing;

// A WebSocket's, its handshake waiting to be written.
cog_network_framing *cog_network_framing_make(cog_network_websocket *websocket);

// The hook close_websocket's part: all that is unsent goes out, then a close with code. From any thread. The writer is
// then to look for output.
void cog_network_framing_close(cog_network_framing *framing, int code);

// The writer's: the next bytes to write, none for nothing yet, the same ones until it has written them. It looks for
// more after each write, each read, whose answer may be a pong or a close, and each call of the game's.
cog_bytes cog_network_framing_get_output(cog_network_framing *framing);
void cog_network_framing_advance_output(cog_network_framing *framing, size_t size);

// The reader's: the size bytes at bytes, as the stream gave them, however they are cut. It reads on until the stream or
// the framing ends, since the framing drops what comes once the server is done.
void cog_network_framing_receive(cog_network_framing *framing, const void *bytes, size_t size);

// From any thread: the milliseconds until the client is to end the WebSocket whatever comes, 0 once it is to, -1 for no
// limit. Each of the calls above may change it.
int cog_network_framing_get_milliseconds_left(cog_network_framing *framing);

// Ends the WebSocket with the code the framing has for it, 1006 where it has none, and frees the framing, which nothing
// else touches by then. fmt says why where the framing does not know, such as the stream's own error.
[[gnu::format(printf, 2, 3)]] void cog_network_framing_end(cog_network_framing *framing, const char *fmt, ...);

// The handshake, the framing's own.
typedef struct cog_network_handshake {
    char accept[29];  // what the answer's Sec-WebSocket-Accept has to be
    char line[512];   // the answer's line so far, line_size bytes, cut to fit: none that matters is as long
    size_t line_size;
    int status;       // 0 until the first line has come, -1 for one that is not HTTP's
    bool is_whole;    // the answer has come, or as much of it as matters
    bool has_upgrade, has_connection, has_accept, has_unasked;
} cog_network_handshake;

// What a server makes of a Sec-WebSocket-Key, 24 characters.
void cog_network_make_accept(const char *key, char accept[29]);

// The request for url's WebSocket, terminated, which the caller frees.
char *cog_network_handshake_make_request(cog_network_handshake *handshake, const char *url);

// Takes the answer's bytes, until it is whole, and gives how many it took: the rest are frames.
size_t cog_network_handshake_take_answer(cog_network_handshake *handshake, const unsigned char *bytes, size_t size);

// Whether a whole answer opens the WebSocket; else writes why not.
bool cog_network_handshake_check_answer(const cog_network_handshake *handshake, char *why_not, size_t size);

void cog_network_fill_random(void *bytes, size_t size);

// ---- What a call refuses (check.c), on every system alike: what a browser or another system's client would.

// Whether desc can be sent, or opened, and data sent on a WebSocket: false, failing call, for one that cannot.
bool cog_network_check_request(const char *call, const cog_request_desc *desc);
bool cog_network_check_websocket(const char *call, const cog_websocket_desc *desc);
bool cog_network_check_message(const char *call, cog_bytes data, bool is_text);

// How many of the size bytes at text come before the first that no UTF-8 has there, as RFC 3629 has it: size for all.
size_t cog_network_get_valid_utf8_length(const unsigned char *text, size_t size);

// The name in capitals of a method every system sends, however it is written: GET, HEAD, POST, PUT, PATCH, DELETE or
// OPTIONS, all Android's client has but TRACE, which a browser forbids. "GET" for NULL, and NULL for any other.
const char *cog_network_get_method_name(const char *method);

// The url's length up to its query, which may hold what no log should, such as a token.
int cog_network_get_shown_length(const char *url);

// ---- Where a redirect leads (redirect.c), for a client that follows them itself.

// The url location, an answer's header of that name, leads to from url, the one asked for, as RFC 3986 resolves it:
// from core_api->alloc, with no fragment, and what a url holds percent-encoded alone encoded. A server may name any
// scheme, and no host after it, so the client checks both.
char *cog_network_resolve_url(const char *url, const char *location);

// Whether url and other name the same server: the scheme, the host and the port, each as it is written. The game's
// Authorization is for the one it named alone, so a redirect to another goes without it, as a browser's does.
bool cog_network_has_same_server(const char *url, const char *other);

// Where a request goes now, as its redirects leave it, by a browser's rules.
typedef struct cog_network_route {
    char *url;            // from core_api->alloc, the client's to free
    const char *method;   // the desc's own, or, where a redirect changed it, "GET"
    bool has_lost_body;   // a redirect changed the method, so what told of the body goes with it
    bool has_left_server; // a redirect led it away from the server the game named
    int redirect_count;
} cog_network_route;

// The route of a request with desc before any redirect.
cog_network_route cog_network_make_route(const cog_request_desc *desc);

bool cog_network_is_redirect(int status);

// Has route go where an answer with status, a redirect's, and location lead it. Gives why it may not, with route's url
// as it was, or NULL: past 20 redirects, to another scheme than the two, or from https:// to http://.
const char *cog_network_follow_redirect(cog_network_route *route, int status, const char *location);

// Whether the game's header goes out with route: Authorization is for the server the game named alone, and those
// starting with Content- are the body's.
bool cog_network_takes_header(const cog_network_route *route, const char *name);

bool cog_network_is_secure(const char *url); // https://

// ---- Hooks (request.c and websocket.c): what base reaches of its implementation, whose API constructor fills them
// before anything calls base (architecture.md, Headless). Base names no function of an implementation's, and calls each
// hook but the last with no lock held.

typedef struct cog_network_base_hooks {
    // Hands request to the client, on the thread that sent it, which must not wait: what opening the client takes, such
    // as loading a library, is done off it. The client may end the request before this returns.
    void (*send_request)(cog_network_request *request);
    // The game closed request while it was in flight, or quit, is_closed set already: the client is to stop it and end it
    // soon. Called once at the most, from any thread, and never before send_request has returned. The client may end the
    // request inside it, be ending it at that moment, or have ended it just now; request itself stays until this returns.
    void (*cancel_request)(cog_network_request *request);

    // Hands websocket to the client, as send_request does a request. The client may end it before this returns.
    void (*open_websocket)(cog_network_websocket *websocket);
    // The game sent a message, which waits to be taken. Called from any thread, several at once too, and only once the
    // client has set websocket OPEN.
    void (*send_websocket)(cog_network_websocket *websocket);
    // The client is to send all that is unsent, connecting first where it still is, then close with code, and end
    // websocket once the server has answered, or has gone too long without: the link may be dead. Where the system sees
    // to all of that by itself, as a browser does, it may end it at once. A browser takes 1000 and none of the
    // protocol's others. is_closed_by_game is set already, and all the game sent is there to be taken.
    // Called once at the most, from any thread, and never before open_websocket has returned.
    //
    // As in cancel_request, the client may be ending websocket as either of these two runs, or have ended it just now;
    // websocket itself stays until the hook returns.
    void (*close_websocket)(cog_network_websocket *websocket, int code);
    // NULL but where the system queues what it is given and keeps the only count of it, as a browser does, whose client
    // finishes each message as it hands it over: the bytes websocket's client has handed over that are still to be
    // sent, which count as unsent beside base's own. Called only while websocket is OPEN, and under base's lock, so it
    // calls nothing of base's and waits for nothing.
    size_t (*count_handed_over_bytes)(const cog_network_websocket *websocket);
} cog_network_base_hooks;

extern cog_network_base_hooks cog_network_hooks;

// ---- The api: the functions an implementation's constructor puts in network's api, each named network_ and its field
// (api.md, network).

cog_request network_request_send(const cog_request_desc *desc);
cog_request_state network_request_get_state(cog_request request);
int network_request_get_status(cog_request request);
cog_bytes network_request_get_body(cog_request request);
void network_request_close(cog_request request);

cog_websocket network_websocket_open(const cog_websocket_desc *desc);
cog_websocket_state network_websocket_get_state(cog_websocket websocket);
bool network_websocket_receive(cog_websocket websocket, cog_websocket_message *out_message);
bool network_websocket_send(cog_websocket websocket, cog_bytes data, bool is_text);
size_t network_websocket_get_unsent(cog_websocket websocket);
int network_websocket_get_close_code(cog_websocket websocket);
void network_websocket_close(cog_websocket websocket);

#endif // COG_NETWORK_BASE_H
