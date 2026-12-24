// The decoders' sounds in cog.js: whole files decoded by the browser, for src/decoder/web/sound.c (architecture.md,
// Decoders). decodeAudioData decodes a file off the main thread, at the mix's rate. Its AudioBuffer is kept by decode.js,
// and audio's mix plays it from there.

const decoderSoundRate = 48000;

// What decodes files, made at the first.
let decoderSoundContext = null;

// Decodes a copy of the file, since the browser cannot decode a view of the game's memory.
async function decodeSound(file) {
  decoderSoundContext ??= new OfflineAudioContext(1, 1, decoderSoundRate);
  return decoderSoundContext.decodeAudioData(file);
}

cogImports.decoder_sound_start = (file, size) =>
  keepDecode(decodeSound(memoryBytes().slice(file, file + size).buffer), (sound) => [sound.length, sound.numberOfChannels]);

// Copies a decoded sound's samples to pointer, its channels interleaved.
cogImports.decoder_sound_read = (number, pointer) => {
  const sound = decoderDecodes.get(number).decoded;
  const channels = sound.numberOfChannels;
  const samples = new Float32Array(memoryBytes().buffer, pointer, sound.length * channels);
  for (let channel = 0; channel < channels; channel++)
    sound.getChannelData(channel).forEach((sample, i) => (samples[i * channels + channel] = sample));
};
