// What macOS and iOS bundles share (architecture.md, Shipping): the Info.plist writer, and Apple's tools run on a
// Mac, codesign among them.

#include "cogtool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <errno.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;
#endif

// ---- Info.plist

// Appends the formatted text to p.
[[gnu::format(printf, 2, 3)]] static void put(plist *p, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int length = vsnprintf(nullptr, 0, format, args);
    va_end(args);
    while (p->length + (size_t)length + 1 > p->capacity) {
        p->capacity = p->capacity ? p->capacity * 2 : 1024;
        p->text = reallocate(p->text, p->capacity);
    }
    va_start(args, format);
    vsnprintf(p->text + p->length, (size_t)length + 1, format, args);
    va_end(args);
    p->length += (size_t)length;
}

// Appends text with XML's &, < and > escaped.
static void put_escaped(plist *p, const char *text) {
    for (const char *at = text; *at; at++) {
        if (*at == '&') put(p, "&amp;");
        else if (*at == '<') put(p, "&lt;");
        else if (*at == '>') put(p, "&gt;");
        else put(p, "%c", *at);
    }
}

// Indents the next line to p's depth, then writes the key, if any.
static void put_key(plist *p, const char *key) {
    put(p, "%*s", 4 * p->depth, "");
    if (!key) return;
    put(p, "<key>");
    put_escaped(p, key);
    put(p, "</key>");
}

plist plist_begin(void) {
    plist p = {};
    put(&p, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\">\n"
            "<dict>\n");
    p.depth = 1;
    return p;
}

void plist_string(plist *p, const char *key, const char *value) {
    put_key(p, key);
    put(p, "<string>");
    put_escaped(p, value);
    put(p, "</string>\n");
}

void plist_bool(plist *p, const char *key, bool value) {
    put_key(p, key);
    put(p, value ? "<true/>\n" : "<false/>\n");
}

void plist_open(plist *p, const char *key, const char *kind) {
    put_key(p, key);
    put(p, "<%s>\n", kind);
    p->depth++;
}

void plist_close(plist *p, const char *kind) {
    p->depth--;
    put(p, "%*s</%s>\n", 4 * p->depth, "", kind);
}

void plist_write(plist *p, const char *path) {
    put(p, "</dict>\n</plist>\n");
    write_whole(path, p->text, p->length);
    free(p->text);
    *p = (plist){};
}

// ---- Apple's tools

#if defined(__APPLE__)
void apple_run(const char *const *argv) {
    pid_t pid;
    int error = posix_spawn(&pid, argv[0], nullptr, nullptr, (char *const *)argv, environ);
    if (error) fail("%s: cannot run it: %s", argv[0], strerror(error));
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) fail("%s: cannot wait for it: %s", argv[0], strerror(errno));
    if (!WIFEXITED(status)) fail("%s ended by signal %d", argv[0], WTERMSIG(status));
    if (WEXITSTATUS(status) != 0) {
        // The command, as a line of what failed.
        char line[2048] = "";
        for (const char *const *arg = argv; *arg && strlen(line) + strlen(*arg) + 2 < sizeof line; arg++) {
            if (arg != argv) strcat(line, " ");
            strcat(line, *arg);
        }
        fail("%s: exited with %d", line, WEXITSTATUS(status));
    }
}

void apple_sign(const char *path, const char *identity) {
    if (!identity) {
        apple_run((const char *const[]){"/usr/bin/codesign", "--force", "--sign", "-", path, nullptr});
        return;
    }
    apple_run((const char *const[]){"/usr/bin/codesign", "--force", "--options", "runtime", "--timestamp", "--sign",
                                    identity, path, nullptr});
}
#endif
