// Textures from PNG and JPEG files (api.md, Textures; architecture.md, Graphics, Resources and Errors; base.h): the
// file copied and the texture put into its handle at once, PENDING and decoding, then decoded by a background job
// item under the background budget, through cog_gfx_image_decode, the one step the web replaces with the browser's
// decoder, which the item waits for, running again until it has answered. The upload with its pixels, or with the
// browser's decoded image, and its mips, a full chain for a texture of its own, follow on the main thread. A prebaked
// atlas's image is such a texture, the atlas its owner, told as it decodes and once it is uploaded.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bool cog_gfx_image_decodes_held;

// An image texture's file, copied, until decoded, and its decode.
typedef struct image_decoding {
    cog_gfx_object *texture; // holding its upload's reference, or one of its own where written over
    bool again;              // it was uploaded before, and is written over
    void *file;
    size_t size;
    uint32_t mips; // as cog_gfx_image_texture_decode was given them
    cog_gfx_image_owner owner;
    cog_gfx_image image;
} image_decoding;

// Hands d's image, decoded, to its texture and its owner, with the mips asked for: false, with why, where it has fewer,
// or its owner refuses it.
static bool land(const image_decoding *d, char *why, size_t why_size) {
    cog_size size = d->image.size;
    uint32_t chain = cog_gfx_full_chain((uint32_t)(size.w > size.h ? size.w : size.h));
    uint32_t mips = d->mips == COG_GFX_ALL_MIPS ? chain : d->mips ? d->mips : 1;
    if (mips > chain) {
        snprintf(why, why_size,
                 "mips is %" PRIu32 ", more than the %" PRIu32 " of a full chain of its {%" PRId32 ", %" PRId32 "} image",
                 mips, chain, size.w, size.h);
        return false;
    }
    if (d->owner.decoded && !d->owner.decoded(d->owner.payload, size, why, why_size)) return false;
    if (d->again)
        cog_gfx_image_decoded_again(d->texture, d->image, d->owner);
    else
        cog_gfx_image_decoded(d->texture, d->image, mips, d->owner);
    return true;
}

static bool decode_item(void *payload, uint32_t) {
    if (__atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) return false;
    image_decoding *d = payload;
    char why[cog_gfx_why_size];
    cog_gfx_image_state state = cog_gfx_image_decode((cog_bytes){d->file, d->size}, &d->image, why, sizeof why);
    if (state == COG_GFX_IMAGE_DECODING) return false;
    if (state == COG_GFX_IMAGE_FAILED || !land(d, why, sizeof why)) {
        // Its owner first, whose failure is the one to read: a managed one's takes the texture with it, silently.
        if (d->owner.done) d->owner.done(d->owner.payload, false, why);
        if (d->again)
            cog_gfx_object_drop(d->texture);
        else
            cog_gfx_image_failed(d->texture, why);
        cog_gfx_image_release(&d->image);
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

cog_gfx_object *cog_gfx_image_texture_new(cog_gfx_texture_type type, bool linear) {
    cog_gfx_object *texture = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    texture->texture = (cog_gfx_texture_shape){
        .type = type,
        .format = linear ? COG_GFX_FORMAT_RGBA8 : COG_GFX_FORMAT_RGBA8_SRGB,
        .layers = 1,
        .mips = 1,
        .samples = 1,
        .images = true,
    };
    texture->decoding = true;
    return texture;
}

void cog_gfx_image_texture_decode(cog_gfx_object *texture, cog_bytes file, uint32_t mips, cog_gfx_image_owner owner) {
    bool again = !texture->decoding;
    if (again) cog_gfx_object_hold(texture);
    image_decoding *d = core_api->alloc(sizeof *d);
    *d = (image_decoding){.texture = texture,
                          .again = again,
                          .file = memcpy(core_api->alloc(file.size), file.ptr, file.size),
                          .size = file.size,
                          .mips = mips,
                          .owner = owner};
    core_api->job_release(core_api->job_run(decode_item, d, 1, COG_JOB_BACKGROUND));
}

cog_gfx_texture gfx_texture_create_image(cog_resource res, cog_bytes file, bool linear) {
    static const char call[] = "gfx_api->texture_create_image";
    if (!res.id || !cog_gfx_image_file_ok(file, call)) return (cog_gfx_texture){};
    cog_gfx_object *texture = cog_gfx_image_texture_new(COG_GFX_TEXTURE_2D, linear);
    cog_gfx_texture made = {cog_gfx_put(res, &cog_gfx_texture_resource, texture, call)};
    if (made.id) cog_gfx_image_texture_decode(texture, file, COG_GFX_ALL_MIPS, (cog_gfx_image_owner){});
    return made;
}
