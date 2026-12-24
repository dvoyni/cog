// Images through the registered decoders, and textures from them (api.md, Textures; architecture.md, Graphics, Resources
// and Errors, and Decoders; base.h): a texture's file copied and the texture put into its handle at once, PENDING and
// decoding, then decoded by a background job item under the background budget, which runs again while its decoder is
// still working, as the browser is on the web. The upload with its pixels, or with the browser's decoded image, and a
// full chain of mips follow on the main thread.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bool cog_gfx_image_decodes_held;

cog_decoded_image *cog_gfx_image_new(void) {
    cog_decoded_image *image = core_api->alloc(sizeof *image);
    *image = (cog_decoded_image){};
    return image;
}

cog_decoder_answer cog_gfx_image_decode(cog_bytes file, cog_decoded_image *image, char *why, size_t why_size) {
    cog_decoder_answer answer = cog_decoder_read_image(file, image);
    if (answer == COG_DECODER_WORKING) return answer;
    if (answer != COG_DECODER_DONE) {
        snprintf(why, why_size, "%s", image->why);
        return COG_DECODER_BROKEN;
    }
    // A game's own decoder may give anything.
    cog_size size = image->size;
    if (image->format != COG_GFX_FORMAT_RGBA8)
        snprintf(why, why_size, "it decodes to %s, and gfx takes images in RGBA8 alone",
                 cog_gfx_format_name(image->format));
    else if (size.w <= 0 || size.h <= 0)
        snprintf(why, why_size, "it decodes to the size {%" PRId32 ", %" PRId32 "}, a side 0 or less", size.w, size.h);
    else if ((!image->data && !image->browser_image) || image->data_size / 4 / (size_t)size.w != (size_t)size.h ||
             image->data_size % (4 * (size_t)size.w))
        snprintf(why, why_size, "it decodes to %zu bytes, not the pixels of {%" PRId32 ", %" PRId32 "}",
                 image->data ? image->data_size : 0, size.w, size.h);
    else
        return answer;
    cog_decoder_release_image(image);
    return COG_DECODER_BROKEN;
}

uint8_t *cog_gfx_image_take_data(cog_decoded_image **image) {
    uint8_t *data = (*image)->data;
    if (!data) return nullptr;
    (*image)->data = nullptr;
    cog_gfx_image_free(*image);
    *image = nullptr;
    return data;
}

void cog_gfx_image_free(cog_decoded_image *image) {
    if (image) cog_decoder_release_image(image);
    core_api->free(image);
}

// An image texture's file, copied, until decoded, and its decode.
typedef struct decode {
    cog_gfx_object *texture; // holding its upload's reference
    void *file;
    size_t size;
    cog_decoded_image *image;
} decode;

static bool decode_item(void *payload, uint32_t) {
    if (__atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) return false;
    decode *d = payload;
    char why[cog_gfx_why_size];
    cog_decoder_answer answer = cog_gfx_image_decode((cog_bytes){d->file, d->size}, d->image, why, sizeof why);
    if (answer == COG_DECODER_WORKING) return false;
    if (answer == COG_DECODER_DONE) {
        cog_gfx_image_decoded(d->texture, d->image);
    } else {
        cog_gfx_image_failed(d->texture, why);
        cog_gfx_image_free(d->image);
    }
    core_api->free(d->file);
    core_api->free(d);
    return true;
}

bool cog_gfx_image_file_ok(cog_bytes file, const char *call) {
    if (!file.ptr && file.size) {
        core_api->fail_at_call(call, "file.ptr is NULL with a size of %zu", file.size);
        return false;
    }
    if (!file.size) {
        core_api->fail_at_call(call, "file is empty");
        return false;
    }
    return true;
}

cog_gfx_texture gfx_texture_create_image(cog_resource res, cog_bytes file, bool linear) {
    if (!res.id || !cog_gfx_image_file_ok(file, "gfx_api->texture_create_image")) return (cog_gfx_texture){};
    cog_gfx_object *texture = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    texture->texture = (cog_gfx_texture_shape){
        .type = COG_GFX_TEXTURE_2D,
        .format = linear ? COG_GFX_FORMAT_RGBA8 : COG_GFX_FORMAT_RGBA8_SRGB,
        .layers = 1,
        .mips = 1,
        .samples = 1,
        .images = true,
    };
    texture->decoding = true;
    // Copied before the put, as a refused put destroys the texture.
    decode *d = core_api->alloc(sizeof *d);
    *d = (decode){.texture = texture,
                  .file = memcpy(core_api->alloc(file.size), file.ptr, file.size),
                  .size = file.size,
                  .image = cog_gfx_image_new()};
    cog_gfx_texture made = {cog_gfx_put(res, &cog_gfx_texture_resource, texture, "gfx_api->texture_create_image")};
    if (!made.id) {
        cog_gfx_image_free(d->image);
        core_api->free(d->file);
        core_api->free(d);
        return made;
    }
    core_api->job_release(core_api->job_run(decode_item, d, 1, COG_JOB_BACKGROUND));
    return made;
}
