// Text in Ebitengine: text.Draw of text/v2 for each paragraph. It wraps no text, so the game does, by the width of each
// word, once for each time a paragraph changes.
package main

import (
	"bytes"
	_ "embed"
	"fmt"
	"strings"

	"github.com/hajimehoshi/ebiten/v2"
	"github.com/hajimehoshi/ebiten/v2/text/v2"
)

const (
	width       = 1920
	height      = 1080
	loadSeconds = 6
)

//go:embed font.ttf
var file []byte

type game struct {
	face       *text.GoTextFace
	paragraphs []paragraph
	shown      int
	isStill    bool
	clock      clock
}

func (g *game) wrap(s string, width float64) string {
	var lines strings.Builder
	lines.Grow(len(s))
	space := text.Advance(" ", g.face)
	x := 0.0
	for word := range strings.SplitSeq(s, " ") {
		advance := text.Advance(word, g.face)
		if lines.Len() > 0 {
			if x+space+advance > width {
				lines.WriteByte('\n')
				x = 0
			} else {
				lines.WriteByte(' ')
				x += space
			}
		}
		lines.WriteString(word)
		x += advance
	}
	return lines.String()
}

func (g *game) resize(wanted int) {
	if wanted < len(g.paragraphs) {
		g.paragraphs = g.paragraphs[:wanted]
	}
	for i := len(g.paragraphs); i < wanted; i++ {
		p := makeParagraph(i)
		p.wrapped = g.wrap(p.head+"000000"+p.tail, 472)
		g.paragraphs = append(g.paragraphs, p)
	}
}

// The clock of a run (../../clock.h).
type clock struct {
	times       []float64
	start, last float64
	asked       bool
}

// The number of characters from this frame on, 0 to end, or -1 for as many as before.
func (c *clock) frame(now float64) int {
	if c.asked && c.start == 0 {
		c.start, c.last = now, now
		return -1
	}
	if c.asked {
		c.times = append(c.times, (now-c.last)*1000)
		c.last = now
		if now-c.start < loadSeconds {
			return -1
		}
	}
	next := askNext(c.times)
	c.times, c.start, c.asked = c.times[:0], 0, true
	return next
}

func (g *game) Update() error {
	wanted := g.clock.frame(now())
	if wanted == 0 {
		return ebiten.Termination
	}
	if wanted > 0 {
		g.resize(wanted / length)
		g.isStill, g.shown = wanted%length != 0, 0
	}
	g.shown++
	if !g.isStill {
		number := fmt.Sprintf("%06d", g.shown)
		for i := range g.paragraphs {
			p := &g.paragraphs[i]
			p.wrapped = g.wrap(p.head+number+p.tail, 472)
		}
	}
	return nil
}

func (g *game) Draw(screen *ebiten.Image) {
	up := 0.0
	if g.isStill {
		up = pageOffset(g.shown)
	}
	options := &text.DrawOptions{}
	options.LineSpacing = 19
	for i := range g.paragraphs {
		p := &g.paragraphs[i]
		options.GeoM.Reset()
		options.GeoM.Translate(p.x, p.y-up)
		options.ColorScale.Reset()
		options.ColorScale.Scale(p.r, p.g, p.b, 1)
		text.Draw(screen, p.wrapped, g.face, options)
	}
}

func (g *game) Layout(int, int) (int, int) { return width, height }

func main() {
	source, err := text.NewGoTextFaceSource(bytes.NewReader(file))
	if err != nil {
		panic(err)
	}
	openWindow()
	ebiten.SetTPS(ebiten.SyncWithFPS)
	if err := ebiten.RunGame(&game{face: &text.GoTextFace{Source: source, Size: 15}}); err != nil {
		panic(err)
	}
}
