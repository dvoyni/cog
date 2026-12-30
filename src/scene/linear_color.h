// A colour's channel made linear, as colours reach shaders (architecture.md, Scene, Materials): what scene's builtin
// and the reading of a material's keys share, inline and outside every implementation, so neither brings the other.

#ifndef COG_SCENE_LINEAR_COLOR_H
#define COG_SCENE_LINEAR_COLOR_H

#include <stdint.h>

// An sRGB-encoded channel made linear.
static inline float scene_linear(uint8_t channel) {
    float c = channel / 255.0f;
    return c <= 0.04045f ? c / 12.92f : __builtin_powf((c + 0.055f) / 1.055f, 2.4f);
}

#endif // COG_SCENE_LINEAR_COLOR_H
