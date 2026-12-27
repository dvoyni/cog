// Effects in PixiJS: a Sprite for each glow in one Container, whose blend mode adds them, under a filter for the bloom.
// The renderer is made by itself and the extensions left out, as
// PixiJS' custom builds are; which one is the build's (renderer.*.js).
import { Container, ImageSource, Rectangle, Sprite, Texture } from "pixi.js";
import { Renderer } from "renderer";
import { clockFrame } from "../../clock.js";
import { Bloom } from "./bloom.js";

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

const renderer = new Renderer();
await renderer.init({ width: WIDTH, height: HEIGHT, skipExtensionImports: true });
document.body.append(renderer.canvas);
const resource = await createImageBitmap(await (await fetch("glow.png")).blob());
const source = new ImageSource({ resource });
const glow = new Texture({ source });
const glows = new Container({ blendMode: "add" });
const stage = new Container({ children: [glows], filters: [new Bloom()], filterArea: new Rectangle(0, 0, WIDTH, HEIGHT) });
const sprites = [];

function resize(wanted) {
  while (sprites.length > wanted) sprites.pop().sprite.destroy();
  for (let i = sprites.length; i < wanted; i++) {
    const sprite = new Sprite(glow);
    sprite.anchor.set(0.5);
    sprite.position.set(random() * WIDTH, random() * HEIGHT);
    const moving = { sprite, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    sprite.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    sprite.scale.set(0.5 + random());
    sprite.tint = [(40 / 255) * random(), (40 / 255) * random(), (40 / 255) * random()];
    glows.addChild(sprite);
    sprites.push(moving);
  }
}

function draw() {
  const wanted = clockFrame(performance.now());
  if (wanted === 0) return;
  if (wanted > 0) resize(wanted);
  for (const s of sprites) {
    const { sprite } = s;
    sprite.x += s.vx * STEP;
    sprite.y += s.vy * STEP;
    if ((sprite.x < 0 && s.vx < 0) || (sprite.x > WIDTH && s.vx > 0)) s.vx = -s.vx;
    if ((sprite.y < 0 && s.vy < 0) || (sprite.y > HEIGHT && s.vy > 0)) s.vy = -s.vy;
    sprite.rotation += s.spin * STEP;
  }
  renderer.render({ container: stage });
  requestAnimationFrame(draw);
}
draw();
