// platform's part of cog.js: run, which a page calls to start its game, the frames from requestAnimationFrame, and
// their stop (architecture.md, Entry points, Main loop and Errors). A page loads cog.js as a module and hands run its
// canvas and the URL of game.wasm:
//
//   <script type="module">
//     import { run } from "./cog.js";
//     run({ canvas: document.querySelector("canvas"), wasmUrl: "game.wasm" });
//   </script>
//
// run loads game.wasm, calls libc's _initialize, then cog_web_start, which runs main; once main has called cog_run,
// cog_web_frame runs a frame of the loop on every animation frame until the game quits. A trap, as COG_LOG_FATAL's
// abort, stops the frames, logged to the console; so does the engine failing, as without WebGPU, which shows the
// page's failure message in the canvas's place. The page stays either way.

// The page's canvas and the element shown in its place when the engine fails, once run is called.
const page = { canvas: null, failureMessage: null };

// Whether the game's frames have stopped: it quit, trapped or failed. Nothing calls into it after.
let gameStopped = false;

// Starts the game: canvas is the page's, the window's, and wasmUrl game.wasm's URL. failureMessage, an element, takes
// the canvas's place when the engine fails, as without WebGPU; without one, a line saying so does. Resolves once main
// has run; rejects when game.wasm cannot be fetched or instantiated.
export async function run({ canvas, wasmUrl, failureMessage = null }) {
  if (page.canvas) throw new Error("cog.js: run runs one game per page");
  page.canvas = canvas;
  page.failureMessage = failureMessage;
  game.exports = (await instantiate(wasmUrl)).exports;
  // cog_run's object file brings the entry points, so a game.wasm without them never calls it.
  if (!game.exports.cog_web_start) throw new Error(`cog.js: ${wasmUrl} has no cog_web_start: its main never calls cog_run`);
  const started = callGame(() => {
    game.exports._initialize();
    return game.exports.cog_web_start();
  });
  if (started) requestAnimationFrame(runFrame);
  else gameStopped = true;
}

// game.wasm instantiated with the "cog" module, compiled from an ArrayBuffer when the server does not send it as
// application/wasm, which compiling as it streams needs.
async function instantiate(wasmUrl) {
  const response = await fetch(wasmUrl);
  if (!response.ok) throw new Error(`cog.js: ${wasmUrl}: ${response.status} ${response.statusText}`);
  const imports = { cog: cogImports };
  const type = (response.headers.get("Content-Type") ?? "").split(";")[0].trim().toLowerCase();
  if (type === "application/wasm") return (await WebAssembly.instantiateStreaming(response, imports)).instance;
  return (await WebAssembly.instantiate(await response.arrayBuffer(), imports)).instance;
}

// Calls into the game unless its frames have stopped, giving what call gives, or false once they have. A trap, or any
// other exception, stops them and is logged, unless the engine failing stopped them, having logged why.
function callGame(call) {
  if (gameStopped) return false;
  try {
    return call();
  } catch (error) {
    if (!gameStopped) console.error(error);
    gameStopped = true;
    return false;
  }
}

function runFrame() {
  if (callGame(() => game.exports.cog_web_frame())) requestAnimationFrame(runFrame);
  else gameStopped = true;
}

cogImports.has_webgpu = () => navigator.gpu !== undefined;

// cog_fail_engine's, which traps once this returns.
cogImports.stop_engine = () => {
  gameStopped = true;
  page.canvas.replaceWith(page.failureMessage ?? makeFailureMessage());
};

function makeFailureMessage() {
  const message = document.createElement("p");
  message.textContent = "This game cannot run in this browser: it needs WebGPU.";
  return message;
}
