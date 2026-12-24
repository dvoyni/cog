// The decoders' part of cog.js: what the browser decodes, images and sounds alike, for src/decoder/web/decode.c
// (architecture.md, Decoders). Each decode is kept here under its number until the game lets it go: what it gave stays the
// browser's, and is copied into the game's memory only where it is taken.

// How far a decode has got, its cog_decoder_answer.
const decoderBroken = 1, decoderWorking = 2, decoderDone = 3;

// Each by number: its answer, with what it decoded and two numbers telling its size once done, or the browser's reason
// once broken, which its promise, never rejected, has set as it settles. A stream's is a DecoderStream (stream.js).
const decoderDecodes = new Map();
let decoderLastDecode = 0;

function keepEntry(entry) {
  decoderDecodes.set(++decoderLastDecode, entry);
  return decoderLastDecode;
}

// Keeps what decodePromise gives, whose numbers measure tells: the decode's number.
function keepDecode(decodePromise, measure) {
  const entry = { answer: decoderWorking, decoded: null, size: null, reason: "", promise: null };
  const number = keepEntry(entry);
  entry.promise = decodePromise.then(
    (decoded) => {
      entry.answer = decoderDone;
      entry.decoded = decoded;
      entry.size = measure(decoded);
      // Let go of meanwhile.
      if (!decoderDecodes.has(number)) decoded.close?.();
    },
    (error) => {
      entry.answer = decoderBroken;
      entry.reason = rejection(error);
    },
  );
  return number;
}

// Takes out of the copy bytes the gain that the OpusHead at offset tells, in 1/256 dB: the factor to give what the browser
// decodes, since Safari ignores a gain there, and Chrome and Firefox apply it.
function takeOpusGain(bytes, offset) {
  const view = new DataView(bytes.buffer, offset + 16, 2);
  const gain = view.getInt16(0, true);
  view.setInt16(0, 0, true);
  return 10 ** (gain / 256 / 20);
}

cogImports.decoder_wait = makeSuspendingImport((number) => decoderDecodes.get(number).promise);

cogImports.decoder_poll = (number, size, why, whySize) => {
  const entry = decoderDecodes.get(number);
  entry.size?.forEach((value, i) => memoryView().setInt32(size + i * 4, value, true));
  if (entry.answer === decoderBroken) writeSystemText(entry.reason, why, whySize);
  return entry.answer;
};

// An image's bitmap is closed, since the browser would keep its pixels until it collects it, and a stream's decoder.
cogImports.decoder_release = (number) => {
  decoderDecodes.get(number).decoded?.close?.();
  decoderDecodes.delete(number);
};

cogImports.decoder_count = () => decoderDecodes.size;
