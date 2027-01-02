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
