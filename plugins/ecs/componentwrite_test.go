package ecs

import (
	"strings"
	"testing"
	"unsafe"
)

// A value is refused naming the path of every member that names no field,
// within an array's elements too, and every element past an array's length,
// rather than skipped as a load skips them.
func TestAStagedWriteNamesEveryFieldItDoesNotHave(t *testing.T) {
	info := makeComponentInfo[squad](0, "squad")
	_, err := stageComponentWrite(info, nil, map[string]any{
		"Members": []any{map[string]any{"Rank": 1, "Badge": 2}, map[string]any{}, map[string]any{}},
		"Leader":  1,
	})
	want := "it has no field Leader, Members[].Badge, Members[2]; its fields are"
	if err == nil || !strings.HasPrefix(err.Error(), want) {
		t.Fatalf("staging answered %v, want %q", err, want)
	}

	current := squad{Members: [2]member{{Rank: 3, secret: 7}}}
	write, err := stageComponentWrite(info, unsafe.Slice((*byte)(unsafe.Pointer(&current)), unsafe.Sizeof(current)),
		map[string]any{"Members": []any{map[string]any{"Rank": 4}}})
	if err != nil {
		t.Fatal(err)
	}
	if got := *(*squad)(unsafe.Pointer(unsafe.SliceData(write.value))); write.outcome != componentOutcomeChanged || got != (squad{Members: [2]member{{Rank: 4, secret: 7}}}) {
		t.Fatalf("staging answered %+v %s, want the rank set, the secret kept, and changed", got, write.outcome)
	}
}
