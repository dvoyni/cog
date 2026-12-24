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
  packetChannels = []; // each packet's handed over, or 0 where its frames are not the sound's
  place = null; // of the next frame given, in all that the packets decode to
  wake = () => {}; // settles the promise last asked for

  constructor(config, gain, skipped, packetFrames) {
    this.config = config;
    this.gain = gain; // the factor its samples are given as they are read
    this.skipped = skipped; // how many of the sound's first frames are still to be left out
    this.packetFrames = packetFrames; // how many each packet decodes to, or 0 where nothing asks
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

  failUnlikeHeader() {
    this.fail("its samples are not as its header tells");
  }

  // Once it has failed, it keeps no more.
  keep(audio) {
    const { numberOfFrames, numberOfChannels, sampleRate } = audio;
    if (numberOfChannels !== this.config.numberOfChannels || sampleRate !== this.config.sampleRate) {
      this.failUnlikeHeader();
    } else if (numberOfFrames && this.reason === null) {
      this.trim(numberOfFrames, Array.from({ length: numberOfChannels }, (_, planeIndex) => {
        const samples = new Float32Array(numberOfFrames);
        audio.copyTo(samples, { planeIndex, format: "f32-planar" });
        return samples;
      }));
      this.wake();
    }
    audio.close();
  }

  // Keeps of the next frames given those that are the sound's.
  trim(frames, channels) {
    const { packetFrames } = this;
    // A browser may drop some of the first packet's by itself, as Safari does an MP3's first 529, and give as many more at
    // the end: what it dropped is what its first frames lack of a whole packet.
    this.place ??= packetFrames && (packetFrames - (frames % packetFrames)) % packetFrames;
    for (let start = 0, end; start < frames; start = end) {
      end = packetFrames ? Math.min(frames, start + packetFrames - (this.place % packetFrames)) : frames;
      // Past the last packet it is a browser's own silence.
      const kept = packetFrames ? this.packetChannels[Math.floor(this.place / packetFrames)] : channels.length;
      this.place += end - start;
      if (!kept) continue;
      // Safari mixes a packet of other channels to the stream's.
      if (kept !== channels.length) return this.failUnlikeHeader();
      const first = Math.min(end, start + this.skipped);
      this.skipped -= first - start;
      this.pieces.push(channels.map((samples) => samples.subarray(first, end)));
      this.waiting += end - first;
    }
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

cogImports.decoder_stream_start = (codecText, numberOfChannels, sampleRate, start, size, skipped, packetFrames) => {
  const config = { codec: readTerminatedText(codecText), numberOfChannels, sampleRate };
  // An MP3 has none.
  if (size) config.description = memoryBytes().slice(start, start + size);
  // Opus's is its OpusHead.
  const gain = config.codec === "opus" ? takeOpusGain(config.description, 0) : 1;
  return keepEntry(new DecoderStream(config, gain, skipped, packetFrames));
};

// One that has failed takes no more. A sound's packets need none before them told, so each is a key one, and no one reads
// their times.
cogImports.decoder_stream_feed = (number, packet, size, channels) => {
  const { decoder, packetChannels } = decoderDecodes.get(number);
  if (decoder?.state !== "configured") return;
  packetChannels.push(channels);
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
