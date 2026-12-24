// WAVs on the web, read whole by the browser, and streamed by cog, straight from the file (web.h; architecture.md,
// Decoders).

#include "decoder/web/web.h"

static cog_registered_sound_decoder wav_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_WAV, "WAV", cog_decoder_web_read_wav_header, cog_decoder_web_wav_streams);

void cog_decoder_register_wav(void) {
    cog_decoder_register_builtin_sound(&wav_decoder);
}
