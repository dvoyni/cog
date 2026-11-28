// Package value keeps v1's value Element and its fluent copies. Constructors are
// methods on the Frame, which copies the children it is given into its own
// memory. PROTOTYPE (cog#978): throwaway.
package value

import (
	"strings"

	"declaring/common"
)

// Element is a value: each modifier answers a changed copy. The zero Element is
// no element, and a container skips it.
type Element struct {
	common.Props
	frame        *Frame
	kind         string
	id           common.ID
	visual       common.Visual
	first, count int32
}

type Frame struct {
	nodes   []Element
	pending []Element
	roots   []Element
	arenas  common.Arenas
}

func (f *Frame) Add(root Element) { f.roots = append(f.roots, root) }

func (f *Frame) Reset() {
	f.nodes = f.nodes[:0]
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame) Row(children ...Element) Element     { return f.container("row", children) }
func (f *Frame) Column(children ...Element) Element  { return f.container("column", children) }
func (f *Frame) Overlay(children ...Element) Element { return f.container("overlay", children) }
func (f *Frame) Spacer() Element                     { return Element{frame: f, kind: "spacer"} }

func (f *Frame) Button(id common.ID, children ...Element) Element {
	e := f.container("button", children)
	e.id = id
	return e
}

func (f *Frame) Image(params common.ImageParams) Element {
	return f.Visual(common.Image{}, params)
}

func (f *Frame) Label(params common.LabelParams) Element {
	return f.Visual(common.Label{}, params)
}

// Visual answers a leaf drawing params with visual.
func (f *Frame) Visual[P any](visual common.ParamVisual[P], params P) Element {
	return Element{frame: f}.Visual(visual, params)
}

func (e Element) Visual[P any](visual common.ParamVisual[P], params P) Element {
	e.visual = e.frame.arenas.Put(common.Bound[P]{Visual: visual, Params: params})
	return e
}

// Children answers e with children after the ones it has.
func (e Element) Children(children ...Element) Element {
	f := e.frame
	mark := len(f.pending)
	f.pending = append(f.pending, f.nodes[e.first:e.first+e.count]...)
	for index := range children {
		f.pending = append(f.pending, children[index])
	}
	return f.seal(e, mark)
}

// Each answers e with count children more, each built as it is asked for, for a
// list whose length is not known when the call is written.
func (e Element) Each(count int, build func(index int) Element) Element {
	f := e.frame
	mark := len(f.pending)
	f.pending = append(f.pending, f.nodes[e.first:e.first+e.count]...)
	for index := range count {
		child := build(index)
		f.pending = append(f.pending, child)
	}
	return f.seal(e, mark)
}

func (e Element) Padding(value float32) Element  { e.SetPadding(value); return e }
func (e Element) Gap(value float32) Element      { e.SetGap(value); return e }
func (e Element) MaxWidth(value float32) Element { e.SetMaxWidth(value); return e }
func (e Element) Layer(value int) Element        { e.SetLayer(value); return e }
func (e Element) IgnoreLayout() Element          { e.SetIgnoreLayout(); return e }
func (e Element) IgnoreClip() Element            { e.SetIgnoreClip(); return e }

func (e Element) ChildrenAlignment(value common.Alignment) Element {
	e.SetChildrenAlignment(value)
	return e
}

// Dump prints the declared tree.
func (f *Frame) Dump() string {
	var out strings.Builder
	var walk func(e *Element, depth int)
	walk = func(e *Element, depth int) {
		common.Line(&out, depth, e.kind, e.id, &e.Props, e.visual)
		for index := e.first; index < e.first+e.count; index++ {
			walk(&f.nodes[index], depth+1)
		}
	}
	for index := range f.roots {
		walk(&f.roots[index], 0)
	}
	return out.String()
}

func (f *Frame) container(kind string, children []Element) Element {
	first := len(f.nodes)
	for index := range children {
		if children[index].frame != nil {
			f.nodes = append(f.nodes, children[index])
		}
	}
	return Element{frame: f, kind: kind, first: int32(first), count: int32(len(f.nodes) - first)}
}

// seal moves the children pending since mark into the frame's nodes, side by
// side, as e's.
func (f *Frame) seal(e Element, mark int) Element {
	e.first = int32(len(f.nodes))
	for index := mark; index < len(f.pending); index++ {
		if f.pending[index].frame != nil {
			f.nodes = append(f.nodes, f.pending[index])
		}
	}
	e.count = int32(len(f.nodes)) - e.first
	f.pending = f.pending[:mark]
	return e
}
