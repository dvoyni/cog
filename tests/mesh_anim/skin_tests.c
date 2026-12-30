// Skins made in code and by a loader, and refused (architecture.md, Skeletal animation, Skins), on headless. Each body
// is a child's, as skeleton_tests.c's are. What they do to a mesh is in builtin/draw_tests.c.

#include "characters.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static const cog_joint body[] = {
    {"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{1, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

static cog_skin create_skin(cog_skeleton skeleton, const cog_skin_joint *joints, uint32_t count) {
    return skeletal_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, joints, count});
}

static void check_refused(const char *expected, cog_skeleton skeleton, const cog_skin_joint *joints, uint32_t count) {
    CHECK(!create_skin(skeleton, joints, count).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_skins) {
    compose();
#define CREATE "skeletal_anim_api->skin_create: "
    const cog_skeleton skeleton = create_skeleton(body, 2);
    check_refused(CREATE "desc->skeleton is 0", (cog_skeleton){}, (const cog_skin_joint[]){{"arm"}}, 1);
    check_refused(CREATE "desc has no joint", skeleton, nullptr, 0);
    check_refused(CREATE "joints[1] has no name", skeleton, (const cog_skin_joint[]){{"arm"}, {""}}, 2);
    skeletal_anim_api->skeleton_destroy(skeleton);
    char expected[128];
    snprintf(expected, sizeof expected, CREATE "resource 0x%016llx is stale", (unsigned long long)skeleton.id);
    check_refused(expected, skeleton, (const cog_skin_joint[]){{"arm"}}, 1);
#undef CREATE
}

TEST(a_skin_of_no_skeleton_or_no_joint_is_refused_by_a_message_that_says_so) {
    CHECK_CHILD_PASSED(refuses_skins);
}

// ---- by their ids

static void load_bones(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){body, 2});
}

// A game's own files of skins: each has the joint that the file's text names, of the skeleton in "hero.bones", which it
// is the first to ask for.
static void load_skin(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    char name[16];
    snprintf(name, sizeof name, "%.*s", (int)file.size, (const char *)file.ptr);
    const cog_skin_joint joint = {name, cog_mat4_identity(), {}};
    skeletal_anim_api->skin_create(res, &(cog_skin_desc){skeletal_anim_api->skeleton_get("hero.bones"), &joint, 1});
}

static const char *get_text(const char *path) {
    if (strcmp(path, "hero.bones") == 0) return "bones";
    if (strcmp(path, "hero.skin") == 0) return "arm";
    if (strcmp(path, "cat.skin") == 0) return "tail";
    if (strcmp(path, "hero.prefab.json") == 0) return "[{\"entity\": 1, \"cog_skin\": {\"id\": \"hero.skin\"}}]";
    return nullptr;
}

static void check_loaded(void) {
    mount_text_files(get_text);
    core_api->loader_register("*.bones", COG_LOADER_READ_FILE, load_bones, nullptr);
    core_api->loader_register("*.skin", COG_LOADER_READ_FILE, load_skin, nullptr);
    const cog_prefab prefab = ecs_api->prefab_get("hero.prefab.json");
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_skin skin = skeletal_anim_api->skin_get("hero.skin");
    const cog_skin *held = ecs_api->prefab_read(prefab, (cog_entity){}, skeletal_anim_api->skin_component());
    CHECK(held && held->id == skin.id);
    while (core_api->get_resource_state("hero.skin") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK(core_api->get_resource_state("hero.skin") == COG_RESOURCE_READY);
    CHECK_EQ_STR("", logged);

    CHECK(skeletal_anim_api->skin_get("cat.skin").id);
    while (core_api->get_resource_state("cat.skin") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK(core_api->get_resource_state("cat.skin") == COG_RESOURCE_FAILED);
    CHECK_EQ_STR("\"cat.skin\": skin: its skeleton has no joint \"tail\"", logged);
}

TEST_CHILD(loads_skins) {
    compose();
    cog_prefab_loader_register();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)check_loaded));
}

TEST(a_skin_waits_for_its_skeleton_and_fails_for_a_joint_that_is_not_there_and_a_prefabs_file_names_it) {
    CHECK_CHILD_PASSED(loads_skins);
}
