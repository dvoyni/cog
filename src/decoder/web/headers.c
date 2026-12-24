// The headers of sounds' files, read for their rate, their channels and their exact length, with no decoder (web.h;
// architecture.md, Decoders: On the web): Ogg Vorbis's and Ogg Opus's, MP3's, with a LAME or Xing tag or without, and
// WAV's kinds. Each tells what cog's native decoder of the format does, of a file cut short too. An Ogg's packets are read
// here too, for its streams.

#include "core/api.h"
#include "decoder/web/web.h"

// The number of size bytes at offset, 0 where the file ends before it.
static uint64_t read_number(cog_bytes file, size_t offset, size_t size, bool is_big_endian) {
    const uint8_t *bytes = (const uint8_t *)file.ptr + offset;
    if (offset > file.size || file.size - offset < size) return 0;
    uint64_t number = 0;
    for (size_t i = 0; i < size; i++) number = number << 8 | bytes[is_big_endian ? i : size - 1 - i];
    return number;
}

static uint32_t read_byte(cog_bytes file, size_t offset) {
    return (uint32_t)read_number(file, offset, 1, false);
}

// ---- Ogg

bool cog_decoder_web_read_ogg_header(cog_bytes file, cog_sound_stream *stream) {
    // The first page holds the first packet alone, from byte 28.
    const bool is_opus = cog_decoder_holds_at(file, 28, "OpusHead");
    stream->channels = read_byte(file, is_opus ? 37 : 39);
    // Opus decodes at 48 kHz, whatever its original's rate was.
    stream->sample_rate = is_opus ? 48000 : (uint32_t)read_number(file, 40, 4, false);
    if (!stream->channels || !stream->sample_rate) return false;
    // The last page after the headers' packets tells where the sound ends, and Opus's header what to skip of its start.
    const uint32_t header_count = is_opus ? 2 : 3;
    uint32_t packet_count = 0;
    uint64_t end = 0;
    bool has_sound = false;
    for (size_t page = 0; page < file.size;) {
        // Past what is damaged, to the next page.
        if (!cog_decoder_holds_at(file, page, "OggS")) {
            page++;
            continue;
        }
        const uint32_t segment_count = read_byte(file, page + 26);
        const bool is_header = packet_count < header_count;
        size_t size = 27 + segment_count;
        // A packet ends with a segment of fewer than 255 bytes.
        for (uint32_t i = 0; i < segment_count; i++) {
            const uint32_t segment = read_byte(file, page + 27 + i);
            size += segment;
            packet_count += segment < 255;
        }
        if (size > file.size - page) break;
        const uint64_t place = read_number(file, page + 6, 8, false);
        // One no packet ends in tells none.
        if (!is_header && place != UINT64_MAX) {
            end = place;
            has_sound = true;
        }
        const bool is_last = read_byte(file, page + 5) & 4;
        if (is_last) break;
        page += size;
    }
    const uint64_t skipped = is_opus ? read_number(file, 38, 2, false) : 0;
    if (!has_sound || end < skipped) return false;
    if (!stream->frame_count) stream->frame_count = end - skipped;
    return true;
}

void cog_decoder_web_add_bytes(cog_decoder_web_packets *packets, const void *bytes, size_t size) {
    if (size > packets->capacity - packets->size) {
        packets->capacity = 2 * (packets->size + size);
        packets->bytes = core_api->realloc(packets->bytes, packets->capacity);
    }
    memcpy(packets->bytes + packets->size, bytes, size);
    packets->size += size;
}

bool cog_decoder_web_read_ogg_packet(cog_bytes file, cog_decoder_web_packets *packets) {
    for (;;) {
        // On to the next page that has segments.
        while (packets->segment == packets->segment_count) {
            const size_t page = packets->next;
            if (page == file.size || (packets->is_last_page && page < file.size)) return false;
            if (!cog_decoder_holds_at(file, page, "OggS")) {
                packets->is_torn = true;
                return false;
            }
            packets->is_last_page = read_byte(file, page + 5) & 4;
            packets->segment = 0;
            packets->segment_count = read_byte(file, page + 26);
            packets->table = page + 27;
            packets->next = packets->table + packets->segment_count;
        }
        // A packet ends with a segment of fewer than 255 bytes, in this page or a later one.
        const uint32_t segment = read_byte(file, packets->table + packets->segment++);
        if (packets->next > file.size || segment > file.size - packets->next) {
            packets->is_torn = true;
            return false;
        }
        cog_decoder_web_add_bytes(packets, (const uint8_t *)file.ptr + packets->next, segment);
        packets->next += segment;
        if (segment < 255) return true;
    }
}

// ---- MP3

typedef struct mp3_frame {
    size_t size;           // in bytes, its header's 4 among them
    size_t side_offset;    // of its side information, after its header and its checksum
    size_t side_size;
    uint32_t sample_count; // of each channel
    uint32_t sample_rate, channels;
    bool is_mpeg1;
} mp3_frame;

constexpr size_t mp3_header_size = 4;

// Reads the header of a frame of Layer III: false where there is none at offset.
static bool read_mp3_frame(cog_bytes file, size_t offset, mp3_frame *frame) {
    // By MPEG-1 or not, in 8 kbit/s; the first is of a rate no header tells.
    static const uint8_t bitrates[2][15] = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20},
                                            {0, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40}};
    static const uint16_t sample_rates[] = {44100, 48000, 32000};
    const uint32_t header = (uint32_t)read_number(file, offset, mp3_header_size, true);
    const uint32_t version = header >> 19 & 3; // 3 for MPEG-1, 2 for MPEG-2 and 0 for MPEG-2.5
    const uint32_t bitrate = header >> 12 & 15, sample_rate = header >> 10 & 3;
    // 11 bits set, and the layer's 2, which are 1 for Layer III.
    if ((header & 0xffe60000) != 0xffe20000 || version == 1 || !bitrate || bitrate == 15 || sample_rate == 3) return false;
    frame->is_mpeg1 = version == 3;
    frame->sample_rate = sample_rates[sample_rate] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    frame->sample_count = frame->is_mpeg1 ? 1152 : 576;
    frame->channels = (header >> 6 & 3) == 3 ? 1 : 2;
    const bool is_padded = header >> 9 & 1, has_checksum = !(header >> 16 & 1);
    frame->size = frame->sample_count * bitrates[frame->is_mpeg1][bitrate] * 1000 / frame->sample_rate + is_padded;
    frame->side_offset = offset + mp3_header_size + (has_checksum ? 2 : 0);
    frame->side_size = frame->is_mpeg1 ? (frame->channels == 1 ? 17 : 32) : (frame->channels == 1 ? 9 : 17);
    return true;
}

// Whether two frames' headers are of one stream: of the same version and rate.
static bool are_mp3_frames_alike(cog_bytes file, size_t a, size_t b) {
    return ((read_number(file, a, mp3_header_size, true) ^ read_number(file, b, mp3_header_size, true)) & 0xfe0c00) == 0;
}

// Whether a frame starts at offset, and not bytes that only look like one's header: count like it follow, or all there
// are up to the file's end.
static bool starts_mp3_frames(cog_bytes file, size_t offset, int count) {
    mp3_frame frame;
    if (!read_mp3_frame(file, offset, &frame)) return false;
    size_t next = offset + frame.size;
    if (next == file.size) return true;
    for (int i = 0; i < count; i++) {
        if (next + mp3_header_size > file.size) return i > 0;
        if (!read_mp3_frame(file, next, &frame) || !are_mp3_frames_alike(file, offset, next)) return false;
        next += frame.size;
    }
    return true;
}

// Moves offset on to the first frame from it: false where the file has no more.
static bool find_mp3_frame(cog_bytes file, size_t *offset) {
    for (; *offset + mp3_header_size < file.size; ++*offset)
        if (starts_mp3_frames(file, *offset, 10)) return true;
    return false;
}

// Counts the samples of the frames from offset on, but of those whose bits begin in a frame before the file's first,
// which do not decode.
static uint64_t count_mp3_samples(cog_bytes file, size_t offset) {
    uint64_t sample_count = 0;
    size_t kept = 0; // the bytes of the frames before, which a frame's bits may begin in
    bool is_in_sync = false;
    for (;;) {
        if (!is_in_sync || !starts_mp3_frames(file, offset, 1)) {
            if (!find_mp3_frame(file, &offset)) return sample_count;
            is_in_sync = true;
            kept = 0;
        }
        mp3_frame frame;
        read_mp3_frame(file, offset, &frame);
        // How far back they begin: its side information's first 9 bits, or 8.
        const size_t begin = (size_t)read_number(file, frame.side_offset, 2, true) >> (frame.is_mpeg1 ? 7 : 8);
        if (begin <= kept) sample_count += frame.sample_count;
        kept = (begin < kept ? begin : kept) + (offset + frame.size - frame.side_offset - frame.side_size);
        if (kept > 511) kept = 511;
        offset += frame.size;
    }
}

bool cog_decoder_web_read_mp3_header(cog_bytes file, cog_sound_stream *stream) {
    // An ID3v1 tag and an APE one end the file, and an ID3v2 one begins it, its size in 4 numbers of 7 bits.
    if (file.size > 128 && cog_decoder_holds_at(file, file.size - 128, "TAG")) file.size -= 128;
    // Of an APE tag the native decoder leaves out the last 32 bytes alone, and so drops the frame before it.
    if (file.size > 32 && cog_decoder_holds_at(file, file.size - 32, "APETAGEX")) file.size -= 32;
    size_t offset = 0;
    if (cog_decoder_holds_at(file, 0, "ID3")) {
        offset = 10;
        for (int i = 0; i < 4; i++) offset += (size_t)(read_byte(file, 6 + (size_t)i) & 127) << 7 * (3 - i);
        if (read_byte(file, 5) & 0x10) offset += 10;
    }
    if (!find_mp3_frame(file, &offset)) return false;
    mp3_frame frame;
    read_mp3_frame(file, offset, &frame);
    stream->channels = frame.channels;
    stream->sample_rate = frame.sample_rate;
    if (stream->frame_count) return true;

    // A first frame of silence may hold a tag, which tells the number of the frames after it, then LAME's, what its
    // encoder added at each end.
    size_t tag = frame.side_offset + frame.side_size;
    const bool is_tagged = cog_decoder_holds_at(file, tag, "Xing") || cog_decoder_holds_at(file, tag, "Info");
    if (is_tagged) {
        const uint32_t fields = read_byte(file, tag + 7);
        uint64_t sample_count = read_number(file, tag + 8, 4, true) * frame.sample_count;
        tag += 8 + (fields & 1 ? 4 : 0) + (fields & 2 ? 4 : 0) + (fields & 4 ? 100 : 0) + (fields & 8 ? 4 : 0);
        if (fields & 1) {
            if (read_byte(file, tag)) {
                // A decoder adds 529 frames of its own at the start, and so ends as many later.
                const uint32_t ends = (uint32_t)read_number(file, tag + 21, 3, true);
                const uint32_t delay = (ends >> 12) + 529, padding = ends & 0xfff;
                if (sample_count >= delay) sample_count -= delay;
                if (padding > 529 && sample_count >= padding - 529) sample_count -= padding - 529;
            }
            stream->frame_count = sample_count;
            return true;
        }
        offset += frame.size;
    }
    stream->frame_count = count_mp3_samples(file, offset);
    // Without even a tag, a file of no frame that decodes is broken.
    return is_tagged || stream->frame_count;
}

// ---- WAV

// How a WAV encodes its samples: its format's tag.
enum { WAV_PCM = 1, WAV_ADPCM = 2, WAV_FLOAT = 3, WAV_ALAW = 6, WAV_MULAW = 7, WAV_IMA_ADPCM = 0x11, WAV_EXTENSIBLE = 0xfffe };

typedef struct wav_format {
    uint32_t encoding, channels, sample_rate;
    uint32_t block_size, bits; // of ADPCM's block, else of a frame; and of a sample
} wav_format;

static bool is_wav_adpcm(const wav_format *format) {
    return format->encoding == WAV_ADPCM || format->encoding == WAV_IMA_ADPCM;
}

// The bytes of a frame of any encoding but ADPCM's.
static uint32_t get_wav_frame_size(const wav_format *format) {
    return format->bits % 8 ? format->block_size : format->bits / 8 * format->channels;
}

// The frames in size bytes of samples.
static uint64_t count_wav_frames(const wav_format *format, uint64_t size) {
    const uint32_t channels = format->channels;
    if (is_wav_adpcm(format)) {
        // Blocks of 4 bits a sample after a header, whose own sample IMA's counts.
        const bool is_ima = format->encoding == WAV_IMA_ADPCM;
        const uint64_t block_count = (size + format->block_size - 1) / format->block_size;
        const uint64_t header_size = block_count * (is_ima ? 4 : 6) * channels;
        return size > header_size ? (size - header_size) * 2 / channels + (is_ima ? block_count : 0) : 0;
    }
    return size / get_wav_frame_size(format);
}

// The encoding of an AIFF's samples by its compression's name, at offset, 0 for one not read.
static uint32_t find_aiff_encoding(cog_bytes file, size_t offset) {
    static const struct {
        char name[5];
        uint8_t encoding;
    } names[] = {{"NONE", WAV_PCM},   {"raw ", WAV_PCM},   {"sowt", WAV_PCM},  {"fl32", WAV_FLOAT},
                 {"FL32", WAV_FLOAT}, {"fl64", WAV_FLOAT}, {"FL64", WAV_FLOAT}, {"alaw", WAV_ALAW},
                 {"ALAW", WAV_ALAW},  {"ulaw", WAV_MULAW}, {"ULAW", WAV_MULAW}};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (cog_decoder_holds_at(file, offset, names[i].name)) return names[i].encoding;
    return 0;
}

bool cog_decoder_web_read_wav_header(cog_bytes file, cog_sound_stream *stream) {
    const bool is_aiff = cog_decoder_holds_at(file, 0, "FORM"), is_rf64 = cog_decoder_holds_at(file, 0, "RF64");
    const bool is_big_endian = is_aiff || cog_decoder_holds_at(file, 0, "RIFX");
    // Wave64's chunks have names of 16 bytes, the first 4 as a WAV's, sizes of 8, which count both, and end on a multiple
    // of 8 bytes, where the others' end on one of 2.
    const bool is_wave64 = cog_decoder_holds_at(file, 0, "riff");
    const size_t name_size = is_wave64 ? 16 : 4, size_size = is_wave64 ? 8 : 4, alignment = is_wave64 ? 8 : 2;
    const size_t head_size = name_size + size_size;
    wav_format format = {};
    uint64_t data_size = 0, told_count = 0, long_data_size = 0;
    bool has_data = false;
    // The samples come last, but in an AIFF.
    size_t chunk = is_wave64 ? 40 : 12;
    while (chunk < file.size && file.size - chunk >= head_size && (is_aiff || !has_data)) {
        const size_t body = chunk + head_size;
        uint64_t size = read_number(file, chunk + name_size, size_size, is_big_endian);
        if (is_wave64) {
            if (size < head_size) return false;
            size -= head_size;
        }
        if (is_rf64 && cog_decoder_holds_at(file, chunk, "data")) size = long_data_size;
        if (size > file.size - body) size = file.size - body;
        if (cog_decoder_holds_at(file, chunk, "ds64")) {
            // An RF64's sizes, too large for its chunks' own.
            long_data_size = read_number(file, body + 8, 8, false);
            told_count = read_number(file, body + 16, 8, false);
        } else if (!is_aiff && cog_decoder_holds_at(file, chunk, "fmt ")) {
            format = (wav_format){.encoding = (uint32_t)read_number(file, body, 2, is_big_endian),
                                  .channels = (uint32_t)read_number(file, body + 2, 2, is_big_endian),
                                  .sample_rate = (uint32_t)read_number(file, body + 4, 4, is_big_endian),
                                  .block_size = (uint32_t)read_number(file, body + 12, 2, is_big_endian),
                                  .bits = (uint32_t)read_number(file, body + 14, 2, is_big_endian)};
            if (format.encoding == WAV_EXTENSIBLE) format.encoding = (uint32_t)read_number(file, body + 24, 2, is_big_endian);
        } else if (cog_decoder_holds_at(file, chunk, "fact") && !is_rf64) {
            // A WAV's is believed of ADPCM alone, whose blocks do not tell where the last ends.
            if (is_wave64 || format.encoding == WAV_ADPCM) told_count = read_number(file, body, size_size, is_big_endian);
        } else if (cog_decoder_holds_at(file, chunk, is_aiff ? "SSND" : "data")) {
            // An AIFF's begin with 8 bytes of where in them they start.
            if (is_aiff && size < 8) return false;
            const uint64_t start = is_aiff ? 8 + read_number(file, body, 4, true) : 0;
            data_size = size > start ? size - start : 0;
            has_data = true;
        } else if (is_aiff && cog_decoder_holds_at(file, chunk, "COMM")) {
            const bool is_compressed = cog_decoder_holds_at(file, 8, "AIFC");
            const uint32_t encoding = is_compressed ? find_aiff_encoding(file, body + 18) : WAV_PCM;
            if (!encoding) return false;
            // A-law's and µ-law's may tell the 16 bits they decode to.
            const bool is_law = encoding == WAV_ALAW || encoding == WAV_MULAW;
            const uint32_t bits = (uint32_t)read_number(file, body + 6, 2, true), bytes = is_law && bits ? 1 : (bits + 7) / 8;
            // An 80-bit float: 15 bits of exponent, then 64 of the number, its whole part first.
            const uint32_t exponent = (uint32_t)read_number(file, body + 8, 2, true) - 0x3fff;
            const uint64_t number = read_number(file, body + 10, 8, true);
            format = (wav_format){.encoding = encoding,
                                  .channels = (uint32_t)read_number(file, body, 2, true),
                                  .sample_rate = exponent < 32 ? (uint32_t)(number >> (63 - exponent)) : 0,
                                  .bits = bytes * 8};
            format.block_size = bytes * format.channels;
            told_count = read_number(file, body + 2, 4, true);
        }
        chunk = body + (size_t)size + (size_t)(-size % alignment);
    }
    if (!has_data || !format.channels || !format.sample_rate || !format.block_size || !format.bits) return false;
    // The native decoder's own limits.
    if (format.sample_rate > 384000 || format.bits > 64) return false;
    if (format.encoding != WAV_PCM && format.encoding != WAV_ADPCM && format.encoding != WAV_FLOAT &&
        format.encoding != WAV_ALAW && format.encoding != WAV_MULAW && format.encoding != WAV_IMA_ADPCM) {
        snprintf(stream->why, sizeof stream->why, "the WAV does not decode: its samples are encoded as 0x%04x",
                 (unsigned)format.encoding);
        return false;
    }
    if ((format.encoding == WAV_ALAW || format.encoding == WAV_MULAW) && get_wav_frame_size(&format) != format.channels)
        return false;
    const uint64_t frame_count = told_count ? told_count : count_wav_frames(&format, data_size);
    // ADPCM's blocks of headers alone are broken, where the others' may hold no sound.
    if (!frame_count && is_wav_adpcm(&format)) return false;
    stream->channels = format.channels;
    stream->sample_rate = format.sample_rate;
    if (!stream->frame_count) stream->frame_count = frame_count;
    return true;
}
