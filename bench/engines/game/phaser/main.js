// The small game in Phaser: a Tilemap of two layers, an Image for each person between two ParticleEmitters that follow
// it, ordered by depth, and the HUD of Images and BitmapTexts that scroll with nothing.
const Phaser = require("./phaser.js");
const { clockFrame } = require("../../clock.js");
const {
  above,
  BAR_COLORS,
  barLevel,
  cameraX,
  cameraY,
  CHANGING_LABELS,
  ground,
  LABELS,
  makePerson,
  placeLabel,
  placeSlot,
  SLOTS,
  stepPerson,
  TILE,
  WORDS_COLOR,
  writeLabel,
} = require("../game.js");

const HUD_DEPTH = 10000;
const people = [],
  fills = [],
  labels = [];
let shown = 0;

const PUFFS = {
  frame: 0,
  lifespan: 1000,
  frequency: 50,
  maxAliveParticles: 20,
  x: { min: -6, max: 6 },
  speedX: { min: -10, max: 10 },
  speedY: { min: -40, max: -20 },
  scale: { start: 1, end: 2 },
  alpha: { start: 0.6, end: 0 },
  tint: 0xccccd9,
};
const SPARKS = {
  frame: 1,
  lifespan: 1000,
  frequency: 50,
  maxAliveParticles: 20,
  x: { min: -8, max: 8 },
  speed: { min: 20, max: 80 },
  scale: 0.5,
  alpha: { start: 1, end: 0 },
  tint: 0xff9933,
  blendMode: "ADD",
};

function createMap(scene) {
  [ground, above].forEach((data, i) => {
    const map = scene.make.tilemap({ data, tileWidth: TILE, tileHeight: TILE });
    map.createLayer(0, map.addTilesetImage("tiles"), 0, 0).setDepth(i - 2);
  });
}

function createHud(scene) {
  const texture = scene.textures.get("hud");
  texture.add("bar", 0, 0, 0, 256, 20);
  texture.add("fill", 0, 0, 24, 256, 20);
  texture.add("slot", 0, 0, 48, 48, 48);
  for (let i = 0; i < 8; i++) texture.add(`item${i}`, 0, i * 32, 96, 32, 32);
  const add = (frame, x, y) => scene.add.image(x, y, "hud", frame).setOrigin(0).setScrollFactor(0).setDepth(HUD_DEPTH);
  BAR_COLORS.forEach((tint, i) => {
    add("bar", 16, 16 + i * 28);
    fills.push(add("fill", 16, 16 + i * 28).setTint(tint));
  });
  for (let i = 0; i < SLOTS; i++) {
    const { x, y } = placeSlot(i);
    add("slot", x, y);
    add(`item${i % 8}`, x + 8, y + 8);
  }
  const chars = Array.from({ length: 95 }, (_, i) => String.fromCharCode(32 + i)).join("");
  scene.cache.bitmapFont.add(
    "font",
    Phaser.GameObjects.RetroFont.Parse(scene, { image: "font", width: 9, height: 19, chars, charsPerRow: 19 }),
  );
  for (let i = 0; i < LABELS; i++) {
    const { x, y } = placeLabel(i);
    labels.push(
      scene.add
        .bitmapText(x, y, "font", writeLabel(i, 0, 0))
        .setTint(WORDS_COLOR)
        .setScrollFactor(0)
        .setDepth(HUD_DEPTH),
    );
  }
}

function resize(scene, wanted) {
  while (people.length > wanted) {
    const { puffs, image, sparks } = people.pop();
    for (const object of [puffs, image, sparks]) object.destroy();
  }
  for (let i = people.length; i < wanted; i++) {
    const person = makePerson(i);
    const puffs = scene.add.particles(0, 0, "particles", PUFFS);
    const image = scene.add.image(person.x, person.y, `people${person.look}`);
    const sparks = scene.add.particles(0, 0, "particles", SPARKS);
    puffs.startFollow(image, 0, 12);
    sparks.startFollow(image, 0, -4);
    people.push({ person, puffs, image, sparks });
  }
  labels[6].setText(writeLabel(6, shown, wanted));
}

const game = new Phaser.Game({
  type: Phaser.WEBGL,
  width: 1920,
  height: 1080,
  banner: false,
  scene: {
    preload() {
      this.load.image("tiles", "tiles.png");
      for (let i = 0; i < 4; i++)
        this.load.spritesheet(`people${i}`, `people${i}.png`, { frameWidth: 32, frameHeight: 32 });
      this.load.spritesheet("particles", "particles.png", { frameWidth: 16, frameHeight: 16 });
      this.load.image("hud", "hud.png");
      this.load.image("font", "font.png");
    },
    create() {
      createMap(this);
      createHud(this);
    },
    update() {
      const wanted = clockFrame(performance.now());
      if (wanted === 0) return game.loop.stop();
      if (wanted > 0) resize(this, wanted);
      shown++;
      for (const { person, puffs, image, sparks } of people) {
        stepPerson(person);
        image.setPosition(person.x, person.y);
        image.setFrame(person.direction * 8 + Math.floor(person.walked));
        // Of one depth each draws after those made before it, so a person's three stay together, in order.
        puffs.setDepth(person.y);
        image.setDepth(person.y);
        sparks.setDepth(person.y);
      }
      this.cameras.main.setScroll(cameraX(shown), cameraY(shown));
      fills.forEach((fill, i) => fill.setCrop(0, 0, Math.round(256 * barLevel(i, shown)), 20));
      for (let i = 0; i < CHANGING_LABELS; i++) labels[i].setText(writeLabel(i, shown, people.length));
    },
  },
});
