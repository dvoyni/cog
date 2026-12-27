// The clock of a run (clock.h), for the engines in JavaScript.
const LOAD_MS = 6000;
let times = null, start = -1, last;

// Called once as each frame begins, now in milliseconds: the number of sprites from this frame on, 0 to end, or -1 for
// as many as before.
export function clockFrame(now) {
  if (times && start < 0) {
    start = last = now;
    return -1;
  }
  if (times) {
    times.push(now - last);
    last = now;
    if (now - start < LOAD_MS) return -1;
  }
  const next = window.benchNext(times ?? []);
  times = [];
  start = -1;
  return next;
}
