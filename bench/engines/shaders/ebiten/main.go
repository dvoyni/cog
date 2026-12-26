// Shaders in Ebitengine: a slice of sprites, each drawn by DrawRectShader with its moment a uniform.
package main

import (
	"bytes"
	_ "embed"
	"image"
	"image/png"
	"math"

	"github.com/hajimehoshi/ebiten/v2"
)

const (
	width       = 1920
	height      = 1080
	step        = 1.0 / 60
	loadSeconds = 6
)

//go:embed sprites.png
var file []byte

//go:embed dissolve.kage
var dissolve []byte

type sprite struct {
	x, y, vx, vy, angle, spin, scale float64
	r, g, b, moment                  float32
	image                            *ebiten.Image
}

type game struct {
	images  [16]*ebiten.Image
	sprites []sprite
	shader  *ebiten.Shader
	clock   clock
}

var state = 1

func random() float64 {
	state = state * 16807 % 2147483647
	return float64(state) / 2147483647
}

func (g *game) resize(wanted int) {
	if wanted < len(g.sprites) {
		g.sprites = g.sprites[:wanted]
	}
	for i := len(g.sprites); i < wanted; i++ {
		g.sprites = append(g.sprites, sprite{
			x: random() * width, y: random() * height,
			vx: random()*400 - 200, vy: random()*400 - 200,
			angle: random() * 2 * math.Pi, spin: random()*6 - 3,
			scale: 0.5 + random(),
			r:     float32(0.4 + 0.6*random()), g: float32(0.4 + 0.6*random()), b: float32(0.4 + 0.6*random()),
			moment: float32(random()),
			image:  g.images[i%16],
		})
	}
}

// The clock of a run (../../clock.h).
type clock struct {
	times       []float64
	start, last float64
	asked       bool
}

// The number of sprites from this frame on, 0 to end, or -1 for as many as before.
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
	for i := range g.sprites {
		s := &g.sprites[i]
		s.x += s.vx * step
		s.y += s.vy * step
		if s.x < 0 && s.vx < 0 || s.x > width && s.vx > 0 {
			s.vx = -s.vx
		}
		if s.y < 0 && s.vy < 0 || s.y > height && s.vy > 0 {
			s.vy = -s.vy
		}
		s.angle += s.spin * step
		s.moment += step / 2
		if s.moment >= 1 {
			s.moment--
		}
	}
	return nil
}

func (g *game) Draw(screen *ebiten.Image) {
	uniforms := map[string]any{}
	options := &ebiten.DrawRectShaderOptions{Uniforms: uniforms}
	for i := range g.sprites {
		s := &g.sprites[i]
		options.GeoM.Reset()
		options.GeoM.Translate(-8, -8)
		options.GeoM.Scale(s.scale, s.scale)
		options.GeoM.Rotate(s.angle)
		options.GeoM.Translate(s.x, s.y)
		options.ColorScale.Reset()
		options.ColorScale.Scale(s.r, s.g, s.b, 1)
		uniforms["Moment"] = s.moment
		options.Images[0] = s.image
		screen.DrawRectShader(16, 16, g.shader, options)
	}
}

func (g *game) Layout(int, int) (int, int) { return width, height }

func main() {
	decoded, err := png.Decode(bytes.NewReader(file))
	if err != nil {
		panic(err)
	}
	shader, err := ebiten.NewShader(dissolve)
	if err != nil {
		panic(err)
	}
	atlas := ebiten.NewImageFromImage(decoded)
	g := &game{shader: shader}
	for i := range g.images {
		at := image.Pt(i%4*256, i/4*256)
		g.images[i] = atlas.SubImage(image.Rectangle{Min: at, Max: at.Add(image.Pt(16, 16))}).(*ebiten.Image)
	}
	openWindow()
	ebiten.SetTPS(ebiten.SyncWithFPS)
	if err := ebiten.RunGame(g); err != nil {
		panic(err)
	}
}
