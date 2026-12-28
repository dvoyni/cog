// ecs's tools, called by the tests' own client in games on headless: a game of ecs alone, over components of its own and
// prefabs' files, and a ui's, whose element's id ecs_entity takes and whose labels ecs_change writes (architecture.md,
// MCP: cog's tools, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <math.h>
#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/calls.h"
#include "mcp/game.h"
#include "scene/entities.h"
#include "text_files.h"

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

typedef struct slot {
    cog_entity item;
    float filled;
} slot;

typedef struct crate {
    char *owner;
    uint32_t weight;
    slot slots[2];
} crate;

static const cog_field slot_fields[] = {COG_FIELD_ENTITY(slot, item), COG_FIELD_SPAWN_TIME(slot, filled)};
static const cog_field crate_fields[] = {COG_FIELD_STRING_COPY(crate, owner), COG_FIELD_UINT32(crate, weight),
                                         COG_FIELD_STRUCT(crate, slots, slot, slot_fields)};
static const crate crate_default = {.weight = 3};

// Two of them are more than an entity can have.
typedef struct vast {
    float value;
    char unused[9000];
} vast;

static const cog_field vast_fields[] = {COG_FIELD_FLOAT(vast, value)};

static cog_component links_component, turret_component, given_component, tag_component, path_component,
    empty_component, crate_component, vast_component, other_vast_component;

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
    crate_component = ecs_api->component_register("crate", sizeof(crate));
    vast_component = ecs_api->component_register("vast", sizeof(vast));
    other_vast_component = ecs_api->component_register("other_vast", sizeof(vast));
    CHECK(ecs_api->component_describe(crate_component, &(cog_component_desc){
        crate_fields, 3, .default_value = &crate_default}));
    CHECK(ecs_api->component_describe(vast_component, &(cog_component_desc){vast_fields, 1}));
    CHECK(ecs_api->component_describe(other_vast_component, &(cog_component_desc){vast_fields, 1}));
    ecs_api->derived_check_register(is_given, nullptr);
}

static void register_ecs(void) {
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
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

// ---- one entity changed

// What ecs_change answers for the entity at given components, JSON with % for the ids of others.
static const char *change(cog_entity at, const char *components, const cog_entity *others) {
    char id[32], arguments[1536];
    snprintf(id, sizeof id, "%s", fill_ids("%", &at));
    snprintf(arguments, sizeof arguments, "\"entity\":\"%s\",\"components\":{%s}", id, fill_ids(components, others));
    return call("ecs_change", arguments);
}

static uint32_t count_rows(cog_query query) {
    uint32_t chunk_count, count = 0;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    return count;
}

static cog_query watch(cog_component component, uint32_t flags) {
    cog_query query = ecs_api->query_create(world, &(cog_term){component, flags | COG_TERM_READONLY}, 1);
    count_rows(query);
    return query;
}

TEST_WITH_TOOLS(ecs_change_sets_adds_and_removes_at_once_and_queries_see_it, register_ecs) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    ecs_api->world_set_time(world, 10);
    cog_entity other = make(path_component, &(int){1});
    cog_entity at = make(turret_component, &(turret){.range = 5, .barrel = other, .heat = 0.5f});
    put(world, at, tag_component, &(int){0});
    put(world, at, path_component, &(int){1});
    ecs_api->world_set_time(world, 12);
    cog_query changed = watch(turret_component, COG_TERM_CHANGED), removed = watch(tag_component, COG_TERM_REMOVED);
    cog_command_buffer waiting = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(waiting, &other, 1);
    ecs_api->world_submit(world, waiting);

    // Of what it has the rest stays, the time it came among them; what it lacks begins at its default.
    const char *answer = change(at, "\"turret\":{\"range\":8},\"burning\":null,\"links\":null,\"path\":null,"
                                    "\"crate\":{\"owner\":\"Ann\",\"slots\":[{\"item\":\"%\"}]}", &other);
    CHECK(strstr(answer, fill_ids("\"components\":{\"turret\":{\"range\":8,\"barrel\":\"%\",\"built\":2},"
                                  "\"crate\":{\"owner\":\"Ann\",\"weight\":3,"
                                  "\"slots\":[{\"item\":\"%\",\"filled\":0},{\"item\":null,\"filled\":0}]}},"
                                  "\"inspected\":{\"turret\":{\"heat\":0.5}}", (cog_entity[]){other, other})));
    CHECK_EQ_UINT(1, count_rows(changed));
    CHECK_EQ_UINT(1, count_rows(removed));
    CHECK(ecs_api->entity_is_alive(world, other)); // the game's own buffer waits still

    // Its own string is replaced, the old one freed.
    int64_t live = test_allocations.live;
    CHECK(strstr(change(at, "\"crate\":{\"owner\":\"Bob\"}", nullptr), "\"crate\":{\"owner\":\"Bob\",\"weight\":3"));
    CHECK_EQ_INT(live, test_allocations.live);
}

TEST_WITH_TOOLS(ecs_change_with_anything_wrong_names_it_all_and_changes_nothing, register_ecs) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    cog_entity root = make_below((cog_entity){}), at = make_below(root);
    put(world, at, turret_component, &(turret){.range = 5});
    put(world, at, given_component, &(turret){.range = 1});
    put(world, at, vast_component, &(vast){});
    cog_world elsewhere = ecs_api->world_create();
    const void *none = nullptr;
    cog_entity stranger = entity_in(elsewhere, &tag_component, &none, 1);
    cog_query changed = watch(turret_component, COG_TERM_CHANGED), added = watch(tag_component, COG_TERM_CHANGED);

    char expected[1024];
    snprintf(expected, sizeof expected, "%s",
             fill_ids("no component is registered as 'turet'\n"
                          "turret has no field \"rage\"\n"
                          "turret's \"range\": expected a number\n"
                          "turret has no field \"heat\" that can be set: it can only be read\n"
                          "turret's \"barrel\": no entity % is alive in its world\n"
                          "turret's \"built\" is when the component came onto its entity, which cog fills\n"
                          "turret is given twice\n"
                          "crate's \"item\": expected an entity's id, as \"12:1\"\n"
                          "crate's \"filled\" is when the component came onto its entity, which cog fills\n"
                          "path has no field described that can be set, so it can only be removed, by null\n"
                          "given was put there by cog itself, whose next update would undo the change\n"
                          "links holds the entity's place in the tree, so once there it can only be removed, by null\n"
                          "vast: expected an object", &stranger));
    CHECK_EQ_STR(expected,
                 change(at, "\"burning\":{},\"turet\":{},"
                            "\"turret\":{\"rage\":1,\"range\":\"NaN\",\"heat\":1,\"barrel\":\"%\",\"built\":1},"
                            "\"turret\":null,\"crate\":{\"slots\":[{\"item\":7},{\"filled\":0}]},\"path\":{},"
                            "\"given\":null,\"links\":{\"parent\":null},\"vast\":3", &stranger));
    core_api->set_log_level(COG_LOG_FATAL);
    CHECK_EQ_STR("the entity's components together are more than one entity can have",
                 change(at, "\"turret\":{\"range\":9},\"other_vast\":{}", nullptr));
    CHECK_EQ_UINT(0, count_rows(changed));
    CHECK_EQ_UINT(0, count_rows(added));
    // One of the two may take the other's place.
    CHECK(strstr(change(at, "\"other_vast\":{},\"vast\":null", nullptr), "\"other_vast\":{\"value\":0}"));
}

// ---- entities made and destroyed

static const char *get_prefab_file(const char *path) {
    if (strcmp(path, "post.prefab.json") == 0)
        return "[{\"entity\":1,\"links\":{},\"turret\":{\"range\":4,\"barrel\":2},\"burning\":{},"
               "\"crate\":{\"owner\":\"Ann\",\"slots\":[{\"item\":2}]}},"
               "{\"entity\":2,\"links\":{\"parent\":1}}]";
    return strcmp(path, "broken.prefab.json") == 0 ? "[" : nullptr;
}

TEST_WITH_TOOLS(ecs_create_makes_an_entity_of_components_of_a_prefab_and_of_both, register_ecs) {
    CHECK(open_client(&agent, port));
    mount_text_files(get_prefab_file);
    CHECK_EQ_STR("give components, a prefab, or both", call("ecs_create", ""));
    world = ecs_api->world_create();
    ecs_api->world_set_time(world, 10);
    char arguments[256];
    cog_entity root = make_below((cog_entity){});
    snprintf(arguments, sizeof arguments, "%s",
             fill_ids("\"components\":{\"links\":{\"parent\":\"%\"},\"crate\":{\"weight\":7}}", &root));
    const char *answer = call("ecs_create", arguments);
    CHECK(strstr(answer, fill_ids("\"parent\":\"%\",\"child_count\":0,", &root)));
    CHECK(strstr(answer, "\"crate\":{\"owner\":null,\"weight\":7,"));

    // What the agent leaves of the root's names the copy's own child, and it came now.
    snprintf(arguments, sizeof arguments, "%s",
             fill_ids("\"prefab\":\"post.prefab.json\",\"components\":{\"links\":{\"parent\":\"%\"},\"burning\":null,"
                      "\"turret\":{\"range\":8},\"crate\":{\"slots\":[{},{\"item\":\"%\"}]}}",
                      (cog_entity[]){root, root}));
    answer = call("ecs_create", arguments);
    cog_entity copy;
    CHECK_EQ_INT(2, sscanf(answer, "{\"id\":\"%u:%u\"", &copy.index, &copy.generation));
    const turret *own = ecs_api->entity_read(world, copy, turret_component);
    const links *barrel = ecs_api->entity_read(world, own->barrel, links_component);
    CHECK(barrel && cog_entity_equal(barrel->parent, copy));
    CHECK(strstr(answer, fill_ids("\"parent\":\"%\",\"child_count\":1,\"components\":{\"links\":{\"parent\":\"%\"},"
                                  "\"turret\":{\"range\":8,\"barrel\":\"%\",\"built\":0},"
                                  "\"crate\":{\"owner\":\"Ann\",\"weight\":3,\"slots\":["
                                  "{\"item\":\"%\",\"filled\":0},{\"item\":\"%\",\"filled\":0}]}},",
                                  (cog_entity[]){root, root, own->barrel, own->barrel, root})));
    CHECK(strstr(call("ecs_create", "\"prefab\":\"post.prefab.json\""), "\"turret\":{\"range\":4,"));

    // Refused, it makes nothing.
    cog_query added = watch(links_component, COG_TERM_CHANGED);
    CHECK_EQ_STR("turret has no field \"rage\"",
                 call("ecs_create", "\"prefab\":\"post.prefab.json\",\"components\":{\"turret\":{\"rage\":1}}"));
    core_api->set_log_level(COG_LOG_FATAL);
    CHECK_EQ_STR("'broken.prefab.json' failed to load, or is no prefab: the game's log says why",
                 call("ecs_create", "\"prefab\":\"broken.prefab.json\""));
    CHECK_EQ_UINT(0, count_rows(added));
}

TEST_WITH_TOOLS(ecs_destroy_takes_an_entity_with_all_below_it, register_ecs) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    cog_entity root = make_below((cog_entity){}), at = make_below(root), beside = make_below(root);
    cog_entity child = make_below(at), leaf = make_below(child);
    char arguments[64];
    snprintf(arguments, sizeof arguments, "%s", fill_ids("\"entity\":\"%\"", &at));
    CHECK_EQ_STR("{\"count\":3", call("ecs_destroy", arguments));
    CHECK(!ecs_api->entity_is_alive(world, at) && !ecs_api->entity_is_alive(world, leaf));
    CHECK(ecs_api->entity_is_alive(world, root) && ecs_api->entity_is_alive(world, beside));
}

// ---- beside ui

static void register_ui(void) {
    cog_gfx_default_font_register();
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

static cog_gfx_text get_label(cog_entity at) {
    return ((const cog_text *)ecs_api->entity_read(world, at, scene_api->text_component()))->text;
}

// Where the next resource's handle is among them all.
static uint32_t take_free_place(void) {
    cog_resource made = core_api->new_resource_id();
    core_api->resource_destroy(made.id, nullptr, nullptr);
    return (uint32_t)made.id;
}

TEST_WITH_TOOLS(ecs_change_writes_a_text_for_one_entity_alone, register_ui) {
    CHECK(open_client(&agent, port));
    world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_gfx_text shared = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                               "Play", &(cog_gfx_text_style){.size = 16});
    const cog_component components[] = {scene_api->node_component(), scene_api->text_component()};
    const void *const values[] = {&(cog_node){}, &(cog_text){.text = shared, .color = {1, 2, 3, 255}}};
    cog_entity first = entity_in(world, components, values, 2), second = entity_in(world, components, values, 2);
    scene_api->update(scene);
    const char *answer = change(first, "\"cog_text\":{\"text\":{\"font\":\"cog:fonts/default\",\"string\":\"Go\","
                                       "\"style\":{\"size\":20}}}", nullptr);
    CHECK(strstr(answer, "\"string\":\"Go\"") && strstr(answer, "\"color\":\"#010203\""));
    CHECK_EQ_STR("Go", gfx_api->text_get_info(get_label(first)).string);
    CHECK(get_label(second).id == shared.id);
    CHECK_EQ_STR("Play", gfx_api->text_get_info(shared).string);

    // One made for a change refused goes, so the next resource has its handle's place, and a node keeps its own.
    uint32_t free_place = take_free_place();
    CHECK_EQ_STR("cog_node holds the entity's place in the tree, so once there it can only be removed, by null",
                 change(first, "\"cog_text\":{\"text\":{\"font\":\"cog:fonts/default\",\"string\":\"No\"}},"
                               "\"cog_node\":{\"parent\":\"%\"}", &second));
    CHECK_EQ_UINT(free_place, take_free_place());
}

#endif
