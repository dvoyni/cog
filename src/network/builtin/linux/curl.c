// libcurl's loading (curl.h): the OpenSSL build's name first, then the GnuTLS build's, which some systems alone have.

#include "network/builtin/linux/curl.h"
#include "network/builtin/network.h"

#include <dlfcn.h>
#include <stdio.h>

cog_curl_functions cog_curl;

const char *cog_curl_libraries[2] = {"libcurl.so.4", "libcurl-gnutls.so.4"};

// OpenSSL's, where libcurl is built on it, from 1.1.0 on, and its option to free nothing as the process exits.
typedef int openssl_init_fn(uint64_t options, const void *settings);
constexpr uint64_t openssl_init_no_atexit = 0x00080000;

// Loads name's functions into cog_curl and starts it, or writes why not.
static bool load_library(const char *name, char *why_not, size_t size) {
    void *library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, size, "%s", dlerror());
        return false;
    }
#define COG_CURL_LOAD(function)                                                                                        \
    cog_curl.function = (typeof(function) *)dlsym(library, #function);                                                 \
    if (!cog_curl.function) {                                                                                          \
        snprintf(why_not, size, "%s lacks %s", name, #function);                                                       \
        return false;                                                                                                  \
    }
    COG_CURL_FUNCTIONS(COG_CURL_LOAD)
#undef COG_CURL_LOAD
    // By itself OpenSSL frees what it keeps at the exit, maybe before the threads that send through it have ended.
    openssl_init_fn *init_openssl = (openssl_init_fn *)dlsym(library, "OPENSSL_init_crypto");
    if (init_openssl) init_openssl(openssl_init_no_atexit, nullptr);
    CURLcode code = cog_curl.curl_global_init(CURL_GLOBAL_DEFAULT);
    if (code != CURLE_OK) snprintf(why_not, size, "%s does not start: %s", name, cog_curl.curl_easy_strerror(code));
    return code == CURLE_OK;
}

bool cog_curl_load(void) {
    static uint32_t lock;
    static bool is_tried, is_loaded;
    cog_network_lock(&lock);
    if (!is_tried) {
        char why_not[2][256];
        is_loaded = load_library(cog_curl_libraries[0], why_not[0], sizeof why_not[0]) ||
                    load_library(cog_curl_libraries[1], why_not[1], sizeof why_not[1]);
        if (!is_loaded)
            core_api->log(COG_LOG_WARN, "network: nothing is sent, since libcurl could not be loaded: %s; %s",
                          why_not[0], why_not[1]);
        is_tried = true;
    }
    cog_network_unlock(&lock);
    return is_loaded;
}
