// Terrains drawn (architecture.md, Terrain), each test in a child stepping an offscreen cog_test_run, read by pixels:
// the ground stands where get_points says, with no crack between two patches or two terrains, and faces as it says,
// near and far, by a game's own shader; its holes are cut where get_points finds none, whatever its level, in a depth
// pass too, and the land beside them stands and faces as without; its light is lit's on a mesh of its shape; cog's is
// lit, tinted, on its layers and hidden as a mesh is, all in one draw; it is simpler with distance, with no crack and
// the same picture whatever its patches are, and slides from level to level; land of several terrains has the light of
// one; a terrain is drawn once it is whole, as it was while its file is loaded again, and after a device loss; and one
// made and destroyed leaves nothing. And on headless, what an entity that shows a terrain is given, and what is taken
// back.

#include "allocations.h"
#include "gfx/ticking_platform.h"
#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/terrain.h"
#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"

#include <math.h>
#include <string.h>

constexpr float pi = 3.14159265f;
constexpr uint32_t patches_drawn = 4; // of a terrain of 32 squares

// Has the scene's camera look down at place, x to its right and z down.
static void look_down_at(cog_vec3 place, float pixels_per_metre) {
    *transform_of(scene_world, scene_camera) =
        (cog_transform){place, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2), {1, 1, 1}};
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height =
        target_height / pixels_per_metre;
}

static const cog_color blue = {0, 0, 255, 255}; // what the camera clears to, and no land has

static uint32_t count_clear(const uint8_t *target) {
    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)};
    uint32_t count = 0;
    for (int32_t i = 0; i < target_width * target_height; i++) count += probe_near(&target[i * 4], clear, 0);
    return count;
}

static cog_entity show_at(cog_vec3 place, cog_terrain terrain) {
    return show_terrain(scene_world, (cog_entity){}, place, terrain);
}

static bool step_until_drawn(cog_entity entity) {
    while (!was_drawn(entity))
        if (!platform_api->test_step()) return false;
    return true;
}

// A material of the shader wgsl, which shader is given.
static cog_material create_material(const char *wgsl, cog_gfx_shader *shader) {
    *shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = *shader});
}

// What a shader returns for color, so that an sRGB target stores it as it is.
#define STORE_WGSL                                                                                                     \
    "fn store(color: vec3f) -> vec4f {\n"                                                                              \
    "    let curved = pow((color + 0.055) / 1.055, vec3f(2.4));\n"                                                     \
    "    return vec4f(select(color / 12.92, curved, color > vec3f(0.04045)), 1.0);\n"                                  \
    "}\n"

// ---- where the ground stands

// Its colour is the ground's height, in quarters of a metre above 0, in red and green, and no blue.
static const char height_wgsl[] =
    "#include cog:wgsl/terrain\n" STORE_WGSL
    "struct Out {\n"
    "    @builtin(position) position: vec4f, @location(0) at: vec3f, @location(1) @interpolate(flat) i: u32\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) corner: vec2f) -> Out {\n"
    "    let at = cog_terrain_place(i, corner);\n"
    "    return Out(scene.projection * scene.view * vec4f(at, 1.0), at, i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    cog_terrain_cut_holes(in.i, in.at);\n"
    "    return store(vec3f(vec2f(in.at.y * 4.0 / 255.0), 0.0));\n"
    "}\n";

// Where the terrains side by side meet, in points of the grid, far from the world's origin: where their edges, each
// counted from its own corner, would round apart.
constexpr int32_t middle_x = 251 * 32, middle_z = -251 * 32;

// Rugged ground, the same for each terrain of a world, by the point of the world's grid.
static uint16_t get_rugged_height(int32_t x, int32_t z) {
    uint32_t mixed = (uint32_t)x * 0x9e3779b1u ^ (uint32_t)z * 0x85ebca77u;
    mixed ^= mixed >> 15;
    mixed *= 0xc2b2ae3du;
    return (uint16_t)(mixed >> 16);
}

static int32_t first_x, first_z; // the point of the grid at the corner of the terrain being made

static uint16_t give_rugged_height(uint32_t x, uint32_t z) {
    return get_rugged_height(first_x + (int32_t)x, first_z + (int32_t)z);
}

static void check_ground(void) {
    constexpr float step = 0.3f, pixels_per_metre = 10, lowest = 2, highest = 60;
    const cog_vec3 middle = {middle_x * step, 0, middle_z * step};
    make_scene_clearing_to(blue);
    look_down_at(middle, pixels_per_metre);
    scene_api->set_detail(100); // the finest squares at any distance
    cog_gfx_shader shader;
    const cog_material material = create_material(height_wgsl, &shader);
    cog_entity last;
    for (int32_t i = 0; i < 4; i++) {
        first_x = middle_x - (i & 1 ? 0 : 32), first_z = middle_z - (i & 2 ? 0 : 32);
        const cog_terrain terrain = create_terrain(
            (cog_terrain_desc){.squares = 32, .grid_step = step, .lowest = lowest, .highest = highest},
            give_rugged_height);
        // As a game counts it, whose 9.6 is not quite 32 times 0.3.
        last = show_at((cog_vec3){(float)(first_x / 32) * 9.6f, 0, (float)(first_z / 32) * 9.6f}, terrain);
        put(scene_world, last, scene_api->material_component(), &material);
    }
    CHECK(settle_shader(shader) && step_until_drawn(last));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));

    // Every pixel but those by the outer edge.
    constexpr int32_t reach = (int32_t)(32 * step * pixels_per_metre) - 1;
    static_assert(reach < target_height / 2 && reach < target_width / 2);
    constexpr uint32_t count = 4 * reach * reach;
    static cog_vec3 places[count];
    static cog_terrain_point points[count];
    for (uint32_t i = 0; i < count; i++)
        places[i] = (cog_vec3){middle.x + ((float)((int32_t)i % (2 * reach) - reach) + 0.5f) / pixels_per_metre, 1000,
                               middle.z + ((float)((int32_t)i / (2 * reach) - reach) + 0.5f) / pixels_per_metre};
    terrain_api->get_points(scene_world, places, points, count);
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *pixel = pixel_in(target, target_width / 2 - reach + (int32_t)i % (2 * reach),
                                        target_height / 2 - reach + (int32_t)i / (2 * reach));
        // Within a metre: across a square the ground may rise 58 metres, 20 to a pixel, and a place this far out is
        // known to a 4000th of a metre.
        wrong += fabsf((float)pixel[1] / 4 - points[i].position.y) > 1;
    }
    CHECK_EQ_UINT(0, wrong);

    // So near that a place rounded apart, a 4000th of a metre there, is a gap of 5 pixels: where four terrains meet,
    // and where four patches of one do.
    for (int32_t off = 0; off <= 16; off += 16) {
        look_down_at((cog_vec3){(float)(middle_x + off) * step, 0, (float)(middle_z + off) * step}, 20'000);
        CHECK(read_whole_target(target));
        CHECK_EQ_UINT(0, count_clear(target));
    }
}

BODY(check_ground)

static void compose_drawn(void) {
    test_register_builtins();
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    scene_inspect(true);
}

TEST_CHILD(draws_the_ground) {
    compose_drawn();
    run_offscreen(body_check_ground);
}

TEST(the_ground_is_drawn_where_get_points_says_with_no_crack_between_patches_or_terrains) {
    struct test_child child;
    SPAWN(draws_the_ground, &child);
    check_child(&child);
}

// ---- which way it faces

// Its colour is the normal, each part from -1 to 1 as 0 to 1.
static const char normal_wgsl[] =
    "#include cog:wgsl/terrain\n" STORE_WGSL
    "struct Out {\n"
    "    @builtin(position) position: vec4f, @location(0) at: vec3f, @location(1) @interpolate(flat) i: u32\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) corner: vec2f) -> Out {\n"
    "    let at = cog_terrain_place(i, corner);\n"
    "    return Out(scene.projection * scene.view * vec4f(at, 1.0), at, i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let normal = cog_terrain_normal(in.i, in.at);\n"
    "    cog_terrain_cut_holes(in.i, in.at);\n"
    "    return store(normal * 0.5 + 0.5);\n"
    "}\n";

// Hills and valleys, 128 points from top to top, up to 34 degrees steep with a metre a point and 65535 at 64 metres.
static uint16_t raise_hills(uint32_t x, uint32_t z) {
    return (uint16_t)(32768 + 10000 * (sinf((float)x * pi / 64) + sinf((float)z * pi / 64 + 1)));
}

// Those with a furrow two metres deep at each point that no level but the finest two has.
static uint16_t raise_furrowed_hills(uint32_t x, uint32_t z) {
    return raise_hills(x, z) - (x % 4 == 1 || z % 4 == 1 ? 2048 : 0);
}

static uint32_t hills_x, hills_z; // where the terrain being made has its corner in them

static uint16_t give_hills(uint32_t x, uint32_t z) {
    return raise_furrowed_hills(hills_x + x, hills_z + z);
}

// How many of the pixels of a terrain of side pixels a side, whose corner is the world's origin and in the middle of
// the target, show another normal than the ground of world has there, each part within tolerance.
static uint32_t count_other_normals(cog_world world, int32_t side, float pixels_per_metre, float tolerance) {
    static uint8_t target[target_width * target_height * 4];
    if (!read_whole_target(target)) return UINT32_MAX;
    uint32_t count = 0;
    for (int32_t i = 0; i < side * side; i++) {
        const int32_t x = i % side, z = i / side;
        const cog_terrain_point point =
            get_point(world, ((float)x + 0.5f) / pixels_per_metre, ((float)z + 0.5f) / pixels_per_metre);
        if (is_nowhere(point)) continue; // a hole
        const cog_vec3 normal = point.normal;
        const uint8_t *pixel = pixel_in(target, (target_width - side) / 2 + x, (target_height - side) / 2 + z);
        const float expected[] = {normal.z, normal.y, normal.x};
        bool is_other = false;
        for (uint32_t part = 0; part < 3; part++)
            is_other |= fabsf((float)pixel[part] / 127.5f - 1 - expected[part]) > tolerance;
        count += is_other;
    }
    return count;
}

static void check_normals(void) {
    make_scene_clearing_to(blue);
    cog_gfx_shader shader;
    const cog_material material = create_material(normal_wgsl, &shader);

    // Rugged ground, 6 pixels to a square, to its very edges.
    first_x = first_z = 0;
    const cog_entity rugged = show_at((cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 0.5f, .lowest = 0, .highest = 0.5f}, give_rugged_height));
    put(scene_world, rugged, scene_api->material_component(), &material);
    look_down_at((cog_vec3){8, 10, 8}, 12);
    CHECK(settle_shader(shader) && step_until_drawn(rugged));
    CHECK_EQ_UINT(0, count_other_normals(scene_world, 192, 12, 0.02f));

    // Furrowed hills, 4 squares to a pixel, show those of the hills alone, which lie in a world that is not drawn, and
    // not from half a mip's square beside, which would be 0.1 off.
    destroy_entity(scene_world, rugged);
    const cog_terrain_desc desc = {.squares = 512, .grid_step = 1, .lowest = 0, .highest = 64};
    const cog_entity furrowed = show_at((cog_vec3){}, create_terrain(desc, raise_furrowed_hills));
    put(scene_world, furrowed, scene_api->material_component(), &material);
    const cog_world smooth = ecs_api->world_create();
    show_terrain(smooth, (cog_entity){}, (cog_vec3){}, create_terrain(desc, raise_hills));
    look_down_at((cog_vec3){256, 100, 256}, 0.25f);
    CHECK(step_until_drawn(furrowed));
    CHECK_EQ_UINT(0, count_other_normals(smooth, 128, 0.25f, 0.03f));
}

BODY(check_normals)

TEST_CHILD(draws_normals) {
    compose_drawn();
    run_offscreen(body_check_normals);
}

TEST(the_light_has_the_normals_of_get_points_near_and_those_of_the_land_and_not_its_furrows_far_away) {
    struct test_child child;
    SPAWN(draws_normals, &child);
    check_child(&child);
}

// ---- holes

// A slope of an eighth along x and a sixteenth along z, with holes at every place among the levels' squares: single
// ones, one of 21 by 14 points with a strip of land through it, and one over the edge.
static uint16_t give_holed_slope(uint32_t x, uint32_t z) {
    const bool is_single = (x * 7 + z * 13) % 211 == 0;
    const bool is_wide = x >= 53 && x <= 73 && z >= 58 && z <= 71 && (x < 62 || x > 64);
    const bool is_on_edge = x <= 3 && z >= 29 && z <= 43;
    return is_single || is_wide || is_on_edge ? 65535 : (uint16_t)(1000 + 125 * x + 62 * z);
}

// The camera's view, whose one pass is named depth, into a depth target, and after it the color pass, which keeps it.
static cog_gfx_texture depth;

static void render_after_depth(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {.name = "depth", .camera = scene_camera,
                           .targets.depth = {.texture = depth, .clear = {1}}};
    scene_api->draw(scene, &pass);
    pass.name = "color";
    pass.targets = (cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}},
                                  .depth = {.texture = depth, .keep = true}};
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void check_holes(void) {
    make_scene_clearing_to(blue);
    cog_gfx_shader heights, normals;
    const cog_material height_material = create_material(height_wgsl, &heights),
                       normal_material = create_material(normal_wgsl, &normals);
    const cog_terrain_desc desc = {.squares = 128, .grid_step = 1, .lowest = 0, .highest = 65.535f, .holes = true};
    const cog_entity land = show_at((cog_vec3){}, create_terrain(desc, give_holed_slope));
    put(scene_world, land, scene_api->material_component(), &height_material);
    look_down_at((cog_vec3){64, 100, 64}, 1);
    CHECK(settle_shader(heights) && step_until_drawn(land));

    // Squares of the finest level, of each one after it half way to the next, and of the last.
    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)}, floor[] = {SCREEN_BYTES(255, 255, 255)};
    static const float details[] = {100, 6.5f, 3.25f, 1.6f, 1};
    static uint8_t target[target_width * target_height * 4];
    static bool is_hole[128][128];
    uint32_t hole_count = 0;
    for (uint32_t i = 0; i < sizeof details / sizeof *details; i++) {
        scene_api->set_detail(details[i]);
        CHECK(read_whole_target(target));
        uint32_t wrong = 0;
        for (int32_t z = 0; z < 128; z++) {
            for (int32_t x = 0; x < 128; x++) {
                const float at_x = (float)x + 0.5f, at_z = (float)z + 0.5f;
                is_hole[z][x] = is_nowhere(get_point(scene_world, at_x, at_z));
                hole_count += is_hole[z][x];
                const uint8_t *pixel = pixel_in(target, target_width / 2 - 64 + x, target_height / 2 - 64 + z);
                // Within half a metre, of 65 that a mark is above the land or up to 25 below it.
                const float height = 1 + 0.125f * at_x + 0.062f * at_z;
                const bool is_clear = probe_near(pixel, clear, 0);
                wrong += is_hole[z][x] ? !is_clear : is_clear || fabsf((float)pixel[1] / 4 - height) > 0.5f;
            }
        }
        CHECK_EQ_UINT(0, wrong);
    }
    CHECK(hole_count > 1000);

    // Four squares to a pixel, from mips of every second and fourth height.
    put(scene_world, land, scene_api->material_component(), &normal_material);
    CHECK(settle_shader(normals));
    look_down_at((cog_vec3){64, 100, 64}, 0.25f);
    CHECK_EQ_UINT(0, count_other_normals(scene_world, 32, 0.25f, 0.02f));

    // cog's own shader, over a white floor that shows through the holes alone, and in a depth pass, which hides the
    // floor behind the land and not in the holes.
    put(scene_world, land, scene_api->material_component(), nullptr);
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material white = scene_api->material_create(core_api->new_resource_id(),
                                                          &(cog_material_desc){.shader = unlit});
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&(cog_transform){{64, -10, 64},
                                                       cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2),
                                                       {128, 128, 1}},
                                      &quad, &white}, 3);
    look_down_at((cog_vec3){64, 100, 64}, 1);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && settle_shader(unlit));
    for (int i = 0; i < 2; i++) {
        CHECK(read_whole_target(target));
        uint32_t wrong = 0;
        for (int32_t z = 0; z < 128; z++)
            for (int32_t x = 0; x < 128; x++)
                wrong += probe_near(pixel_in(target, target_width / 2 - 64 + x, target_height / 2 - 64 + z), floor,
                                    0) != is_hole[z][x];
        CHECK_EQ_UINT(0, wrong);
        if (i) break;
        depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {target_width, target_height},
                                                                .render_target = true});
        platform_api->on_render(render_after_depth, nullptr);
        CHECK(settle_variants());
    }
}

BODY(check_holes)

TEST_CHILD(draws_holes) {
    compose_drawn();
    run_offscreen(body_check_holes);
}

TEST(holes_are_cut_where_get_points_finds_none_at_every_level_and_the_land_beside_them_is_as_without) {
    struct test_child child;
    SPAWN(draws_holes, &child);
    check_child(&child);
}

// ---- lit as a mesh is

// The mesh of terrain's land, of 32 squares of a metre, that scene_world shows at its origin.
static cog_mesh make_mesh_of_land(void) {
    constexpr uint32_t side = 33;
    static cog_vec3 places[side * side], vertices[side * side][2];
    static cog_terrain_point points[side * side];
    static uint32_t indices[32 * 32 * 6];
    uint32_t count = 0;
    for (uint32_t i = 0; i < side * side; i++) places[i] = (cog_vec3){(float)(i % side), 0, (float)(i / side)};
    terrain_api->get_points(scene_world, places, points, side * side);
    for (uint32_t i = 0; i < side * side; i++) {
        vertices[i][0] = points[i].position, vertices[i][1] = points[i].normal;
        if (i % side == 32 || i / side == 32) continue;
        const uint32_t square[] = {i, i + side, i + 1, i + 1, i + side, i + side + 1};
        for (uint32_t at = 0; at < 6; at++) indices[count++] = square[at];
    }
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(vertices), COG_BYTES(indices));
}

static void check_light(void) {
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){16, 60, 16}, 6);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){
                    &(cog_transform){{}, cog_quat_from_axis_angle((cog_vec3){0.6f, 0.8f, 0}, -pi / 4), {1, 1, 1}},
                    &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = 2}}, 2);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{10, 40, 20}, cog_quat_identity(), {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 0.5f, 0},
                                                   .intensity = 200, .range = 60}}, 2);
    const cog_entity land = show_at((cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 64}, raise_hills));
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(land));
    static uint8_t target[target_width * target_height * 4], expected[target_width * target_height * 4];
    CHECK(read_whole_target(target));

    const cog_mesh mesh = make_mesh_of_land();
    destroy_entity(scene_world, land);
    const cog_entity shape =
        make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                    (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {1, 1, 1}}, &mesh}, 2);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/lit")) && step_until_drawn(shape));
    CHECK(read_whole_target(expected));
    CHECK(has_same_pixels(target, expected, 2));
    // Light there is, and not one everywhere.
    const uint8_t *here = pixel_in(expected, 240, 40), *there = pixel_in(expected, 400, 160);
    CHECK(here[2] > 40 && there[2] > 40 && !probe_near(here, there, 10));
}

BODY(check_light)

TEST_CHILD(draws_lit) {
    compose_drawn();
    run_offscreen(body_check_light);
}

TEST(the_light_on_a_terrain_is_that_of_lit_on_a_mesh_of_its_shape) {
    struct test_child child;
    SPAWN(draws_lit, &child);
    check_child(&child);
}

// ---- drawn as a mesh is

// A roof, its ridge along z, at 45 degrees.
static uint16_t raise_roof(uint32_t x, uint32_t) {
    return (uint16_t)(1000 * (x < 16 ? x : 32 - x));
}

static cog_camera get_camera(void) {
    return *(const cog_camera *)ecs_api->entity_read(scene_world, scene_camera, scene_api->camera_component());
}

static void check_as_mesh(void) {
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){}, 1);
    scene_api->set_detail(100);
    // Two cameras side by side, the right one showing layer 2 too.
    cog_camera camera = get_camera();
    camera.viewport = (cog_rect){0, 0, 0.5f, 1};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    camera.viewport.x = 0.5f, camera.layers = 3, camera.order = 1;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){transform_of(scene_world, scene_camera), &camera}, 2);
    // From the right, down the ridge's right side.
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, pi / 2),
                                                       {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1},
                                                   .intensity = 3, .layers = 3}},
                2);

    // One terrain, on four entities.
    const cog_terrain roof = create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 65.535f}, raise_roof);
    const cog_entity plain = show_at((cog_vec3){-116, 0, 0}, roof), tinted = show_at((cog_vec3){-16, 0, 0}, roof),
                     layered = show_at((cog_vec3){84, 0, 0}, roof), hidden = show_at((cog_vec3){-16, 0, 50}, roof);
    put(scene_world, tinted, scene_api->tint_component(), &(cog_tint){{255, 0, 0, 255}});
    put(scene_world, layered, scene_api->visibility_component(), &(cog_visibility){true, 2});
    put(scene_world, hidden, scene_api->visibility_component(), &(cog_visibility){false, 1});
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(layered));

    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
#define LEFT(x, z) pixel_in(target, 160 + (x), 100 + (z))
#define RIGHT(x, z) pixel_in(target, 480 + (x), 100 + (z))
    const uint8_t *lit = LEFT(-92, 16), *red = LEFT(8, 16);
    CHECK(lit[0] > 100 && lit[0] == lit[1] && lit[1] == lit[2]); // the side that faces the light
    CHECK(probe_near(LEFT(-108, 16), (const uint8_t[])BLACK, 0)); // and the other
    CHECK(!probe_near(red, lit, 100) && red[1] < lit[1]);
    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)};
    CHECK(probe_near(LEFT(108, 16), clear, 0) && probe_near(RIGHT(108, 16), lit, 0));
    CHECK(probe_near(RIGHT(-92, 16), lit, 0) && probe_near(RIGHT(8, 16), red, 0));
    CHECK(probe_near(LEFT(8, 66), clear, 0) && probe_near(RIGHT(8, 66), clear, 0));

    const scene_inspected_pass *passes = passes_drawn(2);
    CHECK(passes);
    CHECK_EQ_UINT(1, passes[0].draw_count);
    CHECK_EQ_UINT(2 * patches_drawn, passes[0].draws[0].instance_count);
    CHECK_EQ_UINT(1, passes[1].draw_count);
    CHECK_EQ_UINT(3 * patches_drawn, passes[1].draws[0].instance_count);
    CHECK(was_drawn(plain) && !was_drawn(hidden));
}

BODY(check_as_mesh)

TEST_CHILD(draws_as_meshes) {
    compose_drawn();
    run_offscreen(body_check_as_mesh);
}

TEST(a_terrain_is_lit_tinted_on_its_layers_and_hidden_as_a_mesh_is_and_all_who_show_it_are_one_draw) {
    struct test_child child;
    SPAWN(draws_as_meshes, &child);
    check_child(&child);
}

// ---- simpler with distance

constexpr uint32_t wide_squares = 128; // of each of the four terrains below, side by side around the origin

// Up to 3 metres, of a range of 200.
static uint16_t give_low_height(uint32_t x, uint32_t z) {
    return give_rugged_height(x, z) / 66;
}

// The same, but for a spire in every 16 squares each way, as high as the range.
static uint16_t give_spired_height(uint32_t x, uint32_t z) {
    return x % 16 == 7 && z % 16 == 9 ? UINT16_MAX : give_low_height(x, z);
}

// Shows ground of get_height's in four terrains whose patches have patch_squares.
static void show_wide_land(height_fn get_height, const uint32_t patch_squares[4], cog_material material,
                           cog_entity shown[4]) {
    for (int32_t i = 0; i < 4; i++) {
        first_x = i & 1 ? 0 : -(int32_t)wide_squares, first_z = i & 2 ? 0 : -(int32_t)wide_squares;
        const cog_terrain terrain =
            create_terrain((cog_terrain_desc){.squares = wide_squares, .grid_step = 1, .lowest = 0, .highest = 200,
                                              .patch_squares = patch_squares[i]}, get_height);
        shown[i] = show_at((cog_vec3){(float)first_x, 0, (float)first_z}, terrain);
        put(scene_world, shown[i], scene_api->material_component(), &material);
    }
}

// Steps until the wide land is all drawn, the camera high above it, where it sees all four terrains.
static bool step_until_land_drawn(const cog_entity shown[4]) {
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 300, 0}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2), {1, 1, 1}};
    for (int i = 0; i < 4; i++)
        if (!step_until_drawn(shown[i])) return false;
    return true;
}

// The pixels of the clear colour with land above them. Seen by a level camera over the land there are none, since what
// is above another in a picture is further away.
static uint32_t count_sky_below_land(const uint8_t *target) {
    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)};
    uint32_t count = 0;
    for (int32_t x = 0; x < target_width; x++) {
        bool is_land_above = false;
        for (int32_t y = 0; y < target_height; y++) {
            const bool is_sky = probe_near(pixel_in(target, x, y), clear, 0);
            count += is_sky && is_land_above;
            is_land_above |= !is_sky;
        }
    }
    return count;
}

// Over the seams of the terrains, close to the ground and high above it.
static const struct {
    cog_vec3 place;
    float turn, detail;
} looks[] = {
    {{11.3f, 5, 8.2f}, 0.4f, 1},    {{-37.6f, 5, 21.7f}, 2.1f, 0.3f}, {{70.1f, 12, -3.4f}, 1.5f, 0.3f},
    {{4.7f, 30, 90.2f}, 0, 0.3f},   {{-90.5f, 45, -80.3f}, 4, 1},     {{100.4f, 90, 100.9f}, 0.8f, 1},
    {{-15.2f, 60, 120.6f}, 0.1f, 0.3f},
};
constexpr uint32_t look_count = sizeof looks / sizeof *looks;

static bool take_pictures(uint8_t pictures[look_count][target_width * target_height * 4]) {
    for (uint32_t i = 0; i < look_count; i++) {
        *transform_of(scene_world, scene_camera) = (cog_transform){
            looks[i].place, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, looks[i].turn), {1, 1, 1}};
        scene_api->set_detail(looks[i].detail);
        if (!read_whole_target(pictures[i])) return false;
    }
    return true;
}

// Shows the furrowed hills around the world's origin, 256 squares a side: as one terrain, or as four whose patches
// differ, the first of which is drawn before the others come.
static bool show_hills(cog_material material, cog_gfx_shader shader, bool is_one, cog_entity shown[4]) {
    const uint32_t patch_squares[] = {16, 64, 32, 16}, count = is_one ? 1 : 4;
    for (uint32_t i = 0; i < count; i++) {
        hills_x = i & 1 ? wide_squares : 0, hills_z = i & 2 ? wide_squares : 0;
        const cog_terrain terrain = create_terrain(
            (cog_terrain_desc){.squares = is_one ? 2 * wide_squares : wide_squares, .grid_step = 1, .lowest = 0,
                               .highest = 64, .patch_squares = patch_squares[i]}, give_hills);
        const cog_vec3 corner = {(float)hills_x - wide_squares, 0, (float)hills_z - wide_squares};
        shown[i] = show_at(corner, terrain);
        put(scene_world, shown[i], scene_api->material_component(), &material);
        look_down_at((cog_vec3){0, 100, 0}, 0.5f);
        if ((!i || i == count - 1) && !(settle_shader(shader) && step_until_drawn(shown[i]))) return false;
    }
    return true;
}

static void check_one_light(void) {
    make_scene_clearing_to(blue);
    cog_gfx_shader shader;
    const cog_material material = create_material(normal_wgsl, &shader);
    // From close by, and from so far that each mip the smaller ones have is read, the last alone at 8 squares to a
    // pixel.
    static const float pixels_per_metre[] = {16, 1, 0.4f, 0.2f, 0.125f};
    constexpr uint32_t view_count = sizeof pixels_per_metre / sizeof *pixels_per_metre;
    static uint8_t whole[view_count][target_width * target_height * 4], target[sizeof *whole];
    cog_entity one[4], four[4];
    CHECK(show_hills(material, shader, true, one));
    for (uint32_t i = 0; i < view_count; i++) {
        look_down_at((cog_vec3){0, 100, 0}, pixels_per_metre[i]);
        CHECK(read_whole_target(whole[i]));
    }
    destroy_entity(scene_world, one[0]);
    CHECK(show_hills(material, shader, false, four));
    for (uint32_t i = 0; i < view_count; i++) {
        look_down_at((cog_vec3){0, 100, 0}, pixels_per_metre[i]);
        CHECK(read_whole_target(target));
        CHECK(has_same_pixels(target, whole[i], 1));
    }
}

BODY(check_one_light)

TEST_CHILD(draws_one_light) {
    compose_drawn();
    run_offscreen(body_check_one_light);
}

TEST(land_of_four_terrains_has_the_light_of_one_near_and_far_whatever_their_patches_are) {
    struct test_child child;
    SPAWN(draws_one_light, &child);
    check_child(&child);
}

static void check_no_crack(void) {
    make_scene_clearing_to(blue);
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.fov_y = pi * 0.55f, .clear_color = blue});
    cog_gfx_shader shader;
    const cog_material material = create_material(height_wgsl, &shader);
    // The spires reach far over the ground, so that the patches below a camera are chosen as if they were near, and
    // their vertices, which are not, slide over several levels.
    cog_entity lands[2][4];
    show_wide_land(give_spired_height, (const uint32_t[]){16, 64, 32, 16}, material, lands[0]);
    CHECK(settle_shader(shader) && step_until_land_drawn(lands[0]));
    static uint8_t mixed[look_count][target_width * target_height * 4], other[look_count][sizeof *mixed];
    CHECK(take_pictures(mixed));
    for (uint32_t i = 0; i < look_count; i++) CHECK_EQ_UINT(0, count_sky_below_land(mixed[i]));

    // The same ground in other patches is the same picture, so that no one sees a patch take another level.
    for (int i = 0; i < 4; i++) destroy_entity(scene_world, lands[0][i]);
    show_wide_land(give_spired_height, (const uint32_t[]){64, 16, 16, 32}, material, lands[1]);
    CHECK(step_until_land_drawn(lands[1]));
    CHECK(take_pictures(other));
    for (uint32_t i = 0; i < look_count; i++) CHECK(has_same_pixels(other[i], mixed[i], 0));
}

BODY(check_no_crack)

TEST_CHILD(draws_with_no_crack) {
    compose_drawn();
    run_offscreen(body_check_no_crack);
}

TEST(land_simpler_with_distance_has_no_crack_and_looks_the_same_whatever_its_patches_are) {
    struct test_child child;
    SPAWN(draws_with_no_crack, &child);
    check_child(&child);
}

// Whether pass, over the corner the four terrains share, which it shows for half_width metres to each side and
// half_depth up and down, drew each of them in one draw, in as many patches as the view reaches where all are of level.
static bool has_level(const scene_inspected_pass *pass, float half_width, float half_depth, uint32_t level) {
    const float side = (float)(16u << level);
    bool is_so = pass->draw_count == 4;
    for (uint32_t i = 0; is_so && i < 4; i++)
        is_so = pass->draws[i].instance_count == (uint32_t)(ceilf(half_width / side) * ceilf(half_depth / side));
    return is_so;
}

// has_level for each of the last frame's two views, 3 pixels a metre and 6, each 320 pixels by 200.
static bool has_levels(uint32_t left, uint32_t right) {
    const scene_inspected_pass *passes = passes_drawn(2);
    return passes && has_level(&passes[0], 160.0f / 3, 100.0f / 3, left) &&
           has_level(&passes[1], 160.0f / 6, 100.0f / 6, right);
}

// Draws the land into target with its measure scaled, as a zoom scales it, but with each place where it was: a square
// covers pixels in the left view, and twice as many in the right one.
static bool draw_zoomed(float pixels, uint8_t target[target_width * target_height * 4]) {
    scene_api->set_detail(pixels / 3); // the left camera's own
    return read_whole_target(target);
}

static uint32_t count_other_pixels(const uint8_t *target, const uint8_t *expected) {
    uint32_t count = 0;
    for (int32_t i = 0; i < target_width * target_height; i++)
        count += !probe_near(&target[i * 4], &expected[i * 4], 1);
    return count;
}

static void check_zoom(void) {
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){}, 3);
    cog_camera camera = get_camera();
    camera.viewport = (cog_rect){0, 0, 0.5f, 1};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    camera.viewport.x = 0.5f, camera.order = 1, camera.height /= 2;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){transform_of(scene_world, scene_camera), &camera}, 2);
    cog_gfx_shader shader;
    const cog_material material = create_material(height_wgsl, &shader);
    cog_entity shown[4];
    show_wide_land(give_low_height, (const uint32_t[4]){}, material, shown);
    CHECK(settle_shader(shader) && step_until_land_drawn(shown));

    // On the left a square of 2 metres, on the right one of 1, begins to slide where it covers 6 / 0.85 pixels, and has
    // doubled at 6.
    static uint8_t still[target_width * target_height * 4], beginning[sizeof still], ending[sizeof still],
        doubled[sizeof still];
    CHECK(draw_zoomed(3.6f, still) && has_levels(1, 0));
    CHECK(draw_zoomed(3 / 0.8505f, beginning) && has_levels(1, 0));
    CHECK(draw_zoomed(3 / 0.9995f, ending) && has_levels(1, 0));
    CHECK(draw_zoomed(2.9f, doubled) && has_levels(2, 1));
    CHECK_EQ_UINT(0, count_other_pixels(beginning, still));
    CHECK(count_other_pixels(ending, beginning) > target_width * target_height / 4);
    CHECK_EQ_UINT(0, count_other_pixels(doubled, ending));
}

BODY(check_zoom)

TEST_CHILD(draws_zoomed) {
    compose_drawn();
    run_offscreen(body_check_zoom);
}

TEST(from_an_orthographic_camera_all_land_is_of_one_level_and_slides_to_the_next_as_it_zooms) {
    struct test_child child;
    SPAWN(draws_zoomed, &child);
    check_child(&child);
}

// ---- changed while the game runs

// A crater across the corner that four terrains share, one of whose patches it fills, and a hill across an edge.
static float dig_crater(int32_t x, int32_t z, float height) {
    const float depth = 14 - 0.05f * (float)(x * x + z * z);
    const bool is_on_hill = x >= 60 && x <= 80 && z >= -6 && z <= 9;
    return height - (depth > 0 ? depth : 0) + (is_on_hill ? 6 : 0);
}

static const cog_terrain_area crater = {-20, -20, 41, 41}, hill = {60, -6, 21, 16};

// From close by, and from so far that each mip is read.
static const float change_scales[] = {16, 1, 0.2f, 0.125f};
constexpr uint32_t change_view_count = sizeof change_scales / sizeof *change_scales;

typedef struct change_views {
    uint8_t pictures[change_view_count][target_width * target_height * 4];
} change_views;

static bool take_change_views(change_views *views) {
    for (uint32_t i = 0; i < change_view_count; i++) {
        look_down_at((cog_vec3){0, 100, 0}, change_scales[i]);
        if (!read_whole_target(views->pictures[i])) return false;
    }
    return true;
}

static bool has_same_views(const change_views *views, const change_views *expected, uint8_t tolerance) {
    bool is_same = true;
    for (uint32_t i = 0; i < change_view_count; i++)
        is_same &= has_same_pixels(views->pictures[i], expected->pictures[i], tolerance);
    return is_same;
}

// The heights of the terrain that entity of world shows.
static const uint16_t *get_heights(cog_world world, cog_entity entity) {
    return terrain_read(*(const cog_terrain *)ecs_api->entity_read(world, entity, terrain_api->component()),
                        nullptr)->heights;
}

static void check_crater(void) {
    make_scene_clearing_to(blue);
    cog_gfx_shader shader;
    const cog_material material = create_material(normal_wgsl, &shader);
    cog_entity shown[4];
    static change_views before, changed, expected;
    CHECK(show_hills(material, shader, false, shown));
    CHECK(take_change_views(&before));
    change_area(scene_world, crater, dig_crater);
    change_area(scene_world, hill, dig_crater);
    // The first frame after them has all of it.
    CHECK(take_change_views(&changed));
    CHECK(memcmp(before.pictures[0], changed.pictures[0], sizeof *before.pictures) != 0);

    // One terrain made with those heights.
    for (uint32_t i = 0; i < 4; i++) destroy_entity(scene_world, shown[i]);
    constexpr uint32_t squares = 2 * wide_squares;
    hills_x = hills_z = 0;
    const cog_vec3 corner = {-(float)wide_squares, 0, -(float)wide_squares};
    cog_terrain_desc desc = {.squares = squares, .grid_step = 1, .lowest = 0, .highest = 64};
    const cog_world world = ecs_api->world_create(); // drawn by no scene
    const cog_entity dug = show_terrain(world, (cog_entity){}, corner, create_terrain(desc, give_hills));
    change_area(world, crater, dig_crater);
    change_area(world, hill, dig_crater);
    desc.heights = get_heights(world, dug);
    const cog_entity whole = show_at(corner, terrain_api->create(core_api->new_resource_id(), &desc));
    put(scene_world, whole, scene_api->material_component(), &material);
    CHECK(step_until_drawn(whole));
    CHECK(take_change_views(&expected));
    // Across the hill's side the normal turns half way over between two texels, so the 256ths that a sampler mixes them
    // by show: a few pixels there are 3 apart in a browser.
    CHECK(has_same_views(&changed, &expected, 4));
}

BODY(check_crater)

TEST_CHILD(draws_a_crater) {
    compose_drawn();
    run_offscreen(body_check_crater);
}

TEST(a_crater_across_the_corner_of_four_terrains_is_that_in_one_near_and_far_in_the_same_frame) {
    struct test_child child;
    SPAWN(draws_a_crater, &child);
    check_child(&child);
}

// Changes of land of give_holed_slope, each to the very edge of its area, counted from the corner of the left one of two:
// closes the wide hole but for a strip, opens two, one over the edge at 128, and lowers land beside single ones, over
// the edge and up to the last point before it.
static const struct {
    cog_terrain_area area;
    float height;
} hole_changes[] = {
    {{58, 58, 16, 14}, 5}, {{120, 40, 14, 10}, COG_TERRAIN_HOLE}, {{20, 90, 17, 8}, COG_TERRAIN_HOLE},
    {{80, 100, 21, 15}, 2}, {{124, 80, 9, 9}, 3},   {{122, 14, 6, 9}, 4},
};

static uint32_t hole_change;

static float change_hole(int32_t, int32_t, float) {
    return hole_changes[hole_change].height;
}

// Shows two terrains with holes side by side, of heights of their own, and steps until both are drawn.
static bool show_two(const uint16_t *left, const uint16_t *right, cog_material material, cog_entity shown[2]) {
    for (uint32_t i = 0; i < 2; i++) {
        const cog_terrain_desc desc = {.squares = 128, .grid_step = 1, .lowest = 0, .highest = 65.535f,
                                       .heights = i ? right : left, .holes = true};
        shown[i] = show_at((cog_vec3){128 * (float)i - 128, 0, -64},
                           terrain_api->create(core_api->new_resource_id(), &desc));
        put(scene_world, shown[i], scene_api->material_component(), &material);
    }
    look_down_at((cog_vec3){0, 100, 0}, 1);
    return step_until_drawn(shown[0]) && step_until_drawn(shown[1]);
}

static void check_changed_holes(void) {
    make_scene_clearing_to(blue);
    cog_gfx_shader shaders[2];
    const cog_material materials[2] = {create_material(height_wgsl, &shaders[0]),
                                       create_material(normal_wgsl, &shaders[1])};
    static uint16_t heights[129 * 129];
    for (uint32_t i = 0; i < 129 * 129; i++) heights[i] = give_holed_slope(i % 129, i / 129);
    cog_entity changed[2], made[2];
    CHECK(show_two(heights, heights, materials[0], changed));
    CHECK(settle_shader(shaders[0]) && settle_shader(shaders[1]));
    for (hole_change = 0; hole_change < sizeof hole_changes / sizeof *hole_changes; hole_change++) {
        cog_terrain_area area = hole_changes[hole_change].area;
        area.x -= 128, area.z -= 64;
        change_area(scene_world, area, change_hole);
    }
    static change_views views[2], expected[2];
    for (uint32_t i = 0; i < 2; i++) {
        for (uint32_t at = 0; at < 2; at++)
            put(scene_world, changed[at], scene_api->material_component(), &materials[i]);
        CHECK(platform_api->test_step() && settle_variants() && take_change_views(&views[i]));
    }
    const uint16_t *const left = get_heights(scene_world, changed[0]), *const right = get_heights(scene_world, changed[1]);
    for (uint32_t at = 0; at < 2; at++) destroy_entity(scene_world, changed[at]);
    CHECK(show_two(left, right, materials[0], made));
    for (uint32_t i = 0; i < 2; i++) {
        for (uint32_t at = 0; at < 2; at++)
            put(scene_world, made[at], scene_api->material_component(), &materials[i]);
        CHECK(platform_api->test_step() && settle_variants() && take_change_views(&expected[i]));
        CHECK(has_same_views(&views[i], &expected[i], 0));
    }
}

BODY(check_changed_holes)

TEST_CHILD(draws_changed_holes) {
    compose_drawn();
    run_offscreen(body_check_changed_holes);
}

TEST(land_whose_holes_and_heights_changed_is_drawn_as_land_made_so) {
    struct test_child child;
    SPAWN(draws_changed_holes, &child);
    check_child(&child);
}

// ---- once it is whole, gfx uploading one thing of what waits a step

static uint16_t land_height;

static uint16_t give_land_height(uint32_t, uint32_t) {
    return land_height;
}

// Its heights' file, all of them land_height.
static cog_bytes get_land_file(const char *path) {
    static const char text[] = "{\"grid_step\": 1, \"lowest\": 0, \"highest\": 60, \"heights\": \"flat.r16\"}";
    static uint16_t heights[513 * 513];
    if (strcmp(path, "flat.terrain.json") == 0) return (cog_bytes){text, strlen(text)};
    if (strcmp(path, "flat.r16") != 0) return (cog_bytes){};
    for (uint32_t i = 0; i < 513 * 513; i++) heights[i] = land_height;
    return (cog_bytes){heights, sizeof heights};
}

// Reads the target frame by frame, all of which the land covers, while it is of one colour, before, and gives how many
// that were: UINT32_MAX where one is of neither before nor after alone.
static uint32_t count_frames_until(const uint8_t before[4], const uint8_t after[4]) {
    static uint8_t target[target_width * target_height * 4];
    for (uint32_t count = 0;; count++) {
        if (!read_whole_target(target)) return UINT32_MAX;
        const uint8_t *expected = probe_near(target, before, 0) ? before : after;
        for (int32_t i = 0; i < target_width * target_height; i++)
            if (!probe_near(&target[i * 4], expected, 1)) return UINT32_MAX;
        if (expected == after) return count;
    }
}

static void check_whole(void) {
    mount_file_bytes(get_land_file);
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){256, 0, 256}, 2);
    land_height = UINT16_MAX;
    const cog_entity land = show_at((cog_vec3){}, terrain_api->get("flat.terrain.json"));
    cog_gfx_shader shader;
    const cog_material material = create_material(height_wgsl, &shader);
    put(scene_world, land, scene_api->material_component(), &material);

    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)}, high[] = {SCREEN_BYTES(240, 240, 0)},
                  low[] = {SCREEN_BYTES(120, 120, 0)};
    uint32_t count = count_frames_until(clear, high);
    CHECK(count > 0 && count != UINT32_MAX);

    // Loaded again, it is drawn as it was until the new one is whole.
    land_height = UINT16_MAX / 2;
    core_api->resource_reload("flat.terrain.json");
    count = count_frames_until(high, low);
    CHECK(count > 0 && count != UINT32_MAX);

    // The device is lost as the next one's upload is under way. The game's own shader goes with it, and is the game's
    // to make again.
    land_height = UINT16_MAX;
    core_api->resource_reload("flat.terrain.json");
    while (core_api->get_resource_state("flat.terrain.json") == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    gfx_api->shader_create((cog_resource){shader.id}, height_wgsl, nullptr, 0);
    count = count_frames_until(clear, high);
    CHECK(count > 0 && count != UINT32_MAX);
}

BODY(check_whole)

TEST_CHILD(draws_whole) {
    test_register_builtins();
    cog_api_register(COG_PLATFORM_API, construct_ticking_platform, nullptr);
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_whole);
}

TEST(a_terrain_is_drawn_once_it_is_whole_as_it_was_while_it_loads_again_and_after_a_device_loss) {
    struct test_child child;
    SPAWN(draws_whole, &child);
    check_child(&child);
}

static float land_metres;

static float give_land_metres(int32_t, int32_t, float) {
    return land_metres;
}

static void check_changed_early(void) {
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){256, 0, 256}, 2);
    land_height = 0;
    const cog_terrain land = create_terrain(
        (cog_terrain_desc){.squares = 512, .grid_step = 1, .lowest = 0, .highest = 60}, give_land_height);
    cog_gfx_shader shader;
    const cog_material material = create_material(height_wgsl, &shader);
    put(scene_world, show_at((cog_vec3){}, land), scene_api->material_component(), &material);

    // Changed as the GPU's copy is being made, it is never drawn as it was.
    const uint8_t clear[] = {SCREEN_BYTES(0, 0, 255)}, high[] = {SCREEN_BYTES(240, 240, 0)},
                  low[] = {SCREEN_BYTES(120, 120, 0)};
    const cog_terrain_area all = {0, 0, 513, 513};
    const terrain_resource *terrain = terrain_read(land, nullptr);
    while (!terrain->gpu_copy) CHECK(platform_api->test_step());
    CHECK(!terrain_has_gpu_copy(terrain));
    land_metres = 30;
    change_area(scene_world, all, give_land_metres);
    CHECK(count_frames_until(clear, low) != UINT32_MAX);
    land_metres = 60;
    change_area(scene_world, all, give_land_metres);
    CHECK_EQ_UINT(0, count_frames_until(low, high));

    // What it was changed to is there after a device loss, what it was as the device went too.
    land_metres = 30;
    change_area(scene_world, (cog_terrain_area){0, 0, 513, 256}, give_land_metres);
    platform_api->test_lose_device();
    change_area(scene_world, (cog_terrain_area){0, 256, 513, 257}, give_land_metres);
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    gfx_api->shader_create((cog_resource){shader.id}, height_wgsl, nullptr, 0);
    CHECK(count_frames_until(clear, low) != UINT32_MAX);
}

BODY(check_changed_early)

TEST_CHILD(draws_changed_early) {
    test_register_builtins();
    cog_api_register(COG_PLATFORM_API, construct_ticking_platform, nullptr);
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_changed_early);
}

TEST(a_change_is_drawn_whole_though_the_gpu_is_still_being_given_the_land_or_loses_it) {
    struct test_child child;
    SPAWN(draws_changed_early, &child);
    check_child(&child);
}

// Makes a terrain, has it drawn, and destroys it with its entity.
static void draw_and_destroy_one(void) {
    const cog_terrain terrain = create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 60}, give_land_height);
    const cog_entity entity = show_at((cog_vec3){}, terrain);
    CHECK(step_until_drawn(entity));
    destroy_entity(scene_world, entity);
    terrain_api->destroy(terrain);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
}

static void check_nothing_left(void) {
    test_allocations_wait_for_workers();
    make_scene_clearing_to(blue);
    look_down_at((cog_vec3){}, 1);
    // After one, what is kept for the next is there.
    draw_and_destroy_one();
    const int64_t blocks = test_allocations_count_live();
    for (int i = 0; i < 4; i++) draw_and_destroy_one();
    // A browser lets go of a frame's work some frames later.
    while (test_allocations_count_live() > blocks) CHECK(platform_api->test_step());
}

BODY(check_nothing_left)

TEST_CHILD(leaves_nothing) {
    test_compose_counting_core();
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_nothing_left);
}

TEST(a_terrain_made_and_destroyed_leaves_nothing) {
    struct test_child child;
    SPAWN(leaves_nothing, &child);
    check_child(&child);
}

// ---- what its entity is given

static bool has_box(cog_entity entity, cog_box box) {
    const cog_local_bounds *bounds =
        ecs_api->entity_read(scene_world, entity, scene_api->local_bounds_component());
    return bounds && memcmp(&bounds->box, &box, sizeof box) == 0;
}

TEST_CHILD(gives_components) {
    compose();
    make_scene_clearing_to((cog_color){});
    const cog_material land = scene_api->material_get("cog:materials/terrain"),
                       own = scene_api->material_get("cog:materials/default");
    const cog_component material = scene_api->material_component(), shown = terrain_api->component();
    cog_terrain_desc desc = {.squares = 32, .grid_step = 0.5f, .lowest = -3, .highest = 60};
    const cog_terrain terrain = create_terrain(desc, give_land_height);
    const cog_entity bare = show_at((cog_vec3){}, terrain), painted = show_at((cog_vec3){}, terrain);
    put(scene_world, painted, material, &own);
    scene_api->update(scene);
    const cog_box box = {{0, -3, 0}, {16, 60, 16}};
    CHECK(has_box(bare, box) && has_box(painted, box));
    CHECK_EQ_UINT(land.id, material_of(scene_world, bare).id);
    CHECK(is_material_derived(scene_world, bare));
    CHECK_EQ_UINT(own.id, material_of(scene_world, painted).id);
    CHECK(!is_material_derived(scene_world, painted));

    // Another terrain in its place, and a material of the game's in terrain's.
    desc.highest = 8;
    const cog_terrain lower = create_terrain(desc, give_land_height);
    put(scene_world, bare, shown, &lower);
    put(scene_world, bare, material, &own);
    scene_api->update(scene);
    CHECK(has_box(bare, (cog_box){{0, -3, 0}, {16, 8, 16}}));
    CHECK(!is_material_derived(scene_world, bare));

    // Without the game's, terrain's again, and with the cog_terrain goes all that terrain gave.
    put(scene_world, bare, material, nullptr);
    scene_api->update(scene);
    CHECK_EQ_UINT(land.id, material_of(scene_world, bare).id);
    CHECK(is_material_derived(scene_world, bare));
    put(scene_world, bare, shown, nullptr);
    put(scene_world, painted, shown, nullptr);
    scene_api->update(scene);
    CHECK_EQ_UINT(0, material_of(scene_world, bare).id);
    CHECK_EQ_UINT(own.id, material_of(scene_world, painted).id);
    CHECK(!ecs_api->entity_read(scene_world, bare, scene_api->local_bounds_component()));
    CHECK_EQ_STR("", logged);
}

TEST(who_shows_a_terrain_is_given_its_box_and_a_material_where_it_has_none_until_it_shows_none) {
    CHECK_CHILD_PASSED(gives_components);
}
