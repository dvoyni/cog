// tween's private header: what the rest of tween and its tests read timelines, their stores and what they allocate
// through (architecture.md, Tween).

#ifndef COG_TWEEN_H
#define COG_TWEEN_H

#include "cog.h"

// An address's value type (architecture.md, Tween, Values), fixed by its first override while it has any.
typedef enum tween_type { TWEEN_FLOAT, TWEEN_VEC2, TWEEN_VEC3, TWEEN_VEC4, TWEEN_COLOR, TWEEN_QUAT } tween_type;

// An override (architecture.md, Tween, Overrides): a value from one end to another over [start, end), eased. Its ends
// fill as many components as its address's type has, the rest 0: a colour's linear, its alpha from 0 to 1, and a
// quaternion's x, y, z and w. One in the store's free list holds only its next.
typedef struct tween_override {
    double start, end;
    cog_vec4 from, to;
    uint16_t easing;
    uint32_t next; // the address's next override's index plus 1, in the order scheduled, or the next free one's; 0 for none
} tween_override;

// One slot of a timeline's map of addresses, by open addressing with linear probing: an address's key, the path's hash
// with its holes folded in, its first override and its overrides' type.
typedef struct tween_address {
    uint64_t key;
    uint32_t first; // its first override's index plus 1, or 0 for an empty slot
    tween_type type;
} tween_address;

// A marker (architecture.md, Tween, Markers): the game's number, due at a moment of the timeline. Its id, which grows
// with each scheduled, orders those due together.
typedef struct tween_marker {
    double at;
    uint64_t value;
    uint64_t id;
    bool due; // brought due by a step, waiting to be drained
} tween_marker;

// A timeline: its own time, its overrides kept by address, and its markers. An address is in the map while it has overrides, so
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
    tween_marker *markers;   // those not yet drained or cancelled, in no order
    uint32_t marker_capacity;
    uint32_t marker_count;
    uint64_t last_marker_id; // the id given last, or 0 before the first marker
} tween_timeline;

// The live timeline a handle holds: NULL for 0, and for a stale one, failing call.
tween_timeline *tween_timeline_get(cog_timeline timeline, const char *call);

// Schedules an override of type on the address holes fill on path, its ends as tween_override keeps them, refusing
// what the address's overrides' type, its length or its easing forbids, failing call; whether it was scheduled.
bool tween_schedule(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, tween_type type,
                    cog_vec4 from, cog_vec4 to, double start, double length, uint16_t easing, const char *call);

// A colour as a colour override keeps its ends: its channels in linear space and its alpha from 0 to 1.
cog_vec4 tween_color_to_linear(cog_color color);

// Lets go of every override whose end is at or before the timeline's now: those a read could already show at their end.
void tween_overrides_leave(tween_timeline *timeline);

// Frees the timeline's stores of overrides.
void tween_overrides_free(tween_timeline *timeline);

// The latest end of the timeline's overrides, or now when that is earlier.
double tween_overrides_last_end(const tween_timeline *timeline);

// Brings due every marker whose time is at or before the timeline's now.
void tween_markers_come_due(tween_timeline *timeline);

// The latest time of the timeline's markers not yet drained, or now when that is earlier.
double tween_markers_last_end(const tween_timeline *timeline);

// Frees the timeline's store of markers.
void tween_markers_free(tween_timeline *timeline);

// Counts one growth of a store toward tween_allocation_count.
void tween_count_allocation(void);

// Whether easing names a curve: one of cog's, or one the game registered.
bool tween_easing_has_curve(uint16_t easing);

// The eased value of progress t, from 0 to 1, by easing, which must name a curve.
double tween_ease(uint16_t easing, double t);

// How many times tween has allocated, for every timeline, since the process began: each store's growth counts once.
uint64_t tween_allocation_count(void);

#endif
