// Buses: a tree under the master, created and changed from any thread, their calls queued for the mix to apply before
// its next render, in the order they were made; and the gain a bus applies to what is mixed into it (api.md, audio;
// architecture.md, Audio and Errors; base.h). What a bus is in the mix, its node, is the backend's.
//
// A call naming a bus looks it up and queues its change under one lock, as a destroy retires the bus's handle and
// queues itself, so every change to a bus is applied before its destroy frees it. A voice names its bus by handle,
// which the mix looks up as the voice joins it, before applying the buses' calls: a voice whose bus is destroyed by
// then ends, and one on a bus still live is ended by the destroy.

#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

// A bus is destroyed only by the game, so a stale one is a mistake.
static cog_handles buses = {.name = "bus"};

static cog_audio_bus master = {.fade = {.volume = 1, .gain = 1}};

// ---- Calls queued: the mix swaps the two lists under the lock, so callers alone grow them.

typedef enum change_kind { CREATE, DESTROY, VOLUME, PAUSE } change_kind;

typedef struct change {
    cog_audio_bus *bus;
    change_kind kind;
    float value, fade_seconds;
} change;

typedef struct change_list {
    change *items;
    uint32_t count, capacity;
} change_list;

static struct {
    cog_mutex lock; // guards queued, and the handles' lookups and retires that go with its changes
    change_list queued, applying;
} changes;

// Queues c, under the lock.
static void push(change c) {
    change_list *list = &changes.queued;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->items = core_api->realloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = c;
}

// Queues c for the bus id names, unless it is stale, which fails call once the lock is let go.
static void queue(uint64_t id, change c, const char *call) {
    core_api->mutex_lock(&changes.lock);
    c.bus = cog_audio_bus_of(id);
    if (c.bus) push(c);
    core_api->mutex_unlock(&changes.lock);
    if (!c.bus) core_api->handle_fail_stale(&buses, id, call);
}

// ---- The calls.

bool cog_audio_bus_check(uint64_t handle, const char *call) {
    return !handle || cog_handle_get(&buses, handle, call, nullptr);
}

cog_bus audio_bus_create(cog_bus parent) {
    core_api->mutex_lock(&changes.lock);
    cog_audio_bus *above = cog_audio_bus_of(parent.id), *bus = nullptr;
    if (above) {
        bus = core_api->alloc(sizeof *bus);
        *bus = (cog_audio_bus){.parent = above, .fade = {.volume = 1, .gain = 1}};
        bus->handle = core_api->handle_make(&buses, bus);
        push((change){.bus = bus, .kind = CREATE});
    }
    core_api->mutex_unlock(&changes.lock);
    if (!above) core_api->handle_fail_stale(&buses, parent.id, "audio_api->bus_create");
    return (cog_bus){bus ? bus->handle : 0};
}

void audio_bus_destroy(cog_bus bus) {
    if (!bus.id) return;
    core_api->mutex_lock(&changes.lock);
    cog_audio_bus *destroyed = core_api->handle_retire(&buses, bus.id, nullptr);
    if (destroyed) push((change){.bus = destroyed, .kind = DESTROY});
    core_api->mutex_unlock(&changes.lock);
    if (!destroyed) core_api->handle_fail_stale(&buses, bus.id, "audio_api->bus_destroy");
}

void audio_bus_set_volume(cog_bus bus, float volume, float fade_seconds) {
    if (cog_audio_at_least_0(volume, "volume", "audio_api->bus_set_volume") &&
        cog_audio_at_least_0(fade_seconds, "fade_seconds", "audio_api->bus_set_volume"))
        queue(bus.id, (change){.kind = VOLUME, .value = volume, .fade_seconds = fade_seconds},
              "audio_api->bus_set_volume");
}

void audio_bus_set_paused(cog_bus bus, bool paused) {
    queue(bus.id, (change){.kind = PAUSE, .value = paused}, "audio_api->bus_set_paused");
}

cog_audio_bus *cog_audio_bus_of(uint64_t handle) {
    return handle ? cog_handle_get(&buses, handle, nullptr, nullptr) : &master;
}

// ---- The rendering thread's.

// The buses whose creates are applied, the master first once its node is made.
static cog_audio_bus *made;

bool cog_audio_bus_paused(const cog_audio_bus *bus) {
    for (; bus; bus = bus->parent)
        if (bus->paused) return true;
    return false;
}

static void make(cog_audio_bus *bus) {
    cog_audio_hooks.make_bus(bus);
    bus->next = made;
    made = bus;
}

// Ends bus's voices, moves its child buses, as they are, into its parent, and frees it.
static void destroy(cog_audio_bus *bus) {
    cog_audio_hooks.end_voices_on(bus);
    for (cog_audio_bus **at = &made; *at;) {
        cog_audio_bus *other = *at;
        if (other == bus) {
            *at = other->next;
            continue;
        }
        if (other->parent == bus) {
            other->parent = bus->parent;
            cog_audio_hooks.move_bus(other);
        }
        at = &other->next;
    }
    cog_audio_hooks.unmake_bus(bus);
    core_api->free(bus);
}

void cog_audio_buses_apply(uint32_t rate) {
    if (!master.node) make(&master);
    core_api->mutex_lock(&changes.lock);
    change_list applying = changes.queued;
    changes.queued = changes.applying;
    changes.queued.count = 0;
    changes.applying = applying;
    core_api->mutex_unlock(&changes.lock);
    for (uint32_t i = 0; i < applying.count; i++) {
        const change *c = &applying.items[i];
        switch (c->kind) {
        case CREATE: make(c->bus); break;
        case DESTROY: destroy(c->bus); break;
        case VOLUME: cog_audio_fade_to(&c->bus->fade, c->value, c->fade_seconds, rate); break;
        case PAUSE:
            c->bus->paused = c->value;
            cog_audio_hooks.pause_bus(c->bus);
            break;
        }
    }
}

void cog_audio_bus_read(cog_audio_bus *bus, const float *in, float *out, uint32_t frames) {
    for (uint32_t i = 0; i < frames * 2; i += 2) {
        float gain = cog_audio_fade_next(&bus->fade);
        out[i] = in[i] * gain;
        out[i + 1] = in[i + 1] * gain;
    }
}

void cog_audio_buses_stop(void) {
    for (cog_audio_bus *bus = made; bus; bus = bus->next) cog_audio_hooks.unmake_bus(bus);
    made = nullptr;
}
