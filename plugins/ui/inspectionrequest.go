package ui

import (
	"context"
	"fmt"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// inspectionDescription is the prose an agent reads of ui_inspection.
const inspectionDescription = "Inspect the next frame the game draws, in the terms of its user " +
	"interface, as text: ui's account of the frame, then canvas's account of the same frame, then " +
	"the renderer's, each under a heading. ui's account gives the frame's beat, ui's reports, and " +
	"each tree of interface elements as it was last laid out: the update it was laid out in, the " +
	"camera and window it is seen in and its screen, then its elements, each indented under its " +
	"parent, with its ID, what it was declared as, the sizes layout found, its rectangle in the " +
	"screen's units, its rectangle in its window's points, where a click lands on it, and the " +
	"canvas entries it drew. A tree not drawn is listed all the same. canvas's account is " +
	"canvas_inspection's and the renderer's render_inspection's. Use it when an element is missing, " +
	"in the wrong place or of the wrong size: it shows what was declared and what layout made of it.\n\n" +
	"It waits for the next frame, so it reflects anything you did before calling it, and it never " +
	"steps or changes the game. While the game's updates are paused the trees show the last layout. " +
	"A call while another waits shares its frame. If no frame is drawn within 2s it says so: the " +
	"window may be minimised, the render track paused with nothing stepping it, or the game not " +
	"rendering.\n\n" +
	"For a busy frame, pass `path`, an absolute path of any name: the whole text is written there, " +
	"directories created and an existing file overwritten, and only the beat and the path come back, so search " +
	"the file. Without it the whole text comes back inline.\n\n" +
	"`tick` is the frame's render tick, and `interpolatedTick` the update tick whose state it " +
	"shows: a capture and an inspection show one moment when their `interpolatedTick`s match. " +
	"Each tree's update is an update tick, as metronome_time counts them."

// inspectionWaitLimit bounds how long ui_inspection waits for a frame, v1's: anything
// slower is not slow, it is not rendering, and saying so beats the broker's longer
// timeout. It is a variable only so the package's tests can shorten it.
var inspectionWaitLimit = 2 * time.Second

// InspectionRequest is ui_inspection's request: where to write the text, if anywhere.
type InspectionRequest struct {
	// Path is an absolute path, of any name, that the text is written to, for a busy frame;
	// empty, the text is answered inline.
	Path string `json:"path,omitempty" jsonschema:"an absolute path, of any name, to write the text to, for a busy frame; omit it to get the text inline"`
}

// inspect is ui_inspection's body: it prepares the request's path with
// capability.PrepareTextFile, arms a call for the next frame's inspection by publishing
// inspectionCallEvent, and waits for it at most inspectionWaitLimit, writing the text to
// the path when there is one. A path PrepareTextFile refuses answers
// capability.Unavailable naming why before arming, so no frame is spent on it; so does a
// file that cannot be written.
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
