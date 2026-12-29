// A mesh bent by joints' matrices (api.md, scene; architecture.md, Scene, Skinning), given by a subscriber of
// COG_SCENE_DRAW_HOOK of the test's own, each in a child stepping an offscreen cog_test_run and read back at pixels:
// through lit, unlit and a game's own shader, by joints and weights of each format, weights adding up to more than 1,
// instances of one draw each by its own matrices and one given none in its bind pose; a mesh with no joints left as it
// is by a game's own shader and material that bend another, and one lacking another location not drawn; lit's
// normals under uneven scale and with corners scaled to nothing; bent meshes, a sprite and a text in one view; and
// matrices uploaded once for two views, the second's outgrowing the buffer the first drew with, and drawn as before
// after a device loss.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

// The entities bent, each by its first count matrices, at most 2, the others of count moving nothing.
static struct bent {
    cog_entity entity;
    cog_mat4 joints[2];
    uint32_t count;
} bent[4];

static uint32_t bent_count;

// Has entity's mesh bent by joints first and second.
static void bend(cog_entity entity, cog_mat4 first, cog_mat4 second) {
    bent[bent_count++] = (struct bent){entity, {first, second}, 2};
}

static cog_joint_matrix make_joint_matrix(const cog_mat4 *m) {
    cog_joint_matrix joint;
    for (int row = 0; row < 3; row++)
        joint.rows[row] = (cog_vec4){m->m[row], m->m[4 + row], m->m[8 + row], m->m[12 + row]};
    return joint;
}

static void give_joints(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        for (uint32_t b = 0; b < bent_count && !draw->first_joints[i]; b++) {
            if (!cog_entity_equal(draw->entities[i], bent[b].entity)) continue;
            cog_joint_matrix *joints =
                scene_api->joint_matrices_add(draw->scene, bent[b].count, &draw->first_joints[i]);
            const cog_mat4 still = cog_mat4_identity();
            for (uint32_t j = 0; j < bent[b].count; j++)
                joints[j] = make_joint_matrix(j < 2 ? &bent[b].joints[j] : &still);
        }
    }
}

// Registers the builtins and the subscriber, and runs body offscreen, drawn by render.
static void run_bending(cog_render_fn render, cog_test_fn body) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, give_joints, nullptr);
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body);
}

// ---- the meshes: a square from -1 to 1 facing the camera, of 2 joints

typedef struct corner {
    float position[3], normal[3];
} corner;

static const uint32_t square_indices[6] = {0, 1, 2, 0, 2, 3};

static corner make_corner(int i, cog_vec3 normal) {
    static const float x[4] = {-1, 1, 1, -1}, y[4] = {-1, -1, 1, 1};
    return (corner){{x[i], y[i], 0}, {normal.x, normal.y, normal.z}};
}

// One with joints as bytes and weights as floats, the first joint's of its left corners and of its right ones given.
static cog_mesh make_mesh(cog_vec3 normal, float left, float right) {
    struct {
        corner corner;
        uint8_t joints[4];
        float weights[4];
    } vertices[4];
    for (int i = 0; i < 4; i++) {
        float first = i == 0 || i == 3 ? left : right;
        vertices[i] = (typeof(vertices[0])){make_corner(i, normal), {0, 1}, {first, 1 - first}};
    }
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [1] = COG_GFX_VERTEX_FLOAT32X3,
                                                     [5] = COG_GFX_VERTEX_UINT8X4, [6] = COG_GFX_VERTEX_FLOAT32X4}},
                                  COG_BYTES(vertices), COG_BYTES(square_indices));
}

// One with joints in 16 bits, in the last two of the four, and normalized weights, each of them 1, so 2 together.
static cog_mesh make_mesh_of_short_joints(void) {
    struct {
        corner corner;
        uint16_t joints[4];
        uint8_t weights[4];
    } vertices[4];
    for (int i = 0; i < 4; i++)
        vertices[i] = (typeof(vertices[0])){make_corner(i, (cog_vec3){0, 0, 1}), {0, 0, 0, 1}, {0, 0, 255, 255}};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [1] = COG_GFX_VERTEX_FLOAT32X3,
                                                     [5] = COG_GFX_VERTEX_UINT16X4, [6] = COG_GFX_VERTEX_UNORM8X4}},
                                  COG_BYTES(vertices), COG_BYTES(square_indices));
}

// An entity drawing mesh, 40 pixels across, at x, y.
static cog_entity draw_at(cog_mesh mesh, float x, float y, cog_material material) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {20, 20, 1}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component()},
                       (const void *const[]){&transform, &mesh, &material}, 3);
}

static cog_material make_material(cog_gfx_shader shader, cog_gfx_blend blend) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader, .blend = blend});
}

static cog_mat4 make_move(float x) {
    return cog_mat4_translate((cog_vec3){x, 0, 0});
}

// ---- through lit, unlit and a game's own shader

static const char bending_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/skin\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) position: vec3f, @location(5) joints: vec4u,\n"
    "                    @location(6) weights: vec4f) -> @builtin(position) vec4f {\n"
    "    let world = cog_world(i) * cog_skin(i, joints, weights);\n"
    "    return scene.projection * scene.view * world * vec4f(position, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(0.0, 1.0, 0.0, 1.0); }\n";

static void bending(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Under a white ambient light alone, lit draws the base colour, white.
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit"), unlit = gfx_api->shader_get("cog:shaders/unlit"),
                   own = gfx_api->shader_create(core_api->new_resource_id(), bending_wgsl, nullptr, 0);
    cog_mesh bytes = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f), shorts = make_mesh_of_short_joints();
    // By lit, three of one draw: one moved 2 of its own 20 pixels right by half of each joint, one as far left, and
    // one given nothing.
    cog_material of_lit = make_material(lit, COG_GFX_BLEND_NONE);
    bend(draw_at(bytes, -220, 50, of_lit), make_move(1), make_move(3));
    bend(draw_at(bytes, 0, 50, of_lit), make_move(-3), make_move(-1));
    draw_at(bytes, 220, 50, of_lit);
    // By the others, from joints and weights of the other formats.
    bend(draw_at(shorts, -220, -50, make_material(unlit, COG_GFX_BLEND_NONE)), make_move(1), make_move(3));
    bend(draw_at(shorts, 0, -50, make_material(own, COG_GFX_BLEND_NONE)), make_move(-3), make_move(-1));
    CHECK(settle_shader(own) && settle_shader(unlit) && settle_shader(lit));
    scene_inspect(true);
    PROBE({AT(-220, 50), BLACK}, {AT(-180, 50), WHITE}, {AT(-195, 50), WHITE}, {AT(-165, 50), WHITE},
          {AT(0, 50), BLACK}, {AT(-40, 50), WHITE}, {AT(220, 50), WHITE}, {AT(220, 75), BLACK},
          {AT(-220, -50), BLACK}, {AT(-180, -50), WHITE}, {AT(-165, -50), WHITE},
          {AT(0, -50), BLACK}, {AT(-40, -50), GREEN}, {AT(-55, -50), GREEN});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(3, pass->draw_count);
    uint32_t most = 0;
    for (uint32_t i = 0; i < 3; i++)
        if (pass->draws[i].instance_count > most) most = pass->draws[i].instance_count;
    CHECK_EQ_UINT(3, most);
}

BODY(bending)

TEST_CHILD(bends) {
    run_bending(render_scene, body_bending);
}

TEST(joints_bend_a_mesh_through_lit_unlit_and_a_games_own_shader_each_instance_of_a_draw_by_its_own) {
    struct test_child child;
    SPAWN(bends, &child);
    check_child(&child);
}

// ---- a game's own shader on a mesh with no joints

// bending_wgsl reading a UV too.
static const char bending_with_uv_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/skin\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) position: vec3f, @location(2) uv: vec2f,\n"
    "                    @location(5) joints: vec4u, @location(6) weights: vec4f) -> @builtin(position) vec4f {\n"
    "    let world = cog_world(i) * cog_skin(i, joints, weights);\n"
    "    return scene.projection * scene.view * world * vec4f(position + vec3f(uv, 0.0), 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(1.0); }\n";

static cog_mesh make_mesh_without_joints(void) {
    corner vertices[4];
    for (int i = 0; i < 4; i++) vertices[i] = make_corner(i, (cog_vec3){0, 0, 1});
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(vertices), COG_BYTES(square_indices));
}

static void sharing_a_material(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader own = gfx_api->shader_create(core_api->new_resource_id(), bending_wgsl, nullptr, 0),
                   with_uv = gfx_api->shader_create(core_api->new_resource_id(), bending_with_uv_wgsl, nullptr, 0);
    // The mesh with no joints is given matrices too, which its weights of 0 leave out.
    cog_mesh with_joints = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f), without = make_mesh_without_joints();
    cog_material material = make_material(own, COG_GFX_BLEND_NONE);
    cog_entity body = draw_at(with_joints, -200, 0, material), sword = draw_at(without, 0, 0, material);
    bend(body, make_move(1), make_move(3));
    bend(sword, make_move(1), make_move(3));
    draw_at(without, 200, 0, make_material(with_uv, COG_GFX_BLEND_NONE));
    CHECK(settle_shader(own) && settle_shader(with_uv));
#define BODY_BENT_AND_SWORD_NOT {AT(-200, 0), BLACK}, {AT(-160, 0), GREEN}, {AT(0, 0), GREEN}, {AT(40, 0), BLACK}
    PROBE(BODY_BENT_AND_SWORD_NOT, {AT(200, 0), BLACK});

    // What is the test's goes with a lost device, and is made again; the zeros are scene's.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(own) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    own = gfx_api->shader_create(core_api->new_resource_id(), bending_wgsl, nullptr, 0);
    material = make_material(own, COG_GFX_BLEND_NONE);
    with_joints = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f), without = make_mesh_without_joints();
    put(scene_world, body, scene_api->mesh_component(), &with_joints);
    put(scene_world, sword, scene_api->mesh_component(), &without);
    put(scene_world, body, scene_api->material_component(), &material);
    put(scene_world, sword, scene_api->material_component(), &material);
    CHECK(settle_shader(own));
    PROBE(BODY_BENT_AND_SWORD_NOT);
}

BODY(sharing_a_material)

TEST_CHILD(bends_a_body_and_not_its_sword) {
    run_bending(render_scene, body_sharing_a_material);
}

TEST(one_shader_and_material_draw_a_bent_mesh_and_one_with_no_joints_and_one_lacking_a_uv_it_reads_is_logged) {
    struct test_child child;
    SPAWN(bends_a_body_and_not_its_sword, &child);
    const char *logged = after_version(&child);
    const char *why = "vs_color reads location 2, which the mesh's layout does not have";
    const char *first = strstr(logged, why);
    CHECK(first);
    CHECK(!strstr(first + 1, why));
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- lit's normals

// Checks that the pixels at x, above and below 0, are lit, and alike within 1.
static void check_twins(const uint8_t *target, int32_t x) {
    const uint8_t *above = pixel_in(target, AT(x, 50)), *below = pixel_in(target, AT(x, -50));
    CHECK(below[0] > 20);
    CHECK(probe_near(above, below, 1));
}

static void lighting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_quat down = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-40));
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{0, 0, 0}, down, {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = 2,
                                                   .layers = 1}}, 2);
    cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    cog_material material = make_material(lit, COG_GFX_BLEND_NONE);
    // Each above, and below it one not bent that is to look the same. Scaled to half along y, a normal leans twice as
    // far along it.
    cog_mat4 flattened = cog_mat4_scale((cog_vec3){1, 0.5f, 1});
    bend(draw_at(make_mesh((cog_vec3){0, 0.02f, 0.01f}, 1, 1), -200, 50, material), flattened, flattened);
    draw_at(make_mesh((cog_vec3){0, 0.04f, 0.01f}, 1, 1), -200, -50, material);
    // The right corners' joint scaled to 0, so that they meet at one point; and one scaled to 0 along z, which keeps
    // the square as it is.
    cog_mat4 still = cog_mat4_identity(), gone = cog_mat4_scale((cog_vec3){0, 0, 0}),
             thin = cog_mat4_scale((cog_vec3){1, 1, 0});
    cog_mesh facing = make_mesh((cog_vec3){0, 0, 1}, 1, 0);
    bend(draw_at(facing, 0, 50, material), still, gone);
    draw_at(facing, 0, -50, material);
    bend(draw_at(facing, 200, 50, material), thin, thin);
    draw_at(facing, 200, -50, material);
    CHECK(settle_shader(lit));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
    check_twins(target, -200);
    check_twins(target, -10);
    check_twins(target, -3);
    check_twins(target, 200);
}

BODY(lighting)

TEST_CHILD(lights_bent) {
    run_bending(render_scene, body_lighting);
}

TEST(a_bent_meshs_normals_are_right_under_uneven_scale_and_with_corners_scaled_to_nothing) {
    struct test_child child;
    SPAWN(lights_bent, &child);
    check_child(&child);
}

// ---- bent meshes, a sprite and a text in one view

static void set_draw_order(cog_entity entity, int32_t order) {
    put(scene_world, entity, scene_api->draw_order_component(), &(cog_draw_order){order});
}

static void mixing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    cog_mesh mesh = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f);
    cog_material blended = make_material(unlit, COG_GFX_BLEND_ALPHA);
    // Blended, so drawn in this order: a sprite, a bent mesh, a text, and another bent mesh of the same draw's look.
    const cog_color red = {255, 0, 0, 255};
    cog_entity sprite =
        sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"), (cog_vec2){40, 40}, -240, 0);
    write_sprite_color(scene_world, sprite, red);
    cog_entity first = draw_at(mesh, -120, 0, blended), last = draw_at(mesh, 200, 0, blended);
    cog_entity text = text_entity(scene_world,
                                  gfx_api->text_create(core_api->new_resource_id(),
                                                       gfx_api->font_get("cog:fonts/default"), "|",
                                                       &(cog_gfx_text_style){.size = 128}),
                                  red, 40, 0);
    bend(first, make_move(1), make_move(3));
    bend(last, make_move(-3), make_move(-1));
    set_draw_order(sprite, 1);
    set_draw_order(first, 2);
    set_draw_order(text, 3);
    set_draw_order(last, 4);
    while (!mesh_of(scene_world, text).id) CHECK(platform_api->test_step());
    CHECK(settle_shader(unlit) && settle_shader(gfx_api->shader_get("cog:shaders/text")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    const cog_bounds *bounds = ecs_api->entity_read(scene_world, text, scene_api->bounds_component());
    CHECK(bounds);
    const cog_vec3 middle = cog_vec3_scale(cog_vec3_add(bounds->box.min, bounds->box.max), 0.5f);
    PROBE({AT(-240, 0), RED}, {AT(-120, 0), BLACK}, {AT(-80, 0), WHITE}, {AT(-65, 0), WHITE},
          {AT((int32_t)middle.x, (int32_t)middle.y), RED}, {AT((int32_t)middle.x - 25, (int32_t)middle.y), BLACK},
          {AT(200, 0), BLACK}, {AT(160, 0), WHITE});
}

BODY(mixing)

TEST_CHILD(bends_beside_a_sprite_and_a_text) {
    run_bending(render_scene, body_mixing);
}

TEST(bent_meshes_a_sprite_and_a_text_drawn_by_turns_in_one_view_are_each_right) {
    struct test_child child;
    SPAWN(bends_beside_a_sprite_and_a_text, &child);
    check_child(&child);
}

// ---- two views, and a device loss

// The camera's view, then one of the pass's own over it, 200 further left, showing layer 2 too.
static void render_two_views(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_translate((cog_vec3){200, 0, 0}),
        .projection = cog_mat4_ortho(-target_width / 2, target_width / 2, -target_height / 2, target_height / 2,
                                     -1000, 1000),
        .layers = 3,
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void sharing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material = make_material(unlit, COG_GFX_BLEND_NONE);
    cog_mesh mesh = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f);
    cog_entity in_both = draw_at(mesh, -200, 0, material), in_second = draw_at(mesh, 0, 0, material);
    put(scene_world, in_second, scene_api->visibility_component(), &(cog_visibility){true, 2});
    bend(in_both, make_move(1), make_move(3));
    CHECK(settle_shader(unlit));
    // The first frame to have it, so more than its first view's buffer holds.
    bend(in_second, make_move(-3), make_move(-1));
    bent[1].count = 500;
#define BENT_IN_TWO_VIEWS                                                                                              \
    {AT(-200, 0), BLACK}, {AT(-160, 0), WHITE}, {AT(0, 0), BLACK}, {AT(40, 0), WHITE}, {AT(200, 0), BLACK},            \
        {AT(160, 0), WHITE}
    PROBE(BENT_IN_TWO_VIEWS);
    uint64_t uploaded = scene_uploaded_joint_matrices_get();
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(uploaded + 502, scene_uploaded_joint_matrices_get());

    // The buffer goes with a lost device, and scene makes it again; the mesh does too, and is the test's to make again.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(unlit) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    mesh = make_mesh((cog_vec3){0, 0, 1}, 0.5f, 0.5f);
    put(scene_world, in_both, scene_api->mesh_component(), &mesh);
    put(scene_world, in_second, scene_api->mesh_component(), &mesh);
    CHECK(settle_shader(unlit));
    PROBE(BENT_IN_TWO_VIEWS);
}

BODY(sharing)

TEST_CHILD(bends_in_two_views) {
    run_bending(render_two_views, body_sharing);
}

TEST(joints_matrices_go_up_once_for_two_views_the_seconds_leaving_the_firsts_and_again_after_a_device_loss) {
    struct test_child child;
    SPAWN(bends_in_two_views, &child);
    check_child(&child);
}
