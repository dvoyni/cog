// platform's pointer part of cog.js: the mouse, the wheel and touch from the canvas's pointer and wheel events
// (architecture.md, Input). Positions are window pixels, the event's offset from the canvas's content box times the
// device pixel ratio, and the delta is the events' movement times the ratio, which goes on while the pointer lock holds
// the pointer and the position stays. A touch pointer is a finger; any other, a pen included, is the mouse. The
// browser's own mouse events, which follow a touch too, are read for nothing but to stop what the browser would do with
// them.

// cog_mouse_button for each PointerEvent.button, 0 to 4: left, middle, right, back and forward; and the bit of each in
// PointerEvent.buttons.
const mouseButtons = [0, 2, 1, 3, 4];
const mouseButtonBits = [1, 4, 2, 8, 16];

// The canvas's content box's top left corner in the viewport, in CSS pixels.
function canvasContentCorner() {
  const box = page.canvas.getBoundingClientRect();
  const style = getComputedStyle(page.canvas);
  return {
    left: box.left + (parseFloat(style.borderLeftWidth) || 0) + (parseFloat(style.paddingLeft) || 0),
    top: box.top + (parseFloat(style.borderTopWidth) || 0) + (parseFloat(style.paddingTop) || 0),
  };
}

// The event's position in window pixels, its offset from the canvas's content box times the device pixel ratio, and
// the ratio, which turns its movement into window pixels too.
function measureInWindowPixels(event) {
  const ratio = window.devicePixelRatio;
  const { left, top } = canvasContentCorner();
  return { ratio, x: (event.clientX - left) * ratio, y: (event.clientY - top) * ratio };
}

// Tells the game of an event with call, unless the game has stopped.
const tellInput = (call) =>
  tellGame(() => {
    call();
    return true;
  });

// Wheel deltas in notches by their delta mode, as SDL counts them: 100 pixels, 3 lines or an 80th of a page each. A
// delta in pixels is precise.
const notchesPerDelta = [1 / 100, 1 / 3, 80];

// Once, as the window opens.
cogImports.watch_canvas_pointer = () => {
  const canvas = page.canvas;
  // No panning or zooming by touch over the canvas, which takes every finger.
  canvas.style.touchAction = "none";

  const moveMouse = (event) => {
    const { ratio, x, y } = measureInWindowPixels(event);
    const dx = (event.movementX || 0) * ratio, dy = (event.movementY || 0) * ratio;
    tellInput(() => game.exports.cog_web_mouse_moved(x, y, dx, dy, document.pointerLockElement === canvas));
  };
  // A button going down, or up: pointerdown comes for the first going down and pointerup for the last going up, and a
  // pointermove for those between, its buttons saying which are down.
  const setMouseButton = (event, down) => {
    if (event.button < 0 || event.button >= mouseButtons.length) return;
    tellInput(() => game.exports.cog_web_mouse_button(mouseButtons[event.button], down));
  };
  const isTouch = (event) => event.pointerType === "touch";
  const tellTouch = (event, call) => {
    const { x, y } = measureInWindowPixels(event);
    tellInput(() => call(event.pointerId, x, y));
  };
  const liftFinger = (event) => tellInput(() => game.exports.cog_web_touch_up(event.pointerId));

  canvas.addEventListener("pointerdown", (event) => {
    if (isTouch(event)) return tellTouch(event, game.exports.cog_web_touch_down);
    moveMouse(event);
    setMouseButton(event, true);
    // Its release comes to the canvas even outside it; a pointer the browser does not hold down, as a dispatched
    // event's, is not captured.
    try {
      canvas.setPointerCapture(event.pointerId);
    } catch {}
  });
  canvas.addEventListener("pointermove", (event) => {
    if (isTouch(event)) return tellTouch(event, game.exports.cog_web_touch_move);
    moveMouse(event);
    if (event.button >= 0) setMouseButton(event, (event.buttons & mouseButtonBits[event.button]) !== 0);
  });
  canvas.addEventListener("pointerup", (event) => {
    if (isTouch(event)) return liftFinger(event);
    moveMouse(event);
    setMouseButton(event, false);
  });
  // A cancelled finger is lifted as cancelled.
  canvas.addEventListener("pointercancel", (event) => {
    if (isTouch(event)) tellInput(() => game.exports.cog_web_touch_cancel(event.pointerId));
  });

  canvas.addEventListener("wheel", (event) => {
    event.preventDefault();
    const notches = notchesPerDelta[event.deltaMode] ?? notchesPerDelta[0];
    const precise = event.deltaMode === WheelEvent.DOM_DELTA_PIXEL;
    tellInput(() => game.exports.cog_web_mouse_wheel(event.deltaX * notches, -event.deltaY * notches, precise));
  }, { passive: false });

  // The right button opens no context menu, nor does a long touch; the middle button starts no autoscroll, and back
  // and forward leave not the page.
  canvas.addEventListener("contextmenu", (event) => event.preventDefault());
  const preventDefaultUnlessLeftButton = (event) => {
    if (event.button !== 0) event.preventDefault();
  };
  for (const type of ["mousedown", "mouseup", "auxclick"]) canvas.addEventListener(type, preventDefaultUnlessLeftButton);
};
