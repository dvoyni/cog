// The small game in Ebitengine: each tile, person and particle drawn by DrawImage, which Ebitengine batches by itself,
// the people sorted by slices.SortFunc and their sparks drawn with BlendLighter. It has no tilemap, particles or
// interface of its own.
package main

import (
	"bytes"
	"cmp"
	"embed"
	"fmt"
	"image"
	"image/png"
	"math"
	"slices"

	"github.com/hajimehoshi/ebiten/v2"
	"github.com/hajimehoshi/ebiten/v2/text/v2"
)

const (
	width       = 1920
	height      = 1080
	loadSeconds = 6
)

//go:embed *.png font.ttf
var files embed.FS

type actor struct {
	person
	puffs  [puffCount]particle
	sparks [sparkCount]particle
}

type game struct {
	tiles           [12]*ebiten.Image
	frames          [4][32]*ebiten.Image
	puff, spark     *ebiten.Image
	bar, fill, slot *ebiten.Image
	items           [8]*ebiten.Image
	face            *text.GoTextFace
	actors          []actor
	order           []*actor
	shown           int
	clock           clock
}

func (g *game) resize(wanted int) {
	if wanted < len(g.actors) {
		g.actors = g.actors[:wanted]
	}
	for i := len(g.actors); i < wanted; i++ {
		a := actor{person: makePerson(i)}
		for n := range a.puffs {
			a.puffs[n] = makePuff(&a.person, float64(n)/puffCount)
		}
		for n := range a.sparks {
			a.sparks[n] = makeSpark(&a.person, float64(n)/sparkCount)
		}
		g.actors = append(g.actors, a)
	}
	g.order = g.order[:0]
	for i := range g.actors {
		g.order = append(g.order, &g.actors[i])
	}
}

// The clock of a run (../../clock.h).
type clock struct {
	times       []float64
	start, last float64
	asked       bool
}

// The number of people from this frame on, 0 to end, or -1 for as many as before.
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
		g.resize(wanted)
	}
	g.shown++
	for i := range g.actors {
		a := &g.actors[i]
		a.person.step()
		for n := range a.puffs {
			a.puffs[n].step(&a.person, makePuff)
		}
		for n := range a.sparks {
			a.sparks[n].step(&a.person, makeSpark)
		}
	}
	slices.SortFunc(g.order, func(a, b *actor) int { return cmp.Compare(a.y, b.y) })
	return nil
}

func (g *game) drawWorld(screen *ebiten.Image) {
	left, top := camera(g.shown)
	options := &ebiten.DrawImageOptions{}
	for _, layer := range []*[rows][columns]int{&ground, &above} {
		for row := range rows {
			for column := range columns {
				options.GeoM.Reset()
				options.GeoM.Translate(float64(column*tile)-left, float64(row*tile)-top)
				screen.DrawImage(g.tiles[layer[row][column]], options)
			}
		}
	}
	options.Filter = ebiten.FilterLinear
	draw := func(q *particle, picture *ebiten.Image, scale float64, r, gr, b, alpha float32) {
		options.GeoM.Reset()
		options.GeoM.Translate(-8, -8)
		options.GeoM.Scale(scale, scale)
		options.GeoM.Translate(q.x-left, q.y-top)
		options.ColorScale.Reset()
		options.ColorScale.Scale(r, gr, b, 1)
		options.ColorScale.ScaleAlpha(alpha)
		screen.DrawImage(picture, options)
	}
	for _, a := range g.order {
		for n := range a.puffs {
			q := &a.puffs[n]
			draw(q, g.puff, 1+q.age, 0.8, 0.8, 0.85, float32(0.6*(1-q.age)))
		}
		options.GeoM.Reset()
		options.GeoM.Translate(a.x-16-left, a.y-16-top)
		options.ColorScale.Reset()
		screen.DrawImage(g.frames[a.look][a.direction*8+int(a.walked)], options)
		options.Blend = ebiten.BlendLighter
		for n := range a.sparks {
			q := &a.sparks[n]
			draw(q, g.spark, 0.5, 1, 0.6, 0.2, float32(1-q.age))
		}
		options.Blend = ebiten.Blend{}
	}
}

var barColors = [3][3]float32{
	{214. / 255, 64. / 255, 64. / 255}, {70. / 255, 120. / 255, 224. / 255}, {224. / 255, 178. / 255, 64. / 255},
}

func (g *game) drawHud(screen *ebiten.Image) {
	options := &ebiten.DrawImageOptions{}
	draw := func(picture *ebiten.Image, x, y int) {
		options.GeoM.Reset()
		options.GeoM.Translate(float64(x), float64(y))
		screen.DrawImage(picture, options)
	}
	for i, color := range barColors {
		draw(g.bar, 16, 16+i*28)
		options.ColorScale.Scale(color[0], color[1], color[2], 1)
		full := g.fill.Bounds()
		full.Max.X = full.Min.X + int(math.Round(256*barLevel(i, g.shown)))
		draw(g.fill.SubImage(full).(*ebiten.Image), 16, 16+i*28)
		options.ColorScale.Reset()
	}
	for i := range slots {
		x, y := 702+i%10*52, 860+i/10*52
		draw(g.slot, x, y)
		draw(g.items[i%8], x+8, y+8)
	}
	words := &text.DrawOptions{}
	words.ColorScale.Scale(238./255, 232./255, 213./255, 1)
	for i := range labels {
		words.GeoM.Reset()
		words.GeoM.Translate(placeLabel(i))
		text.Draw(screen, writeLabel(i, g.shown, len(g.actors)), g.face, words)
	}
}

func (g *game) Draw(screen *ebiten.Image) {
	g.drawWorld(screen)
	g.drawHud(screen)
}

func (g *game) Layout(int, int) (int, int) { return width, height }

func check(err error) {
	if err != nil {
		panic(err)
	}
}

func load(name string) *ebiten.Image {
	file, err := files.ReadFile(name)
	check(err)
	decoded, err := png.Decode(bytes.NewReader(file))
	check(err)
	return ebiten.NewImageFromImage(decoded)
}

func cut(atlas *ebiten.Image, x, y, width, height int) *ebiten.Image {
	return atlas.SubImage(image.Rect(x, y, x+width, y+height)).(*ebiten.Image)
}

func main() {
	g := &game{}
	tiles := load("tiles.png")
	for i := range g.tiles {
		g.tiles[i] = cut(tiles, 0, i*tile, tile, tile)
	}
	for look := range g.frames {
		atlas := load(fmt.Sprintf("people%d.png", look))
		for i := range g.frames[look] {
			g.frames[look][i] = cut(atlas, i%8*32, i/8*32, 32, 32)
		}
	}
	particles := load("particles.png")
	g.puff, g.spark = cut(particles, 0, 0, 16, 16), cut(particles, 16, 0, 16, 16)
	hud := load("hud.png")
	g.bar, g.fill, g.slot = cut(hud, 0, 0, 256, 20), cut(hud, 0, 24, 256, 20), cut(hud, 0, 48, 48, 48)
	for i := range g.items {
		g.items[i] = cut(hud, i*32, 96, 32, 32)
	}
	font, err := files.ReadFile("font.ttf")
	check(err)
	source, err := text.NewGoTextFaceSource(bytes.NewReader(font))
	check(err)
	g.face = &text.GoTextFace{Source: source, Size: 15}
	makeMap()
	openWindow()
	ebiten.SetTPS(ebiten.SyncWithFPS)
	check(ebiten.RunGame(g))
}
