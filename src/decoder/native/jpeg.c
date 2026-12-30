// JPEGs, read by stb_image with every other format of its switched off (stb.h; architecture.md, Decoders).

#define STBI_ONLY_JPEG
#include "decoder/image_headers.h"
#include "decoder/native/stb.h"

static cog_decoder_answer read_jpeg(void *, cog_bytes file, cog_decoded_image *image) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_JPEG) return COG_DECODER_NOT_MINE;
    return read_by_stb(file, "JPEG", image);
}

static cog_registered_image_decoder jpeg_decoder = {.decoder = {.name = "JPEG", .read = read_jpeg},
                                                   .read_header = cog_decoder_read_jpeg_header};

void cog_decoder_register_jpeg(void) {
    cog_decoder_register_builtin_image(&jpeg_decoder);
}
