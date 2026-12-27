// ui's tool for agents, ui_elements: the elements an agent could name or click, and where (architecture.md, MCP: cog's
// tools). It reaches ui, and scene's tree its elements are in, through their apis alone, and is linked only into a game
// that calls cog_ui_mcp_register.

#include "ecs/api.h"
#include "gfx/api.h"
#include "mcp/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "ui/api.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// What a call keeps from frame to frame while it waits for a match.
typedef struct wait_state {
    bool has_begun;
    uint64_t first_update;
} wait_state;

// What a call asks for, and how many elements matched it.
typedef struct search {
    cog_mcp_call call;
    const char *name, *text; // NULL for any
    bool lists_all;
    double max_count;
    uint32_t count;
} search;

// The entity after entity in its world's tree, a node before what is under it; {0} after the last.
static cog_entity get_next_in_tree(cog_world world, cog_entity entity) {
    cog_entity next = scene_api->node_get_first_child(world, entity);
    while (!next.index && entity.index) {
        next = scene_api->node_get_next_sibling(world, entity);
        entity = scene_api->node_get_parent(world, entity);
    }
    return next;
}

static const cog_ui_element *read_element(cog_world world, cog_entity entity) {
    return ecs_api->entity_read(world, entity, ui_api->element_component());
}

// Whether entity, showing element, is a target, by its own flag or as what takes focus, is dragged or scrolls.
static bool is_target(cog_world world, cog_entity entity, const cog_ui_element *element) {
    static const uint32_t flags = COG_UI_TARGET | COG_UI_FOCUSABLE | COG_UI_DRAGGABLE | COG_UI_TRACK_X |
                                  COG_UI_TRACK_Y | COG_UI_THUMB;
    return element->flags & flags || ecs_api->entity_read(world, entity, ui_api->field_component());
}

// Whether a click at the middle of rect, entity's, hits it or, where it is no target, the target it is in.
static bool is_reachable(cog_ui ui, cog_world world, cog_entity entity, cog_rect rect) {
    cog_entity target = ui_api->get_target_at(ui, (cog_vec2){rect.x + rect.w / 2, rect.y + rect.h / 2});
    const cog_ui_element *element = read_element(world, entity);
    while (element && !is_target(world, entity, element)) {
        entity = scene_api->node_get_parent(world, entity);
        element = read_element(world, entity);
    }
    return element && cog_entity_equal(entity, target);
}

// The states entity is in, as ui's looks have them: its own, ui's and its parent's.
static uint32_t get_states(cog_world world, cog_entity entity) {
    uint32_t states = 0, inherited = UINT32_MAX;
    for (const cog_ui_element *element; (element = read_element(world, entity));) {
        const cog_ui_state *state = ecs_api->entity_read(world, entity, ui_api->state_component());
        states |= (element->states | (state ? state->states : 0)) & inherited;
        if (element->flags & COG_UI_FLOATING) break;
        if (element->flags & (COG_UI_TRACK_X | COG_UI_TRACK_Y)) inherited &= ~(COG_UI_HOVERED | COG_UI_PRESSED);
        entity = scene_api->node_get_parent(world, entity);
    }
    return states;
}

static void write_states(cog_mcp_call call, uint32_t states) {
    static const char *const names[] = {"disabled", "active", "focused", "hovered", "pressed", "editing"};
    static const uint32_t name_count = sizeof names / sizeof *names; // the game's own follow, from COG_UI_GAME_STATE
    mcp_api->call_begin_list(call, "states");
    for (uint32_t bit = 0; bit < 32; bit++) {
        if (!(states & 1u << bit)) continue;
        char game_name[16];
        snprintf(game_name, sizeof game_name, "game_%u", (unsigned)(bit - name_count));
        mcp_api->call_write_string(call, nullptr, bit < name_count ? names[bit] : game_name);
    }
    mcp_api->call_end_list(call);
}

// Counts entity, showing element, where it matches, and writes it while there are fewer than the most asked for.
static void add_match(search *search, cog_ui ui, cog_world world, cog_entity entity, const cog_ui_element *element) {
    const cog_ui_name *named = ecs_api->entity_read(world, entity, ui_api->name_component());
    const char *name = named ? named->name : nullptr, *text = nullptr;
    if (element->text.id) {
        cog_gfx_text_info info = gfx_api->text_get_info(element->text);
        const cog_ui_field *field = ecs_api->entity_read(world, entity, ui_api->field_component());
        // A text field shows what is typed, and a password is the player's alone.
        if (!info.style.mask) text = !field ? info.string : field->string ? field->string : "";
    }
    if (search->name && (!name || strcmp(name, search->name) != 0)) return;
    if (search->text && (!text || !strstr(text, search->text))) return;
    if (!search->lists_all && !name && !text && !is_target(world, entity, element)) return;
    cog_rect rect = ui_api->get_window_rect(ui, entity);
    bool is_visible = rect.w > 0 && rect.h > 0;
    if (!search->lists_all && !is_visible) return;

    cog_mcp_call call = search->call;
    if (!search->count++) mcp_api->call_begin_list(call, "elements");
    if (search->count > search->max_count) return;
    mcp_api->call_begin_object(call, nullptr);
    char id[32];
    snprintf(id, sizeof id, "%u:%u", (unsigned)entity.index, (unsigned)entity.generation);
    mcp_api->call_write_string(call, "id", id);
    if (name) mcp_api->call_write_string(call, "name", name);
    if (text) mcp_api->call_write_string(call, "text", text);
    const char *picture = core_api->resource_id_of(element->sprite.id);
    if (picture) mcp_api->call_write_string(call, "picture", picture);
    if (is_visible) {
        mcp_api->call_begin_object(call, "rect");
        mcp_api->call_write_number(call, "x", rect.x);
        mcp_api->call_write_number(call, "y", rect.y);
        mcp_api->call_write_number(call, "width", rect.w);
        mcp_api->call_write_number(call, "height", rect.h);
        mcp_api->call_end_object(call);
    }
    write_states(call, get_states(world, entity));
    mcp_api->call_write_bool(call, "is_reachable", is_visible && is_reachable(ui, world, entity, rect));
    mcp_api->call_end_object(call);
}

static bool is_count(double number) {
    return number >= 0 && number == floor(number);
}

static bool find_elements(void *, void *state, cog_mcp_call call) {
    wait_state *wait = state;
    search search = {
        .call = call,
        .name = mcp_api->call_get_string(call, "name", nullptr),
        .text = mcp_api->call_get_string(call, "text", nullptr),
        .lists_all = mcp_api->call_get_bool(call, "all", false),
        .max_count = mcp_api->call_get_number(call, "max_count", 100),
    };
    double updates = mcp_api->call_get_number(call, "wait_updates", 0);
    if (!is_count(search.max_count)) return mcp_api->call_fail(call, "max_count must be a whole number, 0 or more");
    if (!is_count(updates)) return mcp_api->call_fail(call, "wait_updates must be a whole number, 0 or more");

    uint32_t ui_count;
    const cog_ui *uis = ui_api->get_uis(&ui_count);
    for (uint32_t i = 0; i < ui_count; i++) {
        cog_world world = scene_api->get_world(ui_api->get_scene(uis[i]), "ui_elements");
        if (!world.id) continue;
        for (cog_entity at = scene_api->world_first_root(world); at.index; at = get_next_in_tree(world, at)) {
            const cog_ui_element *element = read_element(world, at);
            if (element) add_match(&search, uis[i], world, at, element);
        }
    }

    uint64_t update = mcp_api->call_get_update(call);
    if (!wait->has_begun) *wait = (wait_state){.has_begun = true, .first_update = update};
    if (!search.count) {
        if (!platform_api->is_loop_paused() && (double)(update - wait->first_update) < updates) return false;
        mcp_api->call_begin_list(call, "elements");
    }
    mcp_api->call_end_list(call);
    mcp_api->call_write_number(call, "count", search.count);
    return true;
}

void cog_ui_mcp_register(void) {
    static const cog_mcp_parameter parameters[] = {
        {.name = "name", .type = COG_MCP_STRING, .description = "Only elements the game gave exactly this name."},
        {.name = "text",
         .type = COG_MCP_STRING,
         .description = "Only elements whose text contains this, in the same case."},
        {.name = "all",
         .type = COG_MCP_BOOL,
         .description = "Also list hidden elements, and plain boxes and pictures. Default false."},
        {.name = "max_count", .type = COG_MCP_NUMBER, .description = "How many to list at most. Default 100."},
        {.name = "wait_updates",
         .type = COG_MCP_NUMBER,
         .description = "If nothing matches, wait up to this many game updates (usually 60 a second) for a match. "
                        "Default 0. A paused game does not wait. A call fails after 30 seconds."},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "ui_elements",
        .description =
            "Finds buttons, labels and other elements of the game's interface, and where to click them. Lists the "
            "visible ones that have a name or a text or take clicks, in the interface's order. Each has: id; name, "
            "text and picture (a file), each left out where it has none, and text also where it is masked, as a "
            "password; rect, its visible part in window pixels from the top left, left out where hidden; states, such "
            "as disabled, focused or pressed, game_0 and up being the game's own; and is_reachable, whether a click at "
            "the middle of rect lands on it, or on the button it is in, false where something covers it. A disabled "
            "one ignores clicks. count is how many matched, listed or not. To click one, click the middle of its rect.",
        .parameters = parameters,
        .parameter_count = sizeof parameters / sizeof *parameters,
        .call = find_elements,
        .state_size = sizeof(wait_state),
        .is_read_only = true,
    });
}
