// Package pointer keeps every element whole in one buffer made beforehand, hands
// out pointers into it, and links children by pointer. PROTOTYPE (cog#978):
// throwaway.
package pointer

import (
	"strings"

	"declaring/common"
)

// Element is one element of the frame being declared, where it lies. nil is no
// element, and a container skips it.
type Element struct {
	common.Props
	kind                               string
	id                                 common.ID
	visual                             common.Visual
	frame                              *Frame
	firstChild, lastChild, nextSibling *Element
	parented                           bool
	measured                           float32
}

type Frame struct {
	elements []Element
	used     int
	compact  []Element
	roots    []*Element
	arenas   common.Arenas
}

// NewFrame makes the buffer, which never grows: growing would move it from under
// the pointers.
func NewFrame(capacity int) *Frame {
	return &Frame{elements: make([]Element, capacity), compact: make([]Element, 0, capacity)}
}

// New takes the buffer's next element.
func (f *Frame) New() *Element {
	if f.used == len(f.elements) {
		panic("pointer: the frame's buffer is full")
	}
	e := &f.elements[f.used]
	f.used++
	*e = Element{frame: f}
	return e
}

func (f *Frame) Add(root *Element) { f.roots = append(f.roots, root) }

func (f *Frame) Reset() {
	f.used = 0
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame) Row(children ...*Element) *Element {
	return f.declare("row").Children(children...)
}
func (f *Frame) Column(children ...*Element) *Element {
	return f.declare("column").Children(children...)
}
func (f *Frame) Overlay(children ...*Element) *Element {
	return f.declare("overlay").Children(children...)
}
func (f *Frame) Spacer() *Element { return f.declare("spacer") }

func (f *Frame) Button(id common.ID, children ...*Element) *Element {
	e := f.declare("button").Children(children...)
	e.id = id
	return e
}

func (f *Frame) Image(params common.ImageParams) *Element {
	return f.Visual(common.Image{}, params)
}

func (f *Frame) Label(params common.LabelParams) *Element {
	return f.Visual(common.Label{}, params)
}

func (f *Frame) Visual[P any](visual common.ParamVisual[P], params P) *Element {
	return f.New().Visual(visual, params)
}

func (e *Element) Visual[P any](visual common.ParamVisual[P], params P) *Element {
	e.visual = e.frame.arenas.Put(common.Bound[P]{Visual: visual, Params: params})
	return e
}

// Children makes children e's, after the ones it has.
func (e *Element) Children(children ...*Element) *Element {
	for _, child := range children {
		if child == nil {
			continue
		}
		if child.parented {
			panic("pointer: an element was given a second parent")
		}
		child.parented = true
		if e.lastChild == nil {
			e.firstChild = child
		} else {
			e.lastChild.nextSibling = child
		}
		e.lastChild = child
	}
	return e
}

func (e *Element) Padding(value float32) *Element  { e.SetPadding(value); return e }
func (e *Element) Gap(value float32) *Element      { e.SetGap(value); return e }
func (e *Element) MaxWidth(value float32) *Element { e.SetMaxWidth(value); return e }
func (e *Element) Layer(value int) *Element        { e.SetLayer(value); return e }
func (e *Element) IgnoreLayout() *Element          { e.SetIgnoreLayout(); return e }
func (e *Element) IgnoreClip() *Element            { e.SetIgnoreClip(); return e }

func (e *Element) ChildrenAlignment(value common.Alignment) *Element {
	e.SetChildrenAlignment(value)
	return e
}

// Dump prints the declared tree.
func (f *Frame) Dump() string {
	var out strings.Builder
	var walk func(e *Element, depth int)
	walk = func(e *Element, depth int) {
		common.Line(&out, depth, e.kind, e.id, &e.Props, e.visual)
		for child := e.firstChild; child != nil; child = child.nextSibling {
			walk(child, depth+1)
		}
	}
	for _, root := range f.roots {
		walk(root, 0)
	}
	return out.String()
}

func (f *Frame) declare(kind string) *Element {
	e := f.New()
	e.kind = kind
	return e
}
