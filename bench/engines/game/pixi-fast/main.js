// The small game in PixiJS with a ParticleContainer for each person's smoke and one for its sparks, whose blend mode adds
// them; the rest is ../pixi's.
import "pixi.js/graphics";
import "pixi.js/particle-container";
import "pixi.js/text-bitmap";
import { Particle, ParticleContainer, Rectangle } from "pixi.js";
import { COLUMNS, makePuff, makeSpark, PUFFS, ROWS, SPARKS, stepParticle, TILE } from "../game.js";
import { cut, loadImage, run } from "../pixi/stage.js";

const source = await loadImage("particles.png");
const images = [cut(source, 0, 0, 16, 16), cut(source, 16, 0, 16, 16)];
const boundsArea = new Rectangle(0, 0, COLUMNS * TILE, ROWS * TILE);

function addParticles(place, person, count, texture, tint, scale, blendMode, make) {
  const particles = place.addChild(
    new ParticleContainer({
      texture,
      blendMode,
      boundsArea,
      dynamicProperties: { position: true, vertex: true, rotation: false, uvs: false, color: true },
    }),
  );
  return Array.from({ length: count }, (_, n) => {
    const particle = new Particle({ texture, anchorX: 0.5, anchorY: 0.5, scaleX: scale, scaleY: scale, tint });
    particles.addParticle(particle);
    return { particle, at: make(person, n / count) };
  });
}

run({
  add(place, person, body) {
    const puffs = addParticles(place, person, PUFFS, images[0], 0xccccd9, 1, "normal", makePuff);
    place.addChild(body);
    return { puffs, sparks: addParticles(place, person, SPARKS, images[1], 0xff9933, 0.5, "add", makeSpark) };
  },
  step({ puffs, sparks }, person) {
    for (const { particle, at } of puffs) {
      stepParticle(at, person, makePuff);
      particle.x = at.x;
      particle.y = at.y;
      particle.scaleX = particle.scaleY = 1 + at.age;
      particle.alpha = 0.6 * (1 - at.age);
    }
    for (const { particle, at } of sparks) {
      stepParticle(at, person, makeSpark);
      particle.x = at.x;
      particle.y = at.y;
      particle.alpha = 1 - at.age;
    }
  },
});
