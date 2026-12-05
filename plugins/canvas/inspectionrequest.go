package canvas

import (
	"context"
	"fmt"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// inspectionDescription is the prose an agent reads of canvas_inspection.
const inspectionDescription = "Inspect the next frame the game draws in 2D, as text: canvas's account of " +
	"the frame, then the renderer's account of the same frame, each under a heading. canvas's account " +
	"gives the frame's beat; the images packed, mesh files loaded, text laid out and glyphs made that " +
	"frame, where first-draw hitches show; canvas's reports; how long it took to sort and draw; then each " +
	"camera in drawing order, with its target, viewport, scale, the world rectangle it sees, its clear, " +
	"its batches under their layers, each with its material, texture, filter, clip and entries, and the " +
	"entries it culled. A camera that drew nothing is listed all the same. Equal entries in a row are " +
	"written once with a count. The renderer's account is render_inspection's. Use it when a sprite, " +
	"shape, text or mesh is missing from the screen or drawn wrongly: it shows whether it was recorded, " +
	"which camera saw it, what it was batched with, or why it was culled.\n\n" +
	"It waits for the next frame, so it reflects anything you did before calling it, and it never " +
	"steps or changes the game. A call while another waits shares its frame. If no frame is " +
	"drawn within 2s it says so: the window may be minimised, the render track paused with " +
	"nothing stepping it, or the game not rendering.\n\n" +
	"For a busy frame, pass `path`, an absolute path of any name: the whole text is written " +
	"there, directories created and an existing file overwritten, and only the beat and the path " +
	"come back, so search the file. Without it the whole text comes back inline.\n\n" +
	"`tick` is the frame's render tick, and `interpolatedTick` the update tick whose state it " +
	"shows: a capture and an inspection show one moment when their `interpolatedTick`s match, and " +
	"an update-beat snapshot pairs with them when its tick equals that `interpolatedTick`."

// inspectionWaitLimit bounds how long canvas_inspection waits for a frame,
// v1's: anything slower is not slow, it is not rendering, and saying so
// beats the broker's longer timeout. It is a variable only so the package's
// tests can shorten it.
var inspectionWaitLimit = 2 * time.Second

// InspectionRequest is canvas_inspection's request: where to write the text,
// if anywhere.
type InspectionRequest struct {
	// Path is an absolute path, of any name, that the text is written to,
	// for a busy frame; empty, the text is answered inline.
	Path string `json:"path,omitempty" jsonschema:"an absolute path, of any name, to write the text to, for a busy frame; omit it to get the text inline"`
}

// inspect is canvas_inspection's body: it prepares the request's path with
// capability.PrepareTextFile, arms a call for the next frame's inspection by
// publishing inspectionCallEvent, and waits for it at most
// inspectionWaitLimit, writing the text to the path when there is one. A path
// PrepareTextFile refuses answers capability.Unavailable naming why before
// arming, so no frame is spent on it; so does a file that cannot be written.
func inspect(ctx context.Context, k *kernel.Kernel, request InspectionRequest) (capability.InspectionResponse, error) {
	if request.Path != "" {
		if err := capability.PrepareTextFile(request.Path); err != nil {
			return capability.InspectionResponse{}, err
		}
	}
	ctx, cancel := context.WithTimeoutCause(ctx, inspectionWaitLimit, capability.Unavailable{Reason: fmt.Sprintf(
		"no frame was drawn within %v: the window may be minimised, the render track paused with nothing stepping it, or the game not rendering", inspectionWaitLimit)})
	defer cancel()
	slot := capability.MakeSlot[InspectionRequest, capability.InspectionResponse](request)
	k.Publish(inspectionCallEvent{slot: slot})
	response, err := slot.Wait(ctx)
	if err != nil || request.Path == "" {
		return response, err
	}
	if err := capability.WriteTextFile(request.Path, response.Text); err != nil {
		return capability.InspectionResponse{}, err
	}
	response.Path = request.Path
	response.Text = ""
	return response, nil
}
