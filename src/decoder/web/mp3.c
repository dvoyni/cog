// MP3s on the web, read whole by the browser, and streamed by cog's own decoder, as natively, until the browser's takes
// its place (web.h; architecture.md, Decoders).

#include "decoder/native/mp3.c"
#include "decoder/web/web.h"

static cog_registered_sound_decoder web_mp3_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_MP3, "MP3", cog_decoder_web_read_mp3_header, mp3_decoder.decoder);

void cog_decoder_register_mp3(void) {
    cog_decoder_register_builtin_sound(&web_mp3_decoder);
}
