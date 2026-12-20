// Windows' answers to platform info and the device calls (api.md, Platform info, Device; architecture.md, Platform
// info and device, Window events and lifecycle; platform.h): the version from RtlGetVersion, which tells the truth to
// a program without a manifest where GetVersionExW does not, the device and the CPU from the registry, the cores across
// processor groups, the RAM from GlobalMemoryStatusEx and the language from the user's preferred UI languages. URLs
// open through ShellExecuteW with COM initialised, keep-awake is the main thread's execution state, and low memory is
// a LowMemoryResourceNotification polled as each frame begins. A PC does not vibrate.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#include <objbase.h>
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>

// UTF-16 text as UTF-8 into to, or "" where it does not fit.
static void copy_as_utf8(const wchar_t *text, char *to, size_t size) {
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, to, (int)size, nullptr, nullptr)) to[0] = '\0';
}

// A string value of HKEY_LOCAL_MACHINE's key as UTF-8 into to, the spaces at either end dropped, as Intel pads its
// CPUs' names; "" where it cannot be read or does not fit.
static void read_registry_string(const wchar_t *key, const wchar_t *name, char *to, size_t size) {
    wchar_t value[256];
    DWORD bytes = sizeof value;
    to[0] = '\0';
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS) return;
    copy_as_utf8(value, to, size);
    size_t start = strspn(to, " "), length = strlen(to);
    while (length > start && to[length - 1] == ' ') length--;
    memmove(to, to + start, length - start);
    to[length - start] = '\0';
}

// RtlGetVersion's major, minor and build, as "10.0.26100", or "" where ntdll lacks it.
static void read_version(char *to, size_t size) {
    typedef LONG(WINAPI * get_version_fn)(RTL_OSVERSIONINFOW *);
    get_version_fn get_version =
        (get_version_fn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    RTL_OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof version};
    if (!get_version || get_version(&version) != 0) {
        to[0] = '\0';
        return;
    }
    snprintf(to, size, "%lu.%lu.%lu", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
}

// The first of the user's preferred UI languages, such as "en-US", into to, or "" where there is none.
static void read_language(char *to, size_t size) {
    to[0] = '\0';
    ULONG count = 0, length = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) || !length) return;
    wchar_t *languages = core_api->alloc(length * sizeof *languages);
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, languages, &length) && count)
        copy_as_utf8(languages, to, size);
    core_api->free(languages);
}

void cog_system_read_info(cog_system_info *info) {
    snprintf(info->os_name, sizeof info->os_name, "Windows");
    read_version(info->os_version, sizeof info->os_version);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer", info->device_vendor,
                         sizeof info->device_vendor);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName", info->device_name,
                         sizeof info->device_name);
    read_registry_string(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", info->cpu_name,
                         sizeof info->cpu_name);
    info->cpu_cores = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    MEMORYSTATUSEX memory = {.dwLength = sizeof memory};
    if (GlobalMemoryStatusEx(&memory)) info->ram_total = memory.ullTotalPhys;
    read_language(info->locale, sizeof info->locale);
}

uint64_t cog_system_ram_available(void) {
    MEMORYSTATUSEX memory = {.dwLength = sizeof memory};
    return GlobalMemoryStatusEx(&memory) ? memory.ullAvailPhys : 0;
}

static bool open_with_shell_execute(const wchar_t *url) {
    return (INT_PTR)ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL) > 32;
}

bool (*cog_windows_launch_url)(const wchar_t *url) = open_with_shell_execute;

// COM initialised first, as ShellExecuteW's documentation asks, since what the URL's scheme is registered to may be
// a COM shell extension, and undone after: where the game initialised it otherwise, its apartment stays as it was.
void cog_system_open_url(const char *url) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, nullptr, 0);
    if (!length) {
        cog_fail_later("%s: not UTF-8", url);
        return;
    }
    wchar_t *wide = core_api->alloc((size_t)length * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, url, -1, wide, length);
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!cog_windows_launch_url(wide)) cog_fail_later("%s: the system browser does not open it", url);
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
