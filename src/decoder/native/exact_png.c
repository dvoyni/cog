// cog_decoder_read_exact_png over stb_image's zlib alone (exact_png.h; stb.h; architecture.md, Decoders).

#define STBI_ONLY_PNG
#include "decoder/exact_png.h"
#include "decoder/native/stb.h"

static cog_decoder_answer read_exact_png(void *, cog_bytes file, cog_decoded_image *image) {
    exact_png png;
    cog_decoder_answer answer = open_exact_png(file, &png, image->why);
    if (answer != COG_DECODER_DONE) return answer;
    uint8_t *packed = copy_exact_png_packed(file, &png);
    uint8_t *unpacked = allocate_exact_png(&png, image);
    const int size =
        stbi_zlib_decode_buffer((char *)unpacked, (int)png.unpacked_size, (const char *)packed, (int)png.packed_size);
    core_api->free(packed);
    if (size < 0 || (size_t)size != png.unpacked_size)
        return refuse_exact_png("its compressed bytes are damaged, or are not its header's size", image->why);
    return finish_exact_png(&png, unpacked, image);
}

static const cog_registered_image_decoder exact_png_decoder = {.decoder = {.name = "PNG", .read = read_exact_png}};

cog_decoder_answer cog_decoder_read_exact_png(cog_bytes file, cog_decoded_image *image) {
    return cog_decoder_read_image_by(&exact_png_decoder, file, image);
}
