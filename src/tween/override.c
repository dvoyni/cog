// Overrides and reads (architecture.md, Tween, Overrides and Reading): a timeline's overrides kept by address, in a map
// by open addressing whose slots each lead to the address's overrides in the order scheduled, drawn from one store with
// a free list, so once both have grown nothing allocates. A read blends the address's overrides at now, by Go's rule;
// a cancel lets go of them all. An address's overrides are of one value type, which its reads must ask for.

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

// ---- values

static const char *const type_names[] = {"float", "vec2", "vec3", "vec4", "color", "quat"};

// An sRGB-encoded channel made linear, as gfx makes a colour wherever it reaches a shader.
static float color_linear(uint8_t channel) {
    double encoded = channel / 255.0;
    return (float)(encoded <= 0.04045 ? encoded / 12.92 : pow((encoded + 0.055) / 1.055, 2.4));
}

// A channel from 0 to 1 as a byte, rounded and clamped.
static uint8_t color_byte(double channel) {
    return (uint8_t)fmin(fmax(round(channel * 255), 0), 255);
}

// A linear channel encoded back to sRGB, so each of the 256 comes back as it went in.
static uint8_t color_srgb(float linear) {
    return color_byte(linear <= 0.0031308f ? linear * 12.92 : 1.055 * pow(linear, 1 / 2.4) - 0.055);
}

static cog_vec4 color_to_linear(cog_color color) {
    return (cog_vec4){color_linear(color.r), color_linear(color.g), color_linear(color.b), color.a / 255.0f};
}

static cog_color color_from_linear(cog_vec4 value) {
    return (cog_color){color_srgb(value.x), color_srgb(value.y), color_srgb(value.z), color_byte(value.w)};
}

// a and b lerped by t component by component, in double, so a hold stays exact under every easing.
static cog_vec4 vector_lerp(cog_vec4 a, cog_vec4 b, double t) {
    return (cog_vec4){(float)(a.x * (1 - t) + b.x * t), (float)(a.y * (1 - t) + b.y * t),
                      (float)(a.z * (1 - t) + b.z * t), (float)(a.w * (1 - t) + b.w * t)};
}

// a slerped toward b by t the shorter way round, as cog_quat_slerp does, but in double, its angle taken whatever their
// lengths and its result left unnormalized: a hold of a quaternion a hair from unit stays exact, and unit ends slerp to
// a unit quaternion all the same.
static cog_vec4 quat_slerp(cog_vec4 a, cog_vec4 b, double t) {
    double dot = (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z + (double)a.w * b.w;
    double lengths = sqrt(((double)a.x * a.x + (double)a.y * a.y + (double)a.z * a.z + (double)a.w * a.w) *
                          ((double)b.x * b.x + (double)b.y * b.y + (double)b.z * b.z + (double)b.w * b.w));
    double b_sign = dot < 0 ? -1 : 1; // q and -q are the same rotation; the nearer is the shorter way
    double angle = lengths > 0 ? acos(fmin(fabs(dot) / lengths, 1)) : 0;
    double a_weight = 1 - t, b_weight = t; // equal rotations lerp, where the sine below would vanish
    if (angle > 0) {
        double sine = sin(angle);
        a_weight = sin((1 - t) * angle) / sine;
        b_weight = sin(t * angle) / sine;
    }
    b_weight *= b_sign;
    return (cog_vec4){(float)(a.x * a_weight + b.x * b_weight), (float)(a.y * a_weight + b.y * b_weight),
                      (float)(a.z * a_weight + b.z * b_weight), (float)(a.w * a_weight + b.w * b_weight)};
}

// Whether the address in slot holds overrides of type, failing call when not.
static bool address_has_type(const tween_timeline *timeline, uint32_t slot, tween_type type, const char *call) {
    if (timeline->addresses[slot].type == type) return true;
    cog_fail_at_call(call, "the address has %s overrides", type_names[timeline->addresses[slot].type]);
    return false;
}

// Schedules an override of type on the address holes fill on path, its ends as tween_override keeps them, refusing
// what the address's overrides' type, its length or its easing forbids, failing call.
static void schedule(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count, tween_type type,
                     cog_vec4 from, cog_vec4 to, double start, double length, uint16_t easing, const char *call) {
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
    uint32_t slot = address_find(timeline, key);
    if (slot != UINT32_MAX && !address_has_type(timeline, slot, type, call)) return;
    uint32_t index = override_take(timeline);
    timeline->overrides[index] = (tween_override){
        .start = start, .end = start + length, .from = from, .to = to, .easing = easing};
    if (slot == UINT32_MAX) {
        addresses_reserve_one(timeline);
        timeline->addresses[address_empty_slot(timeline, key)] = (tween_address){key, index + 1, type};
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

// The shown value of the address holes fill on path, as tween_override keeps its ends, into value; false for none, and
// for an address whose overrides are of another type than type, failing call.
static bool shown_value(cog_timeline handle, uint64_t path, const uint64_t *holes, uint32_t count, tween_type type,
                        const char *call, cog_vec4 *value) {
    const tween_timeline *timeline = tween_timeline_get(handle, call);
    if (!timeline) return false;
    uint32_t slot = address_slot(timeline, path, holes, count, call);
    if (slot == UINT32_MAX || !address_has_type(timeline, slot, type, call)) return false;
    // Go's blend, over the overrides started in the order scheduled: each weighs 1 - |2p - 1|, written to keep its
    // precision near its start, and moves the value toward its own by its share of the weight so far, by the type's
    // lerp. While none weighs anything, the latest start shows; of those starting together, the one scheduled last.
    bool shown = false;
    float weight_sum = 0;
    double shown_start = 0;
    for (uint32_t link = timeline->addresses[slot].first; link; link = timeline->overrides[link - 1].next) {
        const tween_override *override = &timeline->overrides[link - 1];
        if (override->start > timeline->now) continue;
        float progress = override_progress(override, timeline->now);
        float weight = 2 * fminf(progress, 1 - progress);
        double eased = tween_ease(override->easing, progress);
        cog_vec4 own = type == TWEEN_QUAT ? quat_slerp(override->from, override->to, eased)
                                          : vector_lerp(override->from, override->to, eased);
        if (shown && weight_sum != 0) {
            weight_sum += weight;
            float share = weight / weight_sum;
            if (type == TWEEN_QUAT) *value = quat_slerp(*value, own, share);
            else
                *value = (cog_vec4){value->x + (own.x - value->x) * share, value->y + (own.y - value->y) * share,
                                    value->z + (own.z - value->z) * share, value->w + (own.w - value->w) * share};
        } else if (!shown || weight > 0 || override->start >= shown_start) {
            shown = true;
            *value = own;
            weight_sum = weight;
            shown_start = override->start;
        }
    }
    return shown;
}

void cog_tween_float(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to,
                     double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_FLOAT, (cog_vec4){from}, (cog_vec4){to}, start, length, easing,
             "cog_tween_float");
}

void cog_tween_vec2(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from,
                    cog_vec2 to, double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_VEC2, (cog_vec4){from.x, from.y}, (cog_vec4){to.x, to.y}, start,
             length, easing, "cog_tween_vec2");
}

void cog_tween_vec3(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from,
                    cog_vec3 to, double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_VEC3, (cog_vec4){from.x, from.y, from.z}, (cog_vec4){to.x, to.y, to.z},
             start, length, easing, "cog_tween_vec3");
}

void cog_tween_vec4(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from,
                    cog_vec4 to, double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_VEC4, from, to, start, length, easing, "cog_tween_vec4");
}

void cog_tween_color(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from,
                     cog_color to, double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_COLOR, color_to_linear(from), color_to_linear(to), start, length,
             easing, "cog_tween_color");
}

void cog_tween_quat(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from,
                    cog_quat to, double start, double length, uint16_t easing) {
    schedule(timeline, path, holes, count, TWEEN_QUAT, (cog_vec4){from.x, from.y, from.z, from.w},
             (cog_vec4){to.x, to.y, to.z, to.w}, start, length, easing, "cog_tween_quat");
}

float cog_tween_get_float(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                          float model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_FLOAT, "cog_tween_get_float", &value)) return model_value;
    return value.x;
}

cog_vec2 cog_tween_get_vec2(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                            cog_vec2 model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_VEC2, "cog_tween_get_vec2", &value)) return model_value;
    return (cog_vec2){value.x, value.y};
}

cog_vec3 cog_tween_get_vec3(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                            cog_vec3 model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_VEC3, "cog_tween_get_vec3", &value)) return model_value;
    return (cog_vec3){value.x, value.y, value.z};
}

cog_vec4 cog_tween_get_vec4(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                            cog_vec4 model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_VEC4, "cog_tween_get_vec4", &value)) return model_value;
    return value;
}

cog_color cog_tween_get_color(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                              cog_color model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_COLOR, "cog_tween_get_color", &value)) return model_value;
    return color_from_linear(value);
}

cog_quat cog_tween_get_quat(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count,
                            cog_quat model_value) {
    cog_vec4 value;
    if (!shown_value(timeline, path, holes, count, TWEEN_QUAT, "cog_tween_get_quat", &value)) return model_value;
    return (cog_quat){value.x, value.y, value.z, value.w};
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
