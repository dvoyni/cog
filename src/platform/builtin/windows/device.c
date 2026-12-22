// Windows' answers to the device calls (api.md, Device and browser; architecture.md, Platform info and device, Window
// events and lifecycle; platform.h). URLs open through ShellExecuteW with COM initialised, keep-awake is the main
// thread's execution state, and low memory is a LowMemoryResourceNotification polled as each frame begins. A PC does
// not vibrate.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <objbase.h>
#include <windows.h>
#include <shellapi.h>

static bool open_with_shell_execute(const wchar_t *url) {
    return (INT_PTR)ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL) > 32;
}

bool (*cog_windows_launch_url)(const wchar_t *url) = open_with_shell_execute;

// COM initialised first, as ShellExecuteW's documentation asks, since what the URL's scheme is registered to may be
// a COM shell extension, and undone after: where the game initialised it otherwise, its apartment stays as it was.
void cog_system_open_url(const char *url) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, nullptr, 0);
    if (!length) {
        core_api->fail_later("%s: not UTF-8", url);
        return;
    }
    wchar_t *wide = core_api->alloc((size_t)length * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, url, -1, wide, length);
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!cog_windows_launch_url(wide)) core_api->fail_later("%s: the system browser does not open it", url);
    if (SUCCEEDED(com)) CoUninitialize();
    core_api->free(wide);
}

// Whether the main thread requires the display, which keeps it on and the screensaver off, window or not.
static bool display_required;

void cog_system_keep_awake(bool awake) {
    if (awake == display_required) return;
    display_required = awake;
    if (!SetThreadExecutionState(ES_CONTINUOUS | (awake ? ES_DISPLAY_REQUIRED : 0)))
        core_api->log(COG_LOG_WARN, "keep-awake: SetThreadExecutionState failed, so the screen may sleep");
}

void cog_system_vibrate(float, float) {}

void *cog_windows_low_memory_notification;

// Whether the notification was made or found in place, and whether memory was low at the last poll.
static bool notification_asked, memory_low;

void cog_system_poll_low_memory(void) {
    if (!notification_asked) {
        notification_asked = true;
        if (!cog_windows_low_memory_notification)
            cog_windows_low_memory_notification = CreateMemoryResourceNotification(LowMemoryResourceNotification);
        if (!cog_windows_low_memory_notification)
            core_api->log(COG_LOG_WARN, "low memory: Windows gives no LowMemoryResourceNotification, so none is warned of");
    }
    if (!cog_windows_low_memory_notification) return;
    bool low = WaitForSingleObject(cog_windows_low_memory_notification, 0) == WAIT_OBJECT_0;
    if (low && !memory_low) cog_loop_low_memory();
    memory_low = low;
}
