// Readbacks (api.md, Readback; architecture.md, Graphics, Readback; base.h): the reads of a texture's region and of a
// buffer's range, checked in the render callback before the implementation's hook encodes their copy; and their handles,
// polled, read and closed from any thread. The implementation lands them.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>

struct cog_gfx_readback_object {
    uint32_t refs;
    cog_gfx_readback_state state; // PENDING until it lands
    cog_bytes data;               // the rows, tightly packed, once READY; its own
    cog_size size;                // the pixels', once drawn; {0, 0} for a buffer's and once FAILED
};

static cog_handles readbacks = {.name = "readback"};

// Guards every readback, so a poll or get never reads one its close freed.
static cog_mutex lock;

cog_gfx_readback_object *cog_gfx_readback_start(cog_gfx_readback *handle) {
    cog_gfx_readback_object *readback = core_api->alloc(sizeof *readback);
    *readback = (cog_gfx_readback_object){.state = COG_GFX_READBACK_PENDING, .refs = 2};
    handle->id = core_api->handle_make(&readbacks, readback);
    return readback;
}

// Whether a read may start: in the render callback, outside passes. Fails call if not.
static bool may_read(const char *call) {
    if (!cog_gfx_may_draw(call)) return false;
    if (!cog_gfx_in_pass()) return true;
    core_api->fail_at_call(call, "valid only outside passes: end the pass first");
    return false;
}

cog_gfx_readback gfx_read_texture(cog_gfx_texture handle, const cog_gfx_texture_region *region) {
    static const char call[] = "gfx_api->read_texture";
    if (!handle.id || !may_read(call)) return (cog_gfx_readback){};
    cog_resource_state state;
    const cog_gfx_object *texture = core_api->resource_object(handle.id, &cog_gfx_texture_resource, call, &state, nullptr);
    if (!texture) return (cog_gfx_readback){};
    // Refused by its shape, known from its create, whether it is ready yet or not.
    cog_gfx_read_plan plan;
    char why[256];
    if (!cog_gfx_read_resolve(&texture->texture, region, &plan, why, sizeof why)) {
        core_api->fail_at_call(call, "%s", why);
        return (cog_gfx_readback){};
    }
    if (state != COG_RESOURCE_READY || !texture->gpu) return (cog_gfx_readback){};
    cog_gfx_readback readback;
    cog_gfx_readback_object *object = cog_gfx_readback_start(&readback);
    cog_gfx_readback_set_size(object, plan.region.size);
    cog_gfx_hooks.encode_texture_read(texture, &plan, object, call);
    return readback;
}

cog_gfx_readback gfx_read_buffer(cog_gfx_buffer handle, uint64_t offset, uint64_t size) {
    static const char call[] = "gfx_api->read_buffer";
    if (!handle.id || !may_read(call)) return (cog_gfx_readback){};
    if (offset % 4 || size % 4 || !size) {
        core_api->fail_at_call(call,
                     "a range of %" PRIu64 " bytes at %" PRIu64 ": both must be multiples of 4, the size above 0",
                     size, offset);
        return (cog_gfx_readback){};
    }
    cog_resource_state state;
    const cog_gfx_object *buffer = core_api->resource_object(handle.id, &cog_gfx_buffer_resource, call, &state, nullptr);
    if (!buffer) return (cog_gfx_readback){};
    if (offset > buffer->size || size > buffer->size - offset) {
        core_api->fail_at_call(call, "a range of %" PRIu64 " bytes at %" PRIu64 " runs past the buffer's %zu", size, offset,
                     buffer->size);
        return (cog_gfx_readback){};
    }
    if (state != COG_RESOURCE_READY || !buffer->gpu) return (cog_gfx_readback){};
    cog_gfx_readback readback;
    cog_gfx_hooks.encode_buffer_read(buffer, offset, size, cog_gfx_readback_start(&readback), call);
    return readback;
}

// Gives up a reference to readback, under the lock, and lets the lock go: frees readback if it was the last.
static void drop_and_unlock(cog_gfx_readback_object *readback) {
    bool last = --readback->refs == 0;
    core_api->mutex_unlock(&lock);
    if (!last) return;
    core_api->free((void *)readback->data.ptr);
    core_api->free(readback);
}

void cog_gfx_readback_set_size(cog_gfx_readback_object *readback, cog_size size) {
    core_api->mutex_lock(&lock);
    COG_ASSERT(readback->state == COG_GFX_READBACK_PENDING);
    readback->size = size;
    core_api->mutex_unlock(&lock);
}

void cog_gfx_readback_land(cog_gfx_readback_object *readback, cog_bytes data) {
    core_api->mutex_lock(&lock);
    readback->data = data;
    if (!data.ptr) readback->size = (cog_size){};
    readback->state = data.ptr ? COG_GFX_READBACK_READY : COG_GFX_READBACK_FAILED;
    drop_and_unlock(readback);
}

bool cog_gfx_readback_is_closed(cog_gfx_readback_object *readback) {
    core_api->mutex_lock(&lock);
    bool closed = readback->refs == 1;
    core_api->mutex_unlock(&lock);
    return closed;
}

// The readback handle holds, under the lock, or NULL with the lock let go, failing call for a stale handle.
static cog_gfx_readback_object *lock_readback(cog_gfx_readback handle, const char *call) {
    core_api->mutex_lock(&lock);
    cog_gfx_readback_object *readback = cog_handle_get(&readbacks, handle.id, nullptr, nullptr);
    if (readback) return readback;
    core_api->mutex_unlock(&lock);
    if (handle.id) core_api->handle_fail_stale(&readbacks, handle.id, call);
    return nullptr;
}

cog_gfx_readback_state gfx_readback_poll(cog_gfx_readback handle) {
    cog_gfx_readback_object *readback = lock_readback(handle, "gfx_api->readback_poll");
    if (!readback) return COG_GFX_READBACK_FAILED;
    cog_gfx_readback_state state = readback->state;
    core_api->mutex_unlock(&lock);
    return state;
}

cog_bytes gfx_readback_get_data(cog_gfx_readback handle) {
    cog_gfx_readback_object *readback = lock_readback(handle, "gfx_api->readback_get_data");
    if (!readback) return (cog_bytes){};
    cog_bytes data = readback->data;
    core_api->mutex_unlock(&lock);
    return data;
}

cog_size gfx_readback_get_size(cog_gfx_readback handle) {
    cog_gfx_readback_object *readback = lock_readback(handle, "gfx_api->readback_get_size");
    if (!readback) return (cog_size){};
    cog_size size = readback->size;
    core_api->mutex_unlock(&lock);
    return size;
}

void gfx_readback_close(cog_gfx_readback handle) {
    core_api->mutex_lock(&lock);
    cog_gfx_readback_object *readback = core_api->handle_retire(&readbacks, handle.id, nullptr);
    if (readback) {
        drop_and_unlock(readback);
        return;
    }
    core_api->mutex_unlock(&lock);
    if (handle.id) core_api->handle_fail_stale(&readbacks, handle.id, "gfx_api->readback_close");
}
