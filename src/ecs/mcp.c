// ecs's tools for an agent, ecs_worlds, ecs_entities and ecs_entity: a game's worlds, their entities and the values
// these have (architecture.md, MCP: cog's tools). They reach ecs through its api and its plain exports alone, know a
// component by its description, and are linked only into a game that calls cog_ecs_mcp_register.

#include "ecs/api.h"
#include "ecs/world_tree.h"
#include "mcp/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- a call and what it names

// A world as a call looks at it, there until the call returns.
typedef struct world_view {
    cog_mcp_call call;
    cog_world world;
    const cog_world_head *head;
    ecs_world_tree tree;
} world_view;

typedef struct component_list {
    cog_component *components;
    uint32_t count;
} component_list;

constexpr size_t ID_TEXT_SIZE = sizeof "4294967295:4294967295";

static void format_entity(char text[static ID_TEXT_SIZE], cog_entity entity) {
    snprintf(text, ID_TEXT_SIZE, "%" PRIu32 ":%" PRIu32, entity.index, entity.generation);
}

// A world's id as text: its handle's index and counter, without the table's tag between them.
static void format_world(char text[static ID_TEXT_SIZE], cog_world world) {
    snprintf(text, ID_TEXT_SIZE, "%" PRIu32 ":%" PRIu32, (uint32_t)world.id, (uint32_t)(world.id >> 40));
}

// Fails the call with a text, and gives false, for a function that tells whether the call goes on.
[[gnu::format(printf, 2, 3)]]
static bool refuse(cog_mcp_call call, const char *fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    mcp_api->call_fail(call, text);
    return false;
}

static world_view view_world(cog_mcp_call call, cog_world world) {
    const cog_world_head *head = ecs_api->world_head(world, nullptr);
    return (world_view){call, world, head, ecs_world_tree_read(head, ecs_api->component_get_desc)};
}

// Reads an entity's id, text, and finds its world. False, failing the call, for what is no id and for one of nothing
// alive.
static bool find_entity(cog_mcp_call call, const char *text, cog_entity *entity, cog_world *world) {
    char *end, same[ID_TEXT_SIZE];
    entity->index = (uint32_t)strtoul(text, &end, 10);
    entity->generation = *end ? (uint32_t)strtoul(end + 1, nullptr, 10) : 0;
    format_entity(same, *entity);
    if (strcmp(same, text) != 0) return refuse(call, "'%.64s' is no entity's id, which is as \"12:1\"", text);
    uint32_t count;
    const cog_world *worlds = ecs_api->get_worlds(&count);
    for (uint32_t i = 0; i < count; i++) {
        *world = worlds[i];
        if (ecs_api->entity_is_alive(*world, *entity)) return true;
    }
    return refuse(call, "no entity %s is alive in any world: it was destroyed, or never was", text);
}

// Finds the world the call names, or the only one where it names none. False, failing the call, where there is no such
// world, or several and none is named, naming those there are.
static bool find_world(cog_mcp_call call, cog_world *world) {
    const char *wanted = mcp_api->call_get_string(call, "world", nullptr);
    char names[256] = "", name[ID_TEXT_SIZE];
    uint32_t count;
    const cog_world *worlds = ecs_api->get_worlds(&count);
    for (uint32_t i = 0; i < count; i++) {
        *world = worlds[i];
        format_world(name, *world);
        if (wanted ? strcmp(wanted, name) == 0 : count == 1) return true;
        size_t size = strlen(names);
        snprintf(names + size, sizeof names - size, "%s%s", i ? ", " : "", name);
    }
    if (!count) return refuse(call, "the game has no world yet");
    if (wanted) return refuse(call, "no world is '%.64s'; there are %s", wanted, names);
    return refuse(call, "there are several worlds, so give one of them as world: %s", names);
}

// Reads the components a list of the call's names, each once. False, failing the call, for a name nothing is
// registered under.
static bool read_components(cog_mcp_call call, const char *list, component_list *read) {
    uint32_t count = mcp_api->call_get_count(call, list);
    *read = (component_list){COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_component, count + 1)};
    for (uint32_t i = 0; i < count; i++) {
        const char *name = mcp_api->call_get_item_string(call, list, i);
        cog_component component = ecs_api->component_find(name);
        if (!component) return refuse(call, "%s: no component is registered as '%.128s'", list, name);
        bool is_there = false;
        for (uint32_t j = 0; j < read->count; j++) is_there |= read->components[j] == component;
        if (!is_there) read->components[read->count++] = component;
    }
    return true;
}

// ---- what an answer says of an entity

static component_list get_components(const world_view *view, cog_entity entity) {
    const cog_table *table = cog_world_record(view->head, entity)->table;
    return (component_list){table->components, table->component_count};
}

static const char *get_component_name(cog_component component) {
    const char *name = nullptr;
    ecs_api->component_info(component, &name, nullptr);
    return name;
}

// Whether cog knows more of a component than its name: a field of it, or that it is a tag, described.
static bool is_known(cog_component component) {
    cog_component_desc desc;
    uint32_t size;
    return ecs_api->component_get_desc(component, &desc) && ecs_api->component_info(component, nullptr, &size) &&
           (desc.field_count || desc.inspected_count || !size);
}

static void write_component_names(cog_mcp_call call, const char *name, component_list list) {
    mcp_api->call_begin_list(call, name);
    for (uint32_t i = 0; i < list.count; i++)
        mcp_api->call_write_string(call, nullptr, get_component_name(list.components[i]));
    mcp_api->call_end_list(call);
}

static void write_entity_field(void *, cog_json_writer *out, const char *name, cog_entity entity) {
    char id[ID_TEXT_SIZE];
    format_entity(id, entity);
    cog_json_write_string(out, name, id);
}

// Writes the fields of one table of a component into the object open in the answer, nothing where it has none.
static void write_fields(const world_view *view, cog_component component, const void *value, bool is_inspected) {
    cog_json_writer fields = {};
    bool is_written = cog_component_write_json(
        component, &fields, nullptr, value,
        &(cog_component_writing){.write_entity = write_entity_field, .time = ecs_api->world_get_time(view->world),
                                 .is_inspected = is_inspected});
    if (is_written) mcp_api->call_write_json(view->call, nullptr, fields.ptr);
    core_api->free(fields.ptr);
}

// Whether write_values has something of a component entity has: in what can only be read its inspected fields and all
// of what a module derived, and elsewhere the main fields of the rest.
static bool has_values(cog_component component, bool is_derived, bool is_inspected) {
    cog_component_desc desc;
    if (!is_known(component) || !ecs_api->component_get_desc(component, &desc)) return false;
    bool has_main = desc.field_count || !desc.inspected_count; // a tag has nothing in either
    return is_inspected ? is_derived || desc.inspected_count : has_main && !is_derived;
}

// Writes the values entity has of the listed components, as the object name: those the game gives, or with is_inspected
// those that can only be read. One with nothing in it is left out, but for keeps_empty.
static void write_values(const world_view *view, cog_entity entity, component_list list, const char *name,
                         bool is_inspected, bool keeps_empty) {
    bool has_begun = keeps_empty;
    if (has_begun) mcp_api->call_begin_object(view->call, name);
    for (uint32_t i = 0; i < list.count; i++) {
        cog_component component = list.components[i];
        const void *value = ecs_api->entity_read(view->world, entity, component);
        bool is_derived = ecs_api->component_is_derived(view->world, entity, component);
        if (!value || !has_values(component, is_derived, is_inspected)) continue;
        if (!has_begun) mcp_api->call_begin_object(view->call, name);
        has_begun = true;
        mcp_api->call_begin_object(view->call, get_component_name(component));
        if (is_inspected == is_derived) write_fields(view, component, value, false);
        if (is_inspected) write_fields(view, component, value, true);
        mcp_api->call_end_object(view->call);
    }
    if (has_begun) mcp_api->call_end_object(view->call);
}

static void write_entity_id(cog_mcp_call call, const char *name, cog_entity entity) {
    char id[ID_TEXT_SIZE];
    format_entity(id, entity);
    mcp_api->call_write_string(call, name, id);
}

// Writes the parent of the entity at index, none for a root, and how many are directly below it.
static void write_place(const world_view *view, uint32_t index) {
    const ecs_tree_entry *entries = view->tree.entries;
    if (entries[index].parent) write_entity_id(view->call, "parent", entries[entries[index].parent].entity);
    uint32_t child_count = 0;
    for (uint32_t child = entries[index].first_child; child; child = entries[child].next) child_count++;
    mcp_api->call_write_number(view->call, "child_count", child_count);
}

// Writes all there is to say of one entity alive into the object that is open.
static void write_entity(cog_mcp_call call, cog_world world, cog_entity entity) {
    world_view view = view_world(call, world);
    component_list list = get_components(&view, entity);
    cog_arena *arena = core_api->get_thread_arena();
    component_list derived = {COG_ARENA_ALLOC_ARRAY(arena, cog_component, list.count + 1)};
    component_list undescribed = {COG_ARENA_ALLOC_ARRAY(arena, cog_component, list.count + 1)};
    for (uint32_t i = 0; i < list.count; i++) {
        cog_component component = list.components[i];
        if (ecs_api->component_is_derived(world, entity, component)) derived.components[derived.count++] = component;
        if (!is_known(component)) undescribed.components[undescribed.count++] = component;
    }
    char world_id[ID_TEXT_SIZE];
    format_world(world_id, world);
    write_entity_id(call, "id", entity);
    mcp_api->call_write_string(call, "world", world_id);
    write_place(&view, ecs_world_tree_find(&view.tree, entity));
    write_values(&view, entity, list, "components", false, true);
    write_values(&view, entity, list, "inspected", true, false);
    if (derived.count) write_component_names(call, "derived", derived);
    if (undescribed.count) write_component_names(call, "undescribed", undescribed);
}

// ---- the tools

static void describe_worlds(cog_mcp_call call) {
    uint32_t count;
    const cog_world *worlds = ecs_api->get_worlds(&count);
    mcp_api->call_begin_list(call, "worlds");
    for (uint32_t i = 0; i < count; i++) {
        world_view view = view_world(call, worlds[i]);
        uint32_t *entity_counts = core_api->arena_alloc_zero(
            core_api->get_thread_arena(), (view.tree.last_component + 1) * sizeof(uint32_t), alignof(uint32_t));
        for (uint32_t j = 0; j < view.tree.alive_count; j++) {
            component_list list = get_components(&view, view.tree.alive[j]);
            for (uint32_t k = 0; k < list.count; k++) entity_counts[list.components[k]]++;
        }
        char id[ID_TEXT_SIZE];
        format_world(id, worlds[i]);
        mcp_api->call_begin_object(call, nullptr);
        mcp_api->call_write_string(call, "id", id);
        mcp_api->call_write_number(call, "entity_count", view.tree.alive_count);
        mcp_api->call_begin_object(call, "components");
        for (cog_component component = 1; component <= view.tree.last_component; component++)
            if (entity_counts[component])
                mcp_api->call_write_number(call, get_component_name(component), entity_counts[component]);
        mcp_api->call_end_object(call);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
}

// What a call of ecs_entities asks for.
typedef struct search {
    cog_world world;
    cog_entity below; // {0} for the whole world
    component_list with, without, values;
    double max_count;
} search;

// Reads a search; false, failing the call, where something of it is wrong.
static bool read_search(cog_mcp_call call, search *search) {
    search->max_count = mcp_api->call_get_number(call, "max_count", 100);
    if (!(search->max_count >= 0 && search->max_count == floor(search->max_count)))
        return refuse(call, "max_count must be a whole number, 0 or more");
    const char *below = mcp_api->call_get_string(call, "below", nullptr);
    if (below && !find_entity(call, below, &search->below, &search->world)) return false;
    if (!below || mcp_api->call_has_argument(call, "world")) {
        cog_world named;
        if (!find_world(call, &named)) return false;
        if (below && named.id != search->world.id)
            return refuse(call, "%s is in another world than the one given", below);
        search->world = named;
    }
    if (!read_components(call, "with", &search->with) || !read_components(call, "without", &search->without) ||
        !read_components(call, "values", &search->values))
        return false;
    for (uint32_t i = 0; i < search->values.count; i++) {
        cog_component component = search->values.components[i];
        if (!is_known(component))
            return refuse(call, "values: '%.128s' has no field described, so there is nothing to show",
                          get_component_name(component));
    }
    return true;
}

static bool is_match(const world_view *view, cog_entity entity, const search *search) {
    const cog_table *table = cog_world_record(view->head, entity)->table;
    for (uint32_t i = 0; i < search->with.count; i++)
        if (cog_table_find(table, search->with.components[i]) == UINT32_MAX) return false;
    for (uint32_t i = 0; i < search->without.count; i++)
        if (cog_table_find(table, search->without.components[i]) != UINT32_MAX) return false;
    return true;
}

static void list_entities(cog_mcp_call call) {
    search search = {};
    if (!read_search(call, &search)) return;
    world_view view = view_world(call, search.world);
    bool lists_one_level = !search.with.count && !search.without.count;
    uint32_t top = ecs_world_tree_find(&view.tree, search.below), count = 0;
    mcp_api->call_begin_list(call, "entities");
    for (uint32_t at = top; (at = ecs_world_tree_find_next_below(&view.tree, top, at, lists_one_level && at != top));) {
        cog_entity entity = view.tree.entries[at].entity;
        if (!is_match(&view, entity, &search) || ++count > search.max_count) continue;
        mcp_api->call_begin_object(call, nullptr);
        write_entity_id(call, "id", entity);
        write_place(&view, at);
        write_component_names(call, "components", get_components(&view, entity));
        write_values(&view, entity, search.values, "values", false, false);
        write_values(&view, entity, search.values, "inspected", true, false);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
    mcp_api->call_write_number(call, "count", count);
}

static void describe_entity(cog_mcp_call call) {
    cog_entity entity;
    cog_world world;
    if (find_entity(call, mcp_api->call_get_string(call, "entity", ""), &entity, &world))
        write_entity(call, world, entity);
}

// ---- registering

// Answers a call at once by payload, a function above, which leaves what it allocates in the thread's arena.
static bool answer_in_arena(void *payload, void *, cog_mcp_call call) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    ((void (*)(cog_mcp_call))payload)(call);
    core_api->arena_reset_to(arena, mark);
    return true;
}

void cog_ecs_mcp_register(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "ecs_worlds",
        .description =
            "Lists the game's worlds, which hold its things as entities made of components. Each has: id; "
            "entity_count; and components, how many of its entities have each component, by its name. A world has no "
            "name, so tell it by its components: the one full of cog_ui_element is the interface's.",
        .call = answer_in_arena,
        .payload = (void *)describe_worlds,
        .is_read_only = true,
    });
    static const cog_mcp_parameter search_parameters[] = {
        {.name = "world",
         .type = COG_MCP_STRING,
         .description = "The world's id, from ecs_worlds. Needed only where there are several and below is not given."},
        {.name = "below", .type = COG_MCP_STRING, .description = "Only what is below the entity of this id."},
        {.name = "with",
         .type = COG_MCP_STRINGS,
         .description = "Names of components. Searches every depth for entities that have all of them."},
        {.name = "without",
         .type = COG_MCP_STRINGS,
         .description = "Names of components. Searches every depth for entities that have none of them."},
        {.name = "values",
         .type = COG_MCP_STRINGS,
         .description = "Names of components whose values to show, of each entity that has them."},
        {.name = "max_count", .type = COG_MCP_NUMBER, .description = "How many to list at most. Default 100."},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "ecs_entities",
        .description =
            "Lists a world's entities. With neither with nor without it lists one level of the world's tree: its "
            "roots, or the children of below. With either it searches every depth, in the world or below that entity. "
            "Each has: id; parent, left out for a root; child_count, those directly below it; components, their names; "
            "and, where values asks, values and inspected, the fields that can only be read. count is how many "
            "matched, listed or not. To see one whole, call ecs_entity.",
        .parameters = search_parameters,
        .parameter_count = sizeof search_parameters / sizeof *search_parameters,
        .call = answer_in_arena,
        .payload = (void *)list_entities,
        .is_read_only = true,
    });
    static const cog_mcp_parameter entity_parameters[] = {
        {.name = "entity",
         .type = COG_MCP_STRING,
         .description = "The entity's id, such as 12:1, from ecs_entities or ui_elements.",
         .is_required = true},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "ecs_entity",
        .description =
            "Shows one entity with its values: id; world; parent, left out for a root; child_count; components, the "
            "fields of each, another entity as its id; inspected, what can only be read; derived, the components cog "
            "put there itself; and undescribed, those of which only the name is known. The last three are left out "
            "where empty. NaN and infinite numbers are strings, a resource with no id is its number, such as "
            "0x0000000100000005, and the time something was made is how many seconds ago that was. Values derived from "
            "others are as the last update left them.",
        .parameters = entity_parameters,
        .parameter_count = sizeof entity_parameters / sizeof *entity_parameters,
        .call = answer_in_arena,
        .payload = (void *)describe_entity,
        .is_read_only = true,
    });
}
