# The shadows example's models, all worked out here from nothing but the numbers below, and under cog's licence, and
# written as Blender's exporter writes them:
#
# - data/places.glb: the yard, the street and the room, an object each with all that stands in it below it, and one
#   lamp of the street. The thing that shines, in a lamp and in the room, is below an object named Head, which main.c
#   gives the light.
# - data/statue.glb, data/tree.glb and data/walker.glb: those of examples/lods, by its own script.
#
#   python3 art.py
#
# writes them, the same bytes every run, in a few seconds. Lengths are metres, angles radians; +Y is up.

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent.parent / "lods"))
import art as lods   # noqa: E402

lods.DATA = Path(__file__).parent / "data"
PI = math.pi


# ---- shapes, each with its picture laid on along the axes, so many metres wide

def lay_picture(shape, width):
    shape.uvs = []
    for (x, y, z), normal in zip(shape.places, shape.normals):
        axis = max(range(3), key=lambda part: abs(normal[part]))
        across, down = ((z, -y), (x, z), (x, -y))[axis]
        shape.uvs.append((across / width, down / width))
    return shape


def make_block(size, width=2):
    """A box that stands on its middle."""
    x, y, z = size
    return lay_picture(lods.make_box((-x / 2, 0, -z / 2), (x / 2, y, z / 2)), width)


def make_pane(corner, right, up, width=2):
    """A flat piece that is seen from one side alone, where right goes to the right and up goes up."""
    pane = lods.Shape()
    normal = lods.normalize(lods.cross(right, up))
    pane.add_quad(*(pane.add_vertex(lods.add(corner, lods.add(lods.scale(right, u), lods.scale(up, v))), normal)
                    for u, v in ((0, 0), (1, 0), (1, 1), (0, 1))))
    return lay_picture(pane, width)


def make_ball(radius, times=3):
    ball = lods.Shape()
    corners, indices = lods.make_ball(times)
    for corner in corners:
        ball.add_vertex(lods.scale(corner, radius), corner)
    ball.indices = indices
    return ball


# ---- pictures

SIDE = 128


def get_smooth_random(x, y, cells, seed):
    """Random numbers on a grid of cells by cells that repeats, and between them what lies between."""
    left, top = math.floor(x), math.floor(y)
    u, v = (part * part * (3 - 2 * part) for part in (x - left, y - top))

    def get(i, j):
        return lods.get_random((left + i) % cells, (top + j) % cells, seed)
    return (get(0, 0) * (1 - u) + get(1, 0) * u) * (1 - v) + (get(0, 1) * (1 - u) + get(1, 1) * u) * v


def get_paving(x, y):
    row = y // 32
    along = (x + row % 2 * 32) % SIDE
    if y % 32 < 1 or along % 64 < 1:
        return 0.6
    return 0.9 + 0.2 * lods.get_random(along // 64, row, 1)


def get_planks(x, y):
    return 0.55 if x % 32 < 1 else 0.8 + 0.3 * get_smooth_random(x / 2, y / 32, SIDE // 2, 2)


def get_tiles(x, y):
    return 0.6 if y % 16 < 2 or (x + y // 16 % 2 * 8) % 16 < 1 else 1


def get_plain(x, y):
    return 1


def draw_picture(color, get_shade):
    """A picture that repeats, color in linear RGB under get_shade and a little dirt."""
    pixels = []
    for y in range(SIDE):
        for x in range(SIDE):
            dirt = 0.84 + 0.1 * get_smooth_random(x / 2, y / 2, SIDE // 2, 3)
            dirt += 0.12 * get_smooth_random(x / 32, y / 32, SIDE // 32, 4)
            pixels.append([lods.encode_srgb(lods.clamp(part * dirt * get_shade(x, y))) for part in color])
    return lods.make_png(SIDE, 3, pixels)


def draw_wire():
    """A net of wires that cross, clear between them."""
    return lods.make_png(SIDE, 4, [[150, 152, 155, 255 if (x + y) % 32 < 4 or (x - y) % 32 < 4 else 0]
                                   for y in range(SIDE) for x in range(SIDE)])


# ---- the three places and the lamp

class Places(lods.Model):
    def __init__(self, name):
        super().__init__(name)
        self.meshes = {}

        def add_pictured(material, color, get_shade):
            return self.add_material(material, picture=self.add_picture(material, draw_picture(color, get_shade)))
        self.materials = {
            "Paving": add_pictured("Paving", (0.52, 0.49, 0.45), get_paving),
            "Plaster": add_pictured("Plaster", (0.68, 0.62, 0.52), get_plain),
            "Wood": add_pictured("Wood", (0.44, 0.29, 0.17), get_planks),
            "Grass": add_pictured("Grass", (0.17, 0.25, 0.08), get_plain),
            "Tiles": add_pictured("Tiles", (0.44, 0.19, 0.11), get_tiles),
            "Wire": self.add_material("Wire", picture=self.add_picture("Wire", draw_wire()), alphaMode="MASK",
                                      alphaCutoff=0.4, doubleSided=True),
            "Shade": self.add_material("Shade", color=(0.35, 0.06, 0.04), doubleSided=True),
            "Metal": self.add_material("Metal", roughness=0.5, color=(0.08, 0.09, 0.10)),
            "Bulb": self.add_material("Bulb", color=(1, 0.8, 0.5), emissiveFactor=[1, 0.8, 0.5]),
            "Glow": self.add_material("Glow", color=(0.30, 0.29, 0.27))}   # drawn by glow.wgsl, by the file's traits

    def add_thing(self, parent, name, material, shape, place=(0, 0, 0), turn=(0, 0, 0, 1), **more):
        key = material, tuple(map(tuple, shape.places))
        if key not in self.meshes:
            self.meshes[key] = self.add_mesh(name, [(self.materials[material], shape)], is_colored=False,
                                             is_pictured=True)
        return self.add_node(name, parent, mesh=self.meshes[key], translation=place, rotation=turn, **more)

    def add_ground(self, parent, material, side):
        self.add_thing(parent, "Ground", material,
                       make_pane((-side / 2, 0, side / 2), (side, 0, 0), (0, 0, -side)))


def add_yard(model):
    yard = model.add_node("Yard")
    model.add_ground(yard, "Paving", 1200)
    for step in range(4):
        model.add_thing(yard, "Step", "Paving", make_block((2.4, 0.17 * (step + 1), 0.36)), (-6.5, 0, -5 - 0.36 * step))
    model.add_thing(yard, "Landing", "Paving", make_block((2.4, 0.85, 2.4)), (-6.5, 0, -7.6))
    model.add_thing(yard, "Wall", "Plaster", make_block((9, 2.6, 0.3)), (0, 0, -12))
    for picket in range(26):
        model.add_thing(yard, "Picket", "Wood", make_block((0.07, 1.1, 0.03)), (4.5 + 0.16 * picket, 0, -6))
    for height in (0.25, 0.8):
        model.add_thing(yard, "Rail", "Wood", make_block((4.2, 0.06, 0.03)), (6.5, height, -5.97))
    model.add_thing(yard, "Net", "Wire", make_pane((-1.7, 0, 0), (3.4, 0, 0), (0, 1.5, 0), 1.2), (-0.6, 0, -8.6))
    for post in range(3):
        model.add_thing(yard, "Post", "Metal", make_block((0.05, 1.6, 0.05)), (-2.3 + 1.7 * post, 0, -8.6))
    model.add_thing(yard, "Ball", "Plaster", make_ball(0.45), (-1.3, 0.45, -2.9))
    for pole in range(5):   # from 3 to 15 cm
        model.add_thing(yard, "Pole", "Metal", make_block((0.03 * (pole + 1), 3, 0.03 * (pole + 1))),
                        (9.8 + 1.2 * pole, 0, -4))
    for slab in range(3):   # the sun meets each at an angle of its own
        model.add_thing(yard, "Slab", "Plaster", make_block((2.2, 0.2, 4)), (10 + 2.7 * slab, -0.3, -10),
                        lods.pitch(0.35 * (slab + 1)))
    for pebble in range(30):
        size = 0.02 + 0.04 * lods.get_random(pebble, 1)
        model.add_thing(yard, "Pebble", "Plaster", make_ball(0.1, 1),
                        (-4 + 9 * lods.get_random(pebble, 2), 0.4 * size, 1.5 - 4 * lods.get_random(pebble, 3)),
                        scale=[size / 0.1] * 3)
    # It lies flat on the ground, where a shadow of its own would show nothing.
    plate = make_pane((-1.5, 0, 1.5), (3, 0, 0), (0, 0, -3))
    plate.uvs = [(-1, 1), (1, 1), (1, -1), (-1, -1)]
    model.add_thing(yard, "Plate", "Glow", plate, (0.5, 0.01, -6.6), extras={"cog_no_shadow": {}})
    for house in range(9):   # along the way, to where shadows end
        side = 1 if house % 2 else -1
        model.add_thing(yard, "House", "Plaster", make_block((12, 9 + 4 * lods.get_random(house, 4), 10)),
                        (side * (26 + 9 * (house % 3)), 0, -40 - 48 * house))


def add_street(model):
    street = model.add_node("Street")
    model.add_ground(street, "Paving", 800)
    for number in range(20):
        side, z = 1 if number % 2 else -1, -10 - 24 * (number // 2)
        height, width = 8 + 8 * lods.get_random(number, 5), 17 + 4 * lods.get_random(number, 6)
        model.add_thing(street, "House", "Plaster", make_block((12, height, width)), (side * 15, 0, z))
        model.add_thing(street, "Roof", "Tiles", make_block((12.8, 0.4, width + 0.8)), (side * 15, height, z))
        model.add_thing(street, "Awning", "Wood", make_block((1.8, 0.1, 0.6 * width)), (side * 8.1, 2.9, z))
        for along in (-0.27, 0.27):
            model.add_thing(street, "Post", "Metal", make_block((0.08, 2.9, 0.08)), (side * 7.3, 0, z + along * width))
        for floor in range(1, int((height - 1.5) / 3.2) + 1):
            for along in (-0.3, 0, 0.3):
                model.add_thing(street, "Sill", "Paving", make_block((0.5, 0.15, 1.8)),
                                (side * 8.85, 3.2 * floor, z + along * width))
    for number, (x, z, size) in enumerate(((-4.6, -1.2, 0.8), (-5.5, -1.0, 0.6), (-4.8, -1.3, 0.5), (5.0, -11.5, 0.9),
                                           (5.9, -12.4, 0.7), (-4.9, -23, 0.9))):
        model.add_thing(street, "Crate", "Wood", make_block((size, size, size), 1),
                        (x, 0.8 if number == 2 else 0, z), lods.yaw(0.7 * number))


def add_lamp(model):
    """A post with an arm along +X, and at its end a head whose -Z, the way a light shines, goes down and a little on."""
    lamp = model.add_node("Lamp")
    model.add_thing(lamp, "Post", "Metal", make_block((0.12, 5.2, 0.12)))
    model.add_thing(lamp, "Arm", "Metal", make_block((1.2, 0.08, 0.1)), (0.55, 5.1, 0))
    model.add_thing(lamp, "Cap", "Metal", make_block((0.5, 0.06, 0.3)), (1.1, 5.04, 0))
    head = model.add_node("Head", lamp, translation=(1.1, 4.95, 0),
                          rotation=lods.join(lods.roll(0.25), lods.pitch(-PI / 2)))
    model.add_thing(head, "Bulb", "Bulb", make_ball(0.08, 2))


def add_room(model):
    """7 by 6 metres and 3 high, its walls, its floor and its ceiling flat pieces seen from inside alone."""
    room = model.add_node("Room")
    ground = lods.Shape()   # around it, and not under its floor
    for corner, right, up in (((-100, 0, -3), (200, 0, 0), (0, 0, -97)), ((-100, 0, 100), (200, 0, 0), (0, 0, -97)),
                              ((-100, 0, 3), (96.5, 0, 0), (0, 0, -6)), ((3.5, 0, 3), (96.5, 0, 0), (0, 0, -6))):
        ground.add_shape(make_pane(corner, right, up))
    model.add_thing(room, "Ground", "Grass", ground)
    model.add_thing(room, "Floor", "Wood", make_pane((-3.5, 0, 3), (7, 0, 0), (0, 0, -6), 1.4))
    walls = lods.Shape()
    for corner, right, up in (
            ((-3.5, 3, -3), (7, 0, 0), (0, 0, 6)),      # the ceiling
            ((-3.5, 0, -3), (7, 0, 0), (0, 3, 0)),      # ahead
            ((3.5, 0, -3), (0, 0, 6), (0, 3, 0)),       # to the right
            ((3.5, 0, 3), (-4.5, 0, 0), (0, 3, 0)),     # behind, about a door
            ((-2.1, 0, 3), (-1.4, 0, 0), (0, 3, 0)), ((-1, 2.2, 3), (-1.1, 0, 0), (0, 0.8, 0)),
            ((-3.5, 0, 3), (0, 0, -6), (0, 0.9, 0)),    # to the left, about two windows
            ((-3.5, 2.3, 3), (0, 0, -6), (0, 0.7, 0)), ((-3.5, 0.9, 3), (0, 0, -1.2), (0, 1.4, 0)),
            ((-3.5, 0.9, 0.2), (0, 0, -0.6), (0, 1.4, 0)), ((-3.5, 0.9, -2), (0, 0, -1), (0, 1.4, 0))):
        walls.add_shape(make_pane(corner, right, up))
    model.add_thing(room, "Walls", "Plaster", walls)
    for middle in (1.0, -1.2):   # a cross in each window
        model.add_thing(room, "Bar", "Wood", make_block((0.06, 1.4, 0.06)), (-3.5, 0.9, middle))
        model.add_thing(room, "Bar", "Wood", make_block((0.06, 0.06, 1.6)), (-3.5, 1.57, middle))
    model.add_thing(room, "Table", "Wood", make_block((1.8, 0.05, 0.9)), (1.3, 0.72, -1.2))
    for x in (-0.82, 0.82):
        for z in (-0.38, 0.38):
            model.add_thing(room, "Leg", "Wood", make_block((0.06, 0.72, 0.06)), (1.3 + x, 0, -1.2 + z))
    model.add_thing(room, "Ball", "Plaster", make_ball(0.2), (1.7, 0.97, -1.2))
    model.add_thing(room, "Box", "Tiles", make_block((0.35, 0.25, 0.25), 1), (0.9, 0.77, -1.3), lods.yaw(0.5))
    # A lamp that hangs in a shade open below.
    model.add_thing(room, "Cord", "Metal", make_block((0.02, 0.6, 0.02)), (1.0, 2.4, -0.6))
    shade = lods.make_tube([((0, 0, 0), 0.24), ((0, 0.26, 0), 0.1)], 24)
    model.add_thing(room, "Shade", "Shade", shade, (1.0, 2.18, -0.6))
    head = model.add_node("Head", room, translation=(1.0, 2.3, -0.6), rotation=lods.pitch(-PI / 2))
    model.add_thing(head, "Bulb", "Bulb", make_ball(0.05, 2))


def write_places():
    model = Places("places.glb")
    add_yard(model)
    add_street(model)
    add_lamp(model)
    add_room(model)
    model.write()


def write_tree():
    times, larger, sides, _ = lods.TREE_LEVELS[0]
    shapes = [lods.make_trunk(sides), lods.make_leaves(times, larger)]
    lods.write_tree("tree.glb", "Tree", False, lods.draw_picture(shapes, lods.PICTURE_SIDE, lods.PICTURE_WIDTH))


write_places()
write_tree()
lods.write_statue()
lods.write_walker()
