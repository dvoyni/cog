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
const fs = require("node:fs");
const http = require("node:http");
const https = require("node:https");
const net = require("node:net");
const path = require("node:path");
const tls = require("node:tls");
const zlib = require("node:zlib");

// What happened to a request under a name of its test's: each a promise, kept as it comes, with what resolves it.
const happenings = new Map();


function getHappening(what, name) {
  const key = `${what} ${name}`;
  if (!happenings.has(key)) happenings.set(key, Promise.withResolvers());
  return happenings.get(key);
}

// How many requests arrived under a name of their test's, and those of a gathering that wait for the rest.
const arrivalCounts = new Map();
const gatherings = new Map();

function countArrival(name) {
  arrivalCounts.set(name, (arrivalCounts.get(name) ?? 0) + 1);
}

// Notes that a request under name arrived, and its end, "answered" where the client had the whole answer, "cut" where
// its connection went before.
function note(name, response) {
  countArrival(name);
  getHappening("arrived", name).resolve();
  response.on("close", () => getHappening("ended", name).resolve(response.writableFinished ? "answered" : "cut"));
}

// How many times each name's address was asked for.
const counts = new Map();

function answer(response, status, body, headers = {}) {
  response.writeHead(status, { "Content-Type": "text/plain", "Content-Length": Buffer.byteLength(body), ...headers });
  response.end(body);
}

// The request's whole body, or an empty one where the client cut it on its way.
async function receiveBody(request) {
  return Buffer.concat(await request.toArray().catch(() => []));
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
  // An answer with no word of the page's origin, which a browser keeps from the page.
  "no-cors": (request, response) => answer(response, 200, "for no page"),
  // How many times this address was asked for, in an answer that a cache may keep.
  count: (request, response, name) => {
    counts.set(name, (counts.get(name) ?? 0) + 1);
    answer(response, 200, `asked ${counts.get(name)} times`, { "Cache-Control": "max-age=600" });
  },
  // What the server received: the method and the path, each header, an empty line, and the body.
  async echo(request, response) {
    const body = await receiveBody(request);
    const headers = Object.entries(request.headers).map(([name, value]) => `${name}: ${value}\n`);
    const head = `${request.method} ${request.url}\n${headers.join("")}\n`;
    answer(response, 200, Buffer.concat([Buffer.from(head), body]));
  },
  // The size of the body the server received.
  size: async (request, response) =>
    answer(response, 200, `${(await receiveBody(request)).length} bytes`),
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
  // Away from this address: to another host's name, to https:// or to no server at all.
  "redirect-to"(request, response, where) {
    const port = request.socket.localPort;
    const locations = {
      localhost: `http://localhost:${port}/echo`,
      https: `https://127.0.0.1:${port}/echo`,
      data: "data:text/plain,none",
    };
    answer(response, 307, "moved", { Location: locations[where] });
  },
  // For those who give their name.
  private(request, response) {
    if (request.headers.authorization) answer(response, 200, "welcome");
    else answer(response, 401, "who is it?", { "WWW-Authenticate": 'Basic realm="players"' });
  },
  loop: (request, response) => answer(response, 302, "moved", { Location: "/loop" }),
  // Half of an answer, whose length is told or whose last piece is to come, then the connection is cut.
  cut(request, response, how) {
    if (how === "sized") response.writeHead(200, { "Content-Length": 1000 });
    response.write("half", () => response.destroy());
  },
  // No answer until the request under name is released, or the client gives up. Only then is its body read, so a large
  // one is still on its way until then; the answer is its size.
  async hold(request, response, name) {
    note(name, response);
    await getHappening("released", name).promise;
    const body = await receiveBody(request);
    getHappening("received", name).resolve(body.length);
    answer(response, 200, `received ${body.length} bytes`);
  },
  release(request, response, name) {
    getHappening("released", name).resolve();
    answer(response, 200, "released");
  },
  // No answer at all, the connection dropped as the request has arrived whole.
  async drop(request, response, name) {
    await receiveBody(request);
    if (request.complete) countArrival(name);
    response.destroy();
  },
  // How many requests arrived under name.
  arrivals: (request, response, name) => answer(response, 200, String(arrivalCounts.get(name) ?? 0)),
  // Answers the requests under name once count of them wait at once.
  gather(request, response, count, name) {
    const waiting = gatherings.get(name) ?? [];
    gatherings.set(name, waiting);
    waiting.push(response);
    if (waiting.length === Number(count)) for (const each of waiting) answer(each, 200, "gathered");
  },
  // To the url given, percent-encoded.
  lead: (request, response, status, url) =>
    answer(response, Number(status), "moved", { Location: decodeURIComponent(url) }),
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
  // Answer once the request under name has arrived; once it has ended, and how; and, of one released, how much came.
  async arrived(request, response, name) {
    await getHappening("arrived", name).promise;
    answer(response, 200, "arrived");
  },
  async ended(request, response, name) {
    answer(response, 200, await getHappening("ended", name).promise);
  },
  async received(request, response, name) {
    answer(response, 200, `${await getHappening("received", name).promise} bytes`);
  },
  // GitHub's address, or 503 where it does not answer.
  github: (request, response) =>
    findGithub().then((address) => answer(response, 200, address), (error) => answer(response, 503, String(error))),
};

// Lets a page of any origin read the answer, by CORS, where a browser asks, which names the page's. True for the
// question it asks first before a request that is not a plain one, which this answers: nothing has arrived yet.
function answerCors(request, response) {
  if (!request.headers.origin) return false;
  response.setHeader("Access-Control-Allow-Origin", "*");
  const method = request.headers["access-control-request-method"];
  if (request.method !== "OPTIONS" || !method) return false;
  response.setHeader("Access-Control-Allow-Methods", method);
  response.setHeader("Access-Control-Allow-Headers", request.headers["access-control-request-headers"] ?? "");
  response.writeHead(204).end();
  return true;
}

function handle(request, response) {
  const [name, ...parts] = new URL(request.url, "http://localhost").pathname.slice(1).split("/");
  if (name !== "no-cors" && answerCors(request, response)) return;
  if (Object.hasOwn(answers, name)) answers[name](request, response, ...parts);
  else answer(response, 404, "no such address");
}

// Starts the server on a port of the system's choice, and gives the port.
function start() {
  // A connection kept for the next request is never closed under it, however long the test takes to send it.
  const options = { keepAliveTimeout: 0, requestTimeout: 0, headersTimeout: 0 };
  const pem = fs.readFileSync(path.join(__dirname, "certificate.pem"));
  const plain = http.createServer(options, handle);
  const secure = https.createServer({ ...options, key: pem, cert: pem }, handle);
  // A client that refuses the certificate ends the handshake: no error of the server's.
  secure.on("tlsClientError", () => {});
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
