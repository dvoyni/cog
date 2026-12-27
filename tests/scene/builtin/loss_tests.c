// Device loss (architecture.md, Resources, Device loss; Scene): what scene holds on the CPU stays as it was, a
// material, its bindings and an entity's instance component, with no call from the game, while the embedded shader the
// material is made from is lost and requested again; and a scene of every kind of entity, each in a child, draws as
// before once everything reads ready again after a loss, and after a second loss taken during the recovery from the
// first, the same draws on headless and the same pixels on builtin gfx: meshes under the default material, a lit and
// an unlit entity, an entity of a custom material whose fields the game wrote, sprites from two atlases, one tinted,
// the built-in white sprite in red, a text entity with an icon, a camera rendering to a texture another entity shows,
// and debug lines and text. Its text entity never draws part of its glyphs meanwhile, its glyph mesh made again in its
// handle once they are back, and nothing is logged.

#include "gfx/builtin/base/base.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "scene_run.h"

static const uint8_t tint[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

static void keeping_what_scene_holds(void) {
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit,
                                                                        .instance_component = sized_component(16)});
    cog_gfx_texture texture = {core_api->new_resource_id().id};
    scene_material_bind(material, "base_color_texture", (cog_gfx_bind){.texture = texture}, "test");
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_entity entity = make_entity((const cog_component[]){scene_api->material_component(), sized_component(16)},
                                    (const void *const[]){&material, tint}, 2);
    CHECK(step_until_shader_ready(unlit));

    // The embedded shader is lost with the device, and requested again: at the next step natively, once the new device
    // has come on the web.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(unlit) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(unlit));
    CHECK(step_until_shader_ready(unlit));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(unlit));

    CHECK_EQ_UINT(material.id, material_of(scene_world, entity).id);
    CHECK_EQ_UINT(texture.id, scene_material_binding(material, "base_color_texture", "test").texture.id);
    CHECK(memcmp(ecs_api->entity_read(scene_world, entity, sized_component(16)), tint, sizeof tint) == 0);
}

BODY(keeping_what_scene_holds)

TEST_CHILD(loss_keeps_what_scene_holds) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_keeping_what_scene_holds);
}

TEST(a_material_its_bindings_and_an_entitys_instance_component_are_as_they_were_after_a_loss) {
    struct test_child child;
    SPAWN(loss_keeps_what_scene_holds, &child);
    check_child(&child);
}

// ---- a scene of every kind of entity draws as before

// The managed ids the game's loaders make: two sheets, an atlas and its frames each, one sampled linearly and one
// nearest; the custom material's shader; and the texture the second camera renders into.
static const char *const game_ids[] = {"loss/linear", "loss/nearest", "loss/colored.wgsl", "loss/mirror"};

// The embedded ids the scene draws with, each with its type. A cog: id reads READY by its id alone, always loaded, so
// each is read through its handle, as its reload after a loss leaves it.
static const struct {
    const char *id;
    const cog_resource_type *type;
} embedded_ids[] = {
    {"cog:meshes/quad", &scene_mesh_resource},
    {"cog:meshes/cube", &scene_mesh_resource},
    {"cog:meshes/sphere", &scene_mesh_resource},
    {"cog:shaders/lit", &cog_gfx_shader_resource},
    {"cog:shaders/unlit", &cog_gfx_shader_resource},
    {"cog:shaders/sprite", &cog_gfx_shader_resource},
    {"cog:shaders/text", &cog_gfx_shader_resource},
    {"cog:shaders/debug", &cog_gfx_shader_resource},
    {"cog:fonts/default", &cog_gfx_font_resource},
    {"cog:textures/white", &cog_gfx_texture_resource},
    {"cog:textures/normal", &cog_gfx_texture_resource},
    {"cog:samplers/linear_clamp", &cog_gfx_sampler_resource},
    {"cog:samplers/nearest_clamp", &cog_gfx_sampler_resource},
    {"cog:samplers/linear_repeat", &cog_gfx_sampler_resource},
    {"cog:sprites/white", &cog_gfx_sprite_resource},
};

// A sheet: an sRGB atlas of the payload's filter, and 4×4 frames of solid colours in its sub-ids, white and green for
// the linear one, blue for the nearest.
static void load_sheet(void *payload, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    cog_gfx_filter filter = *(const cog_gfx_filter *)payload;
    cog_gfx_atlas atlas =
        gfx_api->atlas_create(res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = filter,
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
        gfx_api->atlas_insert(core_api->resource_id(sub_id), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    }
}

static const cog_gfx_filter linear_filter = COG_GFX_FILTER_LINEAR, nearest_filter = COG_GFX_FILTER_NEAREST;

static void load_colored(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, colored_wgsl, nullptr, 0);
}

// The texture the second camera renders into: 64 by 64.
static void load_mirror(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->texture_create(res, &(cog_gfx_texture_desc){
                                     .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 64}, .render_target = true});
}

// The lost events heard.
static uint32_t losses;

static void lost(void *) {
    losses++;
}

// The entities the scene draws, as the inspection hook counts them: those of the main camera, and the one of the camera
// rendering into the texture.
constexpr uint32_t drawn_entities = 11;

// The materials the scene draws with, the default first: each turns READY a frame after its shader, and only then does
// a render ask for the variant of its shader it draws through.
static cog_material materials[6];
static uint32_t material_count;

// The yellow text entity, its string and style, the tinted sprite's entity, and the custom material's entity and the
// fields its instance component holds.
static cog_entity yellow_text;
static cog_entity tinted, custom;
static const char text[] = "Hi\\i{gem}";
static const cog_gfx_text_style text_style = {.size = 40, .markup = true};
static const float custom_fields[4] = {0.25f, 0.5f, 1, 1};

// A quad entity, a root, drawing at x, y, side pixels a side, in layers, with material.
static cog_entity quad(float x, float y, float side, uint32_t layers, cog_material material) {
    cog_entity entity = square((cog_entity){}, x, y, material);
    transform_of(scene_world, entity)->scale = (cog_vec3){side, side, 1};
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){true, layers});
    return entity;
}

// An entity outside the tree drawing mesh at transform, with material, the default for {0}.
static void solid(cog_mesh mesh, cog_transform transform, cog_material material) {
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
                (const void *const[]){&transform, &mesh, &material}, material.id ? 3 : 2);
}

// A material of the game's made from desc, kept among the materials.
static cog_material create_material(const cog_material_desc *desc) {
    return materials[material_count++] = scene_api->material_create(core_api->new_resource_id(), desc);
}

// An unlit material of colour, sampling texture, the white one for 0.
static cog_material unlit(float r, float g, float b, cog_gfx_texture texture) {
    cog_material m = create_material(&(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    const float color[4] = {r, g, b, 1};
    scene_api->material_set_binding(m, "material", (cog_gfx_bind){.data = COG_BYTES(color)});
    if (texture.id) scene_api->material_set_binding(m, "base_color_texture", (cog_gfx_bind){.texture = texture});
    return m;
}

// Builds the scene: the forward pipeline's main camera clearing to blue, a directional light, and every kind of
// entity.
static void build_scene(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    materials[0] = scene_api->material_get("cog:materials/default");
    material_count = 1;
    const cog_transform at_origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_light light = {.type = COG_LIGHT_DIRECTIONAL};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&at_origin, &light}, 2);
    cog_quat turned = cog_quat_from_axis_angle(cog_vec3_normalize((cog_vec3){1, 1, 0}), 0.6f);
    // A cube under the default material, and a sphere under a lit material of the game's.
    solid(scene_api->mesh_get("cog:meshes/cube"), (cog_transform){{-260, 40, 0}, turned, {60, 60, 60}}, (cog_material){});
    cog_material lit = create_material(&(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit")});
    solid(scene_api->mesh_get("cog:meshes/sphere"), (cog_transform){{-180, 40, 0}, cog_quat_identity(), {60, 60, 60}}, lit);
    // An unlit green quad.
    quad(-100, 40, 60, 1, unlit(0, 1, 0, (cog_gfx_texture){}));
    // A camera rendering a yellow quad into the mirror, before the main camera, which shows the mirror on a quad.
    cog_gfx_texture mirror = gfx_api->texture_get("loss/mirror");
    const cog_camera second = {.projection = COG_CAMERA_ORTHOGRAPHIC,
                               .target = mirror,
                               .layers = 2,
                               .order = -1,
                               .clear_color = {0, 0, 0, 255}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&at_origin, &second}, 2);
    quad(0, 0, 32, 2, unlit(1, 1, 0, (cog_gfx_texture){}));
    quad(-20, 40, 60, 1, unlit(1, 1, 1, mirror));
    // A custom material's entity, its fields its colour.
    cog_material colored = create_material(&(cog_material_desc){.shader = gfx_api->shader_get("loss/colored.wgsl"),
                                                         .instance_component = sized_component(16)});
    custom = quad(60, 40, 60, 1, colored);
    put(scene_world, custom, sized_component(16), custom_fields);
    // Sprites from two atlases, the white one tinted magenta.
    tinted = sprite_entity(scene_world, gfx_api->sprite_get("loss/linear#white"), (cog_vec2){40, 40}, 140, 40);
    write_sprite_color(scene_world, tinted, (cog_color){255, 0, 255, 255});
    sprite_entity(scene_world, gfx_api->sprite_get("loss/linear#green"), (cog_vec2){40, 40}, 200, 40);
    sprite_entity(scene_world, gfx_api->sprite_get("loss/nearest#blue"), (cog_vec2){40, 40}, 260, 40);
    // The built-in white sprite, red.
    cog_entity red =
        sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"), (cog_vec2){30, 20}, -120, -60);
    write_sprite_color(scene_world, red, (cog_color){255, 0, 0, 255});
    // A yellow text with a green icon, an entity outside the tree.
    gfx_api->icon_register("gem", gfx_api->sprite_get("loss/linear#green"));
    yellow_text = text_entity(
        scene_world,
        gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), text, &text_style),
        (cog_color){255, 255, 0, 255}, -200, -50);
    // Debug lines and texts, staying.
    scene_api->debug_line(scene, (cog_vec3){100, -80, 0}, (cog_vec3){300, -30, 0}, (cog_color){255, 255, 255, 255},
                         1e6f);
    scene_api->debug_box(scene, (cog_box){{-40, -90, -10}, {40, -20, 10}}, cog_mat4_identity(),
                        (cog_color){255, 0, 0, 255}, 1e6f);
    scene_api->debug_text(scene, (cog_vec3){60, -40, 0}, "world", (cog_color){0, 255, 0, 255}, 1e6f);
    scene_api->debug_text_2d(scene, (cog_vec2){500, 150}, "overlay", (cog_color){255, 255, 255, 255}, 1e6f);
}

// The text entity's glyphs, laid out as its text lays them out, and their count.
static uint32_t text_glyphs(cog_gfx_text_glyph glyphs[8]) {
    return gfx_api->font_layout_text(gfx_api->font_get("cog:fonts/default"), text, &text_style, glyphs, 8);
}

// Whether material is still pending: not ready, unless its shader failed, which fails it too.
static bool is_material_pending(cog_material material) {
    cog_component instance;
    cog_material_desc desc;
    if (scene_material_ready(material, &instance, "test")) return false;
    // An id still loading holds no material yet.
    if (!scene_material_desc(material, &desc, "test")) return true;
    return gfx_api->shader_get_state(desc.shader) != COG_RESOURCE_FAILED;
}

// Whether anything the scene draws with is still pending: an id, a material, a shader variant of scene's, debug text's
// variant, a glyph of the text, or the text's mesh. A step that finds every material ready renders, asking for the
// variants they draw through, before this is asked again.
static bool pending(void) {
    for (size_t i = 0; i < sizeof game_ids / sizeof *game_ids; i++)
        if (core_api->get_resource_state(game_ids[i]) == COG_RESOURCE_PENDING) return true;
    for (size_t i = 0; i < sizeof embedded_ids / sizeof *embedded_ids; i++)
        if (embedded_get_state(embedded_ids[i].id, embedded_ids[i].type) == COG_RESOURCE_PENDING) return true;
    for (uint32_t i = 0; i < material_count; i++)
        if (is_material_pending(materials[i])) return true;
    if (scene_shader_variants_pending()) return true;
    if (gfx_api->shader_get_state(scene_debug_text_shader()) == COG_RESOURCE_PENDING) return true;
    cog_gfx_text_glyph glyphs[8];
    uint32_t count = text_glyphs(glyphs);
    for (uint32_t i = 0; i < count; i++)
        if (glyphs[i].sprite.id && gfx_api->sprite_get_state(glyphs[i].sprite) == COG_RESOURCE_PENDING) return true;
    const cog_mesh *mesh = ecs_api->entity_read(scene_world, yellow_text, scene_api->mesh_component());
    return !mesh || !scene_mesh_ready(*mesh, "test");
}

// Steps until nothing is pending, checking at each frame that the text entity, if drawn, had every glyph ready: it
// never shows part of them.
static bool settle_all(void) {
    while (pending()) {
        if (!platform_api->test_step()) return false;
        if (!was_drawn(yellow_text)) continue;
        cog_gfx_text_glyph glyphs[8];
        uint32_t count = text_glyphs(glyphs);
        for (uint32_t i = 0; i < count; i++)
            if (glyphs[i].sprite.id &&
                !test_check(gfx_api->sprite_get_state(glyphs[i].sprite) == COG_RESOURCE_READY, __FILE__, __LINE__,
                            "the text drew while a glyph was not ready"))
                return false;
    }
    return true;
}

// The draws the inspection hook kept, written out: each pass's name and camera entity, and each draw's mesh, material,
// instance count and entities, in order, with a 0 for a draw without a pipeline. The pipelines themselves are made
// again.
static void describe_draws(char *out, size_t size, uint32_t *instances) {
    uint32_t count;
    const scene_inspected_pass *passes = scene_inspection(&count);
    size_t at = 0;
    *instances = 0;
    for (uint32_t p = 0; p < count; p++) {
        at += (size_t)snprintf(out + at, size - at, "%s %u.%u:", passes[p].name, passes[p].camera.index,
                               passes[p].camera.generation);
        for (uint32_t d = 0; d < passes[p].draw_count; d++) {
            const scene_inspected_draw *draw = &passes[p].draws[d];
            at += (size_t)snprintf(out + at, size - at, " [%llx %llx %u %d", (unsigned long long)draw->mesh.id,
                                   (unsigned long long)draw->material.id, draw->instance_count,
                                   draw->pipeline.id != 0);
            for (uint32_t i = 0; i < draw->instance_count; i++)
                at += (size_t)snprintf(out + at, size - at, " %u.%u", draw->entities[i].index,
                                       draw->entities[i].generation);
            at += (size_t)snprintf(out + at, size - at, "]");
            *instances += draw->instance_count;
        }
        at += (size_t)snprintf(out + at, size - at, "\n");
    }
}

// The scene built and drawn.
static void draw_first(void) {
    // Scene's first call, the quad's get, embeds cog:wgsl/scene ahead of the game's shader that includes it.
    scene_api->mesh_get("cog:meshes/quad");
    core_api->resources_load(game_ids, sizeof game_ids / sizeof *game_ids);
    build_scene();
    CHECK(settle_all());
    CHECK(platform_api->test_step());
}

// The device lost once, or a second time while the first's recovery has scene's shader variants still compiling, then
// everything ready again.
static void lose_and_recover(bool twice) {
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, losses);
    // The new device comes the step after the loss's natively, some steps later on the web.
    if (twice) {
        // A frame of the recovery, which makes scene's shader variants again, compiled at a later frame's step 2.
        while (!scene_shader_variants_pending()) CHECK(platform_api->test_step());
        platform_api->test_lose_device();
        CHECK(platform_api->test_step());
    }
    while (losses < (twice ? 2u : 1u)) CHECK(platform_api->test_step());
    CHECK(settle_all());
    CHECK_EQ_UINT(twice ? 2 : 1, losses);
}

static char draws_before[4096], draws_after[4096];

static void drawing_again(bool twice) {
    draw_first();
    uint32_t instances;
    describe_draws(draws_before, sizeof draws_before, &instances);
    CHECK_EQ_UINT(drawn_entities, instances);
    // The tinted sprite's cog_sprite_data, its colour among it.
    const cog_sprite_data *data = ecs_api->entity_read(scene_world, tinted, scene_api->sprite_data_component());
    CHECK(data);
    cog_sprite_data sprite_data = *data;

    lose_and_recover(twice);
    // Drawn as before, in the first frame once everything reads ready, with the instance data the game wrote before.
    CHECK(platform_api->test_step());
    describe_draws(draws_after, sizeof draws_after, &instances);
    CHECK_EQ_STR(draws_before, draws_after);
    data = ecs_api->entity_read(scene_world, tinted, scene_api->sprite_data_component());
    CHECK(data && memcmp(data, &sprite_data, sizeof sprite_data) == 0);
    CHECK(!memcmp(ecs_api->entity_read(scene_world, custom, sized_component(16)), custom_fields, sizeof custom_fields));
    CHECK_EQ_STR("", core_api->get_last_error());
}

static void drawing_again_after_a_loss(void) {
    drawing_again(false);
}

static void drawing_again_after_two_losses(void) {
    drawing_again(true);
}

BODY(drawing_again_after_a_loss)
BODY(drawing_again_after_two_losses)

// Registers the game's loaders and the lost event, keeps the inspection hook on, and runs body, rendering with render.
static void run_loss(cog_render_fn render, cog_test_fn body) {
    core_api->loader_register("loss/linear", 0, load_sheet, (void *)&linear_filter);
    core_api->loader_register("loss/nearest", 0, load_sheet, (void *)&nearest_filter);
    core_api->loader_register("loss/colored.wgsl", 0, load_colored, nullptr);
    core_api->loader_register("loss/mirror", 0, load_mirror, nullptr);
    gfx_api->on_lost(lost, nullptr);
    scene_inspect(true);
    platform_api->on_render(render, nullptr);
    run_offscreen(body);
}

TEST_CHILD(loss_draws_again) {
    test_register_headless();
    test_get_apis();
    run_loss(draw_scene, body_drawing_again_after_a_loss);
}

TEST_CHILD(loss_draws_again_after_two) {
    test_register_headless();
    test_get_apis();
    run_loss(draw_scene, body_drawing_again_after_two_losses);
}

TEST(a_scene_of_every_kind_of_entity_draws_the_same_draws_once_everything_reads_ready_after_a_loss) {
    struct test_child child;
    SPAWN(loss_draws_again, &child);
    check_child(&child);
}

TEST(a_second_loss_during_the_recovery_from_the_first_still_ends_with_every_entity_drawing_as_before) {
    struct test_child child;
    SPAWN(loss_draws_again_after_two, &child);
    check_child(&child);
}

// ---- the same pixels, on builtin gfx's device

#include "offscreen.h"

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

static uint8_t before[target_width * target_height * 4], after[target_width * target_height * 4];

static void reading_again(bool twice) {
    draw_first();
    CHECK(read_whole_target(before));
    // The tinted sprite magenta, and the custom material's entity its fields' colour, in BGRA order.
    CHECK(probe_near(pixel_in(before, AT(140, 40)), (uint8_t[])MAGENTA, 0));
    CHECK(probe_near(pixel_in(before, AT(-120, -60)), (uint8_t[])RED, 0));
    CHECK(probe_near(pixel_in(before, AT(60, 40)),
                     (uint8_t[]){255, srgb_byte(custom_fields[1]), srgb_byte(custom_fields[0]), 255}, 1));
    // The text's icon green.
    cog_gfx_text_glyph glyphs[8];
    CHECK_EQ_UINT(3, text_glyphs(glyphs));
    cog_rect icon = glyphs[2].rect;
    CHECK(probe_near(pixel_in(before, AT((int32_t)(-200 + icon.x + icon.w / 2), (int32_t)(-50 + icon.y + icon.h / 2))),
                     (uint8_t[])GREEN, 0));
    lose_and_recover(twice);
    // In the first frame once everything reads ready.
    CHECK(read_whole_target(after));
    CHECK(same_pixels(before, after));
    CHECK_EQ_STR("", core_api->get_last_error());
}

static void reading_again_after_a_loss(void) {
    reading_again(false);
}

static void reading_again_after_two_losses(void) {
    reading_again(true);
}

BODY(reading_again_after_a_loss)
BODY(reading_again_after_two_losses)

TEST_CHILD(loss_reads_the_same_pixels) {
    test_register_builtins();
    test_get_apis();
    run_loss(render_scene, body_reading_again_after_a_loss);
}

TEST_CHILD(loss_reads_the_same_pixels_after_two) {
    test_register_builtins();
    test_get_apis();
    run_loss(render_scene, body_reading_again_after_two_losses);
}

TEST(a_scene_of_every_kind_of_entity_draws_the_same_pixels_once_everything_reads_ready_after_a_loss) {
    struct test_child child;
    SPAWN(loss_reads_the_same_pixels, &child);
    check_child(&child);
}

TEST(a_second_loss_during_the_recovery_from_the_first_still_ends_with_the_same_pixels) {
    struct test_child child;
    SPAWN(loss_reads_the_same_pixels_after_two, &child);
    check_child(&child);
}
