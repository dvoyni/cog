// Package cases declares the screens the prototype is judged on. PROTOTYPE
// (cog#981): throwaway.
package cases

import (
	"unicode/utf8"

	"passes/engine"

	"github.com/dvoyni/cog/libs/m"
)

// Measurer stands in for canvas: a monospace font, 10 wide and 20 tall.
type Measurer struct{ Calls int }

// Draws and Material stand in for the drawing object and the material, which
// layout only hands through.
type Draws struct{}
type Material struct{}

type (
	Tree    = engine.Tree[string, *Measurer, *Draws, Material]
	Element = engine.Element[string, *Measurer, *Draws, Material]
)

const (
	characterWidth = 10
	lineHeight     = 20
	ascent         = 15
)

// Text is a label: one line unless Wrap, its minimum its longest word.
type Text struct {
	String string
	Wrap   bool
}

func (l *Text) DefaultSize(measure *Measurer) m.Vec2 {
	measure.Calls++
	return m.Vec2{X: float32(utf8.RuneCountInString(l.String) * characterWidth), Y: lineHeight}
}

func (l *Text) MinimumSize(measure *Measurer) m.Vec2 {
	measure.Calls++
	if !l.Wrap {
		return m.Vec2{X: float32(utf8.RuneCountInString(l.String) * characterWidth), Y: lineHeight}
	}
	longest, current := 0, 0
	for _, r := range l.String {
		if r == ' ' {
			current = 0
			continue
		}
		current++
		longest = max(longest, current)
	}
	return m.Vec2{X: float32(longest * characterWidth), Y: lineHeight}
}

func (l *Text) HeightForWidth(measure *Measurer, width float32) float32 {
	measure.Calls++
	if !l.Wrap {
		return lineHeight
	}
	lines := 0
	l.Lines(width, func(string) { lines++ })
	return float32(max(lines, 1) * lineHeight)
}

func (l *Text) Baseline(_ *Measurer, width, height float32) (float32, bool) {
	lines := 1
	if l.Wrap {
		lines = 0
		l.Lines(width, func(string) { lines++ })
	}
	return (height-float32(lines*lineHeight))/2 + ascent, true
}

func (l *Text) Draw(*Draws, m.Rect) {}

// Lines calls line with each line the text takes in width.
func (l *Text) Lines(width float32, line func(string)) {
	if !l.Wrap {
		line(l.String)
		return
	}
	limit := max(int(width/characterWidth+0.001), 1)
	runes := l.String
	for len(runes) > 0 {
		if utf8.RuneCountInString(runes) <= limit {
			line(runes)
			return
		}
		cut, count, space := 0, 0, -1
		for i, r := range runes {
			if r == ' ' {
				space = i
			}
			if count == limit {
				cut = i
				break
			}
			count++
		}
		if space >= 0 && space <= cut {
			line(runes[:space])
			runes = runes[space+1:]
			continue
		}
		line(runes[:cut])
		runes = runes[cut:]
	}
}

// Picture is an image: its own size, and no minimum.
type Picture struct{ Width, Height float32 }

func (p *Picture) DefaultSize(measure *Measurer) m.Vec2 {
	measure.Calls++
	return m.Vec2{X: p.Width, Y: p.Height}
}
func (p *Picture) Draw(*Draws, m.Rect) {}

// Panel is a colour panel: no size of its own.
type Panel struct{}

func (*Panel) DefaultSize(*Measurer) m.Vec2 { return m.Vec2{} }
func (*Panel) Draw(*Draws, m.Rect)          {}

// Fixed is a box of a given size with a line of text's baseline, for v1's
// tests.
type Fixed struct {
	Width, Height float32
	Ascent        float32
}

func (f *Fixed) DefaultSize(*Measurer) m.Vec2 { return m.Vec2{X: f.Width, Y: f.Height} }
func (f *Fixed) Draw(*Draws, m.Rect)          {}
func (f *Fixed) Baseline(_ *Measurer, _, height float32) (float32, bool) {
	if f.Ascent == 0 {
		return 0, false
	}
	return (height-f.Height)/2 + f.Ascent, true
}

// Words makes a text of exactly characters runes, of short words.
func Words(characters int) string {
	const source = "the quick brown fox jumps over the lazy dog and runs back to its den at dusk while crows watch from the old oak by the mill pond "
	out := make([]byte, 0, characters)
	for len(out) < characters {
		out = append(out, source...)
	}
	out = out[:characters]
	if characters > 0 && out[characters-1] == ' ' {
		out[characters-1] = '.'
	}
	return string(out)
}

// image declares an image, which preserves its ratio, as ui's Image does.
func image(t *Tree, width, height float32) *Element {
	return t.New().Visual(&Picture{Width: width, Height: height}).PreserveAspectRatio()
}

func label(t *Tree, text string) *Element {
	return t.New().Visual(&Text{String: text})
}

func wrapped(t *Tree, text string) *Element {
	return t.New().Visual(&Text{String: text, Wrap: true})
}

func panel(t *Tree) *Element { return t.New().Visual(&Panel{}) }

func box(t *Tree, width, height float32) *Element {
	return t.New().Visual(&Fixed{Width: width, Height: height})
}
