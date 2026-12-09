package platform

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/kernel"
)

// eventProcessor is the private resource of ProcessEvents' own state, write
// locked by its runs alone, which so never overlap.
type eventProcessor struct {
	windows kernel.ExclusiveSocket[WindowsSocket]
	// deviceSleep is told deviceSleepAllowed, Config.AllowDeviceSleep, at
	// the first run, which sets deviceSleepSet.
	deviceSleep        kernel.ExclusiveSocket[DeviceSleepSocket]
	deviceSleepAllowed bool
	deviceSleepSet     bool
	// applied is every window as last applied through the WindowsSocket, in
	// the order they were opened.
	applied []appliedWindow
	// changes is the batch of one run as the WindowsSocket reports it, and
	// events what the run publishes, folded from it; their capacity is kept
	// between runs.
	changes []WindowChange
	events  []WindowChange
	// handleReleases are the empty native handles whose NativeHandleEvent's
	// jobs ReleaseNativeHandle waits for, in the order they were published.
	handleReleases []handleRelease
}

// appliedWindow is one window as last applied through the WindowsSocket.
type appliedWindow struct {
	window Window
	entry  WindowEntry
	cursor CursorRequest
}

// processEvents is ProcessEvents, the pump task: at its first run it tells
// the DeviceSleepSocket bound whether the device may sleep, as
// Config.AllowDeviceSleep says. Then it lets go, through the bound
// WindowsSocket, of every empty native handle whose event's jobs have
// finished, applies the request through it, lets it pump, folds the window
// changes it reports into the window state, then publishes them in order,
// keeping each empty handle's event's jobs to wait for and closing on each
// close request no handler cancelled. After them it asks the WindowsSocket
// for the monitor of every window open, in the order the windows opened, and
// keeps and publishes each one first known or changed. Without a
// WindowsSocket it does nothing more.
func processEvents(k *kernel.Kernel, _ kernel.NoArg, processorHandle kernel.Write[*eventProcessor], managerHandle kernel.Write[*WindowManager]) kernel.NoResult {
	processor := processorHandle.Get()
	manager := managerHandle.Get()
	if !processor.deviceSleepSet {
		processor.deviceSleepSet = true
		if deviceSleep := processor.deviceSleep.Get(); deviceSleep != nil {
			deviceSleep.SetDeviceSleepAllowed(processor.deviceSleepAllowed)
		}
	}
	windows := processor.windows.Get()
	if windows == nil {
		return kernel.NoResult{}
	}
	processor.changes = processor.changes[:0]
	processor.events = processor.events[:0]
	processor.releaseNativeHandles(windows, manager)
	processor.apply(k, windows, manager)
	processor.changes = windows.Pump(processor.changes)
	for index := range manager.states {
		manager.states[index].cursorMode = windows.EffectiveCursorMode(manager.states[index].window)
	}
	for _, change := range processor.changes {
		switch change.Kind {
		case WindowChangeApplicationSuspended, WindowChangeApplicationResumed, WindowChangeLowMemory:
			continue
		}
		if manager.findState(change.Window) < 0 {
			panic(fmt.Sprintf("platform: a window change names %v, which the window implementation was not asked to open or reported closed", change.Window))
		}
		if change.Kind == WindowChangeOrientation && change.Orientation != OrientationFlagLandscape && change.Orientation != OrientationFlagPortrait {
			panic(fmt.Sprintf("platform: an orientation change of %v holds the flags %b, not exactly one", change.Window, change.Orientation))
		}
	}
	for _, change := range processor.changes {
		processor.fold(k, windows, manager, change)
	}
	for _, event := range processor.events {
		switch event.Kind {
		case WindowChangeOpened:
			k.Publish(WindowOpenedEvent{Window: event.Window})
		case WindowChangeClosed:
			k.Publish(WindowClosedEvent{Window: event.Window})
		case WindowChangeCloseRequested:
			closeOnRequest(k, manager, event)
		case WindowChangeFocus:
			k.Publish(FocusEvent{Window: event.Window, Focused: event.Focused})
		case WindowChangeResize:
			k.Publish(ResizeEvent{Window: event.Window, Size: event.Size, FramebufferSize: event.FramebufferSize, Scale: event.Scale})
		case WindowChangeSafeArea:
			k.Publish(SafeAreaEvent{Window: event.Window, Area: event.SafeArea})
		case WindowChangeOrientation:
			k.Publish(OrientationEvent{Window: event.Window, Orientation: event.Orientation, Reversed: event.Reversed})
		case WindowChangeNativeHandle:
			_, out := k.Publish(NativeHandleEvent{Window: event.Window, Native: event.Native})
			if event.Native.IsEmpty() {
				waiting := slices.IndexFunc(processor.handleReleases, func(release handleRelease) bool { return release.window == event.Window })
				k.Notify(processor.handleReleases[waiting].finished, out)
			}
		case WindowChangeApplicationSuspended:
			k.Publish(ApplicationSuspendedEvent{})
		case WindowChangeApplicationResumed:
			k.Publish(ApplicationResumedEvent{})
		case WindowChangeLowMemory:
			k.Publish(LowMemoryEvent{})
		}
	}
	for index := range manager.states {
		state := &manager.states[index]
		if !state.open {
			continue
		}
		metrics, known := windows.MonitorMetrics(state.window)
		if !known || state.monitorKnown && state.monitor == metrics {
			continue
		}
		state.monitor = metrics
		state.monitorKnown = true
		k.Publish(MonitorMetricsEvent{Window: state.window, Metrics: metrics})
	}
	return kernel.NoResult{}
}

// closeOnRequest publishes request's CloseRequestedEvent and reads it back
// from the last handler: unless one set Cancel, it removes the window's entry,
// and terminates the application when that leaves none.
func closeOnRequest(k *kernel.Kernel, manager *WindowManager, request WindowChange) {
	answered, _ := k.Publish(CloseRequestedEvent{Window: request.Window, Forced: request.Forced})
	if answered.Cancel || manager.findEntry(request.Window) < 0 {
		return
	}
	manager.Close(request.Window)
	if len(manager.entries) == 0 {
		k.Terminate()
	}
}

// apply applies what changed in manager's request since the last run
// through windows: it closes every window whose entry is gone, then opens
// every new one and changes every edited one, in the order they were opened,
// and its cursor apart, then moves its cursor to the pending cursor position unless
// it is locked. It adds a closed event for each window it closed to the run's
// events.
func (processor *eventProcessor) apply(k *kernel.Kernel, windows WindowsSocket, manager *WindowManager) {
	kept := processor.applied[:0]
	for _, applied := range processor.applied {
		if manager.findEntry(applied.window) >= 0 {
			kept = append(kept, applied)
			continue
		}
		if err := windows.Close(applied.window); err != nil {
			k.Logger().LogErr(fmt.Errorf("platform: closing a window: %w", err))
		}
		manager.removeState(applied.window)
		processor.events = append(processor.events, WindowChange{Kind: WindowChangeClosed, Window: applied.window})
	}
	clear(processor.applied[len(kept):])
	processor.applied = kept
	for entryIndex := range manager.entries {
		requested := &manager.entries[entryIndex]
		index := processor.find(requested.window)
		if index < 0 {
			processor.applied = append(processor.applied, appliedWindow{window: requested.window, entry: requested.entry, cursor: requested.cursor})
			manager.addState(requested.window)
			if err := windows.Open(requested.window, requested.entry); err != nil {
				k.Logger().LogErr(fmt.Errorf("platform: opening a window: %w", err))
			}
			if requested.cursor != (CursorRequest{}) {
				processor.setCursor(k, windows, requested.window, requested.cursor)
			}
		} else {
			applied := &processor.applied[index]
			if applied.entry != requested.entry {
				if err := windows.Change(requested.window, applied.entry, requested.entry); err != nil {
					k.Logger().LogErr(fmt.Errorf("platform: changing a window: %w", err))
				}
				applied.entry = requested.entry
			}
			if applied.cursor != requested.cursor {
				processor.setCursor(k, windows, requested.window, requested.cursor)
				applied.cursor = requested.cursor
			}
		}
		if requested.cursorPositionPending {
			requested.cursorPositionPending = false
			if requested.cursor.Mode == CursorModeLocked {
				continue
			}
			if err := windows.SetCursorPosition(requested.window, requested.cursorPosition); err != nil {
				k.Logger().LogErr(fmt.Errorf("platform: setting the cursor position: %w", err))
				continue
			}
			manager.noteCursorMove(requested.window, requested.cursorPosition)
		}
	}
}

// fold applies one change from windows to manager, and adds it to the run's
// events. Focus gained re-applies the requested cursor mode when another is in
// force. A safe area the window has already adds none.
func (processor *eventProcessor) fold(k *kernel.Kernel, windows WindowsSocket, manager *WindowManager, change WindowChange) {
	switch change.Kind {
	case WindowChangeOpened:
		index := manager.findState(change.Window)
		if index < 0 {
			return
		}
		opened := &manager.states[index]
		opened.open = true
		opened.size = change.Size
		opened.framebufferSize = change.FramebufferSize
		opened.scale = change.Scale
		opened.native = change.Native
	case WindowChangeNativeHandle:
		index := manager.findState(change.Window)
		if index < 0 {
			return
		}
		changed := &manager.states[index]
		empty := change.Native.IsEmpty()
		// A release waits only while the handle is empty, so an empty change
		// with one waiting already fails the first test.
		waiting := slices.ContainsFunc(processor.handleReleases, func(release handleRelease) bool { return release.window == change.Window })
		if empty == changed.native.IsEmpty() || waiting {
			panic(fmt.Sprintf("platform: %v's native handle changes from %v to %v, not alternating empty and released", change.Window, changed.native, change.Native))
		}
		changed.native = change.Native
		if empty {
			processor.handleReleases = append(processor.handleReleases, handleRelease{window: change.Window, finished: kernel.NewSignal()})
		}
	case WindowChangeClosed:
		manager.removeState(change.Window)
		manager.Close(change.Window)
		if index := processor.find(change.Window); index >= 0 {
			processor.applied = slices.Delete(processor.applied, index, index+1)
		}
	case WindowChangeFocus:
		if index := manager.findState(change.Window); index >= 0 {
			manager.states[index].focused = change.Focused
			if change.Focused {
				processor.reapplyCursorMode(k, windows, &manager.states[index])
			}
		}
	case WindowChangeResize:
		index := manager.findState(change.Window)
		if index < 0 {
			return
		}
		resized := &manager.states[index]
		resized.size = change.Size
		resized.framebufferSize = change.FramebufferSize
		resized.scale = change.Scale
	case WindowChangeSafeArea:
		index := manager.findState(change.Window)
		if index < 0 {
			return
		}
		reported := &manager.states[index]
		unchanged := reported.currentSafeArea() == change.SafeArea
		reported.safeArea = change.SafeArea
		reported.safeAreaReported = true
		if unchanged {
			return
		}
	case WindowChangeOrientation:
		index := manager.findState(change.Window)
		if index < 0 {
			return
		}
		turned := &manager.states[index]
		turned.orientation = change.Orientation
		turned.reversed = change.Reversed
	}
	processor.events = append(processor.events, change)
}

// releaseNativeHandles calls windows' ReleaseNativeHandle for every empty
// handle whose event's jobs have finished, in the order they were published,
// and forgets them, as it forgets every one whose window the state no longer
// knows.
func (processor *eventProcessor) releaseNativeHandles(windows WindowsSocket, manager *WindowManager) {
	processor.handleReleases = slices.DeleteFunc(processor.handleReleases, func(release handleRelease) bool {
		if manager.findState(release.window) < 0 {
			return true
		}
		select {
		case <-release.finished.C():
			windows.ReleaseNativeHandle(release.window)
			return true
		default:
			return false
		}
	})
}

// find answers the index of window in applied, or -1 if it is not there.
func (processor *eventProcessor) find(window Window) int {
	return slices.IndexFunc(processor.applied, func(a appliedWindow) bool { return a.window == window })
}

// setCursor applies cursor to window's cursor through windows, logging what
// fails.
func (processor *eventProcessor) setCursor(k *kernel.Kernel, windows WindowsSocket, window Window, cursor CursorRequest) {
	if err := windows.SetCursor(window, cursor); err != nil {
		k.Logger().LogErr(fmt.Errorf("platform: setting a window's cursor: %w", err))
	}
}

// reapplyCursorMode applies through windows the cursor as last applied to the
// window of state again, when its effective mode is not the requested one, and
// takes the effective mode anew.
func (processor *eventProcessor) reapplyCursorMode(k *kernel.Kernel, windows WindowsSocket, state *windowStateEntry) {
	index := processor.find(state.window)
	if index < 0 {
		return
	}
	cursor := processor.applied[index].cursor
	if state.cursorMode == cursor.Mode {
		return
	}
	processor.setCursor(k, windows, state.window, cursor)
	state.cursorMode = windows.EffectiveCursorMode(state.window)
}

// handleRelease is one window's empty native handle, from the run that folds
// it, whose NativeHandleEvent's jobs signal finished once that run publishes
// it.
type handleRelease struct {
	window   Window
	finished *kernel.Signal
}
