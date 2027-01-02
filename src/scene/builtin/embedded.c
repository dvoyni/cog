// Scene's embedded resources (api.md, Resources): the WGSL sources "cog:wgsl/scene", "cog:wgsl/lighting",
// "cog:wgsl/shadows", "cog:wgsl/material", "cog:wgsl/moved", "cog:wgsl/packed_normal", "cog:wgsl/morph",
// "cog:wgsl/skin", "cog:wgsl/face_camera", "cog:wgsl/fade", "cog:wgsl/fog", "cog:wgsl/sprite" and "cog:wgsl/text",
// embedded through gfx_api->embed_wgsl by scene's first call, so any shader created after it can include them; and the
// shaders "cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/sprite", "cog:shaders/text", "cog:shaders/clear",
// "cog:shaders/fog_background" and "cog:shaders/debug", the material "cog:materials/default", and the meshes
// "cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube" and "cog:meshes/sphere", made once, by the first scene call
// that may need them, as embedded ids that core keeps loaded for good. The WGSL is the files beside this one, in
// src/scene/builtin/wgsl/, which build.zig takes the comments out of. Debug text draws through debug's variant made
// with TEXT, a shader of scene's own, which no id's reload makes again.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

static const char scene_wgsl[] = {
#embed <scene/builtin/wgsl/scene.wgsl>
    , 0};

static const char lighting_wgsl[] = {
#embed <scene/builtin/wgsl/lighting.wgsl>
    , 0};

static const char material_wgsl[] = {
#embed <scene/builtin/wgsl/material.wgsl>
    , 0};

static const char moved_wgsl[] = {
#embed <scene/builtin/wgsl/moved.wgsl>
    , 0};

static const char packed_normal_wgsl[] = {
#embed <scene/builtin/wgsl/packed_normal.wgsl>
    , 0};

static const char morph_wgsl[] = {
#embed <scene/builtin/wgsl/morph.wgsl>
    , 0};

static const char skin_wgsl[] = {
#embed <scene/builtin/wgsl/skin.wgsl>
    , 0};

static const char face_camera_wgsl[] = {
#embed <scene/builtin/wgsl/face_camera.wgsl>
    , 0};

static const char fade_wgsl[] = {
#embed <scene/builtin/wgsl/fade.wgsl>
    , 0};

static const char fog_wgsl[] = {
#embed <scene/builtin/wgsl/fog.wgsl>
    , 0};

static const char unlit_wgsl[] = {
#embed <scene/builtin/wgsl/unlit.wgsl>
    , 0};

static const char lit_wgsl[] = {
#embed <scene/builtin/wgsl/lit.wgsl>
    , 0};

static const char sprite_wgsl[] = {
#embed <scene/builtin/wgsl/sprite.wgsl>
    , 0};

static const char sprite_shader_wgsl[] = {
#embed <scene/builtin/wgsl/sprite_shader.wgsl>
    , 0};

static const char text_wgsl[] = {
#embed <scene/builtin/wgsl/text.wgsl>
    , 0};

static const char text_shader_wgsl[] = {
#embed <scene/builtin/wgsl/text_shader.wgsl>
    , 0};

static const char clear_wgsl[] = {
#embed <scene/builtin/wgsl/clear.wgsl>
    , 0};

static const char fog_background_wgsl[] = {
#embed <scene/builtin/wgsl/fog_background.wgsl>
    , 0};

static const char debug_wgsl[] = {
#embed <scene/builtin/wgsl/debug.wgsl>
    , 0};

// A vertex of the built-in meshes: position, normal, UV and tangent, at locations 0 to 3. Their UVs start at the top
// left of each face, seen from outside, and each tangent points along U, its w 1, so the bitangent, the normal crossed
// with the tangent, points up the face, against V.
typedef struct vertex {
    float position[3], normal[3], uv[2], tangent[4];
} vertex;

static const cog_mesh_layout built_in_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                                 COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X4}};

// A 1 by 1 face centred at centre, facing normal, its U along tangent: its four corners into vertices from first, and
// its two triangles, counter-clockwise seen from outside, into indices.
static void face(cog_vec3 centre, cog_vec3 normal, cog_vec3 tangent, vertex *vertices, uint32_t first,
                 uint32_t *indices) {
    cog_vec3 up = cog_vec3_cross(normal, tangent);
    static const float corners[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    for (int i = 0; i < 4; i++) {
        float s = corners[i][0], t = corners[i][1];
        cog_vec3 p = cog_vec3_add(centre, cog_vec3_add(cog_vec3_scale(tangent, s), cog_vec3_scale(up, t)));
        vertices[first + i] = (vertex){{p.x, p.y, p.z},
                                       {normal.x, normal.y, normal.z},
                                       {s + 0.5f, 0.5f - t},
                                       {tangent.x, tangent.y, tangent.z, 1}};
    }
    static const uint32_t triangles[] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) indices[i] = first + triangles[i];
}

// The quad, 1 by 1 in the XY plane, facing +Z, and the plane, 1 by 1 in the XZ plane, facing +Y, its top edge toward
// -Z: each one face, centred, its normal the payload.
static const cog_vec3 quad_normal = {0, 0, 1}, plane_normal = {0, 1, 0};

static void load_face(void *normal, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    vertex vertices[4];
    uint32_t indices[6];
    face((cog_vec3){0, 0, 0}, *(const cog_vec3 *)normal, (cog_vec3){1, 0, 0}, vertices, 0, indices);
    scene_mesh_create(res, built_in_layout, COG_BYTES(vertices), COG_BYTES(indices));
}

// The cube: 1 by 1 by 1, centred, each face its own four corners, facing out; the side faces' tops toward +Y, the top
// face's toward -Z and the bottom face's toward +Z.
static void load_cube(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const cog_vec3 faces[6][2] = {
        {{1, 0, 0}, {0, 0, -1}}, {{-1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {1, 0, 0}},
        {{0, -1, 0}, {1, 0, 0}}, {{0, 0, 1}, {1, 0, 0}},  {{0, 0, -1}, {-1, 0, 0}},
    };
    vertex vertices[24];
    uint32_t indices[36];
    for (uint32_t i = 0; i < 6; i++)
        face(cog_vec3_scale(faces[i][0], 0.5f), faces[i][0], faces[i][1], vertices, i * 4, indices + i * 6);
    scene_mesh_create(res, built_in_layout, COG_BYTES(vertices), COG_BYTES(indices));
}

// The sphere's segments around Y and rings from pole to pole.
constexpr uint32_t segments = 32, rings = 16;
constexpr float pi = 3.14159265358979323846f;

// The sphere: diameter 1, centred, its poles on Y, U around it from -Z toward -X, seen from outside, and V from +Y
// down. A ring of segments + 1 vertices, the first and last at the seam, at each of rings + 1 heights; triangles at the
// poles only where they have area.
static void load_sphere(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    constexpr uint32_t vertex_count = (rings + 1) * (segments + 1), index_count = segments * (rings - 1) * 6;
    vertex *vertices = core_api->alloc(vertex_count * sizeof *vertices);
    uint32_t *indices = core_api->alloc(index_count * sizeof *indices), n = 0;
    for (uint32_t ring = 0; ring <= rings; ring++) {
        float theta = pi * (float)ring / rings, y = cosf(theta), r = sinf(theta);
        for (uint32_t segment = 0; segment <= segments; segment++) {
            float phi = 2 * pi * (float)segment / segments, s = sinf(phi), c = cosf(phi);
            cog_vec3 normal = {-r * s, y, -r * c};
            vertices[ring * (segments + 1) + segment] = (vertex){
                {normal.x / 2, normal.y / 2, normal.z / 2},
                {normal.x, normal.y, normal.z},
                {(float)segment / segments, (float)ring / rings},
                {-c, 0, s, 1},
            };
        }
    }
    for (uint32_t ring = 0; ring < rings; ring++) {
        for (uint32_t segment = 0; segment < segments; segment++) {
            uint32_t top_left = ring * (segments + 1) + segment, bottom_left = top_left + segments + 1;
            if (ring != rings - 1) {
                indices[n++] = top_left;
                indices[n++] = bottom_left;
                indices[n++] = bottom_left + 1;
            }
            if (ring != 0) {
                indices[n++] = top_left;
                indices[n++] = bottom_left + 1;
                indices[n++] = top_left + 1;
            }
        }
    }
    scene_mesh_create(res, built_in_layout, (cog_bytes){vertices, vertex_count * sizeof *vertices},
                    (cog_bytes){indices, n * sizeof *indices});
    core_api->free(vertices);
    core_api->free(indices);
}

// A built-in shader, its source the payload.
static void load_shader(void *source, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, source, nullptr, 0);
}

// What the built-in material shaders' group 1 textures default to (api.md, Resources).
static const scene_default_texture unlit_defaults[] = {
    {"base_color_texture", "cog:textures/white"},
};
static const scene_default_texture lit_defaults[] = {
    {"base_color_texture", "cog:textures/white"},
    {"metallic_roughness_texture", "cog:textures/white"},
    {"normal_texture", "cog:textures/normal"},
    {"emissive_texture", "cog:textures/white"},
    {"occlusion_texture", "cog:textures/white"},
};

// What a material's uniform of the WGSL type named type holds while nothing of it is set.
typedef struct struct_defaults {
    const struct struct_defaults *next;
    const char *type;
    cog_bytes values;
} struct_defaults;

// Lit's material: base_color white, emissive black, metallic 0, roughness, normal_scale and occlusion_strength 1, and
// out_of_fog 0, laid out as WGSL lays out its struct. Unlit's is the base_color it begins with.
static const float lit_material[12] = {1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1};
static const struct_defaults unlit_struct = {nullptr, "CogUnlitMaterial", {lit_material, 4 * sizeof *lit_material}},
                             lit_struct = {&unlit_struct, "CogLitMaterial", {lit_material, sizeof lit_material}};

// Scene's own after those that plugins gave, the last given first. None is ever changed or freed, so they are read
// under no lock.
static const struct_defaults *first_defaults = &lit_struct; // atomically

void scene_material_set_struct_defaults(const char *type, cog_bytes values) {
    static const char call[] = "scene_api->material_set_struct_defaults";
    if (!type) {
        core_api->fail_at_call(call, "type is NULL");
        return;
    }
    if (!values.ptr || !values.size) {
        core_api->fail_at_call(call, "the values of \"%s\" are empty", type);
        return;
    }
    struct_defaults *given = core_api->alloc(sizeof *given + values.size);
    given->type = core_api->string_keep(type);
    given->values = (cog_bytes){memcpy(given + 1, values.ptr, values.size), values.size};
    given->next = __atomic_load_n(&first_defaults, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&first_defaults, &given->next, given, true, __ATOMIC_RELEASE,
                                        __ATOMIC_RELAXED)) {}
}

cog_bytes scene_struct_get_defaults(const char *type) {
    for (const struct_defaults *d = __atomic_load_n(&first_defaults, __ATOMIC_ACQUIRE); d; d = d->next)
        if (strcmp(type, d->type) == 0) return d->values;
    return (cog_bytes){};
}

// The number of items in array a.
#define COUNT(a) (sizeof(a) / sizeof *(a))

// The built-in shaders: each one's id, its source and its group 1 defaults.
static struct built_in {
    const char *id, *source;
    const scene_default_texture *defaults;
    uint32_t default_count;
} built_in_shaders[] = {
    {"cog:shaders/unlit", unlit_wgsl, unlit_defaults, COUNT(unlit_defaults)},
    {"cog:shaders/lit", lit_wgsl, lit_defaults, COUNT(lit_defaults)},
    {"cog:shaders/sprite", sprite_shader_wgsl, nullptr, 0},
    {"cog:shaders/text", text_shader_wgsl, nullptr, 0},
    {"cog:shaders/clear", clear_wgsl, nullptr, 0},
    {"cog:shaders/fog_background", fog_background_wgsl, nullptr, 0},
    {"cog:shaders/debug", debug_wgsl, nullptr, 0},
};

constexpr size_t built_in_count = COUNT(built_in_shaders);

// The built-in shader that shader is, NULL for any other. The main thread's.
static const struct built_in *built_in_of(cog_gfx_shader shader) {
    static cog_gfx_shader handles[built_in_count];
    if (!handles[0].id) {
        scene_embed();
        for (size_t i = 0; i < built_in_count; i++) handles[i] = gfx_api->shader_get(built_in_shaders[i].id);
    }
    for (size_t i = 0; shader.id && i < built_in_count; i++)
        if (handles[i].id == shader.id) return &built_in_shaders[i];
    return nullptr;
}

const scene_default_texture *scene_shader_defaults(cog_gfx_shader shader, uint32_t *count) {
    const struct built_in *b = built_in_of(shader);
    *count = b ? b->default_count : 0;
    return b ? b->defaults : nullptr;
}

// Debug's variant made with TEXT, 0 until asked for. The main thread's.
static cog_gfx_shader debug_text;

cog_gfx_shader scene_debug_text_shader(void) {
    if (!debug_text.id)
        debug_text = gfx_api->shader_create(core_api->new_resource_id(), debug_wgsl, (const char *[]){"TEXT"}, 1);
    return debug_text;
}

void scene_debug_text_shader_drop(void) {
    gfx_api->shader_destroy(debug_text);
    debug_text = (cog_gfx_shader){};
}

// "cog:materials/default": "cog:shaders/lit", opaque.
static void load_default_material(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_material_make(res, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit")},
                          "cog:materials/default");
}

void scene_embed(void) {
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!embedded) {
        // Its WGSL sources first, through the registry's gfx, ahead of every shader including them: a game's own
        // shader including them is created after scene's first call.
        gfx_api->embed_wgsl("cog:wgsl/scene", scene_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/lighting", lighting_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/shadows", scene_get_shadows_wgsl());
        gfx_api->embed_wgsl("cog:wgsl/material", material_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/moved", moved_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/packed_normal", packed_normal_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/morph", morph_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/skin", skin_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/face_camera", face_camera_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/fade", fade_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/fog", fog_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/sprite", sprite_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/text", text_wgsl);
        for (size_t i = 0; i < built_in_count; i++)
            core_api->resource_embed(built_in_shaders[i].id, load_shader, (void *)built_in_shaders[i].source);
        core_api->resource_embed("cog:meshes/quad", load_face, (void *)&quad_normal);
        core_api->resource_embed("cog:meshes/plane", load_face, (void *)&plane_normal);
        core_api->resource_embed("cog:meshes/cube", load_cube, nullptr);
        core_api->resource_embed("cog:meshes/sphere", load_sphere, nullptr);
        core_api->resource_embed("cog:materials/default", load_default_material, nullptr);
        // gfx embeds its own at their first get, which a prefab's file naming one does not make: ecs knows its id alone.
        gfx_api->sprite_get("cog:sprites/white");
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}
