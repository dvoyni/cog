// An answer's picture, in base64 as the protocol carries it, encoded by a background job, since one of many megabytes
// would hold up the frame (architecture.md, MCP: Offering a tool).

#include "mcp/builtin/mcp.h"

#include <string.h>

static bool encode(void *payload, uint32_t) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    cog_mcp_picture *picture = payload;
    char *to = picture->base64;
    *to++ = '"';
    for (size_t at = 0; at < picture->png_size; at += 3) {
        size_t left = picture->png_size - at;
        const uint8_t *from = picture->png + at;
        uint32_t bits = (uint32_t)from[0] << 16 | (left > 1 ? (uint32_t)from[1] << 8 : 0) | (left > 2 ? from[2] : 0);
        *to++ = digits[bits >> 18];
        *to++ = digits[bits >> 12 & 63];
        *to++ = left > 1 ? digits[bits >> 6 & 63] : '=';
        *to++ = left > 2 ? digits[bits & 63] : '=';
    }
    *to = '"';
    return true;
}

void cog_mcp_picture_start(cog_mcp_picture *picture, cog_bytes png) {
    picture->png = memcpy(core_api->alloc(png.size), png.ptr, png.size);
    picture->png_size = png.size;
    picture->base64_size = (png.size + 2) / 3 * 4 + 2;
    picture->base64 = core_api->alloc(picture->base64_size);
    picture->job = core_api->job_run(encode, picture, 1, COG_JOB_BACKGROUND);
}

bool cog_mcp_picture_is_ready(const cog_mcp_picture *picture) {
    return !picture->png || core_api->job_is_done(picture->job);
}

void cog_mcp_picture_free(cog_mcp_picture *picture) {
    if (!picture->png) return;
    // A job that runs is waited for, some milliseconds for the largest that agents take.
    core_api->job_cancel(picture->job);
    core_api->job_wait(picture->job);
    core_api->job_release(picture->job);
    core_api->free(picture->png);
    core_api->free(picture->base64);
}
