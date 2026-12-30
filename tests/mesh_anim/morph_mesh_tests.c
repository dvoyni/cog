// Meshes with morph targets made in code (architecture.md, Morph targets, A mesh with targets made in code), on
// headless: what mesh_anim_api->morph_mesh_create refuses, with the target it names, and what scene does with what it
// makes.

#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

static const float corners[3][6] = {{0, 0, 0, 0, 0, 1}, {1, 0, 0, 0, 0, 1}, {0, 1, 0, 0, 0, 1}};
static const cog_mesh_layout with_normals = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}};
// The same vertices, their second attribute a colour.
static const cog_mesh_layout without_normals = {{[0] = COG_GFX_VERTEX_FLOAT32X3, [4] = COG_GFX_VERTEX_FLOAT32X3}};
static const cog_vec3 moves[3] = {{0, 1, 0}};

static cog_mesh make(cog_mesh_layout layout, const cog_morph_target *targets, uint32_t count) {
    return mesh_anim_api->morph_mesh_create(core_api->new_resource_id(), layout, COG_BYTES(corners), (cog_bytes){},
                                            targets, count);
}

#define CHECK_REFUSED(why, layout, count, ...)                                                                         \
    do {                                                                                                               \
        CHECK_EQ_UINT(0, make(layout, (const cog_morph_target[]){__VA_ARGS__}, count).id);                             \
        CHECK_EQ_STR("mesh_anim_api->morph_mesh_create: " why, core_api->get_last_error());                            \
    } while (0)

static void refuse(void) {
    const cog_bytes moved = COG_BYTES(moves), two = {moves, 2 * sizeof *moves};
    const cog_vec3 endless[3] = {[1] = {0, -INFINITY, 0}}, unknown[3] = {[2] = {NAN, 0, 0}};
    CHECK_REFUSED("target \"Smile\": positions.size is 24, not a cog_vec3 for each of the mesh's 3 vertices",
                  with_normals, 2, {"Blink", moved}, {"Smile", two});
    CHECK_REFUSED("target \"target/0\": normals.size is 24, not a cog_vec3 for each of the mesh's 3 vertices",
                  with_normals, 1, {nullptr, moved, two});
    CHECK_REFUSED("target \"Smile\" has normals, and the mesh has none", without_normals, 1, {"Smile", {}, moved});
    CHECK_REFUSED("two targets are named \"Smile\", targets[0] and [2]", with_normals, 3, {"Smile"}, {"Blink"},
                  {"Smile"});
    CHECK_REFUSED("two targets are named \"target/1\", targets[0] and [1]", with_normals, 2, {"target/1"}, {nullptr});
    CHECK_REFUSED("target \"Smile\": positions has a number that is not finite", with_normals, 1,
                  {"Smile", COG_BYTES(endless)});
    CHECK_REFUSED("target \"Smile\": normals has a number that is not finite", with_normals, 1,
                  {"Smile", moved, COG_BYTES(unknown)});
    CHECK_REFUSED("target \"Smile\": its weight is not a finite number", with_normals, 1, {"Smile", moved, {}, NAN});

    static cog_morph_target many[COG_MORPH_MAX_TARGETS + 1];
    CHECK_EQ_UINT(0, make(with_normals, many, COG_MORPH_MAX_TARGETS + 1).id);
    CHECK_EQ_STR("mesh_anim_api->morph_mesh_create: 257 targets, more than the 256 a mesh may have",
                 core_api->get_last_error());
    CHECK(make(with_normals, many, COG_MORPH_MAX_TARGETS).id);
    const size_t size = (64 * 65535 + 1) * 4;
    void *vertices = core_api->alloc(size); // refused before one is read
    CHECK_EQ_UINT(0, mesh_anim_api->morph_mesh_create(core_api->new_resource_id(),
                                                      (cog_mesh_layout){{COG_GFX_VERTEX_UNORM8X4}},
                                                      (cog_bytes){vertices, size}, (cog_bytes){}, many, 1)
                         .id);
    core_api->free(vertices);
    CHECK_EQ_STR("mesh_anim_api->morph_mesh_create: 4194241 vertices, more than the 4194240 a mesh with "
                 "targets may have",
                 core_api->get_last_error());
}

TEST_CHILD(refuses) {
    compose();
    refuse();
}

TEST(targets_that_do_not_fit_their_mesh_are_refused_by_name) {
    struct test_child child;
    SPAWN(refuses, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

static void use(void) {
    const cog_morph_target smile = {"Smile", COG_BYTES(moves), COG_BYTES(moves), 1};
    const cog_mesh mesh = make(with_normals, &smile, 1), plain = make(with_normals, nullptr, 0);
    while (!scene_api->mesh_get_extra(mesh)) CHECK(platform_api->test_step());
    // Its own box, whatever its targets do.
    CHECK_EQ_FLOAT(1, scene_api->mesh_get_bounds(mesh).max.y, 0);
    CHECK(!scene_api->mesh_get_extra(plain));
    scene_api->mesh_update(plain, COG_BYTES(corners), (cog_bytes){});
    CHECK_EQ_STR("", core_api->get_last_error());
    scene_api->mesh_update(mesh, COG_BYTES(corners), (cog_bytes){});
    CHECK_EQ_STR("scene_api->mesh_update: made with an extra, it takes no update: make a new one",
                 core_api->get_last_error());
    scene_api->mesh_destroy(mesh);
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK(!scene_api->mesh_get_extra(mesh));
}

TEST_CHILD(uses) {
    compose();
    run_stepping(0, use);
}

TEST(a_mesh_with_targets_takes_no_update_and_goes_as_any_and_one_with_none_is_plain) {
    struct test_child child;
    SPAWN(uses, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
