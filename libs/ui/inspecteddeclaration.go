package ui

import (
	"strconv"
	"strings"

	"github.com/dvoyni/cog/libs/m"
)

// InspectedDeclaration is what an element was declared as. A field is named for the
// setter it holds what was given to, so what was not set is told from what was set to
// zero: a length, a weight, a count or an alignment not set is absent, and what is only
// ever turned on is false. What a constructor or a setter sets through another, as
// Spacer both weights, Fill four edges and WithFloating IgnoreLayout, is set.
type InspectedDeclaration[I comparable, T any] struct {
	// Layout is how it places its children.
	Layout Layout
	// VisualType and ParamsType are the names of the types of its visual and of that
	// visual's params, empty where it shows nothing. What the params hold is the
	// visual's own business.
	VisualType string
	ParamsType string
	// StateParams are the states StateParams gave its visual params for, in the order
	// of the calls.
	StateParams []VisualStateFlags
	// TextVisualType and TextParamsType are those of a text field's text, empty for any other
	// element, and TextStateParams the states TextStateParams gave the text params for.
	TextVisualType  string
	TextParamsType  string
	TextStateParams []VisualStateFlags
	Multiline       bool
	SubmitOnEnter   bool
	// Mask, MaxLength and AllowRunes are whether and as what those were set.
	Mask       m.Maybe[rune]
	MaxLength  m.Maybe[int]
	AllowRunes bool
	// CaretVisualType and CaretParamsType are those of what Caret set, and SelectionVisualType and
	// SelectionParamsType of what Selection did, empty where they were not called.
	CaretVisualType     string
	CaretParamsType     string
	CaretWidth          m.Maybe[float32]
	SelectionVisualType string
	SelectionParamsType string

	Width     InspectedLength
	Height    InspectedLength
	MinWidth  InspectedLength
	MinHeight InspectedLength
	MaxWidth  InspectedLength
	MaxHeight InspectedLength

	PaddingTop    InspectedLength
	PaddingRight  InspectedLength
	PaddingBottom InspectedLength
	PaddingLeft   InspectedLength
	GapX          InspectedLength
	GapY          InspectedLength

	Left        InspectedLength
	Right       InspectedLength
	Top         InspectedLength
	Bottom      InspectedLength
	PivotLeft   InspectedLength
	PivotRight  InspectedLength
	PivotTop    InspectedLength
	PivotBottom InspectedLength

	StretchX m.Maybe[float32]
	StretchY m.Maybe[float32]
	ShrinkX  m.Maybe[float32]
	ShrinkY  m.Maybe[float32]
	// AspectRatio is absent too where the one given set none.
	AspectRatio m.Maybe[float32]

	AlignX             m.Maybe[Alignment]
	AlignY             m.Maybe[Alignment]
	ChildrenAlignmentX m.Maybe[Alignment]
	ChildrenAlignmentY m.Maybe[Alignment]

	Columns m.Maybe[int]
	Rows    m.Maybe[int]
	// Layer is how far its layer is from its root's.
	Layer m.Maybe[int32]
	// AddedStates and RemovedStates are what its calls of State came to.
	AddedStates   VisualStateFlags
	RemovedStates VisualStateFlags

	Material     m.Maybe[T]
	TextMaterial m.Maybe[T]

	Cursor m.Maybe[CursorShape]

	Wrap                bool
	IgnoreVisualSize    bool
	IgnoreChildrenSize  bool
	PreserveAspectRatio bool
	IgnoreLayout        bool
	IgnoreClip          bool
	IgnoreHitTest       bool
	StayOnScreen        bool
	CoverScreen         bool
	ScrollX             bool
	ScrollY             bool
	DragScroll          bool
	ScrollbarX          bool
	ScrollbarY          bool
	// IsFloating is whether WithFloating hung it on its parent.
	IsFloating bool
	Draggable  bool

	Focusable  bool
	FocusUp    m.Maybe[I]
	FocusDown  m.Maybe[I]
	FocusLeft  m.Maybe[I]
	FocusRight m.Maybe[I]

	AdjustableX bool
	AdjustableY bool

	KeepFocusInside bool
	FocusFirst      bool
}

// inspectedDeclarationFromDeclaredElement answers what declared was declared as.
func inspectedDeclarationFromDeclaredElement[I comparable, M, D, T any](declared *declaredElement[I, M, D, T]) InspectedDeclaration[I, T] {
	declaration := InspectedDeclaration[I, T]{
		Layout: declared.layout,

		Width:     inspectedLengthFromAuthoredLength(declared.authorSize[axisX]),
		Height:    inspectedLengthFromAuthoredLength(declared.authorSize[axisY]),
		MinWidth:  inspectedLengthFromAuthoredLength(declared.authorMinimum[axisX]),
		MinHeight: inspectedLengthFromAuthoredLength(declared.authorMinimum[axisY]),
		MaxWidth:  inspectedLengthFromAuthoredLength(declared.authorMaximum[axisX]),
		MaxHeight: inspectedLengthFromAuthoredLength(declared.authorMaximum[axisY]),

		PaddingTop:    inspectedLengthFromAuthoredLength(declared.padding[axisY][0]),
		PaddingRight:  inspectedLengthFromAuthoredLength(declared.padding[axisX][1]),
		PaddingBottom: inspectedLengthFromAuthoredLength(declared.padding[axisY][1]),
		PaddingLeft:   inspectedLengthFromAuthoredLength(declared.padding[axisX][0]),
		GapX:          inspectedLengthFromAuthoredLength(declared.gap[axisX]),
		GapY:          inspectedLengthFromAuthoredLength(declared.gap[axisY]),

		Left:        inspectedLengthFromAuthoredLength(declared.placement[axisX].edge[0]),
		Right:       inspectedLengthFromAuthoredLength(declared.placement[axisX].edge[1]),
		Top:         inspectedLengthFromAuthoredLength(declared.placement[axisY].edge[0]),
		Bottom:      inspectedLengthFromAuthoredLength(declared.placement[axisY].edge[1]),
		PivotLeft:   inspectedLengthFromAuthoredLength(declared.placement[axisX].pivot[0]),
		PivotRight:  inspectedLengthFromAuthoredLength(declared.placement[axisX].pivot[1]),
		PivotTop:    inspectedLengthFromAuthoredLength(declared.placement[axisY].pivot[0]),
		PivotBottom: inspectedLengthFromAuthoredLength(declared.placement[axisY].pivot[1]),

		StretchX:    makeMaybe(declared.stretchWeight[axisX], declared.setsStretch[axisX]),
		StretchY:    makeMaybe(declared.stretchWeight[axisY], declared.setsStretch[axisY]),
		ShrinkX:     makeMaybe(declared.shrinkWeight[axisX], declared.setsShrink[axisX]),
		ShrinkY:     makeMaybe(declared.shrinkWeight[axisY], declared.setsShrink[axisY]),
		AspectRatio: makeMaybe(declared.aspectRatio, declared.aspectRatio != 0),

		AlignX:             declared.alignment[axisX],
		AlignY:             declared.alignment[axisY],
		ChildrenAlignmentX: declared.childrenAlignment[axisX],
		ChildrenAlignmentY: declared.childrenAlignment[axisY],

		Columns:       makeMaybe(int(declared.authorStripCount[axisX]), declared.authorStripCount[axisX] != 0),
		Rows:          makeMaybe(int(declared.authorStripCount[axisY]), declared.authorStripCount[axisY] != 0),
		Layer:         declared.layerOffset,
		AddedStates:   declared.addedStates,
		RemovedStates: declared.removedStates,

		Material:     makeMaybe(declared.material, declared.setsMaterial),
		TextMaterial: makeMaybe(declared.textMaterial, declared.setsTextMaterial),

		Cursor: declared.cursor,

		Wrap:                declared.wraps,
		IgnoreVisualSize:    declared.ignoresVisualSize,
		IgnoreChildrenSize:  declared.ignoresChildrenSize,
		PreserveAspectRatio: declared.preservesAspectRatio,
		IgnoreLayout:        declared.ignoresLayout,
		IgnoreClip:          declared.ignoresClip,
		IgnoreHitTest:       declared.ignoresHitTest,
		StayOnScreen:        declared.staysOnScreen,
		CoverScreen:         declared.coversScreen,
		ScrollX:             declared.scrollsAlong(axisX),
		ScrollY:             declared.scrollsAlong(axisY),
		DragScroll:          declared.scrollsByDrag,
		IsFloating:          declared.isFloating,
		Draggable:           declared.isDraggable,

		Focusable:       declared.isFocusable,
		AdjustableX:     declared.isAdjustableAlong(axisX),
		AdjustableY:     declared.isAdjustableAlong(axisY),
		KeepFocusInside: declared.keepsFocusInside,
		FocusFirst:      declared.isFocusedFirst,
	}
	if declared.scrollAreaNumber != 0 {
		scrollbars := &declared.scrollArea().scrollbars
		declaration.ScrollbarX = scrollbars[axisX].track != nil
		declaration.ScrollbarY = scrollbars[axisY].track != nil
	}
	if neighbors := declared.focusNeighbors; neighbors != nil {
		declaration.FocusUp = neighbors[NavigationUp]
		declaration.FocusDown = neighbors[NavigationDown]
		declaration.FocusLeft = neighbors[NavigationLeft]
		declaration.FocusRight = neighbors[NavigationRight]
	}
	if declared.visual != nil {
		declaration.VisualType, declaration.ParamsType = declared.visual.findTypeNames()
		declaration.StateParams = declared.visual.findParamsStates()
	}
	if field := declared.textField; field != nil {
		declaration.TextVisualType, declaration.TextParamsType = field.text.findTypeNames()
		declaration.TextStateParams = field.text.findParamsStates()
		declaration.Multiline = field.text.isMultiline()
		declaration.SubmitOnEnter = field.submitsOnEnter
		declaration.Mask = field.mask
		declaration.MaxLength = field.maxLength
		declaration.AllowRunes = field.allowsRune != nil
		if field.caret != nil {
			declaration.CaretVisualType, declaration.CaretParamsType = field.caret.findTypeNames()
		}
		declaration.CaretWidth = field.caretWidth
		if field.selection != nil {
			declaration.SelectionVisualType, declaration.SelectionParamsType = field.selection.findTypeNames()
		}
	}
	return declaration
}

// String writes what was set on the element as text, on one line: each as the call
// that sets it, without what was not set and without Layout. The calls are in the
// order of the fields, whatever order they were made in.
func (declaration InspectedDeclaration[I, T]) String() string {
	var calls setterCallList
	calls.addVisual("Visual", declaration.VisualType, declaration.ParamsType)
	for _, states := range declaration.StateParams {
		calls.add("StateParams", states.describe())
	}
	calls.addVisual("TextField", declaration.TextVisualType, declaration.TextParamsType)
	for _, states := range declaration.TextStateParams {
		calls.add("TextStateParams", states.describe())
	}
	calls.addFlag("Multiline", declaration.Multiline)
	calls.addFlag("SubmitOnEnter", declaration.SubmitOnEnter)
	if mask, ok := declaration.Mask.Get(); ok {
		calls.add("Mask", strconv.QuoteRune(mask))
	}
	calls.addValue("MaxLength", declaration.MaxLength)
	calls.addFlag("AllowRunes", declaration.AllowRunes)
	calls.addVisual("Caret", declaration.CaretVisualType, declaration.CaretParamsType)
	calls.addValue("CaretWidth", declaration.CaretWidth)
	calls.addVisual("Selection", declaration.SelectionVisualType, declaration.SelectionParamsType)

	calls.addLength("Width", declaration.Width)
	calls.addLength("Height", declaration.Height)
	calls.addLength("MinWidth", declaration.MinWidth)
	calls.addLength("MinHeight", declaration.MinHeight)
	calls.addLength("MaxWidth", declaration.MaxWidth)
	calls.addLength("MaxHeight", declaration.MaxHeight)

	calls.addLength("PaddingTop", declaration.PaddingTop)
	calls.addLength("PaddingRight", declaration.PaddingRight)
	calls.addLength("PaddingBottom", declaration.PaddingBottom)
	calls.addLength("PaddingLeft", declaration.PaddingLeft)
	calls.addLength("GapX", declaration.GapX)
	calls.addLength("GapY", declaration.GapY)

	calls.addLength("Left", declaration.Left)
	calls.addLength("Right", declaration.Right)
	calls.addLength("Top", declaration.Top)
	calls.addLength("Bottom", declaration.Bottom)
	calls.addLength("PivotLeft", declaration.PivotLeft)
	calls.addLength("PivotRight", declaration.PivotRight)
	calls.addLength("PivotTop", declaration.PivotTop)
	calls.addLength("PivotBottom", declaration.PivotBottom)

	calls.addValue("StretchX", declaration.StretchX)
	calls.addValue("StretchY", declaration.StretchY)
	calls.addValue("ShrinkX", declaration.ShrinkX)
	calls.addValue("ShrinkY", declaration.ShrinkY)
	calls.addValue("AspectRatio", declaration.AspectRatio)

	calls.addDescribed("AlignX", declaration.AlignX)
	calls.addDescribed("AlignY", declaration.AlignY)
	calls.addDescribed("ChildrenAlignmentX", declaration.ChildrenAlignmentX)
	calls.addDescribed("ChildrenAlignmentY", declaration.ChildrenAlignmentY)

	calls.addValue("Columns", declaration.Columns)
	calls.addValue("Rows", declaration.Rows)
	calls.addValue("Layer", declaration.Layer)
	if declaration.AddedStates|declaration.RemovedStates != 0 {
		calls.add("State", declaration.AddedStates.describe()+", "+declaration.RemovedStates.describe())
	}

	calls.addValue("Material", declaration.Material)
	calls.addValue("TextMaterial", declaration.TextMaterial)

	calls.addDescribed("Cursor", declaration.Cursor)

	calls.addFlag("Wrap", declaration.Wrap)
	calls.addFlag("IgnoreVisualSize", declaration.IgnoreVisualSize)
	calls.addFlag("IgnoreChildrenSize", declaration.IgnoreChildrenSize)
	calls.addFlag("PreserveAspectRatio", declaration.PreserveAspectRatio)
	calls.addFlag("IgnoreLayout", declaration.IgnoreLayout)
	calls.addFlag("IgnoreClip", declaration.IgnoreClip)
	calls.addFlag("IgnoreHitTest", declaration.IgnoreHitTest)
	calls.addFlag("StayOnScreen", declaration.StayOnScreen)
	calls.addFlag("CoverScreen", declaration.CoverScreen)
	calls.addFlag("ScrollX", declaration.ScrollX)
	calls.addFlag("ScrollY", declaration.ScrollY)
	calls.addFlag("DragScroll", declaration.DragScroll)
	calls.addFlag("ScrollbarX", declaration.ScrollbarX)
	calls.addFlag("ScrollbarY", declaration.ScrollbarY)
	calls.addFlag("WithFloating", declaration.IsFloating)
	calls.addFlag("Draggable", declaration.Draggable)

	calls.addFlag("Focusable", declaration.Focusable)
	calls.addID("FocusUp", declaration.FocusUp)
	calls.addID("FocusDown", declaration.FocusDown)
	calls.addID("FocusLeft", declaration.FocusLeft)
	calls.addID("FocusRight", declaration.FocusRight)
	calls.addFlag("AdjustableX", declaration.AdjustableX)
	calls.addFlag("AdjustableY", declaration.AdjustableY)
	calls.addFlag("KeepFocusInside", declaration.KeepFocusInside)
	calls.addFlag("FocusFirst", declaration.FocusFirst)
	return strings.Join(calls.texts, " ")
}

// makeMaybe answers value where it was set.
func makeMaybe[V any](value V, isSet bool) m.Maybe[V] {
	if !isSet {
		return m.Maybe[V]{}
	}
	return m.Some(value)
}
