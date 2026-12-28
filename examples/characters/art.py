# The characters example's two models, data/figure.glb and data/chest.glb: their shapes, their joints and their motions,
# all worked out here from nothing but the numbers below, and under cog's licence.
#
#   python3 art.py
#
# writes them, the same bytes every run, and prints how far each motion's feet are from the ground. Lengths are metres,
# angles radians and times seconds; +Y is up, and the figure faces +Z, so its left is +X.

import json
import math
import struct
from pathlib import Path

DATA = Path(__file__).parent / "data"
RATE = 30   # keys a second


# ---- turns, as quaternions of x, y, z, w

def turn(axis, angle):
    return tuple(part * math.sin(angle / 2) for part in axis) + (math.cos(angle / 2),)


def pitch(angle):
    """About X: what hangs down swings back, and what points ahead goes down."""
    return turn((1, 0, 0), angle)


def yaw(angle):
    """About Y: to the figure's left."""
    return turn((0, 1, 0), angle)


def roll(angle):
    """About Z: what hangs down swings to the figure's left."""
    return turn((0, 0, 1), angle)


def join(first, second):
    """The turn first after the turn second."""
    ax, ay, az, aw = first
    bx, by, bz, bw = second
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


# ---- shapes: boxes, each of one colour, on one joint

def make_shape(boxes):
    """The vertices and indices of boxes: each a colour in linear RGB, a joint's number, a centre and a size."""
    vertices, indices = [], []
    for color, joint, center, size in boxes:
        for axis in range(3):
            for side in (1, -1):
                first = len(vertices)
                normal = [0, 0, 0]
                normal[axis] = side
                for u, v in ((-1, -1), (side, -side), (1, 1), (-side, side)):   # counter-clockwise from outside
                    corner = [0, 0, 0]
                    corner[axis], corner[(axis + 1) % 3], corner[(axis + 2) % 3] = side, u, v
                    position = [c + part * s / 2 for c, part, s in zip(center, corner, size)]
                    vertices.append((position, normal, [round(255 * part) for part in color] + [255], joint))
                indices += [first, first + 1, first + 2, first, first + 2, first + 3]
    return vertices, indices


# ---- a .glb: its JSON and, after it, the one buffer all its accessors lie in

FLOAT, BYTE, SHORT = 5126, 5121, 5123


class Model:
    def __init__(self, name):
        self.name = name
        self.data = b""
        self.json = {"asset": {"version": "2.0", "generator": "cog's examples/characters/art.py"},
                     "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [], "meshes": [],
                     "materials": [{"name": "Paint", "pbrMetallicRoughness": {"metallicFactor": 0,
                                                                              "roughnessFactor": 0.7}}],
                     "animations": [], "accessors": [], "bufferViews": []}

    def add_values(self, letter, component, kind, rows, **more):
        """An accessor of rows of numbers, in a view of its own."""
        packed = b"".join(struct.pack(f"<{len(row)}{letter}", *row) for row in rows)
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(packed)})
        self.data += packed + bytes(-len(packed) % 4)
        self.json["accessors"].append({"bufferView": len(self.json["bufferViews"]) - 1, "componentType": component,
                                       "count": len(rows), "type": kind, **more})
        return len(self.json["accessors"]) - 1

    def add_mesh(self, name, boxes, is_skinned=False):
        vertices, indices = make_shape(boxes)
        # As the file has them, in 32 bits.
        positions = [struct.unpack("<3f", struct.pack("<3f", *vertex[0])) for vertex in vertices]
        attributes = {
            "POSITION": self.add_values("f", FLOAT, "VEC3", positions, min=[min(axis) for axis in zip(*positions)],
                                        max=[max(axis) for axis in zip(*positions)]),
            "NORMAL": self.add_values("f", FLOAT, "VEC3", [vertex[1] for vertex in vertices]),
            "COLOR_0": self.add_values("B", BYTE, "VEC4", [vertex[2] for vertex in vertices], normalized=True)}
        if is_skinned:
            attributes["JOINTS_0"] = self.add_values("B", BYTE, "VEC4", [(vertex[3], 0, 0, 0) for vertex in vertices])
            attributes["WEIGHTS_0"] = self.add_values("B", BYTE, "VEC4", [(255, 0, 0, 0)] * len(vertices),
                                                      normalized=True)
        self.json["meshes"].append({"name": name, "primitives": [{
            "attributes": attributes, "material": 0,
            "indices": self.add_values("H", SHORT, "SCALAR", [(index,) for index in indices])}]})
        return len(self.json["meshes"]) - 1

    def add_node(self, name, parent=None, **more):
        nodes = self.json["nodes"]
        nodes.append({"name": name, **more})
        if parent is not None:
            nodes[parent].setdefault("children", []).append(len(nodes) - 1)
        return len(nodes) - 1

    def add_motion(self, name, length, get_pose):
        """A motion whose get_pose gives, for a time as its share of length, each moved node's turn, or its place."""
        count = round(length * RATE)
        times = [(length * key / count,) for key in range(count + 1)]
        poses = [get_pose(key / count) for key in range(count + 1)]
        samplers, channels = [], []
        at = self.add_values("f", FLOAT, "SCALAR", times, min=[0], max=[times[-1][0]])
        for node in poses[0]:
            keys = [pose[node] for pose in poses]
            is_turn = len(keys[0]) == 4
            samplers.append({"input": at,
                             "output": self.add_values("f", FLOAT, "VEC4" if is_turn else "VEC3", keys)})
            channels.append({"sampler": len(samplers) - 1,
                             "target": {"node": node, "path": "rotation" if is_turn else "translation"}})
        self.json["animations"].append({"name": name, "samplers": samplers, "channels": channels})

    def write(self):
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(self.json, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        file = (struct.pack("<II", len(text), 0x4E4F534A) + text
                + struct.pack("<II", len(self.data), 0x004E4942) + self.data)
        (DATA / self.name).write_bytes(struct.pack("<III", 0x46546C67, 2, 12 + len(file)) + file)
        print(f"{self.name}: {12 + len(file)} bytes")


# ---- the figure: its joints, each with its parent and its place in that parent's space, and its boxes

SKIN, HAIR, SHIRT = (0.78, 0.48, 0.30), (0.10, 0.05, 0.03), (0.09, 0.32, 0.45)
TROUSERS, BOOTS, DARK = (0.10, 0.10, 0.17), (0.16, 0.08, 0.04), (0.04, 0.04, 0.05)
STEEL, GOLD, WOOD = (0.70, 0.74, 0.80), (0.85, 0.52, 0.08), (0.30, 0.14, 0.05)

THIGH = SHIN = 0.42
SOLE, TOE, HEEL = 0.08, 0.18, 0.08   # how far below the foot's joint its sole is, and how far ahead and behind it ends
HIPS = 0.96

JOINTS = {
    "hips": (None, (0, HIPS, 0)),
    "spine": ("hips", (0, 0.10, 0)),
    "chest": ("spine", (0, 0.18, 0)),
    "head": ("chest", (0, 0.32, 0)),
    "upper_arm.l": ("chest", (0.24, 0.24, 0)),
    "lower_arm.l": ("upper_arm.l", (0, -0.28, 0)),
    "hand.l": ("lower_arm.l", (0, -0.26, 0)),
    "upper_arm.r": ("chest", (-0.24, 0.24, 0)),
    "lower_arm.r": ("upper_arm.r", (0, -0.28, 0)),
    "hand.r": ("lower_arm.r", (0, -0.26, 0)),
    "thigh.l": ("hips", (0.11, -0.04, 0)),
    "shin.l": ("thigh.l", (0, -THIGH, 0)),
    "foot.l": ("shin.l", (0, -SHIN, 0)),
    "thigh.r": ("hips", (-0.11, -0.04, 0)),
    "shin.r": ("thigh.r", (0, -THIGH, 0)),
    "foot.r": ("shin.r", (0, -SHIN, 0)),
}
BOXES = {   # each a colour, a centre in the joint's space and a size
    "hips": [(TROUSERS, (0, 0, 0), (0.34, 0.18, 0.20)), (GOLD, (0, 0.06, 0.101), (0.08, 0.05, 0.02))],
    "spine": [(SHIRT, (0, 0.08, 0), (0.30, 0.18, 0.18))],
    "chest": [(SHIRT, (0, 0.13, 0), (0.38, 0.28, 0.22))],
    "head": [(SKIN, (0, 0.13, 0.01), (0.22, 0.24, 0.23)), (HAIR, (0, 0.25, -0.02), (0.25, 0.07, 0.27)),
             (HAIR, (0, 0.16, -0.125), (0.25, 0.16, 0.05)), (SKIN, (0, 0.11, 0.14), (0.05, 0.06, 0.05)),
             (DARK, (0.055, 0.16, 0.127), (0.035, 0.045, 0.012)), (DARK, (-0.055, 0.16, 0.127), (0.035, 0.045, 0.012))],
    "upper_arm": [(SHIRT, (0, -0.12, 0), (0.12, 0.30, 0.13))],
    "lower_arm": [(SKIN, (0, -0.12, 0), (0.09, 0.26, 0.09))],
    "hand": [(SKIN, (0, -0.05, 0), (0.09, 0.11, 0.10))],
    "thigh": [(TROUSERS, (0, -0.20, 0), (0.15, 0.44, 0.17))],
    "shin": [(TROUSERS, (0, -0.19, 0), (0.12, 0.40, 0.13))],
    "foot": [(BOOTS, (0, -0.02, (TOE - HEEL) / 2), (0.13, 0.12, TOE + HEEL))],
}
PISTOL = [(DARK, (0, -0.15, 0.06), (0.04, 0.20, 0.05)), (WOOD, (0, -0.05, 0.02), (0.035, 0.05, 0.11))]
# Held across the fist, its blade ahead of it and a little up.
SWORD = [(WOOD, (0, 0, 0), (0.035, 0.035, 0.16)), (GOLD, (0, 0, 0.09), (0.05, 0.20, 0.03)),
         (GOLD, (0, 0, -0.09), (0.05, 0.05, 0.03)), (STEEL, (0, 0, 0.46), (0.015, 0.06, 0.72))]


def get_rest_place(joint):
    """In the figure's space, where no joint is turned at rest."""
    parent, place = JOINTS[joint]
    return tuple(a + b for a, b in zip(place, get_rest_place(parent))) if parent else place


# ---- how it moves

def blend(start, end, share):
    """From start to end, slow at both."""
    share = min(1, max(0, share))
    return start + (end - start) * share * share * (3 - 2 * share)


def place_foot(ahead, angle):
    """Where a foot's joint is, up and ahead of the hips, as the foot, flat on the ground with its joint at ahead, tips
    by angle about its toe, or below 0 about its heel."""
    end = TOE if angle > 0 else -HEEL
    return (SOLE * math.cos(angle) + end * math.sin(angle),
            ahead + end + SOLE * math.sin(angle) - end * math.cos(angle))


def bend_leg(hips, foot, angle):
    """The turns of a thigh, a shin and a foot that put the foot's joint at foot, tipped by angle, below a thigh's joint
    at hips, both as up and ahead."""
    up, ahead = foot[0] - hips[0], foot[1] - hips[1]
    reach = math.hypot(up, ahead)
    if reach > THIGH + SHIN:
        raise ValueError(f"a foot is {reach - THIGH - SHIN} m out of the leg's reach")
    thigh = math.atan2(-ahead, -up) - math.acos((THIGH ** 2 + reach ** 2 - SHIN ** 2) / (2 * THIGH * reach))
    knee = math.pi - math.acos((THIGH ** 2 + SHIN ** 2 - reach ** 2) / (2 * THIGH * SHIN))
    return pitch(thigh), pitch(knee), pitch(angle - thigh - knee)


class Gait:
    """A walk or a run in place, its left foot coming down at its first key, its right half its length later."""

    def __init__(self, ground, step, dip, bob, highest, strike, push, kick, lift, arm, elbow, lean, twist):
        self.ground = ground     # the share of its length a foot is on the ground
        self.step = step         # how far it goes back meanwhile
        self.dip, self.bob = dip, bob   # how far below their rest the hips are, and how far they go up and down
        self.highest = highest   # as a share of the length, and again half of it later
        self.strike, self.push, self.kick = strike, push, kick   # a foot's angle as it comes down, leaves, and between
        self.lift = lift         # how high a foot is carried, over what its angle gives it
        self.arm, self.elbow, self.lean, self.twist = arm, elbow, lean, twist

    def get_foot(self, share):
        share %= 1
        if share < self.ground:
            on = share / self.ground
            angle = blend(self.strike, 0, on / 0.2) if on < 0.6 else blend(0, self.push, (on - 0.6) / 0.4)
            return place_foot(self.step * (0.5 - on), angle), angle
        off = (share - self.ground) / (1 - self.ground)
        # Ahead by a curve that leaves and meets the ground at the ground's own speed.
        speed = -self.step * (1 - self.ground) / self.ground
        ahead = self.step * (off * off * (3 - 2 * off) - 0.5) + speed * (2 * off ** 3 - 3 * off * off + off)
        angle = blend(self.push, self.strike, off) + self.kick * math.sin(math.pi * off) ** 2
        up, ahead = place_foot(ahead, angle)
        return (up + self.lift * math.sin(math.pi * off) ** 2, ahead), angle

    def get_hips(self, share):
        return HIPS - self.dip + self.bob * math.cos(4 * math.pi * (share - self.highest))

    def get_pose(self, share):
        swing = math.cos(2 * math.pi * share)   # 1 as the left foot comes down ahead
        hips = self.get_hips(share)
        pose = {"hips": (0, hips, 0), "spine": pitch(self.lean),
                "chest": yaw(self.twist * swing)}
        for side, sign, foot in (("l", 1, self.get_foot(share)), ("r", -1, self.get_foot(share + 0.5))):
            place, angle = foot
            pose[f"thigh.{side}"], pose[f"shin.{side}"], pose[f"foot.{side}"] = bend_leg(
                (hips + JOINTS["thigh.l"][1][1], 0), place, angle)
            pose[f"upper_arm.{side}"] = join(roll(0.12 * sign), pitch(self.arm * swing * sign - self.lean))
            pose[f"lower_arm.{side}"] = pitch(self.elbow)
        return pose


WALK = Gait(ground=0.6, step=0.62, dip=0.055, bob=0.018, highest=0.3, strike=-0.3, push=0.6, kick=0.1, lift=0.03,
            arm=0.45, elbow=-0.35, lean=0.04, twist=0.14)
RUN = Gait(ground=0.36, step=0.62, dip=0.115, bob=0.035, highest=0.43, strike=-0.12, push=0.75, kick=0.75, lift=0.10,
           arm=0.75, elbow=-1.45, lean=0.20, twist=0.22)


def get_standing(share):
    """A breath, the feet flat and still."""
    breath = math.sin(2 * math.pi * share)
    hips = HIPS - 0.012 + 0.006 * breath
    pose = {"hips": (0, hips, 0), "chest": pitch(-0.025 * breath)}
    for side, sign in (("l", 1), ("r", -1)):
        pose[f"thigh.{side}"], pose[f"shin.{side}"], pose[f"foot.{side}"] = bend_leg(
            (hips + JOINTS["thigh.l"][1][1], 0), (SOLE, 0), 0)
        pose[f"upper_arm.{side}"] = join(roll((0.10 + 0.02 * breath) * sign), pitch(0.05))
        pose[f"lower_arm.{side}"] = pitch(-0.25)
    return pose


SHOT = 0.8   # its length. main.c shows the bolt a quarter of it in, as the arm is thrown up


def get_shooting(share):
    """The left arm raised straight ahead, thrown up as it shoots, and lowered; the right arm keeps the sword back."""
    raised = blend(0, 1, share / 0.2) * blend(1, 0, (share - 0.65) / 0.35)
    thrown = blend(0, 1, (share - 0.25) / 0.06) * blend(1, 0, (share - 0.31) / 0.25)
    turned = -0.45 * raised   # the left shoulder forward, and the arm back by as much, so that it points ahead
    return {"spine": pitch(-0.06 * thrown), "chest": yaw(turned),
            "upper_arm.l": join(yaw(-turned), join(roll(0.12 * (1 - raised)),
                                                   pitch(-math.pi / 2 * raised - 0.35 * thrown))),
            "lower_arm.l": pitch(-0.3 * (1 - raised) - 0.25 * thrown),
            "upper_arm.r": join(roll(-0.12 - 0.25 * raised), pitch(0.35 * raised)),
            "lower_arm.r": pitch(-0.35 - 0.6 * raised)}


def print_ground(name, length, gait):
    """How low a foot's lowest point goes over a cycle, between the keys too, by the turns as they are played."""
    def get_height(share, side):
        key = share * round(length * RATE)
        first, after = math.floor(key), key - math.floor(key)
        angles = []
        for joint in ("thigh", "shin", "foot"):
            ends = [2 * math.atan2(gait.get_pose(at / round(length * RATE))[f"{joint}.{side}"][0],
                                   gait.get_pose(at / round(length * RATE))[f"{joint}.{side}"][3])
                    for at in (first, first + 1)]
            angles.append(ends[0] + (ends[1] - ends[0]) * after)
        hips = [gait.get_hips(at / round(length * RATE)) for at in (first, first + 1)]
        up = hips[0] + (hips[1] - hips[0]) * after + JOINTS["thigh.l"][1][1]
        up -= THIGH * math.cos(angles[0]) + SHIN * math.cos(angles[0] + angles[1])
        tip = sum(angles)
        return up - SOLE * math.cos(tip) - (TOE if tip > 0 else -HEEL) * math.sin(tip)
    shares = [at / 1000 for at in range(1000)]
    on = [get_height(share, side) for side, later in (("l", 0), ("r", 0.5)) for share in shares
          if (share + later) % 1 < gait.ground]
    lowest = min(get_height(share, side) for side in "lr" for share in shares)
    print(f"{name}: on the ground a foot's lowest point is {1000 * min(on):.1f} to {1000 * max(on):.1f} mm "
          f"above it, and in the air no lower than {1000 * lowest:.1f}; "
          f"{gait.step / gait.ground / length:.2f} m a second")


def write_figure():
    model = Model("figure.glb")
    root = model.add_node("Figure")
    nodes, names = {}, list(JOINTS)
    for name, (parent, place) in JOINTS.items():
        nodes[name] = model.add_node(name, nodes[parent] if parent else root, translation=place)
    boxes = []
    for number, name in enumerate(names):
        for color, center, size in BOXES[name.split(".")[0]] + (PISTOL if name == "hand.l" else []):
            boxes.append((color, number, [a + b for a, b in zip(center, get_rest_place(name))], size))
    model.json["skins"] = [{"joints": [nodes[name] for name in names], "inverseBindMatrices": model.add_values(
        "f", FLOAT, "MAT4", [(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *(-part for part in get_rest_place(name)), 1)
                             for name in names])}]
    model.add_node("Body", root, mesh=model.add_mesh("Body", boxes, is_skinned=True), skin=0)
    model.add_node("Sword", nodes["hand.r"], translation=(0, -0.05, 0), rotation=pitch(-0.35),
                   mesh=model.add_mesh("Sword", [(color, 0, center, size) for color, center, size in SWORD]))

    def name_nodes(get_pose):
        return lambda share: {nodes[name]: value for name, value in get_pose(share).items()}
    model.add_motion("Stand", 2.0, name_nodes(get_standing))
    model.add_motion("Walk", 1.0, name_nodes(WALK.get_pose))
    model.add_motion("Run", 0.7, name_nodes(RUN.get_pose))
    model.add_motion("Shoot", SHOT, name_nodes(get_shooting))
    model.write()
    print_ground("Walk", 1.0, WALK)
    print_ground("Run", 0.7, RUN)


# ---- the chest: a box open at the top, and a lid that turns about its back edge

def write_chest():
    model = Model("chest.glb")
    root = model.add_node("Chest")
    wide, high, deep, wall = 0.80, 0.36, 0.50, 0.04
    parts = [(WOOD, 0, (0, wall / 2, 0), (wide, wall, deep)),
             (GOLD, 0, (0, 0.18, 0), (wide - 3 * wall, 0.28, deep - 3 * wall)),
             (STEEL, 0, (0, high - 0.05, deep / 2), (0.10, 0.10, 0.03))]
    for side in (-1, 1):
        parts += [(WOOD, 0, (0, high / 2, side * (deep - wall) / 2), (wide - 2 * wall, high, wall)),
                  (WOOD, 0, (side * (wide - wall) / 2, high / 2, 0), (wall, high, deep)),
                  (DARK, 0, (side * 0.27, high / 2, 0), (0.06, high - 0.01, deep + 0.02))]
    lid = [(WOOD, 0, (0, 0.06, deep / 2), (wide, 0.12, deep)),
           (STEEL, 0, (0, 0.03, deep + 0.005), (0.08, 0.06, 0.03))]
    lid += [(DARK, 0, (side * 0.27, 0.07, deep / 2), (0.06, 0.12, deep + 0.02)) for side in (-1, 1)]
    model.add_node("Box", root, mesh=model.add_mesh("Box", parts))
    hinge = model.add_node("Lid", root, translation=(0, high, -deep / 2), mesh=model.add_mesh("Lid", lid))
    model.add_motion("Open", 0.6, lambda share: {hinge: pitch(-1.95 * blend(0, 1, share) + 0.25 * max(0, share - 0.8))})
    model.write()


write_figure()
write_chest()
