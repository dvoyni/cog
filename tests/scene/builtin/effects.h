// What the tests of the variants drawn with shadows and in fog share beside scene_run.h: shaders and materials made of
// a source, a light that asks for shadows, the shader by which a pass drew an entity, the text that a shader is
// compiled from, and the lines of a child counted.

#pragma once

#include "gfx/builtin/base/base.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"

#include "scene_run.h"

#include <string.h>

// The shader by which pass drew entity, 0 where it did not.
static inline uint64_t find_shader_in(const scene_inspected_pass *pass, cog_entity entity) {
    const scene_inspected_draw *draw = find_draw(pass, entity);
    if (!draw) return 0;
    const cog_gfx_pipeline_object *pipeline =
        core_api->resource_object(draw->pipeline.id, &cog_gfx_pipeline_resource, "test", nullptr, nullptr);
    return pipeline->desc.shader.id;
}

// Steps until the variants asked for are ready, then once more, which draws by them.
static inline bool draw_settled(void) {
    return step_until_variants_ready() && platform_api->test_step();
}

static inline cog_gfx_shader make_shader(const char *wgsl) {
    return gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
}

static inline cog_material make_material(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
}

// A light of type that asks for shadows, shown or not.
static inline cog_entity add_asking_light(cog_light_type type, bool is_shown) {
    const cog_transform transform = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    const cog_light light = {.type = type, .range = 1000, .cast_shadows = true};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                               scene_api->visibility_component()},
                       (const void *const[]){&transform, &light, &(cog_visibility){is_shown, 1}}, 3);
}

// How many times output, a child's, has with.
static inline uint32_t count_lines(const char *output, const char *with) {
    uint32_t count = 0;
    for (const char *at = output; (at = strstr(at, with)); at++) count++;
    return count;
}

// The lines that are not blank of the last two texts compiled while gfx's hook is keep_compiled_text, the last one
// first, and the hook that it stands in for, which whoever sets it keeps here.
static char compiled[2][1 << 17];
static typeof(cog_gfx_hooks.shader_compile) compile_shader;

static inline cog_gfx_compiled keep_compiled_text(cog_bytes text, const cog_wgsl_reflection *reflection,
                                                  cog_gfx_shader_gpu **gpu, cog_gfx_refusal *refusal) {
    memcpy(compiled[1], compiled[0], sizeof *compiled);
    char *out = compiled[0];
    for (const char *line = text.ptr, *end = line + text.size; line < end;) {
        const char *next = memchr(line, '\n', (size_t)(end - line));
        next = next ? next + 1 : end;
        if (strspn(line, " \n") < (size_t)(next - line) && out + (next - line) < compiled[0] + sizeof *compiled) {
            memcpy(out, line, (size_t)(next - line));
            out += next - line;
        }
        line = next;
    }
    *out = 0;
    return compile_shader(text, reflection, gpu, refusal);
}

// Cuts from text all from the first begin on, through the first end after it: false where it has none.
static inline bool cut_text(char *text, const char *begin, const char *end) {
    char *at = strstr(text, begin), *last = at ? strstr(at, end) : nullptr;
    if (!last) return false;
    last += strlen(end);
    memmove(at, last, strlen(last) + 1);
    return true;
}
