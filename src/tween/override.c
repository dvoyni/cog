// Overrides and reads (architecture.md, Tween, Overrides and Reading): a timeline's overrides kept by address, in a map
// by open addressing whose slots each lead to the address's overrides in the order scheduled, drawn from one store with
// a free list, so once both have grown nothing allocates. A read blends the address's overrides at now, by Go's rule;
// a cancel lets go of them all.

#include "core/core.h"
#include "tween/tween.h"

#include <math.h>

static volatile uint64_t allocations;

uint64_t tween_allocation_count(void) {
    return cog_atomic_load(&allocations);
}

void tween_count_allocation(void) {
    cog_atomic_add(&allocations, 1);
}

// ---- addresses

// The path's hash with its holes folded in, one at a time.
static uint64_t address_key(uint64_t path, const uint64_t *holes, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) path = (path ^ holes[i]) * 0x100000001b3;
    return path;
}

// Where a key's probe starts: the key mixed, since its low bits alone may vary little.
static uint32_t address_home(const tween_timeline *timeline, uint64_t key) {
    return (uint32_t)((key * 0x9e3779b97f4a7c15) >> 32) & (timeline->address_capacity - 1);
}

// The slot holding key, or UINT32_MAX for none.
static uint32_t address_find(const tween_timeline *timeline, uint64_t key) {
    if (!timeline->address_count) return UINT32_MAX;
    uint32_t mask = timeline->address_capacity - 1;
    for (uint32_t slot = address_home(timeline, key); timeline->addresses[slot].first; slot = (slot + 1) & mask)
        if (timeline->addresses[slot].key == key) return slot;
    return UINT32_MAX;
}

// The empty slot key's probe reaches, which must not hold it already.
static uint32_t address_empty_slot(const tween_timeline *timeline, uint64_t key) {
    uint32_t mask = timeline->address_capacity - 1;
    uint32_t slot = address_home(timeline, key);
    while (timeline->addresses[slot].first) slot = (slot + 1) & mask;
    return slot;
}

// Doubles the map when one more address would fill it past three quarters.
static void addresses_reserve_one(tween_timeline *timeline) {
    if ((timeline->address_count + 1) * 4 <= timeline->address_capacity * 3) return;
    tween_address *old = timeline->addresses;
    uint32_t old_capacity = timeline->address_capacity;
    timeline->address_capacity = old_capacity ? old_capacity * 2 : 16;
    timeline->addresses = cog_alloc_zero(timeline->address_capacity * sizeof *timeline->addresses);
    cog_atomic_add(&allocations, 1);
    for (uint32_t i = 0; i < old_capacity; i++)
        if (old[i].first) timeline->addresses[address_empty_slot(timeline, old[i].key)] = old[i];
    cog_free(old);
}

// Empties slot, moving back each address after it whose probe passes the hole, so every probe still reaches its own.
static void address_remove(tween_timeline *timeline, uint32_t slot) {
    uint32_t mask = timeline->address_capacity - 1;
    uint32_t hole = slot;
    for (uint32_t next = (hole + 1) & mask; timeline->addresses[next].first; next = (next + 1) & mask) {
        uint32_t home = address_home(timeline, timeline->addresses[next].key);
        if (((next - home) & mask) >= ((next - hole) & mask)) {
            timeline->addresses[hole] = timeline->addresses[next];
            hole = next;
        }
    }
    timeline->addresses[hole].first = 0;
    timeline->address_count--;
}

// ---- the store of overrides

// A slot for one more override: a free one, or a new one, growing the store when it is full.
static uint32_t override_take(tween_timeline *timeline) {
    if (timeline->free) {
        uint32_t index = timeline->free - 1;
        timeline->free = timeline->overrides[index].next;
        return index;
    }
    if (timeline->override_count == timeline->override_capacity) {
        timeline->override_capacity = timeline->override_capacity ? timeline->override_capacity * 2 : 16;
        timeline->overrides =
            cog_realloc(timeline->overrides, timeline->override_capacity * sizeof *timeline->overrides);
        cog_atomic_add(&allocations, 1);
    }
    return timeline->override_count++;
}

void tween_overrides_leave(tween_timeline *timeline) {
    // A removal may move a later address into this slot, which is then looked at again; one moved from the map's start
    // to its end, past the wrap, is looked at twice, finding nothing more to let go.
    if (!timeline->address_count) return;
    for (uint32_t slot = 0; slot < timeline->address_capacity;) {
        tween_address *address = &timeline->addresses[slot];
        if (!address->first) {
            slot++;
            continue;
        }
        for (uint32_t *link = &address->first; *link;) {
            tween_override *override = &timeline->overrides[*link - 1];
            if (override->end > timeline->now) {
                link = &override->next;
                continue;
            }
            uint32_t index = *link - 1;
            *link = override->next;
            override->next = timeline->free;
            timeline->free = index + 1;
        }
        if (address->first) slot++;
        else address_remove(timeline, slot);
    }
}

double tween_overrides_last_end(const tween_timeline *timeline) {
    double last_end = timeline->now;
    for (uint32_t slot = 0; slot < timeline->address_capacity; slot++)
        for (uint32_t link = timeline->addresses[slot].first; link; link = timeline->overrides[link - 1].next)
            if (timeline->overrides[link - 1].end > last_end) last_end = timeline->overrides[link - 1].end;
    return last_end;
}

void tween_overrides_free(tween_timeline *timeline) {
    cog_free(timeline->addresses);
    cog_free(timeline->overrides);
}

// False for holes NULL with a count, failing call.
static bool holes_given(const uint64_t *holes, uint32_t count, const char *call) {
    if (holes || !count) return true;
    cog_fail_at_call(call, "holes is NULL with a count of %u", count);
    return false;
}

// The slot of the address holes fill on path, or UINT32_MAX for none, and for holes NULL with a count, failing call.
static uint32_t address_slot(const tween_timeline *timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                             const char *call) {
    if (!holes_given(holes, count, call)) return UINT32_MAX;
    return address_find(timeline, address_key(path, holes, count));
}

// ---- floats

void cog_tween_float(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to,
                     double start, double length, uint16_t easing) {
    static const char call[] = "cog_tween_float";
    tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline || !holes_given(holes, count, call)) return;
    if (!(length > 0)) {
        cog_fail_at_call(call, "length %g is not more than 0", length);
        return;
    }
    if (!tween_easing_has_curve(easing)) {
        cog_fail_at_call(call, "easing %u has no curve", easing);
        return;
    }
    uint64_t key = address_key(path, holes, count);
    uint32_t index = override_take(timeline);
    timeline->overrides[index] = (tween_override){
        .start = start, .end = start + length, .from = from, .to = to, .easing = easing};
    uint32_t slot = address_find(timeline, key);
    if (slot == UINT32_MAX) {
        addresses_reserve_one(timeline);
        timeline->addresses[address_empty_slot(timeline, key)] = (tween_address){key, index + 1};
        timeline->address_count++;
        return;
    }
    uint32_t *link = &timeline->addresses[slot].first;
    while (*link) link = &timeline->overrides[*link - 1].next;
    *link = index + 1;
}

// An override's progress through its span at now, 1 at and past its end, as a float as Go's was, so that one a hair
// from its end weighs nothing.
static float override_progress(const tween_override *override, double now) {
    return fminf((float)((now - override->start) / (override->end - override->start)), 1);
}

float cog_tween_get_float(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count,
                          float model_value) {
    static const char call[] = "cog_tween_get_float";
    const tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline) return model_value;
    uint32_t slot = address_slot(timeline, path, holes, count, call);
    if (slot == UINT32_MAX) return model_value;
    // Go's blend, over the overrides started in the order scheduled: each weighs 1 - |2p - 1|, written to keep its
    // precision near its start, and moves the value toward its own by its share of the weight so far. While none
    // weighs anything, the latest start shows; of those starting together, the one scheduled last.
    bool shown = false;
    float value = 0, weight_sum = 0;
    double shown_start = 0;
    for (uint32_t link = timeline->addresses[slot].first; link; link = timeline->overrides[link - 1].next) {
        const tween_override *override = &timeline->overrides[link - 1];
        if (override->start > timeline->now) continue;
        float progress = override_progress(override, timeline->now);
        float weight = 2 * fminf(progress, 1 - progress);
        // In double, as a lone override's was, so a hold stays exact under every easing.
        double eased = tween_ease(override->easing, progress);
        float own = (float)(override->from * (1 - eased) + override->to * eased);
        if (shown && weight_sum != 0) {
            weight_sum += weight;
            value += (own - value) * (weight / weight_sum);
        } else if (!shown || weight > 0 || override->start >= shown_start) {
            shown = true;
            value = own;
            weight_sum = weight;
            shown_start = override->start;
        }
    }
    return shown ? value : model_value;
}

// ---- an address's overrides as a whole

void cog_tween_cancel(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count) {
    static const char call[] = "cog_tween_cancel";
    tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline) return;
    uint32_t slot = address_slot(timeline, path, holes, count, call);
    if (slot == UINT32_MAX) return;
    // Its overrides, linked already, go to the free list's head whole.
    uint32_t *link = &timeline->addresses[slot].first;
    while (*link) link = &timeline->overrides[*link - 1].next;
    *link = timeline->free;
    timeline->free = timeline->addresses[slot].first;
    address_remove(timeline, slot);
}

double cog_tween_get_end(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count) {
    static const char call[] = "cog_tween_get_end";
    const tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline) return 0;
    double end = timeline->now;
    uint32_t slot = address_slot(timeline, path, holes, count, call);
    if (slot == UINT32_MAX) return end;
    for (uint32_t link = timeline->addresses[slot].first; link; link = timeline->overrides[link - 1].next)
        if (timeline->overrides[link - 1].end > end) end = timeline->overrides[link - 1].end;
    return end;
}

cog_tween_state cog_tween_get_state(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count) {
    static const char call[] = "cog_tween_get_state";
    const tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline) return COG_TWEEN_NONE;
    uint32_t slot = address_slot(timeline, path, holes, count, call);
    if (slot == UINT32_MAX) return COG_TWEEN_NONE;
    // An address is in the map while it has overrides, so one not started is pending. One past its end that has not
    // left yet still shows, so it is active.
    for (uint32_t link = timeline->addresses[slot].first; link; link = timeline->overrides[link - 1].next)
        if (timeline->overrides[link - 1].start <= timeline->now) return COG_TWEEN_ACTIVE;
    return COG_TWEEN_PENDING;
}
