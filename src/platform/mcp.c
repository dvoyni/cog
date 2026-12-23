// platform's tools for an agent: the loop paused, stepped and resumed, and keys and the mouse, a list of steps at a
// call (architecture.md, MCP: cog's tools). Over platform's api alone, so they serve each of its implementations, and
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
    KEY_DOWN, KEY_UP, KEY_TAP, MOUSE_DOWN, MOUSE_UP, MOUSE_MOVE, CLICK, WAIT, KIND_COUNT
} step_kind;

static const char *const kind_names[KIND_COUNT] = {
    [KEY_DOWN] = "key_down", [KEY_UP] = "key_up",         [KEY_TAP] = "key_tap", [MOUSE_DOWN] = "mouse_down",
    [MOUSE_UP] = "mouse_up", [MOUSE_MOVE] = "mouse_move", [CLICK] = "click",     [WAIT] = "wait",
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

static const cog_mcp_parameter step_fields[] = {
    {.name = "kind",
     .type = COG_MCP_CHOICE,
     .description = "key_down, key_up and key_tap take key. mouse_down and mouse_up take button. mouse_move takes x and "
                    "y. click, a move, a press and a release, takes x, y and button. wait takes updates.",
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
};
constexpr uint32_t step_field_count = sizeof step_fields / sizeof *step_fields;

// step_fields' bits.
enum { TAKES_KEY = 1 << 1, TAKES_BUTTON = 1 << 2, TAKES_X = 1 << 3, TAKES_Y = 1 << 4, TAKES_UPDATES = 1 << 5 };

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
    [WAIT] = {TAKES_UPDATES},
};

typedef struct input_state {
    uint32_t next_step;                       // its place in the list; 0 until the list was found right
    update_run wait;                          // the step waited for, over before the next is played
    uint64_t seeing_update;                   // the first update to see the last input sent
    bool is_key_held[COG_KEY_COUNT];          // by a step of the list, with none yet to let it go
    bool is_button_held[COG_MOUSE_BUTTON_COUNT];
} input_state;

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
    if (!is_update_count(mcp_api->call_get_number(step, "updates", 1))) {
        snprintf(problem, size, "steps[%u].updates must be a whole number from 1 to 4294967295", index);
        return false;
    }
    if (fabs(mcp_api->call_get_number(step, "x", 0)) > FLT_MAX ||
        fabs(mcp_api->call_get_number(step, "y", 0)) > FLT_MAX) {
        snprintf(problem, size, "steps[%u] is too far away", index);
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

// Sends a step's input, any kind but a wait. A tap and a click need no update between their press and their release:
// the update that sees both reads the key or the button pressed and released, as a player's quick one, and lists both.
static void send_step(input_state *input, cog_mcp_call step) {
    step_kind kind = get_kind(step);
    cog_key key = (cog_key)(mcp_api->call_get_choice(step, "key", 0) + 1);
    cog_mouse_button button = (cog_mouse_button)mcp_api->call_get_choice(step, "button", COG_MOUSE_LEFT);
    if (kind == MOUSE_MOVE || kind == CLICK)
        platform_api->test_mouse_move((cog_vec2){(float)mcp_api->call_get_number(step, "x", 0),
                                                 (float)mcp_api->call_get_number(step, "y", 0)});
    if (kind == KEY_DOWN || kind == KEY_TAP) send_key(input, key, true);
    if (kind == KEY_UP || kind == KEY_TAP) send_key(input, key, false);
    if (kind == MOUSE_DOWN || kind == CLICK) send_button(input, button, true);
    if (kind == MOUSE_UP || kind == CLICK) send_button(input, button, false);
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
    if (!input->next_step) {
        char problem[128];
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
        cog_mcp_call step = mcp_api->call_get_item(call, "steps", input->next_step++);
        if (get_kind(step) == WAIT) {
            start_wait(&input->wait, (uint32_t)mcp_api->call_get_number(step, "updates", 1), update);
        } else {
            send_step(input, step);
            input->seeing_update = update + 1;
        }
    }
    return false;
}

// Runs no more of a list given up, and lets go of what it holds.
static void drop_input(void *, void *state) {
    input_state *input = state;
    drop_run(&input->wait);
    for (cog_key key = 0; key < COG_KEY_COUNT; key++)
        if (input->is_key_held[key]) send_key(input, key, false);
    for (cog_mouse_button button = 0; button < COG_MOUSE_BUTTON_COUNT; button++)
        if (input->is_button_held[button]) send_button(input, button, false);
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
            "Plays the game with the keyboard and the mouse, by a list of steps, as a player would. To hold a key, send "
            "key_down, wait, key_up: a tap is too short for what moves while a key is held. What is down after the call "
            "stays down until a later one lets it go. Running, it answers once the game has drawn what the last step "
            "did. Paused, a wait runs that many updates and leaves the game paused, and input after the last wait is "
            "kept for the next platform_step. A wrong step refuses the whole list, and nothing is pressed. A call that "
            "takes longer than 30 seconds is given up, and what it holds is let go.",
        .parameters = input_parameters,
        .parameter_count = 1,
        .call = play_input,
        .cancel = drop_input,
        .state_size = sizeof(input_state),
    });
}
