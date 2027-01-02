# The lods example's models, all worked out here from nothing but the numbers below, and under cog's licence. Their
# objects are named as an artist names them in Blender, and written as its exporter writes them:
#
# - data/tree.glb: Tree_LOD0 to Tree_LOD3, each with its lod_pixels, the last a card with a picture of the tree, which
#   tree.glb.traits has turn to the camera.
# - data/crossed_tree.glb: the same tree, its last level two cards that cross and stand still.
# - data/rock.glb, data/statue.glb, data/colonnade.glb: one object each, which cog makes the simpler levels of.
# - data/walker.glb: a figure bent by one skin, cog's levels too, and the motion Walk.
# - data/grass.glb, data/meadow.glb: a tuft, too simple for levels, and the ground.
#
#   python3 art.py
#
# writes them, the same bytes every run, in a few seconds. Lengths are metres, angles radians and times seconds; +Y is
# up, and what has a front faces +Z.

import json
import math
import struct
import zlib
from pathlib import Path

DATA = Path(__file__).parent / "data"


# ---- vectors, turns as quaternions of x, y, z, w, and chance

def add(a, b):
    return [i + j for i, j in zip(a, b)]


def subtract(a, b):
    return [i - j for i, j in zip(a, b)]


def scale(a, by):
    return [i * by for i in a]


def dot(a, b):
    return sum(i * j for i, j in zip(a, b))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def normalize(a):
    return scale(a, 1 / (math.hypot(*a) or 1))


def mix(a, b, share):
    return [i + (j - i) * share for i, j in zip(a, b)]


def clamp(value, low=0, high=1):
    return min(high, max(low, value))


def pitch(angle):
    """About X: what hangs down swings back, and what points ahead goes down."""
    return math.sin(angle / 2), 0, 0, math.cos(angle / 2)


def yaw(angle):
    """About Y: to the figure's left."""
    return 0, math.sin(angle / 2), 0, math.cos(angle / 2)


def roll(angle):
    """About Z: what hangs down swings to the figure's left."""
    return 0, 0, math.sin(angle / 2), math.cos(angle / 2)


def join(first, second):
    """The turn first after the turn second."""
    ax, ay, az, aw = first
    bx, by, bz, bw = second
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def get_random(*numbers):
    """0 to 1, the same for the same whole numbers."""
    mixed = 2166136261
    for number in numbers:
        mixed = ((mixed ^ (number & 0xFFFFFFFF)) * 16777619) & 0xFFFFFFFF
        mixed ^= mixed >> 15
    mixed = (mixed * 2246822519) & 0xFFFFFFFF
    return (mixed ^ (mixed >> 13)) / 0xFFFFFFFF


def get_random_at(place, seed):
    return get_random(*(round(1000 * part) for part in place), seed)


# ---- shapes: vertices that triangles share, counter-clockwise from outside

class Shape:
    """Each vertex a place, a normal, a colour in linear RGB and where its picture lies, its UV."""

    def __init__(self):
        self.places, self.normals, self.colors, self.uvs, self.indices = [], [], [], [], []

    def add_vertex(self, place, normal, color=(1, 1, 1), uv=(0, 0)):
        self.places.append(place)
        self.normals.append(normal)
        self.colors.append(color)
        self.uvs.append(uv)
        return len(self.places) - 1

    def add_quad(self, a, b, c, d):
        self.indices += [a, b, c, a, c, d]

    def add_shape(self, other):
        first = len(self.places)
        self.places += other.places
        self.normals += other.normals
        self.colors += other.colors
        self.uvs += other.uvs
        self.indices += [first + index for index in other.indices]

    def round_normals(self):
        """Gives each vertex the mean of its triangles' normals, by their areas."""
        sums = [[0, 0, 0] for _ in self.places]
        for at in range(0, len(self.indices), 3):
            corners = self.indices[at:at + 3]
            a, b, c = (self.places[corner] for corner in corners)
            normal = cross(subtract(b, a), subtract(c, a))
            for corner in corners:
                sums[corner] = add(sums[corner], normal)
        self.normals = [normalize(total) for total in sums]


def make_ball(times):
    """A ball of radius 1: 20 triangles, each cut in 4 as often as times says. Its first corners are a simpler one's."""
    golden = (1 + math.sqrt(5)) / 2
    corners = [(a, b, 0) for a in (-1, 1) for b in (-golden, golden)]
    corners = [normalize(corner) for corner in
               corners + [(0, a, b) for a, b, _ in corners] + [(b, 0, a) for a, b, _ in corners]]
    edge = math.dist((-1, golden, 0), (1, golden, 0)) / math.hypot(1, golden)
    faces = [(a, b, c) for a in range(12) for b in range(a + 1, 12) for c in range(b + 1, 12)
             if all(abs(math.dist(corners[i], corners[j]) - edge) < 1e-6 for i, j in ((a, b), (b, c), (c, a)))]
    faces = [(a, b, c) if dot(cross(subtract(corners[b], corners[a]), subtract(corners[c], corners[a])), corners[a]) > 0
             else (a, c, b) for a, b, c in faces]
    for _ in range(times):
        middles, cut = {}, []

        def get_middle(a, b):
            key = min(a, b), max(a, b)
            if key not in middles:
                corners.append(normalize(add(corners[a], corners[b])))
                middles[key] = len(corners) - 1
            return middles[key]
        for a, b, c in faces:
            ab, bc, ca = get_middle(a, b), get_middle(b, c), get_middle(c, a)
            cut += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
        faces = cut
    return corners, [index for face in faces for index in face]


def make_tube(path, sides, get_radius=None, get_color=None):
    """A tube about path, each of it a place and a radius, open at both ends."""
    shape = Shape()
    along = normalize(subtract(path[-1][0], path[0][0]))
    right = normalize(cross(along, (0, 0, 1) if abs(along[2]) < 0.9 else (1, 0, 0)))
    ahead = cross(right, along)
    for ring, (place, radius) in enumerate(path):
        for side in range(sides):
            angle = 2 * math.pi * side / sides
            out = add(scale(right, math.sin(angle)), scale(ahead, -math.cos(angle)))
            length = get_radius(ring, angle, radius) if get_radius else radius
            shape.add_vertex(add(place, scale(out, length)), out, get_color(ring, side) if get_color else (1, 1, 1))
    for ring in range(len(path) - 1):
        for side in range(sides):
            a, b = ring * sides + side, ring * sides + (side + 1) % sides
            shape.add_quad(a, a + sides, b + sides, b)
    shape.round_normals()
    return shape


def make_box(least, most):
    shape = Shape()
    for axis in range(3):
        for side in (1, -1):
            normal = [0, 0, 0]
            normal[axis] = side
            corners = []
            for u, v in ((-1, -1), (side, -side), (1, 1), (-side, side)):
                place = [0, 0, 0]
                for at, sign in ((axis, side), ((axis + 1) % 3, u), ((axis + 2) % 3, v)):
                    place[at] = most[at] if sign > 0 else least[at]
                corners.append(shape.add_vertex(place, normal))
            shape.add_quad(*corners)
    return shape


def make_surface(get_distance, least, most, step):
    """The surface where get_distance, which is below 0 inside, is 0, as a net of quads about step wide."""
    counts = [math.ceil((high - low) / step) + 1 for low, high in zip(least, most)]
    block = 4   # cells a side, skipped at once where the surface is far
    reach = step * block * math.sqrt(3) * 0.75
    distances, cells, shape = {}, {}, Shape()

    def get_place(at):
        return [low + step * part for low, part in zip(least, at)]

    def get_distance_at(at):
        if at not in distances:
            distances[at] = get_distance(get_place(at))
        return distances[at]
    near = [(x, y, z) for x in range(0, counts[0], block) for y in range(0, counts[1], block)
            for z in range(0, counts[2], block)
            if abs(get_distance(get_place((x + block / 2, y + block / 2, z + block / 2)))) < reach]
    corners = [(x, y, z) for x in (0, 1) for y in (0, 1) for z in (0, 1)]
    edges = [(a, b) for a in corners for b in corners if sum(b) == sum(a) + 1 and math.dist(a, b) == 1]
    for first in near:
        for at in ((first[0] + x, first[1] + y, first[2] + z) for x in range(block) for y in range(block)
                   for z in range(block)):
            values = {corner: get_distance_at(tuple(map(sum, zip(at, corner)))) for corner in corners}
            if all(value < 0 for value in values.values()) or all(value >= 0 for value in values.values()):
                continue
            crossed = [mix(a, b, values[a] / (values[a] - values[b])) for a, b in edges
                       if (values[a] < 0) != (values[b] < 0)]
            place = get_place(add(at, scale([sum(axis) for axis in zip(*crossed)], 1 / len(crossed))))
            tiny = step / 8
            normal = normalize([get_distance([part + tiny * (i == axis) for i, part in enumerate(place)])
                                - get_distance([part - tiny * (i == axis) for i, part in enumerate(place)])
                                for axis in range(3)])
            cells[at] = shape.add_vertex(place, normal)
    for at in cells:
        for axis in range(3):
            ahead = tuple(part + (i == axis) for i, part in enumerate(at))
            if (get_distance_at(at) < 0) == (get_distance_at(ahead) < 0):
                continue
            u, v = (axis + 1) % 3, (axis + 2) % 3
            around = [tuple(part - a * (i == u) - b * (i == v) for i, part in enumerate(at))
                      for a, b in ((0, 0), (1, 0), (1, 1), (0, 1))]
            quad = [cells[cell] for cell in around]
            shape.add_quad(*(quad if get_distance_at(at) < 0 else quad[::-1]))
    return shape


def get_segment_distance(place, start, end, start_radius, end_radius):
    """From the surface of a rod with round ends, whose radius goes from one to the other."""
    # By single numbers, since most of this script's time goes here.
    (px, py, pz), (sx, sy, sz), (ex, ey, ez) = place, start, end
    x, y, z = ex - sx, ey - sy, ez - sz
    share = clamp(((px - sx) * x + (py - sy) * y + (pz - sz) * z) / (x * x + y * y + z * z))
    return (math.dist(place, (sx + x * share, sy + y * share, sz + z * share))
            - start_radius - (end_radius - start_radius) * share)


def melt(distances, width):
    """The least of distances, where two are within width of each other rounded into one."""
    least = distances[0]
    for distance in distances[1:]:
        share = max(0, width - abs(least - distance)) / width
        least = min(least, distance) - share * share * width / 4
    return least


# ---- pictures

def make_png(side, channels, pixels):
    """A square image of pixels, each a list of numbers of 0 to 255, every row as its differences from the one above."""
    def make_chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))
    data, before = b"", bytes(side * channels)
    for row in range(side):
        line = bytes(part for pixel in pixels[row * side:(row + 1) * side] for part in pixel)
        data += b"\2" + bytes((a - b) & 255 for a, b in zip(line, before))
        before = line
    header = struct.pack(">2I5B", side, side, 8, {3: 2, 4: 6}[channels], 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + make_chunk(b"IHDR", header)
            + make_chunk(b"IDAT", zlib.compress(data, 9)) + make_chunk(b"IEND", b""))


def encode_srgb(value):
    return round(255 * (12.92 * value if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055))


def draw_picture(shapes, side, width, samples=3):
    """Shapes seen from the front, from far away: width metres from x = 0 to both sides and from y = 0 up, as the
    colours of a PNG, clear where nothing is, and as its normal map."""
    wide = side * samples
    nearest, seen = {}, {}
    for shape in shapes:
        pixels = [((place[0] / width + 0.5) * wide, (1 - place[1] / width) * wide, place[2]) for place in shape.places]
        for at in range(0, len(shape.indices), 3):
            corners = shape.indices[at:at + 3]
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = (pixels[corner] for corner in corners)
            area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
            if area >= 0:   # seen from behind, since y goes down here
                continue
            for y in range(max(0, math.ceil(min(ay, by, cy) - 0.5)), min(wide, math.ceil(max(ay, by, cy) - 0.5))):
                for x in range(max(0, math.ceil(min(ax, bx, cx) - 0.5)), min(wide, math.ceil(max(ax, bx, cx) - 0.5))):
                    px, py = x + 0.5, y + 0.5
                    b = ((px - ax) * (cy - ay) - (py - ay) * (cx - ax)) / area
                    c = ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) / area
                    a = 1 - (b + c)
                    if min(a, b, c) < 0:
                        continue
                    depth = a * az + b * bz + c * cz
                    if depth <= nearest.get((x, y), -math.inf):
                        continue
                    nearest[x, y] = depth
                    seen[x, y] = [[sum(share * values[corner][part] for share, corner in zip((a, b, c), corners))
                                   for part in range(3)] for values in (shape.colors, shape.normals)]
    found = {}
    for y in range(side):
        for x in range(side):
            hits = [seen[at] for at in ((x * samples + i, y * samples + j) for i in range(samples)
                                        for j in range(samples)) if at in seen]
            if hits:
                found[x, y] = ([sum(hit[0][part] for hit in hits) / len(hits) for part in range(3)],
                               normalize([sum(hit[1][part] for hit in hits) for part in range(3)]),
                               len(hits) / samples ** 2)
    # What is clear has the colour of its neighbours, or a dark rim would show as the picture is drawn small.
    mean = [sum(pixel[0][part] for pixel in found.values()) / len(found) for part in range(3)]
    colors, normals = [], []
    for y in range(side):
        for x in range(side):
            around = [found[at] for at in ((x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)) if at in found]
            color, normal, cover = found.get((x, y)) or (
                [sum(pixel[0][part] for pixel in around) / len(around) for part in range(3)] if around else mean,
                normalize([sum(pixel[1][part] for pixel in around) for part in range(3)]) if around else (0, 0, 1), 0)
            colors.append([encode_srgb(part) for part in color] + [round(255 * cover)])
            normals.append([round(127.5 + 127.5 * part) for part in normal])
    return make_png(side, 4, colors), make_png(side, 3, normals)


# ---- a .glb: its JSON and, after it, the one buffer all its accessors and images lie in

FLOAT, BYTE, SHORT = 5126, 5121, 5123


class Model:
    def __init__(self, name):
        self.name = name
        self.data = b""
        self.json = {"asset": {"version": "2.0", "generator": "cog's examples/lods/art.py"},
                     "scene": 0, "scenes": [{"name": "Scene", "nodes": []}], "nodes": [], "meshes": [],
                     "materials": [], "accessors": [], "bufferViews": []}

    def add_view(self, packed):
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(packed)})
        self.data += packed + bytes(-len(packed) % 4)
        return len(self.json["bufferViews"]) - 1

    def add_values(self, letter, component, kind, rows, **more):
        """An accessor of rows of numbers, in a view of its own."""
        self.json["accessors"].append({
            "bufferView": self.add_view(b"".join(struct.pack(f"<{len(row)}{letter}", *row) for row in rows)),
            "componentType": component, "count": len(rows), "type": kind, **more})
        return len(self.json["accessors"]) - 1

    def add_material(self, name, roughness=0.9, color=(1, 1, 1), picture=None, **more):
        surface = {"baseColorFactor": [*color, 1], "metallicFactor": 0, "roughnessFactor": roughness}
        if picture is not None:
            surface["baseColorTexture"] = {"index": picture}
        self.json["materials"].append({"name": name, "pbrMetallicRoughness": surface, **more})
        return len(self.json["materials"]) - 1

    def add_picture(self, name, png):
        """A texture of its own."""
        for key in ("images", "textures"):
            self.json.setdefault(key, [])
        self.json["images"].append({"name": name, "mimeType": "image/png", "bufferView": self.add_view(png)})
        self.json["textures"].append({"source": len(self.json["images"]) - 1})
        return len(self.json["textures"]) - 1

    def add_mesh(self, name, parts, is_colored=True, is_pictured=False, skin=None):
        """parts: a material and a shape each. skin: four joints and their weights of 0 to 255 for each vertex."""
        primitives = []
        for material, shape in parts:
            # As the file has them, in 32 bits.
            places = [struct.unpack("<3f", struct.pack("<3f", *place)) for place in shape.places]
            attributes = {
                "POSITION": self.add_values("f", FLOAT, "VEC3", places, min=[min(axis) for axis in zip(*places)],
                                            max=[max(axis) for axis in zip(*places)]),
                "NORMAL": self.add_values("f", FLOAT, "VEC3", shape.normals)}
            if is_pictured:
                attributes["TEXCOORD_0"] = self.add_values("f", FLOAT, "VEC2", shape.uvs)
            if is_colored:
                attributes["COLOR_0"] = self.add_values(
                    "B", BYTE, "VEC4", [[round(255 * part) for part in color] + [255] for color in shape.colors],
                    normalized=True)
            if skin:
                attributes["JOINTS_0"] = self.add_values("B", BYTE, "VEC4", [joints for joints, _ in skin])
                attributes["WEIGHTS_0"] = self.add_values("B", BYTE, "VEC4", [weights for _, weights in skin],
                                                          normalized=True)
            primitives.append({"attributes": attributes, "material": material,
                               "indices": self.add_values("H", SHORT, "SCALAR", [(at,) for at in shape.indices])})
        self.json["meshes"].append({"name": name, "primitives": primitives})
        return len(self.json["meshes"]) - 1

    def add_node(self, name, parent=None, **more):
        nodes = self.json["nodes"]
        nodes.append({"name": name, **more})
        (self.json["scenes"][0]["nodes"] if parent is None else nodes[parent].setdefault("children", [])).append(
            len(nodes) - 1)
        return len(nodes) - 1

    def add_motion(self, name, length, key_count, get_pose):
        """A motion whose get_pose gives, for a share of its length, each moved node's turn, or its place."""
        poses = [get_pose(key / key_count) for key in range(key_count + 1)]
        at = self.add_values("f", FLOAT, "SCALAR", [(length * key / key_count,) for key in range(key_count + 1)],
                             min=[0], max=[length])
        samplers, channels = [], []
        for node in poses[0]:
            keys = [pose[node] for pose in poses]
            is_turn = len(keys[0]) == 4
            samplers.append({"input": at,
                             "output": self.add_values("f", FLOAT, "VEC4" if is_turn else "VEC3", keys)})
            channels.append({"sampler": len(samplers) - 1,
                             "target": {"node": node, "path": "rotation" if is_turn else "translation"}})
        self.json.setdefault("animations", []).append({"name": name, "samplers": samplers, "channels": channels})

    def write(self):
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(self.json, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        file = (struct.pack("<II", len(text), 0x4E4F534A) + text
                + struct.pack("<II", len(self.data), 0x004E4942) + self.data)
        (DATA / self.name).write_bytes(struct.pack("<III", 0x46546C67, 2, 12 + len(file)) + file)
        counts = [sum(self.json["accessors"][part["indices"]]["count"] // 3 for part in mesh["primitives"])
                  for mesh in self.json["meshes"]]
        print(f"{self.name}: {12 + len(file)} bytes, {' + '.join(map(str, counts))} triangles")


# ---- the trees: four levels of an artist's, the last one a picture of the first

BARK, LEAF, LEAF_LIGHT = (0.17, 0.10, 0.055), (0.045, 0.11, 0.02), (0.15, 0.27, 0.045)
CROWN = [   # each ball of leaves, its middle and its radius
    ((0.0, 5.3, 0.0), 1.15), ((1.05, 4.35, 0.35), 1.10), ((-1.10, 4.45, 0.20), 1.05), ((0.15, 4.25, 1.10), 1.05),
    ((-0.10, 4.40, -1.10), 1.10), ((1.20, 3.35, -0.60), 0.85), ((-1.25, 3.30, -0.45), 0.80),
    ((-0.55, 3.25, 1.05), 0.75)]
TREE_LEVELS = [   # how often a ball is cut, how much larger it is for what its flat sides lose, the trunk's sides, and
    (2, 1.0, 9, None), (1, 1.04, 6, 300), (0, 1.13, 4, 150)]   # lod_pixels
CARD_PIXELS = 70
PICTURE_WIDTH, PICTURE_SIDE = 6.6, 128   # metres, which hold the tree's height, and pixels
CARD_REACH = 2.3   # metres to both sides, no more than the full tree, whose box decides what is in view


def make_leaves(times, larger):
    leaves = Shape()
    corners, indices = make_ball(times)
    for number, (middle, radius) in enumerate(CROWN):
        ball = Shape()
        for corner in corners:
            out = larger * radius * (0.86 + 0.24 * get_random_at(corner, number))
            place = add(middle, (corner[0] * out, corner[1] * out * 0.85, corner[2] * out))
            light = clamp(0.15 + 0.5 * (place[1] - 2.4) / 3.8 + 0.5 * (get_random_at(corner, 90 + number) - 0.4))
            ball.add_vertex(place, corner, mix(LEAF, LEAF_LIGHT, light))
        ball.indices = list(indices)
        ball.round_normals()
        # Half a ball's own roundness and half the crown's, as an artist has it, so that the crown is lit as one.
        ball.normals = [normalize(add(normal, normalize(subtract(place, (0, 3.6, 0)))))
                        for place, normal in zip(ball.places, ball.normals)]
        leaves.add_shape(ball)
    return leaves


def make_trunk(sides):
    def get_color(ring, side):
        return scale(BARK, 0.75 + 0.5 * get_random(ring, side, 7))
    trunk = make_tube([((0, -0.1, 0), 0.34), ((0.02, 0.5, 0), 0.22), ((0.05, 2.0, 0.02), 0.17), ((0, 4.2, 0), 0.10)],
                      sides, get_color=get_color)
    if sides > 4:
        for end in ((1.0, 3.9, 0.3), (-1.0, 3.9, 0.2), (0.1, 3.8, 1.0), (-0.1, 3.9, -1.0)):
            trunk.add_shape(make_tube([((0.04, 1.9, 0), 0.10), (end, 0.05)], sides - 3, get_color=get_color))
    return trunk


def add_card(shape, right, is_mirrored):
    """A card upright on the ground about x = 0, z = 0, its picture's right side to right, or its left."""
    normal = cross(right, (0, 1, 0))
    corners = []
    for across, up in ((-CARD_REACH, 0), (CARD_REACH, 0), (CARD_REACH, PICTURE_WIDTH), (-CARD_REACH, PICTURE_WIDTH)):
        uv = (0.5 + (-across if is_mirrored else across) / PICTURE_WIDTH, 1 - up / PICTURE_WIDTH)
        corners.append(shape.add_vertex(add(scale(right, across), (0, up, 0)), normal, uv=uv))
    shape.add_quad(*corners)


def write_tree(name, prefix, is_crossed, pictures):
    model = Model(name)
    bark, leaves = model.add_material("Bark"), model.add_material("Leaves")
    color, normal = (model.add_picture(f"TreeCard_{kind}", png) for kind, png in zip(("color", "normal"), pictures))
    card = model.add_material("TreeCard", picture=color, normalTexture={"index": normal}, alphaMode="MASK")
    for level, (times, larger, sides, pixels) in enumerate(TREE_LEVELS):
        mesh = model.add_mesh(f"{prefix}_LOD{level}", [(bark, make_trunk(sides)), (leaves, make_leaves(times, larger))])
        model.add_node(f"{prefix}_LOD{level}", mesh=mesh, **({"extras": {"lod_pixels": pixels}} if pixels else {}))
    cards = Shape()
    # A card seen from behind too would be lit wrongly there, so each of the crossed ones is two, back to back, and the
    # one behind has the picture the other way round, for the same outline from both sides.
    sides = [((1, 0, 0), False), ((-1, 0, 0), True), ((0, 0, 1), False), ((0, 0, -1), True)]
    for right, is_mirrored in sides if is_crossed else sides[:1]:
        add_card(cards, right, is_mirrored)
    mesh = model.add_mesh(f"{prefix}_LOD3", [(card, cards)], is_colored=False, is_pictured=True)
    model.add_node(f"{prefix}_LOD3", mesh=mesh, extras={"lod_pixels": CARD_PIXELS})
    model.write()


def write_trees():
    times, larger, sides, _ = TREE_LEVELS[0]
    pictures = draw_picture([make_trunk(sides), make_leaves(times, larger)], PICTURE_SIDE, PICTURE_WIDTH)
    write_tree("tree.glb", "Tree", False, pictures)
    write_tree("crossed_tree.glb", "CrossedTree", True, pictures)
    (DATA / "tree.glb.traits").write_text('{"materials": {"TreeCard": {"features": ["FACE_CAMERA"]}}}\n')


# ---- what cog makes the levels of: a rock, a statue, and a row of columns, which is wide

def write_rock():
    corners, indices = make_ball(3)
    # Cut flat by planes, as stone breaks, and a little rough.
    planes = [(normalize([get_random(at, axis, 3) - 0.5 for axis in range(3)]), 0.62 + 0.25 * get_random(at, 9))
              for at in range(26)]
    rock = Shape()
    for corner in corners:
        out = min([1.05] + [far / facing for plane, far in planes if (facing := dot(plane, corner)) > 0.1])
        out *= 0.985 + 0.03 * get_random_at(corner, 4)
        shade = 0.75 + 0.35 * get_random_at(corner, 5)
        color = mix((0.20, 0.19, 0.18), (0.10, 0.15, 0.05), clamp(1.6 * corner[1] - 0.7))   # moss on top
        rock.add_vertex((corner[0] * out * 1.2, corner[1] * out * 0.8 + 0.35, corner[2] * out), corner,
                        scale(color, shade))
    rock.indices = indices
    rock.round_normals()
    model = Model("rock.glb")
    model.add_node("Rock", mesh=model.add_mesh("Rock", [(model.add_material("Stone"), rock)]))
    model.write()


def get_statue_distance(place):
    """A figure in a long robe, 1.9 m tall, a torch held up in its right hand and a book in its left arm."""
    x, y, z = place
    fold = 0.014 * math.sin(11 * math.atan2(x, z)) * clamp(1.5 - y)
    body = melt([get_segment_distance(place, (0, 0.05, 0), (0, 0.95, 0), 0.34, 0.17) + fold,
                 get_segment_distance(place, (0, 0.95, 0), (0, 1.30, 0.01), 0.16, 0.19),
                 get_segment_distance(place, (-0.17, 1.38, 0), (0.17, 1.38, 0), 0.075, 0.075)], 0.10)
    arms = melt([get_segment_distance(place, (-0.19, 1.38, 0), (-0.36, 1.58, 0.05), 0.07, 0.055),
                 get_segment_distance(place, (-0.36, 1.58, 0.05), (-0.34, 1.86, 0.10), 0.055, 0.04),
                 get_segment_distance(place, (0.20, 1.37, 0), (0.33, 1.10, 0.02), 0.07, 0.06),
                 get_segment_distance(place, (0.33, 1.10, 0.02), (0.16, 1.05, 0.24), 0.055, 0.04)], 0.04)
    head = melt([get_segment_distance(place, (0, 1.45, 0), (0, 1.58, 0.01), 0.065, 0.06),
                 get_segment_distance(place, (0, 1.64, 0.0), (0, 1.72, 0.01), 0.095, 0.11),
                 get_segment_distance(place, (0, 1.66, 0.11), (0, 1.69, 0.10), 0.022, 0.012),
                 get_segment_distance(place, (0, 1.72, -0.12), (0, 1.68, -0.13), 0.06, 0.05)], 0.03)
    torch = min(get_segment_distance(place, (-0.34, 1.76, 0.11), (-0.34, 2.05, 0.11), 0.025, 0.05),
                get_segment_distance(place, (-0.34, 2.10, 0.11), (-0.32, 2.28, 0.11), 0.085, 0.02))
    book = max(abs(x - 0.15) - 0.09, abs(y - 1.12) - 0.13, abs(z - 0.25) - 0.03)
    return max(-y, melt([body, arms, head, torch, book], 0.03))   # cut level, where it stands


def write_statue():
    figure = make_surface(get_statue_distance, (-0.52, -0.06, -0.45), (0.50, 2.35, 0.45), 0.038)
    statue = Shape()
    for least, most in (((-0.60, 0, -0.60), (0.60, 0.18, 0.60)), ((-0.48, 0.18, -0.48), (0.48, 0.85, 0.48)),
                        ((-0.56, 0.85, -0.56), (0.56, 1.0, 0.56))):
        statue.add_shape(make_box(least, most))
    figure.places = [add(place, (0, 1.02, 0)) for place in figure.places]
    statue.add_shape(figure)
    model = Model("statue.glb")
    stone = model.add_material("Marble", roughness=0.55, color=(0.50, 0.50, 0.47))
    model.add_node("Statue", mesh=model.add_mesh("Statue", [(stone, statue)], is_colored=False))
    model.write()


COLUMNS, COLUMN_STEP, COLUMN_HEIGHT = 9, 3.0, 3.6


def write_colonnade():
    """Columns along X on a step, and over them a roof of round tiles: two materials, and so two parts."""
    half = COLUMN_STEP * (COLUMNS - 1) / 2
    stone = make_box((-half - 0.6, 0, -0.7), (half + 0.6, 0.2, 0.7))
    stone.add_shape(make_box((-half - 0.5, COLUMN_HEIGHT + 0.2, -0.5), (half + 0.5, COLUMN_HEIGHT + 0.6, 0.5)))
    rings = [(0.2, 0.42), (0.35, 0.42), (0.4, 0.32), (2.0, 0.31), (COLUMN_HEIGHT - 0.1, 0.27), (COLUMN_HEIGHT, 0.38),
             (COLUMN_HEIGHT + 0.2, 0.44)]
    for at in range(COLUMNS):
        stone.add_shape(make_tube(
            [((at * COLUMN_STEP - half, height, 0), radius) for height, radius in rings], 20,
            lambda ring, angle, radius: radius * (1 - 0.07 * (1 + math.cos(10 * angle)) * (2 <= ring <= 4))))
    tiles = Shape()
    columns, rows = 8 * COLUMNS * 2, 4
    for side in (-1, 1):
        first = len(tiles.places)
        for row in range(rows + 1):
            for column in range(columns + 1):
                wave = abs(math.sin(math.pi * column / 4))
                down = row / rows
                shade = 0.7 + 0.4 * get_random(column // 4, row, side + 20)
                tiles.add_vertex(((column / columns - 0.5) * 2 * (half + 0.9),
                                  COLUMN_HEIGHT + 1.35 - 0.75 * down + 0.09 * wave, side * 0.95 * down),
                                 (0, 1, 0), scale((0.42, 0.13, 0.06), shade))
        for row in range(rows):
            for column in range(columns):
                a, b = first + row * (columns + 1) + column, first + (row + 1) * (columns + 1) + column
                tiles.add_quad(*((a, b, b + 1, a + 1) if side > 0 else (a, a + 1, b + 1, b)))
    tiles.round_normals()
    model = Model("colonnade.glb")
    parts = [(model.add_material("Marble", roughness=0.6, color=(0.52, 0.50, 0.45)), stone),
             (model.add_material("Tiles", doubleSided=True), tiles)]
    model.add_node("Colonnade", mesh=model.add_mesh("Colonnade", parts))
    model.write()


# ---- the walker: one mesh, bent by one skin, which cog makes the levels of

SKIN, HAIR, SHIRT = (0.62, 0.36, 0.22), (0.07, 0.035, 0.02), (0.55, 0.10, 0.05)
TROUSERS, BOOTS = (0.06, 0.08, 0.16), (0.10, 0.05, 0.025)
THIGH = SHIN = 0.42
ANKLE = 0.09   # its height
ARM_OUT = 0.6   # how far the arms stand out as the mesh is stored, so that they do not melt into the body

ARM = math.sin(ARM_OUT), -math.cos(ARM_OUT), 0
JOINTS = {   # each with its parent and its place in the figure's space
    "hips": (None, (0, 0.97, 0)), "spine": ("hips", (0, 1.10, 0)), "head": ("spine", (0, 1.50, 0))}
BONES = {   # each joint's rods: a start and an end in the figure's space, their radii and a colour
    "hips": [((-0.07, 0.95, 0), (0.07, 0.95, 0), 0.125, 0.125, TROUSERS)],
    "spine": [((0, 1.10, 0), (0, 1.32, 0), 0.135, 0.155, SHIRT),
              ((-0.12, 1.38, 0), (0.12, 1.38, 0), 0.085, 0.085, SHIRT)],
    "head": [((0, 1.48, 0), (0, 1.56, 0.01), 0.055, 0.055, SKIN),
             ((0, 1.63, 0.01), (0, 1.70, 0.01), 0.095, 0.105, SKIN),
             ((0, 1.64, 0.115), (0, 1.66, 0.11), 0.02, 0.015, SKIN),
             ((0, 1.66, -0.04), (0, 1.75, -0.015), 0.10, 0.10, HAIR)]}
for side, sign in (("l", 1), ("r", -1)):
    def get_arm_place(along):
        return [sign * (0.19 + along * ARM[0]), 1.37 + along * ARM[1], 0]
    hip, knee, ankle = (sign * 0.10, 0.93, 0), (sign * 0.10, 0.93 - THIGH, 0), (sign * 0.10, ANKLE, 0)
    JOINTS[f"upper_arm.{side}"] = "spine", get_arm_place(0)
    JOINTS[f"lower_arm.{side}"] = f"upper_arm.{side}", get_arm_place(0.29)
    JOINTS[f"thigh.{side}"] = "hips", hip
    JOINTS[f"shin.{side}"] = f"thigh.{side}", knee
    JOINTS[f"foot.{side}"] = f"shin.{side}", ankle
    BONES[f"upper_arm.{side}"] = [(get_arm_place(0), get_arm_place(0.29), 0.068, 0.052, SHIRT)]
    BONES[f"lower_arm.{side}"] = [(get_arm_place(0.29), get_arm_place(0.53), 0.050, 0.038, SKIN),
                                  (get_arm_place(0.57), get_arm_place(0.63), 0.045, 0.040, SKIN)]
    BONES[f"thigh.{side}"] = [(hip, knee, 0.095, 0.065, TROUSERS)]
    BONES[f"shin.{side}"] = [(knee, ankle, 0.064, 0.050, TROUSERS)]
    BONES[f"foot.{side}"] = [((sign * 0.10, 0.06, -0.03), (sign * 0.11, 0.045, 0.14), 0.060, 0.045, BOOTS)]

WALK_LENGTH = 1.0
STEP, GROUND = 0.66, 0.6   # how far a foot goes back while it is on the ground, and for which share of a cycle


def blend(start, end, share):
    """From start to end, slow at both."""
    share = clamp(share)
    return start + (end - start) * share * share * (3 - 2 * share)


def get_foot(share):
    """Where an ankle is, up and ahead, and how its foot is tipped. It comes down ahead at 0."""
    share %= 1
    if share < GROUND:
        on = share / GROUND
        rising = blend(0, 1, (on - 0.65) / 0.35)   # the heel, as it leaves
        return ANKLE + 0.07 * rising, STEP * (0.5 - on), 0.55 * rising - 0.25 * blend(1, 0, on / 0.2)
    off = (share - GROUND) / (1 - GROUND)
    # Ahead by a curve that leaves and meets the ground at the ground's own speed.
    speed = -STEP * (1 - GROUND) / GROUND
    ahead = STEP * (off * off * (3 - 2 * off) - 0.5) + speed * (2 * off ** 3 - 3 * off * off + off)
    return (ANKLE + blend(0.07, 0, off) + 0.05 * math.sin(math.pi * off) ** 2, ahead, blend(0.55, -0.25, off))


def get_walk_pose(share):
    swing = math.cos(2 * math.pi * share)   # 1 as the left foot comes down ahead
    down = 0.035 + 0.015 * math.cos(4 * math.pi * share)
    pose = {"hips": (0, JOINTS["hips"][1][1] - down, 0), "spine": join(pitch(0.05), yaw(0.14 * swing)),
            "head": yaw(-0.12 * swing)}
    for side, sign, later in (("l", 1, 0), ("r", -1, 0.5)):
        up, ahead, tip = get_foot(share + later)
        up -= JOINTS["thigh.l"][1][1] - down
        reach = min(math.hypot(up, ahead), THIGH + SHIN - 1e-4)
        thigh = math.atan2(-ahead, -up) - math.acos(reach / (2 * THIGH))
        knee = math.pi - math.acos(1 - reach * reach / (2 * THIGH * THIGH))
        pose[f"thigh.{side}"], pose[f"shin.{side}"] = pitch(thigh), pitch(knee)
        pose[f"foot.{side}"] = pitch(tip - thigh - knee)
        # Down from where the mesh has it, then swung against the leg of its side, and bent at the elbow about the axis
        # that swings it, which the arm's own turn has carried with it.
        pose[f"upper_arm.{side}"] = join(pitch(0.5 * swing * sign), roll(sign * (0.14 - ARM_OUT)))
        elbow = roll(sign * (ARM_OUT - 0.14))
        bend = join(pitch(-0.55 + 0.25 * swing * sign), roll(sign * (0.14 - ARM_OUT)))
        pose[f"lower_arm.{side}"] = join(elbow, bend)
    return pose


def write_walker():
    names = list(JOINTS)
    rods = [(names.index(name), rod) for name, all_rods in BONES.items() for rod in all_rods]

    def get_distance(place):
        return melt([get_segment_distance(place, *rod[:4]) for _, rod in rods], 0.035)
    body = make_surface(get_distance, (-0.68, -0.05, -0.25), (0.68, 1.90, 0.27), 0.036)
    body.colors, skin = [], []
    for place in body.places:
        nearest = min((get_segment_distance(place, *rod[:4]), at) for at, (_, rod) in enumerate(rods))[1]
        body.colors.append(rods[nearest][1][4])
        # By how near each bone's middle line is, for its thickness: half and half where two meet, and so bent softly.
        nearness = {}
        for joint, (start, end, start_radius, end_radius, _) in rods:
            distance = get_segment_distance(place, start, end, 0, 0) / max(start_radius, end_radius)
            nearness[joint] = max(nearness.get(joint, 0), max(distance, 0.05) ** -10)
        most = sorted(nearness, key=lambda joint: -nearness[joint])[:4]
        total = sum(nearness[joint] for joint in most)
        weights = [round(255 * nearness[joint] / total) for joint in most]
        weights[0] += 255 - sum(weights)
        skin.append(([joint if weight else 0 for joint, weight in zip(most, weights)], weights))
    model = Model("walker.glb")
    root = model.add_node("Walker")
    nodes = {}
    for name, (parent, place) in JOINTS.items():
        nodes[name] = model.add_node(name, nodes[parent] if parent else root,
                                     translation=subtract(place, JOINTS[parent][1]) if parent else place)
    model.json["skins"] = [{"name": "Walker", "joints": [nodes[name] for name in names],
                            "inverseBindMatrices": model.add_values("f", FLOAT, "MAT4", [
                                (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *scale(JOINTS[name][1], -1), 1)
                                 for name in names])}]
    mesh = model.add_mesh("Body", [(model.add_material("Paint", roughness=0.8), body)], skin=skin)
    model.add_node("Body", root, mesh=mesh, skin=0)
    model.add_motion("Walk", WALK_LENGTH, 24,
                     lambda share: {nodes[name]: value for name, value in get_walk_pose(share).items()})
    model.write()
    print(f"its feet stand still at {STEP / GROUND / WALK_LENGTH:.3f} m a second")


# ---- grass, and the ground

def write_grass():
    """A tuft of 15 blades, each seen from both sides, all lit as the ground is, by normals that point up."""
    grass = Shape()
    for blade in range(15):
        angle = 2.4 * blade
        out = 0.26 * math.sqrt((blade + 0.5) / 15)
        foot = (out * math.sin(angle), 0, out * math.cos(angle))
        height = 0.30 + 0.22 * get_random(blade, 31)
        facing = angle + 2 * get_random(blade, 32)
        right = scale((math.cos(facing), 0, -math.sin(facing)), 0.022)
        lean = scale((math.sin(facing), 0, math.cos(facing)), 0.05 + 0.16 * get_random(blade, 33))
        middle, tip = add(foot, add(scale(lean, 0.3), (0, 0.6 * height, 0))), add(foot, add(lean, (0, height, 0)))
        low, high = (0.05, 0.10, 0.018), mix((0.13, 0.24, 0.035), (0.30, 0.30, 0.07), get_random(blade, 34))
        corners = [(subtract(foot, right), low), (add(foot, right), low), (add(middle, scale(right, 0.8)), high),
                   (subtract(middle, scale(right, 0.8)), high), (tip, high)]
        for way in (1, -1):
            a, b, c, d, e = (grass.add_vertex(place, (0, 1, 0), color) for place, color in corners)
            for triangle in ((a, b, c), (a, c, d), (d, c, e)):
                grass.indices += triangle[::way]
    model = Model("grass.glb")
    model.add_node("Grass", mesh=model.add_mesh("Grass", [(model.add_material("Grass"), grass)]))
    model.write()


def write_meadow():
    """Level, 1200 m a side, in patches of green and brown."""
    cells, side = 24, 1200
    meadow = Shape()
    for z in range(cells + 1):
        for x in range(cells + 1):
            color = mix((0.085, 0.135, 0.035), (0.17, 0.17, 0.065), get_random(x, z, 41))
            meadow.add_vertex(((x / cells - 0.5) * side, 0, (z / cells - 0.5) * side), (0, 1, 0), color)
    for z in range(cells):
        for x in range(cells):
            a = z * (cells + 1) + x
            meadow.add_quad(a, a + cells + 1, a + cells + 2, a + 1)
    model = Model("meadow.glb")
    model.add_node("Meadow", mesh=model.add_mesh("Meadow", [(model.add_material("Earth", roughness=1), meadow)]))
    model.write()


if __name__ == "__main__":   # not where another example's script takes what is above
    write_trees()
    write_rock()
    write_statue()
    write_colonnade()
    write_walker()
    write_grass()
    write_meadow()
