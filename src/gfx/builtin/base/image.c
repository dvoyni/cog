// Images through the registered decoders, and textures from them (api.md, Textures; architecture.md, Graphics,
// Resources and Errors, and Decoders; base.h): a texture's file, or each of its layers' (image_array.c), copied and the
// texture put into its handle at once, PENDING and decoding, then decoded by a background job item of the file's own
// under the background budget, which runs again while its decoder is still working, as the browser is on the web. The
// upload with its pixels, or with the browser's decoded image, and its mips, a full chain for a texture of its own,
// follow on the main thread. A compressed image's blocks are uploaded as they are, its mips those it came with,
// whatever was asked for. A prebaked atlas's image is such a texture, the atlas its owner, told as it decodes and once
// it is uploaded.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "core/traits.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bool cog_gfx_image_decodes_held;

cog_decoded_image *cog_gfx_image_new(void) {
    cog_decoded_image *image = core_api->alloc(sizeof *image);
    *image = (cog_decoded_image){};
    return image;
}

static uint32_t full_chain(cog_size size) {
    return cog_gfx_full_chain((uint32_t)(size.w > size.h ? size.w : size.h));
}

// The bytes of the first mips of an image of size in layout's blocks, one after another.
static uint64_t count_mips_bytes(cog_gfx_format_layout layout, cog_size size, uint32_t mips) {
    const cog_gfx_texture_shape shape = {.size = size};
    uint64_t bytes = 0;
    for (uint32_t mip = 0; mip < mips; mip++) bytes += cog_gfx_region_bytes(layout, cog_gfx_mip_size(&shape, mip));
    return bytes;
}

// What a browser takes of the page's thread to hand over an image it has decoded off it, in seconds a byte: about 0.5 ms
// a megabyte in Chromium. The background budget pays for it as the decode starts, or those started together would all be
// handed over in one frame.
constexpr double browser_decode_seconds = 0.5e-9;

cog_decoder_answer cog_gfx_image_decode(cog_bytes file, cog_decoded_image *image, uint64_t *claimed, char *why,
                                        size_t why_size) {
    const bool is_started = image->browser_image;
    cog_decoder_answer answer = cog_decoder_read_image(file, image);
    if (answer == COG_DECODER_WORKING) {
        if (!is_started && image->browser_image)
            core_api->spend_background_time((double)*claimed * browser_decode_seconds);
        return answer;
    }
    if (answer != COG_DECODER_DONE) {
        snprintf(why, why_size, "%s", image->why);
        return COG_DECODER_BROKEN;
    }
    // A game's own decoder may give anything. RGBA8 has the one mip.
    const cog_size size = image->size;
    const cog_gfx_format_layout layout = cog_gfx_format_layout_of(image->format);
    const char *name = cog_gfx_format_name(image->format);
    const uint32_t mips = layout.compressed ? image->mip_count : 1;
    const size_t bytes = image->data || image->browser_image ? image->data_size : 0;
    if (image->format != COG_GFX_FORMAT_RGBA8 && (!layout.compressed || layout.srgb))
        snprintf(why, why_size, "it decodes to %s, and gfx takes images in RGBA8 or a compressed format, not an sRGB form",
                 name);
    else if (size.w <= 0 || size.h <= 0)
        snprintf(why, why_size, "it decodes to the size {%" PRId32 ", %" PRId32 "}, a side 0 or less", size.w, size.h);
    else if (!cog_gfx_whole_blocks(layout, size.w, size.h))
        snprintf(why, why_size,
                 "it decodes to the size {%" PRId32 ", %" PRId32 "}, not whole %" PRIu32 "x%" PRIu32 " blocks of %s",
                 size.w, size.h, layout.block, layout.block, name);
    else if (!mips || mips > full_chain(size))
        snprintf(why, why_size, "it decodes to %" PRIu32 " mips, not 1 to the %" PRIu32 " of a full chain of its {%" PRId32
                 ", %" PRId32 "} image", mips, full_chain(size), size.w, size.h);
    else if (bytes != count_mips_bytes(layout, size, mips))
        snprintf(why, why_size,
                 "it decodes to %zu bytes, not the %" PRIu64 " of {%" PRId32 ", %" PRId32 "} in %s, mips: %" PRIu32, bytes,
                 count_mips_bytes(layout, size, mips), size.w, size.h, name, mips);
    else {
        // A header may lie, and a game's own format has none cog reads.
        cog_gfx_image_correct_memory(claimed, bytes);
        return answer;
    }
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

// One of an image texture's files, copied, until decoded, and its decode.
typedef struct image_decoding {
    cog_gfx_image_landing landing; // its image, once decoded
    bool again;                    // its texture was uploaded before, and is written over
    void *file;
    size_t size;
    uint32_t mips; // as cog_gfx_image_texture_decode was given them
} image_decoding;

// Hands d's image, decoded, to its texture and its owner, with the mips asked for, or a compressed one's own: false,
// with why, where it has fewer, its owner refuses it, it does not match the texture's others, or one written over is not
// of the format and the mips it had.
static bool land(const image_decoding *d, char why[cog_gfx_why_size]) {
    const cog_gfx_image_landing *landing = &d->landing;
    const cog_gfx_image_owner *owner = &landing->owner;
    cog_size size = landing->image->size;
    const cog_gfx_texture_shape *had = &landing->texture->texture;
    const bool srgb = cog_gfx_format_layout_of(__atomic_load_n(&had->format, __ATOMIC_RELAXED)).srgb;
    const cog_gfx_format format = srgb ? cog_gfx_srgb_format(landing->image->format) : landing->image->format;
    uint32_t chain = full_chain(size);
    uint32_t mips = d->mips == COG_GFX_ALL_MIPS ? chain : d->mips ? d->mips : 1;
    if (cog_gfx_format_layout_of(format).compressed) mips = landing->image->mip_count;
    if (mips > chain) {
        snprintf(why, cog_gfx_why_size,
                 "mips is %" PRIu32 ", more than the %" PRIu32 " of a full chain of its {%" PRId32 ", %" PRId32 "} image",
                 mips, chain, size.w, size.h);
        return false;
    }
    if (owner->decoded && !owner->decoded(owner->payload, size, why, cog_gfx_why_size)) return false;
    if (!d->again) return cog_gfx_image_decoded(landing, format, mips, why);
    if (format != had->format || mips != had->mips) {
        snprintf(why, cog_gfx_why_size,
                 "its reload's image is %s with %" PRIu32 " mips, not the %s with %" PRIu32 " it had",
                 cog_gfx_format_name(format), mips, cog_gfx_format_name(had->format), had->mips);
        return false;
    }
    cog_gfx_image_decoded_again(landing);
    return true;
}

// Whether d's image is still wanted: its texture not destroyed, nor failed or lost by another image's time.
static bool is_wanted(const image_decoding *d) {
    const cog_gfx_object *texture = d->landing.texture;
    return !__atomic_load_n(&texture->released, __ATOMIC_ACQUIRE) &&
           (d->again || __atomic_load_n(&texture->decoding, __ATOMIC_ACQUIRE));
}

static bool decode_item(void *payload, uint32_t) {
    if (__atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) return false;
    image_decoding *d = payload;
    cog_gfx_image_landing *landing = &d->landing;
    const cog_gfx_image_owner owner = landing->owner;
    const cog_bytes file = {d->file, d->size};
    char why[cog_gfx_why_size] = "it was destroyed";
    cog_decoder_answer answer = COG_DECODER_BROKEN;
    // One no longer wanted gives its room to the next, undecoded.
    if (is_wanted(d)) {
        // One of several is named by its number.
        const bool is_numbered = landing->texture->texture.type != COG_GFX_TEXTURE_2D && !owner.done;
        const int named = is_numbered ? snprintf(why, sizeof why, "its image %" PRIu32 ": ", landing->layer) : 0;
        answer = cog_gfx_image_decode(file, landing->image, &landing->claimed, why + named, sizeof why - (size_t)named);
    }
    if (answer == COG_DECODER_WORKING) return false;
    if (answer != COG_DECODER_DONE || !land(d, why)) {
        // Its owner first, whose failure is the one to read: a managed one's takes the texture with it, silently.
        if (owner.done) owner.done(owner.payload, false, why);
        if (d->again)
            cog_gfx_object_drop(landing->texture);
        else
            cog_gfx_image_failed(landing->texture, why);
        cog_gfx_image_free(landing->image);
        cog_gfx_image_return_memory(landing->claimed);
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

static bool is_ktx2(cog_bytes file) {
    static const uint8_t start[] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, '\r', '\n', 0x1a, '\n'};
    return file.size >= sizeof start && memcmp(file.ptr, start, sizeof start) == 0;
}

cog_gfx_object *cog_gfx_image_texture_new(cog_gfx_texture_type type, bool linear, const cog_bytes *files, uint32_t count) {
    cog_gfx_object *texture = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    texture->texture = (cog_gfx_texture_shape){
        .type = type,
        .format = linear ? COG_GFX_FORMAT_RGBA8 : COG_GFX_FORMAT_RGBA8_SRGB,
        .layers = count,
        .mips = 1,
        .samples = 1,
        .images = true,
    };
    texture->decoding = texture->from_files = true;
    texture->images_left = count;
    // Those of an array are all of one format, or fail.
    texture->format_pending = is_ktx2(files[0]);
    return texture;
}

void cog_gfx_image_texture_decode(cog_gfx_object *texture, const cog_bytes *files, uint32_t count, uint32_t mips,
                                  cog_gfx_image_owner owner) {
    const bool again = !__atomic_load_n(&texture->decoding, __ATOMIC_ACQUIRE);
    // A reference for each image, the first having the upload's, all of them before any may be done.
    for (uint32_t i = again ? 0 : 1; i < count; i++) cog_gfx_object_hold(texture);
    for (uint32_t i = 0; i < count; i++) {
        const cog_bytes file = files[i];
        image_decoding *d = core_api->alloc(sizeof *d);
        *d = (image_decoding){
            .landing = {.texture = texture, .layer = i, .image = cog_gfx_image_new(), .owner = owner},
            .again = again,
            .file = memcpy(core_api->alloc(file.size), file.ptr, file.size),
            .size = file.size,
            .mips = mips,
        };
        cog_gfx_image_decode_later(&d->landing.claimed, (cog_bytes){d->file, d->size}, decode_item, d);
    }
}

cog_gfx_texture gfx_texture_create_image(cog_resource res, cog_bytes file, const cog_gfx_image_desc *desc) {
    static const char call[] = "gfx_api->texture_create_image";
    if (!res.id || !cog_gfx_image_file_ok(file, call)) return (cog_gfx_texture){};
    return cog_gfx_image_texture_create(res, COG_GFX_TEXTURE_2D, &file, 1, desc, call);
}

static void read_linear(cog_json *in, void *desc) {
    ((cog_gfx_image_desc *)desc)->linear = cog_json_read_bool(in);
}

static void read_mips(cog_json *in, void *desc) {
    ((cog_gfx_image_desc *)desc)->no_mips = !cog_json_read_bool(in);
}

bool gfx_image_read_traits(cog_resource res, const char *path, cog_bytes traits, cog_gfx_image_desc *desc) {
    // A sprite's are read by its own reader, gfx_sprite_read_traits.
    static const cog_trait known[] = {
        {"linear", read_linear}, {"mips", read_mips}, {"scale"}, {"pivot"}, {"nine_slice"}, {"wrap"},
    };
    return cog_traits_read("gfx_api->image_read_traits", res, path, traits, known, sizeof known / sizeof *known, desc);
}
