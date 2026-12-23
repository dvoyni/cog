// platform's tools for an agent: the loop paused, stepped and resumed, input, a list of steps at a call, and what is
// held (architecture.md, MCP: cog's tools). Over platform's api alone, so they serve each of its implementations, and
// in an object file that nothing else of cog's names but cog_plugin_register_builtin_mcp_tools, so a game without them
// links none of it.
//
// A tool is called with no update running, after the render: the updates counted then have run and been drawn, and the
// next to run is the first to see what is sent now.

#include "mcp/api.h"
#include "platform/api.h"
#include "cog.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Answers with whether the loop is paused; true, to return at once.
static bool answer_is_paused(cog_mcp_call call) {
    mcp_api->call_write_bool(call, "is_paused", platform_api->is_loop_paused());
    return true;
}

static bool pause_loop(void *, void *, cog_mcp_call call) {
    platform_api->loop_pause();
    return answer_is_paused(call);
}

static bool resume_loop(void *, void *, cog_mcp_call call) {
    platform_api->loop_resume();
    return answer_is_paused(call);
}

// ---- the updates a call runs or waits for

typedef struct update_run {
    uint32_t left;           // how many are still to run; 0 before the first and after the last
    uint64_t last_update;    // the number of the last
    bool is_step;            // the loop runs them as a step; else they are the running game's own
    struct update_run *next; // in steps
} update_run;

static update_run *steps; // those the loop has still to run, in no order

static bool is_update_count(double number) {
    return number >= 1 && number <= UINT32_MAX && number == (uint32_t)number;
}

static void remove_step(const update_run *run) {
    update_run **at = &steps;
    while (*at && *at != run) at = &(*at)->next;
    if (*at) *at = run->next;
}

// Has the loop run so many updates and stay paused. It adds a step to what is left of those before it, so this one's
// updates are the last.
static void start_step(update_run *run, uint32_t updates, uint64_t update) {
    platform_api->loop_step(updates);
    *run = (update_run){updates, update + platform_api->loop_get_steps_left(), true, steps};
    steps = run;
}

// Whether a run is over, counting what is left of it: all of it has run, or the loop has none of a step left, since it
// was resumed, or the game has no update callback, or took it away.
static bool is_run_over(update_run *run, uint64_t update) {
    uint64_t left = run->last_update > update ? run->last_update - update : 0;
    if (left < run->left) run->left = (uint32_t)left;
    if (run->left && !(run->is_step && !platform_api->loop_get_steps_left())) return false;
    remove_step(run);
    return true;
}

// Takes what is left of a step given up off the loop, leaving it paused and the other steps' updates to run, those
// after it sooner. The loop takes updates off only by a resume, after which no update can start before the step, both
// being between two updates.
static void drop_run(const update_run *run) {
    remove_step(run);
    uint32_t left = platform_api->loop_get_steps_left();
    if (!run->is_step || !run->left || !left) return;
    uint32_t dropped = left < run->left ? left : run->left;
    platform_api->loop_resume();
    platform_api->loop_step(left - dropped);
    for (update_run *other = steps; other; other = other->next)
        if (other->last_update > run->last_update) other->last_update -= dropped;
}

// ---- platform_step

static bool step_loop(void *, void *state, cog_mcp_call call) {
    update_run *run = state;
    uint64_t update = mcp_api->call_get_update(call);
    if (!run->left) {
        double updates = mcp_api->call_get_number(call, "updates", 0);
        if (!is_update_count(updates))
            return mcp_api->call_fail(call, "updates must be a whole number from 1 to 4294967295");
        start_step(run, (uint32_t)updates, update);
    }
    return is_run_over(run, update) && answer_is_paused(call);
}

static void drop_step(void *, void *state) {
    drop_run(state);
}

// ---- platform_input

typedef enum step_kind {
    KEY_DOWN, KEY_UP, KEY_TAP, MOUSE_DOWN, MOUSE_UP, MOUSE_MOVE, CLICK, WHEEL, TEXT, COMPOSITION, TOUCH_DOWN,
    TOUCH_MOVE, TOUCH_UP, GAMEPAD_BUTTON_DOWN, GAMEPAD_BUTTON_UP, GAMEPAD_AXIS, GAMEPAD_DISCONNECT, WAIT, KIND_COUNT
} step_kind;

static const char *const kind_names[KIND_COUNT] = {
    [KEY_DOWN] = "key_down",
    [KEY_UP] = "key_up",
    [KEY_TAP] = "key_tap",
    [MOUSE_DOWN] = "mouse_down",
    [MOUSE_UP] = "mouse_up",
    [MOUSE_MOVE] = "mouse_move",
    [CLICK] = "click",
    [WHEEL] = "wheel",
    [TEXT] = "text",
    [COMPOSITION] = "composition",
    [TOUCH_DOWN] = "touch_down",
    [TOUCH_MOVE] = "touch_move",
    [TOUCH_UP] = "touch_up",
    [GAMEPAD_BUTTON_DOWN] = "gamepad_button_down",
    [GAMEPAD_BUTTON_UP] = "gamepad_button_up",
    [GAMEPAD_AXIS] = "gamepad_axis",
    [GAMEPAD_DISCONNECT] = "gamepad_disconnect",
    [WAIT] = "wait",
};

// Each key as its constant without COG_KEY_, but the unknown one, which is none to press.
#define KEY(name) [COG_KEY_##name - 1] = #name
static const char *const key_names[COG_KEY_COUNT - 1] = {
    KEY(A), KEY(B), KEY(C), KEY(D), KEY(E), KEY(F), KEY(G), KEY(H), KEY(I), KEY(J), KEY(K), KEY(L), KEY(M),
    KEY(N), KEY(O), KEY(P), KEY(Q), KEY(R), KEY(S), KEY(T), KEY(U), KEY(V), KEY(W), KEY(X), KEY(Y), KEY(Z),
    KEY(0), KEY(1), KEY(2), KEY(3), KEY(4), KEY(5), KEY(6), KEY(7), KEY(8), KEY(9),
    KEY(F1), KEY(F2), KEY(F3), KEY(F4), KEY(F5), KEY(F6), KEY(F7), KEY(F8), KEY(F9), KEY(F10), KEY(F11), KEY(F12),
    KEY(ESCAPE), KEY(ENTER), KEY(TAB), KEY(BACKSPACE), KEY(SPACE),
    KEY(INSERT), KEY(DELETE), KEY(HOME), KEY(END), KEY(PAGE_UP), KEY(PAGE_DOWN),
    KEY(LEFT), KEY(RIGHT), KEY(UP), KEY(DOWN),
    KEY(GRAVE), KEY(MINUS), KEY(EQUAL), KEY(LEFT_BRACKET), KEY(RIGHT_BRACKET), KEY(BACKSLASH), KEY(INTL_BACKSLASH),
    KEY(SEMICOLON), KEY(APOSTROPHE), KEY(COMMA), KEY(PERIOD), KEY(SLASH),
    KEY(LEFT_SHIFT), KEY(RIGHT_SHIFT), KEY(LEFT_CTRL), KEY(RIGHT_CTRL),
    KEY(LEFT_ALT), KEY(RIGHT_ALT), KEY(LEFT_SUPER), KEY(RIGHT_SUPER), KEY(MENU),
    KEY(CAPS_LOCK), KEY(NUM_LOCK), KEY(SCROLL_LOCK), KEY(PRINT_SCREEN), KEY(PAUSE),
    KEY(KP_0), KEY(KP_1), KEY(KP_2), KEY(KP_3), KEY(KP_4), KEY(KP_5), KEY(KP_6), KEY(KP_7), KEY(KP_8), KEY(KP_9),
    KEY(KP_DECIMAL), KEY(KP_DIVIDE), KEY(KP_MULTIPLY), KEY(KP_SUBTRACT), KEY(KP_ADD), KEY(KP_ENTER),
};
#undef KEY

static const char *const button_names[COG_MOUSE_BUTTON_COUNT] = {
    [COG_MOUSE_LEFT] = "left", [COG_MOUSE_RIGHT] = "right",     [COG_MOUSE_MIDDLE] = "middle",
    [COG_MOUSE_BACK] = "back", [COG_MOUSE_FORWARD] = "forward",
};

static const char *const gamepad_button_names[COG_GAMEPAD_BUTTON_COUNT] = {
    [COG_GAMEPAD_SOUTH] = "south",
    [COG_GAMEPAD_EAST] = "east",
    [COG_GAMEPAD_WEST] = "west",
    [COG_GAMEPAD_NORTH] = "north",
    [COG_GAMEPAD_LEFT_SHOULDER] = "left_shoulder",
    [COG_GAMEPAD_RIGHT_SHOULDER] = "right_shoulder",
    [COG_GAMEPAD_LEFT_STICK] = "left_stick",
    [COG_GAMEPAD_RIGHT_STICK] = "right_stick",
    [COG_GAMEPAD_BACK] = "back",
    [COG_GAMEPAD_START] = "start",
    [COG_GAMEPAD_GUIDE] = "guide",
    [COG_GAMEPAD_DPAD_UP] = "dpad_up",
    [COG_GAMEPAD_DPAD_DOWN] = "dpad_down",
    [COG_GAMEPAD_DPAD_LEFT] = "dpad_left",
    [COG_GAMEPAD_DPAD_RIGHT] = "dpad_right",
};

static const char *const axis_names[COG_GAMEPAD_AXIS_COUNT] = {
    [COG_GAMEPAD_LEFT_X] = "left_x",
    [COG_GAMEPAD_LEFT_Y] = "left_y",
    [COG_GAMEPAD_RIGHT_X] = "right_x",
    [COG_GAMEPAD_RIGHT_Y] = "right_y",
    [COG_GAMEPAD_LEFT_TRIGGER] = "left_trigger",
    [COG_GAMEPAD_RIGHT_TRIGGER] = "right_trigger",
};

constexpr uint32_t finger_count = 10; // an agent's, 0 to 9

static const cog_mcp_parameter step_fields[] = {
    {.name = "kind",
     .type = COG_MCP_CHOICE,
     .description =
         "What the step does. key_down, key_up and key_tap take key. mouse_down and mouse_up take button. mouse_move "
         "takes x and y. click, a move, a press and a release, takes x, y and button. wheel, turned where the mouse "
         "is, takes notches_up and notches_right. text takes text. composition takes text, selection_start and "
         "selection_end. touch_down and touch_move take x, y and finger, touch_up finger. gamepad_button_down and "
         "gamepad_button_up take gamepad_button. gamepad_axis takes axis and value. gamepad_disconnect takes nothing. "
         "wait takes updates.",
     .is_required = true,
     .choices = kind_names,
     .choice_count = KIND_COUNT},
    {.name = "key",
     .type = COG_MCP_CHOICE,
     .description = "The key, by its place on a US keyboard.",
     .choices = key_names,
     .choice_count = COG_KEY_COUNT - 1},
    {.name = "button",
     .type = COG_MCP_CHOICE,
     .description = "The mouse button; left where left out.",
     .choices = button_names,
     .choice_count = COG_MOUSE_BUTTON_COUNT},
    {.name = "x", .type = COG_MCP_NUMBER, .description = "Window pixels from the left, as in a picture of it."},
    {.name = "y", .type = COG_MCP_NUMBER, .description = "Window pixels from the top."},
    {.name = "updates",
     .type = COG_MCP_NUMBER,
     .description = "How many updates to let run before the next step, 1 or more; most games run 60 a second."},
    {.name = "notches_up",
     .type = COG_MCP_NUMBER,
     .description = "Notches to turn the wheel: above 0 scrolls up, below 0 down."},
    {.name = "notches_right",
     .type = COG_MCP_NUMBER,
     .description = "Notches to turn it sideways: above 0 scrolls right, below 0 left; 0 where left out."},
    {.name = "text",
     .type = COG_MCP_STRING,
     .description = "For text, what is typed; Enter, Tab and Backspace are keys, sent by key_tap. For composition, all "
                    "that an input method, as for Japanese, is composing and has not typed yet; an empty one ends it."},
    {.name = "selection_start",
     .type = COG_MCP_NUMBER,
     .description = "Where the composition's selection starts, in UTF-8 bytes; at its end where left out, a caret."},
    {.name = "selection_end",
     .type = COG_MCP_NUMBER,
     .description = "Where the composition's selection ends, in UTF-8 bytes; the text's end where left out."},
    {.name = "finger",
     .type = COG_MCP_NUMBER,
     .description = "Which of your fingers, 0 to 9, for touches of several at once; 0 where left out."},
    {.name = "gamepad_button",
     .type = COG_MCP_CHOICE,
     .description = "The gamepad's button. south, east, west and north are an Xbox pad's A, B, X and Y.",
     .choices = gamepad_button_names,
     .choice_count = COG_GAMEPAD_BUTTON_COUNT},
    {.name = "axis",
     .type = COG_MCP_CHOICE,
     .description = "The gamepad's stick, left or right, along x or y, or its trigger.",
     .choices = axis_names,
     .choice_count = COG_GAMEPAD_AXIS_COUNT},
    {.name = "value",
     .type = COG_MCP_NUMBER,
     .description = "Where the axis stays until it is sent again: a stick from -1, left or up, to 1, right or down, "
                    "and a trigger from 0 to 1. 0 lets it go."},
};
constexpr uint32_t step_field_count = sizeof step_fields / sizeof *step_fields;

// step_fields' bits.
enum {
    TAKES_KEY = 1 << 1,
    TAKES_BUTTON = 1 << 2,
    TAKES_X = 1 << 3,
    TAKES_Y = 1 << 4,
    TAKES_UPDATES = 1 << 5,
    TAKES_NOTCHES_UP = 1 << 6,
    TAKES_NOTCHES_RIGHT = 1 << 7,
    TAKES_TEXT = 1 << 8,
    TAKES_SELECTION_START = 1 << 9,
    TAKES_SELECTION_END = 1 << 10,
    TAKES_FINGER = 1 << 11,
    TAKES_GAMEPAD_BUTTON = 1 << 12,
    TAKES_AXIS = 1 << 13,
    TAKES_VALUE = 1 << 14,
};

static const struct {
    uint32_t needed, optional; // the fields a step of the kind must have, and may
} kind_fields[KIND_COUNT] = {
    [KEY_DOWN] = {TAKES_KEY},
    [KEY_UP] = {TAKES_KEY},
    [KEY_TAP] = {TAKES_KEY},
    [MOUSE_DOWN] = {0, TAKES_BUTTON},
    [MOUSE_UP] = {0, TAKES_BUTTON},
    [MOUSE_MOVE] = {TAKES_X | TAKES_Y},
    [CLICK] = {TAKES_X | TAKES_Y, TAKES_BUTTON},
    [WHEEL] = {TAKES_NOTCHES_UP, TAKES_NOTCHES_RIGHT},
    [TEXT] = {TAKES_TEXT},
    [COMPOSITION] = {TAKES_TEXT, TAKES_SELECTION_START | TAKES_SELECTION_END},
    [TOUCH_DOWN] = {TAKES_X | TAKES_Y, TAKES_FINGER},
    [TOUCH_MOVE] = {TAKES_X | TAKES_Y, TAKES_FINGER},
    [TOUCH_UP] = {0, TAKES_FINGER},
    [GAMEPAD_BUTTON_DOWN] = {TAKES_GAMEPAD_BUTTON},
    [GAMEPAD_BUTTON_UP] = {TAKES_GAMEPAD_BUTTON},
    [GAMEPAD_AXIS] = {TAKES_AXIS | TAKES_VALUE},
    [GAMEPAD_DISCONNECT] = {},
    [WAIT] = {TAKES_UPDATES},
};

// The numbers' ranges, value's a stick's.
static const struct {
    const char *name;
    double least, most;
    bool is_whole;
} number_fields[] = {
    {"updates", 1, UINT32_MAX, true},        {"finger", 0, finger_count - 1, true},
    {"selection_start", 0, UINT32_MAX, true}, {"selection_end", 0, UINT32_MAX, true},
    {"x", -FLT_MAX, FLT_MAX},                {"y", -FLT_MAX, FLT_MAX},
    {"notches_up", -FLT_MAX, FLT_MAX},       {"notches_right", -FLT_MAX, FLT_MAX},
    {"value", -1, 1},
};

typedef struct input_state {
    uint32_t next_step;                       // its place in the list; 0 until the list was found right
    update_run wait;                          // the step waited for, over before the next is played
    uint64_t seeing_update;                   // the first update to see the last input sent
    bool is_key_held[COG_KEY_COUNT];          // by a step of the list, with none yet to let it go
    bool is_button_held[COG_MOUSE_BUTTON_COUNT];
    bool is_finger_held[finger_count];
    bool is_gamepad_button_held[COG_GAMEPAD_BUTTON_COUNT];
    bool is_axis_held[COG_GAMEPAD_AXIS_COUNT]; // away from 0
    bool is_composing;
} input_state;

// The slot of the agents' gamepad, one between them all, from its first use until a step disconnects it;
// COG_GAMEPAD_COUNT while there is none.
static uint32_t agent_gamepad = COG_GAMEPAD_COUNT;

static step_kind get_kind(cog_mcp_call step) {
    return (step_kind)mcp_api->call_get_choice(step, "kind", 0);
}

// Whether a step has the fields its kind takes, each in range; if not, writes why.
static bool check_step(cog_mcp_call step, uint32_t index, char *problem, size_t size) {
    step_kind kind = get_kind(step);
    for (uint32_t i = 1; i < step_field_count; i++) {
        const char *name = step_fields[i].name;
        bool is_given = mcp_api->call_has_argument(step, name), is_needed = kind_fields[kind].needed & 1u << i;
        if (is_needed && !is_given) {
            snprintf(problem, size, "steps[%u].%s is missing, which a %s takes", index, name, kind_names[kind]);
            return false;
        }
        if (is_given && !is_needed && !(kind_fields[kind].optional & 1u << i)) {
            snprintf(problem, size, "steps[%u].%s is not for a %s", index, name, kind_names[kind]);
            return false;
        }
    }
    for (size_t i = 0; i < sizeof number_fields / sizeof *number_fields; i++) {
        const char *name = number_fields[i].name;
        if (!mcp_api->call_has_argument(step, name)) continue;
        double number = mcp_api->call_get_number(step, name, 0), least = number_fields[i].least;
        if (kind == GAMEPAD_AXIS && mcp_api->call_get_choice(step, "axis", 0) >= COG_GAMEPAD_LEFT_TRIGGER) least = 0;
        if (number >= least && number <= number_fields[i].most &&
            (!number_fields[i].is_whole || number == floor(number)))
            continue;
        snprintf(problem, size, "steps[%u].%s must be a %snumber from %.10g to %.10g", index, name,
                 number_fields[i].is_whole ? "whole " : "", least, number_fields[i].most);
        return false;
    }
    return true;
}

static void send_key(input_state *input, cog_key key, bool is_down) {
    input->is_key_held[key] = is_down;
    (is_down ? platform_api->test_key_down : platform_api->test_key_up)(key);
}

static void send_button(input_state *input, cog_mouse_button button, bool is_down) {
    input->is_button_held[button] = is_down;
    (is_down ? platform_api->test_mouse_button_down : platform_api->test_mouse_button_up)(button);
}

// An agent's fingers have ids past any a system gives, which are small numbers or addresses, so none is a player's.
static uint64_t get_touch_id(uint32_t finger) {
    return 1ull << 63 | finger;
}

static void lift_finger(input_state *input, uint32_t finger) {
    input->is_finger_held[finger] = false;
    platform_api->test_touch_up(get_touch_id(finger));
}

static void send_composition(input_state *input, const char *text, double start, double end) {
    input->is_composing = *text;
    platform_api->test_composition(text, (uint32_t)start, (uint32_t)end);
}

static void send_gamepad_button(input_state *input, cog_gamepad_button button, bool is_down) {
    input->is_gamepad_button_held[button] = is_down;
    (is_down ? platform_api->test_gamepad_button_down : platform_api->test_gamepad_button_up)(agent_gamepad, button);
}

static void send_axis(input_state *input, cog_gamepad_axis axis, float value) {
    input->is_axis_held[axis] = value != 0;
    platform_api->test_gamepad_axis(agent_gamepad, axis, value);
}

static void disconnect_gamepad(void) {
    if (agent_gamepad < COG_GAMEPAD_COUNT) platform_api->test_gamepad_disconnect(agent_gamepad);
    agent_gamepad = COG_GAMEPAD_COUNT;
}

// Connects the agents' gamepad where it is not; false where every slot has one.
static bool connect_gamepad(void) {
    if (agent_gamepad == COG_GAMEPAD_COUNT)
        agent_gamepad = platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN);
    return agent_gamepad < COG_GAMEPAD_COUNT;
}

// Sends a step's input, any kind but a wait; false where it needs a gamepad and there is no slot for it. A tap and a
// click need no update between their press and their release: the update that sees both reads the key or the button
// pressed and released, as a player's quick one, and lists both.
static bool send_step(input_state *input, cog_mcp_call step) {
    step_kind kind = get_kind(step);
    cog_key key = (cog_key)(mcp_api->call_get_choice(step, "key", 0) + 1);
    cog_mouse_button button = (cog_mouse_button)mcp_api->call_get_choice(step, "button", COG_MOUSE_LEFT);
    cog_vec2 position = {(float)mcp_api->call_get_number(step, "x", 0), (float)mcp_api->call_get_number(step, "y", 0)};
    uint32_t finger = (uint32_t)mcp_api->call_get_number(step, "finger", 0);
    const char *text = mcp_api->call_get_string(step, "text", "");
    cog_gamepad_button gamepad_button = (cog_gamepad_button)mcp_api->call_get_choice(step, "gamepad_button", 0);
    switch (kind) {
    case KEY_DOWN:
    case KEY_UP: send_key(input, key, kind == KEY_DOWN); break;
    case KEY_TAP:
        send_key(input, key, true);
        send_key(input, key, false);
        break;
    case MOUSE_DOWN:
    case MOUSE_UP: send_button(input, button, kind == MOUSE_DOWN); break;
    case MOUSE_MOVE: platform_api->test_mouse_move(position); break;
    case CLICK:
        platform_api->test_mouse_move(position);
        send_button(input, button, true);
        send_button(input, button, false);
        break;
    case WHEEL:
        platform_api->test_mouse_wheel((cog_vec2){(float)mcp_api->call_get_number(step, "notches_right", 0),
                                                  (float)mcp_api->call_get_number(step, "notches_up", 0)});
        break;
    case TEXT: platform_api->test_text(text); break;
    case COMPOSITION: {
        double end = mcp_api->call_get_number(step, "selection_end", (double)strlen(text));
        send_composition(input, text, mcp_api->call_get_number(step, "selection_start", end), end);
        break;
    }
    case TOUCH_DOWN:
        input->is_finger_held[finger] = true;
        platform_api->test_touch_down(get_touch_id(finger), position);
        break;
    case TOUCH_MOVE: platform_api->test_touch_move(get_touch_id(finger), position); break;
    case TOUCH_UP: lift_finger(input, finger); break;
    case GAMEPAD_BUTTON_DOWN:
    case GAMEPAD_BUTTON_UP:
        if (!connect_gamepad()) return false;
        send_gamepad_button(input, gamepad_button, kind == GAMEPAD_BUTTON_DOWN);
        break;
    case GAMEPAD_AXIS:
        if (!connect_gamepad()) return false;
        send_axis(input, (cog_gamepad_axis)mcp_api->call_get_choice(step, "axis", 0),
                  (float)mcp_api->call_get_number(step, "value", 0));
        break;
    case GAMEPAD_DISCONNECT: disconnect_gamepad(); break;
    case WAIT:
    case KIND_COUNT: break;
    }
    return true;
}

// Lets go of what a list holds.
static void release_input(input_state *input) {
    for (cog_key key = 0; key < COG_KEY_COUNT; key++)
        if (input->is_key_held[key]) send_key(input, key, false);
    for (cog_mouse_button button = 0; button < COG_MOUSE_BUTTON_COUNT; button++)
        if (input->is_button_held[button]) send_button(input, button, false);
    for (uint32_t finger = 0; finger < finger_count; finger++)
        if (input->is_finger_held[finger]) lift_finger(input, finger);
    if (input->is_composing) send_composition(input, "", 0, 0);
    if (agent_gamepad == COG_GAMEPAD_COUNT) return;
    for (cog_gamepad_button button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++)
        if (input->is_gamepad_button_held[button]) send_gamepad_button(input, button, false);
    for (cog_gamepad_axis axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        if (input->is_axis_held[axis]) send_axis(input, axis, 0);
}

// Paused, the loop runs the updates; running, it does so by itself.
static void start_wait(update_run *wait, uint32_t updates, uint64_t update) {
    if (platform_api->is_loop_paused())
        start_step(wait, updates, update);
    else
        *wait = (update_run){.left = updates, .last_update = update + updates};
}

// Whether a wait is over. One the game or another agent paused or resumed the loop in goes on with what is left of it;
// with no update callback there is nothing to wait for.
static bool is_wait_over(update_run *wait, uint64_t update) {
    bool is_over = is_run_over(wait, update);
    if (!wait->left || !platform_api->has_update_callback()) return true;
    if (is_over || platform_api->is_loop_paused() != wait->is_step) start_wait(wait, wait->left, update);
    return false;
}

static bool play_input(void *, void *state, cog_mcp_call call) {
    input_state *input = state;
    uint64_t update = mcp_api->call_get_update(call);
    uint32_t count = mcp_api->call_get_count(call, "steps");
    char problem[128];
    if (!input->next_step) {
        for (uint32_t i = 0; i < count; i++)
            if (!check_step(mcp_api->call_get_item(call, "steps", i), i, problem, sizeof problem))
                return mcp_api->call_fail(call, problem);
    }
    while (is_wait_over(&input->wait, update)) {
        if (input->next_step == count) {
            // Paused, what was sent last is kept for the next update that runs, whenever that is.
            bool is_seen = update >= input->seeing_update || platform_api->is_loop_paused() ||
                           !platform_api->has_update_callback();
            return is_seen && answer_is_paused(call);
        }
        uint32_t index = input->next_step++;
        cog_mcp_call step = mcp_api->call_get_item(call, "steps", index);
        if (get_kind(step) == WAIT) {
            start_wait(&input->wait, (uint32_t)mcp_api->call_get_number(step, "updates", 1), update);
        } else if (send_step(input, step)) {
            input->seeing_update = update + 1;
        } else {
            release_input(input);
            snprintf(problem, sizeof problem,
                     "steps[%u] needs a gamepad, and no slot is free for yours: the game has %d connected", index,
                     COG_GAMEPAD_COUNT);
            return mcp_api->call_fail(call, problem);
        }
    }
    return false;
}

// Runs no more of a list given up, and lets go of what it holds.
static void drop_input(void *, void *state) {
    input_state *input = state;
    drop_run(&input->wait);
    release_input(input);
}

// ---- platform_input_state

static void write_position(cog_mcp_call call, cog_vec2 position) {
    mcp_api->call_write_number(call, "x", position.x);
    mcp_api->call_write_number(call, "y", position.y);
}

static void write_gamepad(cog_mcp_call call, uint32_t slot) {
    mcp_api->call_begin_object(call, nullptr);
    mcp_api->call_write_number(call, "slot", slot);
    mcp_api->call_write_string(call, "name", platform_api->gamepad_get_name(slot));
    mcp_api->call_begin_list(call, "buttons");
    for (cog_gamepad_button button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++)
        if (platform_api->is_gamepad_button_down(slot, button))
            mcp_api->call_write_string(call, nullptr, gamepad_button_names[button]);
    mcp_api->call_end_list(call);
    mcp_api->call_begin_object(call, "axes");
    for (cog_gamepad_axis axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++) {
        // To a thousandth, since the digits a float has past that tell an agent nothing.
        double value = round((double)platform_api->gamepad_get_axis(slot, axis) * 1000) / 1000;
        mcp_api->call_write_number(call, axis_names[axis], value);
    }
    mcp_api->call_end_object(call);
    mcp_api->call_end_object(call);
}

// No update is running, so all of it is what the last one saw.
static bool answer_input_state(void *, void *, cog_mcp_call call) {
    mcp_api->call_begin_list(call, "keys");
    for (cog_key key = COG_KEY_UNKNOWN + 1; key < COG_KEY_COUNT; key++)
        if (platform_api->is_key_down(key)) mcp_api->call_write_string(call, nullptr, key_names[key - 1]);
    mcp_api->call_end_list(call);
    mcp_api->call_begin_object(call, "mouse");
    write_position(call, platform_api->get_mouse_position());
    mcp_api->call_begin_list(call, "buttons");
    for (cog_mouse_button button = 0; button < COG_MOUSE_BUTTON_COUNT; button++)
        if (platform_api->is_mouse_button_down(button)) mcp_api->call_write_string(call, nullptr, button_names[button]);
    mcp_api->call_end_list(call);
    mcp_api->call_end_object(call);
    mcp_api->call_begin_list(call, "fingers");
    uint32_t touch_count;
    const cog_touch *touches = platform_api->get_touches(&touch_count);
    for (uint32_t i = 0; i < touch_count; i++) {
        if (touches[i].released) continue;
        mcp_api->call_begin_object(call, nullptr);
        write_position(call, touches[i].position);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
    mcp_api->call_begin_list(call, "gamepads");
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        if (platform_api->is_gamepad_connected(slot)) write_gamepad(call, slot);
    mcp_api->call_end_list(call);
    return true;
}

// ---- registering

void cog_platform_mcp_register(void) {
    static const cog_mcp_parameter step_parameters[] = {
        {.name = "updates",
         .type = COG_MCP_NUMBER,
         .description = "How many updates to run, 1 or more. At 60 a second about 1800 fit in one call; one that takes "
                        "longer than 30 seconds is given up, and the rest of its updates are not run.",
         .is_required = true},
    };
    static const cog_mcp_parameter input_parameters[] = {
        {.name = "steps",
         .type = COG_MCP_LIST,
         .description = "What to do, in order. Steps with no wait between them reach the game in one update.",
         .is_required = true,
         .parameters = step_fields,
         .parameter_count = step_field_count},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_pause",
        .description = "Pauses the game: it runs no more updates, so it stands still, its window still drawn. "
                       "A step under way runs to its end.",
        .call = pause_loop,
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_step",
        .description = "Runs the game for a number of updates, one a drawn frame, and leaves it paused, pausing it "
                       "first where it runs. Answers once the last has run and been drawn, so a picture taken next "
                       "shows it.",
        .parameters = step_parameters,
        .parameter_count = 1,
        .call = step_loop,
        .cancel = drop_step,
        .state_size = sizeof(update_run),
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_resume",
        .description = "Lets a paused game run on by itself, dropping what is left of a step.",
        .call = resume_loop,
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_input",
        .description =
            "Plays the game with the keyboard, the mouse, touch and a gamepad, by a list of steps, as a player would. "
            "The game goes on while you think, unless platform_pause holds it. To hold a key, send key_down, wait, "
            "key_up: a tap is too short for what moves while a key is held. What is down after the call stays down "
            "until a later one lets it go, or the window loses focus. Text reaches the game at any time, but one that "
            "is not taking text then ignores it: click its text field first. Your gamepad connects at the first step "
            "that needs it and stays until gamepad_disconnect; where all 4 slots are taken, the call fails at that "
            "step, and what it holds is let go. Running, it answers once the game has drawn what the last step did. "
            "Paused, a wait runs that many updates and leaves the game paused, and input after the last wait is kept "
            "for the next platform_step. A wrong step refuses the whole list, and nothing is sent. A call that takes "
            "longer than 30 seconds is given up, and what it holds is let go.",
        .parameters = input_parameters,
        .parameter_count = 1,
        .call = play_input,
        .cancel = drop_input,
        .state_size = sizeof(input_state),
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_input_state",
        .description =
            "Tells what the game takes as held, by you or by the player, as its last update saw it: keys; mouse, where "
            "it is and its buttons; fingers, where each touches; and gamepads, each with its slot, its name, empty for "
            "yours, its buttons and where its axes are. Names and positions are platform_input's. Input sent since "
            "that update, as to a paused game, is not in it yet.",
        .call = answer_input_state,
        .is_read_only = true,
    });
}
