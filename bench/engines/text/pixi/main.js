// Text in PixiJS: a BitmapText for each paragraph, which its docs give for text that changes often, in one Container. The
// renderer is made by itself and the extensions left out, as PixiJS' custom builds are (renderer.*.js).
import "pixi.js/graphics";
import "pixi.js/text-bitmap";
import { BitmapText, Container } from "pixi.js";
import { Renderer } from "renderer";
import { clockFrame } from "../../clock.js";
import { LENGTH, makeParagraph, pageOffset, writeNumber } from "../paragraph.js";

const renderer = new Renderer();
await renderer.init({ width: 1920, height: 1080, skipExtensionImports: true });
document.body.append(renderer.canvas);
document.fonts.add(await new FontFace("JetBrains Mono", "url(font.ttf)").load());
const style = { fontFamily: "JetBrains Mono", fontSize: 15, lineHeight: 19, wordWrap: true, wordWrapWidth: 472 };
const stage = new Container();
const page = stage.addChild(new Container());
const paragraphs = [];
let shown = 0, isStill = false;

function resize(wanted) {
  while (paragraphs.length > wanted) paragraphs.pop().text.destroy();
  for (let i = paragraphs.length; i < wanted; i++) {
    const { head, tail, tint, x, y } = makeParagraph(i);
    const text = new BitmapText({ text: `${head}000000${tail}`, style, tint, x, y });
    page.addChild(text);
    paragraphs.push({ head, tail, text });
  }
}

function draw() {
  const wanted = clockFrame(performance.now());
  if (wanted === 0) return;
  if (wanted > 0) {
    resize(Math.floor(wanted / LENGTH));
    isStill = wanted % LENGTH !== 0;
    shown = 0;
  }
  shown++;
  if (isStill) page.y = -pageOffset(shown);
  else {
    page.y = 0;
    const number = writeNumber(shown);
    for (const p of paragraphs) p.text.text = p.head + number + p.tail;
  }
  renderer.render({ container: stage });
  requestAnimationFrame(draw);
}
draw();
