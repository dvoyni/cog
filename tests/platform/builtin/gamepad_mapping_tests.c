// Gamepad mappings on Windows and Linux through platform's private header: SDL_GameControllerDB's lines parsed and
// found as SDL reads them, and applied to a raw device's state as GLFW applies them (architecture.md, Input).
//
// No device is read here: Windows' and Linux's backends hand theirs to these calls, and real pads are checked by hand
// through docs/checklist.md.

#include "test.h"

#include "cog.h"
#include "platform/builtin/platform.h"

#include <string.h>

#if defined(COG_GAMEPAD_PLATFORM)

// The database's Linux line for an Xbox 360 pad, as the xpad driver numbers its inputs.
static const char xbox_360_linux[] =
    "030000005e0400008e02000014010000,Xbox 360 Controller,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
    "dpup:h0.1,guide:b8,leftshoulder:b4,leftstick:b9,lefttrigger:a2,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b10,"
    "righttrigger:a5,rightx:a3,righty:a4,start:b7,x:b2,y:b3,platform:Linux,";

// A raw device with room for any line's inputs here.
typedef struct raw_device {
    float axes[8];
    bool buttons[16];
    uint8_t hats[2];
} raw_device;

static cog_gamepad_layout_state apply(const cog_gamepad_mapping *mapping, const raw_device *device) {
    cog_gamepad_raw_state raw = {device->axes, 8, device->buttons, 16, device->hats, 2};
    return cog_gamepad_apply_mapping(mapping, &raw);
}

static cog_gamepad_mapping parse(const char *line, const char *platform) {
    cog_gamepad_mapping mapping = {};
    cog_gamepad_line_kind kind = cog_gamepad_parse_line(line, strlen(line), platform, &mapping);
    test_check(kind == COG_GAMEPAD_LINE_MAPPING, __FILE__, __LINE__, line); // a failure, though the test goes on
    return mapping;
}

// Whether two mappings are the same, field by field, so padding is never compared.
static bool is_same_mapping(const cog_gamepad_mapping *a, const cog_gamepad_mapping *b) {
    return !memcmp(&a->guid, &b->guid, sizeof a->guid) && a->xinput == b->xinput && a->crc == b->crc &&
           !memcmp(a->buttons, b->buttons, sizeof a->buttons) && !memcmp(a->axes, b->axes, sizeof a->axes) &&
           !memcmp(a->stick_halves, b->stick_halves, sizeof a->stick_halves);
}

// How many of the layout's buttons are down.
static int count_buttons_down(const cog_gamepad_layout_state *state) {
    int count = 0;
    for (int i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++) count += state->buttons[i];
    return count;
}

TEST(gamepad_mapping_the_linux_xbox_360_line_maps_a_raw_state_to_the_standard_layout) {
    cog_gamepad_mapping mapping = parse(xbox_360_linux, "Linux");
    raw_device device = {};
    // At rest, the triggers' axes read -1, as the system gives them: the triggers 0.
    device.axes[2] = device.axes[5] = -1;
    cog_gamepad_layout_state state = apply(&mapping, &device);
    CHECK_EQ_INT(0, count_buttons_down(&state));
    for (int i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++) CHECK_EQ_FLOAT(0, state.axes[i], 0);

    // Face buttons by position: A, B, X and Y are south, east, west and north.
    const cog_gamepad_button faces[] = {COG_GAMEPAD_SOUTH, COG_GAMEPAD_EAST, COG_GAMEPAD_WEST, COG_GAMEPAD_NORTH};
    for (int i = 0; i < 4; i++) {
        device = (raw_device){};
        device.buttons[i] = true;
        state = apply(&mapping, &device);
        CHECK(state.buttons[faces[i]]);
        CHECK_EQ_INT(1, count_buttons_down(&state));
    }
    device = (raw_device){};
    device.buttons[6] = device.buttons[7] = device.buttons[8] = true;
    state = apply(&mapping, &device);
    CHECK(state.buttons[COG_GAMEPAD_BACK] && state.buttons[COG_GAMEPAD_START] && state.buttons[COG_GAMEPAD_GUIDE]);
    CHECK_EQ_INT(3, count_buttons_down(&state));

    // The d-pad from its hat, two directions at once on a diagonal.
    device = (raw_device){.hats = {1}};
    state = apply(&mapping, &device);
    CHECK(state.buttons[COG_GAMEPAD_DPAD_UP]);
    CHECK_EQ_INT(1, count_buttons_down(&state));
    device.hats[0] = 2 | 4;
    state = apply(&mapping, &device);
    CHECK(state.buttons[COG_GAMEPAD_DPAD_RIGHT] && state.buttons[COG_GAMEPAD_DPAD_DOWN]);
    CHECK_EQ_INT(2, count_buttons_down(&state));
    device.hats[0] = 8;
    state = apply(&mapping, &device);
    CHECK(state.buttons[COG_GAMEPAD_DPAD_LEFT]);
    CHECK_EQ_INT(1, count_buttons_down(&state));

    // Sticks raw, +Y down as the system gives them; triggers from 0 to 1.
    device = (raw_device){.axes = {0.25f, 0.5f, 1, -0.75f, -1, 0}};
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0.25f, state.axes[COG_GAMEPAD_LEFT_X], 0);
    CHECK_EQ_FLOAT(0.5f, state.axes[COG_GAMEPAD_LEFT_Y], 0);
    CHECK_EQ_FLOAT(-0.75f, state.axes[COG_GAMEPAD_RIGHT_X], 0);
    CHECK_EQ_FLOAT(-1, state.axes[COG_GAMEPAD_RIGHT_Y], 0);
    CHECK_EQ_FLOAT(1, state.axes[COG_GAMEPAD_LEFT_TRIGGER], 0);
    CHECK_EQ_FLOAT(0.5f, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0);
}

TEST(gamepad_mapping_an_xbox_360_pad_finds_its_line_in_the_embedded_database) {
    // The xpad driver's pad on Linux, and the same one through DirectInput, which gives no version, on Windows.
    bool on_linux = !strcmp(COG_GAMEPAD_PLATFORM, "Linux");
    const char *name = on_linux ? "Microsoft X-Box 360 pad" : "Controller (XBOX 360 For Windows)";
    cog_gamepad_guid guid = cog_gamepad_make_guid(3, 0x045e, 0x028e, on_linux ? 0x0114 : 0, name);
    cog_gamepad_mapping found;
    CHECK(cog_gamepad_find_mapping(guid, &found));
    raw_device device = {};
    device.buttons[0] = true;
    cog_gamepad_layout_state state = apply(&found, &device);
    CHECK(state.buttons[COG_GAMEPAD_SOUTH]);
    if (on_linux) {
        cog_gamepad_mapping line = parse(xbox_360_linux, "Linux");
        CHECK(is_same_mapping(&line, &found));
    }
}

TEST(gamepad_mapping_half_and_inverted_axes_buttons_as_stick_halves_and_axes_as_buttons_read_as_glfw_reads_them) {
    cog_gamepad_mapping mapping = parse("03000000010000000200000000000000,Odd Pad,lefttrigger:+a2,leftx:a0,lefty:a1~,"
                                        "-rightx:b2,+rightx:b3,-righty:h0.1,+righty:h0.4,righttrigger:b5,"
                                        "a:a4,b:+a5,x:-a5,y:a6~,platform:Linux",
                                        "Linux");
    // GLFW's value for each input is axes[i] * scale + offset: + gives scale 2, offset -1; ~ negates both. Its
    // triggers run from -1 to 1, cog's from 0 to 1, so a trigger here is half GLFW's value plus a half.
    struct {
        float raw;
        float trigger; // lefttrigger:+a2: (clamp(raw * 2 - 1, -1, 1) + 1) / 2
    } halves[] = {{0, 0}, {0.25f, 0.25f}, {1, 1}, {-0.5f, 0}};
    for (size_t i = 0; i < sizeof halves / sizeof *halves; i++) {
        raw_device device = {.axes = {[2] = halves[i].raw}};
        CHECK_EQ_FLOAT(halves[i].trigger, apply(&mapping, &device).axes[COG_GAMEPAD_LEFT_TRIGGER], 0);
    }
    // lefty:a1~: scale -1, offset 0.
    raw_device device = {.axes = {0.5f, 0.25f}};
    cog_gamepad_layout_state state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0.5f, state.axes[COG_GAMEPAD_LEFT_X], 0);
    CHECK_EQ_FLOAT(-0.25f, state.axes[COG_GAMEPAD_LEFT_Y], 0);

    // Buttons and a hat's directions as a stick's halves: each half its end while down, 0 while up.
    device = (raw_device){};
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_X], 0);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_Y], 0);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0);
    device.buttons[2] = true;
    device.hats[0] = 4;
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(-1, state.axes[COG_GAMEPAD_RIGHT_X], 0);
    CHECK_EQ_FLOAT(1, state.axes[COG_GAMEPAD_RIGHT_Y], 0);
    device.buttons[2] = false;
    device.buttons[3] = device.buttons[5] = true;
    device.hats[0] = 1;
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(1, state.axes[COG_GAMEPAD_RIGHT_X], 0);
    CHECK_EQ_FLOAT(-1, state.axes[COG_GAMEPAD_RIGHT_Y], 0);
    CHECK_EQ_FLOAT(1, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0); // a button as a trigger: GLFW's 1, 1 here
    device.buttons[2] = true;
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_X], 0);

    // An axis as a button, pressed where GLFW's value reaches 0: a:a4 from the middle of the whole axis, b:+a5 from
    // half of its positive half, x:-a5 from half of its negative half. The inverted y:a6~ needs no GLFW check: no line
    // of the database inverts an axis into a button.
    struct {
        float a4, a5;
        bool south, east, west;
    } presses[] = {
        {0, 0, true, false, false},
        {-0.25f, 0.5f, false, true, false},
        {0.75f, 0.25f, true, false, false},
        {-1, -0.5f, false, false, true},
        {0.5f, -0.25f, true, false, false},
    };
    for (size_t i = 0; i < sizeof presses / sizeof *presses; i++) {
        device = (raw_device){.axes = {[4] = presses[i].a4, [5] = presses[i].a5, [6] = 1}};
        state = apply(&mapping, &device);
        CHECK(state.buttons[COG_GAMEPAD_SOUTH] == presses[i].south);
        CHECK(state.buttons[COG_GAMEPAD_EAST] == presses[i].east);
        CHECK(state.buttons[COG_GAMEPAD_WEST] == presses[i].west);
        CHECK(!state.buttons[COG_GAMEPAD_NORTH]);
    }
}

TEST(gamepad_mapping_a_negative_half_into_a_trigger_reads_from_rest_as_sdl_reads_it) {
    // A pad's two triggers on one axis, as DirectInput gives some: the left pressed towards 1, the right towards -1.
    cog_gamepad_mapping mapping =
        parse("03000000a306000022f6000000000000,Cyborg V.3 Rumble,lefttrigger:+a3,righttrigger:-a3,platform:Linux",
              "Linux");
    raw_device device = {};
    cog_gamepad_layout_state state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_LEFT_TRIGGER], 0);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0);
    device.axes[3] = -1;
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_LEFT_TRIGGER], 0);
    CHECK_EQ_FLOAT(1, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0);
    device.axes[3] = 0.5f;
    state = apply(&mapping, &device);
    CHECK_EQ_FLOAT(0.5f, state.axes[COG_GAMEPAD_LEFT_TRIGGER], 0);
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_RIGHT_TRIGGER], 0);
}

TEST(gamepad_mapping_an_input_past_the_devices_counts_reads_unbound) {
    cog_gamepad_mapping mapping = parse("03000000010000000200000000000000,Pad,a:b20,leftx:a9,dpup:h3.1,platform:Linux",
                                        "Linux");
    raw_device device = {};
    cog_gamepad_layout_state state = apply(&mapping, &device);
    CHECK_EQ_INT(0, count_buttons_down(&state));
    CHECK_EQ_FLOAT(0, state.axes[COG_GAMEPAD_LEFT_X], 0);
}

static void check_guid(cog_gamepad_guid guid, const uint8_t expected[16]) {
    for (int i = 0; i < 16; i++) CHECK_EQ_UINT(expected[i], guid.bytes[i]);
}

TEST(gamepad_mapping_a_guid_is_built_as_sdl_builds_it) {
    // SDL_crc16 is CRC-16/ARC, whose check value for "123456789" is 0xBB3D.
    check_guid(cog_gamepad_make_guid(3, 0x045e, 0x028e, 0x0114, "123456789"),
               (const uint8_t[16]){0x03, 0, 0x3d, 0xbb, 0x5e, 0x04, 0, 0, 0x8e, 0x02, 0, 0, 0x14, 0x01, 0, 0});
    // The CRC of nothing is 0.
    check_guid(cog_gamepad_make_guid(0x0005, 0x1234, 0, 0xabcd, nullptr),
               (const uint8_t[16]){0x05, 0, 0, 0, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0xcd, 0xab, 0, 0});
    // Without a vendor, the name's first 11 bytes instead.
    check_guid(cog_gamepad_make_guid(0x0019, 0, 0x5678, 1, "Wireless Gamepad"),
               (const uint8_t[16]){0x19, 0, 0x73, 0x74, 'W', 'i', 'r', 'e', 'l', 'e', 's', 's', ' ', 'G', 'a', 0});
    check_guid(cog_gamepad_make_guid(0x0019, 0, 0, 0, "Pad"),
               (const uint8_t[16]){0x19, 0, 0x28, 0x6a, 'P', 'a', 'd', 0, 0, 0, 0, 0, 0, 0, 0, 0});
}

TEST(gamepad_mapping_a_version_no_line_has_still_finds_its_pads_line) {
    cog_gamepad_mapping found, line;
    CHECK(cog_gamepad_find_mapping(cog_gamepad_make_guid(3, 0x045e, 0x028e, 0x7777, "Some X-Box 360 pad"), &found));
    CHECK(found.guid.bytes[4] == 0x5e && found.guid.bytes[5] == 0x04 && found.guid.bytes[8] == 0x8e);

    // Ignoring the version comes only after the exact version.
    static const char text[] = "03000000010000000200000001000000,One,a:b1,platform:Linux\n"
                               "03000000010000000200000002000000,Two,a:b2,platform:Linux\n";
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", cog_gamepad_make_guid(3, 1, 2, 2, "x"), &found));
    line = parse("03000000010000000200000002000000,Two,a:b2,platform:Linux", "Linux");
    CHECK(is_same_mapping(&line, &found));
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", cog_gamepad_make_guid(3, 1, 2, 9, "x"), &found));
    line = parse("03000000010000000200000001000000,One,a:b1,platform:Linux", "Linux");
    CHECK(is_same_mapping(&line, &found));
    // A GUID without a vendor and product has no version to ignore.
    CHECK(!cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", cog_gamepad_make_guid(3, 1, 0, 9, "x"), &found));
}

TEST(gamepad_mapping_a_line_with_the_names_crc_comes_before_one_without_and_one_with_another_never) {
    cog_gamepad_guid guid = cog_gamepad_make_guid(3, 1, 2, 3, "123456789"); // CRC 0xBB3D
    static const char text[] = "03000000010000000200000003000000,Other,a:b3,crc:1234,platform:Linux\n"
                               "03000000010000000200000003000000,Any,a:b2,platform:Linux\n"
                               "03000000010000000200000003000000,Named,a:b1,crc:bb3d,platform:Linux\n";
    cog_gamepad_mapping found;
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", guid, &found));
    CHECK_EQ_UINT(0xbb3d, found.crc);
    CHECK_EQ_UINT(1, found.buttons[COG_GAMEPAD_SOUTH].index);
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", cog_gamepad_make_guid(3, 1, 2, 3, "Other name"),
                                      &found));
    CHECK_EQ_UINT(0, found.crc);
    CHECK_EQ_UINT(2, found.buttons[COG_GAMEPAD_SOUTH].index);
    // Only lines of another CRC: none maps it.
    static const char named[] = "03000000010000000200000003000000,Other,a:b3,crc:1234,platform:Linux\n";
    CHECK(!cog_gamepad_find_mapping_in(named, sizeof named - 1, "Linux", guid, &found));
}

TEST(gamepad_mapping_the_xinput_line_maps_only_an_xinput_device_no_other_line_maps) {
    static const char text[] = "xinput,XInput Controller,a:b0,platform:Linux\n"
                               "03000000010000000200000003000000,Pad,a:b4,platform:Linux\n";
    cog_gamepad_guid guid = cog_gamepad_make_guid(3, 9, 9, 9, "x");
    cog_gamepad_mapping found;
    CHECK(!cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", guid, &found));
    guid.bytes[14] = 'x';
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", guid, &found));
    CHECK(found.xinput);
    guid = cog_gamepad_make_guid(3, 1, 2, 3, "x");
    guid.bytes[14] = 'x';
    // Byte 14 is part of the GUID, so the pad's own line does not match it: the xinput line does.
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", guid, &found));
    CHECK(found.xinput);
    guid.bytes[14] = 0;
    CHECK(cog_gamepad_find_mapping_in(text, sizeof text - 1, "Linux", guid, &found));
    CHECK(!found.xinput);
}

TEST(gamepad_mapping_of_two_lines_differing_in_a_button_labels_hint_the_positional_one_is_taken) {
    // A Nintendo layout: A, the right face button, is b0; B, the bottom one, b1.
    static const char labelled[] = "03000000010000000200000003000000,Switch Pad,a:b0,b:b1,"
                                   "hint:SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,platform:Linux";
    static const char positional[] = "03000000010000000200000003000000,Switch Pad,a:b1,b:b0,"
                                     "hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,platform:Linux";
    cog_gamepad_mapping mapping;
    CHECK_EQ_INT(COG_GAMEPAD_LINE_OTHER, cog_gamepad_parse_line(labelled, strlen(labelled), "Linux", &mapping));
    CHECK_EQ_INT(COG_GAMEPAD_LINE_MAPPING, cog_gamepad_parse_line(positional, strlen(positional), "Linux", &mapping));

    char text[512];
    for (int order = 0; order < 2; order++) {
        snprintf(text, sizeof text, "%s\n%s\n", order ? positional : labelled, order ? labelled : positional);
        cog_gamepad_mapping found;
        CHECK(cog_gamepad_find_mapping_in(text, strlen(text), "Linux", cog_gamepad_make_guid(3, 1, 2, 3, ""), &found));
        raw_device device = {};
        device.buttons[1] = true; // the bottom face button
        cog_gamepad_layout_state state = apply(&found, &device);
        CHECK(state.buttons[COG_GAMEPAD_SOUTH]);
        CHECK_EQ_INT(1, count_buttons_down(&state));
    }

    // Any other hint reads its default, and ! negates it.
    static const char *const others[][2] = {
        {"hint:SDL_OTHER:=1", "kept"},
        {"hint:SDL_OTHER:=0", ""},
        {"hint:SDL_OTHER", ""},
        {"hint:!SDL_OTHER", "kept"},
        {"hint:!SDL_OTHER:=1", ""},
    };
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
        snprintf(text, sizeof text, "03000000010000000200000003000000,Pad,a:b0,%s,platform:Linux", others[i][0]);
        CHECK_EQ_INT(*others[i][1] ? COG_GAMEPAD_LINE_MAPPING : COG_GAMEPAD_LINE_OTHER,
                     cog_gamepad_parse_line(text, strlen(text), "Linux", &mapping));
    }
}

TEST(gamepad_mapping_comments_other_platforms_and_malformed_lines_are_skipped_without_stopping_those_after) {
    static const char *const others[] = {
        "",
        "# Linux",
        "#03000000010000000200000003000000,Commented,a:b0,platform:Linux",
        "03000000010000000200000003000000,Windows Pad,a:b0,platform:Windows",
        "03000000010000000200000003000000,Mac Pad,a:b0,platform:Mac OS X",
        "03000000010000000200000003000000,Nowhere Pad,a:b0",
        "03000000010000000200000003000000",
        "03000000010000000200000003000000,Prefix Pad,a:b0,platform:Linuxish",
    };
    static const char *const malformed[] = {
        "0300000001000000020000000300000,Short GUID,a:b0,platform:Linux",
        "0300000001000000020000000300000g,Not hex,a:b0,platform:Linux",
        "03000000010000000200000003000000,Bad input,a:q0,platform:Linux",
        "03000000010000000200000003000000,No index,a:b,platform:Linux",
        "03000000010000000200000003000000,Big index,a:b256,platform:Linux",
        "03000000010000000200000003000000,Half button,a:+b0,platform:Linux",
        "03000000010000000200000003000000,Inverted hat,dpup:h0.1~,platform:Linux",
        "03000000010000000200000003000000,No hat bit,dpup:h0,platform:Linux",
        "03000000010000000200000003000000,Trailing,leftx:a0x,platform:Linux",
        "03000000010000000200000003000000,No colon,a,platform:Linux",
        "03000000010000000200000003000000,Bad CRC,a:b0,crc:xyz,platform:Linux",
    };
    char text[8192] = "";
    cog_gamepad_mapping mapping;
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
        CHECK_EQ_INT(COG_GAMEPAD_LINE_OTHER, cog_gamepad_parse_line(others[i], strlen(others[i]), "Linux", &mapping));
        strcat(strcat(text, others[i]), "\n");
    }
    for (size_t i = 0; i < sizeof malformed / sizeof *malformed; i++) {
        if (cog_gamepad_parse_line(malformed[i], strlen(malformed[i]), "Linux", &mapping) != COG_GAMEPAD_LINE_MALFORMED)
            CHECK_EQ_STR("a malformed line", malformed[i]);
        strcat(strcat(text, malformed[i]), "\r\n");
    }
    // Fields cog drops, unknown ones and an empty one parse, with ASCII case ignored in names.
    strcat(text, "03000000010000000200000003000000,Pad,misc1:b9,paddle1:b10,touchpad:b11,type:xbox,,a:b5,"
                 "PLATFORM:linux");
    cog_gamepad_mapping found;
    CHECK(cog_gamepad_find_mapping_in(text, strlen(text), "Linux", cog_gamepad_make_guid(3, 1, 2, 3, ""), &found));
    CHECK_EQ_INT(COG_GAMEPAD_INPUT_BUTTON, found.buttons[COG_GAMEPAD_SOUTH].kind);
    CHECK_EQ_UINT(5, found.buttons[COG_GAMEPAD_SOUTH].index);
}

TEST(gamepad_mapping_every_line_of_the_embedded_database_for_the_platform_parses) {
    size_t size;
    const char *text = cog_gamepad_database(&size), *end = text + size;
    char platform_field[32];
    snprintf(platform_field, sizeof platform_field, "platform:%s,", COG_GAMEPAD_PLATFORM);
    int mappings = 0;
    for (const char *line = text; line < end;) {
        const char *newline = memchr(line, '\n', (size_t)(end - line)), *line_end = newline ? newline : end;
        cog_gamepad_mapping mapping;
        size_t length = (size_t)(line_end - line);
        cog_gamepad_line_kind kind = cog_gamepad_parse_line(line, length, COG_GAMEPAD_PLATFORM, &mapping);
        char copy[1024];
        snprintf(copy, sizeof copy, "%.*s", (int)length, line);
        if (strstr(copy, platform_field)) {
            if (kind != COG_GAMEPAD_LINE_MAPPING) CHECK_EQ_STR("a mapping", copy);
            mappings++;
        } else {
            CHECK_EQ_INT(COG_GAMEPAD_LINE_OTHER, kind);
        }
        line = newline ? newline + 1 : end;
    }
    CHECK(mappings > 500);

    // A GUID no line lists finds no mapping.
    cog_gamepad_mapping found;
    CHECK(!cog_gamepad_find_mapping(cog_gamepad_make_guid(3, 0xfeed, 0xbeef, 1, "No such pad"), &found));
    CHECK(!cog_gamepad_find_mapping((cog_gamepad_guid){}, &found));
}

#endif
