package handle_test

import (
	"strconv"
	"testing"

	"declaring/common"
	ui "declaring/handle"
)

// coloured is a visual with state of its own, not only params.
type coloured struct{ colour [3]float32 }

func (c *coloured) Describe(common.DurabilityParams) string { return "coloured" }

type colouredValue struct{ colour [3]float32 }

func (colouredValue) Describe(common.DurabilityParams) string { return "coloured" }

var vertical = true

// TestEdges measures the ways a caller can bring an allocation back. They hold
// for the value shape too, which takes the same arguments.
func TestEdges(t *testing.T) {
	var f ui.Frame
	kept := &coloured{}
	gold := 1240
	cases := []struct {
		name    string
		declare func()
	}{
		{"a container called by name", func() {
			f.Add(f.Column(f.Spacer(), f.Spacer()))
		}},
		{"a container picked into a variable, then called", func() {
			container := f.Row
			if vertical {
				container = f.Column
			}
			f.Add(container(f.Spacer(), f.Spacer()))
		}},
		{"a visual with state, passed by value", func() {
			f.Add(f.Visual(colouredValue{colour: [3]float32{float32(gold)}}, common.DurabilityParams{}))
		}},
		{"a visual with state, passed by a kept pointer", func() {
			f.Add(f.Visual(kept, common.DurabilityParams{}))
		}},
		{"a label whose text is formatted each frame", func() {
			f.Add(f.Label(common.LabelParams{Text: strconv.Itoa(gold), Size: 14}))
		}},
	}
	for _, each := range cases {
		declare := func() { f.Reset(); each.declare() }
		declare()
		t.Logf("%-50s %v allocations", each.name, testing.AllocsPerRun(100, declare))
	}
}
