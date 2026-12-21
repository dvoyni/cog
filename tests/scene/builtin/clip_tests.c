// Clips (api.md, scene; architecture.md, Scene, Clips and Instancing), each in a child stepping an offscreen
// cog_test_run under a pixel-perfect camera and read back at probe pixels: a sprite clipped to its left half drawing
// that half alone in one batch with an unclipped one; a clip on a sprite turned 45° in 3D cutting along its own axes; a
// text and a custom mesh shader calling cog:wgsl/scene's cog_clip clipping alike; and an entity wholly outside its
// clip, or of an empty one, left out of the draws by the inspection hook, with a still clipped entity uploading
// nothing after its first frame and a change of its clip only its chunk's row of the mirror's one entity column.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

#include <math.h>
#include <string.h>

// A 4 by 4 white sprite in an atlas of its own sampled with nearest filtering.
static cog_gfx_sprite white_sprite(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[4 * 4][4];
    memset(pixels, 255, sizeof pixels);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
}

// Gives entity cog_clip of rect, or takes it away for NULL, drained at once.
static void clip_to(cog_entity entity, const cog_rect *rect) {
    put(scene_world, entity, scene_api->clip_component(), rect ? &(cog_clip){*rect} : nullptr);
}

// ---- a sprite clipped to its left half draws that half alone, in one batch with an unclipped one

static void clipping_a_sprite(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_sprite white = white_sprite();
    cog_entity clipped = sprite_entity(scene_world, white, (cog_vec2){80, 80}, -100, 0),
               whole = sprite_entity(scene_world, white, (cog_vec2){80, 80}, 100, 0);
    // Its left half, in its own space, the sprite's 80 units around its centre.
    clip_to(clipped, &(cog_rect){-40, -40, 40, 80});
    scene_inspect(true);
    CHECK(settle_sprite(white));
    PROBE({AT(-130, 0), WHITE}, {AT(-102, 30), WHITE}, {AT(-98, 0), BLACK}, {AT(-70, -30), BLACK},
          {AT(70, 0), WHITE}, {AT(130, 0), WHITE});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    CHECK(was_drawn(clipped) && was_drawn(whole));
}

BODY(clipping_a_sprite)

TEST_CHILD(clips_a_sprite) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_clipping_a_sprite);
}

TEST(a_sprite_clipped_to_its_left_half_draws_that_half_alone_and_batches_with_an_unclipped_one) {
    struct test_child child;
    SPAWN(clips_a_sprite, &child);
    check_child(&child);
}

// ---- a clip on a sprite turned 45° in 3D cuts along the sprite's own axes

// The target pixel, under the pixel-perfect camera, of point in the sprite's own space at transform, white where kept
// is set, else black.
static probe_point seen(cog_transform transform, cog_vec2 point, bool kept) {
    cog_vec3 turned = cog_quat_rotate(transform.rotation, (cog_vec3){point.x, point.y, 0});
    cog_vec3 at = cog_vec3_add(turned, transform.position);
    probe_point seen = {AT((int32_t)floorf(at.x), (int32_t)floorf(at.y)), BLACK};
    if (kept) memset(seen.bytes, 255, sizeof seen.bytes);
    return seen;
}

static void clipping_a_turned_sprite(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_sprite white = white_sprite();
    cog_entity sprite = sprite_entity(scene_world, white, (cog_vec2){120, 120}, 0, 0);
    // Turned about a diagonal, so its own X runs across the target, and into it.
    const cog_transform transform = {
        {0, 0, 0}, cog_quat_from_axis_angle((cog_vec3){1, 1, 0}, 3.14159265f / 4), {1, 1, 1}};
    *transform_of(scene_world, sprite) = transform;
    clip_to(sprite, &(cog_rect){-60, -60, 60, 120});
    CHECK(settle_sprite(white));
    // Its left half kept, its right half cut, where each point of the sprite lands.
    const probe_point points[] = {
        seen(transform, (cog_vec2){-40, 40}, true),  seen(transform, (cog_vec2){-15, 0}, true),
        seen(transform, (cog_vec2){-40, -40}, true), seen(transform, (cog_vec2){15, 0}, false),
        seen(transform, (cog_vec2){40, 40}, false),  seen(transform, (cog_vec2){40, -40}, false),
    };
    probe_check(points, sizeof points / sizeof *points, __FILE__, __LINE__);
}

BODY(clipping_a_turned_sprite)

TEST_CHILD(clips_a_turned_sprite) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_clipping_a_turned_sprite);
}

TEST(a_clip_on_a_sprite_turned_45_degrees_in_3d_cuts_along_the_sprites_own_axes) {
    struct test_child child;
    SPAWN(clips_a_turned_sprite, &child);
    check_child(&child);
}

// ---- a text and a custom mesh shader calling cog_clip clip alike

// Draws the color pass white, through cog_clip with the mesh's own positions.
static const char clipped_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32,\n"
    "             @location(1) local: vec2f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i, p.xy);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    cog_clip(in.i, in.local);\n"
    "    return vec4f(1.0);\n"
    "}\n";

// The target as the next render draws it.
static uint8_t drawn[target_width * target_height * 4];

// Whether any pixel of drawn's rows from top to bottom, of its columns from left to right, is not black.
static bool inked(int32_t left, int32_t right, int32_t top, int32_t bottom) {
    static const uint8_t black[4] = BLACK;
    for (int32_t y = top; y < bottom; y++)
        for (int32_t x = left; x < right; x++)
            if (memcmp(pixel_in(drawn, x, y), black, 4)) return true;
    return false;
}

static void clipping_alike(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "HHHHHH", &(cog_gfx_text_style){.size = 32});
    cog_entity label = text_entity(scene_world, text, (cog_color){255, 255, 255, 255}, 0, 50);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), clipped_wgsl, nullptr, 0);
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    cog_entity panel = square((cog_entity){}, 0, -50, material);
    // Both cut where their own X passes 0: the text's in its units, the quad's 1 by 1 under its scale.
    clip_to(label, &(cog_rect){-1000, -1000, 1000, 2000});
    clip_to(panel, &(cog_rect){-1, -1, 1, 2});
    CHECK(settle_shader(shader));
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/text")));
    while (!mesh_of(scene_world, label).id) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(read_whole_target(drawn));
    // The text, in the target's top half: ink left of the cut, none right of it.
    CHECK(inked(0, target_width / 2, 0, target_height / 2));
    CHECK(!inked(target_width / 2, target_width, 0, target_height / 2));
    // The quad, in its bottom half: white left of the cut, black right of it.
    PROBE({AT(-40, -50), WHITE}, {AT(-2, -50), WHITE}, {AT(1, -50), BLACK}, {AT(40, -50), BLACK});
}

BODY(clipping_alike)

TEST_CHILD(clips_alike) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_clipping_alike);
}

TEST(a_text_and_a_custom_mesh_shader_calling_cog_clip_clip_alike) {
    struct test_child child;
    SPAWN(clips_alike, &child);
    check_child(&child);
}

// ---- an entity wholly outside its clip is not drawn; a still clipped one uploads nothing after its first frame

// What every render uploaded since the last reset, summed per column.
static scene_upload summed[SCENE_COLUMN_COUNT];

static void reset_uploads(void) {
    memset(summed, 0, sizeof summed);
}

static void render_counting(void *payload, cog_gfx_texture target) {
    render_scene(payload, target);
    const scene_upload *uploads = scene_uploads(scene);
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) {
        summed[i].chunks += uploads[i].chunks;
        summed[i].entities += uploads[i].entities;
        summed[i].bytes += uploads[i].bytes;
    }
}

static bool uploaded_nothing(void) {
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++)
        if (summed[i].chunks || summed[i].entities || summed[i].bytes) return false;
    return true;
}

static void culling_by_clip(void) {
    // The mirror's columns: world transforms, the merged entity rows, and sprites or texts.
    CHECK_EQ_UINT(3, SCENE_COLUMN_COUNT);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_sprite white = white_sprite();
    cog_entity sprite = sprite_entity(scene_world, white, (cog_vec2){80, 80}, 0, 0);
    // So every frame draws something, which the inspection hook keeps.
    sprite_entity(scene_world, white, (cog_vec2){20, 20}, 200, 0);
    clip_to(sprite, &(cog_rect){-40, -40, 40, 80});
    scene_inspect(true);
    CHECK(settle_sprite(white));
    PROBE({AT(-20, 0), WHITE}, {AT(20, 0), BLACK});
    CHECK(was_drawn(sprite));
    // Still: nothing uploaded, its row in no column.
    reset_uploads();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(uploaded_nothing());

    // Moved wholly outside: its row alone uploaded, once, and it is not drawn.
    ((cog_clip *)ecs_api->entity_write(scene_world, sprite, scene_api->clip_component()))->rect = (cog_rect){50, -40, 40, 80};
    reset_uploads();
    PROBE({AT(-20, 0), BLACK}, {AT(20, 0), BLACK});
    CHECK(!was_drawn(sprite));
    CHECK_EQ_UINT(1, summed[SCENE_COLUMN_ENTITY].chunks);
    CHECK_EQ_UINT(1, summed[SCENE_COLUMN_ENTITY].entities);
    CHECK_EQ_UINT(sizeof(scene_gpu_entity), summed[SCENE_COLUMN_ENTITY].bytes);
    CHECK_EQ_UINT(0, summed[SCENE_COLUMN_WORLD].chunks);
    CHECK_EQ_UINT(0, summed[SCENE_COLUMN_SPRITE_OR_TEXT].chunks);
    reset_uploads();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(uploaded_nothing());
    CHECK(!was_drawn(sprite));

    // Empty, over its centre: not drawn either.
    ((cog_clip *)ecs_api->entity_write(scene_world, sprite, scene_api->clip_component()))->rect = (cog_rect){0, -40, 0, 80};
    CHECK(platform_api->test_step());
    CHECK(!was_drawn(sprite));

    // Its clip taken away: drawn whole.
    clip_to(sprite, nullptr);
    PROBE({AT(-20, 0), WHITE}, {AT(20, 0), WHITE});
    CHECK(was_drawn(sprite));
}

BODY(culling_by_clip)

TEST_CHILD(culls_by_clip) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_culling_by_clip);
}

TEST(an_entity_wholly_outside_its_clip_is_not_drawn_and_a_still_clipped_one_uploads_nothing_after_its_first_frame) {
    struct test_child child;
    SPAWN(culls_by_clip, &child);
    check_child(&child);
}
