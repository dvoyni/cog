// The form of a text (text_form.h), in an object file of its own, so that it gets gfx as the first text is made and not
// as scene and ui are registered: a gfx a game composes after them is the one it calls.

#include "scene/text_form.h"
#include "gfx/api.h"

typedef struct text_source {
    cog_gfx_font font;
    const char *string;
    cog_gfx_text_style style;
} text_source;

static const cog_field style_fields[] = {
    COG_FIELD_FLOAT(cog_gfx_text_style, size),
    COG_FIELD_FLOAT(cog_gfx_text_style, max_width),
    COG_FIELD_ENUM(cog_gfx_text_style, align, "left", "center", "right"),
    COG_FIELD_FLOAT(cog_gfx_text_style, line_height),
    COG_FIELD_FLOAT(cog_gfx_text_style, letter_spacing),
    COG_FIELD_VEC2(cog_gfx_text_style, pivot),
    COG_FIELD_UINT32(cog_gfx_text_style, mask),
    COG_FIELD_BOOL(cog_gfx_text_style, markup),
};
static const cog_field text_fields[] = {
    COG_FIELD_RESOURCE(text_source, font),
    COG_FIELD_STRING_REF(text_source, string),
    COG_FIELD_STRUCT(text_source, style, cog_gfx_text_style, style_fields),
};

static bool make_text(void *, cog_resource res, const void *value) {
    const text_source *source = value;
    if (!source->font.id) {
        const char *id = core_api->resource_id_of(res.id); // none in a world's save
        if (id) core_api->fail_at_call("a text written in place", "\"%s\" has no font", id);
        else core_api->fail_at_call("a text written in place", "it has no font");
        return false;
    }
    // The font's own get, which the default font waits for to be embedded.
    const char *font_id = core_api->resource_id_of(source->font.id);
    if (font_id) gfx_api->font_get(font_id);
    return gfx_api->text_create(res, source->font, source->string ? source->string : "", &source->style).id;
}

static bool read_text(void *, uint64_t resource, void *value) {
    cog_gfx_text_info info = gfx_api->text_get_info((cog_gfx_text){resource});
    *(text_source *)value = (text_source){info.font, info.string, info.style};
    return info.string;
}

const cog_resource_form scene_text_form = {
    .label = "text",
    .fields = text_fields,
    .field_count = sizeof text_fields / sizeof *text_fields,
    .size = sizeof(text_source),
    .make = make_text,
    .read = read_text,
};
