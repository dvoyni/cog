// The reading of a material's keys (material_form.h).

#include "scene/material_form.h"
#include "core/api.h"
#include "ecs/api.h"
#include "scene/linear_color.h"
#include "scene/material_names.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr int most_name_bytes = 64; // of a name of the file's that a message shows

// How many of a name's bytes a message shows.
static int get_shown_size(cog_json_string name) {
    return name.size < (size_t)most_name_bytes ? (int)name.size : most_name_bytes;
}

// Warns of what in stands at, with its line.
[[gnu::format(printf, 3, 4)]] static void warn(const scene_material_form *form, const cog_json *in, const char *fmt,
                                               ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    core_api->log(COG_LOG_WARN, "\"%s\": line %" PRIu32 ": %s", form->file, cog_json_get_line(in), text);
}

// A copy of string, its escapes read.
static const char *copy_text(const scene_material_form *form, cog_json *in, cog_json_string string) {
    char *text = core_api->resource_alloc(form->res, string.size + 1);
    cog_json_copy_string(in, string, text, string.size + 1);
    return text;
}

// ---- its keys

static void read_shader(cog_json *in, scene_material_form *form) {
    form->shader = copy_text(form, in, cog_json_read_string(in));
    form->shader_line = cog_json_get_line(in);
}

static void read_features(cog_json *in, scene_material_form *form) {
    form->features_place = *in;
    cog_json_skip(in);
}

static void read_vars(cog_json *in, scene_material_form *form) {
    form->vars_place = *in;
    cog_json_skip(in);
}

// Reads the value of key, one of count names, and gives its place among them; a NULL one is not to be written.
static uint32_t read_name(cog_json *in, const char *key, const char *const *names, uint32_t count) {
    const cog_json_string name = cog_json_read_string(in);
    for (uint32_t i = 0; i < count; i++)
        if (names[i] && cog_json_is_equal(name, names[i])) return i;
    cog_json_fail(in, "%s has no value \"%.*s\"", key, get_shown_size(name), name.ptr);
    return 0;
}

static void read_blend(cog_json *in, scene_material_form *form) {
    static const char *const names[] = {
        [COG_GFX_BLEND_NONE] = "none", [COG_GFX_BLEND_ALPHA] = "alpha",
        [COG_GFX_BLEND_PREMULTIPLIED] = "premultiplied", [COG_GFX_BLEND_ADD] = "add",
        [COG_GFX_BLEND_MULTIPLY] = "multiply",
    };
    form->desc.blend = (cog_gfx_blend)read_name(in, "blend", names, sizeof names / sizeof *names);
}

static void read_cull(cog_json *in, scene_material_form *form) {
    static const char *const names[] = {
        [COG_GFX_CULL_NONE] = "none", [COG_GFX_CULL_BACK] = "back", [COG_GFX_CULL_FRONT] = "front",
    };
    form->desc.cull = (cog_gfx_cull)read_name(in, "cull", names, sizeof names / sizeof *names);
}

static void read_depth_compare(cog_json *in, scene_material_form *form) {
    static const char *const names[] = {
        [COG_GFX_COMPARE_NEVER] = "never", [COG_GFX_COMPARE_LESS] = "less",
        [COG_GFX_COMPARE_LESS_EQUAL] = "less_equal", [COG_GFX_COMPARE_EQUAL] = "equal",
        [COG_GFX_COMPARE_GREATER] = "greater", [COG_GFX_COMPARE_GREATER_EQUAL] = "greater_equal",
        [COG_GFX_COMPARE_NOT_EQUAL] = "not_equal", [COG_GFX_COMPARE_ALWAYS] = "always",
    };
    form->desc.depth_compare = (cog_gfx_compare)read_name(in, "depth_compare", names, sizeof names / sizeof *names);
}

static void read_depth_write(cog_json *in, scene_material_form *form) {
    form->desc.no_depth_write = !cog_json_read_bool(in);
}

static void read_alpha_cutoff(cog_json *in, scene_material_form *form) {
    form->desc.alpha_cutoff = cog_json_read_float(in);
    if (form->desc.alpha_cutoff < 0) cog_json_fail(in, "alpha_cutoff is %g, below 0", (double)form->desc.alpha_cutoff);
}

static void read_instance_component(cog_json *in, scene_material_form *form) {
    const char *name = copy_text(form, in, cog_json_read_string(in));
    form->desc.instance_component = ecs_api->component_find(name);
    uint32_t size = 0;
    ecs_api->component_info(form->desc.instance_component, nullptr, &size);
    if (!size) cog_json_fail(in, "the instance_component \"%s\" is no registered component of some size", name);
}

static const struct {
    const char *name;
    void (*read)(cog_json *in, scene_material_form *form); // its value, due
} keys[] = {
    {"shader", read_shader},
    {"features", read_features},
    {"vars", read_vars},
    {"blend", read_blend},
    {"cull", read_cull},
    {"depth_compare", read_depth_compare},
    {"depth_write", read_depth_write},
    {"alpha_cutoff", read_alpha_cutoff},
    {"instance_component", read_instance_component},
};
constexpr uint32_t key_count = sizeof keys / sizeof *keys;

void scene_material_form_read(scene_material_form *form, cog_json *in) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        uint32_t i = 0;
        while (i < key_count && !cog_json_is_equal(name, keys[i].name)) i++;
        if (i < key_count) {
            keys[i].read(in, form);
            continue;
        }
        warn(form, in, "a material has no key \"%.*s\"", get_shown_size(name), name.ptr);
        cog_json_skip(in);
    }
}

// ---- its features

// Reads the features that the shader tests into the desc.
static void fit_features(scene_material_form *form, cog_json *in, const cog_wgsl_reflection *reflection) {
    cog_json counting = *in;
    uint32_t count = 0;
    cog_json_begin_array(&counting);
    for (; cog_json_take_item(&counting); count++) cog_json_skip(&counting);
    const char **features = core_api->resource_alloc(form->res, count * sizeof *features);
    form->desc.features = features;
    form->desc.feature_count = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        const char *feature = copy_text(form, in, cog_json_read_string(in));
        if (!scene_is_feature(feature))
            cog_json_fail(in, "the feature \"%s\" is no \"NAME\" or \"NAME=VALUE\"", feature);
        else if (scene_shader_tests_feature(reflection, feature))
            features[form->desc.feature_count++] = feature;
        else
            warn(form, in, "the shader \"%s\" does not test the feature \"%s\"", form->shader, feature);
    }
}

// ---- its vars

// The numbers of a var, read one after another.
typedef struct number_list {
    const cog_wgsl_field *var;
    float *numbers;
    uint32_t count, capacity; // as many as the var holds
} number_list;

static void add_number(cog_json *in, number_list *list, float number) {
    if (list->count < list->capacity) list->numbers[list->count++] = number;
    else cog_json_fail(in, "\"%s\" holds %" PRIu32 " numbers, and is given more", list->var->name, list->capacity);
}

// Fails in where a colour or a vector would not begin an element of the var.
static void check_element_begins(cog_json *in, const number_list *list) {
    if (list->count % list->var->components)
        cog_json_fail(in, "\"%s\" is given numbers and vectors in one list", list->var->name);
}

static int read_hex_digit(char character) {
    const char letter = (char)(character | 0x20);
    return character >= '0' && character <= '9' ? character - '0'
           : letter >= 'a' && letter <= 'f'     ? letter - 'a' + 10
                                                : -1;
}

// Reads "#ffd700", or "#ffd700ff" for a vector of 4, made linear.
static void read_color(cog_json *in, number_list *list) {
    const cog_json_string text = cog_json_read_string(in);
    const uint32_t components = list->var->components;
    check_element_begins(in, list);
    if (components < 3 || list->var->scalar != COG_WGSL_SCALAR_F32) {
        cog_json_fail(in, "\"%s\" is no vector of 3 or 4 floats, to be given a colour", list->var->name);
        return;
    }
    const size_t digit_count = text.size ? text.size - 1 : 0;
    float channels[4] = {0, 0, 0, 1};
    bool is_color = (digit_count == 6 || (digit_count == 8 && components == 4)) && text.ptr[0] == '#';
    for (size_t i = 0; is_color && i < digit_count; i += 2) {
        const int high = read_hex_digit(text.ptr[i + 1]), low = read_hex_digit(text.ptr[i + 2]);
        is_color = high >= 0 && low >= 0;
        const uint8_t channel = (uint8_t)(high * 16 + low);
        channels[i / 2] = i == 6 ? channel / 255.0f : scene_linear(channel);
    }
    if (!is_color)
        cog_json_fail(in, components == 4 ? "expected a colour, \"#ffd700\" or \"#ffd700ff\""
                                          : "expected a colour, \"#ffd700\"");
    for (uint32_t i = 0; i < components; i++) add_number(in, list, channels[i]);
}

// Reads a list's item that is a list, one element of the var.
static void read_vector(cog_json *in, number_list *list) {
    const uint32_t first = list->count, components = list->var->components;
    check_element_begins(in, list);
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) add_number(in, list, cog_json_read_float(in));
    if (list->count - first != components)
        cog_json_fail(in, "a vector of \"%s\" has %" PRIu32 " numbers, not %" PRIu32, list->var->name, components,
                      list->count - first);
}

// Reads a number, a colour or a vector.
static void read_element(cog_json *in, number_list *list) {
    switch (cog_json_get_type(in)) {
    case COG_JSON_STRING: read_color(in, list); break;
    case COG_JSON_ARRAY: read_vector(in, list); break;
    default: add_number(in, list, cog_json_read_float(in)); break;
    }
}

// Reads the value of a var: a number, a colour, or a list of numbers, of colours or of vectors.
static void read_numbers(cog_json *in, number_list *list) {
    if (cog_json_get_type(in) != COG_JSON_ARRAY) {
        read_element(in, list);
        return;
    }
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) read_element(in, list);
}

// Reads the values of the vars that the shader has.
static void fit_vars(scene_material_form *form, cog_json *in, const cog_wgsl_reflection *reflection) {
    cog_json counting = *in;
    cog_json_string field;
    uint32_t count = 0;
    cog_json_begin_object(&counting);
    for (; cog_json_take_field(&counting, &field); count++) cog_json_skip(&counting);
    cog_material_var *vars = core_api->resource_alloc(form->res, count * sizeof *vars);
    form->desc.vars = vars;
    form->desc.var_count = 0;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &field)) {
        const char *name = copy_text(form, in, field);
        bool is_repeated;
        const cog_wgsl_field *var = scene_find_var(reflection, name, &is_repeated);
        if (!var) {
            warn(form, in, "the shader \"%s\" has no var \"%s\"", form->shader, name);
            cog_json_skip(in);
        } else if (is_repeated) {
            cog_json_fail(in, "the shader \"%s\" has more than one var \"%s\"", form->shader, name);
        } else if (var->scalar == COG_WGSL_NO_SCALAR) {
            cog_json_fail(in, "\"%s\" is a matrix, a struct, or of a size cog cannot work out, and is not set by its "
                              "name", name);
        } else {
            number_list list = {.var = var, .capacity = scene_count_var_numbers(var)};
            list.numbers = core_api->resource_alloc(form->res, list.capacity * sizeof *list.numbers);
            read_numbers(in, &list);
            if (list.count) vars[form->desc.var_count++] = (cog_material_var){name, list.numbers, list.count};
        }
    }
}

const char *scene_material_form_fit(scene_material_form *form, const cog_wgsl_reflection *reflection) {
    if (form->features_place.file) fit_features(form, &form->features_place, reflection);
    if (form->features_place.problem[0]) return form->features_place.problem;
    if (form->vars_place.file) fit_vars(form, &form->vars_place, reflection);
    return form->vars_place.problem[0] ? form->vars_place.problem : nullptr;
}
