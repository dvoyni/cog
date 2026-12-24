// core's part of cog.js, an ES module joined from each module's part (architecture.md, Build and Repository): the
// imports game.wasm takes from the "cog" module, which every part adds to, the game's memory, and core's own imports,
// the clock and the console (api.md, Time, random and Logging). The browser stands in for WASI, which game.wasm never
// imports.

// The "cog" module game.wasm imports, by name: each module's part adds the functions its C declares.
const cogImports = {};

// The running game: its instance's exports once loaded, and a view of its memory as bytes.
const game = { exports: null, memoryBytes: new Uint8Array(0) };

// The game's memory as bytes. Memory growing detaches the view taken before, so it is taken again.
function memoryBytes() {
  const buffer = game.exports.memory.buffer;
  if (game.memoryBytes.buffer !== buffer) game.memoryBytes = new Uint8Array(buffer);
  return game.memoryBytes;
}

const utf8Decoder = new TextDecoder();
const utf8Encoder = new TextEncoder();

// The text of length bytes of UTF-8 at pointer in the game's memory.
function readText(pointer, length) {
  return utf8Decoder.decode(memoryBytes().subarray(pointer, pointer + length));
}

// The terminated UTF-8 text at pointer in the game's memory.
const readTerminatedText = (pointer) => readText(pointer, memoryBytes().indexOf(0, pointer) - pointer);

// wait, a function giving a promise, as an import that suspends the game through JSPI until the promise settles, for
// cog_test_run's steps. In a browser without JSPI it throws.
const makeSuspendingImport = (wait) =>
  WebAssembly.Suspending
    ? new WebAssembly.Suspending(wait)
    : () => {
        throw new Error("cog.js: cog_test_run's steps need JSPI, which this browser lacks");
      };

// Whether a background job's item may suspend the game until the browser answers what it asked for, a file, or
// an image's or a sound's decode: platform lets it in cog_test_run, whose loads so take the steps they take natively.
let itemsMayWait = false;

cogImports.let_items_wait = (may) => {
  itemsMayWait = may;
};

cogImports.may_items_wait = () => itemsMayWait;

// core_api->get_time's seconds count from when cog.js loaded.
const timeOrigin = performance.now();

cogImports.time = () => (performance.now() - timeOrigin) / 1000;

// The console's method for each cog_log_level, TRACE to FATAL.
const consoleMethods = [console.debug, console.debug, console.info, console.warn, console.error, console.error];

cogImports.console = (level, pointer, length) => consoleMethods[level].call(console, readText(pointer, length));
