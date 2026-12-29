// What a material's features and vars are in the reflection of its shader (architecture.md, Scene, Materials): what
// scene's builtin sets from code and the reading of a material's keys, which tells the line in the file, share. It is
// outside every implementation, and inline, so that neither brings the other.

#ifndef COG_SCENE_MATERIAL_NAMES_H
#define COG_SCENE_MATERIAL_NAMES_H

#include "cog.h"

#include <string.h>

// Whether text is "NAME" or "NAME=VALUE", on one line, as gfx takes a define.
static inline bool scene_is_feature(const char *text) {
    const size_t length = strcspn(text, "=");
    return length && (!text[length] || text[length + 1]) && !strpbrk(text, "\r\n");
}

// Whether feature gives flag, with a value where flag takes one and without where it does not.
static inline bool scene_is_feature_for(const cog_wgsl_flag *flag, const char *feature) {
    const size_t length = strlen(flag->name);
    return strncmp(feature, flag->name, length) == 0 && feature[length] == (flag->has_value ? '=' : '\0');
}

// Whether the source of the shader reflected tests feature: "NAME" in an #if, or "NAME=VALUE" by a #const of that name.
static inline bool scene_shader_tests_feature(const cog_wgsl_reflection *reflection, const char *feature) {
    for (uint32_t i = 0; i < reflection->flag_count; i++)
        if (scene_is_feature_for(&reflection->flags[i], feature)) return true;
    return false;
}

// The field of a uniform of group 1 that is the var name of the shader reflected, the first where several are, which
// is_repeated tells; NULL for none.
static inline const cog_wgsl_field *scene_find_var(const cog_wgsl_reflection *reflection, const char *name,
                                                   bool *is_repeated) {
    const cog_wgsl_field *found = nullptr;
    *is_repeated = false;
    for (uint32_t i = 0; i < reflection->field_count; i++) {
        const cog_wgsl_field *field = &reflection->fields[i];
        if (field->group != 1 || strcmp(field->name, name) != 0) continue;
        *is_repeated = found;
        if (found) break;
        found = field;
    }
    return found;
}

// How many numbers a var holds; 0 for one that is not set by its name.
static inline uint32_t scene_count_var_numbers(const cog_wgsl_field *var) {
    return var->components * (var->count ? var->count : 1);
}

#endif // COG_SCENE_MATERIAL_NAMES_H
