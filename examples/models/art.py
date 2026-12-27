# What the models example's level is made of but is no text: the vertices of its shapes, data/shapes.bin, and its small
# images. All are worked out here, from nothing but the numbers below, and are under cog's licence. level.gltf and
# crate.gltf, which name them, are written by hand.
#
#   python3 art.py
#
# writes them into data/ and prints where in shapes.bin each shape lies, for the accessors of the two files. The same
# bytes every run: the one random generator is seeded.

import math
import random
import struct
import zlib
from pathlib import Path

DATA = Path(__file__).parent / "data"


# ---- the shapes: vertices of a position, a normal and a UV, 32 bytes each, then the triangles' 16-bit indices

def make_box(width, height, depth):
    """A box that stands on y = 0, its UVs in its own units, so a texture is not stretched."""
    x, z = width / 2, depth / 2
    sides = [((0, 0, 1), (1, 0, 0), (0, 1, 0), width, height), ((0, 0, -1), (-1, 0, 0), (0, 1, 0), width, height),
             ((1, 0, 0), (0, 0, -1), (0, 1, 0), depth, height), ((-1, 0, 0), (0, 0, 1), (0, 1, 0), depth, height),
             ((0, 1, 0), (1, 0, 0), (0, 0, -1), width, depth), ((0, -1, 0), (1, 0, 0), (0, 0, 1), width, depth)]
    vertices, indices = [], []
    for normal, right, up, across, tall in sides:
        first = len(vertices)
        for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
            corner = [n + r * (2 * u - 1) + w * (2 * v - 1) for n, r, w in zip(normal, right, up)]
            position = (corner[0] * x, (corner[1] + 1) * height / 2, corner[2] * z)
            vertices.append((*position, *normal, u * across, (1 - v) * tall))
        indices += [first, first + 1, first + 2, first, first + 2, first + 3]
    return vertices, indices


def make_plane():
    """1 by 1, facing up, its UVs from 0 to 1."""
    corners = ((-0.5, 0.5, 0, 1), (0.5, 0.5, 1, 1), (0.5, -0.5, 1, 0), (-0.5, -0.5, 0, 0))
    return [(x, 0, z, 0, 1, 0, u, v) for x, z, u, v in corners], [0, 1, 2, 0, 2, 3]


SIDES = 8


def make_cone(top):
    """A cone's side, 1 tall on y = 0, from a radius of 0.5 to top, each face flat; with a top of 0.5, a post's."""
    vertices, indices = [], []
    for side in range(SIDES):
        ends = [2 * math.pi * (side + end) / SIDES for end in (0, 1)]
        middle = sum(ends) / 2
        slope = (0.5 - top) * math.cos(math.pi / SIDES)
        length = math.hypot(1, slope)
        normal = (math.sin(middle) / length, slope / length, math.cos(middle) / length)
        first = len(vertices)
        for end, y in ((0, 0), (1, 0), (1, 1), (0, 1)):
            radius = top if y else 0.5
            position = (math.sin(ends[end]) * radius, y, math.cos(ends[end]) * radius)
            vertices.append((*position, *normal, (side + end) / SIDES, 1 - y))
        indices += [first, first + 1, first + 2] + ([first, first + 2, first + 3] if top else [])
    return vertices, indices


def write_shapes():
    data = b""
    for name, (vertices, indices) in (("plane", make_plane()), ("block", make_box(2, 1, 0.5)),
                                      ("crate", make_box(1, 1, 1)), ("post", make_cone(0.5)), ("cone", make_cone(0))):
        starts = [min(v[axis] for v in vertices) for axis in range(3)]
        ends = [max(v[axis] for v in vertices) for axis in range(3)]
        start = len(data)
        data += b"".join(struct.pack("<8f", *vertex) for vertex in vertices)
        print(f"{name}: {len(vertices)} vertices at {start}, {len(indices)} indices at {len(data)}, "
              f"min {[round(v, 4) for v in starts]}, max {[round(v, 4) for v in ends]}")
        data += struct.pack(f"<{len(indices)}H", *indices)
        data += bytes(-len(data) % 4)
    (DATA / "shapes.bin").write_bytes(data)
    print(f"shapes.bin: {len(data)} bytes")


# ---- the images: 8-bit RGB PNGs, each repeating at its edges

def write_png(name, size, get_pixel):
    rows = b"".join(b"\0" + bytes(min(255, max(0, round(part))) for x in range(size) for part in get_pixel(x, y))
                    for y in range(size))
    chunks = ((b"IHDR", struct.pack(">2I5B", size, size, 8, 2, 0, 0, 0)), (b"IDAT", zlib.compress(rows, 9)), (b"IEND", b""))
    (DATA / name).write_bytes(b"\x89PNG\r\n\x1a\n" + b"".join(
        struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data)) for kind, data in chunks))


def write_images():
    speckles = random.Random(2239)
    grain = [[speckles.randint(-1, 1) for _ in range(32)] for _ in range(32)]

    # Four paving tiles of 16 pixels, the dark joints between them 1 wide.
    def get_tile(x, y):
        shade = (150, 166, 160, 144)[y // 16 * 2 + x // 16] + 5 * grain[y][x]
        return (92, 88, 80) if x % 16 == 0 or y % 16 == 0 else (shade, shade * 0.95, shade * 0.84)

    # Their edges turned down towards the joints, which a normal map shows: right in red, up in green.
    def get_tile_normal(x, y):
        def get_lean(at):
            return -70 if at % 16 == 1 else 70 if at % 16 == 15 else 0
        return (128 + get_lean(x), 128 - get_lean(y), 230)

    # Courses of bricks 16 by 8, each second one moved by half a brick.
    def get_brick(x, y):
        across = (x + y // 8 * 8) % 32
        shade = 148 + 16 * ((across // 16 + y // 8) % 3 - 1) + 5 * grain[y][x]
        return (84, 82, 88) if y % 8 == 0 or across % 16 == 0 else (shade, shade * 0.96, shade)

    # Pale boards in a frame, so that a tint shows as it is.
    def get_plank(x, y):
        is_frame = min(x, y, 31 - x, 31 - y) < 4
        is_joint = min(x, y, 31 - x, 31 - y) == 4 or (not is_frame and x % 8 == 0)
        shade = 130 if is_joint else (238 if is_frame else 208) + 6 * grain[y][x // 2]
        return (shade, shade * 0.95, shade * 0.86)

    # Heights for the water: waves of whole numbers across, so that it repeats.
    waves = [(1, 2, 0.4), (3, -1, 2.1), (-2, 3, 4.0), (4, 3, 1.2)]

    def get_wave(x, y):
        height = sum(math.sin(2 * math.pi * (a * x + b * y) / 32 + phase) for a, b, phase in waves)
        return (128 + 30 * height,) * 3

    write_png("tiles.png", 32, get_tile)
    write_png("tiles_normal.png", 32, get_tile_normal)
    write_png("bricks.png", 32, get_brick)
    write_png("planks.png", 32, get_plank)
    write_png("waves.png", 32, get_wave)


write_shapes()
write_images()
