// ui_elements, called by the tests' own client in a game on headless: what it lists and in which order, what it says of
// each, a click where it says pressing the element, a dialog over it, and its waiting for a match (architecture.md,
// MCP: cog's tools, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/calls.h"
#include "mcp/game.h"
#include "scene/entities.h"

// ---- the game: a menu, whose start button counts its clicks and opens a dialog, and a ui of its own with a timer

static cog_world worlds[2];
static cog_scene scenes[2];
static cog_ui uis[2];
static cog_entity root, start;
static uint32_t start_clicks;
static uint32_t updates_to_late; // until it adds the element named late, 0 for never

static cog_entity add(cog_world world, cog_entity parent, const char *name, cog_ui_element element) {
    const cog_node node = {.parent = parent};
    const cog_ui_name named = {name};
    const cog_component components[] = {scene_api->node_component(), ui_api->element_component(),
                                        ui_api->name_component()};
    return entity_in(world, components, (const void *const[]){&node, &element, &named}, name ? 3 : 2);
}

// A panel at x, y in its parent, with flags more.
static cog_ui_element panel(float x, float y, float width, float height, uint32_t flags) {
    return (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | flags, .edges = {x, y, 0, 0}, .width = width,
                            .height = height, .color = {90, 90, 90, 255}};
}

static cog_gfx_text make_text(const char *string, uint32_t mask) {
    return gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
                                &(cog_gfx_text_style){.size = 20, .mask = mask});
}

static cog_ui_element label(const char *string, uint32_t mask) {
    return (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .text = make_text(string, mask)};
}

// A text field in world under parent, holding string, its text sharing mask.
static void add_field(cog_world world, cog_entity parent, const char *string, uint32_t mask) {
    cog_ui_element element = panel(0, 300, 100, 30, 0);
    element.text = make_text("not shown", mask);
    put(world, add(world, parent, nullptr, element), ui_api->field_component(),
        &(cog_ui_field){.string = (char *)string});
}

// A camera of one unit a pixel, with a root as large as the window, which shows nothing.
static cog_entity make_screen(int i) {
    worlds[i] = ecs_api->world_create();
    scenes[i] = scene_api->create(worlds[i]);
    uis[i] = ui_api->create(scenes[i]);
    const cog_node node = {};
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .order = i};
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->camera_component()};
    cog_entity eye = entity_in(worlds[i], components, (const void *const[]){&node, &transform, &camera}, 3);
    return add(worlds[i], eye, nullptr, (cog_ui_element){.width = 1280, .height = 720});
}

static void make_menu(void) {
    root = make_screen(0);
    start = add(worlds[0], root, "start", panel(100, 50, 200, 40, COG_UI_TARGET));
    add(worlds[0], start, nullptr, label("Start the \"game\"", 0));
    cog_ui_element options = panel(100, 100, 200, 40, COG_UI_FOCUSABLE);
    options.states = COG_UI_DISABLED | COG_UI_GAME_STATE << 2;
    cog_ui_element options_label = label("Options", 0);
    options_label.states = COG_UI_ACTIVE;
    add(worlds[0], add(worlds[0], root, "options", options), nullptr, options_label);
    add(worlds[0], root, nullptr, panel(100, 150, 10, 10, 0)); // a plain box
    cog_ui_element picture = panel(120, 150, 10, 10, 0);
    picture.sprite = gfx_api->sprite_get("cog:sprites/white");
    add(worlds[0], root, "picture", picture);
    cog_entity hidden = add(worlds[0], root, "hidden", panel(100, 200, 200, 40, COG_UI_TARGET));
    put(worlds[0], hidden, scene_api->visibility_component(), &(cog_visibility){.visible = false, .layers = 1});
    add(worlds[0], root, nullptr, label("secret", '*'));
    add_field(worlds[0], root, "typed", 0);
    add_field(worlds[0], root, "secret", '*');
    // Half of it is cut away by the box it is in.
    cog_entity box = add(worlds[0], root, nullptr, panel(400, 50, 100, 100, 0));
    add(worlds[0], box, "cut", panel(50, 0, 100, 20, COG_UI_DRAGGABLE));
    add(worlds[1], make_screen(1), "timer", panel(1000, 0, 100, 20, 0));
}

static void update_menu(void *) {
    if (updates_to_late && !--updates_to_late) add(worlds[0], root, "late", panel(600, 50, 10, 10, 0));
    for (int i = 0; i < 2; i++) ui_api->input(uis[i]);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(uis[0], &count);
    for (uint32_t i = 0; i < count; i++)
        start_clicks += interactions[i].kind == COG_UI_CLICK && cog_entity_equal(interactions[i].entity, start);
    for (int i = 0; i < 2; i++) ui_api->update(uis[i]), scene_api->update(scenes[i]);
}

static void register_menu(void) {
    cog_gfx_headless_register();
    cog_gfx_default_font_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_ui_mcp_register();
    cog_platform_mcp_register();
    test_get_apis();
}

// ---- its answers

static client agent;

// Makes the menu, laid out with its texts measured, and connects.
static void start_game(void) {
    make_menu();
    platform_api->on_update(update_menu, nullptr);
    CHECK(open_client(&agent, port));
    while (gfx_api->font_get_state(gfx_api->font_get("cog:fonts/default")) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    for (int step = 0; step < 2; step++) CHECK(platform_api->test_step());
}

static void send_find(const char *arguments) {
    send_call(&agent, "ui_elements", arguments);
}

// The answer to the call sent, a tool's error as its text.
static const char *read_found(void) {
    bool has_failed;
    if (wait_for_answer(&agent) != 200) return "no answer";
    return read_result(&agent, &has_failed);
}

static const char *find(const char *arguments) {
    send_find(arguments);
    return read_found();
}

static double read_number(cog_json object, const char *name) {
    cog_json field = cog_mcp_json_find_field(object, name);
    return cog_json_get_type(&field) == COG_JSON_NUMBER ? cog_json_read_double(&field) : -1;
}

static double read_field(const char *answer, const char *name) {
    return read_number(open_json(answer), name);
}

// The elements an answer lists, at the first of them, or nothing where there is none.
static cog_json open_elements(const char *answer) {
    cog_json elements = cog_mcp_json_find_field(open_json(answer), "elements");
    if (cog_json_get_type(&elements) != COG_JSON_ARRAY) return (cog_json){};
    cog_json_begin_array(&elements);
    return cog_json_take_item(&elements) ? elements : (cog_json){};
}

// Moves on to the next element; false where there is none.
static bool take_next_element(cog_json *elements) {
    cog_json_skip(elements);
    return cog_json_take_item(elements);
}

// The elements an answer lists, each by its name, else its text in brackets, else a dot.
static const char *read_names(const char *answer) {
    static char names[1024];
    size_t size = 0;
    names[0] = 0;
    cog_json elements = open_elements(answer);
    if (cog_json_get_type(&elements) == COG_JSON_NONE) return names;
    do {
        char copy[64];
        cog_json name = cog_mcp_json_find_field(elements, "name"), text = cog_mcp_json_find_field(elements, "text");
        const char *format = ". ";
        if (cog_mcp_json_copy_string(name, copy, sizeof copy)) format = "%s ";
        else if (cog_mcp_json_copy_string(text, copy, sizeof copy)) format = "[%s] ";
        size += (size_t)snprintf(names + size, sizeof names - size, format, copy);
    } while (take_next_element(&elements));
    return names;
}

static const struct {
    const char *what, *arguments, *names;
    int count;
} searches[] = {
    {"by default", "", "start [Start the \"game\"] options [Options] picture [typed] . cut timer ", 9},
    {"all", "\"all\":true",
     ". start [Start the \"game\"] options [Options] . picture hidden . [typed] . . cut . timer ", 15},
    {"by a name", "\"name\":\"options\"", "options ", 1},
    {"by a part of a name", "\"name\":\"option\"", "", 0},
    {"by a hidden one's name", "\"name\":\"hidden\"", "", 0},
    {"by a hidden one's name, among all", "\"name\":\"hidden\",\"all\":true", "hidden ", 1},
    {"by a part of the text", "\"text\":\"t the \\\"\"", "[Start the \"game\"] ", 1},
    {"by what is typed in a field", "\"text\":\"type\"", "[typed] ", 1},
    {"by a text in another case", "\"text\":\"options\"", "", 0},
    {"by a masked text", "\"text\":\"secret\",\"all\":true", "", 0},
    {"by a name and a text of two", "\"name\":\"start\",\"text\":\"Start\"", "", 0},
    {"fewer than there are", "\"max_count\":2", "start [Start the \"game\"] ", 9},
    {"none, counted", "\"max_count\":0", "", 9},
};

TEST_WITH_TOOLS(ui_elements_lists_what_an_agent_could_name_or_click, register_menu) {
    start_game();
    for (size_t i = 0; i < sizeof searches / sizeof *searches; i++) {
        const char *answer = find(searches[i].arguments);
        if (strcmp(searches[i].names, read_names(answer)) != 0 || read_field(answer, "count") != searches[i].count)
            printf("%s: %s\nin place of: %s\n", searches[i].what, answer, searches[i].names);
    }
    CHECK_EQ_STR("max_count must be a whole number, 0 or more", find("\"max_count\":-1"));
    CHECK_EQ_STR("wait_updates must be a whole number, 0 or more", find("\"wait_updates\":0.5"));

    for (int i = 0; i < 101; i++) add(worlds[0], root, "one of many", panel(0, 700, 10, 10, 0));
    CHECK(platform_api->test_step());
    const char *answer = find("\"name\":\"one of many\"");
    CHECK_EQ_INT(101, (int)read_field(answer, "count"));
    cog_json elements = open_elements(answer);
    int listed = 1;
    while (take_next_element(&elements)) listed++;
    CHECK_EQ_INT(100, listed);
}

// An answer's first element, less its id, which is checked to be entity's where it is one.
static const char *read_first(const char *answer, cog_entity entity) {
    static char text[1024];
    char id[64];
    cog_bytes element = cog_mcp_json_get_bytes(open_elements(answer));
    int size = snprintf(id, sizeof id, "{\"id\":\"%u:%u\",", (unsigned)entity.index, (unsigned)entity.generation);
    snprintf(text, sizeof text, "%.*s", (int)element.size, element.ptr ? (const char *)element.ptr : "");
    if (entity.index && strncmp(text, id, (size_t)size) != 0) printf("%s has not the id %s\n", text, id);
    char *end = strchr(text, ',');
    return end ? end + 1 : text;
}

TEST_WITH_TOOLS(ui_elements_says_where_an_element_is_and_what_a_click_there_reaches, register_menu) {
    start_game();
    static const cog_entity any;
    CHECK_EQ_STR("\"name\":\"options\",\"rect\":{\"x\":100,\"y\":100,\"width\":200,\"height\":40},"
                 "\"states\":[\"disabled\",\"game_2\"],\"is_reachable\":true}",
                 read_first(find("\"name\":\"options\""), any));
    // A label is in its button's states, and a click on it reaches the button.
    CHECK(strstr(read_first(find("\"text\":\"Options\""), any),
                 "\"states\":[\"disabled\",\"active\",\"game_2\"],\"is_reachable\":true}"));
    CHECK_EQ_STR("\"name\":\"picture\",\"picture\":\"cog:sprites/white\",\"rect\":{\"x\":120,\"y\":150,\"width\":10,"
                 "\"height\":10},\"states\":[],\"is_reachable\":false}",
                 read_first(find("\"name\":\"picture\""), any));
    CHECK_EQ_STR("\"name\":\"cut\",\"rect\":{\"x\":450,\"y\":50,\"width\":50,\"height\":20},\"states\":[],"
                 "\"is_reachable\":true}",
                 read_first(find("\"name\":\"cut\""), any));
    CHECK_EQ_STR("\"name\":\"hidden\",\"states\":[],\"is_reachable\":false}",
                 read_first(find("\"name\":\"hidden\",\"all\":true"), any));

    // What floats takes none of its anchor's states, and a scrollbar's track not its area's hover.
    cog_ui_element disabled = panel(500, 300, 100, 100, 0);
    disabled.states = COG_UI_DISABLED;
    add(worlds[0], add(worlds[0], root, nullptr, disabled), "tip", panel(0, 0, 10, 10, COG_UI_FLOATING));
    cog_entity area = add(worlds[0], root, "area", panel(700, 300, 100, 100, COG_UI_SCROLL_Y | COG_UI_TARGET));
    add(worlds[0], area, nullptr, panel(0, 0, 10, 500, 0));
    add(worlds[0], area, "track", (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10, .color = {90, 90, 90, 255}});
    platform_api->test_mouse_move((cog_vec2){720, 320});
    CHECK(platform_api->test_step());
    CHECK(strstr(find("\"name\":\"tip\""), "\"states\":[],"));
    CHECK(strstr(find("\"name\":\"area\""), "\"states\":[\"hovered\"],"));
    CHECK(strstr(find("\"name\":\"track\""), "\"states\":[],\"is_reachable\":true"));

    // An agent finds the button and clicks the middle of its rectangle.
    static const char start_text[] = "\"name\":\"start\",\"rect\":{\"x\":100,\"y\":50,\"width\":200,\"height\":40},"
                                     "\"states\":[%s],\"is_reachable\":%s}";
    const char *answer = find("\"name\":\"start\"");
    cog_json rect = cog_mcp_json_find_field(open_elements(answer), "rect");
    char expected[256];
    snprintf(expected, sizeof expected, "\"steps\":[{\"kind\":\"click\",\"x\":%g,\"y\":%g}]",
             read_number(rect, "x") + read_number(rect, "width") / 2,
             read_number(rect, "y") + read_number(rect, "height") / 2);
    send_call(&agent, "platform_input", expected);
    CHECK_EQ_INT(200, wait_for_answer(&agent));
    CHECK_EQ_UINT(1, start_clicks);
    snprintf(expected, sizeof expected, start_text, "\"hovered\"", "true");
    CHECK_EQ_STR(expected, read_first(find("\"name\":\"start\""), start));

    // A dialog over the whole screen covers it.
    add(worlds[0], root, "dialog", panel(0, 0, 1280, 720, COG_UI_TARGET | COG_UI_KEEP_FOCUS_INSIDE | COG_UI_FLOATING));
    CHECK(platform_api->test_step());
    snprintf(expected, sizeof expected, start_text, "", "false");
    CHECK_EQ_STR(expected, read_first(find("\"name\":\"start\""), start));
    CHECK(strstr(find("\"text\":\"Start\""), "\"is_reachable\":false"));
    CHECK(strstr(find("\"name\":\"dialog\""), "\"is_reachable\":true"));
}

TEST_WITH_TOOLS(ui_elements_waits_for_a_match_and_not_while_paused, register_menu) {
    start_game();
    double before = read_field(find("\"max_count\":0"), "update");
    updates_to_late = 5;
    const char *answer = find("\"name\":\"late\",\"wait_updates\":1000");
    CHECK_EQ_STR("late ", read_names(answer));
    CHECK_EQ_INT(5, (int)(read_field(answer, "update") - before));

    // Nothing matches: it answers with none once the updates have passed.
    before = read_field(answer, "update");
    answer = find("\"name\":\"never\",\"wait_updates\":7");
    CHECK_EQ_INT(0, (int)read_field(answer, "count"));
    CHECK(strstr(answer, "{\"elements\":[],\"count\":0,\"update\":"));
    CHECK(read_field(answer, "update") - before >= 1 + 7); // an update came before the call's first frame

    // A pause ends a wait begun before it, and one begun while paused at once.
    send_find("\"name\":\"never\",\"wait_updates\":1000");
    CHECK(platform_api->test_step());
    platform_api->loop_pause();
    before = read_field(read_found(), "update");
    answer = find("\"name\":\"never\",\"wait_updates\":1000");
    CHECK_EQ_INT(0, (int)read_field(answer, "count"));
    CHECK_EQ_INT(0, (int)(read_field(answer, "update") - before));
}

#endif
