// Device loss (architecture.md, Resources, Device loss; Scene): what scene holds on the CPU stays as it was, a
// material, its bindings and a node's instance data, with no call from the game, while the embedded shader the
// material is made from is lost and requested again; and a scene of every kind of node, each in a child stepping an
// offscreen cog_test_run, draws the same pixels and the same draws once everything reads ready again after a loss, and
// after a second loss taken during the recovery from the first: meshes under the default material, a lit and an unlit
// node, a node of a custom material whose fields the game wrote, sprites from two atlases, one tinted, a text entity, a
// camera rendering to a texture another node shows, and debug lines and text. Its text entity never draws part of its
// glyphs meanwhile, its glyph mesh made again in its handle once they are back, and nothing is logged.

#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "offscreen.h"

static const uint8_t tint[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

static void keeping_what_scene_holds(void) {
    cog_gfx_shader sprite = cog_gfx_shader_get("cog:shaders/sprite");
    cog_material material =
        cog_material_create(cog_new_resource_id(), &(cog_material_desc){.shader = sprite,
                                                                        .instance_component = cog_scene_legacy_instance_component(16)});
    cog_gfx_texture texture = {cog_new_resource_id().id};
    cog_scene_material_set_binding(material, "atlas_texture", (cog_gfx_bind){.texture = texture}, "test");
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_material(node, material);
    cog_legacy_node_set_material_instance_data(node, 0, COG_BYTES(tint));
    CHECK(settle_shader(sprite));

    // The embedded shader is lost with the device, and requested again: at the next step natively, once the new device
    // has come on the web.
    cog_test_lose_device();
    while (cog_gfx_shader_get_state(sprite) == COG_RESOURCE_READY) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_shader_get_state(sprite));
    CHECK(settle_shader(sprite));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(sprite));

    CHECK_EQ_UINT(material.id, cog_legacy_node_get_material(node).id);
    CHECK_EQ_UINT(texture.id, cog_scene_material_binding(material, "atlas_texture", "test").texture.id);
    cog_bytes data = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(sizeof tint, data.size);
    CHECK(memcmp(data.ptr, tint, sizeof tint) == 0);
}

BODY(keeping_what_scene_holds)

TEST_CHILD(loss_keeps_what_scene_holds) {
    run_offscreen(body_keeping_what_scene_holds);
}

TEST(a_material_its_bindings_and_a_nodes_instance_data_are_as_they_were_after_a_loss) {
    struct test_child child;
    SPAWN(loss_keeps_what_scene_holds, &child);
    check_child(&child);
}

// ---- a scene of every kind of node draws as before

// The managed ids the game's loaders make: two sheets, an atlas and its frames each, one sampled linearly and one
// nearest; the custom material's shader; and the texture the second camera renders into.
static const char *const game_ids[] = {"loss/linear", "loss/nearest", "loss/colored.wgsl", "loss/mirror"};

// The embedded ids the scene draws with.
static const char *const embedded_ids[] = {
    "cog:meshes/quad",          "cog:meshes/cube",           "cog:meshes/sphere",   "cog:materials/default",
    "cog:shaders/lit",          "cog:shaders/unlit",         "cog:shaders/sprite",  "cog:shaders/text",
    "cog:shaders/debug",        "cog:fonts/default",         "cog:textures/white",  "cog:textures/normal",
    "cog:samplers/linear_clamp", "cog:samplers/nearest_clamp", "cog:samplers/linear_repeat",
};

// A sheet: an sRGB atlas of the payload's filter, and 4×4 frames of solid colours in its sub-ids, white and green for
// the linear one, blue for the nearest.
static void load_sheet(void *payload, cog_resource res, const char *id, cog_bytes, bool) {
    cog_gfx_filter filter = *(const cog_gfx_filter *)payload;
    cog_gfx_atlas atlas =
        cog_gfx_atlas_create(res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = filter,
                                                        .page_size = 64});
    typedef struct frame {
        const char *name;
        uint8_t rgb[3];
    } frame;
    static const frame linear[] = {{"white", {255, 255, 255}}, {"green", {0, 255, 0}}},
                       nearest[] = {{"blue", {0, 0, 255}}};
    bool is_linear = filter == COG_GFX_FILTER_LINEAR;
    const frame *frames = is_linear ? linear : nearest;
    size_t count = is_linear ? sizeof linear / sizeof *linear : sizeof nearest / sizeof *nearest;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *rgb = frames[i].rgb;
        uint8_t pixels[4 * 4 * 4];
        for (int p = 0; p < 16; p++) memcpy(&pixels[p * 4], (uint8_t[]){rgb[0], rgb[1], rgb[2], 255}, 4);
        char sub_id[64];
        snprintf(sub_id, sizeof sub_id, "%s#%s", id, frames[i].name);
        cog_gfx_atlas_insert(cog_resource_id(sub_id), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    }
}

static const cog_gfx_filter linear_filter = COG_GFX_FILTER_LINEAR, nearest_filter = COG_GFX_FILTER_NEAREST;

static void load_colored(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_shader_create(res, colored_wgsl, nullptr, 0);
}

// The texture the second camera renders into: 64 by 64.
static void load_mirror(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_texture_create(res, &(cog_gfx_texture_desc){
                                    .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 64}, .render_target = true});
}

// The lost events heard.
static uint32_t losses;

static void lost(void *) {
    losses++;
}

// The nodes the scene draws, as the inspection hook counts them: those of the main camera, and the one of the camera
// rendering into the texture.
constexpr uint32_t drawn_nodes = 10;

// The yellow text entity, its string and style, the tinted sprite's node, and the custom material's node and the fields its
// instance data holds.
static cog_entity yellow_text;
static cog_legacy_node tinted, custom;
static const char text[] = "Hi";
static const cog_gfx_text_style text_style = {.size = 40};
static const float custom_fields[4] = {0.25f, 0.5f, 1, 1};

// A quad node under the root drawing at x, y, side pixels a side, in layers, with material.
static cog_legacy_node quad(float x, float y, float side, uint32_t layers, cog_material material) {
    cog_legacy_node node = square((cog_legacy_node){}, x, y, material);
    cog_legacy_node_set_scale(node, (cog_vec3){side, side, 1});
    cog_legacy_node_set_layers(node, layers);
    return node;
}

// An unlit material of colour, sampling texture, the white one for 0.
static cog_material unlit(float r, float g, float b, cog_gfx_texture texture) {
    cog_material m = cog_material_create(cog_new_resource_id(),
                                         &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/unlit")});
    const float color[4] = {r, g, b, 1};
    cog_material_set_binding(m, "material", (cog_gfx_bind){.data = COG_BYTES(color)});
    if (texture.id) cog_material_set_binding(m, "base_color_texture", (cog_gfx_bind){.texture = texture});
    return m;
}

// Builds the scene: the forward pipeline's main camera clearing to blue, a directional light, and every kind of node.
static void build_scene(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_legacy_node light = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_light(light, &(cog_light){.type = COG_LIGHT_DIRECTIONAL});
    cog_quat turned = cog_quat_from_axis_angle(cog_vec3_normalize((cog_vec3){1, 1, 0}), 0.6f);
    // A cube under the default material, and a sphere under a lit material of the game's.
    cog_legacy_node cube = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_mesh(cube, cog_mesh_get("cog:meshes/cube"));
    cog_legacy_node_set_transform(cube, (cog_vec3){-260, 40, 0}, turned, (cog_vec3){60, 60, 60});
    cog_material lit = cog_material_create(cog_new_resource_id(),
                                           &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/lit")});
    cog_legacy_node sphere = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_mesh(sphere, cog_mesh_get("cog:meshes/sphere"));
    cog_legacy_node_set_material(sphere, lit);
    cog_legacy_node_set_transform(sphere, (cog_vec3){-180, 40, 0}, cog_quat_identity(), (cog_vec3){60, 60, 60});
    // An unlit green quad.
    quad(-100, 40, 60, 1, unlit(0, 1, 0, (cog_gfx_texture){}));
    // A camera rendering a yellow quad into the mirror, before the main camera, which shows the mirror on a quad.
    cog_gfx_texture mirror = cog_gfx_texture_get("loss/mirror");
    cog_legacy_node second = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(second, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC,
                                              .target = mirror,
                                              .layers = 2,
                                              .order = -1,
                                              .clear_color = {0, 0, 0, 255}});
    quad(0, 0, 32, 2, unlit(1, 1, 0, (cog_gfx_texture){}));
    quad(-20, 40, 60, 1, unlit(1, 1, 1, mirror));
    // A custom material's node, its fields its colour.
    cog_material colored = cog_material_create(
        cog_new_resource_id(),
        &(cog_material_desc){.shader = cog_gfx_shader_get("loss/colored.wgsl"),
                             .instance_component = cog_scene_legacy_instance_component(16)});
    custom = quad(60, 40, 60, 1, colored);
    cog_legacy_node_set_material_instance_data(custom, 0, COG_BYTES(custom_fields));
    // Sprites from two atlases, the white one tinted magenta.
    tinted = sprite_node(cog_gfx_sprite_get("loss/linear#white"), (cog_vec2){40, 40}, 140, 40);
    cog_legacy_node_set_sprite_color(tinted, (cog_color){255, 0, 255, 255});
    sprite_node(cog_gfx_sprite_get("loss/linear#green"), (cog_vec2){40, 40}, 200, 40);
    sprite_node(cog_gfx_sprite_get("loss/nearest#blue"), (cog_vec2){40, 40}, 260, 40);
    // A yellow text, an entity outside the tree.
    yellow_text = text_entity(
        scene_world,
        cog_gfx_text_create(cog_new_resource_id(), cog_gfx_font_get("cog:fonts/default"), text, &text_style),
        (cog_color){255, 255, 0, 255}, -200, -50);
    // Debug lines and texts, staying.
    cog_scene_debug_line(scene, (cog_vec3){100, -80, 0}, (cog_vec3){300, -30, 0}, (cog_color){255, 255, 255, 255},
                         1e6f);
    cog_scene_debug_box(scene, (cog_box){{-40, -90, -10}, {40, -20, 10}}, cog_mat4_identity(),
                        (cog_color){255, 0, 0, 255}, 1e6f);
    cog_scene_debug_text(scene, (cog_vec3){60, -40, 0}, "world", (cog_color){0, 255, 0, 255}, 1e6f);
    cog_scene_debug_text_2d(scene, (cog_vec2){500, 150}, "overlay", (cog_color){255, 255, 255, 255}, 1e6f);
}

// The text entity's glyphs, laid out as its text lays them out, and their count.
static uint32_t text_glyphs(cog_gfx_text_glyph glyphs[8]) {
    return cog_gfx_font_layout_text(cog_gfx_font_get("cog:fonts/default"), text, &text_style, glyphs, 8);
}

// Whether anything the scene draws with is still pending: an id, a shader variant of scene's, debug text's variant, a
// glyph of the text, or the text's mesh.
static bool pending(void) {
    for (size_t i = 0; i < sizeof game_ids / sizeof *game_ids; i++)
        if (cog_get_resource_state(game_ids[i]) == COG_RESOURCE_PENDING) return true;
    for (size_t i = 0; i < sizeof embedded_ids / sizeof *embedded_ids; i++)
        if (cog_get_resource_state(embedded_ids[i]) == COG_RESOURCE_PENDING) return true;
    if (cog_scene_shader_variants_pending()) return true;
    if (cog_gfx_shader_get_state(cog_scene_debug_text_shader()) == COG_RESOURCE_PENDING) return true;
    cog_gfx_text_glyph glyphs[8];
    uint32_t count = text_glyphs(glyphs);
    for (uint32_t i = 0; i < count; i++)
        if (glyphs[i].sprite.id && cog_gfx_sprite_get_state(glyphs[i].sprite) == COG_RESOURCE_PENDING) return true;
    const cog_mesh *mesh = cog_entity_read(scene_world, yellow_text, COG_MESH);
    return !mesh || !cog_scene_mesh_ready(*mesh, "test");
}

// Steps until nothing is pending, checking at each frame that the text entity, if drawn, had every glyph ready: it
// never shows part of them.
static bool settle_all(void) {
    while (pending()) {
        if (!cog_test_step()) return false;
        if (!was_drawn(cog_scene_entity_node(yellow_text))) continue;
        cog_gfx_text_glyph glyphs[8];
        uint32_t count = text_glyphs(glyphs);
        for (uint32_t i = 0; i < count; i++)
            if (glyphs[i].sprite.id &&
                !test_check(cog_gfx_sprite_get_state(glyphs[i].sprite) == COG_RESOURCE_READY, __FILE__, __LINE__,
                            "the text drew while a glyph was not ready"))
                return false;
    }
    return true;
}

// The draws the inspection hook kept, written out: each pass's name and camera node, and each draw's mesh, material,
// instance count and nodes, in order, with a 0 for a draw without a pipeline. The pipelines themselves are made again.
static void describe_draws(char *out, size_t size, uint32_t *instances) {
    uint32_t count;
    const cog_scene_inspected_pass *passes = cog_scene_inspection(&count);
    size_t at = 0;
    *instances = 0;
    for (uint32_t p = 0; p < count; p++) {
        at += (size_t)snprintf(out + at, size - at, "%s %llx:", passes[p].name,
                               (unsigned long long)cog_scene_entity_node(passes[p].camera).id);
        for (uint32_t d = 0; d < passes[p].draw_count; d++) {
            const cog_scene_inspected_draw *draw = &passes[p].draws[d];
            at += (size_t)snprintf(out + at, size - at, " [%llx %llx %u %d", (unsigned long long)draw->mesh.id,
                                   (unsigned long long)draw->material.id, draw->instance_count,
                                   draw->pipeline.id != 0);
            for (uint32_t i = 0; i < draw->instance_count; i++)
                at += (size_t)snprintf(out + at, size - at, " %llx", (unsigned long long)cog_scene_entity_node(draw->entities[i]).id);
            at += (size_t)snprintf(out + at, size - at, "]");
            *instances += draw->instance_count;
        }
        at += (size_t)snprintf(out + at, size - at, "\n");
    }
}

// Whether after reads as before everywhere, failing the test at the first pixel that differs.
static bool same_pixels(const uint8_t *before, const uint8_t *after) {
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *was = pixel_in(before, x, y), *is = pixel_in(after, x, y);
            if (!memcmp(was, is, 4)) continue;
            char message[128];
            snprintf(message, sizeof message, "(%d, %d) reads (%u, %u, %u, %u), not (%u, %u, %u, %u) as before", x, y,
                     is[0], is[1], is[2], is[3], was[0], was[1], was[2], was[3]);
            return test_check(false, __FILE__, __LINE__, message);
        }
    return true;
}

// Whether node's instance data reads as data.
static bool instance_data_is(cog_legacy_node node, cog_bytes data) {
    cog_bytes held = cog_scene_node_instance_data(node);
    return held.size == data.size && !memcmp(held.ptr, data.ptr, data.size);
}

static uint8_t before[target_width * target_height * 4], after[target_width * target_height * 4];
static char draws_before[4096], draws_after[4096];

// The scene drawn, then lost once, or a second time while the first's recovery has scene's shader variants still
// compiling, then drawn again.
static void drawing_again(bool twice) {
    cog_resources_load(game_ids, sizeof game_ids / sizeof *game_ids);
    build_scene();
    CHECK(settle_all());
    CHECK(cog_test_step());
    uint32_t instances;
    describe_draws(draws_before, sizeof draws_before, &instances);
    CHECK_EQ_UINT(drawn_nodes, instances);
    CHECK(read_whole_target(before));
    // The tinted sprite magenta, and the custom material's node its fields' colour, in BGRA order.
    CHECK(probe_near(pixel_in(before, AT(140, 40)), (uint8_t[])MAGENTA, 0));
    CHECK(probe_near(pixel_in(before, AT(60, 40)),
                     (uint8_t[]){255, srgb_byte(custom_fields[1]), srgb_byte(custom_fields[0]), 255}, 1));
    // The tinted sprite's cog_sprite_data, its colour among it.
    const cog_sprite_data *data = cog_scene_node_read(tinted, COG_SPRITE_DATA);
    CHECK(data);
    cog_sprite_data sprite_data = *data;

    cog_test_lose_device();
    CHECK(cog_test_step());
    CHECK_EQ_UINT(0, losses);
    // The new device comes the step after the loss's natively, some steps later on the web.
    if (twice) {
        // A frame of the recovery, which makes scene's shader variants again, compiled at a later frame's step 2.
        while (!cog_scene_shader_variants_pending()) CHECK(cog_test_step());
        cog_test_lose_device();
        CHECK(cog_test_step());
    }
    while (losses < (twice ? 2u : 1u)) CHECK(cog_test_step());
    CHECK(settle_all());
    CHECK_EQ_UINT(twice ? 2 : 1, losses);
    // Drawn as before, in the first frame once everything reads ready, with the instance data the game wrote before.
    CHECK(read_whole_target(after));
    CHECK(same_pixels(before, after));
    describe_draws(draws_after, sizeof draws_after, &instances);
    CHECK_EQ_STR(draws_before, draws_after);
    data = cog_scene_node_read(tinted, COG_SPRITE_DATA);
    CHECK(data && memcmp(data, &sprite_data, sizeof sprite_data) == 0);
    CHECK(instance_data_is(custom, COG_BYTES(custom_fields)));
    CHECK_EQ_STR("", cog_get_last_error());
}

static void drawing_again_after_a_loss(void) {
    drawing_again(false);
}

static void drawing_again_after_two_losses(void) {
    drawing_again(true);
}

BODY(drawing_again_after_a_loss)
BODY(drawing_again_after_two_losses)

// Registers the game's loaders and the lost event, keeps the inspection hook on, and runs body.
static void run_loss(cog_test_fn body) {
    cog_on_resource_request("loss/linear", false, load_sheet, (void *)&linear_filter);
    cog_on_resource_request("loss/nearest", false, load_sheet, (void *)&nearest_filter);
    cog_on_resource_request("loss/colored.wgsl", false, load_colored, nullptr);
    cog_on_resource_request("loss/mirror", false, load_mirror, nullptr);
    cog_on_gfx_lost(lost, nullptr);
    cog_scene_inspect(true);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body);
}

TEST_CHILD(loss_draws_again) {
    run_loss(body_drawing_again_after_a_loss);
}

TEST_CHILD(loss_draws_again_after_two) {
    run_loss(body_drawing_again_after_two_losses);
}

TEST(a_scene_of_every_kind_of_node_draws_the_same_pixels_and_draws_once_everything_reads_ready_after_a_loss) {
    struct test_child child;
    SPAWN(loss_draws_again, &child);
    check_child(&child);
}

TEST(a_second_loss_during_the_recovery_from_the_first_still_ends_with_every_node_drawing_as_before) {
    struct test_child child;
    SPAWN(loss_draws_again_after_two, &child);
    check_child(&child);
}
