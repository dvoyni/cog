// gfx's tool for an agent, gfx_capture: the window's next finished frame as a PNG, in the answer or in a file
// (architecture.md, MCP: cog's tools, A picture). It reaches gfx through its api alone, so it works with whichever is
// registered, and nothing but its register function brings it, or the encoder, into a game.

#include "gfx/mcp.h"
#include "cog.h"
#include "core/api.h"
#include "gfx/api.h"
#include "mcp/api.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

size_t cog_gfx_most_answered_png_size = 10 * 1024 * 1024;

#if defined(__wasm__)

// No agent reaches a page, so the web carries no encoder.
static bool capture(void *, void *, cog_mcp_call call) {
    return mcp_api->call_fail(call, "a web page gives no picture");
}

static const cog_mcp_tool_desc capture_desc = {.call = capture};

#else

#if defined(_WIN32)
#include <windows.h>
#endif

// A frame that a background job encodes, and writes to a file where the agent named one. The call and the job hold it,
// and the last of them frees it, so a call given up waits for no job.
typedef struct encoding {
    uint32_t holder_count; // counted atomically
    cog_gfx_readback readback;
    bool is_bgra;
    char *path;       // NULL for none
    cog_bytes png;
    int write_error;  // errno's, where the file was not written, else 0
} encoding;

static void release_encoding(encoding *encoded) {
    if (__atomic_sub_fetch(&encoded->holder_count, 1, __ATOMIC_ACQ_REL)) return;
    gfx_api->readback_close(encoded->readback);
    core_api->free(encoded->path);
    core_api->free((void *)encoded->png.ptr);
    core_api->free(encoded);
}

// Whether path names one file whatever the current folder and drive are: from the root, and on Windows from a drive's
// or a share's.
static bool is_absolute(const char *path) {
#if defined(_WIN32)
    bool has_drive = ((path[0] | 0x20) >= 'a' && (path[0] | 0x20) <= 'z') && path[1] == ':';
    const char *root = path + (has_drive ? 2 : 1);
    return (has_drive || path[0] == '\\' || path[0] == '/') && (root[0] == '\\' || root[0] == '/');
#else
    return path[0] == '/';
#endif
}

static FILE *open_to_write(const char *path) {
#if defined(_WIN32)
    int length = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    wchar_t *wide = core_api->alloc((size_t)length * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, length);
    FILE *file = _wfopen(wide, L"wb");
    core_api->free(wide);
    return file;
#else
    return fopen(path, "wb");
#endif
}

// Writes the PNG over what is at the path, or keeps why it cannot.
static void write_file(encoding *encoded) {
    errno = 0;
    FILE *file = open_to_write(encoded->path);
    bool is_written = file && fwrite(encoded->png.ptr, 1, encoded->png.size, file) == encoded->png.size;
    int error = errno;
    if (file && fclose(file) != 0 && is_written) {
        is_written = false;
        error = errno;
    }
    if (!is_written) encoded->write_error = error ? error : EIO;
}

static bool encode(void *payload, uint32_t) {
    encoding *encoded = payload;
    encoded->png = cog_gfx_encode_png(gfx_api->readback_get_data(encoded->readback),
                                      gfx_api->readback_get_size(encoded->readback), encoded->is_bgra);
    if (encoded->path) write_file(encoded);
    release_encoding(encoded);
    return true;
}

// A call's: first the frame is read, and then it is encoded.
typedef struct capture_state {
    cog_gfx_readback readback; // 0 before it is asked for, and once the encoding has it
    bool is_drawn;
    encoding *encoded; // NULL until the frame has landed
    cog_job job;
} capture_state;

static void start_encoding(capture_state *state, const char *path) {
    encoding *encoded = core_api->alloc(sizeof *encoded);
    *encoded = (encoding){.holder_count = 2,
                          .readback = state->readback,
                          .is_bgra = gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB};
    if (path) {
        size_t size = strlen(path) + 1;
        encoded->path = memcpy(core_api->alloc(size), path, size);
    }
    state->readback = (cog_gfx_readback){};
    state->encoded = encoded;
    state->job = core_api->job_run(encode, encoded, 1, COG_JOB_BACKGROUND);
}

// Answers with what the job made.
static void answer(const encoding *encoded, cog_mcp_call call) {
    char problem[256];
    cog_bytes png = encoded->png;
    if (encoded->write_error) {
        snprintf(problem, sizeof problem, "the file cannot be written: %s", strerror(encoded->write_error));
        mcp_api->call_fail(call, problem);
    } else if (!encoded->path && png.size > cog_gfx_most_answered_png_size) {
        snprintf(problem, sizeof problem,
                 "the PNG is %.1f MB, too large for an answer: call again with a path to write it to",
                 (double)png.size / 1e6);
        mcp_api->call_fail(call, problem);
    } else {
        cog_size size = gfx_api->readback_get_size(encoded->readback);
        mcp_api->call_write_number(call, "width", size.w);
        mcp_api->call_write_number(call, "height", size.h);
        if (!encoded->path) mcp_api->call_write_picture(call, png);
    }
}

static bool capture(void *, void *kept, cog_mcp_call call) {
    capture_state *state = kept;
    if (state->encoded) {
        if (!core_api->job_is_done(state->job)) return false;
        answer(state->encoded, call);
        core_api->job_release(state->job);
        release_encoding(state->encoded);
        return true;
    }
    const char *path = mcp_api->call_get_string(call, "path", nullptr);
    if (!state->readback.id) {
        if (path && !is_absolute(path)) return mcp_api->call_fail(call, "path is not absolute");
        state->readback = gfx_api->read_frame();
        if (!state->readback.id) return mcp_api->call_fail(call, core_api->get_last_error());
        return false;
    }
    // Its size is known from the frame it is drawn in, and its pixels some frames later.
    if (!state->is_drawn && gfx_api->readback_get_size(state->readback).w) {
        state->is_drawn = true;
        mcp_api->call_keep_update(call);
    }
    switch (gfx_api->readback_poll(state->readback)) {
    case COG_GFX_READBACK_PENDING: return false;
    case COG_GFX_READBACK_READY: start_encoding(state, path); return false;
    case COG_GFX_READBACK_FAILED: break;
    }
    gfx_api->readback_close(state->readback);
    return mcp_api->call_fail(call, "the frame was lost with the GPU's device, which is made again: call again");
}

static void cancel(void *, void *kept) {
    capture_state *state = kept;
    if (state->readback.id) gfx_api->readback_close(state->readback);
    if (!state->encoded) return;
    core_api->job_cancel(state->job);
    // Done with no item finished, it never started, and never will: its hold is let go for it.
    if (core_api->job_is_done(state->job) && !core_api->job_get_progress(state->job)) release_encoding(state->encoded);
    core_api->job_release(state->job);
    release_encoding(state->encoded);
}

static const cog_mcp_tool_desc capture_desc = {.call = capture, .cancel = cancel, .state_size = sizeof(capture_state)};

#endif

void cog_gfx_mcp_register(void) {
    if (!cog_gfx_api_get())
        core_api->log(COG_LOG_FATAL, "gfx_capture requires " COG_GFX_API ", which is not registered: register it before "
                                     "the tool");
    static const cog_mcp_parameter parameters[] = {
        {.name = "path",
         .type = COG_MCP_STRING,
         .description = "An absolute path on the game's machine to write the PNG to, over any file there. Left out, the "
                        "picture is in the answer."},
    };
    cog_mcp_tool_desc desc = capture_desc;
    desc.name = "gfx_capture";
    desc.description = "Shows the game: its window's next frame as a PNG, at the window's full size, so a position in it "
                       "is a window pixel to click. \"update\" is how many updates had run when the frame was drawn.";
    desc.parameters = parameters;
    desc.parameter_count = sizeof parameters / sizeof *parameters;
    // Not read-only: with a path it writes over a file.
    mcp_api->tool_register(&desc);
}
