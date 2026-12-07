package main

import (
	"context"
	"encoding/json"
	"fmt"
	"image/png"
	"maps"
	"net"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/ecs"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/mcp"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/mcp/cmd/mcpcheck/plugin"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/sfx/headless"
	"github.com/dvoyni/cog/plugins/ui/uitest"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// callTimeout is how long a tool's call may take, the harness stepping the game
// meanwhile, before the test fails: as long as mcp's own timeout.
const callTimeout = 30 * time.Second

// readOnlyByTool is every tool the composition serves, and whether it is marked
// read-only, as mcp's design lists them.
var readOnlyByTool = map[string]bool{
	"mcp_architecture":  true,
	"metronome_time":    false,
	"render_capture":    true,
	"render_inspection": true,
	"canvas_inspection": true,
	"ui_inspection":     true,
	"input_send":        false,
	"input_state":       true,
	"ecs_world":         true,
	"ecs_entity":        true,
	"ecs_query":         true,
	"ecs_spawn":         false,
	"ecs_despawn":       false,
	"ecs_update":        false,
	"sfx_voices":        true,
}

// The end-to-end check: every tool of mcpcheck's composition answers over HTTP
// as its plugin's design says, through the SDK's own client.
func TestEveryToolAnswersOverHTTP(t *testing.T) {
	a := newAgentSession(t)

	a.expectEveryToolListed()
	a.expectArchitectureListsThePlugins()
	count := a.expectPausingUpdateFreezesTheCounterWhileACaptureWritesAPicture()
	a.expectTheECSToolsReadAndWriteTheWorld(count)
	a.expectInputSendPlaysAndStopsTheSound()
	a.expectInputCrossesKeysAndAxesByName()
}

// agentSession is an agent attached over HTTP to mcpcheck's composition, spawned
// headless on uitest's harness: its calls step the game until they answer, as a
// running game would beat.
type agentSession struct {
	t       *testing.T
	harness *uitest.Harness[plugin.ElementID]
	session *sdk.ClientSession
}

// newAgentSession spawns mcpcheck's composition headless, with mcp listening on a
// port the system picked, opens its window, steps it twice, so its counter is
// laid out, and answers an agent attached to it over HTTP, which the test's end
// detaches.
func newAgentSession(t *testing.T) *agentSession {
	t.Helper()
	address := pickLocalAddress(t)
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil,
		sfx.NewPlugin(), headlessSoundPlugin{}, ecs.NewPlugin(), plugin.NewPlugin(),
		configuredBroker{Plugin: mcp.NewPlugin(), config: &mcp.Config{Addr: address}})
	h.OpenWindow(platform.Size{Width: 480, Height: 320})
	h.Step()
	h.Step()
	transport := &sdk.StreamableClientTransport{Endpoint: "http://" + address + "/mcp", MaxRetries: -1, DisableStandaloneSSE: true}
	session, err := sdk.NewClient(&sdk.Implementation{Name: "mcpcheck"}, nil).Connect(context.Background(), transport, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { session.Close() })
	return &agentSession{t: t, harness: h, session: session}
}

// expectEveryToolListed lists the tools, and fails the test unless they are
// those of readOnlyByTool, each marked read-only as it says.
func (a *agentSession) expectEveryToolListed() {
	a.t.Helper()
	listed, err := a.session.ListTools(context.Background(), nil)
	if err != nil {
		a.t.Fatal(err)
	}
	readOnlyByListed := map[string]bool{}
	for _, tool := range listed.Tools {
		readOnlyByListed[tool.Name] = tool.Annotations != nil && tool.Annotations.ReadOnlyHint
	}
	if !maps.Equal(readOnlyByListed, readOnlyByTool) {
		a.t.Errorf("the tools listed, with whether each is read-only, are %v, want %v", readOnlyByListed, readOnlyByTool)
	}
}

// expectArchitectureListsThePlugins calls mcp_architecture, and fails the test
// unless the description names the check's plugin, mcp, sfx and ecs.
func (a *agentSession) expectArchitectureListsThePlugins() {
	a.t.Helper()
	answer := decodeAnswer[architectureAnswer](a, "mcp_architecture", map[string]any{})
	for _, said := range []kernel.PluginName{plugin.PluginName, mcp.PluginName, sfx.PluginName, ecs.PluginName} {
		if !strings.Contains(answer.Text, string(said)) {
			a.t.Errorf("mcp_architecture's text never names %s:\n%s", said, answer.Text)
		}
	}
}

// expectPausingUpdateFreezesTheCounterWhileACaptureWritesAPicture pauses update,
// and fails the test unless two inspections of ui a capture apart show one count
// in a layout of the update paused at, the capture's picture is written, and the
// renderer's and canvas's inspections answer while update is paused. It answers
// the count, at which update stays paused.
func (a *agentSession) expectPausingUpdateFreezesTheCounterWhileACaptureWritesAPicture() int {
	a.t.Helper()
	paused := decodeAnswer[metronome.TimeResponse](a, "metronome_time", metronome.TimeRequest{Action: "pause", Tracks: []string{"update"}})
	var pausedTick uint64
	for _, track := range paused.Tracks {
		if track.Paused != (track.Name == "update") {
			a.t.Errorf("after pausing update metronome_time answered %+v, want update alone paused", paused.Tracks)
		}
		if track.Name == "update" {
			pausedTick = track.Tick
		}
	}
	before := decodeAnswer[capability.InspectionResponse](a, "ui_inspection", map[string]any{})
	count := findCount(a.t, before.Text)

	stillPath := filepath.Join(a.t.TempDir(), "stills", "still")
	captured := decodeAnswer[render.CaptureResponse](a, "render_capture", render.CaptureRequest{Path: stillPath})
	after := decodeAnswer[capability.InspectionResponse](a, "ui_inspection", map[string]any{})

	if after.Tick <= before.Tick {
		a.t.Errorf("ui_inspection answered frame %d after frame %d, want a later one", after.Tick, before.Tick)
	}
	if got := findCount(a.t, after.Text); got != count {
		a.t.Errorf("with update paused ui's counter went from %d to %d, want it frozen", count, got)
	}
	if got, want := findLayoutUpdate(a.t, after.Text), findLayoutUpdate(a.t, before.Text); got != want || want != pausedTick {
		a.t.Errorf("with update paused at tick %d ui laid out in update %d and then %d, want that tick both times", pausedTick, want, got)
	}
	if len(captured.Stills) != 1 || captured.Stills[0].Path != stillPath {
		a.t.Fatalf("render_capture answered %+v, want one still at %s", captured, stillPath)
	}
	file, err := os.Open(stillPath)
	if err != nil {
		a.t.Fatalf("opening the still: %v", err)
	}
	defer file.Close()
	picture, err := png.DecodeConfig(file)
	if err != nil {
		a.t.Fatalf("decoding the still as PNG: %v", err)
	}
	if picture.Width != captured.PixelWidth || picture.Height != captured.PixelHeight || picture.Width == 0 {
		a.t.Errorf("the still is %d×%d, and render_capture said %d×%d", picture.Width, picture.Height, captured.PixelWidth, captured.PixelHeight)
	}

	rendered := decodeAnswer[capability.InspectionResponse](a, "render_inspection", map[string]any{})
	if want := fmt.Sprintf("frame %d,", rendered.Tick); !strings.HasPrefix(rendered.Text, want) {
		a.t.Errorf("render_inspection answered the text\n%s\nwant render's inspection of frame %d", rendered.Text, rendered.Tick)
	}
	canvasPath := filepath.Join(a.t.TempDir(), "canvas")
	drawn := decodeAnswer[capability.InspectionResponse](a, "canvas_inspection", map[string]any{"path": canvasPath})
	written, err := os.ReadFile(canvasPath)
	if err != nil {
		a.t.Fatalf("reading canvas_inspection's file: %v", err)
	}
	if drawn.Path != canvasPath || !strings.Contains(string(written), "# canvas inspection") || !strings.Contains(string(written), "# render inspection") {
		a.t.Errorf("canvas_inspection answered the path %q and wrote\n%s\nwant canvas's inspection and render's at %s", drawn.Path, written, canvasPath)
	}
	return count
}

// expectTheECSToolsReadAndWriteTheWorld reads the world with update paused at
// count, sets the counter and spawns another, and fails the test unless ui shows
// neither until one update is stepped, which counts both up once; it then
// despawns the spawned counter and resumes update.
func (a *agentSession) expectTheECSToolsReadAndWriteTheWorld(count int) {
	a.t.Helper()
	world := decodeAnswer[worldAnswer](a, "ecs_world", map[string]any{})
	if len(world.Worlds) != 1 || world.Worlds[0].World != "Game" || world.Worlds[0].Entities != 1 || world.Worlds[0].AgentWrites != 0 ||
		len(world.Worlds[0].Components) != 1 || world.Worlds[0].Components[0].Name != plugin.CounterName {
		a.t.Fatalf("ecs_world answered %+v, want the world Game with one counter and no agent's writes", world)
	}
	queried := decodeAnswer[queryAnswer](a, "ecs_query", map[string]any{"components": []string{plugin.CounterName}})
	if queried.World != "Game" || queried.Total != 1 || queried.Entities[0].Components[0].Value.Value != count {
		a.t.Fatalf("ecs_query answered %+v, want the one counter, at %d", queried, count)
	}
	counter := queried.Entities[0].Entity
	read := decodeAnswer[entityAnswer](a, "ecs_entity", map[string]any{"entity": counter})
	if read.Entity != counter || len(read.Components) != 1 || read.Components[0].Value.Value != count {
		a.t.Errorf("ecs_entity %s answered %+v, want its counter at %d", counter, read, count)
	}
	updated := decodeAnswer[updateAnswer](a, "ecs_update", map[string]any{"entity": counter, "set": map[string]any{plugin.CounterName: map[string]any{"Value": 1000}}})
	if len(updated.Components) != 1 || updated.Components[0].Outcome != "changed" {
		a.t.Errorf("ecs_update answered %+v, want the counter changed", updated)
	}
	spawned := decodeAnswer[spawnAnswer](a, "ecs_spawn", map[string]any{"components": map[string]any{plugin.CounterName: map[string]any{"Value": 7}}})

	frozen := decodeAnswer[capability.InspectionResponse](a, "ui_inspection", map[string]any{})
	if got := findCounts(frozen.Text); !slices.Equal(got, []int{count}) {
		a.t.Errorf("with update paused ui showed the counters %v after the agent's writes, want %v, as before them", got, []int{count})
	}
	stepped := decodeAnswer[metronome.TimeResponse](a, "metronome_time", metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update"}})
	if stepped.Beats != 1 {
		a.t.Errorf("stepping update once answered %d beats, want 1", stepped.Beats)
	}
	moved := decodeAnswer[capability.InspectionResponse](a, "ui_inspection", map[string]any{})
	if got := findCounts(moved.Text); !slices.Equal(got, []int{8, 1001}) {
		a.t.Errorf("after one update ui showed the counters %v, want 8 and 1001", got)
	}

	despawned := decodeAnswer[despawnAnswer](a, "ecs_despawn", map[string]any{"entity": spawned.Entity})
	if !despawned.WasAlive {
		a.t.Errorf("ecs_despawn %s answered it was not alive", spawned.Entity)
	}
	world = decodeAnswer[worldAnswer](a, "ecs_world", map[string]any{})
	if world.Worlds[0].Entities != 1 || world.Worlds[0].AgentWrites != 3 {
		a.t.Errorf("after an update, a spawn and a despawn ecs_world answered %+v, want one counter and three agent's writes", world)
	}
	decodeAnswer[metronome.TimeResponse](a, "metronome_time", metronome.TimeRequest{Action: "resume", Tracks: []string{"update"}})
}

// expectInputSendPlaysAndStopsTheSound clicks the button through input_send, and
// fails the test unless sfx_voices then comes to list the sound looping; it then
// presses Space, which the keyboard gamepad makes its North button, and fails the
// test unless the sound comes to have stopped; and then the agent's gamepad's
// North, and fails the test unless it comes to play again.
func (a *agentSession) expectInputSendPlaysAndStopsTheSound() {
	a.t.Helper()
	if state := decodeAnswer[input.StateResponse](a, "input_state", map[string]any{}); len(state.Keys) != 0 || len(state.Pointers) != 1 {
		a.t.Errorf("input_state answered %+v, want no key held and the window's pointer", state)
	}
	button, found := a.harness.Rect(plugin.SoundButtonID)
	if !found {
		a.t.Fatal("the sound's button was not laid out")
	}
	middle := button.Center()
	sent := decodeAnswer[input.StateResponse](a, "input_send", input.SendRequest{Steps: []input.SendStep{
		{Kind: "move", X: middle.X, Y: middle.Y},
		{Kind: "key_down", Key: input.KeyMouseLeft},
		{Kind: "key_up", Key: input.KeyMouseLeft},
	}})
	if len(sent.Pointers) != 1 || !sent.Pointers[0].Inside || sent.Pointers[0].X != middle.X || sent.Pointers[0].Y != middle.Y {
		a.t.Errorf("input_send answered the pointers %+v, want the pointer inside the window at %v", sent.Pointers, middle)
	}
	a.awaitVoices(fmt.Sprintf("after the button's click, want %s looping", plugin.ClipPath), func(playing voicesAnswer) bool {
		return len(playing.Voices) == 1 && playing.Voices[0].Path == plugin.ClipPath && playing.Voices[0].Loop
	})

	decodeAnswer[input.StateResponse](a, "input_send", input.SendRequest{Steps: []input.SendStep{
		{Kind: "key_down", Key: input.KeySpace},
		{Kind: "key_up", Key: input.KeySpace},
	}})
	a.awaitVoices(fmt.Sprintf("after Space, want no voice and %s stopped", plugin.ClipPath), func(stopped voicesAnswer) bool {
		return len(stopped.Voices) == 0 && len(stopped.Endings) == 1 && stopped.Endings[0].Path == plugin.ClipPath && stopped.Endings[0].Reason == "stopped"
	})

	decodeAnswer[input.StateResponse](a, "input_send", input.SendRequest{Steps: []input.SendStep{
		{Kind: "gamepad_down", Button: input.KeyGamepadNorth},
		{Kind: "gamepad_up", Button: input.KeyGamepadNorth},
	}})
	a.awaitVoices(fmt.Sprintf("after the agent's gamepad's North, want %s playing again", plugin.ClipPath), func(again voicesAnswer) bool {
		return len(again.Voices) == 1
	})
}

// expectInputCrossesKeysAndAxesByName holds a key, a button and an axis of the
// agent's gamepad through input_send, and fails the test unless each is answered
// by its name, then lets them go.
func (a *agentSession) expectInputCrossesKeysAndAxesByName() {
	a.t.Helper()
	encoded := decodeAnswer[json.RawMessage](a, "input_send", input.SendRequest{Steps: []input.SendStep{
		{Kind: "key_down", Key: input.KeyW},
		{Kind: "gamepad_down", Button: input.KeyGamepadSouth},
		{Kind: "gamepad_axis", Axis: input.GamepadAxisLeftX, Value: 0.5},
	}})
	for _, name := range []string{`"KeyW"`, `"KeyGamepadSouth"`, `"GamepadAxisLeftX"`} {
		if !strings.Contains(string(encoded), name) {
			a.t.Errorf("input_send answered %s, which never names %s", encoded, name)
		}
	}
	var state input.StateResponse
	if err := json.Unmarshal(encoded, &state); err != nil {
		a.t.Fatalf("decoding input_send's answer %s: %v", encoded, err)
	}
	if !slices.Contains(state.Keys, input.HeldKeyEntry{Key: input.KeyW, Agent: true}) {
		a.t.Errorf("input_send answered the keys %+v, want KeyW held by the agent", state.Keys)
	}
	agentGamepad := slices.IndexFunc(state.Gamepads, func(entry input.GamepadEntry) bool { return entry.Name == "Agent" })
	if agentGamepad < 0 || !slices.Contains(state.Gamepads[agentGamepad].Buttons, input.KeyGamepadSouth) ||
		!slices.Contains(state.Gamepads[agentGamepad].Axes, input.GamepadAxisEntry{Axis: input.GamepadAxisLeftX, Value: 0.5}) {
		a.t.Errorf("input_send answered the gamepads %+v, want the agent's holding KeyGamepadSouth with GamepadAxisLeftX at 0.5", state.Gamepads)
	}
	released := decodeAnswer[input.StateResponse](a, "input_send", input.SendRequest{Steps: []input.SendStep{
		{Kind: "key_up", Key: input.KeyW},
		{Kind: "gamepad_up", Button: input.KeyGamepadSouth},
		{Kind: "gamepad_axis", Axis: input.GamepadAxisLeftX, Value: 0},
	}})
	if len(released.Keys) != 0 {
		a.t.Errorf("after letting go input_send answered the keys %+v, want none", released.Keys)
	}
}

// awaitVoices calls sfx_voices, stepping the game between calls, until its
// answer is one matches says it wants, and fails the test, saying want and the
// last answer, once callTimeout has passed without it. input_send answers from
// the run of input that folds its steps, before input publishes the events they
// make, and the game reacts to those in jobs the update does not wait for: ui
// collects a click in one, and the check's plugin toggles the sound on a North
// button in another. sfx_voices answers what the last flush left, so the flush
// that applies the toggle may come after the first answer.
func (a *agentSession) awaitVoices(want string, matches func(voicesAnswer) bool) {
	a.t.Helper()
	deadline := time.Now().Add(callTimeout)
	for {
		answer := decodeAnswer[voicesAnswer](a, "sfx_voices", map[string]any{})
		if matches(answer) {
			return
		}
		if time.Now().After(deadline) {
			a.t.Errorf("sfx_voices still answered %+v %v on, %s", answer, callTimeout, want)
			return
		}
		a.harness.Step()
	}
}

// call calls the tool named name with arguments, stepping the game until it
// answers, and answers its result, failing the test on a protocol error or a
// tool error.
func (a *agentSession) call(name string, arguments any) *sdk.CallToolResult {
	a.t.Helper()
	var result *sdk.CallToolResult
	var err error
	answered := make(chan struct{})
	go func() {
		defer close(answered)
		result, err = a.session.CallTool(context.Background(), &sdk.CallToolParams{Name: name, Arguments: arguments})
	}()
	deadline := time.Now().Add(callTimeout)
waiting:
	for {
		select {
		case <-answered:
			break waiting
		default:
			if time.Now().After(deadline) {
				a.t.Fatalf("%s did not answer in %v", name, callTimeout)
			}
			a.harness.Step()
		}
	}
	if err != nil {
		a.t.Fatalf("calling %s: %v", name, err)
	}
	if result.IsError {
		a.t.Fatalf("%s %v answered the tool error %v", name, arguments, result.Content)
	}
	return result
}

// decodeAnswer answers what a's call of the tool named name with arguments
// answers, its structured content decoded into a T.
func decodeAnswer[T any](a *agentSession, name string, arguments any) T {
	a.t.Helper()
	encoded, err := json.Marshal(a.call(name, arguments).StructuredContent)
	if err != nil {
		a.t.Fatal(err)
	}
	var answer T
	if err := json.Unmarshal(encoded, &answer); err != nil {
		a.t.Fatalf("decoding %s's answer %s: %v", name, encoded, err)
	}
	return answer
}

// pickLocalAddress answers an address on 127.0.0.1 at a port the system picks,
// free once it answers: mcp's log, where it names the port it took, goes to the
// harness's supervisor, which drops it.
func pickLocalAddress(t *testing.T) string {
	t.Helper()
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer listener.Close()
	return listener.Addr().String()
}

// findCount answers the one count the frame ui_inspection answered drew, failing
// the test unless it drew exactly one.
func findCount(t *testing.T, text string) int {
	t.Helper()
	counts := findCounts(text)
	if len(counts) != 1 {
		t.Fatalf("the frame drew the counters %v, want one, in\n%s", counts, text)
	}
	return counts[0]
}

// findCounts answers, sorted, each count the frame ui_inspection answered drew,
// as its canvas layer quotes the texts drawn: "counter: <count>". ui's own layer
// says where each label was laid out, not what it reads.
func findCounts(text string) []int {
	var counts []int
	for _, part := range strings.Split(text, `"counter: `)[1:] {
		digits, _, closed := strings.Cut(part, `"`)
		if count, err := strconv.Atoi(digits); closed && err == nil {
			counts = append(counts, count)
		}
	}
	slices.Sort(counts)
	return slices.Compact(counts)
}

// findLayoutUpdate answers the update ui laid out the last tree in, as ui's layer
// of ui_inspection's text says it, failing the test where it says none.
func findLayoutUpdate(t *testing.T, text string) uint64 {
	t.Helper()
	parts := strings.Split(text, "laid out in update ")
	digits, _, _ := strings.Cut(parts[len(parts)-1], ",")
	update, err := strconv.ParseUint(digits, 10, 64)
	if len(parts) < 2 || err != nil {
		t.Fatalf("ui's text says no update a tree was laid out in:\n%s", text)
	}
	return update
}

// worldAnswer is the part of ecs_world's answer the test reads, whose type ecs
// keeps to itself, as it does each of its answers'.
type worldAnswer struct {
	Worlds []struct {
		World       string `json:"world"`
		Entities    int    `json:"entities"`
		AgentWrites uint64 `json:"agentWrites"`
		Components  []struct {
			Name string `json:"name"`
		} `json:"components"`
	} `json:"worlds"`
}

// entityAnswer is the part of ecs_entity's answer the test reads, and of each
// entity of ecs_query's: its entity, and its counter's value.
type entityAnswer struct {
	Entity     string `json:"entity"`
	Components []struct {
		Value plugin.Counter `json:"value"`
	} `json:"components"`
}

// queryAnswer is the part of ecs_query's answer the test reads.
type queryAnswer struct {
	World    string         `json:"world"`
	Total    int            `json:"total"`
	Entities []entityAnswer `json:"entities"`
}

// spawnAnswer is the part of ecs_spawn's answer the test reads.
type spawnAnswer struct {
	Entity string `json:"entity"`
}

// despawnAnswer is the part of ecs_despawn's answer the test reads.
type despawnAnswer struct {
	WasAlive bool `json:"wasAlive"`
}

// updateAnswer is the part of ecs_update's answer the test reads.
type updateAnswer struct {
	Components []struct {
		Outcome string `json:"outcome"`
	} `json:"components"`
}

// voicesAnswer is the part of sfx_voices's answer the test reads, whose type sfx
// keeps to itself.
type voicesAnswer struct {
	Voices []struct {
		Path string `json:"path"`
		Loop bool   `json:"loop"`
	} `json:"voices"`
	Endings []struct {
		Path   string `json:"path"`
		Reason string `json:"reason"`
	} `json:"endings"`
}

// architectureAnswer is mcp_architecture's answer, whose type mcp keeps to
// itself.
type architectureAnswer struct {
	Text string `json:"text"`
}

// headlessSoundPlugin binds sfx's headless backend, in place of otosound's
// device.
type headlessSoundPlugin struct{}

func (headlessSoundPlugin) Name() kernel.PluginName { return "headlesssound" }

func (headlessSoundPlugin) Dependencies() []kernel.PluginName { return nil }

func (headlessSoundPlugin) Init(configurator *kernel.Configurator, _ any) error {
	configurator.BindSocket(kernel.Fill[sfx.BackendSocket](headless.NewBackend(0)))
	return nil
}

func (headlessSoundPlugin) Start(*kernel.Kernel) error { return nil }

func (headlessSoundPlugin) Stop(*kernel.Kernel) error { return nil }

func (headlessSoundPlugin) Destroy() error { return nil }

// configuredBroker is mcp, initialized with config in place of the kernel's,
// which the harness fills for its own plugins alone.
type configuredBroker struct {
	*mcp.Plugin
	config *mcp.Config
}

func (p configuredBroker) Init(configurator *kernel.Configurator, _ any) error {
	return p.Plugin.Init(configurator, p.config)
}
