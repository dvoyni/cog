// Which loads a run takes, chosen from the frame times of each: the same for a page, where it stands as benchNext, and
// for a desktop program, whose lines run.js hands it. The rules are those of the ticket on how a run is measured.
//
// A load is a number of sprites, or in Text of characters, always a multiple of step. The first is the one every engine is told at; from it the load doubles, or halves,
// until the median frame crosses 1/60 s, then closes in between the last held and the first not, to within 5 %. Where the
// GPU is what limits a scene the mean frame is taken in place of the median, by: "mean": a page then has several frames
// at once and waits long for the next, so that its median tells nothing of how many it draws in a second.
//
// A page may hand its frames over faster than the GPU draws them, and the queue between them grow for seconds. What the
// GPU fell behind by while a load was measured, which run.js finds, is part of what its frames took.
//
// A load at which an engine stopped with an error, breaks, is not held, nor is any above it: neither is given again.
//
// With still the shared load is taken once more at the end, as one more than itself: Text's page where nothing changes.
function startController({ shared, only, by = "median", step = 100, still = false, breaks = Infinity }) {
  const WARM_UP = 2000, LIMIT = 1000 / 60, CLOSE = 1.05, LEAST = step, MOST = 3200000;
  const loads = [];
  const stillCount = (only || shared) + 1;
  let stillLoad;
  // The load after the last: the still page, once, or none.
  const end = () => (count = still && !stillLoad ? stillCount : 0);
  let count = 0, held = 0, missed = 0, again = 0;
  const middleOf = (times) => times.toSorted((a, b) => a - b)[times.length >> 1];
  const typical = (times) => (by === "mean" ? times.reduce((sum, time) => sum + time, 0) / times.length : middleOf(times));
  // The next load after one held or not.
  function choose() {
    if (held && missed && missed / held <= CLOSE) return end();
    const middle = Math.round(Math.sqrt(held * missed) / step) * step;
    count = !missed ? held * 2 : !held ? Math.round(missed / 2 / step) * step : middle;
    if (count < LEAST || count > MOST || count === held || count === missed) return end();
    if (count < breaks) return count;
    missed = count;
    return choose();
  }
  // Given the last load's frame times, in milliseconds, or none at the start, and how much further the GPU was behind at
  // the end of what is measured of them than at its start: the next load, or 0 for the end.
  function next(times, behind = 0) {
    if (count) {
      let passed = 0;
      const measured = [];
      for (const time of times) {
        if (passed >= WARM_UP) measured.push(Math.round(time * 1000) / 1000);
        passed += time;
      }
      // A frame may take longer than a load's whole time, as while an engine makes room for its sprites: the load is
      // then taken again, and an engine that never gets past it does not hold it. So is one with a frame of a second
      // among short ones.
      const isStalled = measured.length < 3 || Math.max(...measured) > Math.max(1000, 10 * middleOf(measured));
      if (isStalled && ++again < 5) return count;
      again = 0;
      const load = { count, times: measured, ...(behind > 0 && { behind: Math.round(behind) }) };
      if (still && count === stillCount) {
        stillLoad = load;
        return end();
      }
      loads.push(load);
      if (only) return end();
      if (measured.length && typical(measured) + behind / measured.length <= LIMIT) held = count;
      else missed = count;
      return choose();
    }
    return (count = only || shared);
  }
  return { loads, next, WARM_UP, current: () => count, result: () => ({ held, loads, ...(stillLoad && { still: stillLoad }) }) };
}
if (typeof module !== "undefined") module.exports = { startController };
