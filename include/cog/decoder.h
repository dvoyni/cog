// cog/decoder.h: the decoders: each reads one format of image, registered by a game, cog's or its own, and read through
// by the game itself. Plain exports, no api. Transcribed from docs/api.md, decoder; a change here changes api.md in the
// same commit.

#ifndef COG_PUBLIC_DECODER_H
#define COG_PUBLIC_DECODER_H

#include "plugin.h"
#include "plugins/gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cog_decoder_answer {
    COG_DECODER_NOT_MINE,   // the bytes are another format's: the next decoder is asked
    COG_DECODER_BROKEN,     // its format, but it cannot be read: why holds the reason
    COG_DECODER_WORKING,    // not yet: the same call is made again later, with the same arguments
    COG_DECODER_DONE
} cog_decoder_answer;

#define COG_DECODER_WHY_SIZE 256

// What a read of an image gives. All zero before the first call. One thread's at a time.
typedef struct cog_decoded_image {
    cog_size       size;            // the top mip's
    cog_gfx_format format;          // RGBA8, straight alpha, rows from the top; or a compressed one, never an sRGB form
    uint32_t       mip_count;       // 1 for RGBA8; what the file holds for a compressed one
    uint8_t       *data;            // the mips one after another, the largest first, tightly packed, from core_api->alloc;
                                    // NULL while the browser keeps the image
    size_t         data_size;
    uint32_t       browser_image;   // on the web, cog.js's number of the image the browser keeps; else 0. cog's alone sets it
    void          *state;           // the decoder's own, from its first call to its release
    const void    *decoder;         // cog's: which decoder reads it
    char           why[COG_DECODER_WHY_SIZE];   // a phrase, for any answer but WORKING and DONE
} cog_decoded_image;

// A decoder of images, a game's own. Its functions are called from any thread, for several files at once.
typedef struct cog_image_decoder {
    const char *name;               // the format's, "AVIF"
    void       *payload;
    // Looks at the file's first bytes, never empty, and answers. NOT_MINE leaves image as it was, and after WORKING is
    // BROKEN. BROKEN writes why; one left empty reads "the AVIF does not decode". WORKING keeps what it needs in state,
    // and sets nothing else. DONE fills size to data_size.
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_bytes file, cog_decoded_image *image);
    // Lets state go, once, after any answer but NOT_MINE; cog frees data. NULL where it keeps none.
    COG_THREADSAFE void (*release)(void *payload, cog_decoded_image *image);
} cog_image_decoder;

// Registering: called only on main()'s thread, before cog_run or cog_test_run, before or after the plugins.

// Registers every decoder of cog's, each as its own call below does. cog_plugin_register_builtins registers none.
COG_API void cog_decoder_register_builtins(void);

// Registers one of cog's alone, and a static or web game links no other. On the web each is the browser's, but for
// KTX2's, which decodes nothing: it gives the file's blocks, BC1, BC4, BC5, BC7 or ASTC 4x4, 6x6 or 8x8, with the mips
// it holds, and never whether the file says sRGB. Its KTX2 is one 2D image of whole blocks, with no zstd or zlib inside.
// Registering one again does nothing.
COG_API void cog_decoder_register_png(void);
COG_API void cog_decoder_register_jpeg(void);
COG_API void cog_decoder_register_ktx2(void);

// Registers the game's own, asked in the order registered, before any of cog's. The struct is copied, its name not. One
// with no name or no read does nothing and sets the last error.
COG_API void cog_decoder_register_image(const cog_image_decoder *decoder);

// Reads a whole image through the first decoder that takes it. file stays valid until the answer is not WORKING, which
// on the web it is until the browser has answered, but under cog_test_run, which waits for it in place.
// NOT_MINE: no registered decoder takes it, why naming the call to add where cog knows the format.
// After WORKING and DONE the caller releases image; after NOT_MINE and BROKEN it holds nothing but why. The answer and
// why are the caller's: nothing is logged, and no last error is set. A JPEG's EXIF orientation is applied on the web, by
// the browser, and not natively, so art is saved without one.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image);

// Has a DONE image's data in the game's memory: at once true where it is there, as it always is natively; on the web
// copied from the browser, which lets its image go, alpha exact and the colours of nearly transparent pixels rounded.
// False, with why, where the browser does not give it, or image holds none.
COG_API COG_THREADSAFE bool cog_decoder_take_pixels(cog_decoded_image *image);

// Lets go of what a read gave, once, or gives up one still WORKING, and zeroes image. data goes with it: to keep it, set
// the field NULL first, and free it with core_api->free. An image all zero is left so.
COG_API COG_THREADSAFE void cog_decoder_release_image(cog_decoded_image *image);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_DECODER_H
