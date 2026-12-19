// Sequences (architecture.md, Tween, Sequences): Go's builder, a struct the game holds, placing ordinary overrides and
// markers at starts worked out as they are placed. One the timeline refuses places nothing and leaves the sequence
// where it was.

#include "core/core.h"
#include "tween/tween.h"

#include <math.h>

cog_tween_sequence cog_tween_sequence_make(cog_timeline timeline, double start) {
    if (!tween_timeline_get(timeline, "cog_tween_sequence_make")) return (cog_tween_sequence){};
    return (cog_tween_sequence){timeline, start, start};
}

// Places an override at start, the sequence's end or what was placed last's start; what is placed next starts after
// it when it ends last.
static void place(cog_tween_sequence *sequence, double start, uint64_t path, const uint64_t *holes, uint32_t count,
                  tween_type type, cog_vec4 from, cog_vec4 to, double length, uint16_t easing, const char *call) {
    if (!tween_schedule(sequence->timeline, path, holes, count, type, from, to, start, length, easing, call)) return;
    sequence->previous_start = start;
    sequence->end = fmax(sequence->end, start + length);
}

void cog_tween_sequence_float(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                              float from, float to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_FLOAT, (cog_vec4){from}, (cog_vec4){to}, length, easing,
          "cog_tween_sequence_float");
}

void cog_tween_sequence_vec2(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                             cog_vec2 from, cog_vec2 to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_VEC2, (cog_vec4){from.x, from.y}, (cog_vec4){to.x, to.y},
          length, easing, "cog_tween_sequence_vec2");
}

void cog_tween_sequence_vec3(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                             cog_vec3 from, cog_vec3 to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_VEC3, (cog_vec4){from.x, from.y, from.z},
          (cog_vec4){to.x, to.y, to.z}, length, easing, "cog_tween_sequence_vec3");
}

void cog_tween_sequence_vec4(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                             cog_vec4 from, cog_vec4 to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_VEC4, from, to, length, easing, "cog_tween_sequence_vec4");
}

void cog_tween_sequence_color(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                              cog_color from, cog_color to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_COLOR, tween_color_to_linear(from),
          tween_color_to_linear(to), length, easing, "cog_tween_sequence_color");
}

void cog_tween_sequence_quat(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                             cog_quat from, cog_quat to, double length, uint16_t easing) {
    place(sequence, sequence->end, path, holes, count, TWEEN_QUAT, (cog_vec4){from.x, from.y, from.z, from.w},
          (cog_vec4){to.x, to.y, to.z, to.w}, length, easing, "cog_tween_sequence_quat");
}

void cog_tween_sequence_with_float(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                   float from, float to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_FLOAT, (cog_vec4){from}, (cog_vec4){to}, length,
          easing, "cog_tween_sequence_with_float");
}

void cog_tween_sequence_with_vec2(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                  cog_vec2 from, cog_vec2 to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_VEC2, (cog_vec4){from.x, from.y},
          (cog_vec4){to.x, to.y}, length, easing, "cog_tween_sequence_with_vec2");
}

void cog_tween_sequence_with_vec3(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                  cog_vec3 from, cog_vec3 to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_VEC3, (cog_vec4){from.x, from.y, from.z},
          (cog_vec4){to.x, to.y, to.z}, length, easing, "cog_tween_sequence_with_vec3");
}

void cog_tween_sequence_with_vec4(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                  cog_vec4 from, cog_vec4 to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_VEC4, from, to, length, easing,
          "cog_tween_sequence_with_vec4");
}

void cog_tween_sequence_with_color(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                   cog_color from, cog_color to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_COLOR, tween_color_to_linear(from),
          tween_color_to_linear(to), length, easing, "cog_tween_sequence_with_color");
}

void cog_tween_sequence_with_quat(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count,
                                  cog_quat from, cog_quat to, double length, uint16_t easing) {
    place(sequence, sequence->previous_start, path, holes, count, TWEEN_QUAT,
          (cog_vec4){from.x, from.y, from.z, from.w}, (cog_vec4){to.x, to.y, to.z, to.w}, length, easing,
          "cog_tween_sequence_with_quat");
}

void cog_tween_sequence_wait(cog_tween_sequence *sequence, double seconds) {
    if (!(seconds >= 0)) {
        cog_fail_at_call("cog_tween_sequence_wait", "seconds %g is less than 0", seconds);
        return;
    }
    sequence->end += seconds;
}

uint64_t cog_tween_sequence_mark(cog_tween_sequence *sequence, uint64_t value) {
    if (!tween_timeline_get(sequence->timeline, "cog_tween_sequence_mark")) return 0;
    uint64_t id = cog_tween_mark(sequence->timeline, sequence->end, value);
    sequence->previous_start = sequence->end;
    return id;
}
