// The small game's rules (game.h), for the engines in JavaScript.
export const TILE = 32,
  COLUMNS = 64,
  ROWS = 38,
  PUFFS = 20,
  SPARKS = 20,
  LABELS = 20,
  SLOTS = 40,
  STEP = 1 / 60;

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

export const ground = [],
  above = [];
for (let row = 0; row < ROWS; row++) {
  ground.push([]);
  above.push([]);
  for (let column = 0; column < COLUMNS; column++) {
    ground[row].push(Math.floor(random() * 4));
    const isWall = random() < 0.08 || row === 0 || row === ROWS - 1 || column === 0 || column === COLUMNS - 1;
    above[row].push((isWall ? 8 : 4) + Math.floor(random() * 4));
  }
}
const isWallAt = (x, y) => above[Math.floor(y / TILE)][Math.floor(x / TILE)] >= 8;

export function makePerson(i) {
  let column, row;
  do {
    column = 1 + Math.floor(random() * (COLUMNS - 2));
    row = 1 + Math.floor(random() * (ROWS - 2));
  } while (above[row][column] >= 8);
  const x = column * TILE + 8 + random() * 16,
    y = row * TILE + 8 + random() * 16;
  const direction = Math.floor(random() * 4);
  return { x, y, direction, speed: 40 + 60 * random(), walked: random() * 8, look: i % 4 };
}

const DX = [0, 0, -1, 1],
  DY = [1, -1, 0, 0];
export function stepPerson(p) {
  p.x += DX[p.direction] * p.speed * STEP;
  p.y += DY[p.direction] * p.speed * STEP;
  if (isWallAt(p.x + DX[p.direction] * 14, p.y + DY[p.direction] * 14)) p.direction ^= 1;
  p.walked = (p.walked + 10 * STEP) % 8;
}

export const cameraX = (shown) => Math.round(64 + 64 * Math.sin(shown * 0.01));
export const cameraY = (shown) => Math.round(68 + 68 * Math.sin(shown * 0.013));
export const barLevel = (bar, shown) => 0.5 + 0.5 * Math.sin(shown * 0.02 + bar * 2);
export const BAR_COLORS = [0xd64040, 0x4678e0, 0xe0b240],
  WORDS_COLOR = 0xeee8d5;

export const CHANGING_LABELS = 6;
export function writeLabel(label, shown, people) {
  if (label < 3)
    return `${["Health", "Mana", "Stamina"][label]} ${String(Math.floor(100 * barLevel(label, shown))).padStart(3)}/100`;
  if (label === 3) return `Frame ${String(shown).padStart(6, "0")}`;
  if (label === 4) return `Camera ${String(cameraX(shown)).padStart(3)}, ${String(cameraY(shown)).padStart(3)}`;
  if (label === 5) return `Gold ${String(1000 + Math.floor(shown / 10)).padStart(5, "0")}`;
  if (label === 6) return `People ${people}`;
  return ["Level 7 ranger", "Find the old lantern", "Inventory"][label - 7] ?? String((label - 9) % 10);
}
export function placeLabel(label) {
  if (label < 3) return { x: 24, y: 16 + label * 28 };
  if (label < 9) return { x: 1700, y: 16 + (label - 3) * 22 };
  return label === 9 ? { x: 702, y: 838 } : { x: 702 + (label - 10) * 52 + 5, y: 861 };
}
export const placeSlot = (slot) => ({ x: 702 + (slot % 10) * 52, y: 860 + Math.floor(slot / 10) * 52 });

// The particles, for an engine that has none of its own.
export function makePuff(p, age) {
  return {
    x: p.x + Math.random() * 12 - 6,
    y: p.y + 12,
    vx: Math.random() * 20 - 10,
    vy: -20 - Math.random() * 20,
    age,
  };
}
export function makeSpark(p, age) {
  const angle = Math.random() * 2 * Math.PI,
    speed = 20 + Math.random() * 60;
  return { x: p.x + Math.random() * 16 - 8, y: p.y - 4, vx: Math.cos(angle) * speed, vy: Math.sin(angle) * speed, age };
}
export function stepParticle(q, p, make) {
  q.age += STEP;
  if (q.age >= 1) Object.assign(q, make(p, q.age - 1));
  q.x += q.vx * STEP;
  q.y += q.vy * STEP;
}
