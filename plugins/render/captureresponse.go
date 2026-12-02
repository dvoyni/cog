package render

import (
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
const captureDescription = "Take a picture of a game window and write it to a PNG file at the absolute " +
	"path you give; its directories are made and an existing file is overwritten. Name the window by " +
	"its title, or omit it for the main window, the first opened of those still open. It waits for the " +
	"next frame to be drawn and read back, a frame or two, so the picture shows the game after anything " +
	"you did before calling it. It answers the still, its path and the render `tick` and " +
	"`interpolatedTick` of the frame it shows, the picture's size in pixels and the window's size in " +
	"window points, the units `input_send` clicks in: divide one by the other to turn a point you see in " +
	"the picture into a point you can click. Open the file to look at it; the picture is never answered " +
	"inline.\n\n" +
	"A capture and a `render_inspection` show one moment when their `interpolatedTick`s match, and a " +
	"snapshot of the update beat pairs with them when its `tick` equals that `interpolatedTick`. It " +
	"changes nothing in the game, and writes only the file you name."

// captureDeadline is how long render_capture waits for its still before it
// answers that no frame was rendered: v1's, 2 s, and a nominal render beat
// of 1/60 s for the still.
const captureDeadline = 2*time.Second + time.Second/60

// captureDeadlinePassed is what render_capture answers at captureDeadline.
var captureDeadlinePassed = capability.Unavailable{
	Reason: fmt.Sprintf("no frame was rendered within %v: the game may be paused, minimised, or not rendering", captureDeadline.Round(time.Millisecond)),
}

// pngEncoder writes render_capture's stills, favouring speed over size: a
// still is read once, by the agent that asked for it.
var pngEncoder = png.Encoder{CompressionLevel: png.BestSpeed}

// CaptureRequest is render_capture's request: which window to capture, and
// the file to write its picture to.
type CaptureRequest struct {
	// Window is the title of the window to capture; empty is the main
	// window, the first opened of the windows still open.
	Window string `json:"window,omitempty" jsonschema:"the title of the window to capture; omit it for the main window, the first opened of those still open"`
	// Path is where the picture is written: absolute and ending in .png.
	Path string `json:"path" jsonschema:"the absolute path of the PNG file to write, ending in .png; its directories are made and an existing file is overwritten"`
}

// CaptureResponse is render_capture's answer: the still written, the
// picture's size in pixels and the window's in window points.
type CaptureResponse struct {
	Stills      []Still `json:"stills" jsonschema:"the stills written"`
	PixelWidth  int     `json:"pixelWidth" jsonschema:"the picture's width in pixels"`
	PixelHeight int     `json:"pixelHeight" jsonschema:"the picture's height in pixels"`
	// WindowWidth and WindowHeight are the window's size in window points,
	// as it was when the capture was asked for.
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

// capture is render_capture's body: it checks request's path, makes its
// directories, arms the capture, publishing captureArmingEvent with the
// call's slot, waits for the still until ctx ends or captureDeadline passes,
// and writes the picture to the path. A path not absolute or not ending in
// .png, directories it cannot make and a file it cannot write answer an
// Unavailable naming why, as the deadline does.
func capture(ctx context.Context, k *kernel.Kernel, request CaptureRequest) (CaptureResponse, error) {
	if !filepath.IsAbs(request.Path) || !strings.EqualFold(filepath.Ext(request.Path), ".png") {
		return CaptureResponse{}, capability.Unavailable{Reason: fmt.Sprintf("%q is not an absolute path ending in .png: give one, since the game's working directory is not yours", request.Path)}
	}
	if err := os.MkdirAll(filepath.Dir(request.Path), 0o755); err != nil {
		return CaptureResponse{}, capability.Unavailable{Reason: fmt.Sprintf("the directory of %s could not be made: %v", request.Path, err)}
	}
	ctx, cancel := context.WithTimeoutCause(ctx, captureDeadline, captureDeadlinePassed)
	defer cancel()
	slot := capability.MakeSlot[CaptureRequest, capturedStill](request)
	k.Publish(captureArmingEvent{slot: slot})
	still, err := slot.Wait(ctx)
	if err != nil {
		return CaptureResponse{}, err
	}
	if err := writePNG(request.Path, still.picture); err != nil {
		return CaptureResponse{}, capability.Unavailable{Reason: fmt.Sprintf("the picture could not be written to %s: %v", request.Path, err)}
	}
	return CaptureResponse{
		Stills:       []Still{{Path: request.Path, Tick: still.beat.Tick, InterpolatedTick: still.beat.InterpolatedTick}},
		PixelWidth:   still.picture.Rect.Dx(),
		PixelHeight:  still.picture.Rect.Dy(),
		WindowWidth:  float32(still.windowSize.Width),
		WindowHeight: float32(still.windowSize.Height),
	}, nil
}

// writePNG writes picture to a PNG file at path, overwriting one there.
func writePNG(path string, picture *image.NRGBA) error {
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
