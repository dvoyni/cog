// WebPs, lossy and lossless, read by libwebp's decoder, which build.zig compiles under names of cog's own
// (webp_config.h; architecture.md, Decoders).
//
// libwebp picks its SIMD functions at its first decode into variables of its own, which reads on several threads do at
// once, each picking the same. A variable that says they are picked is volatile, and the build's -fms-volatile makes it
// a release and an acquire, so a thread that finds it set finds them too.

#include "decoder/native/webp_config.h"
#include "src/webp/decode.h"
// core's api has a free of its own.
#undef malloc
#undef calloc
#undef free

#include "core/api.h"
#include "decoder/decoder.h"
#include "decoder/image_headers.h"

#include <stdio.h>

void *cog_webp_malloc(size_t size) {
    return core_api->alloc(size);
}

// libwebp has checked that the product fits.
void *cog_webp_calloc(size_t count, size_t size) {
    return core_api->alloc_zero(count * size);
}

void cog_webp_free(void *ptr) {
    core_api->free(ptr);
}

static const char *name_status(VP8StatusCode status) {
    switch (status) {
        case VP8_STATUS_NOT_ENOUGH_DATA: return "the file is cut short";
        case VP8_STATUS_UNSUPPORTED_FEATURE: return "it is animated";
        case VP8_STATUS_OUT_OF_MEMORY: return "it needs more memory than libwebp takes";
        default: return "its data is corrupt";
    }
}

static VP8StatusCode decode(cog_bytes file, cog_decoded_image *image) {
    WebPDecoderConfig config;
    // It fails only for a header of another version of libwebp's.
    if (!WebPInitDecoderConfig(&config)) return VP8_STATUS_INVALID_PARAM;
    VP8StatusCode status = WebPGetFeatures(file.ptr, file.size, &config.input);
    if (status != VP8_STATUS_OK) return status;
    if (config.input.has_animation) return VP8_STATUS_UNSUPPORTED_FEATURE;
    cog_decoder_describe_pixels(image, config.input.width, config.input.height);
    // libwebp allocates the pixels, by cog_webp_malloc, once it has found the image: until then the size may be a cut or
    // damaged file's word alone, up to 16 GB of it.
    config.output.colorspace = MODE_RGBA;
    status = WebPDecode(file.ptr, file.size, &config);
    if (status == VP8_STATUS_OK) image->data = config.output.u.RGBA.rgba;
    else WebPFreeDecBuffer(&config.output);
    return status;
}

static cog_decoder_answer read_webp(void *, cog_bytes file, cog_decoded_image *image) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_WEBP) return COG_DECODER_NOT_MINE;
    VP8StatusCode status = decode(file, image);
    if (status == VP8_STATUS_OK) return COG_DECODER_DONE;
    snprintf(image->why, sizeof image->why, "the WebP does not decode: %s", name_status(status));
    return COG_DECODER_BROKEN;
}

static cog_registered_image_decoder webp_decoder = {.decoder = {.name = "WebP", .read = read_webp},
                                                   .read_header = cog_decoder_read_webp_header};

void cog_decoder_register_webp(void) {
    cog_decoder_register_builtin_image(&webp_decoder);
}
