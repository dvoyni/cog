// Phaser with the parts the scene uses, as its custom builds are made.
require("polyfills/requestVideoFrame");
const CONST = require("const");
const Extend = require("utils/object/Extend");

module.exports = Extend(false, {
  Cameras: { Scene2D: require("cameras/2d") },
  Events: require("events/index"),
  Game: require("core/Game"),
  GameObjects: {
    DisplayList: require("gameobjects/DisplayList"),
    UpdateList: require("gameobjects/UpdateList"),
    Image: require("gameobjects/image/Image"),
    Factories: { Image: require("gameobjects/image/ImageFactory") },
  },
  Renderer: { WebGL: { RenderNodes: { BatchHandlerQuad: require("renderer/webgl/renderNodes/BatchHandlerQuad") } } },
  Loader: { FileTypes: { SpriteSheetFile: require("loader/filetypes/SpriteSheetFile") }, LoaderPlugin: require("loader/LoaderPlugin") },
}, CONST);
