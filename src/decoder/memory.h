// What gfx asks of an image's file before it is decoded, to keep the images it decodes within its limit of memory
// (architecture.md, Decoders and Graphics, Resources): no call of a game's.

#ifndef COG_DECODER_MEMORY_H
#define COG_DECODER_MEMORY_H

#include "cog.h"

// The bytes file's image takes once decoded, as its header tells, read by the registered decoder of cog's of its format,
// which decodes nothing: 0 where there is none, as for a format of a game's own, or where the header is broken or cut
// short. What a damaged file tells may be anything up to 16 GB. Any thread's.
uint64_t cog_decoder_count_image_bytes(cog_bytes file);

#endif // COG_DECODER_MEMORY_H
