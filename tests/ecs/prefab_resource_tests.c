// What a prefab's file names: resources and prefabs by their ids, strings, and a resource written in place by a form of
// the test's own, made, read back, unloaded and loaded again, changed on a part of a copy, and written as such a file,
// each file a text here. A component is registered once per process and cog_test_run runs once, so each body is a
// child's.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

// ---- resources of the test's own: sounds got by their ids, and posters made from a paint, a title and a size

typedef struct sound { uint64_t id; } sound;
typedef struct poster { uint64_t id; } poster;

typedef struct poster_source {
    sound paint;
    const char *title;
    float size;
} poster_source;

typedef struct made_poster {
    poster_source source;
    char title[32]; // which source's is
} made_poster;

static uint32_t poster_count, posters_made;

static void drop_sound(void *) {}

static void destroy_poster(void *object) {
    poster_count--;
    core_api->free(object);
}

static const cog_resource_type sound_type = {"sound", drop_sound};
static const cog_resource_type poster_type = {"poster", destroy_poster};

// "*.sound" is ready, "*.slow" never, "*.bad" fails, and "*.kit" has two of its own.
static void load_sound(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    static char object;
    const char *extension = strrchr(id, '.');
    if (strcmp(extension, ".bad") == 0) {
        core_api->resource_fail(res, "it is bad");
        return;
    }
    cog_resource_state state = strcmp(extension, ".slow") == 0 ? COG_RESOURCE_PENDING : COG_RESOURCE_READY;
    if (strcmp(extension, ".kit") == 0) res = core_api->resource_id("drums.kit#sound/1");
    core_api->resource_put(res, &sound_type, &object, state, "load_sound");
}

static bool make_poster(void *payload, cog_resource res, const void *value) {
    const poster_source *source = value;
    if (!source->title) {
        core_api->fail_at_call(payload, "no title");
        return false;
    }
    made_poster *made = core_api->alloc_zero(sizeof *made);
    made->source = *source;
    made->source.title = made->title;
    snprintf(made->title, sizeof made->title, "%s", source->title);
    poster_count++;
    posters_made++;
    return core_api->resource_put(res, &poster_type, made, COG_RESOURCE_READY, "make_poster");
}

static bool read_poster(void *, uint64_t resource, void *value) {
    const made_poster *made = core_api->resource_object(resource, &poster_type, "read_poster", nullptr, nullptr);
    if (made) *(poster_source *)value = made->source;
    return made;
}

static const cog_field poster_fields[] = {
    COG_FIELD_RESOURCE(poster_source, paint),
    COG_FIELD_STRING_REF(poster_source, title),
    COG_FIELD_FLOAT(poster_source, size),
};
static const cog_resource_form poster_form = {"poster", poster_fields, 3, sizeof(poster_source), "make_poster",
                                              make_poster, read_poster};

// ---- the components

typedef struct shop {
    sound sounds[2];
    cog_prefab goods;
    const char *kind;
    char *name;
    poster posters[2];
} shop;

static const cog_field shop_fields[] = {
    COG_FIELD_RESOURCE(shop, sounds),
    COG_FIELD_PREFAB(shop, goods),
    COG_FIELD_STRING_REF(shop, kind),
    COG_FIELD_STRING_COPY(shop, name),
    COG_FIELD_RESOURCE_FORM(shop, posters, &poster_form),
};
static const shop shop_default = {.kind = "small", .name = "nameless"};

typedef struct parent_link { cog_entity parent; } parent_link;

static const cog_field link_fields[] = {COG_FIELD_PARENT(parent_link, parent)};

static cog_component shop_component;

static void register_components(void) {
    cog_component link_component = ecs_api->component_register("link", sizeof(parent_link));
    CHECK(ecs_api->component_describe(link_component, &(cog_component_desc){link_fields, 1}));
    shop_component = ecs_api->component_register("shop", sizeof(shop));
    CHECK(ecs_api->component_describe(shop_component, &(cog_component_desc){
        .fields = shop_fields, .field_count = 5, .default_value = &shop_default}));
}

// ---- the file

static const char *file_text, *inner_text; // the file loaded, and the one it copies in, "inner.prefab.json"

static const char *get_text(const char *path) {
    return strcmp(path, "inner.prefab.json") == 0 ? inner_text : file_text;
}

static char logged[1024];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads text to its end as a file of that id.
static cog_prefab load(const char *id, const char *text) {
    file_text = text;
    *logged = '\0';
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static const shop *shop_get(cog_prefab prefab) {
    return ecs_api->prefab_read(prefab, (cog_entity){}, shop_component);
}

static int run_body(void *payload) {
    mount_text_files(get_text);
    ((void (*)(void))payload)();
    return 0;
}

static void run(void (*checks)(void)) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    test_get_apis();
    register_components();
    core_api->on_log(keep_log, nullptr);
    const char *const patterns[] = {"*.sound", "*.slow", "*.bad", "*.kit"};
    for (int i = 0; i < 4; i++) core_api->loader_register(patterns[i], 0, load_sound, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

#define CHECK_CHILD(name)                                                                                              \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- by ids

static void check_named(void) {
    cog_prefab prefab = load("shop.prefab.json",
        "[{\"entity\": 1, \"shop\": {\"sounds\": [\"b\\u0065ll.sound\", null], \"goods\": \"goods.prefab.json\"}}]");
    CHECK_EQ_STR("", logged);
    const shop *read = shop_get(prefab);
    CHECK(read);
    CHECK_EQ_STR("bell.sound", core_api->resource_id_of(read->sounds[0].id));
    CHECK(!read->sounds[1].id);
    CHECK_EQ_STR("goods.prefab.json", core_api->resource_id_of(read->goods.id));
    while (core_api->get_resource_state("bell.sound") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("bell.sound"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("goods.prefab.json")); // not loaded
    // The prefab's, and no one else's.
    core_api->resources_unload((const char *const[]){"shop.prefab.json"}, 1);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("bell.sound"));

    // One pending, one that fails, and one of a container's.
    prefab = load("waiting.prefab.json",
                  "[{\"entity\": 1, \"shop\": {\"sounds\": [\"song.slow\", \"noise.bad\"]}}]");
    while (core_api->get_resource_state("noise.bad") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_STR("\"noise.bad\": it is bad", logged);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("song.slow"));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK(shop_get(prefab)->sounds[1].id);
    prefab = load("band.prefab.json", "[{\"entity\": 1, \"shop\": {\"sounds\": [\"drums.kit#sound/1\"]}}]");
    CHECK_EQ_STR("", logged);
    while (core_api->get_resource_state("drums.kit") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK(core_api->resource_object(shop_get(prefab)->sounds[0].id, &sound_type, "test", nullptr, nullptr));
}

TEST_CHILD(a_file_names_resources) {
    run(check_named);
}

TEST(a_prefabs_file_loads_the_resources_it_names_and_not_the_prefabs) {
    CHECK_CHILD(a_file_names_resources);
}

// Neither waits for the other, which each only names.
static void check_named_mutually(void) {
    cog_prefab left = load("left.prefab.json", "[{\"entity\": 1, \"shop\": {\"goods\": \"right.prefab.json\"}}]");
    cog_prefab right = load("right.prefab.json", "[{\"entity\": 1, \"shop\": {\"goods\": \"left.prefab.json\"}}]");
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(left, false));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(right, false));
    CHECK(shop_get(left)->goods.id == right.id && shop_get(right)->goods.id == left.id);
}

TEST_CHILD(files_name_each_other) {
    run(check_named_mutually);
}

TEST(two_prefabs_files_that_name_each_other_by_a_field_load) {
    CHECK_CHILD(files_name_each_other);
}

// ---- strings

static void check_strings(void) {
    cog_prefab prefab = load("shop.prefab.json",
        "[{\"entity\": 1, \"shop\": {\"kind\": \"bak\\u0065ry\", \"name\": \"First\", \"name\": \"Ann's\"}}]");
    CHECK_EQ_STR("", logged);
    const shop *read = shop_get(prefab);
    CHECK(read && read->kind == core_api->string_keep("bakery"));
    CHECK_EQ_STR("Ann's", read->name);

    cog_world world = ecs_api->world_create();
    cog_entity roots[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 2, .roots = roots}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    const shop *first = ecs_api->entity_read(world, roots[0], shop_component);
    const shop *second = ecs_api->entity_read(world, roots[1], shop_component);
    CHECK(first->kind == read->kind && first->name != second->name && first->name != read->name);
    CHECK_EQ_STR("Ann's", second->name);
    ecs_api->world_destroy(world);

    read = shop_get(load("null.prefab.json", "[{\"entity\": 1, \"shop\": {\"kind\": null, \"name\": null}}]"));
    CHECK(read && !read->kind && !read->name);
    read = shop_get(load("default.prefab.json", "[{\"entity\": 1, \"shop\": {}}]"));
    CHECK(read);
    CHECK_EQ_STR("nameless", read->name);
}

TEST_CHILD(a_file_gives_strings) {
    run(check_strings);
}

TEST(a_prefabs_file_keeps_a_shared_string_and_copies_an_entitys_own) {
    CHECK_CHILD(a_file_gives_strings);
}

// ---- in place

static const char posters_text[] =
    "[{\"entity\": 1, \"name\": \"door\", \"shop\": {\"posters\": [{\"paint\": \"red.sound\", \"title\": \"S\\u0061le\","
    " \"size\": 2}, {\"title\": \"Open\"}]}}]";

static void check_in_place(void) {
    cog_prefab prefab = load("shop.prefab.json", posters_text);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(2, poster_count);
    const shop *read = shop_get(prefab);
    CHECK(read);
    CHECK_EQ_STR("shop.prefab.json#poster/0", core_api->resource_id_of(read->posters[0].id));
    CHECK_EQ_STR("shop.prefab.json#poster/1", core_api->resource_id_of(read->posters[1].id));
    CHECK(core_api->get_resource_state("red.sound") != COG_RESOURCE_FAILED);

    // Read back by the form the component's description gives, as what writes files does.
    cog_component_desc desc;
    CHECK(ecs_api->component_get_desc(shop_component, &desc));
    const cog_resource_form *form = desc.fields[4].form;
    poster_source source = {};
    CHECK(form->read(form->payload, read->posters[0].id, &source));
    CHECK_EQ_STR("red.sound", core_api->resource_id_of(source.paint.id));
    CHECK_EQ_STR("Sale", source.title);
    CHECK_EQ_FLOAT(2, source.size, 0);

    // Another file names it by its id, which loads that file.
    const shop *other = shop_get(load("other.prefab.json",
        "[{\"entity\": 1, \"shop\": {\"posters\": [\"shop.prefab.json#poster/1\"]}}]"));
    CHECK(other && other->posters[0].id == read->posters[1].id);

    // Loaded again, after a poster is lost with the device, into the same handles.
    cog_entity door = ecs_api->prefab_find(prefab, (cog_entity){}, "door");
    uint64_t lost = read->posters[0].id;
    file_text = posters_text;
    core_api->resource_lost(lost, core_api->resource_object(lost, &poster_type, "test", nullptr, nullptr));
    core_api->resource_reload_lost();
    while (core_api->get_resource_state("shop.prefab.json") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(4, posters_made);
    CHECK_EQ_UINT(2, poster_count);
    CHECK(shop_get(prefab) == read && ecs_api->prefab_read(prefab, door, shop_component) == read);
    CHECK(form->read(form->payload, read->posters[0].id, &source));
    CHECK_EQ_STR("Sale", source.title);

    core_api->resources_unload((const char *const[]){"other.prefab.json", "shop.prefab.json"}, 2);
    CHECK_EQ_UINT(0, poster_count);
    CHECK(!form->read(form->payload, lost, &source));
}

TEST_CHILD(a_file_makes_resources) {
    run(check_in_place);
}

TEST(a_prefabs_file_makes_a_resource_written_in_place_under_its_own_id) {
    CHECK_CHILD(a_file_makes_resources);
}

// ---- a part of a copy

// The outer file, read again once the inner one is there, makes its one poster once, and leaves the inner one its own.
static void check_changed_part(void) {
    inner_text = "[{\"entity\": 1, \"shop\": {\"name\": \"root\"}},\n"
                 " {\"entity\": 2, \"name\": \"stall\", \"link\": {\"parent\": 1}, \"shop\": {\"kind\": \"fruit\","
                 " \"name\": \"Ann's\", \"posters\": [{\"title\": \"Pears\"}, {\"title\": \"Plums\"}]}}]";
    cog_prefab outer = load("outer.prefab.json",
        "[{\"entity\": 1, \"prefab\": \"inner.prefab.json\"},\n"
        " {\"entity\": 2, \"part\": \"stall\", \"of\": 1, \"shop\": {\"name\": \"Bob's\", \"posters\": [{\"title\": \"Figs\"}]}}]");
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(3, posters_made);
    cog_prefab inner = ecs_api->prefab_get("inner.prefab.json");
    const shop *changed = ecs_api->prefab_read(outer, ecs_api->prefab_find(outer, (cog_entity){}, "stall"),
                                               shop_component);
    const shop *kept = ecs_api->prefab_read(inner, ecs_api->prefab_find(inner, (cog_entity){}, "stall"),
                                            shop_component);
    CHECK(changed && kept);
    CHECK_EQ_STR("Bob's", changed->name);
    CHECK_EQ_STR("Ann's", kept->name);
    CHECK_EQ_STR("root", shop_get(outer)->name);
    CHECK(changed->kind == kept->kind && changed->posters[1].id == kept->posters[1].id);
    CHECK_EQ_STR("outer.prefab.json#poster/0", core_api->resource_id_of(changed->posters[0].id));
    poster_source source = {};
    CHECK(read_poster(nullptr, changed->posters[0].id, &source));
    CHECK_EQ_STR("Figs", source.title);
    CHECK(read_poster(nullptr, kept->posters[0].id, &source));
    CHECK_EQ_STR("Pears", source.title);

    core_api->resources_unload((const char *const[]){"outer.prefab.json", "inner.prefab.json"}, 2);
    CHECK_EQ_UINT(0, poster_count);
}

TEST_CHILD(a_file_changes_a_part) {
    run(check_changed_part);
}

TEST(a_prefabs_file_changes_a_parts_string_and_resource_in_place_and_not_the_prefab_inside) {
    CHECK_CHILD(a_file_changes_a_part);
}

// ---- written

// A sound and a poster made in code have no id: the one is lost, and the other written in place, as is one of a file's.
static void check_written(void) {
    static char object;
    cog_prefab file = load("shop.prefab.json", posters_text);
    cog_resource loose = core_api->new_resource_id(), poster_res = core_api->new_resource_id();
    CHECK(core_api->resource_put(loose, &sound_type, &object, COG_RESOURCE_READY, "test"));
    CHECK(make_poster("make_poster", poster_res, &(poster_source){.title = "Say \"hi\"", .size = 0.5f}));
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root;
    ecs_api->command_buffer_create_entities(buffer, 1, &shop_component, (const void *const[]){&(shop){
        .sounds = {{core_api->resource_id("bell.sound").id}, {loose.id}},
        .goods = {core_api->resource_id("goods.prefab.json").id},
        .name = "Ann's", .posters = {{poster_res.id}, shop_get(file)->posters[0]}}}, 1, &root);
    cog_prefab made = ecs_api->prefab_create(core_api->new_resource_id(), buffer, root);

    char *text = cog_prefab_serialize(made);
    CHECK_EQ_STR("cog_prefab_serialize: entity 1: shop's \"sounds\" is a resource with no id, written as null", logged);
    CHECK_EQ_STR("[\n"
                 "  {\"entity\": 1,\n"
                 "   \"shop\": {\"sounds\": [\"bell.sound\", null], \"goods\": \"goods.prefab.json\", \"kind\": null, \"name\": \"Ann's\",\n"
                 "    \"posters\": [{\"paint\": null, \"title\": \"Say \\\"hi\\\"\", \"size\": 0.5},"
                 " {\"paint\": \"red.sound\", \"title\": \"Sale\", \"size\": 2}]}}\n"
                 "]\n", text);
    cog_prefab again = load("again.prefab.json", text);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_STR("again.prefab.json#poster/1", core_api->resource_id_of(shop_get(again)->posters[1].id));
    char *same = cog_prefab_serialize(again);
    CHECK_EQ_STR(text, same);
    core_api->free(same);
    core_api->free(text);

    CHECK_EQ_STR("", logged);
    CHECK(!cog_prefab_serialize((cog_prefab){core_api->resource_id("goods.prefab.json").id}));
    CHECK_EQ_STR("cog_prefab_serialize: \"goods.prefab.json\" is not loaded, or failed", logged);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("goods.prefab.json")); // and starts no load
    CHECK(!cog_prefab_serialize((cog_prefab){}));
}

TEST_CHILD(a_prefab_of_resources_is_written) {
    run(check_written);
}

TEST(a_prefab_is_written_with_its_resources_by_their_ids_or_in_place) {
    CHECK_CHILD(a_prefab_of_resources_is_written);
}

// ---- what is wrong and skipped

static void check_skipped(void) {
    const shop *read = shop_get(load("shop.prefab.json",
        "[{\"entity\": 1, \"shop\": {\"sounds\": [1, \"bell.sound\"], \"goods\": 2,\n"
        " \"kind\": false, \"name\": \"\\u0000\",\n"
        " \"posters\": [5, {\"title\": \"Open\", \"size\": \"big\",\n"
        "  \"frame\": 1, \"paint\": \"red.sound\"}]}}]"));
    CHECK_EQ_STR("shop.prefab.json: line 1: shop's \"sounds\": expected a string\n"
                 "shop.prefab.json: line 1: shop's \"goods\": expected a string\n"
                 "shop.prefab.json: line 2: shop's \"kind\": expected a string\n"
                 "shop.prefab.json: line 2: shop's \"name\": a string holds \\u0000 or half a surrogate pair\n"
                 "shop.prefab.json: line 3: shop's \"posters\": expected a string\n"
                 "shop.prefab.json: line 3: shop's \"size\": expected a number\n"
                 "shop.prefab.json: line 4: shop has no field \"frame\"",
                 logged);
    CHECK(read && !read->sounds[0].id && !read->goods.id && !read->posters[0].id);
    CHECK_EQ_STR("bell.sound", core_api->resource_id_of(read->sounds[1].id));
    CHECK_EQ_STR("small", read->kind);
    CHECK_EQ_STR("nameless", read->name);
    poster_source source = {};
    CHECK(read_poster(nullptr, read->posters[1].id, &source));
    CHECK_EQ_STR("Open", source.title);
    CHECK(source.size == 0 && source.paint.id);
}

TEST_CHILD(a_file_gives_wrong_values) {
    run(check_skipped);
}

TEST(a_prefabs_files_wrong_resource_string_and_part_of_a_form_are_skipped_alone) {
    CHECK_CHILD(a_file_gives_wrong_values);
}

// ---- what fails

static void check_wrong(void) {
    static const char *const wrong[][2] = {
        {"{\"sounds\": [{}]}", "shop's \"sounds\" is written in place, but it takes an id alone"},
        // The first of the two is made, and goes with the load.
        {"{\"posters\": [{\"title\": \"Open\"},\n {\"size\": 1}]}", "shop's \"posters\" makes no poster"},
    };
    for (uint32_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        char id[32], text[256], expected[256];
        snprintf(id, sizeof id, "%u.prefab.json", i);
        snprintf(text, sizeof text, "[{\"entity\": 1,\n\"shop\": %s}]", wrong[i][0]);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(load(id, text), false));
        snprintf(expected, sizeof expected, "%s\"%s\": line %d: %s", i == 1 ? "make_poster: no title\n" : "", id,
                 i == 1 ? 3 : 2, wrong[i][1]);
        CHECK_EQ_STR(expected, logged);
        CHECK_EQ_UINT(0, poster_count);
    }
    CHECK_EQ_UINT(1, posters_made);

    // Itself, which it would wait for.
    cog_prefab prefab = load("self.prefab.json",
                             "[{\"entity\": 1, \"shop\": {\"sounds\": [\"self.prefab.json\"]}}]");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
    CHECK(strstr(logged, "would close a cycle"));
}

TEST_CHILD(a_file_names_wrong_resources) {
    run(check_wrong);
}

TEST(a_prefabs_file_whose_resource_cannot_be_read_fails_and_leaves_none_made) {
    CHECK_CHILD(a_file_names_wrong_resources);
}

static cog_entity read_no_entity(void *, cog_json *) {
    return (cog_entity){};
}

static void take_no_warning(void *, cog_json *, const char *) {}

TEST_CHILD(a_form_is_read_outside_a_loader) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    test_get_apis();
    register_components();
    static const char text[] = "{\"posters\": [{\"title\": \"Open\"}]}";
    cog_json in = cog_json_open((cog_bytes){text, sizeof text - 1});
    shop value = {};
    cog_component_reading reading = {.read_entity = read_no_entity, .warn = take_no_warning};
    CHECK(cog_component_read_json(shop_component, &in, &value, &reading));
    CHECK(!cog_json_close(&in));
    CHECK_EQ_STR("line 1: shop's \"posters\" is written in place, but no id is being loaded", in.problem);
    CHECK_EQ_UINT(0, posters_made);
}

TEST(a_resource_in_place_is_made_only_as_an_id_is_loaded) {
    CHECK_CHILD(a_form_is_read_outside_a_loader);
}
