// Readbacks' handles, polled, read and closed from any thread (api.md, Readback; architecture.md, Graphics, Readback;
// base.h). The device starts and lands them.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

struct cog_gfx_readback_object {
    uint32_t refs;
    cog_gfx_readback_state state; // PENDING until it lands
    cog_bytes data;               // the rows, tightly packed, once READY; its own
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

// Gives up a reference to readback, under the lock, and lets the lock go: frees readback if it was the last.
static void drop_and_unlock(cog_gfx_readback_object *readback) {
    bool last = --readback->refs == 0;
    core_api->mutex_unlock(&lock);
    if (!last) return;
    core_api->free((void *)readback->data.ptr);
    core_api->free(readback);
}

void cog_gfx_readback_land(cog_gfx_readback_object *readback, cog_bytes data) {
    core_api->mutex_lock(&lock);
    readback->data = data;
    readback->state = data.ptr ? COG_GFX_READBACK_READY : COG_GFX_READBACK_FAILED;
    drop_and_unlock(readback);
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
