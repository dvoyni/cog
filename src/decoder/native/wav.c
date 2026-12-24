// WAVs, and RIFX, RF64, Wave64 and AIFF, read by miniaudio's decoder of them (miniaudio_decoders.h; architecture.md,
// Decoders).

#define MA_NO_MP3
#include "decoder/native/miniaudio_decoders.h"

// Whether miniaudio's decoder reads a WAV's samples, by the tag of their encoding: it opens one of any, and then gives
// no frames.
static bool is_encoding_read(uint32_t tag) {
    return tag == MA_DR_WAVE_FORMAT_PCM || tag == MA_DR_WAVE_FORMAT_IEEE_FLOAT || tag == MA_DR_WAVE_FORMAT_ALAW ||
           tag == MA_DR_WAVE_FORMAT_MULAW || tag == MA_DR_WAVE_FORMAT_ADPCM || tag == MA_DR_WAVE_FORMAT_DVI_ADPCM;
}

static cog_decoder_answer open_wav(void *, cog_bytes file, cog_sound_stream *stream) {
    if (cog_decoder_find_sound_format(file) != COG_DECODER_SOUND_WAV) return COG_DECODER_NOT_MINE;
    ma_dr_wav *wav = core_api->alloc(sizeof *wav);
    if (!ma_dr_wav_init_memory(wav, file.ptr, file.size, nullptr)) {
        core_api->free(wav);
        return COG_DECODER_BROKEN;
    }
    stream->state = wav;
    if (!is_encoding_read(wav->translatedFormatTag)) {
        snprintf(stream->why, sizeof stream->why, "the WAV does not decode: its samples are encoded as 0x%04x",
                 (unsigned)wav->translatedFormatTag);
        return COG_DECODER_BROKEN;
    }
    stream->channels = wav->channels;
    stream->sample_rate = wav->sampleRate;
    if (!stream->frame_count) stream->frame_count = wav->totalPCMFrameCount;
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_wav(void *, cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames) {
    *out_frames = (uint32_t)ma_dr_wav_read_pcm_frames_f32(stream->state, frames, out);
    return COG_DECODER_DONE;
}

static bool rewind_wav(void *, cog_sound_stream *stream) {
    return ma_dr_wav_seek_to_pcm_frame(stream->state, 0);
}

static void close_wav(void *, cog_sound_stream *stream) {
    ma_dr_wav_uninit(stream->state);
    core_api->free(stream->state);
}

static cog_registered_sound_decoder wav_decoder = {
    .decoder = {.name = "WAV", .open = open_wav, .read = read_wav, .rewind = rewind_wav, .close = close_wav}};

#if !defined(__wasm__) // web/wav.c's there
void cog_decoder_register_wav(void) {
    cog_decoder_register_builtin_sound(&wav_decoder);
}
#endif
