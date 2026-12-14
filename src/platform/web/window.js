// platform's window part of cog.js: the page's canvas as the window, and the page's focus and visibility as the
// window's focus and the app's lifecycle (architecture.md, Window, Window events and lifecycle). The canvas's pixels
// are its box times the device pixel ratio, measured as each frame begins; the window's size sizes its box in CSS
// pixels; the title is the page's. The page's focus and blur events tell the game at once, and so does a hidden page,
// whose frame running the last update runs inside the visibility change, since animation frames stop once it is
// hidden.

// The canvas's content box in CSS pixels as laid out now: its computed width and height, less its padding and border
// where box-sizing counts them in; 0 by 0 while it is not laid out, as under display: none.
function canvasBox() {
  const style = getComputedStyle(page.canvas);
  const length = (property) => parseFloat(style.getPropertyValue(property)) || 0;
  const side = (size, start, end) => {
    let value = length(size);
    if (style.boxSizing === "border-box")
      value -= length(`padding-${start}`) + length(`padding-${end}`) +
        length(`border-${start}-width`) + length(`border-${end}-width`);
    return Math.max(value, 0);
  };
  return { width: side("width", "left", "right"), height: side("height", "top", "bottom") };
}

cogImports.measure_canvas = (pixels) => {
  const ratio = window.devicePixelRatio;
  const box = canvasBox();
  const width = Math.round(box.width * ratio), height = Math.round(box.height * ratio);
  if (page.canvas.width !== width) page.canvas.width = width;
  if (page.canvas.height !== height) page.canvas.height = height;
  const view = new DataView(memoryBytes().buffer);
  view.setInt32(pixels, width, true);
  view.setInt32(pixels + 4, height, true);
  return ratio;
};

// The box of width by height pixels at the device pixel ratio now, its padding and border left outside it.
cogImports.size_canvas = (width, height) => {
  const ratio = window.devicePixelRatio;
  page.canvas.style.boxSizing = "content-box";
  page.canvas.style.width = `${width / ratio}px`;
  page.canvas.style.height = `${height / ratio}px`;
};

cogImports.set_page_title = (pointer, length) => {
  document.title = readText(pointer, length);
};

cogImports.has_webgpu = () => navigator.gpu !== undefined;

cogImports.page_has_focus = () => document.hasFocus();

// Calls tell, which tells the game of the page and gives whether it runs on, unless the game has stopped. Its giving
// false stops it, as once the game has quit, and so does a trap, or any other exception, logged as in a frame.
function tellGame(tell) {
  if (gameStopped) return;
  try {
    if (tell()) return;
  } catch (error) {
    console.error(error);
  }
  gameStopped = true;
}

// Once, as cog_run or cog_test_run starts the loop.
cogImports.watch_page_focus_and_visibility = () => {
  const tellFocus = (focused) => () => {
    game.exports.cog_web_focus_changed(focused);
    return true;
  };
  addEventListener("focus", () => tellGame(tellFocus(true)));
  addEventListener("blur", () => tellGame(tellFocus(false)));
  document.addEventListener("visibilitychange", () =>
    tellGame(() => game.exports.cog_web_visibility_changed(document.visibilityState === "hidden")));
};

// Fullscreen, the canvas's own: entered at the next input giving user activation, which browsers ask for it, and left
// at once. Whether the canvas is fullscreen follows the browser, so the user's Escape, or a refusal, reads false.

cogImports.canvas_is_fullscreen = () => document.fullscreenElement === page.canvas;

cogImports.ask_fullscreen = (fullscreen) => {
  const isFullscreen = cogImports.canvas_is_fullscreen();
  if (!fullscreen) {
    cancelAtNextInput("fullscreen");
    if (isFullscreen) document.exitFullscreen().catch(() => {});
    return;
  }
  if (isFullscreen) return;
  atNextInput("fullscreen", () => {
    if (!page.canvas.requestFullscreen) {
      tellRefusal("cog_web_fullscreen_refused", "the browser offers no fullscreen to a canvas");
      return;
    }
    page.canvas.requestFullscreen().catch((error) => tellRefusal("cog_web_fullscreen_refused", error.message));
  }, true);
};
