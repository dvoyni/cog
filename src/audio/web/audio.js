// audio's part of cog.js: the WebAudio nodes of the web's mix, which audio's web/mix.c makes and changes from the main
// thread, by the number each make gives (architecture.md, Audio). One AudioContext holds them all: a bus is a gain node
// into its parent's, the master's into the context's output, and a voice a buffer source of its sound's frames into a
// gain node into its bus's. Each node's gain fades linearly in amplitude and holds with the rest of its fade while the
// node is held; a held voice's source stops, and a new one starts where it stopped once the voice goes on, since a
// buffer source cannot pause.

const audio = { context: null, nodes: new Map(), nextNode: 1 };

// A node's gain at time: where its fade has reached, or where it was held.
function gainAt(node, time) {
  if (node.held || time >= node.fadeEnd) return node.held ? node.fadeFrom : node.fadeTo;
  return node.fadeFrom + ((node.fadeTo - node.fadeFrom) * (time - node.fadeStart)) / (node.fadeEnd - node.fadeStart);
}

// Ramps node's gain from fadeFrom to fadeTo over the seconds left of its fade, from time.
function rampGain(node, time, secondsLeft) {
  const gain = node.gain.gain;
  gain.cancelScheduledValues(time);
  gain.setValueAtTime(node.fadeFrom, time);
  node.fadeStart = time;
  node.fadeEnd = time + secondsLeft;
  if (secondsLeft > 0) gain.linearRampToValueAtTime(node.fadeTo, node.fadeEnd);
  else gain.setValueAtTime(node.fadeTo, time);
}

// A node of the mix at volume: a bus's, or a voice's, connected to into.
function makeNode(fields, volume, into) {
  const gain = audio.context.createGain();
  gain.gain.value = volume;
  gain.connect(into);
  const fade = { fadeFrom: volume, fadeTo: volume, fadeStart: 0, fadeEnd: 0, secondsLeft: 0 };
  const node = { gain, held: false, ...fade, ...fields };
  const number = audio.nextNode++;
  audio.nodes.set(number, node);
  return number;
}

// The node a bus's number names, the context's output for 0.
function busInput(number) {
  return number ? audio.nodes.get(number).gain : audio.context.destination;
}

// Where a voice's source reads now, in seconds of its sound.
function voicePlace(voice, time) {
  const place = voice.place + (time - voice.placeTime) * voice.rate;
  return voice.loop ? place % voice.buffer.duration : Math.min(place, voice.buffer.duration);
}

// Starts a source of voice's sound from its place, which stops as its stop's fade ends.
function startSource(voice, time) {
  const source = audio.context.createBufferSource();
  source.buffer = voice.buffer;
  source.loop = voice.loop;
  source.playbackRate.value = voice.rate;
  source.connect(voice.gain);
  source.onended = () => {
    if (voice.source === source) voice.ended = true;
  };
  source.start(time, voice.place);
  if (voice.stopping) source.stop(Math.max(time, voice.fadeEnd));
  voice.source = source;
  voice.placeTime = time;
}

function stopSource(voice) {
  voice.source.onended = null;
  voice.source.stop();
  voice.source.disconnect();
  voice.source = null;
}

cogImports.audio_open = () => {
  if (typeof AudioContext === "undefined") return 0;
  audio.context = new AudioContext({ sampleRate: 48000 });
  return audio.context.sampleRate;
};

cogImports.audio_close = () => {
  audio.context?.close();
  audio.context = null;
  audio.nodes.clear();
};

cogImports.audio_time = () => audio.context?.currentTime ?? 0;

cogImports.audio_bus_make = (parent, volume) => {
  if (!audio.context) return 0;
  return makeNode({}, volume, busInput(parent));
};

cogImports.audio_bus_move = (bus, parent) => {
  const node = audio.nodes.get(bus);
  if (!node) return;
  node.gain.disconnect();
  node.gain.connect(busInput(parent));
};

cogImports.audio_voice_make = (bus, frames, frameCount, channels, sampleRate, volume, rate, loop, held) => {
  if (!audio.context) return 0;
  // The frames, interleaved in the game's memory, into the buffer's channels.
  const samples = new Float32Array(game.exports.memory.buffer, frames, frameCount * channels);
  const buffer = audio.context.createBuffer(channels, frameCount, sampleRate);
  for (let channel = 0; channel < channels; channel++) {
    const data = buffer.getChannelData(channel);
    for (let i = 0; i < frameCount; i++) data[i] = samples[i * channels + channel];
  }
  const fields = { buffer, rate, loop: !!loop, source: null, place: 0, placeTime: 0, stopping: false, ended: false };
  const number = makeNode(fields, volume, busInput(bus));
  const voice = audio.nodes.get(number);
  voice.held = !!held;
  if (!voice.held) startSource(voice, audio.context.currentTime);
  return number;
};

cogImports.audio_voice_set_rate = (number, rate) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  const time = audio.context.currentTime;
  if (voice.source) {
    voice.place = voicePlace(voice, time);
    voice.placeTime = time;
    voice.source.playbackRate.setValueAtTime(rate, time);
  }
  voice.rate = rate;
};

cogImports.audio_voice_stop = (number) => {
  const voice = audio.nodes.get(number);
  if (!voice) return;
  voice.stopping = true;
  if (voice.source) voice.source.stop(Math.max(audio.context.currentTime, voice.fadeEnd));
};

cogImports.audio_voice_ended = (number) => audio.nodes.get(number)?.ended ?? true;

cogImports.audio_node_fade = (number, volume, seconds) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  const time = audio.context.currentTime;
  node.fadeFrom = gainAt(node, time);
  node.fadeTo = volume;
  // A held node fades over all of seconds once it goes on.
  if (node.held) node.secondsLeft = seconds;
  else rampGain(node, time, seconds);
};

cogImports.audio_node_hold = (number, held) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  const time = audio.context.currentTime;
  if (held) {
    node.fadeFrom = gainAt(node, time);
    node.secondsLeft = Math.max(0, node.fadeEnd - time);
    node.held = true;
    node.gain.gain.cancelScheduledValues(time);
    node.gain.gain.setValueAtTime(node.fadeFrom, time);
    if (node.source) {
      node.place = voicePlace(node, time);
      stopSource(node);
    }
  } else {
    node.held = false;
    rampGain(node, time, node.secondsLeft);
    if (node.buffer) startSource(node, time);
  }
};

cogImports.audio_node_unmake = (number) => {
  const node = audio.nodes.get(number);
  if (!node) return;
  if (node.source) stopSource(node);
  node.gain.disconnect();
  audio.nodes.delete(number);
};
