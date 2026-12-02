package render

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// inspectionDescription is the prose an agent reads of render_inspection.
const inspectionDescription = "Inspect the next frame the game renders, as text in the renderer's " +
	"terms: the frame's beat; each command list by order, with its passes, their targets and pass " +
	"parameters, every draw with its material, render state and parameters by binding name, its " +
	"compute passes, copies and readbacks; what the frame loaded, made and wrote; the pipelines and " +
	"bind groups made that frame, where first-draw hitches show;the renderer's reports; and each " +
	"pass's GPU time when the game has pass timings on. Equal lines in a row are written once with a " +
	"count. Use it when something is missing from the screen or drawn wrongly: it shows whether a " +
	"pass ran, what it drew into, and with what.\n\n" +
	"It waits for the next frame, so it reflects anything you did before calling it, and it never " +
	"steps or changes the game. A call while another waits shares its frame. If no frame is " +
	"rendered within 2s it says so: the window may be minimised, the render track paused with " +
	"nothing stepping it, or the game not rendering.\n\n" +
	"For a busy frame, pass `path`, an absolute path ending in .txt: the whole text is written " +
	"there, directories created and an existing file overwritten, and only the beat and the path " +
	"come back, so search the file. Without it the whole text comes back inline.\n\n" +
	"`tick` is the frame's render tick, and `interpolatedTick` the update tick whose state it " +
	"shows: a capture and an inspection show one moment when their `interpolatedTick`s match, and " +
	"an update-beat snapshot pairs with them when its tick equals that `interpolatedTick`."

// inspectionWaitLimit bounds how long render_inspection waits for a frame,
// v1's: anything slower is not slow, it is not rendering, and saying so
// beats the broker's longer timeout.
const inspectionWaitLimit = 2 * time.Second

// InspectionRequest is render_inspection's request: where to write the text,
// if anywhere.
type InspectionRequest struct {
	// Path is an absolute path ending in .txt that the text is written to,
	// for a busy frame; empty, the text is answered inline.
	Path string `json:"path,omitempty" jsonschema:"an absolute path ending in .txt to write the text to, for a busy frame; omit it to get the text inline"`
}

// inspect is render_inspection's body: it checks the request's path, creating
// its directories, arms a call for the next frame's inspection by publishing
// inspectionCallEvent, and waits for it at most inspectionWaitLimit, writing
// the text to the path when there is one. A path that is not absolute or does
// not end in .txt, and a directory that cannot be created, answer
// capability.Unavailable naming why before arming, as mcp_architecture's do;
// so does a file that cannot be written.
func inspect(ctx context.Context, k *kernel.Kernel, request InspectionRequest) (capability.InspectionResponse, error) {
	if request.Path != "" {
		if !filepath.IsAbs(request.Path) {
			return capability.InspectionResponse{}, capability.Unavailable{Reason: fmt.Sprintf(
				"the path %s is relative: pass an absolute one, since a relative path resolves against the game's working directory rather than yours", request.Path)}
		}
		if !strings.EqualFold(filepath.Ext(request.Path), ".txt") {
			return capability.InspectionResponse{}, capability.Unavailable{Reason: fmt.Sprintf(
				"the path %s does not end in .txt, and the inspection is text", request.Path)}
		}
		if err := os.MkdirAll(filepath.Dir(request.Path), 0o755); err != nil {
			return capability.InspectionResponse{}, capability.Unavailable{Reason: fmt.Sprintf("cannot create the directory of %s: %v", request.Path, err)}
		}
	}
	ctx, cancel := context.WithTimeoutCause(ctx, inspectionWaitLimit, capability.Unavailable{Reason: fmt.Sprintf(
		"no frame was rendered within %v: the window may be minimised, the render track paused with nothing stepping it, or the game not rendering", inspectionWaitLimit)})
	defer cancel()
	slot := capability.MakeSlot[InspectionRequest, capability.InspectionResponse](request)
	k.Publish(inspectionCallEvent{slot: slot})
	response, err := slot.Wait(ctx)
	if err != nil || request.Path == "" {
		return response, err
	}
	if err := os.WriteFile(request.Path, []byte(response.Text), 0o644); err != nil {
		return capability.InspectionResponse{}, capability.Unavailable{Reason: fmt.Sprintf("cannot write %s: %v", request.Path, err)}
	}
	response.Path = request.Path
	response.Text = ""
	return response, nil
}
