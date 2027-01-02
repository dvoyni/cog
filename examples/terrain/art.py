# The terrain example's files, all worked out here from nothing but the numbers below, and under cog's licence:
#
# - landscape/: the island whole, as an author's tool would export it: its heights, a 16-bit PNG, how much there is of
#   each ground, two PNGs of a channel for each, its colours from above in summer, for far away, and
#   island.landscape.json, by which cogtool cuts it into four terrains.
# - data/looks/: the grounds, a colour, a normal map and a map of heights for each, and a material for each season.
# - data/pine.glb, data/stone.glb and data/cave.glb.
#
#   python3 art.py
#
# writes them, the same bytes every run, in some 10 seconds. Lengths are metres; +Y is up, and the island's middle is
# at x = 0, z = 0.

import json
import math
import struct
import zlib
from pathlib import Path

HERE = Path(__file__).parent


# ---- PNG files

def write_png(path, side, channels, rows, depth=8, palette=None):
    """A square image of rows of numbers, each row filtered by whichever of PNG's ways leaves the least."""
    size = channels * depth // 8
    kind = {1: 0, 3: 2, 4: 6}[channels] if palette is None else 3

    def make_chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    def predict(left, up, corner):
        guess = left + up - corner
        return min((abs(guess - left), 0, left), (abs(guess - up), 1, up), (abs(guess - corner), 2, corner))[2]

    before, data = bytes(side * size), b""
    for row in rows:
        line = struct.pack(f">{side * channels}H", *row) if depth == 16 else bytes(row)
        left, corner = bytes(size) + line[:-size], bytes(size) + before[:-size]
        ways = [line,
                bytes((a - b) & 255 for a, b in zip(line, left)),
                bytes((a - b) & 255 for a, b in zip(line, before)),
                bytes((a - (b + c) // 2) & 255 for a, b, c in zip(line, left, before)),
                bytes((a - predict(b, c, d)) & 255 for a, b, c, d in zip(line, left, before, corner))]
        # A palette's numbers are names, not amounts, so a difference of two says nothing.
        way = 0 if palette else min(range(5), key=lambda at: sum(min(byte, 256 - byte) for byte in ways[at]))
        data += bytes([way]) + ways[way]
        before = line
    chunks = [make_chunk(b"IHDR", struct.pack(">2I5B", side, side, depth, kind, 0, 0, 0))]
    if palette:
        chunks.append(make_chunk(b"PLTE", b"".join(bytes(color) for color in palette)))
    chunks += [make_chunk(b"IDAT", zlib.compress(data, 9)), make_chunk(b"IEND", b"")]
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + b"".join(chunks))


# ---- noise

def get_random(x, y, seed):
    """0 to 1, the same for the same three whole numbers."""
    mixed = (x * 374761393 + y * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    mixed = ((mixed ^ (mixed >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((mixed ^ (mixed >> 16)) & 0xFFFF) / 0xFFFF


def ease(share):
    """From 0 to 1, slow at both, and no further."""
    share = min(1, max(0, share))
    return share * share * (3 - 2 * share)


def get_noise(x, y, seed, repeat=1 << 20):
    """0 to 1, smooth, with a new value at each whole number, the same again every repeat of them."""
    column, row = math.floor(x), math.floor(y)
    across, down = ease(x - column), ease(y - row)
    corners = [get_random((column + i) % repeat, (row + j) % repeat, seed) for j in (0, 1) for i in (0, 1)]
    top = corners[0] + (corners[1] - corners[0]) * across
    return top + (corners[2] + (corners[3] - corners[2]) * across - top) * down


def get_layers(x, y, seed, count, repeat=1 << 20):
    """0 to 1: noise, and finer noise on it, count times."""
    total = whole = 0
    for layer in range(count):
        total += get_noise(x * 2 ** layer, y * 2 ** layer, seed + layer, repeat * 2 ** layer) / 2 ** layer
        whole += 1 / 2 ** layer
    return total / whole


# ---- the island: how high it is, and what lies on it

SIZE, SIDE, STEP = 512, 257, 2.0   # metres a side, heights a side and the metres between two
LOWEST, HIGHEST = -40.0, 100.0     # room below for what is dug
SEABED = -14.0

# The hole: its corner of least x and z and its size, on whole grid steps and within one terrain, since a hole is best
# kept off an edge. Flat ground of one height lies around it, so that the cave's walls meet its rim.
HOLE, HOLE_WIDTH, HOLE_DEPTH, CAVE_GROUND = (56, 40), 8, 16, 11.0
CAVE_MIDDLE, CAVE_FLAT = (60, 58), 27   # and the radius of the flat ground

PEAK = (-78, -92)

# The path from the south shore to the cave and to the foot of the mountain, through all four terrains, and where fires
# burned, one in each: a terrain is given only the grounds it has some of, and paints no other in play.
PATHS = [[(20, 196), (28, 150), (12, 112), (30, 78), (58, 34), (34, 12), (8, -22), (-16, -46)],
         [(8, -22), (52, -38), (96, -64), (120, -96)],
         [(12, 112), (-34, 92), (-72, 52), (-104, 20), (-112, -14)]]
FIRES = [(-34, -30), (72, -30), (-52, 66), (30, 100)]


def get_height(x, z):
    bend_x = 34 * (get_layers(x / 70, z / 70, 11, 3) - 0.5)
    bend_z = 34 * (get_layers(x / 70, z / 70, 21, 3) - 0.5)
    out = math.hypot((x + bend_x) * 0.96, z + bend_z)
    # Rolling land that goes down to a beach and on below the sea, flat at the land's edges.
    land = 7 + 9 * get_layers(x / 60, z / 60, 31, 4)
    height = SEABED + (land - SEABED) * ease((248 - out) / 96)
    # The mountain: a slope, a cliff of some 60 degrees, and a rough top.
    away = math.hypot(x + 1.6 * bend_x - PEAK[0], (z + 1.6 * bend_z - PEAK[1]) * 1.15)
    rough = get_layers(x / 22, z / 22, 41, 4) - 0.5
    height += 13 * ease((112 - away) / 80) + 6 * rough * ease((90 - away) / 40)
    height += 33 * min(1, max(0, (58 - away) / 19)) + 14 * ease((40 - away) / 40)
    flat = ease((math.hypot(x - CAVE_MIDDLE[0], z - CAVE_MIDDLE[1]) - CAVE_FLAT) / 22)
    return CAVE_GROUND + (height - CAVE_GROUND) * flat


def is_in_hole(x, z):
    """Whether a height is the hole's mark, which takes out every square around it: so not on the hole's own rim."""
    return 0 < x - HOLE[0] < HOLE_WIDTH and 0 < z - HOLE[1] < HOLE_DEPTH


def get_distance(x, z, path):
    """To the nearest place of a path."""
    nearest = math.inf
    for (from_x, from_z), (to_x, to_z) in zip(path, path[1:]):
        along_x, along_z = to_x - from_x, to_z - from_z
        share = ((x - from_x) * along_x + (z - from_z) * along_z) / (along_x ** 2 + along_z ** 2)
        share = min(1, max(0, share))
        nearest = min(nearest, math.hypot(x - from_x - share * along_x, z - from_z - share * along_z))
    return nearest


GRASS, ROCK, SAND, GRAVEL, PATH, BURNT = range(6)   # as main.c has them


def get_weights(x, z, height, slope):
    """How much there is of each ground at a place, 0 to 1, by how high and how steep it is."""
    weights = [1.0, 0, 0, 0, 0, 0]

    def cover(ground, share):
        for other in range(6):
            weights[other] *= 1 - share
        weights[ground] += share

    uneven = get_layers(x / 14, z / 14, 51, 3) - 0.5
    cover(GRAVEL, ease((slope + 0.5 * uneven - 0.38) / 0.22))
    cover(GRAVEL, 0.8 * ease((height + 30 * uneven - 46) / 10))
    cover(ROCK, ease((slope + 0.3 * uneven - 0.75) / 0.25))
    cover(SAND, ease((3.6 + 4 * uneven - height) / 1.6))
    trodden = min(get_distance(x, z, path) for path in PATHS)
    cover(PATH, 0.95 * ease((3.6 + 1.5 * uneven - trodden) / 2) * ease((height - 0.5) / 1.5))
    cover(BURNT, 0.9 * max(ease((5 - math.hypot(x - fire[0], z - fire[1])) / 3) for fire in FIRES))
    return weights


def write_landscape(shades):
    folder = HERE / "landscape"
    places = [at * STEP - SIZE / 2 for at in range(SIDE)]
    heights = [[get_height(x, z) for x in places] for z in places]
    rows = [[65535 if is_in_hole(x, z) else round((height - LOWEST) / (HIGHEST - LOWEST) * 65535)
             for x, height in zip(places, row)] for z, row in zip(places, heights)]
    write_png(folder / "heights.png", SIDE, 1, rows, depth=16)

    first, second, colors, get_color = [], [], [], make_blender(shades)
    for j, z in enumerate(places):
        first.append([])
        second.append([])
        colors.append([])
        for i, x in enumerate(places):
            east, west = heights[j][min(i + 1, SIDE - 1)], heights[j][max(i - 1, 0)]
            south, north = heights[min(j + 1, SIDE - 1)][i], heights[max(j - 1, 0)][i]
            slope = math.hypot(east - west, south - north) / (2 * STEP)
            # In steps of a fifteenth, which a PNG packs well.
            weights = [17 * round(15 * weight) for weight in get_weights(x, z, heights[j][i], slope)]
            first[-1] += weights[:4]
            second[-1] += weights[4:] + [0]
            colors[-1] += get_color(tuple(weights))
    write_png(folder / "grounds_0.png", SIDE, 4, first)
    write_png(folder / "grounds_1.png", SIDE, 3, second)
    write_png(folder / "colors.png", SIDE, 3, colors)

    (folder / "island.landscape.json").write_text(json.dumps({
        "squares": 128, "folder": "island", "grid_step": STEP, "lowest": LOWEST, "highest": HIGHEST,
        "heights": "heights.png", "holes": True, "splat_maps": ["grounds_0.png", "grounds_1.png"],
        "grounds": [GRASS, ROCK, SAND, GRAVEL, PATH, BURNT, None, None],
        "material": "looks/summer.material.json", "color_picture": "colors.png"}, indent=2) + "\n")


# ---- the grounds: each a pattern that repeats, of heights from 0 to 1, and a colour for the lowest and the highest

GROUND_SIDE = 128


def get_stones(x, y, seed, count):
    """Rounded stones, count a side: 1 at a stone's middle and 0 between two."""
    column, row = math.floor(x * count), math.floor(y * count)
    nearest = [9.0, 9.0]
    for j in range(row - 1, row + 2):
        for i in range(column - 1, column + 2):
            at_x = i + 0.15 + 0.7 * get_random(i % count, j % count, seed)
            at_y = j + 0.15 + 0.7 * get_random(i % count, j % count, seed + 1)
            nearest = sorted(nearest + [math.hypot(x * count - at_x, y * count - at_y)])[:2]
    return ease((nearest[1] - nearest[0]) * 1.6)


def get_grass(x, y):
    return 0.35 * get_layers(x * 8, y * 8, 61, 2, 8) + 0.65 * get_layers(x * 40, y * 16, 63, 2, 8)


def get_rock(x, y):
    cracks = get_stones(x + 0.05 * get_noise(x * 8, y * 8, 71, 8), y, 72, 4)
    return 0.45 * cracks + 0.55 * get_layers(x * 6, y * 12, 74, 4, 6)


def get_sand(x, y):
    ripples = 0.5 + 0.5 * math.sin(2 * math.pi * (y * 9 + 1.2 * get_noise(x * 4, y * 4, 81, 4)))
    return 0.6 * ripples + 0.4 * get_layers(x * 32, y * 32, 82, 2, 32)


def get_gravel(x, y):
    return 0.8 * get_stones(x, y, 91, 11) + 0.2 * get_layers(x * 16, y * 16, 93, 3, 16)


def get_path(x, y):
    return 0.55 * get_layers(x * 7, y * 7, 101, 4, 7) + 0.45 * max(0, get_stones(x, y, 105, 7) - 0.55) / 0.45


def get_burnt(x, y):
    return get_layers(x * 10, y * 10, 111, 4, 10)


def get_snow(x, y):
    return get_layers(x * 5, y * 5, 121, 3, 5)


def get_trodden(x, y):
    return get_layers(x * 12, y * 12, 131, 3, 12)


GROUNDS = {   # its pattern, how deep it is for the light, and its two colours
    "grass": (get_grass, 2.2, (46, 66, 24), (118, 142, 62)),
    "rock": (get_rock, 4.0, (62, 60, 60), (150, 146, 138)),
    "sand": (get_sand, 1.0, (172, 146, 100), (222, 200, 150)),
    "gravel": (get_gravel, 3.0, (74, 68, 60), (150, 142, 128)),
    "path": (get_path, 2.0, (92, 66, 42), (164, 128, 88)),
    "burnt": (get_burnt, 3.0, (18, 15, 14), (74, 62, 54)),
    "snow": (get_snow, 1.2, (206, 218, 234), (246, 250, 255)),
    "trodden": (get_trodden, 2.4, (150, 156, 168), (214, 220, 230)),
}
SEASONS = {"summer": ["grass", "rock", "sand", "gravel", "path", "burnt"],
           "winter": ["snow", "rock", "sand", "gravel", "trodden", "burnt"]}
REPEAT_EVERY = [5, 11, 4, 4, 5, 4]   # metres


def get_palette(name):
    """Its colour at each of the 16 heights that its maps tell apart, which a PNG packs well."""
    _, _, low, high = GROUNDS[name]
    return [[round(a + (b - a) * shade / 15) for a, b in zip(low, high)] for shade in range(16)]


def make_blender(shades):
    """What gives the colour that summer's grounds have together at a place, from how much there is of each: the mean
    over many of their points, where the higher ground takes nearly all of it, as cog's shader draws them near by."""
    def decode(byte):
        return ((byte / 255 + 0.055) / 1.055) ** 2.4 if byte > 10 else byte / 255 / 12.92

    def encode(part):
        return round(255 * (1.055 * part ** (1 / 2.4) - 0.055 if part > 0.0031308 else 12.92 * part))

    points = []   # of each ground: a height and a colour, each a mean of two, since HIDE_REPEATS reads it twice
    for ground, name in enumerate(SEASONS["summer"]):
        flat = [shade for row in shades[name] for shade in row]
        colors = [[decode(part) for part in color] for color in get_palette(name)]
        points.append([])
        for at in range(64):
            one, other = (flat[int(get_random(at, ground, seed) * (len(flat) - 1))] for seed in (161, 162))
            points[-1].append(((one + other) / 30, [(a + b) / 2 for a, b in zip(colors[one], colors[other])]))
    known = {}

    def get_color(weights):
        if weights not in known:
            total = [0, 0, 0]
            for at in range(64):
                there = [(weight * 2 ** (12 * points[ground][at][0]), points[ground][at][1])
                         for ground, weight in enumerate(weights) if weight]
                whole = 64 * sum(weight for weight, _ in there)
                for weight, color in there:
                    total = [part + weight / whole * own for part, own in zip(total, color)]
            known[weights] = [encode(part) for part in total]
        return known[weights]
    return get_color


def write_grounds():
    """Returns each ground's heights, 0 to 15."""
    folder, side, all_shades = HERE / "data" / "looks", GROUND_SIDE, {}
    for name, (get_pattern, depth, _, _) in GROUNDS.items():
        heights = [[get_pattern(x / side, y / side) for x in range(side)] for y in range(side)]
        least, most = min(map(min, heights)), max(map(max, heights))
        heights = [[(height - least) / (most - least) for height in row] for row in heights]
        shades = all_shades[name] = [[round(15 * height) for height in row] for row in heights]
        palette = get_palette(name)
        write_png(folder / f"{name}.png", side, 1, shades, palette=palette)
        write_png(folder / f"{name}_height.png", side, 1, [[17 * shade for shade in row] for row in shades])
        normals = []
        for y in range(side):
            normals.append([])
            for x in range(side):
                # As glTF has them: x to the picture's right, y up it.
                right = depth * (heights[y][x - 1] - heights[y][(x + 1) % side])
                up = depth * (heights[(y + 1) % side][x] - heights[y - 1][x])
                length = math.sqrt(right * right + up * up + 1)
                normals[-1] += [128 + 8 * round(15 * part / length) for part in (right, up, 1)]
        write_png(folder / f"{name}_normal.png", side, 3, normals)
    for season, names in SEASONS.items():
        (folder / f"{season}.material.json").write_text(json.dumps({
            "shader": "cog:shaders/terrain", "features": ["HIDE_REPEATS"],
            "textures": {
                "base_color_texture": [f"looks/{name}.png" for name in names],
                "normal_texture": [f"looks/{name}_normal.png" for name in names],
                "height_texture": {"images": [f"looks/{name}_height.png" for name in names], "linear": True}},
            "vars": {"repeat_every": REPEAT_EVERY}}, indent=2) + "\n")
    return all_shades


# ---- models: triangles of one colour each, in a .glb, its JSON and after it the one buffer its accessors lie in

FLOAT, BYTE = 5126, 5121


def subtract(a, b):
    return [i - j for i, j in zip(a, b)]


def get_normal(a, b, c):
    """Of a triangle counter-clockwise from outside."""
    (ux, uy, uz), (vx, vy, vz) = subtract(b, a), subtract(c, a)
    normal = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
    length = math.hypot(*normal)
    return [part / length for part in normal]


class Model:
    """Each node a mesh of its own below the root, so that each has bounds of its own for scene_api->raycast."""

    def __init__(self, name):
        self.name = name
        self.data = b""
        self.json = {"asset": {"version": "2.0", "generator": "cog's examples/terrain/art.py"},
                     "scene": 0, "scenes": [{"nodes": [0]}],
                     "nodes": [{"name": name.split(".")[0].capitalize(), "children": []}], "meshes": [],
                     "materials": [{"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.9}}],
                     "accessors": [], "bufferViews": []}

    def add_values(self, letter, component, kind, rows, **more):
        packed = b"".join(struct.pack(f"<{len(row)}{letter}", *row) for row in rows)
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(packed)})
        self.data += packed
        self.json["accessors"].append({"bufferView": len(self.json["bufferViews"]) - 1, "componentType": component,
                                       "count": len(rows), "type": kind, **more})
        return len(self.json["accessors"]) - 1

    def add_node(self, name, **more):
        self.json["nodes"].append({"name": name, **more})
        self.json["nodes"][0]["children"].append(len(self.json["nodes"]) - 1)

    def add_mesh(self, name, triangles, **more):
        """triangles: each a colour in linear RGB and three corners, counter-clockwise from outside."""
        positions, normals, colors = [], [], []
        for color, *corners in triangles:
            positions += [struct.unpack("<3f", struct.pack("<3f", *corner)) for corner in corners]
            normals += [get_normal(*corners)] * 3
            colors += [[round(255 * part) for part in color] + [255]] * 3
        self.json["meshes"].append({"name": name, "primitives": [{"material": 0, "attributes": {
            "POSITION": self.add_values("f", FLOAT, "VEC3", positions, min=[min(axis) for axis in zip(*positions)],
                                        max=[max(axis) for axis in zip(*positions)]),
            "NORMAL": self.add_values("f", FLOAT, "VEC3", normals),
            "COLOR_0": self.add_values("B", BYTE, "VEC4", colors, normalized=True)}}]})
        self.add_node(name, mesh=len(self.json["meshes"]) - 1, **more)

    def write(self):
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(self.json, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        file = (struct.pack("<II", len(text), 0x4E4F534A) + text
                + struct.pack("<II", len(self.data), 0x004E4942) + self.data)
        (HERE / "data" / self.name).write_bytes(struct.pack("<III", 0x46546C67, 2, 12 + len(file)) + file)


def shade(color, at, seed):
    """color, a little lighter or darker by a triangle's number."""
    return [part * (0.8 + 0.2 * get_random(at, 0, seed)) for part in color]


def make_cone(color, sides, bottom, top, low_radius, high_radius):
    """A cone's side, or with a high_radius a trunk's, and the disc below it."""
    def get_corner(at, height, radius):
        angle = 2 * math.pi * at / sides
        return radius * math.sin(angle), height, radius * math.cos(angle)
    triangles = []
    for at in range(sides):
        a, b = get_corner(at, bottom, low_radius), get_corner(at + 1, bottom, low_radius)
        c, d = get_corner(at + 1, top, high_radius), get_corner(at, top, high_radius)
        triangles += [(shade(color, at, 141), a, b, c), (shade(color, at, 142), (0, bottom, 0), b, a)]
        if high_radius:
            triangles.append((shade(color, at, 141), a, c, d))
    return triangles


def write_pine():
    # Its crown is white: main.c gives each tree's its colour, by the season.
    model = Model("pine.glb")
    model.add_mesh("Trunk", make_cone((0.14, 0.07, 0.03), 6, 0, 2.2, 0.28, 0.2))
    model.add_mesh("Crown", [triangle for bottom, top, radius in ((1.8, 4.6, 1.9), (3.4, 6.2, 1.5), (5.0, 7.8, 1.0))
                             for triangle in make_cone((1, 1, 1), 8, bottom, top, radius, 0)])
    model.write()


def write_stone():
    """A ball of 80 triangles, pushed in and out at each corner."""
    golden = (1 + math.sqrt(5)) / 2
    corners = [(a, b, 0) for a in (-1, 1) for b in (-golden, golden)]
    corners = corners + [(0, a, b) for a, b, _ in corners] + [(b, 0, a) for a, b, _ in corners]
    faces = [(a, b, c) for a in corners for b in corners for c in corners
             if a < b < c and all(abs(math.dist(*edge) - 2) < 1e-6 for edge in ((a, b), (b, c), (c, a)))]

    def push(corner):
        length = math.hypot(*corner)
        at = [round(1000 * part / length) for part in corner]
        out = 0.42 * (0.75 + 0.5 * get_random(at[0] + 7 * at[1], at[2], 151)) / length
        return corner[0] * out * 1.3, corner[1] * out * 0.8 + 0.12, corner[2] * out

    triangles = []
    for a, b, c in faces:
        if sum(i * j for i, j in zip(get_normal(a, b, c), a)) < 0:
            b, c = c, b
        ab, bc, ca = ([(i + j) / 2 for i, j in zip(*edge)] for edge in ((a, b), (b, c), (c, a)))
        for face in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)):
            triangles.append((shade((0.27, 0.26, 0.25), len(triangles), 152), *map(push, face)))
    model = Model("stone.glb")
    model.add_mesh("Stone", triangles)
    model.write()


# ---- the cave: a stair down through the hole, and a room under the hill. Its place is the hole's corner, on the ground.

STAIRS, STAIR_DEPTH = 16, 0.5   # each a metre long
FLOOR = -STAIRS * STAIR_DEPTH
CEILING = -3.0
ROOM = (-6, 14, HOLE_DEPTH, HOLE_DEPTH + 20)   # its least and most x, then z
STONE, STAIR, CRYSTAL = (0.24, 0.21, 0.19), (0.34, 0.31, 0.28), (0.95, 0.60, 0.25)

# main.c's layers. No light casts a shadow, so the sun is kept out of the room by its layer. What is walked on has one
# more, which main.c casts rays at: a ray meets a mesh's box, and the walls' boxes hold the whole stair and the room.
LAND_LAYER, CAVE_LAYER, FLOOR_LAYER = 1, 4, 16


def make_layers(layers):
    return {"cog_visibility": {"visible": True, "layers": layers}}


def make_wall(corner, along, up, normal):
    """An uneven wall of squares of some 2.5 metres, along and up from corner, seen from where normal points. Its edges
    stay straight, so that it meets the next."""
    columns, rows = (max(1, round(math.hypot(*way) / 2.5)) for way in (along, up))
    points = {}
    for j in range(rows + 1):
        for i in range(columns + 1):
            is_within = 0 < i < columns and 0 < j < rows
            out = 0.9 * get_random(i + round(sum(corner)), j, 161) - 0.2 if is_within else 0
            points[i, j] = [corner[axis] + along[axis] * i / columns + up[axis] * j / rows + normal[axis] * out
                            for axis in range(3)]
    triangles = []
    for j in range(rows):
        for i in range(columns):
            a, b, c, d = points[i, j], points[i + 1, j], points[i + 1, j + 1], points[i, j + 1]
            for face in ((a, b, c), (a, c, d)):
                if sum(p * q for p, q in zip(get_normal(*face), normal)) < 0:
                    face = face[::-1]
                triangles.append((shade(STONE, len(triangles) + round(sum(corner)), 162), *face))
    return triangles


def make_box(color, least, most):
    corners = [[(least, most)[at >> axis & 1][axis] for axis in range(3)] for at in range(8)]
    triangles = []
    for a, b, c, d in ((0, 4, 6, 2), (1, 3, 7, 5), (0, 1, 5, 4), (2, 6, 7, 3), (0, 2, 3, 1), (4, 5, 7, 6)):
        triangles += [(color, corners[a], corners[b], corners[c]), (color, corners[a], corners[c], corners[d])]
    return triangles


def write_cave():
    model = Model("cave.glb")
    wide, deep = HOLE_WIDTH, HOLE_DEPTH
    # What the sky lights: the stairs, each of its own, and the walls beside and above them, from the hole's rim down.
    for at in range(STAIRS):
        top = -(at + 1) * STAIR_DEPTH
        model.add_mesh(f"Stair {at + 1}", make_box(shade(STAIR, at, 171), (0, top - 1, at), (wide, top, at + 1)),
                       extras=make_layers(LAND_LAYER | FLOOR_LAYER))
    model.add_mesh("Pit", make_wall((0, FLOOR, 0), (0, 0, deep), (0, -FLOOR, 0), (1, 0, 0))
                   + make_wall((wide, FLOOR, 0), (0, 0, deep), (0, -FLOOR, 0), (-1, 0, 0))
                   + make_wall((0, -STAIR_DEPTH, 0), (wide, 0, 0), (0, STAIR_DEPTH, 0), (0, 0, 1))
                   + make_wall((0, CEILING, deep), (wide, 0, 0), (0, -CEILING, 0), (0, 0, -1)))
    # What the lamp lights: the room.
    low_x, high_x, low_z, high_z = ROOM
    length, height = high_z - low_z, CEILING - FLOOR
    layers = make_layers(CAVE_LAYER)
    model.add_mesh("Floor", make_box(STAIR, (low_x, FLOOR - 1, low_z), (high_x, FLOOR, high_z)),
                   extras=make_layers(CAVE_LAYER | FLOOR_LAYER))
    model.add_mesh("Room", make_wall((low_x, FLOOR, low_z), (0, 0, length), (0, height, 0), (1, 0, 0))
                   + make_wall((high_x, FLOOR, low_z), (0, 0, length), (0, height, 0), (-1, 0, 0))
                   + make_wall((low_x, FLOOR, high_z), (high_x - low_x, 0, 0), (0, height, 0), (0, 0, -1))
                   + make_wall((low_x, FLOOR, low_z), (-low_x, 0, 0), (0, height, 0), (0, 0, 1))
                   + make_wall((wide, FLOOR, low_z), (high_x - wide, 0, 0), (0, height, 0), (0, 0, 1))
                   + make_wall((low_x, CEILING, low_z), (high_x - low_x, 0, 0), (0, 0, length), (0, -1, 0)), extras=layers)
    crystals = []
    for x, z, radius, high in ((0, 0, 0.5, 2.6), (0.8, 0.3, 0.35, 1.7), (-0.7, 0.4, 0.3, 1.3), (0.2, -0.8, 0.3, 1.5)):
        crystals += [(color, *([a + x + 4, b, c + z + 28] for a, b, c in corners))
                     for color, *corners in make_cone(CRYSTAL, 5, FLOOR, FLOOR + high, radius, 0)]
    model.add_mesh("Crystals", crystals, extras=layers)
    # glTF counts a lamp's light in candela, which the loader makes watts by 683.
    model.json["extensionsUsed"] = ["KHR_lights_punctual"]
    model.json["extensions"] = {"KHR_lights_punctual": {"lights": [
        {"type": "point", "color": [1, 0.72, 0.42], "intensity": 60 * 683, "range": 26}]}}
    model.add_node("Lamp", translation=(4, CEILING - 1, 26), extensions={"KHR_lights_punctual": {"light": 0}},
                   extras={"cog_light": {"layers": CAVE_LAYER}})
    model.write()


write_landscape(write_grounds())
write_pine()
write_stone()
write_cave()
for made in sorted(HERE.glob("landscape/*")) + sorted(HERE.glob("data/**/*.*")):
    print(f"{made.relative_to(HERE)}: {made.stat().st_size} bytes")
