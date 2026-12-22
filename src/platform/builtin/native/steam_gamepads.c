// The real gamepads behind Steam Input's virtual ones, on Windows and Linux (architecture.md, Input; platform.h).
//
// Steam shows a game its own virtual pad in place of the player's, and tells which pad it stands for in a file the
// SteamVirtualGamepadInfo variable names, as SDL reads it: a "[slot N]" line for each of Steam's slots, then lines such
// as "name=...", "VID=0x054c" and "PID=0x0ce6". Valve does not document it, so whatever cannot be read of it leaves
// the pad a guess.

#include "platform/builtin/platform.h"
#include "core/api.h"

#if defined(_WIN32)
#include "platform/builtin/windows/win32.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The variable name's value, UTF-8, from core_api->alloc; NULL where it is unset or empty.
static char *read_variable(const char *name) {
#if defined(_WIN32)
    wchar_t wide_name[64];
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, sizeof wide_name / sizeof wide_name[0])) return nullptr;
    DWORD length = GetEnvironmentVariableW(wide_name, nullptr, 0);
    if (length <= 1) return nullptr;
    wchar_t *wide = core_api->alloc(length * sizeof *wide);
    char *value = nullptr;
    if (GetEnvironmentVariableW(wide_name, wide, length) == length - 1)
        value = cog_windows_narrow_text(wide, length - 1);
    core_api->free(wide);
    return value;
#else
    const char *set = getenv(name);
    if (!set || !*set) return nullptr;
    size_t size = strlen(set) + 1;
    return memcpy(core_api->alloc(size), set, size);
#endif
}

// The text of the file the variable names, terminated, from core_api->alloc; NULL where there is none to read.
static char *read_info_file(void) {
    char *path = read_variable("SteamVirtualGamepadInfo");
    if (!path) return nullptr;
    void *bytes = nullptr;
    size_t size = 0;
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_read_file(path, &bytes, &size, reason);
    core_api->free(path);
    if (result != COG_FS_OK) return nullptr;
    char *text = core_api->realloc(bytes, size + 1);
    text[size] = '\0';
    return text;
}

// A pad as the file names it.
typedef struct steam_entry {
    uint16_t vendor, product;
    const char *name;
} steam_entry;

// Reads steam_slot's entry in text, whose lines it ends in place; false where it has none, or one naming no pad.
static bool read_entry(char *text, int32_t steam_slot, steam_entry *entry) {
    *entry = (steam_entry){.name = ""};
    bool inside = false;
    for (char *line = text; *line;) {
        char *end = line + strcspn(line, "\r\n");
        char *next = *end ? end + 1 : end;
        *end = '\0';
        int slot;
        char *value = strchr(line, '=');
        if (sscanf(line, "[slot %d]", &slot) == 1) {
            inside = slot == steam_slot;
        } else if (inside && value) {
            *value++ = '\0';
            if (!strcmp(line, "name")) entry->name = value;
            else if (!strcmp(line, "VID")) entry->vendor = (uint16_t)strtoul(value, nullptr, 0);
            else if (!strcmp(line, "PID")) entry->product = (uint16_t)strtoul(value, nullptr, 0);
        }
        line = next;
    }
    return entry->vendor || *entry->name;
}

static bool is_on_steam_deck(void) {
    char *value = read_variable("SteamDeck");
    bool is_set = value && !strcmp(value, "1");
    core_api->free(value);
    return is_set;
}

cog_gamepad_family cog_steam_gamepad_find_family(int32_t steam_slot) {
    char *text = read_info_file();
    steam_entry entry;
    cog_gamepad_family family;
    if (text && read_entry(text, steam_slot, &entry))
        family = cog_gamepad_find_family(entry.vendor, entry.product, entry.name);
    else
        family = is_on_steam_deck() ? COG_GAMEPAD_FAMILY_STEAM : COG_GAMEPAD_FAMILY_XBOX;
    core_api->free(text);
    return family;
}

cog_gamepad_family cog_gamepad_find_family_through_steam(uint16_t vendor, uint16_t product, const char *name,
                                                         int32_t steam_slot) {
    return cog_is_steam_virtual_gamepad(vendor, product) ? cog_steam_gamepad_find_family(steam_slot)
                                                         : cog_gamepad_find_family(vendor, product, name);
}

// Seconds of the engine's time between two reads of the file, as SDL has it.
constexpr double check_interval = 3;

bool cog_steam_gamepads_take_check(double *checked_at) {
    double now = platform_loop_time();
    if (now - *checked_at < check_interval) return false;
    *checked_at = now;
    return true;
}
