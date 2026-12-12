// Samplers created from any thread with a filter and an address mode, and made on the main thread, and the gets
// (api.md, Samplers; architecture.md, Graphics and Resources; gfx.h). Comparison and anisotropy are refused until
// they are built.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

const cog_resource_type cog_gfx_sampler_resource = {.name = "sampler", .destroy = cog_gfx_release};

// Whether desc describes a sampler, failing call with why if not.
static bool valid(const char *call, const cog_gfx_sampler_desc *desc) {
    const char *wrong = !desc                                         ? "desc is NULL"
                        : desc->filter > COG_GFX_FILTER_NEAREST       ? "filter is no cog_gfx_filter"
                        : desc->mip_filter > COG_GFX_FILTER_NEAREST   ? "mip_filter is no cog_gfx_filter"
                        : desc->address > COG_GFX_ADDRESS_MIRROR      ? "address is no cog_gfx_address"
                        : desc->compare > COG_GFX_COMPARE_ALWAYS      ? "compare is no cog_gfx_compare"
                        : desc->compare != COG_GFX_COMPARE_DEFAULT    ? "comparison is not supported yet"
                        : desc->anisotropy > 1                        ? "anisotropy is not supported yet"
                                                                      : nullptr;
    if (wrong) cog_fail_at_call(call, "%s", wrong);
    return !wrong;
}

cog_gfx_sampler cog_gfx_sampler_create(cog_resource res, const cog_gfx_sampler_desc *desc) {
    if (!res.id || !valid(__func__, desc)) return (cog_gfx_sampler){};
    cog_gfx_object *sampler = cog_gfx_object_new(COG_GFX_KIND_SAMPLER, nullptr, 0);
    sampler->sampler = *desc;
    return (cog_gfx_sampler){cog_gfx_put(res, &cog_gfx_sampler_resource, sampler, __func__)};
}

cog_gfx_sampler cog_gfx_sampler_get(const char *id) {
    return (cog_gfx_sampler){cog_resource_get(id, &cog_gfx_sampler_resource, __func__, nullptr).id};
}

void cog_gfx_sampler_destroy(cog_gfx_sampler sampler) {
    cog_resource_destroy(sampler.id, &cog_gfx_sampler_resource, __func__);
}
