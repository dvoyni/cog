// platform's display part of cog.js: the screen the page is on (architecture.md, Window: Display). Its size in pixels
// is its size in CSS pixels times the device pixel ratio. Browsers tell no refresh rate, so it is measured from the
// animation frames' timestamps: one over the median of the intervals between the last frames, which a slow frame or a
// hidden page's gap barely moves.

// The last animation frames' timestamps, in milliseconds, oldest first: at most 33, so 32 intervals.
const animationFrameTimes = [];

// Called with each animation frame's timestamp, as the loop's frames and a test's steps come.
function noteAnimationFrame(timestamp) {
  const last = animationFrameTimes.at(-1);
  if (last !== undefined && timestamp <= last) return;
  animationFrameTimes.push(timestamp);
  if (animationFrameTimes.length > 33) animationFrameTimes.shift();
}

// The screen's size in pixels now, written into *pixels; gives the refresh rate measured so far, in Hz, 0 until two
// animation frames have come.
cogImports.measure_display = (pixels) => {
  const ratio = window.devicePixelRatio;
  const view = new DataView(memoryBytes().buffer);
  view.setInt32(pixels, Math.round(screen.width * ratio), true);
  view.setInt32(pixels + 4, Math.round(screen.height * ratio), true);
  const intervals = animationFrameTimes.slice(1).map((time, i) => time - animationFrameTimes[i]).sort((a, b) => a - b);
  if (intervals.length === 0) return 0;
  const middle = intervals.length >> 1;
  const median = intervals.length % 2 ? intervals[middle] : (intervals[middle - 1] + intervals[middle]) / 2;
  return 1000 / median;
};
