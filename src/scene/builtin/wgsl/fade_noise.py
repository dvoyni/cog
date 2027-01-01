"""Writes the blue noise of fade.wgsl, beside this file, into it: python3 fade_noise.py. The same bytes each run.

Void and cluster (Ulichney, 1993) over a square that repeats: each pixel has a rank, and those under any rank lie as
evenly as they can. The weights are whole numbers, so that no machine rounds them otherwise.
"""

import math
import pathlib
import random
import re

SIZE = 32
COUNT = SIZE * SIZE
LEVELS = 128
SIGMA = 1.5


def make_weights():
    """How much a pixel weighs on one x and y away, by y * SIZE + x, around the edges."""
    near = [min(i, SIZE - i) for i in range(SIZE)]
    return [round(math.exp(-(x * x + y * y) / (2 * SIGMA * SIGMA)) * 2**30) for y in near for x in near]


class Pattern:
    """Which pixels are on, and how crowded each pixel is by them."""

    def __init__(self, weights):
        self.weights = weights
        self.is_on = [False] * COUNT
        self.crowding = [0] * COUNT

    def turn(self, pixel, is_on):
        self.is_on[pixel] = is_on
        sign = 1 if is_on else -1
        at_x, at_y = pixel % SIZE, pixel // SIZE
        for i in range(COUNT):
            away = (i // SIZE - at_y) % SIZE * SIZE + (i % SIZE - at_x) % SIZE
            self.crowding[i] += sign * self.weights[away]

    def find_tightest(self):
        return max((i for i in range(COUNT) if self.is_on[i]), key=self.crowding.__getitem__)

    def find_emptiest(self):
        return min((i for i in range(COUNT) if not self.is_on[i]), key=self.crowding.__getitem__)


def make_ranks():
    weights = make_weights()
    first = random.Random(1).sample(range(COUNT), COUNT // 10)

    # Spread evenly: the tightest goes to the emptiest place, until that is its own.
    pattern = Pattern(weights)
    for pixel in first:
        pattern.turn(pixel, True)
    while True:
        tightest = pattern.find_tightest()
        pattern.turn(tightest, False)
        emptiest = pattern.find_emptiest()
        pattern.turn(emptiest, True)
        if emptiest == tightest:
            break

    ranks = [0] * COUNT
    shrinking = Pattern(weights)
    for pixel in range(COUNT):
        if pattern.is_on[pixel]:
            shrinking.turn(pixel, True)
    for rank in reversed(range(len(first))):
        tightest = shrinking.find_tightest()
        shrinking.turn(tightest, False)
        ranks[tightest] = rank
    for rank in range(len(first), COUNT):
        emptiest = pattern.find_emptiest()
        pattern.turn(emptiest, True)
        ranks[emptiest] = rank
    return ranks


def main():
    numbers = [rank * LEVELS // COUNT for rank in make_ranks()]
    words = [sum(numbers[i + j] << (8 * j) for j in range(4)) for i in range(0, COUNT, 4)]
    rows = [",".join(f"0x{word:x}" for word in words[i : i + 8]) for i in range(0, len(words), 8)]
    table = "array<u32, 256>(\n" + ",\n".join(rows) + ");"
    path = pathlib.Path(__file__).with_name("fade.wgsl")
    text, count = re.subn(r"array<u32, 256>\(.*?\);", table, path.read_text(), flags=re.DOTALL)
    assert count == 1
    path.write_text(text)


main()
