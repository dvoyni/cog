// Handle tables' make, put and retire, cog/plugins/core.h having their layout and their get inline: 64-bit ids never reused,
// stale uses failing the call, and handle 0 ignored (api.md, Handles and Handle tables; architecture.md, Resources and
// Errors).

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>

// The tags handed out so far; each table takes the next on its first make.
static alignas(8) volatile uint64_t tags_taken;

static uint32_t index_of(uint64_t id) {
    return (uint32_t)id;
}

static uint32_t tag_of(uint64_t id) {
    return (uint32_t)(id >> 32) & 0xff;
}

static uint32_t counter_of(uint64_t id) {
    return (uint32_t)(id >> 40);
}

// The slot live under id, or NULL. Under the table's mutex.
static cog_handle_slot *live_slot(cog_handles *handles, uint64_t id) {
    if (tag_of(id) != handles->tag || index_of(id) >= handles->count) return nullptr;
    cog_handle_slot *slot = &handles->slots[index_of(id)];
    return slot->counter == counter_of(id) ? slot : nullptr;
}

void core_handle_fail_stale(const cog_handles *handles, uint64_t id, const char *call) {
    if (call && !handles->silent) core_fail_at_call(call, "%s 0x%016" PRIx64 " is stale", handles->name, id);
}

// A slot never used before, at the end of the table. Under the table's mutex.
static uint32_t new_slot(cog_handles *handles) {
    if (handles->count == handles->capacity) {
        if (handles->capacity > UINT32_MAX / 2) core_log(COG_LOG_FATAL, "%s: every handle slot is taken", handles->name);
        uint32_t capacity = handles->capacity ? handles->capacity * 2 : 64;
        cog_handle_slot *slots = core_api->realloc(handles->slots, capacity * sizeof *slots);
        handles->slots = slots;
        handles->capacity = capacity;
    }
    handles->slots[handles->count] = (cog_handle_slot){.counter = handles->first_counter};
    return handles->count++;
}

uint64_t core_handle_make(cog_handles *handles, void *object) {
    core_mutex_lock(&handles->mutex);
    if (!handles->tag) {
        handles->tag = (uint32_t)core_atomic_add(&tags_taken, 1) + 1;
        if (handles->tag > 0xff) core_log(COG_LOG_FATAL, "%s: more handle tables than ids can tell apart", handles->name);
    }
    uint32_t index;
    if (handles->free) {
        index = handles->free - 1;
        handles->free = handles->slots[index].next_free;
    } else {
        index = new_slot(handles);
    }
    cog_handle_slot *slot = &handles->slots[index];
    slot->object = object;
    uint64_t id = (uint64_t)slot->counter << 40 | (uint64_t)handles->tag << 32 | index;
    core_mutex_unlock(&handles->mutex);
    return id;
}

bool core_handle_put(cog_handles *handles, uint64_t id, void *object, const char *call) {
    if (id == 0) return false;
    core_mutex_lock(&handles->mutex);
    cog_handle_slot *slot = live_slot(handles, id);
    if (slot) slot->object = object;
    core_mutex_unlock(&handles->mutex);
    if (!slot) core_handle_fail_stale(handles, id, call);
    return slot;
}

void *core_handle_retire(cog_handles *handles, uint64_t id, const char *call) {
    if (id == 0) return nullptr;
    core_mutex_lock(&handles->mutex);
    cog_handle_slot *slot = live_slot(handles, id);
    void *object = nullptr;
    if (slot) {
        object = slot->object;
        // A slot at its last counter is never freed, so no id comes back.
        *slot = (cog_handle_slot){.counter = slot->counter + 1};
        if (slot->counter <= COG_HANDLE_LAST_COUNTER) {
            slot->next_free = handles->free;
            handles->free = index_of(id) + 1;
        }
    }
    core_mutex_unlock(&handles->mutex);
    if (!slot) core_handle_fail_stale(handles, id, call);
    return object;
}
