// Buffers created from any thread, with their initial contents, and uploaded on the main thread (api.md, Buffers;
// architecture.md, Graphics; gfx.h).

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

constexpr uint32_t every_usage =
    COG_GFX_BUFFER_VERTEX | COG_GFX_BUFFER_INDEX | COG_GFX_BUFFER_UNIFORM | COG_GFX_BUFFER_STORAGE | COG_GFX_BUFFER_INDIRECT;

const cog_resource_type cog_gfx_buffer_resource = {.name = "buffer", .destroy = cog_gfx_release};

cog_gfx_buffer cog_gfx_buffer_create(cog_resource res, uint32_t usage, cog_bytes data) {
    if (!res.id) return (cog_gfx_buffer){};
    if (usage & ~every_usage) {
        cog_fail_at_call(__func__, "usage 0x%x has flags no cog_gfx_buffer_usage names", usage);
        return (cog_gfx_buffer){};
    }
    if (!data.size) {
        cog_fail_at_call(__func__, "data.size is 0");
        return (cog_gfx_buffer){};
    }
    cog_gfx_object *buffer = cog_gfx_object_new(COG_GFX_KIND_BUFFER, data.ptr, data.size);
    buffer->usage = usage ? usage : every_usage;
    return (cog_gfx_buffer){cog_gfx_put(res, &cog_gfx_buffer_resource, buffer, __func__)};
}

void cog_gfx_buffer_destroy(cog_gfx_buffer buffer) {
    cog_resource_destroy(buffer.id, &cog_gfx_buffer_resource, __func__);
}
