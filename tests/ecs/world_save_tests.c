// A world written as JSON by cog_world_write_json, told by its text: which entities, in which order, what of their
// components and which resources; and one entity with all below it loaded as a prefab's file. The components, what a
// module derived of them, and the links scene would keep, are the test's own. A component is registered once per process
// and cog_test_run runs once, so each body is a child's.

#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

// ---- resources of the test's own: paints, and signs made from a paint and their words

typedef struct paint { uint64_t id; } paint;
typedef struct sign { uint64_t id; } sign;

typedef struct sign_source {
    paint paint;
    const char *words;
} sign_source;

static void drop_nothing(void *) {}

static const cog_resource_type paint_type = {"paint", drop_nothing};
static const cog_resource_type sign_type = {"sign", drop_nothing};

static bool make_sign(void *payload, cog_resource res, const void *value) {
    static sign_source made[8];
    static uint32_t count;
    made[count] = *(const sign_source *)value;
    made[count].words = core_api->string_keep(made[count].words);
    return core_api->resource_put(res, &sign_type, &made[count++], COG_RESOURCE_READY, payload);
}

static bool read_sign(void *, uint64_t resource, void *value) {
    const sign_source *made = core_api->resource_object(resource, &sign_type, "read_sign", nullptr, nullptr);
    if (made) *(sign_source *)value = *made;
    return made;
}

static const cog_field sign_fields[] = {COG_FIELD_RESOURCE(sign_source, paint),
                                        COG_FIELD_STRING_REF(sign_source, words)};
static const cog_resource_form sign_form = {"sign", sign_fields, 2, sizeof(sign_source), "make_sign", make_sign,
                                            read_sign};

// ---- the components

typedef struct links { cog_entity parent, next; } links;

typedef struct door {
    uint32_t number;
    cog_entity key;
    float opened[2];
} door;

typedef struct shop {
    paint paint;
    sign signs[2];
} shop;

static const cog_field links_fields[] = {COG_FIELD_PARENT(links, parent)};
static const cog_field links_inspected[] = {COG_FIELD_NEXT_SIBLING(links, next)};
static const cog_field door_fields[] = {COG_FIELD_UINT32(door, number), COG_FIELD_ENTITY(door, key),
                                        COG_FIELD_SPAWN_TIME(door, opened)};
static const cog_field shop_fields[] = {COG_FIELD_RESOURCE(shop, paint),
                                        COG_FIELD_RESOURCE_FORM(shop, signs, &sign_form)};

static cog_component links_component, door_component, shop_component, given_component, unsaved_tag, plain_component;

static bool is_given_odd(void *, cog_world world, cog_entity entity, cog_component component) {
    return component == given_component && *(const uint32_t *)ecs_api->entity_read(world, entity, component) % 2;
}

static void compose(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    links_component = ecs_api->component_register("links", sizeof(links));
    door_component = ecs_api->component_register("door", sizeof(door));
    shop_component = ecs_api->component_register("shop", sizeof(shop));
    given_component = ecs_api->component_register("given", sizeof(uint32_t));
    unsaved_tag = ecs_api->component_register("unsaved", 0);
    plain_component = ecs_api->component_register("plain", 4);
    static const cog_field given_fields[] = {{.name = "id", .size = 4, .count = 1, .kind = COG_FIELD_KIND_UINT32}};
    CHECK(ecs_api->component_describe(links_component, &(cog_component_desc){links_fields, 1, links_inspected, 1}));
    CHECK(ecs_api->component_describe(door_component, &(cog_component_desc){door_fields, 3}));
    CHECK(ecs_api->component_describe(shop_component, &(cog_component_desc){shop_fields, 2}));
    CHECK(ecs_api->component_describe(given_component, &(cog_component_desc){given_fields, 1}));
    CHECK(ecs_api->component_describe(unsaved_tag, &(cog_component_desc){}));
    ecs_api->derived_check_register(is_given_odd, nullptr);
}

// ---- entities

static cog_world world;

static void drain(cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// An entity made with one component.
static cog_entity make(cog_component component, const void *value) {
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &component, &value, 1, &entity);
    drain(buffer);
    return entity;
}

static cog_entity make_below(cog_entity parent) {
    return make(links_component, &(links){.parent = parent});
}

static void add(cog_entity entity, cog_component component, const void *value) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entity, 1, component, value);
    drain(buffer);
}

static void link_next(cog_entity entity, cog_entity next) {
    ((links *)ecs_api->entity_write(world, entity, links_component))->next = next;
}

// Checks the text that writing, NULL for the whole world, gives.
static void check_text(const char *file, int line, const char *expected, const cog_world_writing *writing) {
    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, writing);
    test_check_eq_str(expected, out.ptr, file, line, "expected", "the world's text");
    core_api->free(out.ptr);
}

#define CHECK_TEXT(expected, ...) check_text(__FILE__, __LINE__, expected, __VA_ARGS__)
#define LISTED(...) .entities = (const cog_entity[]){__VA_ARGS__}, \
                    .entity_count = sizeof((const cog_entity[]){__VA_ARGS__}) / sizeof(cog_entity)

#define CHECK_CHILD(name, output_)                                                                                     \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR(output_, child.output);                                                                           \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

#define ROOT(number) "{\"entity\":" #number ",\"links\":{\"parent\":null}}"
#define BELOW(number, parent) "{\"entity\":" #number ",\"links\":{\"parent\":" #parent "}}"

// ---- which entities, in which order

TEST_CHILD(worlds_are_written) {
    compose();
    world = ecs_api->world_create();
    CHECK_TEXT("[]", nullptr);

    cog_entity dead = make(unsaved_tag, nullptr);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &dead, 1);
    drain(buffer);
    // The tree: a last root made before the others, and three children, the last made first and one not linked yet. The
    // first entity takes the dead one's index.
    cog_entity loose = make(plain_component, &(uint32_t){1});
    cog_entity last = make_below((cog_entity){}), room = make_below(dead);
    cog_entity children[3] = {make_below(room), make_below(room), make_below(room)};
    cog_entity below = make_below(children[1]);
    link_next(room, last);
    link_next(children[2], children[0]);
    CHECK_TEXT("[" ROOT(1) "," BELOW(2, 1) "," BELOW(3, 1) "," BELOW(4, 1) "," BELOW(5, 4) "," ROOT(6)
               ",{\"entity\":7}]", nullptr);

    // Those listed, in that order, one twice or below another once, and none for a dead one.
    CHECK_TEXT("[]", &(cog_world_writing){.entities = &dead});
    CHECK_TEXT("[" ROOT(1) "," BELOW(2, 1) "," ROOT(3) "]",
               &(cog_world_writing){LISTED(below, children[1], dead, {}, children[0], children[1])});

    // With what is not saved left out, in a list too, and below another left out.
    add(children[1], unsaved_tag, nullptr);
    CHECK_TEXT("[" ROOT(1) "," ROOT(2) "," BELOW(3, 2) "," BELOW(4, 2) "]",
               &(cog_world_writing){LISTED(last, below, children[1], room), .unsaved = unsaved_tag});
    add(room, unsaved_tag, nullptr);
    CHECK_TEXT("[" ROOT(1) ",{\"entity\":2}]", &(cog_world_writing){.unsaved = unsaved_tag});
    CHECK_TEXT("[]", &(cog_world_writing){LISTED(children[0]), .unsaved = unsaved_tag});

    // What is recorded and not drained is not there.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &loose, 1);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, nullptr);
    ecs_api->world_submit(world, buffer);
    CHECK_TEXT("[{\"entity\":1}]", &(cog_world_writing){LISTED(loose)});
}

TEST(a_world_is_written_whole_or_as_listed_in_its_trees_order) {
    CHECK_CHILD(worlds_are_written, "");
}

// Parents that go round, which nothing could load, and next siblings that do.
TEST_CHILD(rings_are_written) {
    compose();
    world = ecs_api->world_create();
    cog_entity first = make_below((cog_entity){}), second = make_below(first), third = make_below(second);
    cog_entity itself = make_below((cog_entity){});
    ((links *)ecs_api->entity_write(world, first, links_component))->parent = second;
    ((links *)ecs_api->entity_write(world, itself, links_component))->parent = itself;
    link_next(third, third);
    CHECK_TEXT("[" ROOT(1) "," BELOW(2, 1) "," BELOW(3, 1) "," ROOT(4) "]", nullptr);
}

TEST(an_entity_of_parents_that_go_round_is_written_as_a_root) {
    CHECK_CHILD(rings_are_written, "");
}

// ---- what of them

TEST_CHILD(values_are_written) {
    compose();
    world = ecs_api->world_create();
    ecs_api->world_set_time(world, 100.1);
    cog_entity key = make(given_component, &(uint32_t){4}); // the game's
    cog_entity chest = make(door_component, &(door){.number = 7, .key = key});
    add(chest, given_component, &(uint32_t){3}); // a module's
    add(chest, plain_component, &(uint32_t){1});
    CHECK_TEXT("[{\"entity\":1,\"given\":{\"id\":4}},"
               "{\"entity\":2,\"door\":{\"number\":7,\"key\":1,\"opened\":[0,0]}}]", nullptr);
    ecs_api->world_set_time(world, 102.5);
    ((door *)ecs_api->entity_write(world, chest, door_component))->opened[1] = 103;
    // A key not written is none, in silence.
    CHECK_TEXT("[{\"entity\":1,\"door\":{\"number\":7,\"key\":null,\"opened\":[2.4000015,-0.5]}}]",
               &(cog_world_writing){LISTED(chest)});

    // Among data of the game's own; and nothing where no value can stand, or for a world that is gone.
    cog_json_writer out = {};
    cog_json_writer_begin_object(&out, nullptr);
    cog_json_write_uint64(&out, "score", 120);
    cog_world_write_json(&out, "world", world, &(cog_world_writing){LISTED(key)});
    cog_world_write_json(&out, nullptr, world, nullptr);
    ecs_api->world_destroy(world);
    cog_world_write_json(&out, "gone", world, nullptr);
    cog_json_writer_end_object(&out);
    CHECK_EQ_STR("{\"score\":120,\"world\":[{\"entity\":1,\"given\":{\"id\":4}}]}", out.ptr);
    core_api->free(out.ptr);
}

TEST(a_worlds_components_are_written_but_what_a_module_derived_and_a_spawn_time_as_its_age) {
    CHECK_CHILD(values_are_written, "ERROR: cog_json_writer_begin_array: name is NULL in an object\n"
                                    "ERROR: cog_world_write_json: world 0x0000000100000000 is stale\n");
}

// ---- resources, and a save that is a prefab's file

static uint64_t make_paint(cog_resource res) {
    static char object;
    return core_api->resource_put(res, &paint_type, &object, COG_RESOURCE_READY, "make_paint") ? res.id : 0;
}

static void load_paint(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    make_paint(res);
}

static void load_sign(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    make_sign("make_sign", res, &(sign_source){.words = id});
}

static const char *saved_text;

static const char *get_text(const char *) {
    return saved_text;
}

static uint64_t make_sign_of(uint64_t paint_id, const char *words) {
    cog_resource res = core_api->new_resource_id();
    return make_sign("make_sign", res, &(sign_source){{paint_id}, words}) ? res.id : 0;
}

static void check_resources(void) {
    mount_text_files(get_text);
    world = ecs_api->world_create();
    uint64_t red = core_api->resource_id("red.paint").id, loose = make_paint(core_api->new_resource_id());
    // Its ids, a sign of one too, and in place one whose paint has an id.
    uint64_t named = core_api->resource_id("named.sign").id;
    core_api->resources_load((const char *const[]){"named.sign"}, 1);
    while (core_api->get_resource_state("named.sign") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    cog_entity shops[2] = {make(shop_component, &(shop){{red}, {{named}, {make_sign_of(red, "Sale")}}})};
    add(shops[0], links_component, nullptr);
    // One with neither, and the whole of a sign whose paint has none.
    shops[1] = make(shop_component, &(shop){{loose}, {{make_sign_of(loose, "Lost")}, {make_sign_of(0, "Bare")}}});
    add(shops[1], links_component, &(links){.parent = shops[0]});
    add(shops[1], door_component, &(door){.number = 7});
    static const char expected[] =
        "[{\"entity\":1,\"links\":{\"parent\":null},\"shop\":{\"paint\":\"red.paint\","
        "\"signs\":[\"named.sign\",{\"paint\":\"red.paint\",\"words\":\"Sale\"}]}},"
        "{\"entity\":2,\"links\":{\"parent\":1},\"door\":{\"number\":7,\"key\":null,\"opened\":[0,0]},"
        "\"shop\":{\"paint\":null,\"signs\":[null,{\"paint\":null,\"words\":\"Bare\"}]}}]";
    CHECK_TEXT(expected, &(cog_world_writing){LISTED(shops[0])});

    saved_text = expected;
    cog_prefab prefab = ecs_api->prefab_get("saved.prefab.json");
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    const shop *read = ecs_api->prefab_read(prefab, (cog_entity){}, shop_component);
    sign_source source = {};
    CHECK(read && read->paint.id == red && read_sign(nullptr, read->signs[1].id, &source));
    CHECK_EQ_STR("Sale", source.words);
    ecs_api->world_destroy(world);
}

static int run_body(void *) {
    check_resources();
    return 0;
}

TEST_CHILD(resources_are_written) {
    compose();
    core_api->loader_register("*.paint", 0, load_paint, nullptr);
    core_api->loader_register("*.sign", 0, load_sign, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_save_has_resources_by_id_or_in_place_whole_and_one_of_an_entity_loads_as_a_prefabs_file) {
    CHECK_CHILD(resources_are_written,
                "WARN: cog_world_write_json: entity 2: shop's \"paint\" is a resource with no id, written as null\n"
                "WARN: cog_world_write_json: entity 2: shop's \"signs\" is made with a resource that has no id, its "
                "\"paint\", so all of it is written as null: give that one an id by a loader\n");
}
