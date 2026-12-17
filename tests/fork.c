// The forker: the process that forks the harness's children (fork.h).

#include "fork.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

// This process's end of the socket the forker hears requests on, each one message, or -1 with no forker.
static int forker = -1;
static pid_t forker_pid;

// The most a request holds: the child's name, then each variable of its environment, all terminated. It comes with
// the file the child writes its output to.
constexpr size_t max_request = 128 * 1024;

// What the forker answers once the child has ended: errno's value where it could not fork it, or waitpid's status.
struct answer {
    int error, status;
};

// waitpid, started over when interrupted; gives 0, or errno's value.
static int wait_for(pid_t pid, int *status) {
    while (waitpid(pid, status, 0) < 0)
        if (errno != EINTR) return errno;
    return 0;
}

// Takes a request and its output; gives its length, or 0 once the program has closed its end.
static size_t receive(int requests, char *request, int *output) {
    alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof *output)];
    struct iovec bytes = {request, max_request};
    struct msghdr message = {
        .msg_iov = &bytes, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
    ssize_t length;
    do length = recvmsg(requests, &message, 0);
    while (length < 0 && errno == EINTR);
    struct cmsghdr *header = length > 0 ? CMSG_FIRSTHDR(&message) : nullptr;
    if (!header) return 0;
    memcpy(output, CMSG_DATA(header), sizeof *output);
    return (size_t)length;
}

// Puts the request's environment and output in place of the forker's, for the child it was forked for.
static void take_request(char *request, size_t length, int output) {
    static char *variables[max_request / 2 + 1];
    size_t count = 0;
    for (char *at = request + strlen(request) + 1; at < request + length; at += strlen(at) + 1) variables[count++] = at;
    environ = variables;
    dup2(output, STDOUT_FILENO);
    dup2(output, STDERR_FILENO);
    close(output);
}

// The forker's whole life: forks a child for each request, one at a time, until the program closes its end.
[[noreturn]] static void answer_requests(int requests, int (*run_child)(const char *name)) {
    static char request[max_request];
    int output;
    for (size_t length; (length = receive(requests, request, &output)) > 0;) {
        struct answer answer = {};
        pid_t pid = fork();
        if (pid == 0) {
            close(requests);
            take_request(request, length, output);
            exit(run_child(request));
        }
        close(output);
        answer.error = pid < 0 ? errno : wait_for(pid, &answer.status);
        if (send(requests, &answer, sizeof answer, MSG_NOSIGNAL) < 0) break;
    }
    _Exit(0);
}

bool test_fork_start(int (*run_child)(const char *name)) {
    if (!getenv("COG_TEST_FORK")) return true;
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends) != 0) return false;
    forker_pid = fork();
    if (forker_pid < 0) return false;
    if (forker_pid == 0) {
        close(ends[0]);
        answer_requests(ends[1], run_child);
    }
    close(ends[1]);
    forker = ends[0];
    return true;
}

bool test_fork_started(void) {
    return forker >= 0;
}

// Appends text and its terminator to a request of *length bytes; false if it does not fit.
static bool append(char *request, size_t *length, const char *text) {
    size_t size = strlen(text) + 1;
    if (size > max_request - *length) return false;
    memcpy(request + *length, text, size);
    *length += size;
    return true;
}

int test_fork_child(const char *name, int output) {
    static char request[max_request];
    size_t length = 0;
    if (!append(request, &length, name)) return E2BIG;
    for (char **variable = environ; *variable; variable++)
        if (!append(request, &length, *variable)) return E2BIG;
    alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof output)] = {};
    struct iovec bytes = {request, length};
    struct msghdr message = {
        .msg_iov = &bytes, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_len = CMSG_LEN(sizeof output);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    memcpy(CMSG_DATA(header), &output, sizeof output);
    return sendmsg(forker, &message, MSG_NOSIGNAL) < 0 ? errno : 0;
}

int test_fork_wait(int *status) {
    struct answer answer;
    ssize_t length;
    do length = recv(forker, &answer, sizeof answer, 0);
    while (length < 0 && errno == EINTR);
    if (length < 0) return errno;
    if (length == 0) return ECHILD;
    *status = answer.status;
    return answer.error;
}

void test_fork_stop(void) {
    if (forker < 0) return;
    close(forker);
    forker = -1;
    int status;
    wait_for(forker_pid, &status);
}
