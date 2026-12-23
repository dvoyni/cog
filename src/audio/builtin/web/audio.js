// audio's part of cog.js: the WebAudio nodes of the web's mix, which audio's web/mix.c makes and changes from the main
// thread, by the number each make gives, and the AudioBuffers of decoded sounds, which audio's web/sound.c decodes and
// every voice of a sound plays (architecture.md, Audio and Testing). A bus is a gain node into its parent's, the
// master's into the mix's output, and a voice a buffer source of its sound's AudioBuffer, or for a streamed sound
// an AudioWorkletNode fed by mix.c (Streamed voices, below), into a gain node, then a channel splitter with a gain node
// per side and a merger, into its bus's. The side gains are cog's, computed by web/mix.c as natively, a voice's pan by
// the pan law and a spatial voice's from the listener, so no panner node plays. A voice's gain node gives the splitter
// its sound on both sides, a mono sound's on each, or for a voice mixed to mono, a spatial one, the average of its
// sides, by WebAudio's own downmix, whose one channel the splitter's first output gives both side gains. Each node's
// gain fades linearly in amplitude and holds with the rest of its fade while the node is held; a held voice's source
// stops, and a new one starts where it stopped once the voice goes on, since a buffer source cannot pause.
//
// The mix plays live on the page's AudioContext, or, for a test with no_audio, is rendered offline: each render makes
// an OfflineAudioContext exactly as long as the frames asked for, its nodes built anew from what is kept here of each,
// its gain and fade, and a voice's place, rate, side gains, hold and stop. So a change made between two renders lands
// at the frame where the first ended, as natively, which one OfflineAudioContext suspended and resumed could not give,
// since it suspends only on 128-frame boundaries.
//
// The page's AudioContext starts suspended where the browser's autoplay rule holds, until the first input giving user
// activation, inside which next_input.js's hook resumes it; until then its time stands still, so voices started before
// it begin at that input, from their start, with their fades intact. While the app is suspended, as in a hidden tab,
// the context is suspended too, so nothing plays while frames are stopped, and it resumes with the app. While the
// paused loop holds the sound it is suspended as well, once its output, a gain node every bus plays through, has faded
// to silence, and it fades in as it goes on, so neither end clicks.
//
// Times are counted in the mix's frames: the AudioContext's time at its rate, or the frames rendered offline. A fade
// changed at frame t begins from the gain of frame t - 1, the last rendered, and its frame t + i has the gain native's
// fade gives its frame i: from + (to - from)·(i + 1)/frames.

const audio = {
  context: null, // the page's AudioContext, or the OfflineAudioContext of the render being built
  output: null, // the gain node into the page's context's output, which fades as the loop holds the sound; null offline
  outputSource: null, // what gives output its gain, and the gain node it does through (audio_hold)
  outputLevel: null,
  offline: false, // rendered by audio_render, not played
  rate: 48000, // the mix's frames a second
  originFrame: 0, // the mix's frame at the context's time 0
  framesRendered: 0, // offline: the frames rendered so far
  nodes: new Map(),
  nextNode: 1,
  appSuspended: false, // from audio_suspend to audio_resume: the context stays suspended
  waitingForInput: false, // the context waits for the first input giving user activation to start
  loopHeld: false, // the paused loop holds the sound, its fade to silence over: the context stays suspended
  holdFadeEnd: 0, // the mix's frame at which the output's last fade ends
};

// Starts the page's AudioContext, unless the app is suspended, the loop holds the sound, or it waits for its first
// input: the end of each starts it.
function resumeContext() {
  if (audio.appSuspended || audio.loopHeld || audio.waitingForInput) return;
  audio.context?.resume().catch(() => {});
}

// The mix's frame now: the next to be played or rendered.
function currentFrame() {
  return audio.offline ? audio.framesRendered : audio.context.currentTime * audio.rate;
}

// The context's time of the mix's frame.
function contextTime(frame) {
  return (frame - audio.originFrame) / audio.rate;
}

// A node's gain at frame: where its fade has reached, or where it was held.
function gainAt(node, frame) {
  if (node.held) return node.fadeFrom;
  if (frame >= node.fadeEnd) return node.fadeTo;
  if (frame <= node.fadeStart) return node.fadeFrom;
  return node.fadeFrom + ((node.fadeTo - node.fadeFrom) * (frame - node.fadeStart)) / (node.fadeEnd - node.fadeStart);
}

// Schedules node's gain node from frame on: its gain there, then the rest of its fade unless it is held. A node with no
// gain node, between offline renders, has nothing to schedule.
function scheduleGain(node, frame) {
  if (!node.gain) return;
  const gain = node.gain.gain;
  const time = contextTime(frame);
  gain.cancelScheduledValues(time);
  gain.setValueAtTime(gainAt(node, frame), time);
  if (!node.held && frame < node.fadeEnd) gain.linearRampToValueAtTime(node.fadeTo, contextTime(node.fadeEnd));
}

// The gain node of the bus the number names, the mix's output for 0: live, the one that fades.
function busInput(number) {
  return number ? audio.nodes.get(number).gain : (audio.output ?? audio.context.destination);
}

// Makes node's WebAudio nodes in the context, not yet connected to its bus: a bus's gain node, its output, or a
// voice's gain node, splitter, side gains and merger, its output.
function buildNode(node) {
  const context = audio.context;
  node.gain = context.createGain();
  node.output = node.gain;
  if (!node.sideGains) return;
  node.gain.channelCount = node.mixedToMono ? 1 : 2;
  node.gain.channelCountMode = "explicit";
  const splitter = context.createChannelSplitter(2);
  const merger = context.createChannelMerger(2);
  node.gain.connect(splitter);
  node.sideGainNodes = node.sideGains.map((value, side) => {
    const sideGainNode = context.createGain();
    sideGainNode.gain.value = value;
    splitter.connect(sideGainNode, node.mixedToMono ? 0 : side);
    sideGainNode.connect(merger, 0, side);
    return sideGainNode;
  });
  node.output = merger;
}

// Lets node's WebAudio nodes go, between offline renders or as it is unmade.
function dropNodes(node) {
  node.gain?.disconnect();
  node.output?.disconnect();
  node.gain = node.output = node.sideGainNodes = null;
}

// A node of the mix at volume, a bus's or a voice's with fields, into the bus the number into names: its number, or 0
// with no AudioContext to play on.
function makeNode(fields, volume, into) {
  if (!audio.context && !audio.offline) return 0;
  const fade = { fadeFrom: volume, fadeTo: volume, fadeStart: 0, fadeEnd: 0, framesLeft: 0 };
  const node = { gain: null, output: null, sideGainNodes: null, into, held: false, ...fade, ...fields };
  if (audio.context) {
    buildNode(node);
    node.gain.gain.value = volume;
    node.output.connect(busInput(into));
  }
  const number = audio.nextNode++;
  audio.nodes.set(number, node);
  return number;
}

// The frame of its sound a voice reads at frame, fractional between two.
function placeAt(voice, frame) {
  if (voice.held) return voice.place;
  const step = (voice.rate * voice.buffer.sampleRate) / audio.rate;
  const place = voice.place + (frame - voice.placeTime) * step;
  return voice.loop ? place % voice.buffer.length : Math.min(place, voice.buffer.length);
}

// Whether a voice has ended by frame: its stop's fade passed, or its sound played to its end without a loop, as a
// streamed voice's worklet reports live; offline, mix.c tells that from the frames it fed.
function endedBy(voice, frame) {
  if (voice.held) return false;
  if (voice.stopping && frame > voice.fadeEnd) return true;
  if (voice.stream) return voice.ended;
  return !voice.loop && placeAt(voice, frame) >= voice.buffer.length;
}

// Starts a source of voice's sound at frame from its place, which stops after its stop's fade's last frame.
function startSource(voice, frame) {
  const source = audio.context.createBufferSource();
  source.buffer = voice.buffer;
  source.loop = voice.loop;
  source.playbackRate.value = voice.rate;
  source.connect(voice.gain);
  source.onended = () => {
    if (voice.source === source) voice.ended = true;
  };
  source.start(contextTime(frame), voice.place / voice.buffer.sampleRate);
  if (voice.stopping) source.stop(contextTime(voice.fadeEnd + 1));
  voice.source = source;
  voice.placeTime = frame;
}

function stopSource(voice) {
  voice.source.onended = null;
  voice.source.stop();
  voice.source.disconnect();
  voice.source = null;
}

// Renders the mix's next frames into samples, interleaved stereo in the game's memory: every node built into a fresh
// OfflineAudioContext as it stands at the first of them.
async function renderOffline(samples, frames) {
  const start = audio.framesRendered;
  const context = new OfflineAudioContext(2, frames, audio.rate);
  const streaming = [...audio.nodes.values()].some(playsStream);
  if (streaming) await context.audioWorklet.addModule(streamProcessorUrl());
  audio.context = context;
  audio.originFrame = start;
  for (const node of audio.nodes.values()) buildNode(node);
  for (const node of audio.nodes.values()) {
    node.output.connect(busInput(node.into));
    scheduleGain(node, start);
    if (playsStream(node)) makeWorklet(node);
    if (!node.buffer || node.held) continue;
    node.place = placeAt(node, start);
    node.placeTime = start;
    if (!endedBy(node, start)) startSource(node, start);
  }
  audio.context = null;
  const buffer = await context.startRendering();
  for (const node of audio.nodes.values()) {
    dropNodes(node);
    node.source = null;
    node.worklet = null;
  }
  audio.framesRendered = start + frames;
  const out = new Float32Array(game.exports.memory.buffer, samples, frames * 2);
  const left = buffer.getChannelData(0);
  const right = buffer.getChannelData(1);
  for (let i = 0; i < frames; i++) {
    out[i * 2] = left[i];
    out[i * 2 + 1] = right[i];
  }
}

cogImports.audio_open = () => {
  if (typeof AudioContext === "undefined") return 0;
  audio.context = new AudioContext({ sampleRate: 48000 });
  audio.rate = audio.context.sampleRate;
  audio.output = new GainNode(audio.context, { gain: 0 });
  audio.output.connect(audio.context.destination);
  driveOutput(new ConstantSourceNode(audio.context), 0);
  // Where the autoplay rule holds, it opens suspended, until the first input.
  if (audio.context.state !== "running") {
    audio.waitingForInput = true;
    atNextInput("audio", () => {
      audio.waitingForInput = false;
      // Held or not, it starts inside the input, since a browser may start no context outside one.
      audio.context.resume().catch(() => {});
      if (audio.appSuspended || audio.loopHeld) audio.context.suspend();
    });
  }
  if (audio.appSuspended) audio.context.suspend();
  return audio.rate;
};

cogImports.audio_open_offline = () => {
  audio.offline = true;
  audio.rate = 48000;
  return audio.rate;
};

cogImports.audio_close = () => {
  cancelAtNextInput("audio");
  audio.waitingForInput = false;
  audio.appSuspended = false;
  audio.loopHeld = false;
  audio.holdFadeEnd = 0;
  if (!audio.offline) audio.context?.close();
  audio.context = null;
  audio.output = audio.outputSource = audio.outputLevel = null;
  audio.offline = false;
  audio.originFrame = 0;
  audio.framesRendered = 0;
  audio.nodes.clear();
  audio.streamProcessor = null;
};

// The app's suspend and resume: the page's AudioContext is suspended with it, and resumed with it unless it still
// waits for the first input or the loop holds the sound.
cogImports.audio_suspend = () => {
  audio.appSuspended = true;
  audio.context?.suspend();
};

cogImports.audio_resume = () => {
  audio.appSuspended = false;
  resumeContext();
};

// The paused loop's hold, and its end. The output's gain is what a source gives it, through a gain node of the source's
// own, which fades it out: 1 until the first hold, and after each a ramp from 0 to 1 that then stays there. The
// context is suspended once the output has faded, which the source tells, stopping with the fade.
//
// The browser's audio thread may be a buffer ahead of the time the page reads, even while suspended, and a ramp of a
// gain that reaches it late jumps to where it would have been by then, a click. A source that reaches it late plays from
// its start all the same, so the fade in is one, and a voice begun with it begins with it; and the fade out begins two
// buffers on, 20 ms at least, so that it is not late. A fade begins no sooner than the one before it ends, so a step of
// one update, shorter than the context may take to start, is heard. A context that waits for its first input has played
// nothing to fade.
cogImports.audio_hold = (held, frames) => {
  if (!audio.output) return;
  audio.loopHeld = held && audio.waitingForInput;
  if (audio.loopHeld) return;
  if (held) beginFadeOut(frames);
  else {
    beginFadeIn(frames);
    resumeContext();
  }
};

// Gives the output's gain what source gives, from the mix's frame start on.
function driveOutput(source, start) {
  audio.outputLevel = audio.context.createGain();
  source.connect(audio.outputLevel).connect(audio.output.gain);
  source.start(contextTime(start));
  audio.outputSource = source;
}

function beginFadeIn(frames) {
  const { context, rate } = audio;
  const start = Math.max(currentFrame(), audio.holdFadeEnd);
  const steady = 128; // frames at 1, looped
  const buffer = context.createBuffer(1, frames + steady, rate);
  buffer.copyToChannel(Float32Array.from({ length: frames + steady }, (_, i) => Math.min(1, (i + 1) / frames)), 0);
  const loop = { loop: true, loopStart: frames / rate, loopEnd: buffer.duration };
  // It has stopped already, unless the context was held before its first input.
  audio.outputSource.stop(contextTime(start));
  driveOutput(new AudioBufferSourceNode(context, { buffer, ...loop }), start);
  audio.holdFadeEnd = start + frames;
}

function beginFadeOut(frames) {
  const { context, outputSource } = audio;
  const lead = Math.max(0.02, 2 * context.baseLatency) * audio.rate;
  const start = Math.max(currentFrame() + lead, audio.holdFadeEnd);
  const end = start + frames;
  audio.holdFadeEnd = end;
  audio.outputLevel.gain.setValueAtTime(1, contextTime(start));
  audio.outputLevel.gain.linearRampToValueAtTime(0, contextTime(end));
  outputSource.onended = () => {
    // The mix may have closed, or gone on, since.
    if (audio.outputSource !== outputSource) return;
    audio.loopHeld = true;
    context.suspend();
  };
  outputSource.stop(contextTime(end));
}

cogImports.audio_time = () => (audio.context || audio.offline ? currentFrame() / audio.rate : 0);

// The render waits for the browser through JSPI, as cog_test_run's steps do.
cogImports.audio_render = WebAssembly.Suspending
  ? new WebAssembly.Suspending(renderOffline)
  : () => {
      throw new Error("cog.js: audio_api->test_render needs JSPI, which this browser lacks");
    };

cogImports.audio_bus_make = (parent, volume) => makeNode({}, volume, parent);

cogImports.audio_bus_move = (bus, parent) => {
  const node = audio.nodes.get(bus);
  if (!node) return;
  node.into = parent;
  if (!node.output) return;
  node.output.disconnect();
  node.output.connect(busInput(parent));
};

cogImports.audio_voice_make = (bus, buffer, volume, rate, leftGain, rightGain, mixedToMono, loop, held) => {
  if (!audio.context && !audio.offline) return 0;
  const fields = {
    buffer: sounds.buffers.get(buffer).buffer,
    rate,
    sideGains: [leftGain, rightGain],
    mixedToMono: !!mixedToMono,
    loop: !!loop,
    source: null,
    place: 0,
    placeTime: currentFrame(),
    stopping: false,
    ended: false,
  };
  const number = makeNode(fields, volume, bus);
  const voice = audio.nodes.get(number);
  voice.held = !!held;
  if (voice.gain && !voice.held) startSource(voice, currentFrame());
  return number;
};

cogImports.audio_voice_set_rate = (number, rate) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  if (voice.stream) {
    voice.pitch = rate;
    voice.worklet?.port.postMessage({ pitch: rate });
    return;
  }
  const frame = currentFrame();
  voice.place = placeAt(voice, frame);
  voice.placeTime = frame;
  voice.rate = rate;
  voice.source?.playbackRate.setValueAtTime(rate, contextTime(frame));
};

cogImports.audio_voice_set_side_gains = (number, leftGain, rightGain) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  voice.sideGains = [leftGain, rightGain];
  const time = contextTime(currentFrame());
  voice.sideGainNodes?.forEach((gainNode, side) => gainNode.gain.setValueAtTime(voice.sideGains[side], time));
};

cogImports.audio_voice_stop = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  voice.stopping = true;
  voice.source?.stop(contextTime(voice.fadeEnd + 1));
};

// Offline, a voice's end is worked out from its place, rate and stop, so that it never hangs on when the browser
// dispatches a source's ended event; a streamed voice's stop is worked out so live too, since its worklet plays on.
cogImports.audio_voice_ended = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return true;
  return audio.offline || voice.stream ? endedBy(voice, currentFrame()) : voice.ended;
};

// In seconds of its sound: a streamed voice's, live, as its worklet last told.
cogImports.audio_voice_place = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return 0;
  if (voice.stream) return voice.placePlayed / audio.rate;
  return placeAt(voice, currentFrame()) / voice.buffer.sampleRate;
};

cogImports.audio_node_fade = (number, volume, frames) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  const frame = currentFrame();
  node.fadeFrom = gainAt(node, frame - 1);
  node.fadeTo = volume;
  // A held node fades over all of its frames once it goes on.
  if (node.held) {
    node.framesLeft = frames;
    return;
  }
  node.fadeStart = frame - 1;
  node.fadeEnd = frame - 1 + frames;
  scheduleGain(node, frame);
};

cogImports.audio_node_hold = (number, held) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  const frame = currentFrame();
  node.worklet?.port.postMessage({ held: !!held });
  if (held) {
    node.fadeFrom = gainAt(node, frame - 1);
    node.framesLeft = Math.max(0, node.fadeEnd - (frame - 1));
    if (node.buffer) node.place = placeAt(node, frame);
    node.held = true;
    scheduleGain(node, frame);
    if (node.source) stopSource(node);
  } else {
    node.held = false;
    node.fadeStart = frame - 1;
    node.fadeEnd = frame - 1 + node.framesLeft;
    scheduleGain(node, frame);
    if (!node.buffer) return;
    node.placeTime = frame;
    if (node.gain) startSource(node, frame);
  }
};

cogImports.audio_node_unmake = (number) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  if (node.source) stopSource(node);
  if (node.worklet) stopWorklet(node);
  dropNodes(node);
  audio.nodes.delete(number);
};

// ---- Streamed voices: a streamed sound's voice is an AudioWorkletNode into its gain node, whose processor plays the
// frames mix.c feeds it, decoded by cog's own decoders in game.wasm and resampled to the context's rate, so formats and
// gapless loops match native (architecture.md, Audio). The single-thread build has no shared memory, so the frames
// reach the processor as messages through the node's port, as chunks, each tagged with the pitch it was resampled at:
// the processor plays them at the voice's pitch over that one, a step of exactly one frame unless it changed since,
// so the frames come out as fed. Live, it reports the frames it has played, every 4096 or so, by which mix.c keeps
// about half a second queued, and that it has played the last; offline, each render's worklet is made with the frames
// fed for it.
//
// The processor's module ships inside cog.js: its source is streamProcessor's, run in the AudioWorkletGlobalScope from
// a blob, not called here.

function streamProcessor() {
  class CogStreamProcessor extends AudioWorkletProcessor {
    constructor(options) {
      super();
      const { channels, queuedChunks, pitch, held } = options.processorOptions;
      this.channels = channels;
      this.queuedChunks = [];
      this.pitch = pitch; // the voice's now
      this.held = held;
      this.lastChunkQueued = false; // the sound's last frames have come
      this.stopped = false;
      this.place = 0; // in the first chunk's frames, fractional between two
      this.framesPlayed = 0; // of the chunks played through
      this.placePlayed = 0; // the same, each frame counted at its chunk's pitch
      this.framesUnreported = 0; // output since the last report
      for (const chunk of queuedChunks) this.queueChunk(chunk);
      this.port.onmessage = ({ data }) => {
        if (data.samples) this.queueChunk(data);
        if (data.pitch !== undefined) this.pitch = data.pitch;
        if (data.held !== undefined) this.held = data.held;
        if (data.stop) this.stopped = true;
      };
    }

    queueChunk(chunk) {
      chunk.frames = chunk.samples.length / this.channels;
      this.queuedChunks.push(chunk);
      this.lastChunkQueued ||= chunk.last;
    }

    // Lets go of the chunks played through.
    dropPlayedChunks() {
      while (this.queuedChunks.length && this.place >= this.queuedChunks[0].frames) {
        const chunk = this.queuedChunks.shift();
        this.place -= chunk.frames;
        this.framesPlayed += chunk.frames;
        this.placePlayed += chunk.frames * chunk.pitch;
      }
    }

    process(inputs, outputs) {
      if (this.stopped) return false;
      if (this.held) return true;
      const out = outputs[0];
      const length = out[0].length;
      const channels = this.channels;
      this.dropPlayedChunks();
      let chunk = this.queuedChunks[0];
      let place = this.place;
      let step = chunk && this.pitch / chunk.pitch;
      for (let i = 0; i < length && chunk; i++) {
        // The frame at the place and the one after it, which may begin the next chunk, interpolated linearly.
        const samples = chunk.samples;
        const whole = Math.floor(place);
        const t = place - whole;
        const at = whole * channels;
        const inChunk = whole + 1 < chunk.frames;
        const after = inChunk ? samples : this.queuedChunks[1]?.samples;
        const afterAt = inChunk ? at + channels : 0;
        for (let c = 0; c < channels; c++) {
          const a = samples[at + c];
          out[c][i] = t === 0 || !after ? a : a + (after[afterAt + c] - a) * t;
        }
        place += step;
        if (place >= chunk.frames) {
          this.place = place;
          this.dropPlayedChunks();
          chunk = this.queuedChunks[0];
          place = this.place;
          step = chunk && this.pitch / chunk.pitch;
        }
      }
      this.place = place;
      this.framesUnreported += length;
      const ended = this.lastChunkQueued && !this.queuedChunks.length;
      if (ended || this.framesUnreported >= 4096) {
        this.port.postMessage({
          framesPlayed: this.framesPlayed + Math.floor(this.place),
          placePlayed: this.placePlayed + this.place * (this.queuedChunks[0]?.pitch ?? 0),
          ended,
        });
        this.framesUnreported = 0;
      }
      return !ended;
    }
  }
  registerProcessor("cog-stream", CogStreamProcessor);
}

let streamProcessorBlobUrl = null;

// The processor's module, as a URL a context's audioWorklet adds.
function streamProcessorUrl() {
  streamProcessorBlobUrl ??= URL.createObjectURL(
    new Blob([`(${streamProcessor})();\n`], { type: "text/javascript" }),
  );
  return streamProcessorBlobUrl;
}

// Whether node is a streamed voice with frames to play in the render being built.
function playsStream(node) {
  return node.stream && !node.held && node.chunksUnsent.length > 0;
}

// Makes node's worklet in the context, with the frames fed to it so far, into its gain node.
function makeWorklet(node) {
  node.worklet = new AudioWorkletNode(audio.context, "cog-stream", {
    numberOfInputs: 0,
    outputChannelCount: [node.channels],
    processorOptions: {
      channels: node.channels,
      queuedChunks: node.chunksUnsent,
      pitch: node.pitch,
      held: node.held,
    },
  });
  node.chunksUnsent = [];
  node.worklet.connect(node.gain);
}

function stopWorklet(node) {
  node.worklet.port.onmessage = null;
  node.worklet.port.postMessage({ stop: true });
  node.worklet.disconnect();
  node.worklet = null;
}

// Live: makes the worklet of the streamed voice the number names, once the processor's module is added to the
// context, unless the voice is gone by then, hearing what it reports.
function startWorklet(number) {
  const context = audio.context;
  audio.streamProcessor ??= context.audioWorklet.addModule(streamProcessorUrl());
  audio.streamProcessor.then(() => {
    const node = audio.nodes.get(number);
    if (audio.context !== context || !node) return;
    makeWorklet(node);
    node.worklet.port.onmessage = ({ data }) => {
      node.framesPlayed = data.framesPlayed;
      node.placePlayed = data.placePlayed;
      if (data.ended) node.ended = true;
    };
  });
}

let warnedOfNoAudioWorklet = false;

// A page that is no secure context has no AudioWorklet, so its streamed voices end at once.
cogImports.audio_stream_make = (bus, channels, volume, pitch, leftGain, rightGain, mixedToMono, held) => {
  const missing = !audio.offline && audio.context && !audio.context.audioWorklet;
  if (missing && !warnedOfNoAudioWorklet) {
    console.warn("cog.js: this page has no AudioWorklet, being no secure context, so streamed sounds do not play");
    warnedOfNoAudioWorklet = true;
  }
  const fields = {
    stream: true,
    channels,
    pitch,
    sideGains: [leftGain, rightGain],
    mixedToMono: !!mixedToMono,
    held: !!held,
    worklet: null,
    chunksUnsent: [], // fed before its worklet was made, handed to it then
    framesFed: 0,
    framesPlayed: 0,
    placePlayed: 0, // the same, each counted at the pitch it was resampled at, so in the mix's frames of the sound
    stopping: false,
    ended: missing,
  };
  const number = makeNode(fields, volume, bus);
  if (number && !audio.offline && !missing) startWorklet(number);
  return number;
};

cogImports.audio_stream_feed = (number, samples, frames, pitch, last) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  const chunk = {
    samples: new Float32Array(game.exports.memory.buffer, samples, frames * voice.channels).slice(),
    pitch,
    last: !!last,
  };
  voice.framesFed += frames;
  if (voice.worklet) voice.worklet.port.postMessage(chunk, [chunk.samples.buffer]);
  else voice.chunksUnsent.push(chunk);
};

cogImports.audio_stream_queued = (number) => {
  const voice = audio.nodes.get(number);
  return voice ? voice.framesFed - voice.framesPlayed : 0;
};

// ---- Decoded sounds: each one's frames as an AudioBuffer, by the number audio_decode or audio_buffer_make gives, from
// 1, which outlives the mix's contexts. The browser's decodeAudioData decodes a sound's file off the main thread, at
// the mix's rate, from a copy, since it cannot decode a view of the game's memory. It leaves to cog's decoders a file
// it refuses, and one of more than 2 channels, which they mix down to 2 as natively; audio_buffer_make takes the frames
// they give.

const sounds = {
  decoder: null, // the OfflineAudioContext that decodes files, made at the first
  buffers: new Map(), // by number: { buffer, refused }, buffer null while the browser decodes it
  nextBuffer: 1,
};

cogImports.audio_decode = (file, size, sampleRate) => {
  if (typeof OfflineAudioContext === "undefined") return 0;
  sounds.decoder ??= new OfflineAudioContext(1, 1, sampleRate);
  const entry = { buffer: null, refused: false };
  sounds.decoder.decodeAudioData(game.exports.memory.buffer.slice(file, file + size)).then(
    (buffer) => {
      if (buffer.numberOfChannels > 2) entry.refused = true;
      else entry.buffer = buffer;
    },
    () => {
      entry.refused = true;
    },
  );
  const number = sounds.nextBuffer++;
  sounds.buffers.set(number, entry);
  return number;
};

cogImports.audio_decoded = (number) => {
  const entry = sounds.buffers.get(number);
  if (entry.refused) {
    sounds.buffers.delete(number);
    return -1;
  }
  return entry.buffer ? 1 : 0;
};

cogImports.audio_buffer_make = (frames, frameCount, channels, sampleRate) => {
  if (typeof AudioBuffer === "undefined") return 0;
  // The frames, interleaved in the game's memory, into the buffer's channels.
  const samples = new Float32Array(game.exports.memory.buffer, frames, frameCount * channels);
  const buffer = new AudioBuffer({ numberOfChannels: channels, length: frameCount, sampleRate });
  for (let channel = 0; channel < channels; channel++) {
    const data = buffer.getChannelData(channel);
    for (let i = 0; i < frameCount; i++) data[i] = samples[i * channels + channel];
  }
  const number = sounds.nextBuffer++;
  sounds.buffers.set(number, { buffer, refused: false });
  return number;
};

// A decode let go keeps nothing once it ends, its entry gone.
cogImports.audio_buffer_unmake = (number) => {
  sounds.buffers.delete(number);
};

cogImports.audio_buffer_count = () => sounds.buffers.size;
