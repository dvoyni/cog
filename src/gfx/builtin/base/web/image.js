// gfx's images in cog.js: PNG and JPEG files decoded by the browser, for src/gfx/builtin/base/web/image.c
// (architecture.md, External libraries). createImageBitmap decodes a file off the main thread, taking its pixels as
// stored, with no premultiplied alpha and no colour space applied, as stb_image does natively; what it decoded stays
// here, under the decode's id, until released, and is copied into the game's memory only where gfx asks for its pixels.

// Each decode by id: settled once its decodePromise has, with its bitmap or the browser's reason; released when gfx
// has let it go, its bitmap then closed as soon as it has one.
const gfxImages = new Map();
let gfxLastImage = 0;

// A decode's answer to image.c, its cog_gfx_image_state.
const gfxImageDecoding = 0, gfxImageDecoded = 1, gfxImageFailed = 2;

cogImports.gfx_image_decode = (file, size, jpeg) => {
  const id = ++gfxLastImage;
  const entry = { settled: false, released: false, bitmap: null, reason: "", decodePromise: null };
  gfxImages.set(id, entry);
  const blob = new Blob([memoryBytes().subarray(file, file + size)], { type: jpeg ? "image/jpeg" : "image/png" });
  entry.decodePromise = createImageBitmap(blob, { premultiplyAlpha: "none", colorSpaceConversion: "none" }).then(
    (bitmap) => {
      entry.settled = true;
      entry.bitmap = bitmap;
      if (entry.released) bitmap.close();
    },
    (error) => {
      entry.settled = true;
      entry.reason = rejection(error);
    },
  );
  return id;
};

cogImports.gfx_image_wait = makeSuspendingImport((id) => gfxImages.get(id).decodePromise);

cogImports.gfx_image_poll = (id, size, why, whySize) => {
  const entry = gfxImages.get(id);
  if (!entry.settled) return gfxImageDecoding;
  if (entry.bitmap) {
    memoryView().setInt32(size, entry.bitmap.width, true);
    memoryView().setInt32(size + 4, entry.bitmap.height, true);
    return gfxImageDecoded;
  }
  writeSystemText(entry.reason, why, whySize);
  return gfxImageFailed;
};

// The most pixels read back at once, through a canvas no larger, since browsers limit a canvas's area.
const gfxImageReadArea = 1 << 20;

// Copies an image's pixels to pointer as straight RGBA8, through a 2D canvas, which keeps them with premultiplied
// alpha: alpha comes back exact, and the colours of nearly transparent pixels rounded.
cogImports.gfx_image_read = (id, pointer, why, whySize) => {
  const { bitmap } = gfxImages.get(id);
  try {
    const { width, height } = bitmap;
    const rows = Math.min(height, Math.max(1, Math.floor(gfxImageReadArea / width)));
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

cogImports.gfx_image_release = (id) => {
  const entry = gfxImages.get(id);
  gfxImages.delete(id);
  entry.released = true;
  entry.bitmap?.close();
};
