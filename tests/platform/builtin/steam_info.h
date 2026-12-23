// What the tests of the pads behind Steam Input's virtual ones share: the file Steam names in SteamVirtualGamepadInfo,
// written in the system's temporary folder by the test's child process and removed as it exits, and the variables Steam
// sets. Included after _DEFAULT_SOURCE is defined, which declares on glibc what it calls.

#pragma once

#include "test.h"

#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

// Steam's variable name set to value, or unset with NULL.
static inline void set_steam_variable(const char *name, const char *value) {
#if defined(_WIN32)
    SetEnvironmentVariableA(name, value);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static char steam_info_path[512];

static inline void remove_steam_info(void) {
    remove(steam_info_path);
}

// Names the child's own file, not there yet, in SteamVirtualGamepadInfo, with SteamDeck unset.
static inline void use_steam_info(void) {
#if defined(_WIN32)
    char temporary[MAX_PATH + 1] = "";
    GetTempPathA(sizeof temporary, temporary);
    snprintf(steam_info_path, sizeof steam_info_path, "%scog-steam-info-%lu", temporary, GetCurrentProcessId());
#else
    const char *temporary = getenv("TMPDIR");
    snprintf(steam_info_path, sizeof steam_info_path, "%s/cog-steam-info-%ld",
             temporary && *temporary ? temporary : "/tmp", (long)getpid());
#endif
    remove_steam_info();
    atexit(remove_steam_info);
    set_steam_variable("SteamVirtualGamepadInfo", steam_info_path);
    set_steam_variable("SteamDeck", nullptr);
}

static inline void write_steam_info(const char *text) {
    FILE *file = fopen(steam_info_path, "wb");
    bool written = file && fputs(text, file) >= 0;
    if (file) written = !fclose(file) && written;
    test_check(written, __FILE__, __LINE__, "Steam's file is written");
}
