// platform's next-input part of cog.js: what browsers allow only inside an input event that gives the page user
// activation, as fullscreen, the pointer lock, audio's start and opening a URL, asked at any time and done inside the
// next such event, as Emscripten's HTML5 API defers its requests (architecture.md, Window). Such an event is a trusted
// key down but Escape's, a mouse button down, a touch's end or another pointer's up: HTML's activation-triggering input
// events, which a script's dispatched events never are.

// What the next input does, by name, each once: a later ask under the same name replaces the earlier. Those that
// consume the page's user activation, as fullscreen and opening a window do, run after the others, which need it too.
const nextInputActions = new Map();

// Whether the page listens for the next input yet: from the first ask on.
let listeningForNextInput = false;

// Does action, a function, at the next input giving user activation, in place of what was asked under name before;
// consumesActivation says it uses the activation up.
function atNextInput(name, action, consumesActivation = false) {
  nextInputActions.delete(name);
  nextInputActions.set(name, { action, consumesActivation });
  if (listeningForNextInput) return;
  listeningForNextInput = true;
  for (const type of ["keydown", "pointerdown", "pointerup", "touchend"])
    addEventListener(type, doNextInputActions, { capture: true });
}

// Forgets what was asked under name, if it is still waiting.
function cancelAtNextInput(name) {
  nextInputActions.delete(name);
}

function givesUserActivation(event) {
  if (!event.isTrusted) return false;
  // A browser may keep a shortcut of its own from activating the page.
  if (navigator.userActivation && !navigator.userActivation.isActive) return false;
  if (event.type === "keydown") return event.key !== "Escape";
  if (event.type === "pointerdown") return event.pointerType === "mouse";
  if (event.type === "pointerup") return event.pointerType !== "mouse";
  return true;
}

function doNextInputActions(event) {
  if (nextInputActions.size === 0 || !givesUserActivation(event)) return;
  const asked = [...nextInputActions.values()];
  nextInputActions.clear();
  for (const consumers of [false, true])
    for (const { action, consumesActivation } of asked)
      if (consumesActivation === consumers) action();
}

// Tells the game, through exportName's export, that the browser refused what it asked, giving why: reason, a string,
// which the export copies with refusal_reason.
let refusalReason = new Uint8Array(0);

function tellRefusal(exportName, reason) {
  refusalReason = utf8Encoder.encode(String(reason || "no reason given"));
  tellGame(() => {
    game.exports[exportName](refusalReason.length);
    return true;
  });
}

// Copies the reason being told, all its bytes, to destination.
cogImports.refusal_reason = (destination) => {
  memoryBytes().set(refusalReason, destination);
};
