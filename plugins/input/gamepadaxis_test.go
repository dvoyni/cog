package input_test

import (
	"encoding/json"
	"reflect"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

// Each GamepadAxis prints as its constant's name, is that name in JSON and
// parses back from it, and TextValues answers those names in order; the value
// past the last prints as no name and is no text, and a name no axis has
// parses as nothing.
func TestEveryGamepadAxisRoundTripsThroughItsName(t *testing.T) {
	names := []string{"GamepadAxisLeftX", "GamepadAxisLeftY", "GamepadAxisRightX", "GamepadAxisRightY", "GamepadAxisLeftTrigger", "GamepadAxisRightTrigger"}
	for index, name := range names {
		axis := input.GamepadAxis(index)
		if got := axis.String(); got != name {
			t.Errorf("GamepadAxis(%d) prints as %q, want %q", index, got, name)
		}
		encoded, err := json.Marshal(axis)
		if err != nil || string(encoded) != `"`+name+`"` {
			t.Errorf("GamepadAxis(%d) is %s, %v in JSON, want %q", index, encoded, err, name)
		}
		var decoded input.GamepadAxis
		if err := json.Unmarshal(encoded, &decoded); err != nil || decoded != axis {
			t.Errorf("%s decodes as %v, %v, want %v", encoded, decoded, err, axis)
		}
	}
	if values, otherPattern := input.GamepadAxisLeftX.TextValues(); !reflect.DeepEqual(values, names) || otherPattern != "" {
		t.Errorf("TextValues answers %q and the pattern %q, want %q and none", values, otherPattern, names)
	}
	beyond := input.GamepadAxis(len(names))
	if got := beyond.String(); got != "GamepadAxis(6)" {
		t.Errorf("the axis past the last prints as %q, want GamepadAxis(6)", got)
	}
	if encoded, err := json.Marshal(beyond); err == nil {
		t.Errorf("the axis past the last is %s in JSON, want an error", encoded)
	}
	var decoded input.GamepadAxis
	for _, text := range []string{`"GamepadAxis(6)"`, `"LeftX"`} {
		if err := json.Unmarshal([]byte(text), &decoded); err == nil {
			t.Errorf("%s decodes as %v, want an error", text, decoded)
		}
	}
}
