// cog:shaders/unlit (api.md, scene and Resources; architecture.md, Scene, Materials): its variants for the sets of
// attributes meshes have and of textures materials set, shared between those with one set, in this process; then, each
// in a child stepping an offscreen cog_test_run, meshes with only a position, with a colour, with UV and a texture, and
// the built-in meshes drawn through it, positions in each float, half-float and normalized format drawing alike, the
// material's colour multiplying the texture and the vertex colour, an alpha cutoff making holes through unlit and lit,
// and attributes unlit does not read, or a texture a mesh without UV cannot sample, left out silently, all read back at
// probe pixels.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

// A position and a colour, and a position, a normal, a tangent, a colour, joints, weights and two locations no
// built-in shader reads.
static const cog_mesh_layout colored = {{[0] = COG_GFX_VERTEX_FLOAT32X3, [4] = COG_GFX_VERTEX_UNORM8X4}};
static const cog_mesh_layout everything = {{
    [0] = COG_GFX_VERTEX_FLOAT32X3,
    [1] = COG_GFX_VERTEX_FLOAT32X3,
    [3] = COG_GFX_VERTEX_FLOAT32X4,
    [4] = COG_GFX_VERTEX_UNORM8X4,
    [5] = COG_GFX_VERTEX_UINT16X4,
    [6] = COG_GFX_VERTEX_UNORM8X4,
    [9] = COG_GFX_VERTEX_FLOAT32,
    [12] = COG_GFX_VERTEX_FLOAT32X2,
}};
static const cog_mesh_layout textured = {{[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2}};

// ---- variants, with no device

TEST(meshes_and_materials_with_the_same_set_of_attributes_and_textures_share_one_variant_and_a_new_set_adds_one) {
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const uint32_t texture = scene_shader_feature_get(unlit, "base_color_texture");
    CHECK(texture != 0);
    // A position alone, in any format, is unlit itself.
    CHECK_EQ_UINT(unlit.id, scene_shader_variant(unlit, &(cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, 0, 0).id);
    CHECK_EQ_UINT(unlit.id, scene_shader_variant(unlit, &(cog_mesh_layout){{COG_GFX_VERTEX_SNORM16X4}}, 0, 0).id);
    // Locations unlit does not read, and an integer format where it reads a float, are left out of the set, joints
    // without weights, and the texture with the UV.
    cog_gfx_shader color = scene_shader_variant(unlit, &colored, 0, 0);
    CHECK(color.id != 0 && color.id != unlit.id);
    cog_mesh_layout no_weights = everything;
    no_weights.formats[6] = COG_GFX_VERTEX_NONE;
    CHECK_EQ_UINT(color.id, scene_shader_variant(unlit, &no_weights, texture, 0).id);
    const cog_mesh_layout integer_uv = {
        {[0] = COG_GFX_VERTEX_FLOAT16X4, [2] = COG_GFX_VERTEX_UINT16X2, [4] = COG_GFX_VERTEX_FLOAT32X3}};
    CHECK_EQ_UINT(color.id, scene_shader_variant(unlit, &integer_uv, texture, 0).id);
    // The UV alone, with no texture to sample by it, adds none; with one it does, and the sets before keep theirs.
    CHECK_EQ_UINT(unlit.id, scene_shader_variant(unlit, &textured, 0, 0).id);
    cog_gfx_shader uv = scene_shader_variant(unlit, &textured, texture, 0);
    CHECK(uv.id != 0 && uv.id != unlit.id && uv.id != color.id);
    CHECK_EQ_UINT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(uv));
    CHECK_EQ_UINT(uv.id, scene_shader_variant(unlit, &textured, texture, 0).id);
    CHECK_EQ_UINT(color.id, scene_shader_variant(unlit, &colored, 0, 0).id);
    // An alpha cutoff makes one more, shared by the materials of that value.
    cog_gfx_shader cut = scene_shader_variant(unlit, &colored, 0, 0.5f);
    CHECK(cut.id != 0 && cut.id != color.id);
    CHECK_EQ_UINT(cut.id, scene_shader_variant(unlit, &colored, 0, 0.5f).id);
    CHECK(scene_shader_variant(unlit, &colored, 0, 0.25f).id != cut.id);
    // Each adapting shader has its own; any other shader is its own variant.
    cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    CHECK(scene_shader_variant(lit, &colored, 0, 0).id != color.id);
    cog_gfx_shader sprite = gfx_api->shader_get("cog:shaders/sprite");
    CHECK_EQ_UINT(sprite.id, scene_shader_variant(sprite, &textured, 0, 0).id);
}

// ---- drawn offscreen, read back at probe pixels

#include "offscreen.h"

// The four corners of a square from -1 to 1, and its two triangles.
static const float corner_x[4] = {-1, 1, 1, -1}, corner_y[4] = {-1, -1, 1, 1};
static const uint32_t square_indices[6] = {0, 1, 2, 0, 2, 3};

static cog_material unlit(void) {
    return scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

// An entity drawing mesh at x, y, turned by rotation and scaled by scale, with material.
static void draw_turned(cog_mesh mesh, float x, float y, cog_quat rotation, float scale, cog_material material) {
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
                (const void *const[]){&(cog_transform){{x, y, 0}, rotation, {scale, scale, scale}}, &mesh, &material},
                3);
}

// An entity drawing mesh, 100 by 100 for a square from -1 to 1, at x, y, with material.
static void draw_at(cog_mesh mesh, float x, float y, cog_material material) {
    draw_turned(mesh, x, y, cog_quat_identity(), 50, material);
}

// A 1 by 1 or 2 by 2 RGBA8 texture of pixels, row by row from the top.
static cog_gfx_texture texture_of(int32_t size, const uint8_t *pixels) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                                  .size = {size, size},
                                                                                  .data = {pixels, size * size * 4}});
}

static cog_gfx_sampler nearest(void) {
    return gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST});
}

static const float green[4] = {0, 1, 0, 1};

// ---- a position only, a position and a colour, a position and UV with a texture, and the built-in meshes

static void drawing_meshes(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // A position only, white.
    float positions[12];
    for (int i = 0; i < 4; i++) {
        positions[i * 3] = corner_x[i];
        positions[i * 3 + 1] = corner_y[i];
        positions[i * 3 + 2] = 0;
    }
    cog_mesh plain = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                     COG_BYTES(positions), COG_BYTES(square_indices));
    // A position and a red colour.
    struct {
        float position[3];
        uint8_t color[4];
    } red_vertices[4];
    for (int i = 0; i < 4; i++)
        red_vertices[i] = (typeof(red_vertices[0])){{corner_x[i], corner_y[i], 0}, {255, 0, 0, 255}};
    cog_mesh red = scene_api->mesh_create(core_api->new_resource_id(), colored, COG_BYTES(red_vertices), COG_BYTES(square_indices));
    // A position and UV from the top left, over a 2 by 2 texture: red and green on top, yellow and magenta below.
    struct {
        float position[3], uv[2];
    } uv_vertices[4];
    for (int i = 0; i < 4; i++)
        uv_vertices[i] = (typeof(uv_vertices[0])){{corner_x[i], corner_y[i], 0}, {(corner_x[i] + 1) / 2,
                                                                                  (1 - corner_y[i]) / 2}};
    cog_mesh uv = scene_api->mesh_create(core_api->new_resource_id(), textured, COG_BYTES(uv_vertices), COG_BYTES(square_indices));
    static const uint8_t quadrants[] = {255, 0, 0, 255, 0, 255, 0, 255, 255, 255, 0, 255, 255, 0, 255, 255};
    cog_material plain_material = unlit(), texture_material = unlit();
    scene_api->material_set_binding(texture_material, "base_color_texture",
                             (cog_gfx_bind){.texture = texture_of(2, quadrants)});
    scene_api->material_set_binding(texture_material, "material_sampler", (cog_gfx_bind){.sampler = nearest()});
    draw_at(plain, -240, 0, plain_material);
    draw_at(red, -120, 0, plain_material);
    draw_at(uv, 0, 0, texture_material);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    PROBE({AT(-240, 0), WHITE}, {AT(-180, 0), BLUE}, {AT(-120, 0), RED}, {AT(-25, 25), RED}, {AT(25, 25), GREEN},
          {AT(-25, -25), YELLOW}, {AT(25, -25), MAGENTA}, {AT(60, 0), BLUE});
    // The built-in meshes, through a green material: the quad, the plane turned to face the camera, the cube and the
    // sphere, each 100 across.
    scene_api->destroy(scene);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material green_material = unlit();
    scene_api->material_set_binding(green_material, "material", (cog_gfx_bind){.data = COG_BYTES(green)});
    const char *const built_in[] = {"cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube", "cog:meshes/sphere"};
    for (int i = 0; i < 4; i++) {
        cog_quat facing = i == 1 ? cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(90)) : cog_quat_identity();
        draw_turned(scene_api->mesh_get(built_in[i]), -180.0f + i * 120, 0, facing, 100, green_material);
    }
    CHECK(platform_api->test_step() && settle_variants());
    PROBE({AT(-180, 0), GREEN}, {AT(-180, 45), GREEN}, {AT(-120, 0), BLUE}, {AT(-60, 0), GREEN}, {AT(-60, -45), GREEN},
          {AT(0, 0), BLUE}, {AT(60, 0), GREEN}, {AT(60, 45), GREEN}, {AT(120, 0), BLUE}, {AT(180, 0), GREEN},
          {AT(180, 45), GREEN}, {AT(220, 45), BLUE});
}

BODY(drawing_meshes)

TEST_CHILD(unlit_draws_meshes) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_meshes);
}

TEST(meshes_with_a_position_only_a_color_uv_and_a_texture_and_the_built_in_meshes_draw_through_unlit) {
    struct test_child child;
    SPAWN(unlit_draws_meshes, &child);
    check_child(&child);
}

// ---- positions in float, half-float and normalized formats

static void drawing_formats(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // The square's corners in each format, as -1 and 1, exact in each: FLOAT32X2's z and FLOAT16X4's are 0.
    float f32x2[8], f32x3[12], f32x4[16];
    uint16_t f16x4[16];
    int16_t s16x4[16];
    for (int i = 0; i < 4; i++) {
        f32x2[i * 2] = f32x3[i * 3] = f32x4[i * 4] = corner_x[i];
        f32x2[i * 2 + 1] = f32x3[i * 3 + 1] = f32x4[i * 4 + 1] = corner_y[i];
        f32x3[i * 3 + 2] = f32x4[i * 4 + 2] = 0;
        f32x4[i * 4 + 3] = 1;
        // 1 is 0x3c00 in half floats, -1 0xbc00.
        f16x4[i * 4] = corner_x[i] < 0 ? 0xbc00 : 0x3c00;
        f16x4[i * 4 + 1] = corner_y[i] < 0 ? 0xbc00 : 0x3c00;
        f16x4[i * 4 + 2] = 0;
        f16x4[i * 4 + 3] = 0x3c00;
        s16x4[i * 4] = (int16_t)(corner_x[i] * 32767);
        s16x4[i * 4 + 1] = (int16_t)(corner_y[i] * 32767);
        s16x4[i * 4 + 2] = 0;
        s16x4[i * 4 + 3] = 32767;
    }
    const struct {
        cog_gfx_vertex_format format;
        cog_bytes vertices;
    } formats[] = {
        {COG_GFX_VERTEX_FLOAT32X2, COG_BYTES(f32x2)}, {COG_GFX_VERTEX_FLOAT32X3, COG_BYTES(f32x3)},
        {COG_GFX_VERTEX_FLOAT32X4, COG_BYTES(f32x4)}, {COG_GFX_VERTEX_FLOAT16X4, COG_BYTES(f16x4)},
        {COG_GFX_VERTEX_SNORM16X4, COG_BYTES(s16x4)},
    };
    cog_material material = unlit();
    for (int i = 0; i < 5; i++) {
        cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{(uint8_t)formats[i].format}},
                                        formats[i].vertices, COG_BYTES(square_indices));
        draw_at(mesh, -240 + i * 120, 0, material);
    }
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    // Each square's centre and corners inside it, and between them.
    for (int i = 0; i < 5; i++) {
        float x = -240 + i * 120;
        PROBE({AT(x, 0), WHITE}, {AT(x - 45, 45), WHITE}, {AT(x + 45, -45), WHITE}, {AT(x + 60, 0), BLUE},
              {AT(x, 55), BLUE});
    }
}

BODY(drawing_formats)

TEST_CHILD(unlit_draws_formats) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_formats);
}

TEST(positions_in_float32x2_x3_x4_float16x4_and_snorm16x4_draw_the_same_pixels) {
    struct test_child child;
    SPAWN(unlit_draws_formats, &child);
    check_child(&child);
}

// ---- the material's colour times the texture and the vertex colour

static void multiplying(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // Linear (0.5, 1, 1) times the texture's (1, 128/255, 1), times the vertex colour's (1, 1, 128/255) where a mesh
    // has one.
    static const float base_color[4] = {0.5f, 1, 1, 1};
    static const uint8_t texel[4] = {255, 128, 255, 255};
    struct {
        float position[3], uv[2];
        uint8_t color[4];
    } with_color[4];
    struct {
        float position[3], uv[2];
    } without_color[4];
    for (int i = 0; i < 4; i++) {
        with_color[i] = (typeof(with_color[0])){{corner_x[i], corner_y[i], 0}, {0, 0}, {255, 255, 128, 255}};
        without_color[i] = (typeof(without_color[0])){{corner_x[i], corner_y[i], 0}, {0, 0}};
    }
    cog_mesh_layout layout = {
        {[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2, [4] = COG_GFX_VERTEX_UNORM8X4}};
    cog_mesh colored_mesh =
        scene_api->mesh_create(core_api->new_resource_id(), layout, COG_BYTES(with_color), COG_BYTES(square_indices));
    cog_mesh uncolored_mesh =
        scene_api->mesh_create(core_api->new_resource_id(), textured, COG_BYTES(without_color), COG_BYTES(square_indices));
    cog_material material = unlit();
    scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(base_color)});
    scene_api->material_set_binding(material, "base_color_texture", (cog_gfx_bind){.texture = texture_of(1, texel)});
    draw_at(colored_mesh, -100, 0, material);
    draw_at(uncolored_mesh, 100, 0, material);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    // Bytes in B, G, R order: R is 0.5 in both, G 128/255, and B 128/255 only with the vertex colour.
    const uint8_t half = srgb_byte(128 / 255.0), red_half = srgb_byte(0.5);
    PROBE({AT(-100, 0), {half, half, red_half, 255}, 1}, {AT(100, 0), {255, half, red_half, 255}, 1},
          {AT(0, 0), BLUE});
}

BODY(multiplying)

TEST_CHILD(unlit_multiplies) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_multiplying);
}

TEST(the_materials_color_multiplies_the_texture_and_the_vertex_color) {
    struct test_child child;
    SPAWN(unlit_multiplies, &child);
    check_child(&child);
}

// ---- an alpha cutoff, through unlit and lit

static void cutting(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // The material's alpha is 0.8 and the vertex colour's too; the texture's is 1 on the left, where all three make
    // 0.64, and 0.75 on the right, where they make 0.48 and any two of them more than the cutoff.
    static const float base_color[12] = {1, 1, 1, 0.8f};
    static const uint8_t texels[] = {255, 255, 255, 255, 255, 255, 255, 191, 255, 255, 255, 255, 255, 255, 255, 191};
    struct {
        float position[3], uv[2];
        uint8_t color[4];
    } vertices[4];
    for (int i = 0; i < 4; i++)
        vertices[i] = (typeof(vertices[0])){
            {corner_x[i], corner_y[i], 0}, {(corner_x[i] + 1) / 2, (1 - corner_y[i]) / 2}, {255, 255, 255, 204}};
    cog_mesh leaf = scene_api->mesh_create(
        core_api->new_resource_id(),
        (cog_mesh_layout){
            {[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2, [4] = COG_GFX_VERTEX_UNORM8X4}},
        COG_BYTES(vertices), COG_BYTES(square_indices));
    cog_gfx_texture texture = texture_of(2, texels);
    cog_gfx_sampler sampler = nearest();
    // Unlit with the cutoff, lit with it, and unlit with none.
    const char *const shaders[] = {"cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/unlit"};
    for (int i = 0; i < 3; i++) {
        cog_material material = scene_api->material_create(
            core_api->new_resource_id(),
            &(cog_material_desc){.shader = gfx_api->shader_get(shaders[i]), .alpha_cutoff = i < 2 ? 0.5f : 0});
        scene_api->material_set_binding(material, "material",
                                        (cog_gfx_bind){.data = {base_color, i == 1 ? 48 : 16}});
        scene_api->material_set_binding(material, "base_color_texture", (cog_gfx_bind){.texture = texture});
        scene_api->material_set_binding(material, "material_sampler", (cog_gfx_bind){.sampler = sampler});
        draw_at(leaf, -150 + i * 150, 0, material);
    }
    // Green behind them all, drawn after them: a hole leaves no depth, or it would not show there.
    cog_material behind = unlit();
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    scene_api->material_set_binding(behind, "material", (cog_gfx_bind){.data = COG_BYTES(green)});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&(cog_transform){{0, 0, -1}, cog_quat_identity(), {500, 150, 1}}, &quad, &behind},
                3);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/lit")));
    // Lit, with no light, is black.
    PROBE({AT(-175, 0), {255, 255, 255, 163}, 1}, {AT(-125, 0), GREEN}, {AT(-25, 0), {0, 0, 0, 163}, 1},
          {AT(25, 0), GREEN}, {AT(125, 0), {255, 255, 255, 163}, 1}, {AT(175, 0), {255, 255, 255, 122}, 1});
}

BODY(cutting)

TEST_CHILD(unlit_and_lit_cut) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_cutting);
}

TEST(an_alpha_cutoff_leaves_out_what_the_material_the_texture_and_the_vertex_color_together_make_fainter) {
    struct test_child child;
    SPAWN(unlit_and_lit_cut, &child);
    check_child(&child);
}

// ---- attributes unlit does not read, and a texture a mesh without UV leaves out

static void leaving_out(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    struct {
        float position[3], normal[3], tangent[4];
        uint8_t color[4];
        uint16_t joints[4];
        uint8_t weights[4];
        float other, others[2];
    } all[4];
    struct {
        float position[3];
        uint8_t color[4];
    } some[4];
    static_assert(sizeof all[0] == 68);
    for (int i = 0; i < 4; i++) {
        all[i] = (typeof(all[0])){
            {corner_x[i], corner_y[i], 0}, {0, 0, 1}, {1, 0, 0, 1}, {0, 255, 0, 255}, {1, 2, 3, 4}, {255, 0, 0, 0}, 7,
            {8, 9}};
        some[i] = (typeof(some[0])){{corner_x[i], corner_y[i], 0}, {0, 255, 0, 255}};
    }
    cog_mesh all_mesh = scene_api->mesh_create(core_api->new_resource_id(), everything, COG_BYTES(all), COG_BYTES(square_indices));
    cog_mesh some_mesh = scene_api->mesh_create(core_api->new_resource_id(), colored, COG_BYTES(some), COG_BYTES(square_indices));
    // A black texture, which a mesh without UV leaves out.
    static const uint8_t black[4] = {0, 0, 0, 255};
    cog_material material = unlit();
    scene_api->material_set_binding(material, "base_color_texture", (cog_gfx_bind){.texture = texture_of(1, black)});
    draw_at(all_mesh, -100, 0, material);
    draw_at(some_mesh, 100, 0, material);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    PROBE({AT(-100, 0), GREEN}, {AT(100, 0), GREEN}, {AT(0, 0), BLUE});
}

BODY(leaving_out)

TEST_CHILD(unlit_leaves_out) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_leaving_out);
}

TEST(attributes_unlit_does_not_read_and_a_texture_a_mesh_without_uv_leaves_out_draw_as_if_absent_logging_nothing) {
    struct test_child child;
    SPAWN(unlit_leaves_out, &child);
    check_child(&child);
}
