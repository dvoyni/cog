package ui_test

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
)

// makeWantedInspectionText answers the text ui_inspection answers of written: ui's layer,
// then canvas's and render's, each under its heading.
func makeWantedInspectionText(written inspection) string {
	return capability.JoinInspectionLayers(
		capability.InspectionLayer{Plugin: ui.PluginName, Text: written.String()},
		capability.InspectionLayer{Plugin: canvas.PluginName, Text: written.Canvas.String()},
		capability.InspectionLayer{Plugin: render.PluginName, Text: written.Canvas.Render.String()},
	)
}

func TestUIOffersInspectionReadOnlyDescribingItsLayersThePathTheWaitAndPairing(t *testing.T) {
	var socket kernel.Socket[capability.Socket]
	newHarness(t, testPlugin{name: "mcp", init: func(configurator *kernel.Configurator) {
		socket = configurator.DeclareSocket[capability.Socket](true)
	}})

	var inspection *capability.Socket
	for _, entry := range socket.Entries() {
		if entry.Plugin == ui.PluginName && entry.Value.Name() == "inspection" {
			inspection = &entry.Value
		}
	}
	if inspection == nil {
		t.Fatal("ui bound no capability inspection")
	}
	if !inspection.ReadOnly() {
		t.Error("inspection is not read-only")
	}
	if inspection.RequestType() != reflect.TypeFor[ui.InspectionRequest]() || inspection.ResponseType() != reflect.TypeFor[capability.InspectionResponse]() {
		t.Errorf("inspection takes %v and answers %v", inspection.RequestType(), inspection.ResponseType())
	}
	for _, said := range []string{
		"then canvas's account of the same frame, then the renderer's, each under a heading",
		"the update it was laid out in",
		"its rectangle in its window's points",
		"never steps or changes the game",
		"the trees show the last layout",
		"A call while another waits shares its frame",
		"within 2s",
		"pass `path`, an absolute path",
		"`interpolatedTick`s match",
	} {
		if !strings.Contains(inspection.Description(), said) {
			t.Errorf("the description never says %q", said)
		}
	}
}

func TestInspectionAnswersUIsTextThenCanvassAndRendersOfTheNextFrameWithEachTreesUpdateAndWindowPoints(t *testing.T) {
	agent := newInspectionAgent()
	h := newHarness(t, agent, makeDeclaringPlugin(func(tree tree) {
		tree.Add(1, declarePanel(tree, green, 20, 10).ID(7).Left(30).Top(40))
	}))
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(declarePanel(tree, red, 30, 10).ID(2)).ID(1).Padding(4))
	})
	h.Step()

	answers := agent.armCall(t, ui.InspectionRequest{})
	h.Step()
	answer := receiveAnswer(t, answers)

	if answer.err != nil {
		t.Fatalf("ui_inspection answered %v", answer.err)
	}
	written := lastInspection(t, h)
	if answer.response.Tick != written.Beat.Tick || answer.response.InterpolatedTick != written.Beat.InterpolatedTick {
		t.Errorf("ui_inspection answered beat %d, interpolated tick %d, want the frame after the call's, %d and %d",
			answer.response.Tick, answer.response.InterpolatedTick, written.Beat.Tick, written.Beat.InterpolatedTick)
	}
	if want := makeWantedInspectionText(written); answer.response.Text != want {
		t.Errorf("ui_inspection answered the text\n%s\nwant ui's, canvas's and render's of the frame, each under its heading,\n%s", answer.response.Text, want)
	}
	if len(written.Trees) != 2 {
		t.Fatalf("the frame holds %d trees, want the harness's and the plugin's", len(written.Trees))
	}
	for index, tree := range written.Trees {
		if said := fmt.Sprintf("tree %d, laid out in update %d,", index, tree.Update.Tick); tree.Update.Tick == 0 || !strings.Contains(answer.response.Text, said) {
			t.Errorf("ui_inspection's text\n%s\nnever says %q", answer.response.Text, said)
		}
	}
	for _, id := range []gameID{2, 7} {
		rect, ok := requireInspected(t, written, id).WindowRect.Get()
		said := fmt.Sprintf("in its window at (%g, %g) %g×%g", rect.X, rect.Y, rect.Width, rect.Height)
		if !ok || !strings.Contains(answer.response.Text, said) {
			t.Errorf("ui_inspection's text\n%s\nnever says element %d is %q", answer.response.Text, id, said)
		}
	}
	if answer.response.Path != "" {
		t.Errorf("ui_inspection named no path asked, answered the path %q", answer.response.Path)
	}
}

func TestInspectionWritesTheTextToThePathNamedCreatingItsDirectoriesAndOverwritingTheFile(t *testing.T) {
	agent := newInspectionAgent()
	h := newHarness(t, agent)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) })
	path := filepath.Join(t.TempDir(), "inspections", "frame.txt")

	for call := range 2 {
		answers := agent.armCall(t, ui.InspectionRequest{Path: path})
		h.Step()
		answer := receiveAnswer(t, answers)

		if answer.err != nil {
			t.Fatalf("call %d: ui_inspection answered %v", call, answer.err)
		}
		written := lastInspection(t, h)
		if answer.response.Path != path || answer.response.Text != "" || answer.response.Tick != written.Beat.Tick {
			t.Errorf("call %d: ui_inspection answered the path %q, beat %d and %d bytes of text, want %q, %d and the text in the file alone",
				call, answer.response.Path, answer.response.Tick, len(answer.response.Text), path, written.Beat.Tick)
		}
		file, err := os.ReadFile(path)
		if err != nil {
			t.Fatalf("call %d: reading the file written: %v", call, err)
		}
		if want := makeWantedInspectionText(written); string(file) != want {
			t.Errorf("call %d: the file holds\n%s\nwant the inspection of beat %d\n%s", call, file, written.Beat.Tick, want)
		}
	}
}

func TestTwoInspectionCallsAtOnceShareOneFrame(t *testing.T) {
	agent := newInspectionAgent()
	h := newHarness(t, agent)

	first := agent.armCall(t, ui.InspectionRequest{})
	second := agent.armCall(t, ui.InspectionRequest{Path: filepath.Join(t.TempDir(), "frame.txt")})
	h.Step()
	firstAnswer := receiveAnswer(t, first)
	secondAnswer := receiveAnswer(t, second)

	if firstAnswer.err != nil || secondAnswer.err != nil {
		t.Fatalf("ui_inspection answered %v and %v", firstAnswer.err, secondAnswer.err)
	}
	if want := h.Inspections()[0].Beat.Tick; firstAnswer.response.Tick != want || secondAnswer.response.Tick != want {
		t.Errorf("two calls at once were answered beats %d and %d, want the one frame stepped, %d", firstAnswer.response.Tick, secondAnswer.response.Tick, want)
	}
}

func TestInspectionRefusesARelativePathBeforeArming(t *testing.T) {
	agent := newInspectionAgent()
	newHarness(t, agent)

	answer := agent.call(ui.InspectionRequest{Path: "frame.txt"})

	var unavailable capability.Unavailable
	if !errors.As(answer.err, &unavailable) || !strings.Contains(unavailable.Reason, "is relative") {
		t.Errorf("ui_inspection given a relative path answered %v, want Unavailable saying it is relative", answer.err)
	}
	if len(agent.armJobs) != 0 {
		t.Errorf("%d calls given a relative path were armed, want none", len(agent.armJobs))
	}
}

func TestInspectionWithNoFrameWithinTwoSecondsAnswersUnavailableNamingTheLikelyCauses(t *testing.T) {
	// The test waits 20ms in place of the default 2s.
	defaultLimit := ui.SetInspectionWaitLimit(t, 20*time.Millisecond)
	if defaultLimit != 2*time.Second {
		t.Errorf("ui_inspection waits %v for a frame by default, want 2s", defaultLimit)
	}
	agent := newInspectionAgent()
	h := newHarness(t, agent)

	called := time.Now()
	answer := receiveAnswer(t, agent.armCall(t, ui.InspectionRequest{}))

	var unavailable capability.Unavailable
	if !errors.As(answer.err, &unavailable) || !strings.Contains(unavailable.Reason, "within 20ms") || !strings.Contains(unavailable.Reason, "minimised") {
		t.Errorf("ui_inspection with no frame drawn answered %v, want Unavailable naming the likely causes", answer.err)
	}
	if waited := time.Since(called); waited < 20*time.Millisecond {
		t.Errorf("ui_inspection gave up after %v, want 20ms", waited)
	}

	// The call that gave up holds back no other. This one waits the default
	// limit for the frame stepped, which takes longer than 20ms under -race.
	ui.SetInspectionWaitLimit(t, defaultLimit)
	answers := agent.armCall(t, ui.InspectionRequest{})
	h.Step()
	if answer := receiveAnswer(t, answers); answer.err != nil {
		t.Errorf("a call after one gave up answered %v", answer.err)
	}
}
