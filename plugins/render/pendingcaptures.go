package render

import (
	"errors"
	"fmt"
	"image"
	"slices"
	"strings"
	"sync"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// captureSlot is the slot of one still of a call of render_capture: its
// request, and the still the task delivering the capture answers it with.
type captureSlot = capability.Slot[CaptureRequest, capturedStill]

// pendingCaptures is the private resource of render_capture's stills
// waiting for their capture, each with its slot. Every job reads it; its
// mutex guards entries.
//
// A still is asked of gfx when it is armed, or, when a burst's interval
// holds it back, as the frame before the first it may be taken from
// begins. Its entry is taken by the delivery of its window's capture, which
// gfx publishes for every capture it takes, a frame after the frame it took
// it from. A call that gave up has its stills withdrawn before it answers:
// those held back dropped, and those asked for and not yet taken withdrawn
// from gfx; one a frame has taken stays until its capture is delivered, and
// is answered nothing.
//
// While a still waits, held back or for its delivery, each frame, and the
// arming of a still, has the render track stepped once if it is paused, so a
// capture while the game is paused draws the paused game until the still is
// delivered.
type pendingCaptures struct {
	mutex   sync.Mutex
	entries []pendingCapture
}

// arm serves the still event carries, if its call still waits. For a call's
// first still it finds the window the request names, as findCaptureWindow
// does. It keeps the still's entry until its capture is delivered, asking
// gfx for it at once unless the still may be taken from no frame after the
// one recording, or recorded last, which holds it back for requestDue. It
// answers the call at once instead with an Unavailable naming why when no
// window answers the request, and with what pendingCapture.requestIfDue
// answers when gfx refuses the still. It answers whether it kept the still,
// which then waits for a frame.
func (c *pendingCaptures) arm(event captureArmingEvent, frame Frame, manager *platform.WindowManager) bool {
	request, waiting := event.slot.Request()
	if !waiting {
		return false
	}
	window := event.window
	if window == (platform.Window{}) {
		var err error
		window, err = findCaptureWindow(manager, request.Window)
		if err != nil {
			event.slot.Answer(capturedStill{}, err)
			return false
		}
	}
	entry, _ := manager.Entry(window)
	pending := pendingCapture{
		window:     window,
		title:      entry.Title,
		windowSize: manager.Size(window),
		notBefore:  event.notBefore,
		slot:       event.slot,
	}
	// Held across the request, so the capture's delivery finds the entry,
	// and from reading the tick, so a frame beginning meanwhile finds a
	// still held back.
	c.mutex.Lock()
	defer c.mutex.Unlock()
	if err := pending.requestIfDue(frame.device.Get(), frame.state.Get().recordingTick()); err != nil {
		event.slot.Answer(capturedStill{}, err)
		return false
	}
	c.entries = append(c.entries, pending)
	return true
}

// requestDue asks device for the capture of each still held back that may
// be taken from the frame after the one of tick, the frame beginning,
// answering its call with what pendingCapture.requestIfDue answers when gfx
// refuses it, and drops each still held back whose call gave up. It answers
// whether a still still waits for a frame, held back or for its delivery.
func (c *pendingCaptures) requestDue(device gfx.Device, tick uint64) bool {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	kept := c.entries[:0]
	for _, pending := range c.entries {
		if !pending.requested {
			if _, waiting := pending.slot.Request(); !waiting {
				continue
			}
		}
		if err := pending.requestIfDue(device, tick); err != nil {
			pending.slot.Answer(capturedStill{}, err)
			continue
		}
		kept = append(kept, pending)
	}
	clear(c.entries[len(kept):])
	c.entries = kept
	return len(kept) > 0
}

// withdraw drops each still whose call gave up: one held back, and one asked
// of device whose request no frame has taken yet, which it withdraws, so the
// window may be captured again at once. A still whose capture a frame has
// taken is kept until its delivery, which answers nothing.
func (c *pendingCaptures) withdraw(device gfx.Device) {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	c.entries = slices.DeleteFunc(c.entries, func(pending pendingCapture) bool {
		_, waiting := pending.slot.Request()
		return !waiting && (!pending.requested || device.WithdrawCapture(pending.window))
	})
}

// deliver answers the still waiting for event's capture, if one does: with
// the picture frame reads of it, an Unavailable naming why when its window
// acquired nothing in the frame or the device is lost, and an error pointing
// at the game's log when the capture failed. A capture taken from a frame
// that began no later than the still was asked for is a game's own,
// delivered after gfx let the still's ask in, and answers nothing.
func (c *pendingCaptures) deliver(event CapturedEvent, frame Frame) {
	c.mutex.Lock()
	index := slices.IndexFunc(c.entries, func(entry pendingCapture) bool {
		return entry.requested && entry.window == event.Window && event.Beat.Tick >= entry.notBefore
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
			pending.slot.Answer(capturedStill{picture: picture, beat: event.Beat, window: pending.window, windowSize: pending.windowSize}, nil)
			return
		}
		if errors.Is(err, ErrDeviceLost) {
			err = capability.Unavailable{Reason: "the GPU device was lost before the picture was read; ask again once the game has recovered it"}
		}
	}
	pending.slot.Answer(capturedStill{}, err)
}

// pendingCapture is one still of a call of render_capture waiting for its
// capture.
type pendingCapture struct {
	window platform.Window
	// title and windowSize are the window's title and its size in window
	// points when the still was armed.
	title      string
	windowSize platform.Size
	// notBefore is the earliest render tick the still may be taken from:
	// once gfx was asked for it, which requested says, the tick after the
	// frame recording, or recorded last, when it was.
	notBefore uint64
	requested bool
	slot      captureSlot
}

// requestIfDue asks device for p's capture, unless gfx was asked already or
// the still may be taken from no frame after the one of tick, the frame
// recording or recorded last, and keeps that it did; or it answers why it
// cannot: an Unavailable naming why when the window's capture is in flight,
// it cannot be captured or the device is lost, and any other error as it is.
func (p *pendingCapture) requestIfDue(device gfx.Device, tick uint64) error {
	if p.requested || tick+1 < p.notBefore {
		return nil
	}
	err := requestCapture(device, p.window)
	switch {
	case err == nil:
		p.requested = true
		p.notBefore = tick + 1
		return nil
	case errors.Is(err, ErrCaptureBusy):
		return capability.Unavailable{Reason: "a capture of this window is in flight; ask again"}
	case errors.Is(err, ErrCaptureUnsupported):
		return capability.Unavailable{Reason: fmt.Sprintf("the window %q cannot be captured: it has no surface yet, or its format is not 8-bit BGRA or RGBA", p.title)}
	case errors.Is(err, ErrDeviceLost):
		return capability.Unavailable{Reason: "the GPU device is lost; ask again once the game has recovered it"}
	}
	return err
}

// capturedStill is what the task delivering a capture answers its still's
// call with: the picture, which no one else holds, the beat of the frame it
// was taken from, and the window and its size in window points.
type capturedStill struct {
	picture    *image.NRGBA
	beat       metronome.Beat
	window     platform.Window
	windowSize platform.Size
}

// findCaptureWindow answers the open window titled title, or, for an empty
// title, the main window, the first opened of the windows still open, as
// manager's FirstOpenWindow answers it, the window canvas draws into for a
// camera naming no target. When
// no window is open, or none or several of those open are titled title, it
// answers an Unavailable saying so, listing each open window's title and
// size in window points.
func findCaptureWindow(manager *platform.WindowManager, title string) (platform.Window, error) {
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
		return platform.Window{}, capability.Unavailable{Reason: "no window is open"}
	case title == "":
		return manager.FirstOpenWindow(), nil
	case len(titledWindows) == 1:
		return titledWindows[0], nil
	}
	listed := make([]string, len(openWindows))
	for index, window := range openWindows {
		entry, _ := manager.Entry(window)
		size := manager.Size(window)
		listed[index] = fmt.Sprintf("%q (%dx%d)", entry.Title, size.Width, size.Height)
	}
	openList := "the open windows, by title and size in window points, are " + strings.Join(listed, ", ")
	if len(titledWindows) == 0 {
		return platform.Window{}, capability.Unavailable{Reason: fmt.Sprintf("no open window is titled %q; %s", title, openList)}
	}
	return platform.Window{}, capability.Unavailable{Reason: fmt.Sprintf("%d open windows are titled %q; %s", len(titledWindows), title, openList)}
}
