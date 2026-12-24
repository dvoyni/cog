// The images the browser decoded, src/decoder/web/decode.js's, copied into textures on the GPU, for
// src/gfx/builtin/web/bitmap.c (architecture.md, External libraries): copyExternalImageToTexture, which webgpu.h has no
// call for, copies rectangles of one into a texture.

cogImports.gfx_image_copy = (queue, texture, number, x, y, width, height, layer, toX, toY, why, whySize) => {
  try {
    objectOf(queue).copyExternalImageToTexture(
      { source: decoderDecodes.get(number).decoded, origin: { x, y } },
      {
        texture: objectOf(texture),
        origin: { x: toX, y: toY, z: layer },
        colorSpace: "srgb",
        premultipliedAlpha: false,
      },
      { width, height },
    );
    return true;
  } catch (error) {
    writeSystemText(rejection(error), why, whySize);
    return false;
  }
};
