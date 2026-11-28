package common

import (
	"strconv"
	"testing"
)

type slotID int

// TestIDForms measures what an ID costs for each of 1000 list items declared in
// one frame.
func TestIDForms(t *testing.T) {
	const count = 1000
	strings := make([]string, 0, count)
	structs := make([]ID, 0, count)
	boxed := make([]any, 0, count)
	typed := make([]any, 0, count)
	var arenas Arenas

	forms := []struct {
		name    string
		declare func()
	}{
		{`string, as v1: "slot:" + strconv.Itoa(i)`, func() {
			strings = strings[:0]
			for i := range count {
				strings = append(strings, "slot:"+strconv.Itoa(i))
			}
		}},
		{`struct: ID{Name: "slot", Index: i}`, func() {
			structs = structs[:0]
			for i := range count {
				structs = append(structs, ID{Name: "slot", Index: i})
			}
		}},
		{`game's own type, boxed: any(slotID(i))`, func() {
			boxed = boxed[:0]
			for i := range count {
				boxed = append(boxed, slotID(i))
			}
		}},
		{`game's own type, kept in a typed arena`, func() {
			arenas.Reset()
			typed = typed[:0]
			for i := range count {
				typed = append(typed, arenas.Put(slotID(i)))
			}
		}},
	}
	for _, form := range forms {
		form.declare()
		t.Logf("%-45s %5.0f allocations for %d items", form.name, testing.AllocsPerRun(20, form.declare), count)
	}
}
