// Device loss, shared by every system (api.md, Handles and formats, Tests; architecture.md, Resources, Device loss):
// the resources holding GPU objects of the device, listed while they do, a loss asked for by cog_test_lose_device, and
// what a loss does once the device has been made again: every listed resource lost, the ids holding them requested
// again, and the lost event recorded. Each system's device notices the loss and makes the new device.
//
// The list is the main thread's: resources are made, released and lost there.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"

// The listed entries, a ring through this head.
static cog_gfx_made listed = {.prev = &listed, .next = &listed};

// Whether cog_test_lose_device asked for a loss not yet taken, atomically.
static bool loss_asked;

void cog_gfx_made_add(cog_gfx_made *made, uint64_t handle, void *object, void (*release)(void *object)) {
    *made = (cog_gfx_made){
        .prev = listed.prev, .next = &listed, .handle = handle, .object = object, .release = release};
    listed.prev->next = made;
    listed.prev = made;
}

void cog_gfx_made_remove(cog_gfx_made *made) {
    if (!made->next) return;
    made->prev->next = made->next;
    made->next->prev = made->prev;
    made->prev = made->next = nullptr;
}

void cog_test_lose_device(void) {
    __atomic_store_n(&loss_asked, true, __ATOMIC_RELEASE);
}

bool cog_gfx_loss_asked(void) {
    return __atomic_load_n(&loss_asked, __ATOMIC_ACQUIRE) && __atomic_exchange_n(&loss_asked, false, __ATOMIC_ACQ_REL);
}

void cog_gfx_lose_made(void) {
    while (listed.next != &listed) {
        cog_gfx_made *made = listed.next;
        cog_gfx_made_remove(made);
        made->release(made->object);
        cog_resource_lost(made->handle, made->object);
    }
    cog_resource_reload_lost();
    cog_event_record((cog_event){.kind = COG_EVENT_GFX_LOST});
}
