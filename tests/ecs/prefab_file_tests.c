// Prefabs read from their files, "*.prefab.json", each a text here: every kind of value but resources and strings, the
// entities and what names them, what is skipped with a warning, what fails the load, each by its message and line, a
// prefab written as such a file and loaded again, and one component read from JSON of the test's own. A component is
// registered once per process and cog_test_run runs once, so each body is a child's.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- the components

typedef enum mode { MODE_IDLE, MODE_HIDDEN, MODE_ANGRY } mode;

typedef struct part {
    float weight;
    cog_entity target;
    cog_vec2 corners[2];
} part;

typedef struct machine {
    float speed;
    double exact;
    bool is_on;
    int8_t small;
    int64_t large;
    uint16_t port;
    uint64_t huge;
    cog_vec3 at;
    cog_quat turn;
    cog_rect area;
    cog_color solid, clear;
    mode mode;
    uint8_t next_mode;
    uint8_t flags;
    uint32_t counts[3];
    part parts[2];
    float spawned;
} machine;

typedef struct parent_link {
    cog_entity parent;
} parent_link;

static const cog_field part_fields[] = {
    COG_FIELD_FLOAT(part, weight),
    COG_FIELD_ENTITY(part, target),
    COG_FIELD_VEC2(part, corners),
};
static const cog_field machine_fields[] = {
    COG_FIELD_FLOAT(machine, speed),
    COG_FIELD_DOUBLE(machine, exact),
    COG_FIELD_BOOL(machine, is_on),
    COG_FIELD_INT8(machine, small),
    COG_FIELD_INT64(machine, large),
    COG_FIELD_UINT16(machine, port),
    COG_FIELD_UINT64(machine, huge),
    COG_FIELD_VEC3(machine, at),
    COG_FIELD_QUAT(machine, turn),
    COG_FIELD_RECT(machine, area),
    COG_FIELD_COLOR(machine, solid),
    COG_FIELD_COLOR(machine, clear),
    COG_FIELD_ENUM(machine, mode, "idle", nullptr, "angry"),
    COG_FIELD_ENUM(machine, next_mode, "idle", nullptr, "angry"),
    COG_FIELD_BITS(machine, flags, "hot", "loud", "fast"),
    COG_FIELD_UINT32(machine, counts),
    COG_FIELD_STRUCT(machine, parts, part, part_fields),
    COG_FIELD_SPAWN_TIME(machine, spawned),
};
static const machine machine_default = {.speed = 4, .counts = {7, 8, 9}, .parts[1].weight = 2};
static const cog_field link_fields[] = {COG_FIELD_PARENT(parent_link, parent)};

static cog_component machine_component, link_component, flag_component, plain_component;

static void register_components(void) {
    machine_component = ecs_api->component_register("game.machine", sizeof(machine));
    link_component = ecs_api->component_register("link", sizeof(parent_link));
    flag_component = ecs_api->component_register("flag", 0);
    plain_component = ecs_api->component_register("plain", 4);
    CHECK(ecs_api->component_describe(machine_component, &(cog_component_desc){
        .fields = machine_fields, .field_count = sizeof machine_fields / sizeof *machine_fields,
        .default_value = &machine_default}));
    CHECK(ecs_api->component_describe(link_component, &(cog_component_desc){.fields = link_fields, .field_count = 1}));
    CHECK(ecs_api->component_describe(flag_component, &(cog_component_desc){}));
    cog_component wide = ecs_api->component_register("wide", 16000);
    CHECK(ecs_api->component_describe(wide, &(cog_component_desc){}));
    CHECK(ecs_api->component_describe(ecs_api->component_register("vast", 16000), &(cog_component_desc){}));
}

// ---- the files, each named by its place in the texts

static const char *const *texts;

static const char *get_text(const char *path) {
    return texts[atoi(path)];
}

static char logged[2048];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads the text at index to its end, what is logged of it in logged.
static cog_prefab load(uint32_t index) {
    char id[32];
    snprintf(id, sizeof id, "%u.prefab.json", index);
    *logged = '\0';
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static int run_body(void *payload) {
    mount_text_files(get_text);
    ((void (*)(void))payload)();
    return 0;
}

// Runs checks over files of those texts.
static void run_with_texts(const char *const *with, void (*checks)(void)) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    test_get_apis();
    register_components();
    texts = with;
    core_api->on_log(keep_log, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

#define CHECK_CHILD(name)                                                                                              \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- values

static const char *const values_texts[] = {
    "[{\"entity\": 1, \"name\": \"all\", \"flag\": {}, \"game.machine\": {\n"
    "  \"sp\\u0065ed\": 1.5, \"exact\": 0.1, \"is_on\": true, \"small\": -128, \"large\": -9223372036854775808,\n"
    "  \"port\": 65535, \"huge\": 18446744073709551615, \"at\": [1, 2, 3], \"turn\": [0, 1, 0, 0.5],\n"
    "  \"area\": [1, 2, 30, 40], \"solid\": \"#ffCC00\", \"clear\": \"#01020304\", \"mode\": \"angry\",\n"
    "  \"next_mode\": 200, \"flags\": [\"hot\", \"fast\", 64], \"counts\": [1, 2],\n"
    "  \"parts\": [{\"corners\": [[1, 2], [3, 4]], \"target\": 1}, {\"target\": null}]}}]",
    "[{\"entity\": 1, \"game.machine\": {}}]",
};

static void check_values(void) {
    cog_prefab prefab = load(0);
    CHECK_EQ_STR("", logged);
    cog_entity root = ecs_api->prefab_find(prefab, (cog_entity){}, "all");
    const machine *read = ecs_api->prefab_read(prefab, root, machine_component);
    CHECK(read);
    CHECK(ecs_api->prefab_read(prefab, root, flag_component));
    CHECK_EQ_FLOAT(1.5f, read->speed, 0);
    CHECK(read->exact == 0.1);
    CHECK(read->is_on);
    CHECK_EQ_INT(-128, read->small);
    CHECK(read->large == INT64_MIN);
    CHECK_EQ_UINT(65535, read->port);
    CHECK(read->huge == UINT64_MAX);
    CHECK(memcmp(&read->at, &(cog_vec3){1, 2, 3}, sizeof read->at) == 0);
    CHECK(memcmp(&read->turn, &(cog_quat){0, 1, 0, 0.5f}, sizeof read->turn) == 0);
    CHECK(memcmp(&read->area, &(cog_rect){1, 2, 30, 40}, sizeof read->area) == 0);
    CHECK(memcmp(&read->solid, &(cog_color){255, 204, 0, 255}, sizeof read->solid) == 0);
    CHECK(memcmp(&read->clear, &(cog_color){1, 2, 3, 4}, sizeof read->clear) == 0);
    CHECK_EQ_INT(MODE_ANGRY, read->mode);
    CHECK_EQ_UINT(200, read->next_mode);
    CHECK_EQ_UINT(1 | 4 | 64, read->flags);
    // An array's items past those written, and the fields of a struct in one, stay the default's.
    CHECK(memcmp(read->counts, (uint32_t[]){1, 2, 9}, sizeof read->counts) == 0);
    cog_vec2 corners[2] = {{1, 2}, {3, 4}};
    CHECK(memcmp(read->parts[0].corners, corners, sizeof corners) == 0);
    CHECK(cog_entity_equal(root, read->parts[0].target));
    CHECK_EQ_FLOAT(2, read->parts[1].weight, 0);

    read = ecs_api->prefab_read(load(1), (cog_entity){}, machine_component);
    CHECK(read && memcmp(read, &machine_default, sizeof *read) == 0);
}

TEST_CHILD(a_prefabs_file_gives_values) {
    run_with_texts(values_texts, check_values);
}

TEST(a_prefabs_file_gives_values_by_their_description) {
    CHECK_CHILD(a_prefabs_file_gives_values);
}

// ---- entities

// The root is neither the first nor numbered first, and the first names one further on.
static const char *const entities_texts[] = {
    "[{\"link\": {\"parent\": 90}, \"entity\": 7, \"name\": \"arm\",\n"
    "  \"game.machine\": {\"parts\": [{\"target\": 3}]}},\n"
    " {\"entity\": 90, \"name\": \"base\", \"link\": {\"parent\": null}},\n"
    " {\"entity\": 3, \"name\": \"hand\", \"link\": {\"parent\": 7}},\n"
    " {\"entity\": 18446744073709551615, \"name\": \"arm\", \"link\": {\"parent\": 90}, \"flag\": {}}]",
};

static void check_entities(void) {
    cog_prefab prefab = load(0);
    CHECK_EQ_STR("", logged);
    cog_entity base = ecs_api->prefab_find(prefab, (cog_entity){}, "base");
    cog_entity arm = ecs_api->prefab_find(prefab, base, "arm"); // the first of the two in the array
    cog_entity hand = ecs_api->prefab_find(prefab, arm, "hand");
    CHECK(hand.index);
    CHECK(ecs_api->prefab_read(prefab, (cog_entity){}, link_component) ==
          ecs_api->prefab_read(prefab, base, link_component));
    const machine *read = ecs_api->prefab_read(prefab, arm, machine_component);
    CHECK(read && cog_entity_equal(hand, read->parts[0].target));
    CHECK(cog_entity_equal(base, ((const parent_link *)ecs_api->prefab_read(prefab, arm, link_component))->parent));
}

TEST_CHILD(a_prefabs_file_gives_entities) {
    run_with_texts(entities_texts, check_entities);
}

TEST(a_prefabs_file_gives_entities_that_name_each_other) {
    CHECK_CHILD(a_prefabs_file_gives_entities);
}

// ---- what is skipped

static const char *const skipped_texts[] = {
    "[{\"entity\": 1,\n"
    " \"turet\": {\"range\": [1, {}]},\n"
    " \"plain\": {},\n"
    " \"game.machine\": {\"sped\": 3,\n"
    "  \"spawned\": 3, \"spawned\": [{}],\n"
    "  \"counts\": [1, 2, 3,\n"
    "   4, 5],\n"
    "  \"parts\": [{\"wait\": 1}]},\n"
    " \"game.machine\": {\"speed\": 5, \"speed\": 6}}]",
    // Values their fields cannot take, each left as it was, and what is beside them read.
    "[{\"entity\": 1, \"game.machine\": {\n"
    "  \"speed\": \"fast\",\n"
    "  \"exact\": 1e999,\n"
    "  \"small\": 128,\n"
    "  \"port\": 65536,\n"
    "  \"at\": [1, 2],\n"
    "  \"turn\": [1, 2, 3, 4, 5],\n"
    "  \"area\": [1, {\"x\": [2]}, 3, 4],\n"
    "  \"solid\": \"#ffcc0\", \"clear\": \"#ffccg0\",\n"
    "  \"mode\": \"sad\",\n"
    "  \"flags\": [\"hot\", \"cold\", 257, \"fast\"],\n"
    "  \"counts\": [1, null, 3],\n"
    "  \"parts\": [{\"corners\": [[1, 2],\n"
    "    [3]], \"weight\": 5}, 6],\n"
    "  \"is_on\": true},\n"
    " \"flag\": 1}]",
    "[{\"entity\": 1, \"game.machine\": {\"speed\": 5, \"flags\": 1, \"counts\": 2}}]",
};

static void check_wrong_values(void) {
    const machine *read = ecs_api->prefab_read(load(1), (cog_entity){}, machine_component);
#define WRONG(line, text) "1.prefab.json: line " line ": game.machine's " text "\n"
    CHECK_EQ_STR(WRONG("2", "\"speed\": expected a number")
                 WRONG("3", "\"exact\": a number is past a double's range")
                 WRONG("4", "\"small\": expected a whole number from -128 to 127")
                 WRONG("5", "\"port\": expected a whole number from 0 to 65535")
                 WRONG("6", "\"at\": expected 3 numbers")
                 WRONG("7", "\"turn\": expected 4 numbers")
                 WRONG("8", "\"area\": expected a number")
                 WRONG("9", "\"solid\": expected a colour, \"#ffcc00\" or \"#ffcc00ff\"")
                 WRONG("9", "\"clear\": expected a colour, \"#ffcc00\" or \"#ffcc00ff\"")
                 WRONG("10", "\"mode\": no value of it is named \"sad\"")
                 WRONG("11", "\"flags\": no value of it is named \"cold\"")
                 WRONG("11", "\"flags\": expected a whole number from 0 to 255")
                 WRONG("12", "\"counts\": expected a whole number from 0 to 18446744073709551615")
                 WRONG("14", "\"corners\": expected 2 numbers")
                 WRONG("14", "\"parts\": expected an object")
                 "1.prefab.json: line 16: flag: expected an object",
                 logged);
    machine expected = machine_default;
    expected.flags = 1 | 4;
    expected.counts[0] = 1, expected.counts[2] = 3;
    expected.parts[0].corners[0] = (cog_vec2){1, 2};
    expected.parts[0].weight = 5;
    expected.is_on = true;
    CHECK(read && memcmp(read, &expected, sizeof expected) == 0);

    read = ecs_api->prefab_read(load(2), (cog_entity){}, machine_component);
    CHECK_EQ_STR("2.prefab.json: line 1: game.machine's \"flags\": expected an array\n"
                 "2.prefab.json: line 1: game.machine's \"counts\": expected an array",
                 logged);
    CHECK(read && read->speed == 5 && !read->flags && read->counts[0] == 7);
}

static void check_skipped(void) {
    cog_prefab prefab = load(0);
    CHECK_EQ_STR("0.prefab.json: line 2: no component is named \"turet\"\n"
                 "0.prefab.json: line 3: component \"plain\" is not described\n"
                 "0.prefab.json: line 4: game.machine has no field \"sped\"\n"
                 "0.prefab.json: line 7: game.machine's \"counts\" holds no more than 3 items\n"
                 "0.prefab.json: line 8: game.machine has no field \"wait\"",
                 logged);
    // What is written twice goes over what was before it.
    const machine *read = ecs_api->prefab_read(prefab, (cog_entity){}, machine_component);
    // A spawn time, which a save has, is passed over silently.
    CHECK(read && read->speed == 6 && read->counts[2] == 3 && read->spawned == 0);
    check_wrong_values();
}

TEST_CHILD(a_prefabs_file_skips) {
    run_with_texts(skipped_texts, check_skipped);
}

TEST(what_a_prefabs_file_names_that_is_not_there_is_warned_of_and_skipped) {
    CHECK_CHILD(a_prefabs_file_skips);
}

// ---- entities that are not there

// Two with a parent that is not there, whose children, wherever they stand, go with them; and what names them.
static const char *const lost_texts[] = {
    "[{\"entity\": 5, \"name\": \"below\", \"link\": {\"parent\": 4}},\n"
    " {\"entity\": 1, \"name\": \"root\", \"game.machine\": {\"parts\": [{\"target\": 5, \"weight\": 1},\n"
    "  {\"target\": 9}]}},\n"
    " {\"entity\": 4, \"name\": \"lost\", \"link\": {\"parent\": 8}},\n"
    " {\"entity\": 6, \"name\": \"below\", \"link\": {\"parent\": 5}},\n"
    " {\"entity\": 2, \"name\": \"kept\", \"link\": {\"parent\": 1}, \"game.machine\": {\"parts\": [{\"target\": 4},"
    " {\"target\": 1}]}},\n"
    " {\"entity\": 7, \"name\": \"lost\", \"link\": {\"parent\": 8}}]",
    "[{\"entity\": 1, \"link\": {\"parent\": 3}},\n {\"entity\": 2, \"link\": {\"parent\": 1}}]",
    "[{\"entity\": 1},\n {\"entity\": 2, \"link\": {\"parent\": 9}},\n {\"entity\": 3, \"link\": {\"parent\": \"1\"}}]",
};

static void check_lost(void) {
    cog_prefab prefab = load(0);
    CHECK_EQ_STR("0.prefab.json: line 3: game.machine's \"target\": no entity is numbered 9\n"
                 "0.prefab.json: line 4: link's \"parent\": no entity is numbered 8, so entity 4 is dropped with all "
                 "below it\n"
                 "0.prefab.json: line 7: link's \"parent\": no entity is numbered 8, so entity 7 is dropped with all "
                 "below it",
                 logged);
    cog_entity root = ecs_api->prefab_find(prefab, (cog_entity){}, "root");
    cog_entity kept = ecs_api->prefab_find(prefab, root, "kept");
    CHECK(root.index && kept.index);
    CHECK(!ecs_api->prefab_find(prefab, (cog_entity){}, "lost").index);
    CHECK(!ecs_api->prefab_find(prefab, (cog_entity){}, "below").index);
    const machine *read = ecs_api->prefab_read(prefab, root, machine_component);
    CHECK(read && read->parts[0].weight == 1 && read->parts[1].weight == 2);
    CHECK(!read->parts[0].target.index && !read->parts[0].target.generation && !read->parts[1].target.index);
    read = ecs_api->prefab_read(prefab, kept, machine_component);
    CHECK(read && !read->parts[0].target.index && cog_entity_equal(root, read->parts[1].target));

    // With its root dropped none is left, and a parent that is no number is none, so there are two.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(load(1), false));
    CHECK_EQ_STR("1.prefab.json: line 1: link's \"parent\": no entity is numbered 3, so entity 1 is dropped with all "
                 "below it\n"
                 "\"1.prefab.json\": line 1: every entity has a parent: a prefab has one root",
                 logged);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(load(2), false));
    CHECK(strstr(logged, "line 3: link's \"parent\": expected a whole number from 0 to 18446744073709551615\n"
                         "\"2.prefab.json\": line 3: entity 3 has no parent"));
}

TEST_CHILD(a_prefabs_file_drops_entities) {
    run_with_texts(lost_texts, check_lost);
}

TEST(an_entity_whose_parent_is_not_there_is_dropped_with_all_below_it) {
    CHECK_CHILD(a_prefabs_file_drops_entities);
}

// ---- what fails

static const char *const wrong_files[][2] = {
    {"", "line 1: expected an array"},
    {"{\"entity\": 1}", "line 1: expected an array"},
    {"[]", "line 1: it has no entity"},
    {"[{\"entity\": 1},\n 2]", "line 2: expected an object"},
    {"[{\"entity\": 1}\n", "line 2: expected , or ]"},
    {"[{\"entity\": 1}]\n[]", "line 2: expected the end of the file"},
    {"[{\"name\": \"a\"}]", "line 1: an entity has no number, \"entity\""},
    {"[{\"entity\": 0}]", "line 1: an entity's number is a whole one from 1"},
    {"[{\"entity\": 1.5}]", "line 1: expected a whole number from 0 to 18446744073709551615"},
    {"[{\"entity\": 4},\n {\"entity\": 5},\n {\"entity\": 4}]", "line 3: a second entity is numbered 4"},
    {"[{\"entity\": 4},\n {\"entity\": 5}]",
     "line 2: entity 5 has no parent, as entity 4 has none: a prefab has one root"},
    {"[{\"entity\": 1},\n {\"entity\": 2, \"link\": {\"parent\": 3}},\n {\"entity\": 3, \"link\": {\"parent\": 2}}]",
     "line 2: entity 2 is below itself: its parents go round"},
    {"[\n{\"entity\": 1, \"link\": {\"parent\": 1}}]", "line 2: entity 1 is below itself: its parents go round"},
    {"[{\"entity\": 1,\n \"wide\": {},\n \"vast\": {}}]", "line 1: entity 1's components are more than a chunk holds"},
};
constexpr uint32_t wrong_file_count = sizeof wrong_files / sizeof *wrong_files;

// As deep as JSON may be, and deeper.
static char deep_text[256];
static const char *wrong_texts[wrong_file_count + 1];

static void check_wrong(void) {
    for (uint32_t i = 0; i <= wrong_file_count; i++) {
        cog_prefab prefab = load(i);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
        char expected[256];
        snprintf(expected, sizeof expected, "\"%u.prefab.json\": %s", i,
                 i < wrong_file_count ? wrong_files[i][1]
                                      : "line 1: more than 64 objects and arrays inside one another");
        CHECK_EQ_STR(expected, logged);
    }
}

TEST_CHILD(a_prefabs_file_fails) {
    for (uint32_t i = 0; i < wrong_file_count; i++) wrong_texts[i] = wrong_files[i][0];
    strcpy(deep_text, "[{\"entity\": 1, \"unknown\": ");
    memset(deep_text + strlen(deep_text), '[', 100);
    wrong_texts[wrong_file_count] = deep_text;
    run_with_texts(wrong_texts, check_wrong);
}

TEST(a_prefabs_file_wrong_in_its_form_fails_with_the_line) {
    CHECK_CHILD(a_prefabs_file_fails);
}

// ---- a prefab written as a file

static const char *written_texts[1];

// Records a machine of every kind of value, two arms that it and they name, one of them a copy of a prefab in code.
static void make_machine(cog_prefab *made) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity gripper;
    ecs_api->command_buffer_create_entities(buffer, 1, &flag_component, nullptr, 1, &gripper);
    ecs_api->command_buffer_set_entity_name(buffer, gripper, "arm");
    cog_prefab arm = ecs_api->prefab_create(core_api->new_resource_id(), buffer, gripper);

    buffer = ecs_api->prefab_get_command_buffer();
    cog_entity entities[3];
    ecs_api->command_buffer_create_entities(buffer, 2, nullptr, nullptr, 0, entities);
    parent_link links[2] = {{entities[1]}, {entities[1]}};
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = arm, .count = 1, .components = &link_component, .values = (const void *const[]){&links[1]},
        .component_count = 1, .roots = &entities[2]}));
    ecs_api->prefab_destroy(arm);
    ecs_api->command_buffer_add(buffer, &entities[0], 1, link_component, &links[0]);
    ecs_api->command_buffer_add(buffer, &entities[0], 1, plain_component, &(uint32_t){7});
    ecs_api->command_buffer_set_entity_name(buffer, entities[0], "arm");
    ecs_api->command_buffer_set_entity_name(buffer, entities[1], "a \"caf\xc3\xa9\"");
    ecs_api->command_buffer_add(buffer, &entities[1], 1, machine_component, &(machine){
        .speed = 0.1f, .exact = 0.1, .is_on = true, .small = -128, .large = INT64_MIN, .port = 65535,
        .huge = UINT64_MAX, .at = {1, -2, 3e-5f}, .turn = {0, 1, 0, 0.5f}, .area = {1, 2, INFINITY, NAN},
        .solid = {255, 204, 0, 255}, .clear = {1, 2, 3, 4}, .mode = MODE_ANGRY, .next_mode = MODE_HIDDEN,
        .flags = 1 | 4 | 64, .counts = {1, 2, 9}, .parts = {{2, entities[2]}, {.corners = {{1, 2}, {3, 4}}}}});
    *made = ecs_api->prefab_create(core_api->new_resource_id(), buffer, entities[1]);
}

static void check_written(void) {
    cog_prefab made = {};
    make_machine(&made);
    *logged = '\0';
    char *text = cog_prefab_serialize(made);
    CHECK_EQ_STR("cog_prefab_serialize: entity 1 \"a \"caf\xc3\xa9\"\": game.machine's \"area\" is infinite, which JSON "
                 "lacks, written as the largest number\n"
                 "cog_prefab_serialize: entity 1 \"a \"caf\xc3\xa9\"\": game.machine's \"area\" is NaN, which JSON lacks, "
                 "written as 0", logged);
    CHECK_EQ_STR(
        "[\n"
        "  {\"entity\": 1, \"name\": \"a \\\"caf\xc3\xa9\\\"\",\n"
        "   \"game.machine\": {\"speed\": 0.1, \"exact\": 0.1, \"is_on\": true, \"small\": -128, \"large\": -9223372036854775808,\n"
        "    \"port\": 65535, \"huge\": 18446744073709551615, \"at\": [1, -2, 3e-05], \"turn\": [0, 1, 0, 0.5],"
        " \"area\": [1, 2, 3.4028235e+38, 0],\n"
        "    \"solid\": \"#ffcc00\", \"clear\": \"#01020304\", \"mode\": \"angry\", \"next_mode\": 1, \"flags\": [\"hot\", \"fast\", 64],\n"
        "    \"counts\": [1, 2, 9],"
        " \"parts\": [{\"weight\": 2, \"target\": 3, \"corners\": [[0, 0], [0, 0]]},"
        " {\"weight\": 0, \"target\": null, \"corners\": [[1, 2], [3, 4]]}]}},\n"
        "  {\"entity\": 2, \"name\": \"arm\",\n"
        "   \"link\": {\"parent\": 1}},\n"
        "  {\"entity\": 3, \"name\": \"arm\",\n"
        "   \"link\": {\"parent\": 1},\n"
        "   \"flag\": {}}\n"
        "]\n", text);

    written_texts[0] = text;
    cog_prefab again = load(0);
    CHECK_EQ_STR("", logged);
    const machine *read = ecs_api->prefab_read(again, (cog_entity){}, machine_component);
    CHECK(read);
    cog_entity arm = read->parts[0].target; // the second of that name, the one with the flag
    CHECK(ecs_api->prefab_read(again, arm, flag_component));
    CHECK(!cog_entity_equal(arm, ecs_api->prefab_find(again, (cog_entity){}, "arm")));
    machine expected = *(const machine *)ecs_api->prefab_read(made, (cog_entity){}, machine_component);
    expected.parts[0].target = arm;
    expected.area.w = FLT_MAX;
    expected.area.h = 0;
    CHECK(memcmp(&expected, read, sizeof expected) == 0);
    char *same = cog_prefab_serialize(again);
    CHECK_EQ_STR(text, same);
    CHECK_EQ_STR("", logged);
    core_api->free(same);
    core_api->free(text);
}

TEST_CHILD(a_prefab_is_written) {
    run_with_texts(written_texts, check_written);
}

TEST(a_prefab_is_written_as_a_file_that_makes_it_again) {
    CHECK_CHILD(a_prefab_is_written);
}

// ---- one component

// A file that names its entities.
static cog_entity read_named_entity(void *, cog_json *in) {
    return cog_json_is_equal(cog_json_read_string(in), "door") ? (cog_entity){5, 6} : (cog_entity){};
}

static void keep_warning(void *payload, cog_json *in, const char *text) {
    char (*warned)[256] = payload;
    snprintf(*warned, sizeof *warned, "%u: %s", cog_json_get_line(in), text);
}

TEST_CHILD(a_component_is_read) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    test_get_apis();
    register_components();
    static const char text[] = "{\"game.machine\": {\"parts\": [{\"target\": \"door\"}],\n\"speed\": [2], \"port\": 8},"
                               " \"plain\": {\"a\": [1]}, \"flag\": {}}";
    char warned[256] = "";
    cog_component_reading reading = {.payload = &warned, .read_entity = read_named_entity, .warn = keep_warning};
    machine value = {.speed = 9, .parts[1].weight = 3};
    cog_json in = cog_json_open((cog_bytes){text, sizeof text - 1});
    cog_json_string name;
    cog_json_begin_object(&in);
    CHECK(cog_json_take_field(&in, &name) && cog_component_read_json(machine_component, &in, &value, &reading));
    CHECK_EQ_STR("2: game.machine's \"speed\": expected a number", warned);
    // Over the value given, only the fields written, and not one written wrongly.
    CHECK(value.speed == 9 && value.port == 8 && value.parts[1].weight == 3);
    CHECK(cog_entity_equal((cog_entity){5, 6}, value.parts[0].target));
    CHECK(cog_json_take_field(&in, &name) && !cog_component_read_json(plain_component, &in, nullptr, &reading));
    CHECK(cog_json_take_field(&in, &name) && cog_component_read_json(flag_component, &in, nullptr, &reading));
    CHECK(!cog_json_take_field(&in, &name));
    CHECK(cog_json_close(&in));

    // What is no JSON is a problem, and no warning.
    *warned = '\0';
    static const char broken[] = "{\"small\": 300,\n\"speed\": fast}";
    in = cog_json_open((cog_bytes){broken, sizeof broken - 1});
    CHECK(cog_component_read_json(machine_component, &in, &value, &reading) && !cog_json_close(&in));
    CHECK_EQ_STR("line 2: expected true or false", in.problem);
    CHECK_EQ_STR("1: game.machine's \"small\": expected a whole number from -128 to 127", warned);
}

TEST(a_component_is_read_from_a_loaders_own_json) {
    CHECK_CHILD(a_component_is_read);
}
