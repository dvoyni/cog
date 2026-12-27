// Shaders in PixiJS by its fast way: a Particle for each sprite in one ParticleContainer with a shader of the game's, the
// moment the particle's alpha, which the sprites have no other use for. The renderer is made by itself and the extensions
// left out, as PixiJS' custom builds are; which one is the build's (renderer.*.js).
import {
  Color, GlProgram, GpuProgram, ImageSource, Matrix, Particle, ParticleContainer, Rectangle, Shader, Texture, TextureStyle,
} from "pixi.js";
import "pixi.js/particle-container";
import { Renderer } from "renderer";
import { clockFrame } from "../../clock.js";
import { fragment, vertex, wgsl } from "./dissolve.js";

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

const renderer = new Renderer();
await renderer.init({ width: WIDTH, height: HEIGHT, skipExtensionImports: true });
document.body.append(renderer.canvas);
const resource = await createImageBitmap(await (await fetch("sprites.png")).blob());
const source = new ImageSource({ resource });
const images = Array.from({ length: 16 }, (_, i) =>
  new Texture({ source, frame: new Rectangle((i % 4) * 256, (i >> 2) * 256, 16, 16) }));
// The resources PixiJS sets for each container, as its own shader of particles has them.
const shader = new Shader({
  glProgram: GlProgram.from({ vertex, fragment }),
  gpuProgram: GpuProgram.from({
    vertex: { source: wgsl, entryPoint: "mainVertex" },
    fragment: { source: wgsl, entryPoint: "mainFragment" },
  }),
  resources: {
    uTexture: Texture.WHITE.source,
    uSampler: new TextureStyle({}),
    uniforms: {
      uTranslationMatrix: { value: new Matrix(), type: "mat3x3<f32>" },
      uColor: { value: new Color(0xffffff), type: "vec4<f32>" },
      uRound: { value: 1, type: "f32" },
      uResolution: { value: [0, 0], type: "vec2<f32>" },
    },
  },
});
// What the game changes in every frame, and no more.
const stage = new ParticleContainer({
  texture: images[0],
  shader,
  boundsArea: new Rectangle(0, 0, WIDTH, HEIGHT),
  dynamicProperties: { position: true, rotation: true, vertex: false, uvs: false, color: true },
});
const sprites = [];

function resize(wanted) {
  if (wanted < sprites.length) {
    stage.removeParticles(wanted, sprites.length);
    sprites.length = wanted;
  }
  for (let i = sprites.length; i < wanted; i++) {
    const sprite = new Particle({ texture: images[i % 16], anchorX: 0.5, anchorY: 0.5, x: random() * WIDTH, y: random() * HEIGHT });
    const moving = { sprite, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    sprite.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    sprite.scaleX = sprite.scaleY = 0.5 + random();
    const channel = () => Math.round(102 + 153 * random());
    sprite.tint = (channel() << 16) | (channel() << 8) | channel();
    moving.moment = random();
    stage.particleChildren.push(sprite);
    sprites.push(moving);
  }
  stage.update();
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
    s.moment = (s.moment + STEP / 2) % 1;
    sprite.alpha = s.moment;
  }
  renderer.render({ container: stage });
  requestAnimationFrame(draw);
}
draw();
