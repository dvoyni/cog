// platform's keyboard part of cog.js: the page's keys by their KeyboardEvent.code, the labels of the browser's keyboard
// layout map, and typed text from a hidden input element (architecture.md, Input). keyboard.c names the codes and
// hands what this hears to the shared input code.
//
// Keys are heard on the page's window, wherever its focus is, the hidden input included, so Enter and Backspace typed
// there stay keys. The layout map, navigator.keyboard's, as Chromium has it, is read as cog_run or a windowed test
// starts, again as the page gains focus and at its layoutchange, where the browser fires one; without it, keys keep
// their US labels. An offscreen test hears neither.
//
// Text input on focuses the hidden input, made at its first use, which brings up the on-screen keyboard on phones, its
// inputmode and type the kind's; a change of kind while on focuses it again, so that a phone's keyboard follows. Its
// text is typed as each input event inserts it, outside a composition; a composition's text only as compositionend
// commits it, so the composition itself is never shown in the game. The input is emptied after each, so it holds no
// text an IME would compose against. Off blurs it, dropping an open composition, and gives focus back to the canvas.

const keyboard = {
  keysOfCodes: new Map(), // each code keyboard.c names, to its cog_key
  layoutMap: null, // the layout map read last: what each code types, by its code
  textInput: null, // the hidden input element, once text input has first been on
  textInputKind: 0, // the cog_text_input the hidden input has, COG_TEXT_INPUT_OFF while off
  typed: new Uint8Array(0), // the text being typed, as UTF-8, which keyboard.c copies with copy_typed_text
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
    if (key === undefined) return;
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

cogImports.set_text_input = (kind) => {
  const changed = keyboard.textInputKind !== 0 && kind !== keyboard.textInputKind;
  keyboard.textInputKind = kind;
  if (kind !== 0) {
    keyboard.textInput ??= makeTextInput();
    keyboard.textInput.inputMode = textInputKinds[kind].inputMode;
    keyboard.textInput.type = textInputKinds[kind].type;
    if (changed) keyboard.textInput.blur();
    keyboard.textInput.focus();
    return;
  }
  if (!keyboard.textInput) return;
  keyboard.textInput.blur();
  keyboard.textInput.value = "";
  if (!page.canvas.hasAttribute("tabindex")) page.canvas.tabIndex = -1;
  page.canvas.focus();
};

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
    // Safari's insertFromComposition, after compositionend, inserts again what that committed.
    if (event.isComposing || event.inputType === "insertFromComposition") return;
    if (event.data) typeText(event.data);
    input.value = "";
  });
  input.addEventListener("compositionend", (event) => {
    if (event.data) typeText(event.data);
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

cogImports.copy_typed_text = (destination) => memoryBytes().set(keyboard.typed, destination);
