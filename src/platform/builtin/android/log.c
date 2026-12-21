// Android's log: core_api->log's lines written to logcat under cog's tag, each level at its priority, a line longer than an
// entry takes cut into pieces that split no UTF-8 character (api.md, Logging; architecture.md, Platform code).

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <android/log.h>
#include <string.h>

static const int priorities[] = {
    [COG_LOG_TRACE] = ANDROID_LOG_VERBOSE, [COG_LOG_DEBUG] = ANDROID_LOG_DEBUG, [COG_LOG_INFO] = ANDROID_LOG_INFO,
    [COG_LOG_WARN] = ANDROID_LOG_WARN,     [COG_LOG_ERROR] = ANDROID_LOG_ERROR, [COG_LOG_FATAL] = ANDROID_LOG_FATAL,
};

static bool continues_a_character(char byte) {
    return ((unsigned char)byte & 0xc0) == 0x80;
}

size_t cog_android_log_piece_length(const char *text, size_t length) {
    constexpr size_t limit = cog_android_log_piece_limit;
    if (length <= limit) return length;
    // The piece ends before the character text[limit] belongs to, which starts at most 3 bytes back.
    size_t end = limit;
    while (end > limit - 3 && continues_a_character(text[end])) end--;
    return continues_a_character(text[end]) ? limit : end;
}

void cog_android_log_write(cog_log_level level, const char *text, size_t length) {
    // __android_log_write takes a string: __android_log_print, which could take a length, cuts entries at 1023 bytes.
    char piece[cog_android_log_piece_limit + 1];
    do {
        size_t size = cog_android_log_piece_length(text, length);
        memcpy(piece, text, size);
        piece[size] = '\0';
        __android_log_write(priorities[level], "cog", piece);
        text += size;
        length -= size;
    } while (length > 0);
}
