// The readers of images' headers, against what each file's decoder gives, whole, cut short and lying; and of sounds'
// headers, the web's (web.h; architecture.md, Decoders: On the web) and an Ogg's (ogg.h), checked by
// themselves: an Ogg Opus's, whose native decoder opens by it too; natively, where cog's decoders are beside it, each other
// format's rate, channels and exact length against what they tell, of each file whole and cut short at every one of its
// first bytes and at many of its others; an Ogg's packets, and an MP3's, decoded natively by cog's decoder; and a WAV's
// stream against that decoder's, in every encoding, size and container it reads. On the web every sound the other tests
// open is opened by it.
//
// fixtures/checksums.mp3 is files.h's clicks.mp3 with a checksum in each frame, whose tag, which LAME writes where one with
// none has it, cog's decoder does not find.

#include "audio/sounds.h"
#include "decoder/files.h"
#include "decoder/memory.h"
#include "decoder/ogg.h"
#include "decoder/reads.h"
#include "gfx/images.h"
#include "gfx/ktx2.h"
#include "test.h"

#include <stdio.h>

#if defined(__wasm__)
#include "decoder/web/web.h"
#else
// No native library holds them.
#include "decoder/web/headers.c"
#include "decoder/web/wav_stream.c"
#endif

static const uint8_t checksums_mp3[] = {
#embed "fixtures/checksums.mp3"
};

// ---- Images

typedef struct image_file {
    cog_bytes file;
    cog_size size;  // of its image, decoded
    uint64_t bytes; // likewise
    size_t header;  // how much of the file tells it
} image_file;

static const image_file image_files[] = {
    {COG_BYTES(rgba_png), {4, 4}, 4 * 4 * 4, 24},
    {COG_BYTES(quadrants_jpg), {16, 16}, 16 * 16 * 4, 0},
    {COG_BYTES(progressive_jpg), {16, 16}, 16 * 16 * 4, 0},
    {COG_BYTES(gradient_webp), {70, 38}, 70 * 38 * 4, 30},    // lossy
    {COG_BYTES(soft_webp), {70, 38}, 70 * 38 * 4, 30},        // extended, with an alpha
    {COG_BYTES(every_alpha_webp), {16, 16}, 16 * 16 * 4, 25}, // lossless
    {COG_BYTES(quadrants_bc7_ktx2), {16, 16}, 336, 80},       // 16, 4 and 1 blocks of 16 bytes
};

// The bytes file's header tells of, 0 where it tells nothing.
static uint64_t read_told_bytes(cog_bytes file) {
    cog_decoder_image_header header;
    return cog_decoder_read_image_header(file, &header) ? header.bytes : 0;
}

TEST_CHILD(counts_images) {
    cog_decoder_register_builtins();
    for (size_t i = 0; i < sizeof image_files / sizeof *image_files; i++) {
        const image_file *image = &image_files[i];
        const bool is_ktx2 = cog_decoder_find_image_format(image->file) == COG_DECODER_IMAGE_KTX2;
        cog_decoder_image_header header;
        CHECK(cog_decoder_read_image_header(image->file, &header));
        CHECK_EQ_UINT(image->bytes, header.bytes);
        CHECK(header.size.w == image->size.w && header.size.h == image->size.h);
        CHECK_EQ_INT(is_ktx2 ? COG_GFX_FORMAT_BC7 : COG_GFX_FORMAT_RGBA8, header.format);
        CHECK_EQ_UINT(is_ktx2 ? 3 : 1, header.mip_count);
        size_t cut = image->file.size;
        while (cut && read_told_bytes((cog_bytes){image->file.ptr, cut - 1})) cut--;
        if (image->header) CHECK_EQ_UINT(image->header, cut);
        else CHECK(cut > 2 && cut < image->file.size);
        for (; cut; cut--) CHECK_EQ_UINT(0, read_told_bytes((cog_bytes){image->file.ptr, cut - 1}));
    }
}

// Files whose sizes are not to be believed: none overflows, and a KTX2 tells no more than it holds.
TEST_CHILD(counts_lies) {
    cog_decoder_register_builtins();
    uint8_t png[sizeof rgba_png];
    memcpy(png, rgba_png, sizeof png);
    memset(png + 16, 0xff, 8);
    CHECK_EQ_UINT(UINT32_MAX * 4ull, read_told_bytes(COG_BYTES(png)));
    ktx2_file ktx2 = make_ktx2(&compressed_formats[0], 1);
    put_ktx2(&ktx2, KTX2_PIXEL_WIDTH, 4, INT32_MAX & ~0xff);
    put_ktx2(&ktx2, KTX2_PIXEL_HEIGHT, 4, INT32_MAX & ~0xff);
    put_ktx2(&ktx2, KTX2_LEVEL_COUNT, 4, UINT32_MAX);
    CHECK_EQ_UINT(ktx2.size, read_told_bytes(ktx2_bytes(&ktx2)));
    // A JPEG with nothing but segments of no length after its start, and one that goes round no segment for good.
    static const uint8_t endless[] = {0xff, 0xd8, 0xff, 0xe0, 0, 0, 0xff, 0xe0, 0, 0, 0xff};
    CHECK_EQ_UINT(0, read_told_bytes(COG_BYTES(endless)));
}

TEST_CHILD(counts_registered_alone) {
    cog_decoder_register_jpeg();
    CHECK_EQ_UINT(0, read_told_bytes(COG_BYTES(rgba_png)));
    CHECK_EQ_UINT(16 * 16 * 4, read_told_bytes(COG_BYTES(quadrants_jpg)));
}

TEST(an_images_header_tells_what_it_decodes_to_and_a_cut_or_lying_ones_no_more_bytes_than_can_be) {
    struct test_child child;
    SPAWN(counts_images, &child);
    CHECK_EQ_STR("", child.output);
    SPAWN(counts_lies, &child);
    CHECK_EQ_STR("", child.output);
    SPAWN(counts_registered_alone, &child);
    CHECK_EQ_STR("", child.output);
}

// ---- Sounds

static void check_opus(cog_bytes file, uint64_t frames) {
    cog_sound_stream stream = {};
    CHECK(cog_decoder_read_ogg_header(file, &stream));
    CHECK_EQ_UINT(2, stream.channels);
    CHECK_EQ_UINT(48000, stream.sample_rate);
    CHECK_EQ_UINT(frames, stream.frame_count);
}

TEST(an_ogg_opus_header_tells_48_khz_and_the_frames_between_what_it_skips_and_its_last_pages_end) {
    check_opus(COG_BYTES(sine_opus), 48000);
    // Its original's rate, which is not what it decodes at.
    static uint8_t changed[sizeof sine_opus];
    memcpy(changed, sine_opus, sizeof changed);
    changed[40] = 0x44, changed[41] = 0xac, changed[42] = changed[43] = 0;
    check_opus(COG_BYTES(changed), 48000);
    // A skip of 0 leaves its frames in.
    changed[38] = changed[39] = 0;
    check_opus(COG_BYTES(changed), 48312);
    // A length already known is taken as it is.
    cog_sound_stream known = {.frame_count = 7};
    CHECK(cog_decoder_read_ogg_header(COG_BYTES(sine_opus), &known));
    CHECK_EQ_UINT(7, known.frame_count);
    // One that ends before what it skips, and one of its headers alone, have no sound.
    changed[38] = changed[39] = 0xff;
    cog_sound_stream stream = {};
    CHECK(!cog_decoder_read_ogg_header(COG_BYTES(changed), &stream));
    CHECK(!cog_decoder_read_ogg_header((cog_bytes){sine_opus, 100}, &stream));
}

// A page of an Ogg Opus: one packet of 1 byte, which tells 480 frames, or where place is of none, 255 bytes of one that
// goes on.
static size_t put_page(uint8_t *page, uint8_t flags, uint64_t place) {
    const uint8_t segment = place == UINT64_MAX ? 255 : 1;
    memset(page, 0, 28 + segment);
    memcpy(page, "OggS", 4);
    page[5] = flags;
    for (int i = 0; i < 8; i++) page[6 + i] = (uint8_t)(place >> 8 * i);
    page[26] = 1;
    page[27] = segment;
    return 28 + (size_t)segment;
}

TEST(an_oggs_length_is_its_last_whole_pages_that_ends_a_packet_past_damaged_ones_and_not_past_the_streams_end) {
    // The headers, sine.opus's first two pages, then pages of the test's.
    constexpr size_t header_size = opus_first_page;
    static uint8_t file[1024];
    memcpy(file, sine_opus, header_size);
    size_t size = header_size + put_page(file + header_size, 0, 480);
    check_opus((cog_bytes){file, size}, 480 - 312);
    // One no packet ends in tells nothing.
    size += put_page(file + size, 0, UINT64_MAX);
    check_opus((cog_bytes){file, size}, 480 - 312);
    // A damaged one is passed over.
    const size_t damaged = size;
    size += put_page(file + size, 0, 6000);
    file[damaged] = 'o';
    size += put_page(file + size, 4, 7000);
    check_opus((cog_bytes){file, size}, 7000 - 312);
    // What follows the stream's last page is another's.
    size += put_page(file + size, 0, 9000);
    check_opus((cog_bytes){file, size}, 7000 - 312);
}

TEST(an_ogg_opus_starts_where_its_first_page_ends_less_the_frames_its_packets_first_bytes_tell) {
    // Each packet's 2 first bytes: its mode and length, in 5 bits, how its parts are packed, in 2, then their number.
    static const struct {
        uint8_t head, count;
        uint32_t frames;
    } packets[] = {{0 << 3, 0, 480},       {1 << 3, 0, 960},       {2 << 3, 0, 1920},      {11 << 3, 0, 2880},
                   {12 << 3, 0, 480},      {15 << 3, 0, 960},      {16 << 3, 0, 120},      {29 << 3, 0, 240},
                   {30 << 3, 0, 480},      {31 << 3, 0, 960},      {31 << 3 | 1, 0, 1920}, {31 << 3 | 2, 0, 1920},
                   {31 << 3 | 3, 6, 5760}, {16 << 3 | 3, 0xc0 | 48, 5760}};
    constexpr size_t header_size = opus_first_page;
    static uint8_t file[512];
    for (size_t i = 0; i < sizeof packets / sizeof *packets; i++) {
        memcpy(file, sine_opus, header_size);
        size_t size = header_size;
        // A page none ends in, the end of its packet and another one, which tell where the first two end, and one more.
        put_page(file + size, 0, UINT64_MAX);
        file[size + 28] = packets[i].head, file[size + 29] = packets[i].count;
        size += 28 + 255;
        put_page(file + size, 1, 100'000);
        file[size + 26] = 2, file[size + 27] = 1, file[size + 28] = 2, file[size + 29] = 0xff;
        file[size + 30] = packets[i].head, file[size + 31] = packets[i].count;
        size += 32;
        size += put_page(file + size, 4, 101'000);
        check_opus((cog_bytes){file, size}, 1000 + 2 * packets[i].frames - 312);
    }
}

TEST_CHILD(reads_ogg_packets) {
    compose_counting_core();
    // clicks.ogg's three headers and its sound's packets, and of each file cut short those that are whole in it.
    static uint8_t bytes[sizeof clicks_ogg];
    constexpr size_t clicks_packets = 38;
    static size_t ends[clicks_packets + 1];
    size_t count = 0, size = 0;
    cog_decoder_packets packets = {};
    while (cog_decoder_read_ogg_packet(COG_BYTES(clicks_ogg), &packets)) {
        CHECK(count < clicks_packets);
        CHECK(packets.size > size);
        size = packets.size;
        ends[++count] = size;
    }
    CHECK_EQ_UINT(clicks_packets, count);
    CHECK(!packets.is_torn);
    CHECK_EQ_UINT(30, ends[1]);
    CHECK(memcmp(packets.bytes, "\1vorbis", 7) == 0);
    CHECK(memcmp(packets.bytes + ends[1], "\3vorbis", 7) == 0);
    CHECK(memcmp(packets.bytes + ends[2], "\5vorbis", 7) == 0);
    CHECK(size <= sizeof bytes);
    memcpy(bytes, packets.bytes, size);
    core_api->free(packets.bytes);
    size_t most = 0;
    for (size_t cut = 0; cut < sizeof clicks_ogg; cut++) {
        packets = (cog_decoder_packets){};
        size_t whole = 0;
        while (cog_decoder_read_ogg_packet((cog_bytes){clicks_ogg, cut}, &packets)) {
            CHECK_EQ_UINT(ends[++whole], packets.size);
            CHECK(memcmp(bytes, packets.bytes, packets.size) == 0);
        }
        CHECK(whole == most || whole == most + 1);
        // One that ends between two pages holds no torn one.
        CHECK(packets.is_torn || !cut || packets.next == cut);
        most = whole;
        core_api->free(packets.bytes);
    }
    CHECK_EQ_UINT(clicks_packets - 1, most);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(an_oggs_packets_are_read_in_order_and_of_one_cut_short_those_that_are_whole) {
    SPAWN_SILENT(reads_ogg_packets);
}

// ---- MP3s of silent frames, each a header and zeros, and of a first one with a tag

typedef struct mp3_kind {
    uint8_t version, rate; // the header's numbers: 3 MPEG-1, 2 MPEG-2 and 0 MPEG-2.5; and 0 to 2
    bool is_mono, has_checksum;
    const char *tag;       // "Xing", "Info" or none
    uint8_t fields;        // of the tag: 1 the number of frames, 2 bytes, 4 a table and 8 a quality
    uint32_t sample_rate, frame_count;
} mp3_kind;

constexpr uint32_t mp3_silent_frames = 20;

static cog_bytes write_mp3(const mp3_kind *kind) {
    static uint8_t bytes[(mp3_silent_frames + 1) * 1152];
    memset(bytes, 0, sizeof bytes);
    // 128 kbit/s in MPEG-1 and 80 in the others.
    const uint32_t samples = kind->version == 3 ? 1152 : 576, bitrate = kind->version == 3 ? 128000 : 80000;
    const uint32_t frame_size = samples / 8 * bitrate / kind->sample_rate;
    const uint32_t count = mp3_silent_frames + (kind->tag != nullptr);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *frame = bytes + i * frame_size;
        frame[0] = 0xff;
        frame[1] = (uint8_t)(0xe0 | kind->version << 3 | 1 << 1 | !kind->has_checksum);
        frame[2] = (uint8_t)(9 << 4 | kind->rate << 2);
        frame[3] = kind->is_mono ? 0xc0 : 0;
    }
    if (kind->tag) {
        const uint32_t side = kind->version == 3 ? (kind->is_mono ? 17 : 32) : (kind->is_mono ? 9 : 17);
        uint8_t *tag = bytes + 4 + (kind->has_checksum ? 2 : 0) + side;
        memcpy(tag, kind->tag, 4);
        tag[7] = kind->fields;
        tag += 8;
        if (kind->fields & 1) tag[3] = mp3_silent_frames, tag += 4;
        if (kind->fields & 2) tag += 4;
        if (kind->fields & 4) memset(tag, 0x33, 100), tag += 100;
        if (kind->fields & 8) tag += 4;
        // The encoder's delay of 576 and padding of 1000, 12 bits each.
        memcpy(tag, "LAME3.100", 9);
        tag[21] = 576 >> 4, tag[22] = (576 & 15) << 4 | 1000 >> 8, tag[23] = 1000 & 255;
    }
    return (cog_bytes){bytes, (size_t)count * frame_size};
}

// What LAME's tag trims: the delay and a decoder's 529, and the padding but those.
constexpr uint32_t mp3_trimmed = 576 + 529 + 1000 - 529;

static const mp3_kind mp3_kinds[] = {
    {3, 0, .sample_rate = 44100, .frame_count = mp3_silent_frames * 1152},
    {3, 1, .is_mono = true, .sample_rate = 48000, .frame_count = mp3_silent_frames * 1152},
    {3, 2, .has_checksum = true, .sample_rate = 32000, .frame_count = mp3_silent_frames * 1152},
    {2, 0, .is_mono = true, .sample_rate = 22050, .frame_count = mp3_silent_frames * 576},
    {2, 1, .sample_rate = 24000, .frame_count = mp3_silent_frames * 576},
    {0, 2, .sample_rate = 8000, .frame_count = mp3_silent_frames * 576},
    {3, 0, .tag = "Info", .fields = 1, .sample_rate = 44100, .frame_count = mp3_silent_frames * 1152 - mp3_trimmed},
    {3, 1, .tag = "Xing", .fields = 15, .sample_rate = 48000, .frame_count = mp3_silent_frames * 1152 - mp3_trimmed},
    {3, 0, true, true, "Xing", 7, 44100, mp3_silent_frames * 1152 - mp3_trimmed},
    {2, 1, false, true, "Info", 9, 24000, mp3_silent_frames * 576 - mp3_trimmed},
    {2, 0, true, false, "Xing", 5, 22050, mp3_silent_frames * 576 - mp3_trimmed},
    // A tag that does not tell their number is no more than a frame left out.
    {3, 0, .tag = "Xing", .fields = 14, .sample_rate = 44100, .frame_count = mp3_silent_frames * 1152},
};

TEST(an_mp3s_header_tells_each_rate_mono_and_stereo_with_a_checksum_and_with_each_tag) {
    for (size_t i = 0; i < sizeof mp3_kinds / sizeof *mp3_kinds; i++) {
        cog_sound_stream stream = {};
        CHECK(cog_decoder_web_read_mp3_header(write_mp3(&mp3_kinds[i]), &stream));
        CHECK_EQ_UINT(mp3_kinds[i].is_mono ? 1 : 2, stream.channels);
        CHECK_EQ_UINT(mp3_kinds[i].sample_rate, stream.sample_rate);
        CHECK_EQ_UINT(mp3_kinds[i].frame_count, stream.frame_count);
    }
}

TEST(an_mp3_of_another_layer_or_of_a_free_bitrate_is_broken) {
    for (int i = 0; i < 2; i++) {
        cog_bytes file = write_mp3(&mp3_kinds[0]);
        uint8_t *bytes = (uint8_t *)file.ptr;
        for (size_t at = 0; at < file.size; at += 417)
            if (i) bytes[at + 1] = 0xfd;
            else bytes[at + 2] = 0;
        cog_sound_stream stream = {};
        CHECK(!cog_decoder_web_read_mp3_header(file, &stream));
    }
}

#if !defined(__wasm__)
static const uint8_t long_mp3[] = {
#embed "../audio/builtin/fixtures/long.mp3"
};

typedef bool (*read_header_fn)(cog_bytes file, cog_sound_stream *stream);

// Checks that the reader tells of file what cog's decoder does, or finds it broken too.
static void check_header(cog_bytes file, read_header_fn read_header) {
    cog_sound_stream decoder = {}, header = {};
    const bool is_open = cog_decoder_open_sound(file, &decoder) == COG_DECODER_DONE;
    const bool is_read = read_header(file, &header);
    if (is_read != is_open || header.frame_count != decoder.frame_count)
        printf("%.4s of %zu bytes: %s\n", (const char *)file.ptr, file.size, decoder.why);
    CHECK_EQ_INT(is_open, is_read);
    if (!is_open) return;
    CHECK_EQ_UINT(decoder.channels, header.channels);
    CHECK_EQ_UINT(decoder.sample_rate, header.sample_rate);
    CHECK_EQ_UINT(decoder.frame_count, header.frame_count);
    cog_decoder_close_stream(&decoder);
}

// The same of file whole, and cut to each size up to first and to every step-th after, each in memory of its own size, so
// that a sanitizer sees a read past its end.
static void check_headers(cog_bytes file, size_t first, size_t step, read_header_fn read_header) {
    check_header(file, read_header);
    // From where its bytes tell its format.
    for (size_t size = 36; size < file.size; size += size < first ? 1 : step) {
        uint8_t *cut = core_api->alloc(size);
        memcpy(cut, file.ptr, size);
        check_header((cog_bytes){cut, size}, read_header);
        core_api->free(cut);
    }
}

TEST_CHILD(compares_oggs) {
    compose_core();
    cog_decoder_register_vorbis();
    check_headers(COG_BYTES(sine_ogg), 100, 97, cog_decoder_read_ogg_header);
}

TEST_CHILD(compares_mp3s) {
    compose_core();
    cog_decoder_register_mp3();
    check_headers(COG_BYTES(sine_mp3), 1000, 97, cog_decoder_web_read_mp3_header);
    check_headers(tag_mp3(), 1000, 97, cog_decoder_web_read_mp3_header);
    check_header(COG_BYTES(long_mp3), cog_decoder_web_read_mp3_header);
    for (size_t i = 0; i < sizeof mp3_kinds / sizeof *mp3_kinds; i++)
        check_headers(write_mp3(&mp3_kinds[i]), 0, 97, cog_decoder_web_read_mp3_header);

    // Begun midway, so that its first frames need bits of frames that are gone; with bytes that are no frame's midway;
    // and with a tag at each end, an ID3v2 one of 200 bytes and an ID3v1 one.
    static uint8_t changed[210 + sizeof sine_mp3 + 128];
    const size_t frame = 208 * 5; // near a frame's start: 5 of 208 or 209 bytes
    size_t start = frame;
    while (sine_mp3[start] != 0xff || (sine_mp3[start + 1] & 0xe0) != 0xe0) start++;
    check_header((cog_bytes){sine_mp3 + start, sizeof sine_mp3 - start}, cog_decoder_web_read_mp3_header);
    memcpy(changed, sine_mp3, start);
    memset(changed + start, 0x55, 77);
    memcpy(changed + start + 77, sine_mp3 + start, sizeof sine_mp3 - start);
    check_header((cog_bytes){changed, sizeof sine_mp3 + 77}, cog_decoder_web_read_mp3_header);
    memset(changed, 0, sizeof changed);
    memcpy(changed, "ID3\4\0\0\0\0\1\x48", 10);
    memcpy(changed + 210, sine_mp3, sizeof sine_mp3);
    memcpy(changed + 210 + sizeof sine_mp3, "TAG", 3);
    check_header(COG_BYTES(changed), cog_decoder_web_read_mp3_header);
    cog_sound_stream stream = {};
    CHECK(cog_decoder_web_read_mp3_header(COG_BYTES(changed), &stream));
    CHECK_EQ_UINT(mp3_frames, stream.frame_count);
    // An ID3v2 tag may have a footer of 10 bytes more, and an APE tag ends in 32.
    changed[5] = 0x10;
    changed[8] = 1, changed[9] = 0x3e; // 190 bytes, and the footer's
    memcpy(changed + sizeof changed - 32, "APETAGEX", 8);
    changed[210 + sizeof sine_mp3] = 0;
    check_header(COG_BYTES(changed), cog_decoder_web_read_mp3_header);
}

static void put_chunk(file_writer *writer, const char *name, const void *bytes, uint32_t size) {
    put_text(writer, name);
    put_number(writer, size, 4);
    put_bytes(writer, bytes, size);
    if (size % 2) put_number(writer, 0, 1);
}

// Checks a WAV of 16-bit stereo, or of format where that is given, with a chunk of an odd size, one another container's,
// and a fact before its samples.
static void check_chunks(const uint8_t *format, uint32_t format_size, uint32_t frames) {
    static const uint8_t stereo[] = {1, 0, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xee, 2, 0, 4, 0, 16, 0}, samples[32] = {};
    file_writer writer = {};
    put_text(&writer, "RIFF");
    put_number(&writer, 0, 4);
    put_text(&writer, "WAVE");
    put_chunk(&writer, "LIST", "INFOx", 5);
    put_chunk(&writer, "fmt ", format ? format : stereo, format ? format_size : sizeof stereo);
    put_chunk(&writer, "COMM", (uint8_t[18]){0, 1, 0, 0, 0, 9, 0, 8, 0x40, 0x0e, 0xac, 0x44}, 18);
    put_chunk(&writer, "SSND", (uint8_t[10]){}, 10);
    put_chunk(&writer, "fact", (uint8_t[4]){5}, 4);
    put_chunk(&writer, "data", samples, sizeof samples);
    const cog_bytes file = {writer.bytes, writer.size};
    check_headers(file, writer.size, 1, cog_decoder_web_read_wav_header);
    cog_sound_stream stream = {};
    CHECK(cog_decoder_web_read_wav_header(file, &stream));
    CHECK_EQ_UINT(frames, stream.frame_count);
}

TEST_CHILD(compares_wavs) {
    compose_core();
    cog_decoder_register_wav();
    file_writer writer;
    for (int bits = 16; bits <= 32; bits += 8)
        check_headers(write_riff(&writer, "RIFF", false, bits), 100, 1, cog_decoder_web_read_wav_header);
    check_headers(write_riff(&writer, "RIFX", true, 16), 100, 1, cog_decoder_web_read_wav_header);
    check_headers(write_rf64(&writer), 200, 1, cog_decoder_web_read_wav_header);
    check_headers(write_wave64(&writer), 200, 1, cog_decoder_web_read_wav_header);
    check_headers(write_aiff(&writer, false), 100, 1, cog_decoder_web_read_wav_header);
    check_headers(write_aiff(&writer, true), 100, 1, cog_decoder_web_read_wav_header);
    check_chunks(nullptr, 0, 8);
    // An extensible one, whose encoding, floats, is in its extension; and ADPCM's, whose fact is believed.
    static const uint8_t extensible[40] = {0xfe, 0xff, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xdc, 5, 0, 8, 0, 32, 0,
                                           22,   0,    32, 0, 3,   0,    0, 0, 3, 0,    0, 0, 0, 0, 16, 0,
                                           0x80, 0,    0,  0xaa, 0, 0x38, 0x9b, 0x71};
    check_chunks(extensible, sizeof extensible, 4);
    static const uint8_t adpcm[] = {2, 0, 1, 0, 0x80, 0xbb, 0, 0, 0, 0xee, 2, 0, 32, 0, 4, 0};
    check_chunks(adpcm, sizeof adpcm, 5);

    static const uint8_t samples[64] = {};
    // G.711's two, 64-bit floats, and one not read. ADPCM's blocks are of 1 byte here, which hold no sound.
    static const int encodings[][2] = {{6, 8}, {7, 8}, {3, 64}, {2, 8}, {0x11, 8}, {0x028f, 8}};
    for (size_t i = 0; i < sizeof encodings / sizeof *encodings; i++)
        check_headers(write_encoded(&writer, encodings[i][0], encodings[i][1], samples, sizeof samples), 200, 1,
                      cog_decoder_web_read_wav_header);
    // ADPCM in blocks of 32 bytes.
    for (int encoding = 2; encoding <= 0x11; encoding += 0x11 - 2) {
        cog_bytes file = write_encoded(&writer, encoding, 4, samples, sizeof samples);
        writer.bytes[32] = 32;
        check_headers(file, 200, 1, cog_decoder_web_read_wav_header);
        cog_sound_stream stream = {};
        CHECK(cog_decoder_web_read_wav_header(file, &stream));
        CHECK_EQ_UINT(encoding == 2 ? 104 : 114, stream.frame_count);
    }
}

TEST(a_header_tells_what_cogs_decoder_does_of_a_file_whole_or_cut_short) {
    SPAWN_SILENT(compares_oggs);
    SPAWN_SILENT(compares_mp3s);
    SPAWN_SILENT(compares_wavs);
}

// ---- An MP3's packets

// The frames of file that cog's decoder gives, at most `most` of them, in out: how many, and what it told in stream, which
// is closed.
static uint32_t decode_natively(cog_bytes file, float *out, uint32_t most, cog_sound_stream *stream) {
    cog_sound_stream opened = {};
    if (cog_decoder_open_sound(file, &opened) != COG_DECODER_DONE) return 0;
    *stream = opened;
    uint32_t count = 0, frames;
    do {
        cog_decoder_read_stream(&opened, out + count * opened.channels, most - count, &frames);
        count += frames;
    } while (frames && count < most);
    cog_decoder_close_stream(&opened);
    return count;
}

// Checks that file's packets, one after another, decode to what file does, once what each left out and those skipped are
// left out, as the browser's are; and that they are that many, silent ones among them.
static void check_mp3_packets(cog_bytes file, uint32_t left_out_count) {
    constexpr uint32_t most = 80000;
    static float expected[2 * most], decoded[2 * most];
    static bool is_left_out[256];
    cog_sound_stream stream = {};
    const uint32_t expected_count = decode_natively(file, expected, most, &stream);
    const uint32_t channels = stream.channels, frame_count = (uint32_t)stream.frame_count;

    cog_decoder_packets packets = {};
    CHECK(cog_decoder_web_describe_mp3(file, &packets));
    CHECK_EQ_UINT(0, packets.size);
    uint32_t count = 0, left_out = 0;
    while (cog_decoder_web_read_mp3_packet(file, &packets)) {
        CHECK(count < sizeof is_left_out);
        is_left_out[count++] = packets.is_left_out;
        left_out += packets.is_left_out;
    }
    CHECK(is_left_out[0]);
    CHECK_EQ_UINT(left_out_count, left_out);
    CHECK_EQ_UINT(count * packets.packet_frames,
                  decode_natively((cog_bytes){packets.bytes, packets.size}, decoded, most, &stream));

    uint32_t skipped = packets.skipped_frames, given = 0;
    for (uint32_t i = 0; i < count * packets.packet_frames && given < frame_count; i++) {
        const float *frame = decoded + i * channels;
        if (is_left_out[i / packets.packet_frames]) continue;
        if (skipped) {
            skipped--;
            continue;
        }
        for (uint32_t channel = 0; channel < channels; channel++)
            CHECK_EQ_FLOAT(expected[given * channels + channel], frame[channel], 0);
        given++;
    }
    CHECK_EQ_UINT(expected_count, given);
    core_api->free(packets.bytes);
}

TEST_CHILD(reads_mp3_packets) {
    compose_counting_core();
    cog_decoder_register_mp3();
    check_mp3_packets(COG_BYTES(sine_mp3), 1);
    check_mp3_packets(tag_mp3(), 1);
    check_mp3_packets(COG_BYTES(clicks_mp3), 1);
    for (size_t i = 0; i < sizeof mp3_kinds / sizeof *mp3_kinds; i++) check_mp3_packets(write_mp3(&mp3_kinds[i]), 1);
    check_mp3_packets(COG_BYTES(checksums_mp3), 1);
    constexpr size_t frame = 384; // its sound's first
    CHECK_EQ_UINT((uint32_t)checksums_mp3[frame + 4] << 8 | checksums_mp3[frame + 5],
                  compute_mp3_checksum(checksums_mp3 + frame, 32));
    // Begun midway, their bits up to 508 bytes back, so that their first 3 frames are missing some.
    constexpr size_t second = 1392, second_checksums = 1440; // where their sound's frames, from 0, begin
    check_mp3_packets((cog_bytes){clicks_mp3 + second, sizeof clicks_mp3 - second}, 1 + 3);
    check_mp3_packets((cog_bytes){checksums_mp3 + second_checksums, sizeof checksums_mp3 - second_checksums}, 1 + 3);
    // Torn by bytes that are no frame's, after which it starts anew, its next frames missing some. The first has too few
    // frames before them to tell that they are ones, and so starts after them.
    static const struct {
        size_t offset;
        uint32_t left_out_count;
    } tears[] = {{2208, 1 + 4}, {3648, 1 + 1 + 3}}; // where its sound's frames 5 and 11, from 0, begin
    for (size_t i = 0; i < sizeof tears / sizeof *tears; i++) {
        static uint8_t torn[sizeof clicks_mp3 + 77];
        const size_t offset = tears[i].offset;
        memcpy(torn, clicks_mp3, offset);
        memset(torn + offset, 0x55, 77);
        memcpy(torn + offset + 77, clicks_mp3 + offset, sizeof clicks_mp3 - offset);
        check_mp3_packets(COG_BYTES(torn), tears[i].left_out_count);
    }
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(an_mp3s_packets_decode_to_its_frames_after_silence_where_its_decoder_starts_anew_or_is_missing_bits) {
    SPAWN_SILENT(reads_mp3_packets);
}

// ---- A WAV's stream

typedef struct wav_kind {
    const char *container;   // "RIFF", "RIFX", "AIFF" or an AIFC's compression
    int encoding, bits, channels;
    uint32_t block_size;     // ADPCM's
} wav_kind;

static const wav_kind wav_kinds[] = {
    {"RIFF", COG_DECODER_WAV_PCM, 8, 2},      {"RIFF", COG_DECODER_WAV_PCM, 12, 2},
    {"RIFF", COG_DECODER_WAV_PCM, 16, 1},     {"RIFF", COG_DECODER_WAV_PCM, 24, 2},
    {"RIFF", COG_DECODER_WAV_PCM, 32, 1},     {"RIFF", COG_DECODER_WAV_PCM, 40, 2},
    {"RIFF", COG_DECODER_WAV_PCM, 48, 1},     {"RIFF", COG_DECODER_WAV_PCM, 56, 1},
    {"RIFF", COG_DECODER_WAV_PCM, 64, 2},     {"RIFF", COG_DECODER_WAV_FLOAT, 16, 1},
    {"RIFF", COG_DECODER_WAV_FLOAT, 32, 2},   {"RIFF", COG_DECODER_WAV_FLOAT, 64, 1},
    {"RIFF", COG_DECODER_WAV_ALAW, 8, 1},     {"RIFF", COG_DECODER_WAV_ALAW, 8, 2},
    {"RIFF", COG_DECODER_WAV_MULAW, 8, 1},    {"RIFF", COG_DECODER_WAV_MULAW, 8, 2},
    {"RIFF", COG_DECODER_WAV_ADPCM, 4, 1, 64},     {"RIFF", COG_DECODER_WAV_ADPCM, 4, 2, 128},
    {"RIFF", COG_DECODER_WAV_IMA_ADPCM, 4, 1, 64}, {"RIFF", COG_DECODER_WAV_IMA_ADPCM, 4, 2, 128},
    {"RIFX", COG_DECODER_WAV_PCM, 8, 1},      {"RIFX", COG_DECODER_WAV_PCM, 24, 2},
    {"RIFX", COG_DECODER_WAV_FLOAT, 32, 1},   {"RIFX", COG_DECODER_WAV_FLOAT, 64, 2},
    {"AIFF", COG_DECODER_WAV_PCM, 8, 2},      {"AIFF", COG_DECODER_WAV_PCM, 16, 1},
    {"AIFF", COG_DECODER_WAV_PCM, 24, 2},     {"AIFF", COG_DECODER_WAV_PCM, 32, 1},
    {"raw ", COG_DECODER_WAV_PCM, 8, 1},      {"raw ", COG_DECODER_WAV_PCM, 16, 2},
    {"sowt", COG_DECODER_WAV_PCM, 8, 1},      {"sowt", COG_DECODER_WAV_PCM, 16, 2},
    {"NONE", COG_DECODER_WAV_PCM, 24, 1},     {"fl32", COG_DECODER_WAV_FLOAT, 32, 2},
    {"FL64", COG_DECODER_WAV_FLOAT, 64, 1},   {"alaw", COG_DECODER_WAV_ALAW, 16, 1},
    {"ULAW", COG_DECODER_WAV_MULAW, 8, 2},
};

constexpr uint32_t wav_samples_size = 1536;

// A sound of kind of wav_samples_size bytes of samples, every byte's value among them and floats of all sizes, ADPCM's
// blocks with headers that hold.
static cog_bytes write_kind(const wav_kind *kind) {
    static uint8_t file[wav_samples_size + 64];
    uint8_t samples[wav_samples_size];
    uint32_t state = 1;
    for (uint32_t i = 0; i < sizeof samples; i++) {
        state = state * 1664525 + 1013904223;
        samples[i] = i < 256 ? (uint8_t)i : (uint8_t)(state >> 24);
    }
    const bool is_ima = kind->encoding == COG_DECODER_WAV_IMA_ADPCM;
    for (uint32_t block = 0; kind->block_size && block < sizeof samples; block += kind->block_size)
        for (int channel = 0; channel < kind->channels; channel++) {
            uint8_t *number = samples + block + (is_ima ? 4 * channel + 2 : channel);
            *number = (uint8_t)(*number % (is_ima ? 89 : 7));
            // A step that never stops growing is not a sound's.
            if (!is_ima) samples[block + (uint32_t)kind->channels + 2 * (uint32_t)channel + 1] = 0;
        }
    file_writer writer = {.is_big_endian = strcmp(kind->container, "RIFF") != 0};
    const uint32_t frame_size = kind->block_size ? kind->block_size : (uint32_t)((kind->bits + 7) / 8 * kind->channels);
    if (writer.is_big_endian && strcmp(kind->container, "RIFX") != 0) {
        const bool is_aiff = !strcmp(kind->container, "AIFF");
        // A-law's and µ-law's take a byte, whatever they tell.
        const uint32_t size = kind->encoding == COG_DECODER_WAV_PCM || kind->encoding == COG_DECODER_WAV_FLOAT
                                  ? frame_size
                                  : (uint32_t)kind->channels;
        put_text(&writer, "FORM");
        put_number(&writer, sizeof samples + (is_aiff ? 46 : 52), 4);
        put_text(&writer, is_aiff ? "AIFF" : "AIFC");
        put_text(&writer, "COMM");
        put_number(&writer, is_aiff ? 18 : 24, 4);
        put_number(&writer, (uint64_t)kind->channels, 2);
        put_number(&writer, sizeof samples / size, 4);
        put_number(&writer, (uint64_t)kind->bits, 2);
        put_number(&writer, 0x400e, 2);
        put_number(&writer, (uint64_t)wav_rate << 48, 8);
        if (!is_aiff) {
            put_text(&writer, kind->container);
            put_number(&writer, 0, 2);
        }
        put_text(&writer, "SSND");
        put_number(&writer, sizeof samples + 8, 4);
        put_number(&writer, 0, 8);
    } else {
        put_text(&writer, kind->container);
        put_number(&writer, sizeof samples + 36, 4);
        put_text(&writer, "WAVEfmt ");
        put_number(&writer, 16, 4);
        put_number(&writer, (uint64_t)kind->encoding, 2);
        put_number(&writer, (uint64_t)kind->channels, 2);
        put_number(&writer, wav_rate, 4);
        put_number(&writer, wav_rate * (uint64_t)frame_size, 4);
        put_number(&writer, frame_size, 2);
        put_number(&writer, (uint64_t)kind->bits, 2);
        put_text(&writer, "data");
        put_number(&writer, sizeof samples, 4);
    }
    memcpy(file, writer.bytes, writer.size);
    memcpy(file + writer.size, samples, sizeof samples);
    return (cog_bytes){file, writer.size + sizeof samples};
}

// Checks that file, cut short or not, streams the frames cog's decoder does, a piece at a time, twice.
static void check_wav_stream(const wav_kind *kind, cog_bytes file) {
    constexpr uint32_t most = 4096;
    static float expected[2 * most], out[2 * most];
    cog_sound_stream stream = {};
    const uint32_t count = decode_natively(file, expected, most, &stream), channels = stream.channels;
    const cog_sound_decoder *decoder = &cog_decoder_web_wav_streams;
    CHECK_EQ_INT(COG_DECODER_DONE, decoder->open(nullptr, file, &stream));
    for (uint32_t piece = 7; piece <= most; piece += most - 7) {
        uint32_t at = 0, frames = 0;
        do {
            CHECK(at < most);
            CHECK_EQ_INT(COG_DECODER_DONE, decoder->read(nullptr, &stream, out + at * channels,
                                                         piece < most - at ? piece : most - at, &frames));
            at += frames;
        } while (frames);
        if (count != at || memcmp(expected, out, count * channels * sizeof *out))
            printf("%s, encoded as %d, %d bits, %d channels, %zu bytes\n", kind->container, kind->encoding, kind->bits,
                   kind->channels, file.size);
        CHECK_EQ_UINT(count, at);
        CHECK(memcmp(expected, out, count * channels * sizeof *out) == 0);
        CHECK(decoder->rewind(nullptr, &stream));
    }
    decoder->close(nullptr, &stream);
}

TEST_CHILD(streams_wavs) {
    compose_counting_core();
    cog_decoder_register_wav();
    for (size_t i = 0; i < sizeof wav_kinds / sizeof *wav_kinds; i++) {
        cog_bytes file = write_kind(&wav_kinds[i]);
        check_header(file, cog_decoder_web_read_wav_header);
        check_wav_stream(&wav_kinds[i], file);
        file.size -= 101;
        check_wav_stream(&wav_kinds[i], file);
        if (wav_kinds[i].encoding != COG_DECODER_WAV_IMA_ADPCM) continue;
        // The header of its fourth block broken, whose frames are left out.
        const size_t samples = file.size + 101 - wav_samples_size;
        ((uint8_t *)file.ptr)[samples + 3 * wav_kinds[i].block_size + 2] = 200;
        check_wav_stream(&wav_kinds[i], file);
    }
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(a_wav_streams_cogs_decoders_samples_in_every_encoding_size_and_container_whole_or_cut_short) {
    SPAWN_SILENT(streams_wavs);
}
#endif
