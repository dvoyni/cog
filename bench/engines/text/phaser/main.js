// Text in Phaser: a BitmapText for each paragraph, which its docs give for text that changes often, in a fixed-width font
// made from one picture of its characters, as RetroFont does.
const Phaser = require("./phaser.js");
const { clockFrame } = require("../../clock.js");
const { LENGTH, makeParagraph, pageOffset, writeNumber } = require("../paragraph.js");

const paragraphs = [];
let page, shown = 0, isStill = false;

function resize(scene, wanted) {
  while (paragraphs.length > wanted) paragraphs.pop().text.destroy();
  for (let i = paragraphs.length; i < wanted; i++) {
    const { head, tail, tint, x, y } = makeParagraph(i);
    // A character wider than elsewhere, since Phaser counts the space a line ends in.
    const text = scene.add.bitmapText(x, y, "font", `${head}000000${tail}`).setMaxWidth(481).setTint(tint);
    page.add(text);
    paragraphs.push({ head, tail, text });
  }
}

const game = new Phaser.Game({
  type: Phaser.WEBGL,
  width: 1920,
  height: 1080,
  banner: false,
  scene: {
    preload() {
      this.load.image("font", "font.png");
    },
    create() {
      const chars = Array.from({ length: 95 }, (_, i) => String.fromCharCode(32 + i)).join("");
      this.cache.bitmapFont.add("font", Phaser.GameObjects.RetroFont.Parse(this, { image: "font", width: 9, height: 19, chars, charsPerRow: 19 }));
      page = this.add.container();
    },
    update() {
      const wanted = clockFrame(performance.now());
      if (wanted === 0) return game.loop.stop();
      if (wanted > 0) {
        resize(this, Math.floor(wanted / LENGTH));
        isStill = wanted % LENGTH !== 0;
        shown = 0;
      }
      shown++;
      if (isStill) page.y = -pageOffset(shown);
      else {
        page.y = 0;
        const number = writeNumber(shown);
        for (const p of paragraphs) p.text.setText(p.head + number + p.tail);
      }
    },
  },
});
