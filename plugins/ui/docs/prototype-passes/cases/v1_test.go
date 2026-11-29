package cases

import (
	"fmt"
	"testing"

	"passes/engine"

	"github.com/dvoyni/cog/libs/m"
)

type expect struct {
	e    *Element
	want m.Rect
}

func r(x, y, w, h float32) m.Rect { return m.Rect{X: x, Y: y, Width: w, Height: h} }

type old struct {
	name   string
	screen m.Vec2
	build  func(t *Tree) []expect
}

// ratio is a visual of that size keeping its ratio, as v1's tests made one.
func ratio(t *Tree, w, h float32) *Element { return box(t, w, h).PreserveAspectRatio() }

// v1 is v1's telling layout tests in v2's calls, with v1's expected
// rectangles.
var v1 = []old{
	{"pivots", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		child := box(t, 20, 10).Left(90)
		root := t.Overlay(child).Width(100).Height(80).Left(20).Top(30).PivotLeft(10).PivotTop(5)
		t.Add(root)
		return []expect{{root, r(10, 25, 100, 80)}, {child, r(100, 25, 20, 10)}}
	}},
	{"horizontal stretch 1:3", m.Vec2{X: 100, Y: 20}, func(t *Tree) []expect {
		a, b := box(t, 10, 10).StretchX(1), box(t, 10, 10).StretchX(3)
		t.Add(t.Horizontal(a, b).Width(100).Height(20).ChildrenAlignmentY(engine.AlignCenter))
		return []expect{{a, r(0, 5, 30, 10)}, {b, r(30, 5, 70, 10)}}
	}},
	{"padding, relative gap, cross stretch", m.Vec2{X: 100, Y: 40}, func(t *Tree) []expect {
		a, b := ratio(t, 10, 10), ratio(t, 10, 10)
		t.Add(t.Horizontal(a, b).Width(100).Height(40).Padding(5, 10).GapRelX(0.1).ChildrenAlignmentY(engine.AlignStretch))
		return []expect{{a, r(10, 5, 30, 30)}, {b, r(48, 5, 30, 30)}}
	}},
	{"stretched cross keeps ratio, horizontal", m.Vec2{X: 200, Y: 30}, func(t *Tree) []expect {
		a := ratio(t, 40, 20)
		t.Add(t.Horizontal(a).Width(200).Height(30).ChildrenAlignmentY(engine.AlignStretch))
		return []expect{{a, r(0, 0, 60, 30)}}
	}},
	{"stretched cross keeps ratio, vertical", m.Vec2{X: 30, Y: 200}, func(t *Tree) []expect {
		a := ratio(t, 40, 20)
		t.Add(t.Vertical(a).Width(30).Height(200).ChildrenAlignmentX(engine.AlignStretch))
		return []expect{{a, r(0, 0, 30, 15)}}
	}},
	{"stretch in a content-sized row", m.Vec2{X: 200, Y: 100}, func(t *Tree) []expect {
		a := ratio(t, 40, 20)
		t.Add(t.Horizontal(a).ChildrenAlignmentY(engine.AlignStretch))
		return []expect{{a, r(0, 0, 40, 20)}}
	}},
	{"stretch without ratio", m.Vec2{X: 200, Y: 30}, func(t *Tree) []expect {
		a := box(t, 40, 20)
		t.Add(t.Horizontal(a).Width(200).Height(30).ChildrenAlignmentY(engine.AlignStretch))
		return []expect{{a, r(0, 0, 40, 30)}}
	}},
	{"stretch keeps a set width", m.Vec2{X: 200, Y: 30}, func(t *Tree) []expect {
		a := ratio(t, 40, 20).Width(25)
		t.Add(t.Horizontal(a).Width(200).Height(30).ChildrenAlignmentY(engine.AlignStretch))
		return []expect{{a, r(0, 0, 25, 30)}}
	}},
	{"relative height, row's height from siblings", m.Vec2{X: 800, Y: 600}, func(t *Tree) []expect {
		icon, text := ratio(t, 40, 20).HeightRel(1), box(t, 300, 23)
		row := t.Horizontal(icon, text).GapX(8)
		t.Add(row)
		return []expect{{row, r(0, 0, 354, 23)}, {icon, r(0, 0, 46, 23)}, {text, r(54, 0, 300, 23)}}
	}},
	{"relative width, column's width from siblings", m.Vec2{X: 800, Y: 600}, func(t *Tree) []expect {
		icon, text := ratio(t, 20, 40).WidthRel(1), box(t, 23, 300)
		column := t.Vertical(icon, text).GapY(8)
		t.Add(column)
		return []expect{{column, r(0, 0, 23, 354)}, {icon, r(0, 0, 23, 46)}, {text, r(0, 54, 23, 300)}}
	}},
	{"relative height against the row's own", m.Vec2{X: 800, Y: 600}, func(t *Tree) []expect {
		icon := ratio(t, 40, 20).HeightRel(1)
		row := t.Horizontal(icon).Height(50).Padding(5, 4)
		t.Add(row)
		return []expect{{row, r(0, 0, 88, 50)}, {icon, r(4, 5, 80, 40)}}
	}},
	{"Fill inside padding, and ignoring layout", m.Vec2{X: 100, Y: 40}, func(t *Tree) []expect {
		inside, over := panel(t).Fill(), panel(t).Fill().IgnoreLayout()
		t.Add(t.Overlay(inside, over).Width(100).Height(40).Padding(5, 10))
		return []expect{{inside, r(10, 5, 80, 30)}, {over, r(0, 0, 100, 40)}}
	}},
	{"negative gap", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		a, b := box(t, 10, 10), box(t, 10, 10)
		row := t.Horizontal(a, b).GapX(-2)
		t.Add(row)
		return []expect{{row, r(0, 0, 18, 10)}, {b, r(8, 0, 10, 10)}}
	}},
	{"padding around a visual", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		a := box(t, 20, 10).Padding(1, 2, 3, 4)
		t.Add(a)
		return []expect{{a, r(0, 0, 26, 14)}}
	}},
	{"ratio, width set", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e.Width(80) }, r(0, 0, 80, 40))},
	{"ratio, height set", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e.Height(30) }, r(0, 0, 60, 30))},
	{"ratio, relative width", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e.WidthRel(0.5) }, r(0, 0, 100, 50))},
	{"ratio, relative height", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e.HeightRel(0.5) }, r(0, 0, 120, 60))},
	{"ratio, both set", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e.Width(80).Height(30) }, r(0, 0, 80, 30))},
	{"ratio, neither set", m.Vec2{X: 200, Y: 120}, one(func(e *Element) *Element { return e }, r(0, 0, 40, 20))},
	{"button layers fill past padding", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		back := panel(t).Fill().IgnoreLayout()
		caption := box(t, 20, 10).Fill().IgnoreLayout().Padding(8, 16)
		t.Add(t.Vertical(back, caption).Width(100).Height(40))
		return []expect{{back, r(0, 0, 100, 40)}, {caption, r(0, 0, 100, 40)}}
	}},
	{"parent sized from pixel edges", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		child := box(t, 20, 10).Left(5).Right(7).Top(3).Bottom(4)
		parent := t.Overlay(child)
		t.Add(parent)
		return []expect{{parent, r(0, 0, 32, 17)}, {child, r(5, 3, 20, 10)}}
	}},
	{"negative edges", m.Vec2{X: 100, Y: 80}, func(t *Tree) []expect {
		child := panel(t).Left(-10).Right(-20).Top(-5).Bottom(-15)
		t.Add(t.Overlay(child).Width(100).Height(80))
		return []expect{{child, r(-10, -5, 130, 100)}}
	}},
	{"a Fill background in a content-sized parent", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		back := box(t, 100, 50).Fill()
		parent := t.Overlay(back, box(t, 20, 10))
		t.Add(parent)
		return []expect{{parent, r(0, 0, 20, 10)}, {back, r(0, 0, 20, 10)}}
	}},
	{"a background of a relative size in a content-sized parent", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		back := box(t, 100, 50).LeftRel(0).WidthRel(1).TopRel(0).HeightRel(1)
		parent := t.Overlay(back, box(t, 20, 10))
		t.Add(parent)
		return []expect{{parent, r(0, 0, 20, 10)}, {back, r(0, 0, 20, 10)}}
	}},
	{"Measure of a relative, capped root", m.Vec2{X: 600, Y: 400}, func(t *Tree) []expect {
		root := t.Vertical(t.New().Width(50).Height(30)).WidthRel(0.5).MinWidth(200).MaxWidth(400).Padding(10)
		t.Add(root)
		return []expect{{root, r(0, 0, 300, 50)}}
	}},
	{"square grid", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		cells := []*Element{box(t, 10, 10), box(t, 10, 10), box(t, 10, 10), box(t, 10, 10), box(t, 10, 10)}
		t.Add(t.Grid(cells...))
		return []expect{{cells[2], r(20, 0, 10, 10)}, {cells[3], r(0, 10, 10, 10)}, {cells[4], r(10, 10, 10, 10)}}
	}},
	{"grid tracks from their content", m.Vec2{X: 100, Y: 100}, func(t *Tree) []expect {
		cells := []*Element{box(t, 10, 5), box(t, 20, 7), box(t, 30, 11), box(t, 15, 13)}
		grid := t.Grid(cells...).Columns(2).Rows(2).GapX(2).GapY(2).
			ChildrenAlignmentX(engine.AlignStretch).ChildrenAlignmentY(engine.AlignStretch)
		t.Add(grid)
		return []expect{{grid, r(0, 0, 52, 22)}, {cells[0], r(0, 0, 30, 7)}, {cells[3], r(32, 9, 20, 13)}}
	}},
	{"grid with room to spare", m.Vec2{X: 100, Y: 60}, func(t *Tree) []expect {
		cells := []*Element{box(t, 10, 5), box(t, 20, 7), box(t, 30, 11), box(t, 15, 13)}
		t.Add(t.Grid(cells...).Columns(2).Rows(2).GapX(2).GapY(2).Width(100).Height(60).
			ChildrenAlignmentX(engine.AlignCenter).ChildrenAlignmentY(engine.AlignCenter))
		return []expect{{cells[0], r(22, 10.5, 10, 5)}, {cells[3], r(70.5, 37.5, 15, 13)}}
	}},
	{"stay on screen, past the right", m.Vec2{X: 100, Y: 50}, one(func(e *Element) *Element { return e.Left(90).StayOnScreen() }, r(60, 0, 40, 20))},
	{"stay on screen, past the bottom", m.Vec2{X: 100, Y: 50}, one(func(e *Element) *Element { return e.Top(95).StayOnScreen() }, r(0, 30, 40, 20))},
	{"stay on screen, larger than it", m.Vec2{X: 100, Y: 50}, one(func(e *Element) *Element {
		return e.Left(30).Top(10).Width(160).Height(80).StayOnScreen()
	}, r(0, 0, 160, 80))},
	{"stay on screen takes descendants", m.Vec2{X: 100, Y: 50}, func(t *Tree) []expect {
		child := box(t, 10, 10).Left(5).Top(5)
		root := t.Overlay(child).Left(-30).Width(40).Height(20).StayOnScreen()
		t.Add(root)
		return []expect{{root, r(0, 0, 40, 20)}, {child, r(5, 5, 10, 10)}}
	}},
	{"pixel edges size an overlay, relative ones do not", m.Vec2{X: 200, Y: 100}, func(t *Tree) []expect {
		pinned := box(t, 40, 20).Left(0).Right(0).Top(0).Bottom(0)
		a, b := t.Overlay(pinned), t.Overlay(box(t, 40, 20).Fill())
		t.Add(t.Horizontal(a, b))
		return []expect{{pinned, r(0, 0, 40, 20)}, {b, r(40, 0, 0, 0)}}
	}},
	{"ignoring layout ignores padding", m.Vec2{X: 200, Y: 100}, func(t *Tree) []expect {
		pinned := box(t, 10, 10).Left(0).Top(0).IgnoreLayout()
		t.Add(t.Vertical(box(t, 40, 20), pinned).Padding(8).Left(0).Top(0))
		return []expect{{pinned, r(0, 0, 10, 10)}}
	}},
	{"a floating element, anchor stretched", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		anchor, floating := box(t, 30, 10), box(t, 60, 40).TopRel(1)
		t.Add(t.Horizontal(engine.WithFloating(anchor, floating)).ChildrenAlignmentY(engine.AlignStretch).
			Width(100).Height(50).Left(0).Top(0))
		return []expect{{anchor, r(0, 0, 30, 50)}, {floating, r(0, 50, 60, 40)}}
	}},
	{"a floating element, anchor keeps its ratio", m.Vec2{X: 600, Y: 600}, func(t *Tree) []expect {
		plain, anchor := ratio(t, 512, 512), ratio(t, 512, 512)
		t.Add(t.Horizontal(plain, engine.WithFloating(anchor, box(t, 300, 100).TopRel(1))).
			ChildrenAlignmentY(engine.AlignStretch).Width(500).Height(40).Left(0).Top(0))
		return []expect{{plain, r(0, 0, 40, 40)}, {anchor, r(40, 0, 40, 40)}}
	}},
	{"a floating element on a row", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		a, b, floating := box(t, 20, 10), box(t, 20, 10), box(t, 60, 40).TopRel(1)
		t.Add(engine.WithFloating(t.Horizontal(a, b).GapX(4), floating).Left(0).Top(0))
		return []expect{{b, r(24, 0, 20, 10)}, {floating, r(0, 10, 60, 40)}}
	}},
	{"baselines through columns", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		small := t.New().Visual(&Fixed{Width: 10, Height: 18, Ascent: 14})
		large := t.New().Visual(&Fixed{Width: 10, Height: 24, Ascent: 19})
		row := t.Horizontal(t.Vertical(small).Padding(2, 0, 0, 0), t.Vertical(large)).
			ChildrenAlignmentY(engine.AlignBaseline)
		t.Add(row)
		return []expect{{small, r(0, 5, 10, 18)}, {large, r(10, 0, 10, 24)}, {row, r(0, 0, 20, 24)}}
	}},
	{"a row grows to hold one baseline", m.Vec2{X: 200, Y: 200}, func(t *Tree) []expect {
		high := t.New().Visual(&Fixed{Width: 10, Height: 20, Ascent: 5})
		low := t.New().Visual(&Fixed{Width: 10, Height: 20, Ascent: 15})
		plain := t.New().Visual(&Picture{Width: 10, Height: 10})
		row := t.Horizontal(high, low, plain).ChildrenAlignmentY(engine.AlignBaseline)
		t.Add(row)
		return []expect{{high, r(0, 10, 10, 20)}, {low, r(10, 0, 10, 20)}, {plain, r(20, 0, 10, 10)}, {row, r(0, 0, 30, 30)}}
	}},
}

func one(set func(e *Element) *Element, want m.Rect) func(t *Tree) []expect {
	return func(t *Tree) []expect {
		e := set(ratio(t, 40, 20))
		t.Add(e)
		return []expect{{e, want}}
	}
}

// TestV1 runs v1's telling layout tests and says where the rectangles differ.
func TestV1(t *testing.T) {
	same, differ := 0, 0
	for _, each := range v1 {
		tree := &Tree{Measure: &Measurer{}}
		wants := each.build(tree)
		tree.Layout(each.screen)
		var got string
		for i, w := range wants {
			if rect := tree.Rect(w.e); rect != w.want {
				got += fmt.Sprintf(" [#%d v1 %v, here %v]", i, w.want, rect)
			}
		}
		if got == "" {
			same++
			continue
		}
		differ++
		fmt.Printf("differs  %s:%s\n", each.name, got)
	}
	fmt.Printf("%d as v1, %d differ\n", same, differ)

	// v1's pixel snapping: every edge on a whole device pixel at 1.5.
	tree := &Tree{Measure: &Measurer{}, Scale: 1.5}
	child := panel(tree).Top(10).Width(10).Height(20)
	root := tree.Overlay(child).LeftRel(0.5).TopRel(0.5).PivotLeftRel(0.5).PivotTopRel(0.5).Width(41).Height(41)
	tree.Add(root)
	tree.Layout(m.Vec2{X: 100, Y: 100})
	for _, e := range []*Element{root, child} {
		got := tree.Rect(e)
		fmt.Printf("scale 1.5, in device pixels: %v %v %v %v\n", got.X*1.5, got.Y*1.5, got.Width*1.5, got.Height*1.5)
	}
}
