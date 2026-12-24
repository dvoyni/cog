// MP3s, read by miniaudio's decoder of them (miniaudio_decoders.h; architecture.md, Decoders), which trims both ends by a
// LAME tag where the file has one, and skips a frame that does not decode.

#define MA_NO_WAV
#include "decoder/native/miniaudio_decoders.h"

static cog_decoder_answer open_mp3(void *, cog_bytes file, cog_sound_stream *stream) {
    if (cog_decoder_find_sound_format(file) != COG_DECODER_SOUND_MP3) return COG_DECODER_NOT_MINE;
    if (!cog_decoder_fits_int(file, "MP3", stream->why)) return COG_DECODER_BROKEN;
    ma_dr_mp3 *mp3 = core_api->alloc(sizeof *mp3);
    if (!ma_dr_mp3_init_memory(mp3, file.ptr, file.size, nullptr)) {
        core_api->free(mp3);
        return COG_DECODER_BROKEN;
    }
    stream->state = mp3;
    stream->channels = mp3->channels;
    stream->sample_rate = mp3->sampleRate;
    // Without a tag that tells it, found by walking the frames' headers, so one damaged inside may end short of it.
    if (!stream->frame_count) stream->frame_count = ma_dr_mp3_get_pcm_frame_count(mp3);
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_mp3(void *, cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames) {
    *out_frames = (uint32_t)ma_dr_mp3_read_pcm_frames_f32(stream->state, frames, out);
    return COG_DECODER_DONE;
}

static bool rewind_mp3(void *, cog_sound_stream *stream) {
    return ma_dr_mp3_seek_to_pcm_frame(stream->state, 0);
}

static void close_mp3(void *, cog_sound_stream *stream) {
    ma_dr_mp3_uninit(stream->state);
    core_api->free(stream->state);
}

static cog_registered_sound_decoder mp3_decoder = {
    .decoder = {.name = "MP3", .open = open_mp3, .read = read_mp3, .rewind = rewind_mp3, .close = close_mp3}};

#if !defined(__wasm__) // web/mp3.c's there
void cog_decoder_register_mp3(void) {
    cog_decoder_register_builtin_sound(&mp3_decoder);
}
#endif
