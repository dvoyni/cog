// Steam's keyboard beside the field being edited, over the text input it wraps (architecture.md, Steam). It types
// ordinary key presses, so its text arrives through what is wrapped.

#include "storefront/steam/steam.h"
#include "cog.h"

// Steam's modes of its keyboard, as it numbers them.
enum { mode_several_lines = 1, mode_email = 2, mode_numbers = 3 };

static const cog_text_input_api *wrapped;
static cog_text_input_api api;   // wrapped's, but for the calls that ask for the keyboard

// What the next frame asks of Steam. Under Steam's lock.
static struct {
    bool is_asked;
    bool is_area_awaited;  // text input was turned on, and no area given since
    cog_text_input kind;   // COG_TEXT_INPUT_OFF dismisses the keyboard
    cog_rect area;         // the last given, whenever that was: what Steam was asked with, once a frame has asked
} request;

static void set_text_input(cog_text_input kind) {
    wrapped->set_text_input(kind);
    // No kind at all: what is wrapped has failed the call.
    if ((unsigned)kind > COG_TEXT_INPUT_PASSWORD) return;
    cog_steam_lock();
    request.is_asked = true;
    request.is_area_awaited = kind != COG_TEXT_INPUT_OFF;
    request.kind = kind;
    cog_steam_unlock();
}

static bool is_same_area(cog_rect one, cog_rect other) {
    return one.x == other.x && one.y == other.y && one.w == other.w && one.h == other.h;
}

// The first area since text input was turned on asks again where a frame fell between the two, and so asked with an area
// given before; a later one, as the caret or the field moves, asks nothing.
static void set_text_input_area(cog_rect area, float caret_x) {
    wrapped->set_text_input_area(area, caret_x);
    cog_steam_lock();
    if (request.is_area_awaited && !is_same_area(area, request.area)) request.is_asked = true;
    request.is_area_awaited = false;
    request.area = area;
    cog_steam_unlock();
}

static int choose_mode(cog_text_input kind) {
    switch (kind) {
    case COG_TEXT_INPUT_EMAIL: return mode_email;
    case COG_TEXT_INPUT_NUMBER: return mode_numbers;
    // Decimal too, since Valve does not say whether the numbers' keys have a decimal point.
    default: return mode_several_lines;
    }
}

void cog_steam_update_keyboard(void) {
    cog_steam_lock();
    if (request.is_asked && request.kind == COG_TEXT_INPUT_OFF) {
        cog_steam.SteamAPI_ISteamUtils_DismissFloatingGamepadTextInput(cog_steam.utils);
    } else if (request.is_asked) {
        // False but on a Steam Deck and in Big Picture, which is no failure.
        cog_rect area = request.area;
        cog_steam.SteamAPI_ISteamUtils_ShowFloatingGamepadTextInput(cog_steam.utils, choose_mode(request.kind),
                                                                    (int)area.x, (int)area.y, (int)area.w, (int)area.h);
    }
    request.is_asked = false;
    cog_steam_unlock();
}

static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_TEXT_INPUT_API_VERSION;
    return &api;
}

void cog_steam_register_text_input(void) {
    // With no text input of this version, what is there stays as it is.
    wrapped = cog_text_input_api_get();
    if (!wrapped) return;
    api = *wrapped;
    api.set_text_input = set_text_input;
    api.set_text_input_area = set_text_input_area;
    cog_api_register(COG_TEXT_INPUT_API, construct_api, nullptr);
}
