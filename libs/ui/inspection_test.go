package ui_test

import (
	"errors"
	"reflect"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

type inspectedTree = ui.InspectedTree[gameID, material]

type inspectedElement = ui.InspectedElement[gameID, material]

type inspectedDeclaration = ui.InspectedDeclaration[gameID, material]

// findInspected answers the first element with id in inspected, failing t where there
// is none.
func findInspected(t *testing.T, inspected inspectedTree, id gameID) inspectedElement {
	t.Helper()
	for _, element := range inspected.Elements {
		if element.ID == m.Some(id) {
			return element
		}
	}
	t.Fatalf("element %d was not inspected", id)
	return inspectedElement{}
}

// inspectAlone inspects element, with an ID of 1, as the one root of tree, laid out.
func inspectAlone(t *testing.T, tree *tree, element element) inspectedElement {
	t.Helper()
	tree.Add(0, element.ID(1))
	tree.LayOut(screen, measurer{})
	return findInspected(t, tree.Inspect(nil), 1)
}

func TestAnInspectedTreeHoldsItsElementsInTheTreesOrder(t *testing.T) {
	tree := newTree()
	tree.NewElement().ID(99)
	tree.Add(0, tree.Vertical(
		tree.Horizontal(tree.NewElement().ID(3)).ID(2),
		element{},
	).ID(1), tree.NewElement().ID(4))
	tree.LayOut(screen, measurer{})

	type place struct {
		id          m.Maybe[gameID]
		parentIndex int
		depth       int
	}
	var got []place
	for _, inspected := range tree.Inspect(nil).Elements {
		got = append(got, place{inspected.ID, inspected.ParentIndex, inspected.Depth})
	}
	want := []place{
		{m.Some[gameID](1), -1, 0},
		{m.Some[gameID](2), 0, 1},
		{m.Some[gameID](3), 1, 2},
		{m.Maybe[gameID]{}, 0, 1},
		{m.Some[gameID](4), -1, 0},
	}
	if !slices.Equal(got, want) {
		t.Errorf("the elements inspected are %+v, want %+v", got, want)
	}
}

func TestAnInspectedTreeSaysWhatItWasLaidOutOn(t *testing.T) {
	tree := newTree()
	if inspected := tree.Inspect(nil); inspected.Screen != (m.Rect{}) || inspected.PixelsPerUnit != 0 {
		t.Errorf("a tree never laid out says it was laid out on %+v", inspected)
	}
	tree.SetPixelsPerUnit(1.5)
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 100.5, Height: 60}, measurer{})
	inspected := tree.Inspect(nil)

	// 100.5 units are 150.75 pixels.
	if want := (m.Rect{X: 10, Y: 20, Width: 100, Height: 60}); inspected.Screen != want {
		t.Errorf("the screen is %v, want %v", inspected.Screen, want)
	}
	if inspected.PixelsPerUnit != 1.5 || inspected.FloatingPointPosition {
		t.Errorf("it was laid out at %v px/unit, floating %v, want 1.5 and whole pixels",
			inspected.PixelsPerUnit, inspected.FloatingPointPosition)
	}

	tree.SetFloatingPointPosition(true)
	if tree.Inspect(nil).FloatingPointPosition {
		t.Error("the inspection goes by what the next layout will")
	}
	tree.LayOut(screen, measurer{})
	if !tree.Inspect(nil).FloatingPointPosition {
		t.Error("the inspection does not tell floating point positions")
	}
}

func TestAnInspectedElementLiesWhereTheTreeSays(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(1.5)
	declareGateScreen(tree)
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	seen := map[gameID]bool{}
	for _, inspected := range tree.Inspect(nil).Elements {
		id, hasID := inspected.ID.Get()
		if !hasID || seen[id] || !inspected.Active {
			continue
		}
		seen[id] = true
		rect, _ := tree.Rect(id)
		layer, _ := tree.Layer(id)
		drawOrder, _ := tree.DrawOrder(id)
		clip, isCut := tree.Clip(id)
		if inspected.Box != rect || inspected.Layer != layer || inspected.DrawOrder != drawOrder ||
			inspected.Clip.Or(m.Rect{}) != clip || inspected.Clip.Present() != isCut {
			t.Errorf("element %d is inspected as %+v, want it at %v, on layer %d, drawn %d, cut %v to %v",
				id, inspected, rect, layer, drawOrder, isCut, clip)
		}
	}
	if len(seen) < gateRowCount {
		t.Errorf("%d elements were compared, want the rows at least", len(seen))
	}
}

func TestAnInspectedElementHasTheBoxInsideItsPadding(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(2)
	inspected := inspectAlone(t, tree, tree.NewElement().Width(100).Height(50).Padding(1, 2, 3, 4).Left(5))

	if want := (m.Rect{X: 9, Y: 1, Width: 94, Height: 46}); inspected.ContentBox != want {
		t.Errorf("the content box is %v, want %v", inspected.ContentBox, want)
	}
}

func TestAnInspectedElementIsInItsVisualStates(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).State(stateFlagSelected, ui.VisualStateFlagDisabled),
	).State(ui.VisualStateFlagDisabled|ui.VisualStateFlagHovered, 0))
	tree.LayOut(screen, measurer{})

	inspected := findInspected(t, tree.Inspect(nil), 1)
	if want := ui.VisualStateFlagHovered | stateFlagSelected; inspected.VisualStates != want {
		t.Errorf("the element is in the states %b, want %b", inspected.VisualStates, want)
	}
	if added := inspected.Declaration.AddedStates; added != stateFlagSelected {
		t.Errorf("the states added are %b, want %b", added, stateFlagSelected)
	}
	if removed := inspected.Declaration.RemovedStates; removed != ui.VisualStateFlagDisabled {
		t.Errorf("the states removed are %b, want %b", removed, ui.VisualStateFlagDisabled)
	}
}

func TestAnInspectedElementNamesTheTypesOfItsVisualAndParamsAlone(t *testing.T) {
	tree := newTree()
	inspected := inspectAlone(t, tree, tree.Visual(pictureVisual{}, pictureParams{name: "secret", width: 8, height: 8}).
		StateParams(ui.VisualStateFlagHovered, pictureParams{name: "secret"}).
		StateParams(ui.VisualStateFlagDisabled|stateFlagSelected, pictureParams{}))

	declaration := inspected.Declaration
	if declaration.VisualType != "ui_test.pictureVisual" || declaration.ParamsType != "ui_test.pictureParams" {
		t.Errorf("the visual is a %q of %q", declaration.VisualType, declaration.ParamsType)
	}
	wantStates := []ui.VisualStateFlags{ui.VisualStateFlagHovered, ui.VisualStateFlagDisabled | stateFlagSelected}
	if !slices.Equal(declaration.StateParams, wantStates) {
		t.Errorf("params were given for the states %b, want %b", declaration.StateParams, wantStates)
	}
	if text := inspected.String(); strings.Contains(text, "secret") {
		t.Errorf("the element's params are written down:\n%s", text)
	}
}

// expectInactive fails t unless inspected was not laid out, with nothing but its
// declaration.
func expectInactive(t *testing.T, inspected inspectedElement) {
	t.Helper()
	want := inspectedElement{
		ParentIndex: inspected.ParentIndex,
		Depth:       inspected.Depth,
		ID:          inspected.ID,
		Declaration: inspected.Declaration,
	}
	if !reflect.DeepEqual(inspected, want) {
		t.Errorf("element %v is inspected as %+v, want nothing laid out", inspected.ID, inspected)
	}
	if !strings.Contains(inspected.String(), "not laid out") {
		t.Errorf("element %v does not say it was not laid out:\n%s", inspected.ID, inspected)
	}
}

func TestWhatLostItsCellAndWhatLiesInsideItIsNotActive(t *testing.T) {
	tree := newTree()
	grid := tree.Grid(
		tree.NewElement().ID(1).Width(10).Height(10),
		tree.Overlay(tree.NewElement().ID(3).Width(5).Height(5)).ID(2),
	).Columns(1).Rows(2)
	tree.Add(0, grid)
	tree.LayOut(screen, measurer{})
	if !findInspected(t, tree.Inspect(nil), 3).Active {
		t.Error("what lies in a cell is not active")
	}

	grid.Rows(1)
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)
	if !findInspected(t, inspected, 1).Active {
		t.Error("the child that kept its cell is not active")
	}
	expectInactive(t, findInspected(t, inspected, 2))
	expectInactive(t, findInspected(t, inspected, 3))

	grid.Rows(2)
	tree.LayOut(screen, measurer{})
	if !findInspected(t, tree.Inspect(nil), 3).Active {
		t.Error("what has a cell again is not active")
	}
}

func TestAnElementNoLayoutHasReachedIsNotActive(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).Width(10))
	expectInactive(t, findInspected(t, tree.Inspect(nil), 1))

	measured := tree.NewElement().ID(2).Width(10)
	tree.Measure(measured, m.Vec2{X: 100, Y: 100}, measurer{})
	tree.Add(0, measured)
	expectInactive(t, findInspected(t, tree.Inspect(nil), 2))

	tree.LayOut(screen, measurer{})
	tree.Reset()
	tree.Add(0, tree.NewElement().ID(1).Width(10))
	expectInactive(t, findInspected(t, tree.Inspect(nil), 1))
}

// An element that sets nothing has a declaration of nothing, and layout changes none.
func TestNothingIsSetOnAnInspectedElementUnlessItsAuthorSetIt(t *testing.T) {
	tree := newTree()
	inspected := inspectAlone(t, tree, tree.NewElement())

	if want := (inspectedDeclaration{}); !reflect.DeepEqual(inspected.Declaration, want) {
		t.Errorf("the element was declared as %+v, want nothing set", inspected.Declaration)
	}
	if text := inspected.Declaration.String(); text != "" {
		t.Errorf("the element was declared as %q, want nothing", text)
	}
}

func TestWhatIsSetToZeroIsToldFromWhatIsNotSet(t *testing.T) {
	tree := newTree()
	inspected := inspectAlone(t, tree, tree.Grid().
		Width(0).HeightRel(0).PaddingTop(0).GapX(0).Left(0).PivotLeftRel(0).
		StretchX(0).ShrinkY(0).Layer(0).AlignX(ui.AlignStart).ChildrenAlignmentY(ui.AlignStart).Material(material{}))

	exactly := func(value float32) ui.InspectedLength { return ui.InspectedLength{Exact: m.Some(value)} }
	shareOf := func(share float32) ui.InspectedLength { return ui.InspectedLength{Share: m.Some(share)} }
	want := inspectedDeclaration{
		Layout:             ui.LayoutGrid,
		Width:              exactly(0),
		Height:             shareOf(0),
		PaddingTop:         exactly(0),
		GapX:               exactly(0),
		Left:               exactly(0),
		PivotLeft:          shareOf(0),
		StretchX:           m.Some[float32](0),
		ShrinkY:            m.Some[float32](0),
		Layer:              m.Some[int32](0),
		AlignX:             m.Some(ui.AlignStart),
		ChildrenAlignmentY: m.Some(ui.AlignStart),
		Material:           m.Some(material{}),
	}
	if !reflect.DeepEqual(inspected.Declaration, want) {
		t.Errorf("the element was declared as %+v, want %+v", inspected.Declaration, want)
	}
}

func TestAWeightSetToItsDefaultIsSet(t *testing.T) {
	tree := newTree()
	inspected := inspectAlone(t, tree, tree.NewElement().ShrinkX(1))

	if got := inspected.Declaration.ShrinkX; got != m.Some[float32](1) {
		t.Errorf("the shrink weight set to 1 is inspected as %+v", got)
	}
	if got := inspected.Declaration.ShrinkY; got.Present() {
		t.Errorf("the shrink weight not set is inspected as %+v", got)
	}
}

// settersWithoutACall are the setters an inspected element shows other than as a call
// of its name, and what it shows of each.
var settersWithoutACall = map[string]string{
	"ID":         "id 1",
	"Children":   "overlay",
	"Layout":     "horizontal",
	"Padding":    "PaddingTop(0.5)",
	"PaddingRel": "PaddingTopRel(0.5)",
	"Fill":       "TopRel(0)",
}

// textFieldSetters are the setters of text fields alone.
var textFieldSetters = map[string]bool{
	"CaretWidth": true, "Multiline": true, "SubmitOnEnter": true, "Mask": true, "MaxLength": true, "AllowRunes": true,
}

// Every setter there is, called by reflection so that a new one joins the test by
// itself, is written down: each as its call, but for settersWithoutACall.
func TestEverySetterIsInspected(t *testing.T) {
	elementType := reflect.TypeFor[element]()
	if elementType.NumMethod() < 50 {
		t.Fatalf("an element has %d methods, want every setter", elementType.NumMethod())
	}
	for index := range elementType.NumMethod() {
		method := elementType.Method(index)
		t.Run(method.Name, func(t *testing.T) {
			tree := newTree()
			declared := tree.NewElement()
			if textFieldSetters[method.Name] {
				declared = declareField(tree, 0, "")
			}
			arguments := []reflect.Value{reflect.ValueOf(declared)}
			for input := 1; input < method.Type.NumIn(); input++ {
				arguments = append(arguments, makeSetterArgument(tree, method.Type.In(input)))
			}
			if method.Type.IsVariadic() {
				method.Func.CallSlice(arguments)
			} else {
				method.Func.Call(arguments)
			}
			tree.Add(0, declared)

			text := tree.Inspect(nil).Elements[0].String()
			want, ok := settersWithoutACall[method.Name]
			if !ok {
				want = method.Name + "("
			}
			if !strings.Contains(text, want) {
				t.Errorf("%s is inspected as\n%s\nwant %q in it", method.Name, text, want)
			}
		})
	}
}

// makeSetterArgument answers an argument of a type for a setter: a number, an element of tree, one
// of them for a variadic setter, a function not to be called, or the zero value of any other type.
func makeSetterArgument(tree *tree, argumentType reflect.Type) reflect.Value {
	if argumentType == reflect.TypeFor[element]() {
		return reflect.ValueOf(tree.NewElement())
	}
	argument := reflect.New(argumentType).Elem()
	switch argumentType.Kind() {
	case reflect.Float32:
		argument.SetFloat(0.5)
	case reflect.Int:
		argument.SetInt(1)
	case reflect.Int32:
		// It may be a rune, of which not every one shows.
		argument.SetInt('1')
	case reflect.Func:
		argument.Set(reflect.MakeFunc(argumentType, nil))
	case reflect.Uint8, reflect.Uint32:
		argument.SetUint(1)
	case reflect.Slice:
		argument = reflect.Append(argument, makeSetterArgument(tree, argumentType.Elem()))
	}
	return argument
}

func TestAnInspectedElementHasTheSizesThePassesFound(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(2)
	// 12 characters wrap at 80 wide into two lines of 20, in 30 of padding.
	text := declareWrapped(tree, 2, "seven words!").Padding(10, 15).MinHeight(90)
	tree.Add(0, tree.Vertical(text).ID(1).Width(110).Height(200))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)

	got := findInspected(t, inspected, 2).Sizes
	want := ui.InspectedSizes{
		VisualSize:         m.Vec2{X: 120, Y: 20},
		VisualMinimumSize:  m.Vec2{X: 60, Y: 40},
		ContentSize:        m.Vec2{X: 150, Y: 60},
		ContentMinimumSize: m.Vec2{X: 90, Y: 60},
		UnlimitedSize:      m.Vec2{X: 150, Y: 60},
		ExactSize:          m.Vec2{X: 150, Y: 90},
		MinimumSize:        m.Vec2{X: 90, Y: 90},
		ContainingWidth:    m.Some[float32](110),
		ContainingHeight:   m.Some[float32](200),
	}
	if got != want {
		t.Errorf("the text's sizes are\n%+v\nwant\n%+v", got, want)
	}

	got = findInspected(t, inspected, 1).Sizes
	want = ui.InspectedSizes{
		ContentSize:        m.Vec2{X: 150, Y: 90},
		ContentMinimumSize: m.Vec2{X: 90, Y: 90},
		UnlimitedSize:      m.Vec2{X: 110, Y: 200},
		ExactSize:          m.Vec2{X: 110, Y: 200},
		MinimumSize:        m.Vec2{X: 90, Y: 90},
		ContainingWidth:    m.Some(screen.Width),
		ContainingHeight:   m.Some(screen.Height),
		HeightBeforeWidths: m.Some[float32](200),
	}
	if got != want {
		t.Errorf("the vertical's sizes are\n%+v\nwant\n%+v", got, want)
	}
}

func TestAnInspectedChildHasItsBaselineInARow(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(2)
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 20, 15),
		declareBox(tree, 2, 10, 10),
	).ChildrenAlignmentY(ui.AlignBaseline), declareGlyphs(tree, 3, 20, 15))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)

	for id, want := range map[gameID]m.Maybe[float32]{1: m.Some[float32](15), 2: {}, 3: {}} {
		if got := findInspected(t, inspected, id).Sizes.Baseline; got != want {
			t.Errorf("the baseline of element %d is %+v, want %+v", id, got, want)
		}
	}
}

func TestABaselineNoRowAsksForAnyMoreIsNotInspected(t *testing.T) {
	tree := newTree()
	row := tree.Horizontal(declareGlyphs(tree, 1, 20, 15)).ChildrenAlignmentY(ui.AlignBaseline)
	tree.Add(0, row)
	tree.LayOut(screen, measurer{})
	row.ChildrenAlignmentY(ui.AlignStart)
	tree.LayOut(screen, measurer{})

	if got := findInspected(t, tree.Inspect(nil), 1).Sizes.Baseline; got.Present() {
		t.Errorf("the baseline is %+v, want none", got)
	}
}

func TestAnInspectedChildOfAWrappingElementSaysItStartsALine(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareBoxes(tree, 3, 40, 10)...).Wrap().Width(100))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)

	for id, want := range map[gameID]bool{1: false, 2: false, 3: true} {
		if got := findInspected(t, inspected, id).Sizes.StartsNewLine; got != want {
			t.Errorf("element %d starts a line: %v, want %v", id, got, want)
		}
	}
}

func TestAnInspectedGridHasItsShapeAndItsChildrenTheirCells(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(1.5)
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 20, 10),
		declareBox(tree, 2, 10, 10),
		declareBox(tree, 3, 10, 20),
		tree.NewElement().ID(4).IgnoreLayout(),
	).ID(9).Columns(2).Padding(2).GapX(4).Left(10))
	tree.LayOut(m.Rect{X: 100, Width: 800, Height: 600}, measurer{})
	inspected := tree.Inspect(nil)

	grid := findInspected(t, inspected, 9)
	if grid.Sizes.ColumnCount != 2 || grid.Sizes.RowCount != 2 {
		t.Errorf("the grid has %d columns and %d rows, want 2 and 2", grid.Sizes.ColumnCount, grid.Sizes.RowCount)
	}
	cells := map[gameID]m.Maybe[m.Rect]{
		1: m.Some(m.Rect{X: 112, Y: 2, Width: 20, Height: 10}),
		2: m.Some(m.Rect{X: 136, Y: 2, Width: 10, Height: 10}),
		3: m.Some(m.Rect{X: 112, Y: 12, Width: 20, Height: 20}),
		4: {},
		9: {},
	}
	for id, want := range cells {
		if got := findInspected(t, inspected, id).Sizes.Cell; got != want {
			t.Errorf("the cell of element %d is %+v, want %+v", id, got, want)
		}
	}
}

// What a tree was inspected as stays as it was, and inspecting changes nothing.
func TestAnInspectedTreeIsACopy(t *testing.T) {
	tree := newTree()
	declareGateScreen(tree)
	tree.LayOut(screen, measurer{})
	reports := []error{errors.New("a report")}
	first := tree.Inspect(reports)
	text := first.String()
	reports[0] = errors.New("another report")
	tree.EndDeclaration()
	if second := tree.Inspect(first.Reports); !reflect.DeepEqual(second, first) {
		t.Error("a tree inspected twice is inspected as two")
	}

	tree.Reset()
	declareGateVisuals(tree)
	tree.LayOut(screen, measurer{})
	if first.String() != text {
		t.Error("what was inspected changed with the tree")
	}
}

func TestAnInspectedTreeIsWrittenAsAnIndentedTree(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(1.5)
	tree.Add(5,
		tree.Vertical(
			tree.Horizontal(
				tree.Visual(textVisual{}, textParams{text: "a label", wraps: true}).ID(3).
					StateParams(ui.VisualStateFlagDisabled|stateFlagSelected, textParams{}).
					State(stateFlagSelected, allStates),
				tree.Spacer(),
			).ChildrenAlignmentY(ui.AlignBaseline),
			ui.WithFloating(
				tree.NewElement().Width(20).WidthRel(0.5).MaxWidth(30).Height(10),
				tree.NewElement().ID(4).Width(400).Height(10).Layer(2),
			),
		).ID(1).Width(100).Padding(2).State(ui.VisualStateFlagHovered, 0),
		tree.Grid(tree.NewElement(), tree.NewElement().ID(6)).Columns(1).Rows(1),
		tree.Overlay(tree.NewElement().Left(-10).Width(20)).Width(50).Height(10),
	)
	tree.LayOut(m.Rect{X: 10, Width: 200, Height: 100}, measurer{})

	got := tree.Inspect([]error{errors.New("tree 0 is too wide"), errors.New("no ID")}).String()
	want := `screen (10, 0) 200×100, 1.5 px/unit
! tree 0 is too wide
! no ID
vertical id 1 at (10, 0) 100×34, content box (12, 2) 96×30, layer 5, drawn 0, hovered
    · Width(100) PaddingTop(2) PaddingRight(2) PaddingBottom(2) PaddingLeft(2) State(hovered, none)
    · content 74×34, least 54×24; exact 100×34, least 54×24; containing width 200; containing height 100
  horizontal at (12, 2) 70×20, layer 5, drawn 1, hovered
      · ChildrenAlignmentY(AlignBaseline)
      · content 70×20, least 50×20; exact 70×20, least 50×20; containing width 96
    overlay id 3 at (12, 2) 70×20, layer 5, drawn 2, user-defined 0
        · Visual(ui_test.textVisual, ui_test.textParams) StateParams(disabled|user-defined 0) State(user-defined 0, all)
        · visual 70×20, least 50×20; content 70×20, least 50×20; exact 70×20, least 50×20; baseline 15.333333
    overlay at (82, 2) 0×20, layer 5, drawn 3, hovered
        · StretchX(1) StretchY(1)
        · content 0×0, least 0×0; exact 0×0, least 0×0
  overlay at (12, 22) 30×10, layer 5, drawn 4, hovered
      · Width(20) WidthRel(0.5) Height(10) MaxWidth(30)
      · content 0×0, least 0×0; exact 30×10, least 0×0, 48×10 before its limits; height before widths 10; containing width 96
    overlay id 4 at (12, 22) 400×10, layer 7, drawn 9
        · Width(400) Height(10) Layer(2) IgnoreLayout() IgnoreClip() WithFloating()
        · content 0×0, least 0×0; exact 400×10, least 0×0; height before widths 10; containing width 30; containing height 10
grid at (10, 0) 0×0, layer 5, drawn 5
    · Columns(1) Rows(1)
    · content 0×0, least 0×0; exact 0×0, least 0×0; containing width 200; containing height 100; columns 1, rows 1
  overlay at (10, 0) 0×0, layer 5, drawn 6
      · content 0×0, least 0×0; exact 0×0, least 0×0; cell (10, 0) 0×0
  overlay id 6, not laid out
overlay at (10, 0) 50×10, layer 5, drawn 7
    · Width(50) Height(10)
    · content 20×0, least 0×0; exact 50×10, least 0×0; height before widths 10; containing width 200; containing height 100
  overlay at (0, 0) 20×0, cut to (10, 0) 50×10, layer 5, drawn 8
      · Width(20) Left(-10)
      · content 0×0, least 0×0; exact 20×0, least 0×0; containing width 50; containing height 10
`
	if got != want {
		t.Errorf("the tree is written as\n%s\nwant\n%s", got, want)
	}
}

func TestAnInspectedElementQuotesAnIDThatIsAString(t *testing.T) {
	inspected := ui.InspectedElement[string, material]{ID: m.Some("")}
	if got, want := inspected.String(), `overlay id "", not laid out`; got != want {
		t.Errorf("the element is written as %q, want %q", got, want)
	}
}

func TestAnInspectedScrollAreaIsWrittenWithHowItIsScrolled(t *testing.T) {
	inspected := inspectedElement{ScrollArea: m.Some(ui.InspectedScrollArea{
		Position:    m.Vec2{Y: 30},
		ContentSize: m.Vec2{X: 100, Y: 400},
	})}
	if got, want := inspected.String(), "scrolled by (0, 30) of 100×400"; !strings.Contains(got, want) {
		t.Errorf("the element is written as %q, want %q in it", got, want)
	}
}
