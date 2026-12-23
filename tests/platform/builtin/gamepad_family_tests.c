// Which family a gamepad belongs to, through platform's private headers: by its vendor, then its name, and by each
// browser's form of the Gamepad API's id, on every system; and on Windows and Linux the pads behind Steam Input's
// virtual ones, from a file of the tests' own (architecture.md, Input). What each backend tells of a pad is tested with
// that backend. Real pads are checked by hand through docs/checklist.md.

// setenv, unsetenv and getpid, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "platform/builtin/platform.h"

static const char *const family_names[COG_GAMEPAD_FAMILY_COUNT] = {"unknown", "xbox", "playstation", "switch",
                                                                    "steam"};

TEST(a_gamepads_vendor_tells_its_family_before_its_name) {
    static const struct {
        uint16_t vendor, product;
        const char *name;
        cog_gamepad_family family;
    } pads[] = {
        {0x045e, 0x0b13, "Pad", COG_GAMEPAD_FAMILY_XBOX},
        {0x054c, 0x0ce6, "Wireless Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {0x057e, 0x2009, "Pad", COG_GAMEPAD_FAMILY_SWITCH},
        {0x28de, 0x1205, "Pad", COG_GAMEPAD_FAMILY_STEAM},
        {0x054c, 0x0ce6, "Xbox Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        // Steam Input's virtual pad stands in as an Xbox one, whatever its name.
        {0x28de, 0x11ff, "Pad", COG_GAMEPAD_FAMILY_XBOX},
        // Another maker's pad is told by its name alone.
        {0x0f0d, 0x0092, "HORI Pokken Tournament DX Pro Pad for Nintendo Switch", COG_GAMEPAD_FAMILY_SWITCH},
        {0x2dc8, 0x6101, "8BitDo SN30 Pro", COG_GAMEPAD_FAMILY_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof pads / sizeof pads[0]; i++)
        CHECK_EQ_STR(family_names[pads[i].family],
                     family_names[cog_gamepad_find_family(pads[i].vendor, pads[i].product, pads[i].name)]);
}

TEST(a_gamepads_name_tells_its_family_where_no_vendor_does_and_no_known_word_leaves_it_unknown) {
    static const struct {
        const char *name;
        cog_gamepad_family family;
    } pads[] = {
        {"Steam Deck Controller", COG_GAMEPAD_FAMILY_STEAM},
        {"Steam Controller", COG_GAMEPAD_FAMILY_STEAM},
        {"PLAYSTATION(R)3 Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"DUALSHOCK 4 Wireless Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"DualSense Wireless Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"PS5 Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"Nintendo Switch Joy-Con (L/R)", COG_GAMEPAD_FAMILY_SWITCH},
        {"Joy-Con (L)", COG_GAMEPAD_FAMILY_SWITCH},
        {"Pro Controller", COG_GAMEPAD_FAMILY_SWITCH},
        {"Xbox Wireless Controller", COG_GAMEPAD_FAMILY_XBOX},
        {"PDP Xbox Pro Controller", COG_GAMEPAD_FAMILY_XBOX},
        {"Microsoft X-Box 360 pad", COG_GAMEPAD_FAMILY_XBOX},
        {"XInput Wheel", COG_GAMEPAD_FAMILY_XBOX},
        // GameController's categories, which macOS and iOS give in place of a vendor.
        {"DualShock 4", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"DualSense", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"Xbox One", COG_GAMEPAD_FAMILY_XBOX},
        {"Switch Pro Controller", COG_GAMEPAD_FAMILY_SWITCH},
        {"Nintendo Switch JoyCon (L/R)", COG_GAMEPAD_FAMILY_SWITCH},
        {"MFi", COG_GAMEPAD_FAMILY_UNKNOWN},
        {"Wireless Controller", COG_GAMEPAD_FAMILY_UNKNOWN},
        {"", COG_GAMEPAD_FAMILY_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof pads / sizeof pads[0]; i++)
        CHECK_EQ_STR(family_names[pads[i].family], family_names[cog_gamepad_find_family(0, 0, pads[i].name)]);
}

TEST(a_browsers_id_tells_the_family_by_the_vendor_each_browser_writes_in_it_else_by_its_name) {
    static const struct {
        const char *id;
        cog_gamepad_family family;
    } pads[] = {
        // Chrome's.
        {"Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 09cc)", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"Pad (Vendor: 057e Product: 2009)", COG_GAMEPAD_FAMILY_SWITCH},
        {"Microsoft X-Box 360 pad 0 (STANDARD GAMEPAD Vendor: 28de Product: 11ff)", COG_GAMEPAD_FAMILY_XBOX},
        {"Xbox 360 Controller (XInput STANDARD GAMEPAD)", COG_GAMEPAD_FAMILY_XBOX},
        {"DualSense (STANDARD GAMEPAD)", COG_GAMEPAD_FAMILY_PLAYSTATION},
        // Firefox's.
        {"054c-0ce6-Wireless Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"xinput", COG_GAMEPAD_FAMILY_XBOX},
        // Safari's, unpadded, and by GameController's name.
        {"54c-9cc-Wireless Controller", COG_GAMEPAD_FAMILY_PLAYSTATION},
        {"45E-28E-Controller", COG_GAMEPAD_FAMILY_XBOX},
        {"DUALSHOCK 4 Wireless Controller Extended Gamepad", COG_GAMEPAD_FAMILY_PLAYSTATION},
        // No ids after all.
        {"Pad (Vendor: none)", COG_GAMEPAD_FAMILY_UNKNOWN},
        {"54c-Wireless Controller", COG_GAMEPAD_FAMILY_UNKNOWN},
        {"054c", COG_GAMEPAD_FAMILY_UNKNOWN},
        {"", COG_GAMEPAD_FAMILY_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof pads / sizeof pads[0]; i++)
        CHECK_EQ_STR(family_names[pads[i].family], family_names[cog_gamepad_find_family_of_web_id(pads[i].id)]);
}

#if defined(COG_GAMEPAD_PLATFORM)

#include "platform/builtin/steam_info.h"
#include "run.h"

static const char *steam_family(int32_t steam_slot) {
    return family_names[cog_steam_gamepad_find_family(steam_slot)];
}

TEST_CHILD(reads_steams_file) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_steam_info();
    write_steam_info("[slot 0]\r\nname=DualSense Wireless Controller\r\nVID=0x054c\r\nPID=0x0ce6\r\ntype=ps5\r\n"
                     "handle=0x1\r\n\r\n[slot 1]\r\nname=Steam Deck Controller\r\nVID=0x28de\r\nPID=0x1205\r\n"
                     "[slot 3]\nname=Nintendo Switch Pro Controller\n[slot 4]\nname=8BitDo SN30\n"
                     "VID=0x2dc8\nPID=0x6101");
    // The file wins over the machine: a DualSense on a Deck is a DualSense.
    set_steam_variable("SteamDeck", "1");
    CHECK_EQ_STR("playstation", steam_family(0));
    CHECK_EQ_STR("steam", steam_family(1));
    CHECK_EQ_STR("switch", steam_family(3));
    CHECK_EQ_STR("unknown", steam_family(4));
}

TEST(a_steam_virtual_gamepad_is_of_the_family_of_the_pad_steams_file_names_in_its_slot) {
    struct test_child child;
    SPAWN(reads_steams_file, &child);
    check_child(&child);
}

// Each guessed as Xbox's, and on a Steam Deck as Steam's.
static void check_guess(int32_t steam_slot) {
    set_steam_variable("SteamDeck", nullptr);
    CHECK_EQ_STR("xbox", steam_family(steam_slot));
    set_steam_variable("SteamDeck", "0");
    CHECK_EQ_STR("xbox", steam_family(steam_slot));
    set_steam_variable("SteamDeck", "1");
    CHECK_EQ_STR("steam", steam_family(steam_slot));
}

TEST_CHILD(guesses_without_steams_file) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_steam_info();
    check_guess(0); // no file
    static const char *const texts[] = {
        "",
        "[slot 1]\nname=DualSense\nVID=0x054c\nPID=0x0ce6\n",  // another slot's
        "name=DualSense\nVID=0x054c\n[slot 1]\n",              // no slot's
        "[slot 0]\n[slot 1]\nVID=0x054c\n",                    // an entry naming no pad
        "[slot 0]\nVID\nname\nVID=Sony\n=\n",                  // malformed
        "[slot zero]\nVID=0x054c\n",
        "\x7f\x45\x4c\x46\x01\n\n\r",
    };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        write_steam_info(texts[i]);
        check_guess(0);
    }
    write_steam_info("[slot 0]\nVID=0x054c\n");
    check_guess(-1); // the slot not known
    set_steam_variable("SteamVirtualGamepadInfo", nullptr);
    check_guess(0);
}

TEST(a_steam_virtual_gamepad_the_file_does_not_place_is_steams_on_a_steam_deck_and_xboxs_elsewhere) {
    struct test_child child;
    SPAWN(guesses_without_steams_file, &child);
    check_child(&child);
}

#endif
