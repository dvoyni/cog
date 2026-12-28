// A save read by cog_world_read_json into a world's buffer: a world written and read into another the same; what
// refuses one, each by its message and line, with nothing left of it; what is skipped; and a prefab copied in that is not there
// yet. The components, the resources and the texts are the test's own. A component is registered once per process and
// cog_test_run runs once, so each body is a child's.

#include "allocations.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

// ---- resources of the test's own: paints by their ids, and signs made in place from a paint and their words

typedef struct sign_source {
    uint64_t paint;
    const char *words;
} sign_source;

static uint32_t paints_gone;
static atomic_int signs_alive;

static void drop_paint(void *) {
    paints_gone++;
}

static void drop_sign(void *sign) {
    core_api->free(sign);
    signs_alive--;
}

static const cog_resource_type paint_type = {"paint", drop_paint};
static const cog_resource_type sign_type = {"sign", drop_sign};

static void load_paint(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static char object;
    core_api->resource_put(res, &paint_type, &object, COG_RESOURCE_READY, "load_paint");
}

static bool make_sign(void *, cog_resource res, const void *value) {
    if (!((const sign_source *)value)->words) return false;
    sign_source *made = core_api->alloc(sizeof *made);
    *made = *(const sign_source *)value;
    made->words = core_api->string_keep(made->words);
    signs_alive++;
    return core_api->resource_put(res, &sign_type, made, COG_RESOURCE_READY, "make_sign");
}

static bool read_sign(void *, uint64_t resource, void *value) {
    const sign_source *made = core_api->resource_object(resource, &sign_type, "read_sign", nullptr, nullptr);
    if (made) *(sign_source *)value = *made;
    return made;
}

static const cog_field sign_fields[] = {
    {.name = "paint", .size = 8, .count = 1, .kind = COG_FIELD_KIND_RESOURCE},
    {.name = "words", .offset = 8, .size = sizeof(char *), .count = 1, .kind = COG_FIELD_KIND_STRING_REF}};
static const cog_resource_form sign_form = {"sign", sign_fields, 2, sizeof(sign_source), nullptr, make_sign, read_sign};

// ---- the components

typedef struct paint { uint64_t id; } paint;
typedef struct sign { uint64_t id; } sign;
typedef struct link { cog_entity parent; } link;

typedef struct shop {
    paint paint;
    sign sign;
    char *owner;
    const char *kind;
    cog_entity rival;
    float opened;
} shop;

static const cog_field link_fields[] = {COG_FIELD_PARENT(link, parent)};
static const cog_field shop_fields[] = {
    COG_FIELD_RESOURCE(shop, paint),   COG_FIELD_RESOURCE_FORM(shop, sign, &sign_form),
    COG_FIELD_STRING_COPY(shop, owner), COG_FIELD_STRING_REF(shop, kind),
    COG_FIELD_ENTITY(shop, rival),     COG_FIELD_SPAWN_TIME(shop, opened)};

static cog_component link_component, shop_component;

static char logged[4096];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s\n", text);
}

static const char turret_text[] =
    "[{\"entity\": 1, \"link\": {}},\n"
    " {\"entity\": 2, \"name\": \"barrel\", \"link\": {\"parent\": 1}, \"shop\": {}},\n"
    " {\"entity\": 3, \"name\": \"tip\", \"link\": {\"parent\": 2}, \"shop\": {\"rival\": 2}},\n"
    " {\"entity\": 4, \"name\": \"base\", \"link\": {\"parent\": 1}, \"shop\": {\"rival\": 2}}]";

static const char *get_text(const char *path) {
    return strcmp(path, "turret.prefab.json") == 0 ? turret_text : nullptr;
}

static int run_body(void *checks) {
    mount_text_files(get_text);
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    cog_core_builtin_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    test_get_apis();
    link_component = ecs_api->component_register("link", sizeof(link));
    shop_component = ecs_api->component_register("shop", sizeof(shop));
    CHECK(ecs_api->component_describe(link_component, &(cog_component_desc){link_fields, 1}));
    CHECK(ecs_api->component_describe(shop_component, &(cog_component_desc){
        shop_fields, sizeof shop_fields / sizeof *shop_fields, .default_value = &(shop){.opened = 5}}));
    CHECK(ecs_api->component_describe(ecs_api->component_register("wide", 16000), &(cog_component_desc){}));
    CHECK(ecs_api->component_describe(ecs_api->component_register("vast", 16000), &(cog_component_desc){}));
    core_api->loader_register("*.paint", 0, load_paint, nullptr);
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

static cog_json open_text(const char *text) {
    return cog_json_open((cog_bytes){text, strlen(text)});
}

static void drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

static void wait_for(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
}

static const void *read_value(cog_world world, cog_entity entity, cog_component component) {
    return ecs_api->entity_read(world, entity, component);
}

// ---- a world written and read into another

static char *write_world(cog_world world, const cog_world_writing *writing) {
    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, writing);
    return out.ptr;
}

typedef struct job_reading {
    cog_world world;
    const char *text;
    cog_command_buffer buffer;
    cog_entity roots[2];
    bool is_right;
} job_reading;

// Reads the world from among a game's own fields, in a job item, whose arena goes as it returns.
static bool read_in_job(void *payload, uint32_t) {
    job_reading *job = payload;
    cog_json in = open_text(job->text);
    cog_json_string name;
    cog_world_recording recording = {};
    uint64_t score = 0;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (cog_json_is_equal(name, "world")) recording = cog_world_read_json(job->world, &in);
        else score = cog_json_read_uint64(&in);
    }
    job->is_right = cog_json_close(&in) && score == 120 && recording.state == COG_RESOURCE_READY &&
                    recording.root_count == 2;
    job->buffer = recording.buffer;
    if (job->is_right) memcpy(job->roots, recording.roots, sizeof job->roots);
    return true;
}

static void check_same_world(void) {
    static const char text[] =
        "[{\"entity\":1,\"link\":{\"parent\":null},\"shop\":{\"paint\":\"red.paint\",\"sign\":{\"paint\":\"red.paint\","
        "\"words\":\"Open\"},\"owner\":\"Ann \\\"A\\\"\",\"kind\":\"books\",\"rival\":4,\"opened\":2.5}},"
        "{\"entity\":2,\"link\":{\"parent\":1}},"
        "{\"entity\":3,\"link\":{\"parent\":2},\"shop\":{\"paint\":\"red.paint\",\"sign\":null,\"owner\":null,"
        "\"kind\":null,\"rival\":1,\"opened\":-0.5}},"
        "{\"entity\":4,\"link\":{\"parent\":1}},"
        "{\"entity\":5,\"link\":{\"parent\":null}}]";
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity before;
    ecs_api->command_buffer_create_entities(buffer, 1, &link_component, nullptr, 1, &before);
    drain(world, buffer);
    char whole[1024];
    snprintf(whole, sizeof whole, "{\"world\": %s, \"score\": 120}", text);
    job_reading job = {.world = world, .text = whole};
    ecs_api->world_set_time(world, 7); // as it is read, which tells nothing
    core_api->job_wait(core_api->job_run(read_in_job, &job, 1, COG_JOB_HIGH));
    CHECK(job.is_right);
    CHECK(!ecs_api->entity_is_alive(world, job.roots[0]));
    ecs_api->world_set_time(world, 100);
    drain(world, job.buffer);

    CHECK(ecs_api->entity_is_alive(world, before)); // what the world held
    const shop *first = read_value(world, job.roots[0], shop_component);
    CHECK(first && first->opened == 97.5f && read_value(world, job.roots[1], link_component));
    ecs_api->world_set_time(world, 100);
    char *again = write_world(world, &(cog_world_writing){.entities = job.roots, .entity_count = 2});
    CHECK_EQ_STR(text, again);
    core_api->free(again);
    CHECK_EQ_STR("", logged);

    // Held once, however many name it; the sign is the game's to destroy, and the owner the entity's own.
    CHECK_EQ_INT(1, signs_alive);
    core_api->resource_destroy(first->sign.id, &sign_type, "destroy_sign");
    CHECK_EQ_INT(0, signs_alive);
    wait_for("red.paint");
    core_api->resources_unload((const char *const[]){"red.paint"}, 1);
    CHECK_EQ_UINT(1, paints_gone);
    ecs_api->world_destroy(world);

    // A save of nothing.
    cog_json in = open_text("[]");
    world = ecs_api->world_create();
    cog_world_recording recording = cog_world_read_json(world, &in);
    CHECK(cog_json_close(&in) && recording.state == COG_RESOURCE_READY && !recording.root_count);
    drain(world, recording.buffer);
    ecs_api->world_destroy(world);
}

TEST_CHILD(a_world_is_read) {
    run(check_same_world);
}

TEST(a_world_written_and_read_into_another_is_the_same_its_ages_told_from_the_drain) {
    CHECK_CHILD(a_world_is_read);
}

// ---- what refuses one

#define SIGNED "\"shop\": {\"sign\": {\"words\": \"Open\"}, \"owner\": \"Ann\"}"

static const char *const wrong_saves[][2] = {
    {"{\"world\":\n 5}", "line 2: expected an array"},
    {"{\"world\": [{\"entity\": 1, " SIGNED "},\n {\"entity\": 2", "line 2: expected , or }"},
    {"{\"world\": [{\"entity\": 1, " SIGNED "},\n fast]}", "line 2: expected an object"},
    {"{\"world\": [{\"entity\": 1, " SIGNED "},\n {\"entity\": 1}]}", "line 2: a second entity is numbered 1"},
    {"{\"world\": [{\"entity\": 1, " SIGNED ", \"link\": {\"parent\": 2}},\n"
     " {\"entity\": 2, \"link\": {\"parent\": 1}}]}", "line 1: entity 1 is below itself: its parents go round"},
    {"{\"world\": [{\"entity\": 1, " SIGNED "},\n {\"entity\": 2, \"wide\": {}, \"vast\": {}}]}",
     "line 2: entity 2's components are more than a chunk holds"},
    // Round through the barrel, which the save does not number.
    {"{\"world\": [{\"entity\": 1, " SIGNED "}, {\"entity\": 2, \"prefab\": \"turret.prefab.json\",\n"
     " \"link\": {\"parent\": 3}},\n {\"entity\": 3, \"part\": \"tip\", \"of\": 2}]}",
     "line 1: entity 2 is below itself: its parents go round"},
};

static cog_world_recording read_among_fields(cog_world world, cog_json *in) {
    cog_json_string name;
    cog_json_begin_object(in);
    cog_json_take_field(in, &name);
    return cog_world_read_json(world, in);
}

static void check_refused(void) {
    test_allocations_wait_for_workers();
    core_api->resources_load((const char *const[]){"turret.prefab.json"}, 1);
    wait_for("turret.prefab.json");
    cog_world world = ecs_api->world_create();
    int64_t allocated = 0;
    for (uint32_t round = 0; round < 2; round++) { // the first allocates what stays, such as the thread's arena
        for (size_t i = 0; i < sizeof wrong_saves / sizeof *wrong_saves; i++) {
            cog_json in = open_text(wrong_saves[i][0]);
            cog_world_recording recording = read_among_fields(world, &in);
            CHECK(recording.state == COG_RESOURCE_FAILED && !recording.buffer.id && !recording.root_count);
            CHECK(!cog_json_close(&in));
            CHECK_EQ_STR(wrong_saves[i][1], in.problem);
            char expected[256];
            snprintf(expected, sizeof expected, "cog_world_read_json: %s", wrong_saves[i][1]);
            CHECK_EQ_STR(expected, core_api->get_last_error());
            CHECK_EQ_INT(0, signs_alive);
        }
        if (!round) allocated = test_allocations_count_live();
    }
    CHECK_EQ_INT(allocated, test_allocations_count_live());
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    char *text = write_world(world, nullptr);
    CHECK_EQ_STR("[]", text);
    core_api->free(text);

    // No world to read into, silently for {0}.
    ecs_api->world_destroy(world);
    *logged = '\0';
    cog_json in = open_text("[]");
    CHECK(cog_world_read_json((cog_world){}, &in).state == COG_RESOURCE_FAILED && !cog_json_close(&in));
    CHECK_EQ_STR("", logged);
    in = open_text("[]");
    CHECK(cog_world_read_json(world, &in).state == COG_RESOURCE_FAILED && !cog_json_close(&in));
    CHECK(strstr(logged, "cog_world_read_json: world 0x") && strstr(logged, "is stale"));
}

TEST_CHILD(saves_are_refused) {
    run(check_refused);
}

TEST(a_damaged_save_gives_no_buffer_names_the_line_and_leaves_nothing) {
    CHECK_CHILD(saves_are_refused);
}

// ---- what is skipped

static void check_skipped(void) {
    static const char text[] =
        "{\"world\": [{\"entity\": 1, \"turet\": {}, \"shop\": {\"rival\": 4, \"sign\":\n"
        "  {\"paint\": null}, \"kind\": \"books\", \"paint\":\n"
        "  {\"red\": 1}, \"speed\": 3}},\n"
        " {\"entity\": 3, \"link\": {\"parent\": 9}, " SIGNED "},\n"
        " {\"entity\": 4, \"link\": {\"parent\": 3}, " SIGNED "}]}";
    cog_world world = ecs_api->world_create();
    cog_json in = open_text(text);
    cog_world_recording recording = read_among_fields(world, &in);
    CHECK(recording.state == COG_RESOURCE_READY);
    CHECK_EQ_STR("cog_world_read_json: line 1: no component is named \"turet\"\n"
                 "cog_world_read_json: line 2: shop's \"sign\" makes no sign, so it is none\n"
                 "cog_world_read_json: line 2: shop's \"paint\": written in place, but it takes an id alone\n"
                 "cog_world_read_json: line 3: shop has no field \"speed\"\n"
                 "cog_world_read_json: line 4: link's \"parent\": no entity is numbered 9, so entity 3 is dropped with "
                 "all below it\n", logged);
    CHECK_EQ_INT(0, signs_alive); // but for those dropped
    CHECK_EQ_UINT(1, recording.root_count);
    ecs_api->world_set_time(world, 3);
    drain(world, recording.buffer);
    const shop *kept = read_value(world, recording.roots[0], shop_component);
    CHECK(kept && !kept->sign.id && !kept->paint.id && !kept->rival.index && !kept->rival.generation);
    CHECK(kept->opened == 3); // not written, so no time ago, whatever the default says
    CHECK_EQ_STR("books", kept->kind);
    char *whole = write_world(world, nullptr);
    CHECK(!strstr(whole, "\"entity\":2"));
    core_api->free(whole);
}

TEST_CHILD(a_save_skips) {
    run(check_skipped);
}

TEST(what_a_save_has_that_no_longer_fits_is_warned_of_and_skipped) {
    CHECK_CHILD(a_save_skips);
}

// ---- a prefab copied in

static void check_copied(void) {
    static const char text[] =
        "{\"world\": [{\"entity\": 1, \"prefab\": \"turret.prefab.json\", \"link\": {}},\n"
        " {\"entity\": 2, \"part\": \"base\", \"of\": 1, \"shop\": {\"owner\": \"Bob\"}},\n"
        " {\"entity\": 3, \"part\": \"barrel\", \"of\": 1, \"link\": {\"parent\": 9}},\n"
        " {\"entity\": 4, \"prefab\": \"lost.prefab.json\", \"shop\": {\"rival\": 2, \"opened\": 1}}], \"score\": 1}";
    cog_world world = ecs_api->world_create();
    cog_world_recording recording = {};
    uint32_t pending_count = 0;
    for (;;) {
        cog_json in = open_text(text);
        recording = read_among_fields(world, &in);
        cog_json_string name;
        CHECK(cog_json_take_field(&in, &name) && cog_json_read_uint64(&in) == 1); // it reads on past the value
        CHECK(!cog_json_take_field(&in, &name) && cog_json_close(&in));
        if (recording.state != COG_RESOURCE_PENDING) break;
        CHECK(!recording.buffer.id && !recording.root_count);
        pending_count++;
        CHECK(platform_api->test_step());
    }
    CHECK(pending_count && recording.state == COG_RESOURCE_READY);
    CHECK(strstr(logged, "\"lost.prefab.json\": file not found\n"
                         "cog_world_read_json: line 3: link's \"parent\": no entity is numbered 9, so entity 3 is "
                         "dropped with all below it\n"
                         "cog_world_read_json: line 4: \"lost.prefab.json\" failed to load, or is no prefab: entity 4 "
                         "has what the file gives it alone\n"));
    CHECK_EQ_UINT(2, recording.root_count);
    ecs_api->world_set_time(world, 50);
    drain(world, recording.buffer);

    // The barrel is gone from the copy with its tip, and the base's rival with it; a copy's time is the drain's.
    char *whole = write_world(world, nullptr);
    CHECK_EQ_STR("[{\"entity\":1,\"link\":{\"parent\":null}},"
                 "{\"entity\":2,\"link\":{\"parent\":1},\"shop\":{\"paint\":null,\"sign\":null,\"owner\":\"Bob\","
                 "\"kind\":null,\"rival\":null,\"opened\":0}},"
                 "{\"entity\":3,\"shop\":{\"paint\":null,\"sign\":null,\"owner\":null,\"kind\":null,\"rival\":2,"
                 "\"opened\":1}}]", whole);
    core_api->free(whole);
}

TEST_CHILD(a_save_copies_a_prefab) {
    run(check_copied);
}

TEST(a_save_that_copies_a_prefab_in_waits_for_it_to_be_there) {
    CHECK_CHILD(a_save_copies_a_prefab);
}
