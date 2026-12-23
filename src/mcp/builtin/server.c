// The server: the port it listens on, tried again while it is taken, and the agents' connections, each moved on once a
// frame by what is there, so that none holds up another or the frame (architecture.md, MCP: The server).

#include "mcp/builtin/mcp.h"

#include <stdio.h>
#include <string.h>

typedef struct agent_connection {
    bool is_open;
    cog_mcp_socket socket;
    char *input;    // received and not yet answered
    size_t input_size, input_capacity;
    char *output;   // the answer being sent, NULL for none
    size_t output_size, sent_size;
    cog_mcp_open_call *call;    // the one whose answer is awaited, NULL for none: what comes after it waits
    bool is_told_to_continue;   // the request that is coming in has had its 100
    bool is_ending;             // nothing more is answered: what is left is sent, and what comes thrown away
    uint64_t moved_at;          // the frame that last received or sent something on it
} agent_connection;

// Agents keep a connection or two each. Where all are taken, a new one takes the place of the one quiet longest, so
// those left open and those that never finish a request hold up nobody.
constexpr size_t most_connections = 16;

// What one connection may give in a frame, so that one that never stops sending does not hold up the frame.
constexpr size_t most_received_in_frame = 256 * 1024;

// The seconds between two tries at a port that is taken.
constexpr double port_retry_interval = 1;

static agent_connection connections[most_connections];
static uint64_t frame_number;
static cog_mcp_socket listener = cog_mcp_no_socket;
static bool is_failure_logged; // since it last listened
static double next_try_at;

// ---- answers

static const char *get_status_text(int status) {
    switch (status) {
    case 100: return "Continue";
    case 200: return "OK";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    default: return "Request Header Fields Too Large";
    }
}

// Has the connection send an answer, whose body is JSON or empty, after which it ends where is_ending says.
static void put_answer(agent_connection *connection, int status, cog_mcp_text body) {
    char head[256];
    int head_size = snprintf(head, sizeof head, "HTTP/1.1 %d %s\r\n", status, get_status_text(status));
    if (status != 100) // which has no body, and the answer still to come
        head_size += snprintf(head + head_size, sizeof head - (size_t)head_size, "Content-Length: %zu\r\n%s%s%s",
                              body.size, body.size ? "Content-Type: application/json\r\n" : "",
                              status == 405 ? "Allow: POST\r\n" : "",
                              connection->is_ending ? "Connection: close\r\n" : "");
    head_size += snprintf(head + head_size, sizeof head - (size_t)head_size, "\r\n");
    connection->output_size = (size_t)head_size + body.size;
    connection->sent_size = 0;
    connection->output = core_api->alloc(connection->output_size);
    memcpy(connection->output, head, (size_t)head_size);
    if (body.size) memcpy(connection->output + head_size, body.ptr, body.size);
}

// Answers the request the input begins with, or opens the call it makes; false where not enough of it has come.
static bool answer_request(agent_connection *connection) {
    cog_mcp_request request = cog_mcp_request_read(connection->input, connection->input_size);
    if (request.refusal) {
        // Where the next request begins may not be known, so the connection ends.
        connection->is_ending = true;
        put_answer(connection, request.refusal, (cog_mcp_text){});
        return true;
    }
    if (request.is_whole) {
        connection->is_ending = request.ends_connection;
        cog_mcp_json_writer answer = {};
        int status = cog_mcp_protocol_answer(&request, &answer, &connection->call);
        if (!connection->call) put_answer(connection, status, (cog_mcp_text){answer.ptr, answer.size});
        core_api->free(answer.ptr);
        connection->input_size -= request.size;
        memmove(connection->input, connection->input + request.size, connection->input_size);
        connection->is_told_to_continue = false;
        return true;
    }
    if (!request.awaits_continue || connection->is_told_to_continue) return false;
    connection->is_told_to_continue = true;
    put_answer(connection, 100, (cog_mcp_text){});
    return true;
}

// ---- connections

// Sends what it can of the answer; false once the agent is gone.
static bool send_output(agent_connection *connection) {
    if (!connection->output) return true;
    while (connection->sent_size < connection->output_size) {
        ptrdiff_t sent = cog_mcp_socket_send(connection->socket, connection->output + connection->sent_size,
                                             connection->output_size - connection->sent_size);
        if (sent <= 0) return sent == 0;
        connection->sent_size += (size_t)sent;
        connection->moved_at = frame_number;
    }
    core_api->free(connection->output);
    connection->output = nullptr;
    if (connection->is_ending) cog_mcp_socket_end_sending(connection->socket);
    return true;
}

// Receives what came, or throws it away on a connection that is ending; false once the agent is gone and nothing came.
static bool receive_input(agent_connection *connection) {
    constexpr size_t least_room = 4096;
    for (size_t received = 0; received < most_received_in_frame;) {
        if (connection->is_ending) connection->input_size = 0;
        if (connection->input_capacity - connection->input_size < least_room) {
            connection->input_capacity = connection->input_capacity * 2 + least_room;
            connection->input = core_api->realloc(connection->input, connection->input_capacity);
        }
        ptrdiff_t size = cog_mcp_socket_receive(connection->socket, connection->input + connection->input_size,
                                                connection->input_capacity - connection->input_size);
        if (size < 0) return received > 0; // what came with the end is answered first
        if (size == 0) return true;
        connection->input_size += (size_t)size;
        received += (size_t)size;
        connection->moved_at = frame_number;
    }
    return true;
}

// Moves the connection on by one request at most; false once it is over.
static bool serve(agent_connection *connection) {
    if (!send_output(connection)) return false;
    if (connection->output || connection->call) return true;
    // An ending connection is closed by the agent first: closed with its bytes unread, it would be reset, and the
    // answer lost.
    if (connection->is_ending) return receive_input(connection);
    if (!answer_request(connection)) {
        if (!receive_input(connection)) return false;
        answer_request(connection);
    }
    return send_output(connection);
}

static void close_connection(agent_connection *connection) {
    if (connection->call) cog_mcp_call_close(connection->call);
    cog_mcp_socket_close(connection->socket);
    core_api->free(connection->input);
    core_api->free(connection->output);
    *connection = (agent_connection){};
}

// A place for one connection more: one that is free, or the one quiet longest, or NULL where each has moved this frame
// or awaits a call's answer.
static agent_connection *find_place(void) {
    agent_connection *quietest = nullptr;
    for (size_t i = 0; i < most_connections; i++) {
        agent_connection *connection = &connections[i];
        if (!connection->is_open) return connection;
        if (connection->call || connection->moved_at == frame_number) continue;
        if (!quietest || connection->moved_at < quietest->moved_at) quietest = connection;
    }
    return quietest;
}

static void accept_connections(void) {
    for (size_t i = 0; i < most_connections; i++) {
        agent_connection *place = find_place();
        cog_mcp_socket socket = place ? cog_mcp_socket_accept(listener) : cog_mcp_no_socket;
        if (socket == cog_mcp_no_socket) return;
        if (place->is_open) close_connection(place);
        *place = (agent_connection){.is_open = true, .socket = socket, .moved_at = frame_number};
        if (!serve(place)) close_connection(place);
    }
}

// ---- the port

// Listens where it is time to try; false where it does not listen.
static bool open_port(void) {
    if (listener != cog_mcp_no_socket) return true;
    double now = core_api->get_time();
    if (now < next_try_at) return false;
    next_try_at = now + port_retry_interval;
    char why[128];
    uint16_t port = cog_mcp_registered.port;
    listener = cog_mcp_socket_listen(port, why, sizeof why);
    if (listener == cog_mcp_no_socket) {
        if (!is_failure_logged)
            core_api->fail_later("mcp: no agent can attach, since port %u cannot be listened on: %s; it is tried again "
                                 "until it can", port, why);
        is_failure_logged = true;
        return false;
    }
    core_api->log(COG_LOG_INFO, "mcp: %s listens for agents on http://127.0.0.1:%u", cog_mcp_registered.name, port);
    is_failure_logged = false;
    return true;
}

void cog_mcp_server_run_frame(void) {
    frame_number++;
    for (size_t i = 0; i < most_connections; i++)
        if (connections[i].is_open && !serve(&connections[i])) close_connection(&connections[i]);
    if (open_port()) accept_connections();
}

// Whether an agent that waits for a call's answer has hung up. It is told only once all it sent before is received,
// which is kept to be answered after the call, up to one request of the largest: more is left where it is.
static bool has_hung_up(agent_connection *connection) {
    return connection->input_size < cog_mcp_most_head + cog_mcp_most_body && !receive_input(connection);
}

// Sends the answer of a connection's call, which has ended.
static void send_call_answer(agent_connection *connection) {
    cog_mcp_json_writer answer = {};
    int status = cog_mcp_protocol_answer_call(connection->call, &answer);
    put_answer(connection, status, (cog_mcp_text){answer.ptr, answer.size});
    core_api->free(answer.ptr);
    cog_mcp_call_close(connection->call);
    connection->call = nullptr;
    if (!send_output(connection)) close_connection(connection);
}

void cog_mcp_server_end_calls(void) {
    for (size_t i = 0; i < most_connections; i++) {
        agent_connection *connection = &connections[i];
        if (!connection->call) continue;
        if (connection->call->has_ended) send_call_answer(connection);
        else if (has_hung_up(connection)) close_connection(connection);
    }
}

void cog_mcp_server_stop_listening(void) {
    if (listener != cog_mcp_no_socket) cog_mcp_socket_close(listener);
    listener = cog_mcp_no_socket;
    next_try_at = 0;
}

void cog_mcp_server_close(void) {
    cog_mcp_server_stop_listening();
    for (size_t i = 0; i < most_connections; i++)
        if (connections[i].is_open) close_connection(&connections[i]);
}
