// A game with its own stb_image, stb_image_write, stb_truetype, stb_vorbis and
// miniaudio, linked against all of libcog.a, links only if cog's copies left no
// global symbol behind (architecture.md, Libraries). build.zig links all of
// each of its vendor_libraries beside it, under their own names.

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#if defined(__wasi__)
#include <alloca.h> // stb_vorbis includes it only on Linux
#endif
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

#if defined(__wasm__)
#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "stb_vorbis.c"

int main(void) {
    int w, h, n;
    stbi_image_free(stbi_load_from_memory(NULL, 0, &w, &h, &n, 0));
    STBIW_FREE(stbi_write_png_to_mem(NULL, 0, 0, 0, 3, &n));
    stbtt_fontinfo font;
    (void)stbtt_InitFont(&font, NULL, 0);
    stb_vorbis_close(NULL);
    ma_decoder decoder;
    (void)ma_decoder_init_memory(NULL, 0, NULL, &decoder);
    return 0;
}
