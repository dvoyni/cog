// The decoders' sounds in cog.js: whole files decoded by the browser, for src/decoder/web/sound.c (architecture.md,
// Decoders). decodeAudioData decodes a file off the main thread, at the mix's rate. Its AudioBuffer is kept by decode.js,
// and audio's mix plays it from there.

const decoderSoundRate = 48000;

// What decodes files, made at the first.
let decoderSoundContext = null;

// Sets the checksum of the Ogg page that bytes begins with, of size bytes: a CRC of 0x04c11db7 over it with none.
function writePageChecksum(bytes, size) {
  const view = new DataView(bytes.buffer);
  view.setUint32(22, 0);
  let checksum = 0;
  for (let i = 0; i < size; i++) {
    checksum ^= bytes[i] << 24;
    for (let bit = 0; bit < 8; bit++) checksum = (checksum << 1) ^ (checksum < 0 ? 0x04c11db7 : 0);
  }
  view.setInt32(22, checksum, true);
}

// Decodes a copy of the file, since the browser cannot decode a view of the game's memory.
async function decodeSound(bytes) {
  decoderSoundContext ??= new OfflineAudioContext(1, 1, decoderSoundRate);
  let gain = 1;
  // An Ogg Opus's first page holds its OpusHead alone, whose size is the byte before it.
  if (String.fromCharCode(...bytes.subarray(28, 36)) === "OpusHead") {
    gain = takeOpusGain(bytes, 28);
    if (gain !== 1) writePageChecksum(bytes, 28 + bytes[27]);
  }
  const sound = await decoderSoundContext.decodeAudioData(bytes.buffer);
  if (gain !== 1) {
    for (let channel = 0; channel < sound.numberOfChannels; channel++) {
      const samples = sound.getChannelData(channel);
      for (let i = 0; i < samples.length; i++) samples[i] *= gain;
    }
  }
  return sound;
}

cogImports.decoder_sound_start = (file, size) =>
  keepDecode(decodeSound(memoryBytes().slice(file, file + size)), (sound) => [sound.length, sound.numberOfChannels]);

// Copies a decoded sound's samples to pointer, its channels interleaved.
cogImports.decoder_sound_read = (number, pointer) => {
  const sound = decoderDecodes.get(number).decoded;
  const channels = sound.numberOfChannels;
  const samples = new Float32Array(memoryBytes().buffer, pointer, sound.length * channels);
  for (let channel = 0; channel < channels; channel++)
    sound.getChannelData(channel).forEach((sample, i) => (samples[i * channels + channel] = sample));
};
