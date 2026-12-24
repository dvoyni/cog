// MP3s on the web, read whole by the browser, and streamed by its AudioDecoder (web.h; architecture.md, Decoders).

#include "decoder/web/web.h"

static cog_decoder_web_codec mp3_codec = {.name = "MP3",
                                          .codec = "mp3",
                                          .describe = cog_decoder_web_describe_mp3,
                                          .read_packet = cog_decoder_web_read_mp3_packet};
static const cog_sound_decoder mp3_streams = COG_DECODER_WEB_STREAMS(mp3_codec);

static cog_registered_sound_decoder mp3_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_MP3, "MP3", cog_decoder_web_read_mp3_header, mp3_streams);

void cog_decoder_register_mp3(void) {
    cog_decoder_register_builtin_sound(&mp3_decoder);
}
