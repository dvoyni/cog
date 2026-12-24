// WAVs on the web, read whole by the browser, and streamed by cog's own decoder, as natively, until the browser's takes
// its place (web.h; architecture.md, Decoders).

#include "decoder/native/wav.c"
#include "decoder/web/web.h"

static cog_registered_sound_decoder web_wav_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_WAV, "WAV", cog_decoder_web_read_wav_header, wav_decoder.decoder);

void cog_decoder_register_wav(void) {
    cog_decoder_register_builtin_sound(&web_wav_decoder);
}
