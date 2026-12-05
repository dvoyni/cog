# What CI can run of the SDL3 plugin and the wgpu-native backend, and how tests make a device loss

Research for [cog#1220](https://github.com/dvoyni/cog/issues/1220), on the map [cog#1175](https://github.com/dvoyni/cog/issues/1175). Gathered 2026-12-05.

The question: on GitHub's hosted runners (`windows-latest`, `ubuntu-latest` and `macos-latest`), which GPU adapter does wgpu-native find, can SDL3 open windows and present to them, how does a test make a device loss, and what does it cost in time and minutes? The answers are facts about the runners and the tools as of the date above. They are not a test design: that is [cog#1223](https://github.com/dvoyni/cog/issues/1223).

## Sources and versions

| Source | Version | Role |
|---|---|---|
| `actions/runner-images` | [`237b61e`](https://github.com/actions/runner-images/tree/237b61eac51a84fe74d93db2fa0b93a812d3803d) (2026-12-04) | which image each label runs, and its installed software: [Ubuntu 26.04](https://github.com/actions/runner-images/blob/237b61eac51a84fe74d93db2fa0b93a812d3803d/images/ubuntu/Ubuntu2604-Readme.md) image 20261122.9.1, [Windows Server 2025](https://github.com/actions/runner-images/blob/237b61eac51a84fe74d93db2fa0b93a812d3803d/images/windows/Windows2025-VS2026-Readme.md) image 20261123.321.1, [macOS 26 arm64](https://github.com/actions/runner-images/blob/237b61eac51a84fe74d93db2fa0b93a812d3803d/images/macos/macos-26-arm64-Readme.md) image 20261130.0538.1 |
| GitHub docs, read 2026-12-05 | | [GitHub-hosted runners](https://docs.github.com/en/actions/reference/runners/github-hosted-runners), [larger runners](https://docs.github.com/en/actions/reference/runners/larger-runners), [limits](https://docs.github.com/en/actions/reference/limits), [Actions billing](https://docs.github.com/en/billing/concepts/product-billing/github-actions) |
| `gfx-rs/wgpu` | [`b5241ea`](https://github.com/gfx-rs/wgpu/blob/b5241ea0af632ece4fa0e2ff162509d30f211334/.github/workflows/ci.yml), `.github/workflows/ci.yml` and `.github/actions/` | how wgpu's own CI gives its GPU tests an adapter on each OS |
| `gfx-rs/wgpu-native` | [v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1), its release libraries; [PR #641](https://github.com/gfx-rs/wgpu-native/pull/641) | the library under test, and the layer test its PR describes |
| SDL | [3.4.22](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) release DLL and framework; Ubuntu's `libsdl3-0` 3.4.2 | windows |
| Mesa | Ubuntu 26.04's `mesa-vulkan-drivers` 26.2.4; [environment variables](https://docs.mesa3d.org/envvars.html) | lavapipe |
| weston | Ubuntu 26.04's 14.0.2; [weston(1)](https://manpages.debian.org/unstable/weston/weston.1.en.html) (16.0.2) | the headless Wayland compositor |
| Vulkan loader | [`LoaderLayerInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/6e44707543b06978419e7e702f32aed9f6928b0f/docs/LoaderLayerInterface.md) at `6e44707` | how a layer is found, enabled and written |
| Vulkan SDK | 1.4.363.1 for Windows, its layer manifests in `Bin/`; [Crash Diagnostic Layer README](https://github.com/LunarG/CrashDiagnosticLayer) | which layers exist |
| Microsoft | [`ID3D12Device5::RemoveDevice`](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device5-removedevice), [`D3D12CreateDevice`](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-d3d12createdevice), [DRED](https://learn.microsoft.com/en-us/windows/win32/direct3d12/use-dred); Windows SDK 10.0.26100 headers | a device removal on DX12 |
| Apple | [Handling external GPU additions and removals](https://developer.apple.com/documentation/metal/handling-external-gpu-additions-and-removals) | removal on Metal |
| cog's CI | run [47527932205](https://github.com/dvoyni/cog/actions/runs/47527932205) of `test.yml` on `main` at `0bb5f97d` | today's times |
| Probe runs | runs [47550403964](https://github.com/dvoyni/cog/actions/runs/47550403964) and [47550882233](https://github.com/dvoyni/cog/actions/runs/47550882233), from a scratch branch since deleted | what each runner did with SDL3 and wgpu-native |

**The probes.** The spike of [cog#1181](https://github.com/dvoyni/cog/issues/1181) (`plugins/platform/prototype-sdl3-wgpunative` on `prototype/sdl3-wgpu-native-windows`) opens two SDL3 windows, gives each a wgpu-native surface, and clears and presents them for a few seconds, resizing one and, on Windows, putting the other through a modal resize. For these runs it gained three flags: `-fallback` sets `forceFallbackAdapter`; `-lose-layer <library>` calls the device-lost layer's trigger at 3 s; `-remove-d3d12 warp` calls `RemoveDevice` at 3 s. It ran at `CGO_ENABLED=0`, with wgpu-native v29.0.1.1 on every runner, SDL 3.4.22 on Windows and macOS, and Ubuntu's SDL 3.4.2 on Linux, since SDL publishes no Linux binaries. The same layer and `RemoveDevice` probes also ran on a Windows 11 machine (build 26300) with an RTX 4070 SUPER. Both are throwaway and are not kept on any branch.

## Answer in short

- **Adapters.** Every runner has one, and none has a hardware GPU.
  - `windows-latest` has WARP ("Microsoft Basic Render Driver", type CPU, on DX12). wgpu-native picks it with or without `forceFallbackAdapter`. Vulkan finds no adapter: the loader is installed, but no driver.
  - `ubuntu-latest`, now Ubuntu 26.04, has no Vulkan driver until `mesa-vulkan-drivers` is installed. lavapipe then serves Vulkan, with or without `forceFallbackAdapter`.
  - `macos-latest` is a virtual M1 with a Metal device, "Apple Paravirtual device". wgpu-native picks it on Metal as an integrated GPU.
- **Windows.** SDL3 opened two windows and presented to them on every runner and every display tried:
  - Windows' own desktop, where the runner runs in an interactive session;
  - Xvfb on Ubuntu, already installed and used by cog's CI;
  - weston's headless backend on Ubuntu, after installing `weston`;
  - macOS' own session, from the shell and as an app.
  - Fifo paced presents on Windows, weston and macOS, and did not pace them on Xvfb.
- **Device loss.** No published Vulkan layer answers `VK_ERROR_DEVICE_LOST` on demand. Two ways worked, each reaching wgpu-native as a lost device:
  - **Vulkan:** a layer of about 150 lines of C, loaded through the loader's environment variables, returns `VK_ERROR_DEVICE_LOST` once the test calls a function it exports. It worked on lavapipe in CI and on NVIDIA locally.
  - **DX12:** `ID3D12Device5::RemoveDevice`, called through `syscall` on the device wgpu-native made. D3D12 hands any caller the same device for the same adapter. It worked on WARP in CI, and on WARP and NVIDIA locally.
  - Metal has no way to make a loss, and wgpu does not detect one there.
  - Upstream wgpu-native v29.0.1.1 then aborts at the next acquire, submit or texture release, as [cog#1189](https://github.com/dvoyni/cog/issues/1189) expects. Recovery can be shown only on the fork.
- **Time and cost.** The minutes are free for this public repository. A probe job took 60 to 75 s on any runner, setup included. wgpu-native found its adapter in 0.4 to 95 ms. The gogpu plugin's 74 tests take 8.5 s on Windows, 28.2 s on Linux under `-race`, and 6.1 s on macOS.
  - The free plan runs at most 5 macOS jobs at once.
  - A macOS runner has 3 cores and 7 GB, against 4 cores and 16 GB on the others.

## Adapters

| | `windows-latest` | `ubuntu-latest` | `macos-latest` |
|---|---|---|---|
| Image | Windows Server 2025, build 26100 | Ubuntu 26.04.1, kernel 7.0 (Azure) | macOS 26.7.2, arm64 |
| The machine | 4 cores, 16 GB; display adapter "Microsoft Hyper-V Video", desktop 1024×768 | 4 cores, 16 GB; `/dev/dri/card1`, no Vulkan driver for it | "Apple Virtual Machine 1", Apple M1 (Virtual), 3 cores, 7 GB |
| Installed before any setup | `d3d12.dll`, `d3d10warp.dll` 10.0.26100.33648, `vulkan-1.dll`, `vcruntime140.dll`; Graphics Tools, with `d3d12SDKLayers.dll` | `libvulkan1` 1.4.341 (the loader), `libgl1-mesa-dri`, `xvfb`; `/etc/vulkan/icd.d` empty | Xcode, Homebrew |
| Default request (no backend, no fallback) | WARP, DX12, type CPU, in 16 to 95 ms | lavapipe, "llvmpipe (LLVM 22.1.2, 256 bits)", Vulkan, type CPU, in 2 to 4 ms, once `mesa-vulkan-drivers` 26.2.4 is installed | "Apple Paravirtual device", Metal, type integrated GPU, in 0.4 to 1.3 ms |
| `forceFallbackAdapter` | WARP | lavapipe | none: no CPU adapter on Metal ([wgpu-native research](https://github.com/dvoyni/cog/blob/research/wgpu-native-purego/plugins/gfx/docs/research/wgpu-native-purego.md#forcing-the-fallback-adapter)); not run here |
| Vulkan | no adapter | lavapipe | not applicable: wgpu-native uses Metal |
| Hardware adapter | none | none | none: the paravirtual device is Apple's virtualization of the host's GPU |

Notes:

- **Windows has no hardware adapter.** `Win32_VideoController` lists only Hyper-V's video adapter, and wgpu-native answers WARP even when the fallback is not forced, so a test needs no flag to run there. The MSVC build of wgpu-native needs `VCRUNTIME140.dll`, which the image has.
- **Vulkan on Windows needs a driver installed.** wgpu's CI installs Mesa's lavapipe from `pal1000/mesa-dist-win` and points `VK_DRIVER_FILES` at its manifest (`.github/actions/install-mesa`). It also installs WARP from NuGet, since its DX12 tests pin a WARP version (`xtask/src/install_warp.rs`). Neither was tried here.
- **lavapipe on Ubuntu is one package.** `mesa-vulkan-drivers` brings `lvp_icd.json` into `/usr/share/vulkan/icd.d`, beside the hardware drivers' manifests, which find nothing on the runner. `vulkaninfo --summary` lists one device, `PHYSICAL_DEVICE_TYPE_CPU`, Mesa 26.2.4. wgpu's CI downloads its own Mesa build instead and sets `VK_DRIVER_FILES`.
- **macOS has a Metal device.** `MTLCopyAllDevices` lists only "Apple Paravirtual device", which reports unified memory and the `mac2` family but not `apple7`. GitHub's runner docs say nothing of Metal: they state only that nested virtualization is not supported, "due to the limitation of Apple's Virtualization Framework". wgpu's CI runs its GPU tests on `macos-26` in forks, and on Blacksmith's macOS 26 hosts in its own repository. What fails without a Metal device was not seen on any runner.
- **Surfaces.** On WARP, surfaces offer Fifo, Mailbox and Immediate and only the Opaque alpha mode. On lavapipe under Xvfb they offer all four present modes. Under weston they offer Fifo, Mailbox and Immediate. On the paravirtual device they offer Fifo and Immediate.

## Windows on each runner

| Display | Runner | SDL driver | Result |
|---|---|---|---|
| Windows' desktop | `windows-latest` | `windows` | Two windows on WARP, every acquire and present successful, about 60 loop beats a second (Fifo paced). The modal resize ran: 136 frames were drawn from the event watch during it. |
| Xvfb | `ubuntu-latest` | `x11` | Two windows on lavapipe, every acquire and present successful, about 1,600 loop beats a second: Fifo did not pace, as under WSLg's X11 in the spike. |
| weston's headless backend | `ubuntu-latest` | `wayland` | Two windows on lavapipe, every acquire and present successful, about 35 loop beats a second with the default renderer, 40 with `--renderer=gl`. |
| macOS' session | `macos-latest` | `cocoa` | Two windows on Metal, both from the shell and as an app started with `open`. About 59 acquires a second per window succeeded and were presented. Others answered Occluded (`0x30001`): 472 of 827 from the shell, 1,630 of 1,988 as an app. |

Notes:

- **Windows: the runner is in an interactive session.** The probe ran in session 2, not in session 0, where services run, so windows and DXGI swapchains work. wgpu's CI moves its surface test into session 1 with PsExec only on its own Blacksmith hosts, where "the runner is a service in session 0, where DXGI cannot create a swapchain" (`.github/actions/run-surface-test-in-session-1`). On GitHub's hosted runners it runs it in place. cog's own `windows` job already opens gogpu's windows there.
- **Xvfb** is in the Ubuntu image's apt package list (2:21.1.22) and cog's `test.yml` already runs `xvfb-run -a`.
- **weston is not installed.** `apt-get install weston` brings 14.0.2. It needs `XDG_RUNTIME_DIR` set, and it ran as:

  ```
  weston --backend=headless --socket=wl-ci --idle-time=0 &
  WAYLAND_DISPLAY=wl-ci SDL_VIDEO_DRIVER=wayland <test>
  ```

  - With no `--renderer`, weston 14's headless backend logged its no-op renderer. The surfaces then offered two formats.
  - With `--renderer=gl`, it rendered on llvmpipe through EGL, and the surfaces offered six formats.
  - SDL found no libdecor plugin and opened its windows without decorations, which changes nothing for a test.
  - weston's manual page says the headless backend "runs in memory. It can be used to capture Weston outputs or to test client applications"; `--idle-time=0` "effectively disables the timeout".
  - `SDL_VIDEO_DRIVER=wayland` is needed: SDL prefers X11 where the compositor lacks `fifo-v1` (the spike's notes).
- **macOS: windows present from the shell.** On the M2 Pro in the spike, a bare binary run from a terminal opened behind the active app and every acquire answered Occluded ([cog#1199](https://github.com/dvoyni/cog/issues/1199)). On the runner, both ways presented about 59 frames a second per window. The extra Occluded acquires were not explained here.
- **One window in Wayland:** not a limit here. Both windows presented under weston, as the spike saw under WSLg.

## Making a device loss

### What exists

- **No published Vulkan layer answers `VK_ERROR_DEVICE_LOST` on demand.**
  - The Vulkan SDK 1.4.363.1 ships `VK_LAYER_KHRONOS_validation`, `…_profiles`, `…_shader_object` and `…_synchronization2`, and LunarG's `api_dump`, `crash_diagnostic`, `gfxreconstruct`, `monitor` and `screenshot`. It ships no device simulation layer.
  - The profiles layer's settings simulate a profile's capabilities: API version, features, properties, extensions, formats and video capabilities. Nothing else.
  - The Crash Diagnostic Layer writes a dump "if `vkQueueSubmit()` or other Vulkan functions returns a fatal error code (usually `VK_ERROR_DEVICE_LOST`)". Its watchdog writes a dump "as if a lost device error was encountered", but returns nothing to the application.
  - Ubuntu's packages add `VK_LAYER_INTEL_nullhw` and Mesa's `overlay`, `screenshot`, `device_select` and `anti_lag`. None makes a loss.
- **Mesa makes no loss either.**
  - `MESA_VK_ABORT_ON_DEVICE_LOSS` "causes the Vulkan driver to call abort() immediately after detecting a lost device".
  - `LP_CONTEXT_RESET_FILE` emulates a device reset only for llvmpipe's OpenGL contexts that ask to lose context on reset, and is unsupported on Windows.
- **PR #641's layer is not published.** Its author wrote: "I can contribute the layer if that would be useful."
- **On DX12, Microsoft documents `ID3D12Device5::RemoveDevice`:** it tells the runtime "that the GPU device encountered a problem, and can no longer be used", and signals every fence. It needs Windows build 20348 or later; the runner has 26100.
  - DRED and the debug layer report the cause of a removal. The DRED page documents no way to force one.
- **On Metal, Apple documents no way to make a loss.** Its removal notifications cover external GPUs a person unplugs, and `MTLCopyAllDevicesWithObserver` and its notifications are marked deprecated.
  - wgpu-hal's Metal backend does not treat a failed command buffer as a loss anyway ([wgpu-native research, Device loss](https://github.com/dvoyni/cog/blob/research/wgpu-native-purego/plugins/gfx/docs/research/wgpu-native-purego.md#device-loss)). So no test can show recovery on Metal: it is the backend gap gfx's design already records.

### Vulkan: a layer of our own

The loader's [layer interface](https://github.com/KhronosGroup/Vulkan-Loader/blob/6e44707543b06978419e7e702f32aed9f6928b0f/docs/LoaderLayerInterface.md) sets what such a layer is:

- a shared library exporting `vkNegotiateLoaderLayerInterfaceVersion`;
- intercepting at least `vkGetInstanceProcAddr` and `vkCreateInstance`, and `vkGetDeviceProcAddr` and `vkCreateDevice` for device calls;
- keeping the next layer's functions from the link info the loader chains into each create info;
- described by a JSON manifest.

The loader finds it through `VK_ADD_LAYER_PATH`, a directory searched before the standard ones, and enables it through `VK_INSTANCE_LAYERS` or `VK_LOADER_LAYERS_ENABLE`. wgpu-native needs no change.

The probe's layer was 145 lines of C:

- **What it answers.** Once lost, it returns `VK_ERROR_DEVICE_LOST` from every call that can return it, and passes every call down until then. The calls are `vkQueueSubmit`, `vkQueueSubmit2`, `vkQueuePresentKHR`, `vkAcquireNextImageKHR`, `vkWaitForFences`, `vkGetFenceStatus`, `vkGetSemaphoreCounterValue`, `vkWaitSemaphores`, `vkDeviceWaitIdle` and `vkQueueWaitIdle`, with their KHR aliases. That covers every call PR #641's table names.
- **The trigger.** It exports `cog_lose_device(void)`. The test opens the layer's library by the same path, which hands back the module the loader already loaded, and calls it through purego (`RegisterLibFunc` on the handle `Dlopen` or `LoadLibrary` returned). The layer state is then the test's to set at any point, with no file or environment variable to poll.
- **The manifest:**

  ```json
  {"file_format_version":"1.2.0","layer":{"name":"VK_LAYER_COG_device_lost","type":"GLOBAL",
   "library_path":"./liblostlayer.so","api_version":"1.4.0","implementation_version":"1",
   "description":"answers VK_ERROR_DEVICE_LOST once cog_lose_device is called"}}
  ```

  A relative `library_path` is read from the manifest's directory. On Windows, `".\lostlayer.dll"` is invalid JSON and the loader skips the manifest; `"./lostlayer.dll"` works.
- **Its dispatch is global.** The probe kept one set of next functions, which holds for one instance and one device. A layer kept for tests would key them by the dispatchable handle, as the loader's examples do.
- **It is C.** Go builds a library with C entry points only through cgo (`-buildmode=c-shared`), so the layer is a C file built by a C compiler, apart from the Go build. Every runner has one: GCC 13 to 15 and Clang on Ubuntu, GCC 15.2, LLVM and MSVC on Windows, Xcode's Clang on macOS.
- **Building it** took 0.2 s on the Ubuntu runner, with `gcc -shared -fPIC -O2`, once `libvulkan-dev` brought the headers. Locally on Windows, MSYS2's GCC 15.2 built it against the Vulkan SDK's headers.

Results, with upstream wgpu-native v29.0.1.1:

| Where | Adapter | What happened after `cog_lose_device` |
|---|---|---|
| `ubuntu-latest`, Xvfb | lavapipe | The next `wgpuSurfaceGetCurrentTexture` aborted: "Error in wgpuSurfaceGetCurrentTexture: Validation Error. Caused by: Parent device is lost". |
| Local Windows 11 | RTX 4070 SUPER, Vulkan | The same abort, at the same call. |

`VK_LOADER_DEBUG=layer` showed the loader finding the manifest in CI. With the fork of [cog#1189](https://github.com/dvoyni/cog/issues/1189), the same acquire should answer its Error status and reach the device-lost callback, as PR #641's table reports for `vkAcquireNextImageKHR`.

Where it can run: wherever wgpu-native uses Vulkan.

- `ubuntu-latest` on lavapipe;
- Linux and WSL machines on lavapipe or a GPU;
- Windows machines with a GPU's Vulkan driver;
- `windows-latest` only once a Vulkan driver is installed (untried);
- never macOS, where wgpu-native uses Metal.

### DX12: `RemoveDevice` on wgpu-native's own device

[`D3D12CreateDevice`](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-d3d12createdevice) says: "Direct3D 12 devices are singletons per adapter. If a Direct3D 12 device already exists in the current process for a given adapter, then a subsequent call to D3D12CreateDevice returns the existing device." Adapters are matched by LUID. So a test reaches wgpu-native's device with no native handle from wgpu-native, in four calls through `syscall.SyscallN`, with no cgo:

1. `CreateDXGIFactory2` from `dxgi.dll`, for `IDXGIFactory4`.
2. `IDXGIFactory4::EnumWarpAdapter`, vtable slot 27. A hardware adapter is found by its LUID with `EnumAdapterByLuid`, slot 26, or by enumeration with `EnumAdapters1`, slot 12.
3. `D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device5, &device)` from `d3d12.dll`.
4. `ID3D12Device5::RemoveDevice`, slot 58, and `GetDeviceRemovedReason`, slot 37.

The slots were counted in the Windows SDK 10.0.26100 headers' C vtables. Four methods that return structs, `GetResourceAllocationInfo`, `GetCustomHeapProperties`, `GetAdapterLuid` and `GetResourceAllocationInfo1`, are declared twice there, under `#if !defined(_WIN32)` and `#else`, and each counts once. A first count that took both declarations called the wrong methods.

Results, with upstream wgpu-native v29.0.1.1:

| Where | Adapter | What happened |
|---|---|---|
| Local Windows 11, a wgpu-native program without windows | WARP, and the RTX 4070 SUPER (found with `EnumAdapters1(0)`) | `GetDeviceRemovedReason` went from `S_OK` to `0x887A0005`, `DXGI_ERROR_DEVICE_REMOVED`. The next `wgpuDeviceCreateBuffer` passed "Parent device is lost" to the uncaptured-error callback as a validation error. The device-lost callback did not run. The next `wgpuQueueSubmitForIndex` aborted. |
| `windows-latest`, the SDL3 spike | WARP | The same removed reason. The next frame's `wgpuTextureRelease` of the surface texture it did not present aborted: "Parent device is lost". |
| Local Windows 11, the SDL3 spike | WARP | The same abort, at the same call. |

So the removal reaches wgpu-native's device on WARP and on hardware. The removed device affected only the process that removed it: the machine's desktop and other programs kept running. Two observations bear on the fork of [cog#1189](https://github.com/dvoyni/cog/issues/1189):

- **Creation calls see the loss as a validation error.** A loss first met by a creation call reached the uncaptured-error callback as a validation error, and not the device-lost callback. The research expected creation calls that use the error sink to fire the device-lost callback.
- **The texture release is a loss path.** It is the `wgpuTextureRelease` path the [NativeHandle ticket](https://github.com/dvoyni/cog/issues/1195) added to the fork's list.

## Time and cost

Probe job wall times, setup-go, downloads and every step included:

| Runner | Job | Steps worth noting |
|---|---|---|
| `ubuntu-latest` | 60 s | `apt-get update` 4.6 s; installing lavapipe, weston, SDL3, `vulkan-tools` and the validation layers 12.1 s (114 MB); building the spike 5.2 s; each 6 s spike run 6.2 to 6.4 s |
| `windows-latest` | 74 s | building the spike 6.0 s; each 6 s spike run 7.5 to 8.0 s, the modal resize included |
| `macos-latest` | 67 s | mounting SDL's disk image and unzipping wgpu-native about 3 s; building the spike 4.7 s; each 6 s spike run 6.7 to 7.0 s |

Kernel-level GPU tests today are the gogpu plugin's: 74 test functions, whose harness spawns a kernel of metronome, platform, gfx and gogpu, on gogpu's software adapter on Windows and Linux:

| Runner | `plugins/gogpu` | The whole `test.yml` job |
|---|---|---|
| `windows-latest` | 8.5 s | 3 min 15 s (`go vet` 1 min 28 s, `go test` 1 min 21 s) |
| `ubuntu-latest`, `-race` under `xvfb-run` | 28.2 s | 7 min 5 s; `plugins/canvas` alone is 5 min 31 s |
| `macos-latest`, Metal through gogpu (probe only) | 6.1 s, 95 passed with subtests, none skipped | not in `test.yml` today |

Under wgpu-native, a test's adapter costs 2 to 4 ms on lavapipe, 16 to 95 ms on WARP and under 2 ms on the paravirtual Metal device. How long a whole kernel test takes on the new backend cannot be measured until the backend exists.

Limits and cost:

- **Minutes.** Standard GitHub-hosted runners are free for public repositories, cog among them. For a private repository, the listed rates are $0.006 a minute for 2-core Linux, $0.010 for Windows and $0.062 for macOS, and the Free plan includes $12 a month.
- **Concurrency.** On the Free plan, at most 20 jobs run at once, at most 5 of them on macOS. Pro and Team also allow 5 macOS jobs. GitHub notes that macOS jobs "may take longer to start" in periods of high demand.
- **Machines.** Public repositories get 4 cores and 16 GB on Linux and Windows. `macos-latest` has 3 M1 cores and 7 GB, so tests that size work by core count run fewer at once there.
- **Job time.** At most 6 hours a job; cog's jobs set 30 and 45 minutes.
- **No GPU on standard runners.** GitHub's GPU runners are larger runners with a Tesla T4, on Ubuntu and Windows only. They are paid, and need a card on file and a spending limit above zero. They were not tried.
- **Labels move.** `ubuntu-latest` moved to Ubuntu 26.04 in November 2026, and `macos-latest` is macOS 26. A step that installs packages depends on the image's release.

## Gaps

- **Vulkan on `windows-latest`** was not tried. It needs Mesa's lavapipe for Windows, as wgpu's CI installs it.
- **Hardware adapters** exist on no standard runner. Hardware DX12, Vulkan and Metal paths run only on developers' machines or on paid GPU runners.
- **The layer probe was minimal:** global dispatch, one device. It ran under Xvfb, not under weston, and only against upstream wgpu-native, so recovery after its loss was not seen.
- **`RemoveDevice` on a hardware adapter needs its LUID.** wgpu-native's `WGPUAdapterInfo` gives vendor and device IDs but no LUID. The local hardware run took the first adapter, which happened to be wgpu-native's.
- **macOS:** no way to make a loss. The Occluded acquires interleaved with presented frames on the runner were not explained.
- **Ubuntu's SDL3 is 3.4.2,** behind the 3.4.22 the other runners used. SDL publishes no Linux binaries, so CI either takes Ubuntu's package or builds SDL from source; building was not timed.
- **arm64 Linux and Windows runners** were not probed.
- **Present pacing differs by display.** Fifo paced presents under weston and not under Xvfb, so a test that counts frames sees different numbers on the two.
