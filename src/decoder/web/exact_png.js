// The compressed bytes of a PNG read exactly, in cog.js: unpacked by the browser's DecompressionStream, for
// src/decoder/web/exact_png.c (architecture.md, Decoders). What it gave is kept by decode.js.

// The size bytes that packed, a zlib stream, unpacks to. It copies packed before it returns.
async function unpackZlib(packed, size) {
  const reader = new Blob([packed]).stream().pipeThrough(new DecompressionStream("deflate")).getReader();
  const unpacked = new Uint8Array(size);
  let filled = 0;
  for (let read; !(read = await reader.read()).done; filled += read.value.length) {
    if (filled + read.value.length > size) throw new Error("it holds more than its header tells");
    unpacked.set(read.value, filled);
  }
  if (filled < size) throw new Error("it holds less than its header tells");
  return unpacked;
}

cogImports.decoder_unpack_start = (packed, packedSize, size) =>
  keepDecode(unpackZlib(memoryBytes().subarray(packed, packed + packedSize), size), () => []);

cogImports.decoder_unpack_read = (number, unpacked) => {
  memoryBytes().set(decoderDecodes.get(number).decoded, unpacked);
};
