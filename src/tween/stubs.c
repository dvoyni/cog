// tween's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Timelines
void cog_timeline_skip(cog_timeline) {}
double cog_timeline_get_last_end(cog_timeline) { return 0; }
bool cog_timeline_is_idle(cog_timeline) { return false; }
bool cog_timeline_next_marker(cog_timeline, uint64_t *, double *) { return false; }

// Easings
void cog_tween_register_easing(uint16_t, cog_easing_fn) {}

// Overrides
void cog_tween_float(cog_timeline, uint64_t, const uint64_t *, uint32_t, float, float, double, double, uint16_t) {}
void cog_tween_vec2(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec2, cog_vec2, double, double, uint16_t) {}
void cog_tween_vec3(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec3, cog_vec3, double, double, uint16_t) {}
void cog_tween_vec4(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec4, cog_vec4, double, double, uint16_t) {}
void cog_tween_color(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_color, cog_color, double, double, uint16_t) {}
void cog_tween_quat(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_quat, cog_quat, double, double, uint16_t) {}
void cog_tween_cancel(cog_timeline, uint64_t, const uint64_t *, uint32_t) {}
double cog_tween_get_end(cog_timeline, uint64_t, const uint64_t *, uint32_t) { return 0; }
cog_tween_state cog_tween_get_state(cog_timeline, uint64_t, const uint64_t *, uint32_t) { return COG_TWEEN_NONE; }

// Reads
float cog_tween_get_float(cog_timeline, uint64_t, const uint64_t *, uint32_t, float) { return 0; }
cog_vec2 cog_tween_get_vec2(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec2) { return (cog_vec2){}; }
cog_vec3 cog_tween_get_vec3(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec3) { return (cog_vec3){}; }
cog_vec4 cog_tween_get_vec4(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_vec4) { return (cog_vec4){}; }
cog_color cog_tween_get_color(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_color) { return (cog_color){}; }
cog_quat cog_tween_get_quat(cog_timeline, uint64_t, const uint64_t *, uint32_t, cog_quat) { return (cog_quat){}; }

// Markers
uint64_t cog_tween_mark(cog_timeline, double, uint64_t) { return 0; }
void cog_tween_unmark(cog_timeline, uint64_t) {}

// Sequences
cog_tween_sequence cog_tween_sequence_make(cog_timeline, double) { return (cog_tween_sequence){}; }
void cog_tween_sequence_float(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, float, float, double, uint16_t) {}
void cog_tween_sequence_vec2(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec2, cog_vec2, double, uint16_t) {}
void cog_tween_sequence_vec3(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec3, cog_vec3, double, uint16_t) {}
void cog_tween_sequence_vec4(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec4, cog_vec4, double, uint16_t) {}
void cog_tween_sequence_color(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_color, cog_color, double, uint16_t) {}
void cog_tween_sequence_quat(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_quat, cog_quat, double, uint16_t) {}
void cog_tween_sequence_with_float(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, float, float, double, uint16_t) {}
void cog_tween_sequence_with_vec2(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec2, cog_vec2, double, uint16_t) {}
void cog_tween_sequence_with_vec3(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec3, cog_vec3, double, uint16_t) {}
void cog_tween_sequence_with_vec4(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_vec4, cog_vec4, double, uint16_t) {}
void cog_tween_sequence_with_color(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_color, cog_color, double, uint16_t) {}
void cog_tween_sequence_with_quat(cog_tween_sequence *, uint64_t, const uint64_t *, uint32_t, cog_quat, cog_quat, double, uint16_t) {}
void cog_tween_sequence_wait(cog_tween_sequence *, double) {}
uint64_t cog_tween_sequence_mark(cog_tween_sequence *, uint64_t) { return 0; }
