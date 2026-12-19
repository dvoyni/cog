// tween's private header: what the rest of tween and its tests read timelines, their stores and what they allocate
// through (architecture.md, Tween).

#ifndef COG_TWEEN_H
#define COG_TWEEN_H

#include "cog.h"

// An override (architecture.md, Tween, Overrides): a float from one value to another over [start, end), eased. One
// in the store's free list holds only its next.
typedef struct tween_override {
    double start, end;
    float from, to;
    uint16_t easing;
    uint32_t next; // the address's next override's index plus 1, in the order scheduled, or the next free one's; 0 for none
} tween_override;

// One slot of a timeline's map of addresses, by open addressing with linear probing: an address's key, the path's hash
// with its holes folded in, and its first override.
typedef struct tween_address {
    uint64_t key;
    uint32_t first; // its first override's index plus 1, or 0 for an empty slot
} tween_address;

// A timeline: its own time, and its overrides kept by address. An address is in the map while it has overrides, so
// one whose overrides have all left is forgotten. The stores only grow, until the timeline is destroyed.
typedef struct tween_timeline {
    double now;   // seconds since it was made, on its own time
    double speed; // what each step's seconds are scaled by
    bool paused;
    tween_address *addresses;
    uint32_t address_capacity; // a power of 2, or 0 before the first override
    uint32_t address_count;
    tween_override *overrides;
    uint32_t override_capacity;
    uint32_t override_count; // the slots ever used, free or not
    uint32_t free;           // the first free override's index plus 1, or 0 for none
} tween_timeline;

// The live timeline a handle holds: NULL for 0, and for a stale one, failing call.
tween_timeline *tween_timeline_get(cog_timeline timeline, const char *call);

// Lets go of every override whose end is at or before the timeline's now: those a read could already show at their end.
void tween_overrides_leave(tween_timeline *timeline);

// Frees the timeline's stores.
void tween_overrides_free(tween_timeline *timeline);

// Whether easing names a curve: one of cog's, or one the game registered.
bool tween_easing_has_curve(uint16_t easing);

// The eased value of progress t, from 0 to 1, by easing, which must name a curve.
double tween_ease(uint16_t easing, double t);

// How many times tween has allocated, for every timeline, since the process began: each store's growth counts once.
uint64_t tween_allocation_count(void);

#endif
