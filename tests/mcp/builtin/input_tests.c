// platform_input and platform_input_state, called by the tests' own client: lists of input and waits as the game sees
// them, update by update, on a paused game and on a running one, on test_step and on cog_run's frames, by one agent or
// two, what a wrong list, one given up and a lost focus leave, and what is told as held (architecture.md, MCP: cog's
// tools).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "core/builtin/core.h"
#include "mcp/builtin/calls.h"
#include "mcp/game.h"
#include "platform/builtin/base/base.h"

// ---- the game, which writes down what each of its updates saw

static uint64_t updates;   // run
static char seen[1024];    // each update's, a bar after it, from the first that saw anything
static uint32_t w_updates; // that saw W down
static client agent;

static void note(const char *word) {
    size_t length = strlen(seen);
    snprintf(seen + length, sizeof seen - length, "%s", word);
}

// What the update has of a wheel, text, a composition, fingers and the gamepad in slot 0.
static void see_more_input(void) {
    char text[128];
    cog_vec2 wheel = platform_api->get_mouse_wheel();
    if (wheel.x || wheel.y) {
        snprintf(text, sizeof text, "wheel %g,%g ", wheel.x, wheel.y);
        note(text);
    }
    note(text_input_api->get_text_input());
    cog_text_composition composition = text_input_api->get_text_composition();
    if (*composition.text) {
        snprintf(text, sizeof text, "%s[%u-%u] ", composition.text, composition.selection_start,
                 composition.selection_end);
        note(text);
    }
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    for (uint32_t i = 0; i < count; i++) {
        snprintf(text, sizeof text, "%s%g,%g ", touches[i].released ? "up" : "touch", touches[i].position.x,
                 touches[i].position.y);
        note(text);
    }
    if (platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_EAST)) note("east ");
    if (platform_api->is_gamepad_button_released(0, COG_GAMEPAD_EAST)) note("no east ");
    float value = platform_api->gamepad_get_axis(0, COG_GAMEPAD_RIGHT_TRIGGER);
    if (value) {
        snprintf(text, sizeof text, "trigger %g ", value);
        note(text);
    }
}

// W's flags as pressed, down and released, the left button's in capitals and the right one's as numbers, where the
// mouse moved to, and the rest in words.
static void see_input(void *) {
    char moved[32] = "";
    cog_vec2 position = platform_api->get_mouse_position(), delta = platform_api->get_mouse_delta();
    if (delta.x || delta.y) snprintf(moved, sizeof moved, "%g,%g ", position.x, position.y);
    const struct {
        bool is_so;
        const char *word;
    } words[] = {
        {*moved, moved},
        {platform_api->is_key_pressed(COG_KEY_W), "p"},
        {platform_api->is_key_down(COG_KEY_W), "d"},
        {platform_api->is_key_released(COG_KEY_W), "r"},
        {platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT), "P"},
        {platform_api->is_mouse_button_down(COG_MOUSE_LEFT), "D"},
        {platform_api->is_mouse_button_released(COG_MOUSE_LEFT), "R"},
        {platform_api->is_mouse_button_pressed(COG_MOUSE_RIGHT), "1"},
        {platform_api->is_mouse_button_released(COG_MOUSE_RIGHT), "3"},
    };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (words[i].is_so) note(words[i].word);
    see_more_input();
    if (*seen) note("|");
    w_updates += platform_api->is_key_down(COG_KEY_W);
    updates++;
}

static void register_game(void) {
    cog_plugin_register_builtin_mcp_tools();
    platform_api->on_update(see_input, nullptr);
}

static void step(void) {
    CHECK(platform_api->test_step());
}

// Runs one update of the paused game.
static void run_update(void) {
    platform_api->loop_step(1);
    step();
}

// ---- its answers

// Waits for the answer to the list sent, which says whether the game is paused, and gives its update.
static uint64_t read_update(client *from, bool is_paused) {
    int status = wait_for_answer(from);
    bool has_failed;
    unsigned long long update = 0;
    const char *text = read_result(from, &has_failed), *format = is_paused ? "{\"is_paused\":true,\"update\":%llu}"
                                                                           : "{\"is_paused\":false,\"update\":%llu}";
    if (status != 200 || sscanf(text, format, &update) != 1) printf("not an answer: %d %s\n", status, text);
    return update;
}

static void send_steps(client *from, const char *steps) {
    char arguments[1024];
    snprintf(arguments, sizeof arguments, "\"steps\":[%s]", steps);
    send_call(from, "platform_input", arguments);
}

#define KEY(kind, key) "{\"kind\":\"key_" kind "\",\"key\":\"" key "\"}"
#define WAIT(updates) "{\"kind\":\"wait\",\"updates\":" updates "}"
#define GAMEPAD(kind, button) "{\"kind\":\"gamepad_button_" kind "\",\"gamepad_button\":\"" button "\"}"
#define AT(kind, x, y) "{\"kind\":\"" kind "\",\"x\":" x ",\"y\":" y "}"

// ---- one list

static const struct {
    const char *steps;
    uint64_t waits;   // the updates a paused game runs for it
    const char *seen; // by those and the one after them
} lists[] = {
    {KEY("tap", "W"), 0, "pr|"},
    {KEY("down", "W") "," WAIT("3") "," KEY("up", "W"), 3, "pd|d|d|r|"},
    {KEY("tap", "W") "," WAIT("1") "," KEY("tap", "W"), 1, "pr|pr|"},
    {KEY("tap", "W") "," WAIT("2"), 2, "pr|||"},
    {WAIT("2") "," AT("mouse_move", "5", "6"), 2, "5,6 |"},
    {AT("click", "10", "20.5"), 0, "10,20.5 PR|"},
    {"{\"kind\":\"click\",\"x\":1,\"y\":2,\"button\":\"right\"}", 0, "1,2 13|"},
    {AT("mouse_move", "30", "40") ",{\"kind\":\"mouse_down\"}," WAIT("1") "," AT("mouse_move", "50", "60")
         ",{\"kind\":\"mouse_up\",\"button\":\"left\"}",
     1, "30,40 PD|50,60 R|"},
    {"{\"kind\":\"wheel\",\"notches_up\":-2},{\"kind\":\"wheel\",\"notches_up\":0,\"notches_right\":0.5}", 0,
     "wheel 0.5,-2 |"},
    {"{\"kind\":\"composition\",\"text\":\"né\"}," WAIT("1") ","
     "{\"kind\":\"composition\",\"text\":\"née\",\"selection_start\":1,\"selection_end\":3}," WAIT("1") ","
     "{\"kind\":\"text\",\"text\":\"née\"},{\"kind\":\"composition\",\"text\":\"\"}",
     2, "né[3-3] |née[1-3] |née|"},
    // The first finger drives the mouse.
    {AT("touch_down", "5", "6") ",{\"kind\":\"touch_down\",\"finger\":9,\"x\":7,\"y\":8}," WAIT("1") ","
     AT("touch_move", "9", "6") ",{\"kind\":\"touch_up\",\"finger\":9}," WAIT("1") ",{\"kind\":\"touch_up\"}",
     2, "5,6 PDtouch5,6 touch7,8 |9,6 Dtouch9,6 up7,8 |Rup9,6 |"},
    {GAMEPAD("down", "east") ",{\"kind\":\"gamepad_axis\",\"axis\":\"right_trigger\",\"value\":0.5}," WAIT("1") ","
     GAMEPAD("up", "east") "," WAIT("1") ",{\"kind\":\"gamepad_disconnect\"}",
     2, "east trigger 0.5 |no east trigger 0.5 ||"},
    {"", 0, ""},
};

TEST_WITH_TOOLS(a_list_plays_the_same_each_time_on_a_paused_game_and_is_seen_before_it_is_answered_on_a_running_one,
                register_game) {
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) {
        for (int play = 0; play < 3; play++) {
            bool is_paused = play < 2;
            platform_api->loop_resume();
            // From another place each time, so that each move moves it.
            platform_api->test_mouse_move((cog_vec2){0, (float)play});
            step();
            if (is_paused) platform_api->loop_pause();
            seen[0] = 0;
            uint64_t before = updates;
            send_steps(&agent, lists[i].steps);
            uint64_t update = read_update(&agent, is_paused);
            CHECK_EQ_UINT(updates, update);
            if (is_paused) {
                CHECK_EQ_UINT(before + lists[i].waits, updates);
                step();
                CHECK_EQ_UINT(before + lists[i].waits, updates);
                run_update();
            }
            // One that ends with a wait is answered as the wait ends, an update before the paused game's last.
            size_t length = strlen(seen);
            if (strncmp(lists[i].seen, seen, length) != 0 || length + !is_paused < strlen(lists[i].seen))
                printf("%s, %s: seen %s in place of %s\n", lists[i].steps, is_paused ? "paused" : "running", seen,
                       lists[i].seen);
        }
    }

    // With no update callback there is no update to wait for.
    seen[0] = 0;
    platform_api->on_update(nullptr, nullptr);
    for (int is_paused = 0; is_paused < 2; is_paused++) {
        if (is_paused) platform_api->loop_pause();
        send_steps(&agent, KEY("down", "W") "," WAIT("1000000") "," KEY("up", "W"));
        CHECK_EQ_UINT(updates, read_update(&agent, is_paused));
    }
    platform_api->on_update(see_input, nullptr);
    run_update();
    CHECK_EQ_STR("pr|", seen);
}

static const struct {
    const char *step, *failure;
} wrong_steps[] = {
    {"{\"kind\":\"key_down\"}", "steps[1].key is missing, which a key_down takes"},
    {AT("click", "1", "null"), "steps[1].y is missing, which a click takes"},
    {"{\"kind\":\"wait\"}", "steps[1].updates is missing, which a wait takes"},
    {AT("mouse_down", "1", "2"), "steps[1].x is not for a mouse_down"},
    {WAIT("0"), "steps[1].updates must be a whole number from 1 to 4294967295"},
    {WAIT("1.5"), "steps[1].updates must be a whole number from 1 to 4294967295"},
    {AT("mouse_move", "0", "-1e39"), "steps[1].y must be a number from "},
    {"{\"kind\":\"text\"}", "steps[1].text is missing, which a text takes"},
    {"{\"kind\":\"touch_up\",\"finger\":10}", "steps[1].finger must be a whole number from 0 to 9"},
    {"{\"kind\":\"composition\",\"text\":\"a\",\"selection_end\":-1}",
     "steps[1].selection_end must be a whole number from 0 to 4294967295"},
    {"{\"kind\":\"gamepad_axis\",\"axis\":\"left_x\",\"value\":-1.5}", "steps[1].value must be a number from -1 to 1"},
    {"{\"kind\":\"gamepad_axis\",\"axis\":\"left_trigger\",\"value\":-1}",
     "steps[1].value must be a number from 0 to 1"},
    {KEY("down", "w"), "steps[1].key is \"w\", which is none of "}, // MCP's own, and so what follows
    {"{\"kind\":\"jump\"}", "steps[1].kind is \"jump\", which is none of "},
};

TEST_WITH_TOOLS(a_list_with_a_wrong_step_is_refused_whole_and_presses_nothing, register_game) {
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof wrong_steps / sizeof *wrong_steps; i++) {
        char steps[256];
        snprintf(steps, sizeof steps, KEY("down", "W") ",%s", wrong_steps[i].step);
        send_steps(&agent, steps);
        CHECK_EQ_INT(200, wait_for_answer(&agent));
        bool has_failed;
        const char *text = read_result(&agent, &has_failed);
        if (!has_failed || strncmp(wrong_steps[i].failure, text, strlen(wrong_steps[i].failure)) != 0)
            printf("%s: %s\n", steps, text);
    }
    step();
    CHECK_EQ_STR("", seen);
}

// ---- what is held

// Checks what platform_input_state tells, but for its update.
static void check_state(const char *expected) {
    send_call(&agent, "platform_input_state", "");
    CHECK_EQ_INT(200, wait_for_answer(&agent));
    bool has_failed;
    char full[512];
    snprintf(full, sizeof full, "{%s,\"update\":%llu}", expected, (unsigned long long)updates);
    CHECK_EQ_STR(full, read_result(&agent, &has_failed));
}

#define OTHER_AXES ",\"left_y\":0,\"right_x\":0,\"right_y\":0,\"left_trigger\":0,\"right_trigger\":0}"
#define PLAYERS_PAD "{\"slot\":0,\"name\":\"Player's\",\"buttons\":[],\"axes\":{\"left_x\":0" OTHER_AXES "}"
#define AGENTS_PAD(buttons)                                                                                            \
    "{\"slot\":1,\"name\":\"\",\"buttons\":[" buttons "],\"axes\":{\"left_x\":0.3" OTHER_AXES "}"

TEST_WITH_TOOLS(what_is_held_is_told_as_the_last_update_saw_it_and_let_go_with_the_focus, register_game) {
    CHECK(open_client(&agent, port));
    platform_api->loop_pause();
    cog_input_gamepad_connect("Player's", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    send_steps(&agent, KEY("down", "W") "," KEY("down", "KP_ENTER") ",{\"kind\":\"mouse_down\",\"button\":\"right\"},"
                       AT("touch_down", "5", "6") "," GAMEPAD("down", "south")
                       ",{\"kind\":\"gamepad_axis\",\"axis\":\"left_x\",\"value\":0.3}");
    read_update(&agent, true);
    check_state("\"keys\":[],\"mouse\":{\"x\":0,\"y\":0,\"buttons\":[]},\"fingers\":[],\"gamepads\":[]");
    run_update();
    check_state("\"keys\":[\"W\",\"KP_ENTER\"],\"mouse\":{\"x\":5,\"y\":6,\"buttons\":[\"left\",\"right\"]},"
                "\"fingers\":[{\"x\":5,\"y\":6}],\"gamepads\":[" PLAYERS_PAD "," AGENTS_PAD("\"south\"") "]");
    platform_api->test_window_focus(false);
    run_update();
    check_state("\"keys\":[],\"mouse\":{\"x\":5,\"y\":6,\"buttons\":[]},\"fingers\":[],"
                "\"gamepads\":[" PLAYERS_PAD "," AGENTS_PAD("") "]");
}

TEST_WITH_TOOLS(a_list_that_needs_a_gamepad_with_no_slot_free_says_so_and_lets_go_of_what_it_holds, register_game) {
    CHECK(open_client(&agent, port));
    // The agent's own is given up first, for another to take its slot.
    send_steps(&agent, GAMEPAD("down", "south") ",{\"kind\":\"gamepad_disconnect\"},{\"kind\":\"gamepad_disconnect\"}");
    read_update(&agent, false);
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        CHECK_EQ_UINT(slot, platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN));
    send_steps(&agent, KEY("down", "W") "," GAMEPAD("down", "south"));
    CHECK_EQ_INT(200, wait_for_answer(&agent));
    bool has_failed;
    CHECK_EQ_STR("steps[1] needs a gamepad, and no slot is free for yours: the game has 4 connected",
                 read_result(&agent, &has_failed));
    CHECK(has_failed);
    step();
    CHECK(!platform_api->is_key_down(COG_KEY_W));
}

// ---- a wait the loop is paused or resumed in, two lists, and one given up

// Sends a list that puts W down, and runs the game until an update has seen it.
static void begin_holding(client *from, const char *steps) {
    CHECK(open_client(from, port));
    seen[0] = 0;
    w_updates = 0;
    send_steps(from, steps);
    while (!w_updates) step();
}

TEST_WITH_TOOLS(a_pause_and_a_resume_during_a_wait_leave_it_as_long_as_it_was, register_game) {
    static const struct {
        bool starts_paused, resumes, pauses; // the last two within one frame
    } cases[] = {{true, true, false}, {false, false, true}, {true, true, true}};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        if (cases[i].starts_paused) platform_api->loop_pause();
        begin_holding(&agent, KEY("down", "W") "," WAIT("20") "," KEY("up", "W"));
        if (cases[i].resumes) platform_api->loop_resume();
        if (cases[i].pauses) platform_api->loop_pause();
        read_update(&agent, cases[i].pauses);
        CHECK_EQ_INT(cases[i].pauses, platform_api->is_loop_paused());
        CHECK_EQ_UINT(20, w_updates);
        close_socket(agent.socket);
    }
}

TEST_WITH_TOOLS(two_lists_waits_on_a_paused_game_run_one_after_the_other_each_in_its_own_order, register_game) {
    platform_api->loop_pause();
    step();
    uint64_t start = updates;
    client second;
    begin_holding(&agent, KEY("down", "W") "," WAIT("20") "," KEY("up", "W"));
    CHECK(open_client(&second, port));
    send_steps(&second, "{\"kind\":\"mouse_down\"}," WAIT("5") ",{\"kind\":\"mouse_up\"}");
    CHECK_EQ_UINT(start + 20, read_update(&agent, true));
    CHECK_EQ_UINT(start + 25, read_update(&second, true));
    CHECK_EQ_UINT(20, w_updates);
    CHECK_EQ_UINT(start + 25, updates);
    seen[0] = 0;
    run_update();
    CHECK_EQ_STR("R|", seen);
}

TEST_WITH_TOOLS(a_wait_behind_a_step_given_up_is_no_longer_for_a_step_begun_after_it, register_game) {
    platform_api->loop_pause();
    client leaving, last;
    CHECK(open_client(&leaving, port));
    send_call(&leaving, "platform_step", "\"updates\":1000");
    while (!platform_api->loop_get_steps_left()) step();
    begin_holding(&agent, KEY("down", "W") "," WAIT("20") "," KEY("up", "W"));
    close_socket(leaving.socket);
    while (platform_api->loop_get_steps_left() > 20) step();
    uint64_t dropped_at = updates;
    CHECK(open_client(&last, port));
    send_call(&last, "platform_step", "\"updates\":100");
    CHECK_EQ_UINT(dropped_at + 20, read_update(&agent, true));
    CHECK_EQ_UINT(dropped_at + 120, read_update(&last, true));
}

TEST_WITH_TOOLS(a_list_given_up_runs_no_further_and_lets_go_of_what_it_holds, register_game) {
    for (int is_paused = 0; is_paused < 2; is_paused++) {
        if (is_paused) platform_api->loop_pause();
        begin_holding(&agent, KEY("tap", "SPACE") "," KEY("down", "W") ",{\"kind\":\"mouse_down\"},"
                              AT("touch_down", "3", "4") ",{\"kind\":\"composition\",\"text\":\"n\"},"
                              GAMEPAD("down", "east") ",{\"kind\":\"gamepad_axis\",\"axis\":\"right_trigger\",\"value\":1},"
                              WAIT("1000000") "," AT("click", "7", "7"));
        close_socket(agent.socket);
        if (is_paused) {
            while (platform_api->loop_get_steps_left()) step();
            uint64_t stopped = updates;
            step();
            CHECK_EQ_UINT(stopped, updates);
            CHECK(platform_api->is_loop_paused());
            run_update();
        } else {
            while (platform_api->is_key_down(COG_KEY_W)) step();
        }
        CHECK(platform_api->is_key_released(COG_KEY_W));
        CHECK(platform_api->is_mouse_button_released(COG_MOUSE_LEFT));
        CHECK(!strstr(seen, "7,7"));
        const char *last_seen = strstr(seen, "rR");
        CHECK_EQ_STR("rRup3,4 no east |", last_seen ? last_seen : seen);
    }
}

// ---- cog_run's frames

static uint64_t tapped_update; // that saw W pressed, an atomic
static uint32_t is_held;       // an atomic: that update does not end until it is 0
static uint64_t drawn;         // the updates run as the last frame was drawn

static void see_tap(void *) {
    uint64_t update = __atomic_add_fetch(&updates, 1, __ATOMIC_SEQ_CST);
    if (!platform_api->is_key_pressed(COG_KEY_W)) return;
    __atomic_store_n(&tapped_update, update, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&is_held, __ATOMIC_SEQ_CST)) now += 1; // so that its frame gives it up
    while (__atomic_load_n(&is_held, __ATOMIC_SEQ_CST)) cog_wait(&is_held, 1);
}

static void draw(void *, cog_gfx_texture) {
    drawn = __atomic_load_n(&updates, __ATOMIC_SEQ_CST);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void run_frame(void) {
    now += 1.0 / 60;
    cog_loop_frame();
    receive_some(&agent);
}

// A tap whose update outlasts three frames, where a worker runs it: no answer comes until it has ended and been drawn.
TEST_CHILD(taps_across_frames) {
    port = find_free_port();
    compose_with_mcp();
    register_game();
    platform_api->on_update(see_tap, nullptr);
    platform_api->on_render(draw, nullptr);
    test_allocations_api.get_time = get_time_now;
    cog_hooks.clock = get_time_now;
    cog_hooks.acquire = acquire_fake;
    cog_loop_start();
    cog_loop_frame();
    cog_loop_wait_for_update();
    CHECK(open_client(&agent, port));
    // Inline, the update ends in its own frame, which draws it and answers.
    bool outlasts_its_frame = core_api->job_get_worker_count() > 0;
    is_held = outlasts_its_frame;
    send_steps(&agent, KEY("tap", "W"));
    while (!__atomic_load_n(&tapped_update, __ATOMIC_SEQ_CST)) run_frame();
    if (outlasts_its_frame) {
        for (int frame = 0; frame < 3; frame++) run_frame();
        CHECK_EQ_UINT(0, agent.received_size);
        CHECK_EQ_UINT(tapped_update - 1, drawn);
    }
    __atomic_store_n(&is_held, 0, __ATOMIC_SEQ_CST);
    cog_wake_all(&is_held);
    cog_loop_wait_for_update();
    uint64_t ran = updates;
    if (outlasts_its_frame) run_frame();
    CHECK_EQ_UINT(ran, drawn);
    int status;
    do receive_some(&agent);
    while (!(status = take_answer(&agent)) && !agent.is_ended);
    CHECK_EQ_INT(200, status);
    bool has_failed;
    char expected[64];
    snprintf(expected, sizeof expected, "{\"is_paused\":false,\"update\":%llu}", (unsigned long long)ran);
    CHECK_EQ_STR(expected, read_result(&agent, &has_failed));
}

TEST(a_list_is_answered_in_the_frame_that_draws_the_update_that_saw_its_last_input) {
    struct test_child child;
    SPAWN(taps_across_frames, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
