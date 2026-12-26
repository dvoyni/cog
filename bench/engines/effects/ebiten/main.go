// Effects in Ebitengine: a slice of glows, each drawn by DrawImage with BlendLighter into an image, which Ebitengine
// batches by itself, then the bloom's passes, each a DrawRectShader from one image into the next.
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

//go:embed glow.png
var file []byte

//go:embed threshold.kage
var thresholdCode []byte

//go:embed blur.kage
var blurCode []byte

//go:embed add.kage
var addCode []byte

type sprite struct {
	x, y, vx, vy, angle, spin, scale float64
	r, g, b                          float32
}

type game struct {
	glow *ebiten.Image
	// The glows, then the blur in the first quarter of an image as large, since a shader's images are all of one size,
	// and what is blurred across alone.
	drawn, blurred, quarter, across *ebiten.Image
	threshold, blur, add            *ebiten.Shader
	sprites                         []sprite
	clock                           clock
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
			r:     float32(40.0 / 255 * random()), g: float32(40.0 / 255 * random()), b: float32(40.0 / 255 * random()),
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
	}
	return nil
}

func (g *game) Draw(screen *ebiten.Image) {
	g.drawn.Clear()
	options := &ebiten.DrawImageOptions{Filter: ebiten.FilterLinear, Blend: ebiten.BlendLighter}
	for i := range g.sprites {
		s := &g.sprites[i]
		options.GeoM.Reset()
		options.GeoM.Translate(-128, -128)
		options.GeoM.Scale(s.scale, s.scale)
		options.GeoM.Rotate(s.angle)
		options.GeoM.Translate(s.x, s.y)
		options.ColorScale.Reset()
		options.ColorScale.Scale(s.r, s.g, s.b, 1)
		g.drawn.DrawImage(g.glow, options)
	}
	pass := &ebiten.DrawRectShaderOptions{Blend: ebiten.BlendCopy}
	pass.GeoM.Scale(0.5, 0.5)
	pass.Images[0] = g.drawn
	g.quarter.DrawRectShader(width, height, g.threshold, pass)
	pass.GeoM.Reset()
	pass.Images[0], pass.Uniforms = g.quarter, map[string]any{"Texel": []float32{1, 0}}
	g.across.DrawRectShader(width/2, height/2, g.blur, pass)
	pass.Images[0], pass.Uniforms = g.across, map[string]any{"Texel": []float32{0, 1}}
	g.quarter.DrawRectShader(width/2, height/2, g.blur, pass)
	pass.Images[0], pass.Images[1], pass.Uniforms = g.drawn, g.blurred, nil
	screen.DrawRectShader(width, height, g.add, pass)
}

func (g *game) Layout(int, int) (int, int) { return width, height }

func newShader(code []byte) *ebiten.Shader {
	shader, err := ebiten.NewShader(code)
	if err != nil {
		panic(err)
	}
	return shader
}

func main() {
	decoded, err := png.Decode(bytes.NewReader(file))
	if err != nil {
		panic(err)
	}
	g := &game{
		glow:      ebiten.NewImageFromImage(decoded),
		drawn:     ebiten.NewImage(width, height),
		blurred:   ebiten.NewImage(width, height),
		across:    ebiten.NewImage(width/2, height/2),
		threshold: newShader(thresholdCode), blur: newShader(blurCode), add: newShader(addCode),
	}
	g.quarter = g.blurred.SubImage(image.Rect(0, 0, width/2, height/2)).(*ebiten.Image)
	openWindow()
	ebiten.SetTPS(ebiten.SyncWithFPS)
	if err := ebiten.RunGame(g); err != nil {
		panic(err)
	}
}
