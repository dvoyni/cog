// Device loss (architecture.md, Resources, Device loss): what scene holds on the CPU stays as it was, a material, its
// bindings and a node's instance data, with no call from the game, while the embedded shader the material is made from
// is lost and requested again. Drawing again after a loss is #1568's.

#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <string.h>

#if TARGET_OS_OSX

#include "offscreen.h"

static const uint8_t tint[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

static void keeping_what_scene_holds(void) {
    cog_gfx_shader sprite = cog_gfx_shader_get("cog:shaders/sprite");
    cog_material material =
        cog_material_create(cog_new_resource_id(), &(cog_material_desc){.shader = sprite, .instance_size = 16});
    cog_gfx_texture texture = {cog_new_resource_id().id};
    cog_scene_material_set_binding(material, "atlas_texture", (cog_gfx_bind){.texture = texture}, "test");
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_node node = cog_node_create(scene, (cog_node){});
    cog_node_set_material(node, material);
    cog_node_set_material_instance_data(node, 0, COG_BYTES(tint));
    CHECK(settle_shader(sprite));

    cog_test_lose_device();
    CHECK(cog_test_step());
    // The embedded shader is lost with the device, and requested again.
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_shader_get_state(sprite));
    CHECK(settle_shader(sprite));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(sprite));

    CHECK_EQ_UINT(material.id, cog_node_get_material(node).id);
    CHECK_EQ_UINT(texture.id, cog_scene_material_binding(material, "atlas_texture", "test").texture.id);
    cog_bytes data = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(sizeof tint, data.size);
    CHECK(memcmp(data.ptr, tint, sizeof tint) == 0);
}

BODY(keeping_what_scene_holds)

TEST_CHILD(keeps_what_scene_holds) {
    run_offscreen(body_keeping_what_scene_holds);
}

TEST(a_material_its_bindings_and_a_nodes_instance_data_are_as_they_were_after_a_loss) {
    struct test_child child;
    SPAWN(keeps_what_scene_holds, &child);
    check_child(&child);
}

#endif
