package canvas_test

import (
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// spawnInspectionAgent spawns a canvastest harness with agent listed after
// canvas and opens a window.
func spawnInspectionAgent(t *testing.T, agent *inspectionAgent) *canvastest.Harness {
	t.Helper()
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	return h
}

// makeWantedInspectionText answers the text canvas_inspection answers of
// frame: canvas's layer, then render's, each under its heading.
func makeWantedInspectionText(frame canvas.Inspection) string {
	return capability.JoinInspectionLayers(
		capability.InspectionLayer{Plugin: canvas.PluginName, Text: frame.String()},
		capability.InspectionLayer{Plugin: render.PluginName, Text: frame.Render.String()},
	)
}

func TestCanvasOffersInspectionReadOnlyDescribingBothLayersThePathTheWaitAndPairing(t *testing.T) {
	mcp := &mcpSocketPlugin{}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, mcp)

	var inspection *capability.Socket
	for _, entry := range mcp.socket.Entries() {
		if entry.Plugin == canvas.PluginName && entry.Value.Name() == "inspection" {
			inspection = &entry.Value
		}
	}
	if inspection == nil {
		t.Fatal("canvas bound no capability inspection")
	}
	if !inspection.ReadOnly() {
		t.Error("inspection is not read-only")
	}
	if inspection.RequestType() != reflect.TypeFor[canvas.InspectionRequest]() || inspection.ResponseType() != reflect.TypeFor[capability.InspectionResponse]() {
		t.Errorf("inspection takes %v and answers %v", inspection.RequestType(), inspection.ResponseType())
	}
	for _, said := range []string{
		"then the renderer's account of the same frame, each under a heading",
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

func TestInspectionAnswersCanvassTextThenRendersOfTheNextFrameAndItsBeatInline(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)
	h.Step()

	answers := agent.armCall(t, canvas.InspectionRequest{})
	h.Record(func(list canvas.CommandList) {
		list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 8, Height: 8}, Tint: m.White})
	})
	h.Step()
	answer := receiveAnswer(t, answers)

	if answer.err != nil {
		t.Fatalf("canvas_inspection answered %v", answer.err)
	}
	frames := h.Frames()
	frame := frames[len(frames)-1]
	if answer.response.Tick != frame.Beat.Tick || answer.response.InterpolatedTick != frame.Beat.InterpolatedTick {
		t.Errorf("canvas_inspection answered beat %d, interpolated tick %d, want the frame after the call's, %d and %d",
			answer.response.Tick, answer.response.InterpolatedTick, frame.Beat.Tick, frame.Beat.InterpolatedTick)
	}
	if want := makeWantedInspectionText(frame); answer.response.Text != want {
		t.Errorf("canvas_inspection answered the text\n%s\nwant canvas's and render's of the frame, each under its heading,\n%s", answer.response.Text, want)
	}
	if !strings.Contains(answer.response.Text, ": fill") || !strings.Contains(answer.response.Text, `list 1 "canvas"`) {
		t.Errorf("canvas_inspection's text\n%s\nwant canvas's layer drawing the shape's fill and render's holding canvas's command list", answer.response.Text)
	}
	if answer.response.Path != "" {
		t.Errorf("canvas_inspection named no path asked, answered the path %q", answer.response.Path)
	}
}

// Any extension is taken.
func TestInspectionWritesTheTextToThePathNamedCreatingItsDirectoriesAndOverwritingTheFile(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)
	path := filepath.Join(t.TempDir(), "inspections", "frame.log")

	for call := range 2 {
		answers := agent.armCall(t, canvas.InspectionRequest{Path: path})
		h.Step()
		answer := receiveAnswer(t, answers)

		if answer.err != nil {
			t.Fatalf("call %d: canvas_inspection answered %v", call, answer.err)
		}
		frames := h.Frames()
		frame := frames[len(frames)-1]
		if answer.response.Path != path || answer.response.Text != "" || answer.response.Tick != frame.Beat.Tick {
			t.Errorf("call %d: canvas_inspection answered the path %q, beat %d and %d bytes of text, want %q, %d and the text in the file alone",
				call, answer.response.Path, answer.response.Tick, len(answer.response.Text), path, frame.Beat.Tick)
		}
		written, err := os.ReadFile(path)
		if err != nil {
			t.Fatalf("call %d: reading the file written: %v", call, err)
		}
		if want := makeWantedInspectionText(frame); string(written) != want {
			t.Errorf("call %d: the file holds\n%s\nwant the inspection of beat %d\n%s", call, written, frame.Beat.Tick, want)
		}
	}
}

func TestTwoInspectionCallsAtOnceShareOneFrame(t *testing.T) {
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)

	first := agent.armCall(t, canvas.InspectionRequest{})
	second := agent.armCall(t, canvas.InspectionRequest{Path: filepath.Join(t.TempDir(), "frame.txt")})
	h.Step()
	firstAnswer := receiveAnswer(t, first)
	secondAnswer := receiveAnswer(t, second)

	if firstAnswer.err != nil || secondAnswer.err != nil {
		t.Fatalf("canvas_inspection answered %v and %v", firstAnswer.err, secondAnswer.err)
	}
	if firstAnswer.response.Tick != secondAnswer.response.Tick || firstAnswer.response.Tick != h.Frames()[0].Beat.Tick {
		t.Errorf("two calls at once were answered beats %d and %d, want the one frame stepped, %d", firstAnswer.response.Tick, secondAnswer.response.Tick, h.Frames()[0].Beat.Tick)
	}
}

func TestInspectionRefusesARelativePathBeforeArming(t *testing.T) {
	agent := newInspectionAgent()
	spawnInspectionAgent(t, agent)

	_, err := agent.caller.Call[capability.InspectionResponse](agent.kernel, canvas.PluginName, "inspection", canvas.InspectionRequest{Path: "frame.txt"})
	var unavailable capability.Unavailable
	if !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, "is relative") {
		t.Errorf("canvas_inspection given a relative path answered %v, want Unavailable saying it is relative", err)
	}
	if len(agent.armJobs) != 0 {
		t.Errorf("%d calls given a relative path were armed, want none", len(agent.armJobs))
	}
}

func TestInspectionWithNoFrameWithinTwoSecondsAnswersUnavailableNamingTheLikelyCauses(t *testing.T) {
	// The test waits 20ms in place of the default 2s.
	defaultLimit := canvas.SetInspectionWaitLimit(t, 20*time.Millisecond)
	if defaultLimit != 2*time.Second {
		t.Errorf("canvas_inspection waits %v for a frame by default, want 2s", defaultLimit)
	}
	agent := newInspectionAgent()
	h := spawnInspectionAgent(t, agent)

	called := time.Now()
	answer := receiveAnswer(t, agent.armCall(t, canvas.InspectionRequest{}))

	var unavailable capability.Unavailable
	if !errors.As(answer.err, &unavailable) || !strings.Contains(unavailable.Reason, "within 20ms") || !strings.Contains(unavailable.Reason, "minimised") {
		t.Errorf("canvas_inspection with no frame drawn answered %v, want Unavailable naming the likely causes", answer.err)
	}
	if waited := time.Since(called); waited < 20*time.Millisecond {
		t.Errorf("canvas_inspection gave up after %v, want 20ms", waited)
	}

	// The call that gave up holds back no other. This one waits the default
	// limit for the frame stepped, which takes longer than 20ms under -race.
	canvas.SetInspectionWaitLimit(t, defaultLimit)
	answers := agent.armCall(t, canvas.InspectionRequest{})
	h.Step()
	if answer := receiveAnswer(t, answers); answer.err != nil {
		t.Errorf("a call after one gave up answered %v", answer.err)
	}
}

func TestInspectionCallsArmedWhileFramesDrawAreEachAnsweredByAFrameDrawnSince(t *testing.T) {
	// A task starts a call of canvas_inspection while canvas draws each of
	// the first frames, as the drawing job writes its frame down for the
	// harness's request: each call is answered by the frame it started in,
	// or a later one, never one written down before.
	const callCount = 4
	agent := newInspectionAgent()
	startedAnswers := make(chan startedInspectionAnswer, callCount)
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, agent, &concurrentUser{
		records: []recordFunc{func(list canvas.CommandList, _ canvas.Assets, _ int) { list.DrawShape(canvas.Shape{}) }},
		whileDrawing: []func(canvas.Assets, int){func(_ canvas.Assets, frame int) {
			if frame >= callCount {
				return
			}
			go func() {
				response, err := agent.caller.Call[capability.InspectionResponse](agent.kernel, canvas.PluginName, "inspection", canvas.InspectionRequest{})
				startedAnswers <- startedInspectionAnswer{frame: frame, answer: inspectionAnswer{response: response, err: err}}
			}()
		}},
	})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	for range callCount + 2 {
		h.Step()
	}
	// A call's goroutine may arm it only after the last frame stepped, so
	// frames are stepped until every call has answered.
	var answers []startedInspectionAnswer
	deadline := time.After(rendertest.Timeout)
	for len(answers) < callCount {
		select {
		case started := <-startedAnswers:
			answers = append(answers, started)
		case <-deadline:
			t.Fatalf("canvas_inspection answered %d of %d calls", len(answers), callCount)
		default:
			h.Step()
		}
	}

	frames := h.Frames()
	for _, started := range answers {
		answer := started.answer
		if want := frames[started.frame].Beat.Tick; answer.err != nil || answer.response.Tick < want || !strings.HasPrefix(answer.response.Text, "# canvas inspection\n") {
			t.Errorf("a call armed while frame %d drew answered beat %d, %v, and the text\n%s\nwant that frame's beat, %d, or a later one, and its text", started.frame, answer.response.Tick, answer.err, answer.response.Text, want)
		}
	}
}

// startedInspectionAnswer is what a call of canvas_inspection answered, with
// the index of the frame it was started in.
type startedInspectionAnswer struct {
	frame  int
	answer inspectionAnswer
}
