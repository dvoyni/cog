package main

import (
	"fmt"
	"strings"
)

// The paragraphs of ../paragraph.h.
var words = strings.Fields(`
the engine draws a page of text again in every frame and each line breaks where its words no longer
fit so that old river stone light under quiet morning garden window travel between mountain summer
little yellow lantern harbour winter silver branches remember distance machine number measure
carefully with from over paper letters sentence paragraph because nothing stays same for long enough
here
`)

const length = 500

var state = 1

func random() float64 {
	state = state * 16807 % 2147483647
	return float64(state) / 2147483647
}

type paragraph struct {
	head, tail string // the text is head, six digits and tail
	x, y       float64
	r, g, b    float32
	wrapped    string
}

func makeParagraph(i int) paragraph {
	p := paragraph{r: float32(0.6 + 0.4*random()), g: float32(0.6 + 0.4*random()), b: float32(0.6 + 0.4*random())}
	p.head = fmt.Sprintf("Paragraph %04d has been drawn ", i+1)
	p.tail = " times."
	for len(p.head)+6+len(p.tail) < length-1 {
		p.tail += " " + words[int(random()*64)]
	}
	p.tail = p.tail[:length-1-len(p.head)-6] + "."
	shift := i / 20 % 8 * 2
	p.x, p.y = float64(i%4*480+4+shift), float64(i/4%5*216+4+shift)
	return p
}

// How far up a still page stands at its nth frame.
func pageOffset(shown int) float64 {
	at := shown % 200
	if at < 100 {
		return float64(at)
	}
	return float64(200 - at)
}
