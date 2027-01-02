# PROTOTYPE, throwaway: how trails look, for #2565

Which trail looks right behind a sword, a rocket, a light cycle, a ball with sharp corners, sparks and a 2D ship: 17
steps, each A against B over one motion.

    zig build run-trails_look -Doptimize=ReleaseFast

Space and Backspace go through the steps. V puts A and B side by side, Tab shows one of them and flips. T slows down, P
stops, R makes fewer frames a second. W A S D, Q, E and a drag fly, M gives the camera back, H hides the words, C shows the settings. Every
button changes a setting, backwards with Shift; orange is what differs from what is proposed.

`LOOK_BENCH=<way>,<trails>` prints what 300 frames cost the processor: 0 one buffer for all trails, 1 a mesh for each, 2
one mesh for all.
