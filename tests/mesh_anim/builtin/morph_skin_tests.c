// Skinned meshes moved by their morph targets, then bent by their joints (architecture.md, Scene, Morphing, and Morph
// targets), by pixels, each test in a child stepping an offscreen cog_test_run: through lit, unlit and a game's own
// shader, each beside instances with a skin alone, with targets alone and with neither; and a character whose body and
// clothes a weight, and then a motion that bends them too, moves alike, in two views, the second of which shows more.

#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/moving.h"
#include "scene/builtin/offscreen.h"
#include "run.h"
#include "test.h"

#include "cog.h"

// The arm 3 to the right of the hips and turned to the left.
static const cog_joint bones[] = {
    {"hips", nullptr, {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{3, 0, 0}, QUARTER_TURN, {1, 1, 1}}},
};

// A skin of one joint, bound where x moves the mesh to.
static cog_skin create_skin(cog_skeleton skeleton, const char *joint, float x) {
    const cog_skin_joint bound = {joint, cog_mat4_translate((cog_vec3){x, 0, 0}), {{x - 1, -1, 0}, {x + 1, 1, 0}}};
    return mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
}

// A square from -1 to 1 facing the camera that follows its first joint alone. Its target Size moves each corner by
// moved; NULL for no target.
static cog_mesh make_square(const cog_vec3 moved[4]) {
    static const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    static const float x[4] = {-1, 1, 1, -1}, y[4] = {-1, -1, 1, 1};
    struct {
        cog_vec3 position, normal;
        uint8_t joints[4];
        float weights[4];
    } vertices[4];
    for (int i = 0; i < 4; i++) vertices[i] = (typeof(vertices[0])){{x[i], y[i], 0}, {0, 0, 1}, {0}, {1}};
    const cog_morph_target size = {"Size", .positions = {moved, 4 * sizeof *moved}};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(),
        (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [1] = COG_GFX_VERTEX_FLOAT32X3,
                           [5] = COG_GFX_VERTEX_UINT8X4, [6] = COG_GFX_VERTEX_FLOAT32X4}},
        COG_BYTES(vertices), COG_BYTES(indices), &size, moved != nullptr);
}

static const cog_vec3 to_the_right[4] = {{}, {2, 0, 0}, {2, 0, 0}, {}}, down[4] = {{0, -2, 0}, {0, -2, 0}, {}, {}};

static cog_material make_material(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
}

// The place at x, y, where what stands has 10 pixels for each unit of its own.
static cog_transform get_place(float x, float y) {
    return (cog_transform){{x, y, 0}, unturned, {10, 10, 10}};
}

// An entity that draws mesh, below character with skin.
static cog_entity wear(cog_entity character, cog_mesh mesh, cog_material material, cog_skin skin) {
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->node_component(),
                                               scene_api->mesh_component(), scene_api->material_component(),
                                               mesh_anim_api->skin_component()},
                       (const void *const[]){&(cog_transform){{}, unturned, unscaled}, &(cog_node){.parent = character},
                                             &mesh, &material, &skin}, 5);
}

static bool set_size(cog_entity entity, float weight) {
    return mesh_anim_api->morph_set_weight(scene, entity, "Size", weight);
}

// ---- beside the others, in each shader

// Green, at the vertex moved, then bent.
static const char own_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/morph\n"
    "#include cog:wgsl/skin\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @builtin(vertex_index) v: u32,\n"
    "                    @location(0) position: vec3f, @location(5) joints: vec4u,\n"
    "                    @location(6) weights: vec4f) -> @builtin(position) vec4f {\n"
    "    let shape = cog_morph(i, v, CogShape(position, vec3f(0.0), vec4f(0.0)));\n"
    "    let world = cog_world(i) * cog_skin(i, joints, weights);\n"
    "    return scene.projection * scene.view * world * vec4f(shape.position, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(0.0, 1.0, 0.0, 1.0); }\n";

static void check_beside(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_gfx_shader shaders[] = {gfx_api->shader_get("cog:shaders/lit"), gfx_api->shader_get("cog:shaders/unlit"),
                                      gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0)};
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_skin skin = create_skin(skeleton, "arm", 0);
    const cog_mesh mesh = make_square(to_the_right), plain = make_square(nullptr);
    for (int row = 0; row < 3; row++) {
        const cog_material material = make_material(shaders[row]);
        const float y = 60 - 60 * (float)row;
        for (int i = 0; i < 3; i++) {
            const cog_entity hero =
                create_character(scene_world, (cog_entity){}, get_place(-280 + 120 * (float)i, y), skeleton);
            wear(hero, i < 2 ? mesh : plain, material, skin);
            if (i < 2) CHECK(set_size(hero, i == 0));
        }
        CHECK(set_size(put_shape(get_place(80, y), mesh, material), 1));
        put_shape(get_place(200, y), mesh, material);
    }
    CHECK(step_until_dispatch_ready());
    for (int i = 0; i < 3; i++) CHECK(settle_shader(shaders[i]));
    scene_inspect(true);
    // From the left, a line below for each: a skin and Size on, longer upward, since the arm has what was to the mesh's
    // right above it; a skin and Size at 0; a skin and no target; Size on and no skin, longer to the right; neither.
#define ROW(y, color)                                                                                                  \
    {AT(-250, y), color}, {AT(-250, (y) + 25), color}, {AT(-230, y), BLACK}, {AT(-280, y), BLACK},                     \
        {AT(-130, y), color}, {AT(-130, (y) + 25), BLACK}, {AT(-160, y), BLACK},                                       \
        {AT(-10, y), color}, {AT(-10, (y) + 25), BLACK}, {AT(-40, y), BLACK},                                          \
        {AT(80, y), color}, {AT(105, y), color}, {AT(80, (y) + 25), BLACK},                                            \
        {AT(200, y), color}, {AT(225, y), BLACK}, {AT(200, (y) + 25), BLACK}
    PROBE(ROW(60, WHITE), ROW(0, WHITE), ROW(-60, GREEN));
#undef ROW
    // In each shader the mesh without targets is a draw, and the other's four instances are one.
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(3 * 2, pass->draw_count);
}

BODY(check_beside)

TEST_CHILD(draws_beside) {
    compose_moving();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_beside);
}

TEST(a_skinned_mesh_is_moved_by_its_targets_then_bent_in_every_shader_beside_ones_with_a_skin_or_targets_or_neither) {
    struct test_child child;
    SPAWN(draws_beside, &child);
    check_child(&child);
}

// ---- a body and its clothes

// The camera's view, then one that shows layer 2 too, 300 pixels to the right.
static void render_two_views(void *, cog_gfx_texture target) {
    draw_scene(nullptr, target);
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_translate((cog_vec3){300, 0, 0}),
        .projection = cog_mat4_ortho(-target_width / 2, target_width / 2, -target_height / 2, target_height / 2,
                                     -1000, 1000),
        .layers = 3,
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void check_clothes(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material material = make_material(unlit);
    const cog_mesh body = make_square(to_the_right);
    const cog_entity hero = create_character(scene_world, (cog_entity){}, get_place(-150, 0), skeleton);
    wear(hero, body, material, create_skin(skeleton, "arm", 0));
    wear(hero, make_square(down), material, create_skin(skeleton, "hips", 0));
    const cog_entity cape = wear(hero, body, material, create_skin(skeleton, "hips", -5));
    put(scene_world, cape, scene_api->visibility_component(), &(cog_visibility){true, 2});
    CHECK(set_size(hero, 1));
    CHECK(step_until_dispatch_ready() && settle_shader(unlit));
    // The body on the arm, longer upward, the clothes on the hips, longer downward, and the cape to their left, longer
    // to the right, which the second view alone shows.
#define SIZED(x, cape)                                                                                                 \
    {AT((x) + 30, 25), WHITE}, {AT((x) + 30, 35), BLACK}, {AT(x, -25), WHITE}, {AT(x, -35), BLACK},                    \
        {AT((x) - 50, 0), cape}, {AT((x) - 25, 0), cape}, {AT((x) - 65, 0), BLACK}
    PROBE(SIZED(-150, BLACK), SIZED(150, WHITE));
#undef SIZED

    // A motion that raises the arm above the hips and has half of Size at once.
    const cog_motion_track tracks[] = {
        {"arm", COG_MOTION_TRACK_MOVE, false, 1, (const float[]){0}, (const float[]){0, 3, 0}},
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = (const float[]){0}, .values = (const float[]){0.5f},
         .target = "Size"},
    };
    const cog_motion stretch =
        mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, 2});
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, "Size"));
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, stretch, COG_MOTION_HOLD, 0));
#define STRETCHED(x, cape)                                                                                             \
    {AT((x) + 30, 0), BLACK}, {AT(x, 45), WHITE}, {AT(x, 55), BLACK}, {AT(x, 15), BLACK}, {AT(x, -15), WHITE},         \
        {AT(x, -25), BLACK}, {AT((x) - 35, 0), cape}, {AT((x) - 25, 0), BLACK}
    PROBE(STRETCHED(-150, BLACK), STRETCHED(150, WHITE));
#undef STRETCHED
}

BODY(check_clothes)

TEST_CHILD(draws_clothes) {
    compose_moving();
    platform_api->on_render(render_two_views, nullptr);
    run_offscreen(body_check_clothes);
}

TEST(a_body_and_its_clothes_follow_one_weight_and_a_motion_that_bends_and_moves_them_in_each_view_that_shows_them) {
    struct test_child child;
    SPAWN(draws_clothes, &child);
    check_child(&child);
}
