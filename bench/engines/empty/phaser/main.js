// The empty game in Phaser: one sprite, read from sprite.png, in the middle of the window.
const Phaser = require("./phaser.js");

new Phaser.Game({
  type: Phaser.WEBGL,
  width: 1920,
  height: 1080,
  banner: false,
  scene: {
    preload() { this.load.image("sprite", "sprite.png"); },
    create() { this.add.image(960, 540, "sprite").setScale(4); },
  },
});
