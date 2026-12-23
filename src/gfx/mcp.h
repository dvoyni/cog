// The private header of gfx's tool for an agent, gfx_capture (mcp.c), and of the PNG's encoder, which is linked with it
// alone (architecture.md, MCP: cog's tools).

#ifndef COG_GFX_MCP_H
#define COG_GFX_MCP_H

#include "cog.h"

// The most bytes of a PNG in an answer, past which the agent is asked for a path: Claude Code refuses an answer of over
// 16 MiB, and base64 adds a third. Set by a test.
extern size_t cog_gfx_most_answered_png_size;

// Encodes a frame gfx_api->read_frame read, size pixels of 4 bytes in the screen's format, BGRA or RGBA, as a PNG with
// no alpha, since a window shows none: from core_api->alloc. From any thread (stb_image_write.c).
cog_bytes cog_gfx_encode_png(cog_bytes pixels, cog_size size, bool is_bgra);

#endif // COG_GFX_MCP_H
