// WGSL reflection through gfx's private header, with no adapter: a table of sources and what each declares. The Go
// engine's reflection tests, at 6986f91c, carried over where they read declarations of the kinds reflected so far.

#include "test.h"

#include "cog.h"
#include "gfx/gfx.h"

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
    }
}

#define CHECK_BINDINGS(r, ...)                                                                                         \
    check_bindings((r), (const expected_binding[]){__VA_ARGS__},                                                       \
                   (uint32_t)(sizeof((const expected_binding[]){__VA_ARGS__}) / sizeof(expected_binding)))

// ---- bindings of each kind

// The Go engine's namedBindingsWGSL, cut to the kinds the slice draws with, a texture_2d_array<f32> in place of its
// i32 one, and its storage buffer read-only.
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
                                     "@group(0) @binding(2) var<storage> counts: array<u32>;\n"
                                     "@group(1) @binding(1) var picture: texture_2d<f32>;\n"
                                     "@group(1) @binding(2) var layers: texture_2d_array<f32>;\n"
                                     "@group(1) @binding(8) var filtering: sampler;\n"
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
                                     "    return expose(textureSample(picture, filtering, vec2f(0.5)));\n"
                                     "}\n";

TEST(each_binding_kind_reflects_to_its_group_binding_name_kind_and_type_in_declaration_order) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    CHECK_BINDINGS(r, {0, 0, "camera", COG_WGSL_UNIFORM, "Camera", COG_WGSL_NO_DIMENSION},
                   {0, 1, "lights", COG_WGSL_STORAGE_READ, "Lights", COG_WGSL_NO_DIMENSION},
                   {0, 2, "counts", COG_WGSL_STORAGE_READ, "array<u32>", COG_WGSL_NO_DIMENSION},
                   {1, 1, "picture", COG_WGSL_TEXTURE, "texture_2d<f32>", COG_WGSL_2D},
                   {1, 2, "layers", COG_WGSL_TEXTURE, "texture_2d_array<f32>", COG_WGSL_2D_ARRAY},
                   {1, 8, "filtering", COG_WGSL_SAMPLER, "sampler", COG_WGSL_NO_DIMENSION});
    CHECK_EQ_UINT(2, r->group_count);
    cog_wgsl_reflection_destroy(r);
}

TEST(a_binding_is_found_by_name) {
    cog_wgsl_reflection *r = reflect(named_bindings);
    const cog_wgsl_binding *found = cog_wgsl_find_binding(r, "layers");
    CHECK(found);
    CHECK_EQ_UINT(1, found->group);
    CHECK_EQ_UINT(2, found->binding);
    CHECK_EQ_INT(COG_WGSL_TEXTURE, found->kind);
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
    CHECK_BINDINGS(r, {0, 3, "tint2", COG_WGSL_UNIFORM, "vec4<f32>", COG_WGSL_NO_DIMENSION});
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

TEST(functions_that_are_not_entry_points_and_compute_ones_are_not_reflected) {
    cog_wgsl_reflection *r = reflect("fn helper(@location(0) x: f32) -> f32 { return x; }\n"
                                     "@compute @workgroup_size(8, 8) fn tally() {}\n"
                                     "@fragment fn fs() -> @location(0) vec4f { return vec4f(helper(1.0)); }\n");
    CHECK_EQ_UINT(1, r->entry_count);
    CHECK_EQ_STR("fs", r->entries[0].name);
    cog_wgsl_reflection_destroy(r);
}

// ---- what leaves the reflection unchanged

TEST(comments_attributes_split_over_lines_and_declarations_in_function_bodies_leave_the_reflection_unchanged) {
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
    CHECK_BINDINGS(r, {0, 0, "camera", COG_WGSL_UNIFORM, "Camera", COG_WGSL_NO_DIMENSION},
                   {0, 1, "lights", COG_WGSL_STORAGE_READ, "Lights", COG_WGSL_NO_DIMENSION},
                   {0, 2, "counts", COG_WGSL_STORAGE_READ, "array<u32>", COG_WGSL_NO_DIMENSION},
                   {1, 1, "picture", COG_WGSL_TEXTURE, "texture_2d<f32>", COG_WGSL_2D},
                   {1, 2, "layers", COG_WGSL_TEXTURE, "texture_2d_array<f32>", COG_WGSL_2D_ARRAY},
                   {1, 8, "filtering", COG_WGSL_SAMPLER, "sampler", COG_WGSL_NO_DIMENSION});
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

TEST(a_binding_of_a_kind_not_reflected_yet_fails_naming_its_line) {
    check_refused("\n@group(0) @binding(0)\nvar shadow: texture_depth_2d;\n", 2,
                  "shadow: var: texture_depth_2d is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var<storage, read_write> counts: array<u32>;\n", 1,
                  "counts: var<storage, read_write>: array<u32> is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var comparing: sampler_comparison;\n", 1,
                  "comparing: var: sampler_comparison is not a binding gfx reflects");
    check_refused("@group(0) @binding(0) var layers: texture_2d<i32>;\n", 1,
                  "layers: var: texture_2d<i32> is not a binding gfx reflects");
}

TEST(a_group_or_binding_that_is_not_an_integer_literal_fails_naming_its_line) {
    check_refused("const G = 1;\n@group(G) @binding(0) var<uniform> tint: vec4f;\n", 2,
                  "@group's argument is not an integer literal");
    check_refused("@group(0)\n@binding()\nvar<uniform> tint: vec4f;\n", 2,
                  "@binding's argument is not an integer literal");
}
