// node make_font.js, with NODE_PATH where Playwright is: draws font.png, the characters 32 to 126 of JetBrains Mono at 15
// pixels an em, white, in cells of 9 by 19, 19 to a row: the picture Phaser's fixed-width font in Text is made from.
const fs = require("fs");
const path = require("path");
const { chromium } = require("playwright");

const FONT = path.join(__dirname, "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf");

(async () => {
  const browser = await chromium.launch({ executablePath: "/usr/bin/google-chrome" });
  const page = await browser.newPage();
  const picture = await page.evaluate(async (font) => {
    document.fonts.add(await new FontFace("JetBrains Mono", `url(data:font/ttf;base64,${font})`).load());
    const canvas = Object.assign(document.createElement("canvas"), { width: 19 * 9, height: 5 * 19 });
    const context = canvas.getContext("2d");
    context.font = '15px "JetBrains Mono"';
    context.fillStyle = "white";
    // The baseline where a line of 19 pixels has it: the font's 1.02 ems above it, less half of what 19 is short of 1.32.
    for (let i = 0; i < 95; i++) context.fillText(String.fromCharCode(32 + i), (i % 19) * 9, Math.floor(i / 19) * 19 + 15);
    return canvas.toDataURL("image/png").split(",")[1];
  }, fs.readFileSync(FONT).toString("base64"));
  fs.writeFileSync(path.join(__dirname, "font.png"), Buffer.from(picture, "base64"));
  await browser.close();
})();
