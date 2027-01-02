// Whether the render callback runs; and the pass begun in it, its attachments checked before anything is encoded, their
// textures held while the implementation's hooks encode it, and the rectangles drawn in it checked (api.md, Passes and
// Drawing; architecture.md, Graphics, Passes and drawing; base.h), on the main thread.

#include "core/api.h"
#include "gfx/builtin/base/base.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>

// The main thread's, from acquiring a target to presenting it: while the render callback runs.
static thread_local bool is_rendering;

bool cog_gfx_rendering(void) {
    return is_rendering;
}

void cog_gfx_set_rendering(bool rendering) {
    is_rendering = rendering;
}

bool cog_gfx_may_draw(const char *call) {
    if (is_rendering) return true;
    core_api->fail_at_call(call, "valid only inside the render callback");
    return false;
}

// What one colour sample of format costs in WebGPU's maxColorAttachmentBytesPerSample, and where in it it starts.
typedef struct sample_cost {
    uint32_t bytes, alignment;
} sample_cost;

static sample_cost cost_of(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8: return (sample_cost){1, 1};
    case COG_GFX_FORMAT_RG8: return (sample_cost){2, 1};
    case COG_GFX_FORMAT_R16F: return (sample_cost){2, 2};
    case COG_GFX_FORMAT_RG16F: return (sample_cost){4, 2};
    case COG_GFX_FORMAT_R32F:
    case COG_GFX_FORMAT_R32U: return (sample_cost){4, 4};
    case COG_GFX_FORMAT_RGBA16F: return (sample_cost){8, 2};
    case COG_GFX_FORMAT_RGB10A2:
    case COG_GFX_FORMAT_RG32F: return (sample_cost){8, 4};
    case COG_GFX_FORMAT_RGBA32F: return (sample_cost){16, 4};
    default: return (sample_cost){8, 1}; // RGBA8, BGRA8 and their sRGB formats
    }
}

// WebGPU's default maxColorAttachmentBytesPerSample, which the device keeps.
constexpr uint32_t bytes_per_sample = 32;

// Whether a multisampled texture of format resolves: not the 32-bit float and integer formats.
static bool resolvable(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R32F:
    case COG_GFX_FORMAT_RG32F:
    case COG_GFX_FORMAT_RGBA32F:
    case COG_GFX_FORMAT_R32U: return false;
    default: return true;
    }
}

// The attachment's name in messages: "pass->color[1]" or "pass->depth".
static void name_of(int index, char name[24]) {
    if (index < cog_gfx_depth_attached)
        snprintf(name, 24, "pass->color[%d]", index);
    else
        snprintf(name, 24, "pass->depth");
}

// Whether mip and layer are inside shape, failing call naming what if not.
static bool in_range(const cog_gfx_texture_shape *shape, uint32_t mip, uint32_t layer, const char *what,
                     const char *call) {
    if (mip >= shape->mips) {
        core_api->fail_at_call(call, "%s.mip %" PRIu32 " is past the texture's %" PRIu32 " mips", what, mip, shape->mips);
        return false;
    }
    uint32_t layers = cog_gfx_mip_layers(shape, mip);
    if (layer >= layers) {
        core_api->fail_at_call(call, "%s.layer %" PRIu32 " is past the %" PRIu32 " %s of mip %" PRIu32, what, layer, layers,
                         shape->type == COG_GFX_TEXTURE_3D ? "slices" : "layers", mip);
        return false;
    }
    return true;
}

// Resolves the attachment at index, cog_gfx_depth_attached for the depth one, into *at: false, failing call, for one
// that cannot be.
static bool attach(const cog_gfx_attachment *given, int index, cog_gfx_attached *at, const char *call) {
    char what[24];
    name_of(index, what);
    const cog_gfx_texture_shape *shape = &at->texture->texture;
    const char *format = cog_gfx_format_name(shape->format);
    bool depth = cog_gfx_format_layout_of(shape->format).depth;
    if (!shape->render_target) {
        core_api->fail_at_call(call, "%s.texture was not created with render_target", what);
        return false;
    }
    if (depth != (index == cog_gfx_depth_attached)) {
        core_api->fail_at_call(call, "%s.texture is %s, %s", what, format,
                         depth ? "a depth format: attach it as pass->depth" : "not a depth format");
        return false;
    }
    if (index == cog_gfx_depth_attached && (given->clear.x < 0 || given->clear.x > 1)) {
        core_api->fail_at_call(call, "pass->depth.clear.x is %g, outside 0 to 1", (double)given->clear.x);
        return false;
    }
    if (!given->resolve.id) return in_range(shape, at->mip, at->layer, what, call);
    if (index == cog_gfx_depth_attached) {
        core_api->fail_at_call(call, "pass->depth.resolve is set: depth is never resolved");
        return false;
    }
    if (shape->samples == 1) {
        core_api->fail_at_call(call, "%s.resolve is set, but the texture is not multisampled", what);
        return false;
    }
    if (!resolvable(shape->format)) {
        core_api->fail_at_call(call, "%s.texture is %s, which no texture resolves from", what, format);
        return false;
    }
    at->resolve = cog_gfx_texture_ready(given->resolve, call);
    if (!at->resolve) return false;
    const cog_gfx_texture_shape *into = &at->resolve->texture;
    char where[40];
    snprintf(where, sizeof where, "%s.resolve", what);
    if (!into->render_target) {
        core_api->fail_at_call(call, "%s was not created with render_target", where);
        return false;
    }
    if (into->samples != 1 || into->type == COG_GFX_TEXTURE_3D) {
        core_api->fail_at_call(call, "%s is %s, which nothing resolves into", where,
                         into->samples != 1 ? "multisampled" : "a 3D texture");
        return false;
    }
    if (into->format != shape->format) {
        core_api->fail_at_call(call, "%s is %s, the texture %s", where, cog_gfx_format_name(into->format), format);
        return false;
    }
    // The mip and layer are where in the resolve texture it lands.
    if (!in_range(into, at->mip, at->layer, where, call)) return false;
    cog_size from = cog_gfx_mip_size(shape, 0), to = cog_gfx_mip_size(into, at->mip);
    if (from.w != to.w || from.h != to.h) {
        core_api->fail_at_call(call, "%s is {%" PRId32 ", %" PRId32 "} at mip %" PRIu32 ", the texture {%" PRId32 ", %" PRId32
                               "}",
                         where, to.w, to.h, at->mip, from.w, from.h);
        return false;
    }
    return true;
}

// A mip and layer of a texture a pass writes: an attachment's, or a resolve's.
typedef struct written {
    const cog_gfx_object *texture;
    uint32_t mip, layer;
    char name[32];
} written;

// Whether no two of plan's attachments and resolves write one mip and layer of one texture, failing call if two do.
static bool apart(const cog_gfx_pass_plan *plan, const char *call) {
    written all[9];
    int count = 0;
    for (int i = 0; i < 5; i++) {
        const cog_gfx_attached *at = &plan->attached[i];
        if (!at->texture) continue;
        written *w = &all[count++];
        // A multisampled attachment writes its only mip and layer, and its resolve the ones given.
        *w = (written){at->texture, at->resolve ? 0 : at->mip, at->resolve ? 0 : at->layer};
        name_of(i, w->name);
        if (!at->resolve) continue;
        written *r = &all[count++];
        *r = (written){at->resolve, at->mip, at->layer};
        snprintf(r->name, sizeof r->name, "%s.resolve", w->name);
    }
    for (int i = 0; i < count; i++)
        for (int j = 0; j < i; j++)
            if (all[i].texture == all[j].texture && all[i].mip == all[j].mip && all[i].layer == all[j].layer) {
                core_api->fail_at_call(call, "%s renders into the mip and layer %s does", all[i].name, all[j].name);
                return false;
            }
    return true;
}

bool cog_gfx_pass_check(const cog_gfx_pass *pass, cog_gfx_pass_plan *plan, const char *call) {
    *plan = (cog_gfx_pass_plan){};
    if (!pass) {
        core_api->fail_at_call(call, "pass is NULL");
        return false;
    }
    int first = -1;
    uint32_t bytes = 0;
    for (int i = 0; i < 5; i++) {
        const cog_gfx_attachment *given = i < cog_gfx_depth_attached ? &pass->color[i] : &pass->depth;
        if (!given->texture.id) continue;
        cog_gfx_attached *at = &plan->attached[i];
        *at = (cog_gfx_attached){.mip = given->mip, .layer = given->layer, .keep = given->keep, .clear = given->clear, .discard = given->discard};
        // One not ready yet makes the pass draw nothing, silently; a stale one failed the call.
        at->texture = cog_gfx_texture_ready(given->texture, call);
        if (!at->texture || !attach(given, i, at, call)) return false;
        const cog_gfx_texture_shape *shape = &at->texture->texture;
        // A multisampled texture has one mip and one layer.
        cog_size size = cog_gfx_mip_size(shape, at->resolve ? 0 : at->mip);
        if (first < 0) {
            first = i;
            plan->size = size;
            plan->targets.samples = shape->samples;
        } else if (size.w != plan->size.w || size.h != plan->size.h || shape->samples != plan->targets.samples) {
            char what[24], other[24];
            name_of(i, what);
            name_of(first, other);
            if (shape->samples != plan->targets.samples)
                core_api->fail_at_call(call, "%s has %" PRIu32 " samples, %s %" PRIu32, what, shape->samples, other,
                                 plan->targets.samples);
            else
                core_api->fail_at_call(call, "%s is {%" PRId32 ", %" PRId32 "}, %s {%" PRId32 ", %" PRId32 "}", what, size.w,
                                 size.h, other, plan->size.w, plan->size.h);
            return false;
        }
        if (i == cog_gfx_depth_attached) {
            plan->targets.depth = shape->format;
            continue;
        }
        plan->targets.color[i] = shape->format;
        sample_cost cost = cost_of(shape->format);
        bytes = (bytes + cost.alignment - 1) / cost.alignment * cost.alignment + cost.bytes;
        if (bytes > bytes_per_sample) {
            core_api->fail_at_call(call, "the colour attachments take %" PRIu32 " bytes a sample to pass->color[%d], more "
                                   "than WebGPU's %" PRIu32,
                             bytes, i, bytes_per_sample);
            return false;
        }
    }
    // One with no attachment draws nothing, silently.
    return first >= 0 && apart(plan, call);
}

bool cog_gfx_rect_inside(cog_rect rect, cog_size size, const char *call) {
    if (rect.w >= 0 && rect.h >= 0 && rect.x >= 0 && rect.y >= 0 && rect.x + rect.w <= (float)size.w &&
        rect.y + rect.h <= (float)size.h)
        return true;
    core_api->fail_at_call(call, "rect {%g, %g, %g, %g} is not inside the pass's {%" PRId32 ", %" PRId32 "} target",
                     (double)rect.x, (double)rect.y, (double)rect.w, (double)rect.h, size.w, size.h);
    return false;
}

// ---- The pass begun

static struct {
    bool begun;
    bool encoded;           // not one refused, or whose textures are not ready, which draws nothing
    cog_gfx_pass_plan plan; // what it draws into while encoded, its textures held
} begun_pass;

bool cog_gfx_in_pass(void) {
    return begun_pass.begun;
}

bool cog_gfx_is_pass_encoded(void) {
    return begun_pass.encoded;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return begun_pass.plan.targets;
}

cog_size cog_gfx_pass_size(void) {
    return begun_pass.plan.size;
}

bool cog_gfx_pass_renders_into(const cog_gfx_object *texture) {
    if (!texture) return false;
    for (int i = 0; i < 5; i++) {
        const cog_gfx_attached *at = &begun_pass.plan.attached[i];
        if (at->texture == texture || at->resolve == texture) return true;
    }
    return false;
}

// Holds plan's textures while its pass is encoded, or, if not hold, lets them go.
static void hold_textures(const cog_gfx_pass_plan *plan, bool hold) {
    for (int i = 0; i < 5; i++) {
        cog_gfx_object *objects[] = {plan->attached[i].texture, plan->attached[i].resolve};
        for (int j = 0; j < 2; j++) {
            if (!objects[j]) continue;
            if (hold)
                cog_gfx_object_hold(objects[j]);
            else
                cog_gfx_object_drop(objects[j]);
        }
    }
}

void cog_gfx_end_open_pass(void) {
    cog_gfx_draw_reset();
    begun_pass.begun = false;
    if (!begun_pass.encoded) return;
    cog_gfx_hooks.encode_pass_end();
    begun_pass.encoded = false;
    hold_textures(&begun_pass.plan, false);
    begun_pass.plan = (cog_gfx_pass_plan){};
}

void gfx_pass_begin(const cog_gfx_pass *pass) {
    static cog_kept_metric passes = {"cog.gfx.passes", COG_METRIC_COUNT, false};
    static const char call[] = "gfx_api->pass_begin";
    if (!cog_gfx_may_draw(call)) return;
    if (begun_pass.begun) {
        core_api->fail_at_call(call, "a pass is begun already: end it first");
        return;
    }
    // Refused or not ready, it is begun still, drawing nothing until it ends.
    begun_pass.begun = true;
    cog_gfx_pass_plan plan;
    if (!cog_gfx_pass_check(pass, &plan, call)) return;
    hold_textures(&plan, true);
    begun_pass.plan = plan;
    begun_pass.encoded = true;
    cog_gfx_hooks.encode_pass_begin(&plan);
    metric_count(&passes, 1);
}

void gfx_pass_end(void) {
    static const char call[] = "gfx_api->pass_end";
    if (!cog_gfx_may_draw(call)) return;
    if (!begun_pass.begun) {
        core_api->fail_at_call(call, "no pass is begun");
        return;
    }
    cog_gfx_end_open_pass();
}
