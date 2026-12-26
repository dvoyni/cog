// Sprites in Phaser: an Image for each, Phaser's sprite with no animation.
const Phaser = require("./phaser.js");
const { clockFrame } = require("../../clock.js");

const WIDTH = 1920, HEIGHT = 1080, STEP = 1 / 60;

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
    sprites.push(moving);
  }
}

const game = new Phaser.Game({
  type: Phaser.WEBGL,
  width: WIDTH,
  height: HEIGHT,
  banner: false,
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
      }
    },
  },
});
