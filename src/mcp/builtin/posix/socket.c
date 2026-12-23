// The sockets of Linux, Android, macOS and iOS (mcp.h).

#define _DEFAULT_SOURCE // under -std=c23

#include "mcp/builtin/mcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__APPLE__)
constexpr int send_flags = 0; // SO_NOSIGPIPE, on each socket, in its place
#else
constexpr int send_flags = MSG_NOSIGNAL;
#endif

static bool set_option(int fd, int option) {
    return setsockopt(fd, SOL_SOCKET, option, &(int){1}, sizeof(int)) == 0;
}

// Has a socket never block, stay out of the processes this one starts and, on Apple's systems, raise no signal.
static bool set_up_socket(int fd) {
#if defined(__APPLE__)
    if (!set_option(fd, SO_NOSIGPIPE)) return false;
#endif
    return fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

cog_mcp_socket cog_mcp_socket_listen(uint16_t port, char *why, size_t why_size) {
    struct sockaddr_in address = {
        .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    // SO_REUSEADDR lets a game started again have the port its last run's connections still hold; no two listen on it.
    if (fd >= 0 && set_up_socket(fd) && set_option(fd, SO_REUSEADDR) &&
        bind(fd, (const struct sockaddr *)&address, sizeof address) == 0 && listen(fd, SOMAXCONN) == 0)
        return fd;
    snprintf(why, why_size, "%s", strerror(errno));
    if (fd >= 0) close(fd);
    return cog_mcp_no_socket;
}

cog_mcp_socket cog_mcp_socket_accept(cog_mcp_socket listener) {
    int fd = accept((int)listener, nullptr, nullptr);
    if (fd < 0) return cog_mcp_no_socket;
    if (set_up_socket(fd)) return fd;
    close(fd);
    return cog_mcp_no_socket;
}

// A call's failure: 0 where it would only have blocked, else -1.
static ptrdiff_t read_failure(void) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
}

ptrdiff_t cog_mcp_socket_receive(cog_mcp_socket socket, char *bytes, size_t size) {
    ssize_t received = recv((int)socket, bytes, size, 0);
    return received > 0 ? received : received == 0 ? -1 : read_failure();
}

ptrdiff_t cog_mcp_socket_send(cog_mcp_socket socket, const char *bytes, size_t size) {
    ssize_t sent = send((int)socket, bytes, size, send_flags);
    return sent >= 0 ? sent : read_failure();
}

void cog_mcp_socket_end_sending(cog_mcp_socket socket) {
    shutdown((int)socket, SHUT_WR);
}

void cog_mcp_socket_close(cog_mcp_socket socket) {
    close((int)socket);
}
