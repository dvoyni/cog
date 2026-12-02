package input_test

import (
	"context"
	"encoding/json"
	"reflect"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/mcp"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// A Key and a GamepadAxis cross to an agent as their names.
var (
	_ capability.TextValued = (*input.Key)(nil)
	_ capability.TextValued = (*input.GamepadAxis)(nil)
)

// connectToBroker answers a client session connected over HTTP to the broker
// of a sources harness listing mcp on a port the system picks, closed when the
// test ends, and the harness.
func connectToBroker(t *testing.T) (*sdk.ClientSession, *sourcesHarness) {
	t.Helper()
	h := spawnSourcesWith(t, map[kernel.PluginName]any{mcp.PluginName: &mcp.Config{Addr: "127.0.0.1:0"}}, mcp.NewPlugin())
	lines := h.loggedDebugLines()
	if len(lines) != 1 || !strings.HasPrefix(lines[0], "mcp: ") {
		t.Fatalf("the kernel logged %q through LogDebug, want mcp's URL alone", lines)
	}
	transport := &sdk.StreamableClientTransport{Endpoint: strings.TrimPrefix(lines[0], "mcp: "), MaxRetries: -1, DisableStandaloneSSE: true}
	session, err := sdk.NewClient(&sdk.Implementation{Name: "test"}, nil).Connect(context.Background(), transport, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { session.Close() })
	return session, h
}

// callTool calls the tool named name with arguments over session, pumping h
// until it answers, and answers its result, failing the test on a protocol
// error.
func callTool(t *testing.T, session *sdk.ClientSession, h *sourcesHarness, name string, arguments any) *sdk.CallToolResult {
	t.Helper()
	var result *sdk.CallToolResult
	var err error
	done := make(chan struct{})
	go func() {
		defer close(done)
		result, err = session.CallTool(context.Background(), &sdk.CallToolParams{Name: name, Arguments: arguments})
	}()
	h.pumpUntil(done)
	if err != nil {
		t.Fatalf("calling %s: %v", name, err)
	}
	return result
}

// decodeJSON answers value as JSON decodes it into an any.
func decodeJSON(t *testing.T, value any) any {
	t.Helper()
	encoded, err := json.Marshal(value)
	if err != nil {
		t.Fatal(err)
	}
	var decoded any
	if err := json.Unmarshal(encoded, &decoded); err != nil {
		t.Fatal(err)
	}
	return decoded
}

// findSchema answers the schema at path in schema, each step a property's
// name, or "items" for a list's elements.
func findSchema(t *testing.T, schema any, path ...string) any {
	t.Helper()
	for _, step := range path {
		object, ok := schema.(map[string]any)
		if ok && step != "items" {
			object, ok = object["properties"].(map[string]any)
		}
		if !ok {
			t.Fatalf("the schema holds no %q on the way to %q", step, path)
		}
		schema = object[step]
	}
	return schema
}

// listTools answers the tools the broker lists over session, by name, failing
// the test unless input_send and input_state are among them.
func listTools(t *testing.T, session *sdk.ClientSession) map[string]*sdk.Tool {
	t.Helper()
	tools := map[string]*sdk.Tool{}
	for tool, err := range session.Tools(context.Background(), nil) {
		if err != nil {
			t.Fatal(err)
		}
		tools[tool.Name] = tool
	}
	if tools["input_send"] == nil || tools["input_state"] == nil {
		t.Fatalf("the broker lists %v, want input_send and input_state among them", tools)
	}
	return tools
}

// expectEnumSchema checks the schema got, but for its description, against
// that of a string of one of names.
func expectEnumSchema(t *testing.T, what string, got any, names []any) {
	t.Helper()
	object, _ := got.(map[string]any)
	delete(object, "description")
	if want := decodeJSON(t, map[string]any{"type": "string", "enum": names}); !reflect.DeepEqual(object, want) {
		t.Errorf("%s's schema, but its description, is %v, want %v", what, object, want)
	}
}

// Through the broker, a key crosses as its name: input_send's steps and
// input_state's and input_send's answers render it as a string of every key's
// name, a step naming a key by its name is pressed and answered by that name,
// and one naming none is refused before input is called.
func TestKeysCrossTheBrokerAsTheirNames(t *testing.T) {
	session, h := connectToBroker(t)
	tools := listTools(t, session)
	var keyNames []any
	for key := range input.Key(256) {
		if name := key.String(); !strings.HasPrefix(name, "Key(") {
			keyNames = append(keyNames, name)
		}
	}
	for _, property := range []struct {
		name string
		got  any
	}{
		{"input_send's step's key", findSchema(t, decodeJSON(t, tools["input_send"].InputSchema), "steps", "items", "key")},
		{"input_send's step's button", findSchema(t, decodeJSON(t, tools["input_send"].InputSchema), "steps", "items", "button")},
		{"input_send's held key", findSchema(t, decodeJSON(t, tools["input_send"].OutputSchema), "keys", "items", "key")},
		{"input_state's held key", findSchema(t, decodeJSON(t, tools["input_state"].OutputSchema), "keys", "items", "key")},
		{"input_state's gamepad button", findSchema(t, decodeJSON(t, tools["input_state"].OutputSchema), "gamepads", "items", "buttons", "items")},
	} {
		expectEnumSchema(t, property.name, property.got, keyNames)
	}

	heldW := []any{map[string]any{"key": "KeyW", "agent": true}}
	sent := callTool(t, session, h, "input_send", map[string]any{"steps": []any{map[string]any{"do": "key_down", "key": "KeyW"}}})
	if sent.IsError {
		t.Fatalf("input_send answered the error %+v", *sent.Content[0].(*sdk.TextContent))
	}
	if got := decodeJSON(t, sent.StructuredContent).(map[string]any)["keys"]; !reflect.DeepEqual(got, heldW) {
		t.Errorf("input_send answered the keys %v, want %v", got, heldW)
	}
	state := callTool(t, session, h, "input_state", map[string]any{})
	if got := decodeJSON(t, state.StructuredContent).(map[string]any)["keys"]; state.IsError || !reflect.DeepEqual(got, heldW) {
		t.Errorf("input_state answered the keys %v, an error %v, want %v", got, state.IsError, heldW)
	}
	if refused := callTool(t, session, h, "input_send", map[string]any{"steps": []any{map[string]any{"do": "key_up", "key": "W"}}}); !refused.IsError {
		t.Errorf("input_send accepted the key W, which no Key is named")
	}
}

// Through the broker, a gamepad axis crosses as its name: input_send's steps
// and input_state's and input_send's answers render it as a string of every
// axis's name, a step naming an axis and a button by their names moves and
// presses the agent's gamepad, which the answer gives by those names, and a
// step naming no axis is refused before input is called.
func TestGamepadAxesCrossTheBrokerAsTheirNames(t *testing.T) {
	session, h := connectToBroker(t)
	tools := listTools(t, session)
	var axisNames []any
	for axis := range input.GamepadAxisRightTrigger + 1 {
		axisNames = append(axisNames, axis.String())
	}
	for _, property := range []struct {
		name string
		got  any
	}{
		{"input_send's step's axis", findSchema(t, decodeJSON(t, tools["input_send"].InputSchema), "steps", "items", "axis")},
		{"input_send's gamepad axis", findSchema(t, decodeJSON(t, tools["input_send"].OutputSchema), "gamepads", "items", "axes", "items", "axis")},
		{"input_state's gamepad axis", findSchema(t, decodeJSON(t, tools["input_state"].OutputSchema), "gamepads", "items", "axes", "items", "axis")},
	} {
		expectEnumSchema(t, property.name, property.got, axisNames)
	}

	sent := callTool(t, session, h, "input_send", map[string]any{"steps": []any{
		map[string]any{"do": "gamepad_down", "button": "KeyGamepadEast"},
		map[string]any{"do": "gamepad_axis", "axis": "GamepadAxisRightY", "value": 0.5},
	}})
	if sent.IsError {
		t.Fatalf("input_send answered the error %+v", *sent.Content[0].(*sdk.TextContent))
	}
	gamepads := decodeJSON(t, sent.StructuredContent).(map[string]any)["gamepads"].([]any)
	gamepad := gamepads[0].(map[string]any)
	if want := []any{"KeyGamepadEast", "KeyGamepadCancel"}; len(gamepads) != 1 || gamepad["name"] != "Agent" || !reflect.DeepEqual(gamepad["buttons"], want) {
		t.Errorf("input_send answered the gamepads %v, want Agent's alone holding %v", gamepads, want)
	}
	if want := map[string]any{"axis": "GamepadAxisRightY", "value": 0.5}; !reflect.DeepEqual(gamepad["axes"].([]any)[input.GamepadAxisRightY], want) {
		t.Errorf("input_send answered the axes %v, want %v among them", gamepad["axes"], want)
	}
	if refused := callTool(t, session, h, "input_send", map[string]any{"steps": []any{map[string]any{"do": "gamepad_axis", "axis": "RightY"}}}); !refused.IsError {
		t.Errorf("input_send accepted the axis RightY, which no GamepadAxis is named")
	}
}
