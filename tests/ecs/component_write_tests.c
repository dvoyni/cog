// One component written as JSON by cog_component_write_json, for one who looks: every kind of field read back the same,
// what is shown that JSON or a file cannot say, and what is refused; and one read by cog_component_read_json in no
// loader. The components, and the paints and signs they name, are the test's own. A component is registered once per
// process and cog_test_run runs once, so each body is a child's.

#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// ---- resources: paints by their ids, and signs made from a paint and their words

typedef struct paint { uint64_t id; } paint;
typedef struct sign { uint64_t id; } sign;

typedef struct sign_source {
    paint paint;
    const char *words;
} sign_source;

static void drop_paint(void *) {}

static void drop_sign(void *made) {
    core_api->free(made);
}

static const cog_resource_type paint_type = {"paint", drop_paint};
static const cog_resource_type sign_type = {"sign", drop_sign};

static uint64_t make_paint(cog_resource res) {
    static char object;
    return core_api->resource_put(res, &paint_type, &object, COG_RESOURCE_READY, "make_paint") ? res.id : 0;
}

static void load_paint(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    make_paint(res);
}

static bool make_sign(void *, cog_resource res, const void *value) {
    if (!((const sign_source *)value)->words) return false;
    sign_source *made = core_api->alloc(sizeof *made);
    *made = *(const sign_source *)value;
    made->words = core_api->string_keep(made->words);
    return core_api->resource_put(res, &sign_type, made, COG_RESOURCE_READY, "make_sign");
}

static void load_sign(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    make_sign(nullptr, res, &(sign_source){.words = id});
}

static void wait_for(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
}

static bool read_sign(void *, uint64_t resource, void *value) {
    const sign_source *made = core_api->resource_object(resource, &sign_type, "read_sign", nullptr, nullptr);
    if (made) *(sign_source *)value = *made;
    return made;
}

static const cog_field sign_fields[] = {COG_FIELD_RESOURCE(sign_source, paint),
                                        COG_FIELD_STRING_REF(sign_source, words)};
static const cog_resource_form sign_form = {"sign", sign_fields, 2, sizeof(sign_source), nullptr, make_sign, read_sign};

// ---- the components

typedef enum aim { AIM_FIRST, AIM_LAST } aim;

typedef struct barrel {
    float length;
    uint16_t shots[2];
} barrel;

// Every kind of field but a spawn time, those whose value is another once read back last.
typedef struct machine {
    double weight;
    int64_t depth;
    uint64_t serial;
    paint paint;
    cog_prefab bullet;
    cog_entity target, gone, none;
    float range;
    int32_t offset;
    uint32_t hits;
    cog_vec2 size;
    cog_vec3 position;
    cog_vec4 plane;
    cog_quat turn;
    cog_mat4 matrix;
    cog_rect area;
    cog_insets edges;
    cog_color colors[2];
    barrel barrels[2];
    aim aim;
    uint32_t targets;
    int16_t shift;
    uint16_t port;
    int8_t trim;
    uint8_t level;
    bool is_on;
    sign sign;
    const char *kind;
    char *owner;
} machine;

static const cog_field barrel_fields[] = {COG_FIELD_FLOAT(barrel, length), COG_FIELD_UINT16(barrel, shots)};
static const cog_field machine_fields[] = {
    COG_FIELD_DOUBLE(machine, weight), COG_FIELD_INT64(machine, depth), COG_FIELD_UINT64(machine, serial),
    COG_FIELD_RESOURCE(machine, paint), COG_FIELD_PREFAB(machine, bullet), COG_FIELD_ENTITY(machine, target),
    COG_FIELD_ENTITY(machine, gone), COG_FIELD_ENTITY(machine, none), COG_FIELD_FLOAT(machine, range),
    COG_FIELD_INT32(machine, offset), COG_FIELD_UINT32(machine, hits), COG_FIELD_VEC2(machine, size),
    COG_FIELD_VEC3(machine, position), COG_FIELD_VEC4(machine, plane), COG_FIELD_QUAT(machine, turn),
    COG_FIELD_MAT4(machine, matrix), COG_FIELD_RECT(machine, area), COG_FIELD_INSETS(machine, edges),
    COG_FIELD_COLOR(machine, colors), COG_FIELD_STRUCT(machine, barrels, barrel, barrel_fields),
    COG_FIELD_ENUM(machine, aim, "first", "last"), COG_FIELD_BITS(machine, targets, "ground", "air"),
    COG_FIELD_INT16(machine, shift), COG_FIELD_UINT16(machine, port), COG_FIELD_INT8(machine, trim),
    COG_FIELD_UINT8(machine, level), COG_FIELD_BOOL(machine, is_on), COG_FIELD_RESOURCE_FORM(machine, sign, &sign_form),
    COG_FIELD_STRING_REF(machine, kind), COG_FIELD_STRING_COPY(machine, owner)};

typedef struct stove {
    float heat[3];
    double pressure;
    cog_vec2 draught;
    paint paint;
    sign signs[2];
    float lit;
    uint32_t burnt;
} stove;

static const cog_field stove_fields[] = {
    COG_FIELD_FLOAT(stove, heat),  COG_FIELD_DOUBLE(stove, pressure),
    COG_FIELD_VEC2(stove, draught), COG_FIELD_RESOURCE(stove, paint),
    COG_FIELD_RESOURCE_FORM(stove, signs, &sign_form), COG_FIELD_SPAWN_TIME(stove, lit)};
static const cog_field stove_inspected[] = {COG_FIELD_UINT32(stove, burnt)};

static cog_component machine_component, stove_component, tag_component, secret_component, plain_component;

static int run_body(void *checks) {
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    machine_component = ecs_api->component_register("machine", sizeof(machine));
    stove_component = ecs_api->component_register("stove", sizeof(stove));
    tag_component = ecs_api->component_register("tag", 0);
    secret_component = ecs_api->component_register("secret", sizeof(stove));
    plain_component = ecs_api->component_register("plain", 4);
    CHECK(ecs_api->component_describe(machine_component, &(cog_component_desc){
        machine_fields, sizeof machine_fields / sizeof *machine_fields}));
    CHECK(ecs_api->component_describe(stove_component, &(cog_component_desc){stove_fields, 6, stove_inspected, 1}));
    CHECK(ecs_api->component_describe(tag_component, &(cog_component_desc){}));
    CHECK(ecs_api->component_describe(secret_component, &(cog_component_desc){.inspected = stove_inspected,
                                                                              .inspected_count = 1}));
    core_api->loader_register("*.paint", 0, load_paint, nullptr);
    core_api->loader_register("*.sign", 0, load_sign, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

#define CHECK_CHILD(name, output_)                                                                                     \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR(output_, child.output);                                                                           \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- writing and reading, an entity by its id as text

static void write_entity(void *, cog_json_writer *out, const char *name, cog_entity entity) {
    char text[32];
    snprintf(text, sizeof text, "%" PRIu32 ":%" PRIu32, entity.index, entity.generation);
    cog_json_write_string(out, name, text);
}

static cog_entity read_entity(void *, cog_json *in) {
    char text[32];
    cog_entity entity = {};
    cog_json_copy_string(in, cog_json_read_string(in), text, sizeof text);
    if (sscanf(text, "%" SCNu32 ":%" SCNu32, &entity.index, &entity.generation) != 2)
        cog_json_fail(in, "no entity's id");
    return entity;
}

// NULL where it is refused.
static char *write_value(cog_component component, const void *value, bool is_inspected) {
    cog_json_writer out = {};
    bool is_written = cog_component_write_json(component, &out, nullptr, value, &(cog_component_writing){
        .write_entity = write_entity, .time = 100.5, .is_inspected = is_inspected});
    return is_written ? out.ptr : nullptr;
}

typedef struct reader {
    char warned[1024];
    cog_resource made[4];
    uint32_t made_count;
} reader;

static void keep_warning(void *payload, cog_json *, const char *text) {
    char *warned = ((reader *)payload)->warned;
    size_t used = strlen(warned);
    snprintf(warned + used, sizeof(reader){}.warned - used, "%s\n", text);
}

static void keep_made(void *payload, cog_resource made) {
    reader *with = payload;
    with->made[with->made_count++] = made;
}

// Reads text over value in no loader, telling what was warned of and made.
static void read_value(cog_component component, const char *text, void *value, reader *with) {
    *with = (reader){};
    cog_component_reading reading = {
        .payload = with, .read_entity = read_entity, .warn = keep_warning, .keep_made = keep_made};
    cog_json in = cog_json_open((cog_bytes){text, strlen(text)});
    CHECK(cog_component_read_json(component, &in, value, &reading));
    CHECK(cog_json_close(&in));
}

// ---- a value written and read back

static void check_same_value(void) {
    static machine written = {
        .weight = 0.1, .depth = INT64_MIN, .serial = UINT64_MAX, .target = {12, 1}, .gone = {7, 90}, .range = 0.3f,
        .offset = -5, .hits = 3000000000, .size = {1, 2}, .position = {3, 4, 5}, .plane = {6, 7, 8, 9},
        .turn = {0, 0.6f, 0, 0.8f}, .area = {1, 2, 3, 4}, .edges = {5, 6, 7, 8},
        .colors = {{1, 2, 3, 4}, {5, 6, 7, 255}}, .barrels = {{1.5f, {1, 2}}, {2.5f, {3, 4}}}, .aim = AIM_LAST,
        .targets = 1 | 2 | 8, .shift = -300, .port = 65535, .trim = -128, .level = 255, .is_on = true,
        .kind = "heavy \"gun\"", .owner = "Ann"};
    for (int i = 0; i < 16; i++) ((float *)&written.matrix)[i] = (float)i / 3;
    written.paint.id = core_api->resource_id("red.paint").id;
    written.bullet.id = core_api->resource_id("bullet.prefab.json").id;
    written.sign.id = core_api->new_resource_id().id;
    CHECK(make_sign(nullptr, (cog_resource){written.sign.id}, &(sign_source){written.paint, "Sale"}));

    char *text = write_value(machine_component, &written, false);
    static machine read;
    reader with;
    read_value(machine_component, text, &read, &with);
    CHECK_EQ_STR("", with.warned);
    CHECK(memcmp(&written, &read, offsetof(machine, sign)) == 0);
    CHECK_EQ_STR(written.kind, read.kind);
    CHECK_EQ_STR(written.owner, read.owner);
    sign_source source = {};
    CHECK_EQ_UINT(1, with.made_count);
    CHECK(read.sign.id == with.made[0].id && read.sign.id != written.sign.id);
    CHECK(read_sign(nullptr, read.sign.id, &source) && source.paint.id == written.paint.id);
    CHECK_EQ_STR("Sale", source.words);
    core_api->free(text);
}

TEST_CHILD(a_value_is_written_and_read) {
    run(check_same_value);
}

TEST(a_component_written_and_read_back_over_its_default_is_the_same) {
    CHECK_CHILD(a_value_is_written_and_read, "");
}

// ---- what is shown that a file does not have

static void check_shown(void) {
    // A sign with an id is told as what it is made of, all the same.
    cog_resource loose = core_api->new_resource_id();
    core_api->resources_load((const char *const[]){"named.sign"}, 1);
    wait_for("named.sign");
    stove value = {.heat = {NAN, INFINITY, 1}, .pressure = -(double)INFINITY, .draught = {0, NAN},
                   .paint = {make_paint(loose)}, .signs = {{core_api->resource_id("named.sign").id}}, .lit = 98,
                   .burnt = 7};
    char expected[512];
    snprintf(expected, sizeof expected,
             "{\"heat\":[\"NaN\",\"Infinity\",1],\"pressure\":\"-Infinity\",\"draught\":[0,\"NaN\"],"
             "\"paint\":\"0x%016" PRIx64 "\",\"signs\":[{\"paint\":null,\"words\":\"named.sign\"},null],\"lit\":2.5}",
             loose.id);
    char *text = write_value(stove_component, &value, false);
    char *inspected = write_value(stove_component, &value, true);
    CHECK_EQ_STR(expected, text);
    CHECK_EQ_STR("{\"burnt\":7}", inspected);

    // What of it no value can be read from leaves the field as it was, and a spawn time is passed over.
    stove read = {.heat = {4, 5, 6}, .pressure = 7, .draught = {8, 9}, .paint = {3}, .lit = 10};
    reader with;
    read_value(stove_component, text, &read, &with);
    CHECK(read.heat[0] == 4 && read.heat[1] == 5 && read.heat[2] == 1 && read.pressure == 7 && read.draught.x == 8);
    CHECK(read.paint.id == 3 && read.lit == 10);
    CHECK(strstr(with.warned, "stove's \"paint\": expected an id, and \"0x"));
    core_api->free(text);
    core_api->free(inspected);
}

TEST_CHILD(what_json_lacks_is_shown) {
    run(check_shown);
}

TEST(what_json_cannot_say_is_shown_as_text_with_no_warning) {
    CHECK_CHILD(what_json_lacks_is_shown, "");
}

// ---- what is written or not

static void check_refused(void) {
    static const stove value;
    cog_component_writing writing = {.write_entity = write_entity};
    cog_json_writer out = {};
    cog_json_writer_begin_object(&out, nullptr);
    CHECK(cog_component_write_json(tag_component, &out, "tag", nullptr, &writing));
    CHECK(!cog_component_write_json(plain_component, &out, "plain", &value, &writing));
    CHECK(!cog_component_write_json(secret_component, &out, "secret", &value, &writing));
    CHECK(!cog_component_write_json(stove_component, &out, nullptr, &value, &writing));
    CHECK(!cog_component_write_json(stove_component, &out, "stove", nullptr, &writing));
    writing.is_inspected = true;
    CHECK(!cog_component_write_json(tag_component, &out, "tag", nullptr, &writing));
    CHECK(!cog_component_write_json(stove_component, &out, "stove", &value, &(cog_component_writing){}));
    cog_json_writer_end_object(&out);
    CHECK_EQ_STR("{\"tag\":{}}", out.ptr);
    core_api->free(out.ptr);
}

TEST_CHILD(components_are_refused) {
    run(check_refused);
}

TEST(a_component_with_nothing_to_show_or_no_place_for_it_is_not_written) {
    CHECK_CHILD(components_are_refused, "ERROR: cog_json_writer_begin_object: name is NULL in an object\n"
                                        "ERROR: cog_component_write_json: value is NULL\n"
                                        "ERROR: cog_component_write_json: writing lacks write_entity\n");
}

// ---- resources in place, read in no loader

static void check_made(void) {
    stove value = {};
    reader with;
    read_value(stove_component,
               "{\"paint\": {}, \"signs\": [{\"paint\": \"red.paint\"}, {\"words\": \"Hot\"}]}", &value, &with);
    CHECK_EQ_STR("stove's \"paint\": written in place, but it takes an id alone\n"
                 "stove's \"signs\" makes no sign, so it is none\n", with.warned);
    CHECK_EQ_UINT(1, with.made_count);
    CHECK(!value.paint.id && !value.signs[0].id && value.signs[1].id == with.made[0].id);
    // The paint named is held as by its get.
    wait_for("red.paint");

    // As a loader's, with no id being loaded.
    cog_component_reading reading = {.payload = &with, .read_entity = read_entity, .warn = keep_warning};
    static const char text[] = "{\"signs\": [{\"words\": \"Hot\"}]}";
    cog_json in = cog_json_open((cog_bytes){text, sizeof text - 1});
    CHECK(cog_component_read_json(stove_component, &in, &value, &reading));
    CHECK(!cog_json_close(&in) && strstr(in.problem, "no id is being loaded"));
}

TEST_CHILD(resources_are_made) {
    run(check_made);
}

TEST(a_resource_in_place_read_in_no_loader_is_the_callers_or_warned_of) {
    CHECK_CHILD(resources_are_made, "");
}
