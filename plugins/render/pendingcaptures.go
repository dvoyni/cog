package render

import (
	"errors"
	"fmt"
	"image"
	"slices"
	"strings"
	"sync"

	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// captureSlot is the slot of one call of render_capture: its request, and
// the still the task delivering the capture answers it with.
type captureSlot = capability.Slot[CaptureRequest, capturedStill]

// pendingCaptures is the private resource of render_capture's calls whose
// capture render asked gfx for and has not delivered: each with its call's
// slot. Every job reads it; its mutex guards entries.
//
// Each entry is taken by the delivery of its window's capture, which gfx
// publishes for every capture it takes, a frame after the frame it took it
// from, so a call that gave up leaves its entry only until then, and is
// answered nothing.
type pendingCaptures struct {
	mutex   sync.Mutex
	entries []pendingCapture
}

// arm serves slot's call, if it still waits: it finds the window the
// request names, as findCaptureWindow does, and asks frame for its capture,
// keeping the call's entry until the capture is delivered; or it answers the
// call at once, an Unavailable naming why when no window answers the
// request, the window's capture is in flight, it cannot be captured or the
// device is lost, and any other error as it is.
func (c *pendingCaptures) arm(slot captureSlot, frame Frame, manager *platform.WindowManager) {
	request, waiting := slot.Request()
	if !waiting {
		return
	}
	window, title, err := findCaptureWindow(manager, request.Window)
	if err != nil {
		slot.Answer(capturedStill{}, err)
		return
	}
	// Held across the request, so the capture's delivery finds the entry.
	c.mutex.Lock()
	defer c.mutex.Unlock()
	err = frame.RequestCapture(window)
	if err == nil {
		c.entries = append(c.entries, pendingCapture{
			window:     window,
			title:      title,
			windowSize: manager.Size(window),
			armedAfter: frame.state.Get().recordingTick(),
			slot:       slot,
		})
		return
	}
	switch {
	case errors.Is(err, ErrCaptureBusy):
		err = capability.Unavailable{Reason: "a capture of this window is in flight; ask again"}
	case errors.Is(err, ErrCaptureUnsupported):
		err = capability.Unavailable{Reason: fmt.Sprintf("the window %q cannot be captured: it has no surface yet, or its format is not 8-bit BGRA or RGBA", title)}
	case errors.Is(err, ErrDeviceLost):
		err = capability.Unavailable{Reason: "the GPU device is lost; ask again once the game has recovered it"}
	}
	slot.Answer(capturedStill{}, err)
}

// deliver answers the call waiting for event's capture, if one does: with
// the picture frame reads of it, an Unavailable naming why when its window
// acquired nothing in the frame or the device is lost, and an error pointing
// at the game's log when the capture failed. A capture taken from a frame
// that began no later than the call's arm is a game's own, delivered after
// gfx let the call's ask in, and answers nothing.
func (c *pendingCaptures) deliver(event CapturedEvent, frame Frame) {
	c.mutex.Lock()
	index := slices.IndexFunc(c.entries, func(entry pendingCapture) bool {
		return entry.window == event.Window && event.Beat.Tick > entry.armedAfter
	})
	if index < 0 {
		c.mutex.Unlock()
		return
	}
	pending := c.entries[index]
	c.entries = slices.Delete(c.entries, index, index+1)
	c.mutex.Unlock()
	if _, waiting := pending.slot.Request(); !waiting {
		return
	}
	var err error
	switch event.Status {
	case CaptureStatusNotAcquired:
		err = capability.Unavailable{Reason: fmt.Sprintf("the window %q drew no picture in that frame: it may be hidden or minimised", pending.title)}
	case CaptureStatusFailed:
		err = fmt.Errorf("render: the capture of the window %q failed; see the game's log", pending.title)
	default:
		var picture *image.NRGBA
		picture, err = frame.ReadCapture(event)
		if err == nil {
			pending.slot.Answer(capturedStill{picture: picture, beat: event.Beat, windowSize: pending.windowSize}, nil)
			return
		}
		if errors.Is(err, ErrDeviceLost) {
			err = capability.Unavailable{Reason: "the GPU device was lost before the picture was read; ask again once the game has recovered it"}
		}
	}
	pending.slot.Answer(capturedStill{}, err)
}

// pendingCapture is one call of render_capture whose capture is in flight.
type pendingCapture struct {
	window platform.Window
	// title and windowSize are the window's title and its size in window
	// points when the call was armed.
	title      string
	windowSize platform.Size
	// armedAfter is the Tick of the frame recorded last when the call was
	// armed: the call's capture is taken from a later one.
	armedAfter uint64
	slot       captureSlot
}

// capturedStill is what the task delivering a capture answers its call
// with: the picture, which no one else holds, the beat of the frame it was
// taken from, and the window's size in window points.
type capturedStill struct {
	picture    *image.NRGBA
	beat       metronome.Beat
	windowSize platform.Size
}

// findCaptureWindow answers the open window titled title, or, for an empty
// title, the main window, the first opened of the windows still open, with
// its title. When no window is open, or none or several of those open are
// titled title, it answers an Unavailable saying so, listing each open
// window's title and size in window points.
func findCaptureWindow(manager *platform.WindowManager, title string) (platform.Window, string, error) {
	var openWindows, titledWindows []platform.Window
	for _, window := range manager.AppendWindows(nil) {
		if !manager.IsOpen(window) {
			continue
		}
		openWindows = append(openWindows, window)
		if entry, _ := manager.Entry(window); entry.Title == title {
			titledWindows = append(titledWindows, window)
		}
	}
	switch {
	case len(openWindows) == 0:
		return platform.Window{}, "", capability.Unavailable{Reason: "no window is open"}
	case title == "":
		entry, _ := manager.Entry(openWindows[0])
		return openWindows[0], entry.Title, nil
	case len(titledWindows) == 1:
		return titledWindows[0], title, nil
	}
	listed := make([]string, len(openWindows))
	for index, window := range openWindows {
		entry, _ := manager.Entry(window)
		size := manager.Size(window)
		listed[index] = fmt.Sprintf("%q (%dx%d)", entry.Title, size.Width, size.Height)
	}
	openList := "the open windows, by title and size in window points, are " + strings.Join(listed, ", ")
	if len(titledWindows) == 0 {
		return platform.Window{}, "", capability.Unavailable{Reason: fmt.Sprintf("no open window is titled %q; %s", title, openList)}
	}
	return platform.Window{}, "", capability.Unavailable{Reason: fmt.Sprintf("%d open windows are titled %q; %s", len(titledWindows), title, openList)}
}
