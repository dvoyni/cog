// A number of what something holds, by which it is told from what it held before without keeping that: two that hold the
// same have the same number, and two that do not have, but for a chance in 2^64, another. What a shadow's map shows is
// told so (architecture.md, Scene, Shadows), by scene's builtin, and by mesh_anim and terrain in cog_scene_draw_data's
// versions. Inline and outside every implementation, so none brings another.

#ifndef COG_SCENE_CONTENT_NUMBER_H
#define COG_SCENE_CONTENT_NUMBER_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// number, of what came before, with value after it.
static inline uint64_t scene_mix_number(uint64_t number, uint64_t value) {
    number = (number ^ value) * 0x9e3779b97f4a7c15;
    return number ^ number >> 32;
}

// The same with size bytes after it.
static inline uint64_t scene_mix_bytes(uint64_t number, const void *bytes, size_t size) {
    for (const char *at = bytes; size;) {
        uint64_t value = 0;
        const size_t taken = size < sizeof value ? size : sizeof value;
        memcpy(&value, at, taken);
        number = scene_mix_number(number, value);
        at += taken;
        size -= taken;
    }
    return number;
}

#endif // COG_SCENE_CONTENT_NUMBER_H
