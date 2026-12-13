// Scene's embedded resources (api.md, Resources): the WGSL sources "cog:wgsl/scene", "cog:wgsl/sprite" and
// "cog:wgsl/text", registered before main(), so any shader can include them; and the shaders "cog:shaders/unlit",
// "cog:shaders/lit", "cog:shaders/sprite", "cog:shaders/text" and "cog:shaders/clear", the material
// "cog:materials/default", and the meshes "cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube" and
// "cog:meshes/sphere", made once, by the first scene call that may need them, as embedded ids that core keeps loaded
// for good. The WGSL is the files beside this one, in src/scene/wgsl/; until #1558 shades lit, it is unlit's source, so
// the default material draws.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>

static const char scene_wgsl[] = {
#embed "wgsl/scene.wgsl"
    , 0};

static const char unlit_wgsl[] = {
#embed "wgsl/unlit.wgsl"
    , 0};

static const char sprite_wgsl[] = {
#embed "wgsl/sprite.wgsl"
    , 0};

static const char sprite_shader_wgsl[] = {
#embed "wgsl/sprite_shader.wgsl"
    , 0};

static const char text_wgsl[] = {
#embed "wgsl/text.wgsl"
    , 0};

static const char text_shader_wgsl[] = {
#embed "wgsl/text_shader.wgsl"
    , 0};

static const char clear_wgsl[] = {
#embed "wgsl/clear.wgsl"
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

static void load_face(void *normal, cog_resource res, const char *, cog_bytes, bool) {
    vertex vertices[4];
    uint32_t indices[6];
    face((cog_vec3){0, 0, 0}, *(const cog_vec3 *)normal, (cog_vec3){1, 0, 0}, vertices, 0, indices);
    cog_mesh_create(res, built_in_layout, COG_BYTES(vertices), COG_BYTES(indices));
}

// The cube: 1 by 1 by 1, centred, each face its own four corners, facing out; the side faces' tops toward +Y, the top
// face's toward -Z and the bottom face's toward +Z.
static void load_cube(void *, cog_resource res, const char *, cog_bytes, bool) {
    static const cog_vec3 faces[6][2] = {
        {{1, 0, 0}, {0, 0, -1}}, {{-1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {1, 0, 0}},
        {{0, -1, 0}, {1, 0, 0}}, {{0, 0, 1}, {1, 0, 0}},  {{0, 0, -1}, {-1, 0, 0}},
    };
    vertex vertices[24];
    uint32_t indices[36];
    for (uint32_t i = 0; i < 6; i++)
        face(cog_vec3_scale(faces[i][0], 0.5f), faces[i][0], faces[i][1], vertices, i * 4, indices + i * 6);
    cog_mesh_create(res, built_in_layout, COG_BYTES(vertices), COG_BYTES(indices));
}

// The sphere's segments around Y and rings from pole to pole.
constexpr uint32_t segments = 32, rings = 16;
constexpr float pi = 3.14159265358979323846f;

// The sphere: diameter 1, centred, its poles on Y, U around it from -Z toward -X, seen from outside, and V from +Y
// down. A ring of segments + 1 vertices, the first and last at the seam, at each of rings + 1 heights; triangles at the
// poles only where they have area.
static void load_sphere(void *, cog_resource res, const char *, cog_bytes, bool) {
    constexpr uint32_t vertex_count = (rings + 1) * (segments + 1), index_count = segments * (rings - 1) * 6;
    vertex *vertices = cog_alloc(vertex_count * sizeof *vertices);
    uint32_t *indices = cog_alloc(index_count * sizeof *indices), n = 0;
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
    cog_mesh_create(res, built_in_layout, (cog_bytes){vertices, vertex_count * sizeof *vertices},
                    (cog_bytes){indices, n * sizeof *indices});
    cog_free(vertices);
    cog_free(indices);
}

// A built-in shader, its source the payload.
static void load_shader(void *source, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_shader_create(res, source, nullptr, 0);
}

// "cog:materials/default": "cog:shaders/lit", opaque.
static void load_default_material(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_scene_material_create(res, &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/lit")},
                              "cog:materials/default");
}

[[gnu::constructor]] static void embed_wgsl(void) {
    cog_gfx_embed_wgsl("cog:wgsl/scene", scene_wgsl);
    cog_gfx_embed_wgsl("cog:wgsl/sprite", sprite_wgsl);
    cog_gfx_embed_wgsl("cog:wgsl/text", text_wgsl);
}

void cog_scene_embed(void) {
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    cog_mutex_lock(&embedding);
    if (!embedded) {
        cog_resource_embed("cog:shaders/unlit", load_shader, (void *)unlit_wgsl);
        cog_resource_embed("cog:shaders/lit", load_shader, (void *)unlit_wgsl);
        cog_resource_embed("cog:shaders/sprite", load_shader, (void *)sprite_shader_wgsl);
        cog_resource_embed("cog:shaders/text", load_shader, (void *)text_shader_wgsl);
        cog_resource_embed("cog:shaders/clear", load_shader, (void *)clear_wgsl);
        cog_resource_embed("cog:meshes/quad", load_face, (void *)&quad_normal);
        cog_resource_embed("cog:meshes/plane", load_face, (void *)&plane_normal);
        cog_resource_embed("cog:meshes/cube", load_cube, nullptr);
        cog_resource_embed("cog:meshes/sphere", load_sphere, nullptr);
        cog_resource_embed("cog:materials/default", load_default_material, nullptr);
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    cog_mutex_unlock(&embedding);
}
