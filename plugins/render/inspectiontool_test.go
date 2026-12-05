package render_test

import (
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// receiveAnswer answers what answers delivers, failing the test when nothing
// comes within rendertest.Timeout.
func receiveAnswer(t *testing.T, answers <-chan inspectionAnswer) inspectionAnswer {
	t.Helper()
	select {
	case answer := <-answers:
		return answer
	case <-time.After(rendertest.Timeout):
		t.Fatal("render_inspection never answered")
		return inspectionAnswer{}
	}
}

// spawnInspectionAgent spawns a harness with agent listed after render and
// opens a window.
func spawnInspectionAgent(t *testing.T, agent *inspectionAgent) *rendertest.Harness {
	t.Helper()
	h := rendertest.NewHarness(t)
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	return h
}

func TestRenderOffersInspectionReadOnlyDescribingThePathTheWaitAndPairing(t *testing.T) {
	mcp := &mcpSocketPlugin{}
	h := rendertest.NewHarness(t)
	h.Spawn(nil, mcp)

	var inspection *capability.Socket
	for _, entry := range mcp.socket.Entries() {
		if entry.Plugin == render.PluginName && entry.Value.Name() == "inspection" {
			inspection = &entry.Value
		}
	}
	if inspection == nil {
		t.Fatal("render bound no capability inspection")
	}
	if !inspection.ReadOnly() {
		t.Error("inspection is not read-only")
	}
	if inspection.RequestType() != reflect.TypeFor[render.InspectionRequest]() || inspection.ResponseType() != reflect.TypeFor[capability.InspectionResponse]() {
		t.Errorf("inspection takes %v and answers %v", inspection.RequestType(), inspection.ResponseType())
	}
	for _, said := range []string{
		"never steps or changes the game",
		"A call while another waits shares its frame",
		"within 2s",
		"pass `path`, an absolute path of any name",
		"`interpolatedTick`s match",
	} {
		if !strings.Contains(inspection.Description(), said) {
			t.Errorf("the description never says %q", said)
		}
	}
}

func TestInspectionAnswersTheNextFramesTextAndBeatInline(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)
	h.Step()

	answers := agent.armCall(t, render.InspectionRequest{})
	h.Step()
	answer := receiveAnswer(t, answers)

	if answer.err != nil {
		t.Fatalf("render_inspection answered %v", answer.err)
	}
	frames := h.Frames()
	want := agent.inspection(t, frames[len(frames)-1].Beat.Tick)
	if answer.response.Tick != want.beat.Tick || answer.response.InterpolatedTick != want.beat.InterpolatedTick {
		t.Errorf("render_inspection answered beat %d, interpolated tick %d, want the frame after the call's, %d and %d",
			answer.response.Tick, answer.response.InterpolatedTick, want.beat.Tick, want.beat.InterpolatedTick)
	}
	if answer.response.Text != want.text || !strings.Contains(answer.response.Text, "scene") {
		t.Errorf("render_inspection answered the text\n%s\nwant the frame's inspection's, which lists scene,\n%s", answer.response.Text, want.text)
	}
	if answer.response.Path != "" {
		t.Errorf("render_inspection named no path asked, answered the path %q", answer.response.Path)
	}
}

// Any extension is taken.
func TestInspectionWritesTheTextToThePathNamedCreatingItsDirectoriesAndOverwritingTheFile(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)
	path := filepath.Join(t.TempDir(), "inspections", "frame.log")

	for call := range 2 {
		answers := agent.armCall(t, render.InspectionRequest{Path: path})
		h.Step()
		answer := receiveAnswer(t, answers)

		if answer.err != nil {
			t.Fatalf("call %d: render_inspection answered %v", call, answer.err)
		}
		want := agent.inspection(t, answer.response.Tick)
		if answer.response.Path != path || answer.response.Text != "" {
			t.Errorf("call %d: render_inspection answered the path %q and %d bytes of text, want %q and the text in the file alone", call, answer.response.Path, len(answer.response.Text), path)
		}
		written, err := os.ReadFile(path)
		if err != nil {
			t.Fatalf("call %d: reading the file written: %v", call, err)
		}
		if string(written) != want.text {
			t.Errorf("call %d: the file holds\n%s\nwant the inspection of beat %d\n%s", call, written, answer.response.Tick, want.text)
		}
	}
}

func TestTwoInspectionCallsAtOnceShareOneFrame(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)

	first := agent.armCall(t, render.InspectionRequest{})
	second := agent.armCall(t, render.InspectionRequest{Path: filepath.Join(t.TempDir(), "frame.txt")})
	h.Step()
	firstAnswer := receiveAnswer(t, first)
	secondAnswer := receiveAnswer(t, second)

	if firstAnswer.err != nil || secondAnswer.err != nil {
		t.Fatalf("render_inspection answered %v and %v", firstAnswer.err, secondAnswer.err)
	}
	if firstAnswer.response.Tick != secondAnswer.response.Tick {
		t.Errorf("two calls at once were answered beats %d and %d, want one frame", firstAnswer.response.Tick, secondAnswer.response.Tick)
	}
}

func TestInspectionRefusesARelativePathBeforeArming(t *testing.T) {
	agent := newInspectionAgent()
	spawnInspectionAgent(t, agent)

	_, err := agent.caller.Call[capability.InspectionResponse](agent.kernel, render.PluginName, "inspection", render.InspectionRequest{Path: "frame.txt"})
	var unavailable capability.Unavailable
	if !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, "is relative") {
		t.Errorf("render_inspection given a relative path answered %v, want Unavailable saying it is relative", err)
	}
	if len(agent.armJobs) != 0 {
		t.Errorf("%d calls given a relative path were armed, want none", len(agent.armJobs))
	}
}

func TestInspectionWithNoFrameWithinTwoSecondsAnswersUnavailableNamingTheLikelyCauses(t *testing.T) {
	// The test waits 20ms in place of the default 2s.
	defaultLimit := render.SetInspectionWaitLimit(t, 20*time.Millisecond)
	if defaultLimit != 2*time.Second {
		t.Errorf("render_inspection waits %v for a frame by default, want 2s", defaultLimit)
	}
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)

	called := time.Now()
	answer := receiveAnswer(t, agent.armCall(t, render.InspectionRequest{}))

	var unavailable capability.Unavailable
	if !errors.As(answer.err, &unavailable) || !strings.Contains(unavailable.Reason, "within 20ms") || !strings.Contains(unavailable.Reason, "minimised") {
		t.Errorf("render_inspection with no frame rendered answered %v, want Unavailable naming the likely causes", answer.err)
	}
	if waited := time.Since(called); waited < 20*time.Millisecond {
		t.Errorf("render_inspection gave up after %v, want 20ms", waited)
	}

	// The call that gave up holds back no other. This one waits the default
	// limit for the frame stepped, which takes longer than 20ms under -race.
	render.SetInspectionWaitLimit(t, defaultLimit)
	answers := agent.armCall(t, render.InspectionRequest{})
	h.Step()
	if answer := receiveAnswer(t, answers); answer.err != nil {
		t.Errorf("a call after one gave up answered %v", answer.err)
	}
}
