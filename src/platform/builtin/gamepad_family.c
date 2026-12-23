// Which family a gamepad belongs to, for the button art a game shows (api.md, Input; architecture.md, Input;
// platform.h): by its USB vendor, else by words in its name, as the Go engine told it. Each system's backend gives what
// its system tells of a pad; a browser tells the vendor and product, where it does, inside the pad's id.

#include "platform/builtin/platform.h"

#include <ctype.h>
#include <string.h>

constexpr uint16_t vendor_microsoft = 0x045e, vendor_sony = 0x054c, vendor_nintendo = 0x057e, vendor_valve = 0x28de;
constexpr uint16_t product_steam_virtual = 0x11ff;

// The parts of a name that tell its family, in lower case, in the order they are tried.
static const struct {
    const char *part;
    cog_gamepad_family family;
} name_parts[] = {
    {"steam deck", COG_GAMEPAD_FAMILY_STEAM},
    {"steam controller", COG_GAMEPAD_FAMILY_STEAM},
    {"playstation", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"dualshock", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"dualsense", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"sony", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"ps3", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"ps4", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"ps5", COG_GAMEPAD_FAMILY_PLAYSTATION},
    {"nintendo", COG_GAMEPAD_FAMILY_SWITCH},
    {"switch", COG_GAMEPAD_FAMILY_SWITCH},
    {"joy-con", COG_GAMEPAD_FAMILY_SWITCH},
    {"xbox", COG_GAMEPAD_FAMILY_XBOX},
    {"x-box", COG_GAMEPAD_FAMILY_XBOX},
    {"xinput", COG_GAMEPAD_FAMILY_XBOX},
    {"pro controller", COG_GAMEPAD_FAMILY_SWITCH},
};

// Whether name holds part, which is in lower case, ignoring name's case.
static bool holds_part(const char *name, const char *part) {
    for (; *name; name++) {
        size_t i = 0;
        while (part[i] && tolower((unsigned char)name[i]) == part[i]) i++;
        if (!part[i]) return true;
    }
    return false;
}

bool cog_is_steam_virtual_gamepad(uint16_t vendor, uint16_t product) {
    return vendor == vendor_valve && product == product_steam_virtual;
}

cog_gamepad_family cog_gamepad_find_family(uint16_t vendor, uint16_t product, const char *name) {
    if (cog_is_steam_virtual_gamepad(vendor, product)) return COG_GAMEPAD_FAMILY_XBOX;
    switch (vendor) {
    case vendor_microsoft: return COG_GAMEPAD_FAMILY_XBOX;
    case vendor_sony: return COG_GAMEPAD_FAMILY_PLAYSTATION;
    case vendor_nintendo: return COG_GAMEPAD_FAMILY_SWITCH;
    case vendor_valve: return COG_GAMEPAD_FAMILY_STEAM;
    }
    for (size_t i = 0; i < sizeof name_parts / sizeof name_parts[0]; i++)
        if (holds_part(name, name_parts[i].part)) return name_parts[i].family;
    return COG_GAMEPAD_FAMILY_UNKNOWN;
}

// Reads one to four hexadecimal digits at *text into *value, moving *text past them; false where there are none.
static bool read_hexadecimal(const char **text, uint16_t *value) {
    const char *at = *text;
    *value = 0;
    for (; at < *text + 4 && isxdigit((unsigned char)*at); at++) {
        int digit = *at <= '9' ? *at - '0' : (*at | 0x20) - 'a' + 10;
        *value = (uint16_t)(*value << 4 | digit);
    }
    bool has_digits = at > *text;
    *text = at;
    return has_digits;
}

// Moves *text past expected; false where something else is there.
static bool skip(const char **text, const char *expected) {
    size_t length = strlen(expected);
    if (strncmp(*text, expected, length)) return false;
    *text += length;
    return true;
}

cog_gamepad_family cog_gamepad_find_family_of_web_id(const char *id) {
    uint16_t vendor, product;
    static const char label[] = "Vendor: ";
    const char *labelled = strstr(id, label), *at = labelled ? labelled + strlen(label) : id;
    bool has_ids = read_hexadecimal(&at, &vendor) && skip(&at, labelled ? " Product: " : "-") &&
                   read_hexadecimal(&at, &product) && (labelled || skip(&at, "-"));
    return has_ids ? cog_gamepad_find_family(vendor, product, id) : cog_gamepad_find_family(0, 0, id);
}
