// cog_json_read_double, in a file of its own: a static or web game that calls it alone carries it, not every one that
// reads JSON.

#include "cog/json.h"

#include <math.h>
#include <string.h>

// A number from 0 in fixed point, in words of 32 bits, the lowest first. The words below unit_word are its fraction,
// which holds half of the smallest double, 2^-1075, and all above it.
constexpr size_t unit_word = 34;
// Two doubles' middle has 767 digits at most, so what follows this many only tells whether there is more.
constexpr int64_t most_digits = 768;
// The fraction, and those digits with 8 zeros after them, 2578 bits.
constexpr size_t most_words = unit_word + 81;

typedef struct fixed_number {
    uint32_t words[most_words];
    size_t word_count; // past the highest that is not 0, or unit_word
    bool has_more;     // it is a little more than its words say
} fixed_number;

// For a number that is still whole.
static void multiply_and_add(fixed_number *number, uint32_t factor, uint32_t added) {
    uint64_t carried = added;
    for (size_t i = unit_word; i < number->word_count; i++) {
        carried += (uint64_t)number->words[i] * factor;
        number->words[i] = (uint32_t)carried;
        carried >>= 32;
    }
    if (carried) number->words[number->word_count++] = (uint32_t)carried;
}

static void divide(fixed_number *number, uint32_t divisor) {
    uint64_t remainder = 0;
    for (size_t i = number->word_count; i-- > 0;) {
        remainder = remainder << 32 | number->words[i];
        number->words[i] = (uint32_t)(remainder / divisor);
        remainder %= divisor;
    }
    number->has_more |= remainder != 0;
    while (number->word_count && !number->words[number->word_count - 1]) number->word_count--;
}

static bool has_bit(const fixed_number *number, size_t bit) {
    return number->words[bit / 32] >> bit % 32 & 1;
}

// The double nearest to it, of two as near the even one, or INFINITY past them all.
static double round_to_double(const fixed_number *number) {
    constexpr size_t smallest_bit = 32 * unit_word - 1074; // the smallest double's
    constexpr int fraction_bits = 52;
    size_t bit_count = 32 * number->word_count;
    while (bit_count > 0 && !has_bit(number, bit_count - 1)) bit_count--;
    // The lowest that the double keeps.
    size_t lowest_bit = bit_count > smallest_bit + fraction_bits ? bit_count - 1 - fraction_bits : smallest_bit;
    if (lowest_bit - smallest_bit > 2045) return INFINITY; // the largest double's
    uint64_t kept = 0;
    for (size_t bit = bit_count; bit-- > lowest_bit;) kept = kept << 1 | has_bit(number, bit);
    bool is_past_middle = number->has_more;
    for (size_t bit = lowest_bit - 1; bit-- > 0 && !is_past_middle;) is_past_middle = has_bit(number, bit);
    // The top bit kept, where all 53 are, adds 1 to the exponent, and so does a carry past them.
    uint64_t bits = ((uint64_t)(lowest_bit - smallest_bit) << fraction_bits) + kept;
    bits += has_bit(number, lowest_bit - 1) && (is_past_middle || (kept & 1));
    double value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

// The double nearest to a number without its sign, already checked to be JSON's.
static double parse_double(const char *at, const char *end) {
    fixed_number number = {.word_count = unit_word};
    int64_t digit_count = 0, exponent = 0; // from the first digit that is not 0; of 10
    bool is_fraction = false;
    for (; at < end && *at != 'e' && *at != 'E'; at++) {
        if (*at == '.') {
            is_fraction = true;
            continue;
        }
        uint32_t digit = (uint32_t)(*at - '0');
        if (digit_count < most_digits) {
            multiply_and_add(&number, 10, digit);
            digit_count += digit_count || digit;
            exponent -= is_fraction;
        } else {
            number.has_more |= digit != 0;
            exponent += !is_fraction;
        }
    }
    if (at < end) {
        bool is_below = *++at == '-';
        if (*at == '-' || *at == '+') at++;
        int64_t written = 0;
        for (; at < end; at++)
            if (written < INT32_MAX) written = written * 10 + (*at - '0');
        exponent += is_below ? -written : written;
    }
    // It is at least 10^(digit_count + exponent - 1), and below ten times that.
    if (!digit_count || digit_count + exponent < -323) return 0;
    if (digit_count + exponent > 309) return INFINITY;
    for (; exponent % 9; exponent--) multiply_and_add(&number, 10, 0);
    for (; exponent > 0; exponent -= 9) multiply_and_add(&number, 1000000000, 0);
    for (; exponent < 0; exponent += 9) divide(&number, 1000000000);
    return round_to_double(&number);
}

double cog_json_read_double(cog_json *in) {
    if (cog_json_get_type(in) != COG_JSON_NUMBER && in->is_value_due) {
        in->latest = in->at;
        cog_json_fail(in, "expected a number");
        return 0;
    }
    const char *start = in->at;
    cog_json_skip(in);
    if (in->problem[0]) return 0;
    bool is_negative = *start == '-';
    double value = parse_double(start + is_negative, in->at);
    if (isinf(value)) {
        cog_json_fail(in, "a number is past a double's range");
        return 0;
    }
    return is_negative ? -value : value;
}
