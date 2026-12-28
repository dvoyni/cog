# cog beside other 2D engines

The same five 2D scenes, built in cog and in eight engines a game's author would otherwise pick, on a Linux desktop and on the web. Each scene grows until the engine falls below 60 frames a second, with vsync off.

**cog is fast and small together.** With every engine used its own usual way, cog is above the median of the others in nine of ten results and first in five, and on the web a whole small game made with it is 287 KB. It is not the fastest in everything, and some engines have a faster way for a special case, which the charts show too: see [where cog is not first](#where-cog-is-not-first).

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/sprites-desktop-dark.svg"><img src="engine-comparison/sprites-desktop-light.svg" alt="Bar chart of the sprites each engine holds at 60 frames a second on desktop; its table is under Sprites"></picture>

**These numbers are of cog as it is after v0.2.0,** and come with its next release. v0.2.0 holds 0.7 to 1 times as much, scene by scene; v0.1.0 far less.

This page is made by cog's authors. The scenes were used to make cog faster, and the other engines are taken as they are released, each used the way its own documentation teaches. If one of them is used wrongly here, [tell us](#corrections).

## All ten results

What cog holds at 60 frames a second, and where that puts it. Each engine is counted once, by its own usual way and its faster renderer; the fast ways are in each scene's charts and second table.

<!-- summary -->

| Scene | Platform | cog holds | Place | First of the others | The others' median | cog to it |
|---|---|---|---|---|---|---|
| Sprites | desktop (Vulkan) | **336 300** | 1 of 7 | raylib (OpenGL), 200 000 | 58 900 | 5.71 times |
| Sprites | web (WebGPU) | **118 900** | 2 of 8 | raylib (WebGL2), 183 400 | 14 200 | 8.37 times |
| Shaders | desktop (Vulkan) | **308 400** | 1 of 7 | LÖVE (OpenGL), 33 900 | 17 000 | 18.14 times |
| Shaders | web (WebGPU) | **104 400** | 1 of 8 | Phaser (WebGL), 87 800 | 8 200 | 12.73 times |
| Effects | desktop (Vulkan) | **27 100** | 5 of 7 | LÖVE (OpenGL), 49 700 | 34 450 | 0.79 times |
| Effects | web (WebGPU) | **28 300** | 4 of 8 | PixiJS (WebGL2), 47 600 | 13 500 | 2.10 times |
| Text | desktop (Vulkan) | **493 500** | 1 of 7 | LÖVE (OpenGL), 397 500 | 101 500 | 4.86 times |
| Text | web (WebGPU) | **293 500** | 1 of 8 | Phaser (WebGL), 160 000 | 34 000 | 8.63 times |
| The small game | desktop (Vulkan) | **3 340** | 2 of 7 | Defold (OpenGL), 3 980 | 1 690 | 1.98 times |
| The small game | web (WebGPU) | **1 600** | 2 of 8 | raylib (WebGL2), 1 740 | 800 | 2.00 times |

<!-- end -->

## Size on the web

Every file a page asks for, compressed by brotli, each engine brought to the smallest its documentation leads to. The numbers are those of the very builds whose speed is told below; an empty game draws one sprite.

<!-- sizes -->

| Engine | Empty | Sprites | Shaders | Effects | Text | The small game |
|---|---|---|---|---|---|---|
| raylib | 37.4 KB | 44.6 KB | 45.1 KB | 60.5 KB | 53.8 KB | 94.4 KB |
| PixiJS | 74.6 KB | 77.4 KB | 82.2 KB | 99.8 KB | 117 KB | 150 KB |
| Phaser | 135 KB | 138 KB | 139 KB | 153 KB | 154 KB | 218 KB |
| **cog** | **200 KB** | **203 KB** | **204 KB** | **218 KB** | **209 KB** | **287 KB** |
| Defold | 592 KB | 595 KB | 596 KB | 605 KB | 616 KB | 726 KB |
| Bevy | 1 800 KB | 1 806 KB | 2 290 KB | 1 850 KB | 2 209 KB | 3 097 KB |
| Ebitengine | 2 373 KB | 2 369 KB | 2 378 KB | 2 393 KB | 3 248 KB | 3 275 KB |
| Godot | 2 738 KB | 2 748 KB | 2 749 KB | 2 757 KB | 2 990 KB | 3 105 KB |

<!-- end -->

raylib, PixiJS and Phaser are smaller than cog. PixiJS and Phaser are JavaScript libraries, so the browser brings much of what other engines carry. The desktop builds' sizes are in the scenes' tables.

## Sprites

Small sprites from one atlas, each with a speed, spin, size and tint of its own, moved every frame by the game's own code.

![Sprites in cog](engine-comparison/sprites.webp)

<!-- sprites sources -->

Sources: [bevy](../bench/engines/sprites/bevy/), [cog](../bench/engines/sprites/cog/), [defold](../bench/engines/sprites/defold/), [ebiten](../bench/engines/sprites/ebiten/), [godot](../bench/engines/sprites/godot/), [godot-fast](../bench/engines/sprites/godot-fast/), [love](../bench/engines/sprites/love/), [love-fast](../bench/engines/sprites/love-fast/), [phaser](../bench/engines/sprites/phaser/), [pixi](../bench/engines/sprites/pixi/), [pixi-fast](../bench/engines/sprites/pixi-fast/), [raylib](../bench/engines/sprites/raylib/).

<!-- end -->

### Sprites on desktop

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/sprites-desktop-dark.svg"><img src="engine-comparison/sprites-desktop-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Sprites on desktop; the table below has its numbers"></picture>

<!-- sprites desktop -->

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| **cog** | **Vulkan** | **336 300** | **2.4** | **2.6** | **161** | **11.7 MB** |
| raylib | OpenGL | 200 000 | 3.6 | 3.9 | 52 | 0.9 MB |
| LÖVE | OpenGL | 118 900 | 5.9 | 6.4 | 123 | 10.3 MB |
| Bevy | Vulkan | 73 800 | 7.4 | 10.7 | 718 | 34.2 MB |
| Ebitengine | OpenGL | 44 000 | 18.8 | 26.1 | 308 | 8.9 MB |
| Godot | Vulkan | 38 600 | 21.2 | 23.7 | 577 | 75.8 MB |
| Defold | OpenGL | 22 900 | 39.5 | 66.4 | 337 | 6.2 MB |

Other renderers, and the fast ways:

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| LÖVE, SpriteBatch | OpenGL | 100 000 | 5.7 | 6.3 | 94 | 10.3 MB |
| Godot, RenderingServer | Vulkan | 59 500 | 13.2 | 14.6 | 487 | 75.8 MB |
| Godot, RenderingServer | OpenGL | 54 500 | 14.5 | 17.8 | 206 | 75.8 MB |
| Godot | OpenGL | 12 000 | 74.1 | 80.6 | 309 | 75.8 MB |

<!-- end -->

### Sprites on the web

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/sprites-web-dark.svg"><img src="engine-comparison/sprites-web-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Sprites on the web; the table below has its numbers"></picture>

<!-- sprites web -->

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| raylib | WebGL2 | 183 400 | 4.3 | 4.5 | 260 | 44.6 KB |
| **cog** | **WebGPU** | **118 900** | **6.2** | **7.0** | **470** | **203 KB** |
| Phaser | WebGL | 95 800 | 7.5 | 8.1 | 393 | 138 KB |
| PixiJS | WebGPU | 77 100 | 10.2 | 11.1 | 490 | 77.4 KB |
| Defold | WebGL2 | 14 200 | 63.0 | 88.0 | 434 | 595 KB |
| Ebitengine | WebGL2 | 11 500 | 72.1 | 74.8 | 524 | 2369 KB |
| Godot | WebGL2 | 9 700 | 93.4 | 94.7 | 513 | 2748 KB |
| Bevy | WebGPU | 8 900 | 92.6 | 95.5 | 1660 | 1806 KB |

Other renderers, and the fast ways:

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGPU | 565 700 | 1.7 | 12.4 | 447 | 82.2 KB |
| PixiJS, ParticleContainer | WebGL2 | 496 800 | 0.5 | 0.6 | 330 | 84.6 KB |
| PixiJS | WebGL2 | 70 700 | 9.9 | 10.5 | 399 | 79.8 KB |
| Godot, RenderingServer | WebGL2 | 35 400 | 22.0 | 23.9 | 440 | 2748 KB |
| Bevy | WebGL2 | 5 600 | 160.5 | 166.7 | 1007 | 2262 KB |

<!-- end -->

## Shaders

The same sprites, all drawn by a shader of the game's: a dissolve with a glowing edge, each sprite at a moment of its own, which changes every frame.

![Shaders in cog](engine-comparison/shaders.webp)

<!-- shaders sources -->

Sources: [bevy](../bench/engines/shaders/bevy/), [bevy-fast](../bench/engines/shaders/bevy-fast/), [cog](../bench/engines/shaders/cog/), [defold](../bench/engines/shaders/defold/), [ebiten](../bench/engines/shaders/ebiten/), [ebiten-fast](../bench/engines/shaders/ebiten-fast/), [godot](../bench/engines/shaders/godot/), [godot-fast](../bench/engines/shaders/godot-fast/), [love](../bench/engines/shaders/love/), [love-fast](../bench/engines/shaders/love-fast/), [phaser](../bench/engines/shaders/phaser/), [pixi](../bench/engines/shaders/pixi/), [pixi-fast](../bench/engines/shaders/pixi-fast/), [raylib](../bench/engines/shaders/raylib/), [raylib-fast](../bench/engines/shaders/raylib-fast/).

<!-- end -->

### Shaders on desktop

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/shaders-desktop-dark.svg"><img src="engine-comparison/shaders-desktop-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Shaders on desktop; the table below has its numbers"></picture>

<!-- shaders desktop -->

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| **cog** | **Vulkan** | **308 400** | **2.5** | **2.8** | **162** | **11.7 MB** |
| LÖVE | OpenGL | 33 900 | 24.1 | 26.9 | 129 | 10.3 MB |
| Godot | Vulkan | 26 100 | 33.7 | 37.1 | 746 | 75.8 MB |
| Ebitengine | OpenGL | 18 500 | 45.0 | 50.0 | 327 | 8.9 MB |
| Defold | OpenGL | 15 500 | 64.5 | 113.4 | 386 | 6.2 MB |
| raylib | OpenGL | 4 900 | 164.3 | 168.4 | 121 | 0.9 MB |
| Bevy | Vulkan | 800 | no frame | no frame | 3548 | 34.9 MB |

Other renderers, and the fast ways:

| Engine | Renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|
| raylib, one batch | OpenGL | 227 700 | 3.5 | 3.7 | 54 | 0.9 MB |
| Ebitengine, DrawTrianglesShader32 | OpenGL | 218 100 | 3.3 | 3.8 | 179 | 8.9 MB |
| Bevy, Material2d and MeshTag | Vulkan | 161 000 | 6.3 | 8.8 | 422 | 34.7 MB |
| LÖVE, SpriteBatch | OpenGL | 118 900 | 6.0 | 6.9 | 98 | 10.3 MB |
| Godot, RenderingServer | Vulkan | 37 000 | 23.6 | 25.6 | 639 | 75.8 MB |
| Godot, RenderingServer | OpenGL | 35 400 | 24.8 | 27.8 | 308 | 75.8 MB |
| Godot | OpenGL | 9 700 | 92.8 | 97.2 | 420 | 75.8 MB |

<!-- end -->

### Shaders on the web

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/shaders-web-dark.svg"><img src="engine-comparison/shaders-web-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Shaders on the web; the table below has its numbers"></picture>

<!-- shaders web -->

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| **cog** | **WebGPU** | **104 400** | **7.2** | **7.9** | **457** | **204 KB** |
| Phaser | WebGL | 87 800 | 8.2 | 9.0 | 405 | 139 KB |
| PixiJS | WebGL2 | 16 200 | 61.5 | 62.9 | 535 | 82.2 KB |
| Defold | WebGL2 | 8 900 | 109.0 | 166.0 | 499 | 596 KB |
| Godot | WebGL2 | 8 200 | 102.9 | 109.6 | 615 | 2749 KB |
| Ebitengine | WebGL2 | 4 100 | 201.2 | 309.5 | 522 | 2378 KB |
| raylib | WebGL2 | 3 500 | 159.0 | 188.5 | 255 | 45.1 KB |
| Bevy | WebGL2 | 700 | 1239.0 | 1269.1 | 1619 | 2290 KB |

Other renderers, and the fast ways:

| Engine | Web renderer | Sprites held at 60 fps | Median at 50 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGL2 | 475 700 | 0.9 | 1.0 | 330 | 85.1 KB |
| PixiJS, ParticleContainer | WebGPU | 436 200 | 1.9 | 13.8 | 442 | 82.7 KB |
| raylib, one batch | WebGL2 | 191 500 | 4.4 | 5.1 | 257 | 45.2 KB |
| Ebitengine, DrawTrianglesShader32 | WebGL2 | 100 000 | 7.4 | 7.9 | 474 | 2373 KB |
| Bevy, Material2d and MeshTag | WebGPU | 38 600 | 21.9 | 30.9 | 515 | 1822 KB |
| Godot, RenderingServer | WebGL2 | 20 100 | 37.4 | 42.1 | 574 | 2749 KB |

<!-- end -->

An engine whose own way sets a uniform for each sprite makes a draw call for each, which is what its row shows. Its fast way keeps one batch.

## Effects

Glows of 256 by 256 pixels added over one another, then a bloom over the whole screen. The graphics card is the limit here, so the mean frame is taken in place of the median.

![Effects in cog](engine-comparison/effects.webp)

<!-- effects sources -->

Sources: [bevy](../bench/engines/effects/bevy/), [bevy-fast](../bench/engines/effects/bevy-fast/), [cog](../bench/engines/effects/cog/), [cog-fast](../bench/engines/effects/cog-fast/), [defold](../bench/engines/effects/defold/), [ebiten](../bench/engines/effects/ebiten/), [godot](../bench/engines/effects/godot/), [godot-fast](../bench/engines/effects/godot-fast/), [love](../bench/engines/effects/love/), [love-fast](../bench/engines/effects/love-fast/), [phaser](../bench/engines/effects/phaser/), [pixi](../bench/engines/effects/pixi/), [pixi-fast](../bench/engines/effects/pixi-fast/), [raylib](../bench/engines/effects/raylib/).

<!-- end -->

### Effects on desktop

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/effects-desktop-dark.svg"><img src="engine-comparison/effects-desktop-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Effects on desktop; the table below has its numbers"></picture>

<!-- effects desktop -->

| Engine | Renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| LÖVE | OpenGL | sRGB | 49 700 | 1.8 | 2.6 | 55 | 10.3 MB |
| raylib | OpenGL | sRGB | 47 600 | 1.8 | 2.7 | 39 | 0.9 MB |
| Godot | Vulkan | sRGB | 36 700 | 1.7 | 2.5 | 462 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | 32 200 | 2.7 | 3.5 | 83 | 8.9 MB |
| **cog** | **Vulkan** | **linear** | **27 100** | **3.3** | **4.3** | **118** | **11.7 MB** |
| Defold | OpenGL | sRGB | 21 800 | 3.0 | 4.7 | 198 | 6.3 MB |
| Bevy | Vulkan | linear | 13 500 | 3.2 | 4.7 | 338 | 35.0 MB |

Other renderers, and the fast ways:

| Engine | Renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| cog, sRGB numbers blended | Vulkan | sRGB | 54 200 | 1.8 | 2.4 | 116 | 11.7 MB |
| LÖVE, SpriteBatch | OpenGL | sRGB | 49 700 | 1.8 | 2.6 | 65 | 10.3 MB |
| Godot, RenderingServer | Vulkan | sRGB | 49 700 | 1.7 | 2.4 | 452 | 75.8 MB |
| Bevy, Material2d and MeshTag | Vulkan | linear | 30 800 | 2.9 | 3.7 | 272 | 34.7 MB |
| Godot, RenderingServer | OpenGL | sRGB | 24 900 | 3.6 | 4.2 | 163 | 75.8 MB |
| Godot | OpenGL | sRGB | 10 900 | 7.4 | 8.0 | 167 | 75.8 MB |

<!-- end -->

### Effects on the web

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/effects-web-dark.svg"><img src="engine-comparison/effects-web-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Effects on the web; the table below has its numbers"></picture>

<!-- effects web -->

| Engine | Web renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| PixiJS | WebGL2 | sRGB | 47 600 | 1.8 | 36.6 | 241 | 99.8 KB |
| raylib | WebGL2 | sRGB | 45 600 | 1.9 | 29.1 | 203 | 60.5 KB |
| Phaser | WebGL | sRGB | 40 000 | 2.2 | 39.3 | 235 | 153 KB |
| **cog** | **WebGPU** | **linear** | **28 300** | **3.1** | **6.9** | **606** | **218 KB** |
| Defold | WebGL2 | sRGB | 13 500 | 5.3 | 6.0 | 273 | 605 KB |
| Ebitengine | WebGL2 | sRGB | 10 900 | 7.6 | 8.5 | 270 | 2393 KB |
| Bevy | WebGPU | linear | 10 400 | 6.5 | 7.3 | 581 | 1850 KB |
| Godot | WebGL2 | sRGB | 8 800 | 8.8 | 11.2 | 354 | 2757 KB |

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | Glows held at 60 fps | Mean at 5 000, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| cog, sRGB numbers blended | WebGPU | sRGB | 54 200 | 1.7 | 5.7 | 622 | 218 KB |
| PixiJS, ParticleContainer | WebGPU | sRGB | 51 900 | 1.7 | 7.5 | 536 | 101 KB |
| PixiJS, ParticleContainer | WebGL2 | sRGB | 49 700 | 1.8 | 64.0 | 228 | 103 KB |
| PixiJS | WebGPU | sRGB | 41 800 | 2.1 | 36.2 | 533 | 97.4 KB |
| Bevy, Material2d and MeshTag | WebGPU | linear | 30 800 | 2.8 | 23.1 | 737 | 1841 KB |
| Godot, RenderingServer | WebGL2 | sRGB | 23 800 | 3.9 | 4.7 | 342 | 2758 KB |
| Bevy | WebGL2 | linear | 6 800 | 10.1 | 11.6 | 406 | 2306 KB |

<!-- end -->

cog and Bevy blend in linear light, which is right for light and costs the graphics card more. The others add the sRGB numbers as they stand. cog's fast way does so too, as [its documentation tells a game to](architecture.md#the-formats), and the picture then differs.

## Text

A page of paragraphs in one font, wrapped to columns. A number in every paragraph changes each frame, so that all of it is laid out again. The still page is the same page with nothing changing.

![Text in cog](engine-comparison/text.webp)

<!-- text sources -->

Sources: [bevy](../bench/engines/text/bevy/), [cog](../bench/engines/text/cog/), [defold](../bench/engines/text/defold/), [ebiten](../bench/engines/text/ebiten/), [godot](../bench/engines/text/godot/), [love](../bench/engines/text/love/), [love-fast](../bench/engines/text/love-fast/), [phaser](../bench/engines/text/phaser/), [pixi](../bench/engines/text/pixi/), [raylib](../bench/engines/text/raylib/).

<!-- end -->

### Text on desktop

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/text-desktop-dark.svg"><img src="engine-comparison/text-desktop-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Text on desktop; the table below has its numbers"></picture>

<!-- text desktop -->

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| **cog** | **Vulkan** | **linear** | **SDF** | **493 500** | **0.4** | **0.5** | **0.16** | **114** | **11.7 MB** |
| LÖVE | OpenGL | sRGB | bitmap | 397 500 | 0.4 | 0.7 | 0.37 | 50 | 10.3 MB |
| raylib | OpenGL | sRGB | bitmap | 113 000 | 1.5 | 1.6 | 1.18 | 38 | 0.9 MB |
| Bevy | Vulkan | linear | bitmap | 108 000 | 1.7 | 2.3 | 0.47 | 234 | 37.9 MB |
| Defold | OpenGL | sRGB | SDF | 95 000 | 1.3 | 1.5 | 1.00 | 183 | 6.3 MB |
| Godot | Vulkan | sRGB | bitmap | 61 500 | 2.5 | 2.9 | 0.24 | 444 | 75.8 MB |
| Ebitengine | OpenGL | sRGB | bitmap | 43 500 | 4.3 | 5.6 | 3.13 | 132 | 12.0 MB |

Other renderers, and the fast ways:

| Engine | Renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|---|---|
| LÖVE, Text objects | OpenGL | sRGB | bitmap | 415 000 | 0.3 | 0.7 | 0.09 | 60 | 10.3 MB |
| Godot | OpenGL | sRGB | bitmap | 61 500 | 2.7 | 2.9 | 0.42 | 144 | 75.8 MB |

<!-- end -->

### Text on the web

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/text-web-dark.svg"><img src="engine-comparison/text-web-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in Text on the web; the table below has its numbers"></picture>

<!-- text web -->

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| **cog** | **WebGPU** | **linear** | **SDF** | **293 500** | **1.0** | **1.3** | **0.84** | **444** | **209 KB** |
| Phaser | WebGL | sRGB | bitmap | 160 000 | 0.8 | 1.2 | 0.42 | 253 | 154 KB |
| raylib | WebGL2 | sRGB | bitmap | 113 000 | 1.5 | 1.8 | 1.16 | 169 | 53.8 KB |
| Bevy | WebGPU | linear | bitmap | 41 500 | 4.3 | 5.0 | 0.80 | 454 | 2209 KB |
| PixiJS | WebGL2 | sRGB | bitmap | 34 000 | 4.0 | 5.1 | 0.07 | 659 | 117 KB |
| Defold | WebGL2 | sRGB | SDF | 26 000 | 4.0 | 4.0 | 3.00 | 244 | 616 KB |
| Godot | WebGL2 | sRGB | bitmap | 22 000 | 7.4 | 8.3 | 0.65 | 329 | 2990 KB |
| Ebitengine | WebGL2 | sRGB | bitmap | 10 500 | 15.7 | 24.5 | 13.48 | 294 | 3248 KB |

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | Glyphs | Characters held at 60 fps | Median at 10 000, ms | p99, ms | Still page, median, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|---|---|
| Bevy | WebGL2 | linear | bitmap | 40 000 | 4.0 | 4.3 | 0.67 | 349 | 2667 KB |
| PixiJS | WebGPU | sRGB | bitmap | 32 500 | 4.2 | 5.2 | 0.78 | 717 | 115 KB |

<!-- end -->

cog and Defold draw characters from a distance field, sharp at any size; the others draw pictures made at the size shown.

## The small game

Two layers of tiles under a moving camera, people who walk among them, and a HUD. Each person is a walk animation with 20 puffs of smoke and 20 sparks. Everything is drawn in order of how low it stands, so textures and blending change along the way, which is hard on batches. What grows is the number of people.

![The small game in cog](engine-comparison/game.webp)

<!-- game sources -->

Sources: [bevy](../bench/engines/game/bevy/), [cog](../bench/engines/game/cog/), [defold](../bench/engines/game/defold/), [ebiten](../bench/engines/game/ebiten/), [godot](../bench/engines/game/godot/), [godot-fast](../bench/engines/game/godot-fast/), [love](../bench/engines/game/love/), [phaser](../bench/engines/game/phaser/), [pixi](../bench/engines/game/pixi/), [pixi-fast](../bench/engines/game/pixi-fast/), [raylib](../bench/engines/game/raylib/).

<!-- end -->

### The small game on desktop

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/game-desktop-dark.svg"><img src="engine-comparison/game-desktop-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in The small game on desktop; the table below has its numbers"></picture>

<!-- game desktop -->

| Engine | Renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| Defold | OpenGL | sRGB | 3 980 | 1.5 | 2.0 | 193 | 6.4 MB |
| **cog** | **Vulkan** | **linear** | **3 340** | **1.4** | **1.7** | **126** | **11.9 MB** |
| LÖVE | OpenGL | sRGB | 3 200 | 0.7 | 1.0 | 92 | 10.3 MB |
| raylib | OpenGL | sRGB | 1 980 | 1.7 | 2.6 | 67 | 1.0 MB |
| Godot | Vulkan | sRGB | 1 400 | 1.0 | 1.9 | 633 | 75.9 MB |
| Ebitengine | OpenGL | sRGB | 1 130 | 4.2 | 6.7 | 142 | 12.1 MB |
| Bevy | Vulkan | linear | 460 | 5.4 | 7.0 | 384 | 44.3 MB |

Other renderers, and the fast ways:

| Engine | Renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build |
|---|---|---|---|---|---|---|---|
| Godot, CPUParticles2D | Vulkan | sRGB | 1 530 | 1.5 | 1.7 | 521 | 75.9 MB |
| Godot, CPUParticles2D | OpenGL | sRGB | 1 180 | 2.3 | 2.5 | 192 | 75.9 MB |
| Godot | OpenGL | sRGB | 250 | 11.4 | 17.7 | 194 | 75.9 MB |

<!-- end -->

### The small game on the web

<picture><source media="(prefers-color-scheme: dark)" srcset="engine-comparison/game-web-dark.svg"><img src="engine-comparison/game-web-light.svg" alt="Bar chart of what each engine holds at 60 frames a second in The small game on the web; the table below has its numbers"></picture>

<!-- game web -->

| Engine | Web renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| raylib | WebGL2 | sRGB | 1 740 | 2.5 | 5.6 | 272 | 94.4 KB |
| **cog** | **WebGPU** | **linear** | **1 600** | **2.5** | **3.8** | **609** | **287 KB** |
| Defold | WebGL2 | sRGB | 1 460 | 3.0 | 5.0 | 312 | 726 KB |
| PixiJS | WebGL2 | sRGB | 910 | 1.6 | 1.9 | 417 | 150 KB |
| Phaser | WebGL | sRGB | 800 | 2.5 | 4.1 | 434 | 218 KB |
| Godot | WebGL2 | sRGB | 220 | 14.6 | 21.8 | 474 | 3105 KB |
| Ebitengine | WebGL2 | sRGB | 160 | 18.8 | 19.6 | 364 | 3275 KB |
| Bevy | WebGL2 | linear | 120 | 26.0 | 28.6 | 420 | 3097 KB |

Other renderers, and the fast ways:

| Engine | Web renderer | Blending | People held at 60 fps | Median at 200, ms | p99, ms | Memory, MB | Build, brotli |
|---|---|---|---|---|---|---|---|
| PixiJS, ParticleContainer | WebGL2 | sRGB | 1 600 | 1.4 | 3.1 | 410 | 154 KB |
| PixiJS, ParticleContainer | WebGPU | sRGB | 1 010 | 1.9 | 4.5 | 514 | 151 KB |
| PixiJS | WebGPU | sRGB | 830 | 2.0 | 2.3 | 534 | 148 KB |
| Godot, CPUParticles2D | WebGL2 | sRGB | 770 | 4.0 | 5.3 | 452 | 3105 KB |
| Bevy | WebGPU | linear | 0 | 24.6 | 25.8 | 571 | 2641 KB |

<!-- end -->

cog has no particles of its own: each puff and spark is an entity the game moves. Godot, Defold, LÖVE and Phaser have particles, and use them.

## Where cog is not first

- **The small game.** On desktop Defold holds 3 980 people, cog 3 340, level with LÖVE's 3 200. On the web raylib holds 1 740, cog 1 600, as many as PixiJS' `ParticleContainer`, its fast way.
- **Effects.** cog is fifth of seven on desktop, below the median, and fourth of eight on the web: it blends in linear light. With the sRGB numbers blended it holds the most on desktop, and about as many as PixiJS' `ParticleContainer` on the web.
- **Sprites on the web.** raylib holds 183 400, cog 118 900. PixiJS' `ParticleContainer` holds 565 700, nearly five times what cog does.
- **Shaders on the web, by the fast ways.** PixiJS' `ParticleContainer` holds 475 700 and raylib in one batch 191 500, cog 104 400, level with Ebitengine's fast way.
- **Small loads.** What an engine holds is not how it does with little to draw. With 200 people in the small game on desktop LÖVE takes 0.7 ms, Godot 1.0 and cog 1.4; with 10 000 characters on the web Phaser takes 0.8 ms and cog 1.0.
- **Size and memory.** raylib, PixiJS and Phaser are smaller on the web; raylib, Defold and LÖVE on desktop, and Ebitengine in three scenes of five. cog takes more memory than raylib and LÖVE in every scene, and in Effects on the web the most of all.

## How it was measured

- **The machine:** AMD Ryzen 9 7950X3D, NVIDIA GeForce RTX 4070 SUPER with driver 620.73.04, Linux 7.0 under X11, Chrome 159 for the web. Nothing else ran beside a measurement, and no two ran at once.
- **The versions:** cog at commit `49381c05` with the change of [#2191](https://github.com/dvoyni/cog/issues/2191), Godot 4.8, Defold 1.14.2, raylib 6.2, LÖVE 11.5, Ebitengine 2.10.7, Bevy 0.20.1, PixiJS 8.24.0, Phaser 4.3.0. All are release builds. cog was measured on 2026-12-28, the others from 2026-12-25 to 2026-12-27.
- **A run:** 1920 by 1080, vsync and Chrome's frame cap off. Each load has 2 seconds to warm up and 4 that count. The load doubles until a frame takes longer than a sixtieth of a second, then closes in to within 5 %. Through WebGPU a page can hand over frames faster than the graphics card draws them, so what the card falls behind by is counted too. Each engine has three runs, each in a fresh process, and the middle one is told.
- **Held at 60** is the largest load whose median frame is within a sixtieth of a second. **The median at a load** is at one load all engines share. p99 is the frame time that 99 of 100 frames are within. A 0 held means that the smallest load was too much already, and "no frame" that the load gave no frame to count.
- **How far to trust a number:** the same build moves by about a tenth on the web from one start to the next. On desktop this processor has two unlike halves, and a frame of cog's took about a third longer on one of them. So two engines within a fifth of each other are best read as level, as cog and Phaser in Shaders on the web. Text on desktop moves the most: cog's three runs held 349 000, 493 500 and 515 500 characters, the lowest of them below LÖVE's 397 500.
- **The game's own code** is in the language each engine teaches, and its time is part of the frame: C in cog and raylib, Rust in Bevy, Go in Ebitengine, Lua in Defold and LÖVE, GDScript in Godot, JavaScript in PixiJS and Phaser. So a number tells what a game made the usual way gets, not what a renderer alone can do.
- **Not here:** LÖVE on the web, whose web builds are unofficial; Unity, whose terms restrict publishing benchmarks; phones, Windows, macOS and 3D.

What each engine does in each scene, and all that is not the same between them, is in [the benchmark's README](../bench/engines/README.md). Every run's raw frame times are in [`bench/engines/results/`](../bench/engines/results/).

## Run it yourself

On Linux, with the engines installed as [the README](../bench/engines/README.md#what-it-needs) says, in `bench/engines/`:

```sh
./build_desktop.sh sprites cog godot      # builds the scene in the engines named, or in all
node run.js sprites desktop cog godot     # measures them, one after another
./build_web.sh sprites cog godot          # the same on the web
node run.js sprites web cog godot
node tables.js sprites                    # prints the scene's tables
node comparison.js                        # draws this page's charts and tables again
```

## Corrections

If you know one of these engines and see it used wrongly, [open an issue](https://github.com/dvoyni/cog/issues) or a pull request that changes its folder under `bench/engines/`. We measure it again and publish what it gives, also where it puts cog lower.
