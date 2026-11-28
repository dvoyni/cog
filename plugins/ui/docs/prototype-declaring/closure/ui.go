// Package closure declares children by calling inside a func given to their
// parent, as immediate-mode libraries do. PROTOTYPE (cog#978): throwaway.
package closure

import (
	"strings"

	"declaring/common"
)

// Element names one element of the frame being declared, for the modifiers that
// follow its declaration.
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
}

// Frame declares each element under whichever element's Content is running, or
// as a root outside any.
type Frame struct {
	nodes  []node
	open   []int32
	roots  []int32
	arenas common.Arenas
}

func (f *Frame) Reset() {
	f.nodes = f.nodes[:0]
	f.open = f.open[:0]
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame) Row() Element     { return f.declare("row") }
func (f *Frame) Column() Element  { return f.declare("column") }
func (f *Frame) Overlay() Element { return f.declare("overlay") }
func (f *Frame) Spacer() Element  { return f.declare("spacer") }

func (f *Frame) Button(id common.ID) Element {
	e := f.declare("button")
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

// Content declares e's children: whatever declare declares, after the ones e
// has.
func (e Element) Content(declare func()) Element {
	e.frame.open = append(e.frame.open, e.index)
	declare()
	e.frame.open = e.frame.open[:len(e.frame.open)-1]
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
	index := int32(len(f.nodes))
	f.nodes = append(f.nodes, node{kind: kind, firstChild: -1, lastChild: -1, nextSibling: -1})
	if len(f.open) == 0 {
		f.roots = append(f.roots, index)
		return Element{frame: f, index: index}
	}
	parent := &f.nodes[f.open[len(f.open)-1]]
	if parent.lastChild < 0 {
		parent.firstChild = index
	} else {
		f.nodes[parent.lastChild].nextSibling = index
	}
	parent.lastChild = index
	return Element{frame: f, index: index}
}

func (e Element) node() *node { return &e.frame.nodes[e.index] }
