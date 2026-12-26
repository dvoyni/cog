// Device loss, shared by every system (api.md, Handles and formats, Tests; architecture.md, Resources, Device loss):
// the resources holding GPU objects of the device, listed while they do, a loss asked for by gfx_api->lose_device, and
// what a loss does once the device has been made again: every listed resource lost, or made again by its release as
// an atlas's pages are, the atlases' sprites to refill marked, the ids holding them requested again, and the lost
// event recorded. Each system's device notices the loss and makes the new device.
//
// The list is the main thread's: resources are made, released and lost there.

#include "core/api.h"
#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"

// The listed entries, a ring through this head.
static cog_gfx_made listed = {.prev = &listed, .next = &listed};

// Whether gfx_api->lose_device asked for a loss not yet taken, atomically.
static bool loss_asked;

// The losses taken so far, atomically: counted once what a loss took reads lost.
static uint64_t losses;

// The lost event's callback, set from any thread under the lock.
static struct {
    cog_mutex lock;
    cog_event_fn fn;
    void *payload;
} lost_event;

void gfx_on_lost(cog_event_fn fn, void *payload) {
    core_api->mutex_lock(&lost_event.lock);
    lost_event.fn = fn;
    lost_event.payload = payload;
    core_api->mutex_unlock(&lost_event.lock);
}

// The lost event, delivered with platform's events to the callback set as it is delivered.
static void deliver_lost(void *) {
    core_api->mutex_lock(&lost_event.lock);
    cog_event_fn fn = lost_event.fn;
    void *payload = lost_event.payload;
    core_api->mutex_unlock(&lost_event.lock);
    if (fn) fn(payload);
}

void cog_gfx_made_add(cog_gfx_made *made, uint64_t handle, void *object, bool (*release)(void *object)) {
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

void cog_gfx_lose_device(void) {
    __atomic_store_n(&loss_asked, true, __ATOMIC_RELEASE);
}

bool cog_gfx_loss_asked(void) {
    return __atomic_load_n(&loss_asked, __ATOMIC_ACQUIRE) && __atomic_exchange_n(&loss_asked, false, __ATOMIC_ACQ_REL);
}

bool cog_gfx_lost_since(uint64_t *seen) {
    uint64_t before = *seen;
    *seen = cog_gfx_losses_get();
    return before != *seen;
}

uint64_t cog_gfx_losses_get(void) {
    return __atomic_load_n(&losses, __ATOMIC_ACQUIRE);
}

void cog_gfx_lose_made(void) {
    // Taken off as a whole first, so what a release makes again on the new device is listed anew, and not released.
    cog_gfx_made losing = {.prev = &losing, .next = &losing};
    if (listed.next != &listed) {
        losing = listed;
        losing.next->prev = losing.prev->next = &losing;
        listed.next = listed.prev = &listed;
    }
    while (losing.next != &losing) {
        cog_gfx_made *made = losing.next;
        cog_gfx_made_remove(made);
        if (made->release(made->object)) core_api->resource_lost(made->handle, made->object);
    }
    cog_gfx_atlases_lose();
    __atomic_add_fetch(&losses, 1, __ATOMIC_RELEASE);
    core_api->resource_reload_lost();
    platform_api->event_record(deliver_lost, nullptr);
}
