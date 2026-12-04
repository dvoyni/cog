package render

import (
	"cmp"
	"context"
	"fmt"
	"image"
	"image/png"
	"os"
	"path/filepath"
	"strings"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// captureName is the name render binds render_capture's capability under,
// which the broker prefixes with render's.
const captureName = "capture"

// captureDescription is the prose an agent reads of render_capture.
const captureDescription = "Take a picture of a game window and write it as PNG to the absolute path " +
	"you give, whatever its name; its directories are made and an existing file is overwritten. Name the window by " +
	"its title, or omit it for the main window, the first opened of those still open. It waits for the " +
	"next frame to be drawn and read back, a frame or two, so the picture shows the game after anything " +
	"you did before calling it. It answers the still, its path and the render `tick` and " +
	"`interpolatedTick` of the frame it shows, the picture's size in pixels and the window's size in " +
	"window points, the units `input_send` clicks in: divide one by the other to turn a point you see in " +
	"the picture into a point you can click. Open the file to look at it; the picture is never answered " +
	"inline.\n\n" +
	"While the render track is paused, as `metronome_time` pauses it, it steps that track a frame at a " +
	"time until the still is read back, so the picture shows the paused game drawn again, `update` and " +
	"every other track held still; the tracks stay paused after.\n\n" +
	"For a burst, set `amount` (up to 60) and `interval` (render ticks between stills, counted from the " +
	"previous still's, so `interval: 60` is about a second apart at 60 frames a second; amount × interval " +
	"at most 600), and put `%04d` in the path: `frame-%04d.png` writes `frame-0000.png` onward. A burst " +
	"cut short, by its deadline or by the game stopping, answers the stills it wrote. A burst spans many " +
	"moments; while the game's update is paused its stills' `interpolatedTick`s are equal.\n\n" +
	"A capture and a `render_inspection` show one moment when their `interpolatedTick`s match, and a " +
	"snapshot of the update beat pairs with them when its `tick` equals that `interpolatedTick`. It " +
	"changes nothing in the game's state, and writes only the files you name."

// captureDeadlineFloor is the part of render_capture's deadline a burst does
// not lengthen: v1's, 2 s.
const captureDeadlineFloor = 2 * time.Second

// nominalRenderBeat is what render_capture's deadline counts each of a
// burst's render beats as: v1's 1/60 s.
const nominalRenderBeat = time.Second / 60

// maxCaptureAmount is the most stills one call of render_capture takes, and
// maxCaptureSpan the most render beats its amount × interval may span: v1's.
const (
	maxCaptureAmount = 60
	maxCaptureSpan   = 600
)

// maxNumberingVerbDigits is how many digits may stand between the % and the
// d of a capture path's numbering verb, a zero flag and a width of two, so a
// still's number stays a few characters wide.
const maxNumberingVerbDigits = 3

// pngEncoder writes render_capture's stills, favouring speed over size: a
// still is read once, by the agent that asked for it.
var pngEncoder = png.Encoder{CompressionLevel: png.BestSpeed}

// CaptureRequest is render_capture's request: which window to capture, the
// file to write its picture to, and, for a burst, how many stills to take
// and how many render beats apart.
type CaptureRequest struct {
	// Window is the title of the window to capture; empty is the main
	// window, the first opened of the windows still open.
	Window string `json:"window,omitempty" jsonschema:"the title of the window to capture; omit it for the main window, the first opened of those still open"`
	// Path is where the picture is written as PNG: absolute, of any name. It
	// holds at most one numbering verb, a %d with a zero flag and a width of
	// up to two digits, as %04d, which names each still by its index from 0;
	// a burst's holds one. Elsewhere in it, %% is a percent sign.
	Path string `json:"path" jsonschema:"the absolute path of the PNG file to write, of any name; for a burst, with %04d in it, which numbers each still from 0; its directories are made and an existing file is overwritten"`
	// Amount is how many stills to take, from 1 to 60; zero is 1.
	Amount int `json:"amount,omitempty" jsonschema:"how many stills to take; default 1, maximum 60"`
	// Interval is how many render beats after the previous still's beat a
	// still is taken at the earliest; zero is 1. Amount × Interval is at
	// most 600.
	Interval int `json:"interval,omitempty" jsonschema:"render ticks between stills, counted from the previous still's; default 1, and amount × interval at most 600"`
}

// CaptureResponse is render_capture's answer: the stills written, the
// picture's size in pixels and the window's in window points, both of the
// first still.
type CaptureResponse struct {
	// Stills are the stills written, in the order taken: every still asked
	// for, or the first of them when a burst was cut short.
	Stills      []Still `json:"stills" jsonschema:"the stills written, fewer than asked for when a burst was cut short by its deadline or the game stopping"`
	PixelWidth  int     `json:"pixelWidth" jsonschema:"the first still's width in pixels"`
	PixelHeight int     `json:"pixelHeight" jsonschema:"the first still's height in pixels"`
	// WindowWidth and WindowHeight are the window's size in window points,
	// as it was when the first still was asked for.
	WindowWidth  float32 `json:"windowWidth" jsonschema:"the window's width in window points, the units input_send clicks in"`
	WindowHeight float32 `json:"windowHeight" jsonschema:"the window's height in window points, the units input_send clicks in"`
}

// Still is one picture render_capture wrote, in CaptureResponse, with the
// beat of the frame it was taken from.
type Still struct {
	Index int    `json:"index" jsonschema:"the still's index, from 0"`
	Path  string `json:"path" jsonschema:"the file the still was written to"`
	// Tick and InterpolatedTick are the beat's of the frame the still shows.
	Tick             uint64 `json:"tick" jsonschema:"the render tick of the frame the still shows"`
	InterpolatedTick uint64 `json:"interpolatedTick" jsonschema:"the update tick the frame the still shows was drawn from"`
}

// capture is render_capture's body. It checks request, as
// checkCaptureRequest does, and makes the first still's directories. Then,
// for each still, it arms its capture, publishing captureArmingEvent with a
// slot of the still's own, waits for it until ctx ends or the deadline
// passes, 2 s and the burst's beats at 1/60 s each, and writes its picture,
// having armed the next still first: of the same window, Interval render
// beats after this one's at the earliest. A request refused, directories it
// cannot make and a file it cannot write answer an Unavailable naming why,
// as a first still not taken by the deadline does; a later still not taken,
// by the deadline, ctx ending or any error, cuts the burst short, which
// answers the stills written. A still it gives up on is withdrawn before it
// answers, as withdrawStills does.
func capture(ctx context.Context, k *kernel.Kernel, request CaptureRequest) (CaptureResponse, error) {
	amount := cmp.Or(request.Amount, 1)
	interval := cmp.Or(request.Interval, 1)
	numbered, err := checkCaptureRequest(request.Path, amount, interval)
	if err != nil {
		return CaptureResponse{}, err
	}
	directory := filepath.Dir(nameStill(request.Path, numbered, 0))
	if err := os.MkdirAll(directory, 0o755); err != nil {
		return CaptureResponse{}, capability.Unavailable{Reason: fmt.Sprintf("the directory %s could not be made: %v", directory, err)}
	}
	deadline := captureDeadlineFloor + time.Duration(amount*interval)*nominalRenderBeat
	ctx, cancel := context.WithTimeoutCause(ctx, deadline, capability.Unavailable{
		Reason: fmt.Sprintf("no frame was rendered within %v: the window may be minimised, or the game not rendering", deadline.Round(time.Millisecond)),
	})
	defer cancel()
	var response CaptureResponse
	slot := capability.MakeSlot[CaptureRequest, capturedStill](request)
	k.Publish(captureArmingEvent{slot: slot})
	for index := range amount {
		still, err := slot.Wait(ctx)
		if err != nil {
			withdrawStills(k)
			if index == 0 {
				return CaptureResponse{}, err
			}
			return response, nil
		}
		hasNext := index+1 < amount
		if hasNext {
			slot = capability.MakeSlot[CaptureRequest, capturedStill](request)
			k.Publish(captureArmingEvent{slot: slot, window: still.window, notBefore: still.beat.Tick + uint64(interval)})
		}
		path := nameStill(request.Path, numbered, index)
		if err := writePNG(path, still.picture); err != nil {
			if hasNext {
				// Gives the next still's call up.
				cancel()
				_, _ = slot.Wait(ctx)
				withdrawStills(k)
			}
			return CaptureResponse{}, capability.Unavailable{Reason: fmt.Sprintf("the picture could not be written to %s: %v", path, err)}
		}
		if index == 0 {
			response.PixelWidth = still.picture.Rect.Dx()
			response.PixelHeight = still.picture.Rect.Dy()
			response.WindowWidth = float32(still.windowSize.Width)
			response.WindowHeight = float32(still.windowSize.Height)
		}
		response.Stills = append(response.Stills, Still{Index: index, Path: path, Tick: still.beat.Tick, InterpolatedTick: still.beat.InterpolatedTick})
	}
	return response, nil
}

// withdrawStills has render's task withdraw the stills of the calls that gave
// up, as pendingCaptures.withdraw does, and returns once it has, so a call
// asked next finds their windows free even while no frame is drawn.
func withdrawStills(k *kernel.Kernel) {
	signal := kernel.NewSignal()
	_, withdrawn := k.Publish(captureWithdrawalEvent{})
	k.Notify(signal, withdrawn)
	<-signal.C()
}

// checkCaptureRequest checks a render_capture request's path, amount and
// interval, their zeros already made 1, and answers whether the path holds a
// numbering verb, or an Unavailable naming what is wrong: a path not
// absolute; a % in it that starts neither a numbering
// verb nor a %%, or a second verb; a burst's path with no verb, whose every
// still would overwrite the last; an amount below 1 or over 60, an interval
// below 1, and an amount × interval over 600.
func checkCaptureRequest(path string, amount, interval int) (numbered bool, err error) {
	if !filepath.IsAbs(path) {
		return false, capability.Unavailable{Reason: fmt.Sprintf("%q is not an absolute path: give one, since the game's working directory is not yours", path)}
	}
	verbs, offender := countNumberingVerbs(path)
	switch {
	case offender != "":
		return false, capability.Unavailable{Reason: fmt.Sprintf("%q in the path is no numbering verb: the only one is %%d, with a zero flag and a width of up to two digits, as %%04d, which keeps a listing of the stills in order; write a percent sign as %%%%", offender)}
	case verbs > 1:
		return false, capability.Unavailable{Reason: fmt.Sprintf("the path holds %d numbering verbs: put one in it, as frame-%%04d.png", verbs)}
	case verbs == 0 && amount > 1:
		return false, capability.Unavailable{Reason: "a burst needs a numbering verb in the path, or every still overwrites the last: put one in it, as frame-%04d.png"}
	case amount < 1 || amount > maxCaptureAmount:
		return false, capability.Unavailable{Reason: fmt.Sprintf("amount is %d: ask for 1 to %d stills, and space them with interval", amount, maxCaptureAmount)}
	case interval < 1:
		return false, capability.Unavailable{Reason: fmt.Sprintf("interval is %d: space the stills 1 render tick apart or more", interval)}
	case amount*interval > maxCaptureSpan:
		return false, capability.Unavailable{Reason: fmt.Sprintf("amount × interval is %d render ticks: one burst spans %d at most, about ten seconds at 60 frames a second", amount*interval, maxCaptureSpan)}
	}
	return verbs == 1, nil
}

// countNumberingVerbs counts the numbering verbs in path, each a %, up to
// maxNumberingVerbDigits digits and a d, and answers the first % that starts
// neither one nor a %%, a percent sign, as offender, with what follows it up
// to the character that ends it.
func countNumberingVerbs(path string) (verbs int, offender string) {
	for index := 0; index < len(path); index++ {
		if path[index] != '%' {
			continue
		}
		end := index + 1
		for end < len(path) && end-index <= maxNumberingVerbDigits && path[end] >= '0' && path[end] <= '9' {
			end++
		}
		switch {
		case end < len(path) && path[end] == 'd':
			verbs++
		case end == index+1 && end < len(path) && path[end] == '%':
		default:
			return verbs, path[index:min(end+1, len(path))]
		}
		index = end
	}
	return verbs, ""
}

// nameStill answers the path of the still at index of a call whose path is
// template: template with its numbering verb filled with index when it is
// numbered, and each %% in it a percent sign.
func nameStill(template string, numbered bool, index int) string {
	if numbered {
		return fmt.Sprintf(template, index)
	}
	return strings.ReplaceAll(template, "%%", "%")
}

// writePNG writes picture to a PNG file at path, making its directories and
// overwriting a file there.
func writePNG(path string, picture *image.NRGBA) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	if err := pngEncoder.Encode(file, picture); err != nil {
		_ = file.Close()
		return err
	}
	return file.Close()
}
