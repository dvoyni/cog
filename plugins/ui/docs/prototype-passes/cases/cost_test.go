package cases

import (
	"fmt"
	"testing"

	"passes/engine"

	"github.com/dvoyni/cog/libs/m"
)

// screenOf is a screen like the declaring prototype's: a header, a list of
// rows with an icon, a wrapping name and a count, and a tooltip on one row.
// The visuals are made once, as a game's params would be, so what is measured
// is declaring and layout alone.
type screenOf struct {
	icon    Picture
	title   Text
	names   []Text
	count   Text
	tip     Text
	panel   Panel
	rows    []*Element
	measure Measurer
}

func newScreen(items int) *screenOf {
	s := &screenOf{
		icon:  Picture{Width: 32, Height: 32},
		title: Text{String: "Inventory"},
		count: Text{String: "x 12"},
		tip:   Text{String: Words(120), Wrap: true},
		rows:  make([]*Element, 0, items),
	}
	for i := range items {
		s.names = append(s.names, Text{String: Words(10 + i%40), Wrap: true})
	}
	return s
}

func (s *screenOf) declare(t *Tree) {
	t.Reset()
	s.rows = s.rows[:0]
	for i := range s.names {
		row := t.Horizontal(
			t.New().Visual(&s.icon).PreserveAspectRatio().ShrinkX(0),
			t.New().Visual(&s.names[i]),
			t.New().Visual(&s.count),
		).GapX(8).Padding(4).ChildrenAlignmentY(engine.AlignCenter)
		if i == 3 {
			engine.WithFloating(row, t.Vertical(t.New().Visual(&s.tip)).Padding(6).MaxWidth(220).TopRel(1))
		}
		s.rows = append(s.rows, row)
	}
	list := t.Vertical(s.rows...).GapY(2).ChildrenAlignmentX(engine.AlignStretch)
	header := t.Horizontal(t.New().Visual(&s.title), t.Spacer(), t.New().Visual(&s.panel).Width(24).Height(24))
	t.Add(t.Vertical(header, list).MaxWidth(300).ChildrenAlignmentX(engine.AlignStretch).Padding(8).Left(10).Top(10))
}

var screenSize = m.Vec2{X: 1280, Y: 720}

func BenchmarkFrame(b *testing.B) {
	for _, items := range []int{10, 100, 1000} {
		s := newScreen(items)
		t := &Tree{Measure: &s.measure}
		s.declare(t)
		t.Layout(screenSize)
		b.Run(fmt.Sprintf("declare-%d", items), func(b *testing.B) {
			b.ReportAllocs()
			for b.Loop() {
				s.declare(t)
			}
		})
		b.Run(fmt.Sprintf("layout-%d", items), func(b *testing.B) {
			b.ReportAllocs()
			for b.Loop() {
				t.Layout(screenSize)
			}
		})
	}
}

// BenchmarkGrid is v1's layout benchmark's tree: a grid of 100 columns.
func BenchmarkGrid(b *testing.B) {
	for _, count := range []int{1000, 10000} {
		b.Run(fmt.Sprint(count), func(b *testing.B) {
			t := &Tree{Measure: &Measurer{}}
			visual := &Fixed{Width: 10, Height: 10}
			cells := make([]*Element, count)
			for i := range cells {
				cells[i] = t.New().Visual(visual)
			}
			t.Add(t.Grid(cells...).Width(1000).Height(1000).Columns(100))
			t.Layout(m.Vec2{X: 1000, Y: 1000})
			b.ReportAllocs()
			for b.Loop() {
				t.Layout(m.Vec2{X: 1000, Y: 1000})
			}
		})
	}
}

// TestCost counts a steady frame's allocations and its calls into visuals.
func TestCost(t *testing.T) {
	for _, items := range []int{10, 100} {
		s := newScreen(items)
		tree := &Tree{Measure: &s.measure}
		frame := func() {
			s.declare(tree)
			tree.Layout(screenSize)
		}
		frame()
		s.measure.Calls = 0
		frame()
		calls := s.measure.Calls
		fmt.Printf("%d items: %d elements, %d calls into visuals, %.0f allocations a steady frame\n",
			items, tree.Count(), calls, testing.AllocsPerRun(100, frame))

		// Laying the same tree out again must land the same.
		before := tree.Rect(s.rows[0])
		last := tree.Rect(s.rows[items-1])
		tree.Layout(screenSize)
		if tree.Rect(s.rows[0]) != before || tree.Rect(s.rows[items-1]) != last {
			t.Errorf("laying out twice moved a row")
		}
	}
}
