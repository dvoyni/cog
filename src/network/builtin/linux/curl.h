// libcurl, loaded at run time, as the first request or WebSocket needs it, so a game links no libcurl (architecture.md,
// Each system's client): its loading and the table of its functions, apart from what uses it (request.c and
// websocket.c).

#ifndef COG_NETWORK_LINUX_CURL_H
#define COG_NETWORK_LINUX_CURL_H

#include <stddef.h>

// libcurl's types, constants and functions cog calls, as curl's headers 8.5 declare them, which cog does not vendor.
// Its soname has kept them since 2006. The oldest libcurl a game meets is 7.64.0, that of Steam's soldier runtime: a
// function or an option newer than that may be missing.
typedef struct CURL CURL;
typedef struct CURLM CURLM;
typedef int CURLcode;  // CURLE_OK, or why not
typedef int CURLMcode; // CURLM_OK, or why not

struct curl_slist;

enum { CURLE_OK = 0, CURLE_FAILED_INIT = 2, CURLE_AGAIN = 81, CURLM_OK = 0 };

enum { CURL_GLOBAL_DEFAULT = 3 };

enum { CURL_ERROR_SIZE = 256 };

enum { CURL_HTTP_VERSION_1_1 = 2 };

enum { CURLPROTO_HTTP = 1 << 0, CURLPROTO_HTTPS = 1 << 1 };

enum { CURL_REDIR_POST_301 = 1 << 0, CURL_REDIR_POST_302 = 1 << 1 };

// Each option by its number in libcurl, from the start of its type's: a long's, a pointer's, a function's or a
// curl_off_t's, as which curl_easy_setopt takes it.
typedef enum CURLoption {
    CURLOPT_NOBODY = 44,
    CURLOPT_POST = 47,
    CURLOPT_FOLLOWLOCATION = 52,
    CURLOPT_HTTPPROXYTUNNEL = 61,
    CURLOPT_MAXREDIRS = 68,
    CURLOPT_HTTP_VERSION = 84,
    CURLOPT_NOSIGNAL = 99,
    CURLOPT_CONNECT_ONLY = 141,
    CURLOPT_TIMEOUT_MS = 155,
    CURLOPT_CONNECTTIMEOUT_MS = 156,
    CURLOPT_POSTREDIR = 161,
    CURLOPT_REDIR_PROTOCOLS = 182,
    CURLOPT_QUICK_EXIT = 322, // since 7.87.0
    CURLOPT_WRITEDATA = 10001,
    CURLOPT_URL = 10002,
    CURLOPT_ERRORBUFFER = 10010,
    CURLOPT_POSTFIELDS = 10015,
    CURLOPT_HTTPHEADER = 10023,
    CURLOPT_HEADERDATA = 10029,
    CURLOPT_CUSTOMREQUEST = 10036,
    CURLOPT_ACCEPT_ENCODING = 10102,
    CURLOPT_PRIVATE = 10103,
    CURLOPT_WRITEFUNCTION = 20011,
    CURLOPT_HEADERFUNCTION = 20079,
    CURLOPT_POSTFIELDSIZE_LARGE = 30120,
} CURLoption;

typedef enum CURLINFO {
    CURLINFO_EFFECTIVE_URL = 0x100000 + 1,
    CURLINFO_PRIVATE = 0x100000 + 21,
    CURLINFO_RESPONSE_CODE = 0x200000 + 2,
    CURLINFO_ACTIVESOCKET = 0x500000 + 44,
} CURLINFO;

typedef struct CURLMsg {
    enum { CURLMSG_DONE = 1 } msg;
    CURL *easy_handle;
    union {
        void *whatever;
        CURLcode result;
    } data;
} CURLMsg;

enum { CURL_WAIT_POLLIN = 1 };

struct curl_waitfd {
    int fd;
    short events, revents;
};

CURLcode curl_global_init(long flags);
CURL *curl_easy_init(void);
CURLcode curl_easy_setopt(CURL *easy, CURLoption option, ...);
CURLcode curl_easy_getinfo(CURL *easy, CURLINFO info, ...);
CURLcode curl_easy_send(CURL *easy, const void *bytes, size_t size, size_t *sent);
CURLcode curl_easy_recv(CURL *easy, void *bytes, size_t size, size_t *received);
const char *curl_easy_strerror(CURLcode code);
void curl_easy_cleanup(CURL *easy);
struct curl_slist *curl_slist_append(struct curl_slist *list, const char *text);
void curl_slist_free_all(struct curl_slist *list);
CURLM *curl_multi_init(void);
CURLMcode curl_multi_cleanup(CURLM *multi);
CURLMcode curl_multi_add_handle(CURLM *multi, CURL *easy);
CURLMcode curl_multi_remove_handle(CURLM *multi, CURL *easy);
CURLMcode curl_multi_perform(CURLM *multi, int *running);
CURLMsg *curl_multi_info_read(CURLM *multi, int *left);
CURLMcode curl_multi_wait(CURLM *multi, struct curl_waitfd *others, unsigned other_count, int milliseconds, int *ready);
const char *curl_multi_strerror(CURLMcode code);

#define COG_CURL_FUNCTIONS(X)                                                                                          \
    X(curl_global_init)                                                                                                \
    X(curl_easy_init)                                                                                                  \
    X(curl_easy_setopt)                                                                                                \
    X(curl_easy_getinfo)                                                                                               \
    X(curl_easy_send)                                                                                                  \
    X(curl_easy_recv)                                                                                                  \
    X(curl_easy_strerror)                                                                                              \
    X(curl_easy_cleanup)                                                                                               \
    X(curl_slist_append)                                                                                               \
    X(curl_slist_free_all)                                                                                             \
    X(curl_multi_init)                                                                                                 \
    X(curl_multi_cleanup)                                                                                              \
    X(curl_multi_add_handle)                                                                                           \
    X(curl_multi_remove_handle)                                                                                        \
    X(curl_multi_perform)                                                                                              \
    X(curl_multi_info_read)                                                                                            \
    X(curl_multi_wait)                                                                                                 \
    X(curl_multi_strerror)

// The functions of the libcurl loaded: cog calls these, never the names above, which would link it.
typedef struct cog_curl_functions {
#define COG_CURL_FIELD(name) typeof(name) *name;
    COG_CURL_FUNCTIONS(COG_CURL_FIELD)
#undef COG_CURL_FIELD
} cog_curl_functions;

extern cog_curl_functions cog_curl;

// The names libcurl is looked for by, in order: tests put others in their place before the first load.
extern const char *cog_curl_libraries[2];

// Loads libcurl at the first call, which takes a while, so never on a thread of the game's. False where there is none
// to load: that call says why, in one line, and the later ones nothing. From any thread.
bool cog_curl_load(void);

#endif // COG_NETWORK_LINUX_CURL_H
