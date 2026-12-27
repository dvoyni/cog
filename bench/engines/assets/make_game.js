// node make_game.js: draws the small game's atlases into game/:
// - tiles.png, tiles of 32 by 32 one under another: 4 of grass, 4 of what lies on it, clear around, 4 of wall, and an
//   empty one, since Bevy's WebGL2 takes an array of 12 images, a multiple of 6, for cube maps and draws nothing;
// - people0.png to people3.png, a character each, frames of 32 by 32: 8 of its walk across, down, up, left and right in
//   rows;
// - particles.png, two images of 16 by 16, a puff of smoke and a spark, both white;
// - hud.png, a bar's back at 0, 0 and its fill at 0, 24, both 256 by 20, a slot of 48 by 48 at 0, 48 and 8 items of
//   32 by 32 in a row at 0, 96; and each of these by itself in hud/, for Defold, whose atlases are made of files.
const fs = require("fs");
const path = require("path");

const { encodePng } = require("./png.js");

const SAMPLES = 4,
  TAU = 2 * Math.PI;
const folder = path.join(__dirname, "game");
fs.mkdirSync(path.join(folder, "hud"), { recursive: true });

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

// Distances of a point to a shape's outline, below 0 inside.
const circle = (cx, cy, r) => (x, y) => Math.hypot(x - cx, y - cy) - r;
const ellipse = (cx, cy, rx, ry) => (x, y) => (Math.hypot((x - cx) / rx, (y - cy) / ry) - 1) * Math.min(rx, ry);
const box =
  (x0, y0, x1, y1, r = 0) =>
  (x, y) => {
    const dx = Math.max(x0 + r - x, x - x1 + r),
      dy = Math.max(y0 + r - y, y - y1 + r);
    return Math.hypot(Math.max(dx, 0), Math.max(dy, 0)) + Math.min(Math.max(dx, dy), 0) - r;
  };
const line = (x0, y0, x1, y1, r) => (x, y) => {
  const dx = x1 - x0,
    dy = y1 - y0;
  const t = Math.min(1, Math.max(0, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy)));
  return Math.hypot(x - x0 - t * dx, y - y0 - t * dy) - r;
};

// A picture, painted on in 0 to 1, its colours not multiplied by its alpha.
class Picture {
  constructor(width, height) {
    Object.assign(this, { width, height, pixels: new Float64Array(width * height * 4) });
  }
  // Paints a shape over what is there; colour is [r, g, b, a] or a function of the pixel that gives one.
  paint(distance, colour) {
    for (let y = 0; y < this.height; y++)
      for (let x = 0; x < this.width; x++) {
        let inside = 0;
        for (let s = 0; s < SAMPLES * SAMPLES; s++)
          if (distance(x + ((s % SAMPLES) + 0.5) / SAMPLES, y + (Math.floor(s / SAMPLES) + 0.5) / SAMPLES) < 0)
            inside++;
        if (!inside) continue;
        const [r, g, b, a = 1] = typeof colour === "function" ? colour(x, y) : colour;
        const at = (y * this.width + x) * 4,
          p = this.pixels,
          over = (a * inside) / (SAMPLES * SAMPLES);
        const alpha = over + p[at + 3] * (1 - over);
        [r, g, b].forEach((c, i) => (p[at + i] = alpha ? (c * over + p[at + i] * p[at + 3] * (1 - over)) / alpha : c));
        p[at + 3] = alpha;
      }
    return this;
  }
  // Copies another picture in, its top left at x, y.
  place(other, x, y) {
    for (let row = 0; row < other.height; row++)
      this.pixels.set(
        other.pixels.subarray(row * other.width * 4, (row + 1) * other.width * 4),
        ((y + row) * this.width + x) * 4,
      );
  }
  write(name) {
    const bytes = Buffer.from(Array.from(this.pixels, (c) => Math.round(255 * Math.min(1, Math.max(0, c)))));
    fs.writeFileSync(path.join(folder, name), encodePng(this.width, bytes, this.height));
  }
}
const shade = ([r, g, b], by) => [r * by, g * by, b * by];

function drawTile(n) {
  const tile = new Picture(32, 32),
    kind = n % 4;
  const speckle = Array.from({ length: 1024 }, random);
  if (n < 4) {
    tile.paint(
      () => -1,
      (x, y) => shade([0.27, 0.44 + kind * 0.008, 0.22], 0.94 + 0.12 * speckle[y * 32 + x]),
    );
    for (let i = 0; i < 5; i++) {
      const x = 3 + 26 * random(),
        y = 7 + 22 * random();
      tile.paint(line(x, y, x + 2 * random() - 1, y - 4, 0.6), [0.34, 0.54, 0.26]);
    }
  } else if (n < 8) {
    for (let i = 0; i < 4; i++) {
      const x = 5 + 22 * random(),
        y = 6 + 20 * random();
      if (kind === 0)
        for (const lean of [-3, 0, 3]) tile.paint(line(x, y + 4, x + lean, y - 4, 0.8), [0.42, 0.62, 0.28]);
      if (kind === 1) {
        for (let p = 0; p < 5; p++)
          tile.paint(circle(x + 2 * Math.cos((p * TAU) / 5), y + 2 * Math.sin((p * TAU) / 5), 1.3), [0.93, 0.86, 0.95]);
        tile.paint(circle(x, y, 1.1), [0.95, 0.76, 0.25]);
      }
      if (kind === 2)
        tile.paint(ellipse(x, y + 1, 3.4, 2.4), [0.3, 0.32, 0.3]).paint(ellipse(x, y, 3, 2), [0.58, 0.6, 0.58]);
      if (kind === 3) tile.paint(ellipse(x, y, 3.2, 1.6), [0.62, 0.42, 0.2, 0.9]);
    }
  } else {
    tile.paint(() => -1, [0.2, 0.2, 0.24]);
    for (let row = 0; row < 4; row++)
      for (let x = (row % 2) * -8; x < 32; x += 16) {
        const grey = 0.42 + 0.1 * random() + (row === 0 ? 0.1 : 0);
        tile.paint(box(x + 0.7, row * 8 + 0.7, x + 15.3, row * 8 + 7.3, 1.6), (px, py) =>
          shade([grey, grey, grey * 1.07], 0.93 + 0.14 * speckle[py * 32 + px]),
        );
      }
  }
  return tile;
}
const tiles = new Picture(32, 13 * 32);
for (let n = 0; n < 12; n++) tiles.place(drawTile(n), 0, n * 32);
tiles.write("tiles.png");

const LOOKS = [
  { coat: [0.22, 0.42, 0.72], hair: [0.35, 0.22, 0.12], legs: [0.24, 0.22, 0.3], skin: [0.95, 0.77, 0.6] },
  { coat: [0.72, 0.26, 0.24], hair: [0.86, 0.68, 0.32], legs: [0.3, 0.24, 0.2], skin: [0.88, 0.67, 0.5] },
  { coat: [0.3, 0.58, 0.36], hair: [0.13, 0.11, 0.12], legs: [0.36, 0.3, 0.22], skin: [0.6, 0.42, 0.3] },
  { coat: [0.56, 0.36, 0.68], hair: [0.75, 0.75, 0.78], legs: [0.2, 0.22, 0.28], skin: [0.97, 0.82, 0.7] },
];
function drawPerson({ coat, hair, legs, skin }, direction, frame) {
  const picture = new Picture(32, 32),
    swing = Math.sin((frame * TAU) / 8),
    rise = Math.abs(swing) * -1;
  const isSide = direction > 1,
    face = direction === 2 ? -1 : 1,
    outline = [0.1, 0.09, 0.12];
  const parts = [];
  for (const side of [-1, 1]) {
    const step = swing * side;
    parts.push([
      isSide
        ? line(16, 21, 16 + step * 4, 28, 1.6)
        : line(16 + side * 2.4, 21, 16 + side * 2.4, 28 - Math.max(0, step) * 2.5, 1.6),
      legs,
    ]);
  }
  const arm = (side) => {
    const step = -swing * side;
    return isSide
      ? line(16, 15 + rise, 16 + step * 4, 20 + rise, 1.3)
      : line(16 + side * 5, 15 + rise, 16 + side * 5.6, 19.5 + rise + step * 1.5, 1.3);
  };
  parts.push(
    [arm(-1), shade(coat, 0.8)],
    [box(isSide ? 12.6 : 11.4, 12.5 + rise, isSide ? 19.4 : 20.6, 22.5 + rise, 2.4), coat],
    [arm(1), shade(coat, 0.86)],
  );
  parts.push([circle(16, 8.4 + rise, 5), skin]);
  for (const [shape] of parts) picture.paint((x, y) => shape(x, y) - 0.9, outline);
  for (const [shape, colour] of parts) picture.paint(shape, colour);
  const head = circle(16, 8.4 + rise, 5.1);
  const under = {
    0: (x, y) => y - 6.6 - rise,
    1: (x, y) => y - 11 - rise,
    2: (x, y) => Math.min(y - 6.6 - rise, 17.5 - x),
    3: (x, y) => Math.min(y - 6.6 - rise, x - 14.5),
  }[direction];
  picture.paint((x, y) => Math.max(head(x, y), under(x, y)), hair);
  if (direction === 0) for (const side of [-1, 1]) picture.paint(circle(16 + side * 2, 9 + rise, 0.8), outline);
  if (isSide) picture.paint(circle(16 + face * 3, 9 + rise, 0.8), outline);
  return picture;
}
LOOKS.forEach((look, n) => {
  const people = new Picture(256, 128);
  for (let direction = 0; direction < 4; direction++)
    for (let frame = 0; frame < 8; frame++)
      people.place(drawPerson(look, direction, frame), frame * 32, direction * 32);
  people.write(`people${n}.png`);
});

const particles = new Picture(32, 16);
const smoke = new Picture(16, 16).paint(
  () => -1,
  (x, y) => [1, 1, 1, Math.max(0, 1 - Math.hypot(x - 7.5, y - 7.5) / 7.5) ** 1.3],
);
const spark = new Picture(16, 16).paint(
  () => -1,
  (x, y) => {
    const dx = Math.abs(x - 7.5) / 7.5,
      dy = Math.abs(y - 7.5) / 7.5;
    return [
      1,
      1,
      1,
      Math.min(1, Math.max(0, 1 - Math.sqrt(dx) - Math.sqrt(dy)) * 2 + Math.max(0, 1 - 3 * Math.hypot(dx, dy))),
    ];
  },
);
particles.place(smoke, 0, 0);
particles.place(spark, 16, 0);
particles.write("particles.png");

const GOLD = [0.95, 0.74, 0.25],
  STEEL = [0.75, 0.8, 0.86],
  WOOD = [0.5, 0.33, 0.18],
  DARK = [0.12, 0.1, 0.14];
const ITEMS = [
  (p) =>
    p
      .paint(circle(16, 19, 9), DARK)
      .paint(box(13, 4, 19, 13, 1), DARK)
      .paint(circle(16, 19, 7.6), [0.85, 0.22, 0.28])
      .paint(box(14.2, 7, 17.8, 13, 0.5), [0.8, 0.9, 0.95])
      .paint(box(13.6, 4.6, 18.4, 7.4, 1), WOOD)
      .paint(circle(13, 16, 1.6), [1, 0.75, 0.75]),
  (p) =>
    p
      .paint(line(9, 23, 26, 6, 2.8), DARK)
      .paint(line(10, 22, 26, 6, 1.7), STEEL)
      .paint(line(7, 17, 15, 25, 1.6), GOLD)
      .paint(line(5, 27, 9, 23, 1.7), WOOD),
  (p) =>
    p
      .paint(circle(16, 16, 10.5), DARK)
      .paint(circle(16, 16, 9.2), GOLD)
      .paint(circle(16, 16, 6.4), [0.8, 0.56, 0.16])
      .paint(box(14.6, 11, 17.4, 21, 1), GOLD),
  (p) =>
    p
      .paint((x, y) => Math.abs(x - 16) * 0.9 + Math.abs(y - 16) - 11, DARK)
      .paint((x, y) => Math.abs(x - 16) * 0.9 + Math.abs(y - 16) - 9.4, [0.25, 0.7, 0.85])
      .paint((x, y) => Math.max(Math.abs(x - 16) * 0.9 + Math.abs(y - 16) - 9.4, x - 16, y - 16), [0.6, 0.92, 1]),
  (p) =>
    p
      .paint(circle(10, 10, 6.4), DARK)
      .paint(line(12, 12, 26, 26, 2.6), DARK)
      .paint(circle(10, 10, 5.2), GOLD)
      .paint(circle(10, 10, 2.2), DARK)
      .paint(line(13, 13, 26, 26, 1.4), GOLD)
      .paint(line(23, 27, 26, 24, 1.3), GOLD),
  (p) =>
    p
      .paint((x, y) => Math.max(Math.abs(Math.hypot(x - 8, y - 24) - 17) - 2.4, 8 - x, y - 24), DARK)
      .paint((x, y) => Math.max(Math.abs(Math.hypot(x - 8, y - 24) - 17) - 1.3, 9 - x, y - 23), WOOD)
      .paint(line(9, 7.5, 24.5, 23, 0.7), [0.9, 0.9, 0.85]),
  (p) =>
    p
      .paint(
        (x, y) => Math.max(Math.hypot(x - 16, y - 6) - 21, Math.abs(x - 16) - 10 + Math.max(0, y - 14) * 0.7, 5 - y),
        DARK,
      )
      .paint(
        (x, y) =>
          Math.max(Math.hypot(x - 16, y - 6) - 19.4, Math.abs(x - 16) - 8.6 + Math.max(0, y - 14) * 0.7, 6.4 - y),
        [0.3, 0.42, 0.7],
      )
      .paint(box(14.6, 7, 17.4, 23), GOLD)
      .paint(box(8, 12, 24, 14.6), GOLD),
  (p) =>
    p
      .paint(box(7, 5, 25, 27, 2), DARK)
      .paint(box(8.4, 6.4, 23.6, 25.6, 1.4), [0.92, 0.85, 0.68])
      .paint(line(11, 11, 21, 11, 0.7), WOOD)
      .paint(line(11, 15, 20, 15, 0.7), WOOD)
      .paint(line(11, 19, 21, 19, 0.7), WOOD),
];
const hud = new Picture(256, 128);
const put = (name, picture, x, y) => {
  hud.place(picture, x, y);
  picture.write(`hud/${name}.png`);
};
put("bar", new Picture(256, 20).paint(box(0, 0, 256, 20, 5), [0.06, 0.06, 0.09, 0.85]), 0, 0);
put(
  "fill",
  new Picture(256, 20).paint(box(2, 2, 254, 18, 4), (x, y) => shade([1, 1, 1], y < 9 ? 1 : 0.8)),
  0,
  24,
);
put(
  "slot",
  new Picture(48, 48)
    .paint(box(0, 0, 48, 48, 6), [0.62, 0.55, 0.4, 0.95])
    .paint(box(2, 2, 46, 46, 4.5), [0.1, 0.1, 0.14, 0.85]),
  0,
  48,
);
ITEMS.forEach((draw, n) => put(`item${n}`, draw(new Picture(32, 32)), n * 32, 96));
hud.write("hud.png");
