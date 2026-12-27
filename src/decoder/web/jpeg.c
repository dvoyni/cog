// JPEGs on the web, read by the browser (web.h; architecture.md, Decoders).

#include "decoder/image_headers.h"
#include "decoder/web/web.h"

static cog_registered_image_decoder jpeg_decoder =
    COG_DECODER_WEB_IMAGE(COG_DECODER_IMAGE_JPEG, "JPEG", "image/jpeg", cog_decoder_count_jpeg_bytes);

void cog_decoder_register_jpeg(void) {
    cog_decoder_register_builtin_image(&jpeg_decoder);
}
