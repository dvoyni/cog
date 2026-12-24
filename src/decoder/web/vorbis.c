// Ogg Vorbis on the web, read whole by the browser, and streamed by its AudioDecoder (web.h; architecture.md, Decoders).

#include "decoder/web/web.h"

// What WebCodecs asks for of Vorbis: how many of its three headers but one follow, the sizes of the first two, then the
// three. The file's comments, which may hold a picture, are left out for ones of none.
static bool describe_vorbis(cog_bytes file, cog_decoder_web_packets *packets) {
    static const uint8_t no_comments[] = {3, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 0, 0, 0, 0, 1};
    constexpr uint8_t identification_size = 30;
    const uint8_t sizes[] = {2, identification_size, sizeof no_comments};
    cog_decoder_web_add_bytes(packets, sizes, sizeof sizes);
    const size_t comments = sizeof sizes + identification_size;
    if (!cog_decoder_web_read_ogg_packet(file, packets) || packets->size != comments ||
        !cog_decoder_web_read_ogg_packet(file, packets))
        return false;
    packets->size = comments;
    cog_decoder_web_add_bytes(packets, no_comments, sizeof no_comments);
    return cog_decoder_web_read_ogg_packet(file, packets);
}

static cog_decoder_web_codec vorbis_codec = {.name = "Ogg Vorbis",
                                             .codec = "vorbis",
                                             .describe = describe_vorbis,
                                             .read_packet = cog_decoder_web_read_ogg_packet};
static const cog_sound_decoder vorbis_streams = COG_DECODER_WEB_STREAMS(vorbis_codec);

static cog_registered_sound_decoder vorbis_decoder =
    COG_DECODER_WEB_SOUND(COG_DECODER_SOUND_VORBIS, "Ogg Vorbis", cog_decoder_web_read_ogg_header, vorbis_streams);

void cog_decoder_register_vorbis(void) {
    cog_decoder_register_builtin_sound(&vorbis_decoder);
}
