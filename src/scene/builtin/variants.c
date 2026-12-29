// Shaders' variants (architecture.md, Scene, Materials): a shader compiled once for each set of its flags that what is
// drawn with it has. Only a flag the shader tests counts, as its reflection lists them, so one that tests none is its
// own only variant. gfx makes each of the source it kept, into a handle of scene's own, which no id's reload makes
// again: those of a shader that went, or was made again, go with it, and are made anew as something is next drawn.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// A mesh's attributes, each by its location.
static const char *const attributes[] = {
    [1] = "normal", [2] = "uv", [3] = "tangent", [4] = "color", [5] = "joints", [6] = "weights",
};

// The value a material's alpha cutoff gives a shader's #const: its bits, since a float printed may lose some, and has a
// comma where the game's locale says so.
static const char cutoff_value[] = "ALPHA_CUTOFF_BITS";

// Whether flag is that of what is named name: HAS_ and the name in capitals.
static bool is_flag_for(const char *flag, const char *name) {
    if (strncmp(flag, "HAS_", 4) != 0) return false;
    for (flag += 4; *name; flag++, name++)
        if (*flag != (*name >= 'a' && *name <= 'z' ? *name - 'a' + 'A' : *name)) return false;
    return !*flag;
}

bool scene_shader_tests(const cog_wgsl_reflection *reflection, const char *name) {
    for (uint32_t i = 0; i < reflection->flag_count; i++)
        if (is_flag_for(reflection->flags[i].name, name)) return true;
    return false;
}

// Whether feature gives flag, with a value where flag takes one and without where it does not.
static bool is_feature_for(const cog_wgsl_flag *flag, const char *feature) {
    size_t length = strlen(flag->name);
    return strncmp(feature, flag->name, length) == 0 && feature[length] == (flag->has_value ? '=' : '\0');
}

bool scene_shader_tests_feature(const cog_wgsl_reflection *reflection, const char *feature) {
    for (uint32_t i = 0; i < reflection->flag_count; i++)
        if (is_feature_for(&reflection->flags[i], feature)) return true;
    return false;
}

// The last of traits' features that gives flag, NULL for none.
static const char *find_feature(const scene_variant_traits *traits, const cog_wgsl_flag *flag) {
    for (uint32_t i = traits->feature_count; i-- > 0;)
        if (is_feature_for(flag, traits->features[i])) return traits->features[i];
    return nullptr;
}

// Whether what is drawn, of traits, has flag, but by a feature.
static bool has_flag(const scene_variant_traits *traits, const char *flag) {
    if (traits->alpha_cutoff != 0 && is_flag_for(flag, "alpha_cutoff")) return true;
    for (uint32_t location = 1; location < sizeof attributes / sizeof *attributes; location++)
        if (scene_layout_has_attribute(traits->layout, location) && is_flag_for(flag, attributes[location]))
            return true;
    for (uint32_t i = 0; i < traits->texture_count; i++)
        if (is_flag_for(flag, traits->textures[i])) return true;
    const char *given = traits->given.text, *end = given + traits->given.size;
    for (; given < end; given += strlen(given) + 1)
        if (strcmp(given, flag) == 0) return true;
    return false;
}

// The defines of a variant, one after another, each with its ending zero: all that tells a shader's variants apart.
typedef struct define_list {
    char *text;
    size_t size;
    uint32_t count;
} define_list;

// Those of reflection's flags that traits has, in the order the shader lists them.
static define_list write_defines(const cog_wgsl_reflection *reflection, const scene_variant_traits *traits) {
    size_t room = sizeof "=4294967295u";
    for (uint32_t i = 0; i < reflection->flag_count; i++) room += strlen(reflection->flags[i].name) + 1;
    for (uint32_t i = 0; i < traits->feature_count; i++) room += strlen(traits->features[i]) + 1;
    define_list d = {.text = core_api->alloc(room)};
    for (uint32_t i = 0; i < reflection->flag_count; i++) {
        const cog_wgsl_flag *flag = &reflection->flags[i];
        char *at = d.text + d.size;
        if (traits->alpha_cutoff != 0 && flag->has_value && strcmp(flag->name, cutoff_value) == 0) {
            uint32_t bits;
            memcpy(&bits, &traits->alpha_cutoff, sizeof bits);
            d.size += (size_t)snprintf(at, room - d.size, "%s=%" PRIu32 "u", flag->name, bits) + 1;
        } else {
            const char *define =
                !flag->has_value && has_flag(traits, flag->name) ? flag->name : find_feature(traits, flag);
            if (!define) continue;
            d.size += (size_t)snprintf(at, room - d.size, "%s", define) + 1;
        }
        d.count++;
    }
    return d;
}

// The variants made, each for one shader and one set of defines. The main thread's.
static struct {
    struct variant {
        cog_gfx_shader of;
        const void *made_of; // what of held then: another once its id was loaded again
        define_list defines;
        cog_gfx_shader shader;
    } *items;
    uint32_t count, capacity;
} variants;

// What shader holds, NULL unless it is ready.
static const void *get_ready_object(cog_gfx_shader shader) {
    cog_resource_state state;
    const void *object = core_api->resource_object(shader.id, gfx_resource_type_get(COG_GFX_RESOURCE_SHADER), nullptr,
                                                   &state, nullptr);
    return state == COG_RESOURCE_READY ? object : nullptr;
}

static cog_gfx_shader make_variant(cog_gfx_shader shader, const define_list *d) {
    const char **each = core_api->alloc(d->count * sizeof *each), *at = d->text;
    for (uint32_t i = 0; i < d->count; i++, at += strlen(at) + 1) each[i] = at;
    cog_gfx_shader made = gfx_api->shader_create_variant(core_api->new_resource_id(), shader, each, d->count);
    core_api->free(each);
    return made;
}

cog_gfx_shader scene_variant_get(cog_gfx_shader shader, const scene_variant_traits *traits) {
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(shader);
    if (!reflection || !reflection->flag_count) return shader;
    define_list d = write_defines(reflection, traits);
    cog_gfx_shader found = d.count ? (cog_gfx_shader){} : shader;
    const void *made_of = get_ready_object(shader);
    for (uint32_t i = 0; i < variants.count && !found.id; i++) {
        const struct variant *v = &variants.items[i];
        if (v->made_of == made_of && v->defines.size == d.size && !memcmp(v->defines.text, d.text, d.size))
            found = v->shader;
    }
    if (found.id) {
        core_api->free(d.text);
        return found;
    }
    if (variants.count == variants.capacity) {
        variants.capacity = variants.capacity ? variants.capacity * 2 : 4;
        variants.items = core_api->realloc(variants.items, variants.capacity * sizeof *variants.items);
    }
    cog_gfx_shader made = make_variant(shader, &d);
    variants.items[variants.count++] = (struct variant){shader, made_of, d, made};
    return made;
}

void scene_variants_drop_stale(void) {
    static uint64_t losses;
    bool is_device_lost = gfx_api->lost_since(&losses);
    if (is_device_lost) scene_debug_text_shader_drop();
    uint32_t kept = 0;
    for (uint32_t i = 0; i < variants.count; i++) {
        const struct variant *v = &variants.items[i];
        if (!is_device_lost && get_ready_object(v->of) == v->made_of) {
            variants.items[kept++] = *v;
            continue;
        }
        gfx_api->shader_destroy(v->shader);
        core_api->free(v->defines.text);
    }
    variants.count = kept;
}

bool scene_variants_pending(void) {
    for (uint32_t i = 0; i < variants.count; i++)
        if (gfx_api->shader_get_state(variants.items[i].shader) == COG_RESOURCE_PENDING) return true;
    return false;
}
