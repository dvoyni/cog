// Cards turned to the camera (api.md, Resources; architecture.md, Scene, Levels of detail), in a child stepping an
// offscreen cog_test_run: the picture of cards that turn, through lit, unlit and a game's own shader, against that of
// the same cards without the feature, turned by hand, from several sides, from above, by an orthographic camera and in
// a light's view; and, turned fully, from straight above and below and by a camera that is rolled too, where one covers
// as much of the picture as from any side, whole and as it fades between two levels.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

#include <math.h>

constexpr float pi = 3.14159265358979323846f;

static const char own_wgsl[] =
    "#include cog:wgsl/face_camera\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) color: vec4f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(1) normal: vec3f,\n"
    "                    @location(4) color: vec4f) -> Out {\n"
    "    var world = cog_world(i);\n"
    "//#if TURNS_FULLY\n"
    "    world = cog_face_camera_fully(world, normal);\n"
    "//#elif TURNS\n"
    "    world = cog_face_camera(world, normal);\n"
    "//#endif\n"
    "    return Out(scene.projection * scene.view * world * vec4f(p, 1.0), color);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f { return in.color; }\n";

static cog_quat make_yaw(float yaw) {
    return cog_quat_from_euler(0, yaw, 0);
}

// A card 1.2 wide and 1.6 high with a colour of its own at each corner, its front yaw from +Z, its vertices' normals as
// given.
static cog_mesh make_card(float yaw, cog_vec3 normal) {
    static const float corner_x[4] = {-0.6f, 0.6f, 0.6f, -0.6f}, corner_y[4] = {-0.8f, -0.8f, 0.8f, 0.8f};
    static const uint8_t colors[4][4] = {
        {255, 60, 60, 255}, {60, 255, 60, 255}, {60, 60, 255, 255}, {255, 255, 255, 255}};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    struct {
        cog_vec3 position, normal;
        float uv[2], tangent[4];
        uint8_t color[4];
    } vertices[4];
    const cog_vec3 tangent = cog_quat_rotate(make_yaw(yaw), (cog_vec3){1, 0, 0});
    for (int i = 0; i < 4; i++) {
        vertices[i] = (typeof(vertices[0])){
            .position = cog_quat_rotate(make_yaw(yaw), (cog_vec3){corner_x[i], corner_y[i], 0}),
            .normal = normal,
            .tangent = {tangent.x, tangent.y, tangent.z, 1},
        };
        memcpy(vertices[i].color, colors[i], 4);
    }
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                                     COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X4,
                                                     COG_GFX_VERTEX_UNORM8X4}},
                                  COG_BYTES(vertices), COG_BYTES(indices));
}

static cog_mesh make_card_without_normals(void) {
    static const float positions[4][3] = {{-0.6f, -0.8f, 0}, {0.6f, -0.8f, 0}, {0.6f, 0.8f, 0}, {-0.6f, 0.8f, 0}};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    return scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(positions), COG_BYTES(indices));
}

// A material of shader with count features, and a normal texture that tilts where there is one.
static cog_material make_material(cog_gfx_shader shader, const char *const *features, uint32_t count,
                                  cog_gfx_texture normals) {
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader,
                             .features = features,
                             .feature_count = count,
                             .textures = &(cog_material_texture){"normal_texture", normals},
                             .texture_count = normals.id ? 1 : 0});
}

enum { LIT, UNLIT, OWN, SHADERS };

static cog_gfx_shader shaders[SHADERS];

// How the cards turn to the camera: not at all, as FACE_CAMERA has them or as FACE_CAMERA_FULLY does.
typedef enum card_turn { NOT_TURNED, TURNED, TURNED_FULLY } card_turn;

// Each material with neither feature, with FACE_CAMERA, and with both, which turn a card as the second alone does.
static cog_material materials[SHADERS][3];

// The cards, in a row along X: how each stands, where its front then points, yaw from +Z, before it turns, and what
// would turn it, as it is scaled, from no rotation to face +Z with its top up.
static struct card {
    cog_transform transform;
    float front;
    cog_quat to_face;
    bool stays;
    int shader;
    cog_entity entity;
} cards[8];

static void add_card(int i, int shader, cog_mesh mesh, cog_quat rotation, cog_vec3 scale, float front) {
    const cog_transform transform = {{1.7f * (float)i - 5.95f, 0.1f * (float)i, 0}, rotation, scale};
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    const cog_entity entity =
        make_entity(components, (const void *const[]){&transform, &mesh, &materials[shader][1]}, 3);
    cards[i] = (struct card){transform, front, cog_quat_identity(), false, shader, entity};
}

static cog_mat4 light_view;
static bool draws_light_view;

// The forward pipeline's picture, or a light's view of the camera's cards.
static void render_cards(void *, cog_gfx_texture target) {
    if (!draws_light_view) {
        render_scene(nullptr, target);
        return;
    }
    scene_api->update(scene);
    scene_api->draw(scene, &(cog_scene_pass){
                               .name = "color",
                               .view = light_view,
                               .projection = cog_mat4_ortho(-7.04f, 7.04f, -2.2f, 2.2f, 1, 40),
                               .targets.color[0] = {.texture = target},
                               .detail = scene_api->camera_get_detail(scene, scene_camera,
                                                                      (cog_size){target_width, target_height}),
                           });
    probe_read(target);
}

// The rotation of what faces to_camera, its top as near to camera's as it goes.
static cog_quat make_full_turn(const cog_transform *camera, cog_vec3 to_camera) {
    const cog_quat turn = camera->rotation;
    const cog_vec3 seen = cog_vec3_normalize(cog_quat_rotate((cog_quat){-turn.x, -turn.y, -turn.z, turn.w}, to_camera));
    return cog_quat_mul(turn, cog_quat_from_euler(-asinf(seen.y), atan2f(seen.x, seen.z), 0));
}

// Reads into target the picture of the cards turned by turn to the camera, which stands at camera, by their materials'
// features or by hand, by their transforms.
static bool read_cards(card_turn turn, bool by_hand, const cog_transform *camera, bool is_orthographic,
                       uint8_t *target) {
    const cog_vec3 back = cog_quat_rotate(camera->rotation, (cog_vec3){0, 0, 1});
    for (size_t i = 0; i < sizeof cards / sizeof *cards; i++) {
        const struct card *card = &cards[i];
        cog_transform transform = card->transform;
        const cog_vec3 to_camera = is_orthographic ? back : cog_vec3_sub(camera->position, transform.position);
        if (by_hand && turn == TURNED && !card->stays)
            transform.rotation =
                cog_quat_mul(make_yaw(atan2f(to_camera.x, to_camera.z) - card->front), transform.rotation);
        if (by_hand && turn == TURNED_FULLY && !card->stays)
            transform.rotation = cog_quat_mul(make_full_turn(camera, to_camera), card->to_face);
        put(scene_world, card->entity, scene_api->transform_component(), &transform);
        put(scene_world, card->entity, scene_api->material_component(),
            &materials[card->shader][by_hand ? NOT_TURNED : turn]);
    }
    for (int i = 0; i < SHADERS; i++)
        if (!settle_shader(shaders[i])) return false;
    return read_whole_target(target);
}

// Where a camera stands, looking at the middle of the row but for how far it is turned aside, and how far it is rolled.
typedef struct card_view {
    float yaw, pitch, distance, turned_aside, roll;
    bool is_orthographic, is_light_view;
} card_view;

static cog_transform place_camera(const card_view *seen) {
    const cog_vec3 back = cog_quat_rotate(cog_quat_from_euler(seen->pitch, seen->yaw, 0), (cog_vec3){0, 0, 1});
    const cog_transform camera = {cog_vec3_scale(back, seen->distance),
                                  cog_quat_from_euler(seen->pitch, seen->yaw + seen->turned_aside, seen->roll),
                                  {1, 1, 1}};
    put(scene_world, scene_camera, scene_api->transform_component(), &camera);
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = seen->is_orthographic ? COG_CAMERA_ORTHOGRAPHIC : COG_CAMERA_PERSPECTIVE,
                      .fov_y = 0.22f,
                      .height = 4.4f});
    draws_light_view = seen->is_light_view;
    return camera;
}

typedef uint8_t picture[target_width * target_height * 4];

// Checks that in each of count views the cards turned by turn's feature are drawn as those turned by hand, and in the
// first not as they stand.
static void check_turns(const card_view *views, size_t count, card_turn turn) {
    static picture turned, expected, unturned;
    for (size_t i = 0; i < count; i++) {
        const cog_transform camera = place_camera(&views[i]);
        CHECK(read_cards(turn, false, &camera, views[i].is_orthographic, turned));
        CHECK(read_cards(turn, true, &camera, views[i].is_orthographic, expected));
        // But for a few at the edges, which either way of turning may round over.
        CHECK(count_other_pixels(turned, expected, 2) < 40);
        if (i) continue;
        CHECK(read_cards(NOT_TURNED, false, &camera, views[i].is_orthographic, unturned));
        CHECK(count_other_pixels(turned, unturned, 2) > 2000);
    }
}

// The scene, its lights and the materials, with no card yet.
static void make_stage(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){0.1f, 0.1f, 0.1f});
    const cog_transform sun = {{0, 0, 0}, cog_quat_from_euler(-0.7f, 0.5f, 0), {1, 1, 1}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&sun, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2.5f}}, 2);
    light_view = cog_mat4_invert(cog_mat4_trs(cog_quat_rotate(sun.rotation, (cog_vec3){0, 0, 20}), sun.rotation,
                                              (cog_vec3){1, 1, 1}));

    static const uint8_t tilted[4] = {190, 100, 255, 255};
    const cog_gfx_texture normals = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = COG_BYTES(tilted)});
    shaders[LIT] = gfx_api->shader_get("cog:shaders/lit");
    shaders[UNLIT] = gfx_api->shader_get("cog:shaders/unlit");
    shaders[OWN] = gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0);
    for (int i = 0; i < SHADERS; i++) {
        const cog_gfx_texture texture = i == LIT ? normals : (cog_gfx_texture){};
        static const char *const cogs[] = {"FACE_CAMERA", "FACE_CAMERA_FULLY"};
        static const char *const owns[] = {"TURNS", "TURNS_FULLY"};
        const char *const *features = i == OWN ? owns : cogs;
        materials[i][NOT_TURNED] = make_material(shaders[i], nullptr, 0, texture);
        materials[i][TURNED] = make_material(shaders[i], features, 1, texture);
        materials[i][TURNED_FULLY] = make_material(shaders[i], features, 2, texture);
    }
}

static void run_cards(cog_test_fn body) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_cards, nullptr);
    run_offscreen(body);
}

static void check_cards(void) {
    make_stage();
    const cog_mesh card = make_card(0, (cog_vec3){0, 0, 1}), sideways = make_card(pi / 2, (cog_vec3){1, 0, 0}),
                   upright = make_card(0, (cog_vec3){0, 1, 0});
    const cog_quat still = cog_quat_identity();
    const cog_vec3 one = {1, 1, 1};
    add_card(0, LIT, card, still, one, 0);
    // Leaning back, which it keeps, and scaled unevenly.
    add_card(1, LIT, card, cog_quat_from_euler(-0.3f, 0.9f, 0), (cog_vec3){1.3f, 0.9f, 2}, 0.9f);
    add_card(2, LIT, card, still, (cog_vec3){-1, 1, 1}, 0);
    add_card(3, LIT, sideways, make_yaw(0.4f), one, 0.4f + pi / 2);
    add_card(4, UNLIT, card, make_yaw(2), (cog_vec3){1, 1, -1}, 2 + pi);
    add_card(5, OWN, card, make_yaw(-1), one, -1);
    add_card(6, LIT, upright, make_yaw(0.5f), one, 0);
    add_card(7, UNLIT, make_card_without_normals(), make_yaw(0.5f), one, 0);
    cards[6].stays = cards[7].stays = true;

    static const card_view views[] = {
        {0.4f, -0.05f, 20, 0, 0, false, false},
        {2.7f, -0.38f, 21.5f, 0.1f, 0, false, false},
        {-1.2f, 0.1f, 20, 0, 0, false, false},
        {-0.8f, -0.3f, 21, 0, 0, true, false},
        {-1.2f, -0.1f, 20, 0, 0, false, true},
        {-0.8f, -0.3f, 21, 0, 0, true, true},
    };
    check_turns(views, sizeof views / sizeof *views, TURNED);
}

BODY(check_cards)

TEST_CHILD(turns_cards) {
    run_cards(body_check_cards);
}

TEST(a_card_turns_about_the_upright_axis_to_the_camera_from_every_side_and_in_a_lights_view_as_one_turned_by_hand) {
    struct test_child child;
    SPAWN(turns_cards, &child);
    check_child(&child);
}

// ---- about all axes

static void check_fully_turned_cards(void) {
    make_stage();
    const cog_mesh card = make_card(0, (cog_vec3){0, 0, 1}), sideways = make_card(pi / 2, (cog_vec3){1, 0, 0}),
                   plane = scene_api->mesh_get("cog:meshes/plane");
    const cog_quat still = cog_quat_identity(), leaning = cog_quat_from_euler(-0.3f, 0.9f, 0.5f);
    const cog_vec3 one = {1, 1, 1};
    add_card(0, LIT, card, still, (cog_vec3){1, 1, 0}, 0); // flat, as a card may be
    add_card(1, LIT, card, leaning, (cog_vec3){1.3f, 0.9f, 2}, 0);
    add_card(2, LIT, card, leaning, (cog_vec3){-1, 1, 1}, 0);
    add_card(3, LIT, sideways, leaning, (cog_vec3){2, 0.8f, 1.2f}, 0);
    add_card(4, UNLIT, card, leaning, (cog_vec3){1, 1, -1}, 0);
    add_card(5, OWN, card, leaning, one, 0);
    add_card(6, LIT, plane, leaning, (cog_vec3){1.2f, 1, 1.5f}, 0);
    add_card(7, UNLIT, make_card_without_normals(), leaning, one, 0);
    cards[3].to_face = make_yaw(-pi / 2);
    cards[4].to_face = make_yaw(pi);
    cards[6].to_face = cog_quat_from_euler(pi / 2, 0, 0);
    cards[7].stays = true;

    static const card_view views[] = {
        {0.4f, -0.3f, 21, 0.1f, 0, false, false},
        {0, -pi / 2, 20, 0, 0, false, false},
        {0.3f, pi / 2, 20, 0, 0, false, false},
        {-0.5f, -0.9f, 20, 0, 0.3f, true, false},
        {0.4f, -1.1f, 20, 0, 0.8f, false, true},
        {-0.8f, -1, 21, 0, 2, true, true},
    };
    check_turns(views, sizeof views / sizeof *views, TURNED_FULLY);
}

BODY(check_fully_turned_cards)

TEST_CHILD(turns_cards_fully) {
    run_cards(body_check_fully_turned_cards);
}

TEST(a_card_turns_about_all_axes_to_the_camera_from_above_and_below_rolled_and_in_a_lights_view_as_one_turned_by_hand) {
    struct test_child child;
    SPAWN(turns_cards_fully, &child);
    check_child(&child);
}

// How many of target's pixels are not black.
static uint32_t count_drawn_pixels(const uint8_t *target) {
    uint32_t count = 0;
    for (int32_t i = 0; i < target_width * target_height * 4; i += 4)
        count += target[i] || target[i + 1] || target[i + 2];
    return count;
}

static void check_coverage(void) {
    make_stage();
    const cog_transform leaning = {{0, 0, 0}, cog_quat_from_euler(-0.3f, 0.9f, 0.5f), {1, 1, 1}};
    const cog_mesh card = make_card(0, (cog_vec3){0, 0, 1});
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    const cog_entity whole = make_entity(
        components, (const void *const[]){&leaning, &card, &materials[UNLIT][TURNED_FULLY]}, 3);
    static const card_view views[] = {
        {0, 0, 20, 0, 0, false, false},           // from the side
        {0, -pi / 2, 20, 0, 0, false, false},     // from above
        {0, pi / 2, 20, 0, 0, false, false},      // from below
        {0.7f, -0.4f, 20, 0, 1.2f, false, false}, // rolled
        {0, -pi / 2, 20, 0, 0.6f, false, false},
        {0.7f, -pi / 2, 20, 0, 0, true, false},
    };
    constexpr size_t view_count = sizeof views / sizeof *views;
    static picture seen[view_count], fading;
    for (size_t i = 0; i < view_count; i++) {
        place_camera(&views[i]);
        CHECK(settle_shader(shaders[UNLIT]) && read_whole_target(seen[i]));
        // 1.2 by 1.6 metres of 4.4 in 200 pixels, but for what the edges round.
        CHECK_EQ_FLOAT(1.2f * 1.6f * 2066, count_drawn_pixels(seen[i]), 80);
    }
    // With the camera straight above and its own top pointing there, seen by the sun.
    place_camera(&(card_view){0, -pi / 2, 20, 0, 0, false, true});
    transform_of(scene_world, scene_camera)->rotation = cog_quat_identity();
    CHECK(read_whole_target(fading));
    // It lies level, and the sun looks down on it at 0.7.
    CHECK_EQ_FLOAT(1.2f * 1.6f * sinf(0.7f) * 2066, count_drawn_pixels(fading), 80);
    destroy_entity(scene_world, whole);

    // Half way into a darker level of the same shape, each pixel is one of the two's and none is left out.
    const cog_material dark = make_material(shaders[UNLIT], (const char *const[]){"FACE_CAMERA_FULLY"}, 1,
                                            (cog_gfx_texture){});
    scene_api->material_set_var(dark, "base_color", (float[4]){0.2f, 0.2f, 0.2f, 1}, 4);
    const float size = 2 * 20 * tanf(0.11f); // the picture's height in metres at the card, whose diagonal is 2
    const cog_mesh_lods meshes = scene_api->mesh_lods_create(
        core_api->new_resource_id(), (cog_mesh_lod[]){{card}, {card, 2 * target_height / size / 0.9f}}, 2);
    const cog_material_lods levels = scene_api->material_lods_create(
        core_api->new_resource_id(), (cog_material[]){materials[UNLIT][TURNED_FULLY], dark}, 2);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                        scene_api->material_lods_component()},
                (const void *const[]){&leaning, &meshes, &levels}, 3);
    for (size_t i = 0; i < view_count; i++) {
        place_camera(&views[i]);
        CHECK(settle_shader(shaders[UNLIT]) && read_whole_target(fading));
        const uint32_t drawn = count_drawn_pixels(seen[i]), darker = count_other_pixels(fading, seen[i], 2);
        CHECK_EQ_UINT(drawn, count_drawn_pixels(fading));
        CHECK(darker > drawn / 10 && darker < drawn * 9 / 10);
    }
}

BODY(check_coverage)

TEST_CHILD(covers_as_much) {
    run_cards(body_check_coverage);
}

TEST(a_fully_turned_card_covers_as_much_of_the_picture_from_above_below_the_side_and_rolled_and_while_it_fades) {
    struct test_child child;
    SPAWN(covers_as_much, &child);
    check_child(&child);
}
