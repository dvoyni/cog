// gfx's base's web private header: what its web sources, and builtin's, share.

#ifndef COG_GFX_BASE_WEB_H
#define COG_GFX_BASE_WEB_H

// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

#endif // COG_GFX_BASE_WEB_H
