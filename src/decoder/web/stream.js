// The decoders' streams in cog.js: sounds decoded packet by packet by WebCodecs' AudioDecoder, for
// src/decoder/web/stream.c (architecture.md, Decoders). Each is kept by decode.js as a decode whose answer changes as it
// goes: done while frames wait to be read, and once it has given its last.

class DecoderStream {
  decoded = this; // what decode.js closes as it lets go
  reason = null; // why it failed, once it has: the frames before are still read
  hasEnded = false;
  pieces = []; // the frames that wait to be read, each piece its channels' samples
  pieceStart = 0; // where the first piece's frames not read yet begin
  waiting = 0; // how many frames wait
  wake = () => {}; // settles the promise last asked for

  constructor(config, gain) {
    this.config = config;
    this.gain = gain; // the factor its samples are given as they are read
    // A page that is no secure context has no AudioDecoder.
    try {
      this.decoder = new AudioDecoder({ output: (audio) => this.keep(audio), error: (error) => this.fail(error) });
      this.decoder.ondequeue = () => this.wake();
      this.decoder.configure(config);
    } catch (error) {
      this.fail(error);
    }
  }

  get answer() {
    if (this.waiting) return decoderDone;
    if (this.reason !== null) return decoderBroken;
    return this.hasEnded ? decoderDone : decoderWorking;
  }

  get size() {
    return [this.waiting, this.decoder?.decodeQueueSize ?? 0];
  }

  // Settles at once with an answer there, and otherwise as anything changes.
  get promise() {
    return new Promise((resolve) => {
      this.wake = resolve;
      if (this.answer !== decoderWorking) resolve();
    });
  }

  fail(error) {
    this.reason ??= rejection(error);
    this.wake();
  }

  keep(audio) {
    const { numberOfFrames, numberOfChannels, sampleRate } = audio;
    if (numberOfChannels !== this.config.numberOfChannels || sampleRate !== this.config.sampleRate) {
      this.fail("its samples are not as its header tells");
    } else if (numberOfFrames) {
      this.pieces.push(Array.from({ length: numberOfChannels }, (_, planeIndex) => {
        const samples = new Float32Array(numberOfFrames);
        audio.copyTo(samples, { planeIndex, format: "f32-planar" });
        return samples;
      }));
      this.waiting += numberOfFrames;
      this.wake();
    }
    audio.close();
  }

  // Moves the next frames to samples, interleaved, of those that wait.
  read(samples, frames) {
    this.waiting -= frames;
    for (let read = 0; read < frames; ) {
      const piece = this.pieces[0];
      const count = Math.min(frames - read, piece[0].length - this.pieceStart);
      piece.forEach((channel, i) => {
        for (let frame = 0; frame < count; frame++)
          samples[(read + frame) * piece.length + i] = channel[this.pieceStart + frame] * this.gain;
      });
      read += count;
      this.pieceStart += count;
      if (this.pieceStart < piece[0].length) return;
      this.pieces.shift();
      this.pieceStart = 0;
    }
  }

  close() {
    if (this.decoder && this.decoder.state !== "closed") this.decoder.close();
  }
}

cogImports.decoder_stream_start = (codecText, numberOfChannels, sampleRate, start, size) => {
  const codec = readTerminatedText(codecText), description = memoryBytes().slice(start, start + size);
  // Opus's is its OpusHead.
  const gain = codec === "opus" ? takeOpusGain(description, 0) : 1;
  return keepEntry(new DecoderStream({ codec, numberOfChannels, sampleRate, description }, gain));
};

// One that has failed takes no more. A sound's packets need none before them told, so each is a key one, and no one reads
// their times.
cogImports.decoder_stream_feed = (number, packet, size) => {
  const { decoder } = decoderDecodes.get(number);
  if (decoder?.state !== "configured") return;
  decoder.decode(new EncodedAudioChunk({ type: "key", timestamp: 0, data: memoryBytes().subarray(packet, packet + size) }));
};

cogImports.decoder_stream_end = (number) => {
  const stream = decoderDecodes.get(number);
  // It is refused where the decoder fails or closes, which tells by itself.
  stream.decoder?.flush().then(
    () => {
      stream.hasEnded = true;
      stream.wake();
    },
    () => {},
  );
};

cogImports.decoder_stream_read = (number, out, frames) => {
  const stream = decoderDecodes.get(number);
  stream.read(new Float32Array(memoryBytes().buffer, out, frames * stream.config.numberOfChannels), frames);
};
