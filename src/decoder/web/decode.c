// What the browser decodes, images and sounds alike, asked for until it answers (web.h; cog.js's decode.js).

#include "decoder/web/web.h"

// How far it has got: WORKING; DONE, with its numbers in size; or BROKEN, the browser's reason in why.
COG_JS("decoder_poll")
cog_decoder_answer cog_decoder_js_poll(uint32_t decode, int32_t size[2], char *why, size_t why_size);

cog_decoder_answer cog_decoder_web_poll(uint32_t decode, const char *name, int32_t size[2], char why[COG_DECODER_WHY_SIZE]) {
    if (cog_decoder_js_may_wait()) cog_decoder_js_wait(decode);
    return cog_decoder_web_look(decode, name, size, why);
}

cog_decoder_answer cog_decoder_web_look(uint32_t decode, const char *name, int32_t size[2], char why[COG_DECODER_WHY_SIZE]) {
    char reason[COG_DECODER_WHY_SIZE - 64]; // room for what is before it
    cog_decoder_answer answer = cog_decoder_js_poll(decode, size, reason, sizeof reason);
    if (answer == COG_DECODER_BROKEN) snprintf(why, COG_DECODER_WHY_SIZE, "the %s does not decode: %s", name, reason);
    return answer;
}
