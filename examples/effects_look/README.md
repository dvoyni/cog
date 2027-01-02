# PROTOTYPE: effects, for cog #2566

Throwaway. It asks how the effects that cog ships look, what they are made of, and which functions they need: fire, smoke,
sparks, an explosion, dust, magic, a pickup, a muzzle flash, rain and snow, by night, by day and in 2D.

    zig build run-effects_look -Doptimize=ReleaseFast

Space goes through 19 steps, each with two sets of settings, A and B, and says what to look at. Tab shows one in place of
the other, V both, C every setting, T slows, P stops, L turns day and night, M the camera, H hides the words. W A S D, Q,
E and a drag fly.

- `fx.h`: the effects, each a table of layers, by the functions that particlefx would have, and their shader.
- `trails.h`: the trails of `prototype/particle-trails`.
- `art.py`: makes `data/effects.png`, all the images, 512 by 512, from noise.
- `flames.py`: makes `data/flames.png`, 32 images of a flame that burns on, from a small fluid simulation. The owner found
  the first fire, four drawn flames that slide and shrink, too poor.

What it fakes: particles are rows of an array and not entities, drawn by one sorted buffer; the soft edge is by the height
over the ground, not by the picture's depth.

## The verdict, 2027-01-02

The owner approved every effect as B shows it, sparks as stretched sprites (A of steps 10 and 11), and the fire at its third
try: flames whose images burn, rising straight, none cut at the top. The answer in full is on cog #2566.
