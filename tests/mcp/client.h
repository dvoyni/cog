// The tests' own client of MCP's server (architecture.md, Testing): connections to 127.0.0.1 that never block, since
// the game they call runs in the same process and answers only as the test steps it.

#pragma once

#include "cog.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
typedef SOCKET client_socket;
typedef int client_address_size;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int client_socket;
typedef socklen_t client_address_size;
#endif

static inline struct sockaddr_in make_address(uint16_t port) {
    return (struct sockaddr_in){
        .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
}

// Waits until what either end has sent is there for the other to receive, so that a request reaches the update it was
// sent before. A send may return first, as it does on Apple's systems, which deliver what is sent to 127.0.0.1 on a
// thread of their own, in order: so a datagram sent after it, to a socket's own address, comes last.
static inline void wait_for_delivery(void) {
    static bool is_open;
    static client_socket self;
    if (!is_open) {
        struct sockaddr_in address = make_address(0);
        client_address_size size = sizeof address;
        self = socket(AF_INET, SOCK_DGRAM, 0);
        is_open = bind(self, (const struct sockaddr *)&address, sizeof address) == 0 &&
                  getsockname(self, (struct sockaddr *)&address, &size) == 0 &&
                  connect(self, (const struct sockaddr *)&address, sizeof address) == 0;
        CHECK(is_open);
    }
    char byte = 0;
    CHECK(send(self, &byte, 1, 0) == 1 && recv(self, &byte, 1, 0) == 1);
}

// Closes a socket, whose other end then knows it, so that an agent's leaving reaches the update it left before.
static inline void close_socket(client_socket socket) {
#if defined(_WIN32)
    closesocket(socket);
#else
    close(socket);
#endif
    wait_for_delivery();
}

// Listens on a free port of the system's choice, which *port gets.
static inline client_socket listen_on_free_port(uint16_t *port) {
#if defined(_WIN32)
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    struct sockaddr_in address = make_address(0);
    client_address_size size = sizeof address;
    client_socket listener = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(listener, (const struct sockaddr *)&address, sizeof address) != 0 || listen(listener, 1) != 0 ||
        getsockname(listener, (struct sockaddr *)&address, &size) != 0) {
        printf("the system gives no free port\n");
        exit(1);
    }
    *port = ntohs(address.sin_port);
    return listener;
}

static inline uint16_t find_free_port(void) {
    uint16_t port;
    close_socket(listen_on_free_port(&port));
    return port;
}

typedef struct client {
    client_socket socket;
    char received[32768];  // an answer of 100 elements fits; terminated
    size_t received_size;
    char body[32768];      // the last answer's, terminated
    bool is_ended;         // the server closed it
} client;

// Connects, which the system does by itself once the server listens; false where it does not.
static inline bool open_client(client *agent, uint16_t port) {
    struct sockaddr_in address = make_address(port);
    *agent = (client){.socket = socket(AF_INET, SOCK_STREAM, 0)};
    if (connect(agent->socket, (const struct sockaddr *)&address, sizeof address) != 0) {
        close_socket(agent->socket);
        return false;
    }
#if defined(_WIN32)
    ioctlsocket(agent->socket, FIONBIO, &(u_long){1});
#else
    fcntl(agent->socket, F_SETFL, O_NONBLOCK);
#if defined(SO_NOSIGPIPE) // Apple's
    setsockopt(agent->socket, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
#endif
#endif
    // Else the second part of a request sent in two waits for the first's acknowledgement, some 40 ms.
    setsockopt(agent->socket, IPPROTO_TCP, TCP_NODELAY, (const char *)&(int){1}, sizeof(int));
    wait_for_delivery();
    return true;
}

// Sends what the server has room for, and gives how much; nothing once it is gone.
static inline size_t send_some(client *agent, const char *bytes, size_t size) {
#if defined(MSG_NOSIGNAL)
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif
    ptrdiff_t sent = send(agent->socket, bytes, (int)size, flags);
    wait_for_delivery();
    return sent > 0 ? (size_t)sent : 0;
}

// Takes what the server has sent.
static inline void receive_some(client *agent) {
    wait_for_delivery();
    size_t room = sizeof agent->received - 1 - agent->received_size;
    ptrdiff_t size = recv(agent->socket, agent->received + agent->received_size, (int)room, 0);
    if (size > 0) agent->received_size += (size_t)size;
    agent->is_ended |= size == 0;
}

// The status of the answer received, 0 where it has not all come, taking it off what was received and keeping its body;
// -1 where the body is not said to be JSON.
static inline int take_answer(client *agent) {
    char *end = strstr(agent->received, "\r\n\r\n");
    int status;
    if (!end || sscanf(agent->received, "HTTP/1.1 %d ", &status) != 1) return 0;
    *end = 0; // what follows is found in the head alone
    const char *length = strstr(agent->received, "\r\nContent-Length: ");
    size_t body_size = length ? strtoul(length + sizeof "\r\nContent-Length: " - 1, nullptr, 10) : 0;
    bool is_json = strstr(agent->received, "\r\nContent-Type: application/json") != nullptr;
    *end = '\r';
    end += 4;
    size_t head_size = (size_t)(end - agent->received);
    if (agent->received_size < head_size + body_size) return 0;
    memcpy(agent->body, end, body_size);
    agent->body[body_size] = 0;
    agent->received_size -= head_size + body_size;
    memmove(agent->received, end + body_size, agent->received_size + 1);
    return is_json == (body_size > 0) ? status : -1;
}

// Steps the game until the answer has come, and gives its status, or -1 where the connection ends without one.
static inline int wait_for_answer(client *agent) {
    for (;;) {
        receive_some(agent);
        int status = take_answer(agent);
        if (status) return status;
        if (agent->is_ended || !platform_api->test_step()) return -1;
    }
}

// Sends a request, stepping the game as it takes it, and gives its answer's status.
static inline int ask(client *agent, const char *bytes, size_t size) {
    while (size) {
        size_t sent = send_some(agent, bytes, size);
        bytes += sent;
        size -= sent;
        receive_some(agent);
        if (agent->received_size) break; // answered before all of it was sent
        if (size && !platform_api->test_step()) return -1;
    }
    return wait_for_answer(agent);
}

// Sends a POST whole, which it must have room for, without waiting for its answer.
static inline void send_post(client *agent, const char *headers, const char *body, size_t body_size) {
    char request[4096];
    int head_size =
        snprintf(request, sizeof request, "POST /mcp HTTP/1.1\r\n%sContent-Length: %zu\r\n\r\n", headers, body_size);
    memcpy(request + head_size, body, body_size);
    CHECK_EQ_UINT((size_t)head_size + body_size, send_some(agent, request, (size_t)head_size + body_size));
}

// Sends a POST and gives its answer's status.
static inline int post(client *agent, const char *headers, const char *body, size_t body_size) {
    send_post(agent, headers, body, body_size);
    return wait_for_answer(agent);
}
