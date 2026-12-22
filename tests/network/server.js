// The server every system's network tests talk to (architecture.md, Testing). It starts on localhost, runs the command
// it is given with its port in the environment, as COG_NETWORK_SERVER, and exits with the command's exit code:
//
//   node server.js <program> [<argument>...]
//
// The program is the test program, or what runs it on a device or in a browser and passes the port on. One port takes
// both http:// and https://, told apart by a connection's first byte, the latter with certificate.pem, beside this,
// which no system trusts.

"use strict";

const { spawn } = require("node:child_process");
const crypto = require("node:crypto");
const fs = require("node:fs");
const http = require("node:http");
const https = require("node:https");
const net = require("node:net");
const path = require("node:path");
const tls = require("node:tls");
const zlib = require("node:zlib");

// What happened to a request or a WebSocket under a name of its test's: each a promise, kept as it comes, with what resolves it.
const happenings = new Map();

function getHappening(what, name) {
  const key = `${what} ${name}`;
  if (!happenings.has(key)) happenings.set(key, Promise.withResolvers());
  return happenings.get(key);
}

// Notes that a request under name arrived, and its end once its connection is gone.
function note(name, response) {
  getHappening("arrived", name).resolve();
  response.on("close", () => getHappening("ended", name).resolve());
}

function answer(response, status, body, headers = {}) {
  response.writeHead(status, { "Content-Type": "text/plain", "Content-Length": Buffer.byteLength(body), ...headers });
  response.end(body);
}

// Where api.github.com answers from here, its certificate good: what tells a test of it that there is a network.
function findGithub() {
  return new Promise((resolve, reject) => {
    const socket = tls.connect({ host: "api.github.com", port: 443, servername: "api.github.com" }, () => {
      resolve(net.isIPv6(socket.remoteAddress) ? `[${socket.remoteAddress}]` : socket.remoteAddress);
      socket.destroy();
    });
    socket.on("error", reject);
  });
}

// What each address answers, by the first part of its path, given the parts after it.
const answers = {
  // What the server received: the method and the path, each header, an empty line, and the body.
  async echo(request, response) {
    const body = await request.toArray();
    const headers = Object.entries(request.headers).map(([name, value]) => `${name}: ${value}\n`);
    const head = `${request.method} ${request.url}\n${headers.join("")}\n`;
    answer(response, 200, Buffer.concat([Buffer.from(head), ...body]));
  },
  status: (request, response, status) => answer(response, Number(status), `status ${status}`),
  empty: (request, response) => response.writeHead(204).end(),
  bytes: (request, response, count) => answer(response, 200, "x".repeat(Number(count))),
  gzip(request, response) {
    const isAsked = /\bgzip\b/.test(request.headers["accept-encoding"] ?? "");
    if (!isAsked) answer(response, 406, "gzip was not asked for");
    else answer(response, 200, zlib.gzipSync("unpacked ".repeat(1000)), { "Content-Encoding": "gzip" });
  },
  // To /echo, giving a cookie on the way.
  redirect: (request, response, status) =>
    answer(response, Number(status), "moved", { Location: "/echo", "Set-Cookie": "visited=1; Path=/" }),
  loop: (request, response) => answer(response, 302, "moved", { Location: "/loop" }),
  // Half of an answer, whose length is told or whose last piece is to come, then the connection is cut.
  cut(request, response, how) {
    if (how === "sized") response.writeHead(200, { "Content-Length": 1000 });
    response.write("half", () => response.destroy());
  },
  // No answer at all, until the client gives up.
  hold: (request, response, name) => note(name, response),
  // An answer with no end.
  endless(request, response, name) {
    note(name, response);
    const piece = Buffer.alloc(1024, "x");
    const send = () => {
      while (!response.destroyed && response.write(piece)) {}
    };
    response.on("drain", send);
    send();
  },
  // Answer once the request under name has arrived, and once it has ended.
  async arrived(request, response, name) {
    await getHappening("arrived", name).promise;
    answer(response, 200, "arrived");
  },
  async ended(request, response, name) {
    await getHappening("ended", name).promise;
    answer(response, 200, "ended");
  },
  // What the WebSocket under name sent, once it is done.
  async received(request, response, name) {
    answer(response, 200, await getHappening("received", name).promise);
  },
  // GitHub's address, or 503 where it does not answer.
  github: (request, response) =>
    findGithub().then((address) => answer(response, 200, address), (error) => answer(response, 503, String(error))),
};

function handle(request, response) {
  const [name, ...parts] = new URL(request.url, "http://localhost").pathname.slice(1).split("/");
  if (Object.hasOwn(answers, name)) answers[name](request, response, ...parts);
  else answer(response, 404, "no such address");
}

// ---- WebSockets

// A WebSocket's messages, whole, and its close, as the client sends them: each frame is to be masked, and no two alike.
async function* readMessages(socket) {
  let bytes = Buffer.alloc(0);
  const pieces = socket[Symbol.asyncIterator]();
  const take = async (size) => {
    const taken = [];
    for (let left = size; left > 0; ) {
      if (!bytes.length) {
        const { value, done } = await pieces.next();
        if (done) throw new Error("dropped");
        bytes = value;
      }
      const piece = bytes.subarray(0, left);
      taken.push(piece);
      left -= piece.length;
      bytes = bytes.subarray(piece.length);
    }
    return Buffer.concat(taken);
  };
  let lastMask;
  let kind;
  let parts = [];
  for (;;) {
    const [first, second] = await take(2);
    let size = second & 0x7f;
    if (size === 126) size = (await take(2)).readUInt16BE();
    else if (size === 127) size = Number((await take(8)).readBigUInt64BE());
    const mask = await take(4);
    if (!(second & 0x80) || lastMask?.equals(mask)) throw new Error("a frame with no mask of its own");
    lastMask = mask;
    const data = await take(size);
    for (let i = 0; i < size; i++) data[i] ^= mask[i % 4];
    const opcode = first & 0x0f;
    if (opcode >= 8) {
      yield { kind: { 8: "close", 9: "ping", 10: "pong" }[opcode], data };
      if (opcode === 8) return;
      continue;
    }
    if (opcode) kind = opcode === 1 ? "text" : "binary";
    parts.push(data);
    if (!(first & 0x80)) continue;
    yield { kind, data: Buffer.concat(parts) };
    parts = [];
  }
}

// A frame of the server's: 0x81 is a whole text, 0x01 the first of one in pieces, 0x00 and 0x80 more of it and its last.
function makeFrame(first, data) {
  const payload = Buffer.from(data);
  const size = payload.length;
  let head = Buffer.from([first, size]);
  if (size > 65535) {
    head = Buffer.from([first, 127, 0, 0, 0, 0, 0, 0, 0, 0]);
    head.writeBigUInt64BE(BigInt(size), 2);
  } else if (size > 125) {
    head = Buffer.from([first, 126, size >> 8, size & 0xff]);
  }
  return Buffer.concat([head, payload]);
}

function makeClose(code, reason = "") {
  return makeFrame(0x88, Buffer.concat([Buffer.from([code >> 8, code & 0xff]), Buffer.from(reason)]));
}

// What a WebSocket under a name of its test's sent, a line each, kept for /received once its connection is gone.
async function noteMessages(socket, name) {
  const lines = [];
  try {
    for await (const { kind, data } of readMessages(socket)) {
      lines.push(kind === "close" ? `close ${data.length ? data.readUInt16BE() : "with no code"}` : `${kind} ${data}`);
      if (kind === "close") socket.end(makeFrame(0x88, data));
    }
  } catch (error) {
    lines.push(error.message);
  }
  getHappening("received", name).resolve(lines.join("\n"));
}

// What each WebSocket's address does once it is open, by the part of its path after /websocket, given those after that.
const websockets = {
  // Each message back, and the close.
  async echo(socket) {
    for await (const { kind, data } of readMessages(socket)) {
      if (kind === "close") socket.end(makeFrame(0x88, data));
      else socket.write(makeFrame(kind === "text" ? 0x81 : 0x82, data));
    }
  },
  note: noteMessages,
  // Two messages in pieces, a ping between those of the first.
  async pieces(socket) {
    const frames = [[0x01, "four"], [0x89, "hello"], [0x00, ""], [0x00, " oh "], [0x80, "four"], [0x02, "\0"], [0x80, "\x01"]];
    for (const [first, data] of frames) socket.write(makeFrame(first, data));
    for await (const _ of readMessages(socket)) {}
  },
  // A ping, then what came back for it, as text.
  async ping(socket) {
    socket.write(makeFrame(0x89, "are you there"));
    for await (const { kind, data } of readMessages(socket)) socket.write(makeFrame(0x81, `${kind} ${data}`));
  },
  // A message with the close right after it, in one write.
  async close(socket, code, reason) {
    const close = code === "none" ? makeFrame(0x88, "") : makeClose(Number(code), reason);
    socket.write(Buffer.concat([makeFrame(0x81, "the last word"), close]));
    for await (const _ of readMessages(socket)) {}
    socket.end();
  },
  // A message, then the connection is cut.
  drop: (socket) => socket.end(makeFrame(0x81, "the last word")),
  // Text that is not UTF-8. What comes back is noted.
  badtext(socket, name) {
    socket.write(makeFrame(0x81, Buffer.from([0x61, 0xff])));
    return noteMessages(socket, name);
  },
};

function openWebsocket(request, socket, head) {
  socket.on("error", () => {}); // cut by the client
  const [first, name, ...parts] = new URL(request.url, "http://localhost").pathname.slice(1).split("/");
  if (first === "hold") return; // no answer at all, until the client gives up
  if (first !== "websocket" || !Object.hasOwn(websockets, name)) {
    socket.end("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n");
    return;
  }
  const key = `${request.headers["sec-websocket-key"]}258EAFA5-E914-47DA-95CA-C5AB0DC85B11`;
  const accept = crypto.createHash("sha1").update(key).digest("base64");
  socket.setNoDelay(true);
  socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
  if (head.length) socket.unshift(head);
  // One that breaks the protocol, or drops, ends its connection.
  Promise.resolve(websockets[name](socket, ...parts)).catch(() => socket.destroy());
}

// A proxy whose every host is this machine: what is asked for goes there under a name that is nobody's.
function connectThrough(request, socket) {
  const target = net.connect(Number(request.url.split(":").at(-1)), "127.0.0.1", () => {
    socket.write("HTTP/1.1 200 Connected\r\n\r\n");
    socket.pipe(target).pipe(socket);
  });
  for (const end of [socket, target]) end.on("error", () => {});
}

// ---- the server

// Starts the server on a port of the system's choice, and gives the port.
function start() {
  // A connection kept for the next request is never closed under it, however long the test takes to send it.
  const options = { keepAliveTimeout: 0, requestTimeout: 0, headersTimeout: 0 };
  const pem = fs.readFileSync(path.join(__dirname, "certificate.pem"));
  const plain = http.createServer(options, handle);
  const secure = https.createServer({ ...options, key: pem, cert: pem }, handle);
  // A client that refuses the certificate ends the handshake: no error of the server's.
  secure.on("tlsClientError", () => {});
  for (const each of [plain, secure]) each.on("upgrade", openWebsocket);
  plain.on("connect", connectThrough);
  const server = net.createServer((socket) => {
    socket.on("error", () => {}); // cut by the client
    socket.once("readable", () => {
      const first = socket.read();
      if (!first) return; // closed with nothing sent
      socket.unshift(first);
      (first[0] === 0x16 ? secure : plain).emit("connection", socket); // 0x16 begins a TLS handshake
    });
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server.address().port)));
}

async function main([program, ...programArguments]) {
  if (!program) {
    console.error("usage: node server.js <program> [<argument>...]");
    process.exit(2);
  }
  const env = { ...process.env, COG_NETWORK_SERVER: String(await start()) };
  const child = spawn(program, programArguments, { stdio: "inherit", env });
  child.on("error", (error) => {
    console.error(`${program}: ${error.message}`);
    process.exit(1);
  });
  child.on("exit", (code, signal) => {
    if (signal) console.error(`${program}: ended by ${signal}`);
    process.exit(code ?? 1);
  });
}

main(process.argv.slice(2));
