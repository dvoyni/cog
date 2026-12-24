// cog_decoder_register_builtins, in an object file of its own: nothing else of cog's names the decoders' register
// functions, so a static or web game registering them one by one links no other (architecture.md, Decoders).

#include "cog.h"

void cog_decoder_register_builtins(void) {
    cog_decoder_register_png();
    cog_decoder_register_jpeg();
    cog_decoder_register_webp();
    cog_decoder_register_ktx2();
    cog_decoder_register_opus();
    cog_decoder_register_vorbis();
    cog_decoder_register_mp3();
    cog_decoder_register_wav();
}
