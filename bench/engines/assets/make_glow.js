// node make_glow.js: draws glow.png, the picture of the Effects scene: 256 by 256, white, its alpha a soft round glow
// that falls to nothing at its edges.
const fs = require("fs");
const path = require("path");
const { encodePng } = require("./png.js");

const SIDE = 256;
const pixels = Buffer.alloc(SIDE * SIDE * 4, 255);
for (let y = 0; y < SIDE; y++)
  for (let x = 0; x < SIDE; x++) {
    const distance = Math.hypot(x + 0.5 - SIDE / 2, y + 0.5 - SIDE / 2) / (SIDE / 2);
    pixels[(y * SIDE + x) * 4 + 3] = Math.round(255 * Math.max(0, 1 - distance * distance) ** 2);
  }
fs.writeFileSync(path.join(__dirname, "glow.png"), encodePng(SIDE, pixels));
