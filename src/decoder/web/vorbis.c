// Ogg Vorbis on the web, read whole by the browser, and streamed by cog's own decoder, as natively, until the browser's
// takes its place (web.h; architecture.md, Decoders).

#include "decoder/native/vorbis.c"
#include "decoder/web/web.h"

static cog_registered_sound_decoder web_vorbis_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_VORBIS, "Ogg Vorbis", cog_decoder_web_read_ogg_header, vorbis_decoder.decoder);

void cog_decoder_register_vorbis(void) {
    cog_decoder_register_builtin_sound(&web_vorbis_decoder);
}
