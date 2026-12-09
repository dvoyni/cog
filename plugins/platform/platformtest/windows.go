package platformtest

import (
	"errors"
	"fmt"
	"reflect"
	"runtime"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// windowTests are the suite's tests of platform's window, URL and operating
// system seams.
var windowTests = []suiteTest{
	{"WindowsOpenAndCloseThroughTheWindowManager", testWindowsOpenAndCloseThroughTheWindowManager},
	{"AnOpenedWindowsNativeHandleIsItsWindowSystems", testAnOpenedWindowsNativeHandleIsItsWindowSystems},
	{"TheUsersCloseClosesItsWindowAloneAndTheLastTerminates", testTheUsersCloseClosesItsWindowAloneAndTheLastTerminates},
	{"WhatAWindowHadYetToReportGoesWithItsClose", testWhatAWindowHadYetToReportGoesWithItsClose},
	{"ConfigMainWindowOpensAtStart", testConfigMainWindowOpensAtStart},
	{"AKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain", testAKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain},
	{"EveryCursorShapeIsShownAsAsked", testEveryCursorShapeIsShownAsAsked},
	{"EachWindowsCursorIsShownAsThePointerEntersIt", testEachWindowsCursorIsShownAsThePointerEntersIt},
	{"ACursorModeReadsNormalInAWindowWithoutTheFocus", testACursorModeReadsNormalInAWindowWithoutTheFocus},
	{"ACursorModeInForceFollowsTheFocus", testACursorModeInForceFollowsTheFocus},
	{"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged", testTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged},
	{"TheURLSocketIsBoundOnDesktop", testTheURLSocketIsBoundOnDesktop},
	{"TheOperatingSystemIsTheOneTheTestRunsOn", testTheOperatingSystemIsTheOneTheTestRunsOn},
	{"TheOnScreenKeyboardOpensNoneOnADesktop", testTheOnScreenKeyboardOpensNoneOnADesktop},
	{"ATitleSetIsTheOneTheSystemShows", testATitleSetIsTheOneTheSystemShows},
	{"AWindowIsShownAndHiddenAsAsked", testAWindowIsShownAndHiddenAsAsked},
	{"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone", testAResizeIsReportedInWindowSpaceForTheWindowResizedAlone},
	{"FocusMovesBetweenTwoWindows", testFocusMovesBetweenTwoWindows},
	{"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus", testEachWindowShownAsItOpensIsRaisedAndTakesTheFocus},
	{"AWindowsMonitorIsKnownAsItOpens", testAWindowsMonitorIsKnownAsItOpens},
	{"SeveralWindowsAreOpenAtOnce", testSeveralWindowsAreOpenAtOnce},
	{"AMinimizedWindowIsZeroSizedUntilRestored", testAMinimizedWindowIsZeroSizedUntilRestored},
	{"ADesktopWindowsSafeAreaIsTheWholeWindow", testADesktopWindowsSafeAreaIsTheWholeWindow},
	{"TheDeviceIsKeptAwakeUnlessTheGameAllowsItsSleep", testTheDeviceIsKeptAwakeUnlessTheGameAllowsItsSleep},
}

// framebufferOf answers size in window space times scale, as platform holds
// a framebuffer to be.
func framebufferOf(size platform.Size, scale float32) platform.Size {
	return platform.Size{Width: int(float32(size.Width)*scale + 0.5), Height: int(float32(size.Height)*scale + 0.5)}
}

// answer answers what read, a read of the driver's, answers, run as call
// runs it.
func answer[T any](h *harness, read func() (T, error)) T {
	h.t.Helper()
	var answered T
	h.call(func() (err error) {
		answered, err = read()
		return err
	})
	return answered
}

// shownCursor answers the cursor the system shows over the plugin's windows:
// its shape, and whether it is visible.
func (h *harness) shownCursor() (platform.CursorShape, bool) {
	h.t.Helper()
	var shape platform.CursorShape
	var visible bool
	h.call(func() (err error) {
		shape, visible, err = h.driver.ShownCursor()
		return err
	})
	return shape, visible
}

func testWindowsOpenAndCloseThroughTheWindowManager(t *testing.T, driver Driver) {
	for _, hidden := range []bool{true, false} {
		t.Run(fmt.Sprintf("hidden %v", hidden), func(t *testing.T) {
			entry := testWindow
			entry.Hidden = hidden
			h := newHarness(t, driver)
			h.spawn(nil)

			window := h.openWindow(entry)
			h.pump(func(manager *platform.WindowManager) {
				if !manager.IsOpen(window) || manager.Size(window) != entry.Size {
					t.Errorf("the opened window is open %v at %v, want open at %v", manager.IsOpen(window), manager.Size(window), entry.Size)
				}
				framebuffer, scale := manager.FramebufferSize(window), manager.Scale(window)
				if scale <= 0 || framebuffer != framebufferOf(entry.Size, scale) {
					t.Errorf("the opened window's framebuffer is %v at scale %v, want its size times its scale", framebuffer, scale)
				}
				manager.Close(window)
			})

			if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
				t.Errorf("closing published %v, want the window closed", published)
			}
		})
	}
}

// testAnOpenedWindowsNativeHandleIsItsWindowSystems checks the native handle
// as platform's NativeHandle has it: of the window system the plugin started
// on, naming a window, and a display everywhere but macOS and Android, which
// have none.
func testAnOpenedWindowsNativeHandleIsItsWindowSystems(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	want := answer(h, driver.WindowSystem)

	var native platform.NativeHandle
	h.pump(func(manager *platform.WindowManager) { native = manager.Native(window) })

	if native.System != want || native.Window == 0 {
		t.Fatalf("the opened window's native handle is %+v, want one of window system %v naming a window", native, want)
	}
	if hasDisplay := want != platform.WindowSystemMacOS && want != platform.WindowSystemAndroid; (native.Display != 0) != hasDisplay {
		t.Errorf("the opened window's native handle is %+v, want it to name a display %v", native, hasDisplay)
	}
}

// testTheUsersCloseClosesItsWindowAloneAndTheLastTerminates makes the
// user's close of one of two windows, which no handler cancels: that window
// closes and the other stays, and the close of the one left terminates the
// application.
func testTheUsersCloseClosesItsWindowAloneAndTheLastTerminates(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	closed := h.openWindow(testWindow)
	kept := h.openWindow(testWindow)

	h.call(func() error { return driver.RequestClose(closed) })
	h.pump(nil)
	h.pump(nil)

	want := []any{platform.CloseRequestedEvent{Window: closed}, platform.WindowClosedEvent{Window: closed}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the user's close published %v, want %v", published, want)
	}
	h.pump(func(manager *platform.WindowManager) {
		if !manager.IsOpen(kept) {
			t.Error("the other window closed at the user's close of one")
		}
	})

	h.call(func() error { return driver.RequestClose(kept) })
	h.pump(nil)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.CloseRequestedEvent{Window: kept}}) {
		t.Errorf("the user's close of the window left published %v, want the close requested", published)
	}
	h.quitted = true
	terminated := false
	RunOnMainThread(func() { terminated = h.tickUntil(h.supervisor.Done()) })
	if !terminated {
		t.Error("the application runs on 5s after the close of its last window, want it terminated")
	}
}

// testWhatAWindowHadYetToReportGoesWithItsClose closes a window whose key,
// focus and close request the system still holds for the plugin: the close
// is all that is published, platform's and input's.
func testWhatAWindowHadYetToReportGoesWithItsClose(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.takeChanged()

	h.key(window, input.KeyW, 0, true, false)
	h.focus(window, true)
	h.call(func() error { return driver.RequestClose(window) })
	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })

	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing published %v, want the window closed alone", published)
	}
	if changed, inputs := h.takeChanged(), h.takeInput(); len(changed) != 0 || len(inputs) != 0 {
		t.Errorf("closing published %v and %v, want nothing of what the window had yet to report", changed, inputs)
	}
}

func testConfigMainWindowOpensAtStart(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	mainWindow := testWindow
	h.spawn(&mainWindow)

	h.pump(nil)

	published := h.takePublished()
	if len(published) != 1 {
		t.Fatalf("the first pump published %v, want the main window opened", published)
	}
	if _, ok := published[0].(platform.WindowOpenedEvent); !ok {
		t.Errorf("the first pump published %v, want the main window opened", published)
	}
}

func testAKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	h.openWindow(testWindow)

	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	again := newHarness(t, driver)
	again.spawn(nil)
	again.openWindow(testWindow)
}

// testEveryCursorShapeIsShownAsAsked checks, over a window the pointer is
// in, that the system shows each shape as it is asked, macOS's diagonal
// resizes and wait among them, hidden or visible as asked.
func testEveryCursorShapeIsShownAsAsked(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.cross(window, true)
	h.pump(nil)

	for shape := platform.CursorShapeDefault; shape <= platform.CursorShapeWait; shape++ {
		hidden := shape%2 == 1
		h.pump(func(manager *platform.WindowManager) {
			manager.SetCursorShape(window, shape)
			manager.SetCursorHidden(window, hidden)
		})
		if shown, visible := h.shownCursor(); shown != shape || visible == hidden {
			t.Errorf("the shape %d, hidden %v, shows the shape %d, visible %v", shape, hidden, shown, visible)
		}
	}
}

// testEachWindowsCursorIsShownAsThePointerEntersIt checks that the cursor
// shown is each window's own while the pointer is over it: the one asked for
// the window it enters, a change to it at once, and a change to another
// window's only once the pointer enters that one.
func testEachWindowsCursorIsShownAsThePointerEntersIt(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	first := h.openWindow(testWindow)
	second := h.openWindow(testWindow)
	h.pump(func(manager *platform.WindowManager) {
		manager.SetCursorShape(first, platform.CursorShapeText)
		manager.SetCursorHidden(first, true)
	})
	cross := func(window platform.Window, entered bool) {
		t.Helper()
		h.cross(window, entered)
		h.pump(nil)
	}
	checkShown := func(after string, shape platform.CursorShape, visible bool) {
		t.Helper()
		if shown, shownVisible := h.shownCursor(); shown != shape || shownVisible != visible {
			t.Errorf("%s the system shows the shape %d, visible %v, want the shape %d, visible %v", after, shown, shownVisible, shape, visible)
		}
	}

	cross(first, true)
	checkShown("with the pointer in the first window", platform.CursorShapeText, false)
	cross(second, true)
	checkShown("with the pointer in the second window, whose cursor none asked,", platform.CursorShapeDefault, true)
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorShape(second, platform.CursorShapeCrosshair) })
	checkShown("after the second window's crosshair was asked with the pointer in it", platform.CursorShapeCrosshair, true)
	h.pump(func(manager *platform.WindowManager) {
		manager.SetCursorShape(first, platform.CursorShapeDefault)
		manager.SetCursorHidden(first, false)
	})
	checkShown("after the first window's cursor was asked with the pointer in the second", platform.CursorShapeCrosshair, true)
	cross(second, false)
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorHidden(second, true) })
	if _, visible := h.shownCursor(); !visible {
		t.Error("the second window's cursor, hidden after the pointer left it, hid the cursor")
	}
	cross(first, true)
	checkShown("with the pointer back in the first window", platform.CursorShapeDefault, true)
}

// testACursorModeReadsNormalInAWindowWithoutTheFocus checks that confining
// or locking the cursor to a hidden window, which has no focus, leaves
// Normal in force.
func testACursorModeReadsNormalInAWindowWithoutTheFocus(t *testing.T, driver Driver) {
	for _, mode := range []platform.CursorMode{platform.CursorModeConfined, platform.CursorModeLocked} {
		t.Run(fmt.Sprintf("mode %d", mode), func(t *testing.T) {
			h := newHarness(t, driver)
			h.spawn(nil)
			window := h.openWindow(testWindow)
			h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(window, mode) })

			h.pump(func(manager *platform.WindowManager) {
				if effective := manager.EffectiveCursorMode(window); effective != platform.CursorModeNormal {
					t.Errorf("the hidden window's cursor mode in force is %d, want Normal", effective)
				}
			})
		})
	}
}

// testACursorModeInForceFollowsTheFocus checks that a confined or locked
// window reads its mode while it has the focus, Normal while another window
// has it, and its mode again once the focus is back. Each window shown is
// also given the focus through the driver, as the system gives it, for a
// driver that feeds the focus, as macOS's does, since macOS gives the key to
// no window of an application it does not activate. It skips where the
// system gives the focus to none of them, where it refuses the mode, as a
// Wayland compositor without pointer constraints does, and where it gives
// the window shown again no focus.
func testACursorModeInForceFollowsTheFocus(t *testing.T, driver Driver) {
	for _, mode := range []platform.CursorMode{platform.CursorModeConfined, platform.CursorModeLocked} {
		t.Run(fmt.Sprintf("mode %d", mode), func(t *testing.T) {
			h := newHarness(t, driver)
			h.spawn(nil)
			held := h.openWindow(shownWindow)
			h.focus(held, true)
			h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(held, mode) })
			inForce := func(want platform.CursorMode) bool {
				return h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.EffectiveCursorMode(held) == want })
			}
			if !inForce(mode) {
				t.Skip("the shown window never took the focus, or the system refused the mode")
			}

			other := h.openWindow(shownWindow)
			h.focus(held, false)
			h.focus(other, true)
			if !inForce(platform.CursorModeNormal) {
				t.Skip("the second window shown never took the focus")
			}
			// Showing a window gives it the focus where the system lets it:
			// Windows refuses while another process's window holds the
			// foreground.
			h.pump(func(manager *platform.WindowManager) {
				manager.Close(other)
				manager.SetHidden(held, true)
			})
			h.pump(func(manager *platform.WindowManager) { manager.SetHidden(held, false) })
			h.focus(held, true)
			if !inForce(mode) {
				t.Skip("the window shown again never took the focus back")
			}
		})
	}
}

// testTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged checks that a move
// is applied where the system moves the cursor, and where it refuses, as a
// Wayland compositor without pointer warping does, that platform logs the
// refusal the plugin tells, wrapped in its own error.
func testTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(shownWindow)
	position := platform.Point{X: 10, Y: 20}

	h.pump(func(manager *platform.WindowManager) { manager.SetCursorPosition(window, position) })

	logged := h.takeLogged()
	var applied platform.Point
	var moves uint64
	h.pump(func(manager *platform.WindowManager) { applied, moves = manager.AppliedCursorPosition(window) })
	if len(logged) == 0 && (applied != position || moves != 1) {
		t.Errorf("the cursor was moved %d times, last to %v, want once to %v", moves, applied, position)
	}
	if len(logged) > 0 && moves != 0 {
		t.Errorf("the cursor was moved to %v although moving it logged %v", applied, logged)
	}
	for _, err := range logged {
		if refusal := errors.Unwrap(err); refusal == nil || !strings.HasPrefix(refusal.Error(), string(h.pluginName)+": ") {
			t.Errorf("moving the cursor logged %v, want the refusal %s tells", err, h.pluginName)
		}
	}
}

// testTheURLSocketIsBoundOnDesktop checks that the plugin binds platform's
// URL socket, over the system's own command, which no test runs, since it
// would open a browser.
func testTheURLSocketIsBoundOnDesktop(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)

	sockets := h.kernel.Describe().Sockets
	index := slices.IndexFunc(sockets, func(socket kernel.SocketDescription) bool {
		return socket.Type == reflect.TypeFor[platform.URLSocket]()
	})
	if index < 0 {
		t.Fatal("no plugin declares platform.URLSocket")
	}
	if binders := sockets[index].Binders; !slices.Equal(binders, []kernel.PluginName{h.pluginName}) {
		t.Errorf("platform.URLSocket is bound by %v, want %s", binders, h.pluginName)
	}
}

// operatingSystemNames are the names platform's OperatingSystem answers for
// the systems the suite runs on, by runtime.GOOS, the build's.
var operatingSystemNames = map[string]string{
	"windows": platform.OperatingSystemWindows,
	"darwin":  platform.OperatingSystemMacOS,
	"linux":   platform.OperatingSystemLinux,
	"android": platform.OperatingSystemAndroid,
	"ios":     platform.OperatingSystemIOS,
	"js":      platform.OperatingSystemWeb,
}

// testTheOperatingSystemIsTheOneTheTestRunsOn checks that the plugin binds
// platform's OperatingSystemSocket with the system the test is built for, by
// the player's name for it, with its version, and the device's model and
// maker on a phone alone.
func testTheOperatingSystemIsTheOneTheTestRunsOn(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	answered := h.readOperatingSystem()

	if want := operatingSystemNames[runtime.GOOS]; answered.name != want {
		t.Errorf("Name answered %q, want %q on %s", answered.name, want, runtime.GOOS)
	}
	if answered.version == "" {
		t.Error("Version answered none")
	}
	onDevice := runtime.GOOS == "android" || runtime.GOOS == "ios"
	bothTold := answered.deviceModel != "" && answered.deviceManufacturer != ""
	neitherTold := answered.deviceModel == "" && answered.deviceManufacturer == ""
	if onDevice && !bothTold || !onDevice && !neitherTold {
		t.Errorf("DeviceModel and DeviceManufacturer answered %q and %q, want both told on a phone and neither on a desktop", answered.deviceModel, answered.deviceManufacturer)
	}
}

// testTheOnScreenKeyboardOpensNoneOnADesktop checks platform's on-screen
// keyboard in a kernel with the plugin, which binds none on a desktop: Show
// opens none and nothing is covered.
func testTheOnScreenKeyboardOpensNoneOnADesktop(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	opened := true
	covered := platform.Rect{X: -1}

	h.useOnScreenKeyboard(func(keyboard platform.WriteOnScreenKeyboard) {
		opened = keyboard.Show(window, platform.Rect{X: 10, Y: 200, Width: 120, Height: 24})
		covered = keyboard.CoveredArea(window)
		keyboard.Hide(window)
	})

	if opened {
		t.Error("Show answered true, want no keyboard opened on a desktop")
	}
	if covered != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v, want it empty", covered)
	}
}

func testATitleSetIsTheOneTheSystemShows(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	const title = "platformtest, retitled: ✓"

	h.pump(func(manager *platform.WindowManager) { manager.SetTitle(window, title) })

	if shown := answer(h, func() (string, error) { return driver.Title(window) }); shown != title {
		t.Errorf("the system shows the window titled %q, want %q", shown, title)
	}
}

func testAWindowIsShownAndHiddenAsAsked(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	checkShown := func(want bool) {
		t.Helper()
		if shown := answer(h, func() (bool, error) { return driver.Shown(window) }); shown != want {
			t.Errorf("the window is shown %v, want %v", shown, want)
		}
	}
	checkShown(false)

	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	checkShown(true)
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(window, true) })
	checkShown(false)
}

// testAResizeIsReportedInWindowSpaceForTheWindowResizedAlone checks that the
// size asked, in window space, comes back as the size the system reports,
// with the framebuffer at that size times the scale, each resize reported
// once, and the other window left as it was.
func testAResizeIsReportedInWindowSpaceForTheWindowResizedAlone(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	resized := h.openWindow(testWindow)
	other := h.openWindow(testWindow)
	h.takeChanged()
	var otherFramebuffer platform.Size
	want := platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) {
		otherFramebuffer = manager.FramebufferSize(other)
		manager.SetSize(resized, want)
	})

	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.Size(resized) == want }) {
		t.Fatalf("no pump in 5s reported %v resized to %v", resized, want)
	}

	var last platform.ResizeEvent
	h.pump(func(manager *platform.WindowManager) {
		last = platform.ResizeEvent{Window: resized, Size: want, FramebufferSize: manager.FramebufferSize(resized), Scale: manager.Scale(resized)}
		if last.Scale <= 0 || last.FramebufferSize != framebufferOf(want, last.Scale) {
			t.Errorf("the resized window's framebuffer is %v at scale %v, want its size times its scale", last.FramebufferSize, last.Scale)
		}
		if manager.Size(other) != testWindow.Size || manager.FramebufferSize(other) != otherFramebuffer {
			t.Errorf("the other window is %v with a framebuffer of %v, want %v and %v as before", manager.Size(other), manager.FramebufferSize(other), testWindow.Size, otherFramebuffer)
		}
	})
	resizes := resizesIn(h.takeChanged())
	if len(resizes) == 0 || resizes[len(resizes)-1] != last {
		t.Fatalf("the resizes published are %v, want them to end with %v", resizes, last)
	}
	for index, resize := range resizes {
		if resize.Window != resized || index > 0 && resize == resizes[index-1] {
			t.Errorf("the resizes published are %v, want the resized window's alone, each once", resizes)
			break
		}
	}
}

// resizesIn answers the resizes among changed, events takeChanged answered,
// in order.
func resizesIn(changed []any) []platform.ResizeEvent {
	var resizes []platform.ResizeEvent
	for _, event := range changed {
		if resize, ok := event.(platform.ResizeEvent); ok {
			resizes = append(resizes, resize)
		}
	}
	return resizes
}

func testFocusMovesBetweenTwoWindows(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	first := h.openWindow(testWindow)
	second := h.openWindow(testWindow)
	h.takeChanged()
	checkFocusedAlone := func(focused, unfocused platform.Window, want []any) {
		t.Helper()
		h.pump(nil)
		h.pump(func(manager *platform.WindowManager) {
			if !manager.IsFocused(focused) || manager.IsFocused(unfocused) {
				t.Errorf("%v is focused %v and %v %v, want %v alone", focused, manager.IsFocused(focused), unfocused, manager.IsFocused(unfocused), focused)
			}
		})
		if changed := h.takeChanged(); !slices.Equal(changed, want) {
			t.Errorf("the focus changes published %v, want %v", changed, want)
		}
	}

	h.focus(first, true)
	checkFocusedAlone(first, second, []any{platform.FocusEvent{Window: first, Focused: true}})
	h.focus(first, false)
	h.focus(second, true)
	checkFocusedAlone(second, first, []any{platform.FocusEvent{Window: first}, platform.FocusEvent{Window: second, Focused: true}})
}

// testEachWindowShownAsItOpensIsRaisedAndTakesTheFocus checks the system's
// own focus: each window shown is raised over the one before, which gives it
// the focus where the system lets it. It skips where the system gives the
// first none: macOS may keep a bare binary started from a terminal behind
// others, Wayland shows no window that has drawn nothing, and X11 with no
// window manager may leave the focus with the pointer.
func testEachWindowShownAsItOpensIsRaisedAndTakesTheFocus(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	first := h.openWindow(shownWindow)
	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.IsFocused(first) }) {
		t.Skip("the system gave the first window shown no focus in 5s")
	}

	second := h.openWindow(shownWindow)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.IsFocused(second) && !manager.IsFocused(first)
	}) {
		t.Error("the second window shown did not take the focus from the first in 5s")
	}
}

// testAWindowsMonitorIsKnownAsItOpens checks the monitor a window is on,
// read as it opens and published then: it holds the window's framebuffer,
// and its scale is the window's, since the window takes the scale of the
// monitor it is on.
func testAWindowsMonitorIsKnownAsItOpens(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)

	changed := h.takeChanged()
	var event platform.MonitorMetricsEvent
	ok := false
	if len(changed) == 1 {
		event, ok = changed[0].(platform.MonitorMetricsEvent)
	}
	if !ok || event.Window != window {
		t.Fatalf("opening published %v, want the window's monitor", changed)
	}
	metrics := event.Metrics
	h.pump(func(manager *platform.WindowManager) {
		if got, known := manager.MonitorMetrics(window); !known || got != metrics {
			t.Errorf("the window's monitor is %v, known %v, want %v as published", got, known, metrics)
		}
		framebuffer := manager.FramebufferSize(window)
		if metrics.Size.Width < framebuffer.Width || metrics.Size.Height < framebuffer.Height {
			t.Errorf("the monitor is %v, smaller than the window's framebuffer, %v", metrics.Size, framebuffer)
		}
		if scale := manager.Scale(window); metrics.Scale != scale {
			t.Errorf("the monitor's scale is %v, want the window's, %v", metrics.Scale, scale)
		}
	})
}

// testSeveralWindowsAreOpenAtOnce checks that windows open beside each
// other, each with its own native window, Wayland's included.
func testSeveralWindowsAreOpenAtOnce(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	var windows [3]platform.Window
	h.pump(func(manager *platform.WindowManager) {
		for index := range windows {
			windows[index] = manager.Open(testWindow)
		}
	})

	h.pump(func(manager *platform.WindowManager) {
		natives := map[uintptr]bool{}
		for _, window := range windows {
			native := manager.Native(window)
			if !manager.IsOpen(window) || native.Window == 0 || natives[native.Window] {
				t.Errorf("%v is open %v with native handle %+v, want it open with a native window of its own", window, manager.IsOpen(window), native)
			}
			natives[native.Window] = true
			manager.Close(window)
		}
	})

	want := []any{platform.WindowOpenedEvent{Window: windows[0]}, platform.WindowOpenedEvent{Window: windows[1]}, platform.WindowOpenedEvent{Window: windows[2]},
		platform.WindowClosedEvent{Window: windows[0]}, platform.WindowClosedEvent{Window: windows[1]}, platform.WindowClosedEvent{Window: windows[2]}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the windows published %v, want %v", published, want)
	}
}

// testAMinimizedWindowIsZeroSizedUntilRestored checks that a window the
// system minimizes is reported 0x0, its size and its framebuffer's, at its
// scale, so that nothing is drawn into it, and at its sizes again once
// restored. It pumps until they are, since a system may animate a minimize
// and a restore, as macOS does, and reads the resizes alone, since the focus
// may move too: macOS gives a window restored for real the focus.
// wgpunative's test of the same name minimizes a window drawn every beat for
// real, on Windows.
func testAMinimizedWindowIsZeroSizedUntilRestored(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	var restored platform.ResizeEvent
	h.pump(func(manager *platform.WindowManager) {
		restored = platform.ResizeEvent{Window: window, Size: manager.Size(window), FramebufferSize: manager.FramebufferSize(window), Scale: manager.Scale(window)}
	})
	h.takeChanged()

	h.call(func() error { return driver.Minimize(window, true) })

	var size, framebuffer platform.Size
	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		size, framebuffer = manager.Size(window), manager.FramebufferSize(window)
		return size == (platform.Size{}) && framebuffer == (platform.Size{})
	}) {
		t.Errorf("the minimized window is %v with a framebuffer of %v 5s after the minimize, want both 0x0", size, framebuffer)
	}
	if resizes, want := resizesIn(h.takeChanged()), []platform.ResizeEvent{{Window: window, Scale: restored.Scale}}; !slices.Equal(resizes, want) {
		t.Errorf("the minimize published the resizes %v, want %v", resizes, want)
	}

	h.call(func() error { return driver.Minimize(window, false) })

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		size, framebuffer = manager.Size(window), manager.FramebufferSize(window)
		return size == restored.Size && framebuffer == restored.FramebufferSize
	}) {
		t.Errorf("the restored window is %v with a framebuffer of %v 5s after the restore, want %v and %v as before", size, framebuffer, restored.Size, restored.FramebufferSize)
	}
	if resizes, want := resizesIn(h.takeChanged()), []platform.ResizeEvent{restored}; !slices.Equal(resizes, want) {
		t.Errorf("the restore published the resizes %v, want %v", resizes, want)
	}
}

// testADesktopWindowsSafeAreaIsTheWholeWindow checks that a desktop window,
// which nothing covers, has the whole window as its safe area, which
// platform answers with no SafeAreaEvent.
func testADesktopWindowsSafeAreaIsTheWholeWindow(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)

	h.pump(func(manager *platform.WindowManager) {
		if area := manager.SafeArea(window); area != (platform.Rect{Width: 320, Height: 240}) {
			t.Errorf("SafeArea = %v, want the whole 320x240 window", area)
		}
	})
	if slices.ContainsFunc(h.takeChanged(), func(event any) bool { _, ok := event.(platform.SafeAreaEvent); return ok }) {
		t.Error("a desktop window published a SafeAreaEvent, want none")
	}
}

// testTheDeviceIsKeptAwakeUnlessTheGameAllowsItsSleep checks the device kept
// awake from the first pump, with a window shown, until the kernel quits; and
// never in a kernel whose platform has Config.AllowDeviceSleep.
func testTheDeviceIsKeptAwakeUnlessTheGameAllowsItsSleep(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	h.openWindow(testWindow)
	if !answer(h, driver.DeviceKeptAwake) {
		t.Error("the device is not kept awake with a window shown")
	}
	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	if answer(h, driver.DeviceKeptAwake) {
		t.Error("the device is still kept awake once the kernel quit")
	}

	allowing := newHarness(t, driver)
	allowing.spawnConfigured(nil, platform.Config{AllowDeviceSleep: true})
	allowing.openWindow(testWindow)
	if answer(allowing, driver.DeviceKeptAwake) {
		t.Error("the device is kept awake though the game allows its sleep")
	}
}
