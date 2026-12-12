// Handle tables: 64-bit ids never reused, stale uses failing the call, and handle 0 ignored (api.md, Handles;
// architecture.md, Resources and Errors).

#include "core/core.h"
#include "cog.h"

#include <inttypes.h>

struct cog_handle_slot {
    void *object;
    uint32_t counter;   // its handle's while live; while free, the next handle's, which no id carries yet
    uint32_t next_free; // while free: the next free slot's index plus 1, or 0 for none
};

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

void cog_handle_fail_stale(const cog_handles *handles, uint64_t id, const char *call) {
    if (!handles->silent) cog_fail_at_call(call, "%s 0x%016" PRIx64 " is stale", handles->name, id);
}

static void fail_stale(const cog_handles *handles, uint64_t id, const char *call) {
    if (call) cog_handle_fail_stale(handles, id, call);
}

// A slot never used before, at the end of the table. Under the table's mutex.
static uint32_t new_slot(cog_handles *handles) {
    if (handles->count == handles->capacity) {
        if (handles->capacity > UINT32_MAX / 2) cog_log(COG_LOG_FATAL, "%s: every handle slot is taken", handles->name);
        uint32_t capacity = handles->capacity ? handles->capacity * 2 : 64;
        cog_handle_slot *slots = cog_realloc(handles->slots, capacity * sizeof *slots);
        handles->slots = slots;
        handles->capacity = capacity;
    }
    handles->slots[handles->count] = (cog_handle_slot){.counter = handles->first_counter};
    return handles->count++;
}

uint64_t cog_handle_make(cog_handles *handles, void *object) {
    cog_mutex_lock(&handles->mutex);
    if (!handles->tag) {
        handles->tag = (uint32_t)cog_atomic_add(&tags_taken, 1) + 1;
        if (handles->tag > 0xff) cog_log(COG_LOG_FATAL, "%s: more handle tables than ids can tell apart", handles->name);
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
    cog_mutex_unlock(&handles->mutex);
    return id;
}

void *cog_handle_get(cog_handles *handles, uint64_t id, const char *call, bool *failed) {
    if (id == 0) {
        if (failed) *failed = true;
        return nullptr;
    }
    cog_mutex_lock(&handles->mutex);
    cog_handle_slot *slot = live_slot(handles, id);
    void *object = slot ? slot->object : nullptr;
    cog_mutex_unlock(&handles->mutex);
    if (failed) *failed = !slot;
    if (!slot) fail_stale(handles, id, call);
    return object;
}

bool cog_handle_put(cog_handles *handles, uint64_t id, void *object, const char *call) {
    if (id == 0) return false;
    cog_mutex_lock(&handles->mutex);
    cog_handle_slot *slot = live_slot(handles, id);
    if (slot) slot->object = object;
    cog_mutex_unlock(&handles->mutex);
    if (!slot) fail_stale(handles, id, call);
    return slot;
}

void *cog_handle_retire(cog_handles *handles, uint64_t id, const char *call) {
    if (id == 0) return nullptr;
    cog_mutex_lock(&handles->mutex);
    cog_handle_slot *slot = live_slot(handles, id);
    void *object = nullptr;
    if (slot) {
        object = slot->object;
        // A slot at its last counter is never freed, so no id comes back.
        *slot = (cog_handle_slot){.counter = slot->counter + 1};
        if (slot->counter <= cog_handle_last_counter) {
            slot->next_free = handles->free;
            handles->free = index_of(id) + 1;
        }
    }
    cog_mutex_unlock(&handles->mutex);
    if (!slot) fail_stale(handles, id, call);
    return object;
}
