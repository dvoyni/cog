// WinHTTP's session, opened once, and what requests and WebSockets both ask of it (session.h).

#include "network/builtin/windows/session.h"

#include "network/builtin/network.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

HINTERNET cog_winhttp_session;
static INIT_ONCE opened = INIT_ONCE_STATIC_INIT;
static DWORD opening_error;

static bool open_session(void) {
    cog_winhttp_session = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    DWORD unpacked = WINHTTP_DECOMPRESSION_FLAG_ALL, redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    return cog_winhttp_session &&
           WinHttpSetOption(cog_winhttp_session, WINHTTP_OPTION_DECOMPRESSION, &unpacked, sizeof unpacked) &&
           WinHttpSetOption(cog_winhttp_session, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects) &&
           WinHttpSetTimeouts(cog_winhttp_session, 0, 0, 0, 0); // none: cog's own timers end what is late
}

static BOOL CALLBACK open_once(INIT_ONCE *, void *, void **) {
    if (!open_session()) opening_error = GetLastError();
    return TRUE;
}

DWORD cog_winhttp_open_session(void) {
    InitOnceExecuteOnce(&opened, open_once, nullptr, nullptr);
    return opening_error;
}

wchar_t *cog_winhttp_widen(const char *prefix, const char *text, size_t length) {
    size_t prefix_length = strlen(prefix);
    wchar_t *wide = core_api->alloc((prefix_length + length + 1) * sizeof *wide);
    for (size_t i = 0; i < prefix_length; i++) wide[i] = (wchar_t)prefix[i];
    for (size_t i = 0; i < length; i++) wide[prefix_length + i] = (unsigned char)text[i];
    wide[prefix_length + length] = 0;
    return wide;
}

static bool set_options(HINTERNET handle, bool is_https, float timeout) {
    DWORD disabled = WINHTTP_DISABLE_COOKIES;
    DWORD milliseconds = (DWORD)(timeout * 1000) + 1; // else 90 s
    return WinHttpSetOption(handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled) &&
           WinHttpSetOption(handle, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &milliseconds, sizeof milliseconds) &&
           // Says there is none to a server that asks for the client's certificate and can do without, else it fails.
           (!is_https ||
            WinHttpSetOption(handle, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0));
}

HINTERNET cog_winhttp_open_handle(const char *url, const char *method, float timeout, HINTERNET *out_connection,
                                  DWORD *out_error) {
    // The host, its port after the last colon, but for those inside an IPv6 address's brackets, and the path.
    bool is_https = cog_network_is_secure(url);
    const char *host = url + strlen(is_https ? "https://" : "http://");
    size_t server_length = strcspn(host, "/?#");
    const char *bracket = memchr(host, ']', server_length), *after = bracket ? bracket : host;
    const char *colon = memchr(after, ':', server_length - (size_t)(after - host));
    unsigned long port = colon ? strtoul(colon + 1, nullptr, 10) : INTERNET_DEFAULT_PORT;
    if (port > UINT16_MAX) {
        *out_error = ERROR_WINHTTP_INVALID_URL;
        return nullptr;
    }
    const char *path = host + server_length;
    wchar_t *wide_host = cog_winhttp_widen("", host, colon ? (size_t)(colon - host) : server_length);
    wchar_t *wide_path = cog_winhttp_widen(*path == '/' ? "" : "/", path, strcspn(path, "#"));
    wchar_t *wide_method = cog_winhttp_widen("", method, strlen(method));

    HINTERNET handle = nullptr;
    HINTERNET connection = WinHttpConnect(cog_winhttp_session, wide_host, (INTERNET_PORT)port, 0);
    if (connection)
        handle = WinHttpOpenRequest(connection, wide_method, wide_path, nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    WINHTTP_FLAG_ESCAPE_DISABLE | (is_https ? WINHTTP_FLAG_SECURE : 0));
    bool is_ready = handle && set_options(handle, is_https, timeout);
    *out_error = is_ready ? 0 : GetLastError();
    core_api->free(wide_host);
    core_api->free(wide_path);
    core_api->free(wide_method);
    *out_connection = connection;
    if (is_ready) return handle;
    if (handle) WinHttpCloseHandle(handle);
    if (connection) WinHttpCloseHandle(connection);
    return nullptr;
}

bool cog_winhttp_set_callback(HINTERNET handle, WINHTTP_STATUS_CALLBACK callback, void *payload) {
    DWORD_PTR context = (DWORD_PTR)payload;
    // The last is a WebSocket's, which the first may leave out.
    DWORD steps = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES |
                  WINHTTP_CALLBACK_FLAG_SECURE_FAILURE | WINHTTP_CALLBACK_STATUS_SHUTDOWN_COMPLETE;
    return WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) &&
           WinHttpSetStatusCallback(handle, callback, steps, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
}

void cog_winhttp_format_error(DWORD error, char *text, size_t size) {
    wchar_t wide[256];
    char narrow[3 * sizeof wide / sizeof *wide];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM |
                                      FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                                  GetModuleHandleW(L"winhttp.dll"), error, 0, wide, sizeof wide / sizeof *wide,
                                  nullptr);
    while (length && wide[length - 1] == L' ') length--;
    int narrow_length = length ? WideCharToMultiByte(CP_UTF8, 0, wide, (int)length, narrow, sizeof narrow, nullptr,
                                                     nullptr) : 0;
    snprintf(text, size, "%.*s (Windows' error %lu)", narrow_length, narrow, error);
}

DWORD cog_winhttp_get_certificate_error(DWORD flags) {
    static const struct { DWORD flag, error; } errors[] = {
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED, ERROR_WINHTTP_SECURE_CERT_REVOKED},
        {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, ERROR_WINHTTP_SECURE_INVALID_CA},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID, ERROR_WINHTTP_SECURE_CERT_CN_INVALID},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID, ERROR_WINHTTP_SECURE_CERT_DATE_INVALID},
        {WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE, ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE},
        {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT, ERROR_WINHTTP_SECURE_INVALID_CERT},
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++)
        if (flags & errors[i].flag) return errors[i].error;
    return 0;
}

void cog_winhttp_set_timer(PTP_TIMER timer, double at) {
    double left = at - core_api->get_time();
    // Below 0 it counts from now, in 100 ns.
    ULARGE_INTEGER due = {.QuadPart = (ULONGLONG)(-(left > 0 ? (LONGLONG)(left * 1e7) : 0) - 1)};
    FILETIME time = {due.LowPart, due.HighPart};
    SetThreadpoolTimer(timer, &time, 0, 0);
}
