// node make_sprites.js: draws sprites.png, the atlas of the Sprites scene: 1024 by 1024, clear but for 16 images of 16 by
// 16, one at the top left of each cell of a 4 by 4 grid. Each is a white shape with a grey inside and soft edges, so that
// its tint colours it and its edges blend.
const fs = require("fs");
const path = require("path");
const zlib = require("zlib");

const SIDE = 1024, CELL = 256, IMAGE = 16, SAMPLES = 4;

// The distance of a point to image n's outline, below 0 inside; x and y from its centre, in pixels.
function distance(n, x, y) {
  const angle = Math.atan2(y, x), length = Math.hypot(x, y);
  if (n === 0) return length - 7;
  if (n === 1) return Math.max(Math.abs(x), Math.abs(y)) - 6;
  if (n === 2) return Math.abs(x) + Math.abs(y) - 7.5;
  if (n === 3) return Math.abs(length - 5) - 2;
  // Stars, flowers and polygons of 3 to 8 points.
  const points = 3 + ((n - 4) % 6), depth = n < 10 ? 0.25 : -0.12;
  return length - 6.5 * (1 - depth + depth * Math.cos(points * angle));
}

const pixels = Buffer.alloc(SIDE * SIDE * 4);
for (let n = 0; n < 16; n++)
  for (let y = 0; y < IMAGE; y++)
    for (let x = 0; x < IMAGE; x++) {
      let inside = 0, light = 0;
      for (let s = 0; s < SAMPLES * SAMPLES; s++) {
        const d = distance(n, x + ((s % SAMPLES) + 0.5) / SAMPLES - 8, y + (Math.floor(s / SAMPLES) + 0.5) / SAMPLES - 8);
        if (d < 0) {
          inside++;
          light += d > -1.5 ? 255 : 170;
        }
      }
      const at = (((n >> 2) * CELL + y) * SIDE + (n % 4) * CELL + x) * 4;
      const grey = inside ? Math.round(light / inside) : 255;
      pixels.set([grey, grey, grey, Math.round((inside * 255) / (SAMPLES * SAMPLES))], at);
    }

const crcTable = Array.from({ length: 256 }, (_, n) => {
  for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1;
  return n >>> 0;
});
function chunk(type, data) {
  const body = Buffer.concat([Buffer.from(type), data]);
  let crc = 0xffffffff;
  for (const byte of body) crc = crcTable[(crc ^ byte) & 255] ^ (crc >>> 8);
  const out = Buffer.alloc(body.length + 8);
  out.writeUInt32BE(data.length, 0);
  body.copy(out, 4);
  out.writeUInt32BE((crc ^ 0xffffffff) >>> 0, body.length + 4);
  return out;
}
const header = Buffer.alloc(13);
header.writeUInt32BE(SIDE, 0);
header.writeUInt32BE(SIDE, 4);
header.set([8, 6, 0, 0, 0], 8);
const rows = Buffer.alloc(SIDE * (SIDE * 4 + 1));
for (let y = 0; y < SIDE; y++) pixels.copy(rows, y * (SIDE * 4 + 1) + 1, y * SIDE * 4, (y + 1) * SIDE * 4);
const signature = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
fs.writeFileSync(path.join(__dirname, "sprites.png"), Buffer.concat([
  signature, chunk("IHDR", header), chunk("IDAT", zlib.deflateSync(rows, { level: 9 })), chunk("IEND", Buffer.alloc(0)),
]));
