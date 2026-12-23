// mcp's private header: a small HTTP server on 127.0.0.1, served from the plugin's frame over sockets that never block
// (architecture.md, MCP: The server).

#ifndef COG_MCP_H
#define COG_MCP_H

#include "cog.h"
#include "core/api.h"

// ---- What the game gave as it registered MCP (api.c)

typedef struct cog_mcp_registration {
    uint16_t port;
    char *name;          // NULL until MCP is registered
    char *instructions;  // cog's own, then the game's
} cog_mcp_registration;

extern cog_mcp_registration cog_mcp_registered;

// Characters that nothing terminates; ptr is NULL for none.
typedef struct cog_mcp_text {
    const char *ptr;
    size_t size;
} cog_mcp_text;

// ---- The server (server.c)

// Listens where it does not yet, takes the agents that came, and moves every connection on by what is there. It waits
// for nothing, and allocates nothing while no agent calls.
void cog_mcp_server_run_frame(void);

// Stops listening until the next frame, leaving the connections open.
void cog_mcp_server_stop_listening(void);

// Stops listening and closes every connection.
void cog_mcp_server_close(void);

// ---- A request's head (http.c)

// The most bytes of a request's head, and of its body.
constexpr size_t cog_mcp_most_head = 16 * 1024;
constexpr size_t cog_mcp_most_body = 1024 * 1024;

typedef struct cog_mcp_request {
    int refusal;             // the status to refuse it with, as soon as its head tells; 0 for none
    bool is_whole;           // all of it is there: a POST to answer
    bool ends_connection;    // its answer is the connection's last
    bool awaits_continue;    // the agent sends the body once it is told to
    cog_mcp_text protocol_version, method; // the MCP-Protocol-Version and Mcp-Method headers
    cog_mcp_text body;       // once whole
    size_t size;             // once whole, the bytes it took
} cog_mcp_request;

// Reads the request the size bytes at bytes begin with, as far as it has come.
cog_mcp_request cog_mcp_request_read(const char *bytes, size_t size);

// ---- JSON (json.c)

typedef enum cog_mcp_json_type {
    COG_MCP_JSON_NONE, // no value
    COG_MCP_JSON_NULL,
    COG_MCP_JSON_BOOL,
    COG_MCP_JSON_NUMBER,
    COG_MCP_JSON_STRING,
    COG_MCP_JSON_LIST,
    COG_MCP_JSON_OBJECT,
} cog_mcp_json_type;

// Checks that text is one JSON value in UTF-8 and gives it, the text itself with no spaces around it, which the calls
// below read in place; or gives none and returns why not.
const char *cog_mcp_json_read(cog_mcp_text text, cog_mcp_text *value);

cog_mcp_json_type cog_mcp_json_get_type(cog_mcp_text value);

// An object's field, or none where it has none of that name or is no object. A name of 64 bytes or more is not found.
cog_mcp_text cog_mcp_json_get_field(cog_mcp_text object, const char *name);

// Copies a string's characters, terminated, its escapes read, which never takes more than its value's size; false,
// with "" copied, where the value is no string, does not fit in size bytes or holds a NUL.
bool cog_mcp_json_copy_string(cog_mcp_text value, char *copy, size_t size);

// JSON being written: each call adds one value, after a comma where one is due, with its name inside an object and
// with NULL for it elsewhere.
typedef struct cog_mcp_json_writer {
    char *ptr; // from core_api->alloc, freed by whom it is for
    size_t size, capacity;
} cog_mcp_json_writer;

void cog_mcp_json_begin_object(cog_mcp_json_writer *writer, const char *name);
void cog_mcp_json_end_object(cog_mcp_json_writer *writer);
void cog_mcp_json_begin_list(cog_mcp_json_writer *writer, const char *name);
void cog_mcp_json_end_list(cog_mcp_json_writer *writer);
void cog_mcp_json_write_integer(cog_mcp_json_writer *writer, const char *name, int64_t value);
void cog_mcp_json_write_string(cog_mcp_json_writer *writer, const char *name, const char *value); // whatever its bytes
void cog_mcp_json_write_value(cog_mcp_json_writer *writer, const char *name, cog_mcp_text value); // JSON, as it is

// ---- The protocol (protocol.c)

// Answers a POST's message, writing the answer's body where it has one, and returns its HTTP status.
int cog_mcp_protocol_answer(const cog_mcp_request *request, cog_mcp_json_writer *answer);

// ---- The system's sockets, in its own directory: none blocks, raises a signal or passes to a child process

typedef intptr_t cog_mcp_socket;
constexpr cog_mcp_socket cog_mcp_no_socket = -1;

// Listens on 127.0.0.1's port; cog_mcp_no_socket, with why written, where it cannot.
cog_mcp_socket cog_mcp_socket_listen(uint16_t port, char *why, size_t why_size);

// The next connection that came, or cog_mcp_no_socket.
cog_mcp_socket cog_mcp_socket_accept(cog_mcp_socket listener);

// The bytes received or sent, 0 where there is nothing now or no room, and -1 once the other side is gone.
ptrdiff_t cog_mcp_socket_receive(cog_mcp_socket socket, char *bytes, size_t size);
ptrdiff_t cog_mcp_socket_send(cog_mcp_socket socket, const char *bytes, size_t size);

// Tells the other side that nothing more comes; it may still be sending.
void cog_mcp_socket_end_sending(cog_mcp_socket socket);
void cog_mcp_socket_close(cog_mcp_socket socket);

#endif // COG_MCP_H
