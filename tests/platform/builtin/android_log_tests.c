// Android's log: a line longer than logcat takes cut into pieces of at most cog_android_log_piece_limit bytes, none
// splitting a UTF-8 character (api.md, Logging; architecture.md, Platform code).

#include "platform/builtin/platform.h"
#include "test.h"

#if defined(__ANDROID__)

#include <string.h>

// Fills length bytes of buffer with UTF-8 characters of one to four bytes in turn, and returns how many it wrote: up to
// length, with no character cut at the end.
static size_t fill_with_characters(char *buffer, size_t length) {
    static const char *const characters[] = {"a", "\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x98\x80"};
    size_t written = 0;
    for (size_t i = 0;; i++) {
        const char *c = characters[i % 4];
        size_t size = strlen(c);
        if (written + size > length) return written;
        memcpy(buffer + written, c, size);
        written += size;
    }
}

static bool continues_a_character(char byte) {
    return ((unsigned char)byte & 0xc0) == 0x80;
}

TEST(a_9000_byte_line_comes_out_in_pieces_of_at_most_4000_bytes_none_splitting_a_utf8_character) {
    CHECK_EQ_UINT(4000, cog_android_log_piece_limit);
    static char line[9000];
    size_t length = fill_with_characters(line, sizeof line);
    CHECK(length > 8990);
    size_t offset = 0;
    int pieces = 0;
    while (offset < length) {
        size_t piece = cog_android_log_piece_length(line + offset, length - offset);
        CHECK(piece > 0);
        CHECK(piece <= cog_android_log_piece_limit);
        offset += piece;
        if (offset < length) CHECK(!continues_a_character(line[offset]));
        pieces++;
    }
    CHECK_EQ_UINT(length, offset);
    CHECK_EQ_INT(3, pieces);
}

TEST(a_line_logcat_takes_whole_is_one_piece) {
    CHECK_EQ_UINT(0, cog_android_log_piece_length("", 0));
    CHECK_EQ_UINT(5, cog_android_log_piece_length("hello", 5));
    static char line[4000];
    memset(line, 'a', sizeof line);
    CHECK_EQ_UINT(4000, cog_android_log_piece_length(line, sizeof line));
}

TEST(a_four_byte_character_across_the_limit_starts_the_next_piece) {
    static char line[4004];
    memset(line, 'a', sizeof line);
    memcpy(line + 3998, "\xf0\x9f\x98\x80", 4);
    CHECK_EQ_UINT(3998, cog_android_log_piece_length(line, sizeof line));
}

TEST(bytes_that_are_no_utf8_are_cut_at_the_limit) {
    static char line[4100];
    memset(line, 0x80, sizeof line);
    CHECK_EQ_UINT(4000, cog_android_log_piece_length(line, sizeof line));
}

TEST(a_line_too_long_for_one_piece_reaches_logcat_without_error) {
    static char line[9000];
    size_t length = fill_with_characters(line, sizeof line);
    cog_android_log_write(COG_LOG_INFO, line, length);
}

#endif
