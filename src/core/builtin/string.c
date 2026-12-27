// core_api->string_keep: one copy of each distinct string, kept until the game exits (api.md, Strings kept).

#include "core/builtin/core.h"
#include "core/api.h"
#include "cog.h"

#include <string.h>

typedef struct kept_string {
    char *text; // NULL in a slot with none
    uint64_t hash;
} kept_string;

// Every string kept, in an open-addressed table, a power of two of slots or none.
static struct {
    cog_mutex lock;
    kept_string *slots;
    uint32_t count, capacity;
} kept;

// FNV-1a.
static uint64_t hash_text(const char *text) {
    uint64_t hash = 14695981039346656037ull;
    for (; *text; text++) hash = (hash ^ (unsigned char)*text) * 1099511628211ull;
    return hash;
}

// The slot where text is, or where it would go. Under the lock, the table not full.
static kept_string *find_slot(const char *text, uint64_t hash) {
    for (uint32_t i = (uint32_t)hash;; i++) {
        kept_string *slot = &kept.slots[i & (kept.capacity - 1)];
        if (!slot->text || (slot->hash == hash && strcmp(slot->text, text) == 0)) return slot;
    }
}

// Keeps the table at most three quarters full. Under the lock.
static void grow_slots(void) {
    if ((kept.count + 1) * 4 <= kept.capacity * 3) return;
    kept_string *old = kept.slots;
    uint32_t old_capacity = kept.capacity;
    kept.capacity = old_capacity ? old_capacity * 2 : 64;
    size_t size = kept.capacity * sizeof *kept.slots;
    kept.slots = memset(core_api->alloc(size), 0, size);
    for (uint32_t i = 0; i < old_capacity; i++)
        if (old[i].text) *find_slot(old[i].text, old[i].hash) = old[i];
    core_api->free(old);
}

const char *core_string_keep(const char *text) {
    if (!text) return nullptr;
    uint64_t hash = hash_text(text);
    core_mutex_lock(&kept.lock);
    grow_slots();
    kept_string *slot = find_slot(text, hash);
    if (!slot->text) {
        size_t size = strlen(text) + 1;
        *slot = (kept_string){memcpy(core_api->alloc(size), text, size), hash};
        kept.count++;
    }
    const char *found = slot->text;
    core_mutex_unlock(&kept.lock);
    return found;
}
