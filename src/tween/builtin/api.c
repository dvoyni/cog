// tween's register function and the api it registers (architecture.md, Plugins).

#include "tween/builtin/tween.h"

static const cog_tween_api api = {
    .timeline_create = tween_timeline_create,
    .timeline_destroy = tween_timeline_destroy,
    .timeline_step = tween_timeline_step,
    .timeline_pause = tween_timeline_pause,
    .timeline_resume = tween_timeline_resume,
    .timeline_set_speed = tween_timeline_set_speed,
    .timeline_skip = tween_timeline_skip,
    .timeline_get_now = tween_timeline_get_now,
    .timeline_get_last_end = tween_timeline_get_last_end,
    .timeline_is_idle = tween_timeline_is_idle,
    .timeline_next_marker = tween_timeline_next_marker,
    .path = tween_path,
    .register_easing = tween_register_easing,
    .f32 = tween_f32,
    .vec2 = tween_vec2,
    .vec3 = tween_vec3,
    .vec4 = tween_vec4,
    .color = tween_color,
    .quat = tween_quat,
    .cancel = tween_cancel,
    .get_end = tween_get_end,
    .get_state = tween_get_state,
    .get_float = tween_get_float,
    .get_vec2 = tween_get_vec2,
    .get_vec3 = tween_get_vec3,
    .get_vec4 = tween_get_vec4,
    .get_color = tween_get_color,
    .get_quat = tween_get_quat,
    .mark = tween_mark,
    .unmark = tween_unmark,
    .sequence_make = tween_sequence_make,
    .sequence_float = tween_sequence_float,
    .sequence_vec2 = tween_sequence_vec2,
    .sequence_vec3 = tween_sequence_vec3,
    .sequence_vec4 = tween_sequence_vec4,
    .sequence_color = tween_sequence_color,
    .sequence_quat = tween_sequence_quat,
    .sequence_with_float = tween_sequence_with_float,
    .sequence_with_vec2 = tween_sequence_with_vec2,
    .sequence_with_vec3 = tween_sequence_with_vec3,
    .sequence_with_vec4 = tween_sequence_with_vec4,
    .sequence_with_color = tween_sequence_with_color,
    .sequence_with_quat = tween_sequence_with_quat,
    .sequence_wait = tween_sequence_wait,
    .sequence_mark = tween_sequence_mark,
};

// cog's tween, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_TWEEN_API_VERSION;
    return (void *)&api;
}

void cog_tween_builtin_register(void) {
    cog_api_register(COG_TWEEN_API, construct_api, nullptr);
}
