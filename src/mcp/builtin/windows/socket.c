// Windows' sockets, Winsock's (mcp.h).

#include "mcp/builtin/mcp.h"

#include <winsock2.h>

#include <limits.h>
#include <stdio.h>

static_assert((cog_mcp_socket)INVALID_SOCKET == cog_mcp_no_socket);

// Has a socket never block, and stay out of the processes this one starts.
static bool set_up_socket(SOCKET socket) {
    return ioctlsocket(socket, FIONBIO, &(u_long){1}) == 0 &&
           SetHandleInformation((HANDLE)socket, HANDLE_FLAG_INHERIT, 0);
}

// Listens on the port of 127.0.0.1, or gives Windows' error.
static int start_listening(SOCKET socket, uint16_t port) {
    struct sockaddr_in address = {
        .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (!set_up_socket(socket)) return (int)GetLastError();
    // With SO_REUSEADDR here two programs would share the port.
    bool is_listening = setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&(BOOL){TRUE},
                                   sizeof(BOOL)) == 0 &&
                        bind(socket, (const struct sockaddr *)&address, sizeof address) == 0 &&
                        listen(socket, SOMAXCONN) == 0;
    return is_listening ? 0 : WSAGetLastError();
}

cog_mcp_socket cog_mcp_socket_listen(uint16_t port, char *why, size_t why_size) {
    static bool is_started;
    WSADATA data;
    int error = is_started ? 0 : WSAStartup(MAKEWORD(2, 2), &data);
    if (!error) {
        is_started = true;
        SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
        error = listener == INVALID_SOCKET ? WSAGetLastError() : start_listening(listener, port);
        if (!error) return (cog_mcp_socket)listener;
        if (listener != INVALID_SOCKET) closesocket(listener);
    }
    // Another program's port, one taken exclusively among them.
    bool is_taken = error == WSAEADDRINUSE || error == WSAEACCES;
    snprintf(why, why_size, "%s (Windows' error %d)", is_taken ? "Address already in use" : "Winsock failed", error);
    return cog_mcp_no_socket;
}

cog_mcp_socket cog_mcp_socket_accept(cog_mcp_socket listener) {
    SOCKET accepted = accept((SOCKET)listener, nullptr, nullptr);
    if (accepted == INVALID_SOCKET) return cog_mcp_no_socket;
    if (set_up_socket(accepted)) return (cog_mcp_socket)accepted;
    closesocket(accepted);
    return cog_mcp_no_socket;
}

// A call's failure: 0 where it would only have blocked, else -1.
static ptrdiff_t read_failure(void) {
    return WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
}

static int clamp_size(size_t size) {
    return size < INT_MAX ? (int)size : INT_MAX;
}

ptrdiff_t cog_mcp_socket_receive(cog_mcp_socket socket, char *bytes, size_t size) {
    int received = recv((SOCKET)socket, bytes, clamp_size(size), 0);
    return received > 0 ? received : received == 0 ? -1 : read_failure();
}

ptrdiff_t cog_mcp_socket_send(cog_mcp_socket socket, const char *bytes, size_t size) {
    int sent = send((SOCKET)socket, bytes, clamp_size(size), 0);
    return sent >= 0 ? sent : read_failure();
}

void cog_mcp_socket_end_sending(cog_mcp_socket socket) {
    shutdown((SOCKET)socket, SD_SEND);
}

void cog_mcp_socket_close(cog_mcp_socket socket) {
    closesocket((SOCKET)socket);
}
