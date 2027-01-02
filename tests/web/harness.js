// A test program's page side (architecture.md, Testing): runs the program's game.wasm with cog.js, standing in for
// the WASI calls its stdio and arguments make, and gives it the harness's "test" module (tests/test.c).
//
// The runner, tests/web/runner.js, loads harness.html?args=<the arguments after argv[0], as JSON>&environment=<the
// environment's variables, as JSON>, which each child's page is given too, and binds
// harnessReport, which this page tells each test's start, each child's, and how the program ended, harnessInput, which
// sends trusted input as Playwright's or as the DevTools protocol's methods, and harnessResizeViewport, which resizes
// the page's viewport. The program's stdout and stderr go to the console line by line, which the runner prints.
//
// SPAWN runs a child in harness.html?child=<name>&id=<n>, a page of its own in an iframe over this one, as a process
// of its own natively: it runs the program with "--child <name>", keeps what it writes to stdout, stderr and the
// console as its output, and hands its end to this page, which writes it into the parent's memory.

const parameters = new URLSearchParams(location.search);
const childName = parameters.get("child");
const childId = Number(parameters.get("id"));
const environment = parameters.get("environment") ?? "{}";
const argv = ["test", ...(childName === null ? JSON.parse(parameters.get("args") ?? "[]") : ["--child", childName])];

// The page's animation frames, one after another as fast as the program takes them, each in a task of its own, so that
// the browser's answers come between them: a test's step waits for one, and at the display's rate 60 would take a second.
// But none comes while the GPU has more than two frames left to draw, as a browser's own do not: else a test that steps
// until a pipeline is compiled queues hundreds, which the software adapter of CI's machines, drawing on the processor
// that compiles too, takes minutes to be done with.
const frames = new MessageChannel();
let frameCallbacks = [];
let submittedQueue = null;
const undrawnFrames = [];
if (window.GPUQueue) {
  const { submit } = GPUQueue.prototype;
  GPUQueue.prototype.submit = function (...submitted) {
    submittedQueue = this;
    return submit.apply(this, submitted);
  };
}
frames.port1.onmessage = async () => {
  if (submittedQueue) undrawnFrames.push(submittedQueue.onSubmittedWorkDone().catch(() => {}));
  submittedQueue = null;
  if (undrawnFrames.length > 2) await undrawnFrames.shift();
  const due = frameCallbacks;
  frameCallbacks = [];
  for (const callback of due) callback(performance.now());
};
window.requestAnimationFrame = (callback) => {
  if (frameCallbacks.push(callback) === 1) frames.port2.postMessage(null);
};

// A child keeps all it writes, the console included, as its output; cog.js takes the console's methods as it loads,
// below, so they are replaced first.
let childOutput = "";
if (childName !== null) {
  for (const method of ["debug", "log", "info", "warn", "error"])
    console[method] = (...parts) => {
      childOutput += `${parts.map(String).join(" ")}\n`;
    };
}

// exit()'s, through WASI's proc_exit, thrown to end the program wherever it runs.
class ProgramExit extends Error {
  constructor(code) {
    super(`exit(${code})`);
    this.code = code;
  }
}

// Tells the runner, which binds harnessReport to a function taking JSON, of a test's start, a child's, or the end. A page
// opened by hand, as the checklist does on a phone, has no runner: its console alone tells.
const report = (what) => window.top.harnessReport?.(JSON.stringify(what));

const utf8Decoder = new TextDecoder();
const utf8Encoder = new TextEncoder();

// What the program writes to stdout and stderr: a child's kept, the program's printed to the console by line.
let pendingLine = "";
function write(text) {
  if (childName !== null) {
    childOutput += text;
    return;
  }
  const lines = (pendingLine + text).split("\n");
  pendingLine = lines.pop();
  for (const line of lines) console.log(line);
}

// The page's imports for game.wasm, given memoryBytes, cog.js's view of its memory.
function makeImports(memoryBytes) {
  const memoryView = () => new DataView(memoryBytes().buffer);
  const readText = (pointer, length) => utf8Decoder.decode(memoryBytes().subarray(pointer, pointer + length));
  // WASI's errno values the calls below give.
  const success = 0, badFile = 8;
  const variables = Object.entries(JSON.parse(environment)).map(([name, value]) => `${name}=${value}`);

  // How many texts there are, and the bytes they take, each with its terminating zero.
  const writeSizes = (texts, countPointer, sizePointer) => {
    memoryView().setUint32(countPointer, texts.length, true);
    memoryView().setUint32(sizePointer, texts.reduce((size, text) => size + utf8Encoder.encode(text).length + 1, 0), true);
    return success;
  };
  // The texts, one after another from bytesPointer, and from pointers where each begins.
  const writeTexts = (texts, pointers, bytesPointer) => {
    for (const [i, text] of texts.entries()) {
      memoryView().setUint32(pointers + i * 4, bytesPointer, true);
      const bytes = utf8Encoder.encode(`${text}\0`);
      memoryBytes().set(bytes, bytesPointer);
      bytesPointer += bytes.length;
    }
    return success;
  };

  const wasi = {
    fd_write(fd, iovs, iovsLength, writtenPointer) {
      if (fd !== 1 && fd !== 2) return badFile;
      let written = 0;
      for (let i = 0; i < iovsLength; i++) {
        const pointer = memoryView().getUint32(iovs + i * 8, true), length = memoryView().getUint32(iovs + i * 8 + 4, true);
        write(readText(pointer, length));
        written += length;
      }
      memoryView().setUint32(writtenPointer, written, true);
      return success;
    },
    // stdout and stderr read as terminals, a character device without rights to seek, so stdio buffers by line.
    fd_fdstat_get(fd, statPointer) {
      if (fd > 2) return badFile;
      new Uint8Array(memoryBytes().buffer, statPointer, 24).fill(0);
      memoryView().setUint8(statPointer, 2);
      return success;
    },
    fd_seek: () => 70, // ESPIPE
    fd_close: () => success,
    args_sizes_get: (countPointer, sizePointer) => writeSizes(argv, countPointer, sizePointer),
    args_get: (argvPointer, bytesPointer) => writeTexts(argv, argvPointer, bytesPointer),
    environ_sizes_get: (countPointer, sizePointer) => writeSizes(variables, countPointer, sizePointer),
    environ_get: (pointers, bytesPointer) => writeTexts(variables, pointers, bytesPointer),
    proc_exit(code) {
      throw new ProgramExit(code);
    },
  };

  const test = {
    started(pointer, length) {
      if (childName === null) report({ started: readText(pointer, length) });
    },
    spawn: new WebAssembly.Suspending(async (namePointer, nameLength, outputPointer, outputSize) => {
      const name = readText(namePointer, nameLength);
      const end = await window.top.harnessSpawn(name);
      const output = utf8Encoder.encode(end.output).subarray(0, outputSize - 1);
      memoryBytes().set(output, outputPointer);
      memoryBytes()[outputPointer + output.length] = 0;
      return end.aborted ? -1 : end.framesFollow ? -2 : end.exitCode;
    }),
    run_script: (pointer, length) => Number(new Function(readText(pointer, length))()) | 0,
    trusted_click: new WebAssembly.Suspending((x, y) => window.harnessInput({ click: [x, y] })),
    trusted_key_press: new WebAssembly.Suspending((pointer, length) =>
      window.harnessInput({ keyPress: readText(pointer, length) })),
    devtools: new WebAssembly.Suspending((methodPointer, methodLength, paramsPointer, paramsLength) =>
      window.harnessInput({
        devtools: {
          method: readText(methodPointer, methodLength),
          params: JSON.parse(readText(paramsPointer, paramsLength)),
        },
      })),
    resize_viewport: new WebAssembly.Suspending((width, height) => window.harnessResizeViewport(width, height)),
  };
  return { wasi_snapshot_preview1: wasi, test };
}

// The top page's: runs the child named name in an iframe over the page, where its canvas sits where the top page's
// does, so trusted input reaches it at the same points, and resolves with its end: exitCode, aborted and output. The
// top page's user activation, which an earlier child's trusted input gave it, must not let the child's audio start, so
// that it waits for the child's own first input, as on a page of its own: the iframe navigates itself to the child's
// page, from a document of its own, since a navigation the top page started while active would hand the activation
// on, and its permissions policy allows no autoplay, which keeps Chromium from looking for activation above it.
const childEnds = new Map();
let childCount = 0;
window.harnessSpawn = (name) => {
  const id = ++childCount;
  report({ child: name });
  const frame = document.createElement("iframe");
  const url = `harness.html?${new URLSearchParams({ child: name, id, environment })}`;
  frame.allow = "autoplay 'none'";
  frame.srcdoc = `<script>location.replace(${JSON.stringify(url)});</script>`;
  frame.style.cssText = "position: fixed; inset: 0; width: 100%; height: 100%; border: 0; background: white";
  return new Promise((resolve) => {
    childEnds.set(id, (end) => {
      childEnds.delete(id);
      frame.remove();
      resolve(end);
    });
    document.body.append(frame);
  });
};
window.harnessChildEnded = (id, end) => childEnds.get(id)?.(end);

// How the program ended: its exit code, 1 where the engine failed, its failure message in the canvas's place, as
// natively it exits with 1; aborted for a trap, the web's abort(), with what it threw; or framesFollow when main called
// cog_run, which returns at once on the web, the browser running its frames after main.
async function runProgram() {
  const { run } = await import("./cog.js");
  try {
    const exitCode = await run({ canvas: document.querySelector("canvas"), wasmUrl: "game.wasm", imports: makeImports });
    if (exitCode === undefined && !document.querySelector("canvas")) return { exitCode: 1, aborted: false };
    if (exitCode === undefined) return { exitCode: -1, aborted: false, framesFollow: true };
    return { exitCode, aborted: false };
  } catch (error) {
    if (error instanceof ProgramExit) return { exitCode: error.code, aborted: false };
    return { exitCode: -1, aborted: true, error: String(error.stack ?? error) };
  }
}

const end = await runProgram();
if (pendingLine) write("\n");
if (childName !== null) {
  window.top.harnessChildEnded(childId, { ...end, output: childOutput });
} else {
  report({ ended: end });
}
