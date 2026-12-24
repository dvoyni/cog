// The decoders' images in cog.js: files decoded by the browser, for src/decoder/web/image.c (architecture.md, Decoders).
// createImageBitmap decodes a file off the main thread, taking its pixels as stored, with no premultiplied alpha and no
// colour space applied, as the native decoders do, but turned by a JPEG's EXIF orientation, which they ignore. Its bitmap
// is kept by decode.js.

cogImports.decoder_image_start = (file, size, type) => {
  const blob = new Blob([memoryBytes().subarray(file, file + size)], { type: readTerminatedText(type) });
  const options = { premultiplyAlpha: "none", colorSpaceConversion: "none" };
  return keepDecode(createImageBitmap(blob, options), (bitmap) => [bitmap.width, bitmap.height]);
};

// The most pixels read back at once, through a canvas no larger, since browsers limit a canvas's area.
const decoderReadArea = 1 << 20;

// Copies an image's pixels to pointer as straight RGBA8, through a 2D canvas, which keeps them with premultiplied
// alpha: alpha comes back exact, and the colours of nearly transparent pixels rounded.
cogImports.decoder_image_read = (number, pointer, why, whySize) => {
  const bitmap = decoderDecodes.get(number).decoded;
  try {
    const { width, height } = bitmap;
    const rows = Math.min(height, Math.max(1, Math.floor(decoderReadArea / width)));
    const context = new OffscreenCanvas(width, rows).getContext("2d", { willReadFrequently: true });
    // Each draw replaces what the one before it left.
    context.globalCompositeOperation = "copy";
    for (let y = 0; y < height; y += rows) {
      context.drawImage(bitmap, 0, -y);
      const read = context.getImageData(0, 0, width, Math.min(rows, height - y));
      memoryBytes().set(read.data, pointer + y * width * 4);
    }
    return true;
  } catch (error) {
    writeSystemText(rejection(error), why, whySize);
    return false;
  }
};
