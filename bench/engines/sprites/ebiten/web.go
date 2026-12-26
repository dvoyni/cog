//go:build js

package main

import "syscall/js"

func now() float64 { return js.Global().Get("performance").Call("now").Float()/1000 + 1 }

// Vsync stays on: off, Ebitengine paces a page by a timer, not by the browser's frames.
func openWindow() {}

func askNext(times []float64) int {
	list := make([]any, len(times))
	for i, t := range times {
		list[i] = t
	}
	return js.Global().Call("benchNext", list).Int()
}
