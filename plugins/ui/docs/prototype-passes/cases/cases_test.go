package cases

import (
	"fmt"
	"testing"

	"passes/engine"

	"github.com/dvoyni/cog/libs/m"
)

var rules = map[string]engine.ShortfallRule{
	"by weight": engine.ShortfallByWeight, "by room": engine.ShortfallByRoom,
	"largest first": engine.ShortfallLargestFirst, "wrapping first": engine.ShortfallWrappingFirst,
}

// TestCases prints every case at each of its steps, under the decided rule.
func TestCases(t *testing.T) {
	for _, c := range All {
		for _, step := range c.Steps {
			v := c.Defaults()
			for key, value := range step.Values {
				v[key] = value
			}
			tree := c.Run(v, engine.ShortfallLargestFirst, 1)
			fmt.Printf("%s | %s\n", c.Title, step.Label)
			for _, each := range c.Check(tree, v) {
				mark := "holds "
				if !each.Holds {
					mark = "FAILS "
				}
				fmt.Printf("    %s %s\n", mark, each.Say)
			}
		}
	}
}

// TestIconRule prints the icon list under each split rule.
func TestIconRule(t *testing.T) {
	for _, name := range []string{"largest first", "by weight", "by room", "wrapping first"} {
		for _, maximum := range []float32{300, 140} {
			tree := All[1].Run(Values{"longest": 500, "maximum": maximum}, rules[name], 1)
			fmt.Printf("%-14s list %3g: icon %v, text %v\n", name, maximum, rect(tree, "long icon"), rect(tree, "long text"))
		}
	}
}

// TestSplitRules sets the four rules apart: rows too wide for their room.
func TestSplitRules(t *testing.T) {
	rows := []struct {
		name  string
		room  float32
		build func(tree *Tree) []*Element
	}{
		{"text 500 + text 300 in 400", 400, func(tree *Tree) []*Element {
			return []*Element{wrapped(tree, Words(50)), wrapped(tree, Words(30))}
		}},
		{"picture 200 + caption 100 in 250", 250, func(tree *Tree) []*Element {
			return []*Element{image(tree, 200, 100), wrapped(tree, Words(10))}
		}},
		{"box set to 300 + text 500 in 400", 400, func(tree *Tree) []*Element {
			return []*Element{panel(tree).Width(300).Height(20), wrapped(tree, Words(50))}
		}},
		{"icon 32 + button text 'Save changes' in 120", 120, func(tree *Tree) []*Element {
			return []*Element{image(tree, 32, 32), label(tree, "Save changes")}
		}},
	}
	for _, row := range rows {
		fmt.Println(row.name)
		for _, name := range []string{"by weight", "by room", "largest first", "wrapping first"} {
			tree := &Tree{Measure: &Measurer{}, Shortfall: rules[name]}
			children := row.build(tree)
			tree.Add(tree.Horizontal(children...).Width(row.room))
			tree.Layout(m.Vec2{X: 800, Y: 600})
			fmt.Printf("    %-14s %3g and %3g\n", name, tree.Rect(children[0]).Width, tree.Rect(children[1]).Width)
		}
	}
}
