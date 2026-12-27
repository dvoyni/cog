// Effects in PixiJS by its fast way: a Particle for each glow in one ParticleContainer, whose blend mode adds them, under
// a filter for the bloom. The renderer is made by itself and the extensions left out, as PixiJS' custom builds are; which one is the build's (renderer.*.js).
import { Container, ImageSource, Particle, ParticleContainer, Rectangle, Texture } from "pixi.js";
import "pixi.js/particle-container";
import { Renderer } from "renderer";
import { clockFrame } from "../../clock.js";
import { Bloom } from "../pixi/bloom.js";

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

const renderer = new Renderer();
await renderer.init({ width: WIDTH, height: HEIGHT, skipExtensionImports: true });
document.body.append(renderer.canvas);
const resource = await createImageBitmap(await (await fetch("glow.png")).blob());
const source = new ImageSource({ resource });
const glow = new Texture({ source });
// What the game changes in every frame, and no more.
const glows = new ParticleContainer({
  texture: glow,
  blendMode: "add",
  boundsArea: new Rectangle(0, 0, WIDTH, HEIGHT),
  dynamicProperties: { position: true, rotation: true, vertex: false, uvs: false, color: false },
});
const stage = new Container({ children: [glows], filters: [new Bloom()], filterArea: new Rectangle(0, 0, WIDTH, HEIGHT) });
const sprites = [];

function resize(wanted) {
  if (wanted < sprites.length) {
    glows.removeParticles(wanted, sprites.length);
    sprites.length = wanted;
  }
  for (let i = sprites.length; i < wanted; i++) {
    const sprite = new Particle({ texture: glow, anchorX: 0.5, anchorY: 0.5, x: random() * WIDTH, y: random() * HEIGHT });
    const moving = { sprite, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    sprite.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    sprite.scaleX = sprite.scaleY = 0.5 + random();
    const channel = () => Math.round(40 * random());
    sprite.tint = (channel() << 16) | (channel() << 8) | channel();
    glows.particleChildren.push(sprite);
    sprites.push(moving);
  }
  glows.update();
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
