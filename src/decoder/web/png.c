// PNGs on the web, read by the browser (web.h; architecture.md, Decoders).

#include "decoder/image_headers.h"
#include "decoder/web/web.h"

static cog_registered_image_decoder png_decoder =
    COG_DECODER_WEB_IMAGE(COG_DECODER_IMAGE_PNG, "PNG", "image/png", cog_decoder_count_png_bytes);

void cog_decoder_register_png(void) {
    cog_decoder_register_builtin_image(&png_decoder);
}
