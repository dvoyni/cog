// Package common holds what every call shape of the prototype shares, so that
// the shapes differ in their calls alone. PROTOTYPE (cog#978): throwaway.
package common

import (
	"fmt"
	"strings"
)

// Item is a row of the game's inventory. Its strings exist before the frame:
// formatting a string is the game's own cost, outside the question.
type Item struct {
	Icon        string
	Name        string
	Description string
	Durability  float32
}

var names = []string{"Iron sword", "Bread", "Rope", "Lantern", "Map of the northern reaches"}

func Items(count int) []Item {
	items := make([]Item, count)
	for index := range items {
		items[index] = Item{
			Icon:        fmt.Sprintf("icon%d", index),
			Name:        names[index%len(names)],
			Description: "Something worth keeping.",
			Durability:  float32(index%2)*0.25 + 0.5,
		}
	}
	return items
}

// ID is the allocation-free form of an element ID: a name, and an index for the
// items of a list.
type ID struct {
	Name  string
	Index int
}

type Alignment uint8

const (
	AlignStart Alignment = iota
	AlignCenter
	AlignStretch
)

type size struct {
	value    float32
	relative bool
}

type maybe[T any] struct {
	value   T
	present bool
}

func some[T any](value T) maybe[T] { return maybe[T]{value: value, present: true} }

// Props stands for an element's layout properties, as many and as large as v1's
// Element carries, so a shape that copies them pays what it would pay.
type Props struct {
	width, minWidth, maxWidth                    maybe[size]
	height, minHeight, maxHeight                 maybe[size]
	left, right, top, bottom                     maybe[size]
	pivotLeft, pivotRight, pivotTop, pivotBottom maybe[size]
	paddingLeft, paddingRight                    maybe[size]
	paddingTop, paddingBottom                    maybe[size]
	gap                                          maybe[size]
	stretch, shrink                              maybe[float32]
	align                                        maybe[Alignment]
	childrenAlignment, childrenArrangement       maybe[Alignment]
	layer, columns, rows                         maybe[int]
	material                                     maybe[[6]uint32]
	ignoreLayout, ignoreClip, ignoreHitTest      bool
	stayOnScreen, wrap, preserveAspectRatio      bool
	addState, removeState                        uint16
}

func (p *Props) SetPadding(value float32) {
	p.paddingLeft = some(size{value: value})
	p.paddingRight = p.paddingLeft
	p.paddingTop = p.paddingLeft
	p.paddingBottom = p.paddingLeft
}

func (p *Props) SetGap(value float32)                 { p.gap = some(size{value: value}) }
func (p *Props) SetMaxWidth(value float32)            { p.maxWidth = some(size{value: value}) }
func (p *Props) SetChildrenAlignment(value Alignment) { p.childrenAlignment = some(value) }
func (p *Props) SetLayer(value int)                   { p.layer = some(value) }
func (p *Props) SetIgnoreLayout()                     { p.ignoreLayout = true }
func (p *Props) SetIgnoreClip()                       { p.ignoreClip = true }

// Measured reads what a sizing pass would, so a walk touches an element as one
// would.
func (p *Props) Measured() float32 {
	return p.minWidth.value.value + p.maxWidth.value.value + p.minHeight.value.value +
		p.maxHeight.value.value + p.paddingLeft.value.value + p.gap.value.value
}

// Line writes one element of a declared tree, so that the shapes can be shown to
// declare the same one.
func Line(out *strings.Builder, depth int, kind string, id ID, props *Props, visual Visual) {
	out.WriteString(strings.Repeat("  ", depth))
	if visual != nil {
		out.WriteString(visual.Describe())
	} else {
		out.WriteString(kind)
	}
	if id.Name != "" {
		fmt.Fprintf(out, " id=%s:%d", id.Name, id.Index)
	}
	if props.paddingLeft.present {
		fmt.Fprintf(out, " pad=%v", props.paddingLeft.value.value)
	}
	if props.gap.present {
		fmt.Fprintf(out, " gap=%v", props.gap.value.value)
	}
	if props.maxWidth.present {
		fmt.Fprintf(out, " maxw=%v", props.maxWidth.value.value)
	}
	if props.childrenAlignment.present {
		fmt.Fprintf(out, " children=%s", [...]string{"start", "center", "stretch"}[props.childrenAlignment.value])
	}
	if props.ignoreLayout {
		out.WriteString(" ignorelayout")
	}
	if props.ignoreClip {
		out.WriteString(" ignoreclip")
	}
	if props.layer.present {
		fmt.Fprintf(out, " layer=%d", props.layer.value)
	}
	out.WriteByte('\n')
}

// WantTree is the screen every shape declares, with two items and the second
// hovered.
const WantTree = `column pad=8 gap=4
  row gap=8 children=center
    image coin
    label "1240" 16
    spacer
    button id=close:0
      label "Close" 14
  column maxw=300 children=stretch
    button id=slot:0 gap=6
      image icon0
      label "Iron sword" 14
      durability 0.5
    button id=slot:1 gap=6
      image icon1
      label "Bread" 14
      durability 0.75
      overlay ignorelayout ignoreclip layer=500
        panel #202020ff
        label "Something worth keeping." 12
`
