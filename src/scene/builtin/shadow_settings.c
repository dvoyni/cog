// The settings of shadows (architecture.md, Scene, Shadows).

#include "scene/builtin/shadows.h"

static const scene_shadow_settings settings = {
    .camera = {.distance = 500, .distance_fade = .1f},
    .sun_edge = {.samples = 3, .spacing = 1},
    .sun_size = 2048,
    .normal_bias = 1,
    .slope_bias = 1,
};

const scene_shadow_settings *scene_get_shadow_settings(void) {
    return &settings;
}
