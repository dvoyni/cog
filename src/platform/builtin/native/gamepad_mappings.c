// Gamepad mappings on Windows and Linux: SDL_GameControllerDB, embedded, its lines parsed and found as SDL reads them,
// and applied to a raw device's state as GLFW's glfwGetGamepadState applies them (architecture.md, Input; platform.h).
// The build compiles this file for Windows and Linux alone, so no other library holds the database.

#include "platform/builtin/platform.h"
#include "cog.h"

#include <string.h>

static const char database[] = {
#embed "../../../../vendor/gamecontrollerdb/gamecontrollerdb.txt"
};

const char *cog_gamepad_database(size_t *size) {
    *size = sizeof database;
    return database;
}

// SDL's CRC-16 (CRC-16/ARC), which SDL_crc16 keeps unchanged for its GUIDs.
static uint16_t crc16(const char *data, size_t size) {
    uint16_t crc = 0;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint8_t)data[i];
        for (int bit = 0; bit < 8; bit++) crc = crc & 1 ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

static void put_u16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
}

static uint16_t get_u16(const uint8_t *at) {
    return (uint16_t)(at[0] | at[1] << 8);
}

cog_gamepad_guid cog_gamepad_make_guid(uint16_t bus, uint16_t vendor, uint16_t product, uint16_t version,
                                       const char *name) {
    if (!name) name = "";
    cog_gamepad_guid guid = {};
    put_u16(guid.bytes, bus);
    put_u16(guid.bytes + 2, crc16(name, strlen(name)));
    if (vendor) {
        put_u16(guid.bytes + 4, vendor);
        put_u16(guid.bytes + 8, product);
        put_u16(guid.bytes + 12, version);
    } else {
        // As SDL's strlcpy into the 12 bytes left: at most 11 of the name's, then its terminator.
        size_t length = strlen(name);
        memcpy(guid.bytes + 4, name, length < 11 ? length : 11);
    }
    return guid;
}

// ---- parsing

// One field of a line: [start, end).
typedef struct field {
    const char *start, *end;
} field;

static size_t field_length(field f) {
    return (size_t)(f.end - f.start);
}

// Whether f is text, ASCII case ignored.
static bool equals_text(field f, const char *text) {
    size_t length = strlen(text);
    if (field_length(f) != length) return false;
    for (size_t i = 0; i < length; i++) {
        char a = f.start[i], b = text[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

// The field after at, up to the next comma or the end; at moves past the comma.
static field take_field(const char **at, const char *end) {
    const char *start = *at, *comma = memchr(start, ',', (size_t)(end - start));
    const char *stop = comma ? comma : end;
    *at = comma ? comma + 1 : end;
    return (field){start, stop};
}

// Splits a key:value field at its first colon: false where it has none.
static bool split_key_value(field f, field *key, field *value) {
    const char *colon = memchr(f.start, ':', field_length(f));
    if (!colon) return false;
    *key = (field){f.start, colon};
    *value = (field){colon + 1, f.end};
    return true;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Reads 32 hex digits into guid: false where f is anything else.
static bool read_guid(field f, cog_gamepad_guid *guid) {
    if (field_length(f) != 32) return false;
    for (size_t i = 0; i < 16; i++) {
        int high = hex_digit(f.start[2 * i]), low = hex_digit(f.start[2 * i + 1]);
        if (high < 0 || low < 0) return false;
        guid->bytes[i] = (uint8_t)(high << 4 | low);
    }
    return true;
}

// Reads 1 to 4 hex digits: false where f is anything else.
static bool read_crc(field f, uint16_t *crc) {
    size_t length = field_length(f);
    if (length < 1 || length > 4) return false;
    uint16_t value = 0;
    for (size_t i = 0; i < length; i++) {
        int digit = hex_digit(f.start[i]);
        if (digit < 0) return false;
        value = (uint16_t)(value << 4 | digit);
    }
    *crc = value;
    return true;
}

// Reads decimal digits at *at, up to 255, moving past them: false where there are none or the value is larger.
static bool read_index(const char **at, const char *end, uint8_t *index) {
    unsigned value = 0;
    const char *start = *at;
    while (*at < end && **at >= '0' && **at <= '9') {
        value = value * 10 + (unsigned)(**at - '0');
        if (value > 255) return false;
        (*at)++;
    }
    *index = (uint8_t)value;
    return *at > start;
}

// Reads an input, `bN`, `hN.M` or `aN` with an optional `+` or `-` before it and `~` after it: false where f is
// anything else.
static bool read_input(field f, cog_gamepad_input *input) {
    const char *at = f.start, *end = f.end;
    char half = 0;
    if (at < end && (*at == '+' || *at == '-')) half = *at++;
    if (at == end) return false;
    char kind = *at++;
    cog_gamepad_input read = {};
    if (!read_index(&at, end, &read.index)) return false;
    switch (kind) {
    case 'b':
        read.kind = COG_GAMEPAD_INPUT_BUTTON;
        break;
    case 'h':
        read.kind = COG_GAMEPAD_INPUT_HAT;
        if (at == end || *at++ != '.' || !read_index(&at, end, &read.hat_direction)) return false;
        if (read.hat_direction == 0 || read.hat_direction > 15) return false;
        break;
    case 'a':
        read.kind = COG_GAMEPAD_INPUT_AXIS;
        read.from = half ? 0 : -1;
        read.to = half == '-' ? -1 : 1;
        if (at < end && *at == '~') {
            at++;
            int8_t from = read.from;
            read.from = read.to;
            read.to = from;
        }
        break;
    default:
        return false;
    }
    if (at != end || (half && read.kind != COG_GAMEPAD_INPUT_AXIS)) return false;
    *input = read;
    return true;
}

// The outputs a line names, as SDL names them, by position: a, b, x and y are south, east, west and north.
static const char *const button_names[COG_GAMEPAD_BUTTON_COUNT] = {
    [COG_GAMEPAD_SOUTH] = "a",
    [COG_GAMEPAD_EAST] = "b",
    [COG_GAMEPAD_WEST] = "x",
    [COG_GAMEPAD_NORTH] = "y",
    [COG_GAMEPAD_LEFT_SHOULDER] = "leftshoulder",
    [COG_GAMEPAD_RIGHT_SHOULDER] = "rightshoulder",
    [COG_GAMEPAD_LEFT_STICK] = "leftstick",
    [COG_GAMEPAD_RIGHT_STICK] = "rightstick",
    [COG_GAMEPAD_BACK] = "back",
    [COG_GAMEPAD_START] = "start",
    [COG_GAMEPAD_GUIDE] = "guide",
    [COG_GAMEPAD_DPAD_UP] = "dpup",
    [COG_GAMEPAD_DPAD_DOWN] = "dpdown",
    [COG_GAMEPAD_DPAD_LEFT] = "dpleft",
    [COG_GAMEPAD_DPAD_RIGHT] = "dpright",
};

static const char *const axis_names[COG_GAMEPAD_AXIS_COUNT] = {
    [COG_GAMEPAD_LEFT_X] = "leftx",
    [COG_GAMEPAD_LEFT_Y] = "lefty",
    [COG_GAMEPAD_RIGHT_X] = "rightx",
    [COG_GAMEPAD_RIGHT_Y] = "righty",
    [COG_GAMEPAD_LEFT_TRIGGER] = "lefttrigger",
    [COG_GAMEPAD_RIGHT_TRIGGER] = "righttrigger",
};

// Binds the output key names to value: false where value is no input. A key no output has, such as misc1, a paddle,
// the touchpad or a half of a button, binds nothing.
static bool bind(cog_gamepad_mapping *mapping, field key, field value) {
    char half = 0;
    if (field_length(key) && (*key.start == '+' || *key.start == '-')) half = *key.start++;
    cog_gamepad_input *output = nullptr;
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT && !output; i++)
        if (equals_text(key, button_names[i])) output = half ? nullptr : &mapping->buttons[i];
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT && !output; i++) {
        if (!equals_text(key, axis_names[i])) continue;
        // A trigger runs from 0 to 1 whatever half its output names, as SDL reads it.
        if (!half || i >= COG_GAMEPAD_LEFT_TRIGGER)
            output = &mapping->axes[i];
        else
            output = &mapping->stick_halves[i][half == '+'];
    }
    if (!output) return true;
    return read_input(value, output);
}

// Whether a hint: field's value keeps its line: SDL's hints on button labels read off, any other its default, and
// `!` negates it.
static bool keeps_line(field value) {
    const char *at = value.start;
    bool negate = at < value.end && *at == '!';
    if (negate) at++;
    const char *colon = memchr(at, ':', (size_t)(value.end - at));
    field name = {at, colon ? colon : value.end};
    // The default after `:=`, read as SDL_atoi reads it: off without one.
    bool on = false;
    if (colon && value.end - colon >= 2 && colon[1] == '=') {
        uint8_t number = 0;
        const char *digits = colon + 2;
        on = read_index(&digits, value.end, &number) && number;
    }
    if (equals_text(name, "SDL_GAMECONTROLLER_USE_BUTTON_LABELS") ||
        equals_text(name, "SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS"))
        on = false;
    return on != negate;
}

cog_gamepad_line_kind cog_gamepad_parse_line(const char *line, size_t length, const char *platform,
                                             cog_gamepad_mapping *mapping) {
    const char *end = line + length;
    while (end > line && (end[-1] == '\r' || end[-1] == '\n')) end--;
    if (end == line || *line == '#') return COG_GAMEPAD_LINE_OTHER;

    // The platform and hint fields first: another platform's line, or one its hint leaves out, is none of ours.
    bool ours = false;
    for (const char *at = line; at < end;) {
        field key, value;
        if (!split_key_value(take_field(&at, end), &key, &value)) continue;
        if (equals_text(key, "platform")) ours = equals_text(value, platform);
        else if (equals_text(key, "hint") && !keeps_line(value)) return COG_GAMEPAD_LINE_OTHER;
    }
    if (!ours) return COG_GAMEPAD_LINE_OTHER;

    cog_gamepad_mapping parsed = {};
    const char *at = line;
    field guid = take_field(&at, end);
    if (equals_text(guid, "xinput"))
        parsed.xinput = true;
    else if (!read_guid(guid, &parsed.guid))
        return COG_GAMEPAD_LINE_MALFORMED;
    // The name, which cog takes from the device instead, must be there.
    if (at == end) return COG_GAMEPAD_LINE_MALFORMED;
    take_field(&at, end);
    while (at < end) {
        field f = take_field(&at, end), key, value;
        if (!field_length(f)) continue;
        if (!split_key_value(f, &key, &value)) return COG_GAMEPAD_LINE_MALFORMED;
        if (equals_text(key, "platform") || equals_text(key, "hint")) continue;
        if (equals_text(key, "crc")) {
            if (!read_crc(value, &parsed.crc)) return COG_GAMEPAD_LINE_MALFORMED;
            continue;
        }
        if (!bind(&parsed, key, value)) return COG_GAMEPAD_LINE_MALFORMED;
    }
    *mapping = parsed;
    return COG_GAMEPAD_LINE_MAPPING;
}

// ---- finding

// Whether guid has SDL's standard form with a vendor and product, whose version SDL may ignore to match.
static bool has_version(const cog_gamepad_guid *guid) {
    uint16_t bus = get_u16(guid->bytes);
    bool standard = (bus < ' ' || bus == 0xFF) && !get_u16(guid->bytes + 6) && !get_u16(guid->bytes + 10);
    return standard && get_u16(guid->bytes + 4) && get_u16(guid->bytes + 8);
}

// guid with its version 0.
static cog_gamepad_guid clear_version(cog_gamepad_guid guid) {
    put_u16(guid.bytes + 12, 0);
    return guid;
}

// What a search found: the line whose crc: field matches, else the first without one, with the version and without
// it, and the "xinput" line.
typedef enum match {
    MATCH_CRC,
    MATCH_ANY_CRC,
    MATCH_CRC_ANY_VERSION,
    MATCH_ANY_CRC_ANY_VERSION,
    MATCH_XINPUT,
    MATCH_COUNT,
} match;

bool cog_gamepad_find_mapping_in(const char *text, size_t size, const char *platform, cog_gamepad_guid guid,
                                 cog_gamepad_mapping *mapping) {
    uint16_t crc = get_u16(guid.bytes + 2);
    put_u16(guid.bytes + 2, 0);
    bool any_version = has_version(&guid);
    cog_gamepad_guid versionless = clear_version(guid);

    cog_gamepad_mapping found[MATCH_COUNT];
    bool have[MATCH_COUNT] = {};
    const char *end = text + size;
    for (const char *line = text; line < end && !have[MATCH_CRC];) {
        const char *newline = memchr(line, '\n', (size_t)(end - line));
        const char *line_end = newline ? newline : end;
        size_t length = (size_t)(line_end - line);
        const char *start = line;
        line = newline ? newline + 1 : end;

        // Only a line whose GUID could match is parsed whole.
        cog_gamepad_guid line_guid;
        const char *at = start;
        field guid_field = take_field(&at, line_end);
        bool xinput = equals_text(guid_field, "xinput");
        if (!xinput && !read_guid(guid_field, &line_guid)) continue;
        bool same = false, same_but_version = false;
        if (!xinput) {
            cog_gamepad_guid line_versionless = clear_version(line_guid);
            same = !memcmp(&line_guid, &guid, sizeof guid);
            same_but_version = any_version && !memcmp(&line_versionless, &versionless, sizeof guid);
        }
        if (xinput ? have[MATCH_XINPUT] : !same && !same_but_version) continue;

        cog_gamepad_mapping parsed;
        if (cog_gamepad_parse_line(start, length, platform, &parsed) != COG_GAMEPAD_LINE_MAPPING) continue;
        match kind;
        if (xinput)
            kind = MATCH_XINPUT;
        else if (parsed.crc && parsed.crc != crc)
            continue; // the line names another device's CRC
        else
            kind = (match)((same ? MATCH_CRC : MATCH_CRC_ANY_VERSION) + !parsed.crc);
        if (have[kind]) continue;
        found[kind] = parsed;
        have[kind] = true;
    }
    for (match kind = 0; kind < MATCH_COUNT; kind++) {
        if (!have[kind] || (kind == MATCH_XINPUT && guid.bytes[14] != 'x')) continue;
        *mapping = found[kind];
        return true;
    }
    return false;
}

bool cog_gamepad_find_mapping(cog_gamepad_guid guid, cog_gamepad_mapping *mapping) {
    return cog_gamepad_find_mapping_in(database, sizeof database, COG_GAMEPAD_PLATFORM, guid, mapping);
}

// ---- applying

// The value input reads on raw, as GLFW scales it: an axis from its range to -1..1, a button or hat 1 or -1. False
// for an input unbound or past raw's counts.
static bool read_value(const cog_gamepad_input *input, const cog_gamepad_raw_state *raw, float *value) {
    switch (input->kind) {
    case COG_GAMEPAD_INPUT_BUTTON:
        if (input->index >= raw->button_count) return false;
        *value = raw->buttons[input->index] ? 1 : -1;
        return true;
    case COG_GAMEPAD_INPUT_HAT:
        if (input->index >= raw->hat_count) return false;
        *value = raw->hats[input->index] & input->hat_direction ? 1 : -1;
        return true;
    case COG_GAMEPAD_INPUT_AXIS: {
        if (input->index >= raw->axis_count) return false;
        // GLFW's scale and offset, from the range read: from maps to -1 and to to 1.
        float span = (float)(input->to - input->from);
        *value = raw->axes[input->index] * (2 / span) - (float)(input->from + input->to) / span;
        return true;
    }
    case COG_GAMEPAD_INPUT_NONE:
        break;
    }
    return false;
}

static float clamp(float value, float low, float high) {
    return value < low ? low : value > high ? high : value;
}

cog_gamepad_layout_state cog_gamepad_apply_mapping(const cog_gamepad_mapping *mapping,
                                                   const cog_gamepad_raw_state *raw) {
    cog_gamepad_layout_state state = {};
    float value;
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++)
        state.buttons[i] = read_value(&mapping->buttons[i], raw, &value) && value >= 0;
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++) {
        bool trigger = i >= COG_GAMEPAD_LEFT_TRIGGER;
        float sum = 0;
        if (read_value(&mapping->axes[i], raw, &value)) sum = trigger ? (value + 1) / 2 : value;
        // A stick's halves, each 0 at rest and 1 at its end.
        for (uint32_t half = 0; !trigger && half < 2; half++)
            if (read_value(&mapping->stick_halves[i][half], raw, &value)) sum += (half ? 1 : -1) * (value + 1) / 2;
        state.axes[i] = clamp(sum, trigger ? 0 : -1, 1);
    }
    return state;
}
