// Textures made of image files, a layer or a cube's face for each (api.md, Textures; architecture.md, Graphics,
// Resources; base.h): the files checked against each other, and a cube's to be square, by their headers at the create,
// before any is decoded, so that one that does not match fails the texture at once, then decoded and uploaded one by
// one as image.c does each. One whose header cog does not read is checked by the same rules as it decodes.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "decoder/memory.h"

#include <inttypes.h>
#include <stdio.h>

bool cog_gfx_image_is_alike(const cog_gfx_texture_shape *image, uint32_t number, const cog_gfx_texture_shape *first,
                            uint32_t first_number, char why[cog_gfx_why_size]) {
    const cog_gfx_texture_shape *shapes[] = {image, first};
    const bool is_size_same = image->size.w == first->size.w && image->size.h == first->size.h;
    const bool is_format_same = image->format == first->format;
    if (is_size_same && is_format_same && image->mips == first->mips) return true;
    // Of each, the first thing they differ in.
    char told[2][32];
    for (int i = 0; i < 2; i++) {
        const cog_gfx_texture_shape *shape = shapes[i];
        if (!is_size_same) snprintf(told[i], sizeof told[i], "%" PRId32 "x%" PRId32, shape->size.w, shape->size.h);
        else if (!is_format_same) snprintf(told[i], sizeof told[i], "%s", cog_gfx_format_name(shape->format));
        else snprintf(told[i], sizeof told[i], "of %" PRIu32 " mips", shape->mips);
    }
    snprintf(why, cog_gfx_why_size, "its image %" PRIu32 " is %s, not %s as image %" PRIu32, number, told[0], told[1],
             first_number);
    return false;
}

bool cog_gfx_image_is_fit(cog_gfx_texture_type type, cog_size size, uint32_t number, char why[cog_gfx_why_size]) {
    if (type != COG_GFX_TEXTURE_CUBE || size.w == size.h) return true;
    snprintf(why, cog_gfx_why_size,
             "its image %" PRIu32 " is %" PRId32 "x%" PRId32 ", not square as a cube's faces are", number, size.w, size.h);
    return false;
}

// Whether those of files whose headers cog reads match each other and fit type, with why if not.
static bool check_headers(cog_gfx_texture_type type, const cog_bytes *files, uint32_t count,
                          char why[cog_gfx_why_size]) {
    cog_gfx_texture_shape first = {};
    uint32_t first_number = 0;
    for (uint32_t i = 0; i < count; i++) {
        cog_decoder_image_header header;
        if (!cog_decoder_read_image_header(files[i], &header)) continue;
        const cog_gfx_texture_shape image = {.size = header.size, .format = header.format, .mips = header.mip_count};
        if (!cog_gfx_image_is_fit(type, image.size, i, why)) return false;
        if (!first.mips) {
            first = image;
            first_number = i;
        } else if (!cog_gfx_image_is_alike(&image, i, &first, first_number, why)) {
            return false;
        }
    }
    return true;
}

cog_gfx_texture cog_gfx_image_texture_create(cog_resource res, cog_gfx_texture_type type, const cog_bytes *files,
                                             uint32_t count, const cog_gfx_image_desc *desc, const char *call) {
    for (uint32_t i = 0; i < count; i++)
        if (!cog_gfx_image_file_ok(files[i], call)) return (cog_gfx_texture){};
    cog_gfx_object *texture = cog_gfx_image_texture_new(type, desc && desc->linear, files, count);
    cog_gfx_texture made = {cog_gfx_put(res, &cog_gfx_texture_resource, texture, call)};
    if (!made.id) return made;
    char why[cog_gfx_why_size];
    if (check_headers(type, files, count, why))
        cog_gfx_image_texture_decode(texture, files, count, desc && desc->no_mips ? 1 : COG_GFX_ALL_MIPS,
                                     (cog_gfx_image_owner){});
    else
        cog_gfx_image_failed(texture, why);
    return made;
}

cog_gfx_texture gfx_texture_create_image_array(cog_resource res, const cog_bytes *files, uint32_t file_count,
                                               const cog_gfx_image_desc *desc) {
    static const char call[] = "gfx_api->texture_create_image_array";
    if (!res.id) return (cog_gfx_texture){};
    if (!files || !file_count || file_count > cog_gfx_max_pages) {
        core_api->fail_at_call(call, "files is NULL, or file_count, %" PRIu32 ", is not 1 to %" PRIu32, file_count,
                               cog_gfx_max_pages);
        return (cog_gfx_texture){};
    }
    return cog_gfx_image_texture_create(res, COG_GFX_TEXTURE_2D_ARRAY, files, file_count, desc, call);
}

cog_gfx_texture gfx_texture_create_cubemap(cog_resource res, const cog_bytes faces[6], const cog_gfx_image_desc *desc) {
    static const char call[] = "gfx_api->texture_create_cubemap";
    if (!res.id) return (cog_gfx_texture){};
    if (!faces) {
        core_api->fail_at_call(call, "faces is NULL");
        return (cog_gfx_texture){};
    }
    return cog_gfx_image_texture_create(res, COG_GFX_TEXTURE_CUBE, faces, 6, desc, call);
}
