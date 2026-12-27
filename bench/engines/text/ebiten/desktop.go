//go:build !js

package main

import (
	"fmt"
	"os"
	"strconv"
	"time"

	"github.com/hajimehoshi/ebiten/v2"
)

var began = time.Now()

func now() float64 { return time.Since(began).Seconds() + 1 }

func openWindow() {
	// A window's size is told in the display's units, not its pixels.
	scale := ebiten.Monitor().DeviceScaleFactor()
	ebiten.SetWindowSize(int(width/scale), int(height/scale))
	ebiten.SetVsyncEnabled(false)
}

func askNext(times []float64) int {
	line := []byte("BENCH ")
	for i, t := range times {
		if i > 0 {
			line = append(line, ',')
		}
		line = strconv.AppendFloat(line, t, 'f', 4, 64)
	}
	os.Stdout.Write(append(line, '\n'))
	next := 0
	fmt.Scanln(&next)
	return next
}
