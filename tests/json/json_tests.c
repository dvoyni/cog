// cog's reader of JSON, through the public calls alone (api.md, json; architecture.md, JSON): what a file holds, read as
// a caller does; what is refused, with the message and its line; and what a caller does wrong. The files of one line are
// JSONTestSuite's cases that tell something apart (https://github.com/nst/JSONTestSuite, MIT, Nicolas Seriot), all of
// which the reader was checked against by hand.

#include "cog.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static cog_json open_text(const char *text) {
    return cog_json_open((cog_bytes){text, strlen(text)});
}

// Skips a whole file and says what is wrong with it, "" for nothing.
static const char *find_problem(cog_bytes file) {
    static cog_json in;
    in = cog_json_open(file);
    cog_json_skip(&in);
    return cog_json_close(&in) == !in.problem[0] ? in.problem : "close and problem disagree";
}

TEST(json_reads_each_kind_of_value_where_it_stands) {
    static const char text[] = "{\r\n\t\"name\": \"turret\", \"sp\\u0065ed\": 1.5e1,\n"
                               "  \"empty\": {}, \"spots\": [ [1, -2], [], [3] ],\n"
                               "          \"extra\": {\"a\": [{\"b\": [null, true, \"]}\"]}], \"c\": 0},\n"
                               "  \"target\": null, \"is_on\": true, \"is_off\": false\n}\n";
    char name[16] = "";
    float speed = 0;
    int64_t sum = 0;
    int spot_count = 0, field_count = 0;
    bool is_on = false, is_off = true;
    cog_json in = open_text(text);
    cog_json_string field;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &field)) {
        field_count++;
        if (cog_json_is_equal(field, "name")) {
            cog_json_copy_string(&in, cog_json_read_string(&in), name, sizeof name);
        } else if (cog_json_is_equal(field, "speed")) {
            speed = cog_json_read_float(&in);
        } else if (cog_json_is_equal(field, "empty")) {
            cog_json_begin_object(&in);
            while (cog_json_take_field(&in, &field)) CHECK(false);
        } else if (cog_json_is_equal(field, "spots")) {
            cog_json_begin_array(&in);
            for (; cog_json_take_item(&in); spot_count++) {
                cog_json_begin_array(&in);
                while (cog_json_take_item(&in)) sum = sum * 10 + cog_json_read_int64(&in);
            }
        } else if (cog_json_is_equal(field, "target")) {
            CHECK_EQ_INT(COG_JSON_NULL, cog_json_get_type(&in));
            cog_json_read_null(&in);
        } else if (cog_json_is_equal(field, "is_on")) {
            is_on = cog_json_read_bool(&in);
        } else if (cog_json_is_equal(field, "is_off")) {
            is_off = cog_json_read_bool(&in);
        } else {
            CHECK(cog_json_is_equal(field, "extra"));
            CHECK_EQ_INT(COG_JSON_OBJECT, cog_json_get_type(&in));
            cog_json_skip(&in);
        }
    }
    CHECK(cog_json_close(&in));
    CHECK_EQ_STR("", in.problem);
    CHECK_EQ_INT(8, field_count);
    CHECK_EQ_STR("turret", name);
    CHECK_EQ_FLOAT(15, speed, 0);
    CHECK_EQ_INT(3, spot_count);
    CHECK_EQ_INT(83, sum);
    CHECK(is_on && !is_off);
}

TEST(json_takes_what_rfc_8259_allows) {
    static const char *const files[] = {
        " [] ",
        "\"\"",
        "-0",
        "[-0.0e-0, 0e+1, 1E22, 123.456e78]",
        "{\"\":0,\"a\":1,\"a\":2}",
        "[\"\x7f\", \"\\u0000\", \"\\uDADA\", \"\\\"\\\\\\/\\b\\f\\n\\r\\t\"]",
        "[\"\xc2\x80\xdf\xbf\xe0\xa0\x80\xed\x9f\xbf\xee\x80\x80\xef\xbf\xbf\xf0\x90\x80\x80\xf4\x8f\xbf\xbf\"]",
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        CHECK_EQ_STR("", find_problem((cog_bytes){files[i], strlen(files[i])}));
}

TEST(json_refuses_everything_else_with_its_line) {
    static const struct {
        const char *text, *problem;
    } files[] = {
        {"", "line 1: expected a value"},
        {"\n \n", "line 3: expected a value"},
        {"\xef\xbb\xbf{}", "line 1: expected a value"},
        {"[1\n\n2]", "line 3: expected , or ]"},
        {"{\"a\":1\n\"b\":2}", "line 2: expected , or }"},
        {"[1,\n]", "line 2: expected a value"},
        {"[,1]", "line 1: expected a value"},
        {"[1,,2]", "line 1: expected a value"},
        {"[1}", "line 1: expected , or ]"},
        {"{\"a\":1,\n}", "line 2: expected a field's name"},
        {"{a:1}", "line 1: expected a field's name"},
        {"{\"a\"\n1}", "line 2: expected :"},
        {"{\"a\":}", "line 1: expected a value"},
        {"{}\n\n{}", "line 3: expected the end of the file"},
        {"[1] // one", "line 1: expected the end of the file"},
        {"[/* one */1]", "line 1: expected a value"},
        {"[truth]", "line 1: expected true or false"},
        {"[nul]", "line 1: expected null"},
        {"[NaN]", "line 1: expected a value"},
        {"[+1]", "line 1: expected a value"},
        {"[-]", "line 1: expected a value"},
        {"[-a]", "line 1: expected a value"},
        {"[.5]", "line 1: expected a value"},
        {"[1.]", "line 1: expected a value"},
        {"[1.e1]", "line 1: expected a value"},
        {"[1e+]", "line 1: expected a value"},
        {"[012]", "line 1: expected , or ]"},
        {"[0x1]", "line 1: expected , or ]"},
        {"['a']", "line 1: expected a value"},
        {"[\"a\nb\"]", "line 1: a string holds a control character"},
        {"[\"a", "line 1: a string does not end"},
        {"[\"\\a\"]", "line 1: wrong escape in a string"},
        {"[\"\\u00g0\"]", "line 1: wrong escape in a string"},
        {"[\"\\", "line 1: wrong escape in a string"},
        {"[\"\xff\"]", "line 1: a string is not UTF-8"},
        {"[\"\x80\"]", "line 1: a string is not UTF-8"},                 // a later byte with no first
        {"[\"\xe0\x9f\xbf\"]", "line 1: a string is not UTF-8"},         // longer than it need be
        {"[\"\xed\xa0\x80\"]", "line 1: a string is not UTF-8"},         // half a surrogate pair
        {"[\"\xf4\x90\x80\x80\"]", "line 1: a string is not UTF-8"},     // past U+10FFFF
        {"[\"12345678\x1f 345678\"]", "line 1: a string holds a control character"}, // past the first eight bytes
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        CHECK_EQ_STR(files[i].problem, find_problem((cog_bytes){files[i].text, strlen(files[i].text)}));
    CHECK_EQ_STR("line 1: a string holds a control character", find_problem((cog_bytes){"\"a\0b\"", 5}));
}

TEST(json_refuses_a_file_cut_anywhere_and_reads_nothing_past_its_end) {
    // What is cut off still follows the end.
    static const char text[] = "{\"a\": [-1.5e+3, true, null, \"\\ud83d\\ude00 \xe2\x82\xac\"], \"b\": {\"c\": false}}";
    CHECK_EQ_STR("", find_problem((cog_bytes){text, sizeof text - 1}));
    for (size_t size = 0; size < sizeof text - 1; size++) CHECK(find_problem((cog_bytes){text, size})[0]);
}

TEST(json_nests_as_deep_as_its_limit_and_no_deeper) {
    char text[2 * COG_JSON_MAX_DEPTH + 2];
    size_t depth = COG_JSON_MAX_DEPTH;
    memset(text, '[', depth);
    memset(text + depth, ']', depth);
    CHECK_EQ_STR("", find_problem((cog_bytes){text, 2 * depth}));
    memset(text, '[', depth + 1);
    memset(text + depth + 1, ']', depth + 1);
    CHECK_EQ_STR("line 1: more than 64 objects and arrays inside one another",
                 find_problem((cog_bytes){text, 2 * depth + 2}));
}

static void read_object(cog_json *in) { cog_json_begin_object(in); }
static void read_array(cog_json *in) { cog_json_begin_array(in); }
static void read_bool(cog_json *in) { cog_json_read_bool(in); }
static void read_float(cog_json *in) { cog_json_read_float(in); }
static void read_double(cog_json *in) { cog_json_read_double(in); }
static void read_int64(cog_json *in) { cog_json_read_int64(in); }
static void read_uint64(cog_json *in) { cog_json_read_uint64(in); }
static void read_string(cog_json *in) { cog_json_read_string(in); }

TEST(json_refuses_a_value_the_caller_did_not_ask_for) {
    static const char whole[] = "line 2: expected a whole number from -9223372036854775808 to 9223372036854775807";
    static const char positive[] = "line 2: expected a whole number from 0 to 18446744073709551615";
    static const struct {
        void (*read)(cog_json *in);
        const char *text, *problem;
    } cases[] = {
        {read_object, "\n[]", "line 2: expected an object"},
        {read_array, "\n{}", "line 2: expected an array"},
        {cog_json_read_null, "\n0", "line 2: expected null"},
        {read_bool, "\n\"true\"", "line 2: expected true or false"},
        {read_string, "\n1", "line 2: expected a string"},
        {read_float, "\n\"1\"", "line 2: expected a number"},
        {read_float, "\n-3.5e38", "line 2: a number is past a float's range"},
        {read_float, "\n1e99999999999999999999", "line 2: a number is past a float's range"},
        {read_double, "\n\"1\"", "line 2: expected a number"},
        {read_double, "\n-", "line 2: expected a value"},
        {read_double, "\n-1.7976931348623159e308", "line 2: a number is past a double's range"},
        {read_double, "\n1e99999999999999999999", "line 2: a number is past a double's range"},
        {read_int64, "\ntrue", whole},
        {read_int64, "\n1.0", whole},
        {read_int64, "\n1e2", whole},
        {read_int64, "\n9223372036854775808", whole},
        {read_int64, "\n-9223372036854775809", whole},
        {read_uint64, "\n-1", positive},
        {read_uint64, "\n18446744073709551616", positive},
        {read_uint64, "\n100000000000000000000", positive},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_json in = open_text(cases[i].text);
        cases[i].read(&in);
        CHECK(!cog_json_close(&in));
        CHECK_EQ_STR(cases[i].problem, in.problem);
    }
}

TEST(json_reads_whole_numbers_exactly_to_64_bits) {
    cog_json in = open_text("[-9223372036854775808, 9223372036854775807, -0, 18446744073709551615, 0]");
    cog_json_begin_array(&in);
    cog_json_take_item(&in);
    CHECK(cog_json_read_int64(&in) == INT64_MIN);
    cog_json_take_item(&in);
    CHECK(cog_json_read_int64(&in) == INT64_MAX);
    cog_json_take_item(&in);
    CHECK(cog_json_read_int64(&in) == 0);
    cog_json_take_item(&in);
    CHECK(cog_json_read_uint64(&in) == UINT64_MAX);
    cog_json_take_item(&in);
    CHECK(cog_json_read_uint64(&in) == 0);
    CHECK(!cog_json_take_item(&in));
    CHECK(cog_json_close(&in));
}

TEST(json_reads_a_float_back_from_its_nine_digits) {
    // Every exponent, with bits that repeat nowhere.
    for (uint64_t bits = 1; bits < 0x7f800000; bits += 1234567) {
        uint32_t half = (uint32_t)bits;
        float value;
        memcpy(&value, &half, sizeof value);
        char text[32];
        snprintf(text, sizeof text, "%.9g", (double)value);
        cog_json in = open_text(text);
        CHECK_EQ_FLOAT(value, cog_json_read_float(&in), 0);
        CHECK(cog_json_close(&in));
    }
    static const struct {
        const char *text;
        float value;
    } cases[] = {
        {"3.4028235e38", 3.4028235e38f},
        {"1e-400", 0},
        {"0e999", 0},
        {"0.000000000000000000000000000000000000000000000000001e51", 1},
        {"1000000000000000000000000000000000000000000000000000e-51", 1},
        {"0.333333333333333333333333333333333333", 0.333333333f},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_json in = open_text(cases[i].text);
        CHECK_EQ_FLOAT(cases[i].value, cog_json_read_float(&in), 0);
        CHECK(cog_json_close(&in));
    }
    cog_json in = open_text("-0.0");
    CHECK(signbit(cog_json_read_float(&in)));
}

// Compares them in hexadecimal, which tells each bit, and -0 from 0.
static void check_double(double expected, const char *text) {
    char expected_bits[64], bits[64];
    cog_json in = open_text(text);
    snprintf(expected_bits, sizeof expected_bits, "%.24s is %a", text, expected);
    snprintf(bits, sizeof bits, "%.24s is %a", text, cog_json_read_double(&in));
    CHECK(cog_json_close(&in));
    CHECK_EQ_STR(expected_bits, bits);
}

TEST(json_reads_the_hardest_doubles_to_the_bit) {
    static const struct {
        const char *text;
        double value;
    } cases[] = {
        {"-0.0", -0.0},
        {"0e999", 0},
        {"-1.5", -1.5},
        {"1E+23", 0x1.52d02c7e14af6p+76}, // where a product of exact powers is one off
        {"1.7976931348623157e308", 0x1.fffffffffffffp+1023},
        {"1.7976931348623158e308", 0x1.fffffffffffffp+1023}, // past the largest, by less than half a step
        {"2.2250738585072014e-308", 0x1p-1022},
        {"2.2250738585072011e-308", 0x0.fffffffffffffp-1022}, // the largest below the normal range
        {"4.9406564584124654e-324", 0x1p-1074},
        {"2.4703282292062328e-324", 0x1p-1074}, // just past half of the smallest, and just before it
        {"2.4703282292062327e-324", 0},
        {"1e-99999999999999999999", 0},
        {"9007199254740993", 0x1p+53}, // halfway goes to the even one, here below and there above
        {"9007199254740995", 0x1.0000000000002p+53},
        {"1.00000000000000011102230246251565404236316680908203125", 1},
        {"1.00000000000000011102230246251565404236316680908203126", 0x1.0000000000001p+0},
        {"0.000000000000000000000000000000000000000000000000001e51", 1},
        {"1000000000000000000000000000000000000000000000000000e-51", 1},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) check_double(cases[i].value, cases[i].text);
    // Halfway but for its last digit, the thousandth.
    char text[1002];
    memset(text, '0', sizeof text);
    memcpy(text, "9007199254740993.", 17);
    text[1000] = '1';
    text[1001] = 0;
    check_double(0x1.0000000000001p+53, text);
}

TEST(json_reads_a_double_as_strtod_does) {
    uint64_t bits = 0x9e3779b97f4a7c15;
    for (int i = 0; i < 10000; i++) {
        bits ^= bits << 13; // xorshift's
        bits ^= bits >> 7;
        bits ^= bits << 17;
        double value;
        memcpy(&value, &bits, sizeof value);
        if (!isfinite(value)) continue;
        char text[32];
        snprintf(text, sizeof text, "%.17g", value);
        check_double(strtod(text, nullptr), text);
    }
}

TEST(json_reads_the_escapes_of_a_string) {
    static const char text[] = "\"\\\"\\\\\\/\\b\\f\\n\\r\\t \\u0041\\u00e9\\u20AC\\ud83d\\uDE00 \xe2\x82\xac\"";
    static const char expected[] = "\"\\/\b\f\n\r\t A\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80 \xe2\x82\xac";
    char copy[sizeof text];
    cog_json in = open_text(text);
    cog_json_string string = cog_json_read_string(&in);
    CHECK_EQ_UINT(sizeof text - 3, string.size); // as it stands, but for its quotes
    CHECK(cog_json_is_equal(string, expected));
    CHECK(!cog_json_is_equal(string, ""));
    CHECK(!cog_json_is_equal(string, "\"\\/\b\f\n\r\t A"));
    CHECK(!cog_json_is_equal((cog_json_string){"a", 1}, "ab"));
    // It fits in exactly its size.
    CHECK_EQ_UINT(sizeof expected - 1, cog_json_copy_string(&in, string, copy, sizeof expected));
    CHECK_EQ_STR(expected, copy);
    CHECK_EQ_UINT(0, cog_json_copy_string(&in, string, copy, sizeof expected - 1));
    CHECK_EQ_STR("", copy);
    CHECK_EQ_STR("line 1: a string is too long", in.problem);
}

TEST(json_copies_no_string_that_c_cannot_hold) {
    static const char *const files[] = {"\n\"a\\u0000b\"", "\n\"\\ud83d\"", "\n\"\\ud83d\\n\"", "\n\"\\ud83d\\u0041\"",
                                        "\n\"\\ude00\\ud83d\""};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        char copy[16] = "before";
        cog_json in = open_text(files[i]);
        cog_json_string string = cog_json_read_string(&in);
        CHECK(!cog_json_is_equal(string, "a"));
        cog_json_copy_string(&in, string, copy, sizeof copy);
        CHECK_EQ_STR("", copy);
        CHECK(!cog_json_close(&in));
        CHECK_EQ_STR("line 2: a string holds \\u0000 or half a surrogate pair", in.problem);
    }
}

TEST(json_stops_at_a_problem_of_the_callers) {
    cog_json in = open_text("[\n{\"turet\": 1, \"b\": \n2}, 3, \"text\"]");
    cog_json_string name;
    char copy[8] = "before";
    int item_count = 0;
    cog_json_begin_array(&in);
    while (cog_json_take_item(&in)) {
        item_count++;
        cog_json_begin_object(&in);
        while (cog_json_take_field(&in, &name)) {
            cog_json_fail(&in, "no component named \"%.*s\"", (int)name.size, name.ptr);
            CHECK_EQ_INT(COG_JSON_NONE, cog_json_get_type(&in));
            CHECK_EQ_INT(0, cog_json_read_int64(&in));
            CHECK_EQ_FLOAT(0, cog_json_read_float(&in), 0);
            CHECK_EQ_UINT(0, cog_json_read_string(&in).size);
            cog_json_copy_string(&in, name, copy, sizeof copy);
            CHECK_EQ_STR("", copy);
            cog_json_skip(&in);
        }
    }
    CHECK_EQ_INT(1, item_count);
    cog_json_fail(&in, "another");
    CHECK(!cog_json_close(&in));
    CHECK_EQ_STR("line 2: no component named \"turet\"", in.problem);
}

TEST(json_tells_a_line_while_the_reading_goes_on) {
    cog_json in = open_text("{\n\"known\": 1,\n\"unknown\":\n\n[\n1],\n\"last\": 2\n}");
    cog_json_string name;
    uint32_t unknown_line = 0;
    int64_t last = 0;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (cog_json_is_equal(name, "unknown")) unknown_line = cog_json_get_line(&in);
        if (cog_json_is_equal(name, "last")) last = cog_json_read_int64(&in);
        else cog_json_skip(&in);
    }
    CHECK_EQ_UINT(3, unknown_line);
    CHECK_EQ_INT(2, last);
    CHECK_EQ_UINT(8, cog_json_get_line(&in)); // the object's end, where a field it lacks is told
    CHECK(cog_json_close(&in));
}

TEST(json_reads_a_kept_value_later_in_any_order) {
    cog_json in = open_text("{\"a\": [1, 2],\n\"b\": {\"c\": \n\"x\"},\n\"d\": 4}"), places[3];
    cog_json_string name;
    size_t count = 0;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        places[count++] = in;
        cog_json_skip(&in);
    }
    CHECK(cog_json_close(&in));
    CHECK_EQ_UINT(3, count);
    CHECK_EQ_INT(4, cog_json_read_int64(&places[2]));
    cog_json_begin_object(&places[1]);
    CHECK(cog_json_take_field(&places[1], &name));
    CHECK_EQ_INT(0, cog_json_read_int64(&places[1]));
    CHECK(strncmp(places[1].problem, "line 3: ", 8) == 0);
    cog_json_begin_array(&places[0]);
    CHECK(cog_json_take_item(&places[0]));
    CHECK_EQ_INT(1, cog_json_read_int64(&places[0]));
}

static void leave_value(cog_json *in) {
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {}
}

static void read_value_twice(cog_json *in) {
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        cog_json_read_int64(in);
        cog_json_read_int64(in);
    }
}

static void leave_loop(cog_json *in) {
    cog_json_begin_array(in);
    cog_json_take_item(in);
    cog_json_skip(in);
}

static void take_field_of_array(cog_json *in) {
    cog_json_string name;
    cog_json_begin_array(in);
    while (cog_json_take_field(in, &name)) cog_json_skip(in);
}

static void read_nothing(cog_json *) {}

TEST(json_tells_a_caller_that_reads_out_of_turn) {
    static const struct {
        void (*read)(cog_json *in);
        const char *problem;
    } cases[] = {
        {leave_value, "line 1: a value is neither read nor skipped"},
        {read_value_twice, "line 1: a value is read where none is due"},
        {leave_loop, "line 1: the file is not read to its end"},
        {take_field_of_array, "line 1: a field is taken outside an object"},
        {read_nothing, "line 1: the file is not read to its end"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_json in = open_text("[1, 2]");
        cases[i].read(&in);
        CHECK(!cog_json_close(&in));
        CHECK_EQ_STR(cases[i].problem, in.problem);
    }
}
