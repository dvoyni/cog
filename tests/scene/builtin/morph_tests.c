// A mesh drawn from vertices already moved (api.md, scene; architecture.md, Scene, Morphing), which subscribers of the
// test's own ask room for at COG_SCENE_DRAW_HOOK and write at COG_SCENE_MOVE_VERTICES_HOOK, by a write of the buffer or
// by a dispatch, each in a child stepping an offscreen cog_test_run and read back at pixels: through a game's own
// shader, lit and unlit, some of a draw's instances moved and some not, and a mesh without the flag left as it is;
// lit's normals, tangents and flat triangles, each beside a mesh made so; a moved mesh, a skinned one, one that is
// both, a sprite and a text in one view; and two views and two scenes in one frame, whose buffer grows between the
// views.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

// ---- the subscribers

typedef enum writer { BY_WRITE, BY_DISPATCH, NOT_MOVED } writer;

// What the entities are given: 4 vertices moved, and one joint's matrix.
static struct given {
    cog_scene scene;
    cog_entity entity;
    writer writer;
    cog_vec3 corners[4], normal; // normal {0} for none
    float joint_x;               // moved along x by a joint, 0 for none
    uint32_t first_vertex;       // in the frame, 0 for none yet
    bool is_written;             // in the frame's last buffer
} given[12];

static uint32_t given_count, new_buffer_count;
static uint32_t joint_count; // that each asks for

static cog_gfx_pipeline mover;

static const char mover_wgsl[] =
    "#include cog:wgsl/packed_normal\n"
    "struct Job { corners: array<vec4f, 4>, normal: vec3f, first: u32 }\n"
    "@group(0) @binding(0) var<uniform> job: Job;\n"
    "@group(0) @binding(1) var<storage, read_write> moved: array<vec4u>;\n"
    "@compute @workgroup_size(4) fn cs_main(@builtin(global_invocation_id) id: vec3u) {\n"
    "    let normal = cog_pack_normal(job.normal);\n"
    "    moved[job.first + id.x] = vec4u(bitcast<vec3u>(job.corners[id.x].xyz), normal);\n"
    "}\n";

static void ask(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        for (uint32_t g = 0; g < given_count; g++) {
            struct given *of = &given[g];
            if (of->scene.id != draw->scene.id || !cog_entity_equal(draw->entities[i], of->entity)) continue;
            CHECK_EQ_UINT(0, draw->first_vertices[i]);
            if (of->writer != NOT_MOVED && !of->first_vertex)
                of->first_vertex = scene_api->moved_vertices_add(draw->scene, 4);
            draw->first_vertices[i] = of->first_vertex;
            if (!of->joint_x || draw->first_joints[i]) continue;
            cog_joint_matrix *joints =
                scene_api->joint_matrices_add(draw->scene, joint_count, &draw->first_joints[i]);
            for (uint32_t j = 0; j < joint_count; j++)
                joints[j] = (cog_joint_matrix){{{1, 0, 0, of->joint_x}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
        }
}

static void write_vertices(cog_gfx_buffer buffer, const struct given *of) {
    if (of->writer == BY_WRITE) {
        cog_moved_vertex vertices[4];
        // The normal is {0, 0, 1} packed, or none.
        for (int i = 0; i < 4; i++)
            vertices[i] = (cog_moved_vertex){of->corners[i], of->normal.z == 1 ? 0 : 0x80008000u};
        gfx_api->buffer_update(buffer, of->first_vertex * sizeof *vertices, COG_BYTES(vertices));
        return;
    }
    struct {
        cog_vec4 corners[4];
        cog_vec3 normal;
        uint32_t first;
    } job = {.normal = of->normal, .first = of->first_vertex};
    for (int i = 0; i < 4; i++)
        job.corners[i] = (cog_vec4){of->corners[i].x, of->corners[i].y, of->corners[i].z, 0};
    gfx_api->set_pipeline(mover);
    COG_GFX_SET_GROUP(0, {.data = COG_BYTES(job)}, {.buffer = buffer});
    gfx_api->dispatch(1, 1, 1);
}

static void move(void *, void *data) {
    const cog_scene_move_vertices_data *moving = data;
    new_buffer_count += moving->is_new;
    for (uint32_t g = 0; g < given_count; g++) {
        struct given *of = &given[g];
        if (of->scene.id != moving->scene.id || !of->first_vertex || (of->is_written && !moving->is_new)) continue;
        write_vertices(moving->buffer, of);
        of->is_written = true;
    }
}

static void begin_frame(void) {
    for (uint32_t g = 0; g < given_count; g++) {
        given[g].first_vertex = 0;
        given[g].is_written = false;
    }
}

static void render_moved(void *, cog_gfx_texture target) {
    begin_frame();
    render_scene(nullptr, target);
}

// Registers the builtins and the subscribers, and runs body offscreen, drawn by render.
static void run_moving(cog_render_fn render, cog_test_fn body) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, ask, nullptr);
    cog_hook_subscribe(COG_SCENE_MOVE_VERTICES_HOOK, move, nullptr);
    test_get_apis();
    joint_count = 1;
    platform_api->on_render(render, nullptr);
    run_offscreen(body);
}

// Makes the scene, cleared to black, and the dispatch's pipeline, once scene's includes are there.
static bool make_moving_scene(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), mover_wgsl, nullptr, 0);
    mover = gfx_api->pipeline_create(core_api->new_resource_id(),
                                     &(cog_gfx_pipeline_desc){.shader = shader, .compute = "cs_main"});
    while (gfx_api->pipeline_get_state(mover) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(mover) == COG_RESOURCE_READY;
}

// ---- the meshes: a square from -1 to 1 facing the camera

// Its corners, those at the right out at right, and those at the top as far back as back.
typedef struct corner_list {
    cog_vec3 at[4];
} corner_list;

static corner_list list_corners(float right, float back) {
    return (corner_list){{{-1, -1, 0}, {right, -1, 0}, {right, 1, -back}, {-1, 1, -back}}};
}

// What a mesh has beside its corners: a normal and a tangent, {0} for neither, one joint, and the flag.
typedef struct mesh_parts {
    cog_vec3 normal;
    cog_vec4 tangent; // with a UV
    bool has_joint, has_targets;
} mesh_parts;

static cog_mesh make_mesh(corner_list corners, mesh_parts parts) {
    const bool has_normal = cog_vec3_length(parts.normal) > 0, has_tangent = parts.tangent.w != 0;
    float vertices[4 * 17];
    uint32_t count = 0;
    for (int i = 0; i < 4; i++) {
        const float each[] = {corners.at[i].x, corners.at[i].y, corners.at[i].z};
        for (int c = 0; c < 3; c++) vertices[count++] = each[c];
        const float normal[] = {parts.normal.x, parts.normal.y, parts.normal.z};
        for (int c = 0; c < 3 && has_normal; c++) vertices[count++] = normal[c];
        const float uv_and_tangent[] = {0, 0, parts.tangent.x, parts.tangent.y, parts.tangent.z, parts.tangent.w};
        for (int c = 0; c < 6 && has_tangent; c++) vertices[count++] = uv_and_tangent[c];
        // Four joints of 0, and all the weight on the first.
        for (int c = 0; c < 5 && parts.has_joint; c++) vertices[count++] = c == 1;
    }
    const cog_mesh_layout layout = {{
        [0] = COG_GFX_VERTEX_FLOAT32X3,
        [1] = has_normal ? COG_GFX_VERTEX_FLOAT32X3 : COG_GFX_VERTEX_NONE,
        [2] = has_tangent ? COG_GFX_VERTEX_FLOAT32X2 : COG_GFX_VERTEX_NONE,
        [3] = has_tangent ? COG_GFX_VERTEX_FLOAT32X4 : COG_GFX_VERTEX_NONE,
        [5] = parts.has_joint ? COG_GFX_VERTEX_UINT8X4 : COG_GFX_VERTEX_NONE,
        [6] = parts.has_joint ? COG_GFX_VERTEX_FLOAT32X4 : COG_GFX_VERTEX_NONE,
    }};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    return scene_api->mesh_create_with_extra(
        core_api->new_resource_id(), layout, (cog_bytes){vertices, count * sizeof *vertices}, COG_BYTES(indices),
        parts.has_targets ? &(cog_mesh_extra){.flag = "HAS_MORPH_TARGETS"} : nullptr);
}

// An entity drawing mesh, 40 pixels across, at x, y.
static cog_entity draw_in(cog_world world, cog_mesh mesh, float x, float y, cog_material material) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {20, 20, 20}};
    return entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                                    scene_api->material_component()},
                     (const void *const[]){&transform, &mesh, &material}, 3);
}

static cog_entity draw_at(cog_mesh mesh, float x, float y, cog_material material) {
    return draw_in(scene_world, mesh, x, y, material);
}

static void give(cog_entity entity, struct given what, corner_list corners) {
    if (!what.scene.id) what.scene = scene;
    what.entity = entity;
    memcpy(what.corners, corners.at, sizeof what.corners);
    given[given_count++] = what;
}

// Has entity's square twice as wide, 40 pixels more to the right.
static void widen(cog_entity entity, writer writer) {
    give(entity, (struct given){.writer = writer, .normal = {0, 0, 1}}, list_corners(3, 0));
}

static cog_material make_material(cog_gfx_shader shader, cog_gfx_blend blend) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader, .blend = blend});
}

// ---- through a game's own shader, lit and unlit

// Green, at the moved position.
static const char own_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/morph\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @builtin(vertex_index) v: u32,\n"
    "                    @location(0) position: vec3f) -> @builtin(position) vec4f {\n"
    "    let shape = cog_morph(i, v, CogShape(position, vec3f(0.0), vec4f(0.0)));\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(shape.position, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(0.0, 1.0, 0.0, 1.0); }\n";

// The square at x, y drawn in color, 40 pixels across, and 80 for one widened.
#define OWN_SHAPE(x, y, color) {AT((x) - 15, y), color}, {AT((x) + 15, y), color}, {AT((x) + 30, y), BLACK}
#define WIDENED(x, y, color) {AT((x) - 15, y), color}, {AT((x) + 50, y), color}, {AT((x) + 70, y), BLACK}

static void moving(void) {
    CHECK(make_moving_scene());
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_gfx_shader own = gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0),
                         lit = gfx_api->shader_get("cog:shaders/lit"), unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_vec3 facing = {0, 0, 1};
    const cog_mesh with = make_mesh(list_corners(1, 0), (mesh_parts){.normal = facing, .has_targets = true}),
                   without = make_mesh(list_corners(1, 0), (mesh_parts){.normal = facing});
    // Of one draw, two given vertices and one none; and with the same material a mesh without targets, which leaves
    // out those it is given.
    const cog_material of_own = make_material(own, COG_GFX_BLEND_NONE), of_lit = make_material(lit, COG_GFX_BLEND_NONE),
                       of_unlit = make_material(unlit, COG_GFX_BLEND_NONE);
    widen(draw_at(with, -240, 60, of_own), BY_WRITE);
    draw_at(with, -80, 60, of_own);
    widen(draw_at(with, 80, 60, of_own), BY_DISPATCH);
    widen(draw_at(without, 240, 60, of_own), BY_WRITE);
    // In draws of their own, so that no more than one of the draws begins at instance 0.
    widen(draw_at(with, -240, 0, of_lit), BY_DISPATCH);
    draw_at(with, -80, 0, of_lit);
    draw_at(with, -240, -60, of_unlit);
    widen(draw_at(with, -80, -60, of_unlit), BY_WRITE);
    CHECK(settle_shader(own) && settle_shader(lit) && settle_shader(unlit));
    scene_inspect(true);
    PROBE(WIDENED(-240, 60, GREEN), OWN_SHAPE(-80, 60, GREEN), WIDENED(80, 60, GREEN), OWN_SHAPE(240, 60, GREEN),
          WIDENED(-240, 0, WHITE), OWN_SHAPE(-80, 0, WHITE), OWN_SHAPE(-240, -60, WHITE), WIDENED(-80, -60, WHITE));
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(4, pass->draw_count);
    CHECK_EQ_UINT(0, new_buffer_count);
}

BODY(moving)

TEST_CHILD(moves_by_every_shader) {
    run_moving(render_moved, body_moving);
}

TEST(moved_vertices_draw_a_mesh_with_targets_through_a_games_own_shader_lit_and_unlit_beside_instances_given_none) {
    struct test_child child;
    SPAWN(moves_by_every_shader, &child);
    check_child(&child);
}

// ---- lit's normals, tangents and flat triangles

static void lighting(void) {
    CHECK(make_moving_scene());
    const cog_quat down = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-60)),
                   turned = cog_quat_mul(cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, cog_deg_to_rad(40)), down);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{0, 0, 0}, turned, {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = 2,
                                                   .layers = 1}}, 2);
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    const cog_material plain = make_material(lit, COG_GFX_BLEND_NONE), bumped = make_material(lit, COG_GFX_BLEND_NONE);
    // It tilts the normal toward the tangent and the bitangent.
    static const uint8_t tilted[4] = {200, 170, 0, 255};
    const cog_gfx_texture texture = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.size = {1, 1}, .format = COG_GFX_FORMAT_RGBA8,
                                                             .data = COG_BYTES(tilted)});
    scene_api->material_set_binding(bumped, "normal_texture", (cog_gfx_bind){.texture = texture});
    const corner_list flat = list_corners(1, 0), sloped = list_corners(1, 1);
    const cog_vec3 facing = {0, 0, 1}, up = cog_vec3_normalize((cog_vec3){0, 1, 1}),
                   away = cog_vec3_normalize((cog_vec3){0.3f, 0.9f, -0.2f});
    // Each above, and below it a mesh made as it is to look: its normal moved, to one that leans away too; none given,
    // so its own kept; its tangent made square to the normal, its sign kept; and with no normals, its triangles sloped.
    give(draw_at(make_mesh(flat, (mesh_parts){.normal = facing, .has_targets = true}), -240, 50, plain),
         (struct given){.writer = BY_DISPATCH, .normal = up}, flat);
    draw_at(make_mesh(flat, (mesh_parts){.normal = up}), -240, -50, plain);
    give(draw_at(make_mesh(flat, (mesh_parts){.normal = facing, .has_targets = true}), -120, 50, plain),
         (struct given){.writer = BY_DISPATCH, .normal = away}, flat);
    draw_at(make_mesh(flat, (mesh_parts){.normal = away}), -120, -50, plain);
    give(draw_at(make_mesh(flat, (mesh_parts){.normal = up, .has_targets = true}), 0, 50, plain),
         (struct given){.writer = BY_WRITE}, flat);
    draw_at(make_mesh(flat, (mesh_parts){.normal = up}), 0, -50, plain);
    const float half = 0.70710678f;
    give(draw_at(make_mesh(flat, (mesh_parts){.normal = facing, .tangent = {half, half, 0, -1}, .has_targets = true}),
                 120, 50, bumped),
         (struct given){.writer = BY_DISPATCH, .normal = up}, flat);
    const cog_vec3 square = cog_vec3_normalize((cog_vec3){half, half / 2, -half / 2});
    draw_at(make_mesh(flat, (mesh_parts){.normal = up, .tangent = {square.x, square.y, square.z, -1}}), 120, -50,
            bumped);
    give(draw_at(make_mesh(flat, (mesh_parts){.has_targets = true}), 240, 50, plain),
         (struct given){.writer = BY_WRITE}, sloped);
    draw_at(make_mesh(sloped, (mesh_parts){}), 240, -50, plain);
    CHECK(settle_shader(lit));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
    for (int32_t x = -240; x <= 240; x += 120) check_twins(target, x);
}

BODY(lighting)

TEST_CHILD(lights_moved) {
    run_moving(render_moved, body_lighting);
}

TEST(a_moved_meshs_normals_tangents_and_flat_triangles_are_lit_as_those_of_a_mesh_made_so) {
    struct test_child child;
    SPAWN(lights_moved, &child);
    check_child(&child);
}

// ---- moved and skinned meshes, a sprite and a text in one view

static void mixing(void) {
    CHECK(make_moving_scene());
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material blended = make_material(unlit, COG_GFX_BLEND_ALPHA);
    const cog_mesh with_targets = make_mesh(list_corners(1, 0), (mesh_parts){.has_targets = true}),
                   with_joint = make_mesh(list_corners(1, 0), (mesh_parts){.has_joint = true}),
                   with_both = make_mesh(list_corners(1, 0), (mesh_parts){.has_joint = true, .has_targets = true});
    const cog_color red = {255, 0, 0, 255};
    // Blended, so drawn in this order.
    const cog_entity moved = draw_at(with_targets, -260, 0, blended),
                     sprite = sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"),
                                            (cog_vec2){40, 40}, -140, 0),
                     skinned = draw_at(with_joint, -60, 0, blended),
                     text = text_entity(scene_world,
                                        gfx_api->text_create(core_api->new_resource_id(),
                                                             gfx_api->font_get("cog:fonts/default"), "|",
                                                             &(cog_gfx_text_style){.size = 128}),
                                        red, 40, 0),
                     both = draw_at(with_both, 120, 0, blended), moved_only = draw_at(with_both, 120, 60, blended),
                     bent_only = draw_at(with_both, 120, -60, blended);
    write_sprite_color(scene_world, sprite, red);
    // By their joints 40 pixels right.
    widen(moved, BY_DISPATCH);
    give(skinned, (struct given){.writer = NOT_MOVED, .joint_x = 2}, (corner_list){});
    give(both, (struct given){.writer = BY_DISPATCH, .normal = {0, 0, 1}, .joint_x = 2}, list_corners(3, 0));
    widen(moved_only, BY_WRITE);
    give(bent_only, (struct given){.writer = NOT_MOVED, .joint_x = 2}, (corner_list){});
    const cog_entity ordered[] = {moved, sprite, skinned, text, both, moved_only, bent_only};
    for (int i = 0; i < 7; i++) set_draw_order(ordered[i], i);
    while (!mesh_of(scene_world, text).id) CHECK(platform_api->test_step());
    CHECK(settle_shader(unlit) && settle_shader(gfx_api->shader_get("cog:shaders/text")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    const cog_bounds *bounds = ecs_api->entity_read(scene_world, text, scene_api->bounds_component());
    CHECK(bounds);
    const cog_vec3 middle = cog_vec3_scale(cog_vec3_add(bounds->box.min, bounds->box.max), 0.5f);
    PROBE(WIDENED(-260, 0, WHITE), {AT(-140, 0), RED}, {AT(-60, 0), BLACK}, {AT(-20, 0), WHITE},
          {AT((int32_t)middle.x, (int32_t)middle.y), RED}, {AT(120, 0), BLACK}, WIDENED(160, 0, WHITE),
          WIDENED(120, 60, WHITE), {AT(120, -60), BLACK}, OWN_SHAPE(160, -60, WHITE));
}

BODY(mixing)

TEST_CHILD(moves_beside_a_sprite_and_a_text) {
    run_moving(render_moved, body_mixing);
}

TEST(moved_and_skinned_meshes_one_that_is_both_a_sprite_and_a_text_drawn_by_turns_in_one_view_are_each_right) {
    struct test_child child;
    SPAWN(moves_beside_a_sprite_and_a_text, &child);
    check_child(&child);
}

// ---- two views and two scenes in a frame

static cog_scene other_scene;

static void draw_view(cog_scene of, cog_gfx_texture target, float x, float y, uint32_t layers) {
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_translate((cog_vec3){x, y, 0}),
        .projection = cog_mat4_ortho(-target_width / 2, target_width / 2, -target_height / 2, target_height / 2,
                                     -1000, 1000),
        .layers = layers,
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(of, &pass);
}

// The camera's view; one 60 further down, showing layer 2 too; the other scene; and one 60 further up, layer 4 too.
static void render_views(void *, cog_gfx_texture target) {
    begin_frame();
    scene_api->update(scene);
    scene_api->update(other_scene);
    scene_api->render_forward(scene, target);
    draw_view(scene, target, 0, -60, 3);
    draw_view(other_scene, target, 0, 0, 1);
    draw_view(scene, target, 0, 60, 5);
    probe_read(target);
}

static void sharing(void) {
    CHECK(make_moving_scene());
    const cog_world other_world = ecs_api->world_create();
    other_scene = scene_api->create(other_world);
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material material = make_material(unlit, COG_GFX_BLEND_NONE);
    const cog_mesh mesh = make_mesh(list_corners(1, 0), (mesh_parts){.has_joint = true, .has_targets = true});
    const cog_entity written = draw_at(mesh, -260, 0, material), dispatched = draw_at(mesh, -120, 0, material),
                     in_second = draw_at(mesh, 20, 0, material), in_third = draw_at(mesh, 200, 0, material),
                     in_other = draw_in(other_world, mesh, 120, 0, material);
    put(scene_world, in_second, scene_api->visibility_component(), &(cog_visibility){true, 2});
    put(scene_world, in_third, scene_api->visibility_component(), &(cog_visibility){true, 4});
    widen(written, BY_WRITE);
    widen(dispatched, BY_DISPATCH);
    give(in_other, (struct given){.scene = other_scene, .writer = BY_DISPATCH, .normal = {0, 0, 1}},
         list_corners(3, 0));
    CHECK(settle_shader(unlit));
    const uint32_t before = new_buffer_count;
#define IN_EVERY_VIEW(x) WIDENED(x, 0, WHITE), WIDENED(x, -60, WHITE), WIDENED(x, 60, WHITE)
    // The first frame whose second view has more than the first's buffer holds, joints' matrices alone, so that nobody
    // asks for vertices there; and whose last, asking for some, outgrows the buffer made then.
    joint_count = 500;
    give(in_second, (struct given){.writer = NOT_MOVED, .joint_x = 2}, (corner_list){});
    widen(in_third, BY_DISPATCH);
    PROBE(IN_EVERY_VIEW(-260), IN_EVERY_VIEW(-120), {AT(20, -60), BLACK}, OWN_SHAPE(60, -60, WHITE),
          {AT(20, 0), BLACK}, WIDENED(120, 0, WHITE), WIDENED(200, 60, WHITE), {AT(200, -60), BLACK});
    CHECK_EQ_UINT(before + 2, new_buffer_count);
}

BODY(sharing)

TEST_CHILD(moves_in_views_and_scenes) {
    run_moving(render_views, body_sharing);
}

TEST(vertices_moved_once_draw_in_two_views_and_beside_another_scenes_and_are_written_again_as_their_buffer_grows) {
    struct test_child child;
    SPAWN(moves_in_views_and_scenes, &child);
    check_child(&child);
}
