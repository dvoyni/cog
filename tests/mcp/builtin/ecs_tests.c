// ecs_worlds, ecs_entities and ecs_entity, called by the tests' own client in games on headless: a game of ecs alone,
// over components of its own, and a ui's, whose element's id ecs_entity takes (architecture.md, MCP: cog's tools, and
// Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <math.h>
#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/calls.h"
#include "mcp/game.h"
#include "scene/entities.h"

// ---- the game's components

typedef struct links { cog_entity parent, next; } links;

typedef struct turret {
    float range;
    cog_entity barrel;
    float built;
    float heat;
} turret;

static const cog_field links_fields[] = {COG_FIELD_PARENT(links, parent)};
static const cog_field links_inspected[] = {COG_FIELD_NEXT_SIBLING(links, next)};
static const cog_field turret_fields[] = {COG_FIELD_FLOAT(turret, range), COG_FIELD_ENTITY(turret, barrel),
                                          COG_FIELD_SPAWN_TIME(turret, built)};
static const cog_field turret_inspected[] = {COG_FIELD_FLOAT(turret, heat)};

static cog_component links_component, turret_component, given_component, tag_component, path_component,
    empty_component;

static bool is_given(void *, cog_world, cog_entity, cog_component component) {
    return component == given_component;
}

static void register_components(void) {
    links_component = ecs_api->component_register("links", sizeof(links));
    turret_component = ecs_api->component_register("turret", sizeof(turret));
    given_component = ecs_api->component_register("given", sizeof(turret));
    tag_component = ecs_api->component_register("burning", 0);
    path_component = ecs_api->component_register("path", 4);
    empty_component = ecs_api->component_register("empty", 4);
    CHECK(ecs_api->component_describe(links_component, &(cog_component_desc){links_fields, 1, links_inspected, 1}));
    CHECK(ecs_api->component_describe(turret_component, &(cog_component_desc){turret_fields, 3, turret_inspected, 1}));
    CHECK(ecs_api->component_describe(given_component, &(cog_component_desc){turret_fields, 3, turret_inspected, 1}));
    CHECK(ecs_api->component_describe(tag_component, &(cog_component_desc){}));
    CHECK(ecs_api->component_describe(empty_component, &(cog_component_desc){}));
    ecs_api->derived_check_register(is_given, nullptr);
}

static void register_ecs(void) {
    cog_ecs_builtin_register();
    cog_plugin_register_builtin_mcp_tools();
    test_get_apis();
    register_components();
}

// ---- its world

static client agent;
static cog_world world;

static cog_entity make(cog_component component, const void *value) {
    return entity_in(world, &component, &value, 1);
}

static cog_entity make_below(cog_entity parent) {
    return make(links_component, &(links){.parent = parent});
}

// Format with the ids of entities in place of each %, in turn.
static const char *fill_ids(const char *format, const cog_entity *entities) {
    static char text[2048];
    size_t size = 0;
    for (; *format; format++) {
        if (*format != '%') text[size++] = *format;
        else {
            size += (size_t)snprintf(text + size, sizeof text - size, "%u:%u", (unsigned)entities->index,
                                     (unsigned)entities->generation);
            entities++;
        }
    }
    text[size] = 0;
    return text;
}

// What a tool answers, less the update it ends with, or its error's text.
static const char *call(const char *tool, const char *arguments) {
    bool has_failed;
    send_call(&agent, tool, arguments);
    if (wait_for_answer(&agent) != 200) return "no answer";
    char *text = (char *)read_result(&agent, &has_failed);
    char *update = strstr(text, ",\"update\":");
    if (!has_failed && update) *update = 0;
    return text;
}

// Its world's id as the tools give it.
static const char *get_world_id(cog_world of) {
    static char id[32];
    snprintf(id, sizeof id, "%u:%u", (unsigned)(uint32_t)of.id, (unsigned)(of.id >> 40));
    return id;
}

TEST_WITH_TOOLS(ecs_worlds_counts_entities_by_component_in_each_world, register_ecs) {
    CHECK(open_client(&agent, port));
    CHECK_EQ_STR("{\"worlds\":[]", call("ecs_worlds", ""));
    CHECK_EQ_STR("the game has no world yet", call("ecs_entities", ""));
    world = ecs_api->world_create();
    make(tag_component, nullptr);
    put(world, make(path_component, &(int){1}), tag_component, &(int){0});
    char first[32], expected[256];
    snprintf(first, sizeof first, "%s", get_world_id(world));
    cog_world other = ecs_api->world_create();
    snprintf(expected, sizeof expected,
             "{\"worlds\":[{\"id\":\"%s\",\"entity_count\":2,\"components\":{\"burning\":2,\"path\":1}},"
             "{\"id\":\"%s\",\"entity_count\":0,\"components\":{}}]", first, get_world_id(other));
    CHECK_EQ_STR(expected, call("ecs_worlds", ""));

    // With two of them a call says which, and an entity tells its own.
    snprintf(expected, sizeof expected, "there are several worlds, so give one of them as world: %s, %s", first,
             get_world_id(other));
    CHECK_EQ_STR(expected, call("ecs_entities", ""));
    snprintf(expected, sizeof expected, "no world is '9:9'; there are %s, %s", first, get_world_id(other));
    CHECK_EQ_STR(expected, call("ecs_entities", "\"world\":\"9:9\""));
    snprintf(expected, sizeof expected, "\"world\":\"%s\"", get_world_id(other));
    CHECK_EQ_STR("{\"entities\":[],\"count\":0", call("ecs_entities", expected));
    cog_entity below[] = {make(tag_component, nullptr)};
    CHECK_EQ_STR("{\"entities\":[],\"count\":0", call("ecs_entities", fill_ids("\"below\":\"%\"", below)));
    char arguments[128];
    snprintf(arguments, sizeof arguments, "\"below\":\"%%\",\"world\":\"%s\"", get_world_id(other));
    CHECK(strstr(call("ecs_entities", fill_ids(arguments, below)), "is in another world than the one given"));
}

// ---- entities listed

TEST_WITH_TOOLS(ecs_entities_lists_a_level_of_the_tree_or_searches_all_of_it, register_ecs) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    cog_entity loose = make(path_component, &(int){1}), root = make_below((cog_entity){});
    cog_entity last = make_below(root), first = make_below(root), leaf = make_below(first);
    ((links *)ecs_api->entity_write(world, first, links_component))->next = last;
    put(world, leaf, turret_component, &(turret){.range = 5, .heat = 0.5f});
    put(world, last, tag_component, &(int){0});

    CHECK_EQ_STR(fill_ids("{\"entities\":[{\"id\":\"%\",\"child_count\":2,\"components\":[\"links\"]},"
                          "{\"id\":\"%\",\"child_count\":0,\"components\":[\"path\"]}],\"count\":2",
                          (cog_entity[]){root, loose}),
                 call("ecs_entities", ""));
    char arguments[128];
    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"below\":\"%\"", &root));
    CHECK_EQ_STR(fill_ids("{\"entities\":[{\"id\":\"%\",\"parent\":\"%\",\"child_count\":1,\"components\":[\"links\"]},"
                          "{\"id\":\"%\",\"parent\":\"%\",\"child_count\":0,\"components\":[\"links\",\"burning\"]}],"
                          "\"count\":2", (cog_entity[]){first, root, last, root}),
                 call("ecs_entities", arguments));

    // By components at every depth, with the values asked for.
    CHECK_EQ_STR(fill_ids("{\"entities\":[{\"id\":\"%\",\"parent\":\"%\",\"child_count\":0,"
                          "\"components\":[\"links\",\"turret\"],"
                          "\"values\":{\"turret\":{\"range\":5,\"barrel\":null,\"built\":0}},"
                          "\"inspected\":{\"turret\":{\"heat\":0.5}}}],\"count\":1", (cog_entity[]){leaf, first}),
                 call("ecs_entities", "\"with\":[\"links\",\"turret\"],\"values\":[\"turret\",\"burning\"]"));
    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"below\":\"%\",\"without\":[\"burning\"]", &root));
    CHECK_EQ_STR(fill_ids("{\"entities\":[{\"id\":\"%\",\"parent\":\"%\",\"child_count\":1,\"components\":[\"links\"]},"
                          "{\"id\":\"%\",\"parent\":\"%\",\"child_count\":0,\"components\":[\"links\",\"turret\"]}],"
                          "\"count\":2", (cog_entity[]){first, root, leaf, first}),
                 call("ecs_entities", arguments));
    CHECK_EQ_STR("with: no component is registered as 'turet'", call("ecs_entities", "\"with\":[\"turet\"]"));
    CHECK_EQ_STR("values: 'path' has no field described, so there is nothing to show",
                 call("ecs_entities", "\"values\":[\"path\"]"));

    // 100 at most, unless asked, and all of them counted.
    for (int i = 0; i < 99; i++) make(path_component, &(int){1});
    const char *answer = call("ecs_entities", "");
    int listed = 0;
    for (const char *at = answer; (at = strstr(at, "{\"id\":")); at++) listed++;
    CHECK_EQ_INT(100, listed);
    CHECK(strstr(answer, "],\"count\":101"));
    CHECK_EQ_STR("{\"entities\":[],\"count\":101", call("ecs_entities", "\"max_count\":0"));
    CHECK_EQ_STR("max_count must be a whole number, 0 or more", call("ecs_entities", "\"max_count\":0.5"));
}

// ---- one entity

TEST_WITH_TOOLS(ecs_entity_shows_an_entitys_values_and_changes_nothing, register_ecs) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    ecs_api->world_set_time(world, 10);
    cog_entity root = make_below((cog_entity){}), gone = make(tag_component, nullptr), at = make_below(root);
    make_below(at);
    put(world, at, turret_component, &(turret){.range = NAN, .barrel = gone, .heat = 0.5f});
    put(world, at, given_component, &(turret){.range = 1, .heat = 2});
    put(world, at, tag_component, &(int){0});
    put(world, at, path_component, &(int){1});
    put(world, at, empty_component, &(int){1});
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &gone, 1);
    drain(world, buffer);
    ecs_api->world_set_time(world, 12.5);

    const cog_term term = {turret_component, COG_TERM_CHANGED | COG_TERM_READONLY};
    cog_query changed = ecs_api->query_create(world, &term, 1);
    uint32_t count;
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(1, count);

    char expected[1024], arguments[64];
    snprintf(expected, sizeof expected,
             "{\"id\":\"%%\",\"world\":\"%s\",\"parent\":\"%%\",\"child_count\":1,\"components\":{"
             "\"links\":{\"parent\":\"%%\"},\"turret\":{\"range\":\"NaN\",\"barrel\":\"%%\",\"built\":2.5},"
             "\"burning\":{}},\"inspected\":{\"links\":{\"next\":null},\"turret\":{\"heat\":0.5},"
             "\"given\":{\"range\":1,\"barrel\":null,\"built\":2.5,\"heat\":2}},"
             "\"derived\":[\"given\"],\"undescribed\":[\"path\",\"empty\"]", get_world_id(world));
    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"entity\":\"%\"", &at));
    CHECK_EQ_STR(fill_ids(expected, (cog_entity[]){at, root, root, gone}), call("ecs_entity", arguments));
    // What there is none of is left out.
    cog_entity plain = make(path_component, &(int){1});
    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"entity\":\"%\"", &plain));
    CHECK(strstr(call("ecs_entity", arguments), "\"child_count\":0,\"components\":{},\"undescribed\":[\"path\"]"));

    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"entity\":\"%\"", &gone));
    CHECK(strstr(call("ecs_entity", arguments), "is alive in any world: it was destroyed, or never was"));
    static const char *const no_ids[] = {"", "12", "12:", " 1:1", "1:1 ", "-1:1", "4294967297:1"};
    for (size_t i = 0; i < sizeof no_ids / sizeof *no_ids; i++) {
        snprintf(arguments, sizeof arguments, "\"entity\":\"%s\"", no_ids[i]);
        CHECK(strstr(call("ecs_entity", arguments), "is no entity's id, which is as \"12:1\""));
    }

    // None of the three stamps what it reads.
    call("ecs_worlds", "");
    call("ecs_entities", "\"with\":[\"turret\"],\"values\":[\"turret\"]");
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);
}

// ---- beside ui

static void register_ui(void) {
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_plugin_register_builtin_mcp_tools();
    test_get_apis();
}

TEST_WITH_TOOLS(ecs_entity_takes_the_id_ui_elements_gives, register_ui) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_ui ui = ui_api->create(scene);
    const cog_component components[] = {scene_api->node_component(), ui_api->element_component(),
                                        ui_api->name_component()};
    entity_in(world, components, (const void *const[]){&(cog_node){}, &(cog_ui_element){.width = 7},
                                                       &(cog_ui_name){"play"}}, 3);
    ui_api->update(ui), scene_api->update(scene);
    char id[32], arguments[64];
    CHECK_EQ_INT(1, sscanf(call("ui_elements", "\"all\":true"), "{\"elements\":[{\"id\":\"%31[0-9:]\"", id));
    snprintf(arguments, sizeof arguments, "\"entity\":\"%s\"", id);
    const char *answer = call("ecs_entity", arguments);
    CHECK(strstr(answer, "\"cog_ui_element\":{") && strstr(answer, "\"width\":7"));
    CHECK(strstr(call("ecs_worlds", ""), "\"cog_ui_element\":1"));
}

#endif
