// The pass "depth" (api.md, scene; architecture.md, Scene, Materials and Shadows), in children stepping an offscreen
// cog_test_run: what it drew is black, and all around it a white screen behind, the one thing that the next pass
// draws. What is solid is there, through lit, unlit and a shader of the game's own without a word of depth, with its
// holes, where its vertices moved it, and by its share while it fades; what is blended, writes no depth or is a sprite
// is not. And both faces of a thing where a pass shows both, and each of its biases.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

// The game's own: 20 to the right of its place, cut by its material's cutoff, whose texture is as lit's, and in its
// lowest quarter by a rule of its own.
#define OWN_WGSL                                                                                                       \
    "#include cog:wgsl/fade\n"                                                                                         \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"                                                    \
    "@group(1) @binding(0) var base_color_texture: texture_2d<f32>;\n"                                                 \
    "@group(1) @binding(1) var material_sampler: sampler;\n"                                                           \
    "//#const ALPHA_CUTOFF_BITS=0u\n"                                                                                  \
    "struct Out {\n"                                                                                                   \
    "    @builtin(position) position: vec4f,\n"                                                                        \
    "    @location(0) uv: vec2f,\n"                                                                                    \
    "    @location(1) @interpolate(flat) i: u32,\n"                                                                    \
    "}\n"                                                                                                              \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f) -> Out {\n"   \
    "    let moved = cog_world(i) * vec4f(p, 1.0) + vec4f(20.0, 0.0, 0.0, 0.0);\n"                                     \
    "    return Out(scene.projection * scene.view * moved, uv, i);\n"                                                  \
    "}\n"                                                                                                              \
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"                                                         \
    "    let color = textureSample(base_color_texture, material_sampler, in.uv);\n"                                    \
    "//#if HAS_ALPHA_CUTOFF\n"                                                                                         \
    "    if color.a < bitcast<f32>(ALPHA_CUTOFF_BITS) { discard; }\n"                                                  \
    "//#endif\n"                                                                                                       \
    "    if in.uv.y > 0.75 { discard; }\n"                                                                             \
    "    cog_fade(in.i, in.position.xy);\n"                                                                            \
    "    return color;\n"                                                                                              \
    "}\n"

// The same with a vs_depth of its own, which leaves it in its place and gives fs_color nothing.
static const char placed_wgsl[] = OWN_WGSL
    "@vertex fn vs_depth(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
    "}\n";

// The screen's, which alone has the pass after.
static const char screen_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@vertex fn vs_screen(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
    "}\n"
    "@fragment fn fs_screen() -> @location(0) vec4f { return vec4f(1.0); }\n";

// What the pass "depth" is drawn with but for its name, its camera and its target.
static cog_scene_pass drawn_as;
static cog_gfx_texture depth;

static void render_depth(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = drawn_as;
    pass.name = "depth";
    pass.camera = scene_camera;
    pass.targets = (cog_gfx_pass){.depth = {.texture = depth, .clear = {1}}};
    scene_api->draw(scene, &pass);
    scene_api->draw(scene, &(cog_scene_pass){.name = "screen",
                                             .camera = scene_camera,
                                             .targets = {.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                                                         .depth = {.texture = depth, .keep = true}}});
    probe_read(target);
}

enum { LIT, UNLIT, OWN, PLACED, SPRITE, SCREEN, SHADERS };
static cog_gfx_shader shaders[SHADERS];

static bool settle_shaders(void) {
    for (int i = 0; i < SHADERS; i++)
        if (!settle_shader(shaders[i])) return false;
    return true;
}

// A square 40 wide at x, y, z, turned by rotation.
static cog_entity add_square(float x, float y, float z, cog_quat rotation, cog_material material) {
    const cog_transform transform = {{x, y, z}, rotation, {40, 40, 1}};
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component()},
                       (const void *const[]){&transform, &quad, &material}, 3);
}

static cog_material make_material(const cog_material_desc *desc) {
    return scene_api->material_create(core_api->new_resource_id(), desc);
}

// The scene, with the depth target, the shaders and the screen.
static void make_scene(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    depth = gfx_api->texture_create(core_api->new_resource_id(),
                                    &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                            .size = {target_width, target_height},
                                                            .render_target = true});
    shaders[LIT] = gfx_api->shader_get("cog:shaders/lit");
    shaders[UNLIT] = gfx_api->shader_get("cog:shaders/unlit");
    shaders[SPRITE] = gfx_api->shader_get("cog:shaders/sprite");
    shaders[OWN] = gfx_api->shader_create(core_api->new_resource_id(), OWN_WGSL, nullptr, 0);
    shaders[PLACED] = gfx_api->shader_create(core_api->new_resource_id(), placed_wgsl, nullptr, 0);
    shaders[SCREEN] = gfx_api->shader_create(core_api->new_resource_id(), screen_wgsl, nullptr, 0);
    // It writes no depth, or its shader's want of vs_depth would not keep it out of the pass.
    const cog_material white = make_material(&(cog_material_desc){.shader = shaders[SCREEN], .no_depth_write = true});
    const cog_entity screen = add_square(0, 0, -50, cog_quat_identity(), white);
    transform_of(scene_world, screen)->scale = (cog_vec3){target_width, target_height, 1};
}

// ---- what is drawn, and its holes

// The part of the 40 by 40 pixels about x, y that the pass drew.
static float get_drawn_part(const uint8_t *picture, int32_t x, int32_t y) {
    uint32_t drawn = 0;
    for (int32_t down = -20; down < 20; down++)
        for (int32_t right = -20; right < 20; right++) drawn += !pixel_in(picture, AT(x + right, y - down))[0];
    return (float)drawn / (40 * 40);
}

static void drawing_what_is_solid(void) {
    make_scene();
    const cog_quat unturned = cog_quat_identity();
    // Solid on its left half, and clear on its right.
    static const uint8_t texels[] = {255, 255, 255, 255, 255, 255, 255, 0};
    const cog_gfx_texture leaf = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {2, 1}});
    gfx_api->texture_update(leaf, &(cog_gfx_texture_region){.size = {2, 1}}, COG_BYTES(texels));
    const cog_material_texture texture = {"base_color_texture", leaf};
    const cog_material_sampler sampler = {"material_sampler", gfx_api->sampler_get("cog:samplers/nearest_clamp")};
    for (int i = LIT; i <= PLACED; i++) {
        // In the top row with a cutoff, in the middle with none, and fading below.
        cog_material_desc desc = {.shader = shaders[i], .textures = &texture, .texture_count = 1,
                                  .samplers = &sampler, .sampler_count = 1, .alpha_cutoff = .5f};
        const float x = (float)i * 80 - 280;
        add_square(x, 60, 0, unturned, make_material(&desc));
        desc.alpha_cutoff = 0;
        add_square(x, 0, 0, unturned, make_material(&desc));
        // Half gone, as it gets too small: the fade lasts from that size to .8 of it.
        const cog_entity fading = add_square(x, -60, 0, unturned, make_material(&desc));
        put(scene_world, fading, scene_api->smallest_size_component(), &(cog_smallest_size){40 * 1.41421356f / .9f});
    }
    // One that its entity's tint makes fainter than the cutoff.
    const cog_material cut = make_material(&(cog_material_desc){.shader = shaders[UNLIT], .alpha_cutoff = .5f});
    put(scene_world, add_square(60, 60, 0, unturned, cut), scene_api->tint_component(),
        &(cog_tint){{255, 255, 255, 64}});
    add_square(60, 0, 0, unturned, cut);
    // What is left out, the sprite by a material that is solid.
    add_square(140, 60, 0, unturned,
               make_material(&(cog_material_desc){.shader = shaders[UNLIT], .blend = COG_GFX_BLEND_ALPHA}));
    add_square(140, 0, 0, unturned,
               make_material(&(cog_material_desc){.shader = shaders[UNLIT], .no_depth_write = true}));
    const cog_gfx_sprite white = gfx_api->sprite_get("cog:sprites/white");
    const cog_material solid = make_material(&(cog_material_desc){.shader = shaders[SPRITE]});
    const cog_entity sprite = sprite_entity(scene_world, white, (cog_vec2){40, 40}, 220, 60);
    put(scene_world, sprite, scene_api->material_component(), &solid);
    CHECK(settle_sprite(white) && settle_shaders());
    static uint8_t picture[target_width * target_height * 4];
    CHECK(read_whole_target(picture));
    for (int i = LIT; i <= PLACED; i++) {
        // The game's own stands where its vs_color took it, and with nothing to cut by its vs_depth where it has one.
        // Its own rule counts where its fs_color runs alone.
        const bool is_own = i >= OWN;
        const int32_t place = i * 80 - 280, x = place + (is_own ? 20 : 0);
        const float left = is_own ? .75f : 1;
        CHECK_EQ_FLOAT(.5f * left, get_drawn_part(picture, x, 60), .001f);
        CHECK_EQ_UINT(0, pixel_in(picture, AT(x - 10, 60))[0]);
        CHECK_EQ_FLOAT(1, get_drawn_part(picture, i == PLACED ? place : x, 0), .001f);
        CHECK_EQ_FLOAT(.5f * left, get_drawn_part(picture, x, -60), .05f);
    }
    CHECK_EQ_FLOAT(0, get_drawn_part(picture, 60, 60), 0);
    CHECK_EQ_FLOAT(1, get_drawn_part(picture, 60, 0), 0);
    CHECK_EQ_FLOAT(0, get_drawn_part(picture, 140, 60), 0);
    CHECK_EQ_FLOAT(0, get_drawn_part(picture, 140, 0), 0);
    CHECK_EQ_FLOAT(0, get_drawn_part(picture, 220, 60), 0);
}

BODY(drawing_what_is_solid)

TEST_CHILD(draws_what_is_solid) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_depth, nullptr);
    run_offscreen(body_drawing_what_is_solid);
}

TEST(a_depth_pass_draws_what_is_solid_with_its_holes_by_lit_unlit_and_a_games_shader_where_it_moved_it) {
    struct test_child child;
    SPAWN(draws_what_is_solid, &child);
    check_child(&child);
}

// ---- a pass's faces and its bias

static void setting_faces_and_bias(void) {
    make_scene();
    const cog_material front = make_material(&(cog_material_desc){.shader = shaders[LIT], .cull = COG_GFX_CULL_BACK});
    // One seen from behind, one from its front, and one that leans away, a unit a pixel.
    add_square(-100, 0, 0, cog_quat_from_euler(0, 3.14159265f, 0), front);
    add_square(0, 0, 0, cog_quat_identity(), front);
    add_square(100, 0, 0, cog_quat_from_euler(0, .78539816f, 0), front);
    CHECK(settle_shaders());
    PROBE({AT(-100, 0), WHITE}, {AT(0, 0), BLACK}, {AT(100, 0), BLACK});
    drawn_as.shows_both_faces = true;
    CHECK(settle_shaders());
    PROBE({AT(-100, 0), BLACK}, {AT(0, 0), BLACK}, {AT(100, 0), BLACK});
    // The screen is .025 behind, 420,000 steps of 2^-24. A bias past it puts what it moves behind the screen.
    drawn_as = (cog_scene_pass){.depth_bias = 1e6f};
    CHECK(settle_shaders());
    PROBE({AT(0, 0), WHITE}, {AT(100, 0), WHITE});
    // The one that leans is .0005 deeper a pixel.
    drawn_as = (cog_scene_pass){.depth_bias_slope = 100};
    CHECK(settle_shaders());
    PROBE({AT(0, 0), BLACK}, {AT(100, 0), WHITE});
}

BODY(setting_faces_and_bias)

TEST_CHILD(sets_faces_and_bias) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_depth, nullptr);
    run_offscreen(body_setting_faces_and_bias);
}

TEST(a_pass_shows_both_faces_where_it_says_so_and_pushes_all_back_by_its_bias_and_what_leans_by_its_slope) {
    struct test_child child;
    SPAWN(sets_faces_and_bias, &child);
    check_child(&child);
}
