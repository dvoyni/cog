// Scene's components: registered before main() at their public ids, names and sizes, then its private one, so the
// game's take the ids after them. The test of the game's first ids runs in a child process, where nothing else has registered.

#include "test.h"

#include "cog.h"

TEST_CHILD(registers_two_components) {
    cog_component first = cog_component_register("first", 12);
    cog_component second = cog_component_register("second", 0);
    // After scene's private SCENE_ENTITY, at COG_CLIP + 1.
    CHECK_EQ_UINT(COG_CLIP + 2, first);
    CHECK_EQ_UINT(COG_CLIP + 3, second);
}

TEST(the_game_s_first_components_take_consecutive_ids_after_scene_s) {
    struct test_child child;
    SPAWN(registers_two_components, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(scene_s_components_hold_their_ids_names_and_sizes) {
    static const struct {
        cog_component id;
        const char *name;
        uint32_t size;
    } expected[] = {
        {COG_TRANSFORM, "cog_transform", sizeof(cog_transform)},
        {COG_NODE, "cog_node", 40},
        {COG_VISIBILITY, "cog_visibility", sizeof(cog_visibility)},
        {COG_DRAW_ORDER, "cog_draw_order", 4},
        {COG_MESH, "cog_mesh", sizeof(cog_mesh)},
        {COG_MATERIAL, "cog_material", sizeof(cog_material)},
        {COG_CAMERA, "cog_camera", sizeof(cog_camera)},
        {COG_LIGHT, "cog_light", sizeof(cog_light)},
        {COG_SPRITE, "cog_sprite", 24},
        {COG_TEXT, "cog_text", sizeof(cog_text)},
        {COG_SOUND_EMITTER, "cog_sound_emitter", sizeof(cog_sound_emitter)},
        {COG_ANIMATION_STATE, "cog_animation_state", sizeof(cog_animation_state)},
        {COG_WORLD_TRANSFORM, "cog_world_transform", sizeof(cog_world_transform)},
        {COG_BOUNDS, "cog_bounds", sizeof(cog_bounds)},
        {COG_SPRITE_DATA, "cog_sprite_data", 64},
        {COG_TEXT_DATA, "cog_text_data", sizeof(cog_text_data)},
        {COG_CLIP, "cog_clip", sizeof(cog_clip)},
    };
    constexpr uint32_t count = sizeof expected / sizeof *expected;
    CHECK_EQ_UINT(count, COG_CLIP);
    for (uint32_t i = 0; i < count; i++) {
        const char *name = nullptr;
        uint32_t size = UINT32_MAX;
        CHECK(cog_component_info(expected[i].id, &name, &size));
        CHECK_EQ_UINT(i + 1, expected[i].id);
        CHECK_EQ_STR(expected[i].name, name);
        CHECK_EQ_UINT(expected[i].size, size);
    }
}

TEST(a_name_of_scene_s_is_taken) {
    EXPECT_ERROR("cog_component_register: \"cog_transform\" is registered already, as component 1");
    CHECK_EQ_UINT(0, cog_component_register("cog_transform", 40));
}
