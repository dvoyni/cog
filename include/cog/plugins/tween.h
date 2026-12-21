// cog/plugins/tween.h: tween's api: timelines, tweens, markers and sequences. Transcribed from docs/api.md, tween; a
// change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TWEEN_H
#define COG_PUBLIC_TWEEN_H

#include "core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_timeline { uint64_t id; } cog_timeline;

// Easings: a number naming a curve from t in 0..1 to its eased value. 0 to 255 are cog's: Penner's curves.
enum {
    COG_EASE_LINEAR,
    COG_EASE_QUAD_IN, COG_EASE_QUAD_OUT, COG_EASE_QUAD_IN_OUT,
    COG_EASE_CUBIC_IN, COG_EASE_CUBIC_OUT, COG_EASE_CUBIC_IN_OUT,
    COG_EASE_QUART_IN, COG_EASE_QUART_OUT, COG_EASE_QUART_IN_OUT,
    COG_EASE_QUINT_IN, COG_EASE_QUINT_OUT, COG_EASE_QUINT_IN_OUT,
    COG_EASE_SINE_IN, COG_EASE_SINE_OUT, COG_EASE_SINE_IN_OUT,
    COG_EASE_EXPO_IN, COG_EASE_EXPO_OUT, COG_EASE_EXPO_IN_OUT,
    COG_EASE_CIRC_IN, COG_EASE_CIRC_OUT, COG_EASE_CIRC_IN_OUT,
    COG_EASE_BACK_IN, COG_EASE_BACK_OUT, COG_EASE_BACK_IN_OUT,
    COG_EASE_ELASTIC_IN, COG_EASE_ELASTIC_OUT, COG_EASE_ELASTIC_IN_OUT,
    COG_EASE_BOUNCE_IN, COG_EASE_BOUNCE_OUT, COG_EASE_BOUNCE_IN_OUT,   // 30
};

typedef COG_THREADSAFE float (*cog_easing_fn)(float t);   // called from whatever thread reads or steps

// An address's state, as get_state answers it.
typedef enum cog_tween_state { COG_TWEEN_NONE, COG_TWEEN_PENDING, COG_TWEEN_ACTIVE } cog_tween_state;

// Sequences: a plain struct the game holds, storing nothing in cog; what it places are ordinary overrides and markers,
// scheduled as it places them.
typedef struct cog_tween_sequence {
    cog_timeline timeline;
    double       previous_start;   // the start of what was placed last, or the sequence's start before anything is
    double       end;              // when everything placed so far has ended, the waits after it included
} cog_tween_sequence;

typedef struct cog_tween_api {
    // Timelines: whoever creates one destroys it. Each keeps its own time in seconds, from 0 when made, moved only by
    // its steps: it reads no clock.
    cog_timeline (*timeline_create)(void);
    void (*timeline_destroy)(cog_timeline timeline);   // and everything scheduled on it; its handle goes stale
    void (*timeline_step)(cog_timeline timeline, double seconds);   // advances now by seconds times its speed; nothing while paused
    void (*timeline_pause)(cog_timeline timeline);    // its steps advance nothing and bring no marker due
    void (*timeline_resume)(cog_timeline timeline);   // from where it was
    void (*timeline_set_speed)(cog_timeline timeline, double speed);   // 1 by default; 0 holds time; a negative speed does nothing and logs
    void (*timeline_skip)(cog_timeline timeline);   // now moves to its last end: every override ends and every marker comes due
    double (*timeline_get_now)(cog_timeline timeline);   // the moment every read evaluates at, and an update schedules from
    double (*timeline_get_last_end)(cog_timeline timeline);   // the latest end of an override or due time of a marker not drained, or now when that is earlier
    bool (*timeline_is_idle)(cog_timeline timeline);   // no override active or yet to start, and no marker waiting to come due or to be drained
    // The markers come due, one per call, false when none is left: in time order, those due together in the order
    // scheduled, each once, those a skip passed included. value and due, when not NULL, get its value and when it was due.
    bool (*timeline_next_marker)(cog_timeline timeline, uint64_t *value, double *due);

    // Paths: a path's string names one value of the model, with a hole, "[]", for each index or key on the way, such as
    // "units[].position". cog only hashes it: the same string gives the same number in every run, on every platform.
    // Every call naming an address takes the path's number and its holes, which fill the path's holes in order: an index,
    // an entity, an id of the game's. Nothing checks their count against the string.
    COG_THREADSAFE uint64_t (*path)(const char *path);   // 0 for NULL, logged

    // Easings: a game's curve at a number from 256, for every timeline, before any tween uses it, and not while
    // another thread reads or steps. A number below 256, one registered already, or a NULL curve does nothing and logs.
    void (*register_easing)(uint16_t number, cog_easing_fn easing);

    // Overrides: a tween from one value to another over a span starting at start, absolute on the timeline's time, in
    // the past or the future, with an easing; a hold is one whose two ends are alike, exact under any easing. A length of
    // zero or less, an easing with no curve, or a value type other than the one the address's overrides have does nothing
    // and logs. A colour lerps in linear space, a quaternion slerps the shorter way round. Overrides on one address that
    // overlap blend; each leaves at the first step taken at or past its end, a read until then showing its end.
    void (*f32)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double start, double length, uint16_t easing);
    void (*vec2)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double start, double length, uint16_t easing);
    void (*vec3)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double start, double length, uint16_t easing);
    void (*vec4)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double start, double length, uint16_t easing);
    void (*color)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double start, double length, uint16_t easing);
    void (*quat)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double start, double length, uint16_t easing);
    void (*cancel)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // every override on the address, at once: the next read answers the model's value
    double (*get_end)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // when the address is next free: its last override's end, or now
    cog_tween_state (*get_state)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // ACTIVE while an override plays at now, or is past its end and not yet left, else PENDING while one is yet to start

    // Reads: the address's shown value at the timeline's now, its active overrides blended, or model_value, the model's
    // value handed in, when none is. A read of another type than the address's overrides answers model_value and logs.
    float (*get_float)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float model_value);
    cog_vec2 (*get_vec2)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 model_value);
    cog_vec3 (*get_vec3)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 model_value);
    cog_vec4 (*get_vec4)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 model_value);
    cog_color (*get_color)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color model_value);
    cog_quat (*get_quat)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat model_value);

    // Markers: a number of the game's coming due at the first step reaching at, or at the next step for one at or before
    // now, drained by timeline_next_marker. It keeps its timeline from idle, and counts toward its last end, until
    // drained.
    uint64_t (*mark)(cog_timeline timeline, double at, uint64_t value);   // its id, unique on its timeline; 0 when refused
    void (*unmark)(cog_timeline timeline, uint64_t id);   // one not yet due; an id drained, cancelled or unknown does nothing

    // Sequences: a tween or a marker is placed after everything placed so far, the waits after it included; a with is
    // placed alongside what was placed last, or at the sequence's start when nothing was. One refused, as its call on the
    // timeline would refuse it, places nothing and leaves the sequence as it was.
    cog_tween_sequence (*sequence_make)(cog_timeline timeline, double start);
    void (*sequence_float)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
    void (*sequence_vec2)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
    void (*sequence_vec3)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
    void (*sequence_vec4)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
    void (*sequence_color)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
    void (*sequence_quat)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
    void (*sequence_with_float)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
    void (*sequence_with_vec2)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
    void (*sequence_with_vec3)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
    void (*sequence_with_vec4)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
    void (*sequence_with_color)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
    void (*sequence_with_quat)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
    void (*sequence_wait)(cog_tween_sequence *sequence, double seconds);   // a gap before what is placed next; a negative one does nothing and logs
    uint64_t (*sequence_mark)(cog_tween_sequence *sequence, uint64_t value);   // the marker's id; it has no length, so a with after it starts with it
} cog_tween_api;

#define COG_TWEEN_API         "cog.tween"
#define COG_TWEEN_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_tween_api *cog_tween_api_get(void);   // the registered tween at this header's version, or NULL

// tween's plugin constructor, which cog_plugin_register_builtins registers under COG_TWEEN_API: it replaces current
// with cog's tween. Requires core.
COG_API void *cog_tween_builtin_plugin(const void *current, uint32_t *out_version);

static inline const cog_tween_api *cog_tween_api_get(void) {
    return (const cog_tween_api *)cog_plugin_get(COG_TWEEN_API, COG_TWEEN_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TWEEN_H
