// Shaders in Phaser: an Image for each sprite, batched by a render node of the game's, Phaser's own of quads with a shader
// addition. A node's uniforms hold for a whole batch, so the moment is the image's second tint, which its first has no use for.
const Phaser = require("./phaser.js");
const { clockFrame } = require("../../clock.js");

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

// The images stand every 256 pixels of the 1024, from the texture's top, which is v = 1: a fragment's place on its own, in
// pixels.
class Dissolve extends Phaser.Renderer.WebGL.RenderNodes.BatchHandlerQuad {
  constructor(manager) {
    super(manager, { name: "Dissolve" });
    const { programManager } = this;
    programManager.addAddition({
      name: "Dissolve",
      additions: {
        fragmentHeader: `
float hash(vec2 c) { return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715)))); }
float noise(vec2 p) {
  p *= 0.4;
  vec2 c = floor(p), f = p - c;
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
         mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}
vec4 dissolve(vec4 color) {
  float moment = outTintEffect.r;
  float n = noise(fract(vec2(outTexCoord.x, 1.0 - outTexCoord.y) * 4.0) * 256.0);
  float edge = 1.0 - smoothstep(moment, moment + 0.15, n);
  return vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(moment, n);
}`,
        fragmentProcess: "fragColor = dissolve(fragColor);",
      },
    }, programManager.getAdditionIndex("Tint"));
  }
}

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;
const sprites = [];

function resize(scene, wanted) {
  while (sprites.length > wanted) sprites.pop().image.destroy();
  for (let i = sprites.length; i < wanted; i++) {
    const image = scene.add.image(random() * WIDTH, random() * HEIGHT, "sprites", i % 16);
    const moving = { image, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    image.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    image.setScale(0.5 + random());
    const channel = () => Math.round(102 + 153 * random());
    image.setTint((channel() << 16) | (channel() << 8) | channel());
    moving.moment = random();
    image.setRenderNodeRole("BatchHandler", "Dissolve");
    sprites.push(moving);
  }
}

const game = new Phaser.Game({
  type: Phaser.WEBGL,
  width: WIDTH,
  height: HEIGHT,
  banner: false,
  render: { renderNodes: { Dissolve } },
  scene: {
    preload() {
      this.load.spritesheet("sprites", "sprites.png", { frameWidth: 16, frameHeight: 16, spacing: 240 });
    },
    update() {
      const wanted = clockFrame(performance.now());
      if (wanted === 0) return game.loop.stop();
      if (wanted > 0) resize(this, wanted);
      for (const s of sprites) {
        const { image } = s;
        image.x += s.vx * STEP;
        image.y += s.vy * STEP;
        if ((image.x < 0 && s.vx < 0) || (image.x > WIDTH && s.vx > 0)) s.vx = -s.vx;
        if ((image.y < 0 && s.vy < 0) || (image.y > HEIGHT && s.vy > 0)) s.vy = -s.vy;
        image.rotation += s.spin * STEP;
        s.moment = (s.moment + STEP / 2) % 1;
        image.setTint2(Math.floor(s.moment * 255) * 0x010101);
      }
    },
  },
});
