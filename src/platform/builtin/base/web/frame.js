// platform's frames in cog.js: the animation frame cog_test_run's steps wait for, the frames' timestamps, and whether
// the game has stopped (architecture.md, Main loop and Testing).

// Whether the game's frames have stopped: it quit, trapped or failed, or main returned without cog_run. Nothing calls
// into it after.
let gameStopped = false;

// The last animation frames' timestamps, in milliseconds, oldest first: at most 33, so 32 intervals.
const animationFrameTimes = [];

// Called with each animation frame's timestamp, as the loop's frames and a test's steps come.
function noteAnimationFrame(timestamp) {
  const last = animationFrameTimes.at(-1);
  if (last !== undefined && timestamp <= last) return;
  animationFrameTimes.push(timestamp);
  if (animationFrameTimes.length > 33) animationFrameTimes.shift();
}

// The next animation frame, which suspends the game until it comes.
const waitForNextFrame = () =>
  new Promise((resolve) =>
    requestAnimationFrame((timestamp) => {
      noteAnimationFrame(timestamp);
      resolve();
    }));
cogImports.wait_for_frame = makeSuspendingImport(waitForNextFrame);
