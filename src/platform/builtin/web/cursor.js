// platform's cursor part of cog.js: the cursor over the canvas, its CSS cursor, and the pointer lock (architecture.md,
// Window: Cursor). The lock is asked at the next input giving user activation, which browsers ask for it, and let go
// at once; whether the canvas holds it follows the browser, so the user's Escape, or a refusal, reads unlocked.

// The CSS cursor of each cog_cursor, ARROW to MOVE.
const cssCursors = [
  "default", "text", "pointer", "crosshair", "ew-resize", "ns-resize", "not-allowed", "wait", "nwse-resize",
  "nesw-resize", "move",
];

// shape is a cog_cursor.
cogImports.set_canvas_cursor = (shape, visible) => {
  page.canvas.style.cursor = visible ? cssCursors[shape] : "none";
};

cogImports.canvas_holds_pointer_lock = () => document.pointerLockElement === page.canvas;

// Whether a request whose answer only the page's pointerlockerror event tells is waiting for it: browsers whose
// requestPointerLock gives no promise; and whether the page listens for its answers yet.
let pointerLockAnswerAwaited = false;
let listeningForPointerLockAnswers = false;

cogImports.ask_pointer_lock = (locked) => {
  const held = cogImports.canvas_holds_pointer_lock();
  if (!locked) {
    cancelAtNextInput("pointer lock");
    if (held) document.exitPointerLock();
    return;
  }
  if (held) return;
  atNextInput("pointer lock", requestPointerLock);
};

function requestPointerLock() {
  let answer;
  try {
    answer = page.canvas.requestPointerLock();
  } catch (error) {
    tellRefusal("cog_web_pointer_lock_refused", error.message);
    return;
  }
  if (answer instanceof Promise) {
    answer.catch((error) => tellRefusal("cog_web_pointer_lock_refused", error.message));
    return;
  }
  pointerLockAnswerAwaited = true;
  if (listeningForPointerLockAnswers) return;
  listeningForPointerLockAnswers = true;
  document.addEventListener("pointerlockchange", () => (pointerLockAnswerAwaited = false));
  document.addEventListener("pointerlockerror", () => {
    if (pointerLockAnswerAwaited) tellRefusal("cog_web_pointer_lock_refused", "the browser refused it");
    pointerLockAnswerAwaited = false;
  });
}
