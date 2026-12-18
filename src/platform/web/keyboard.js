// platform's keyboard part of cog.js: the page's keys by their KeyboardEvent.code, the labels of the browser's keyboard
// layout map, and typed text from a hidden input element (architecture.md, Input). keyboard.c names the codes and
// hands what this hears to the shared input code.
//
// Keys are heard on the page's window, wherever its focus is, the hidden input included, so Enter and Backspace typed
// there stay keys; but a keydown an IME takes, which the browser marks isComposing, is withheld, so the Enter that
// commits a composition is never read. Its keyup is heard, which releases nothing, the key never having gone down. The
// layout map, navigator.keyboard's, as Chromium has it, is read as cog_run or a windowed test starts, again as the page
// gains focus and at its layoutchange, where the browser fires one; without it, keys keep their US labels. An offscreen
// test hears neither.
//
// Text input on focuses the hidden input, made at its first use, which brings up the on-screen keyboard on phones, its
// inputmode and type the kind's; a change of kind while on focuses it again, so that a phone's keyboard follows. Its
// text is typed as each input event inserts it, outside a composition. Inside one, each input event gives the game the
// composition: the input's text, and its selectionStart and selectionEnd as the caret or range, which
// compositionupdate does not have yet, in UTF-16 units, turned to UTF-8 bytes. A composition's text is typed as
// compositionend commits it, and the composition then ends. The input is emptied after each, so it holds no text an
// IME would compose against and its offsets count from 0. It stands at the candidate area's caret, so the browser
// places the candidates by it. Off blurs it, which commits an open composition at its compositionend, typed as any
// commit is, and gives focus back to the canvas.

const keyboard = {
  keysOfCodes: new Map(), // each code keyboard.c names, to its cog_key
  layoutMap: null, // the layout map read last: what each code types, by its code
  textInput: null, // the hidden input element, once text input has first been on
  textInputKind: 0, // the cog_text_input the hidden input has, COG_TEXT_INPUT_OFF while off
  textInputArea: null, // the candidate area last given, in window pixels: x, y, w, h and caretX
  typed: new Uint8Array(0), // the text typed or the composition, in UTF-8, which keyboard.c copies with copy_typed_text
};

// The terminated UTF-8 text at pointer in the game's memory.
const readTerminatedText = (pointer) => readText(pointer, memoryBytes().indexOf(0, pointer) - pointer);

// Once, as cog_run or a windowed test starts the loop: entries are count of keyboard.c's key_of_code, a code's pointer
// and its cog_key each.
cogImports.watch_keyboard = (entries, count) => {
  const view = new DataView(memoryBytes().buffer);
  for (let i = 0; i < count; i++)
    keyboard.keysOfCodes.set(readTerminatedText(view.getUint32(entries + i * 8, true)), view.getInt32(entries + i * 8 + 4, true));
  const tellKey = (event, down) => {
    const key = keyboard.keysOfCodes.get(event.code);
    if (key === undefined || (down && event.isComposing)) return;
    tellGame(() => {
      game.exports.cog_web_key_changed(key, down, event.repeat);
      return true;
    });
  };
  addEventListener("keydown", (event) => tellKey(event, true));
  addEventListener("keyup", (event) => tellKey(event, false));
  addEventListener("focus", readLayoutMap);
  navigator.keyboard?.addEventListener?.("layoutchange", readLayoutMap);
  readLayoutMap();
};

// Reads the layout map, if the browser has one, and tells the game once it has it; a refusal, as in a frame its
// permissions policy keeps from it, leaves the labels as they are.
async function readLayoutMap() {
  if (!navigator.keyboard?.getLayoutMap) return;
  let layoutMap;
  try {
    layoutMap = await navigator.keyboard.getLayoutMap();
  } catch {
    return;
  }
  keyboard.layoutMap = layoutMap;
  tellGame(() => {
    game.exports.cog_web_layout_read();
    return true;
  });
}

// Writes each key's label, upper-cased as on its cap, at its cog_key's place in labels, a cog_key_label of 16 bytes
// each, cut at a character's boundary to leave its terminator.
cogImports.read_key_labels = (labels) => {
  const labelSize = 16;
  for (const [code, key] of keyboard.keysOfCodes) {
    const typed = keyboard.layoutMap.get(code);
    if (typed === undefined) continue;
    // A letter a cap shows as it is, as ß, keeps it: upper-casing must not spell it out in more letters.
    const upper = typed.toUpperCase();
    const label = [...upper].length === [...typed].length ? upper : typed;
    const place = labels + key * labelSize;
    utf8Encoder.encodeInto(label, memoryBytes().subarray(place, place + labelSize - 1));
  }
};

// Each cog_text_input's inputmode and type, by its value, COG_TEXT_INPUT_OFF's first: a password's type hides it from
// the keyboard's suggestions and learning; an email address's and a URL's stay text, whose selection can be read.
const textInputKinds = [
  null,
  { inputMode: "text", type: "text" },
  { inputMode: "numeric", type: "text" },
  { inputMode: "decimal", type: "text" },
  { inputMode: "email", type: "text" },
  { inputMode: "url", type: "text" },
  { inputMode: "text", type: "password" },
];

// Blurring the hidden input first, with the kind it had, commits an open composition at its compositionend, typed as
// any commit is.
cogImports.set_text_input = (kind) => {
  const changed = keyboard.textInputKind !== 0 && kind !== keyboard.textInputKind;
  if (kind !== 0) {
    keyboard.textInput ??= makeTextInput();
    placeTextInput();
    if (changed) keyboard.textInput.blur();
    keyboard.textInputKind = kind;
    keyboard.textInput.inputMode = textInputKinds[kind].inputMode;
    keyboard.textInput.type = textInputKinds[kind].type;
    keyboard.textInput.focus();
    return;
  }
  if (!keyboard.textInput) return;
  keyboard.textInput.blur();
  keyboard.textInputKind = 0;
  keyboard.textInput.value = "";
  if (!page.canvas.hasAttribute("tabindex")) page.canvas.tabIndex = -1;
  page.canvas.focus();
};

// Window pixels from the window's change: the field's line and the caret in from its left edge. The hidden input
// stands there from now, or from text input's next turning on.
cogImports.place_text_input = (x, y, w, h, caretX) => {
  keyboard.textInputArea = { x, y, w, h, caretX };
  placeTextInput();
};

// Moves the hidden input to the candidate area's caret, in CSS pixels over the canvas, as tall as the field's line.
function placeTextInput() {
  const input = keyboard.textInput, area = keyboard.textInputArea;
  if (!input || !area) return;
  const ratio = window.devicePixelRatio;
  const { left, top } = canvasContentCorner();
  input.style.left = `${left + (area.x + area.caretX) / ratio}px`;
  input.style.top = `${top + area.y / ratio}px`;
  input.style.height = `${Math.max(area.h / ratio, 1)}px`;
}

// The hidden input: focusable, out of the tab order, transparent and taking no pointer, at 16 px so that phones do not
// zoom in on it, with no autocorrection.
function makeTextInput() {
  const input = document.createElement("input");
  input.type = "text";
  input.tabIndex = -1;
  input.autocomplete = "off";
  input.spellcheck = false;
  input.setAttribute("autocapitalize", "off");
  input.setAttribute("autocorrect", "off");
  input.style.cssText = "position: fixed; left: 0; top: 0; width: 1px; height: 1px; padding: 0; border: 0; " +
    "opacity: 0; pointer-events: none; font-size: 16px";
  input.addEventListener("input", (event) => {
    if (event.isComposing) {
      tellComposition(input.value, input.selectionStart ?? 0, input.selectionEnd ?? 0);
      return;
    }
    // Safari's insertFromComposition, after compositionend, inserts again what that committed.
    if (event.inputType === "insertFromComposition") return;
    if (event.data) typeText(event.data);
    input.value = "";
  });
  input.addEventListener("compositionend", (event) => {
    if (event.data) typeText(event.data);
    tellComposition("", 0, 0);
    input.value = "";
  });
  document.body.append(input);
  return input;
}

// Types text, while text input is on.
function typeText(text) {
  if (keyboard.textInputKind === 0) return;
  keyboard.typed = utf8Encoder.encode(text);
  tellGame(() => {
    game.exports.cog_web_text_typed(keyboard.typed.length);
    return true;
  });
}

// Gives the game the composition, while text input is on: its text, and the caret or range at the UTF-16 offsets start
// and end, in UTF-8 bytes; an offset inside a surrogate pair counts its half as three bytes, which the shared input
// code's clamping moves back to the pair's start.
function tellComposition(text, start, end) {
  if (keyboard.textInputKind === 0) return;
  const bytesTo = (offset) => utf8Encoder.encode(text.slice(0, offset)).length;
  keyboard.typed = utf8Encoder.encode(text);
  const [startBytes, endBytes] = [bytesTo(start), bytesTo(end)];
  tellGame(() => {
    game.exports.cog_web_composition_changed(keyboard.typed.length, startBytes, endBytes);
    return true;
  });
}

cogImports.copy_typed_text = (destination) => memoryBytes().set(keyboard.typed, destination);
