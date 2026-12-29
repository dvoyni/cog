// cog:shaders/lit (api.md, scene and Resources; architecture.md, Scene, Materials and Lights): its variants for the
// attributes it reads and the textures a material sets, in this process; then, each in a child stepping an offscreen
// cog_test_run, the pixels of lit squares against a CPU evaluation of the same model, glTF's metallic-roughness BRDF
// and KHR_lights_punctual's falloff and cone: under a directional light for metallic 0 and 1 and roughness 0.2 and 1,
// mirrored, a point light inside and beyond its range, a spot light inside, between and outside its cones, the ambient
// light and emission, what metals reflect of it, every type of light adding up and a light's layers leaving entities
// outside them unlit by it, the textures, meshes without UV, tangents or normals, emission, occlusion and a normal's
// tilt by their textures and strengths, a texture not set left unsampled and one set on a material already drawn,
// textures whose image is missing, the default material, a custom shader including cog:wgsl/lighting and
// cog:wgsl/material, and the same picture from one that skips no light out of range.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

// ---- variants, with no device

TEST(lit_adapts_to_what_a_mesh_has_and_a_material_sets_and_leaves_out_what_it_does_not_read_or_cannot_sample) {
    cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    const uint32_t normal_map = scene_shader_feature_get(lit, "normal_texture"),
                   occlusion = scene_shader_feature_get(lit, "occlusion_texture");
    CHECK_EQ_UINT(lit.id, scene_shader_variant(lit, &(cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, 0, 0).id);
    const cog_mesh_layout all = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2,
                                  COG_GFX_VERTEX_FLOAT32X4}};
    cog_mesh_layout no_tangent = all, no_uv = all, more = all;
    no_tangent.formats[3] = no_uv.formats[2] = no_uv.formats[3] = COG_GFX_VERTEX_NONE;
    // With no texture the UV and the tangents make no difference.
    cog_gfx_shader plain = scene_shader_variant(lit, &all, 0, 0);
    CHECK(plain.id && plain.id != lit.id);
    CHECK_EQ_UINT(plain.id, scene_shader_variant(lit, &no_uv, 0, 0).id);
    // Each set of textures makes a variant of its own; one the mesh cannot be sampled by is left out.
    cog_gfx_shader occluded = scene_shader_variant(lit, &all, occlusion, 0),
                   bumped = scene_shader_variant(lit, &all, occlusion | normal_map, 0);
    CHECK(occluded.id != plain.id && bumped.id != plain.id && bumped.id != occluded.id);
    CHECK_EQ_UINT(occluded.id, scene_shader_variant(lit, &no_tangent, occlusion | normal_map, 0).id);
    CHECK_EQ_UINT(plain.id, scene_shader_variant(lit, &no_uv, occlusion | normal_map, 0).id);
    // Other locations are not read, nor weights without joints; the two together, in any of their formats, are.
    more.formats[9] = COG_GFX_VERTEX_FLOAT32;
    more.formats[6] = COG_GFX_VERTEX_UNORM8X4;
    CHECK_EQ_UINT(bumped.id, scene_shader_variant(lit, &more, occlusion | normal_map, 0).id);
    more.formats[5] = COG_GFX_VERTEX_UINT16X4;
    cog_gfx_shader bent = scene_shader_variant(lit, &more, occlusion | normal_map, 0);
    CHECK(bent.id != bumped.id);
    more.formats[5] = COG_GFX_VERTEX_UINT8X4;
    more.formats[6] = COG_GFX_VERTEX_FLOAT32X4;
    CHECK_EQ_UINT(bent.id, scene_shader_variant(lit, &more, occlusion | normal_map, 0).id);
}

#include "offscreen.h"

// pi, which C's math.h does not define.
constexpr double pi = 3.14159265358979323846;

// ---- the model on the CPU, in doubles

typedef struct d3 {
    double x, y, z;
} d3;

static d3 add(d3 a, d3 b) {
    return (d3){a.x + b.x, a.y + b.y, a.z + b.z};
}
static d3 sub(d3 a, d3 b) {
    return (d3){a.x - b.x, a.y - b.y, a.z - b.z};
}
static d3 mul(d3 a, d3 b) {
    return (d3){a.x * b.x, a.y * b.y, a.z * b.z};
}
static d3 scaled(d3 a, double s) {
    return (d3){a.x * s, a.y * s, a.z * s};
}
static double dot(d3 a, d3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
static d3 unit(d3 a) {
    return scaled(a, 1 / sqrt(dot(a, a)));
}
static d3 of(cog_vec3 v) {
    return (d3){v.x, v.y, v.z};
}
static double clamp01(double v) {
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

// A surface point: world position, unit normal, and material.
typedef struct surface {
    d3 position, normal, base_color;
    double metallic, roughness;
} surface;

// A light as the shader reads it, in world space.
typedef struct light {
    cog_light_type type;
    d3 position, direction, color;
    double intensity, range, inner_cos, outer_cos;
    uint32_t layers;
} light;

// glTF 2.0's BRDF (Appendix B) times the cosine at the surface, for unit directions toward the viewer and the light.
static d3 brdf(surface s, d3 view, d3 to_light) {
    double n_dot_l = dot(s.normal, to_light);
    if (n_dot_l <= 0) return (d3){};
    double alpha = s.roughness * s.roughness, a2 = alpha * alpha;
    d3 h = unit(add(to_light, view));
    double n_dot_v = fmax(fabs(dot(s.normal, view)), 1e-4), n_dot_h = clamp01(dot(s.normal, h)),
           v_dot_h = clamp01(dot(view, h));
    d3 f0 = add(scaled((d3){0.04, 0.04, 0.04}, 1 - s.metallic), scaled(s.base_color, s.metallic));
    d3 fresnel = add(f0, scaled(sub((d3){1, 1, 1}, f0), pow(1 - v_dot_h, 5)));
    double f = n_dot_h * n_dot_h * (a2 - 1) + 1;
    double distribution = a2 / fmax(pi * f * f, 1e-9);
    double visibility = 1 / (n_dot_l + sqrt(a2 + (1 - a2) * n_dot_l * n_dot_l)) /
                        (n_dot_v + sqrt(a2 + (1 - a2) * n_dot_v * n_dot_v));
    d3 diffuse = scaled(mul(sub((d3){1, 1, 1}, fresnel), s.base_color), (1 - s.metallic) / pi);
    return scaled(add(diffuse, scaled(fresnel, distribution * visibility)), n_dot_l);
}

// The radiance l gives position, and the unit direction toward it in *to_light: KHR_lights_punctual's range falloff
// and spot cone.
static d3 radiance(const light *l, d3 position, d3 *to_light) {
    d3 color = scaled(l->color, l->intensity);
    if (l->type == COG_LIGHT_DIRECTIONAL) {
        *to_light = scaled(l->direction, -1);
        return color;
    }
    d3 toward = sub(l->position, position);
    double d2 = dot(toward, toward), ratio2 = d2 / (l->range * l->range);
    *to_light = scaled(toward, 1 / sqrt(d2));
    double falloff = clamp01(1 - ratio2 * ratio2) / d2;
    if (l->type == COG_LIGHT_SPOT) {
        double cone = clamp01((dot(l->direction, scaled(*to_light, -1)) - l->outer_cos) /
                              fmax(l->inner_cos - l->outer_cos, 0.001));
        falloff *= cone * cone;
    }
    return scaled(color, falloff);
}

// What s reflects toward view for an ambient light of 1: 1 all round where it is not metal; where it is, a horizon of
// 1, a sky above it and a ground below, the change from it slower the rougher s is.
static d3 reflect_surroundings(surface s, d3 view) {
    const d3 horizon = {1, 1, 1}, sky = {1.5, 1.6, 1.75}, ground = {0.2, 0.17, 0.14};
    double up = 2 * dot(s.normal, view) * s.normal.y - view.y;
    double t = clamp01(fabs(up) / (0.3 + 1.1 * s.roughness)), from_horizon = t * t * (3 - 2 * t);
    return add(horizon, scaled(sub(up > 0 ? sky : ground, horizon), from_horizon * s.metallic));
}

// What the orthographic camera looking down -Z sees of s, an entity of layers: ambient as s reflects it times its base
// colour, and the count lights sharing a layer with it.
static d3 shade(surface s, uint32_t layers, d3 ambient, const light *lights, int count) {
    const d3 view = {0, 0, 1};
    d3 color = mul(mul(ambient, reflect_surroundings(s, view)), s.base_color);
    for (int i = 0; i < count; i++) {
        if (!(lights[i].layers & layers)) continue;
        d3 to_light;
        d3 arriving = radiance(&lights[i], s.position, &to_light);
        color = add(color, mul(brdf(s, view, to_light), arriving));
    }
    return color;
}

// The normal of a surface facing +Z with tangent +X tilted by a normal texture's texel, its z worked out from its x and
// y as the shader does, times scale.
static d3 mapped_normal(const uint8_t texel[2], double scale) {
    double x = texel[0] / 255.0 * 2 - 1, y = texel[1] / 255.0 * 2 - 1;
    // Tangent +X, bitangent cross(+Z, +X) = +Y, normal +Z.
    return unit((d3){x * scale, y * scale, sqrt(1 - x * x - y * y)});
}

// The normal of a surface facing the camera, which no normal texture tilts.
static const d3 facing = {0, 0, 1};

// The point at target pixel AT(x, y), expected to read linear, within a tolerance of 2.
static probe_point expect(int32_t x, int32_t y, d3 linear) {
    return (probe_point){AT(x, y), {srgb_byte(clamp01(linear.z)), srgb_byte(clamp01(linear.y)),
                                    srgb_byte(clamp01(linear.x)), 255}, 2};
}

// The world position of the centre of target pixel AT(x, y), on the plane z = 0.
static d3 pixel_centre(int32_t x, int32_t y) {
    return (d3){x + 0.5, y - 0.5, 0};
}

// ---- scenes

// A material of base colour, emissive, metallic and roughness, opaque, on shader, whose "material" is lit's struct.
static cog_material lit_by(cog_gfx_shader shader, cog_vec3 base_color, cog_vec3 emissive, float metallic,
                           float roughness) {
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    const float data[12] = {base_color.x, base_color.y, base_color.z, 1, emissive.x, emissive.y, emissive.z,
                            metallic,     roughness};
    scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});
    return material;
}

// The same on lit.
static cog_material lit(cog_vec3 base_color, cog_vec3 emissive, float metallic, float roughness) {
    return lit_by(gfx_api->shader_get("cog:shaders/lit"), base_color, emissive, metallic, roughness);
}

// An entity carrying light l, at position, turned by rotation; and l as the shader reads it.
static light add_light(cog_vec3 position, cog_quat rotation, const cog_light *l) {
    const cog_transform transform = {position, rotation, {1, 1, 1}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&transform, l}, 2);
    return (light){
        .type = l->type,
        .position = of(position),
        .direction = of(cog_quat_rotate(rotation, (cog_vec3){0, 0, -1})),
        .color = of(l->color),
        .intensity = l->intensity,
        .range = l->range,
        .inner_cos = cos(l->inner_angle),
        .outer_cos = cos(l->outer_angle),
        .layers = l->layers,
    };
}

// The scene, with an orthographic camera of layers at the origin clearing to blue, and ambient light.
static void make_scene(uint32_t layers, cog_vec3 ambient) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->layers = layers;
    scene_api->set_ambient_light(scene, ambient);
}

// A square of the built-in quad, size across, at x, y, in layers, with material.
static cog_entity square_of(float x, float y, float size, uint32_t layers, cog_material material) {
    cog_entity entity = square((cog_entity){}, x, y, material);
    transform_of(scene_world, entity)->scale = (cog_vec3){size, size, 1};
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){true, layers});
    return entity;
}

// Steps until lit and its variants are ready, so the next render draws through them.
static bool settle_lit(void) {
    return settle_shader(gfx_api->shader_get("cog:shaders/lit"));
}

// A white directional light shining down -Z turned about axis by degrees, of intensity, in layers.
static light directional(cog_vec3 axis, float degrees, float intensity, uint32_t layers) {
    return add_light((cog_vec3){}, cog_quat_from_axis_angle(axis, cog_deg_to_rad(degrees)),
                     &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = intensity,
                                  .layers = layers});
}

// What the camera sees of a point facing it, of normal and material, lit by sun alone.
static d3 sunlit(const light *sun, d3 normal, d3 base_color, double metallic, double roughness) {
    return shade((surface){{}, normal, base_color, metallic, roughness}, 1, (d3){}, sun, 1);
}

// ---- metallic 0 and 1, roughness 0.2 and 1, under one directional light

// The point of a vector given in the frame of an entity turned by rotation, in world space.
static d3 turned(cog_quat rotation, d3 v) {
    return of(cog_quat_rotate(rotation, (cog_vec3){(float)v.x, (float)v.y, (float)v.z}));
}

static void under_a_directional_light(void) {
    make_scene(3, (cog_vec3){});
    // Above, squares facing the view, lit nearly along it, so the highlight of roughness 0.2 shows. Below, squares
    // turned 75 degrees about Y, lit by a light in their layer 2 mirroring the view about their normal, so Fresnel's
    // grazing term shows.
    const light facing_sun = directional((cog_vec3){1, 0, 0}, -10, 0.5f, 1);
    const cog_quat grazing = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, cog_deg_to_rad(75));
    const light grazing_sun = directional((cog_vec3){0, 1, 0}, 150, 0.5f, 2);
    const cog_vec3 base = {0.6f, 0.4f, 0.2f};
    const float metallic[4] = {0, 1, 0, 1}, roughness[4] = {0.2f, 0.2f, 1, 1};
    probe_point points[8];
    for (int i = 0; i < 4; i++) {
        float x = -240.0f + 160 * (float)i;
        cog_material material = lit(base, (cog_vec3){}, metallic[i], roughness[i]);
        square_of(x, 50, 80, 1, material);
        cog_entity turned_square = square_of(x, -50, 1, 2, material);
        *transform_of(scene_world, turned_square) = (cog_transform){{x, -50, 0}, grazing, {240, 80, 1}};
        surface s = {{}, facing, of(base), metallic[i], roughness[i]};
        points[i * 2] = expect((int32_t)x, 50, shade(s, 1, (d3){}, &facing_sun, 1));
        s.normal = turned(grazing, s.normal);
        points[i * 2 + 1] = expect((int32_t)x, -50, shade(s, 2, (d3){}, &grazing_sun, 1));
    }
    CHECK(settle_lit());
    CHECK(probe_check(points, 8, __FILE__, __LINE__));
}

BODY(under_a_directional_light)

TEST_CHILD(lights_directionally) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_under_a_directional_light);
}

TEST(a_lit_plane_under_a_directional_light_matches_the_cpu_model_for_metallic_0_and_1_and_roughness_0_2_and_1) {
    struct test_child child;
    SPAWN(lights_directionally, &child);
    check_child(&child);
}

// ---- mirrored, from its front and its back, with no culling

static void lighting_mirrored(void) {
    make_scene(1, (cog_vec3){});
    const light sun = directional((cog_vec3){1, 0, 0}, -10, 1, 1);
    const cog_vec3 base = {0.6f, 0.4f, 0.2f};
    cog_material material = lit(base, (cog_vec3){}, 0, 1);
    const cog_quat away = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, cog_deg_to_rad(180));
    transform_of(scene_world, square_of(-150, 0, 80, 1, material))->scale.x = -80;
    cog_transform *turned_away = transform_of(scene_world, square_of(150, 0, 80, 1, material));
    turned_away->scale.x = -80;
    turned_away->rotation = away;
    // Its front, and its back, turned to the light, are lit as an unmirrored one's.
    const d3 seen = sunlit(&sun, facing, of(base), 0, 1);
    CHECK(settle_lit());
    const probe_point points[] = {expect(-150, 0, seen), expect(150, 0, seen)};
    CHECK(probe_check(points, 2, __FILE__, __LINE__));
}

BODY(lighting_mirrored)

TEST_CHILD(lights_mirrored) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_lighting_mirrored);
}

TEST(a_mirrored_mesh_culling_none_is_lit_on_its_front_and_on_its_back_where_they_face_the_light) {
    struct test_child child;
    SPAWN(lights_mirrored, &child);
    check_child(&child);
}

// ---- a point light inside and beyond its range; a spot light inside, between and outside its cones

static void under_point_and_spot_lights(void) {
    make_scene(1, (cog_vec3){});
    // One white, rough plane across the target: a point light 20 above it on the left, reaching 100, and a spot
    // light 100 above it on the right, shining down, full within 0.2 radians and none past 0.4.
    square_of(0, 0, 640, 1, lit((cog_vec3){1, 1, 1}, (cog_vec3){}, 0, 1));
    const light lights[2] = {
        add_light((cog_vec3){-160, 0, 20}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 1, 1}, .intensity = 800, .range = 100,
                               .layers = 1}),
        add_light((cog_vec3){160, 0, 100}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_SPOT, .color = {1, 1, 1}, .intensity = 20000, .range = 1000,
                               .inner_angle = 0.2f, .outer_angle = 0.4f, .layers = 1}),
    };
    // Below the point light, along the falloff, past its range, where its falloff alone would still light the plane,
    // and both ways; then below the spot light, inside its inner cone (10 / 100 is 0.1 radians), between its cones,
    // and outside its outer one (50 / 100 is 0.46 radians).
    const int32_t xs[] = {-160 + 0,  -160 + 20, -160 + 40, -160 + 60, -160 + 80, -160 + 120, -160 - 120,
                          160 + 0,   160 + 10,  160 + 25,  160 + 32,  160 + 38,  160 + 50,   160 - 50};
    probe_point points[14];
    for (int i = 0; i < 14; i++) {
        surface s = {pixel_centre(xs[i], 0), facing, {1, 1, 1}, 0, 1};
        points[i] = expect(xs[i], 0, shade(s, 1, (d3){}, lights, 2));
    }
    CHECK(settle_lit());
    CHECK(probe_check(points, 14, __FILE__, __LINE__));
    // Beyond the point light's range and outside the spot's outer cone, black, and where they light, not.
    PROBE({AT(-40, 0), BLACK}, {AT(-280, 0), BLACK}, {AT(210, 0), BLACK}, {AT(110, 0), BLACK});
    CHECK(points[0].bytes[0] > 100 && points[7].bytes[0] > 100);
}

BODY(under_point_and_spot_lights)

TEST_CHILD(lights_by_point_and_spot) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_under_point_and_spot_lights);
}

TEST(a_point_light_falls_off_to_none_at_its_range_and_a_spot_light_is_full_inside_its_inner_cone_none_outside_its_outer) {
    struct test_child child;
    SPAWN(lights_by_point_and_spot, &child);
    check_child(&child);
}

// ---- the ambient light and emission, with no lights

static void in_ambient_light(void) {
    make_scene(1, (cog_vec3){});
    const cog_vec3 base = {0.5f, 1, 1}, glow = {0.25f, 0.125f, 0};
    square_of(-100, 0, 100, 1, lit(base, (cog_vec3){}, 0, 1));
    square_of(100, 0, 100, 1, lit(base, glow, 0, 1));
    CHECK(settle_lit());
    // Black by default; emission shows on its own.
    PROBE({AT(-100, 0), BLACK}, expect(100, 0, of(glow)), {AT(0, 0), BLUE});
    // The ambient light times the base colour, plus emission.
    scene_api->set_ambient_light(scene, (cog_vec3){0.2f, 0.4f, 0.6f});
    PROBE(expect(-100, 0, (d3){0.1, 0.4, 0.6}), expect(100, 0, (d3){0.1 + 0.25, 0.4 + 0.125, 0.6}));
}

BODY(in_ambient_light)

TEST_CHILD(lights_ambiently) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_in_ambient_light);
}

TEST(with_no_lights_a_lit_entity_shows_the_ambient_light_times_its_base_color_black_by_default_plus_its_emission) {
    struct test_child child;
    SPAWN(lights_ambiently, &child);
    check_child(&child);
}

// ---- every type of light adding up, and a light's layers

static void adding_up(void) {
    make_scene(3, (cog_vec3){0.05f, 0.05f, 0.05f});
    // A directional light in layers 1 and 2; a point and a spot light in layer 1 only, reaching every square.
    const light lights[3] = {
        add_light((cog_vec3){}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, cog_deg_to_rad(30)),
                  &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.5f, 0.25f}, .intensity = 0.5f,
                               .layers = 3}),
        add_light((cog_vec3){-50, 0, 80}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_POINT, .color = {0.25f, 1, 0.5f}, .intensity = 6000, .range = 1000,
                               .layers = 1}),
        add_light((cog_vec3){50, 0, 200}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_SPOT, .color = {0.5f, 0.25f, 1}, .intensity = 30000, .range = 1000,
                               .inner_angle = 0.9f, .outer_angle = 1.2f, .layers = 1}),
    };
    const cog_vec3 base = {0.8f, 0.8f, 0.8f};
    cog_material material = lit(base, (cog_vec3){}, 0, 0.5f);
    // Squares in layer 1, layer 1 and layer 2.
    const float xs[3] = {-150, 0, 150};
    const uint32_t layers[3] = {1, 1, 2};
    probe_point points[6];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        square_of(xs[i], 0, 100, layers[i], material);
        for (int32_t dx = -30; dx <= 30; dx += 60) {
            int32_t x = (int32_t)xs[i] + dx;
            surface s = {pixel_centre(x, 0), facing, of(base), 0, 0.5};
            points[n++] = expect(x, 0, shade(s, layers[i], (d3){0.05, 0.05, 0.05}, lights, 3));
        }
    }
    CHECK(settle_lit());
    CHECK(probe_check(points, n, __FILE__, __LINE__));
    // The point and spot lights do reach the square in layer 2's place: on an entity in layer 1 there, it is brighter.
    surface s = {pixel_centre(150, 0), facing, of(base), 0, 0.5};
    d3 outside = shade(s, 2, (d3){0.05, 0.05, 0.05}, lights, 3);
    d3 inside = shade(s, 1, (d3){0.05, 0.05, 0.05}, lights, 3);
    CHECK(inside.x + inside.y + inside.z > outside.x + outside.y + outside.z + 0.15);
}

BODY(adding_up)

TEST_CHILD(adds_up) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_adding_up);
}

TEST(lights_of_every_type_add_up_and_one_whose_layers_share_no_bit_with_an_entitys_leaves_it_unlit_by_it) {
    struct test_child child;
    SPAWN(adds_up, &child);
    check_child(&child);
}

// ---- the textures, and meshes without UV, tangents or normals

// A 1 by 1 or 2 by 2 RGBA8 texture of pixels, row by row from the top.
static cog_gfx_texture texture_of(int32_t size, const uint8_t *pixels) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                                  .size = {size, size},
                                                                                  .data = {pixels, size * size * 4}});
}

// An entity of a mesh, 80 by 80, at x, with material: a square from -1 to 1 in XY facing +Z, of layout, its vertices
// given each corner's position, normal and UV from the top left.
static cog_entity square_mesh(float x, cog_mesh_layout layout, cog_material material) {
    static const float corner_x[4] = {-1, 1, 1, -1}, corner_y[4] = {-1, -1, 1, 1};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    float vertices[4 * 8];
    uint32_t size = 0;
    for (int i = 0; i < 4; i++) {
        vertices[size++] = corner_x[i];
        vertices[size++] = corner_y[i];
        vertices[size++] = 0;
        if (layout.formats[1]) {
            vertices[size++] = 0;
            vertices[size++] = 0;
            vertices[size++] = 1;
        }
        if (layout.formats[2]) {
            vertices[size++] = (corner_x[i] + 1) / 2;
            vertices[size++] = (1 - corner_y[i]) / 2;
        }
    }
    cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), layout, (cog_bytes){vertices, size * sizeof(float)},
                                    COG_BYTES(indices));
    const cog_transform transform = {{x, 0, 0}, cog_quat_identity(), {40, 40, 1}};
    return make_entity(
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
        (const void *const[]){&transform, &mesh, &material}, 3);
}

static void texturing(void) {
    make_scene(1, (cog_vec3){});
    const light sun = directional((cog_vec3){1, 0, 0}, -35, 2, 1);
    const cog_vec3 white = {1, 1, 1};
    cog_gfx_sampler nearest =
        gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST});
    // A base colour texture: red and green on top, blue and grey below.
    static const uint8_t quadrants[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 128, 128, 128, 255};
    cog_material based = lit(white, (cog_vec3){}, 0, 1);
    scene_api->material_set_binding(based, "base_color_texture", (cog_gfx_bind){.texture = texture_of(2, quadrants)});
    scene_api->material_set_binding(based, "material_sampler", (cog_gfx_bind){.sampler = nearest});
    square_of(-250, 0, 80, 1, based);
    // A metallic-roughness texture: roughness 0.2 in G and metallic 1 in B, times the material's 1 and 1.
    static const uint8_t metal_smooth[4] = {0, 51, 255, 255};
    cog_material metal = lit((cog_vec3){0.8f, 0.6f, 0.4f}, (cog_vec3){}, 1, 1);
    scene_api->material_set_binding(metal, "metallic_roughness_texture",
                             (cog_gfx_bind){.texture = texture_of(1, metal_smooth)});
    square_of(-150, 0, 80, 1, metal);
    // A normal texture tilting the normal toward +X, the quad's tangent, with no blue, as one in BC5 reads.
    static const uint8_t tilted[4] = {204, 128, 0, 255};
    cog_material bumped = lit(white, (cog_vec3){}, 0, 1);
    scene_api->material_set_binding(bumped, "normal_texture", (cog_gfx_bind){.texture = texture_of(1, tilted)});
    square_of(-50, 0, 80, 1, bumped);
    // Without UV, a black base colour texture is left out; without tangents, or without normals, so is the normal
    // texture, the last shaded flat.
    static const uint8_t black[4] = {0, 0, 0, 255};
    cog_material unsampled = lit(white, (cog_vec3){}, 0, 1);
    scene_api->material_set_binding(unsampled, "base_color_texture", (cog_gfx_bind){.texture = texture_of(1, black)});
    scene_api->material_set_binding(unsampled, "normal_texture", (cog_gfx_bind){.texture = texture_of(1, tilted)});
    square_mesh(50, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}}, unsampled);
    square_mesh(150, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2}},
                bumped);
    square_mesh(250, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, unsampled);
        probe_point points[] = {
        expect(-270, 20, sunlit(&sun, facing, (d3){1, 0, 0}, 0, 1)),
        expect(-230, 20, sunlit(&sun, facing, (d3){0, 1, 0}, 0, 1)),
        expect(-270, -20, sunlit(&sun, facing, (d3){0, 0, 1}, 0, 1)),
        expect(-230, -20, sunlit(&sun, facing, (d3){128 / 255.0, 128 / 255.0, 128 / 255.0}, 0, 1)),
        expect(-150, 0, sunlit(&sun, facing, (d3){0.8, 0.6, 0.4}, 1, 0.2)),
        expect(-50, 0, sunlit(&sun, mapped_normal(tilted, 1), (d3){1, 1, 1}, 0, 1)),
        expect(50, 0, sunlit(&sun, facing, (d3){1, 1, 1}, 0, 1)),
        expect(150, 0, sunlit(&sun, facing, (d3){1, 1, 1}, 0, 1)),
        expect(250, 0, sunlit(&sun, facing, (d3){1, 1, 1}, 0, 1)),
    };
    CHECK(settle_lit());
    CHECK(probe_check(points, sizeof points / sizeof *points, __FILE__, __LINE__));
    // The tilt and the metallic-roughness texture change the pixels: the CPU sees them differ from the defaults.
    CHECK(points[5].bytes[0] != points[6].bytes[0] || points[5].bytes[1] != points[6].bytes[1]);
    probe_point plain = expect(-150, 0, sunlit(&sun, facing, (d3){0.8, 0.6, 0.4}, 1, 1));
    CHECK(plain.bytes[2] + 10 < points[4].bytes[2] || plain.bytes[2] > points[4].bytes[2] + 10);
}

BODY(texturing)

TEST_CHILD(textures) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_texturing);
}

TEST(base_color_metallic_roughness_and_normal_textures_shade_as_gltf_defines_and_meshes_without_uv_tangents_or_normals_draw) {
    struct test_child child;
    SPAWN(textures, &child);
    check_child(&child);
}

// ---- the emissive and occlusion textures, the normal's scale and the occlusion's strength

// Sets material's texture named name to one texel of r, g, b, linear.
static void set_texel(cog_material material, const char *name, uint8_t r, uint8_t g, uint8_t b) {
    scene_api->material_set_binding(material, name,
                                    (cog_gfx_bind){.texture = texture_of(1, (const uint8_t[]){r, g, b, 255})});
}

static void scaling(void) {
    const d3 ambient = {0.4, 0.4, 0.4};
    make_scene(1, (cog_vec3){0.4f, 0.4f, 0.4f});
    const light sun = directional((cog_vec3){1, 0, 0}, -35, 1, 1);
    // The emissive texture times the emission; the occlusion texture's red, and no other channel, on the ambient light
    // and not on the sun's, all of it for a strength of 0 and half for one of 0.5; the normal's tilt halved.
    cog_material glowing = lit((cog_vec3){0, 0, 0}, (cog_vec3){0.5f, 0.5f, 0.5f}, 0, 1);
    set_texel(glowing, "emissive_texture", 255, 51, 0);
    square_of(-240, 0, 80, 1, glowing);
    float data[12] = {1, 1, 1, 1, 0, 0, 0, 0, 1};
    cog_material occluded[2];
    for (int i = 0; i < 2; i++) {
        occluded[i] = lit((cog_vec3){1, 1, 1}, (cog_vec3){}, 0, 1);
        data[10] = i ? 0.5f : 0;
        scene_api->material_set_binding(occluded[i], "material", (cog_gfx_bind){.data = COG_BYTES(data)});
        set_texel(occluded[i], "occlusion_texture", 51, 255, 255);
        square_of(-120.0f + 120 * (float)i, 0, 80, 1, occluded[i]);
    }
    static const uint8_t tilted[2] = {204, 128};
    cog_material bumped = lit((cog_vec3){1, 1, 1}, (cog_vec3){}, 0, 1);
    data[9] = 0.5f;
    scene_api->material_set_binding(bumped, "material", (cog_gfx_bind){.data = COG_BYTES(data)});
    set_texel(bumped, "normal_texture", tilted[0], tilted[1], 0);
    square_of(120, 0, 80, 1, bumped);
    CHECK(settle_lit());
    const d3 white = {1, 1, 1}, by_sun = sunlit(&sun, facing, white, 0, 1);
    PROBE(expect(-240, 0, add((d3){0.5, 0.1, 0}, sunlit(&sun, facing, (d3){}, 0, 1))),
          expect(-120, 0, add(by_sun, scaled(ambient, 0.2))), expect(0, 0, add(by_sun, scaled(ambient, 0.6))),
          expect(120, 0, add(ambient, sunlit(&sun, mapped_normal(tilted, 0.5), white, 0, 1))));
}

BODY(scaling)

TEST_CHILD(scales) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_scaling);
}

TEST(emission_ambient_light_and_a_normals_tilt_take_their_textures_by_their_strengths_a_strength_of_0_being_1) {
    struct test_child child;
    SPAWN(scales, &child);
    check_child(&child);
}

// ---- what metals reflect of the ambient light

static void reflecting(void) {
    const cog_vec3 light_color = {0.3f, 0.4f, 0.5f}, base = {0.8f, 0.6f, 0.4f};
    make_scene(1, light_color);
    // A column each: a smooth metal, a rough one a fifth of the ambient light reaches, a half metal and none, turned up
    // on top, facing the camera in the middle and turned down below.
    const float metallic[4] = {1, 1, 0.5f, 0}, roughness[4] = {0, 1, 0.5f, 0.5f};
    probe_point points[12];
    for (int i = 0; i < 12; i++) {
        const int column = i / 3, row = i % 3;
        const int32_t x = -240 + 160 * column, y = 60 - 60 * row;
        cog_material material = lit(base, (cog_vec3){}, metallic[column], roughness[column]);
        if (column == 1) set_texel(material, "occlusion_texture", 51, 255, 255);
        const cog_quat tilt =
            cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-20 + 20 * (float)row));
        transform_of(scene_world, square_of((float)x, (float)y, 40, 1, material))->rotation = tilt;
        const surface s = {{}, turned(tilt, facing), of(base), metallic[column], roughness[column]};
        points[i] = expect(x, y, shade(s, 1, scaled(of(light_color), column == 1 ? 0.2 : 1), nullptr, 0));
    }
    CHECK(settle_lit());
    CHECK(probe_check(points, 12, __FILE__, __LINE__));
}

BODY(reflecting)

TEST_CHILD(reflects) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_reflecting);
}

TEST(a_metal_reflects_a_sky_above_a_horizon_of_1_and_a_ground_below_in_the_ambient_lights_place_and_what_is_none_does_not) {
    struct test_child child;
    SPAWN(reflects, &child);
    check_child(&child);
}

// ---- a texture not set is not sampled, and one set on a material already drawn

static void sampling_what_is_set(void) {
    make_scene(1, (cog_vec3){0.25f, 0.25f, 0.25f});
    const light sun = directional((cog_vec3){1, 0, 0}, -35, 1, 1);
    const d3 ambient = {0.25, 0.25, 0.25}, glow = {0.25, 0.25, 0.25};
    // cog's own defaults made black, so that sampling one would show, as it does on the entity set to it.
    const char *const defaults[] = {"cog:textures/white", "cog:textures/normal"};
    static const uint8_t black[4] = {0, 0, 0, 255};
    cog_material plain[2] = {lit((cog_vec3){1, 1, 1}, (cog_vec3){0.25f, 0.25f, 0.25f}, 0, 1),
                             scene_api->material_create(core_api->new_resource_id(),
                                                        &(cog_material_desc){
                                                            .shader = gfx_api->shader_get("cog:shaders/unlit")})};
    cog_material set = lit((cog_vec3){1, 1, 1}, (cog_vec3){0.25f, 0.25f, 0.25f}, 0, 1);
    scene_api->material_set_binding(set, "base_color_texture",
                                    (cog_gfx_bind){.texture = gfx_api->texture_get("cog:textures/white")});
    square_of(-150, 0, 80, 1, plain[0]);
    square_of(0, 0, 80, 1, plain[1]);
    square_of(150, 0, 80, 1, set);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")) && settle_lit());
    for (int i = 0; i < 2; i++) gfx_api->texture_update(gfx_api->texture_get(defaults[i]), nullptr, COG_BYTES(black));
    CHECK(platform_api->test_step());
    // The light, which roughness, metallic and the normal would change, the ambient light and the emission.
    const d3 white = {1, 1, 1}, red = {1, 0, 0}, none = {};
    PROBE(expect(-150, 0, add(glow, add(ambient, sunlit(&sun, facing, white, 0, 1)))), {AT(0, 0), WHITE},
          expect(150, 0, add(glow, sunlit(&sun, facing, none, 0, 1))));
    // Each given a texture once drawn, they draw it once their variants are ready.
    set_texel(plain[0], "base_color_texture", 255, 0, 0);
    set_texel(plain[1], "base_color_texture", 255, 0, 0);
    CHECK(platform_api->test_step() && settle_variants());
    PROBE(expect(-150, 0, add(glow, add(mul(ambient, red), sunlit(&sun, facing, red, 0, 1)))), {AT(0, 0), RED});
}

BODY(sampling_what_is_set)

TEST_CHILD(samples_what_is_set) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sampling_what_is_set);
}

TEST(a_texture_a_material_does_not_set_is_not_sampled_and_one_set_once_it_is_drawn_draws) {
    struct test_child child;
    SPAWN(samples_what_is_set, &child);
    check_child(&child);
}

// ---- textures whose image is missing

static void missing_images(void) {
    const d3 ambient = {0.25, 0.25, 0.25}, glow = {0.25, 0.25, 0.25}, white = {1, 1, 1};
    make_scene(1, (cog_vec3){0.25f, 0.25f, 0.25f});
    const light sun = directional((cog_vec3){1, 0, 0}, -35, 1, 1);
    static const char *const names[] = {"base_color_texture", "metallic_roughness_texture", "normal_texture",
                                        "emissive_texture", "occlusion_texture"};
    const cog_gfx_texture missing = gfx_api->texture_get("missing.png");
    for (int i = 0; i < 2; i++) {
        cog_material material = lit((cog_vec3){1, 1, 1}, (cog_vec3){0.25f, 0.25f, 0.25f}, 0, 1);
        for (size_t n = 0; n < sizeof names / sizeof *names; n++)
            scene_api->material_set_binding(material, names[n], (cog_gfx_bind){.texture = missing});
        square_of(-60.0f + 120 * (float)i, 0, 80, 1, material);
    }
    CHECK(settle_id("missing.png") && settle_lit());
    const d3 shown = add(glow, add(ambient, sunlit(&sun, facing, white, 0, 1)));
    PROBE(expect(-60, 0, shown), expect(60, 0, shown));
}

BODY(missing_images)

TEST_CHILD(misses_images) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_missing_images);
}

TEST(a_texture_whose_image_is_missing_is_drawn_as_its_slots_default_and_logged_once_however_many_use_it) {
    struct test_child child;
    SPAWN(misses_images, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logged = strstr(child.output, "missing.png");
    CHECK(logged && !strstr(logged + 1, "missing.png"));
}

// ---- the default material

static void by_default(void) {
    make_scene(1, (cog_vec3){});
    const light sun = directional((cog_vec3){1, 0, 0}, -30, 2, 1);
    cog_entity entity = square_of(0, 0, 100, 1, (cog_material){});
    CHECK(!ecs_api->entity_read(scene_world, entity, scene_api->material_component()));
    CHECK(settle_lit());
    PROBE(expect(0, 0, sunlit(&sun, facing, (d3){1, 1, 1}, 0, 1)),
          {AT(60, 0), BLUE});
}

BODY(by_default)

TEST_CHILD(lights_by_default) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_by_default);
}

TEST(an_entity_with_a_mesh_and_no_material_draws_white_and_lit_through_the_default_material) {
    struct test_child child;
    SPAWN(lights_by_default, &child);
    check_child(&child);
}

// ---- a custom shader including cog:wgsl/lighting and cog:wgsl/material

// A shader that places a mesh's vertices and makes, for each fragment, the surface its material holds, as lit does,
// with the normal the mesh gives: what follows it returns the colour.
#define SURFACE_WGSL \
    "#include cog:wgsl/lighting\n" \
    "#include cog:wgsl/material\n" \
    "@group(1) @binding(0) var<uniform> material: CogLitMaterial;\n" \
    "struct Out {\n" \
    "    @builtin(position) at: vec4f,\n" \
    "    @location(0) position: vec3f,\n" \
    "    @location(1) normal: vec3f,\n" \
    "    @location(2) @interpolate(flat) layers: u32,\n" \
    "}\n" \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(1) n: vec3f) -> Out {\n" \
    "    let world = cog_world(i) * vec4f(p, 1.0);\n" \
    "    return Out(scene.projection * scene.view * world, world.xyz, cog_normal_to_world(cog_world(i), n),\n" \
    "               cog_layers(i));\n" \
    "}\n" \
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n" \
    "    let surface = CogSurface(in.position, normalize(in.normal), material.base_color.rgb, material.metallic,\n" \
    "                             material.roughness, 1.0);\n"

// Lights its entity as lit does.
static const char custom_wgsl[] =
    SURFACE_WGSL
    "    return vec4f(cog_lighting(surface, in.layers), 1.0);\n"
    "}\n";

static void customizing(void) {
    make_scene(3, (cog_vec3){0.1f, 0.1f, 0.1f});
    // Mirrored point lights, one per layer, over a lit square on the left and a custom one on the right.
    const light lights[2] = {
        add_light((cog_vec3){-100, 10, 40}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 1, 1}, .intensity = 3000, .range = 200,
                               .layers = 1}),
        add_light((cog_vec3){100, 10, 40}, cog_quat_identity(),
                  &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 1, 1}, .intensity = 3000, .range = 200,
                               .layers = 2}),
    };
    const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}};
    cog_material lit_material = lit((cog_vec3){0.7f, 0.5f, 0.3f}, (cog_vec3){}, 0.5f, 0.5f);
    cog_gfx_shader custom = gfx_api->shader_create(core_api->new_resource_id(), custom_wgsl, nullptr, 0);
    cog_material custom_material = lit_by(custom, (cog_vec3){0.7f, 0.5f, 0.3f}, (cog_vec3){}, 0.5f, 0.5f);
    square_mesh(-100, layout, lit_material);
    put(scene_world, square_mesh(100, layout, custom_material), scene_api->visibility_component(), &(cog_visibility){true, 2});
    probe_point points[10];
    int n = 0;
    for (int32_t dx = -30; dx <= 30; dx += 15) {
        for (int side = 0; side < 2; side++) {
            int32_t x = (side ? 100 : -100) + dx;
            surface s = {pixel_centre(x, 5), {0, 0, 1}, {0.7, 0.5, 0.3}, 0.5, 0.5};
            points[n++] = expect(x, 5, shade(s, side ? 2 : 1, (d3){0.1, 0.1, 0.1}, lights, 2));
        }
    }
    CHECK(settle_shader(custom) && settle_lit());
    CHECK(probe_check(points, n, __FILE__, __LINE__));
}

BODY(customizing)

TEST_CHILD(lights_custom) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_customizing);
}

TEST(a_custom_shader_including_cog_wgsl_lighting_and_material_gives_the_same_pixels_as_lit) {
    struct test_child child;
    SPAWN(lights_custom, &child);
    check_child(&child);
}

// ---- point and spot lights out of range skipped, and not skipped

// cog_lighting under no ambient light, but with every light worked out in full, those out of range too.
static const char unskipped_wgsl[] =
    SURFACE_WGSL
    "    var color = vec3f(0.0);\n"
    "    for (var i = 0u; i < scene.light_count; i++) {\n"
    "        let arriving = cog_light_sample(lights[i], in.position);\n"
    "        color += cog_brdf(surface, cog_view_direction(in.position), arriving.direction) * arriving.radiance;\n"
    "    }\n"
    "    return vec4f(color, 1.0);\n"
    "}\n";

static void compare_skipped_with_unskipped(void) {
    make_scene(1, (cog_vec3){});
    // A point and a spot light, each reaching a disc of a plane that covers the target, and so strong that they light
    // it nearly up to their range.
    add_light((cog_vec3){-160, 0, 40}, cog_quat_identity(),
              &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 0.8f, 0.6f}, .intensity = 100000, .range = 120,
                           .layers = 1});
    add_light((cog_vec3){160, 0, 40}, cog_quat_identity(),
              &(cog_light){.type = COG_LIGHT_SPOT, .color = {0.6f, 0.8f, 1}, .intensity = 100000, .range = 120,
                           .inner_angle = 1.3f, .outer_angle = 1.5f, .layers = 1});
    const cog_vec3 base = {0.8f, 0.8f, 0.8f};
    cog_gfx_shader unskipped = gfx_api->shader_create(core_api->new_resource_id(), unskipped_wgsl, nullptr, 0);
    cog_material skipping_material = lit(base, (cog_vec3){}, 0, 0.5f),
                 unskipped_material = lit_by(unskipped, base, (cog_vec3){}, 0, 0.5f);
    cog_entity plane = square_of(0, 0, 640, 1, skipping_material);
    CHECK(settle_lit());
    static uint8_t skipped[target_width * target_height * 4], full[target_width * target_height * 4];
    CHECK(read_whole_target(skipped));
    put(scene_world, plane, scene_api->material_component(), &unskipped_material);
    CHECK(settle_shader(unskipped));
    CHECK(read_whole_target(full));
    // Within 1, since a GPU's compiler may round the two shaders apart.
    CHECK(has_same_pixels(skipped, full, 1));
    // Each light shows just inside its range, 113 from its centre on the plane, and not past it.
    for (int32_t side = -1; side <= 1; side += 2) {
        CHECK(pixel_in(skipped, AT(side * 160 + 105, 0))[1] > 60);
        CHECK_EQ_INT(0, pixel_in(skipped, AT(side * 160 + 116, 0))[1]);
    }
}

BODY(compare_skipped_with_unskipped)

TEST_CHILD(skips_out_of_range) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_compare_skipped_with_unskipped);
}

TEST(point_and_spot_lights_skipped_out_of_range_give_the_same_picture_as_every_light_worked_out_in_full) {
    struct test_child child;
    SPAWN(skips_out_of_range, &child);
    check_child(&child);
}
