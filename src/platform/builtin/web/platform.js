// platform's part of cog.js: run, which a page calls to start its game, the frames from requestAnimationFrame, their
// stop, and the frames cog_test_run's steps wait for (architecture.md, Entry points, Main loop, Errors and Testing). A
// page loads cog.js as a module and hands run its canvas and the URL of game.wasm:
//
//   <script type="module">
//     import { run } from "./cog.js";
//     run({ canvas: document.querySelector("canvas"), wasmUrl: "game.wasm" });
//   </script>
//
// run loads game.wasm, calls libc's _initialize, then cog_web_start, which runs main; once main has called cog_run,
// cog_web_frame runs a frame of the loop on every animation frame until the game quits. A trap in a frame, as
// COG_LOG_FATAL's abort, stops the frames, logged to the console; so does the engine failing, as without WebGPU, which
// shows the page's failure message in the canvas's place. The page stays either way. A main that returns without
// calling cog_run, as a test's does once cog_test_run returns, ends the game with its exit code.
//
// cog_web_start runs through JSPI where the browser has it, as Chrome and Edge have since 137, so that each of
// cog_test_run's steps suspends the game until the browser's next animation frame.

// The page's canvas and the element shown in its place when the engine fails, once run is called.
const page = { canvas: null, failureMessage: null };

// Whether the game's frames have stopped: it quit, trapped or failed, or main returned without cog_run. Nothing calls
// into it after.
let gameStopped = false;

// Whether main called cog_run, so frames follow once it returns, and whether the engine failed.
let framesStarted = false;
let engineFailed = false;

// Starts the game: canvas is the page's, the window's, and wasmUrl game.wasm's URL. failureMessage, an element, takes
// the canvas's place when the engine fails, as without WebGPU; without one, a line saying so does. imports, if given, is
// a function called with a function that gives the game's memory as bytes; it returns more import modules for
// game.wasm by name, beside cog.js's own "cog", for a game's own JavaScript or a test program's page. A function in
// them made with new WebAssembly.Suspending suspends the game until its promise settles, where the browser has JSPI.
//
// Resolves once main has run: with main's exit code when it returned without calling cog_run, and with undefined when
// frames follow, or the engine failed. Rejects when game.wasm cannot be fetched or instantiated, or when main traps or
// throws, with what it threw.
export async function run({ canvas, wasmUrl, failureMessage = null, imports = null }) {
  if (page.canvas) throw new Error("cog.js: run runs one game per page");
  page.canvas = canvas;
  page.failureMessage = failureMessage;
  game.exports = (await instantiate(wasmUrl, imports)).exports;
  // Builtin platform's run brings the entry points, so a game.wasm without them never composed it.
  if (!game.exports.cog_web_start)
    throw new Error(`cog.js: ${wasmUrl} has no cog_web_start: it never composes cog's platform`);
  const start = WebAssembly.promising ? WebAssembly.promising(game.exports.cog_web_start) : game.exports.cog_web_start;
  let exitCode;
  try {
    game.exports._initialize();
    exitCode = await start();
  } catch (error) {
    gameStopped = true;
    if (engineFailed) return undefined;
    throw error;
  }
  if (framesStarted && !gameStopped) {
    requestAnimationFrame(runFrame);
    return undefined;
  }
  gameStopped = true;
  return engineFailed ? undefined : exitCode;
}

// game.wasm instantiated with the "cog" module and the page's own, compiled from an ArrayBuffer when the server does
// not send it as application/wasm, which compiling as it streams needs.
async function instantiate(wasmUrl, pageImports) {
  const response = await fetch(wasmUrl);
  if (!response.ok) throw new Error(`cog.js: ${wasmUrl}: ${response.status} ${response.statusText}`);
  const imports = { ...(pageImports ? pageImports(memoryBytes) : {}), cog: cogImports };
  const type = (response.headers.get("Content-Type") ?? "").split(";")[0].trim().toLowerCase();
  if (type === "application/wasm") return (await WebAssembly.instantiateStreaming(response, imports)).instance;
  return (await WebAssembly.instantiate(await response.arrayBuffer(), imports)).instance;
}

// Runs a frame unless the frames have stopped, then asks for the next. A trap, or any other exception, stops them and
// is logged, unless the engine failing stopped them, having logged why.
function runFrame(timestamp) {
  if (gameStopped) return;
  noteAnimationFrame(timestamp);
  try {
    if (game.exports.cog_web_frame()) {
      requestAnimationFrame(runFrame);
      return;
    }
  } catch (error) {
    if (!gameStopped) console.error(error);
  }
  gameStopped = true;
}

cogImports.start_frames = () => {
  framesStarted = true;
};

// The next animation frame, which suspends the game until it comes.
const waitForNextFrame = () =>
  new Promise((resolve) =>
    requestAnimationFrame((timestamp) => {
      noteAnimationFrame(timestamp);
      resolve();
    }));
cogImports.wait_for_frame = makeSuspendingImport(waitForNextFrame);

// Whether a background job's item may suspend the game until the browser answers what it asked for, a file or an
// image's decode: run.c lets it in cog_test_run, whose loads so take the steps they take natively.
let itemsMayWait = false;

cogImports.let_items_wait = (may) => {
  itemsMayWait = may;
};

cogImports.may_items_wait = () => itemsMayWait;

// core_api->fail_engine's, which traps once this returns.
cogImports.stop_engine = () => {
  gameStopped = true;
  engineFailed = true;
  page.canvas.replaceWith(page.failureMessage ?? makeFailureMessage());
};

function makeFailureMessage() {
  const message = document.createElement("p");
  message.textContent = "This game cannot run in this browser: it needs WebGPU.";
  return message;
}
