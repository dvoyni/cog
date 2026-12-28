// Components described: what component_get_desc gives back, and what component_describe refuses; and which of them a
// module derived, as component_is_derived tells. A component is
// registered and described once per process, so each test has names of its own, and the parent, one for the process, is
// tested in a child.

#include "test.h"

#include "cog.h"

#include <string.h>

typedef struct barrel {
    float length;
    uint32_t shots;
} barrel;

typedef struct turret {
    float range;
    barrel barrels[2];
    cog_entity base;
    cog_entity targets[2];
    float heat;
} turret;

static const cog_field barrel_fields[] = {COG_FIELD_FLOAT(barrel, length), COG_FIELD_UINT32(barrel, shots)};
static const cog_field turret_fields[] = {COG_FIELD_FLOAT(turret, range),
                                          COG_FIELD_STRUCT(turret, barrels, barrel, barrel_fields)};
static const cog_field turret_inspected[] = {COG_FIELD_FLOAT(turret, heat)};
static const turret turret_default = {.range = 4};

TEST(a_described_component_gives_its_desc_back) {
    cog_component component = ecs_api->component_register("described_turret", sizeof(turret));
    cog_component_desc desc;
    CHECK(!ecs_api->component_get_desc(component, &desc));
    CHECK(ecs_api->component_describe(component, &(cog_component_desc){.fields = turret_fields,
                                                                       .field_count = 2,
                                                                       .inspected = turret_inspected,
                                                                       .inspected_count = 1,
                                                                       .default_value = &turret_default}));
    CHECK(ecs_api->component_get_desc(component, &desc));
    CHECK(desc.fields == turret_fields && desc.field_count == 2);
    CHECK(desc.inspected == turret_inspected && desc.inspected_count == 1);
    CHECK(desc.default_value == &turret_default);
}

TEST(a_default_value_not_given_is_zeros) {
    cog_component component = ecs_api->component_register("described_zeros", sizeof(turret));
    CHECK(ecs_api->component_describe(component, &(cog_component_desc){.fields = turret_fields, .field_count = 2}));
    cog_component_desc desc = {0};
    CHECK(ecs_api->component_get_desc(component, &desc));
    static const turret zeros;
    CHECK(desc.default_value && memcmp(desc.default_value, &zeros, sizeof zeros) == 0);
}

TEST(a_tag_is_described_by_an_empty_desc) {
    cog_component tag = ecs_api->component_register("described_tag", 0);
    CHECK(ecs_api->component_describe(tag, &(cog_component_desc){0}));
    cog_component_desc desc = {.field_count = 7};
    CHECK(ecs_api->component_get_desc(tag, &desc));
    CHECK_EQ_UINT(0, desc.field_count);
    CHECK(!desc.default_value);
}

TEST(a_component_is_found_by_its_name) {
    cog_component component = ecs_api->component_register("found_turret", 4);
    CHECK_EQ_UINT(component, ecs_api->component_find("found_turret"));
    CHECK_EQ_UINT(0, ecs_api->component_find("found_turre"));
    CHECK_EQ_UINT(0, ecs_api->component_find(nullptr));
}

// A module that puts a component on entities whose value is even, counting the times it is asked.
typedef struct evens_module {
    cog_component component;
    uint32_t asked;
} evens_module;

static bool is_even(void *payload, cog_world world, cog_entity entity, cog_component component) {
    evens_module *module = payload;
    if (component != module->component) return false;
    module->asked++;
    return *(const uint32_t *)ecs_api->entity_read(world, entity, component) % 2 == 0;
}

// Another, which gives the component to those of 7.
static bool is_seven(void *payload, cog_world world, cog_entity entity, cog_component component) {
    return component == *(const cog_component *)payload &&
           *(const uint32_t *)ecs_api->entity_read(world, entity, component) == 7;
}

TEST(a_component_is_derived_where_any_module_says_it_put_it_there) {
    // Kept for the process, as what is registered is.
    static evens_module evens;
    static cog_component component;
    evens.component = component = ecs_api->component_register("derived_number", sizeof(uint32_t));
    ecs_api->derived_check_register(is_even, &evens);
    ecs_api->derived_check_register(is_seven, &component);

    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entities[3], bare;
    const uint32_t numbers[] = {4, 7, 9};
    ecs_api->command_buffer_create_entities(buffer, 3, &component, (const void *const[]){numbers}, 1, entities);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &bare);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK(ecs_api->component_is_derived(world, entities[0], component));
    CHECK(ecs_api->component_is_derived(world, entities[1], component));
    CHECK(!ecs_api->component_is_derived(world, entities[2], component));

    // None is asked of an entity that lacks it, or of none.
    evens.asked = 0;
    CHECK(!ecs_api->component_is_derived(world, bare, component));
    CHECK(!ecs_api->component_is_derived(world, (cog_entity){0}, component));
    CHECK_EQ_UINT(0, evens.asked);
    ecs_api->world_destroy(world);
}

TEST(a_derived_check_of_no_function_is_refused) {
    EXPECT_ERROR("ecs_api->derived_check_register: fn is NULL");
    ecs_api->derived_check_register(nullptr, nullptr);
}

TEST(only_a_registered_component_is_described_and_once) {
    cog_component_desc desc = {0};
    CHECK(!ecs_api->component_get_desc(0, &desc)); // silently: the harness fails on any error not expected
    EXPECT_ERROR("ecs_api->component_describe: component 4096 is not registered");
    CHECK(!ecs_api->component_describe(4096, &desc));
    EXPECT_ERROR("ecs_api->component_get_desc: component 4096 is not registered");
    CHECK(!ecs_api->component_get_desc(4096, &desc));

    cog_component tag = ecs_api->component_register("described_twice", 0);
    EXPECT_ERROR("\"described_twice\"'s desc is NULL");
    CHECK(!ecs_api->component_describe(tag, nullptr));
    CHECK(ecs_api->component_describe(tag, &desc));
    EXPECT_ERROR("\"described_twice\" is described already");
    CHECK(!ecs_api->component_describe(tag, &desc));
}

// A turret of fields, and of inspected where there are any, is refused, the last error holding `error`.
static bool is_refused(cog_component component, const cog_field *fields, uint32_t count, const cog_field *inspected,
                       uint32_t inspected_count, const char *error) {
    cog_component_desc desc = {fields, count, inspected, inspected_count, nullptr};
    return !ecs_api->component_describe(component, &desc) && strstr(core_api->get_last_error(), error) &&
           !ecs_api->component_get_desc(component, &desc);
}

#define ROWS(...) (const cog_field[]){__VA_ARGS__}, sizeof((const cog_field[]){__VA_ARGS__}) / sizeof(cog_field)

static bool make_nothing(void *, cog_resource, const void *) {
    return false;
}

static bool read_nothing(void *, uint64_t, void *) {
    return false;
}

TEST(a_table_with_a_wrong_row_is_refused) {
    cog_component component = ecs_api->component_register("refused_turret", offsetof(turret, heat));
    EXPECT_ERROR("ecs_api->component_describe: ");
    CHECK(is_refused(component, ROWS(COG_FIELD_FLOAT(turret, heat)), nullptr, 0,
                     "\"refused_turret\"'s \"heat\", 1 of 4 bytes at 44, is not within its 44 bytes"));
    // Its end past 32 bits.
    cog_field huge = {.name = "huge", .offset = 4, .size = UINT32_MAX, .count = UINT32_MAX};
    CHECK(is_refused(component, &huge, 1, nullptr, 0, "\"huge\""));
    static const cog_field outside[] = {{.name = "outside", .offset = 8, .size = 4, .count = 1}};
    CHECK(is_refused(component, ROWS(COG_FIELD_STRUCT(turret, barrels, barrel, outside)), nullptr, 0,
                     "\"outside\", 1 of 4 bytes at 8, is not within its 8 bytes"));
    // A form by itself, and its own table's rows.
    cog_resource_form form = {.label = "mesh", .fields = outside, .field_count = 1, .size = 8, .make = make_nothing};
    cog_field mesh = {.name = "mesh", .size = 8, .count = 1, .kind = COG_FIELD_KIND_RESOURCE, .form = &form};
    CHECK(is_refused(component, &mesh, 1, nullptr, 0,
                     "\"refused_turret\"'s \"mesh\" has a form without its label, make, read or size"));
    form.read = read_nothing;
    CHECK(is_refused(component, &mesh, 1, nullptr, 0, "\"outside\", 1 of 4 bytes at 8, is not within its 8 bytes"));
    CHECK(is_refused(component, ROWS({.offset = 4, .size = 4, .count = 1}), nullptr, 0, "row 0, has no name"));
    CHECK(is_refused(component, ROWS(COG_FIELD_FLOAT(turret, range), COG_FIELD_FLOAT(turret, range)), nullptr, 0,
                     "\"refused_turret\" has two fields named \"range\""));
    CHECK(is_refused(component, ROWS(COG_FIELD_FLOAT(turret, range)), ROWS(COG_FIELD_FLOAT(turret, range)),
                     "\"refused_turret\" has two fields named \"range\""));
    CHECK(ecs_api->component_describe(component, &(cog_component_desc){.fields = turret_fields, .field_count = 2}));
}

TEST_CHILD(describes_parents) {
    // Without scene, whose cog_node has the parent.
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    test_get_apis();
    cog_component component = ecs_api->component_register("parent_turret", sizeof(turret));
    static const char misplaced[] = "cannot be the parent, which is one entity in the main table, by itself";
    CHECK(is_refused(component, ROWS(COG_FIELD_PARENT(turret, targets)), nullptr, 0, misplaced));
    CHECK(is_refused(component, nullptr, 0, ROWS(COG_FIELD_PARENT(turret, base)), misplaced));
    static const cog_field nested[] = {{.name = "base", .size = 8, .count = 1, .kind = COG_FIELD_KIND_ENTITY,
                                        .is_parent = true}};
    CHECK(is_refused(component, ROWS(COG_FIELD_STRUCT(turret, barrels, barrel, nested)), nullptr, 0, misplaced));
    cog_field other = COG_FIELD_PARENT(turret, base);
    other.name = "other";
    CHECK(is_refused(component, ROWS(COG_FIELD_PARENT(turret, base), other), nullptr, 0,
                     "\"other\" is a second parent, after \"parent_turret\"'s"));

    // None of those took the parent's place.
    static const cog_field parent[] = {COG_FIELD_PARENT(turret, base)};
    CHECK(ecs_api->component_describe(component, &(cog_component_desc){.fields = parent, .field_count = 1}));
    cog_component second = ecs_api->component_register("second_turret", sizeof(turret));
    CHECK(is_refused(second, parent, 1, nullptr, 0,
                     "\"second_turret\"'s \"base\" is a second parent, after \"parent_turret\"'s"));
}

TEST_CHILD(describes_next_siblings) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    test_get_apis();
    cog_component component = ecs_api->component_register("next_turret", sizeof(turret));
    static const char misplaced[] = "cannot be the next sibling, which is one entity in the inspected table of the "
                                    "parent's component, by itself";
    static const cog_field parent[] = {COG_FIELD_PARENT(turret, base)};
    cog_field next = COG_FIELD_NEXT_SIBLING(turret, targets), other = next;
    CHECK(is_refused(component, parent, 1, &next, 1, misplaced)); // an array
    next.count = other.count = 1;
    other.name = "other";
    CHECK(is_refused(component, nullptr, 0, &next, 1, misplaced)); // no parent beside it
    CHECK(is_refused(component, ROWS(parent[0], next), nullptr, 0, misplaced));
    static const cog_field nested[] = {{.name = "next", .size = 8, .count = 1, .kind = COG_FIELD_KIND_ENTITY,
                                        .is_next_sibling = true}};
    CHECK(is_refused(component, parent, 1, ROWS(COG_FIELD_STRUCT(turret, barrels, barrel, nested)), misplaced));
    CHECK(is_refused(component, parent, 1, ROWS(next, other),
                     "\"next_turret\"'s \"other\" is a second next sibling, after \"targets\""));
}

TEST(the_next_sibling_is_one_inspected_entity_beside_the_parent) {
    struct test_child child;
    SPAWN(describes_next_siblings, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(one_entity_field_of_the_process_is_the_parent) {
    struct test_child child;
    SPAWN(describes_parents, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
