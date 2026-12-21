// Easings (architecture.md, Tween, Easings): Penner's 31 curves under cog's numbers, 0 to 30, as Go's mux built them,
// and the game's own curves from 256, kept in one table for every timeline, indexed by number.

#include "tween/builtin/tween.h"
#include "core/api.h"

#include <math.h>

// The first number a game registers a curve at: those below are cog's.
#define FIRST_GAME_EASING 256

// Penner's parameters: how far his Back curves pull back from their start, and the period his Elastic curves
// oscillate with. His InOut curves pull back 1.525 times as far, and oscillate half again as slowly.
#define BACK_OVERSHOOT 1.70158
#define ELASTIC_PERIOD 0.3

#define PI 3.14159265358979323846

// Each family's In curve over a span's progress from 0 to 1, as easings.net writes it, and Sine's and Bounce's Out.

static double linear(double t) { return t; }
static double quad_in(double t) { return t * t; }
static double cubic_in(double t) { return t * t * t; }
static double quart_in(double t) { return t * t * t * t; }
static double quint_in(double t) { return t * t * t * t * t; }
static double sine_in(double t) { return 1 - cos(t * PI / 2); }
static double sine_out(double t) { return sin(t * PI / 2); } // its In flipped, exactly 0 at 0
static double expo_in(double t) { return t == 0 ? 0 : exp2(10 * t - 10); }
static double circ_in(double t) { return 1 - sqrt(1 - t * t); }

// Penner's (overshoot + 1)t³ − overshoot·t², written so that it is exactly 1 at 1.
static double back_in_with(double overshoot, double t) { return t * t * (t + overshoot * (t - 1)); }
static double back_in(double t) { return back_in_with(BACK_OVERSHOOT, t); }
static double back_in_out_in(double t) { return back_in_with(BACK_OVERSHOOT * 1.525, t); }

// Elastic's In curve, which oscillates with period, growing, before it reaches its end.
static double elastic_in_with(double period, double t) {
    if (t == 0 || t == 1) return t;
    return -exp2(10 * t - 10) * sin((t - 1 - period / 4) * 2 * PI / period);
}
static double elastic_in(double t) { return elastic_in_with(ELASTIC_PERIOD, t); }
static double elastic_in_out_in(double t) { return elastic_in_with(ELASTIC_PERIOD * 1.5, t); }

static double bounce_out(double t) {
    const double strength = 7.5625, width = 2.75;
    if (t < 1 / width) return strength * t * t;
    if (t < 2 / width) {
        t -= 1.5 / width;
        return strength * t * t + 0.75;
    }
    if (t < 2.5 / width) {
        t -= 2.25 / width;
        return strength * t * t + 0.9375;
    }
    t -= 2.625 / width;
    return strength * t * t + 0.984375;
}
static double bounce_in(double t) { return 1 - bounce_out(1 - t); }

// How an easing follows its curve: as it is, played backwards and upside down, an In curve's Out, or over the first
// half and then flipped over the second, an In curve's InOut.
typedef enum { CURVE_AS_IS, CURVE_FLIPPED, CURVE_IN_OUT } curve_use;

static const struct {
    double (*curve)(double t);
    curve_use use;
} builtins[] = {
    [COG_EASE_LINEAR] = {linear, CURVE_AS_IS},
    [COG_EASE_QUAD_IN] = {quad_in, CURVE_AS_IS},
    [COG_EASE_QUAD_OUT] = {quad_in, CURVE_FLIPPED},
    [COG_EASE_QUAD_IN_OUT] = {quad_in, CURVE_IN_OUT},
    [COG_EASE_CUBIC_IN] = {cubic_in, CURVE_AS_IS},
    [COG_EASE_CUBIC_OUT] = {cubic_in, CURVE_FLIPPED},
    [COG_EASE_CUBIC_IN_OUT] = {cubic_in, CURVE_IN_OUT},
    [COG_EASE_QUART_IN] = {quart_in, CURVE_AS_IS},
    [COG_EASE_QUART_OUT] = {quart_in, CURVE_FLIPPED},
    [COG_EASE_QUART_IN_OUT] = {quart_in, CURVE_IN_OUT},
    [COG_EASE_QUINT_IN] = {quint_in, CURVE_AS_IS},
    [COG_EASE_QUINT_OUT] = {quint_in, CURVE_FLIPPED},
    [COG_EASE_QUINT_IN_OUT] = {quint_in, CURVE_IN_OUT},
    [COG_EASE_SINE_IN] = {sine_in, CURVE_AS_IS},
    [COG_EASE_SINE_OUT] = {sine_out, CURVE_AS_IS},
    [COG_EASE_SINE_IN_OUT] = {sine_in, CURVE_IN_OUT},
    [COG_EASE_EXPO_IN] = {expo_in, CURVE_AS_IS},
    [COG_EASE_EXPO_OUT] = {expo_in, CURVE_FLIPPED},
    [COG_EASE_EXPO_IN_OUT] = {expo_in, CURVE_IN_OUT},
    [COG_EASE_CIRC_IN] = {circ_in, CURVE_AS_IS},
    [COG_EASE_CIRC_OUT] = {circ_in, CURVE_FLIPPED},
    [COG_EASE_CIRC_IN_OUT] = {circ_in, CURVE_IN_OUT},
    [COG_EASE_BACK_IN] = {back_in, CURVE_AS_IS},
    [COG_EASE_BACK_OUT] = {back_in, CURVE_FLIPPED},
    [COG_EASE_BACK_IN_OUT] = {back_in_out_in, CURVE_IN_OUT},
    [COG_EASE_ELASTIC_IN] = {elastic_in, CURVE_AS_IS},
    [COG_EASE_ELASTIC_OUT] = {elastic_in, CURVE_FLIPPED},
    [COG_EASE_ELASTIC_IN_OUT] = {elastic_in_out_in, CURVE_IN_OUT},
    [COG_EASE_BOUNCE_IN] = {bounce_in, CURVE_AS_IS},
    [COG_EASE_BOUNCE_OUT] = {bounce_out, CURVE_AS_IS},
    [COG_EASE_BOUNCE_IN_OUT] = {bounce_in, CURVE_IN_OUT},
};

// The game's curves, each at its number less 256, NULL where none is registered.
static cog_easing_fn *game_easings;
static uint32_t game_easing_count;

bool tween_easing_has_curve(uint16_t easing) {
    if (easing < FIRST_GAME_EASING) return easing < sizeof builtins / sizeof *builtins;
    uint32_t index = easing - FIRST_GAME_EASING;
    return index < game_easing_count && game_easings[index];
}

double tween_ease(uint16_t easing, double t) {
    if (easing >= FIRST_GAME_EASING) return game_easings[easing - FIRST_GAME_EASING]((float)t);
    double (*curve)(double) = builtins[easing].curve;
    switch (builtins[easing].use) {
    case CURVE_AS_IS: return curve(t);
    case CURVE_FLIPPED: return 1 - curve(1 - t);
    case CURVE_IN_OUT: return t < 0.5 ? curve(2 * t) / 2 : 1 - curve(2 - 2 * t) / 2;
    }
    return t;
}

void tween_register_easing(uint16_t number, cog_easing_fn easing) {
    static const char call[] = "tween_api->register_easing";
    if (number < FIRST_GAME_EASING) {
        core_api->fail_at_call(call, "easing %u is below %u, which are cog's", number, FIRST_GAME_EASING);
        return;
    }
    if (!easing) {
        core_api->fail_at_call(call, "easing %u is given a NULL curve", number);
        return;
    }
    if (tween_easing_has_curve(number)) {
        core_api->fail_at_call(call, "easing %u is registered already", number);
        return;
    }
    uint32_t index = (uint32_t)number - FIRST_GAME_EASING;
    if (index >= game_easing_count) {
        game_easings = core_api->realloc(game_easings, (index + 1) * sizeof *game_easings);
        for (uint32_t i = game_easing_count; i < index; i++) game_easings[i] = nullptr;
        game_easing_count = index + 1;
    }
    game_easings[index] = easing;
}
