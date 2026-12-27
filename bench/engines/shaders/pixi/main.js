// Shaders in PixiJS: a Mesh for each sprite in one Container, with a Shader of its own for its moment, a uniform, and a
// geometry for each image. The renderer is made by itself and the extensions left out, as
// PixiJS' custom builds are; which one is the build's (renderer.*.js).
import { Container, GlProgram, GpuProgram, ImageSource, Mesh, MeshGeometry, Shader } from "pixi.js";
import "pixi.js/mesh";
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
const geometries = Array.from({ length: 16 }, (_, i) => {
  const u = (i % 4) / 4, v = (i >> 2) / 4, size = 16 / 1024;
  return new MeshGeometry({
    positions: new Float32Array([-8, -8, 8, -8, 8, 8, -8, 8]),
    uvs: new Float32Array([u, v, u + size, v, u + size, v + size, u, v + size]),
    indices: new Uint32Array([0, 1, 2, 0, 2, 3]),
  });
});
const glProgram = GlProgram.from({ vertex, fragment });
const gpuProgram = GpuProgram.from({
  vertex: { source: wgsl, entryPoint: "mainVertex" },
  fragment: { source: wgsl, entryPoint: "mainFragment" },
});
const stage = new Container();
const sprites = [];

function resize(wanted) {
  while (sprites.length > wanted) {
    const { sprite, shader } = sprites.pop();
    sprite.destroy();
    shader.destroy();
  }
  for (let i = sprites.length; i < wanted; i++) {
    const shader = new Shader({
      glProgram,
      gpuProgram,
      resources: { uTexture: source, uSampler: source.style, dissolve: { uMoment: { value: 0, type: "f32" } } },
    });
    const sprite = new Mesh({ geometry: geometries[i % 16], shader });
    sprite.position.set(random() * WIDTH, random() * HEIGHT);
    const moving = { sprite, shader, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    sprite.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    sprite.scale.set(0.5 + random());
    sprite.tint = [0.4 + 0.6 * random(), 0.4 + 0.6 * random(), 0.4 + 0.6 * random()];
    moving.moment = random();
    stage.addChild(sprite);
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
    s.moment = (s.moment + STEP / 2) % 1;
    s.shader.resources.dissolve.uniforms.uMoment = s.moment;
  }
  renderer.render({ container: stage });
  requestAnimationFrame(draw);
}
draw();
