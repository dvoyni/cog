// Textures from PNG and JPEG files (api.md, Textures; architecture.md, Graphics, Resources and Errors; base.h): the
// file copied and the texture put into its handle at once, PENDING and decoding, then decoded by a background job
// item under the background budget, through cog_gfx_image_decode, the one step the web replaces with the browser's
// decoder, which the item waits for, running again until it has answered. The upload with its pixels, or with the
// browser's decoded image, and a full chain of mips follow on the main thread.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

bool cog_gfx_image_decodes_held;

// An image texture's file, copied, until decoded, and its decode.
typedef struct decode {
    cog_gfx_object *texture; // holding its upload's reference
    void *file;
    size_t size;
    cog_gfx_image image;
} decode;

static bool decode_item(void *payload, uint32_t) {
    if (__atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) return false;
    decode *d = payload;
    char why[cog_gfx_why_size];
    switch (cog_gfx_image_decode((cog_bytes){d->file, d->size}, &d->image, why, sizeof why)) {
    case COG_GFX_IMAGE_DECODING: return false;
    case COG_GFX_IMAGE_DECODED: cog_gfx_image_decoded(d->texture, d->image); break;
    case COG_GFX_IMAGE_FAILED: cog_gfx_image_failed(d->texture, why); break;
    }
    core_api->free(d->file);
    core_api->free(d);
    return true;
}

const char *cog_gfx_image_kind(cog_bytes file) {
    static const uint8_t png[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, jpeg[] = {0xff, 0xd8, 0xff};
    if (file.size >= sizeof png && !memcmp(file.ptr, png, sizeof png)) return "PNG";
    if (file.size >= sizeof jpeg && !memcmp(file.ptr, jpeg, sizeof jpeg)) return "JPEG";
    return nullptr;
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
    *d = (decode){.texture = texture, .file = memcpy(core_api->alloc(file.size), file.ptr, file.size), .size = file.size};
    cog_gfx_texture made = {cog_gfx_put(res, &cog_gfx_texture_resource, texture, "gfx_api->texture_create_image")};
    if (!made.id) {
        core_api->free(d->file);
        core_api->free(d);
        return made;
    }
    core_api->job_release(core_api->job_run(decode_item, d, 1, COG_JOB_BACKGROUND));
    return made;
}
