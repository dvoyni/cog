# PROTOTYPE: two SDL3 windows over wgpu-native, through purego

This is throwaway code for [SDL3 and wgpu-native spike: two windows cleared and presented on Windows, Linux and macOS](https://github.com/dvoyni/cog/issues/1181). It lives only on the branch `prototype/sdl3-wgpu-native-windows`.

What the program does:
- opens two resizable SDL3 windows, each with a wgpu-native surface;
- clears each to its colour and presents it every beat of a loop the program owns, with `SDL_PollEvent` pumping;
- at 4 s, resizes A with `SDL_SetWindowSize`;
- at 5 s on Windows, puts B in a modal resize: the system menu's keyboard Size command, posted from another thread, then arrows and Enter. Windows warps the cursor to the window's edge while it lasts. Meanwhile the program draws from `SDL_AddEventWatch` on `SDL_EVENT_WINDOW_EXPOSED`;
- at 10 s, releases the surfaces, destroys both windows and quits.

Every call goes through `purego.RegisterLibFunc`. The two request callbacks pass their `…CallbackInfo` by value. Everything is built at `CGO_ENABLED=0`, for windows/amd64, linux/amd64, darwin/arm64 and darwin/amd64.

```
CGO_ENABLED=0 go build -o spike ./plugins/platform/prototype-sdl3-wgpunative
./spike -sdl <SDL3 library> -wgpu <wgpu-native library> [-backend 4|5|6] [-seconds 10]
```

## Results

| | Windows, Vulkan | Windows, DX12 | WSLg, X11 | WSLg, Wayland | macOS 26.6.2, arm64 |
|---|---|---|---|---|---|
| SDL3 | 3.4.22 release DLL | same | 3.4.0 `.so` from Zyko0/go-sdl3 | same | 3.4.22 framework (macos-arm64_x86_64 slice) |
| SDL video driver | windows | windows | x11 (SDL's default on WSLg) | wayland (`SDL_VIDEO_DRIVER=wayland`) | cocoa |
| Adapter | RTX 4070 SUPER | RTX 4070 SUPER | llvmpipe (lavapipe), CPU | llvmpipe, CPU | Apple M2 Pro, Metal, integrated |
| Native handle | HWND, HINSTANCE | same | `Display*`, Window XID | `wl_display*`, `wl_surface*` | `CAMetalLayer` from `SDL_Metal_CreateView` |
| Surface formats | BGRA8, RGBA8 and more | same | BGRA8 sRGB, BGRA8 | same | BGRA8 sRGB, BGRA8, RGBA16F, RGB10A2 |
| Present modes | Fifo, FifoRelaxed, Mailbox, Immediate | Mailbox, Fifo, Immediate | all four | Mailbox, Fifo | Fifo, Immediate |
| Loop beats in 10 s (Fifo, two windows) | 480 | 473 | 4626: Fifo not paced | 617 | 1198 in 20 s, as an app (see below) |
| Acquire and present | all optimal and successful | same | same | same | all successful as an app, apart from 2 Occluded at start; every one Occluded from a terminal |
| A resized to 560×380 | reconfigured from the watch's `PIXEL_SIZE_CHANGED` | same | same | same | reconfigured, 1120×760 px |
| B's modal resize (2.2 s) | 128 frames drawn from the watch, B 624×524 | 129 frames, same size | no modal loops | no modal loops | live resize by synthetic drag (3.6 s): 213 frames from the watch, 127 reconfigures, 1202×902 px |
| Thread of the event watch | main | main | main | main | main |
| Errors | none | none | none | none | none |
| Close and quit | clean | clean | clean | clean | clean |

Notes:
- **Adapter choice.** With `compatibleSurface` and no backend, wgpu-native picked Vulkan over DX12 on Windows. A backend that wants DX12 asks for it.
- **WSLg's default is X11.** SDL falls back to XWayland when the compositor lacks `fifo-v1`, which WSLg's does. So the Linux handle's kind is chosen at run time, and the surface source is picked from `SDL_GetCurrentVideoDriver()`.
- **Pacing on X11 under WSLg.** Fifo did not pace the X11 surface there: about 460 beats a second. Wayland paced at about 62.
- **Two windows on Wayland** opened and presented. The gogpu fork's one-window limit does not apply.
- **Software adapter on Linux.** lavapipe served every Linux run, so it can stand in for tests there.
- **The modal loop.** During it, only the watch runs: the loop's beats stop inside `SDL_PollEvent`. The watch drew about 58 frames a second, all on the main thread. Here it ran with no locks around it. In cog it would run inside the `ProcessEvents` job; see [drawing through a Windows modal loop](https://github.com/dvoyni/cog/issues/1194).
- **Threads.** Every SDL and wgpu call, and every callback, ran on the main thread, which `init` locks with `runtime.LockOSThread`.
- **`FreeMembers` was skipped.** `wgpuSurfaceCapabilitiesFreeMembers` takes a 64-byte struct by value, and the spike leaks it.

## macOS

The program ran unchanged, at `ae3ffd0e`, on macOS 26.6.2 on an Apple M2 Pro. It used SDL3 3.4.22's framework and wgpu-native v29.0.1.1 aarch64. An Orca worker drove B's live resize with synthetic CGEvent drags.

- **Started from a terminal, nothing is presented.**
  - The bare binary's windows open behind the active app, under macOS's cooperative activation.
  - wgpu-hal's Metal backend checks the window's occlusion state, so every acquire answers Occluded (`0x30001`, a wgpu-native status). Nothing is drawn.
  - The loop then spins with nothing to pace it: 6.6 million beats in 20 s.
  - There were no errors.
- **Started as a minimal `Spike.app` through `open`,** with no code change, everything works:
  - 1198 beats in 20 s;
  - every acquire optimal and every present successful, apart from 2 Occluded at start;
  - A reconfigured to 1120×760 px.
- **Live resize.** During a 3.6 s drag of B's corner, the loop stopped and only the watch ran. It drew B 213 times, about 59 a second, and reconfigured it 127 times, to 1202×902 px. A was not drawn meanwhile.
- **Threads.** The main thread and the watch's thread were the same in every run.
- **Present modes.** Metal offers Fifo and Immediate only, so there is no Mailbox.
