// platform's device part of cog.js: a URL opened by an input, the screen wake lock, and vibrate (architecture.md,
// Platform info and device).

// Opens the URL, length bytes at pointer, in a new page, at once where an input giving user activation came just
// before, else at the next, which opening one uses up; asked again before it, the last URL asked is opened. The page
// opened is given no opener, so it cannot reach the game's.
cogImports.open_url_by_input = (pointer, length) => {
  const url = readText(pointer, length);
  atNextInput("open url", () => {
    let opened;
    try {
      opened = window.open(url, "_blank");
    } catch (error) {
      tellRefusal("cog_web_url_refused", error.message);
      return;
    }
    if (opened) opened.opener = null;
    else tellRefusal("cog_web_url_refused", "it opened none, as a popup blocker does");
  }, { consumesActivation: true, justAfterInput: true });
};

// The screen wake lock, held while keep-awake is wanted and the page is visible: the browser releases it as the page
// hides, and it is asked again as the page shows. A browser without one, or refusing it, keeps the screen as it would.
const wakeLock = { wanted: false, held: null, asked: false, watchingVisibility: false };

function askWakeLock() {
  if (!wakeLock.wanted || wakeLock.held || wakeLock.asked || !navigator.wakeLock) return;
  if (document.visibilityState !== "visible") return;
  wakeLock.asked = true;
  navigator.wakeLock.request("screen").then((sentinel) => {
    wakeLock.asked = false;
    // Released before it came, as the page hid: asked again should it show meanwhile.
    if (sentinel.released) {
      askWakeLock();
      return;
    }
    if (!wakeLock.wanted) {
      sentinel.release();
      return;
    }
    wakeLock.held = sentinel;
    sentinel.addEventListener("release", () => {
      if (wakeLock.held === sentinel) wakeLock.held = null;
    });
  }, () => {
    wakeLock.asked = false;
  });
}

cogImports.keep_screen_awake = (awake) => {
  wakeLock.wanted = awake;
  if (!wakeLock.watchingVisibility) {
    wakeLock.watchingVisibility = true;
    document.addEventListener("visibilitychange", askWakeLock);
  }
  if (awake) {
    askWakeLock();
    return;
  }
  const held = wakeLock.held;
  wakeLock.held = null;
  held?.release();
};

cogImports.vibrate = (milliseconds) => {
  if (navigator.vibrate) navigator.vibrate(milliseconds);
};
