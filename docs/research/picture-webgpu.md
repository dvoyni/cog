# What WebGPU lets a camera's picture be made of

Research for [the picture: what WebGPU and the devices let it be made of](https://github.com/dvoyni/cog/issues/2547), of the map [HDR and multisampling](https://github.com/dvoyni/cog/issues/2120), done on 2027-01-02. It decides nothing.

## The answer

**Everything the map asks of a picture works, natively, in Chromium and on the phone. What is missing is in gfx, mostly small, and one thing in the wgpu-native fork, which the map can do without. One of them is a bug today: on the web a shader that writes fewer outputs than its pass has gets no pipeline.**

- **Formats.** `RGBA16F` and `RGB10A2` can be drawn into, blended, multisampled, resolved and filtered on every WebGPU device. `RG11B10` can be sampled and filtered everywhere, and the rest needs `rg11b10ufloat-renderable`. Every Mac and iPhone has that, every DX12 device by wgpu, and nearly all over Vulkan: about 1.6 % of Android's reports lack it, and I found no list of which devices those are. It has no alpha and no negative numbers. It is half of `RGBA16F`'s memory, **but not half of its share of the 32 bytes a sample: both cost 8.**
- **Several outputs.** The pipeline must name every target of its pass, and the write mask of each target the shader does not write must be 0. That target is then left as it was. Browsers refuse any other mask; **wgpu-native takes it silently, so a native test does not catch it.** One pipeline may mix formats, and give each target its own blend. A shader may also write *more* outputs than the pass has: the rest are ignored, so `lit` needs no variant to leave the normal out. The limits a build can count on are 8 targets and 32 bytes a sample; every adapter here offers 128.
- **Mips.** One mip can be read while another of the same texture is drawn, as long as the view that is read holds only other mips. A view of the whole texture is refused. cog already makes its mips so, on every system. **But gfx refuses it to a pass,** since it compares textures, not mips.
- **Depth.** A depth buffer of 1 or of 4 samples can be read after its pass. WebGPU has no resolve of depth and no copy from 4 samples to 1. What works is a pass that reads the samples and writes `frag_depth`, and **gfx can do it today** in `DEPTH32F`, the format scene uses. The depth it gives is not what a picture of 1 sample would hold: on a slope it differs by up to about half a pixel's step, so a later camera should get the farthest sample, or a bias.
- **Not stored, and with no memory.** wgpu-native and Chromium both let a multisampled attachment be dropped after its resolve. gfx always stores it. `TransientAttachment` works in Chromium. **In wgpu-native it aborts the game,** though `webgpu.h` declares it: the fork never maps it to wgpu, which does have it. A few lines there fix it.
- **Alpha to coverage.** It needs 4 samples and a first target with alpha that can be blended. That alpha then masks every output and the depth, and it works beside `discard`. So **it cannot be used with an `RG11B10` picture**, nor in a pass of depth alone. wgpu-native checks none of these rules. **A shader that writes `sample_mask` itself does the same with every format, and needs nothing of gfx.** I would take that one.

### Read, ran and inferred

Each claim below is marked where it is not plain: **read** is from a specification or source, **ran** is what a program did here, **inferred** is my conclusion from the two.

**Ran on**, one script of short offscreen passes on all but the last:

- wgpu-native `v29.0.1.1-cog.5`, cog's own, over Vulkan: a GeForce RTX 4070 SUPER (driver 620.85.02), the Radeon inside a Ryzen 9 7950X3D (RADV, Mesa 25.2.8), llvmpipe (Mesa 25.2.8), and a phone, a moto g06 with a Mali-G52 MC2 and Android 15.
- Playwright's Chromium 160.0.8195.19, over Dawn and Vulkan: the same GeForce and Radeon, and SwiftShader.
- cog's gfx itself, by a throwaway test in `test-gfx`: GeForce, Radeon, llvmpipe and Chromium.

**Not run:** DX12 and Metal, so no Windows, macOS, iOS or Simulator; Firefox, Safari, and Chromium on anything but Linux. What is said of those is read.

**cog was read** at `9d002353`, the tip of `main`.

## 1. Formats

| | `RGBA16F` | `RGB10A2` | `RG11B10` |
|---|---|---|---|
| Drawn, blended, multisampled, resolved | always | always | with `rg11b10ufloat-renderable` |
| Sampled with a linear filter | always | always | always |
| Bytes a texel | 8 | 4 | 4 |
| Cost in the limit of bytes a sample | 8 | 8 | 8 |
| At 1920 × 1080, 1 sample, and 4 | 17 MB, 66 MB | 8 MB, 33 MB | 8 MB, 33 MB |
| Over 1 | to 65504 | no, clamped to 1 | to 65024 |
| Below 0 | yes | no | no, becomes 0 |
| Alpha | 16 bits | 2 bits | none, read as 1 |
| 0.3 comes back as | 0.2998 to 0.3 | 0.3001 | 0.2969 |

- **Read:** the capabilities are in the specification's table, [`rgba16float`](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L18033), [`rgb10a2unorm`](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L18169) and [`rg11b10ufloat`](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L18181), with what [the feature](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L17442) adds. The costs are there too.
- **Ran:** each was cleared, blended by alpha, resolved from 4 samples and sampled between two texels, at 1 and at 4 samples. All values were right on all seven, the phone among them. Without the feature a target of `RG11B10` is refused, natively and in Chromium.
- **Ran: a number too large differs by device.** 100000 written into `RGBA16F` became 65504 on the GeForce, the Radeon and llvmpipe, infinity on the phone and NaN in SwiftShader. In `RG11B10` it became 65024, and NaN in SwiftShader. **Inferred:** one such texel spreads through a downsample chain into a black or white square, so a shader that writes HDR should clamp first.

### Who has `rg11b10ufloat-renderable`

| | |
|---|---|
| Windows, DX12 | always: [wgpu](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/dx12/adapter.rs#L478), [Dawn](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/d3d12/PhysicalDeviceD3D12.cpp#L160) |
| macOS, iOS, Metal | every Mac, and iPhones from Apple3: [wgpu](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/metal/adapter.rs#L1132). [WebKit](https://github.com/WebKit/WebKit/blob/cac450a1c606e97a588eadcd43f419ebbdefe45d/Source/WebGPU/WebGPU/HardwareCapabilities.mm#L164) always |
| Linux and Android, Vulkan | where the driver can draw into the format and blend it: [wgpu](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/vulkan/adapter.rs#L952), [Dawn](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/vulkan/PhysicalDeviceVk.cpp#L424-L432) |
| Firefox | [as wgpu has it](https://github.com/mozilla-firefox/firefox/blob/266a6871171236d59fa173bfd43792f10ecbf647/dom/webgpu/Adapter.cpp#L219) |

- **Read:** [gpuinfo](https://vulkan.gpuinfo.org/listoptimaltilingformats.php?platform=android) gives drawing and blending of the format on 98.38 % of Android's reports, 99.77 % of Linux' and 99.25 % of Windows'. `RGBA16F`'s is 99.86 % on Android, and the same as `RG11B10`'s on Windows. These are reports people sent, not phones sold.
- **Not known:** which Android devices lack it. A game that uses it must ask, and fall back to `RGBA16F`.
- **Ran:** every device here has it, the phone too.

## 2. Several outputs

Three targets, `RGBA16F`, `RGB10A2` and `R8`, at 1 and at 4 samples, resolved:

| The shader and the pipeline | Chromium | wgpu-native |
|---|---|---|
| writes 1 output, masks all, 0, 0 | draws, the others keep what they had | the same |
| writes 1 output, masks all, all, all | **refused** | **accepted**; the others kept what they had on all four GPUs, which nothing promises |
| writes only the second, mask 0 on the first | draws | the same |
| writes none, all masks 0 | draws depth alone | the same |
| a blend on a target with mask 0 | fine | the same |
| a different blend for each target | fine | the same |
| the pipeline leaves out a target the pass has | refused | refused |
| writes 2 outputs, the pass has 1 | fine, the second ignored | the same |

- **Read:** the rule for the mask is in [the specification](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L9266), and so is the note that a shader [may output more than the pipeline uses](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L9309). [Dawn](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/RenderPipeline.cpp#L530) and [WebKit](https://github.com/WebKit/WebKit/blob/cac450a1c606e97a588eadcd43f419ebbdefe45d/Source/WebGPU/WebGPU/RenderPipeline.mm#L1622) both check it. The fork's wgpu does not. [Upstream's now records](https://github.com/gfx-rs/wgpu/blob/832efa0afa144ebb51841cc1ab7daf226b8faf6d/wgpu-core/src/device/resource.rs#L4969) which outputs a pipeline needs, so a later update of the fork will likely refuse it natively too.
- **Ran, in cog today:** a shader of one output in a pass of two targets draws natively, and **on the web its pipeline fails**. `cog_gfx_make_render_pipeline` gives [every target the mask `All`](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/gpu_pipeline.c#L155) where there is a fragment stage.
- **Inferred:** mixed blends matter to the picture. A normal must be written over, not blended by the material's alpha. scene gives [every target the material's blend](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/scene/builtin/material.c#L818) today.
- **Read:** masks and blends that differ need a device feature in Vulkan, `independentBlend`. [gpuinfo](https://vulkan.gpuinfo.org/listfeaturescore10.php) has it on all of Android and Linux and 98.69 % of Windows, where wgpu has DX12 beside it. All four GPUs here have it.
- **Not known:** what it costs `lit` to work out a normal nobody takes. A compiler may drop it, or not.

### Limits

| | Attachments | Bytes a sample |
|---|---|---|
| What [WebGPU promises](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L1876) | 8 | 32 |
| GeForce, Radeon and phone, wgpu-native | 8 | 128 |
| Chromium here, all three | 8 | 128 |
| [DX12 in wgpu](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/dx12/adapter.rs#L918), read | 8 | 128 |
| [Metal in wgpu](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/metal/adapter.rs#L865), read | 8 | 128 from Apple7, 64 from Apple4, else 32 |
| [Safari](https://github.com/WebKit/WebKit/blob/cac450a1c606e97a588eadcd43f419ebbdefe45d/Source/WebGPU/WebGPU/HardwareCapabilities.mm#L299), read | 8 | 64 |
| gfx | 4 | 32 |

- A device gets 8 and 32 unless it asks for more. gfx [checks the 32 itself](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/base/pass.c#L224).
- **Ran:** 4 × `RGBA16F` is exactly 32 and fits; a fifth does not. 4 × `RG11B10` fits and a fifth does not either, so the smaller format buys no targets. `RGBA16F` with three `RGBA8` fits, with four it does not: `RGBA8` costs 8 as well. `RGBA16F`, two `RGBA8` and four `RG8` fit.
- **Inferred:** a picture of `RGBA16F`, a normal and two more outputs fits everywhere, at 4 samples too, since the limit counts one sample.

## 3. Mips

- **Read:** usage is counted [for each subresource](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L1202), one mip of one layer. Drawing one and reading others in one pass is allowed.
- **Ran:** a texture of 5 mips, drawn down by linear sampling and then up again by adding, all in one command buffer, as bloom would, in `RGBA16F` and `RG11B10`. The values were right and the same on all seven. Reading mips 1 to 4 through one view while drawing mip 0 works too. Reading the mip that is drawn, or binding the whole chain while drawing one of its mips, is refused by both.
- **DX12, Metal and the other browsers:** not run here, but [cog's own making of mips](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/gpu_mips.c#L69) reads each mip while it draws the next, on every system. Dawn works around [one Metal fault](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/Toggles.cpp#L294) on Intel Macs, with small mips of `R8` and `RG8`, by itself.
- **Ran, in cog today:** gfx refuses it: "[is a texture the pass renders into](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/base/draw.c#L408)". [The check](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/base/pass.c#L270) compares textures, and a bound texture has no mip to name.
- **What works with no change:** a texture for each step instead of a mip. What is lost is one texture that a shader, glass for one, samples by level.

## 4. Depth

### Read after its pass

**Ran:** `DEPTH16`, `DEPTH32F` and the depth of `DEPTH24_STENCIL8`, each drawn, stored, then read by `textureLoad`, at 1 sample as `texture_depth_2d` and at 4 as `texture_depth_multisampled_2d`. Right everywhere.

Through gfx, `DEPTH32F` works today at both. `DEPTH24_STENCIL8` does not: gfx's view has both aspects, and WebGPU wants the depth alone. That gap was known from [the shadows' research](https://github.com/dvoyni/cog/issues/2480).

### From 4 samples to 1

- **Read:** a depth attachment has no resolve target in WebGPU, and a copy needs [the same number of samples on both sides](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L11230). **Ran:** the copy is refused by both.
- **Ran:** a full-screen pass with no colour reads the 4 samples and returns `@builtin(frag_depth)` into a depth buffer of 1 sample. It works for all three formats, natively, in Chromium and on the phone, and through gfx today with `DEPTH32F`, on the web too.

Which sample to take matters. I drew a slope at 4 samples, brought its depth to 1, and drew the same slope again over it with `LESS_EQUAL`:

| Taken | The same slope drawn again |
|---|---|
| sample 0 | fails on all four native GPUs, passes in SwiftShader, which orders its samples the other way |
| the mean | flickers: right but for rounding |
| the nearest | fails everywhere |
| **the farthest** | **passes everywhere** |

- **Inferred:** the samples lie off the pixel's centre, so on a slope they hold other depths, 0.3781 beside 0.3875 at the centre here. Things clearly before or behind are right whichever is taken. Only what lies on the surface itself, a decal or a second pass over the same mesh, needs the farthest, or a depth bias. At an edge the farthest takes the background, so a later thing shows there by up to a pixel.

### Tested and read in one pass

**Ran:** a depth buffer attached as read-only can be tested against and sampled by the same pass, at 1 and at 4 samples, everywhere. Attached as usual it is refused. gfx has no such field. Nothing in this map needs it. Decals or soft particles might.

## 5. Not stored, and with no memory

### Dropped after the resolve

- **Ran:** a picture of 4 samples, resolved into mip 0 of a chain, its samples and its depth discarded. The resolved picture was right on all seven, and the dropped ones read as 0 afterwards, as [the specification says](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L12890).
- **Read:** wgpu passes this on in [Metal](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/metal/conv.rs#L312) and [Vulkan](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/vulkan/conv.rs#L465), and does nothing with it in DX12.
- **In cog today:** gfx [stores every attachment](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/gpu_frame.c#L87).
- **Inferred:** it is worth most on phones. At 1920 × 1080 a stored picture of `RGBA16F` at 4 samples writes 66 MB a frame to memory, and its depth 33 MB. **No time was measured here.**
- It cannot be used where the camera's drawing is split over several passes, since the next would have to load what was dropped; nor for a depth that effects read.

### `TransientAttachment`

Such a texture is only ever an attachment, cleared as a pass begins and dropped as it ends, so a GPU that draws by tiles need give it no memory. It is [a hint](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L4523): others make a usual texture.

| | |
|---|---|
| The specification | [has it](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L4487), with [its rules](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L4722): one mip, one layer, no usage but the attachment's |
| Chromium, **ran** | has `GPUTextureUsage.TRANSIENT_ATTACHMENT`, with no flag. Works for colour and depth. Sampling or storing one is refused |
| Dawn, read | takes no memory on [Apple's GPUs](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/metal/PhysicalDeviceMTL.mm#L751) and on [Vulkan devices with the memory for it](https://github.com/google/dawn/blob/344a93a43667dc092deb47f5bbf030da83983511/src/dawn/native/vulkan/PhysicalDeviceVk.cpp#L514) |
| Safari, read | [has it](https://github.com/WebKit/WebKit/blob/cac450a1c606e97a588eadcd43f419ebbdefe45d/Source/WebGPU/WebGPU/HardwareCapabilities.mm#L130), with no memory on Apple's GPUs |
| Firefox, read | [declares it](https://github.com/mozilla-firefox/firefox/blob/266a6871171236d59fa173bfd43792f10ecbf647/dom/webidl/WebGPU.webidl#L306). Whether it works: not known |
| wgpu-native, **ran** | **panics and aborts the program**: "invalid texture usage for texture descriptor" |
| wgpu beneath it, read | [has it](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-types/src/texture.rs#L206), with no memory on [Metal](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/metal/device.rs#L492) and [Vulkan](https://github.com/dvoyni/wgpu-rs/blob/e637fd87151f03f1879670784db7b693b723835b/wgpu-hal/src/vulkan/device.rs#L522) |

- **This contradicts the header:** [`webgpu.h` declares it](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/vendor/webgpu/webgpu.h#L1371) as `0x20`, and wgpu-native [passes the usage to wgpu as it stands](https://github.com/dvoyni/wgpu-native/blob/6ae1cdfe2cb4482c00ac758f1e609f21ec09a8a7/src/lib.rs#L2578), where transient is another bit, `1 << 17`. Upstream's wgpu-native has the same fault.
- **Ran:** `1 << 17` passed by cog itself, beside `RenderAttachment`, works today on all four native GPUs, for colour and depth. It is a trick on wgpu's private number. The right fix is a few lines in the fork, for a texture's usage and for [its view's](https://github.com/dvoyni/wgpu-native/blob/6ae1cdfe2cb4482c00ac758f1e609f21ec09a8a7/src/conv.rs#L1814).
- **Read:** the phone's driver lists a kind of memory given only when needed, so it should take none there. I did not see that happen.

## 6. Alpha to coverage

**Ran,** with an alpha that rises from 0 to 1 over 64 texels: the resolved picture goes up in steps of a quarter. Alpha 0 gives nothing and 1 everything. Where the steps fall, and which samples go first, differs by GPU, [as the specification allows](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L16985).

| | |
|---|---|
| Several outputs, **ran** | the first output's alpha masks all of them, and the depth. Samples not covered keep what they had |
| First target with mask 0, **ran** | still gives the alpha |
| With `discard`, **ran** | works. What is discarded is gone, the rest is masked |
| With alpha blending, **ran** | alpha counts twice: 0.25 gave 0.06. The material must be opaque |
| The alpha written, **ran** | stays in the picture, multiplied by the coverage |
| Rules, [read](https://github.com/gpuweb/gpuweb/blob/375fd01398683db48c8b2fadab482d0abce0a9d9/spec/index.bs#L8853) | 4 samples, a fragment stage, a first target that can be blended and has alpha, and no `sample_mask` from the shader |
| A breach of the rules, **ran** | Chromium refuses each. **wgpu-native accepts each silently** |
| A breach in Safari, read | [refused](https://github.com/WebKit/WebKit/blob/cac450a1c606e97a588eadcd43f419ebbdefe45d/Source/WebGPU/WebGPU/RenderPipeline.mm#L1729-L1739) |

**So a picture of `RG11B10` cannot have it in a browser,** nor can a pass of depth alone, as a prepass or a shadow map is.

### The shader's own mask

A shader can write `@builtin(sample_mask)` instead: how many of the 4 bits are set comes from the alpha.

- **Ran:** it gives the same steps with `RGBA16F`, with `RG11B10` and an output of three numbers, with two outputs, and alone in a depth pass, on all seven. The steps fall at the same alpha on every GPU, since the shader picks them.
- **Ran:** through gfx today, with no change, on the web too.
- **Ran,** on the GeForce, the Radeon, llvmpipe and in Chromium: in a pass of 1 sample it is allowed and blends nothing: a texel is drawn or not. So one shader can serve both, though a plain cutoff is clearer there.
- **Ran, for both ways:** the edge is best sharpened to about a pixel first, `saturate((alpha - cutoff) / max(fwidth(alpha), 0.0001) + 0.5)`. It works after a `discard` too.
- **Read:** only WebGPU's compatibility mode lacks it, which cog does not use.
- **Not known:** which of the two costs less. Both may make a tiled GPU test depth later than it would.

**Inferred, for either way and for plain multisampling:** the samples are averaged before tone mapping. An edge half covered by a light of 100 is still 50, white, so very bright edges stay jagged. That comes of resolving HDR, not of any setting.

## The platforms against what the picture needs

**R** is run here, **r** read only. For Safari and Firefox a plain "yes" is what the specification asks of them, not something I found in their source.

| | wgpu Vulkan | the phone | wgpu DX12 | wgpu Metal | Chromium | Safari | Firefox |
|---|---|---|---|---|---|---|---|
| `RGBA16F`, `RGB10A2` whole | R yes | R yes | r yes | r yes | R yes | r yes | r yes |
| `RG11B10` drawn | R yes, most drivers | R yes | r yes | r yes | R where the device can | r yes | r as wgpu |
| Refuses an unwritten output with a mask | R no | R no | r no | r no | R yes | r yes | not known |
| One mip read, another drawn | R yes | R yes | r yes, cog's mips | r yes, cog's mips | R yes | r yes | r yes |
| Depth read at 4 samples, and lowered | R yes | R yes | r yes | r yes | R yes | r yes | r yes |
| `discard` saves a store | R accepted | R accepted | r does nothing | r yes | R accepted | r yes | r as wgpu |
| `TransientAttachment` | R aborts | R aborts by its name | r aborts | r aborts | R yes | r yes | r declared |
| Checks alpha to coverage's rules | R no | R no | r no | r no | R yes | r yes | not known |
| The shader's `sample_mask` | R yes | R yes | r yes | r yes | R yes | r yes | r yes |

## Not checked

- Nothing ran on DX12, Metal, Firefox or Safari. Most in need of a run: `frag_depth` from 4 samples on DX12 and Metal, and `sample_mask` on an iPhone.
- No time was measured: not of `discard`, of transient attachments, of either coverage, nor of a normal written and ignored.
- On the phone my own program crashed at the next draw after two passes that wgpu had refused. With those left out all of it ran. gfx checks before it encodes, so it should not get there. The cause is not known.
- On the phone `ceil(position.xy)` once gave a texel too few, where `floor(position.xy) + 1` was right. Not looked into.

## What gfx must gain

"Small" is a field with its checks and tests, "medium" a new call or a part of a module. The lines are my guess, tests left out.

| | Missing | For what | Size |
|---|---|---|---|
| 1 | **The write mask from what the shader writes:** reflection reads each fragment entry's `@location` outputs, with their names, and a target with none gets mask 0. **The web needs it today** | extra outputs, by name | small to medium, about 80 lines, most in [`base/reflect.c`](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/base/reflect.c#L529) |
| 2 | **A mip, or a few, named where a texture is bound,** a view kept for each, and the pass's check by mip and layer | the downsample chain in one texture | medium, about 120 lines, headless too |
| 3 | **An attachment not stored:** a field of the attachment | the samples and depth of a multisampled camera | small, about 15 lines. Both sides have it |
| 4 | **`RG11B10`:** the format, its cost, the feature asked for in [`native/device.c`](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/native/device.c#L255) and [`web/device.c`](https://github.com/dvoyni/cog/blob/9d002353fd838985ec88faae2d4d24073daeb7a0/src/gfx/builtin/web/device.c#L239), and the answer that it is not there | a picture of half the memory | small, about 25 lines |
| 5 | **A texture that is only an attachment,** with no memory where the GPU allows | phones' memory: 99 MB at 1920 × 1080 with depth | small in gfx, and **a few lines in the fork, the only thing here that needs it** |
| 6 | The depth alone in the view gfx samples of `DEPTH24_STENCIL8` | effects on a game's own such depth. scene's is `DEPTH32F` | small, one field |
| 7 | Alpha to coverage, with checks of gfx's own, since native has none | cut-outs, if not by `sample_mask` | small. **Not needed** with `sample_mask` |
| 8 | A depth attachment that is read-only | decals and soft particles, not this map | small to medium |

**Needs nothing of gfx:** `RGBA16F` and `RGB10A2` pictures, 4 samples and their resolve, depth of 1 or 4 samples read by effects, depth brought to 1 sample, and smooth cut-outs by `sample_mask`.

**In scene, beside it:** a blend for each output, so that an extra one is written over and not blended.

If only some are built, 1 comes first, then 3. 2 can wait behind a texture for each step, and 5 pays only on phones and Apple's GPUs.
