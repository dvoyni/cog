// cog's writer of JSON, through the public calls alone (api.md, json; architecture.md, JSON): what each call writes,
// numbers that read back the same, and what does not fit where it is written.

#include "cog.h"
#include "test.h"

#include <float.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

TEST(json_writes_each_kind_of_value_with_its_commas) {
    cog_json_writer out = {0};
    cog_json_writer_begin_object(&out, nullptr);
    cog_json_write_string(&out, "na\"me", "turret");
    cog_json_write_int64(&out, "least", INT64_MIN);
    cog_json_write_uint64(&out, "most", UINT64_MAX);
    cog_json_writer_begin_array(&out, "values");
    cog_json_write_bool(&out, nullptr, true);
    cog_json_write_bool(&out, nullptr, false);
    cog_json_write_null(&out, nullptr);
    cog_json_write_string(&out, nullptr, nullptr);
    cog_json_write_string(&out, nullptr, "");
    cog_json_write_json(&out, nullptr, (cog_bytes){"[1, 2]...", 6});
    cog_json_writer_begin_object(&out, nullptr);
    cog_json_writer_end_object(&out);
    cog_json_writer_begin_array(&out, nullptr);
    cog_json_writer_end_array(&out);
    cog_json_writer_end_array(&out);
    cog_json_write_float(&out, "last", 0.1f);
    cog_json_writer_end_object(&out);
    static const char expected[] = "{\"na\\\"me\":\"turret\",\"least\":-9223372036854775808,"
                                   "\"most\":18446744073709551615,"
                                   "\"values\":[true,false,null,null,\"\",[1, 2],{},[]],\"last\":0.1}";
    CHECK_EQ_STR(expected, out.ptr);
    CHECK_EQ_UINT(sizeof expected - 1, out.size);
    core_api->free(out.ptr);
}

// Text that is no UTF-8, as one cut inside a character, still makes JSON.
TEST(json_writes_a_string_whatever_its_bytes) {
    static const struct {
        const char *text, *written;
    } strings[] = {
        {"caf\xc3\xa9 \xf0\x9f\x98\x80 \x7f/", "\"caf\xc3\xa9 \xf0\x9f\x98\x80 \x7f/\""},
        {"\"\\\n\t\x1f", "\"\\\"\\\\\\n\\t\\u001f\""},
        {"caf\xc3", "\"caf\\ufffd\""},
        {"\xe2\x82 \xf5", "\"\\ufffd\\ufffd \\ufffd\""},
    };
    for (size_t i = 0; i < sizeof strings / sizeof *strings; i++) {
        cog_json_writer out = {0};
        cog_json_write_string(&out, nullptr, strings[i].text);
        CHECK_EQ_STR(strings[i].written, out.ptr);
        core_api->free(out.ptr);
    }
}

static void check_float(float value, const char *written) {
    cog_json_writer out = {0};
    cog_json_write_float(&out, nullptr, value);
    if (written) CHECK_EQ_STR(written, out.ptr);
    cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
    float read = cog_json_read_float(&in);
    CHECK(cog_json_close(&in));
    CHECK(memcmp(&value, &read, sizeof value) == 0);
    core_api->free(out.ptr);
}

static void check_double(double value, const char *written) {
    cog_json_writer out = {0};
    cog_json_write_double(&out, nullptr, value);
    if (written) CHECK_EQ_STR(written, out.ptr);
    cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
    double read = cog_json_read_double(&in);
    CHECK(cog_json_close(&in));
    CHECK(memcmp(&value, &read, sizeof value) == 0);
    core_api->free(out.ptr);
}

// Checks that value is written as printf writes it with the least precision, from 6 to 9, that reads back the same.
static void check_float_as_printed(float value) {
    char written[32];
    for (int precision = 6; precision <= 9; precision++) {
        snprintf(written, sizeof written, "%.*g", precision, (double)value);
        cog_json in = cog_json_open((cog_bytes){written, strlen(written)});
        if (cog_json_read_float(&in) == value) break;
    }
    check_float(value, written);
}

TEST(json_writes_a_float_in_as_few_digits_as_printf_needs) {
    static const float values[] = {
        0, 1, 100, 999999, 1000000, 1200000, 16777216, 123456792, 3e9f, 1e10f, 1e22f, 1e23f, FLT_MAX,
        0.5f, 0.0001f, 0.00012345678f, 0.00001f, 1.5e-7f, FLT_MIN, FLT_TRUE_MIN,
        999999.94f, 9.9999998e9f, 0.99999994f,   // rounded up to a power of ten with fewer digits
        1000000.5f, 262144.125f, 262144.375f,    // the middle of two with 7 and with 8 digits
    };
    for (size_t i = 0; i < sizeof values / sizeof *values; i++) {
        check_float_as_printed(values[i]);
        check_float_as_printed(-values[i]);
    }
    for (uint32_t bits = 0; bits < 0x7f800000; bits += 104729) { // a prime, so that every magnitude has several
        float value;
        memcpy(&value, &bits, sizeof value);
        check_float_as_printed(value);
    }
}

TEST(json_writes_numbers_that_read_back_the_same) {
    // A game may have made the fraction's point a comma, where the system has such a locale.
    static const char *const locales[] = {"de_DE.UTF-8", "de-DE", "en_DK.UTF-8"};
    for (size_t i = 0; i < 3 && !setlocale(LC_NUMERIC, locales[i]); i++) {}
    check_float(0.1f, "0.1");
    check_float(-0.0f, "-0");
    check_float(-999999, "-999999");
    check_float(1000000, "1e+06");
    check_float(16777216, "16777216");
    check_float(FLT_MAX, "3.4028235e+38");
    check_float(FLT_TRUE_MIN, "1.4013e-45");
    check_double(0.1, "0.1");
    check_double(0.30000000000000004, "0.30000000000000004");
    check_double(-0.0, "-0");
    check_double(5e9, "5000000000");
    check_double(DBL_MAX, "1.7976931348623157e+308");
    check_double(DBL_TRUE_MIN, nullptr);
    uint64_t bits = 0x9e3779b97f4a7c15;
    for (int i = 0; i < 2000; i++) {
        bits = bits * 6364136223846793005 + 1442695040888963407; // Knuth's
        double value;
        float half;
        uint32_t high = (uint32_t)(bits >> 32);
        memcpy(&value, &bits, sizeof value);
        memcpy(&half, &high, sizeof half);
        if (isfinite(value)) check_double(value, nullptr);
        if (isfinite(half)) check_float(half, nullptr);
    }
    cog_json_writer out = {0};
    cog_json_writer_begin_array(&out, nullptr);
    cog_json_write_float(&out, nullptr, NAN);
    cog_json_write_double(&out, nullptr, -(double)INFINITY);
    cog_json_writer_end_array(&out);
    CHECK_EQ_STR("[null,null]", out.ptr);
    core_api->free(out.ptr);
    setlocale(LC_NUMERIC, "C"); // the next tests' printf and strtod take a point
}

#define CHECK_REFUSED(text, call)                                                                                      \
    do {                                                                                                               \
        EXPECT_ERROR(text);                                                                                            \
        call;                                                                                                          \
        CHECK_EQ_STR(text, core_api->get_last_error());                                                                \
    } while (0)

TEST(json_leaves_out_what_does_not_fit_where_it_is_written) {
    cog_json_writer out = {0};
    CHECK_REFUSED("cog_json_write_null: \"a\" is written outside an object, where values have no names",
                  cog_json_write_null(&out, "a"));
    cog_json_writer_begin_object(&out, nullptr);
    CHECK_REFUSED("cog_json_write_int64: name is NULL in an object", cog_json_write_int64(&out, nullptr, 1));
    CHECK_REFUSED("cog_json_writer_end_array: the innermost that is open is no array", cog_json_writer_end_array(&out));
    cog_json_writer_begin_array(&out, "a");
    CHECK_REFUSED("cog_json_write_bool: \"b\" is written outside an object, where values have no names",
                  cog_json_write_bool(&out, "b", true));
    for (int i = 2; i < COG_JSON_MAX_DEPTH; i++) cog_json_writer_begin_array(&out, nullptr);
    CHECK_REFUSED("cog_json_writer_begin_object: 64 objects and arrays are inside one another already",
                  cog_json_writer_begin_object(&out, nullptr));
    for (int i = 1; i < COG_JSON_MAX_DEPTH; i++) cog_json_writer_end_array(&out);
    cog_json_writer_end_object(&out);
    size_t size = out.size;
    CHECK_REFUSED("cog_json_write_string: the outermost value is written already, and a text holds one",
                  cog_json_write_string(&out, nullptr, "more"));
    CHECK_REFUSED("cog_json_writer_end_object: the innermost that is open is no object",
                  cog_json_writer_end_object(&out));
    CHECK_EQ_UINT(size, out.size);
    // What is left is what the reader takes.
    cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
    cog_json_skip(&in);
    CHECK(cog_json_close(&in));
    core_api->free(out.ptr);
}
