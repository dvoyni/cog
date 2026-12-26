// The empty game in PixiJS: one sprite, read from sprite.png, in the middle of the window. The renderer is made by
// itself and the extensions left out, as PixiJS' custom builds are; which one is the build's (renderer.*.js).
import { Container, ImageSource, Sprite, Texture } from "pixi.js";
import { Renderer } from "renderer";

const renderer = new Renderer();
await renderer.init({ width: 1920, height: 1080, skipExtensionImports: true });
document.body.append(renderer.canvas);
const resource = await createImageBitmap(await (await fetch("sprite.png")).blob());
const sprite = new Sprite(new Texture({ source: new ImageSource({ resource }) }));
sprite.position.set(928, 508);
sprite.setSize(64);
const stage = new Container();
stage.addChild(sprite);
function draw() {
  renderer.render({ container: stage });
  requestAnimationFrame(draw);
}
draw();
