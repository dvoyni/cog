// Cards turned to the camera (api.md, Resources; architecture.md, Scene, Levels of detail), in a child stepping an
// offscreen cog_test_run: the picture of cards that turn, through lit, unlit and a game's own shader, against that of
// the same cards without the feature, turned by hand, from several sides, from above, by an orthographic camera and in
// a light's view.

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
    "//#if TURNS\n"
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

// A material of shader with feature, or without it for NULL, and a normal texture that tilts where there is one.
static cog_material make_material(cog_gfx_shader shader, const char *feature, cog_gfx_texture normals) {
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader,
                             .features = &feature,
                             .feature_count = feature ? 1 : 0,
                             .textures = &(cog_material_texture){"normal_texture", normals},
                             .texture_count = normals.id ? 1 : 0});
}

enum { LIT, UNLIT, OWN, SHADERS };

static cog_gfx_shader shaders[SHADERS];

// Each material without the feature, then with it.
static cog_material materials[SHADERS][2];

// The cards, in a row along X: how each stands, and where its front then points, yaw from +Z, before it turns.
static struct card {
    cog_transform transform;
    float front;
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
    cards[i] = (struct card){transform, front, false, shader, entity};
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

// What turns the cards to the camera: the feature, the test, by their transforms, or nothing.
typedef enum card_turner { TURNED_BY_FEATURE, TURNED_BY_HAND, NOT_TURNED } card_turner;

// Reads into target the picture of the cards that turner turned to the camera, which stands at camera.
static bool read_cards(card_turner turner, const cog_transform *camera, bool is_orthographic, uint8_t *target) {
    const cog_vec3 back = cog_quat_rotate(camera->rotation, (cog_vec3){0, 0, 1});
    for (size_t i = 0; i < sizeof cards / sizeof *cards; i++) {
        const struct card *card = &cards[i];
        cog_transform transform = card->transform;
        const cog_vec3 to_camera = is_orthographic ? back : cog_vec3_sub(camera->position, transform.position);
        if (turner == TURNED_BY_HAND && !card->stays)
            transform.rotation =
                cog_quat_mul(make_yaw(atan2f(to_camera.x, to_camera.z) - card->front), transform.rotation);
        put(scene_world, card->entity, scene_api->transform_component(), &transform);
        put(scene_world, card->entity, scene_api->material_component(),
            &materials[card->shader][turner == TURNED_BY_FEATURE]);
    }
    for (int i = 0; i < SHADERS; i++)
        if (!settle_shader(shaders[i])) return false;
    return read_whole_target(target);
}

static void check_cards(void) {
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
        materials[i][0] = make_material(shaders[i], nullptr, texture);
        materials[i][1] = make_material(shaders[i], i == OWN ? "TURNS" : "FACE_CAMERA", texture);
    }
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

    // Each looks at the middle of the row, but for the second, which looks past it.
    static const struct {
        float yaw, height, turned_aside;
        bool is_orthographic, is_light_view;
    } views[] = {
        {0.4f, 1, 0, false, false},
        {2.7f, 8, 0.1f, false, false},
        {-1.2f, -2, 0, false, false},
        {-0.8f, 6, 0, true, false},
        {-1.2f, 2, 0, false, true},
        {-0.8f, 6, 0, true, true},
    };
    static uint8_t turned[target_width * target_height * 4], by_hand[sizeof turned], unturned[sizeof turned];
    for (size_t i = 0; i < sizeof views / sizeof *views; i++) {
        const float distance = 20;
        const cog_transform camera = {
            {distance * sinf(views[i].yaw), views[i].height, distance * cosf(views[i].yaw)},
            cog_quat_from_euler(-atanf(views[i].height / distance), views[i].yaw + views[i].turned_aside, 0), one};
        put(scene_world, scene_camera, scene_api->transform_component(), &camera);
        put(scene_world, scene_camera, scene_api->camera_component(),
            &(cog_camera){.projection = views[i].is_orthographic ? COG_CAMERA_ORTHOGRAPHIC : COG_CAMERA_PERSPECTIVE,
                          .fov_y = 0.22f,
                          .height = 4.4f});
        draws_light_view = views[i].is_light_view;
        CHECK(read_cards(TURNED_BY_FEATURE, &camera, views[i].is_orthographic, turned));
        CHECK(read_cards(TURNED_BY_HAND, &camera, views[i].is_orthographic, by_hand));
        CHECK(read_cards(NOT_TURNED, &camera, views[i].is_orthographic, unturned));
        // But for a few at the edges, which either way of turning may round over.
        CHECK(count_other_pixels(turned, by_hand, 2) < 40);
        CHECK(count_other_pixels(turned, unturned, 2) > 2000);
    }
}

BODY(check_cards)

TEST_CHILD(turns_cards) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_cards, nullptr);
    run_offscreen(body_check_cards);
}

TEST(a_card_turns_about_the_upright_axis_to_the_camera_from_every_side_and_in_a_lights_view_as_one_turned_by_hand) {
    struct test_child child;
    SPAWN(turns_cards, &child);
    check_child(&child);
}
