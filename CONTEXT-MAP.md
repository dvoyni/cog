# Context Map

## Contexts

- [Kernel](./kernel/CONTEXT.md): runs plugins' work as jobs over shared resources, ordering jobs and keeping their locks apart
- [ECS](./plugins/ecs/CONTEXT.md): worlds of entities with pointer-free components, worked on by systems that run as kernel tasks
- [Metronome](./plugins/metronome/CONTEXT.md): paces the tracks an application declares, publishing each beat as a kernel event
- [Gfx](./plugins/gfx/CONTEXT.md): the GPU as a kernel sees it, a thin mirror of wgpu that draws one frame per beat of the render track
- [Platform](./plugins/platform/CONTEXT.md): what the operating system provides, windows and filesystems, declared as interfaces an implementing plugin fills
- [Input](./plugins/input/CONTEXT.md): what a player does with a keyboard, a mouse and gamepads, as state and events, from sockets that implementing plugins fill
- [Mux](./plugins/mux/CONTEXT.md): a game's true state as plain data, shown through timed overrides that catch what is drawn up to it
- [Render](./plugins/render/CONTEXT.md): the immediate-mode rendering API over gfx, drawing meshes with materials into passes, and loading and sharing the shaders, textures and buffers they use
- [Canvas](./plugins/canvas/CONTEXT.md): 2D on render, the sprites, shapes, text and meshes a frame records as entries, sorted and drawn through 2D materials
- [Sfx](./plugins/sfx/CONTEXT.md): sound as a kernel sees it, clips played as voices on buses and heard from a listener, mixed by a backend plugin beneath it
- [UI](./plugins/ui/CONTEXT.md): a game's interface, declared each update as trees of elements that are sized, placed, drawn and given input
- [Storefront](./plugins/storefront/CONTEXT.md): the service a game ships on, its achievements, stats, player and store page, reached through a backend beneath it
- [MCP](./plugins/mcp/CONTEXT.md): a running game as an agent sees it, the capabilities its plugins bind, served over the Model Context Protocol by a broker that knows none of them
- [Plugin files](./libs/plugin/CONTEXT.md): the files a plugin carries beside the game, kept in its redist tree, found where the build put them, and laid beside a shipped game's executable by cogship

## Relationships

- **Kernel → ECS**: a world, its stores and its command buffers are kernel resources; a system is a kernel task, and its parameters declare its lock set through the kernel's `Access`.
- **Kernel → Plugin files**: a carried file is found through the `kernel.Plugin` that carries it, whose source folder holds its redist tree in any build but a shipped game's.
- **Kernel → Metronome**: a beat is a kernel event, and a beat stays in flight until its publication's out dependency finishes.
- **Kernel → Platform**: windows, the FileSystem and values are kernel resources an implementing plugin installs; the pump is a task pinned to the main thread.
- **Metronome → Gfx**: gfx's draw chain hangs off a beat of the render track, and the beat stays in flight until the frame is presented.
- **Platform → Gfx**: gfx keeps one surface per platform window, created from its native handle when the window opens.
- **Gfx → Wgpunative**: wgpunative binds gfx's backend seam over wgpu-native and pins the gfx tasks that touch a surface or the device's lifetime on the main thread; its words are gfx's, so it keeps no glossary of its own.
- **Platform → Host**: host binds platform's window, URL and operating system seams over each desktop system's own API, and makes its window calls from platform's pump, pinned to the main thread; its words are platform's, so it keeps no glossary of its own.
- **Platform → Input**: input's events name platform's windows, and input reads their focus, effective cursor mode and applied cursor position; its task is scheduled after platform's pump.
- **Input → Host**: host binds input's keyboard and mouse socket, reporting focus changes in order with the keys.
- **Input → Gamepad**: gamepad binds input's gamepad socket and reads the machine's devices when input's task asks; its words are input's, so it keeps no glossary of its own.
- **Gfx → Render**: render draws through gfx alone, and none of render's users reaches gfx; render's frame event is published inside gfx's draw event, and its recovery, capture and readback events inside gfx's own.
- **Platform → Render**: render reads every loaded asset through the FileSystem; bytes that are not files reach it through a memory mount.
- **Platform → Sfx**: sfx reads every clip by its path through the FileSystem; bytes that are not files reach it through a memory mount.
- **Sfx → Otosound**: otosound binds sfx's backend seam and mixes each flush's changes on a device thread outside the kernel; its words are sfx's, so it keeps no glossary of its own.
- **Render → Canvas**: canvas draws through render alone and reaches no gfx; its frame event is published inside render's, its entries are sorted and drawn as one command list per camera order among render's, and what canvas needs that render lacks is a delta to render.
- **Canvas → UI**: ui draws through canvas alone, as one task's command list narrowed to each element, and sets canvas cameras; its screen is what a camera shows, by canvas's own projection, and a root's layer is a canvas layer.
- **Metronome → UI**: an update beat is one round of reacting, declaring and layout, each step of it inside the beat's publication.
- **Platform → UI**: the windows' sizes and scales are what ui lays out on.
- **Storefront → Steamworkshop**: steamworkshop is a plugin the game lists, which binds a backend over Steam to storefront's backend seam; its words are storefront's, so it keeps no glossary of its own.
- **Platform → Steamworkshop**: steamworkshop, listed after host, wraps platform's on-screen keyboard and URL opener seams with Steam's keyboard and a URL opener over Steam's overlay, which hands what the overlay does not take to host's; its words there are platform's.
