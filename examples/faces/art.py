# The faces example's model, data/face.glb: a head in a hat on a neck, its morph targets and its motions, all worked out
# here from nothing but the numbers below, and under cog's licence.
#
#   python3 art.py
#
# writes it, the same bytes every run. Every shape below is a function of the weights it is drawn at, so a morph target
# is what a weight of 1 changes in it. Lengths are the head's, which is about 1 high, angles radians and times seconds;
# +Y is up, and the face looks along +Z, so its left is +X. All shapes are in one space, whose middle is the head's.

import json
import math
import struct
from pathlib import Path

DATA = Path(__file__).parent / "data"
RATE = 30   # keys a second

TARGETS = ["Smile", "JawOpen", "Blink", "Size", "LipsRound", "LipsWide", "LipUp", "CheeksPuffed", "BrowsUp",
           "BrowsDown"]

# Colours, in linear RGB.
SKIN, BLUSH, LIPS = (0.80, 0.43, 0.27), (0.80, 0.22, 0.15), (0.62, 0.20, 0.145)
THROAT, TONGUE, TOOTH = (0.09, 0.008, 0.010), (0.62, 0.13, 0.12), (0.86, 0.82, 0.72)
HAIR, LASHES = (0.075, 0.028, 0.014), (0.030, 0.012, 0.008)
EYE_WHITE, IRIS, IRIS_EDGE, PUPIL = (0.86, 0.85, 0.82), (0.05, 0.34, 0.36), (0.01, 0.08, 0.12), (0.004, 0.004, 0.006)
WOOL, CREAM, SWEATER = (0.62, 0.060, 0.035), (0.86, 0.74, 0.54), (0.035, 0.12, 0.22)


# ---- small sums

def smooth(start, end, value):
    """0 at start, 1 at end, and slow at both."""
    share = min(1, max(0, (value - start) / (end - start)))
    return share * share * (3 - 2 * share)


def mix(one, other, share):
    return tuple(a + (b - a) * share for a, b in zip(one, other))


def shade(color, share):
    return tuple(part * share for part in color)


def add(one, other, share=1):
    return tuple(a + b * share for a, b in zip(one, other))


def make_unit(vector):
    length = math.sqrt(sum(part * part for part in vector))
    return tuple(part / length for part in vector) if length > 1e-12 else (0.0, 0.0, 1.0)


def get_direction(at, down):
    """at counts from ahead to the left, about Y, and down from straight up."""
    return math.sin(down) * math.sin(at), math.cos(down), math.sin(down) * math.cos(at)


def pitch(point, angle, center=(0, 0, 0)):
    """point turned about X through center: what points ahead goes down."""
    x, y, z = (a - b for a, b in zip(point, center))
    return (x + center[0], y * math.cos(angle) - z * math.sin(angle) + center[1],
            y * math.sin(angle) + z * math.cos(angle) + center[2])


# ---- parts: grids of points, closed around, that a mesh is put together from

class Part:
    """rows of points, each closed around counter-clockwise as seen from where the rows go. A row of one is a tip."""

    def __init__(self, rows, colors, is_open=False):
        self.points = [point for row in rows for point in row]
        self.colors = [color for row in colors for color in row]
        self.triangles = []
        first = 0
        for row, after in zip(rows, rows[1:]):
            second = first + len(row)
            count = max(len(row), len(after))
            for i in range(count - 1 if is_open else count):
                j = (i + 1) % count
                a, b = (first, first) if len(row) == 1 else (first + i, first + j)
                c, d = (second, second) if len(after) == 1 else (second + i, second + j)
                self.triangles += [triangle for triangle in ((a, c, d), (a, d, b)) if len(set(triangle)) == 3]
            first = second


def make_ball(center, radii, rings, sides, color, get_radius=lambda around, down: 1):
    """An ellipsoid, its tips above and below."""
    rows = []
    for ring in range(rings + 1):
        down = math.pi * ring / rings
        around = [2 * math.pi * side / sides for side in range(1 if ring in (0, rings) else sides)]
        rows.append([tuple(c + r * get_radius(at, down) * part for c, r, part in zip(
            center, radii, get_direction(at, down)))
            for at in around])
    return Part(rows, [[color] * len(row) for row in rows])


# ---- the head: a grid that spreads from the mouth over the whole of it

RADII = (0.455, 0.54, 0.47)
MOUTH_DOWN = 0.43     # how far below straight ahead the mouth is, as an angle
MOUTH_HALF = 0.34     # half its width, on a unit sphere
SIDES = 64
HINGE = (0, -0.03, -0.06)   # what the jaw turns about
JAW_ANGLE = 0.40


def get_bump(direction, center, width):
    return math.exp(-sum((a - b) ** 2 for a, b in zip(direction, make_unit(center))) / width ** 2)


def get_both_bumps(direction, center, width):
    """The bump at center and the one across the face."""
    return get_bump(direction, center, width) + get_bump(direction, (-center[0], *center[1:]), width)


def place_on_head(direction, weights):
    """Where the head's skin is, seen from its middle in direction."""
    x, y, z = direction
    jaw = 1 - 0.13 * smooth(0.0, 1.0, -y)
    swell = (1 + 0.060 * get_both_bumps(direction, (0.62, -0.22, 0.75), 0.34)        # cheeks
             + 0.045 * get_bump(direction, (0, -0.80, 0.62), 0.24)                   # chin
             - 0.050 * get_both_bumps(direction, (0.36, 0.14, 0.90), 0.22)           # where the eyes lie
             + 0.200 * get_bump(direction, (0, -0.075, 1), 0.125)                    # nose
             + 0.050 * get_both_bumps(direction, (0.105, -0.115, 1), 0.07)
             + 0.050 * get_bump(direction, (0, 0.06, 1), 0.10)
             + 0.075 * weights.get("Smile", 0) * get_both_bumps(direction, (0.56, -0.13, 0.80), 0.24)
             + 0.120 * weights.get("CheeksPuffed", 0) * get_both_bumps(direction, (0.66, -0.42, 0.66), 0.30))
    return (x * RADII[0] * jaw * swell, y * RADII[1] * swell, z * RADII[2] * swell)


def spread_from_mouth(x, y):
    """The direction at x, y of a flat map laid on the sphere at the mouth, true to shape."""
    away = (x * x + y * y) / 4
    ahead = (1 - away) / (1 + away)
    up = y / (1 + away)
    return (x / (1 + away), up * math.cos(MOUTH_DOWN) - ahead * math.sin(MOUTH_DOWN),
            up * math.sin(MOUTH_DOWN) + ahead * math.cos(MOUTH_DOWN))


def open_jaw(point, angle, share, weights):
    """point as the jaw's turn takes it, by share. angle goes around the mouth, from its left corner over the top."""
    share *= smooth(-0.14, 1, -math.sin(angle)) * smooth(-0.10, 0.24, point[2]) * weights.get("JawOpen", 0)
    return mix(point, pitch(point, JAW_ANGLE, HINGE), share)


def place_by_mouth(angle, away, weights, inside=(1, 0, 0), lip=0.0):
    """A point of the skin at angle around the mouth and away from it, 0 being where the lips meet. inside, a share of
    the mouth's width, half a height and a depth, is one within the mouth. lip is how full the lips are there."""
    side, up = math.cos(angle), math.sin(angle)
    width, height, depth = inside
    x = MOUTH_HALF * math.cosh(away) * side * width
    y = MOUTH_HALF * math.sinh(away) * up + height * up
    near, at_lips = math.exp(-(away / 0.8) ** 2), math.exp(-(away / 0.42) ** 2) * (1 - smooth(0, 0.08, depth))
    smile, lips_round, wide = weights.get("Smile", 0), weights.get("LipsRound", 0), weights.get("LipsWide", 0)
    x *= 1 + near * (0.30 * smile - 0.44 * lips_round + 0.24 * wide - 0.12 * weights.get("CheeksPuffed", 0))
    y += near * ((0.07 * side * side - 0.03) * (1 - 0.85 * lips_round)
                 + smile * (0.16 * side * side - 0.040 * smooth(0.3, -0.6, up)))
    y += at_lips * (up * (0.090 * lips_round + 0.030 * wide) + 0.10 * weights.get("LipUp", 0) * smooth(-0.1, 1, up))
    direction = spread_from_mouth(x, y)
    out = lip * (1 + 0.5 * lips_round - 0.2 * smile) + 0.085 * lips_round * at_lips
    point = add(place_on_head(direction, weights), direction, out)
    return open_jaw((point[0], point[1], point[2] - depth), angle, 1 - 1.2 * depth, weights)


def get_skin_color(direction, away):
    color = mix(SKIN, BLUSH, 0.42 * get_both_bumps(direction, (0.60, -0.17, 0.78), 0.23)
                + 0.30 * get_bump(direction, (0, -0.09, 1), 0.12))
    color = shade(color, 1 - 0.45 * smooth(0.55, 1.0, -direction[1])                  # below the chin
                  - 0.30 * get_both_bumps(direction, (0.36, 0.17, 0.90), 0.17)        # around the eyes
                  - 0.35 * smooth(0.52, 0.70, direction[1])                           # below the hat
                  - 0.12 * get_bump(direction, (0, -0.24, 1), 0.07))                  # below the nose
    return mix(LIPS, color, smooth(0.20, 0.30, away))


def make_skin(weights):
    aways = [0.0, 0.05, 0.11, 0.17, 0.23, 0.29, 0.35, 0.42]
    while aways[-1] < 4.6:
        aways.append(aways[-1] + (0.095 if aways[-1] < 2.4 else 0.16))
    angles = [2 * math.pi * side / SIDES for side in range(SIDES)]
    # The mouth's inside, from its far end to the lips.
    insides = [((0.55, 0.12, 0.26), THROAT), ((0.92, 0.26, 0.19), THROAT), ((1.0, 0.24, 0.09), shade(THROAT, 2)),
               ((1.0, 0.10, 0.045), mix(THROAT, LIPS, 0.5)), ((1.0, 0.015, 0.018), LIPS)]
    rows = [[place_by_mouth(math.pi / 2, 0, weights, (0, 0, 0.28))]]
    colors = [[THROAT]]
    for inside, color in insides:
        rows.append([place_by_mouth(angle, 0, weights, inside, 0.012) for angle in angles])
        colors.append([color] * SIDES)
    for away in aways:
        lip = 0.012 + 0.024 * math.sin(math.pi * min(1, away / 0.30)) - 0.012 * smooth(0.15, 0.36, away)
        rows.append([place_by_mouth(angle, away, weights, lip=lip) for angle in angles])
        colors.append([get_skin_color(spread_from_mouth(MOUTH_HALF * math.cosh(away) * math.cos(angle),
                                                        MOUTH_HALF * math.sinh(away) * math.sin(angle)), away)
                       for angle in angles])
    rows.append([place_on_head(spread_from_mouth(0, 1e6), weights)])
    colors.append([SKIN])
    return Part(rows, colors)


def make_ear(side):
    rows, colors = [], []
    for ring in range(9):
        out = math.pi * ring / 8
        around, ahead = math.sin(out), math.cos(out)
        hollow = 0.75 * math.exp(-(around / 0.62) ** 4) if ahead > 0 else 0   # its front is a dish
        thick = 0.040 * ahead * (1 - 1.6 * hollow)
        row = []
        for number in range(1 if ring in (0, 8) else 24):
            at = 2 * math.pi * number / 24
            up, back = 0.125 * around * math.sin(at), 0.080 * around * math.cos(at) * (1 + 0.25 * math.sin(at))
            # Its front looks out and ahead.
            row.append((side * (0.468 + 0.55 * back + 0.83 * thick), -0.005 + up, -0.05 - 0.83 * back + 0.55 * thick))
        rows.append(row if side < 0 else row[::-1])
        colors.append([mix(SKIN, shade(BLUSH, 0.75), 0.75 * hollow)] * len(row))
    return Part(rows, colors)


def make_hair(weights):
    """A cap of hair, seen where the hat ends: locks on the forehead, before the ears and down to the nape."""
    rows, colors = [[add(place_on_head((0, 1, 0), weights), (0, 0.02, 0))]], [[HAIR]]
    count = 63
    for ring in range(1, 12):
        row = []
        for side in range(count):
            at = 2 * math.pi * side / count
            back = (1 - math.cos(at)) / 2
            lock = abs(math.sin(4.5 * at + 0.5))
            end = 0.90 + 0.10 * lock * (1 - back) + 0.83 * smooth(0.17, 0.42, back) + 0.12 * smooth(0.6, 1, back)
            down = end * min(1, ring / 10)
            direction = get_direction(at, down)
            thick = 0.036 * math.sqrt(max(0, 1 - (ring / 10.5) ** 6)) if ring < 11 else -0.03
            row.append(add(place_on_head(direction, weights), direction, thick * (0.85 + 0.15 * lock)))
        rows.append(row)
        colors.append([HAIR] * count)
    return Part(rows, colors)


# ---- the eyes

EYE, EYE_RADIUS, LID_RADIUS = (0.168, 0.082, 0.325), 0.128, 0.137
EYE_TURN = 0.10   # how far each looks outwards, as a ball that bulges does


def place_at_eye(point, side):
    x, y, z = point
    return (side * EYE[0] + x * math.cos(EYE_TURN) + side * z * math.sin(EYE_TURN), EYE[1] + y,
            EYE[2] + z * math.cos(EYE_TURN) - side * x * math.sin(EYE_TURN))


def make_eyeball(side, weights):
    """Rings around where it looks. It draws back a little in a blink, out of the way of the lids, which go straight."""
    rows, colors = [], []
    rings = [(0, PUPIL), (0.09, PUPIL), (0.185, PUPIL), (0.185, IRIS), (0.27, IRIS), (0.36, mix(IRIS, IRIS_EDGE, 0.5)),
             (0.415, IRIS_EDGE), (0.43, EYE_WHITE), (0.62, EYE_WHITE), (0.85, EYE_WHITE), (1.1, EYE_WHITE),
             (1.4, shade(EYE_WHITE, 0.7)), (1.8, shade(EYE_WHITE, 0.5))]
    for out, color in rings:
        count = 1 if out == 0 else 32
        # Darker above, where the lid would cast its shadow.
        rows.append([place_at_eye((EYE_RADIUS * math.sin(out) * math.cos(2 * math.pi * i / 32),
                                   EYE_RADIUS * math.sin(out) * math.sin(2 * math.pi * i / 32),
                                   EYE_RADIUS * math.cos(out) * (1 - 0.10 * weights.get("Blink", 0))), side)
                     for i in range(count)])
        colors.append([shade(color, 1 - 0.40 * smooth(0.25, 0.75, math.sin(out) * math.sin(2 * math.pi * i / 32)))
                       for i in range(count)])
    return Part(rows, colors)


def make_glint(side, weights):
    """The light that shines back from the eye, painted, up and to the right of the picture."""
    rows = []
    for out in (0, 0.05, 0.10):
        row = []
        ahead = EYE_RADIUS * (1.012 - 0.10 * weights.get("Blink", 0))
        for i in range(1 if out == 0 else 12):
            at = 2 * math.pi * i / 12
            x, y = 0.17 + out * math.cos(at), 0.19 + out * math.sin(at)
            row.append(place_at_eye((EYE_RADIUS * 1.012 * x, EYE_RADIUS * 1.012 * y,
                                     ahead * math.sqrt(1 - x * x - y * y)), side))
        rows.append(row)
    return Part(rows, [[(1, 1, 1)] * len(row) for row in rows])


def make_lid(side, weights, is_upper):
    """A piece of a ball that turns about the eye's corners. Its edge has a thickness, and the upper one lashes."""
    blink = weights.get("Blink", 0)
    if is_upper:
        edge = 0.60 - 0.86 * blink + 0.13 * weights.get("BrowsUp", 0) - 0.20 * weights.get("BrowsDown", 0)
    else:
        edge = -0.66 + 0.40 * blink + 0.24 * weights.get("Smile", 0) + 0.08 * weights.get("BrowsDown", 0)
    start = 2.0 if is_upper else -2.0
    rows, colors = [], []
    skin = mix(SKIN, BLUSH, 0.16 if is_upper else 0.08)
    for ring in range(10):
        share = min(ring, 7) / 7
        turn = start + (edge - start) * share
        radius = [1, 0.99, 0.94][max(0, ring - 7)] * LID_RADIUS * (1 + 0.035 * blink * share)
        row = []
        for i in range(21):
            along = math.pi * i / 20
            row.append(place_at_eye((-radius * math.cos(along), radius * math.sin(along) * math.sin(turn),
                                     radius * math.sin(along) * math.cos(turn)), side))
        rows.append(row if is_upper else row[::-1])
        color = LASHES if is_upper and ring >= 7 else shade(skin, 1 - 0.25 * smooth(0.6, 1.5, abs(turn)))
        colors.append([color] * len(row))
    return Part(rows, colors, is_open=True)


# ---- what is not the head's mesh: teeth, brows and a hat

def make_teeth(weights):
    """Two rows of teeth and the tongue, the lower row on the jaw."""
    parts = []
    # For each row where its teeth are along it, how far it reaches, half a tooth's width, how high it is, and its share
    # of the jaw's turn.
    for turns, reach, wide, up, share in (([0.230 * number for number in range(-4, 5)], 0.150, 0.0235, -0.224, 0),
                                          ([0.215 * (number + 0.5) for number in range(-4, 4)],
                                           0.138, 0.0215, -0.274, 1)):
        for at in turns:
            high = 0.034 if share else 0.044 if abs(at) < 0.25 else 0.038
            ball = make_ball((0, 0, 0), (1, 1, 1), 6, 10, TOOTH)
            points = []
            for x, y, z in ball.points:   # a ball drawn out towards a brick, and turned along the row
                x, y, z = (wide * math.copysign(abs(x) ** 0.6, x), high * math.copysign(abs(y) ** 0.6, y),
                           0.015 * math.copysign(abs(z) ** 0.8, z))
                points.append((reach * math.sin(at) + x * math.cos(at) + z * math.sin(at), up + y,
                               0.215 + reach * math.cos(at) + z * math.cos(at) - x * math.sin(at)))
            ball.points = points
            parts.append((ball, share))
    parts.append((make_ball((0, -0.285, 0.225), (0.098, 0.042, 0.135), 10, 20, TONGUE), 0.92))
    for part, share in parts:
        share *= weights.get("JawOpen", 0)
        part.points = [mix(point, pitch(point, JAW_ANGLE, HINGE), share) for point in part.points]
    return [part for part, _ in parts]


def make_brow(side, weights):
    """A tube over the eye, thickest near the nose."""
    rows = []
    for ring in range(15):
        share = ring / 14
        x = 0.062 + 0.215 * share
        y = 0.258 + 0.040 * math.sin(math.pi * min(1, share * 0.85 + 0.12)) - 0.028 * share
        y += weights.get("BrowsUp", 0) * (0.042 - 0.006 * share)
        y -= weights.get("BrowsDown", 0) * (0.066 - 0.070 * share)
        x -= weights.get("BrowsDown", 0) * 0.018 * (1 - share)
        across, up = x / RADII[0], y / RADII[1]
        out = place_on_head(make_unit((across, up, math.sqrt(1 - across * across - up * up))), {})
        middle = (side * x, y, out[2] + 0.012)
        thick = 0.026 * math.sqrt(max(0, 1 - (2 * share - 1) ** 8)) * (1 - 0.45 * share)
        slant = 0.35 - 0.75 * share
        count = 1 if ring in (0, 14) else 12
        row = [add(middle, (-side * thick * math.sin(2 * math.pi * i / 12) * math.sin(slant),
                            thick * math.sin(2 * math.pi * i / 12), 0.75 * thick * math.cos(2 * math.pi * i / 12)))
               for i in range(count)]
        rows.append(row if side > 0 else row[::-1])
    return Part(rows, [[HAIR] * len(row) for row in rows])


HAT_BACK = 0.23   # how far it is tipped back


def make_hat():
    """A knitted hat with a folded edge, its ribs from the top down, and a tassel ball on it."""
    count, ribs = 104, 26
    rim = 1.09
    # Each a share of the way from the top to the rim, how far it is from the head, and how deep its ribs are.
    rings = [(0.05, 0.200, 0), (0.12, 0.198, 0.2), (0.20, 0.190, 0.4), (0.29, 0.175, 0.5), (0.39, 0.153, 0.5),
             (0.49, 0.126, 0.5), (0.59, 0.096, 0.5), (0.68, 0.065, 0.5), (0.735, 0.044, 0.4),
             (0.745, 0.060, 0.6), (0.77, 0.080, 1), (0.82, 0.090, 1), (0.88, 0.092, 1), (0.94, 0.088, 1),
             (0.985, 0.076, 1), (1.0, 0.052, 0.6), (0.985, 0.020, 0)]
    rows, colors = [[add(place_on_head((0, 1, 0), {}), (0, 0.200, -0.05))]], [[WOOL]]
    for share, away, depth in rings:
        row, tints = [], []
        for side in range(count):
            at = 2 * math.pi * side / count
            down = share * rim
            direction = pitch(get_direction(at, down), -HAT_BACK)
            rib = math.cos(ribs * at)
            row.append(add(place_on_head(direction, {}), direction, away + 0.0065 * depth * rib))
            color = CREAM if share >= 0.745 or 0.45 < share < 0.55 else WOOL
            tints.append(shade(color, 1 - 0.30 * depth * (1 - rib) / 2 - (0.45 if share in (0.735, 0.745) else 0)))
        rows.append(row)
        colors.append(tints)

    def get_tuft(around, down):
        return (1 + 0.055 * math.sin(9 * around + 5 * down) * math.sin(11 * down)
                + 0.03 * math.sin(17 * around - 7 * down))
    top = pitch((0, 0.840, 0), -HAT_BACK * 0.55)
    ball = make_ball(top, (0.125, 0.118, 0.125), 18, 32, CREAM, get_tuft)
    return [Part(rows, colors), ball]


# ---- the neck and the shoulders, which no target moves

NECK = (0, -0.56, -0.05)       # the joint the head nods about
CHEST = (0, -1.05, -0.05)


def make_shoulders():
    """The neck, a rolled collar and a sweater down to below the picture's edge, and each point's share of the neck."""
    neck = [(-0.30, 0.17), (-0.38, 0.168), (-0.46, 0.165), (-0.54, 0.165), (-0.62, 0.17), (-0.70, 0.175)]
    sweater = [(-0.62, 0.178), (-0.575, 0.190), (-0.555, 0.212), (-0.565, 0.238), (-0.605, 0.252), (-0.65, 0.250),
               (-0.685, 0.235), (-0.70, 0.240), (-0.712, 0.275), (-0.728, 0.320), (-0.750, 0.365), (-0.780, 0.410),
               (-0.820, 0.452), (-0.872, 0.490), (-0.94, 0.522), (-1.03, 0.548), (-1.15, 0.565), (-1.45, 0.580)]
    parts, count = [], 54
    for rings, color in ((neck, SKIN), (sweater, SWEATER)):
        rows, colors = [], []
        for number, (y, radius) in enumerate(rings):
            wide = 1 + 0.38 * smooth(0.25, 0.5, radius)
            row = []
            for side in range(count):
                at = 2 * math.pi * side / count
                rib = 0.004 * math.cos(18 * at) if color is SWEATER and number < 7 else 0
                row.append(((radius + rib) * wide * math.sin(at), y, NECK[2] + (radius + rib) * 0.94 * math.cos(at)))
            dark = 0.50 * smooth(-0.62, -0.42, y) if color is SKIN else 0.45 * smooth(-0.67, -0.70, y) * smooth(
                -0.80, -0.70, y)
            rows.append(row)
            colors.append([shade(color, 1 - dark)] * count)
        parts.append(Part(rows, colors))
    return parts, lambda point: smooth(-0.72, -0.50, point[1])


# ---- the targets, as what the shapes above are at a weight of 1

def resize(point, size):
    """The whole head thinner below 0 and rounder above, most of all at the cheeks. All that is on it goes along."""
    x, y, z = point
    roundness = 0.075 + 0.105 * math.exp(-((y + 0.22) / 0.30) ** 2)
    return (x * (1 + size * roundness), y * (1 + 0.030 * size),
            z * (1 + 0.65 * size * roundness * smooth(-0.6, 0.4, z)))


def weld(points):
    """The number of the first point at each one's place, so that what meets there is shaded as one."""
    first = {}
    return [first.setdefault(tuple(round(part, 6) for part in point), i) for i, point in enumerate(points)]


def get_normals(points, triangles, welded):
    sums = [(0.0, 0.0, 0.0)] * len(points)
    for triangle in triangles:
        a, b, c = (points[i] for i in triangle)
        ux, uy, uz = (q - p for p, q in zip(a, b))
        vx, vy, vz = (q - p for p, q in zip(a, c))
        normal = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
        for i in triangle:
            sums[welded[i]] = add(sums[welded[i]], normal)
    return [make_unit(sums[i]) for i in welded]


class Shape:
    """What make_parts gives with no weights, and what a weight of 1 changes in it for each of targets."""

    def __init__(self, make_parts, targets=()):
        parts = make_parts({})
        self.colors = [color for part in parts for color in part.colors]
        self.triangles = []
        first = 0
        for part in parts:
            self.triangles += [tuple(first + i for i in triangle) for triangle in part.triangles]
            first += len(part.points)
        self.points = [point for part in parts for point in part.points]
        welded = weld(self.points)
        self.normals = get_normals(self.points, self.triangles, welded)
        self.changes = {}
        for target in targets:
            if target == "Size":
                points = [resize(point, 1) for point in self.points]
            else:
                points = [point for part in make_parts({target: 1}) for point in part.points]
            normals = get_normals(points, self.triangles, welded)
            self.changes[target] = [[add(b, a, -1) for a, b in zip(one, other)]
                                    for one, other in ((self.points, points), (self.normals, normals))]


# ---- a .glb: its JSON and, after it, the one buffer all its accessors lie in

COMPONENTS = {"f": 5126, "b": 5120, "B": 5121, "h": 5122, "H": 5123}   # glTF's number for each letter of struct's


class Model:
    def __init__(self, name):
        self.name = name
        self.data = b""
        self.json = {"asset": {"version": "2.0", "generator": "cog's examples/faces/art.py"},
                     "extensionsUsed": ["KHR_mesh_quantization"], "extensionsRequired": ["KHR_mesh_quantization"],
                     "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [], "meshes": [],
                     "materials": [{"name": name, "pbrMetallicRoughness": {"metallicFactor": 0,
                                                                           "roughnessFactor": roughness}}
                                   for name, roughness in (("Skin", 0.55), ("Eye", 0.12), ("Cloth", 0.95))],
                     "animations": [], "accessors": [], "bufferViews": []}

    def add_view(self, letter, rows, **more):
        packed = b"".join(struct.pack(f"<{len(row)}{letter}", *row) for row in rows)
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(packed),
                                         **more})
        self.data += packed + bytes(-len(packed) % 4)
        return len(self.json["bufferViews"]) - 1

    def add_accessor(self, **accessor):
        self.json["accessors"].append(accessor)
        return len(self.json["accessors"]) - 1

    def add_values(self, letter, kind, rows, **more):
        """An accessor of rows of numbers, in a view of its own."""
        return self.add_accessor(bufferView=self.add_view(letter, rows), componentType=COMPONENTS[letter],
                                 count=len(rows), type=kind, **more)

    def add_changes(self, rows, is_position):
        """An accessor of rows, in 16 bits a number or 8, of which only those that can be seen are in the file."""
        least, most, letter = (0.0005, 32767, "h") if is_position else (0.01, 127, "b")
        rows = [[round(most * min(1, max(-1, part))) for part in row] if max(map(abs, row)) > least else (0, 0, 0)
                for row in rows]
        moved = [i for i, row in enumerate(rows) if any(row)]
        more = {"min": [min(axis) for axis in zip(*rows)], "max": [max(axis) for axis in zip(*rows)]} if is_position \
            else {}
        if moved:
            more["sparse"] = {"count": len(moved),
                              "indices": {"bufferView": self.add_view("H", [(i,) for i in moved]),
                                          "componentType": COMPONENTS["H"]},
                              "values": {"bufferView": self.add_view(letter, [rows[i] for i in moved])}}
        return self.add_accessor(componentType=COMPONENTS[letter], normalized=True, count=len(rows), type="VEC3",
                                 **more)

    def add_primitive(self, shape, material, get_neck_share=None):
        points = [struct.unpack("<3f", struct.pack("<3f", *point)) for point in shape.points]
        attributes = {
            "POSITION": self.add_values("f", "VEC3", points, min=[min(axis) for axis in zip(*points)],
                                        max=[max(axis) for axis in zip(*points)]),
            "NORMAL": self.add_accessor(   # 3 bytes and one that nothing reads
                bufferView=self.add_view("b", [[round(127 * part) for part in normal] + [0]
                                               for normal in shape.normals],
                                         byteStride=4),
                componentType=COMPONENTS["b"], normalized=True, count=len(points), type="VEC3"),
            "COLOR_0": self.add_values("B", "VEC4", [
                [round(255 * min(1, max(0, part))) for part in color] + [255] for color in shape.colors],
                                       normalized=True)}
        if get_neck_share:
            shares = [round(255 * get_neck_share(point)) for point in shape.points]
            attributes["JOINTS_0"] = self.add_values("B", "VEC4", [(0, 1, 0, 0)] * len(shares))
            attributes["WEIGHTS_0"] = self.add_values("B", "VEC4", [
                (255 - share, share, 0, 0) for share in shares], normalized=True)
        primitive = {"attributes": attributes, "material": material,
                     "indices": self.add_values("H", "SCALAR",
                                                [(i,) for triangle in shape.triangles for i in triangle])}
        if shape.changes:
            primitive["targets"] = [{"POSITION": self.add_changes(points, True),
                                     "NORMAL": self.add_changes(normals, False)}
                                    for points, normals in shape.changes.values()]
        return primitive

    def add_mesh(self, name, primitives, targets=()):
        mesh = {"name": name, "primitives": primitives}
        if targets:
            mesh["extras"] = {"targetNames": list(targets)}
        self.json["meshes"].append(mesh)
        return len(self.json["meshes"]) - 1

    def add_node(self, name, parent=None, **more):
        nodes = self.json["nodes"]
        nodes.append({"name": name, **more})
        if parent is not None:
            nodes[parent].setdefault("children", []).append(len(nodes) - 1)
        return len(nodes) - 1

    def add_motion(self, name, length, tracks):
        """Each of tracks is a node, what of it moves, its accessor's type and what gives its numbers at a time."""
        count = round(length * RATE)
        times = [length * key / count for key in range(count + 1)]
        at = self.add_values("f", "SCALAR", [(time,) for time in times], min=[0], max=[times[-1]])
        samplers, channels = [], []
        for node, path, kind, get_values in tracks:
            rows = [get_values(time) for time in times]
            if path == "weights":
                rows = [(part,) for row in rows for part in row]
            samplers.append({"input": at, "output": self.add_values("f", kind, rows)})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": node, "path": path}})
        self.json["animations"].append({"name": name, "samplers": samplers, "channels": channels})

    def write(self):
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(self.json, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        file = (struct.pack("<II", len(text), 0x4E4F534A) + text
                + struct.pack("<II", len(self.data), 0x004E4942) + self.data)
        (DATA / self.name).write_bytes(struct.pack("<III", 0x46546C67, 2, 12 + len(file)) + file)
        print(f"{self.name}: {12 + len(file)} bytes")


# ---- how it moves

# What the mouth does through each sound, and the brows over them: a time and the weights then, all others 0.
AH, EH, EE = {"JawOpen": 0.62}, {"JawOpen": 0.36, "LipsWide": 0.45}, {"JawOpen": 0.14, "LipsWide": 0.95, "LipUp": 0.35}
OH, OO, SHUT = {"JawOpen": 0.42, "LipsRound": 0.65}, {"JawOpen": 0.16, "LipsRound": 1.0}, {}
FF, UH, PP = {"JawOpen": 0.08, "LipUp": 0.55}, {"JawOpen": 0.25, "LipsRound": 0.15}, {"CheeksPuffed": 0.8}
SPEECH = [(0.00, SHUT), (0.35, SHUT), (0.47, EH), (0.60, UH), (0.72, OH), (0.92, OO), (1.10, SHUT), (1.32, PP),
          (1.44, UH), (1.55, EE), (1.68, FF), (1.82, AH), (1.98, EH), (2.12, SHUT), (2.24, AH), (2.42, EE),
          (2.62, SHUT), (2.95, PP), (3.07, OO), (3.22, AH), (3.38, UH), (3.50, SHUT), (3.60, EH), (3.74, EE),
          (3.88, UH), (4.02, OH), (4.20, FF), (4.34, AH), (4.60, EH), (4.85, SHUT), (5.60, SHUT)]
BROWS = [(0.00, {}), (0.30, {}), (0.60, {"BrowsUp": 0.7}), (1.10, {"BrowsUp": 0.1}), (1.70, {"BrowsUp": 0.1}),
         (1.95, {"BrowsDown": 0.6}), (2.60, {"BrowsDown": 0.5}), (3.00, {"BrowsUp": 0.9}), (3.60, {"BrowsUp": 0.3}),
         (4.30, {"BrowsUp": 0.8, "Smile": 0.1}), (4.90, {"Smile": 0.55}), (5.25, {"Smile": 0.35}), (5.60, {})]
TALK_LENGTH = SPEECH[-1][0]

NOD_LENGTH = 6.0
BLINKS = [1.2, 3.7, 4.1]   # when each begins


def get_weights_of(keys, time):
    """All targets' weights at time, going smoothly from key to key."""
    for (start, one), (end, other) in zip(keys, keys[1:]):
        if time <= end:
            share = smooth(start, end, time)
            return [one.get(target, 0) + (other.get(target, 0) - one.get(target, 0)) * share for target in TARGETS]
    return [0] * len(TARGETS)


def get_talk(time):
    return [min(1, a + b) for a, b in zip(get_weights_of(SPEECH, time), get_weights_of(BROWS, time))]


def get_blink(time):
    """Shut fast and opened more slowly."""
    blink = max(smooth(0, 0.08, time - start) * (1 - smooth(0.10, 0.27, time - start)) for start in BLINKS)
    return [blink if target == "Blink" else 0 for target in TARGETS]


def get_nod(time):
    """The neck's turn, as a quaternion: a nod twice a cycle, a slow look to each side, and a tilt."""
    at = 2 * math.pi * time / NOD_LENGTH
    x, y, z = 0.05 * math.sin(2 * at) + 0.018 * math.sin(3 * at), 0.13 * math.sin(at), 0.035 * math.sin(at + 1)
    half = math.sqrt(x * x + y * y + z * z) / 2
    share = math.sin(half) / half / 2 if half > 1e-9 else 0.5
    return (x * share, y * share, z * share, math.cos(half))


# ---- the model

def write_face():
    model = Model("face.glb")
    skin, eye, cloth = 0, 1, 2
    root = model.add_node("Face")
    chest = model.add_node("chest", root, translation=CHEST)
    neck = model.add_node("neck", chest, translation=add(NECK, CHEST, -1))
    model.json["skins"] = [{"joints": [chest, neck], "inverseBindMatrices": model.add_values(
        "f", "MAT4", [(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *(-part for part in place), 1)
                             for place in (CHEST, NECK)])}]

    head = Shape(lambda weights: [make_skin(weights), make_ear(1), make_ear(-1), make_hair(weights)]
                 + [make_lid(side, weights, is_upper) for side in (1, -1) for is_upper in (True, False)], TARGETS)
    eyes = Shape(lambda weights: [make(side, weights) for side in (1, -1) for make in (make_eyeball, make_glint)],
                 TARGETS)
    face = model.add_node("Head", root, skin=0, mesh=model.add_mesh("Head", [
        model.add_primitive(head, skin, lambda point: 1), model.add_primitive(eyes, eye, lambda point: 1)], TARGETS))

    shoulders, get_neck_share = make_shoulders()
    model.add_node("Shoulders", root, skin=0, mesh=model.add_mesh("Shoulders", [
        model.add_primitive(Shape(lambda weights: shoulders[:1]), skin, get_neck_share),
        model.add_primitive(Shape(lambda weights: shoulders[1:]), cloth, get_neck_share)]))

    # What the head wears hangs from its joint, each a mesh with those targets alone that move it.
    for name, make_parts, material, targets in (
            ("Teeth", make_teeth, eye, ["JawOpen", "Size"]),
            ("Brows", lambda weights: [make_brow(1, weights), make_brow(-1, weights)], cloth,
             ["BrowsUp", "BrowsDown", "Size"]),
            ("Hat", lambda weights: make_hat(), cloth, ["Size"])):
        model.add_node(name, neck, translation=[-part for part in NECK], mesh=model.add_mesh(
            name, [model.add_primitive(Shape(make_parts, targets), material)], targets))

    model.add_motion("Nod", NOD_LENGTH, [(neck, "rotation", "VEC4", get_nod), (face, "weights", "SCALAR", get_blink)])
    # The head's alone: what else has these targets follows it, by their names.
    model.add_motion("Talk", TALK_LENGTH, [(face, "weights", "SCALAR", get_talk)])
    model.write()
    print(f"{len(head.points) + len(eyes.points)} vertices in the head, {len(TARGETS)} targets")


write_face()
