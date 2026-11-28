// Package handle makes an Element a small handle to an element the Frame holds:
// a modifier writes into it, and children are linked to their parent.
// PROTOTYPE (cog#978): throwaway.
package handle

import (
	"strings"

	"declaring/common"
)

// Element names one element of the frame being declared. Copying it copies the
// name, not the element: every copy modifies the same one, and an element has at
// most one parent. The zero Element is no element, and a container skips it.
type Element struct {
	frame *Frame
	index int32
}

type node struct {
	common.Props
	kind                               string
	id                                 common.ID
	visual                             common.Visual
	firstChild, lastChild, nextSibling int32
	parented                           bool
}

type Frame struct {
	nodes  []node
	roots  []int32
	arenas common.Arenas
}

func (f *Frame) Add(root Element) { f.roots = append(f.roots, root.index) }

func (f *Frame) Reset() {
	f.nodes = f.nodes[:0]
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame) Row(children ...Element) Element     { return f.declare("row").Add(children...) }
func (f *Frame) Column(children ...Element) Element  { return f.declare("column").Add(children...) }
func (f *Frame) Overlay(children ...Element) Element { return f.declare("overlay").Add(children...) }
func (f *Frame) Spacer() Element                     { return f.declare("spacer") }

func (f *Frame) Button(id common.ID, children ...Element) Element {
	e := f.declare("button").Add(children...)
	f.nodes[e.index].id = id
	return e
}

func (f *Frame) Image(params common.ImageParams) Element {
	return f.Visual(common.Image{}, params)
}

func (f *Frame) Label(params common.LabelParams) Element {
	return f.Visual(common.Label{}, params)
}

func (f *Frame) Visual[P any](visual common.ParamVisual[P], params P) Element {
	return f.declare("").Visual(visual, params)
}

func (e Element) Visual[P any](visual common.ParamVisual[P], params P) Element {
	e.node().visual = e.frame.arenas.Put(common.Bound[P]{Visual: visual, Params: params})
	return e
}

// Add makes children e's, after the ones it has.
func (e Element) Add(children ...Element) Element {
	for _, child := range children {
		if child.frame == nil {
			continue
		}
		if child.node().parented {
			panic("handle: an element was given a second parent")
		}
		child.node().parented = true
		parent := e.node()
		if parent.lastChild < 0 {
			parent.firstChild = child.index
		} else {
			e.frame.nodes[parent.lastChild].nextSibling = child.index
		}
		parent.lastChild = child.index
	}
	return e
}

func (e Element) Padding(value float32) Element  { e.node().SetPadding(value); return e }
func (e Element) Gap(value float32) Element      { e.node().SetGap(value); return e }
func (e Element) MaxWidth(value float32) Element { e.node().SetMaxWidth(value); return e }
func (e Element) Layer(value int) Element        { e.node().SetLayer(value); return e }
func (e Element) IgnoreLayout() Element          { e.node().SetIgnoreLayout(); return e }
func (e Element) IgnoreClip() Element            { e.node().SetIgnoreClip(); return e }

func (e Element) ChildrenAlignment(value common.Alignment) Element {
	e.node().SetChildrenAlignment(value)
	return e
}

// Dump prints the declared tree.
func (f *Frame) Dump() string {
	var out strings.Builder
	var walk func(index int32, depth int)
	walk = func(index int32, depth int) {
		n := &f.nodes[index]
		common.Line(&out, depth, n.kind, n.id, &n.Props, n.visual)
		for child := n.firstChild; child >= 0; child = f.nodes[child].nextSibling {
			walk(child, depth+1)
		}
	}
	for _, root := range f.roots {
		walk(root, 0)
	}
	return out.String()
}

func (f *Frame) declare(kind string) Element {
	f.nodes = append(f.nodes, node{kind: kind, firstChild: -1, lastChild: -1, nextSibling: -1})
	return Element{frame: f, index: int32(len(f.nodes) - 1)}
}

func (e Element) node() *node { return &e.frame.nodes[e.index] }
