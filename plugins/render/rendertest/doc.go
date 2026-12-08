// Package rendertest runs render in a real kernel on gfx's recording adapter,
// the gfx/recording plugin, for render's own tests and those of the plugins
// that draw with it.
//
// A test makes a Harness, spawns it with render's config and its own plugins,
// which are listed after render, and steps one beat at a time:
//
//	h := rendertest.NewHarness(t)
//	h.Spawn(nil, myplugin.NewPlugin())
//	h.Step()
//	frames := h.Frames()
//
// Frames reads back each frame gfx drew in render's terms, as a
// render.Inspection, the one render.Frame's RequestInspection asks of
// render, so a test compares the two; and Reports answers the reports render
// logged.
//
// Spawn lists platform/headless, whose windows and on-screen keyboard the
// harness answers with Windows and OnScreenKeyboard, for a test to resize a
// window, give it a safe area, or set the area the keyboard covers.
//
// A test of a plugin that works on a beat of its own, such as an update beat,
// declares that track beside the render track with AddTrack before Spawn. A
// fixed-step track of FrameInterval beats once in each Step, before the frame
// is drawn:
//
//	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
//
// The harness fails the test on any error the kernel logs, a render.Report
// among them, unless it is a report of a kind the test named with
// ExpectReport, or an error a match given ExpectError answers true of, such
// as a report of the test's own plugin.
//
// A test counting what a frame allocates, such as a plugin's allocation
// gate, calls RecordNothing before Spawn: gfx's recording adapter then keeps
// no call, which would allocate, and Frames answers nothing.
//
// A test of what a plugin does on render.RecoveredEvent calls LoseDevice
// with a window open: it loses gfx's device at the next beat's acquire,
// steps the beats losing and recovering it, and returns once every handler
// of render.RecoveredEvent has run, so the next Step draws the frame after
// the recovery. gfx's recording groups the frame lost, which presented
// nothing, with that one.
//
// A pixel test calls UseSoftwareAdapter before Spawn: render then draws on
// wgpu-native's software adapter, through host and wgpunative in
// place of the recording adapter and the headless windows, real rendering on
// the CPU with no GPU, or on macOS, which has no software adapter, on
// Metal's. The test draws into textures and reads them back through render's
// readback, with exact expected texels; it is skipped under -short. The
// harness wraps wgpunative's instance, as it wraps the recording one,
// binding gfx's socket after it with kernel's BindSocket.
//
// host makes every window call on the kernel's main thread, which
// on macOS must be the process's. A test package with pixel tests runs its
// tests through RunMain, which keeps the process's main thread for the
// harness:
//
//	func TestMain(m *testing.M) { rendertest.RunMain(m) }
//
// Without it, the harness locks the test's goroutine to an OS thread in its
// place, which serves on Windows and Linux, and skips a pixel test on macOS.
//
// A test of pass timings calls EnableTimestamps before Spawn: the fake GPU
// then has timestamp queries, and a pass's timings are a nanosecond for each
// command it recorded, its beginning among them.
//
// # Shaders
//
// A test's shaders are real WGSL. The harness preprocesses each with
// libs/wgsl/preprocessor, the backends' preprocessor, as a device does, so
// its #include, #define and #if directives work and the files it includes
// are read through the filesystem render hands it. gfx's recording adapter
// then reflects the text through libs/wgsl/reflection, as wgpunative does,
// and answers the shader's bindings, its entry points and its vertex entry
// points' inputs from what naga reflects. A shader that does not compile
// fails the test, render reporting naga's error with the shader's path. An
// answer a test of rendertest's own queues on the recording adapter wins
// over the reflection's.
package rendertest
