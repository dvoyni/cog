// network's WebSockets in cog.js (architecture.md, WebSockets, and Quitting and suspending), each the browser's own:
// websocket.c opens it with network_websocket_open, and hears of it through its exports.

// The WebSockets the game has, by websocket.c's: each { websocket, socket, maxUnread, sentAtOpen }, with the browser's
// socket and the messages to send as it opens. One the game closed is here no more, and the browser alone ends it.
const websocketsHeld = new Map();

// The one of the protocol's own codes that a browser lets a page close with.
const normalCloseCode = 1000;
const droppedCloseCode = 1006;

// Keeps a byte order mark, which is part of a message.
const messageDecoder = new TextDecoder("utf-8", { ignoreBOM: true });

const isHeld = (held) => websocketsHeld.get(held.websocket) === held && !gameStopped;

// Tells the game that websocket has ended with code, and why.
function tellWebsocketEnded(websocket, code, why) {
  const reason = utf8Encoder.encode(why);
  game.exports.cog_web_network_websocket_end(websocket, code, copyForNetwork(reason), reason.length);
}

// The same for one held, which it lets go of first, since the game may close it as why is logged.
function endHeld(held, code, why) {
  if (!isHeld(held)) return;
  websocketsHeld.delete(held.websocket);
  tellWebsocketEnded(held.websocket, code, why);
}

// websocket.c's. The page may outlive the game, whose sockets the browser then has alone.
cogImports.network_websocket_open = (websocket, urlPointer, timeout, maxUnread) => {
  const url = readTerminatedText(urlPointer);
  let socket;
  try {
    socket = new WebSocket(url);
  } catch (error) {
    tellWebsocketEnded(websocket, droppedCloseCode, describeBrowserError(error, url));
    return;
  }
  // A size_t comes signed.
  const held = { websocket, socket, maxUnread: maxUnread >>> 0, sentAtOpen: [] };
  websocketsHeld.set(websocket, held);
  const milliseconds = Math.round(timeout * 1000);
  const timer = setTimeout(() => {
    socket.close();
    endHeld(held, droppedCloseCode, `timed out after ${milliseconds} ms`);
  }, milliseconds);
  socket.binaryType = "arraybuffer";
  socket.onopen = () => {
    clearTimeout(timer);
    if (isHeld(held)) {
      game.exports.cog_web_network_websocket_set_open(websocket);
      return;
    }
    for (const data of held.sentAtOpen) socket.send(data);
    socket.close(normalCloseCode);
  };
  socket.onmessage = ({ data }) => {
    if (isHeld(held) && addReceived(held, data)) return;
    socket.close(normalCloseCode);
    endHeld(held, droppedCloseCode, "");
  };
  socket.onclose = ({ code, reason }) => {
    clearTimeout(timer);
    endHeld(held, code, reason || (code === droppedCloseCode ? "the browser does not say why" : ""));
  };
};

// Adds data, a text or an ArrayBuffer, to what waits for the game; false once that is more than may wait. Of a message
// larger than that by itself, only enough to be refused is copied into the game's memory, which might not hold it.
function addReceived(held, data) {
  const isText = typeof data === "string";
  const bytes = (isText ? utf8Encoder.encode(data) : new Uint8Array(data)).subarray(0, held.maxUnread + 1);
  const copy = copyForNetwork(bytes);
  return game.exports.cog_web_network_websocket_add_received(held.websocket, copy, bytes.length, isText);
}

cogImports.network_websocket_send = (websocket, pointer, size, isText) => {
  const held = websocketsHeld.get(websocket);
  if (!held) return;
  const data = isText
    ? messageDecoder.decode(memoryBytes().subarray(pointer, pointer + size))
    : memoryBytes().slice(pointer, pointer + size);
  if (held.socket.readyState === WebSocket.CONNECTING) held.sentAtOpen.push(data);
  else held.socket.send(data);
};

// One still connecting is closed as it opens: closed now, the browser would drop it, and what was sent.
cogImports.network_websocket_close = (websocket) => {
  const held = websocketsHeld.get(websocket);
  if (!held) return false;
  websocketsHeld.delete(websocket);
  if (held.socket.readyState !== WebSocket.CONNECTING) held.socket.close(normalCloseCode);
  return true;
};

cogImports.network_websocket_count_unsent = (websocket) => websocketsHeld.get(websocket)?.socket.bufferedAmount ?? 0;
