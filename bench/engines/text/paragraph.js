// The paragraphs of paragraph.h, for the engines in JavaScript.
const WORDS = (
  "the engine draws a page of text again in every frame and each line breaks where its words no longer " +
  "fit so that old river stone light under quiet morning garden window travel between mountain summer " +
  "little yellow lantern harbour winter silver branches remember distance machine number measure " +
  "carefully with from over paper letters sentence paragraph because nothing stays same for long enough " +
  "here"
).split(" ");
export const LENGTH = 500;

let state = 1;
const random = () => (state = (state * 16807) % 2147483647) / 2147483647;

// The text is head, six digits and tail; x and y are its top left, from the page's, down.
export function makeParagraph(i) {
  const channel = () => Math.floor(153 + 102 * random());
  const tint = (channel() << 16) | (channel() << 8) | channel();
  const head = `Paragraph ${String(i + 1).padStart(4, "0")} has been drawn `;
  let tail = " times.";
  while (head.length + 6 + tail.length < LENGTH - 1) tail += " " + WORDS[Math.floor(random() * 64)];
  tail = tail.slice(0, LENGTH - 1 - head.length - 6) + ".";
  const shift = (Math.floor(i / 20) % 8) * 2;
  return { head, tail, tint, x: (i % 4) * 480 + 4 + shift, y: (Math.floor(i / 4) % 5) * 216 + 4 + shift };
}

export const writeNumber = (shown) => String(shown).padStart(6, "0");

// How far up a still page stands at its nth frame.
export const pageOffset = (shown) => (shown % 200 < 100 ? shown % 200 : 200 - (shown % 200));
