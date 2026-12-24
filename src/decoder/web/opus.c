// Ogg Opus on the web, read whole by the browser, and streamed by its AudioDecoder (web.h; architecture.md, Decoders),
// which drops the frames its header tells to skip. The gain it tells is applied by sound.js and stream.js, once in every
// browser.

#include "decoder/web/web.h"

// What WebCodecs asks for of Opus: the first of its two headers.
static bool describe_opus(cog_bytes file, cog_decoder_packets *packets) {
    return cog_decoder_read_ogg_packet(file, packets) && cog_decoder_skip_ogg_packet(file, packets);
}

static cog_decoder_web_codec opus_codec = {
    .name = "Ogg Opus", .codec = "opus", .describe = describe_opus, .read_packet = cog_decoder_read_ogg_packet};
static const cog_sound_decoder opus_streams = COG_DECODER_WEB_STREAMS(opus_codec);

static cog_registered_sound_decoder opus_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_OPUS, "Ogg Opus", cog_decoder_read_ogg_header, opus_streams);

void cog_decoder_register_opus(void) {
    cog_decoder_register_builtin_sound(&opus_decoder);
}
