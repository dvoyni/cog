// Prefabs copied into a prefab's file, each file a text here and the innermost one made in code by a loader of the
// test's own: what the file changes of a copy and of its parts, a copy of a copy, and what fails the load. A component
// is registered once per process and cog_test_run runs once, so each body is a child's.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

typedef struct parent_link {
    cog_entity parent;
} parent_link;

typedef struct gun {
    float range, heat;
    cog_entity tip, targets[2];
    char *label;
} gun;

static const cog_field link_fields[] = {COG_FIELD_PARENT(parent_link, parent)};
static const cog_field gun_fields[] = {
    COG_FIELD_FLOAT(gun, range),    COG_FIELD_FLOAT(gun, heat),        COG_FIELD_ENTITY(gun, tip),
    COG_FIELD_ENTITY(gun, targets), COG_FIELD_STRING_COPY(gun, label),
};
static const gun gun_default = {.range = 4, .heat = 1};
static const cog_entity none = {};

static cog_component link_component, gun_component, flag_component;

static cog_component register_component(const char *name, uint32_t size, const cog_component_desc *desc) {
    cog_component component = ecs_api->component_register(name, size);
    ecs_api->component_describe(component, desc);
    return component;
}

// ---- the innermost prefab

static cog_entity record(cog_command_buffer buffer, const char *name, cog_entity parent) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, &link_component, (const void *const[]){&(parent_link){parent}},
                                            1, &entity);
    ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

static void do_nothing(void *, cog_resource, cog_file_state, cog_bytes) {}

// A base with two barrels, each with a tip. The first barrel has a gun, which names its own tip, the base and the
// second barrel. Its load does not end: it reads a file that never comes, as a model's meshes may.
static void load_turret(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity base = record(buffer, "base", none);
    cog_entity barrel = record(buffer, "barrel", base);
    cog_entity tip = record(buffer, "tip", barrel);
    cog_entity second = record(buffer, "second", base);
    record(buffer, "tip", second);
    char label[] = "long";
    gun value = {.range = 6, .heat = 2, .tip = tip, .targets = {base, second}, .label = label};
    ecs_api->command_buffer_add(buffer, &barrel, 1, gun_component, &value);
    ecs_api->command_buffer_add(buffer, &barrel, 1, flag_component, nullptr);
    ecs_api->prefab_create(res, buffer, base);
    fs_api->resource_read(res, "never/mesh", do_nothing, nullptr);
}

static void load_data(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->data_create(res, (cog_bytes){"", 1});
}

// ---- the files

typedef struct text_file {
    const char *path, *text;
} text_file;

static const text_file *files;

static const char *get_text(const char *path) {
    for (const text_file *file = files; file->path; file++)
        if (strcmp(file->path, path) == 0) return file->text;
    return nullptr;
}

static void read_never(void *, cog_fs_request, const char *) {}

static char logged[1024];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads a file to its end, what is logged of it in logged.
static cog_prefab load(const char *id) {
    *logged = '\0';
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static int run_body(void *payload) {
    mount_text_files(get_text);
    static const cog_fs_reader never = {read_never, stat_text_file, list_text_files, release_text_file, nullptr};
    fs_api->mount_read_only(fs_api->create(&never, nullptr), "never", 0);
    ((void (*)(void))payload)();
    return 0;
}

// Runs checks over the files, whose last has no path.
static void run_with_files(const text_file *with, void (*checks)(void)) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    test_get_apis();
    link_component = register_component("link", sizeof(parent_link), &(cog_component_desc){link_fields, 1});
    gun_component = register_component("gun", sizeof(gun), &(cog_component_desc){
        .fields = gun_fields, .field_count = sizeof gun_fields / sizeof *gun_fields, .default_value = &gun_default});
    flag_component = register_component("flag", 0, &(cog_component_desc){});
    register_component("wide", 16000, &(cog_component_desc){});
    register_component("vast", 16000, &(cog_component_desc){});
    core_api->loader_register("*.turret", 0, load_turret, nullptr);
    core_api->loader_register("*.bytes", 0, load_data, nullptr);
    files = with;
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

static cog_entity find(cog_prefab prefab, cog_entity below, const char *name) {
    cog_entity found = ecs_api->prefab_find(prefab, below, name);
    test_check(found.index, __FILE__, __LINE__, name);
    return found;
}

static cog_entity parent_get(cog_prefab prefab, cog_entity entity) {
    const parent_link *linked = ecs_api->prefab_read(prefab, entity, link_component);
    return linked ? linked->parent : none;
}

// ---- what a file changes

// Two copies in a tower, the second below a part of the first. Of the first, the barrel's gun and flag, the second
// barrel and a tip change, a part standing before what it is below.
static const text_file tower_files[] = {
    {"tower.prefab.json",
     "[{\"entity\": 6, \"part\": \"tip\", \"of\": 5, \"gun\": {\"heat\": 8}},\n"
     " {\"entity\": 1, \"name\": \"tower\", \"gun\": {\"tip\": 4, \"targets\": [6, 2]}},\n"
     " {\"entity\": 2, \"prefab\": \"a.turret\", \"name\": \"left\", \"link\": {\"parent\": 1}},\n"
     " {\"entity\": 5, \"part\": \"second\", \"of\": 2, \"name\": \"spare\", \"link\": {}},\n"
     " {\"entity\": 4, \"part\": \"barrel\", \"of\": 2, \"flag\": null, \"gun\": {\"range\": 9, \"targets\": [1]}},\n"
     " {\"entity\": 3, \"prefab\": \"a.turret\", \"name\": \"right\", \"link\": {\"parent\": 6}, \"flag\": {}},\n"
     " {\"entity\": 7, \"name\": \"lamp\", \"link\": {\"parent\": 6}}]"},
    {},
};

static void check_tower(void) {
    cog_prefab tower = load("tower.prefab.json");
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(tower, false));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("a.turret"));

    cog_entity top = find(tower, none, "tower"), left = find(tower, top, "left"), right = find(tower, top, "right");
    cog_entity barrel = find(tower, left, "barrel"), spare = find(tower, left, "spare");
    cog_entity barrel_tip = find(tower, barrel, "tip"), spare_tip = find(tower, spare, "tip");
    CHECK(cog_entity_equal(top, parent_get(tower, left)));
    CHECK(cog_entity_equal(left, parent_get(tower, spare)));
    CHECK(cog_entity_equal(spare_tip, parent_get(tower, right)));
    CHECK(cog_entity_equal(spare_tip, parent_get(tower, find(tower, spare_tip, "lamp"))));

    // Only what is written changes. What the rest names, inside the copy, is the copy's.
    const gun *changed = ecs_api->prefab_read(tower, barrel, gun_component);
    CHECK(changed && changed->range == 9 && changed->heat == 2);
    CHECK(cog_entity_equal(barrel_tip, changed->tip));
    CHECK(cog_entity_equal(top, changed->targets[0]) && cog_entity_equal(spare, changed->targets[1]));
    CHECK_EQ_STR("long", changed->label);
    CHECK(!ecs_api->prefab_read(tower, barrel, flag_component));
    const gun *added = ecs_api->prefab_read(tower, spare_tip, gun_component);
    CHECK(added && added->range == 4 && added->heat == 8 && !added->label && !added->tip.index);
    const gun *own = ecs_api->prefab_read(tower, top, gun_component);
    CHECK(own && cog_entity_equal(barrel, own->tip));
    CHECK(cog_entity_equal(spare_tip, own->targets[0]) && cog_entity_equal(left, own->targets[1]));

    // The second copy is as the prefab is, but for its root.
    cog_entity right_barrel = find(tower, right, "barrel");
    const gun *kept = ecs_api->prefab_read(tower, right_barrel, gun_component);
    CHECK(kept && kept->range == 6 && cog_entity_equal(right, kept->targets[0]));
    CHECK(ecs_api->prefab_read(tower, right_barrel, flag_component));
    CHECK(ecs_api->prefab_read(tower, right, flag_component));
}

TEST_CHILD(a_file_changes_copies) {
    run_with_files(tower_files, check_tower);
}

TEST(a_prefabs_file_copies_others_in_and_changes_their_parts) {
    CHECK_CHILD(a_file_changes_copies);
}

// ---- a copy of a copy

// Each file's root is a copy, the middle one's of the turret and the outer one's of the middle, whose names, own
// entities and changes it has. What is written after a null goes over the default.
static const text_file nested_files[] = {
    {"outer.prefab.json", "[{\"entity\": 1, \"prefab\": \"middle.prefab.json\", \"gun\": {\"tip\": 3}},\n"
                          " {\"entity\": 2, \"part\": \"scope\", \"of\": 1, \"gun\": {\"heat\": 3}},\n"
                          " {\"entity\": 3, \"part\": \"barrel\", \"of\": 1, \"gun\": null, \"gun\": {\"heat\": 5}}]"},
    {"middle.prefab.json", "[{\"entity\": 1, \"prefab\": \"b.turret\", \"name\": \"middle\", \"gun\": {\"tip\": 2}},\n"
                           " {\"entity\": 2, \"name\": \"scope\", \"link\": {\"parent\": 3}, \"gun\": {\"tip\": 1}},\n"
                           " {\"entity\": 3, \"part\": \"barrel\", \"of\": 1}]"},
    {},
};

static void check_nested(void) {
    cog_prefab outer = load("outer.prefab.json");
    CHECK_EQ_STR("", logged);
    cog_entity root = find(outer, none, "middle"), barrel = find(outer, root, "barrel");
    cog_entity scope = find(outer, barrel, "scope");
    CHECK(cog_entity_equal(none, parent_get(outer, root)));
    CHECK(cog_entity_equal(barrel, ((const gun *)ecs_api->prefab_read(outer, root, gun_component))->tip));
    const gun *scoped = ecs_api->prefab_read(outer, scope, gun_component);
    CHECK(scoped && scoped->heat == 3 && cog_entity_equal(root, scoped->tip));
    const gun *anew = ecs_api->prefab_read(outer, barrel, gun_component);
    CHECK(anew && anew->range == 4 && anew->heat == 5 && !anew->tip.index && !anew->label);
}

TEST_CHILD(a_file_copies_a_copy) {
    run_with_files(nested_files, check_nested);
}

TEST(a_prefabs_files_root_may_be_a_copy_of_a_file_that_is_one) {
    CHECK_CHILD(a_file_copies_a_copy);
}

// ---- what a changed model breaks

// The turret has no scope, nor its lens, whose child goes with them; and "second", moved onto what is not there, goes
// with the tip the file does not number, from the copy too, whose barrel names it.
static const text_file broken_files[] = {
    {"broken.prefab.json",
     "[{\"entity\": 1, \"prefab\": \"d.turret\", \"gun\": {\"range\": 5, \"heat\": \"hot\", \"targets\": [2, 5]}},\n"
     " {\"entity\": 3, \"part\": \"lens\", \"of\": 2, \"gun\": {\"range\": \"far\"}},\n"
     " {\"entity\": 4, \"name\": \"glint\", \"link\": {\"parent\": 3}, \"gun\": {\"label\": \"own\"}},\n"
     " {\"entity\": 2,\n"
     "  \"part\": \"scope\", \"of\": 1, \"name\": \"scope\"},\n"
     " {\"entity\": 5, \"part\": \"second\", \"of\": 1, \"link\": {\"parent\": 77}},\n"
     " {\"entity\": 6, \"part\": \"barrel\", \"of\": 1, \"gun\": {\"range\": \"far\", \"heat\": 3}},\n"
     " {\"entity\": 7, \"prefab\": \"d.turret\", \"name\": \"copy\", \"link\": {\"parent\": 4}},\n"
     " {\"entity\": 8, \"part\": \"tip\", \"of\": 7, \"gun\": {}}]"},
    {"missing.prefab.json",
     "[{\"entity\": 1, \"gun\": {\"tip\": 4}},\n"
     " {\"entity\": 2, \"name\": \"bare\",\n"
     "  \"prefab\": \"d.bytes\", \"link\": {\"parent\": 1}, \"gun\": {\"heat\": 7}},\n"
     " {\"entity\": 3, \"name\": \"child\", \"link\": {\"parent\": 2}},\n"
     " {\"entity\": 4, \"part\": \"barrel\", \"of\": 2, \"gun\": {}},\n"
     " {\"entity\": 5, \"part\": \"tip\", \"of\": 4}]"},
    {},
};

static void check_broken(void) {
    cog_prefab broken = load("broken.prefab.json");
    CHECK_EQ_STR("broken.prefab.json: line 1: gun's \"heat\": expected a number\n"
                 "broken.prefab.json: line 5: no part \"scope\" is below entity 1, so entity 2 is dropped with all "
                 "below it\n"
                 "broken.prefab.json: line 6: link's \"parent\": no entity is numbered 77, so entity 5 is dropped with "
                 "all below it\n"
                 "broken.prefab.json: line 7: gun's \"range\": expected a number",
                 logged);
    cog_entity base = find(broken, none, "base"), barrel = find(broken, base, "barrel");
    CHECK(find(broken, barrel, "tip").index);
    static const char *const dropped[] = {"glint", "scope", "second", "copy"};
    for (int i = 0; i < 4; i++) CHECK(!ecs_api->prefab_find(broken, none, dropped[i]).index);
    const gun *own = ecs_api->prefab_read(broken, none, gun_component);
    CHECK(own && own->range == 5 && own->heat == 1 && !own->targets[0].index && !own->targets[1].index);
    // The copy's own value where the file's is wrong, and none where it names what is dropped.
    const gun *changed = ecs_api->prefab_read(broken, barrel, gun_component);
    CHECK(changed && changed->range == 6 && changed->heat == 3);
    CHECK(cog_entity_equal(base, changed->targets[0]) && !changed->targets[1].index);

    cog_prefab missing = load("missing.prefab.json");
    CHECK(strstr(logged, "missing.prefab.json: line 3: \"d.bytes\" failed to load, or is no prefab: entity 2 has what "
                         "the file gives it alone"));
    CHECK(!strstr(logged, "line 5")); // its parts are gone with it
    cog_entity bare = find(missing, none, "bare");
    CHECK(cog_entity_equal(bare, parent_get(missing, find(missing, bare, "child"))));
    const gun *given = ecs_api->prefab_read(missing, bare, gun_component);
    CHECK(given && given->range == 4 && given->heat == 7);
    CHECK(!((const gun *)ecs_api->prefab_read(missing, none, gun_component))->tip.index);
}

TEST_CHILD(a_file_copies_a_changed_model) {
    run_with_files(broken_files, check_broken);
}

TEST(what_a_changed_model_lacks_is_warned_of_once_and_left_out_of_the_file_that_copies_it) {
    CHECK_CHILD(a_file_copies_a_changed_model);
}

// ---- what fails

#define TURRET "{\"entity\": 1, \"prefab\": \"c.turret\"}"

static const text_file wrong_files[] = {
    {"2.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"tip\", \"of\": 3}]"},
    {"3.prefab.json", "[{\"entity\": 1},\n {\"entity\": 2, \"part\": \"tip\", \"of\": 1}]"},
    {"4.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"tip\", \"of\": 3},"
                      "\n {\"entity\": 3, \"part\": \"barrel\", \"of\": 2}]"},
    {"5.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"tip\"}]"},
    {"6.prefab.json", "[{\"entity\": 1, \"prefab\": \"c.turret\", \"part\": \"tip\", \"of\": 1}]"},
    {"7.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"tip\", \"of\": 1},"
                      "\n {\"entity\": 3, \"part\": \"tip\", \"of\": 1}]"},
    {"8.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"tip\", \"of\": 1, \"link\": null}]"},
    {"9.prefab.json", "[" TURRET ",\n {\"entity\": 2, \"part\": \"barrel\", \"of\": 1, \"wide\": {}, \"vast\": {}}]"},
    {"10.prefab.json", "[{\"entity\": 1, \"prefab\": \"c.turret\", \"link\": {\"parent\": 2}},"
                       "\n {\"entity\": 2, \"part\": \"tip\", \"of\": 1}]"},
    {"11.prefab.json", "[{\"entity\": 1, \"prefab\": \"12.prefab.json\"}]"},
    {"12.prefab.json", "[{\"entity\": 1, \"prefab\": \"11.prefab.json\"}]"},
    {},
};

static const char *const wrong_messages[] = {
    "line 2: no entity is numbered 3",
    "line 2: entity 1 is no copy of a prefab, nor a part of one",
    "line 2: entity 2 is a part of itself: their \"of\" go round",
    "line 2: \"part\" and \"of\" go together",
    "line 1: an entity is a copy, \"prefab\", or a \"part\" of one",
    "line 3: entities 2 and 3 are the same part",
    "line 2: entity 2 has no parent, as entity 1 has none: a prefab has one root",
    "line 2: entity 2's components are more than a chunk holds",
    "line 1: every entity has a parent: a prefab has one root",
};
constexpr uint32_t wrong_count = sizeof wrong_messages / sizeof *wrong_messages;

static void check_wrong(void) {
    char expected[256];
    for (uint32_t i = 0; i < wrong_count; i++) {
        CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(load(wrong_files[i].path), false));
        snprintf(expected, sizeof expected, "\"%s\": %s", wrong_files[i].path, wrong_messages[i]);
        CHECK(strstr(logged, expected));
    }
    // The one loaded second would close the cycle and fails, and the other, which copies it in, loads without it.
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(load("11.prefab.json"), false));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("12.prefab.json"));
    CHECK_EQ_STR("\"12.prefab.json\": depending on \"11.prefab.json\" would close a cycle: \"12.prefab.json\" -> "
                 "\"11.prefab.json\" -> \"12.prefab.json\"\n"
                 "11.prefab.json: line 1: \"12.prefab.json\" failed to load, or is no prefab: entity 1 has what the "
                 "file gives it alone",
                 logged);
}

TEST_CHILD(a_file_copies_wrongly) {
    run_with_files(wrong_files, check_wrong);
}

TEST(a_prefabs_file_that_copies_wrongly_fails_with_the_line_and_so_does_one_that_closes_a_cycle) {
    CHECK_CHILD(a_file_copies_wrongly);
}
