// Passes drawn through gfx (api.md, scene; architecture.md, Scene, Materials and Render pipelines): scene_api->draw
// refused outside the render callback, in this process; then, each in a child stepping an offscreen cog_test_run, its
// arguments refused inside it, a pass's entry points by name, depth only in a pass drawing colour too, a depth-only
// pass with its own view writing a depth target a later pass keeps, one pipeline per material, pass, mesh layout and
// targets made once, the render state at probe pixels, mirrored meshes' faces and what they add, each camera's depth
// buffer in the forward pipeline, also after a resize, and group 2's data, also beside the atlas scene binds in group
// 3, read through scene's inspection hook and at probe pixels.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

TEST(drawing_a_pass_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->draw: valid only inside the render callback");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->draw(scene, nullptr);
    CHECK_EQ_STR("scene_api->draw: valid only inside the render callback", core_api->get_last_error());
    scene_api->destroy(scene);
}

#include "offscreen.h"

// group 0 as every shader below declares it, its instances each a linear colour.
#define GROUP_0                                                                                                        \
    "#include cog:wgsl/scene\n"                                                                                        \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"

// The vertex entry point of the pass named name, drawing the quad through the pass's view.
#define VERTEX(name)                                                                                                   \
    "@vertex fn vs_" name "(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"   \
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"                                     \
    "}\n"

// The fragment entry point of the pass named name, drawing color, a vec4f's arguments.
#define FRAGMENT(name, color) "@fragment fn fs_" name "() -> @location(0) vec4f { return vec4f(" color "); }\n"

static cog_gfx_shader shader_of(const char *wgsl) {
    return gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
}

static cog_material material_from(const cog_material_desc *desc) {
    return scene_api->material_create(core_api->new_resource_id(), desc);
}

// Checks that child exited with 0 having logged each of the count errors and nothing else: every line it wrote past
// its version's is an error holding one of them.
static void check_child_logged(struct test_child *child, const char *const *errors, int count) {
    CHECK_EQ_INT(0, child->exit_code);
    const char *output = after_version(child);
    for (int i = 0; i < count; i++) CHECK(strstr(output, errors[i]));
    for (const char *line = output; *line;) {
        size_t length = strcspn(line, "\n");
        bool expected = false;
        for (int i = 0; i < count && !expected; i++) {
            const char *at = strstr(line, errors[i]);
            expected = !strncmp(line, "ERROR: ", 7) && at && at < line + length;
        }
        if (!test_check(expected, __FILE__, __LINE__, "the child wrote only the errors expected"))
            printf("%.*s\n", (int)length, line);
        line += length + (line[length] == '\n');
    }
}

#define CHECK_CHILD_LOGGED(child, ...)                                                                                 \
    do {                                                                                                               \
        const char *const errors_[] = {__VA_ARGS__};                                                                   \
        check_child_logged((child), errors_, sizeof errors_ / sizeof *errors_);                                        \
    } while (0)

// The scene's one camera.
static cog_entity camera_entity(void) {
    return scene_api->get_cameras(scene, nullptr)[0];
}

// An entity drawing the quad with material, 100 by 100, at x, y, z, with the linear colour r, g, b, a in its
// 16-byte instance component.
static cog_entity colored(float x, float y, float z, cog_material material, float r, float g, float b, float a) {
    const cog_transform transform = {{x, y, z}, cog_quat_identity(), {100, 100, 1}};
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    const float color[4] = {r, g, b, a};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), sized_component(16)},
                       (const void *const[]){&transform, &quad, &material, color}, 4);
}

// The pass's view over the whole target, as the scene's camera sees it: from the origin down -Z, a unit a pixel.
static void own_view(cog_scene_pass *pass) {
    pass->view = cog_mat4_identity();
    pass->projection = cog_mat4_ortho(-target_width / 2.0f, target_width / 2.0f, -target_height / 2.0f,
                                      target_height / 2.0f, -1000, 1000);
}

// A depth target the size of the target.
static cog_gfx_texture depth_target(void) {
    return gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                           .size = {target_width, target_height},
                                                           .render_target = true});
}

// The target cleared to blue, as each child's camera clears it.
static cog_gfx_attachment blue_target(cog_gfx_texture target) {
    return (cog_gfx_attachment){.texture = target, .clear = {0, 0, 1, 1}};
}

// ---- a pass named outline: entry points by name, depth only without fs_outline, skipped without vs_outline

// Each child's depth target.
static cog_gfx_texture depth;

// An outline pass into the target, cleared to blue, and the depth target.
static void render_outline(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {
        .name = "outline",
        .camera = camera_entity(),
        .targets = {.color[0] = blue_target(target), .depth = {.texture = depth, .clear = {1}}},
    };
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void drawing_an_outline(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    depth = depth_target();
    cog_gfx_shader green = shader_of(GROUP_0 VERTEX("outline") FRAGMENT("outline", "0.0, 1.0, 0.0, 1.0"));
    cog_gfx_shader red = shader_of(GROUP_0 VERTEX("outline") FRAGMENT("outline", "1.0, 0.0, 0.0, 1.0"));
    cog_gfx_shader vertex_only = shader_of(GROUP_0 VERTEX("outline"));
    cog_gfx_shader other = shader_of(GROUP_0 VERTEX("color") FRAGMENT("color", "1.0"));
    cog_material a = material_from(&(cog_material_desc){.shader = green});
    cog_material b = material_from(&(cog_material_desc){.shader = vertex_only});
    cog_material c = material_from(&(cog_material_desc){.shader = other});
    cog_material d = material_from(&(cog_material_desc){.shader = red});
    // Nearer, a green entity and a depth-only one; behind them a wide red one, drawn after them, front to back; and
    // one without vs_outline.
    cog_entity green_entity = colored(-200, 0, -10, a, 0, 0, 0, 0), depth_entity = colored(0, 0, -10, b, 0, 0, 0, 0);
    cog_entity red_entity = colored(0, 0, -20, d, 0, 0, 0, 0);
    transform_of(scene_world, red_entity)->scale = (cog_vec3){300, 100, 1};
    colored(250, 0, -10, c, 0, 0, 0, 0);
    scene_inspect(true);
    CHECK(settle_shader(green) && settle_shader(red) && settle_shader(vertex_only) && settle_shader(other));
    // b colours nothing, but its depth hides the red entity behind it; c draws nothing.
    PROBE({AT(-220, 0), GREEN}, {AT(0, 0), BLUE}, {AT(45, 0), BLUE}, {AT(-120, 0), RED}, {AT(100, 0), RED},
          {AT(250, 0), BLUE});
    const scene_inspected_pass *p = passes_drawn(1);
    if (!p) return;
    CHECK_EQ_STR("outline", p->name);
    CHECK_EQ_UINT(3, p->draw_count);
    CHECK_EQ_UINT(a.id, p->draws[0].material.id);
    CHECK(same_entity(green_entity, p->draws[0].entities[0]));
    CHECK_EQ_UINT(b.id, p->draws[1].material.id);
    CHECK(same_entity(depth_entity, p->draws[1].entities[0]));
    CHECK_EQ_UINT(d.id, p->draws[2].material.id);
    const cog_gfx_pipeline_object *drawn_a = cog_gfx_pipeline_ready(p->draws[0].pipeline, "test");
    const cog_gfx_pipeline_object *drawn_b = cog_gfx_pipeline_ready(p->draws[1].pipeline, "test");
    CHECK(drawn_a && drawn_b);
    CHECK_EQ_STR("vs_outline", drawn_a->desc.vertex);
    CHECK_EQ_STR("fs_outline", drawn_a->desc.fragment);
    // Depth only, with the pass's colour target, which it leaves as it is.
    CHECK_EQ_PTR(nullptr, drawn_b->desc.fragment);
    CHECK_EQ_INT(gfx_api->get_screen_format(), drawn_b->desc.color[0]);
    CHECK_EQ_INT(COG_GFX_FORMAT_DEPTH32F, drawn_b->desc.depth);
}

BODY(drawing_an_outline)

TEST_CHILD(draws_an_outline) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_outline, nullptr);
    run_offscreen(body_drawing_an_outline);
}

TEST(a_pass_named_outline_draws_its_entry_points_depth_only_without_fs_outline_and_skips_those_without_vs_outline) {
    struct test_child child;
    SPAWN(draws_an_outline, &child);
    check_child(&child);
}

// ---- a depth-only pass with its own view writes a depth target, which a later pass keeps

// A shadow pass into the depth target alone, then a color pass into the target keeping it, both from their own view.
static void render_shadowed(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {.name = "shadow", .targets.depth = {.texture = depth, .clear = {1}}};
    own_view(&pass);
    scene_api->draw(scene, &pass);
    pass.name = "color";
    pass.targets = (cog_gfx_pass){.color[0] = blue_target(target), .depth = {.texture = depth, .keep = true}};
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void drawing_a_shadow(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    depth = depth_target();
    cog_gfx_shader shadow = shader_of(GROUP_0 VERTEX("shadow")), color = shader_of(colored_wgsl);
    // Nearer, drawn only by the shadow pass; and a wide one behind it, only by the color pass.
    colored(0, 0, -10, material_from(&(cog_material_desc){.shader = shadow}), 1, 1, 1, 1);
    cog_entity behind = colored(
        0, 0, -50, material_from(&(cog_material_desc){.shader = color, .instance_component = sized_component(16)}), 1,
        0, 0, 1);
    transform_of(scene_world, behind)->scale = (cog_vec3){400, 100, 1};
    scene_inspect(true);
    CHECK(settle_shader(shadow) && settle_shader(color));
    PROBE({AT(0, 0), BLUE}, {AT(45, 0), BLUE}, {AT(-150, 0), RED}, {AT(150, 0), RED}, {AT(250, 0), BLUE});
    const scene_inspected_pass *p = passes_drawn(2);
    if (!p) return;
    CHECK(same_entity((cog_entity){}, p[0].camera));
    CHECK_EQ_UINT(1, p[0].draw_count);
    CHECK_EQ_UINT(1, p[1].draw_count);
    CHECK(same_entity(behind, p[1].draws[0].entities[0]));
}

BODY(drawing_a_shadow)

TEST_CHILD(draws_a_shadow) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_shadowed, nullptr);
    run_offscreen(body_drawing_a_shadow);
}

TEST(a_depth_only_pass_with_its_own_view_writes_a_depth_target_and_a_later_pass_keeping_it_hides_what_lies_behind) {
    struct test_child child;
    SPAWN(draws_a_shadow, &child);
    check_child(&child);
}

// ---- one pipeline per material, pass, mesh layout and targets, made once; a material drawing once its shader is

// The materials and the second mesh the render callback asks pipelines of, and what it was given each frame.
static struct {
    cog_material first, second;
    cog_mesh mesh;
    cog_gfx_pipeline got[6];
} asked;

static cog_gfx_pipeline ask_pipeline(cog_material material, const char *pass, const scene_mesh *mesh,
                                     const cog_gfx_targets *targets) {
    return scene_material_pipeline(material, &(cog_scene_pass){.name = pass}, mesh, false, false, 0,
                                   (scene_flag_names){}, targets, "test")
        .pipeline;
}

// Renders through the forward pipeline, then asks pipelines of the first material for each pass, layout and targets,
// and one of the second.
static void render_asking(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
    probe_read(target);
    const scene_mesh *quad = scene_mesh_ready(scene_api->mesh_get("cog:meshes/quad"), "test");
    const scene_mesh *mesh = scene_mesh_ready(asked.mesh, "test");
    if (!quad || !mesh) return;
    cog_gfx_format screen = gfx_api->get_screen_format();
    const cog_gfx_targets forward = {{screen}, COG_GFX_FORMAT_DEPTH32F, 1}, no_depth = {{screen}, 0, 1},
                          half = {{COG_GFX_FORMAT_RGBA16F}, COG_GFX_FORMAT_DEPTH32F, 1};
    asked.got[0] = ask_pipeline(asked.first, "color", quad, &forward);
    asked.got[1] = ask_pipeline(asked.first, "color", quad, &no_depth);
    asked.got[2] = ask_pipeline(asked.first, "color", quad, &half);
    asked.got[3] = ask_pipeline(asked.first, "other", quad, &forward);
    asked.got[4] = ask_pipeline(asked.first, "color", mesh, &forward);
    asked.got[5] = ask_pipeline(asked.second, "color", quad, &forward);
}

// A shader's source, given by "late/*.shader" once a held read lands.
static void load_late(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, colored_wgsl, nullptr, 0);
}

static void making_pipelines_once(void) {
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(GROUP_0 VERTEX("color") FRAGMENT("color", "1.0") VERTEX("other")
                                          FRAGMENT("other", "1.0"));
    asked.first = material_from(&(cog_material_desc){.shader = shader});
    asked.second = material_from(&(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ADD});
    // Positions and UVs, so a layout of its own.
    const float vertices[] = {0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2}};
    asked.mesh = scene_api->mesh_create(core_api->new_resource_id(), layout, COG_BYTES(vertices), (cog_bytes){});
    cog_entity drawn = square((cog_entity){}, -200, 0, asked.first);
    scene_inspect(true);
    CHECK(settle_shader(shader));
    PROBE({AT(-200, 0), WHITE});
    uint64_t made = scene_pipelines_made();
    cog_gfx_pipeline first[6];
    memcpy(first, asked.got, sizeof first);
    for (int i = 0; i < 6; i++) {
        CHECK(first[i].id != 0);
        for (int j = 0; j < i; j++) CHECK(first[i].id != first[j].id);
    }
    // The forward pipeline drew with the first material's for its pass, the quad's layout and the target with depth.
    const scene_inspected_pass *p = passes_drawn(1);
    if (!p) return;
    CHECK(same_entity(drawn, p->draws[0].entities[0]));
    CHECK_EQ_UINT(first[0].id, p->draws[0].pipeline.id);
    // Later frames make none and draw with the same.
    for (int frame = 0; frame < 3; frame++) PROBE({AT(-200, 0), WHITE});
    CHECK_EQ_UINT(made, scene_pipelines_made());
    CHECK(!memcmp(first, asked.got, sizeof first));
    p = passes_drawn(1);
    if (!p) return;
    CHECK_EQ_UINT(first[0].id, p->draws[0].pipeline.id);
    // A material whose shader is ready only once its id has loaded draws nothing until then, and then draws with a
    // pipeline made for it.
    cog_material late =
        material_from(&(cog_material_desc){.shader = gfx_api->shader_get("held/late.shader"),
                                         .instance_component = sized_component(16)});
    colored(200, 0, 0, late, 0, 1, 0, 1);
    PROBE({AT(-200, 0), WHITE}, {AT(200, 0), BLUE});
    CHECK_EQ_UINT(made, scene_pipelines_made());
    CHECK(release_read());
    CHECK(settle_id("held/late.shader"));
    CHECK(platform_api->test_step());
    PROBE({AT(-200, 0), WHITE}, {AT(200, 0), GREEN});
    CHECK_EQ_UINT(made + 1, scene_pipelines_made());
}

BODY(making_pipelines_once)

TEST_CHILD(makes_pipelines_once) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("held/*.shader", COG_LOADER_READ_FILE, load_late, nullptr);
    platform_api->on_render(render_asking, nullptr);
    run_offscreen(body_making_pipelines_once);
}

TEST(each_material_pass_layout_and_targets_get_one_pipeline_made_once_and_a_shader_ready_later_draws_then) {
    struct test_child child;
    SPAWN(makes_pipelines_once, &child);
    check_child(&child);
}

// ---- the render state at probe pixels: blending, culling, depth comparison and depth writes

// The clear colour, mid grey, and the colour each blending entity draws, both linear.
static const float grey = 0.21586050f; // sRGB 128
static const float source[4] = {0.8f, 0.4f, 0.2f, 0.5f};

// The bytes the target reads for blend over the grey clear colour, opaque, in B, G, R, A order.
static void blended(cog_gfx_blend blend, uint8_t bytes[4]) {
    float a = source[3], out[4];
    for (int i = 0; i < 3; i++) {
        float s = source[i], d = grey;
        out[i] = blend == COG_GFX_BLEND_NONE            ? s
                 : blend == COG_GFX_BLEND_ALPHA         ? s * a + d * (1 - a)
                 : blend == COG_GFX_BLEND_PREMULTIPLIED ? s + d * (1 - a)
                 : blend == COG_GFX_BLEND_ADD           ? s * a + d
                                                        : s * d;
    }
    // Alpha: the source's unblended, a + 1 * (1 - a) for alpha and premultiplied, and the target's for the others.
    out[3] = blend == COG_GFX_BLEND_NONE ? a : 1;
    bytes[0] = srgb_byte(out[2]);
    bytes[1] = srgb_byte(out[1]);
    bytes[2] = srgb_byte(out[0]);
    bytes[3] = (uint8_t)lround(out[3] * 255);
}

static void blending(void) {
    make_scene_clearing_to((cog_color){128, 128, 128, 255});
    cog_gfx_shader shader = shader_of(colored_wgsl);
    const cog_gfx_blend blends[] = {COG_GFX_BLEND_NONE, COG_GFX_BLEND_ALPHA, COG_GFX_BLEND_PREMULTIPLIED,
                                    COG_GFX_BLEND_ADD, COG_GFX_BLEND_MULTIPLY};
    probe_point points[5];
    for (int i = 0; i < 5; i++) {
        float x = -240 + 120 * i;
        cog_material m = material_from(&(cog_material_desc){.shader = shader, .blend = blends[i],
                                                          .instance_component = sized_component(16)});
        colored(x, 0, 0, m, source[0], source[1], source[2], source[3]);
        points[i] = (probe_point){AT((int32_t)x, 0), {}, 2};
        blended(blends[i], points[i].bytes);
    }
    CHECK(settle_shader(shader));
    CHECK(probe_check(points, 5, __FILE__, __LINE__));
}

BODY(blending)

TEST_CHILD(pass_blends) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(each_blend_preset_reaches_the_pixels_over_a_known_background) {
    struct test_child child;
    SPAWN(pass_blends, &child);
    check_child(&child);
}

static void drawing_with_state(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(colored_wgsl);
    cog_material culled =
        material_from(&(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_BACK,
                                         .instance_component = sized_component(16)});
    cog_material plain = material_from(&(cog_material_desc){.shader = shader,
                                                          .instance_component = sized_component(16)});
    // Turned about Y to face away from the camera, a back-facing quad: dropped where it culls back faces.
    cog_quat away = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 3.14159265f);
    colored(-250, 0, 0, culled, 1, 0, 0, 1);
    transform_of(scene_world, colored(-150, 0, 0, culled, 1, 0, 0, 1))->rotation = away;
    transform_of(scene_world, colored(-50, 0, 0, plain, 1, 0, 0, 1))->rotation = away;
    // Behind a nearer red entity, a green one with no depth test draws over it.
    cog_material always = material_from(
        &(cog_material_desc){.shader = shader, .depth_compare = COG_GFX_COMPARE_ALWAYS,
                             .instance_component = sized_component(16)});
    colored(80, 0, -10, plain, 1, 0, 0, 1);
    cog_entity through = colored(100, 0, -20, always, 0, 1, 0, 1);
    // A nearer red entity writing no depth lets the farther green one drawn after it show.
    cog_material unwritten =
        material_from(&(cog_material_desc){.shader = shader, .no_depth_write = true,
                                         .instance_component = sized_component(16)});
    cog_material farther = material_from(&(cog_material_desc){.shader = shader,
                                                            .instance_component = sized_component(16)});
    cog_entity nearer = colored(230, 0, -10, unwritten, 1, 0, 0, 1);
    colored(250, 0, -20, farther, 0, 1, 0, 1);
    CHECK(settle_shader(shader));
    PROBE({AT(-250, 0), RED}, {AT(-150, 0), BLUE}, {AT(-50, 0), RED}, {AT(40, 0), RED}, {AT(90, 0), GREEN},
          {AT(140, 0), GREEN}, {AT(190, 0), RED}, {AT(240, 0), GREEN}, {AT(290, 0), GREEN});
    // With the default depth test and writes, the nearer red entities hide the green ones where they overlap.
    put(scene_world, through, scene_api->material_component(), &farther);
    put(scene_world, nearer, scene_api->material_component(), &plain);
    PROBE({AT(90, 0), RED}, {AT(140, 0), GREEN}, {AT(240, 0), RED}, {AT(290, 0), GREEN});
}

BODY(drawing_with_state)

TEST_CHILD(draws_with_state) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_with_state);
}

TEST(cull_back_drops_a_back_face_compare_always_draws_through_a_nearer_entity_and_no_depth_write_shows_a_farther_one) {
    struct test_child child;
    SPAWN(draws_with_state, &child);
    check_child(&child);
}

// ---- a mirrored mesh's faces, its own mirroring and a parent's, and the pipeline and draw it alone adds

// Draws a front face green and a back one red.
static const char faces_wgsl[] =
    GROUP_0 VERTEX("color")
    "@fragment fn fs_color(@builtin(front_facing) front: bool) -> @location(0) vec4f {\n"
    "    return select(vec4f(1, 0, 0, 1), vec4f(0, 1, 0, 1), front);\n"
    "}\n";

static void drawing_mirrored(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(faces_wgsl);
    cog_material blended = material_from(&(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA,
                                                              .cull = COG_GFX_CULL_BACK});
    const cog_entity row[] = {square((cog_entity){}, -250, 60, blended), square((cog_entity){}, -100, 60, blended),
                              square((cog_entity){}, 50, 60, blended)};
    scene_inspect(true);
    CHECK(settle_shader(shader));
    PROBE({AT(-250, 60), GREEN}, {AT(-100, 60), GREEN}, {AT(50, 60), GREEN});
    uint64_t made = scene_pipelines_made();
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass && pass->draw_count == 1);
    // The middle one mirrored adds a pipeline, and draws in its place between the others, as blended ones do.
    transform_of(scene_world, row[1])->scale.x = -100;
    CHECK(platform_api->test_step() && settle_answers());
    PROBE({AT(-250, 60), GREEN}, {AT(-100, 60), GREEN}, {AT(50, 60), GREEN});
    CHECK_EQ_UINT(made + 1, scene_pipelines_made());
    pass = passes_drawn(1);
    CHECK(pass && pass->draw_count == 3);
    for (int i = 0; i < 3; i++) CHECK(same_entity(row[i], pass->draws[i].entities[0]));
    // Mirrored no longer, it shares the others' draw again.
    transform_of(scene_world, row[1])->scale.x = 100;
    PROBE({AT(-250, 60), GREEN}, {AT(-100, 60), GREEN}, {AT(50, 60), GREEN});
    CHECK_EQ_UINT(made + 1, scene_pipelines_made());
    pass = passes_drawn(1);
    CHECK(pass && pass->draw_count == 1);

    // Under a parent that mirrors, a child is mirrored, and one that mirrors again is not. A mirrored one culling front
    // faces shows nothing from its outside and its back faces from its inside.
    cog_material back = material_from(&(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_BACK});
    cog_material front = material_from(&(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_FRONT});
    const cog_vec3 mirroring = {-50, 50, 50};
    cog_entity parent = square((cog_entity){}, 0, -50, back);
    *transform_of(scene_world, parent) = (cog_transform){{0, -50, 0}, cog_quat_identity(), mirroring};
    transform_of(scene_world, square(parent, 4, 0, back))->scale = (cog_vec3){1, 1, 1};
    transform_of(scene_world, square(parent, 2, 0, back))->scale = (cog_vec3){-1, 1, 1};
    transform_of(scene_world, square((cog_entity){}, 100, -50, front))->scale = mirroring;
    cog_transform *inside = transform_of(scene_world, square((cog_entity){}, 200, -50, front));
    inside->scale = mirroring;
    inside->rotation = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 3.14159265f);
    CHECK(platform_api->test_step() && platform_api->test_step() && settle_answers());
    PROBE({AT(0, -50), GREEN}, {AT(-200, -50), GREEN}, {AT(-100, -50), GREEN}, {AT(100, -50), BLUE},
          {AT(200, -50), RED});
}

BODY(drawing_mirrored)

TEST_CHILD(draws_mirrored) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_mirrored);
}

TEST(a_mirrored_mesh_shows_the_faces_an_unmirrored_one_does_and_alone_adds_a_pipeline_and_a_draw) {
    struct test_child child;
    SPAWN(draws_mirrored, &child);
    check_child(&child);
}

// ---- the forward pipeline's depth buffer per camera, also after the target is resized

static void hiding_behind(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(colored_wgsl);
    cog_material material = material_from(&(cog_material_desc){.shader = shader,
                                                             .instance_component = sized_component(16)});
    // Front to back, the nearer red one is drawn first, and the green one behind it would cover it with no depth.
    colored(0, 0, -10, material, 1, 0, 0, 1);
    colored(50, 0, -20, material, 0, 1, 0, 1);
    CHECK(settle_shader(shader));
    PROBE({AT(-25, 0), RED}, {AT(25, 0), RED}, {AT(75, 0), GREEN}, {AT(150, 0), BLUE});
    // A target of another size: the depth buffer is made again at its size. One unit is still a pixel, from its centre.
    platform_api->test_window_resize((cog_size){400, 300});
    PROBE({200 - 25, 150, RED}, {200 + 25, 150, RED}, {200 + 75, 150, GREEN}, {200 + 150, 150, BLUE});
}

BODY(hiding_behind)

TEST_CHILD(hides_behind) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_hiding_behind);
}

TEST(through_the_forward_pipeline_a_nearer_opaque_entity_hides_a_farther_one_also_after_the_target_is_resized) {
    struct test_child child;
    SPAWN(hides_behind, &child);
    check_child(&child);
}

// ---- group 2: a pass's data binding reaches each of its draws

static const float yellow[4] = {1, 1, 0, 1};

// A color pass with yellow as its group 2 data.
static void render_tinted(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {
        .name = "color",
        .camera = camera_entity(),
        .targets.color[0] = blue_target(target),
        .bindings[0] = {.data = COG_BYTES(yellow)},
        .binding_count = 1,
    };
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void tinting_by_pass(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(GROUP_0 VERTEX("color")
                                      "@group(2) @binding(0) var<uniform> pass_tint: vec4f;\n"
                                      "@fragment fn fs_color() -> @location(0) vec4f { return pass_tint; }\n");
    // Two materials, so two draws.
    square((cog_entity){}, -150, 0, material_from(&(cog_material_desc){.shader = shader}));
    square((cog_entity){}, 150, 0, material_from(&(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_BACK}));
    scene_inspect(true);
    CHECK(settle_shader(shader));
    PROBE({AT(-150, 0), YELLOW}, {AT(150, 0), YELLOW}, {AT(0, 0), BLUE});
    const scene_inspected_pass *p = passes_drawn(1);
    if (!p) return;
    CHECK_EQ_UINT(2, p->draw_count);
    CHECK_EQ_UINT(1, p->binding_count);
    CHECK_EQ_UINT(sizeof yellow, p->bindings[0].data.size);
}

BODY(tinting_by_pass)

TEST_CHILD(tints_by_pass) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_tinted, nullptr);
    run_offscreen(body_tinting_by_pass);
}

TEST(a_data_binding_in_a_passs_group_2_reaches_every_draw_of_the_pass) {
    struct test_child child;
    SPAWN(tints_by_pass, &child);
    check_child(&child);
}

// ---- group 2 beside group 3: a sprite shader reading the pass's data and each batch's atlas

// An 8 by 8 sprite of color, its bytes in RGBA order, in an RGBA8_SRGB atlas of its own sampled nearest.
static cog_gfx_sprite sprite_in_atlas_of_its_own(const uint8_t color[4]) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[8 * 8][4];
    for (int i = 0; i < 8 * 8; i++) memcpy(pixels[i], color, 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 8},
                                 &(cog_gfx_sprite_desc){});
}

static void tinting_sprites_by_pass(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = shader_of(
        "#include cog:wgsl/scene\n"
        "#include cog:wgsl/sprite\n"
        "@group(2) @binding(0) var<uniform> pass_tint: vec4f;\n"
        "struct F { @builtin(position) p: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) i: u32 }\n"
        "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f) -> F {\n"
        "    let at = cog_sprite_position(i, p);\n"
        "    return F(scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0), uv, i);\n"
        "}\n"
        "@fragment fn fs_color(f: F) -> @location(0) vec4f { return cog_sprite_sample(f.i, f.uv) * pass_tint; }\n");
    cog_material tinted =
        material_from(&(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true});
    // A white sprite and a cyan one, each of its own atlas, so two draws of one material: yellow, and cyan times yellow.
    cog_gfx_sprite white = sprite_in_atlas_of_its_own((const uint8_t[]){255, 255, 255, 255}),
                   cyan = sprite_in_atlas_of_its_own((const uint8_t[]){0, 255, 255, 255});
    cog_entity entities[] = {sprite_entity(scene_world, white, (cog_vec2){40, 40}, -150, 0),
                             sprite_entity(scene_world, cyan, (cog_vec2){40, 40}, 150, 0)};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_add(buffer, entities, 2, scene_api->material_component(), (const cog_material[]){tinted, tinted});
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    scene_inspect(true);
    CHECK(settle_sprite(white) && settle_sprite(cyan) && settle_shader(shader));
    PROBE({AT(-150, 0), YELLOW}, {AT(150, 0), GREEN}, {AT(0, 0), BLUE});
    const scene_inspected_pass *p = passes_drawn(1);
    if (!p) return;
    CHECK_EQ_UINT(2, p->draw_count);
    for (uint32_t i = 0; i < p->draw_count; i++) CHECK_EQ_UINT(tinted.id, p->draws[i].material.id);
    CHECK_EQ_UINT(1, p->binding_count);
}

BODY(tinting_sprites_by_pass)

TEST_CHILD(tints_sprites_by_pass) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_tinted, nullptr);
    run_offscreen(body_tinting_sprites_by_pass);
}

TEST(a_passs_group_2_reaches_a_sprite_shader_beside_the_atlas_scene_binds_in_group_3_for_each_batch) {
    struct test_child child;
    SPAWN(tints_sprites_by_pass, &child);
    check_child(&child);
}

// ---- scene_api->draw's arguments refused inside the render callback

// The last error after each refused draw, kept by the first render.
static struct {
    bool done;
    char errors[8][256];
    uint32_t passes;
    cog_entity plain, stale; // no camera, and destroyed
} refused;

static void render_refused(void *, cog_gfx_texture target) {
    if (refused.done) return;
    refused.done = true;
    scene_api->update(scene);
    cog_entity camera = camera_entity();
    const cog_scene_pass bad[] = {
        {.name = nullptr, .camera = camera},
        {.name = "", .camera = camera},
        {.name = "color", .camera = camera, .binding_count = 9},
        {.name = "color", .camera = refused.plain},
        {.name = "color", .camera = refused.stale},
        {.name = "depth", .camera = camera},
        {.name = "color", .camera = camera, .depth_bias_slope = INFINITY},
    };
    scene_api->draw(scene, nullptr);
    snprintf(refused.errors[0], sizeof refused.errors[0], "%s", core_api->get_last_error());
    for (int i = 0; i < 7; i++) {
        cog_gfx_pass targets = {.color[0] = blue_target(target)};
        cog_scene_pass pass = bad[i];
        pass.targets = targets;
        scene_api->draw(scene, &pass);
        snprintf(refused.errors[i + 1], sizeof refused.errors[i + 1], "%s", core_api->get_last_error());
    }
    scene_inspection(&refused.passes);
}

static void refusing(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    refused.plain = make_entity((const cog_component[]){scene_api->transform_component()}, nullptr, 1);
    refused.stale = make_entity((const cog_component[]){scene_api->transform_component()}, nullptr, 1);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &refused.stale, 1);
    drain(scene_world, buffer);
    scene_inspect(true);
    while (!refused.done) CHECK(platform_api->test_step());
    CHECK_EQ_STR("scene_api->draw: pass is NULL", refused.errors[0]);
    CHECK_EQ_STR("scene_api->draw: pass->name is NULL", refused.errors[1]);
    CHECK_EQ_STR("scene_api->draw: pass->name is empty", refused.errors[2]);
    CHECK_EQ_STR("scene_api->draw: pass->binding_count is 9, more than its 8 bindings", refused.errors[3]);
    CHECK_EQ_STR("scene_api->draw: pass->camera has no camera", refused.errors[4]);
    CHECK_EQ_STR("scene_api->draw: pass->camera has no camera", refused.errors[5]);
    CHECK_EQ_STR("scene_api->draw: pass->targets.color is set, in a pass named \"depth\"", refused.errors[6]);
    CHECK_EQ_STR("scene_api->draw: pass->depth_bias or pass->depth_bias_slope is not finite", refused.errors[7]);
    // None of them drew a pass.
    CHECK_EQ_UINT(0, refused.passes);
}

BODY(refusing)

TEST_CHILD(refuses) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    run_offscreen(body_refusing);
}

TEST(a_null_pass_or_name_9_bindings_no_camera_an_endless_bias_or_a_depth_pass_with_a_colour_sets_the_last_error) {
    struct test_child child;
    SPAWN(refuses, &child);
    CHECK_CHILD_LOGGED(&child, "scene_api->draw: pass is NULL", "scene_api->draw: pass->name is NULL",
                       "scene_api->draw: pass->name is empty",
                       "scene_api->draw: pass->binding_count is 9, more than its 8 bindings",
                       "scene_api->draw: pass->camera has no camera",
                       "scene_api->draw: pass->targets.color is set, in a pass named \"depth\"",
                       "scene_api->draw: pass->depth_bias or pass->depth_bias_slope is not finite");
}
