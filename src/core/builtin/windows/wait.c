// Parking threads on an address on Windows: WaitOnAddress (core.h).

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <windows.h>

// WaitOnAddress and its wakes live in the API set api-ms-win-core-synch-l1-2-0, of Windows 8 and later. MinGW
// toolchains differ on its import library, Zig's naming it after the API set and MinGW gcc's `synchronization`,
// so the functions are looked up once at run time, and what links cog needs neither.
typedef BOOL(WINAPI *wait_fn)(volatile void *address, void *compare, SIZE_T size, DWORD milliseconds);
typedef void(WINAPI *wake_fn)(void *address);

static struct {
    wait_fn wait;
    wake_fn wake_one, wake_all;
} synch;

static INIT_ONCE looked_up = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK look_up(INIT_ONCE *, void *, void **) {
    HMODULE module = LoadLibraryW(L"api-ms-win-core-synch-l1-2-0.dll");
    if (module) {
        synch.wait = (wait_fn)(void *)GetProcAddress(module, "WaitOnAddress");
        synch.wake_one = (wake_fn)(void *)GetProcAddress(module, "WakeByAddressSingle");
        synch.wake_all = (wake_fn)(void *)GetProcAddress(module, "WakeByAddressAll");
    }
    if (!synch.wait || !synch.wake_one || !synch.wake_all)
        core_log(COG_LOG_FATAL, "WaitOnAddress is missing, which Windows 8 and later have");
    return TRUE;
}

void cog_wait(volatile uint32_t *address, uint32_t expected) {
    InitOnceExecuteOnce(&looked_up, look_up, nullptr, nullptr);
    synch.wait(address, &expected, sizeof expected, INFINITE);
}

void cog_wait_for(volatile uint32_t *address, uint32_t expected, uint32_t milliseconds) {
    InitOnceExecuteOnce(&looked_up, look_up, nullptr, nullptr);
    synch.wait(address, &expected, sizeof expected, milliseconds);
}

void cog_wake_one(volatile uint32_t *address) {
    InitOnceExecuteOnce(&looked_up, look_up, nullptr, nullptr);
    synch.wake_one((void *)address);
}

void cog_wake_all(volatile uint32_t *address) {
    InitOnceExecuteOnce(&looked_up, look_up, nullptr, nullptr);
    synch.wake_all((void *)address);
}
