// The console's events that ask a headless game to close on Windows (architecture.md, Headless platform; headless.h).
// The system calls the handler on a thread of its own.

#include "platform/headless/headless.h"

#include <windows.h>

static bool hearing; // an atomic: whether the events close the game

static BOOL WINAPI handle_console_event(DWORD event) {
    if (!__atomic_load_n(&hearing, __ATOMIC_ACQUIRE)) return FALSE;
    switch (event) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
        cog_platform_headless_ask_to_close();
        return TRUE;
    case CTRL_CLOSE_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        cog_platform_headless_ask_to_close();
        // The process ends as this returns, so it never does: main's return ends the process, its saves finished, or
        // the system does once it has waited its time.
        Sleep(INFINITE);
        return TRUE;
    default: // a logoff, which a service hears for any user's, and nothing else hears
        return FALSE;
    }
}

void cog_platform_headless_start_hearing_close(void) {
    __atomic_store_n(&hearing, true, __ATOMIC_RELEASE);
    SetConsoleCtrlHandler(handle_console_event, TRUE);
}

void cog_platform_headless_stop_hearing_close(void) {
    // The handler stays: the system may hold the console's lock while one runs, so taking it away as it sleeps on a
    // close would wait for it for good.
    __atomic_store_n(&hearing, false, __ATOMIC_RELEASE);
}
