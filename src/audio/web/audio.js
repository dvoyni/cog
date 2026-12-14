// audio's part of cog.js: the WebAudio nodes of the web's mix, which audio's web/mix.c makes and changes from the main
// thread, by the number each make gives, and the AudioBuffers of decoded sounds, which audio's web/sound.c decodes and
// every voice of a sound plays (architecture.md, Audio and Testing). A bus is a gain node into its parent's, the
// master's into the context's output, and a voice a buffer source of its sound's AudioBuffer into a gain node into its
// bus's. Each node's gain fades linearly in amplitude and holds with the rest of its fade while the node is held;
// a held voice's source stops, and a new one starts where it stopped once the voice goes on, since a buffer source
// cannot pause.
//
// The mix plays live on the page's AudioContext, or, for a test with no_audio, is rendered offline: each render makes
// an OfflineAudioContext exactly as long as the frames asked for, its nodes built anew from what is kept here of each,
// its gain and fade, and a voice's place, rate, hold and stop. So a change made between two renders lands at the frame
// where the first ended, as natively, which one OfflineAudioContext suspended and resumed could not give, since it
// suspends only on 128-frame boundaries.
//
// Times are counted in the mix's frames: the AudioContext's time at its rate, or the frames rendered offline. A fade
// changed at frame t begins from the gain of frame t - 1, the last rendered, and its frame t + i has the gain native's
// fade gives its frame i: from + (to - from)·(i + 1)/frames.

const audio = {
  context: null, // the page's AudioContext, or the OfflineAudioContext of the render being built
  offline: false, // rendered by audio_render, not played
  rate: 48000, // the mix's frames a second
  originFrame: 0, // the mix's frame at the context's time 0
  framesRendered: 0, // offline: the frames rendered so far
  nodes: new Map(),
  nextNode: 1,
};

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

// The gain node of the bus the number names, the context's output for 0.
function busInput(number) {
  return number ? audio.nodes.get(number).gain : audio.context.destination;
}

// A node of the mix at volume, a bus's or a voice's with fields, into the bus the number into names: its number, or 0
// with no AudioContext to play on.
function makeNode(fields, volume, into) {
  if (!audio.context && !audio.offline) return 0;
  const fade = { fadeFrom: volume, fadeTo: volume, fadeStart: 0, fadeEnd: 0, framesLeft: 0 };
  const node = { gain: null, into, held: false, ...fade, ...fields };
  if (audio.context) {
    node.gain = audio.context.createGain();
    node.gain.gain.value = volume;
    node.gain.connect(busInput(into));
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

// Whether a voice has ended by frame: its stop's fade passed, or its sound played to its end without a loop.
function endedBy(voice, frame) {
  if (voice.held) return false;
  if (voice.stopping && frame > voice.fadeEnd) return true;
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
  audio.context = context;
  audio.originFrame = start;
  for (const node of audio.nodes.values()) node.gain = context.createGain();
  for (const node of audio.nodes.values()) {
    node.gain.connect(busInput(node.into));
    scheduleGain(node, start);
    if (!node.buffer || node.held) continue;
    node.place = placeAt(node, start);
    node.placeTime = start;
    if (!endedBy(node, start)) startSource(node, start);
  }
  audio.context = null;
  const buffer = await context.startRendering();
  for (const node of audio.nodes.values()) {
    node.gain = null;
    node.source = null;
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
  return audio.rate;
};

cogImports.audio_open_offline = () => {
  audio.offline = true;
  audio.rate = 48000;
  return audio.rate;
};

cogImports.audio_close = () => {
  if (!audio.offline) audio.context?.close();
  audio.context = null;
  audio.offline = false;
  audio.originFrame = 0;
  audio.framesRendered = 0;
  audio.nodes.clear();
};

cogImports.audio_time = () => (audio.context || audio.offline ? currentFrame() / audio.rate : 0);

// The render waits for the browser through JSPI, as cog_test_run's steps do.
cogImports.audio_render = WebAssembly.Suspending
  ? new WebAssembly.Suspending(renderOffline)
  : () => {
      throw new Error("cog.js: cog_test_audio_render needs JSPI, which this browser lacks");
    };

cogImports.audio_bus_make = (parent, volume) => makeNode({}, volume, parent);

cogImports.audio_bus_move = (bus, parent) => {
  const node = audio.nodes.get(bus);
  if (!node) return;
  node.into = parent;
  if (!node.gain) return;
  node.gain.disconnect();
  node.gain.connect(busInput(parent));
};

cogImports.audio_voice_make = (bus, buffer, volume, rate, loop, held) => {
  if (!audio.context && !audio.offline) return 0;
  const fields = {
    buffer: sounds.buffers.get(buffer).buffer,
    rate,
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
  const frame = currentFrame();
  voice.place = placeAt(voice, frame);
  voice.placeTime = frame;
  voice.rate = rate;
  voice.source?.playbackRate.setValueAtTime(rate, contextTime(frame));
};

cogImports.audio_voice_stop = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  voice.stopping = true;
  voice.source?.stop(contextTime(voice.fadeEnd + 1));
};

// Offline, a voice's end is worked out from its place, rate and stop, so that it never hangs on when the browser
// dispatches a source's ended event.
cogImports.audio_voice_ended = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return true;
  return audio.offline ? endedBy(voice, currentFrame()) : voice.ended;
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
  node.gain?.disconnect();
  audio.nodes.delete(number);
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

cogImports.audio_decoded = (number, frameCount, channels) => {
  const entry = sounds.buffers.get(number);
  if (entry.refused) {
    sounds.buffers.delete(number);
    return -1;
  }
  if (!entry.buffer) return 0;
  const memory = new DataView(game.exports.memory.buffer);
  memory.setUint32(frameCount, entry.buffer.length, true);
  memory.setUint32(channels, entry.buffer.numberOfChannels, true);
  return 1;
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
