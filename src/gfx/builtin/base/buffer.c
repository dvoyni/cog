// Buffers created from any thread, with their initial contents or zero-filled, and uploaded on the main thread; their
// updates and gets; and destroys, after which the device releases a GPU buffer only once the frame's commands that may
// use it are submitted (api.md, Buffers; architecture.md, Graphics and Resources; base.h).

#include "core/api.h"
#include "gfx/builtin/base/base.h"
#include "cog.h"

#include <inttypes.h>

constexpr uint32_t every_usage =
    COG_GFX_BUFFER_VERTEX | COG_GFX_BUFFER_INDEX | COG_GFX_BUFFER_UNIFORM | COG_GFX_BUFFER_STORAGE | COG_GFX_BUFFER_INDIRECT;

const cog_resource_type cog_gfx_buffer_resource = {.name = "buffer", .destroy = cog_gfx_release};

// A buffer of usage holding data, put into res by put, cog_gfx_put or cog_gfx_put_part.
static cog_gfx_buffer create(cog_resource res, uint32_t usage, cog_bytes data,
                             uint64_t (*put)(cog_resource, const cog_resource_type *, cog_gfx_object *, const char *),
                             const char *call) {
    if (!res.id) return (cog_gfx_buffer){};
    if (usage & ~every_usage) {
        core_api->fail_at_call(call, "usage 0x%x has flags no COG_GFX_BUFFER_* names", usage);
        return (cog_gfx_buffer){};
    }
    if (!data.size) {
        core_api->fail_at_call(call, "data.size is 0");
        return (cog_gfx_buffer){};
    }
    cog_gfx_object *buffer = cog_gfx_object_new(COG_GFX_KIND_BUFFER, data.ptr, data.size);
    buffer->usage = usage ? usage : every_usage;
    buffer->all_usages = !usage;
    return (cog_gfx_buffer){put(res, &cog_gfx_buffer_resource, buffer, call)};
}

cog_gfx_buffer gfx_buffer_create(cog_resource res, uint32_t usage, cog_bytes data) {
    return create(res, usage, data, cog_gfx_put, "gfx_api->buffer_create");
}

cog_gfx_buffer gfx_buffer_create_part(cog_resource res, uint32_t usage, cog_bytes data) {
    return create(res, usage, data, cog_gfx_put_part, "gfx_api->buffer_create_part");
}

void gfx_buffer_update(cog_gfx_buffer buffer, uint64_t offset, cog_bytes data) {
    if (!buffer.id) return;
    if (!data.ptr) {
        core_api->fail_at_call("gfx_api->buffer_update", "data.ptr is NULL");
        return;
    }
    // WebGPU writes buffers 4 bytes at a time.
    if (offset % 4) {
        core_api->fail_at_call("gfx_api->buffer_update", "offset %" PRIu64 " is not a multiple of 4", offset);
        return;
    }
    if (data.size % 4) {
        core_api->fail_at_call("gfx_api->buffer_update", "data.size %zu is not a multiple of 4", data.size);
        return;
    }
    cog_gfx_queue_buffer_update(buffer.id, offset, data, "gfx_api->buffer_update");
}

cog_gfx_buffer gfx_buffer_get(const char *id) {
    return (cog_gfx_buffer){core_api->resource_get(id, &cog_gfx_buffer_resource, "gfx_api->buffer_get", nullptr).id};
}

void gfx_buffer_destroy(cog_gfx_buffer buffer) {
    core_api->resource_destroy(buffer.id, &cog_gfx_buffer_resource, "gfx_api->buffer_destroy");
}
