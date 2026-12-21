// platform's device part of cog.js: what the browser tells of the user's system, a URL opened at the next input, the
// screen wake lock, and vibrate (architecture.md, Platform info and device).

// Copies text into the size bytes at destination, cut at a whole character to leave room for its terminating zero.
function writeSystemText(text, destination, size) {
  const bytes = memoryBytes();
  const { written } = utf8Encoder.encodeInto(text, bytes.subarray(destination, destination + size - 1));
  bytes[destination + written] = 0;
}

// The user's OS, named as cog names it, and its version, as the user agent gives them, which some browsers freeze;
// iOS's before macOS's, whose name its agent holds, and Android's and ChromeOS's before Linux's.
const userAgentSystems = [
  ["iOS", /(?:iPhone|iPad|iPod).* OS (\d+(?:_\d+)*)/],
  ["Android", /Android (\d+(?:\.\d+)*)/],
  ["ChromeOS", /CrOS \S+ (\d+(?:\.\d+)*)/],
  ["Windows", /Windows NT (\d+\.\d+)/],
  ["macOS", /Mac OS X (\d+(?:[._]\d+)*)/],
  ["Linux", /Linux/],
];

cogImports.read_user_os = (name, nameSize, version, versionSize) => {
  for (const [system, pattern] of userAgentSystems) {
    const match = navigator.userAgent.match(pattern);
    if (!match) continue;
    writeSystemText(system, name, nameSize);
    writeSystemText((match[1] ?? "").replaceAll("_", "."), version, versionSize);
    return;
  }
};

cogImports.read_preferred_language = (destination, size) => writeSystemText(navigator.language ?? "", destination, size);

cogImports.hardware_concurrency = () => navigator.hardwareConcurrency ?? 0;

// The device memory's gigabytes, as bytes, which browsers round and cap; 0 where the browser offers none.
cogImports.device_memory = () => (navigator.deviceMemory ?? 0) * 2 ** 30;

// Opens the URL, length bytes at pointer, in a new page at the next input giving user activation, which opening one
// uses up; asked again before it, the last URL asked is opened. The page opened is given no opener, so it cannot
// reach the game's.
cogImports.open_url_at_next_input = (pointer, length) => {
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
  }, true);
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
