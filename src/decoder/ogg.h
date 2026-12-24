// The reader of Ogg files (ogg.c; architecture.md, Decoders), Opus's on every target and Vorbis's on the web, where the
// browser decodes both. It decodes nothing, and reads only within the file, however damaged. No code outside this folder
// includes it.

#ifndef COG_DECODER_OGG_H
#define COG_DECODER_OGG_H

#include "cog.h"

// Reads the headers of an Ogg Vorbis or Opus: sets stream's channels and sample_rate, and frame_count but where it is
// there already, in Opus's at 48 kHz, as it is decoded, whatever its original's rate was. False where the file is broken,
// why set where there is more to say. Of a file cut short it tells the frames that are there.
bool cog_decoder_read_ogg_header(cog_bytes file, cog_sound_stream *stream);

// What an Ogg Opus's header, read already, tells its decoder alone: how many frames to drop of the sound's start, and the
// gain to give it, in 1/256 dB.
uint32_t cog_decoder_read_opus_skip(cog_bytes file);
int32_t cog_decoder_read_opus_gain(cog_bytes file);

// Where a file's packets are read, and the bytes read: all zero before the first.
typedef struct cog_decoder_packets {
    size_t next;                     // where the next part of the file to read begins, an Ogg's segment
    size_t table;                    // of an Ogg's page: where its segments' sizes are,
    uint32_t segment, segment_count; // the next of them, and how many there are
    bool is_last_page;
    bool is_torn; // set where they end before the file does, at a part that is damaged or cut short
    // Of an MP3 streamed on the web, which web/headers.c splits into its frames, 0 for an Ogg:
    uint32_t skipped_frames;  // what the sound's first packets decode to before its first frame
    uint32_t packet_frames;   // what each packet decodes to
    uint32_t packet_channels; // of the packet read
    bool is_left_out;         // the packet read is silence of cog's own, and what it decodes to is no part of the sound
    bool is_in_sync;          // the next frame follows the last
    size_t reservoir;         // the bytes of the frames before, which a frame's bits may begin in
    uint8_t *bytes; // from core_api->alloc
    size_t size, capacity;
} cog_decoder_packets;

// Adds size bytes to those read.
void cog_decoder_add_bytes(cog_decoder_packets *packets, const void *bytes, size_t size);

// Adds an Ogg's next packet to bytes, which may go on from one page to the next: false where there is no more. A page that
// is damaged or cut short, or does not go on with the packet the one before left off, ends them.
bool cog_decoder_read_ogg_packet(cog_bytes file, cog_decoder_packets *packets);

// Passes over the next packet likewise, adding nothing: a file's comments may hold a picture.
bool cog_decoder_skip_ogg_packet(cog_bytes file, cog_decoder_packets *packets);

#endif // COG_DECODER_OGG_H
