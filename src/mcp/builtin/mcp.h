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
    char *instructions;  // NULL for none
} cog_mcp_registration;

extern cog_mcp_registration cog_mcp_registered;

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
    cog_bytes body;          // once whole
    size_t size;             // once whole, the bytes it took
} cog_mcp_request;

// Reads the request the size bytes at bytes begin with, as far as it has come.
cog_mcp_request cog_mcp_request_read(const char *bytes, size_t size);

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
