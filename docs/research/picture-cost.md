# What a camera's picture costs

Research for [picture: what it costs, HDR, smooth edges, extra outputs and each post effect, in time and memory](https://github.com/dvoyni/cog/issues/2548), of the map [a camera's picture, in HDR, with smooth edges and several outputs, brought to the screen by a stack of post effects](https://github.com/dvoyni/cog/issues/2120), measured on 2027-01-02. It decides nothing: the last section is a proposal, and the owner decides.

## Summary

**Off, the GPU draws today's passes, the processor pays at most 0.3 µs a camera, and a 2D game on the web about 1.2 KB in gzip, if it is linked apart as shadows are. On the small Radeon at 1080p an HDR picture with tone mapping adds 0.45 ms, 4 samples add 1.87 over land and 1.06 over props, each step over the whole picture about 0.4, and a bloom 1.80. RG11B10 takes half the memory and a sixth to two fifths less time. The dear mistakes are three: alpha to coverage that does not drop clear pixels, extra outputs with 4 samples on a phone, and samples stored when nobody reads them.**

What each part adds to a frame, GPU ms, at 1920 × 1080, and at 1640 × 720 on the phone. "Land" is the land of `bench/terrain/` seen from the ground, "props" the 10,000 of `bench/lods/`:

| | Small Radeon, land | props | Chromium on it, land | GeForce, land | Phone, land with no maps |
|---|---|---|---|---|---|
| Today, the whole frame | 4.31 | 4.37 | 5.47 | 0.172 | 13.6 |
| RGBA16F in place of 8 bits, nothing else | +0.11 | +0.10 | +0.11 | −0.001 | +0.1 |
| **RGBA16F and a tone mapping step** | **+0.45** | **+0.38** | **+0.45** | **+0.014** | **+1.8** |
| RG11B10 and the same step | +0.28 | +0.24 | +0.27 | +0.015 | +1.5 |
| 4 samples, 8 bits, resolved into the target | +1.42 | +0.90 | +1.59 | +0.043 | +4.3 |
| **4 samples, RGBA16F and tone mapping** | **+2.33** | **+1.44** | **+2.25** | **+0.098** | **+12.4** |
| 4 samples, RG11B10 and tone mapping | +1.96 | +1.17 | +1.90 | +0.068 | +8.3 |
| The same as RGBA16F, 4 samples, at scale 0.7 | −0.48 | −0.23 | −1.22 | −0.030 | +1.9 |
| at scale 0.5 | −2.25 | −1.18 | −3.06 | −0.088 | −3.6 |
| One step more over the whole picture, RGBA16F | +0.38 | – | +0.38 | +0.026 | +2.5 |
| The chain of 6 levels, filled | +0.45 | – | +0.41 | +0.030 | +4.1 |
| A bloom of 6 levels | +1.80 | – | +1.73 | +0.081 | +13.8 |
| A normal output, 1 sample | +0.04 | +0.04 | +0.04 | +0.004 | +0.7 |
| **A normal output, 4 samples** | +0.75 | +0.47 | +0.55 | +0.049 | **+12.2** |

The ticket's questions, one by one:

- **Off.** The frame is today's, pass for pass. The code weighs 0.6 KB in gzip where only gfx learns what it needs, 1.1 to 1.2 with scene's hooks, 4.6 to 5.0 if every game links all of it, and 5.7 in a game that registers the whole of 3D.
- **The format.** RGBA16F itself adds 0.11 ms on the small Radeon, RG11B10 nothing. The step that brings the picture to the target costs more than the format does.
- **4 samples** cost the small Radeon a fifth to a half of the frame, by how many edges there are, and the phone nearly as much again as the whole frame with RGBA16F. There RG11B10 saves 4 ms.
- **Scale.** At 0.7 an RGBA16F picture with 4 samples and tone mapping is cheaper than today's frame on both GPUs over land. At 0.5 it takes half of today's.
- **Extra outputs** are all but free with 1 sample. With 4 each costs the small Radeon half a millisecond to one, most of it the resolving. One that no shader writes still costs two fifths of that.
- **Two steps against one shader:** 0.38 ms more on the small Radeon and 2.5 on the phone. The second curve in the same shader is free. So joining steps is worth it only for a long stack.
- **Tone mapping before the resolve** costs nothing more on a desktop with RGBA16F, and over land it is cheaper. A resolve that weighs bright samples down does the same for the edges, goes before any effect, and costs 0.09 ms on the small Radeon and 3.0 on the phone.
- **The levels of a bloom are nearly free after the second.** From 3 to 8 they add 0.12 ms on the small Radeon. What costs is the first level.
- **Alpha to coverage by itself is twice as dear as `discard`** over foliage on the small Radeon: 12.42 ms against 6.54. With the clear pixels dropped as well it is 7.19.
- **Memory:** at 1080p RGBA16F takes 16 MB, and with 4 samples 103 with its depth; RG11B10 8 and 63. At 1440p 28 and 183, 14 and 113.

**Not measured:** other phones, a phone's browser, a hot phone, Intel's GPUs, macOS, iOS, Windows, Safari, Firefox, attachments with no memory behind them, and how any of it looks in motion.

## Off

A camera with no picture draws today's passes, so its frame on the GPU is the same one, which was not timed apart. What may cost is code. A throwaway prototype of the whole feature over cog 0.2.0 was weighed and timed: a component of the picture and one of the effects, tone mapping and bloom as materials, the swapped textures, the chain, the outputs by name, and what gfx lacks today for them. It draws, with 1 sample and with 4.

| Gzip, bytes | Today | What gfx needs alone | All, linked apart as shadows are | All, in every game |
|---|---|---|---|---|
| minimal | 365,321 | +634 | **+1,128** | +4,641 |
| sprites | 370,068 | +557 | **+1,124** | +4,601 |
| ui | 380,482 | +620 | **+1,238** | +4,953 |
| wickwalk | 385,949 | +646 | **+1,174** | +4,947 |
| models | 507,261 | +709 | +5,652 | +5,324 |
| shadows | 506,393 | +719 | +5,818 | +5,444 |
| terrain | 533,344 | +572 | +5,734 | +5,309 |

- The last three register all of 3D, so they carry the effects either way. `cog.js` does not change. The figures move by a few hundred bytes with nothing but the order of the code, as gzip has it. In Brotli the three columns are 0.4, 1.0 and 4.3 KB for minimal.
- **On the processor** `render_forward` with one camera and one cube took 12.3 µs today and 12.5 with the prototype, at its least, of five runs by turns each, and four cameras took as long with the prototype as without.

## The picture

What is added to today's frame, GPU ms. "No step" leaves the picture where it is, so it shows the format alone. "Tone" is one step over the whole picture that maps it into the target, with Reinhard's curve.

| | Small Radeon, land | from the air | props | props at 1440p | Chromium, land | props | GeForce, land | props |
|---|---|---|---|---|---|---|---|---|
| **Today** | 4.31 | 4.93 | 4.37 | 5.70 | 5.47 | 4.50 | 0.172 | 0.300 |
| 8 bits, copied | +0.26 | +0.25 | +0.22 | +0.39 | +0.24 | +0.23 | +0.015 | +0.016 |
| RGBA16F, no step | +0.11 | +0.11 | +0.10 | +0.19 | +0.11 | +0.11 | −0.001 | −0.002 |
| RGBA16F, tone | +0.45 | +0.44 | +0.38 | +0.67 | +0.45 | +0.38 | +0.014 | +0.014 |
| RG11B10, no step | 0 | +0.01 | 0 | 0 | +0.01 | 0 | −0.001 | −0.003 |
| RG11B10, tone | +0.28 | +0.27 | +0.24 | +0.42 | +0.27 | +0.23 | +0.015 | +0.013 |
| 4 samples, 8 bits into the target | +1.42 | +2.02 | +0.90 | +1.44 | +1.59 | +0.94 | +0.043 | +0.088 |
| 4 samples, 8 bits, copied | +1.67 | +2.29 | +1.13 | +1.84 | +1.83 | +1.17 | +0.067 | +0.113 |
| 4 samples, RGBA16F, no step | +1.98 | +2.68 | +1.16 | +2.14 | +1.91 | +1.19 | +0.085 | +0.136 |
| 4 samples, RGBA16F, tone | +2.33 | +3.12 | +1.44 | +2.64 | +2.25 | +1.46 | +0.098 | +0.154 |
| 4 samples, RG11B10, no step | +1.69 | +2.25 | +0.92 | +1.64 | +1.63 | +0.96 | +0.052 | +0.095 |
| 4 samples, RG11B10, tone | +1.96 | +2.54 | +1.17 | +2.06 | +1.90 | +1.19 | +0.068 | +0.112 |
| Scale 0.7, RGBA16F, tone | −1.74 | −2.06 | −0.82 | −1.07 | −2.30 | −0.87 | −0.067 | −0.031 |
| scale 0.5 | −2.83 | −3.30 | −1.53 | −2.10 | −3.68 | −1.60 | −0.110 | −0.071 |
| scale 0.7, 4 samples | −0.48 | −0.66 | −0.23 | −0.09 | −1.22 | −0.27 | −0.030 | +0.045 |
| scale 0.5, 4 samples | −2.25 | −2.65 | −1.18 | −1.47 | −3.06 | −1.25 | −0.088 | −0.020 |
| scale 0.7, RG11B10 | −1.82 | −2.14 | −0.88 | −1.19 | −2.38 | −0.93 | −0.071 | −0.034 |
| scale 0.7, 4 samples, RG11B10 | −0.82 | −0.97 | −0.31 | −0.29 | −1.41 | −0.39 | −0.041 | +0.028 |

- **RG11B10 costs the small Radeon what 8 bits do.** RGBA16F adds 0.1 ms to write and 0.07 more to read. With 4 samples RG11B10 saves 0.25 to 0.5 ms.
- **4 samples cost more over land than over props,** 1.4 to 2.0 ms against 0.9 to 1.2. The land's triangles are small, so more pixels hold an edge.
- **At 1440p** all of it grows with the pixels, by 1.5 to 1.9 for 1.8 times as many.
- **The depth and the samples need not be stored,** and today's gfx always stores them. On both desktop GPUs it makes no difference, −0.01 ms. On the phone it costs **7.8 ms** with 4 samples and RGBA16F, and nothing with 1.
- **The small Radeon has one oddity:** the runs agree within 0.02 ms, but with 4 samples a case takes 0.3 to 0.7 ms more in some programs, for as long as they live. Likely it is where its textures lie in memory, which was not looked into. Chromium on the same GPU never does it.
- **The GeForce in Chromium,** over land: today 0.165 ms, RGBA16F and tone mapping 0.017 more, and with 4 samples 0.083, as natively.

## Extra outputs

Over RGBA16F with a tone mapping step, and 1 sample or 4. What is added to the same picture with no output, GPU ms:

| | Small Radeon, land | props | Chromium, land | GeForce, land | props | Phone, land |
|---|---|---|---|---|---|---|
| 1 sample: RGBA8, and no shader writes it | 0 | 0 | 0 | +0.003 | 0 | +0.4 |
| a normal in RGBA8 | +0.04 | +0.04 | +0.04 | +0.004 | 0 | +0.7 |
| in RG16F | +0.04 | +0.04 | +0.05 | +0.005 | 0 | – |
| in RGBA16F | +0.04 | +0.05 | +0.06 | +0.008 | +0.004 | +0.8 |
| a normal and one more, both RGBA8 | +0.19 | +0.08 | +0.08 | +0.010 | +0.007 | +1.1 |
| 4 samples: RGBA8, and no shader writes it | +0.35 | +0.20 | +0.20 | +0.019 | +0.020 | – |
| a normal in RGBA8 | +0.75 | +0.47 | +0.55 | +0.049 | +0.042 | **+12.2** |
| in RG16F | +0.78 | +0.47 | +0.58 | +0.050 | +0.042 | – |
| in RGBA16F | +0.94 | +0.66 | +1.04 | +0.127 | +0.080 | +12.6 |
| a normal and one more, both RGBA8 | +1.77 | +1.27 | +1.09 | +0.135 | +0.092 | +14.4 |
| a normal in RGBA8, not resolved | +0.12 | +0.16 | +0.08 | +0.001 | +0.028 | +11.4 |
| Over RG11B10: a normal in RGBA8, 1 sample | +0.04 | +0.04 | +0.04 | +0.001 | 0 | +0.2 |
| and 4 | +0.83 | +0.41 | +0.56 | +0.033 | +0.027 | +5.6 |

- **On the phone the first output with 4 samples costs 12.2 ms, and the second only 2.4.** Resolving it is a small part. Likely the picture and the output no longer fit in what the GPU keeps for a tile, so it works in smaller tiles. Over RG11B10 the output costs half as much.
- **How many there may be:** WebGPU promises [32 bytes a sample](https://www.w3.org/TR/webgpu/#dom-supported-limits-maxcolorattachmentbytespersample) for all a pass writes. RGBA16F, RG11B10 and RGBA8 each [count as 8](https://www.w3.org/TR/webgpu/#render-target-pixel-byte-cost), RG16F as 4. So the picture and three outputs in RGBA8 fit everywhere.

## Steps over the whole picture

What is added to a picture with no step at all, GPU ms, over land:

| | Small Radeon, RGBA16F | RG11B10 | Chromium, RGBA16F | RG11B10 | GeForce, RGBA16F | RG11B10 | Phone, RGBA16F |
|---|---|---|---|---|---|---|---|
| A copy | +0.33 | +0.27 | +0.32 | +0.25 | +0.019 | +0.015 | +1.8 |
| Tone mapping, Reinhard | +0.34 | +0.27 | +0.33 | +0.26 | +0.020 | +0.019 | +1.8 |
| ACES | +0.35 | +0.29 | +0.34 | +0.29 | +0.021 | +0.021 | +1.7 |
| AgX | +0.77 | +0.77 | +0.76 | +0.76 | +0.024 | +0.022 | +3.9 |
| Tone mapping and a vignette in one shader | +0.35 | +0.28 | +0.33 | +0.27 | +0.023 | +0.023 | +1.8 |
| The same in two steps | +0.72 | +0.54 | +0.70 | +0.53 | +0.046 | +0.036 | +4.3 |
| Tone mapping after 1 swap | +0.74 | +0.55 | +0.72 | +0.54 | +0.045 | +0.035 | +4.0 |
| after 4 | +1.94 | +1.40 | +1.89 | +1.35 | +0.118 | +0.076 | +11.4 |
| after 8 | +3.54 | +2.54 | +3.46 | +2.44 | +0.205 | +0.126 | +19.1 |

- **The curve is not what costs.** Reinhard's and ACES's take as long as a plain copy. AgX takes 0.4 to 0.5 ms more on the small Radeon and 2.1 on the phone, for its logarithm and its powers.
- **Every swap costs the same,** 0.4 ms on the small Radeon in RGBA16F and 0.28 in RG11B10. It is nearly all reading and writing the whole picture, so it is less at a smaller scale.
- **On the processor** a step takes about 2 µs on the desktop, about 7 µs in Chromium, whose clock has steps of 5, and 40 to 120 on the phone.

## Tone mapping and the resolve

4 samples, over land and props, GPU ms of the whole frame:

| | Small Radeon, land | props | Chromium, land | GeForce, land | props | Phone, land |
|---|---|---|---|---|---|---|
| RGBA16F: resolved by the GPU, then tone mapping | 6.41 | 5.82 | 7.72 | 0.277 | 0.462 | 26.1 |
| tone mapping of each sample, which resolves too | −0.17 | 0 | −0.16 | −0.039 | −0.034 | +0.7 |
| a resolve of cog's that weighs the bright down, then tone mapping | +0.09 | +0.16 | +0.09 | −0.002 | −0.002 | +3.0 |
| resolved by the GPU, and the samples stored too | −0.01 | 0 | 0 | −0.007 | −0.006 | +7.9 |
| RG11B10: resolved by the GPU, then tone mapping | 6.06 | 5.56 | 7.38 | 0.244 | 0.420 | – |
| tone mapping of each sample | +0.03 | +0.11 | +0.02 | −0.025 | −0.019 | – |
| the weighed resolve, then tone mapping | +0.16 | +0.22 | +0.15 | −0.003 | −0.002 | – |

**What it is for.** An edge between something of brightness 8 and something of 0.1, as the screen shows it, of 255, by how much of the pixel the bright one covers. Calculated, not taken from a picture:

| | Dark alone | a quarter | a half | three quarters | Bright alone |
|---|---|---|---|---|---|
| Reinhard, after the resolve | 85 | **214** | 231 | 238 | 242 |
| of each sample | 85 | 147 | 186 | 216 | 242 |
| after the weighed resolve | 85 | 147 | 186 | 216 | 242 |
| ACES, after the resolve | 99 | **246** | 252 | 254 | 255 |
| of each sample | 99 | 159 | 198 | 229 | 255 |
| after the weighed resolve | 99 | 195 | 230 | 247 | 255 |

After a plain resolve a pixel a quarter covered is nearly as bright as a full one, so the edge has one step in place of four, and looks as if it had no smoothing. The weighed resolve, each sample by `1 / (1 + its brightest channel)`, is exact for Reinhard and goes most of the way for ACES.

- Tone mapping of each sample is the cheapest, but it must then be the only effect: bloom and fog need the bright picture before it, with one value a pixel.
- The phone keeps the samples only for as long as a tile is drawn. Both of cog's ways must store them. That alone costs it little, for tone mapping of each sample adds 0.7 ms. Storing them and resolving them as well costs 7.9.

## Depth that an effect reads

4 samples of RGBA16F and a tone mapping step, and what is added when an effect, or a later camera, needs the depth, GPU ms. WebGPU has no resolve of depth, so [a pass of cog's writes `frag_depth`](https://github.com/dvoyni/cog/issues/2547) from the farthest of the 4 samples:

| | Small Radeon, land | props | Chromium, land | GeForce, land | props | Phone, land |
|---|---|---|---|---|---|---|
| The depth stored, and not dropped | 0 | 0 | 0 | 0 | 0 | +0.3 |
| **and brought to 1 sample** | **+0.66** | **+0.53** | **+0.66** | **+0.034** | **+0.037** | **+3.7** |
| With 1 sample: stored | 0 | 0 | 0 | −0.002 | 0 | 0 |

- It costs the small Radeon more than a step over the picture does. An effect that reads the samples itself needs no such pass.
- The depth it gives was checked against that of a camera with 1 sample, over land on both GPUs: nowhere nearer, and within 0.001 in all but 0.07 % of the pixels.

## The chain and a bloom

Over RGBA16F and tone mapping, over land. The chain starts at half the picture's size. "Filled" takes each level from the one above with one read. The bloom goes down with 13 reads, goes up with 9, adding each level to the one above, and is mixed in by the tone mapping step. What is added, GPU ms:

| Levels | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Small Radeon, filled | +0.27 | +0.38 | +0.40 | +0.42 | +0.44 | +0.45 | +0.46 | +0.47 |
| bloom | +0.99 | +1.56 | +1.71 | +1.76 | +1.79 | +1.80 | +1.82 | +1.83 |
| Chromium, filled | +0.27 | +0.36 | +0.39 | +0.40 | +0.41 | +0.41 | +0.41 | +0.41 |
| bloom | +1.00 | +1.53 | +1.67 | +1.70 | +1.72 | +1.73 | +1.73 | +1.74 |
| GeForce, filled | +0.011 | +0.020 | +0.023 | +0.026 | +0.027 | +0.030 | +0.031 | +0.034 |
| bloom | +0.034 | +0.053 | +0.066 | +0.071 | +0.076 | +0.081 | +0.083 | +0.089 |
| Phone, filled | +0.9 | – | +2.9 | – | – | +4.1 | – | +4.3 |
| bloom | +6.4 | – | +10.8 | – | – | +13.8 | – | +15.6 |

A bloom of 6 levels in other ways:

| | Small Radeon | Chromium | GeForce | Phone |
|---|---|---|---|---|
| 13 reads down, 9 up | +1.80 | +1.73 | +0.081 | +13.8 |
| 4 reads down | +1.11 | +1.04 | +0.059 | +9.2 |
| 13 down, and 9 reads in the last step too | +2.68 | +2.59 | +0.102 | +15.5 |
| RG11B10, 13 down | +1.22 | +1.15 | +0.058 | +9.0 |
| RG11B10, 4 down | +0.82 | +0.75 | +0.049 | +7.7 |

- **The phone pays for every level of a bloom,** about a millisecond for its two passes, however small it is.
- **The last read up to the full size** is worth keeping to one: nine there cost the small Radeon 0.87 ms, half as much as the whole bloom.
- As an effect of its own, and not inside the tone mapping step, a bloom costs one swap more: 0.4 ms on the small Radeon and 2.2 on the phone, from the steps' table.
- The levels were textures of their own. In one texture with levels they may cost a little less or more.

## Cut-out foliage

4000 bushes of 6 cards within 60 m, seen from 3.6 m up, GPU ms of the whole frame:

| | Small Radeon | with RGBA16F and tone mapping | Chromium | GeForce | Phone |
|---|---|---|---|---|---|
| Solid cards, 1 sample | 3.95 | 4.36 | 4.14 | 0.145 | 14.5 |
| `discard`, 1 sample, as today | 6.11 | 6.52 | 6.41 | 0.178 | 38.5 |
| Solid cards, 4 samples | 4.57 | 5.09 | 4.76 | 0.169 | 18.6 |
| `discard`, 4 samples | 6.54 | 7.10 | 6.83 | 0.206 | 70.2 |
| **Alpha to coverage** | **12.42** | **13.06** | **13.26** | 0.283 | **96.7** |
| with the alpha sharpened to a pixel's width | 11.88 | 12.44 | 12.62 | 0.268 | 94.9 |
| **and clear pixels dropped with `discard`** | **7.19** | **7.76** | **7.48** | **0.225** | **72.7** |
| The shader writes `sample_mask`, and drops clear pixels | 7.41 | 7.99 | 7.71 | 0.228 | 73.1 |

- **Alpha to coverage must drop what is clear.** Without `discard` a pixel that covers no sample still takes its whole way: 5.88 ms more than `discard` on the small Radeon. With it the smooth edge costs 0.64.
- **With RG11B10 it cannot be had.** WebGPU asks that the [first target have an alpha channel](https://www.w3.org/TR/webgpu/#abstract-opdef-validating-gpurenderpipelinedescriptor). Chromium refuses the pipeline, and wgpu-native lets it pass. Writing [`sample_mask`](https://www.w3.org/TR/WGSL/#sample-mask-builtin-value) from the same alpha works with every format and gives the same edge, for 0.23 ms more on the small Radeon and nothing on the GeForce and the phone.

## Memory

MB (1024 × 1024 bytes), over what the camera takes today, which is the target and one depth of 8 or 14. cog's own count of its textures, the same as calculated:

| | 1920 × 1080 | 2560 × 1440 |
|---|---|---|
| 8 bits | 7.9 | 14 |
| RG11B10 | 7.9 | 14 |
| RGBA16F | 16 | 28 |
| 4 samples, 8 bits into the target, with its depth | 55 | 98 |
| 4 samples, RG11B10, resolved, with its depth | 63 | 113 |
| 4 samples, RGBA16F, resolved, with its depth | 103 | 183 |
| the same at scale 0.7 | 46 | 82 |
| at scale 0.5 | 20 | 35 |
| A second texture to swap, RGBA16F; RG11B10 | 16; 7.9 | 28; 14 |
| The chain of 8 levels from half, RGBA16F; RG11B10 | 5.3; 2.6 | 9.4; 4.7 |
| A normal in RGBA8, 1 sample | 7.9 | 14 |
| and 4, resolved | 40 | 70 |

**What is really taken moves in steps of 256 MB.** wgpu-native takes memory in large blocks and cuts textures from them. On both GPUs the driver's count stood still for most rows, and grew by 256 when 4 samples of RGBA16F met a normal at 1080p, or 4 samples of anything at 1440p and scale 1.

## Machines and method

- **The small Radeon:** the one inside a Ryzen 9 7950X3D, RADV, Mesa 25.2.8. **The GeForce:** an RTX 4070 SUPER, driver 620.85.02, which also drives the display. Linux 7.0.0. **Chromium** 160.0.8195.19 through Playwright, on the small Radeon, and on the GeForce for the picture over land alone. **The phone:** a moto g06, Mali-G52 MC2, its numbers as advice alone.
- **The code** is a throwaway copy of cog at `169750e39`, with what gfx lacks added: attachments that are not stored, a mask for outputs a shader does not write, RG11B10, alpha to coverage. ReleaseFast, and ReleaseSmall on the web. The lit and terrain shaders are cog's, with a second output added.
- **GPU time** is from the first pass's beginning to the last one's end: cog's own metric, and timestamps put into the page's calls in Chromium. Each case ran for 30 to 40 ms at a time, 150 in Chromium and 200 on the phone, in 9 rounds by turns, 7 in Chromium and 3 on the phone. Each program ran three times.
- **The tables give, of the three runs, the middle one's least round,** a round being the middle of its frames, and what is added is taken inside each run, so that two runs are never compared. What is added differs between the runs by 0.05 ms at most on the small Radeon, but for the oddity above, by 0.02 on the GeForce, 0.08 in Chromium, and on the phone mostly by under 0.5 and by 2 at most.
- **One thing was measured at a time,** once the processor was under 4 % busy. Runs during which all programs together took more than 6 % of it, 10 on the GeForce and 11 in Chromium, were taken again.
- The desktop session was restarted once, after the native runs and part of Chromium's. Chromium's runs on the GeForce and all of the depth's were taken after it. The run it cut was taken again, and no run is compared with another.
- Today's case ran first and last in every picture run, and agreed to 0.003 ms on both GPUs.
- Every case was looked at in a picture before it was timed, but for the depth's, whose numbers were checked.
- RG11B10 needs the WebGPU feature [`rg11b10ufloat-renderable`](https://www.w3.org/TR/webgpu/#rg11b10ufloat-renderable). All three GPUs have it here, and so does Chromium. [It has no alpha and nothing below 0](https://github.com/dvoyni/cog/issues/2547), and its blue has 5 bits of fraction and its red and green 6, so a slow gradient may show bands, which was not looked into.

## Not measured

- Other phones, any phone's browser, a phone held hot, Intel's and Apple's GPUs, macOS, iOS, Windows, Safari and Firefox.
- [Attachments that take no memory](https://github.com/dvoyni/cog/issues/2547), `TransientAttachment`. wgpu-native aborts on them today.
- The props on the phone had 2000 in place of 10,000, and its land no maps. With three maps its frame takes 150 ms, and the picture is lost in it.
- Two cameras with pictures in one frame, and how long the first frame with a picture takes to compile its pipelines.
- The bands of RG11B10, and how bloom flickers over small bright things.

## Proposal

1. **Link it apart,** as shadows are: `cog_plugin_register_builtins_3d` brings it, and a 2D game pays about 1 KB.
2. **RGBA16F is the format by default,** and RG11B10 is the game's to choose, falling back to RGBA16F where the device lacks it. RG11B10 is cheaper everywhere, but it has no alpha and may show bands. On a phone it is worth most with 4 samples.
3. **1 sample by default, 4 by choice.** Scale 1 by default.
4. **cog resolves a float picture itself, weighing bright samples down,** before the first effect. It costs 0.1 to 0.2 ms on the small Radeon, and no effect need know of samples. Let it be a setting, on by default, for the phone's 3.0 ms. An 8-bit picture is resolved by the GPU.
5. **Do not store what nobody reads:** the samples after a resolve, and a depth no effect asks for. Bring depth to 1 sample only when something asks for it.
6. **Cut-outs write `sample_mask` from a sharpened alpha and drop clear pixels,** in place of alpha to coverage. It is one way for every format, and the pipeline needs no new state.
7. **Each effect is a step of its own,** with no joining of shaders. cog's bloom may hand its last level to the next step later, if 0.4 ms is ever missed.
8. **Bloom:** 6 levels, 13 reads down and 9 up, one read at the full size, all settings. 4 reads down for a phone.
9. **Extra outputs only when an effect reads them,** at most three, RGBA8 by default, with the guide saying what they cost with 4 samples.
10. **Limits to hold the build to,** on the small Radeon at 1080p over land: off, nothing; RGBA16F with tone mapping 0.6 ms; with 4 samples 3; each step more 0.5; a bloom of 6 levels 2.5 with its own step; foliage with smooth edges at most 1 ms over `discard`. None for a phone.
