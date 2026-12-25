// webpack's config for Phaser's custom builds: its sources in place of its bundle, and what they leave out.
const path = require("path");
const webpack = require("webpack");

module.exports = ({ entry, out, modules }) => ({
  mode: "production",
  entry,
  output: { path: out, filename: "game.js" },
  resolve: {
    modules: [path.join(modules, "phaser/src")],
    alias: { eventemitter3: path.join(modules, "eventemitter3") },
  },
  resolveLoader: { modules: [modules] },
  performance: { hints: false },
  plugins: [new webpack.DefinePlugin({
    "typeof WEBGL_RENDERER": "true",
    "typeof CANVAS_RENDERER": "false",
    "typeof FEATURE_SOUND": "false",
    "typeof WEBGL_DEBUG": "false",
    "typeof EXPERIMENTAL": "false",
    "typeof PLUGIN_CAMERA3D": "false",
    "typeof PLUGIN_FBINSTANT": "false",
  })],
});
