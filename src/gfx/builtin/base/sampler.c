// Samplers created from any thread with their filters, address mode, comparison and anisotropy, and made on the main
// thread; the embedded "cog:samplers/*"; and the gets (api.md, Samplers and Resources; architecture.md, Graphics and
// Resources; base.h).

#include "core/api.h"
#include "gfx/builtin/base/base.h"
#include "cog.h"

#include <inttypes.h>

const cog_resource_type cog_gfx_sampler_resource = {.name = "sampler", .destroy = cog_gfx_release};

// Whether desc describes a sampler, failing call with why if not.
static bool valid(const char *call, const cog_gfx_sampler_desc *desc) {
    const char *wrong = !desc                                       ? "desc is NULL"
                        : desc->filter > COG_GFX_FILTER_NEAREST     ? "filter is no cog_gfx_filter"
                        : desc->mip_filter > COG_GFX_FILTER_NEAREST ? "mip_filter is no cog_gfx_filter"
                        : desc->address > COG_GFX_ADDRESS_MIRROR    ? "address is no cog_gfx_address"
                        : desc->compare > COG_GFX_COMPARE_ALWAYS    ? "compare is no cog_gfx_compare"
                                                                    : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return false;
    }
    // WebGPU allows anisotropy only with every filter linear.
    if (desc->anisotropy > 1 && (desc->filter != COG_GFX_FILTER_LINEAR || desc->mip_filter != COG_GFX_FILTER_LINEAR)) {
        core_api->fail_at_call(call, "anisotropy %" PRIu32 " needs filter and mip_filter LINEAR", desc->anisotropy);
        return false;
    }
    return true;
}

cog_gfx_sampler gfx_sampler_create(cog_resource res, const cog_gfx_sampler_desc *desc) {
    if (!res.id || !valid("gfx_api->sampler_create", desc)) return (cog_gfx_sampler){};
    cog_gfx_object *sampler = cog_gfx_object_new(COG_GFX_KIND_SAMPLER, nullptr, 0);
    sampler->sampler = *desc;
    return (cog_gfx_sampler){cog_gfx_put(res, &cog_gfx_sampler_resource, sampler, "gfx_api->sampler_create")};
}

cog_gfx_sampler gfx_sampler_get(const char *id) {
    cog_gfx_embed_defaults();
    return (cog_gfx_sampler){core_api->resource_get(id, &cog_gfx_sampler_resource, "gfx_api->sampler_get", nullptr).id};
}

void gfx_sampler_destroy(cog_gfx_sampler sampler) {
    core_api->resource_destroy(sampler.id, &cog_gfx_sampler_resource, "gfx_api->sampler_destroy");
}
