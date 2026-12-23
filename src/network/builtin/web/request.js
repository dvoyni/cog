// network's requests in cog.js (architecture.md, Requests, and Quitting and suspending): request.c hands each to
// network_request_send, which sends it with fetch and answers through request.c's exports as the answer comes.

// The requests under way, by request.c's: each { request, aborting }, with the controller that stops its fetch.
const requestsUnderWay = new Map();

// The most bytes the bodies of the requests in flight with keepalive may have in all, past which a browser refuses the
// next: https://fetch.spec.whatwg.org/#http-network-or-cache-fetch.
const maxKeepaliveSize = 64 * 1024;
let keepaliveSizeInFlight = 0;

// The count headers at pointer, each the pointers of its name and its value, as fetch takes them.
function readRequestHeaders(pointer, count) {
  const pointers = new Uint32Array(memoryBytes().buffer, pointer, count * 2);
  return Array.from({ length: count }, (_, i) =>
    [readTerminatedText(pointers[i * 2]), readTerminatedText(pointers[i * 2 + 1])]);
}

// request.c's. The page may outlive the game, and a request sent with keepalive the page.
cogImports.network_request_send = (
  request, url, method, headers, headerCount, body, bodySize, timeout, hasLinger,
) => {
  const aborting = new AbortController();
  const keepalive = hasLinger && keepaliveSizeInFlight + bodySize <= maxKeepaliveSize;
  const sending = { request, aborting };
  requestsUnderWay.set(request, sending);
  if (keepalive) keepaliveSizeInFlight += bodySize;
  const running = runSending(sending, readTerminatedText(url), {
    method: readTerminatedText(method),
    headers: readRequestHeaders(headers, headerCount),
    body: bodySize > 0 ? memoryBytes().slice(body, body + bodySize) : null,
    credentials: "omit",
    cache: "no-store",
    keepalive,
    signal: aborting.signal,
  }, timeout);
  // Chromium counts a request it is told to stop a task longer than its fetch.
  if (keepalive) running.finally(() => setTimeout(() => (keepaliveSizeInFlight -= bodySize)));
};

cogImports.network_request_cancel = (request) => {
  const cancelled = requestsUnderWay.get(request);
  return cancelled !== undefined && endSending(cancelled);
};

// Copies bytes into memory from cog_web_network_alloc, which the export given them frees.
function copyForNetwork(bytes) {
  const pointer = game.exports.cog_web_network_alloc(bytes.length);
  memoryBytes().set(bytes, pointer);
  return pointer;
}

// Why the browser refused url, by error, which may name the whole of it, whose query no log should hold.
const describeBrowserError = (error, url) =>
  `the browser says no more than "${error.message.replaceAll(url, "the url")}"`;

// Takes sending off those under way and stops its fetch, which is nothing to one that has ended. False where the game
// is not to hear of it: it cancelled the request, or has stopped.
function endSending(sending) {
  if (requestsUnderWay.get(sending.request) !== sending) return false;
  requestsUnderWay.delete(sending.request);
  sending.aborting.abort();
  return !gameStopped;
}

const isUnderWay = (sending) => requestsUnderWay.get(sending.request) === sending && !gameStopped;

// Adds bytes to the answer's body; false once no more of it is to be taken.
const addToAnswer = (sending, bytes) =>
  game.exports.cog_web_network_request_add_answer(sending.request, copyForNetwork(bytes), bytes.length);

function failSending(sending, why) {
  if (!endSending(sending)) return;
  const reason = utf8Encoder.encode(why);
  game.exports.cog_web_network_request_fail(sending.request, copyForNetwork(reason), reason.length);
}

// Sends url with options and hands the answer over piece by piece, so that one past its limit is stopped as it comes.
// The browser's calls alone are tried: what the game throws, a trap, is not the request's failure.
async function runSending(sending, url, options, timeout) {
  const milliseconds = Math.round(timeout * 1000);
  const timer = setTimeout(() => failSending(sending, `timed out after ${milliseconds} ms`), milliseconds);
  const ask = async (asking) => {
    try {
      return await asking();
    } catch (error) {
      failSending(sending, describeBrowserError(error, url));
      return null;
    }
  };
  const response = await ask(() => fetch(url, options));
  const reader = response?.body?.getReader();
  let piece = response && (reader ? await ask(() => reader.read()) : { done: true });
  // Null once it has failed. An end while a piece was awaited, by a timeout, a cancel or the game's, ends it too.
  while (piece && !piece.done && isUnderWay(sending) && addToAnswer(sending, piece.value))
    piece = await ask(() => reader.read());
  clearTimeout(timer);
  if (piece && endSending(sending)) game.exports.cog_web_network_request_finish(sending.request, response.status);
}
