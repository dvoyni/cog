// The web's keyboard: keys by their KeyboardEvent.code whatever their key, every cog_key reached from some code, a
// code with none ignored, a repeat never a press and a tap between two updates never lost; labels from the browser's
// layout map, or the US names without one; and text from the hidden input text input focuses, a composition's only
// at compositionend, Enter staying a key, and none once text input is off, which gives focus back to the canvas; and
// Chromium's real composition, driven through DevTools' Input.imeSetComposition, read with its caret, its keys
// withheld and committed as text input goes off, with the hidden input at the candidate area (api.md, Input;
// architecture.md, Input). cog_test_run runs once per page, so each test runs its body in a child, on a fake
// surface, so no GPU device is made; the page's events are dispatched by the body's scripts.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "input_events.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// The key the updates watch, set by the body.
static cog_key watched_key = COG_KEY_W;

// What the last update read.
static struct {
    bool down, pressed, released, repeated; // the watched key's
    int pressed_count;                      // of every key
    cog_key first_pressed;                  // COG_KEY_UNKNOWN when none was
    char text[64];
    char composition[64]; // its text quoted and its selection as start-end
    char events[512];     // the ordered events, as input_events.h words them
    char label_q[16], label_y[16], label_1[16], label_backslash[16], label_f1[16];
} read_in_update;

static void copy_label(char out[16], cog_key key) {
    snprintf(out, 16, "%s", platform_api->key_get_label(key));
}

static void update_reading(void *) {
    read_in_update.down = platform_api->is_key_down(watched_key);
    read_in_update.pressed = platform_api->is_key_pressed(watched_key);
    read_in_update.released = platform_api->is_key_released(watched_key);
    read_in_update.repeated = platform_api->is_key_repeated(watched_key);
    read_in_update.pressed_count = 0;
    read_in_update.first_pressed = COG_KEY_UNKNOWN;
    for (cog_key key = COG_KEY_UNKNOWN; key < COG_KEY_COUNT; key++) {
        if (!platform_api->is_key_pressed(key)) continue;
        if (!read_in_update.pressed_count++) read_in_update.first_pressed = key;
    }
    snprintf(read_in_update.text, sizeof read_in_update.text, "%s", text_input_api->get_text_input());
    cog_text_composition composition = text_input_api->get_text_composition();
    snprintf(read_in_update.composition, sizeof read_in_update.composition, "\"%s\" %u-%u", composition.text,
             composition.selection_start, composition.selection_end);
    describe_input_events(read_in_update.events, sizeof read_in_update.events);
    copy_label(read_in_update.label_q, COG_KEY_Q);
    copy_label(read_in_update.label_y, COG_KEY_Y);
    copy_label(read_in_update.label_1, COG_KEY_1);
    copy_label(read_in_update.label_backslash, COG_KEY_BACKSLASH);
    copy_label(read_in_update.label_f1, COG_KEY_F1);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Calls the checks a body makes, its payload; the checks return early as one fails.
static int body_checking(void *payload) {
    ((void (*)(void))payload)();
    return 0;
}

// A fake surface and the update reading, then checks called from the body, on a 320 by 240 canvas.
static int run_windowed(void (*checks)(void)) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_reading, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_checking, (void *)checks);
}

#define SKIP_WITHOUT_WEBGPU()                                                                                          \
    do {                                                                                                               \
        if (!test_web_run_script("return navigator.gpu !== undefined"))                                                \
            SKIP("the browser has no WebGPU, which the canvas needs");                                                 \
    } while (0)

// Dispatches a keydown, or a keyup, of code typing key on the element focused, which bubbles to the page's window,
// as the browser's own would; a repeat where repeat.
static void dispatch_key(const char *type, const char *code, const char *key, bool repeat) {
    char script[256];
    snprintf(script, sizeof script,
             "document.activeElement.dispatchEvent(new KeyboardEvent('%s', "
             "{code: '%s', key: '%s', repeat: %s, bubbles: true}));",
             type, code, key, repeat ? "true" : "false");
    test_web_run_script(script);
}

// keydown and keyup of KeyW typing z, as on AZERTY: COG_KEY_W goes down, then up.

static void check_reading_the_code(void) {
    platform_api->test_step();
    dispatch_key("keydown", "KeyW", "z", false);
    platform_api->test_step();
    CHECK(read_in_update.down);
    CHECK(read_in_update.pressed);
    CHECK_EQ_INT(1, read_in_update.pressed_count);
    dispatch_key("keyup", "KeyW", "z", false);
    platform_api->test_step();
    CHECK(!read_in_update.down);
    CHECK(read_in_update.released);
}

TEST_CHILD(web_keyboard_reads_the_code) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_reading_the_code));
}

TEST(on_the_web_a_key_is_its_code_whatever_its_key_types) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_reads_the_code, &child);
    check_child(&child);
}

// Each code UI Events names for a key cog has, dispatched alone, presses that key alone; together they reach every
// cog_key but COG_KEY_UNKNOWN. A code cog has no key for presses none.

static const struct {
    const char *code;
    cog_key key;
} codes[] = {
    {"KeyA", COG_KEY_A}, {"KeyB", COG_KEY_B}, {"KeyC", COG_KEY_C}, {"KeyD", COG_KEY_D}, {"KeyE", COG_KEY_E},
    {"KeyF", COG_KEY_F}, {"KeyG", COG_KEY_G}, {"KeyH", COG_KEY_H}, {"KeyI", COG_KEY_I}, {"KeyJ", COG_KEY_J},
    {"KeyK", COG_KEY_K}, {"KeyL", COG_KEY_L}, {"KeyM", COG_KEY_M}, {"KeyN", COG_KEY_N}, {"KeyO", COG_KEY_O},
    {"KeyP", COG_KEY_P}, {"KeyQ", COG_KEY_Q}, {"KeyR", COG_KEY_R}, {"KeyS", COG_KEY_S}, {"KeyT", COG_KEY_T},
    {"KeyU", COG_KEY_U}, {"KeyV", COG_KEY_V}, {"KeyW", COG_KEY_W}, {"KeyX", COG_KEY_X}, {"KeyY", COG_KEY_Y},
    {"KeyZ", COG_KEY_Z}, {"Digit0", COG_KEY_0}, {"Digit1", COG_KEY_1}, {"Digit2", COG_KEY_2},
    {"Digit3", COG_KEY_3}, {"Digit4", COG_KEY_4}, {"Digit5", COG_KEY_5}, {"Digit6", COG_KEY_6},
    {"Digit7", COG_KEY_7}, {"Digit8", COG_KEY_8}, {"Digit9", COG_KEY_9}, {"F1", COG_KEY_F1}, {"F2", COG_KEY_F2},
    {"F3", COG_KEY_F3}, {"F4", COG_KEY_F4}, {"F5", COG_KEY_F5}, {"F6", COG_KEY_F6}, {"F7", COG_KEY_F7},
    {"F8", COG_KEY_F8}, {"F9", COG_KEY_F9}, {"F10", COG_KEY_F10}, {"F11", COG_KEY_F11}, {"F12", COG_KEY_F12},
    {"Escape", COG_KEY_ESCAPE}, {"Enter", COG_KEY_ENTER}, {"Tab", COG_KEY_TAB}, {"Backspace", COG_KEY_BACKSPACE},
    {"Space", COG_KEY_SPACE}, {"Insert", COG_KEY_INSERT}, {"Delete", COG_KEY_DELETE}, {"Home", COG_KEY_HOME},
    {"End", COG_KEY_END}, {"PageUp", COG_KEY_PAGE_UP}, {"PageDown", COG_KEY_PAGE_DOWN},
    {"ArrowLeft", COG_KEY_LEFT}, {"ArrowRight", COG_KEY_RIGHT}, {"ArrowUp", COG_KEY_UP}, {"ArrowDown", COG_KEY_DOWN},
    {"Backquote", COG_KEY_GRAVE}, {"Minus", COG_KEY_MINUS}, {"Equal", COG_KEY_EQUAL},
    {"BracketLeft", COG_KEY_LEFT_BRACKET}, {"BracketRight", COG_KEY_RIGHT_BRACKET}, {"Backslash", COG_KEY_BACKSLASH},
    {"IntlBackslash", COG_KEY_INTL_BACKSLASH}, {"Semicolon", COG_KEY_SEMICOLON}, {"Quote", COG_KEY_APOSTROPHE},
    {"Comma", COG_KEY_COMMA}, {"Period", COG_KEY_PERIOD}, {"Slash", COG_KEY_SLASH},
    {"ShiftLeft", COG_KEY_LEFT_SHIFT}, {"ShiftRight", COG_KEY_RIGHT_SHIFT}, {"ControlLeft", COG_KEY_LEFT_CTRL},
    {"ControlRight", COG_KEY_RIGHT_CTRL}, {"AltLeft", COG_KEY_LEFT_ALT}, {"AltRight", COG_KEY_RIGHT_ALT},
    {"MetaLeft", COG_KEY_LEFT_SUPER}, {"MetaRight", COG_KEY_RIGHT_SUPER}, {"OSLeft", COG_KEY_LEFT_SUPER},
    {"OSRight", COG_KEY_RIGHT_SUPER}, {"ContextMenu", COG_KEY_MENU}, {"CapsLock", COG_KEY_CAPS_LOCK},
    {"NumLock", COG_KEY_NUM_LOCK}, {"ScrollLock", COG_KEY_SCROLL_LOCK}, {"PrintScreen", COG_KEY_PRINT_SCREEN},
    {"Pause", COG_KEY_PAUSE}, {"Numpad0", COG_KEY_KP_0}, {"Numpad1", COG_KEY_KP_1}, {"Numpad2", COG_KEY_KP_2},
    {"Numpad3", COG_KEY_KP_3}, {"Numpad4", COG_KEY_KP_4}, {"Numpad5", COG_KEY_KP_5}, {"Numpad6", COG_KEY_KP_6},
    {"Numpad7", COG_KEY_KP_7}, {"Numpad8", COG_KEY_KP_8}, {"Numpad9", COG_KEY_KP_9},
    {"NumpadDecimal", COG_KEY_KP_DECIMAL}, {"NumpadDivide", COG_KEY_KP_DIVIDE},
    {"NumpadMultiply", COG_KEY_KP_MULTIPLY}, {"NumpadSubtract", COG_KEY_KP_SUBTRACT}, {"NumpadAdd", COG_KEY_KP_ADD},
    {"NumpadEnter", COG_KEY_KP_ENTER},
};

static void check_every_code(void) {
    bool reached[COG_KEY_COUNT] = {};
    platform_api->test_step();
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) {
        dispatch_key("keydown", codes[i].code, "", false);
        dispatch_key("keyup", codes[i].code, "", false);
        platform_api->test_step();
        CHECK_EQ_INT(1, read_in_update.pressed_count);
        CHECK_EQ_INT(codes[i].key, read_in_update.first_pressed);
        reached[codes[i].key] = true;
    }
    for (cog_key key = COG_KEY_A; key < COG_KEY_COUNT; key++) CHECK(reached[key]);
    for (const char *const *code = (const char *const[]){"F13", "Fn", "Lang1", "AudioVolumeUp", "", nullptr}; *code;
         code++) {
        dispatch_key("keydown", *code, "", false);
        dispatch_key("keyup", *code, "", false);
    }
    platform_api->test_step();
    CHECK_EQ_INT(0, read_in_update.pressed_count);
}

TEST_CHILD(web_keyboard_reads_every_code) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_every_code));
}

TEST(on_the_web_every_cog_key_is_reached_from_its_code_and_a_code_with_none_is_ignored) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_reads_every_code, &child);
    check_child(&child);
}

// A keydown the browser marks as a repeat is no press, whether the key is held or not, but reads repeated; a press and
// release between two updates read pressed and released, not down.

static void check_repeating_and_tapping(void) {
    platform_api->test_step();
    dispatch_key("keydown", "KeyW", "w", false);
    platform_api->test_step();
    CHECK(read_in_update.pressed);
    CHECK(!read_in_update.repeated);
    dispatch_key("keydown", "KeyW", "w", true);
    dispatch_key("keydown", "KeyW", "w", true);
    platform_api->test_step();
    CHECK(read_in_update.down);
    CHECK(!read_in_update.pressed);
    CHECK(read_in_update.repeated);
    dispatch_key("keyup", "KeyW", "w", false);
    platform_api->test_step();
    CHECK(!read_in_update.down);
    CHECK(read_in_update.released);
    CHECK(!read_in_update.repeated);
    dispatch_key("keydown", "KeyW", "w", false);
    dispatch_key("keyup", "KeyW", "w", false);
    platform_api->test_step();
    CHECK(read_in_update.pressed);
    CHECK(read_in_update.released);
    CHECK(!read_in_update.down);
    // A repeat of a key whose press the page never heard, as one held while the page gained focus, is no press.
    dispatch_key("keydown", "KeyW", "w", true);
    platform_api->test_step();
    CHECK(!read_in_update.pressed);
    CHECK(!read_in_update.down);
    CHECK(read_in_update.repeated);
}

TEST_CHILD(web_keyboard_repeats_and_taps) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_repeating_and_tapping));
}

TEST(on_the_web_a_repeat_is_no_press_and_a_tap_between_two_updates_reads_pressed_and_released) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_repeats_and_taps, &child);
    check_child(&child);
}

// Labels. The page's navigator.keyboard, put in place before cog_test_run, wraps the layout map in a getLayoutMap
// that tells window.cogLayoutRead once it has given it, which happens while a step waits for its frame: that step's
// frame hands the labels over and its update reads them.

// Steps until the layout map has been given, and no further.
static void step_until_the_layout_is_read(void) {
    do platform_api->test_step();
    while (!test_web_run_script("return window.cogLayoutRead === true;"));
}

// navigator.keyboard as a layout map of the entries given, a JavaScript array of [code, typed] pairs, which
// window.cogLayoutEntries holds and a test may change.
static void stub_layout_map(const char *entries) {
    char script[512];
    snprintf(script, sizeof script,
             "window.cogLayoutEntries = %s;"
             "Object.defineProperty(navigator, 'keyboard', {configurable: true, value: {"
             "  addEventListener() {},"
             "  getLayoutMap: async () => {"
             "    const layoutMap = new Map(window.cogLayoutEntries);"
             "    window.cogLayoutRead = true;"
             "    return layoutMap;"
             "  }}});",
             entries);
    test_web_run_script(script);
}

// Chromium's own layout map, for the machine's layout: Q, its label under the US layout, there; and where the
// machine's layout is another, what that layout types on it, upper-cased. A map refused gives the US label, Q.

static void check_the_browsers_layout(void) {
    step_until_the_layout_is_read();
    if (test_web_run_script("return window.cogLayoutKeyQ === undefined || window.cogLayoutKeyQ === 'q';")) {
        CHECK_EQ_STR("Q", read_in_update.label_q);
    } else {
        char script[128];
        snprintf(script, sizeof script, "return window.cogLayoutKeyQ.toUpperCase() === '%s';",
                 read_in_update.label_q);
        CHECK(test_web_run_script(script));
    }
    CHECK_EQ_STR("F1", read_in_update.label_f1);
}

TEST_CHILD(web_keyboard_labels_from_the_browsers_layout) {
    cog_plugin_register_builtins();
    test_get_apis();
    if (!test_web_run_script("return navigator.keyboard?.getLayoutMap !== undefined;")) return;
    test_web_run_script("const keyboard = navigator.keyboard, getLayoutMap = keyboard.getLayoutMap.bind(keyboard);"
                        "keyboard.getLayoutMap = () => getLayoutMap().then("
                        "  (layoutMap) => { window.cogLayoutKeyQ = layoutMap.get('KeyQ');"
                        "                   window.cogLayoutRead = true; return layoutMap; },"
                        "  (error) => { window.cogLayoutRead = true; throw error; });");
    CHECK_EQ_INT(0, run_windowed(check_the_browsers_layout));
}

TEST(on_the_web_labels_come_from_chromiums_layout_map_q_under_the_us_layout) {
    SKIP_WITHOUT_WEBGPU();
    if (!test_web_run_script("return navigator.keyboard?.getLayoutMap !== undefined;"))
        SKIP("the browser has no keyboard layout map");
    struct test_child child;
    SPAWN(web_keyboard_labels_from_the_browsers_layout, &child);
    check_child(&child);
}

// A layout map stubbed as AZERTY: Q reads A, 1 reads &, upper-cased as on the cap only where that keeps one letter;
// a key it does not name keeps its US label, as does F1 whatever it says. The page gaining focus reads it again, here
// as QWERTZ, where Y reads Z.

static void check_a_stubbed_layout(void) {
    step_until_the_layout_is_read();
    CHECK_EQ_STR("A", read_in_update.label_q);
    CHECK_EQ_STR("&", read_in_update.label_1);
    CHECK_EQ_STR("Y", read_in_update.label_y);
    CHECK_EQ_STR("\\", read_in_update.label_backslash);
    CHECK_EQ_STR("F1", read_in_update.label_f1);
    test_web_run_script("window.cogLayoutRead = false;"
                        "window.cogLayoutEntries = [['KeyQ', 'q'], ['KeyY', 'z'], ['Backslash', 'ß']];"
                        "window.dispatchEvent(new Event('focus'));");
    step_until_the_layout_is_read();
    CHECK_EQ_STR("Q", read_in_update.label_q);
    CHECK_EQ_STR("Z", read_in_update.label_y);
    CHECK_EQ_STR("1", read_in_update.label_1);
    CHECK_EQ_STR("ß", read_in_update.label_backslash);
}

TEST_CHILD(web_keyboard_labels_from_a_stubbed_layout) {
    cog_plugin_register_builtins();
    test_get_apis();
    stub_layout_map("[['KeyQ', 'a'], ['KeyA', 'q'], ['KeyW', 'z'], ['KeyZ', 'w'], ['Digit1', '&'], ['F1', 'x']]");
    CHECK_EQ_INT(0, run_windowed(check_a_stubbed_layout));
}

TEST(on_the_web_labels_follow_a_layout_map_stubbed_as_azerty_and_are_read_again_on_focus) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_labels_from_a_stubbed_layout, &child);
    check_child(&child);
}

// No layout map: every key keeps its US label.

static void check_no_layout(void) {
    for (int i = 0; i < 3; i++) platform_api->test_step();
    CHECK_EQ_STR("Q", read_in_update.label_q);
    CHECK_EQ_STR("1", read_in_update.label_1);
}

TEST_CHILD(web_keyboard_labels_without_a_layout_map) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script("Object.defineProperty(navigator, 'keyboard', {configurable: true, value: undefined});");
    CHECK_EQ_INT(0, run_windowed(check_no_layout));
}

TEST(on_the_web_without_a_layout_map_keys_keep_their_us_labels) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_labels_without_a_layout_map, &child);
    check_child(&child);
}

// Text input.

// Whether the element focused is the hidden input, an input element of cog.js's.
static bool hidden_input_focused(void) {
    return test_web_run_script("return document.activeElement instanceof HTMLInputElement;");
}

// Dispatches an event of type, made by constructor with the fields given, a JavaScript object's, at the hidden input,
// the page's one input element.
static void dispatch_at_the_input(const char *constructor, const char *type, const char *fields) {
    char script[256];
    snprintf(script, sizeof script, "document.querySelector('input').dispatchEvent(new %s('%s', %s));", constructor,
             type, fields);
    test_web_run_script(script);
}

// On: the hidden input has focus from the next frame; an input of é types é; text inside an open composition types
// nothing until compositionend commits it.

static void check_typing(void) {
    platform_api->test_step();
    CHECK(!hidden_input_focused());
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    CHECK(hidden_input_focused());
    dispatch_at_the_input("InputEvent", "input", "{data: 'é', inputType: 'insertText'}");
    platform_api->test_step();
    CHECK_EQ_STR("é", read_in_update.text);
    dispatch_at_the_input("CompositionEvent", "compositionstart", "{data: ''}");
    dispatch_at_the_input("InputEvent", "input", "{data: 'に', inputType: 'insertCompositionText', isComposing: true}");
    platform_api->test_step();
    CHECK_EQ_STR("", read_in_update.text);
    dispatch_at_the_input("InputEvent", "input", "{data: '日本', inputType: 'insertCompositionText', isComposing: true}");
    platform_api->test_step();
    CHECK_EQ_STR("", read_in_update.text);
    dispatch_at_the_input("CompositionEvent", "compositionend", "{data: '日本'}");
    platform_api->test_step();
    CHECK_EQ_STR("日本", read_in_update.text);
    platform_api->test_step();
    CHECK_EQ_STR("", read_in_update.text);
}

TEST_CHILD(web_keyboard_types_text) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_typing));
}

TEST(on_the_web_text_input_types_the_hidden_inputs_text_and_a_composition_only_at_compositionend) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_types_text, &child);
    check_child(&child);
}

// Enter in the hidden input reads as COG_KEY_ENTER, never as text, whatever input event comes with it.

static void check_enter(void) {
    watched_key = COG_KEY_ENTER;
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    CHECK(hidden_input_focused());
    dispatch_key("keydown", "Enter", "Enter", false);
    dispatch_at_the_input("InputEvent", "input", "{data: '\\n', inputType: 'insertLineBreak'}");
    dispatch_key("keyup", "Enter", "Enter", false);
    platform_api->test_step();
    CHECK(read_in_update.pressed);
    CHECK(read_in_update.released);
    CHECK_EQ_STR("", read_in_update.text);
}

TEST_CHILD(web_keyboard_reads_enter_as_a_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_enter));
}

TEST(on_the_web_enter_in_the_hidden_input_is_a_key_never_text) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_reads_enter_as_a_key, &child);
    check_child(&child);
}

// Each kind gives the hidden input its inputmode and type from the next frame, changed while on too, the input keeping
// the focus; a password's type is password, so the keyboard neither suggests nor learns it.

// Whether the hidden input's inputmode and type are those given.
static bool hidden_input_is(const char *input_mode, const char *type) {
    char script[192];
    snprintf(script, sizeof script,
             "const input = document.querySelector('input'); return input.inputMode === '%s' && input.type === '%s';",
             input_mode, type);
    return test_web_run_script(script);
}

static void check_kinds(void) {
    static const struct {
        cog_text_input kind;
        const char *input_mode, *type;
    } kinds[] = {
        {COG_TEXT_INPUT_NUMBER, "numeric", "text"}, {COG_TEXT_INPUT_TEXT, "text", "text"},
        {COG_TEXT_INPUT_DECIMAL, "decimal", "text"}, {COG_TEXT_INPUT_EMAIL, "email", "text"},
        {COG_TEXT_INPUT_URL, "url", "text"},         {COG_TEXT_INPUT_PASSWORD, "text", "password"},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        text_input_api->set_text_input(kinds[i].kind);
        platform_api->test_step();
        CHECK(hidden_input_focused());
        CHECK(hidden_input_is(kinds[i].input_mode, kinds[i].type));
    }
}

TEST_CHILD(web_keyboard_follows_the_kind) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_kinds));
}

TEST(on_the_web_the_hidden_inputs_inputmode_and_type_follow_the_kind_changed_while_on_too) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_follows_the_kind, &child);
    check_child(&child);
}

// Off: the hidden input loses focus to the canvas from the next frame, and typing there, keys still read, gives no
// text, nor does a composition ending there.

static void check_turning_off(void) {
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    CHECK(hidden_input_focused());
    platform_api->test_step();
    CHECK(!hidden_input_focused());
    CHECK(test_web_run_script("return document.activeElement === document.querySelector('canvas');"));
    dispatch_at_the_input("CompositionEvent", "compositionend", "{data: 'に'}");
    dispatch_key("keydown", "KeyW", "w", false);
    dispatch_at_the_input("InputEvent", "input", "{data: 'w', inputType: 'insertText'}");
    platform_api->test_step();
    CHECK(read_in_update.pressed);
    CHECK_EQ_STR("", read_in_update.text);
}

TEST_CHILD(web_keyboard_stops_typing_once_off) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_turning_off));
}

TEST(on_the_web_text_input_off_gives_focus_back_to_the_canvas_and_typing_gives_no_text) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_stops_typing_once_off, &child);
    check_child(&child);
}

// Chromium's composition, set through DevTools as an IME sets it: each change read whole with its caret or range in
// UTF-8 bytes and listed; the Enter pressed while composing withheld, so no key reads pressed, and the commit, whose
// input event Chromium sends still composing, with the caret at its end, typed as text, ending the composition.

static void set_composition(const char *text, int start, int end) {
    char params[128];
    snprintf(params, sizeof params, "{\"text\": \"%s\", \"selectionStart\": %d, \"selectionEnd\": %d}", text, start,
             end);
    test_web_devtools("Input.imeSetComposition", params);
}

// Enter's keydown, as rawKeyDown, which types nothing, or its keyup, through DevTools.
static void devtools_enter(const char *type) {
    char params[128];
    snprintf(params, sizeof params,
             "{\"type\": \"%s\", \"key\": \"Enter\", \"code\": \"Enter\", \"windowsVirtualKeyCode\": 13}", type);
    test_web_devtools("Input.dispatchKeyEvent", params);
}

static void check_composing(void) {
    watched_key = COG_KEY_ENTER;
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    set_composition("にほん", 1, 1);
    platform_api->test_step();
    CHECK_EQ_STR("\"にほん\" 3-3", read_in_update.composition);
    CHECK_EQ_STR("composition \"にほん\" 3-3", read_in_update.events);
    CHECK_EQ_STR("", read_in_update.text);
    set_composition("日本", 0, 2);
    platform_api->test_step();
    CHECK_EQ_STR("\"日本\" 0-6", read_in_update.composition);
    CHECK_EQ_STR("composition \"日本\" 0-6", read_in_update.events);
    devtools_enter("rawKeyDown");
    test_web_devtools("Input.insertText", "{\"text\": \"日本\"}");
    devtools_enter("keyUp");
    platform_api->test_step();
    CHECK(!read_in_update.pressed);
    CHECK(!read_in_update.released);
    CHECK_EQ_STR("日本", read_in_update.text);
    CHECK_EQ_STR("\"\" 0-0", read_in_update.composition);
    CHECK_EQ_STR("composition \"日本\" 6-6 | text \"日本\" | composition \"\" 0-0", read_in_update.events);
}

TEST_CHILD(web_keyboard_composes) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_composing));
}

TEST(on_the_web_chromiums_composition_is_read_with_its_caret_and_its_enter_commits_without_a_key_press_read) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_composes, &child);
    check_child(&child);
}

// Asked on again with the kind it has, mid-composition, the hidden input keeps the focus and the composition goes on.

static void check_asking_again_mid_composition(void) {
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    set_composition("に", 1, 1);
    platform_api->test_step();
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    CHECK(hidden_input_focused());
    CHECK_EQ_STR("", read_in_update.events);
    CHECK_EQ_STR("\"に\" 3-3", read_in_update.composition);
    set_composition("にほ", 2, 2);
    platform_api->test_step();
    CHECK_EQ_STR("composition \"にほ\" 6-6", read_in_update.events);
}

TEST_CHILD(web_keyboard_composes_on) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_asking_again_mid_composition));
}

TEST(on_the_web_text_input_asked_again_with_its_kind_mid_composition_keeps_the_composition) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_composes_on, &child);
    check_child(&child);
}

// Text input turned off mid-composition types the composition, and ends it, in the update after.

static void check_turning_off_mid_composition(void) {
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    set_composition("한", 1, 1);
    platform_api->test_step();
    CHECK_EQ_STR("\"한\" 3-3", read_in_update.composition);
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    platform_api->test_step();
    CHECK(!hidden_input_focused());
    CHECK_EQ_STR("한", read_in_update.text);
    CHECK_EQ_STR("\"\" 0-0", read_in_update.composition);
    CHECK_EQ_STR("text \"한\" | composition \"\" 0-0", read_in_update.events);
}

TEST_CHILD(web_keyboard_commits_as_it_goes_off) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_turning_off_mid_composition));
}

TEST(on_the_web_text_input_turned_off_mid_composition_types_the_composition) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_commits_as_it_goes_off, &child);
    check_child(&child);
}

// The hidden input stands at the candidate area's caret over the canvas, as tall as its line, in CSS pixels: given
// before text input first turns on, and moved as it changes while on.

// Whether the hidden input's box stands at the caret x pixels and the line y pixels into the canvas, h pixels tall.
static bool hidden_input_at(float x, float y, float h) {
    char script[512];
    snprintf(script, sizeof script,
             "const input = document.querySelector('input').getBoundingClientRect();"
             "const canvas = document.querySelector('canvas').getBoundingClientRect();"
             "const ratio = devicePixelRatio, near = (a, b) => Math.abs(a - b) < 0.01;"
             "return near(input.left, canvas.left + %g / ratio) && near(input.top, canvas.top + %g / ratio) && "
             "near(input.height, %g / ratio);",
             (double)x, (double)y, (double)h);
    return test_web_run_script(script);
}

static void check_the_area(void) {
    text_input_api->set_text_input_area((cog_rect){40, 60, 200, 30}, 50);
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    platform_api->test_step();
    CHECK(hidden_input_at(90, 60, 30));
    text_input_api->set_text_input_area((cog_rect){10, 100, 200, 20}, 5);
    platform_api->test_step();
    CHECK(hidden_input_at(15, 100, 20));
}

TEST_CHILD(web_keyboard_places_the_input) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_area));
}

TEST(on_the_web_the_hidden_input_stands_at_the_candidate_areas_caret) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_keyboard_places_the_input, &child);
    check_child(&child);
}

#endif
