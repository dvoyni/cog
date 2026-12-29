// WGSL reflection through gfx's private header, with no adapter: a table of sources and what each declares. The Go
// engine's reflection tests, at 6986f91c, carried over where they read declarations.

#include "test.h"

#include "cog.h"
#include "gfx/builtin/gfx.h"

#include <stdio.h>
#include <string.h>

static cog_wgsl_reflection *reflect(const char *text) {
    return cog_wgsl_reflect((cog_bytes){text, strlen(text)});
}

// A binding as the table expects it.
typedef struct expected_binding {
    uint32_t group, binding;
    const char *name;
    cog_wgsl_kind kind;
    const char *type;
    cog_wgsl_dimension dimension;
    cog_wgsl_sample sample;
    bool multisampled;
    cog_wgsl_texel format;
    cog_wgsl_access access;
} expected_binding;

static void check_bindings(const cog_wgsl_reflection *r, const expected_binding *want, uint32_t count) {
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(count, r->binding_count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_wgsl_binding *got = &r->bindings[i];
        CHECK_EQ_STR(want[i].name, got->name);
        CHECK_EQ_UINT(want[i].group, got->group);
        CHECK_EQ_UINT(want[i].binding, got->binding);
        CHECK_EQ_INT(want[i].kind, got->kind);
        CHECK_EQ_STR(want[i].type, got->type);
        CHECK_EQ_INT(want[i].dimension, got->dimension);
        CHECK_EQ_INT(want[i].sample, got->sample);
        CHECK_EQ_INT(want[i].multisampled, got->multisampled);
        CHECK_EQ_INT(want[i].format, got->format);
        CHECK_EQ_INT(want[i].access, got->access);
    }
}

#define CHECK_BINDINGS(r, ...)                                                                                         \
    check_bindings((r), (const expected_binding[]){__VA_ARGS__},                                                       \
                   (uint32_t)(sizeof((const expected_binding[]){__VA_ARGS__}) / sizeof(expected_binding)))

// ---- bindings of each kind

// The Go engine's namedBindingsWGSL, with the dimensions cog's textures have: a texture_2d_array<i32> where it had a
// texture_1d<f32>, and a texture_depth_cube where it had a texture_cube_array<f32>; and more of each kind.
static const char named_bindings[] = "struct Camera {\n"
                                     "    viewProjection: mat4x4f,\n"
                                     "    position: vec3f,\n"
                                     "    exposure: f32,\n"
                                     "}\n"
                                     "\n"
                                     "struct Lights {\n"
                                     "    count: u32,\n"
                                     "    colors: array<vec4f>,\n"
                                     "}\n"
                                     "\n"
                                     "@group(0) @binding(0) var<uniform> camera: Camera;\n"
                                     "@group(0) @binding(1) var<storage, read> lights: Lights;\n"
                                     "@group(0) @binding(2) var<storage, read_write> counts: array<u32>;\n"
                                     "@group(0) @binding(3) var<storage> plain: array<f32>;\n"
                                     "@group(1) @binding(0) var tiles: texture_2d_array<i32>;\n"
                                     "@group(1) @binding(1) var picture: texture_2d<f32>;\n"
                                     "@group(1) @binding(2) var layers: texture_2d_array<f32>;\n"
                                     "@group(1) @binding(3) var sky: texture_cube<f32>;\n"
                                     "@group(1) @binding(4) var shadows: texture_depth_cube;\n"
                                     "@group(1) @binding(5) var volume: texture_3d<u32>;\n"
                                     "@group(1) @binding(6) var samples: texture_multisampled_2d<f32>;\n"
                                     "@group(1) @binding(7) var shadow: texture_depth_2d;\n"
                                     "@group(1) @binding(8) var filtering: sampler;\n"
                                     "@group(1) @binding(9) var comparing: sampler_comparison;\n"
                                     "@group(1) @binding(10) var cascades: texture_depth_2d_array;\n"
                                     "@group(1) @binding(11) var depths: texture_depth_multisampled_2d;\n"
                                     "@group(1) @binding(12) var ids: texture_multisampled_2d<u32>;\n"
                                     "@group(2) @binding(0) var written: texture_storage_2d<rgba8unorm, write>;\n"
                                     "@group(2) @binding(1) var sums: texture_storage_2d_array<r32float, read_write>;\n"
                                     "@group(2) @binding(2) var fog: texture_storage_3d<rgba16float, read>;\n"
                                     "@group(2) @binding(3) var swapped: texture_storage_2d<bgra8unorm, write>;\n"
                                     "\n"
                                     "fn expose(color: vec4f) -> vec4f {\n"
                                     "    return color * camera.exposure;\n"
                                     "}\n"
                                     "\n"
                                     "@vertex\n"
                                     "fn vs(@location(0) position: vec3f) -> @builtin(position) vec4f {\n"
                                     "    return camera.viewProjection * vec4f(position, 1);\n"
                                     "}\n"
                                     "\n"
                                     "@fragment\n"
                                     "fn fs() -> @location(0) vec4f {\n"
                                     "    let lit = textureSampleCompare(shadow, comparing, vec2f(0.5), 0.5);\n"
                                     "    return expose(textureSample(picture, filtering, vec2f(0.5)) * lit);\n"
                                     "}\n"
                                     "\n"
                                     "@compute @workgroup_size(1)\n"
                                     "fn tally() {\n"
                                     "    counts[0] = lights.count + u32(textureLoad(tiles, vec2u(0), 0, 0).r);\n"
                                     "    textureStore(written, vec2u(0), lights.colors[0]);\n"
                                     "}\n";

TEST(each_binding_kind_reflects_to_its_group_binding_name_kind_and_type_in_declaration_order) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    CHECK_BINDINGS(
        r, {0, 0, "camera", COG_WGSL_UNIFORM, "Camera"}, {0, 1, "lights", COG_WGSL_STORAGE_READ, "Lights"},
        {0, 2, "counts", COG_WGSL_STORAGE_READ_WRITE, "array<u32>"},
        {0, 3, "plain", COG_WGSL_STORAGE_READ, "array<f32>"},
        {1, 0, "tiles", COG_WGSL_TEXTURE, "texture_2d_array<i32>", COG_WGSL_2D_ARRAY, COG_WGSL_I32},
        {1, 1, "picture", COG_WGSL_TEXTURE, "texture_2d<f32>", COG_WGSL_2D, COG_WGSL_F32},
        {1, 2, "layers", COG_WGSL_TEXTURE, "texture_2d_array<f32>", COG_WGSL_2D_ARRAY, COG_WGSL_F32},
        {1, 3, "sky", COG_WGSL_TEXTURE, "texture_cube<f32>", COG_WGSL_CUBE, COG_WGSL_F32},
        {1, 4, "shadows", COG_WGSL_TEXTURE, "texture_depth_cube", COG_WGSL_CUBE, COG_WGSL_DEPTH},
        {1, 5, "volume", COG_WGSL_TEXTURE, "texture_3d<u32>", COG_WGSL_3D, COG_WGSL_U32},
        {1, 6, "samples", COG_WGSL_TEXTURE, "texture_multisampled_2d<f32>", COG_WGSL_2D, COG_WGSL_F32, true},
        {1, 7, "shadow", COG_WGSL_TEXTURE, "texture_depth_2d", COG_WGSL_2D, COG_WGSL_DEPTH},
        {1, 8, "filtering", COG_WGSL_SAMPLER, "sampler"},
        {1, 9, "comparing", COG_WGSL_SAMPLER_COMPARISON, "sampler_comparison"},
        {1, 10, "cascades", COG_WGSL_TEXTURE, "texture_depth_2d_array", COG_WGSL_2D_ARRAY, COG_WGSL_DEPTH},
        {1, 11, "depths", COG_WGSL_TEXTURE, "texture_depth_multisampled_2d", COG_WGSL_2D, COG_WGSL_DEPTH, true},
        {1, 12, "ids", COG_WGSL_TEXTURE, "texture_multisampled_2d<u32>", COG_WGSL_2D, COG_WGSL_U32, true},
        {2, 0, "written", COG_WGSL_STORAGE_TEXTURE, "texture_storage_2d<rgba8unorm,write>", COG_WGSL_2D,
         COG_WGSL_NO_SAMPLE, false, COG_WGSL_RGBA8UNORM, COG_WGSL_WRITE},
        {2, 1, "sums", COG_WGSL_STORAGE_TEXTURE, "texture_storage_2d_array<r32float,read_write>", COG_WGSL_2D_ARRAY,
         COG_WGSL_NO_SAMPLE, false, COG_WGSL_R32FLOAT, COG_WGSL_READ_WRITE},
        {2, 2, "fog", COG_WGSL_STORAGE_TEXTURE, "texture_storage_3d<rgba16float,read>", COG_WGSL_3D,
         COG_WGSL_NO_SAMPLE, false, COG_WGSL_RGBA16FLOAT, COG_WGSL_READ},
        {2, 3, "swapped", COG_WGSL_STORAGE_TEXTURE, "texture_storage_2d<bgra8unorm,write>", COG_WGSL_2D,
         COG_WGSL_NO_SAMPLE, false, COG_WGSL_BGRA8UNORM, COG_WGSL_WRITE});
    CHECK_EQ_UINT(3, r->group_count);
    cog_wgsl_reflection_destroy(r);
}

// Each of WGSL's texel formats, as a storage texture's.
TEST(a_storage_texture_reflects_each_of_wgsls_texel_formats) {
    static const char *const names[] = {
        [COG_WGSL_RGBA8UNORM] = "rgba8unorm",
        [COG_WGSL_RGBA8SNORM] = "rgba8snorm",
        [COG_WGSL_RGBA8UINT] = "rgba8uint",
        [COG_WGSL_RGBA8SINT] = "rgba8sint",
        [COG_WGSL_RGBA16UINT] = "rgba16uint",
        [COG_WGSL_RGBA16SINT] = "rgba16sint",
        [COG_WGSL_RGBA16FLOAT] = "rgba16float",
        [COG_WGSL_R32UINT] = "r32uint",
        [COG_WGSL_R32SINT] = "r32sint",
        [COG_WGSL_R32FLOAT] = "r32float",
        [COG_WGSL_RG32UINT] = "rg32uint",
        [COG_WGSL_RG32SINT] = "rg32sint",
        [COG_WGSL_RG32FLOAT] = "rg32float",
        [COG_WGSL_RGBA32UINT] = "rgba32uint",
        [COG_WGSL_RGBA32SINT] = "rgba32sint",
        [COG_WGSL_RGBA32FLOAT] = "rgba32float",
        [COG_WGSL_BGRA8UNORM] = "bgra8unorm",
    };
    for (cog_wgsl_texel format = COG_WGSL_RGBA8UNORM; format <= COG_WGSL_BGRA8UNORM; format++) {
        char text[128];
        snprintf(text, sizeof text, "@group(0) @binding(0) var t: texture_storage_2d<%s, write>;\n", names[format]);
        cog_wgsl_reflection *r = reflect(text);
        CHECK_EQ_PTR(nullptr, r->error);
        CHECK_EQ_INT(format, r->bindings[0].format);
        cog_wgsl_reflection_destroy(r);
    }
}

TEST(only_read_write_storage_buffers_and_storage_textures_with_write_access_are_writable) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    CHECK_EQ_PTR(nullptr, r->error);
    static const char *const writable[] = {"counts", "written", "sums", "swapped"};
    for (uint32_t i = 0; i < r->binding_count; i++) {
        bool want = false;
        for (size_t w = 0; w < sizeof writable / sizeof writable[0]; w++)
            want |= strcmp(writable[w], r->bindings[i].name) == 0;
        test_check(cog_wgsl_writable(&r->bindings[i]) == want, __FILE__, __LINE__, r->bindings[i].name);
    }
    cog_wgsl_reflection_destroy(r);
}

TEST(a_binding_of_every_kind_is_found_by_name_with_its_slot_kind_and_type) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    const cog_wgsl_binding *found = cog_wgsl_find_binding(r, "layers");
    CHECK(found);
    CHECK_EQ_UINT(1, found->group);
    CHECK_EQ_UINT(2, found->binding);
    CHECK_EQ_INT(COG_WGSL_TEXTURE, found->kind);

    found = cog_wgsl_find_binding(r, "counts");
    CHECK(found);
    CHECK_EQ_UINT(0, found->group);
    CHECK_EQ_UINT(2, found->binding);
    CHECK_EQ_INT(COG_WGSL_STORAGE_READ_WRITE, found->kind);
    CHECK_EQ_STR("array<u32>", found->type);

    found = cog_wgsl_find_binding(r, "sums");
    CHECK(found);
    CHECK_EQ_UINT(2, found->group);
    CHECK_EQ_UINT(1, found->binding);
    CHECK_EQ_INT(COG_WGSL_STORAGE_TEXTURE, found->kind);
    CHECK_EQ_STR("texture_storage_2d_array<r32float,read_write>", found->type);
    CHECK_EQ_INT(COG_WGSL_R32FLOAT, found->format);
    CHECK_EQ_INT(COG_WGSL_READ_WRITE, found->access);

    found = cog_wgsl_find_binding(r, "comparing");
    CHECK(found);
    CHECK_EQ_UINT(1, found->group);
    CHECK_EQ_UINT(9, found->binding);
    CHECK_EQ_INT(COG_WGSL_SAMPLER_COMPARISON, found->kind);
    CHECK_EQ_STR("sampler_comparison", found->type);

    CHECK_EQ_PTR(nullptr, cog_wgsl_find_binding(r, "expose"));
    CHECK_EQ_PTR(nullptr, cog_wgsl_find_binding(r, "camera.exposure"));
    CHECK_EQ_PTR(nullptr, cog_wgsl_find_binding(nullptr, "camera"));
    cog_wgsl_reflection_destroy(r);
}

TEST(a_module_with_no_bindings_has_no_groups) {
    cog_wgsl_reflection *r = reflect("@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n");
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(0, r->binding_count);
    CHECK_EQ_UINT(0, r->group_count);
    CHECK_EQ_UINT(1, r->entry_count);
    cog_wgsl_reflection_destroy(r);
}

TEST(the_group_count_runs_to_the_last_group_used) {
    cog_wgsl_reflection *r = reflect("@group(2) @binding(0) var<uniform> tint: vec4f;\n");
    CHECK_EQ_UINT(3, r->group_count);
    cog_wgsl_reflection_destroy(r);
}

TEST(variables_without_group_and_binding_are_not_bindings) {
    cog_wgsl_reflection *r = reflect("var<private> seed: u32;\n"
                                     "var<workgroup> shared: array<f32, 64>;\n"
                                     "const scale = 2.0;\n"
                                     "override tint: f32 = 1.0;\n"
                                     "@group(0) @binding(3u) var<uniform> tint2: vec4<f32>;\n");
    CHECK_BINDINGS(r, {0, 3, "tint2", COG_WGSL_UNIFORM, "vec4<f32>"});
    cog_wgsl_reflection_destroy(r);
}

// ---- entry points

// The Go engine's vertexInputsWGSL: a struct parameter's @location members, a @location parameter, and builtins.
static const char vertex_inputs[] = "struct Corner {\n"
                                    "    @location(0) position: vec2f,\n"
                                    "    @location(1) shade: f32,\n"
                                    "    @builtin(vertex_index) index: u32,\n"
                                    "}\n"
                                    "\n"
                                    "@vertex\n"
                                    "fn corner(corner: Corner, @location(2) layer: i32, "
                                    "@builtin(instance_index) instance: u32) -> @builtin(position) vec4f {\n"
                                    "    return vec4f(corner.position * corner.shade, f32(layer) + f32(corner.index + "
                                    "instance), 1);\n"
                                    "}\n"
                                    "\n"
                                    "@fragment\n"
                                    "fn paint() -> @location(0) vec4f {\n"
                                    "    return vec4f(1);\n"
                                    "}\n";

static void check_input(const cog_wgsl_input *input, uint32_t location, const char *name, const char *type) {
    CHECK_EQ_UINT(location, input->location);
    CHECK_EQ_STR(name, input->name);
    CHECK_EQ_STR(type, input->type);
}

TEST(entry_points_reflect_to_their_stage_and_name_and_a_vertex_ones_location_inputs_struct_members_included) {
    cog_wgsl_reflection *r = reflect(vertex_inputs);
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(2, r->entry_count);
    const cog_wgsl_entry *vertex = &r->entries[0], *fragment = &r->entries[1];
    CHECK_EQ_INT(COG_WGSL_VERTEX, vertex->stage);
    CHECK_EQ_STR("corner", vertex->name);
    CHECK_EQ_UINT(3, vertex->input_count);
    check_input(&vertex->inputs[0], 0, "position", "vec2f");
    check_input(&vertex->inputs[1], 1, "shade", "f32");
    check_input(&vertex->inputs[2], 2, "layer", "i32");
    CHECK_EQ_INT(COG_WGSL_FRAGMENT, fragment->stage);
    CHECK_EQ_STR("paint", fragment->name);
    CHECK_EQ_UINT(0, fragment->input_count);
    cog_wgsl_reflection_destroy(r);
}

TEST(a_struct_declared_after_its_entry_point_still_gives_its_inputs) {
    cog_wgsl_reflection *r = reflect("@vertex fn vs(v: V) -> @builtin(position) vec4f { return v.p; }\n"
                                     "struct V { @location(4) p: vec4<f32>, @location(5) @interpolate(flat) id: u32 }\n");
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(2, r->entries[0].input_count);
    check_input(&r->entries[0].inputs[0], 4, "p", "vec4<f32>");
    check_input(&r->entries[0].inputs[1], 5, "id", "u32");
    cog_wgsl_reflection_destroy(r);
}

TEST(compute_entry_points_reflect_to_their_stage_and_name_beside_vertex_and_fragment_ones) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(3, r->entry_count);
    CHECK_EQ_INT(COG_WGSL_VERTEX, r->entries[0].stage);
    CHECK_EQ_STR("vs", r->entries[0].name);
    CHECK_EQ_INT(COG_WGSL_FRAGMENT, r->entries[1].stage);
    CHECK_EQ_STR("fs", r->entries[1].name);
    CHECK_EQ_INT(COG_WGSL_COMPUTE, r->entries[2].stage);
    CHECK_EQ_STR("tally", r->entries[2].name);
    CHECK_EQ_UINT(0, r->entries[2].input_count);
    cog_wgsl_reflection_destroy(r);
}

TEST(functions_that_are_not_entry_points_are_not_reflected) {
    cog_wgsl_reflection *r = reflect("fn helper(@location(0) x: f32) -> f32 { return x; }\n"
                                     "@workgroup_size(8, 8) @compute\n"
                                     "fn tally(@builtin(global_invocation_id) id: vec3u) {}\n"
                                     "@fragment fn fs() -> @location(0) vec4f { return vec4f(helper(1.0)); }\n");
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(2, r->entry_count);
    CHECK_EQ_INT(COG_WGSL_COMPUTE, r->entries[0].stage);
    CHECK_EQ_STR("tally", r->entries[0].name);
    CHECK_EQ_STR("fs", r->entries[1].name);
    cog_wgsl_reflection_destroy(r);
}

// ---- the fields of uniforms

static void check_fields(const cog_wgsl_reflection *r, const cog_wgsl_field *want, uint32_t count) {
    CHECK_EQ_PTR(nullptr, r->error);
    CHECK_EQ_UINT(count, r->field_count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_wgsl_field *got = &r->fields[i];
        CHECK_EQ_STR(want[i].name, got->name);
        CHECK_EQ_UINT(want[i].group, got->group);
        CHECK_EQ_UINT(want[i].binding, got->binding);
        CHECK_EQ_INT(want[i].scalar, got->scalar);
        CHECK_EQ_UINT(want[i].components, got->components);
        CHECK_EQ_UINT(want[i].offset, got->offset);
        CHECK_EQ_UINT(want[i].count, got->count);
        CHECK_EQ_UINT(want[i].stride, got->stride);
        CHECK_EQ_UINT(want[i].uniform_size, got->uniform_size);
    }
}

#define CHECK_FIELDS(r, ...)                                                                                           \
    check_fields((r), (const cog_wgsl_field[]){__VA_ARGS__},                                                           \
                 (uint32_t)(sizeof((const cog_wgsl_field[]){__VA_ARGS__}) / sizeof(cog_wgsl_field)))

TEST(a_uniform_structs_fields_lie_where_wgsl_puts_them_and_a_matrix_or_a_struct_among_them_is_not_to_be_set) {
    cog_wgsl_reflection *r = reflect("@group(1) @binding(2) var<uniform> material: Material;\n"
                                     "struct Material {\n"
                                     "    a: f32, b: vec3f, c: f32, d: vec2<u32>,\n"
                                     "    e: array<vec4f, 4>, f: mat3x3f, g: i32,\n"
                                     "    @align(32) h: vec3<i32>, @size(32) i: f32,\n"
                                     "    @align(16) inner: Inner, j: u32,\n"
                                     "    k: array<vec3<f32>, 2>, l: array<Inner, 2u>, m: vec2f,\n"
                                     "}\n"
                                     "struct Inner { x: f32, y: vec2f }\n"
                                     "struct Unused { x: f32 }\n"
                                     "@group(1) @binding(3) var<storage> stored: Unused;\n");
    enum { F32 = COG_WGSL_SCALAR_F32, I32 = COG_WGSL_SCALAR_I32, U32 = COG_WGSL_SCALAR_U32 };
    CHECK_FIELDS(r, {1, 2, "a", F32, 1, 0, 0, 0, 352}, {1, 2, "b", F32, 3, 16, 0, 0, 352},
                 {1, 2, "c", F32, 1, 28, 0, 0, 352}, {1, 2, "d", U32, 2, 32, 0, 0, 352},
                 {1, 2, "e", F32, 4, 48, 4, 16, 352}, {1, 2, "f", COG_WGSL_NO_SCALAR, 0, 112, 0, 0, 352},
                 {1, 2, "g", I32, 1, 160, 0, 0, 352}, {1, 2, "h", I32, 3, 192, 0, 0, 352},
                 {1, 2, "i", F32, 1, 204, 0, 0, 352}, {1, 2, "inner", COG_WGSL_NO_SCALAR, 0, 240, 0, 0, 352},
                 {1, 2, "j", U32, 1, 256, 0, 0, 352}, {1, 2, "k", F32, 3, 272, 2, 16, 352},
                 {1, 2, "l", COG_WGSL_NO_SCALAR, 0, 304, 2, 16, 352}, {1, 2, "m", F32, 2, 336, 0, 0, 352});
    cog_wgsl_reflection_destroy(r);
}

TEST(a_uniform_that_is_no_struct_is_one_field_of_its_own_name) {
    cog_wgsl_reflection *r = reflect("@group(0) @binding(0) var<uniform> tint: vec4<f32>;\n"
                                     "@group(0) @binding(1) var<uniform> repeats: array<vec4u, 64>;\n"
                                     "@group(2) @binding(0) var<uniform> view: mat4x4<f32>;\n");
    CHECK_FIELDS(r, {0, 0, "tint", COG_WGSL_SCALAR_F32, 4, 0, 0, 0, 16},
                 {0, 1, "repeats", COG_WGSL_SCALAR_U32, 4, 0, 64, 16, 1024},
                 {2, 0, "view", COG_WGSL_NO_SCALAR, 0, 0, 0, 0, 64});
    cog_wgsl_reflection_destroy(r);
}

static cog_file_state serve_grounds(void *, const char *path, cog_bytes *text) {
    static const char grounds[] = "#const GROUNDS=8\n"
                                  "const ROWS: u32 = (GROUNDS + 3u) / 4u; // rounded up\n"
                                  "alias Row = vec4<Number>;\n"
                                  "alias Number = f32;\n"
                                  "struct Grounds { sharpness: Number, repeat_every: array<Row, ROWS>, last: u32 }\n";
    if (strcmp(path, "grounds.wgsl") != 0) return COG_FILE_NOT_FOUND;
    *text = (cog_bytes){grounds, sizeof grounds - 1};
    return COG_FILE_READY;
}

TEST(an_included_structs_fields_are_given_its_arrays_length_by_a_define) {
    static const char root[] = "#include grounds.wgsl\n@group(1) @binding(0) var<uniform> grounds: Grounds;\n";
    cog_wgsl *w = cog_wgsl_preprocess("root.wgsl", (cog_bytes){root, sizeof root - 1}, (const char *[]){"GROUNDS=12u"},
                                      1, serve_grounds, nullptr);
    CHECK_EQ_PTR(nullptr, w->error);
    cog_wgsl_reflection *r = reflect(w->text);
    CHECK_FIELDS(r, {1, 0, "sharpness", COG_WGSL_SCALAR_F32, 1, 0, 0, 0, 80},
                 {1, 0, "repeat_every", COG_WGSL_SCALAR_F32, 4, 16, 3, 16, 80},
                 {1, 0, "last", COG_WGSL_SCALAR_U32, 1, 64, 0, 0, 80});
    cog_wgsl_reflection_destroy(r);
    cog_wgsl_destroy(w);
}

// A length cog does not work out, and ones no device takes: a struct and constants that hold themselves.
TEST(a_uniform_whose_layout_is_not_worked_out_gives_its_fields_as_ones_not_to_be_set) {
    static const char *const counts[] = {"1u << 2u", "max(2, 3)", "N", "M", "0", "4 / 0", "2.0"};
    for (size_t i = 0; i < sizeof counts / sizeof counts[0]; i++) {
        char text[256];
        snprintf(text, sizeof text,
                 "const N = %s;\nconst M = N;\nstruct S { a: f32, b: array<vec4f, N> }\n"
                 "@group(0) @binding(0) var<uniform> s: S;\n",
                 counts[i]);
        cog_wgsl_reflection *r = reflect(text);
        CHECK_FIELDS(r, {0, 0, "a"}, {0, 0, "b"});
        cog_wgsl_reflection_destroy(r);
    }
    cog_wgsl_reflection *r = reflect("struct S { a: f32, left: S, right: S }\n"
                                     "@group(0) @binding(0) var<uniform> s: S;\n"
                                     "@group(0) @binding(1) var<uniform> many: array<S, 4>;\n");
    CHECK_FIELDS(r, {0, 0, "a"}, {0, 0, "left"}, {0, 0, "right"}, {0, 1, "many"});
    cog_wgsl_reflection_destroy(r);
}

// ---- what leaves the reflection unchanged

TEST(comments_attributes_in_either_order_or_split_over_lines_and_declarations_in_function_bodies_leave_it_unchanged) {
    cog_wgsl_reflection *r = reflect("// @group(5) @binding(5) var<uniform> commented: f32;\n"
                                     "/* a block /* nested @group(6) @binding(6) var hidden: sampler; */\n"
                                     "   still a comment */\n"
                                     "struct Camera { viewProjection: mat4x4f, position: vec3f, exposure: f32 }\n"
                                     "struct Lights { count: u32, colors: array<vec4f> }\n"
                                     "@group(0)\n"
                                     "@binding(0)\n"
                                     "var<uniform>\n"
                                     "    camera // the camera\n"
                                     "    : Camera;\n"
                                     "@group( 0 ) @binding(\n"
                                     "    1,\n"
                                     ") var<storage, /* read only */ read> lights: Lights;\n"
                                     "@group(0) @binding(2) var<storage> counts: array< u32 >;\n"
                                     "@group(1)\n"
                                     "  @binding(1) var picture: texture_2d<f32>;\n"
                                     "@group(1) @binding(2) var layers: texture_2d_array<\n"
                                     "    f32\n"
                                     ">;\n"
                                     "@group(1) @binding(8) var filtering: sampler;\n"
                                     "@binding(9) @group(1) var comparing: sampler_comparison;\n"
                                     "@binding(3)\n"
                                     "@group(0) var<storage,\n"
                                     "    read_write> totals: array<u32>;\n"
                                     "@group(2) @binding(0) var written: texture_storage_2d<\n"
                                     "    r32float, // one channel\n"
                                     "    read_write,\n"
                                     ">;\n"
                                     "@group(2) @binding(1) var shadow: texture_depth_cube;\n"
                                     "fn expose(color: vec4f) -> vec4f {\n"
                                     "    var local: vec4f = color;\n"
                                     "    { let nested = 1.0; }\n"
                                     "    return local * camera.exposure;\n"
                                     "}\n"
                                     "@vertex\n"
                                     "fn vs(\n"
                                     "    @location(0)\n"
                                     "    position: vec3f,\n"
                                     ") -> @builtin(position) vec4f {\n"
                                     "    var<function> inside: f32 = 0.0;\n"
                                     "    return camera.viewProjection * vec4f(position, 1);\n"
                                     "}\n"
                                     "@fragment fn fs() -> @location(0) vec4f {\n"
                                     "    if (1 < 2) { return vec4f(1); }\n"
                                     "    return expose(textureSample(picture, filtering, vec2f(0.5)));\n"
                                     "}\n");
    CHECK_BINDINGS(r, {0, 0, "camera", COG_WGSL_UNIFORM, "Camera"}, {0, 1, "lights", COG_WGSL_STORAGE_READ, "Lights"},
                   {0, 2, "counts", COG_WGSL_STORAGE_READ, "array<u32>"},
                   {1, 1, "picture", COG_WGSL_TEXTURE, "texture_2d<f32>", COG_WGSL_2D, COG_WGSL_F32},
                   {1, 2, "layers", COG_WGSL_TEXTURE, "texture_2d_array<f32>", COG_WGSL_2D_ARRAY, COG_WGSL_F32},
                   {1, 8, "filtering", COG_WGSL_SAMPLER, "sampler"},
                   {1, 9, "comparing", COG_WGSL_SAMPLER_COMPARISON, "sampler_comparison"},
                   {0, 3, "totals", COG_WGSL_STORAGE_READ_WRITE, "array<u32>"},
                   {2, 0, "written", COG_WGSL_STORAGE_TEXTURE, "texture_storage_2d<r32float,read_write,>", COG_WGSL_2D,
                    COG_WGSL_NO_SAMPLE, false, COG_WGSL_R32FLOAT, COG_WGSL_READ_WRITE},
                   {2, 1, "shadow", COG_WGSL_TEXTURE, "texture_depth_cube", COG_WGSL_CUBE, COG_WGSL_DEPTH});
    CHECK_EQ_UINT(2, r->entry_count);
    CHECK_EQ_STR("vs", r->entries[0].name);
    CHECK_EQ_UINT(1, r->entries[0].input_count);
    check_input(&r->entries[0].inputs[0], 0, "position", "vec3f");
    CHECK_EQ_STR("fs", r->entries[1].name);
    cog_wgsl_reflection_destroy(r);
}

// ---- what it cannot read

static void check_refused(const char *text, uint32_t line, const char *error) {
    cog_wgsl_reflection *r = reflect(text);
    CHECK_EQ_STR(error, r->error);
    CHECK_EQ_UINT(line, r->error_line);
    cog_wgsl_reflection_destroy(r);
}

TEST(a_binding_of_a_type_gfx_does_not_reflect_fails_naming_its_line) {
    check_refused("\n@group(0) @binding(0)\nvar line: texture_1d<f32>;\n", 2,
                  "line: var: texture_1d<f32> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var skies: texture_cube_array<f32>;\n", 1,
                  "skies: var: texture_cube_array<f32> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var shadows: texture_depth_cube_array;\n", 1,
                  "shadows: var: texture_depth_cube_array is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var row: texture_storage_1d<r32float, write>;\n", 1,
                  "row: var: texture_storage_1d<r32float,write> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var video: texture_external;\n", 1,
                  "video: var: texture_external is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var halves: texture_2d<f16>;\n", 1,
                  "halves: var: texture_2d<f16> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var depth: texture_depth_2d<f32>;\n", 1,
                  "depth: var: texture_depth_2d<f32> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var bare: texture_2d;\n", 1,
                  "bare: var: texture_2d is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var w: texture_storage_2d<r8unorm, write>;\n", 1,
                  "w: var: texture_storage_2d<r8unorm,write> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var w: texture_storage_2d<r32float>;\n", 1,
                  "w: var: texture_storage_2d<r32float> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var w: texture_storage_2d<r32float, atomic>;\n", 1,
                  "w: var: texture_storage_2d<r32float,atomic> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var<storage, write> counts: array<u32>;\n", 1,
                  "counts: var<storage, write>: array<u32> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var<uniform, read> tint: vec4f;\n", 1,
                  "tint: var<uniform, read>: vec4f is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var<workgroup> shared: array<f32, 64>;\n", 1,
                  "shared: var<workgroup>: array<f32,64> is not a binding gfx reflects");
    check_refused("alias Picture = texture_2d<f32>;\n@group(0) @binding(0) var picture: Picture;\n", 2,
                  "picture: var: Picture is not a binding gfx reflects");
}

TEST(a_group_or_binding_that_is_not_an_integer_literal_fails_naming_its_line) {
    check_refused("const G = 1;\n@group(G) @binding(0) var<uniform> tint: vec4f;\n", 2,
                  "@group's argument is not an integer literal");
    check_refused("@group(0)\n@binding()\nvar<uniform> tint: vec4f;\n", 2,
                  "@binding's argument is not an integer literal");
}
