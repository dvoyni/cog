// platform's gamepads part of cog.js: the Gamepad API's pads for platform/web/gamepads.c (architecture.md, Input).
// The page's gamepadconnected and gamepaddisconnected events are queued for the next frame to take; each frame reads
// the connected pads from navigator.getGamepads(), a pad with the standard mapping in the standard layout and one the
// browser does not map in its raw order; and rumble plays dual-rumble on a pad's vibrationActuator.

// The connections and disconnections heard and not yet taken, oldest first, each { connected, gamepad }. gamepads.c
// connects a pad heard connected twice once, as one the page shows already as watching starts whose event comes later.
const gamepadChanges = [];

const hearGamepadConnected = (event) => gamepadChanges.push({ connected: true, gamepad: event.gamepad });
const hearGamepadDisconnected = (event) => gamepadChanges.push({ connected: false, gamepad: event.gamepad });

cogImports.watch_gamepads = (watching) => {
  gamepadChanges.length = 0;
  if (!watching) {
    removeEventListener("gamepadconnected", hearGamepadConnected);
    removeEventListener("gamepaddisconnected", hearGamepadDisconnected);
    return;
  }
  addEventListener("gamepadconnected", hearGamepadConnected);
  addEventListener("gamepaddisconnected", hearGamepadDisconnected);
  for (const gamepad of navigator.getGamepads()) if (gamepad) gamepadChanges.push({ connected: true, gamepad });
};

// gamepad_change's values.
const gamepadUnchanged = 0, gamepadConnected = 1, gamepadDisconnected = 2;

cogImports.take_gamepad_change = (indexPointer, namePointer, nameSize, canRumblePointer) => {
  const change = gamepadChanges.shift();
  if (!change) return gamepadUnchanged;
  const bytes = memoryBytes();
  new DataView(bytes.buffer).setInt32(indexPointer, change.gamepad.index, true);
  if (!change.connected) return gamepadDisconnected;
  const name = bytes.subarray(namePointer, namePointer + nameSize - 1);
  const { written } = utf8Encoder.encodeInto(change.gamepad.id, name);
  bytes[namePointer + written] = 0;
  bytes[canRumblePointer] = change.gamepad.vibrationActuator ? 1 : 0;
  return gamepadConnected;
};

// The standard mapping's button for each cog_gamepad_button, in its order: south, east, west and north, the shoulders,
// the stick clicks, back, start, the guide, then the d-pad's up, down, left and right. Its buttons 6 and 7 are the
// triggers, read as axes.
const standardButtonForCogButton = [0, 1, 2, 3, 4, 5, 10, 11, 8, 9, 16, 12, 13, 14, 15];
const cogAxisCount = 6;

cogImports.read_gamepad = (index, buttonsPointer, axesPointer) => {
  const gamepad = navigator.getGamepads()[index];
  if (!gamepad) return false;
  const mappedStandard = gamepad.mapping === "standard";
  const bytes = memoryBytes();
  const view = new DataView(bytes.buffer);
  standardButtonForCogButton.forEach((standardButton, button) => {
    bytes[buttonsPointer + button] = gamepad.buttons[mappedStandard ? standardButton : button]?.pressed ? 1 : 0;
  });
  // The sticks, +Y down in the standard mapping as in cog, then the triggers.
  const axisValues = mappedStandard
    ? [...gamepad.axes.slice(0, 4), gamepad.buttons[6]?.value, gamepad.buttons[7]?.value]
    : gamepad.axes;
  for (let axis = 0; axis < cogAxisCount; axis++) view.setFloat32(axesPointer + axis * 4, axisValues[axis] ?? 0, true);
  return true;
};

// The strengths as the effect's magnitudes, the low-frequency motor the strong one; a rejected effect, as on a hidden
// page, plays nothing.
cogImports.rumble_gamepad = (index, strong, weak, seconds) => {
  const effect = navigator.getGamepads()[index]?.vibrationActuator?.playEffect?.("dual-rumble", {
    duration: Math.round(seconds * 1000),
    strongMagnitude: strong,
    weakMagnitude: weak,
  });
  effect?.catch(() => {});
};
