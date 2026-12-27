// The empty game in Ebitengine: one sprite, sprite.png embedded in the program, in the middle of the window.
package main

import (
	"bytes"
	_ "embed"
	"image/png"

	"github.com/hajimehoshi/ebiten/v2"
)

//go:embed sprite.png
var file []byte

type game struct{ sprite *ebiten.Image }

func (g *game) Update() error { return nil }

func (g *game) Draw(screen *ebiten.Image) {
	options := &ebiten.DrawImageOptions{}
	options.GeoM.Scale(4, 4)
	options.GeoM.Translate(928, 508)
	screen.DrawImage(g.sprite, options)
}

func (g *game) Layout(int, int) (int, int) { return 1920, 1080 }

func main() {
	decoded, err := png.Decode(bytes.NewReader(file))
	if err != nil {
		panic(err)
	}
	if err := ebiten.RunGame(&game{ebiten.NewImageFromImage(decoded)}); err != nil {
		panic(err)
	}
}
