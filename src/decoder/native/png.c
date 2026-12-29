// PNGs, read by stb_image with every other format of its switched off (stb.h; architecture.md, Decoders).

#define STBI_ONLY_PNG
#include "decoder/image_headers.h"
#include "decoder/native/stb.h"

static cog_decoder_answer read_png(void *, cog_bytes file, cog_decoded_image *image) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_PNG) return COG_DECODER_NOT_MINE;
    return read_by_stb(file, "PNG", image);
}

static cog_registered_image_decoder png_decoder = {.decoder = {.name = "PNG", .read = read_png},
                                                   .read_header = cog_decoder_read_png_header};

void cog_decoder_register_png(void) {
    cog_decoder_register_builtin_image(&png_decoder);
}
