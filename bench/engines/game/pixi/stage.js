// What both of PixiJS' ways share: the map, the people and the HUD.
import { BitmapText, Container, ImageSource, Rectangle, Sprite, Texture } from "pixi.js";
import { Renderer } from "renderer";
import { clockFrame } from "../../clock.js";
import {
  above,
  BAR_COLORS,
  barLevel,
  cameraX,
  cameraY,
  CHANGING_LABELS,
  COLUMNS,
  ground,
  LABELS,
  makePerson,
  placeLabel,
  placeSlot,
  ROWS,
  SLOTS,
  stepPerson,
  TILE,
  WORDS_COLOR,
  writeLabel,
} from "../game.js";

export const loadImage = async (name) =>
  new ImageSource({ resource: await createImageBitmap(await (await fetch(name)).blob()) });
export const cut = (source, x, y, width, height) => new Texture({ source, frame: new Rectangle(x, y, width, height) });

function createMap(source) {
  const images = Array.from({ length: 12 }, (_, i) => cut(source, 0, i * TILE, TILE, TILE));
  const map = new Container({ isRenderGroup: true });
  for (const layer of [ground, above])
    for (let row = 0; row < ROWS; row++)
      for (let column = 0; column < COLUMNS; column++)
        map.addChild(new Sprite({ texture: images[layer[row][column]], x: column * TILE, y: row * TILE }));
  return map;
}

function createHud(source) {
  const hud = new Container(),
    fills = [],
    labels = [];
  const bar = cut(source, 0, 0, 256, 20),
    fill = cut(source, 0, 24, 256, 20),
    slot = cut(source, 0, 48, 48, 48);
  const items = Array.from({ length: 8 }, (_, i) => cut(source, i * 32, 96, 32, 32));
  BAR_COLORS.forEach((tint, i) => {
    hud.addChild(new Sprite({ texture: bar, x: 16, y: 16 + i * 28 }));
    fills.push(hud.addChild(new Sprite({ texture: fill, tint, x: 16, y: 16 + i * 28 })));
  });
  for (let i = 0; i < SLOTS; i++) {
    const { x, y } = placeSlot(i);
    hud.addChild(new Sprite({ texture: slot, x, y }), new Sprite({ texture: items[i % 8], x: x + 8, y: y + 8 }));
  }
  const style = { fontFamily: "JetBrains Mono", fontSize: 15 };
  for (let i = 0; i < LABELS; i++)
    labels.push(
      hud.addChild(new BitmapText({ text: writeLabel(i, 0, 0), style, tint: WORDS_COLOR, ...placeLabel(i) })),
    );
  return { hud, fills, labels };
}

// Runs the game, its particles by ways.add, which puts a person's sprite and its particles into the person's Container,
// and ways.step, which moves them.
export async function run(ways) {
  const renderer = new Renderer();
  await renderer.init({ width: 1920, height: 1080, skipExtensionImports: true });
  document.body.append(renderer.canvas);
  document.fonts.add(await new FontFace("JetBrains Mono", "url(font.ttf)").load());
  const looks = await Promise.all([0, 1, 2, 3].map((i) => loadImage(`people${i}.png`)));
  const frames = looks.map((source) =>
    Array.from({ length: 32 }, (_, i) => cut(source, (i % 8) * 32, (i >> 3) * 32, 32, 32)),
  );
  const world = new Container({ isRenderGroup: true }),
    crowd = new Container({ sortableChildren: true });
  world.addChild(createMap(await loadImage("tiles.png")), crowd);
  const { hud, fills, labels } = createHud(await loadImage("hud.png"));
  const stage = new Container({ children: [world, hud] });
  const people = [];
  let shown = 0;

  function resize(wanted) {
    while (people.length > wanted) people.pop().place.destroy({ children: true });
    for (let i = people.length; i < wanted; i++) {
      const person = makePerson(i),
        place = crowd.addChild(new Container());
      const body = new Sprite({ anchor: 0.5 });
      people.push({ person, place, body, own: ways.add(place, person, body) });
    }
    labels[6].text = writeLabel(6, shown, wanted);
  }

  function draw() {
    const wanted = clockFrame(performance.now());
    if (wanted === 0) return;
    if (wanted > 0) resize(wanted);
    shown++;
    for (const { person, place, body, own } of people) {
      stepPerson(person);
      body.position.set(person.x, person.y);
      body.texture = frames[person.look][person.direction * 8 + Math.floor(person.walked)];
      place.zIndex = person.y;
      ways.step(own, person);
    }
    world.position.set(-cameraX(shown), -cameraY(shown));
    fills.forEach((fill, i) => (fill.width = Math.round(256 * barLevel(i, shown))));
    for (let i = 0; i < CHANGING_LABELS; i++) labels[i].text = writeLabel(i, shown, people.length);
    renderer.render({ container: stage });
    requestAnimationFrame(draw);
  }
  draw();
}
