// Effects in Phaser: an Image for each glow with the blend mode ADD, and a filter of the game's on the camera for the bloom.
const Phaser = require("./phaser.js");
const { clockFrame } = require("../../clock.js");

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

const nameOf = (pass) => `Bloom${pass}`;

// A render node for one pass of the bloom: a fragment shader over the whole of what it is given.
const passNode = (pass, body) => class extends Phaser.Renderer.WebGL.RenderNodes.BaseFilterShader {
  constructor(manager) {
    super(nameOf(pass), manager, null, `
#pragma phaserTemplate(shaderName)
precision highp float;
uniform sampler2D uMainSampler;
uniform sampler2D uBlurred;
varying vec2 outTexCoord;
#pragma phaserTemplate(fragmentHeader)
void main() {${body}}`);
  }
};

const blur = (texel) => `
  vec4 sum = vec4(0.0);
  for (int i = -8; i <= 8; i++)
    sum += exp(float(-i * i) / 32.0) * vec4(texture2D(uMainSampler, outTexCoord + float(i) * ${texel}).rgb, 1.0);
  gl_FragColor = vec4(sum.rgb / sum.a, 1.0);`;
const Threshold = passNode("Threshold", "gl_FragColor = vec4(max(texture2D(uMainSampler, outTexCoord).rgb - 0.5, 0.0), 1.0);");
const Across = passNode("Across", blur(`vec2(${1 / (WIDTH / 2)}, 0.0)`));
const Down = passNode("Down", blur(`vec2(0.0, ${1 / (HEIGHT / 2)})`));
class Add extends passNode("Add", `
  gl_FragColor = vec4(texture2D(uMainSampler, outTexCoord).rgb + texture2D(uBlurred, outTexCoord).rgb, 1.0);`) {
  setupTextures(controller, textures) {
    textures[1] = controller.blurred;
  }
  setupUniforms() {
    this.programManager.setUniform("uBlurred", 1);
  }
}

// The filter's own node: the passes one after another, the first three into contexts of half the size. A pass lets its
// input go, and the last needs the scene again.
class Bloom extends Phaser.Renderer.WebGL.RenderNodes.BaseFilter {
  constructor(manager) {
    super("Bloom", manager);
  }
  run(controller, input, output, padding) {
    const { manager } = this, pool = manager.renderer.drawingContextPool, none = new Phaser.Geom.Rectangle();
    const runPass = (pass, from, to, around) => manager.getNode(nameOf(pass)).run(controller, from, to, around);
    this.onRunBegin(output);
    input.lock(this);
    let half = input;
    for (const pass of ["Threshold", "Across", "Down"]) half = runPass(pass, half, pool.get(WIDTH / 2, HEIGHT / 2), none);
    input.unlock(this);
    controller.blurred = half.texture;
    const done = runPass("Add", input, output, padding);
    half.release();
    this.onRunEnd(done);
    return done;
  }
}

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;
const sprites = [];

function resize(scene, wanted) {
  while (sprites.length > wanted) sprites.pop().image.destroy();
  for (let i = sprites.length; i < wanted; i++) {
    const image = scene.add.image(random() * WIDTH, random() * HEIGHT, "glow");
    image.setBlendMode(Phaser.BlendModes.ADD);
    const moving = { image, vx: random() * 400 - 200, vy: random() * 400 - 200 };
    image.rotation = random() * 2 * Math.PI;
    moving.spin = random() * 6 - 3;
    image.setScale(0.5 + random());
    const channel = () => Math.round(40 * random());
    image.setTint((channel() << 16) | (channel() << 8) | channel());
    sprites.push(moving);
  }
}

const game = new Phaser.Game({
  type: Phaser.WEBGL,
  width: WIDTH,
  height: HEIGHT,
  banner: false,
  render: { renderNodes: { Bloom, BloomThreshold: Threshold, BloomAcross: Across, BloomDown: Down, BloomAdd: Add } },
  scene: {
    preload() {
      this.load.image("glow", "glow.png");
    },
    create() {
      const camera = this.cameras.main;
      camera.setBackgroundColor("#000000"); // opaque, as Phaser's ADD, which multiplies by what alpha is there, needs
      camera.filters.external.add(new Phaser.Filters.Controller(camera, "Bloom"));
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
      }
    },
  },
});
