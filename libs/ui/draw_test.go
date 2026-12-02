package ui_test

import (
	"maps"
	"reflect"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// draw answers what drawing tree draws, in its order.
func draw(tree *tree) []drawingNote {
	var notes []drawingNote
	tree.Draw(measurer{}, func(ui.DrawnElement[measurer, material]) (drawer, bool) { return drawer{notes: &notes}, true })
	return notes
}

// layOutAndDraw answers what drawing tree draws once it is laid out.
func layOutAndDraw(tree *tree) []drawingNote {
	tree.LayOut(screen, measurer{})
	return draw(tree)
}

// expectPicturesDrawn fails t unless notes are of the pictures called names, in their
// order.
func expectPicturesDrawn(t *testing.T, notes []drawingNote, names ...string) {
	t.Helper()
	var drawnNames []string
	for _, note := range notes {
		drawnNames = append(drawnNames, note.params.(pictureParams).name)
	}
	if !slices.Equal(drawnNames, names) {
		t.Errorf("drew %v, want %v", drawnNames, names)
	}
}

// declareNamed declares an element that shows a picture called name.
func declareNamed(tree *tree, name string) element {
	return tree.Visual(pictureVisual{}, pictureParams{name: name, width: 10, height: 10})
}

func TestDrawTellsAVisualItsParamsAndTheElementsBoxes(t *testing.T) {
	tree := newTree()
	params := pictureParams{name: "picture", width: 40, height: 20}
	tree.Add(7, tree.Visual(pictureVisual{}, params).Left(5).Padding(1, 2, 3, 4).
		Material(material{name: "picture"}).TextMaterial(material{name: "text"}))
	tree.SetPixelsPerUnit(2)
	tree.LayOut(m.Rect{X: 100, Y: 200, Width: 800, Height: 600}, measurer{})

	var notes []drawingNote
	tree.Draw(measurer{name: "drawing"}, func(ui.DrawnElement[measurer, material]) (drawer, bool) {
		return drawer{notes: &notes}, true
	})

	if len(notes) != 1 || notes[0].params != params {
		t.Fatalf("drew %+v, want the one picture", notes)
	}
	want := ui.DrawnElement[measurer, material]{
		Box:          m.Rect{X: 105, Y: 200, Width: 46, Height: 24},
		ContentBox:   m.Rect{X: 109, Y: 201, Width: 40, Height: 20},
		Layer:        7,
		Measurer:     measurer{name: "drawing"},
		Material:     material{name: "picture"},
		TextMaterial: material{name: "text"},
		// A thousandth of a pixel over the content box, of two to a unit.
		MeasuredWidth: 40.0005,
	}
	if got := notes[0].element; !reflect.DeepEqual(got, want) {
		t.Errorf("drew %+v, want %+v", got, want)
	}
}

func TestAContentBoxIsInsideTheFinalPaddingAndNeverBelowZero(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		declareNamed(tree, "relative").Width(100).Height(50).PaddingRel(0.1),
		declareNamed(tree, "narrow").Width(6).Height(10).Padding(0, 4),
	)
	tree.LayOut(screen, measurer{})

	notes := draw(tree)

	if got, want := notes[0].element.ContentBox, (m.Rect{X: 10, Y: 5, Width: 80, Height: 40}); got != want {
		t.Errorf("the content box in relative padding is %+v, want %+v", got, want)
	}
	if got, want := notes[1].element.ContentBox, (m.Rect{X: 4, Width: 0, Height: 10}); got != want {
		t.Errorf("the content box of an element narrower than its padding is %+v, want %+v", got, want)
	}
}

func TestAMaterialCoversWhatIsInsideTheElementItIsSetOn(t *testing.T) {
	red := material{name: "red"}
	blue := material{name: "blue"}
	tree := newTree()
	parent := tree.Overlay()
	tree.Add(0,
		declareNamed(tree, "outside"),
		parent.Material(red).TextMaterial(blue).Children(
			tree.Horizontal(tree.Vertical(declareNamed(tree, "deep"))),
			ui.WithFloating(declareNamed(tree, "anchor").Material(blue), declareNamed(tree, "floating").Layer(1)),
			// The zero one is set as any other is.
			declareNamed(tree, "freed").Material(material{}).TextMaterial(red),
		),
	)
	tree.LayOut(screen, measurer{})

	expectMaterials(t, tree, map[string][2]material{
		"outside":  {},
		"deep":     {red, blue},
		"anchor":   {blue, blue},
		"floating": {blue, blue},
		"freed":    {{}, red},
	})

	// What an earlier layout found is not taken for what was set.
	parent.Material(blue)
	tree.LayOut(screen, measurer{})

	expectMaterials(t, tree, map[string][2]material{
		"outside":  {},
		"deep":     {blue, blue},
		"anchor":   {blue, blue},
		"floating": {blue, blue},
		"freed":    {{}, red},
	})
}

// expectMaterials fails t unless drawing tree paints the picture of each name by the
// material and the text material want gives it.
func expectMaterials(t *testing.T, tree *tree, want map[string][2]material) {
	t.Helper()
	got := map[string][2]material{}
	for _, note := range draw(tree) {
		got[note.params.(pictureParams).name] = [2]material{note.element.Material, note.element.TextMaterial}
	}
	if !maps.Equal(got, want) {
		t.Errorf("the pictures are painted by %v, want %v", got, want)
	}
}

func TestDrawGoesByLayerAndThenInTheOrderOfTheTree(t *testing.T) {
	tree := newTree()
	tree.Add(5,
		declareNamed(tree, "first").Children(
			declareNamed(tree, "lowered").Layer(-1),
			declareNamed(tree, "child"),
			declareNamed(tree, "lifted").Layer(1),
		),
		// With no visual it draws nothing, and what it holds still draws.
		tree.Overlay(declareNamed(tree, "last")),
	)
	tree.LayOut(screen, measurer{})

	expectPicturesDrawn(t, draw(tree), "lowered", "first", "child", "last", "lifted")
}

func TestDrawTellsWhereAnElementComesAmongThoseDrawnAsInspectDoes(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareNamed(tree, "above").Layer(2),
		tree.NewElement(),
		declareNamed(tree, "below"),
	))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil).Elements

	notes := draw(tree)

	// The root, the container with nothing to draw and what lies below come first.
	if len(notes) != 2 || notes[0].params.(pictureParams).name != "below" || notes[0].element.DrawOrder != 2 || notes[1].element.DrawOrder != 3 {
		t.Fatalf("drew %+v, want the one below third and the one above last", notes)
	}
	if inspected[3].DrawOrder != 2 || inspected[1].DrawOrder != 3 {
		t.Errorf("Inspect has them at %d and %d", inspected[3].DrawOrder, inspected[1].DrawOrder)
	}
}

func TestDrawTellsTheClipOfWhatSticksOutAndDrawsNothingCutToNothing(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(2)
	tree.Add(0, tree.Overlay(
		declareNamed(tree, "cut").Left(15),
		tree.Overlay(declareNamed(tree, "cut to nothing")).Left(30),
	).Width(20).Height(20))
	tree.LayOut(m.Rect{X: 100, Width: 800, Height: 600}, measurer{})

	notes := draw(tree)

	expectPicturesDrawn(t, notes, "cut")
	if clip, _ := notes[0].element.Clip.Get(); clip != (m.Rect{X: 100, Width: 20, Height: 20}) {
		t.Errorf("the clip is %+v, want the box that holds it, in units", clip)
	}
}

func TestAnElementOutOfSightIsNotDrawnNotEvenPastItsBoxAndInspectSaysSo(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareNamed(tree, "partly in sight").Left(15),
		declareNamed(tree, "touching").Left(20),
		declareNamed(tree, "out of sight").Left(21),
		tree.Overlay(declareNamed(tree, "cut to nothing")).Top(30),
	).Width(20).Height(20))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil).Elements

	notes := draw(tree)

	// What a visual draws past its box is drawn only where its visual is asked to draw, so one
	// out of sight draws nothing even where its art would reach into its clip.
	expectPicturesDrawn(t, notes, "partly in sight", "touching")
	for index, want := range []bool{false, false, false, true, true, true} {
		if inspected[index].IsOutOfSight != want {
			t.Errorf("element %d is out of sight %v, want %v:\n%s", index, inspected[index].IsOutOfSight, want, inspected[index])
		}
	}
	if text := inspected[3].String(); !strings.Contains(text, ", out of sight") {
		t.Errorf("the element out of sight is written as %q, which does not say so", text)
	}
}

func TestDrawLeavesOutWhatPlaceRefuses(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "drawn"))
	tree.Add(1, declareNamed(tree, "refused"))
	tree.LayOut(screen, measurer{})

	var notes []drawingNote
	tree.Draw(measurer{}, func(element ui.DrawnElement[measurer, material]) (drawer, bool) {
		return drawer{notes: &notes}, element.Layer == 0
	})

	expectPicturesDrawn(t, notes, "drawn")
}

func TestAChildItsGridHasNoCellForIsNotDrawn(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareNamed(tree, "in a cell"),
		declareNamed(tree, "past the last"),
	).Columns(1).Rows(1))
	tree.LayOut(screen, measurer{})

	expectPicturesDrawn(t, draw(tree), "in a cell")
}

func TestTheVisualLayersAreThoseOfElementsWithAVisualEachOnceLowestFirst(t *testing.T) {
	tree := newTree()
	tree.Add(3, tree.Overlay(
		declareNamed(tree, "lifted").Layer(6),
		declareNamed(tree, "lifted as far").Layer(6),
		declareNamed(tree, "lowered").Layer(-10),
		// Cut to nothing, it would draw on its layer once it is in sight again.
		tree.Overlay(declareNamed(tree, "cut to nothing").Layer(8)).Left(100),
	).Width(20).Height(20))
	tree.LayOut(screen, measurer{})

	// What is there already stays, and is no layer of the tree's.
	want := []int32{-7, -7, 9, 11}
	if got := tree.AppendVisualLayers([]int32{-7}); !slices.Equal(got, want) {
		t.Errorf("appending gave %v, want %v", got, want)
	}
}

func TestATreeWhoseDeclarationEndedIsDrawnAndAskedAboutAndItsElementsPanic(t *testing.T) {
	tree := newTree()
	kept := declareNamed(tree, "kept").ID(1)
	tree.Add(0, kept)
	tree.LayOut(screen, measurer{})

	tree.EndDeclaration()

	expectPanic(t, "EndDeclaration", func() { kept.Width(5) })
	expectPanic(t, "has ended", func() { tree.NewElement() })
	expectPanic(t, "has ended", func() { tree.Add(0, element{}) })
	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
	expectPicturesDrawn(t, draw(tree), "kept")

	tree.Reset()

	expectPanic(t, "EndDeclaration", func() { kept.Width(5) })
	tree.Add(0, declareNamed(tree, "anew"))
	tree.LayOut(screen, measurer{})
	expectPicturesDrawn(t, draw(tree), "anew")
}
