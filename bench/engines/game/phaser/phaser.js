// Phaser with the parts the scene uses, as its custom builds are made.
require("polyfills/requestVideoFrame");
const CONST = require("const");
const Extend = require("utils/object/Extend");

module.exports = Extend(
  false,
  {
    Cameras: { Scene2D: require("cameras/2d") },
    Events: require("events/index"),
    Game: require("core/Game"),
    GameObjects: {
      DisplayList: require("gameobjects/DisplayList"),
      UpdateList: require("gameobjects/UpdateList"),
      BitmapText: require("gameobjects/bitmaptext/static/BitmapText"),
      Image: require("gameobjects/image/Image"),
      Particles: require("gameobjects/particles/ParticleEmitter"),
      RetroFont: require("gameobjects/bitmaptext/RetroFont"),
      Factories: {
        BitmapText: require("gameobjects/bitmaptext/static/BitmapTextFactory"),
        Image: require("gameobjects/image/ImageFactory"),
        Particles: require("gameobjects/particles/ParticleEmitterFactory"),
      },
      Creators: { Tilemap: require("tilemaps/TilemapCreator") },
    },
    Loader: {
      FileTypes: {
        ImageFile: require("loader/filetypes/ImageFile"),
        SpriteSheetFile: require("loader/filetypes/SpriteSheetFile"),
      },
      LoaderPlugin: require("loader/LoaderPlugin"),
    },
  },
  CONST,
);
