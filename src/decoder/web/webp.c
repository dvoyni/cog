// WebPs on the web, read by the browser (web.h; architecture.md, Decoders).

#include "decoder/web/web.h"

static cog_registered_image_decoder webp_decoder = COG_DECODER_WEB_IMAGE(COG_DECODER_IMAGE_WEBP, "WebP", "image/webp");

void cog_decoder_register_webp(void) {
    cog_decoder_register_builtin_image(&webp_decoder);
}
