// The decoders' images in cog.js: files decoded by the browser, for src/decoder/web/image.c (architecture.md, Decoders).
// createImageBitmap decodes a file off the main thread, taking its pixels as stored, with no premultiplied alpha and no
// colour space applied, as the native decoders do, but turned by a JPEG's EXIF orientation, which they ignore; what it
// decoded stays here, under the image's number, until released, and is copied into the game's memory only where the
// pixels are taken.

// How far a decode has got, its cog_decoder_answer.
const decoderBroken = 1, decoderWorking = 2, decoderDone = 3;

// Each image by number, until the game lets it go: its answer, with its bitmap once done or the browser's reason once
// broken, which its decodePromise, never rejected, has set as it settles.
const decoderImages = new Map();
let decoderLastImage = 0;

cogImports.decoder_image_start = (file, size, type) => {
  const number = ++decoderLastImage;
  const entry = { answer: decoderWorking, bitmap: null, reason: "", decodePromise: null };
  decoderImages.set(number, entry);
  const blob = new Blob([memoryBytes().subarray(file, file + size)], { type: readTerminatedText(type) });
  entry.decodePromise = createImageBitmap(blob, { premultiplyAlpha: "none", colorSpaceConversion: "none" }).then(
    (bitmap) => {
      entry.answer = decoderDone;
      entry.bitmap = bitmap;
      // Let go of meanwhile.
      if (!decoderImages.has(number)) bitmap.close();
    },
    (error) => {
      entry.answer = decoderBroken;
      entry.reason = rejection(error);
    },
  );
  return number;
};

cogImports.decoder_image_wait = makeSuspendingImport((number) => decoderImages.get(number).decodePromise);

cogImports.decoder_image_poll = (number, size, why, whySize) => {
  const entry = decoderImages.get(number);
  if (entry.answer === decoderDone) {
    memoryView().setInt32(size, entry.bitmap.width, true);
    memoryView().setInt32(size + 4, entry.bitmap.height, true);
  }
  if (entry.answer === decoderBroken) writeSystemText(entry.reason, why, whySize);
  return entry.answer;
};

// The most pixels read back at once, through a canvas no larger, since browsers limit a canvas's area.
const decoderReadArea = 1 << 20;

// Copies an image's pixels to pointer as straight RGBA8, through a 2D canvas, which keeps them with premultiplied
// alpha: alpha comes back exact, and the colours of nearly transparent pixels rounded.
cogImports.decoder_image_read = (number, pointer, why, whySize) => {
  const { bitmap } = decoderImages.get(number);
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

cogImports.decoder_image_release = (number) => {
  decoderImages.get(number).bitmap?.close();
  decoderImages.delete(number);
};
