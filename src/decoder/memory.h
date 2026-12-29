// What gfx asks of an image's file before it is decoded, to keep the images it decodes within its limit of memory and to
// find the one of an array of images that does not match the others (architecture.md, Decoders and Graphics, Resources):
// no call of a game's.

#ifndef COG_DECODER_MEMORY_H
#define COG_DECODER_MEMORY_H

#include "cog.h"

// What a file's header tells of its image, once decoded.
typedef struct cog_decoder_image_header {
    cog_size size; // the top mip's; a damaged file's may be anything
    cog_gfx_format format;
    uint32_t mip_count;
    uint64_t bytes; // of its data, never 0, up to 16 GB for a damaged file
} cog_decoder_image_header;

// Fills header from file's, read by the registered decoder of cog's of its format, which decodes nothing: false where
// there is none, as for a format of a game's own, or where the header is broken or cut short. Any thread's.
bool cog_decoder_read_image_header(cog_bytes file, cog_decoder_image_header *header);

#endif // COG_DECODER_MEMORY_H
