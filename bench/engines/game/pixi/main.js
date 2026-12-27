// The small game in PixiJS: a Sprite for each tile, person and particle, the tiles in a render group of their own, as its
// docs have what stays still, and a person's in a Container, ordered by zIndex; the HUD of Sprites and BitmapTexts. PixiJS
// has neither tilemap nor emitters of its own. The renderer is made by itself and the extensions left out, as PixiJS'
// custom builds are (renderer.*.js).
import "pixi.js/graphics";
import "pixi.js/text-bitmap";
import { Container, Sprite } from "pixi.js";
import { makePuff, makeSpark, PUFFS, SPARKS, stepParticle } from "../game.js";
import { cut, loadImage, run } from "./stage.js";

const particles = await loadImage("particles.png");
const images = [cut(particles, 0, 0, 16, 16), cut(particles, 16, 0, 16, 16)];

function addParticles(parent, person, count, image, tint, blendMode, make) {
  const group = parent.addChild(new Container({ blendMode }));
  return Array.from({ length: count }, (_, n) => {
    const sprite = group.addChild(new Sprite({ texture: image, anchor: 0.5, tint }));
    return { sprite, at: make(person, n / count) };
  });
}

run({
  // The person's sprite goes between its smoke and its sparks.
  add(place, person, body) {
    const puffs = addParticles(place, person, PUFFS, images[0], 0xccccd9, "normal", makePuff);
    place.addChild(body);
    const sparks = addParticles(place, person, SPARKS, images[1], 0xff9933, "add", makeSpark);
    for (const { sprite } of sparks) sprite.scale.set(0.5);
    return { puffs, sparks };
  },
  step({ puffs, sparks }, person) {
    for (const { sprite, at } of puffs) {
      stepParticle(at, person, makePuff);
      sprite.position.set(at.x, at.y);
      sprite.scale.set(1 + at.age);
      sprite.alpha = 0.6 * (1 - at.age);
    }
    for (const { sprite, at } of sparks) {
      stepParticle(at, person, makeSpark);
      sprite.position.set(at.x, at.y);
      sprite.alpha = 1 - at.age;
    }
  },
});
