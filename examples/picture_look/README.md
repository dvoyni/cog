# PROTOTYPE, throwaway: how a camera's picture looks, for #2550

Which curve, how much bloom, what at bright edges, cut-outs and fading levels: 21 steps, each A against B.

    zig build run-picture_look -Doptimize=ReleaseFast

Space and Backspace go through the steps. Tab flips A and B in place, V splits the picture between them, B shows the
same part of both, L is the lens, F held moves it, H hides the words, M moves the camera, WASD with Q and E fly, a drag
looks round. Every button changes a setting, backwards with Shift; orange is what differs from what is proposed.

What is not in the branch: `data/`, 24 MB of models and pictures, which git ignores. It is in
`~/.cache/cog-research/picture-look-tree/examples/picture_look/data/`, with Blender's table made from
`AgX_Base_sRGB.cube` as half floats.

It is not how cog will do it: `include/look.h` is a global, `lit.wgsl` alone cuts and fades by samples, and gfx's
`RGB10A2` means RG11B10 here.

## The verdict

The owner, 2027-01-02, after running it: **agreed with every pick, and every one of them is to be a setting a game can change.**

| | By default | Also offered |
|---|---|---|
| Curve | Khronos' PBR Neutral with its darks kept | AgX as Godot works it out, Khronos' own PBR Neutral, a plain cut as today |
| Exposure | 0 stops, moved by the game alone | any number of stops |
| Bloom | a share of everything, 5 %, over 6 levels | only what is over 1, added; any strength and width |
| Tiny bright lights in the bloom | as they are | held steady, which also takes the glow from every small lamp |
| Bright edges, 4 samples | samples weighted as they are averaged | the GPU's own mean |
| Cut-outs and fading levels, 4 samples | by samples | whole pixels, as today |
| Noise against rings | on, up to 1/255 either way | off |
| Format | RGBA16F | RG11B10, half the memory, no difference seen |
| Scale | 1 | less, visibly softer at 0.7 |

**Why not AgX,** though Blender has it: it dulls every colour, yellow to ochre and white to grey, and takes the orange from a sunset. Khronos' Neutral keeps colours but subtracts up to 0.04, which turns a night nearly black. Without that part:

```wgsl
fn neutral_with_darks(c: vec3f) -> vec3f {
  let p = max(c.r, max(c.g, c.b));
  if p < 0.8 { return c; }
  let n = 1.0 - 0.04 / (p - 0.6);
  let g = 1.0 - 1.0 / (0.15 * (p - n) + 1.0);
  return mix(c * n / p, vec3f(n), g);
}
```

Below 0.8 it changes nothing, so the curve leaves most of a scene that was fine without HDR as it was, and a brand's colour stays itself. White, at exactly 1, comes out at 0.9. 0.8, where it starts to bend, and 0.15, how fast a bright colour goes to white, are settings too.

**Left out:** Blender's own AgX table, which looks almost as Godot's does and is a file of 1.4 MB, ACES, and an exposure that moves by itself: a game that moves it as the player goes indoors is enough.

**Not measured:** what this curve costs. It is simpler than AgX, which costs 0.43 ms more than a copy on the small Radeon.
