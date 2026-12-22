// gfx's images in cog.js: PNG and JPEG files decoded by the browser, and copied into textures on the GPU, for
// src/gfx/builtin/web/image.c (architecture.md, External libraries). createImageBitmap decodes a file off the main
// thread, taking its pixels as stored, with no premultiplied alpha and no colour space applied, as stb_image does
// natively; what it decoded stays here, under the decode's id, until released, and copyExternalImageToTexture, which
// webgpu.h has no call for, copies rectangles of it into a texture.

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

cogImports.gfx_image_release = (id) => {
  const entry = gfxImages.get(id);
  gfxImages.delete(id);
  entry.released = true;
  entry.bitmap?.close();
};

cogImports.gfx_image_copy = (queue, texture, id, x, y, width, height, layer, toX, toY, why, whySize) => {
  try {
    objectOf(queue).copyExternalImageToTexture(
      { source: gfxImages.get(id).bitmap, origin: { x, y } },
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
