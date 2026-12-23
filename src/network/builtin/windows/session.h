// WinHTTP's session, which requests and WebSockets share (architecture.md, Each system's client): its opening, a handle
// to a url's server, and what WinHTTP says of an error, apart from what uses them (request.c and websocket.c).

#ifndef COG_NETWORK_WINDOWS_SESSION_H
#define COG_NETWORK_WINDOWS_SESSION_H

#include <stddef.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

// Asynchronous, following the system's and the user's proxy, no redirect, and with no time limit of its own. NULL until
// cog_winhttp_open_session has opened it.
extern HINTERNET cog_winhttp_session;

// Opens the session where nothing has yet, and gives 0, or Windows' error for why there is none. Off the game's thread,
// since it loads what WinHTTP needs.
DWORD cog_winhttp_open_session(void);

// A handle to ask url, http:// or https://, with method, whose headers are to come within timeout seconds, and the
// connection it goes by, which is to be closed after it. NULL with why in *out_error. It calls nothing back yet.
HINTERNET cog_winhttp_open_handle(const char *url, const char *method, float timeout, HINTERNET *out_connection,
                                  DWORD *out_error);

// Has handle tell callback, with payload, of each step and of its closing: set last, since from then on closing it
// calls back once more. False where it cannot, which GetLastError tells.
bool cog_winhttp_set_callback(HINTERNET handle, WINHTTP_STATUS_CALLBACK callback, void *payload);

// The first length bytes of text, ASCII's alone as a checked desc and a resolved url are, after prefix: from
// core_api->alloc.
wchar_t *cog_winhttp_widen(const char *prefix, const char *text, size_t length);

// Writes what Windows says of error, in the user's language, and its number, into text.
void cog_winhttp_format_error(DWORD error, char *text, size_t size);

// WinHTTP's error for what WINHTTP_CALLBACK_STATUS_SECURE_FAILURE's flags find wrong with a certificate, which says
// more than that something is, or 0.
DWORD cog_winhttp_get_certificate_error(DWORD flags);

// Has timer fire once, at at on core_api->get_time, or now where that has passed.
void cog_winhttp_set_timer(PTP_TIMER timer, double at);

#endif // COG_NETWORK_WINDOWS_SESSION_H
